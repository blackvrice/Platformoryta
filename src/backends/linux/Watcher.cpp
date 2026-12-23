// Linux Backend — inotify (디렉터리마다 감시 하나, 재귀 감시는 하위 디렉터리를 직접 등록) + eventfd 로 깨우는 스레드 하나.
//
// 재귀: inotify 는 재귀 감시가 없다. add 때 하위 디렉터리를 모두 등록하고, 새 디렉터리가 생기거나 옮겨 들어오면 등록한 뒤
//       그 안을 훑어 등록 전에 생긴 항목을 Created 로 알린다 (등록과 생성 사이의 경쟁을 메운다).
// 한도: fs.inotify.max_user_watches 를 넘으면 add 는 ResourceExhausted, 나중에 생긴 디렉터리는 onError 로 알린다.
// 이름 바꾸기: IN_MOVED_FROM/IN_MOVED_TO 를 cookie 로 짝짓는다. 짝이 10 ms 안에 오지 않으면 Deleted / Created 로 나눈다.
// 넘침: IN_Q_OVERFLOW → 모든 감시에 onOverflow (공통 코드가 "다시 훑어야 함" 을 알린다).

#include <algorithm>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>
#include <vector>

#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>

#include "../posix/PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using watcher::FileChangeKind;
using watcher::WatchId;
namespace stdfs = std::filesystem;

namespace {

constexpr u32 kMask = IN_CREATE | IN_DELETE | IN_MODIFY | IN_CLOSE_WRITE | IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF |
                      IN_MOVE_SELF | IN_ONLYDIR | IN_EXCL_UNLINK;

struct WatchDir {
    stdfs::path path;
    std::set<WatchId> owners;
};

struct Root {
    stdfs::path path;
    bool recursive = false;
    int wd = -1;
};

struct Event {
    enum class Type : u8 { Change, Overflow, Error } type = Type::Change;
    WatchId id = 0;
    FileChangeKind kind = FileChangeKind::Modified;
    stdfs::path path;
    stdfs::path oldPath;
    std::optional<bool> isDirectory;
    std::optional<PlatformError> error;
};

class InotifyWatcher final : public NativeWatcher {
public:
    InotifyWatcher(WatchSink& sink, int fd, int wake) : m_sink(sink), m_fd(fd), m_wake(wake) {
        m_thread = std::thread([this] { loop(); });
    }
    ~InotifyWatcher() override { stop(); }

    Result<void> add(WatchId id, const stdfs::path& path, bool recursive) override {
        std::vector<Event> events; // add 중에는 알릴 것이 없다 (처음 상태는 기준선)
        std::lock_guard lock(m_mutex);
        if (m_stopping) {
            return makeError(PlatformErrorCode::InvalidHandle, "watcher is stopping");
        }
        auto wd = addDir(id, path);
        if (!wd) {
            return std::unexpected(std::move(wd).error());
        }
        m_roots[id] = Root{path, recursive, *wd};
        if (recursive) {
            if (auto r = addTree(id, path, nullptr); !r) {
                removeOwner(id);
                m_roots.erase(id);
                return r;
            }
        }
        return {};
    }

    Result<void> remove(WatchId id) override {
        std::lock_guard lock(m_mutex);
        if (m_roots.erase(id) == 0) {
            return makeError(PlatformErrorCode::NotFound, "unknown watch id");
        }
        removeOwner(id);
        return {};
    }

    void stop() noexcept override {
        {
            std::lock_guard lock(m_mutex);
            m_stopping = true;
        }
        const u64 one = 1;
        (void)!::write(m_wake.get(), &one, sizeof(one));
        if (m_thread.joinable() && m_thread.get_id() != std::this_thread::get_id()) {
            m_thread.join();
        }
    }

private:
    // 잠금을 잡은 채 부른다
    Result<int> addDir(WatchId id, const stdfs::path& dir) {
        const int wd = ::inotify_add_watch(m_fd.get(), dir.c_str(), kMask);
        if (wd < 0) {
            const int e = errno;
            if (e == ENOSPC) {
                return makeError(PlatformErrorCode::ResourceExhausted,
                                 "inotify watch limit reached (fs.inotify.max_user_watches)", pathToUtf8(dir));
            }
            return posix::errnoError(e, "inotify_add_watch failed", pathToUtf8(dir));
        }
        auto& w = m_wds[wd];
        w.path = dir; // 같은 inode 를 다른 경로로 다시 등록하면 같은 wd 가 온다 — 최근 경로를 쓴다
        w.owners.insert(id);
        return wd;
    }

    // dir 아래의 하위 디렉터리를 등록한다. created 가 있으면 훑은 항목을 Created 로 모은다 (새 디렉터리 안을 메울 때)
    Result<void> addTree(WatchId id, const stdfs::path& dir, std::vector<Event>* created) {
        std::error_code ec;
        stdfs::recursive_directory_iterator it(dir, stdfs::directory_options::skip_permission_denied, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code ec2;
            const bool isDir = it->is_directory(ec2) && !it->is_symlink(ec2);
            if (created != nullptr) {
                created->push_back({Event::Type::Change, id, FileChangeKind::Created, it->path(), {}, isDir, std::nullopt});
            }
            if (!isDir) {
                continue;
            }
            if (auto r = addDir(id, it->path()); !r) {
                if (r.error().code == PlatformErrorCode::ResourceExhausted) {
                    return std::unexpected(std::move(r).error());
                }
                it.disable_recursion_pending(); // 권한 없음 · 사라짐: 그 아래는 건너뛴다
            }
        }
        return {};
    }

    void removeOwner(WatchId id) {
        for (auto it = m_wds.begin(); it != m_wds.end();) {
            it->second.owners.erase(id);
            if (it->second.owners.empty()) {
                ::inotify_rm_watch(m_fd.get(), it->first);
                it = m_wds.erase(it);
            } else {
                ++it;
            }
        }
    }

    // path 아래 (자신 포함) 의 감시를 id 에서 뗀다 — 디렉터리가 감시 범위 밖으로 옮겨졌을 때
    void dropSubtree(WatchId id, const stdfs::path& path) {
        for (auto it = m_wds.begin(); it != m_wds.end();) {
            const auto rel = it->second.path.lexically_relative(path);
            const bool under = !rel.empty() && *rel.begin() != "..";
            if (under && it->second.owners.erase(id) != 0 && it->second.owners.empty()) {
                ::inotify_rm_watch(m_fd.get(), it->first);
                it = m_wds.erase(it);
            } else {
                ++it;
            }
        }
    }

    // 디렉터리 이름이 바뀌면 그 아래 감시들의 경로를 고친다
    void renameSubtree(const stdfs::path& from, const stdfs::path& to) {
        for (auto& [wd, w] : m_wds) {
            const auto rel = w.path.lexically_relative(from);
            if (rel.empty() || *rel.begin() == "..") {
                continue;
            }
            w.path = rel == "." ? to : to / rel;
        }
    }

    bool isRootWd(int wd, WatchId id) const {
        auto it = m_roots.find(id);
        return it != m_roots.end() && it->second.wd == wd;
    }

    struct PendingMove {
        u32 cookie = 0;
        int wd = -1;
        stdfs::path path;
        bool isDir = false;
        std::set<WatchId> owners;
    };

    void flushPendingMove(std::vector<Event>& out) {
        if (!m_pending) {
            return;
        }
        for (WatchId id : m_pending->owners) {
            out.push_back({Event::Type::Change, id, FileChangeKind::Deleted, m_pending->path, {}, m_pending->isDir, std::nullopt});
            if (m_pending->isDir) {
                dropSubtree(id, m_pending->path);
            }
        }
        m_pending.reset();
    }

    void handle(const inotify_event& ev, std::vector<Event>& out) {
        if ((ev.mask & IN_Q_OVERFLOW) != 0) {
            flushPendingMove(out);
            for (const auto& [id, root] : m_roots) {
                out.push_back({Event::Type::Overflow, id, {}, {}, {}, std::nullopt, std::nullopt});
            }
            return;
        }
        auto wit = m_wds.find(ev.wd);
        if ((ev.mask & IN_IGNORED) != 0) {
            if (wit != m_wds.end()) {
                m_wds.erase(wit); // 커널이 감시를 지웠다 (디렉터리 삭제 · 언마운트 · rm_watch)
            }
            return;
        }
        if (wit == m_wds.end()) {
            return; // 이미 뗀 감시의 남은 이벤트
        }
        const WatchDir& w = wit->second;
        const bool isDir = (ev.mask & IN_ISDIR) != 0;
        const stdfs::path full = ev.len > 0 && ev.name[0] != '\0' ? w.path / ev.name : w.path;
        const std::set<WatchId> owners = w.owners; // 아래에서 m_wds 를 바꿀 수 있다

        if ((ev.mask & (IN_DELETE_SELF | IN_MOVE_SELF)) != 0) {
            // 감시 루트 자체가 사라짐 / 옮겨짐: 그 루트의 감시는 끝난다. 하위 디렉터리는 부모의 IN_DELETE 로 이미 알렸다
            const stdfs::path selfPath = w.path;
            for (WatchId id : owners) {
                if (!isRootWd(ev.wd, id)) {
                    continue;
                }
                out.push_back({Event::Type::Change, id, FileChangeKind::Deleted, selfPath, {}, true, std::nullopt});
                out.push_back({Event::Type::Error, id, {}, {}, {}, std::nullopt,
                               PlatformError{PlatformErrorCode::NotFound, {}, "directory watch stopped: the watched directory was removed or moved",
                                             pathToUtf8(selfPath)}});
                m_roots.erase(id);
                removeOwner(id);
            }
            return;
        }
        if (m_pending && !((ev.mask & IN_MOVED_TO) != 0 && ev.cookie == m_pending->cookie)) {
            flushPendingMove(out);
        }
        if ((ev.mask & IN_MOVED_FROM) != 0) {
            m_pending = PendingMove{ev.cookie, ev.wd, full, isDir, owners};
            return;
        }
        if ((ev.mask & IN_MOVED_TO) != 0) {
            if (m_pending && ev.cookie == m_pending->cookie) {
                // 같은 감시 안의 이름 바꾸기. 출발지만 보던 감시에는 Deleted, 도착지만 보던 감시에는 Created
                for (WatchId id : m_pending->owners) {
                    if (owners.contains(id)) {
                        out.push_back({Event::Type::Change, id, FileChangeKind::Renamed, full, m_pending->path, isDir, std::nullopt});
                    } else {
                        out.push_back({Event::Type::Change, id, FileChangeKind::Deleted, m_pending->path, {}, isDir, std::nullopt});
                        if (isDir) {
                            dropSubtree(id, m_pending->path);
                        }
                    }
                }
                if (isDir) {
                    renameSubtree(m_pending->path, full);
                }
                for (WatchId id : owners) {
                    if (!m_pending->owners.contains(id)) {
                        out.push_back({Event::Type::Change, id, FileChangeKind::Created, full, {}, isDir, std::nullopt});
                        addSubdirIfRecursive(id, full, isDir, out);
                    }
                }
                m_pending.reset();
                return;
            }
            for (WatchId id : owners) {
                out.push_back({Event::Type::Change, id, FileChangeKind::Created, full, {}, isDir, std::nullopt});
                addSubdirIfRecursive(id, full, isDir, out);
            }
            return;
        }
        if ((ev.mask & IN_CREATE) != 0) {
            for (WatchId id : owners) {
                out.push_back({Event::Type::Change, id, FileChangeKind::Created, full, {}, isDir, std::nullopt});
                addSubdirIfRecursive(id, full, isDir, out);
            }
            return;
        }
        if ((ev.mask & IN_DELETE) != 0) {
            for (WatchId id : owners) {
                out.push_back({Event::Type::Change, id, FileChangeKind::Deleted, full, {}, isDir, std::nullopt});
            }
            return;
        }
        if ((ev.mask & (IN_MODIFY | IN_CLOSE_WRITE)) != 0) {
            for (WatchId id : owners) {
                out.push_back({Event::Type::Change, id, FileChangeKind::Modified, full, {}, isDir, std::nullopt});
            }
        }
    }

    void addSubdirIfRecursive(WatchId id, const stdfs::path& dir, bool isDir, std::vector<Event>& out) {
        auto it = m_roots.find(id);
        if (!isDir || it == m_roots.end() || !it->second.recursive) {
            return;
        }
        auto wd = addDir(id, dir);
        if (!wd) {
            if (wd.error().code == PlatformErrorCode::ResourceExhausted) {
                out.push_back({Event::Type::Error, id, {}, {}, {}, std::nullopt, std::move(wd).error()});
            }
            return; // 그 사이 지워짐 등
        }
        if (auto r = addTree(id, dir, &out); !r) {
            out.push_back({Event::Type::Error, id, {}, {}, {}, std::nullopt, std::move(r).error()});
        }
    }

    void deliver(std::vector<Event>& events) {
        for (auto& e : events) {
            switch (e.type) {
            case Event::Type::Change: m_sink.onChange(e.id, e.kind, e.path, e.oldPath, e.isDirectory); break;
            case Event::Type::Overflow: m_sink.onOverflow(e.id); break;
            case Event::Type::Error:
                if (e.error) {
                    m_sink.onError(e.id, std::move(*e.error));
                }
                break;
            }
        }
        events.clear();
    }

    void loop() {
        alignas(inotify_event) char buf[64 * 1024];
        std::vector<Event> events;
        while (true) {
            bool pending = false;
            {
                std::lock_guard lock(m_mutex);
                if (m_stopping) {
                    break;
                }
                pending = m_pending.has_value();
            }
            pollfd fds[2] = {{m_fd.get(), POLLIN, 0}, {m_wake.get(), POLLIN, 0}};
            const int r = ::poll(fds, 2, pending ? 10 : -1);
            if (r < 0) {
                if (errno == EINTR) {
                    continue;
                }
                break;
            }
            if ((fds[1].revents & POLLIN) != 0) {
                u64 v = 0;
                (void)!::read(m_wake.get(), &v, sizeof(v));
                continue; // 위에서 m_stopping 을 다시 본다
            }
            std::unique_lock lock(m_mutex);
            if (r == 0) {
                flushPendingMove(events); // 짝 없는 IN_MOVED_FROM: 감시 밖으로 옮겨졌다
            } else {
                while (true) {
                    const ssize_t n = ::read(m_fd.get(), buf, sizeof(buf)); // NOLINT(clang-analyzer-unix.BlockInCriticalSection) — 비차단 fd
                    if (n <= 0) {
                        break; // EAGAIN (비차단)
                    }
                    for (ssize_t off = 0; off < n;) {
                        const auto* ev = reinterpret_cast<const inotify_event*>(buf + off);
                        handle(*ev, events);
                        off += static_cast<ssize_t>(sizeof(inotify_event) + ev->len);
                    }
                }
            }
            lock.unlock();
            deliver(events);
        }
        std::lock_guard lock(m_mutex);
        m_pending.reset();
    }

    WatchSink& m_sink;
    posix::Fd m_fd;
    posix::Fd m_wake;
    std::mutex m_mutex;
    std::unordered_map<int, WatchDir> m_wds;
    std::unordered_map<WatchId, Root> m_roots;
    std::optional<PendingMove> m_pending;
    bool m_stopping = false;
    std::thread m_thread;
};

} // namespace

Result<std::unique_ptr<NativeWatcher>> createNativeWatcher(WatchSink& sink) {
    posix::Fd fd(::inotify_init1(IN_NONBLOCK | IN_CLOEXEC));
    if (!fd) {
        const int e = errno;
        if (e == EMFILE) {
            return makeError(PlatformErrorCode::ResourceExhausted, "inotify instance limit reached (fs.inotify.max_user_instances)");
        }
        return posix::errnoError(e, "inotify_init1 failed");
    }
    posix::Fd wake(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
    if (!wake) {
        return posix::lastError("eventfd failed");
    }
    return std::unique_ptr<NativeWatcher>(std::make_unique<InotifyWatcher>(sink, fd.release(), wake.release()));
}

} // namespace platformoryta::detail::backend
