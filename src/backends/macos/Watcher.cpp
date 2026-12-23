// macOS Backend — FSEvents (파일 단위 이벤트 · 감시마다 스트림 하나 · 직렬 dispatch 큐).
//
// FSEvents 는 항상 재귀다: 재귀가 아닌 감시는 바로 아래 항목만 넘긴다.
// 이벤트 플래그는 합쳐져 온다 (만들고 고치고 지운 것이 한 이벤트에): 현재 존재 여부로 최종 상태를 정한다.
// 이름 바꾸기: ItemRenamed 이벤트가 옛 경로 · 새 경로로 연달아 온다 — 존재하지 않는 쪽이 옛 경로. 짝이 없으면 Created/Deleted.
// 플래그는 끈적하다: 한 번 만든 파일은 뒤의 수정 이벤트에도 ItemCreated (ItemRenamed) 가 붙어 온다 — 파일 생성 시각 (birthtime) 으로
//   이미 알린 항목인지 가린다.
// 경로는 심볼릭 링크를 푼 실제 경로로 온다 (/var → /private/var) — 감시를 등록한 경로 기준으로 되돌려 알린다.
// 넘침: MustScanSubDirs · UserDropped · KernelDropped → onOverflow. 감시 루트가 지워지거나 옮겨지면 RootChanged.

#include <algorithm>
#include <ctime>
#include <map>
#include <mutex>

#include <CoreServices/CoreServices.h>
#include <dispatch/dispatch.h>
#include <sys/stat.h>

#include "MacCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using watcher::FileChangeKind;
using watcher::WatchId;
namespace stdfs = std::filesystem;

namespace {

class FsEventsWatcher;

struct Stream {
    FsEventsWatcher* owner = nullptr;
    WatchId id = 0;
    stdfs::path root;
    stdfs::path realRoot; // root 의 심볼릭 링크를 푼 경로 (FSEvents 가 쓰는 경로)
    timespec started{};
    std::map<stdfs::path, timespec> known; // 생성을 이미 알린 항목 → 생성 시각
    bool recursive = false;
    FSEventStreamRef stream = nullptr;
    std::optional<stdfs::path> pendingRenameFrom;
    bool pendingRenameIsDir = false;
};

bool sameTime(const timespec& a, const timespec& b) noexcept {
    return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec;
}

bool exists(const stdfs::path& p, bool* isDir, timespec* born = nullptr) {
    struct stat st{};
    if (::lstat(p.c_str(), &st) != 0) {
        return false;
    }
    *isDir = S_ISDIR(st.st_mode);
    if (born != nullptr) {
        *born = st.st_birthtimespec;
    }
    return true;
}

class FsEventsWatcher final : public NativeWatcher {
public:
    explicit FsEventsWatcher(WatchSink& sink) : m_sink(sink) {
        m_queue = dispatch_queue_create("platformoryta.watcher", DISPATCH_QUEUE_SERIAL);
    }
    ~FsEventsWatcher() override {
        stop();
        dispatch_release(m_queue);
    }

    Result<void> add(WatchId id, const stdfs::path& path, bool recursive) override {
        auto s = std::make_unique<Stream>();
        s->owner = this;
        s->id = id;
        s->root = path;
        s->recursive = recursive;
        std::error_code ec;
        s->realRoot = stdfs::canonical(path, ec);
        if (ec) {
            s->realRoot = path;
        }
        ::clock_gettime(CLOCK_REALTIME, &s->started);
        CFStringRef p = CFStringCreateWithFileSystemRepresentation(kCFAllocatorDefault, path.c_str());
        if (p == nullptr) {
            return makeError(PlatformErrorCode::InvalidArgument, "path cannot be represented", pathToUtf8(path));
        }
        CFArrayRef paths = CFArrayCreate(kCFAllocatorDefault, reinterpret_cast<const void**>(&p), 1, &kCFTypeArrayCallBacks);
        CFRelease(p);
        FSEventStreamContext ctx{0, s.get(), nullptr, nullptr, nullptr};
        const FSEventStreamCreateFlags flags = kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagNoDefer |
                                               kFSEventStreamCreateFlagWatchRoot | kFSEventStreamCreateFlagUseCFTypes;
        s->stream = FSEventStreamCreate(kCFAllocatorDefault, &FsEventsWatcher::callback, &ctx, paths,
                                        kFSEventStreamEventIdSinceNow, 0.02, flags);
        CFRelease(paths);
        if (s->stream == nullptr) {
            return makeError(PlatformErrorCode::ResourceExhausted, "FSEventStreamCreate failed", pathToUtf8(path));
        }
        FSEventStreamSetDispatchQueue(s->stream, m_queue);
        if (!FSEventStreamStart(s->stream)) {
            FSEventStreamInvalidate(s->stream);
            FSEventStreamRelease(s->stream);
            return makeError(PlatformErrorCode::IOError, "FSEventStreamStart failed", pathToUtf8(path));
        }
        std::lock_guard lock(m_mutex);
        if (m_stopping) {
            destroy(*s);
            return makeError(PlatformErrorCode::InvalidHandle, "watcher is stopping");
        }
        m_streams.emplace(id, std::move(s));
        return {};
    }

    Result<void> remove(WatchId id) override {
        std::unique_ptr<Stream> s;
        {
            std::lock_guard lock(m_mutex);
            auto it = m_streams.find(id);
            if (it == m_streams.end()) {
                return makeError(PlatformErrorCode::NotFound, "unknown watch id");
            }
            s = std::move(it->second);
            m_streams.erase(it);
        }
        destroy(*s);
        drain();
        return {};
    }

    void stop() noexcept override {
        std::map<WatchId, std::unique_ptr<Stream>> streams;
        {
            std::lock_guard lock(m_mutex);
            m_stopping = true;
            streams.swap(m_streams);
        }
        for (auto& [id, s] : streams) {
            destroy(*s);
        }
        drain();
    }

private:
    static void destroy(Stream& s) {
        if (s.stream != nullptr) {
            FSEventStreamStop(s.stream);
            FSEventStreamInvalidate(s.stream);
            FSEventStreamRelease(s.stream);
            s.stream = nullptr;
        }
    }

    // 큐에 남은 콜백이 끝나기를 기다린다 (Invalidate 뒤에는 새 콜백이 오지 않는다). 콜백 안에서 부르면 교착 — 건너뛴다
    void drain() {
        if (dispatch_get_specific(this) == nullptr) {
            dispatch_sync_f(m_queue, nullptr, [](void*) {});
        }
    }

    static void callback(ConstFSEventStreamRef, void* info, size_t count, void* eventPaths,
                         const FSEventStreamEventFlags flags[], const FSEventStreamEventId[]) {
        auto* s = static_cast<Stream*>(info);
        s->owner->handle(*s, count, static_cast<CFArrayRef>(eventPaths), flags);
    }

    bool inScope(const Stream& s, const stdfs::path& p) const {
        if (s.recursive) {
            return true;
        }
        return p.parent_path() == s.root; // 재귀가 아닌 감시: 바로 아래만
    }

    static stdfs::path toWatchedPath(const Stream& s, const stdfs::path& p) {
        if (s.realRoot == s.root) {
            return p;
        }
        const auto [r, rest] = std::mismatch(s.realRoot.begin(), s.realRoot.end(), p.begin(), p.end());
        if (r != s.realRoot.end()) {
            return p;
        }
        stdfs::path out = s.root;
        for (auto it = rest; it != p.end(); ++it) {
            out /= *it;
        }
        return out;
    }

    // 감시를 시작한 뒤에 만들어졌고 아직 알리지 않은 항목인가 (HFS+ 의 생성 시각은 초 단위)
    static bool isNew(const Stream& s, const stdfs::path& p, const timespec& born) {
        if (const auto it = s.known.find(p); it != s.known.end()) {
            return !sameTime(it->second, born);
        }
        if (born.tv_sec != s.started.tv_sec) {
            return born.tv_sec > s.started.tv_sec;
        }
        return born.tv_nsec == 0 || born.tv_nsec >= s.started.tv_nsec;
    }

    void handle(Stream& s, size_t count, CFArrayRef paths, const FSEventStreamEventFlags flags[]) {
        dispatch_queue_set_specific(m_queue, this, this, nullptr);
        for (size_t i = 0; i < count; ++i) {
            const auto ref = static_cast<CFStringRef>(CFArrayGetValueAtIndex(paths, static_cast<CFIndex>(i)));
            char buf[PATH_MAX * 2] = {};
            if (!CFStringGetFileSystemRepresentation(ref, buf, sizeof(buf))) {
                continue;
            }
            const stdfs::path p = toWatchedPath(s, stdfs::path(buf));
            const FSEventStreamEventFlags f = flags[i];
            if ((f & (kFSEventStreamEventFlagMustScanSubDirs | kFSEventStreamEventFlagUserDropped |
                      kFSEventStreamEventFlagKernelDropped)) != 0) {
                flushRename(s);
                m_sink.onOverflow(s.id);
                continue;
            }
            if ((f & kFSEventStreamEventFlagRootChanged) != 0) {
                bool dir = false;
                if (!exists(s.root, &dir)) {
                    flushRename(s);
                    m_sink.onChange(s.id, FileChangeKind::Deleted, s.root, {}, true);
                    m_sink.onError(s.id, PlatformError{PlatformErrorCode::NotFound, {},
                                                       "directory watch stopped: the watched directory was removed or moved",
                                                       pathToUtf8(s.root)});
                }
                continue;
            }
            if (p == s.root || !inScope(s, p)) {
                continue;
            }
            bool isDir = (f & kFSEventStreamEventFlagItemIsDir) != 0;
            bool dirNow = false;
            timespec born{};
            const bool present = exists(p, &dirNow, &born);
            if (present) {
                isDir = dirNow;
            } else {
                s.known.erase(p);
            }
            const auto knownIt = s.known.find(p);
            const bool alreadyReported = knownIt != s.known.end() && sameTime(knownIt->second, born);
            if ((f & kFSEventStreamEventFlagItemRenamed) != 0 && (!present || s.pendingRenameFrom || !alreadyReported)) {
                if (!present) {
                    flushRename(s);
                    s.pendingRenameFrom = p;
                    s.pendingRenameIsDir = isDir;
                } else if (s.pendingRenameFrom) {
                    m_sink.onChange(s.id, FileChangeKind::Renamed, p, *s.pendingRenameFrom, isDir);
                    s.pendingRenameFrom.reset();
                    s.known[p] = born;
                } else {
                    m_sink.onChange(s.id, FileChangeKind::Created, p, {}, isDir); // 감시 밖에서 옮겨 들어옴
                    s.known[p] = born;
                }
                continue;
            }
            flushRename(s);
            if (!present) {
                if ((f & kFSEventStreamEventFlagItemRemoved) != 0) {
                    m_sink.onChange(s.id, FileChangeKind::Deleted, p, {}, isDir);
                }
                continue; // 만들자마자 지운 항목 (합쳐진 이벤트) — 최종 상태는 없음
            }
            if ((f & kFSEventStreamEventFlagItemCreated) != 0 && isNew(s, p, born)) {
                s.known[p] = born;
                m_sink.onChange(s.id, FileChangeKind::Created, p, {}, isDir);
                if ((f & kFSEventStreamEventFlagItemModified) == 0) {
                    continue;
                }
            }
            if ((f & (kFSEventStreamEventFlagItemModified | kFSEventStreamEventFlagItemInodeMetaMod)) != 0) {
                m_sink.onChange(s.id, FileChangeKind::Modified, p, {}, isDir);
            }
        }
        flushRename(s); // 배치 끝까지 짝이 없으면 밖으로 옮겨진 것
        dispatch_queue_set_specific(m_queue, this, nullptr, nullptr);
    }

    void flushRename(Stream& s) {
        if (s.pendingRenameFrom) {
            m_sink.onChange(s.id, FileChangeKind::Deleted, *s.pendingRenameFrom, {}, s.pendingRenameIsDir);
            s.pendingRenameFrom.reset();
        }
    }

    WatchSink& m_sink;
    dispatch_queue_t m_queue = nullptr;
    std::mutex m_mutex;
    std::map<WatchId, std::unique_ptr<Stream>> m_streams;
    bool m_stopping = false;
};

} // namespace

Result<std::unique_ptr<NativeWatcher>> createNativeWatcher(WatchSink& sink) {
    return std::unique_ptr<NativeWatcher>(std::make_unique<FsEventsWatcher>(sink));
}

} // namespace platformoryta::detail::backend
