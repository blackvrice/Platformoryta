#pragma once
// 플랫폼 정보 (Platform Information 모듈). docs/API.md "information"
//
//   using namespace platformoryta::information;
//   const PlatformInfo& info = platformInfo();                 // 처음 한 번 조회하고 캐시한다
//   std::println("{} {} ({})", info.name, info.version.toString(), architectureName(info.nativeArchitecture));
//   if (capabilities().has(Capability::FileSystemWatcher)) { ... }
//   if (runtimeEnvironment().container.value_or(false)) { ... }
//
// 캐시 정책: platformInfo · capabilities · runtimeEnvironment · buildInfo 는 프로세스 수명 동안 바뀌지 않는 값이라 첫 호출에서
// 한 번 조회하고 캐시한다 (스레드 안전한 지역 static). 바뀔 수 있는 값 (isDebuggerAttached) 은 매번 조회한다.
// 알 수 없는 값: 문자열은 빈 문자열, 숫자는 0, 판별 불가능한 여부는 std::nullopt — 추정하지 않는다.
// 스레드 안전: 모든 함수가 재진입 가능하고 동시에 불러도 된다. 반환된 참조는 프로세스 끝까지 유효하다.

#include <optional>
#include <string>
#include <string_view>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::information {

enum class OperatingSystem : u8 { Unknown, Windows, Linux, MacOS, Android, IOS, FreeBSD };
enum class PlatformType : u8 { Unknown, Desktop, Server, Mobile, Embedded };
enum class Architecture : u8 { Unknown, X86, X64, Arm32, Arm64 };

struct PlatformVersion {
    u32 major = 0;
    u32 minor = 0;
    u32 patch = 0;
    u32 build = 0; // Windows 빌드 번호 등. 없으면 0

    [[nodiscard]] PLATFORMORYTA_API std::string toString() const; // "10.0.26100" · "24.4.0" (build 가 0 이면 생략)
    friend constexpr auto operator<=>(const PlatformVersion&, const PlatformVersion&) = default;
};

struct KernelVersion {
    std::string name;    // "Windows NT" · "Linux" · "Darwin"
    std::string release; // "10.0.26100" · "6.8.0-45-generic" · "24.1.0"
    std::string version; // uname -v (Windows: 빈 문자열)
};

// 이 운영체제 Backend 의 원시 식별 (진단 · 로그용)
struct NativePlatform {
    std::string_view backend;   // "windows" · "linux" · "macos"
    std::string_view apiFamily; // "Win32" · "POSIX/Linux" · "POSIX/Darwin"
};

struct PlatformInfo {
    OperatingSystem os = OperatingSystem::Unknown;
    PlatformType type = PlatformType::Unknown;
    std::string name;            // "Windows 11 Pro" · "Ubuntu 24.04.1 LTS" · "macOS 15.1"
    std::string distributionId;  // Linux /etc/os-release ID ("ubuntu"), 그 밖 빈 문자열
    PlatformVersion version;     // 운영체제 제품 버전 (Windows 10.0.x, macOS 15.1, Linux = 배포판 VERSION_ID)
    KernelVersion kernel;
    std::string buildNumber;     // Windows "26100.2454" · macOS "24B83" · Linux 빈 문자열
    Architecture binaryArchitecture = Architecture::Unknown; // 이 바이너리가 컴파일된 대상 (컴파일 시점)
    Architecture nativeArchitecture = Architecture::Unknown; // 운영체제 · 하드웨어의 실제 아키텍처 (실행 시점)
    u32 pointerBits = 0;         // 이 바이너리의 포인터 크기 (32 · 64)
    bool is64BitOperatingSystem = false;
    bool emulated = false;       // 다른 아키텍처를 에뮬레이션 중 (WOW64, Windows on ARM x64 에뮬레이션, Rosetta 2)
};

// 운영체제 · 이 빌드가 제공하는 기능. 플래그는 "API 가 구현되어 있고 운영체제가 지원한다" 이다 — 지금 쓸 수 있는지는
// (headless 세션 등) 해당 모듈의 availability 함수로 본다.
enum class Capability : u32 {
    SymbolicLinks = 0,
    HardLinks,
    FileLocking,
    MemoryMappedFiles,
    FileSystemWatcher,
    RecursiveFileSystemWatcher,
    ProcessPriority,
    ProcessAffinity,
    ThreadNaming,
    ThreadAffinity,
    ThreadPriority,
    DynamicLibraries,
    HighResolutionSleep,
    PowerStatus,
    SuspendResumeNotification,
    NativeDialogs,
    Clipboard,
    SystemIntegration,
    DesktopNotifications,
    LongPaths,
    Count
};

struct PlatformCapabilities {
    u64 bits = 0;
    [[nodiscard]] constexpr bool has(Capability c) const noexcept { return (bits >> static_cast<u32>(c)) & 1u; }
    constexpr void set(Capability c, bool on = true) noexcept {
        const u64 m = u64{1} << static_cast<u32>(c);
        bits = on ? (bits | m) : (bits & ~m);
    }
};

struct RuntimeEnvironment {
    std::optional<bool> virtualMachine;  // CPUID hypervisor 비트 · DMI · sysctl (판별 불가면 nullopt)
    std::string hypervisorVendor;        // "Microsoft Hv" · "KVMKVMKVM" · "VMwareVMware" … (모르면 빈 문자열)
    std::optional<bool> container;       // Docker · Podman · LXC · Kubernetes (Linux 만 판별, 그 밖 nullopt)
    std::string containerKind;           // "docker" · "podman" · "lxc" · "kubernetes"
    std::optional<bool> wsl;             // Windows Subsystem for Linux 안에서 실행 중 (Linux 만)
    bool interactiveSession = false;     // 표준 입력이 터미널 (콘솔)
    bool graphicalSession = false;       // 데스크톱 세션이 있다 (Windows 대화형 Window Station, X11/Wayland 표시, macOS Aqua)
    bool continuousIntegration = false;  // CI 환경 변수 (CI · GITHUB_ACTIONS 등)
    std::string desktopEnvironment;      // Linux XDG_CURRENT_DESKTOP ("GNOME") · 그 밖 빈 문자열
    std::string sessionType;             // "x11" · "wayland" · "tty" · "windows" · "aqua" · 빈 문자열
};

struct BuildInfo {
    std::string_view sdkVersion;       // "0.1.0"
    std::string_view sdkGitCommit;
    std::string_view axiontelaVersion; // 빌드 때 연결된 Axiontela
    std::string_view compilerId;       // "MSVC" · "GNU" · "Clang" · "AppleClang"
    std::string_view compilerVersion;
    std::string_view backend;          // "windows" · "linux" · "macos"
    bool sdkDebugBuild = false;        // Platformoryta 라이브러리가 Debug (NDEBUG 없음) 로 빌드되었는가
    bool sharedLibrary = false;
    bool hasDialog = false;
    bool hasClipboard = false;
    bool hasIntegration = false;
};

struct SdkVersion {
    int major;
    int minor;
    int patch;
};
inline constexpr SdkVersion kSdkVersion{PLATFORMORYTA_VERSION_MAJOR, PLATFORMORYTA_VERSION_MINOR,
                                        PLATFORMORYTA_VERSION_PATCH};
// 헤더를 컴파일한 쪽 (호출자) 의 빌드 구성 — 라이브러리 쪽은 BuildInfo::sdkDebugBuild
inline constexpr bool kCallerDebugBuild =
#if defined(NDEBUG)
    false;
#else
    true;
#endif

[[nodiscard]] PLATFORMORYTA_API const PlatformInfo& platformInfo();
[[nodiscard]] PLATFORMORYTA_API const PlatformCapabilities& capabilities();
[[nodiscard]] PLATFORMORYTA_API const RuntimeEnvironment& runtimeEnvironment();
[[nodiscard]] PLATFORMORYTA_API const BuildInfo& buildInfo() noexcept;
[[nodiscard]] PLATFORMORYTA_API NativePlatform nativePlatform() noexcept;
// 실행 시점의 SDK 버전 (동적 라이브러리면 헤더의 kSdkVersion 과 다를 수 있다)
[[nodiscard]] PLATFORMORYTA_API SdkVersion sdkVersion() noexcept;
[[nodiscard]] PLATFORMORYTA_API std::string_view sdkVersionString() noexcept;
// 디버거가 붙어 있는가 (매번 조회). Windows IsDebuggerPresent, Linux /proc/self/status TracerPid, macOS sysctl P_TRACED
[[nodiscard]] PLATFORMORYTA_API Result<bool> isDebuggerAttached();

[[nodiscard]] PLATFORMORYTA_API std::string_view operatingSystemName(OperatingSystem os) noexcept; // "windows" …
[[nodiscard]] PLATFORMORYTA_API std::string_view platformTypeName(PlatformType type) noexcept;     // "desktop" …
[[nodiscard]] PLATFORMORYTA_API std::string_view architectureName(Architecture arch) noexcept;     // "x64" · "arm64" …
[[nodiscard]] PLATFORMORYTA_API std::string_view capabilityName(Capability c) noexcept;

// 컴파일 시점 대상 (이 헤더를 컴파일한 쪽). 선언은 하나이고 값만 다르다 — policy-allow: os-detect (tools/check_policy.cmake)
[[nodiscard]] constexpr OperatingSystem compiledOperatingSystem() noexcept {
#if defined(_WIN32)
    return OperatingSystem::Windows;
#elif defined(__ANDROID__)
    return OperatingSystem::Android;
#elif defined(__APPLE__)
#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
    return OperatingSystem::IOS;
#else
    return OperatingSystem::MacOS;
#endif
#elif defined(__linux__)
    return OperatingSystem::Linux;
#elif defined(__FreeBSD__)
    return OperatingSystem::FreeBSD;
#else
    return OperatingSystem::Unknown;
#endif
}

[[nodiscard]] constexpr Architecture compiledArchitecture() noexcept {
#if defined(_M_X64) || defined(__x86_64__)
    return Architecture::X64;
#elif defined(_M_ARM64) || defined(__aarch64__)
    return Architecture::Arm64;
#elif defined(_M_IX86) || defined(__i386__)
    return Architecture::X86;
#elif defined(_M_ARM) || defined(__arm__)
    return Architecture::Arm32;
#else
    return Architecture::Unknown;
#endif
}

} // namespace platformoryta::information
