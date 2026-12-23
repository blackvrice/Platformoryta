// Windows Backend — ReadDirectoryChangesW (겹친 I/O) + I/O 완료 포트 스레드 하나.

#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using watcher::FileChangeKind;
using watcher::WatchId;
namespace stdfs = std::filesystem;

namespace {

constexpr DWORD kNotifyFilter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE |
                                FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_CREATION;
constexpr usize kBufferDwords = 16384; // 64 KiB (네트워크 공유의 최대 크기)

struct Dir {
    WatchId id = 0;
    stdfs::path root;
    bool recursive = false;
    win::Handle handle;
    OVERLAPPED ov{};
    std::vector<DWORD> buffer = std::vector<DWORD>(kBufferDwords);
    bool pending = false;  // 완료를 기다리는 I/O 가 있다
    bool closing = false;  // remove/stop 이 취소를 요청했다
};

class WinWatcher final : public NativeWatcher {
public:
    explicit WinWatcher(WatchSink& sink, HANDLE port) : m_sink(sink), m_port(port) {
        m_thread = std::thread([this] { loop(); });
    }
    ~WinWatcher() override { stop(); }

    Result<void> add(WatchId id, const stdfs::path& path, bool recursive) override {
        auto d = std::make_unique<Dir>();
        d->id = id;
        d->root = path;
        d->recursive = recursive;
        d->handle.reset(CreateFileW(toNativeLongPath(path).c_str(), FILE_LIST_DIRECTORY,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr));
        if (!d->handle) {
            return win::lastError("cannot open directory to watch", pathToUtf8(path));
        }
        if (CreateIoCompletionPort(d->handle.get(), m_port.get(), reinterpret_cast<ULONG_PTR>(d.get()), 0) == nullptr) {
            return win::lastError("CreateIoCompletionPort failed", pathToUtf8(path));
        }
        std::lock_guard lock(m_mutex);
        if (m_stopping) {
            return makeError(PlatformErrorCode::InvalidHandle, "watcher is stopping");
        }
        if (!issue(*d)) {
            return win::lastError("ReadDirectoryChangesW failed", pathToUtf8(path));
        }
        m_dirs.emplace(id, std::move(d));
        return {};
    }

    Result<void> remove(WatchId id) override {
        std::lock_guard lock(m_mutex);
        auto it = m_dirs.find(id);
        if (it == m_dirs.end()) {
            return makeError(PlatformErrorCode::NotFound, "unknown watch id");
        }
        Dir& d = *it->second;
        d.closing = true;
        if (d.pending) {
            CancelIoEx(d.handle.get(), &d.ov); // 완료 (ERROR_OPERATION_ABORTED) 를 받으면 스레드가 지운다
        } else {
            m_dirs.erase(it);
        }
        return {};
    }

    void stop() noexcept override {
        {
            std::lock_guard lock(m_mutex);
            if (m_stopping) {
                if (m_thread.joinable() && m_thread.get_id() != std::this_thread::get_id()) {
                    // 다른 호출이 이미 멈추는 중 — 아래 join 에서 기다린다
                } else {
                    return;
                }
            }
            m_stopping = true;
            for (auto& [id, d] : m_dirs) {
                d->closing = true;
                if (d->pending) {
                    CancelIoEx(d->handle.get(), &d->ov);
                }
            }
        }
        PostQueuedCompletionStatus(m_port.get(), 0, 0, nullptr); // 깨우기
        if (m_thread.joinable() && m_thread.get_id() != std::this_thread::get_id()) {
            m_thread.join();
        }
    }

private:
    bool issue(Dir& d) {
        d.ov = OVERLAPPED{};
        const BOOL ok = ReadDirectoryChangesW(d.handle.get(), d.buffer.data(), static_cast<DWORD>(d.buffer.size() * sizeof(DWORD)),
                                              d.recursive ? TRUE : FALSE, kNotifyFilter, nullptr, &d.ov, nullptr);
        d.pending = ok != FALSE;
        return d.pending;
    }

    void deliver(Dir& d, DWORD bytes) {
        if (bytes == 0) {
            m_sink.onOverflow(d.id); // 버퍼가 넘쳐 운영체제가 이벤트를 버렸다
            return;
        }
        const auto* base = reinterpret_cast<const std::byte*>(d.buffer.data());
        stdfs::path pendingOld;
        for (DWORD off = 0;;) {
            const auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(base + off);
            const std::wstring_view name(info->FileName, info->FileNameLength / sizeof(wchar_t));
            const stdfs::path full = d.root / stdfs::path(name);
            switch (info->Action) {
            case FILE_ACTION_ADDED: m_sink.onChange(d.id, FileChangeKind::Created, full, {}, std::nullopt); break;
            case FILE_ACTION_REMOVED: m_sink.onChange(d.id, FileChangeKind::Deleted, full, {}, std::nullopt); break;
            case FILE_ACTION_MODIFIED: m_sink.onChange(d.id, FileChangeKind::Modified, full, {}, std::nullopt); break;
            case FILE_ACTION_RENAMED_OLD_NAME:
                if (!pendingOld.empty()) {
                    m_sink.onChange(d.id, FileChangeKind::Deleted, pendingOld, {}, std::nullopt);
                }
                pendingOld = full;
                break;
            case FILE_ACTION_RENAMED_NEW_NAME:
                if (pendingOld.empty()) {
                    m_sink.onChange(d.id, FileChangeKind::Created, full, {}, std::nullopt);
                } else {
                    m_sink.onChange(d.id, FileChangeKind::Renamed, full, pendingOld, std::nullopt);
                    pendingOld.clear();
                }
                break;
            default: break;
            }
            if (info->NextEntryOffset == 0) {
                break;
            }
            off += info->NextEntryOffset;
        }
        if (!pendingOld.empty()) { // 감시 밖으로 옮겨짐
            m_sink.onChange(d.id, FileChangeKind::Deleted, pendingOld, {}, std::nullopt);
        }
    }

    void loop() {
        while (true) {
            DWORD bytes = 0;
            ULONG_PTR key = 0;
            OVERLAPPED* ov = nullptr;
            const BOOL ok = GetQueuedCompletionStatus(m_port.get(), &bytes, &key, &ov, INFINITE);
            const DWORD err = ok ? ERROR_SUCCESS : GetLastError();
            std::unique_lock lock(m_mutex);
            if (ov == nullptr) {
                if (m_stopping && allIdle()) {
                    break;
                }
                if (!ok && err != ERROR_ABANDONED_WAIT_0) {
                    continue;
                }
                if (m_stopping) {
                    continue; // 취소된 I/O 의 완료를 마저 받는다
                }
                continue;
            }
            Dir* d = reinterpret_cast<Dir*>(key);
            d->pending = false;
            if (d->closing) {
                eraseDir(d);
                if (m_stopping && allIdle()) {
                    break;
                }
                continue;
            }
            if (!ok) {
                if (err == ERROR_NOTIFY_ENUM_DIR) {
                    lock.unlock();
                    m_sink.onOverflow(d->id);
                    lock.lock();
                } else {
                    // 감시 중인 디렉터리가 지워졌거나 접근할 수 없게 됨 (ERROR_ACCESS_DENIED 등)
                    const WatchId id = d->id;
                    const stdfs::path root = d->root;
                    eraseDir(d);
                    lock.unlock();
                    m_sink.onChange(id, FileChangeKind::Deleted, root, {}, true);
                    m_sink.onError(id, makeNativeError(win::win32(err), "directory watch stopped", pathToUtf8(root)));
                    continue;
                }
            } else {
                lock.unlock();
                deliver(*d, bytes); // d 는 이 스레드만 지우므로 잠금 없이 써도 된다
                lock.lock();
            }
            if (d->closing || m_stopping) {
                eraseDir(d);
                if (m_stopping && allIdle()) {
                    break;
                }
                continue;
            }
            if (!issue(*d)) {
                const DWORD e2 = GetLastError();
                const WatchId id = d->id;
                const stdfs::path root = d->root;
                eraseDir(d);
                lock.unlock();
                m_sink.onError(id, makeNativeError(win::win32(e2), "ReadDirectoryChangesW failed", pathToUtf8(root)));
            }
        }
        std::lock_guard lock(m_mutex);
        m_dirs.clear();
    }

    bool allIdle() const {
        for (const auto& [id, d] : m_dirs) {
            if (d->pending) {
                return false;
            }
        }
        return true;
    }

    void eraseDir(Dir* d) {
        for (auto it = m_dirs.begin(); it != m_dirs.end(); ++it) {
            if (it->second.get() == d) {
                m_dirs.erase(it);
                return;
            }
        }
    }

    WatchSink& m_sink;
    win::Handle m_port;
    std::mutex m_mutex;
    std::unordered_map<WatchId, std::unique_ptr<Dir>> m_dirs;
    bool m_stopping = false;
    std::thread m_thread;
};

} // namespace

Result<std::unique_ptr<NativeWatcher>> createNativeWatcher(WatchSink& sink) {
    HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1);
    if (port == nullptr) {
        return win::lastError("CreateIoCompletionPort failed");
    }
    return std::unique_ptr<NativeWatcher>(std::make_unique<WinWatcher>(sink, port));
}

} // namespace platformoryta::detail::backend
