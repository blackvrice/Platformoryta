// Linux Backend — 플랫폼 정보 (/etc/os-release · uname · CPUID · cgroup · /proc).

#include <cstring>

#include <sys/utsname.h>
#include <unistd.h>

#if defined(__x86_64__) || defined(__i386__)
#include <cpuid.h>
#endif

#include "../posix/PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace information;

namespace {

// os-release 값: 따옴표 · 역슬래시 이스케이프 제거
std::string unquote(std::string_view v) {
    v = trim(v);
    if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front()) {
        v = v.substr(1, v.size() - 2);
    }
    std::string out;
    for (usize i = 0; i < v.size(); ++i) {
        if (v[i] == '\\' && i + 1 < v.size()) {
            ++i;
        }
        out.push_back(v[i]);
    }
    return out;
}

std::string osReleaseValue(const std::string& content, std::string_view key) {
    for (auto line : split(content, '\n')) {
        line = trim(line);
        if (line.size() > key.size() && line.starts_with(key) && line[key.size()] == '=') {
            return unquote(line.substr(key.size() + 1));
        }
    }
    return {};
}

Architecture fromMachine(std::string_view m) noexcept {
    if (m == "x86_64" || m == "amd64") return Architecture::X64;
    if (m == "aarch64" || m == "arm64" || m == "aarch64_be") return Architecture::Arm64;
    if (m == "i386" || m == "i486" || m == "i586" || m == "i686") return Architecture::X86;
    if (m.starts_with("armv") || m == "arm") return Architecture::Arm32;
    return Architecture::Unknown;
}

} // namespace

std::string_view backendName() noexcept {
    return "linux";
}

std::string_view apiFamily() noexcept {
    return "POSIX/Linux";
}

void queryPlatformInfo(PlatformInfo& info) {
    utsname u{};
    if (::uname(&u) == 0) {
        info.kernel.name = u.sysname;
        info.kernel.release = u.release;
        info.kernel.version = u.version;
        // 32 비트 사용자 공간이 64 비트 커널에서 돌면 uname 은 커널 아키텍처를 준다 (personality 로 바꾸지 않았다면)
        if (auto a = fromMachine(u.machine); a != Architecture::Unknown) {
            info.nativeArchitecture = a;
        }
    }
    info.is64BitOperatingSystem = info.nativeArchitecture == Architecture::X64 || info.nativeArchitecture == Architecture::Arm64;
    // 같은 계열의 32 비트 바이너리가 64 비트 커널에서 도는 것은 에뮬레이션이 아니다 (x86 on x64 · arm32 on arm64 는 하드웨어 실행)
    const auto family = [](Architecture a) { return a == Architecture::X86 || a == Architecture::X64 ? 1 : a == Architecture::Arm32 || a == Architecture::Arm64 ? 2 : 0; };
    info.emulated = info.nativeArchitecture != Architecture::Unknown && family(info.nativeArchitecture) != family(info.binaryArchitecture);

    auto content = posix::readSmallFile("/etc/os-release");
    if (!content) {
        content = posix::readSmallFile("/usr/lib/os-release");
    }
    if (content) {
        info.name = osReleaseValue(*content, "PRETTY_NAME");
        if (info.name.empty()) {
            info.name = osReleaseValue(*content, "NAME");
        }
        info.distributionId = osReleaseValue(*content, "ID");
        const std::string versionId = osReleaseValue(*content, "VERSION_ID"); // split 은 뷰를 돌려준다 — 원본이 살아 있어야 한다
        const auto ver = split(versionId, '.');
        u32* parts[] = {&info.version.major, &info.version.minor, &info.version.patch};
        for (usize i = 0; i < ver.size() && i < 3; ++i) {
            if (auto n = parseNumber<u32>(ver[i])) {
                *parts[i] = *n;
            }
        }
        const std::string variant = toLower(osReleaseValue(*content, "VARIANT_ID"));
        if (variant.find("server") != std::string::npos) {
            info.type = PlatformType::Server;
        } else if (variant.find("workstation") != std::string::npos || variant.find("desktop") != std::string::npos) {
            info.type = PlatformType::Desktop;
        }
    }
    if (info.name.empty()) {
        info.name = "Linux";
    }
    if (info.type == PlatformType::Unknown) {
        // os-release 에 구분이 없으면 섀시 종류 (DMI) 로 본다. 1=Other 2=Unknown 등은 모른다로 둔다
        if (auto chassis = posix::readTrimmed("/sys/class/dmi/id/chassis_type")) {
            if (auto n = parseNumber<u32>(*chassis)) {
                switch (*n) {
                case 3: case 4: case 5: case 6: case 7: case 8: case 9: case 10: case 13: case 14: case 15: case 16:
                case 30: case 31: case 32: case 35: case 36:
                    info.type = PlatformType::Desktop;
                    break;
                case 17: case 23: case 25: case 28: case 29:
                    info.type = PlatformType::Server;
                    break;
                default: break;
                }
            }
        }
    }
}

void queryRuntimeEnvironment(RuntimeEnvironment& env) {
#if defined(__x86_64__) || defined(__i386__)
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (__get_cpuid(1, &a, &b, &c, &d)) {
        const bool hypervisor = (c >> 31) & 1u;
        env.virtualMachine = hypervisor;
        if (hypervisor) {
            __cpuid(0x40000000, a, b, c, d);
            char vendor[13] = {};
            std::memcpy(vendor + 0, &b, 4);
            std::memcpy(vendor + 4, &c, 4);
            std::memcpy(vendor + 8, &d, 4);
            env.hypervisorVendor = std::string(trim(vendor));
        }
    }
#else
    // ARM: CPUID 가 없다. 장치 트리 · DMI 의 가상화 표시만 본다 (없으면 모른다)
    if (auto vendor = posix::readTrimmed("/sys/class/dmi/id/sys_vendor")) {
        const std::string v = toLower(*vendor);
        if (v.find("qemu") != std::string::npos || v.find("kvm") != std::string::npos ||
            v.find("amazon ec2") != std::string::npos || v.find("microsoft") != std::string::npos ||
            v.find("vmware") != std::string::npos || v.find("parallels") != std::string::npos) {
            env.virtualMachine = true;
            env.hypervisorVendor = *vendor;
        }
    }
    if (!env.virtualMachine && std::filesystem::exists("/sys/hypervisor/type")) {
        env.virtualMachine = true;
        env.hypervisorVendor = posix::readTrimmed("/sys/hypervisor/type").value_or("");
    }
#endif
    // 컨테이너
    std::error_code ec;
    if (std::filesystem::exists("/.dockerenv", ec)) {
        env.container = true;
        env.containerKind = "docker";
    } else if (std::filesystem::exists("/run/.containerenv", ec)) {
        env.container = true;
        env.containerKind = "podman";
    } else if (::getenv("KUBERNETES_SERVICE_HOST") != nullptr) {
        env.container = true;
        env.containerKind = "kubernetes";
    } else if (auto init = posix::readSmallFile("/proc/1/environ"); init && init->find("container=lxc") != std::string::npos) {
        env.container = true;
        env.containerKind = "lxc";
    } else if (auto cg = posix::readSmallFile("/proc/self/cgroup")) {
        if (cg->find("/docker/") != std::string::npos) {
            env.container = true;
            env.containerKind = "docker";
        } else if (cg->find("/kubepods") != std::string::npos) {
            env.container = true;
            env.containerKind = "kubernetes";
        } else if (cg->find("/lxc/") != std::string::npos) {
            env.container = true;
            env.containerKind = "lxc";
        } else {
            env.container = false;
        }
    }
    // WSL: 커널 릴리스 · osrelease 에 "microsoft" 가 들어 있다
    if (auto rel = posix::readTrimmed("/proc/sys/kernel/osrelease")) {
        env.wsl = toLower(*rel).find("microsoft") != std::string::npos;
    }
    env.interactiveSession = ::isatty(STDIN_FILENO) != 0;
    const char* wayland = ::getenv("WAYLAND_DISPLAY");
    const char* x11 = ::getenv("DISPLAY");
    const char* sessionType = ::getenv("XDG_SESSION_TYPE");
    env.graphicalSession = (wayland != nullptr && wayland[0] != '\0') || (x11 != nullptr && x11[0] != '\0');
    if (sessionType != nullptr && sessionType[0] != '\0') {
        env.sessionType = sessionType;
    } else if (wayland != nullptr && wayland[0] != '\0') {
        env.sessionType = "wayland";
    } else if (x11 != nullptr && x11[0] != '\0') {
        env.sessionType = "x11";
    } else if (env.interactiveSession) {
        env.sessionType = "tty";
    }
    if (const char* de = ::getenv("XDG_CURRENT_DESKTOP"); de != nullptr) {
        env.desktopEnvironment = de;
    }
}

void queryCapabilities(PlatformCapabilities& c) {
    using enum Capability;
    for (Capability cap : {SymbolicLinks, HardLinks, FileLocking, MemoryMappedFiles, FileSystemWatcher,
                           RecursiveFileSystemWatcher, ProcessPriority, ProcessAffinity, ThreadNaming, ThreadAffinity,
                           ThreadPriority, DynamicLibraries, HighResolutionSleep, PowerStatus, NativeDialogs, Clipboard,
                           SystemIntegration, DesktopNotifications, LongPaths}) {
        c.set(cap);
    }
    // 절전 · 재개 알림은 logind D-Bus (PrepareForSleep) 가 필요하다 — v0.1.0 은 D-Bus 의존성을 두지 않아 지원하지 않는다
    c.set(SuspendResumeNotification, false);
}

Result<bool> debuggerAttached() {
    auto status = posix::readSmallFile("/proc/self/status");
    if (!status) {
        return posix::lastError("cannot read /proc/self/status");
    }
    for (auto line : split(*status, '\n')) {
        if (line.starts_with("TracerPid:")) {
            auto pid = parseNumber<i64>(trim(line.substr(10)));
            return pid.has_value() && *pid != 0;
        }
    }
    return makeError(PlatformErrorCode::Unavailable, "TracerPid not found in /proc/self/status");
}

} // namespace platformoryta::detail::backend
