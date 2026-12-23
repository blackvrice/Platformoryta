// macOS Backend — 플랫폼 정보 (sysctl kern.osproductversion · kern.osversion · uname · sysctl.proc_translated).

#include <cstring>
#include <string>

#include <sys/sysctl.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <CoreFoundation/CoreFoundation.h>

#include "MacCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE {

namespace detail::posix {
// sysctl 문자열 (없으면 빈 문자열)
std::string sysctlString(const char* name) {
    usize size = 0;
    if (::sysctlbyname(name, nullptr, &size, nullptr, 0) != 0 || size == 0) {
        return {};
    }
    std::string s(size, '\0');
    if (::sysctlbyname(name, s.data(), &size, nullptr, 0) != 0) {
        return {};
    }
    while (!s.empty() && s.back() == '\0') {
        s.pop_back();
    }
    return s;
}

template <class T>
std::optional<T> sysctlValue(const char* name) {
    T v{};
    usize size = sizeof(v);
    if (::sysctlbyname(name, &v, &size, nullptr, 0) != 0 || size != sizeof(v)) {
        return std::nullopt;
    }
    return v;
}
template std::optional<i32> sysctlValue<i32>(const char*);
template std::optional<i64> sysctlValue<i64>(const char*);
template std::optional<u64> sysctlValue<u64>(const char*);

std::string appleLocaleIdentifier() {
    CFLocaleRef loc = CFLocaleCopyCurrent();
    if (loc == nullptr) {
        return {};
    }
    std::string out;
    if (CFStringRef id = CFLocaleGetIdentifier(loc)) {
        char buf[128] = {};
        if (CFStringGetCString(id, buf, sizeof(buf), kCFStringEncodingUTF8)) {
            out = buf; // "ko_KR" · "en_US@rg=krzzzz"
            if (const auto at = out.find('@'); at != std::string::npos) {
                out.resize(at);
            }
        }
    }
    CFRelease(loc);
    return out;
}
} // namespace detail::posix

namespace detail::backend {

using namespace information;

std::string_view backendName() noexcept {
    return "macos";
}

std::string_view apiFamily() noexcept {
    return "POSIX/Darwin";
}

void queryPlatformInfo(PlatformInfo& info) {
    info.type = PlatformType::Desktop;
    utsname u{};
    if (::uname(&u) == 0) {
        info.kernel.name = u.sysname;
        info.kernel.release = u.release;
        info.kernel.version = u.version;
    }
    const std::string product = posix::sysctlString("kern.osproductversion"); // "15.1.1"
    const auto parts = split(product, '.');
    u32* fields[] = {&info.version.major, &info.version.minor, &info.version.patch};
    for (usize i = 0; i < parts.size() && i < 3; ++i) {
        *fields[i] = parseNumber<u32>(parts[i]).value_or(0);
    }
    info.buildNumber = posix::sysctlString("kern.osversion"); // "24B83"
    info.name = product.empty() ? std::string("macOS") : "macOS " + product;
    // Rosetta 2: x86_64 바이너리가 Apple Silicon 에서 번역 실행 중이면 sysctl.proc_translated = 1
    const bool translated = posix::sysctlValue<i32>("sysctl.proc_translated").value_or(0) == 1;
    const bool arm64Hardware = posix::sysctlValue<i32>("hw.optional.arm64").value_or(0) == 1;
    info.nativeArchitecture = arm64Hardware ? Architecture::Arm64 : Architecture::X64;
    info.emulated = translated;
    info.is64BitOperatingSystem = true;
}

void queryRuntimeEnvironment(RuntimeEnvironment& env) {
    // kern.hv_vmm_present: 가상 머신 안에서 실행 중 (macOS 11+). 없으면 모른다
    if (auto vmm = posix::sysctlValue<i32>("kern.hv_vmm_present")) {
        env.virtualMachine = *vmm != 0;
    }
    env.interactiveSession = ::isatty(STDIN_FILENO) != 0;
    // Aqua 세션: 콘솔 (로그인 창) 사용자가 이 프로세스의 사용자이고 SSH 로 들어온 세션이 아니다
    struct stat console{};
    const bool consoleUser = ::stat("/dev/console", &console) == 0 && console.st_uid == ::getuid();
    env.graphicalSession = consoleUser && ::getenv("SSH_CONNECTION") == nullptr;
    env.sessionType = env.graphicalSession ? "aqua" : (env.interactiveSession ? "tty" : "");
}

void queryCapabilities(PlatformCapabilities& c) {
    using enum Capability;
    for (Capability cap : {SymbolicLinks, HardLinks, FileLocking, MemoryMappedFiles, FileSystemWatcher,
                           RecursiveFileSystemWatcher, ProcessPriority, ThreadNaming, ThreadPriority, DynamicLibraries,
                           HighResolutionSleep, PowerStatus, SuspendResumeNotification, NativeDialogs, Clipboard,
                           SystemIntegration, DesktopNotifications, LongPaths}) {
        c.set(cap);
    }
    // macOS 는 CPU affinity 를 설정하는 API 가 없다 (thread_policy 의 affinity tag 는 힌트일 뿐이고 Apple Silicon 에서는 무시된다)
    c.set(ProcessAffinity, false);
    c.set(ThreadAffinity, false);
}

Result<bool> debuggerAttached() {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, ::getpid()};
    kinfo_proc info{};
    usize size = sizeof(info);
    if (::sysctl(mib, 4, &info, &size, nullptr, 0) != 0) {
        return posix::lastError("sysctl(KERN_PROC_PID) failed");
    }
    return (info.kp_proc.p_flag & P_TRACED) != 0;
}

} // namespace detail::backend

} // namespace platformoryta
