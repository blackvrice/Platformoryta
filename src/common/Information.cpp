// Platform Information 모듈 — 캐시 · 이름 표. 운영체제 조회는 Backend (queryPlatformInfo 등).

#include <string>

#include <platformoryta/Config.hpp>
#include <platformoryta/Version.hpp>
#include <platformoryta/information/PlatformInfo.hpp>

#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::information {

std::string PlatformVersion::toString() const {
    std::string s = std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
    if (build != 0) {
        s += "." + std::to_string(build);
    }
    return s;
}

const PlatformInfo& platformInfo() {
    static const PlatformInfo info = [] {
        PlatformInfo i;
        i.os = compiledOperatingSystem();
        i.binaryArchitecture = compiledArchitecture();
        i.nativeArchitecture = i.binaryArchitecture;
        i.pointerBits = static_cast<u32>(sizeof(void*) * 8);
        i.is64BitOperatingSystem = i.pointerBits == 64;
        detail::backend::queryPlatformInfo(i);
        return i;
    }();
    return info;
}

const PlatformCapabilities& capabilities() {
    static const PlatformCapabilities caps = [] {
        PlatformCapabilities c;
        detail::backend::queryCapabilities(c);
        // 빌드에서 뺀 선택 모듈은 운영체제가 지원해도 꺼 둔다
        if (!PLATFORMORYTA_HAS_DIALOG) {
            c.set(Capability::NativeDialogs, false);
        }
        if (!PLATFORMORYTA_HAS_CLIPBOARD) {
            c.set(Capability::Clipboard, false);
        }
        if (!PLATFORMORYTA_HAS_INTEGRATION) {
            c.set(Capability::SystemIntegration, false);
            c.set(Capability::DesktopNotifications, false);
        }
        return c;
    }();
    return caps;
}

const RuntimeEnvironment& runtimeEnvironment() {
    static const RuntimeEnvironment env = [] {
        RuntimeEnvironment e;
        for (const char* name : {"CI", "GITHUB_ACTIONS", "GITLAB_CI", "BUILDKITE", "TF_BUILD", "JENKINS_URL", "TEAMCITY_VERSION"}) {
            if (auto v = detail::backend::getVariable(name); v && !v->empty() && *v != "false" && *v != "0") {
                e.continuousIntegration = true;
                break;
            }
        }
        detail::backend::queryRuntimeEnvironment(e);
        return e;
    }();
    return env;
}

const BuildInfo& buildInfo() noexcept {
    static const BuildInfo info = [] {
        BuildInfo b;
        b.sdkVersion = PLATFORMORYTA_VERSION_STRING;
        b.sdkGitCommit = PLATFORMORYTA_GIT_COMMIT;
        b.axiontelaVersion = PLATFORMORYTA_AXIONTELA_VERSION_STRING;
#if defined(__clang__) && defined(__apple_build_version__)
        b.compilerId = "AppleClang";
        b.compilerVersion = __clang_version__;
#elif defined(__clang__)
        b.compilerId = "Clang";
        b.compilerVersion = __clang_version__;
#elif defined(_MSC_VER)
        b.compilerId = "MSVC";
#define PLATFORMORYTA_STR2(x) #x
#define PLATFORMORYTA_STR(x) PLATFORMORYTA_STR2(x)
        b.compilerVersion = PLATFORMORYTA_STR(_MSC_FULL_VER);
#elif defined(__GNUC__)
        b.compilerId = "GNU";
        b.compilerVersion = __VERSION__;
#endif
        b.backend = detail::backend::backendName();
#if defined(NDEBUG)
        b.sdkDebugBuild = false;
#else
        b.sdkDebugBuild = true;
#endif
        b.sharedLibrary = PLATFORMORYTA_SHARED != 0;
        b.hasDialog = PLATFORMORYTA_HAS_DIALOG != 0;
        b.hasClipboard = PLATFORMORYTA_HAS_CLIPBOARD != 0;
        b.hasIntegration = PLATFORMORYTA_HAS_INTEGRATION != 0;
        return b;
    }();
    return info;
}

NativePlatform nativePlatform() noexcept {
    return {detail::backend::backendName(), detail::backend::apiFamily()};
}

SdkVersion sdkVersion() noexcept {
    return kSdkVersion;
}

std::string_view sdkVersionString() noexcept {
    return PLATFORMORYTA_VERSION_STRING;
}

Result<bool> isDebuggerAttached() {
    return detail::backend::debuggerAttached();
}

std::string_view operatingSystemName(OperatingSystem os) noexcept {
    switch (os) {
    case OperatingSystem::Windows: return "windows";
    case OperatingSystem::Linux: return "linux";
    case OperatingSystem::MacOS: return "macos";
    case OperatingSystem::Android: return "android";
    case OperatingSystem::IOS: return "ios";
    case OperatingSystem::FreeBSD: return "freebsd";
    case OperatingSystem::Unknown: break;
    }
    return "unknown";
}

std::string_view platformTypeName(PlatformType type) noexcept {
    switch (type) {
    case PlatformType::Desktop: return "desktop";
    case PlatformType::Server: return "server";
    case PlatformType::Mobile: return "mobile";
    case PlatformType::Embedded: return "embedded";
    case PlatformType::Unknown: break;
    }
    return "unknown";
}

std::string_view architectureName(Architecture arch) noexcept {
    switch (arch) {
    case Architecture::X86: return "x86";
    case Architecture::X64: return "x64";
    case Architecture::Arm32: return "arm32";
    case Architecture::Arm64: return "arm64";
    case Architecture::Unknown: break;
    }
    return "unknown";
}

std::string_view capabilityName(Capability c) noexcept {
    switch (c) {
    case Capability::SymbolicLinks: return "SymbolicLinks";
    case Capability::HardLinks: return "HardLinks";
    case Capability::FileLocking: return "FileLocking";
    case Capability::MemoryMappedFiles: return "MemoryMappedFiles";
    case Capability::FileSystemWatcher: return "FileSystemWatcher";
    case Capability::RecursiveFileSystemWatcher: return "RecursiveFileSystemWatcher";
    case Capability::ProcessPriority: return "ProcessPriority";
    case Capability::ProcessAffinity: return "ProcessAffinity";
    case Capability::ThreadNaming: return "ThreadNaming";
    case Capability::ThreadAffinity: return "ThreadAffinity";
    case Capability::ThreadPriority: return "ThreadPriority";
    case Capability::DynamicLibraries: return "DynamicLibraries";
    case Capability::HighResolutionSleep: return "HighResolutionSleep";
    case Capability::PowerStatus: return "PowerStatus";
    case Capability::SuspendResumeNotification: return "SuspendResumeNotification";
    case Capability::NativeDialogs: return "NativeDialogs";
    case Capability::Clipboard: return "Clipboard";
    case Capability::SystemIntegration: return "SystemIntegration";
    case Capability::DesktopNotifications: return "DesktopNotifications";
    case Capability::LongPaths: return "LongPaths";
    case Capability::Count: break;
    }
    return "Unknown";
}

} // namespace platformoryta::information
