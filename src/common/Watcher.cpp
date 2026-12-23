// File System Watcher 모듈 — 공통 부분: 이벤트 큐 · 중복 완화 · 필터 · 넘침 처리 · 콜백 스레드.
// 운영체제 감시 (ReadDirectoryChangesW · inotify · FSEvents) 는 Backend 의 NativeWatcher.

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>

#include <platformoryta/watcher/FileWatcher.hpp>

#include "internal/Backend.hpp"
#include "internal/Text.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::watcher {

namespace be = detail::backend;
namespace stdfs = std::filesystem;
using SteadyClock = std::chrono::steady_clock;

struct FileWatcher::Impl final : be::WatchSink {
    struct Watch {
        stdfs::path root;      // 사용자가 준 경로 (절대)
        stdfs::path directory; // Backend 가 보는 디렉터리
        bool singleFile = false;
        WatchOptions options;
    };
    struct Recent {
        FileChangeKind kind;
        SteadyClock::time_point time;
    };

    WatcherOptions options;
    std::unique_ptr<be::NativeWatcher> native;

    mutable std::mutex mutex;
    std::condition_variable cv;
    std::deque<FileChangeEvent> queue;
    std::unordered_map<WatchId, std::shared_ptr<const Watch>> watches;
    std::unordered_map<stdfs::path::string_type, Recent> recent;
    bool overflowQueued = false;
    bool stopped = false;
    std::atomic<bool> stopRequested{false};
    WatchId nextId = 1;
    u64 sequence = 0;
    std::thread dispatcher;
    std::mutex stopMutex; // stop() 을 한 번만

    std::shared_ptr<const Watch> findWatch(WatchId id) const {
        std::lock_guard lock(mutex);
        auto it = watches.find(id);
        return it == watches.end() ? nullptr : it->second;
    }

    // 잠금을 잡은 상태에서 부른다
    void pushLocked(FileChangeEvent e) {
        if (queue.size() >= options.maxQueuedEvents) {
            if (!overflowQueued) {
                FileChangeEvent o;
                o.kind = FileChangeKind::Overflow;
                o.watchId = e.watchId;
                o.watchRoot = e.watchRoot;
                o.path = e.watchRoot;
                o.sequence = ++sequence;
                o.time = SteadyClock::now();
                queue.push_back(std::move(o));
                overflowQueued = true;
                cv.notify_all();
            }
            return;
        }
        e.sequence = ++sequence;
        queue.push_back(std::move(e));
        cv.notify_all();
    }

    bool coalesceLocked(const stdfs::path& path, FileChangeKind kind, SteadyClock::time_point now) {
        if (options.coalesceWindow.count() <= 0) {
            return false;
        }
        const auto window = options.coalesceWindow;
        if (recent.size() > 4096) { // 오래된 항목 정리
            for (auto it = recent.begin(); it != recent.end();) {
                it = (now - it->second.time > window) ? recent.erase(it) : std::next(it);
            }
        }
        auto [it, inserted] = recent.try_emplace(path.native(), Recent{kind, now});
        if (inserted) {
            return false;
        }
        const bool within = now - it->second.time <= window;
        const FileChangeKind prev = it->second.kind;
        if (within && (prev == kind || (kind == FileChangeKind::Modified && prev == FileChangeKind::Created))) {
            it->second.time = now; // 연속된 같은 변경은 창을 늘린다
            return true;
        }
        it->second = Recent{kind, now};
        return false;
    }

    void onChange(WatchId id, FileChangeKind kind, const stdfs::path& path, const stdfs::path& oldPath,
                  std::optional<bool> isDirectory) override {
        auto w = findWatch(id);
        if (!w) {
            return;
        }
        if (w->singleFile && path != w->root && oldPath != w->root) {
            return;
        }
        if ((w->options.kinds & kindBit(kind)) == 0) {
            return;
        }
        if (w->options.filter) {
            bool keep = true;
            try {
                keep = w->options.filter(path);
            } catch (...) {
                keep = true; // 필터가 던지면 그 이벤트는 넘긴다 (Backend 스레드를 지킨다)
            }
            if (!keep) {
                return;
            }
        }
        const auto now = SteadyClock::now();
        std::lock_guard lock(mutex);
        if (stopped || coalesceLocked(path, kind, now)) {
            return;
        }
        FileChangeEvent e;
        e.kind = kind;
        e.path = path;
        e.oldPath = oldPath;
        e.watchRoot = w->root;
        e.watchId = id;
        e.isDirectory = isDirectory;
        e.time = now;
        pushLocked(std::move(e));
    }

    void onOverflow(WatchId id) override {
        auto w = findWatch(id);
        std::lock_guard lock(mutex);
        if (stopped) {
            return;
        }
        FileChangeEvent e;
        e.kind = FileChangeKind::Overflow;
        e.watchId = id;
        if (w) {
            e.watchRoot = w->root;
            e.path = w->root;
        }
        e.time = SteadyClock::now();
        recent.clear(); // 넘친 뒤에는 이전 이벤트와 합치지 않는다
        pushLocked(std::move(e));
    }

    void onError(WatchId id, PlatformError error) override {
        auto w = findWatch(id);
        std::lock_guard lock(mutex);
        if (stopped) {
            return;
        }
        FileChangeEvent e;
        e.kind = FileChangeKind::Error;
        e.watchId = id;
        if (w) {
            e.watchRoot = w->root;
            e.path = w->root;
        }
        e.error = std::move(error);
        e.time = SteadyClock::now();
        pushLocked(std::move(e));
    }

    std::vector<FileChangeEvent> takeLocked(usize maxEvents) {
        std::vector<FileChangeEvent> out;
        const usize n = std::min(maxEvents, queue.size());
        out.reserve(n);
        for (usize i = 0; i < n; ++i) {
            out.push_back(std::move(queue.front()));
            queue.pop_front();
        }
        if (queue.size() < options.maxQueuedEvents) {
            overflowQueued = false;
        }
        return out;
    }

    void dispatchLoop() {
        std::unique_lock lock(mutex);
        while (true) {
            cv.wait(lock, [&] { return stopped || stopRequested.load() || !queue.empty(); });
            if (queue.empty() && (stopped || stopRequested.load())) {
                return;
            }
            auto batch = takeLocked(queue.size());
            lock.unlock();
            if (!batch.empty() && options.callback) {
                try {
                    options.callback(std::span<const FileChangeEvent>(batch));
                } catch (...) { // NOLINT(bugprone-empty-catch) — 콜백 예외는 전용 스레드를 끝내지 않게 버린다 (docs/ErrorHandling.md)
                }
            }
            lock.lock();
        }
    }

    void stopAll() noexcept {
        std::lock_guard once(stopMutex);
        stopRequested = true;
        if (native) {
            native->stop(); // Backend 스레드가 끝나면 더 이상 sink 를 부르지 않는다
        }
        {
            std::lock_guard lock(mutex);
            stopped = true;
        }
        cv.notify_all();
        if (dispatcher.joinable() && dispatcher.get_id() != std::this_thread::get_id()) {
            dispatcher.join();
        }
    }
};

FileWatcher::FileWatcher(std::unique_ptr<Impl> impl) noexcept : m_impl(std::move(impl)) {}
FileWatcher::FileWatcher(FileWatcher&& other) noexcept = default;

FileWatcher& FileWatcher::operator=(FileWatcher&& other) noexcept {
    if (this != &other) {
        stop();
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

FileWatcher::~FileWatcher() {
    stop();
}

Result<FileWatcher> FileWatcher::create(WatcherOptions options) {
    if (options.maxQueuedEvents == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "maxQueuedEvents must be positive");
    }
    auto impl = std::make_unique<Impl>();
    impl->options = std::move(options);
    auto native = be::createNativeWatcher(*impl);
    if (!native) {
        return std::unexpected(std::move(native).error());
    }
    impl->native = std::move(*native);
    if (impl->options.callback) {
        Impl* raw = impl.get();
        impl->dispatcher = std::thread([raw] { raw->dispatchLoop(); });
    }
    return FileWatcher(std::move(impl));
}

Result<WatchId> FileWatcher::add(const stdfs::path& path, WatchOptions options) {
    if (!m_impl || m_impl->stopRequested) {
        return makeError(PlatformErrorCode::InvalidHandle, "watcher is stopped");
    }
    if (path.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "empty path");
    }
    std::error_code ec;
    stdfs::path absolute = stdfs::absolute(path, ec);
    if (ec) {
        return makeError(PlatformErrorCode::InvalidArgument, "cannot make path absolute", detail::pathToUtf8(path));
    }
    absolute = absolute.lexically_normal();
    if (!absolute.has_filename() && absolute.has_parent_path() && absolute != absolute.root_path()) {
        absolute = absolute.parent_path(); // 끝의 구분자 제거
    }
    const auto st = stdfs::status(absolute, ec);
    if (ec || !stdfs::exists(st)) {
        return makeError(PlatformErrorCode::NotFound, "path to watch does not exist", detail::pathToUtf8(path));
    }
    auto watch = std::make_shared<Impl::Watch>();
    watch->root = absolute;
    watch->singleFile = !stdfs::is_directory(st);
    watch->directory = watch->singleFile ? absolute.parent_path() : absolute;
    watch->options = std::move(options);
    const bool recursive = !watch->singleFile && watch->options.recursive;

    WatchId id = 0;
    {
        std::lock_guard lock(m_impl->mutex);
        id = m_impl->nextId++;
        m_impl->watches.emplace(id, watch);
    }
    if (auto r = m_impl->native->add(id, watch->directory, recursive); !r) {
        std::lock_guard lock(m_impl->mutex);
        m_impl->watches.erase(id);
        return std::unexpected(std::move(r).error());
    }
    return id;
}

Result<void> FileWatcher::remove(WatchId id) {
    if (!m_impl || m_impl->stopRequested) {
        return makeError(PlatformErrorCode::InvalidHandle, "watcher is stopped");
    }
    {
        std::lock_guard lock(m_impl->mutex);
        if (m_impl->watches.find(id) == m_impl->watches.end()) {
            return makeError(PlatformErrorCode::NotFound, "unknown watch id");
        }
    }
    auto r = m_impl->native->remove(id);
    std::lock_guard lock(m_impl->mutex);
    m_impl->watches.erase(id);
    return r;
}

std::vector<FileChangeEvent> FileWatcher::poll(usize maxEvents) {
    if (!m_impl || m_impl->options.callback) {
        return {};
    }
    std::lock_guard lock(m_impl->mutex);
    return m_impl->takeLocked(maxEvents);
}

Result<std::vector<FileChangeEvent>> FileWatcher::wait(std::chrono::milliseconds timeout) {
    if (!m_impl) {
        return makeError(PlatformErrorCode::InvalidHandle, "watcher is stopped");
    }
    if (m_impl->options.callback) {
        return makeError(PlatformErrorCode::InvalidArgument, "events are delivered to the callback");
    }
    std::unique_lock lock(m_impl->mutex);
    m_impl->cv.wait_for(lock, timeout,
                        [&] { return !m_impl->queue.empty() || m_impl->stopped || m_impl->stopRequested.load(); });
    if (m_impl->queue.empty() && (m_impl->stopped || m_impl->stopRequested.load())) {
        return makeError(PlatformErrorCode::InvalidHandle, "watcher is stopped");
    }
    return m_impl->takeLocked(m_impl->queue.size());
}

void FileWatcher::stop() noexcept {
    if (m_impl) {
        m_impl->stopAll();
    }
}

void FileWatcher::requestStop() noexcept {
    if (m_impl) {
        m_impl->stopRequested = true;
        m_impl->cv.notify_all();
    }
}

bool FileWatcher::running() const noexcept {
    return m_impl && !m_impl->stopRequested.load();
}

std::string_view fileChangeKindName(FileChangeKind kind) noexcept {
    switch (kind) {
    case FileChangeKind::Created: return "created";
    case FileChangeKind::Modified: return "modified";
    case FileChangeKind::Deleted: return "deleted";
    case FileChangeKind::Renamed: return "renamed";
    case FileChangeKind::Overflow: return "overflow";
    case FileChangeKind::Error: return "error";
    }
    return "unknown";
}

} // namespace platformoryta::watcher
