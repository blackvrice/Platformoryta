#pragma once
// Backend 인터페이스 (내부). docs/BackendDevelopment.md
//
// 공통 코드 (src/common) 는 인자 검증 · 캐시 · Axiontela 연동 · 이벤트 큐 같은 운영체제와 무관한 일을 하고, 운영체제 호출은 아래
// detail::backend 함수로만 한다. 각 Backend (src/backends/<os>) 는 이 파일의 모든 함수를 정의해야 한다 — 빠지면 링크 오류로 드러난다.
// 지원하지 않는 기능은 PlatformErrorCode::Unsupported 를 돌려준다 (성공으로 꾸미지 않는다).
//
// Process · FileWatcher · PowerNotifier 처럼 운영체제 객체를 가진 타입은 Impl 구조체를 Backend 가 정의한다 (pImpl).

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <platformoryta/clipboard/Clipboard.hpp>
#include <platformoryta/dialog/Dialog.hpp>
#include <platformoryta/environment/Environment.hpp>
#include <platformoryta/error/PlatformError.hpp>
#include <platformoryta/filesystem/File.hpp>
#include <platformoryta/filesystem/FileSystem.hpp>
#include <platformoryta/filesystem/MemoryMappedFile.hpp>
#include <platformoryta/hardware/Hardware.hpp>
#include <platformoryta/information/PlatformInfo.hpp>
#include <platformoryta/integration/Integration.hpp>
#include <platformoryta/library/DynamicLibrary.hpp>
#include <platformoryta/path/SystemPath.hpp>
#include <platformoryta/power/Power.hpp>
#include <platformoryta/process/Process.hpp>
#include <platformoryta/thread/Thread.hpp>
#include <platformoryta/time/PlatformTime.hpp>
#include <platformoryta/watcher/FileWatcher.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

// --- error ------------------------------------------------------------------------------------------
std::string nativeMessage(NativeErrorCode native);  // Win32 · HRESULT (Windows), errno (모두), 그 밖 빈 문자열
NativeErrorCode lastErrorCode() noexcept;           // GetLastError · errno

// --- information --------------------------------------------------------------------------------------
std::string_view backendName() noexcept;
std::string_view apiFamily() noexcept;
void queryPlatformInfo(information::PlatformInfo& info);
void queryRuntimeEnvironment(information::RuntimeEnvironment& env);
void queryCapabilities(information::PlatformCapabilities& caps);
Result<bool> debuggerAttached();

// --- hardware -----------------------------------------------------------------------------------------
// Axiontela 가 채운 cpu 에 캐시 계층 · 소켓 수 · ARM SIMD 를 더한다 (x86 SIMD 는 공통 코드의 CPUID)
void queryCpuDetails(hardware::CpuInfo& cpu);
// 물리 메모리는 Axiontela 가 채운다. 가상 메모리 (커밋 한도) 를 더한다
Result<void> queryVirtualMemory(hardware::MemoryInfo& mem);
u64 queryPageSize() noexcept;
u64 queryAllocationGranularity() noexcept;

// --- filesystem ---------------------------------------------------------------------------------------
Result<std::vector<filesystem::VolumeInfo>> listVolumes(bool includeVirtual);
Result<filesystem::VolumeInfo> queryVolume(const std::filesystem::path& path);
Result<filesystem::FileInfo> queryFileInfo(const std::filesystem::path& path, filesystem::FollowSymlinks follow);
Result<void> setReadOnly(const std::filesystem::path& path, bool readOnly);
Result<void> setHidden(const std::filesystem::path& path, bool hidden);
Result<void> createSymbolicLink(const std::filesystem::path& target, const std::filesystem::path& link, bool directory);
Result<filesystem::FileSystemCapabilities> queryCapabilities(const std::filesystem::path& path);
std::filesystem::path toNativeLongPath(const std::filesystem::path& path);
usize maxPathLength() noexcept;
bool isHiddenName(const std::filesystem::path& path, const std::filesystem::directory_entry* entry) noexcept;

using filesystem::NativeFileHandle;
Result<NativeFileHandle> fileOpen(const std::filesystem::path& path, const filesystem::FileOpenOptions& options);
void fileClose(NativeFileHandle handle) noexcept;
Result<usize> fileRead(NativeFileHandle handle, std::span<std::byte> buffer);
Result<usize> fileWrite(NativeFileHandle handle, std::span<const std::byte> data);
Result<usize> fileReadAt(NativeFileHandle handle, u64 offset, std::span<std::byte> buffer);
Result<usize> fileWriteAt(NativeFileHandle handle, u64 offset, std::span<const std::byte> data);
Result<u64> fileSeek(NativeFileHandle handle, i64 offset, filesystem::SeekOrigin origin);
Result<u64> fileSize(NativeFileHandle handle);
Result<void> fileResize(NativeFileHandle handle, u64 size);
Result<void> fileFlush(NativeFileHandle handle);
Result<filesystem::FileInfo> fileInfo(NativeFileHandle handle, const std::filesystem::path& path);
// wait=false 이고 잠겨 있으면 false
Result<bool> fileLock(NativeFileHandle handle, filesystem::LockMode mode, u64 offset, u64 length, bool wait);
Result<void> fileUnlock(NativeFileHandle handle, u64 offset, u64 length);

struct MappedRegion {
    void* base = nullptr;
    usize size = 0;
};
Result<MappedRegion> mapFile(NativeFileHandle handle, filesystem::MapAccess access, u64 alignedOffset, usize length);
void unmapFile(MappedRegion region) noexcept;
Result<void> flushMapping(void* address, usize length);
Result<void> adviseMapping(void* address, usize length, filesystem::MapAdvice advice);

// --- watcher ------------------------------------------------------------------------------------------
// Backend 가 이벤트를 넘기는 곳 (공통 코드의 큐 · 중복 완화 · 필터). Backend 스레드에서 불린다
class WatchSink {
public:
    virtual ~WatchSink() = default;
    virtual void onChange(watcher::WatchId id, watcher::FileChangeKind kind, const std::filesystem::path& path,
                          const std::filesystem::path& oldPath, std::optional<bool> isDirectory) = 0;
    virtual void onOverflow(watcher::WatchId id) = 0;
    virtual void onError(watcher::WatchId id, PlatformError error) = 0;
};
class NativeWatcher {
public:
    virtual ~NativeWatcher() = default;
    // path 는 절대 경로 (공통 코드가 확인). 파일이면 부모 디렉터리를 보고 그 파일만 넘긴다
    virtual Result<void> add(watcher::WatchId id, const std::filesystem::path& path, bool recursive) = 0;
    virtual Result<void> remove(watcher::WatchId id) = 0;
    // 모든 Backend 스레드를 멈추고 기다린다. 이 뒤로는 sink 를 부르지 않는다
    virtual void stop() noexcept = 0;
};
Result<std::unique_ptr<NativeWatcher>> createNativeWatcher(WatchSink& sink);

// --- process ------------------------------------------------------------------------------------------
// Process::Impl 과 Process 의 멤버 함수, spawn 은 Backend 가 정의한다.
struct SpawnRequest {
    std::filesystem::path executable; // 이미 찾은 전체 경로
    std::vector<std::string> arguments; // argv[1..]
    std::optional<std::vector<std::pair<std::string, std::string>>> environment; // nullopt = 부모 환경 그대로
    std::filesystem::path workingDirectory;
    process::StreamMode stdinMode = process::StreamMode::Inherit;
    process::StreamMode stdoutMode = process::StreamMode::Inherit;
    process::StreamMode stderrMode = process::StreamMode::Inherit;
    bool mergeErrorIntoOutput = false;
    usize maxOutputBytes = process::kDefaultMaxOutputBytes;
    std::optional<process::ProcessPriority> priority;
    std::optional<u64> affinity;
    bool hideConsoleWindow = true;
};
Result<process::Process> spawnProcess(const SpawnRequest& request);
std::string_view pathListSeparator() noexcept;           // ";" · ":"
std::vector<std::string> executableExtensions();         // Windows PATHEXT (소문자, 점 포함), POSIX 빈 목록
bool isExecutableFile(const std::filesystem::path& path) noexcept;
process::ProcessId currentProcessId() noexcept;
Result<process::ProcessInfo> currentProcessInfo();
Result<process::ProcessPriority> currentProcessPriority();
Result<void> setCurrentProcessPriority(process::ProcessPriority priority);
Result<u64> currentProcessAffinity();
Result<void> setCurrentProcessAffinity(u64 mask);
Result<process::ProcessMemoryUsage> processMemory(process::ProcessId pid); // pid 0 = 현재
Result<process::ProcessCpuTimes> processCpuTimes(process::ProcessId pid);  // pid 0 = 현재

// --- thread -------------------------------------------------------------------------------------------
Result<thread::ThreadPriority> currentThreadPriority();
Result<u64> currentThreadAffinity();
Result<thread::NativeThreadHandle> openCurrentThread();
void closeThread(thread::NativeThreadHandle handle) noexcept;
Result<void> setThreadPriority(thread::NativeThreadHandle handle, thread::ThreadPriority priority);
Result<thread::ThreadPriority> threadPriority(thread::NativeThreadHandle handle);
Result<void> setThreadAffinity(thread::NativeThreadHandle handle, u64 mask);
Result<u64> threadAffinity(thread::NativeThreadHandle handle);
Result<void> setThreadName(thread::NativeThreadHandle handle, std::string_view name);
Result<std::string> threadName(thread::NativeThreadHandle handle);

// --- path ---------------------------------------------------------------------------------------------
Result<std::filesystem::path> standardDirectory(path::StandardDirectory which);

// --- environment --------------------------------------------------------------------------------------
std::optional<std::string> getVariable(std::string_view name);
Result<void> setVariable(std::string_view name, std::string_view value);
Result<void> removeVariable(std::string_view name);
Result<std::vector<environment::EnvironmentVariable>> listVariables();
Result<std::vector<std::string>> commandLineArguments();
Result<std::string> hostName();
Result<std::string> userName();
Result<environment::LocaleInfo> locale();
Result<environment::TimeZoneInfo> timeZone();

// --- library ------------------------------------------------------------------------------------------
Result<void*> libraryLoad(const std::filesystem::path& path, const library::LibraryLoadOptions& options);
Result<void*> librarySymbol(void* handle, const std::string& name);
void libraryUnload(void* handle) noexcept;
std::filesystem::path libraryPath(void* handle, const std::filesystem::path& requested);
std::string_view libraryPrefix() noexcept;
std::string_view libraryExtension() noexcept;

// --- time ---------------------------------------------------------------------------------------------
u64 nativeTicks() noexcept;
u64 nativeFrequency() noexcept;
Result<time::TimeResolution> timeResolution();
Result<std::chrono::nanoseconds> systemUptime();
void sleepFor(std::chrono::nanoseconds duration) noexcept;
void sleepUntilSystem(time::SystemClock::time_point deadline) noexcept;

// --- power --------------------------------------------------------------------------------------------
Result<power::PowerStatus> powerStatus();
power::PowerCapabilities powerCapabilities() noexcept;
Result<std::unique_ptr<power::PowerNotifier::Impl>> createPowerNotifier(std::function<void(power::PowerEvent)> callback);
void destroyPowerNotifier(power::PowerNotifier::Impl* impl) noexcept;

// --- dialog (선택) --------------------------------------------------------------------------------------
Result<void> dialogAvailability();
enum class FileDialogKind : u8 { Open, OpenMultiple, Save, Directory };
// 취소 = 빈 목록
Result<std::vector<std::filesystem::path>> fileDialog(FileDialogKind kind, const dialog::FileDialogOptions& options);
Result<dialog::MessageResponse> messageDialog(const dialog::MessageDialogOptions& options);

// --- clipboard (선택) -----------------------------------------------------------------------------------
Result<void> clipboardAvailability();
Result<std::vector<std::string>> clipboardFormats();
Result<std::optional<std::string>> clipboardText();
Result<void> clipboardSetText(std::string_view utf8);
Result<std::optional<std::vector<std::byte>>> clipboardData(std::string_view format);
Result<void> clipboardSetData(std::string_view format, std::span<const std::byte> bytes);
Result<void> clipboardClear();

// --- integration (선택) ---------------------------------------------------------------------------------
Result<void> integrationAvailability();
Result<void> openUrl(std::string_view url);                 // 공통 코드가 scheme 을 검사한 뒤
Result<void> openFile(const std::filesystem::path& file, bool allowExecutable);
Result<void> openDirectory(const std::filesystem::path& directory);
Result<void> revealInFileManager(const std::filesystem::path& item);
Result<void> openTerminal(const std::filesystem::path& workingDirectory);
Result<void> showNotification(const integration::Notification& notification);

} // namespace platformoryta::detail::backend
