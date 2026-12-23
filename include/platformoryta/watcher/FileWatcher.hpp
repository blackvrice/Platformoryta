#pragma once
// 파일 시스템 변경 감시 (File System Watcher 모듈). docs/API.md "watcher"
//
//   using namespace platformoryta::watcher;
//   auto w = FileWatcher::create();
//   auto id = w->add(projectDir, {.recursive = true, .kinds = kindMask(FileChangeKind::Modified, FileChangeKind::Created)});
//   while (running) {
//       auto events = w->wait(std::chrono::milliseconds(500));      // 이벤트가 오거나 시간이 지나면 돌아온다
//       for (const auto& e : *events) {
//           if (e.kind == FileChangeKind::Overflow) rescan(e.watchRoot);  // 이벤트 손실 — 다시 훑어야 한다
//       }
//   }
//   // 또는 비동기 콜백: FileWatcher::create({.callback = [](std::span<const FileChangeEvent> batch) { ... }})
//
// Backend: Windows ReadDirectoryChangesW (IOCP 스레드 하나), Linux inotify (poll 스레드 하나, 재귀는 하위 디렉터리마다 watch),
//          macOS FSEvents (파일 단위 이벤트, 전용 dispatch 큐).
// 이벤트 중복 완화: 같은 경로 · 같은 종류의 이벤트가 coalesceWindow 안에 다시 오면 하나로 합친다. Created 직후의 Modified 도 합친다.
// 이벤트 손실: 운영체제 버퍼 넘침 (Windows 버퍼 초과, IN_Q_OVERFLOW, kFSEventStreamEventFlagMustScanSubDirs) 이나
//   maxQueuedEvents 초과 시 Overflow 이벤트 하나를 넣는다 — 받은 쪽은 해당 경로를 다시 훑어야 한다.
// 감시 중인 루트가 지워지면 Deleted (루트) 다음 Error 이벤트가 오고 그 watch 는 멈춘다.
// 종료: stop() 또는 소멸자가 Backend 스레드와 콜백 스레드를 멈추고 기다린다. 콜백 안에서 stop/소멸을 부르면 안 된다 (교착) —
//   콜백 안에서는 requestStop() 을 쓴다.
// 스레드 안전: add/remove/poll/wait/stop 을 여러 스레드에서 동시에 불러도 된다. 콜백은 전용 스레드 하나에서 차례로 불린다.

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::watcher {

enum class FileChangeKind : u8 { Created, Modified, Deleted, Renamed, Overflow, Error };

using WatchId = u64;

struct FileChangeEvent {
    FileChangeKind kind = FileChangeKind::Modified;
    std::filesystem::path path;      // 바뀐 항목의 전체 경로 (Overflow 는 감시 루트)
    std::filesystem::path oldPath;   // Renamed 의 이전 경로 (짝을 찾지 못하면 비어 있다 — 그때 Created/Deleted 로 온다)
    std::filesystem::path watchRoot; // 이 이벤트를 만든 감시 루트
    WatchId watchId = 0;
    std::optional<bool> isDirectory; // 운영체제가 알려 줄 때만
    PlatformError error;             // kind == Error 일 때
    u64 sequence = 0;                // 이 FileWatcher 안에서 늘어나는 번호
    std::chrono::steady_clock::time_point time{};
};

// kinds 필터 비트
[[nodiscard]] constexpr u32 kindBit(FileChangeKind k) noexcept { return 1u << static_cast<u32>(k); }
template <class... K>
[[nodiscard]] constexpr u32 kindMask(K... kinds) noexcept {
    return (kindBit(kinds) | ... | 0u) | kindBit(FileChangeKind::Overflow) | kindBit(FileChangeKind::Error);
}
inline constexpr u32 kAllKinds = 0x3Fu; // Overflow · Error 는 필터와 무관하게 항상 전달된다

struct WatchOptions {
    bool recursive = true;
    u32 kinds = kAllKinds;
    // 경로 필터: false 를 돌려주면 그 이벤트를 버린다 (Backend 스레드에서 불린다 — 빠르고 스레드 안전해야 한다)
    std::function<bool(const std::filesystem::path&)> filter;
};

struct WatcherOptions {
    std::chrono::milliseconds coalesceWindow{50};
    usize maxQueuedEvents = 65536;
    // 있으면 이벤트를 큐에 쌓지 않고 콜백 스레드에서 묶음으로 전달한다 (poll/wait 는 빈 결과)
    std::function<void(std::span<const FileChangeEvent>)> callback;
};

class FileWatcher {
public:
    FileWatcher(const FileWatcher&) = delete;
    FileWatcher& operator=(const FileWatcher&) = delete;
    PLATFORMORYTA_API FileWatcher(FileWatcher&& other) noexcept;
    PLATFORMORYTA_API FileWatcher& operator=(FileWatcher&& other) noexcept;
    PLATFORMORYTA_API ~FileWatcher();

    [[nodiscard]] PLATFORMORYTA_API static Result<FileWatcher> create(WatcherOptions options = {});

    // 디렉터리 (또는 파일 — 그 파일만 감시) 를 더한다. 없는 경로는 NotFound
    [[nodiscard]] PLATFORMORYTA_API Result<WatchId> add(const std::filesystem::path& path, WatchOptions options = {});
    [[nodiscard]] PLATFORMORYTA_API Result<void> remove(WatchId id);

    // 기다리지 않고 쌓인 이벤트를 가져간다
    [[nodiscard]] PLATFORMORYTA_API std::vector<FileChangeEvent> poll(usize maxEvents = static_cast<usize>(-1));
    // 이벤트가 하나 이상 오거나 timeout 이 지나거나 stop 될 때까지 기다린다. 멈춘 뒤에는 InvalidHandle
    [[nodiscard]] PLATFORMORYTA_API Result<std::vector<FileChangeEvent>> wait(std::chrono::milliseconds timeout);

    PLATFORMORYTA_API void stop() noexcept;        // 멈추고 기다린다 (콜백 안에서 부르지 않는다)
    PLATFORMORYTA_API void requestStop() noexcept; // 멈추라고만 알린다 (어디서나)
    [[nodiscard]] PLATFORMORYTA_API bool running() const noexcept;

    struct Impl;

private:
    explicit FileWatcher(std::unique_ptr<Impl> impl) noexcept;
    std::unique_ptr<Impl> m_impl;
};

[[nodiscard]] PLATFORMORYTA_API std::string_view fileChangeKindName(FileChangeKind kind) noexcept;

} // namespace platformoryta::watcher
