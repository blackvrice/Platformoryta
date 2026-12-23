// Windows Backend — 플랫폼 정보 (RtlGetVersion · 레지스트리 · IsWow64Process2 · CPUID).

#include <cstring>
#include <io.h>
#include <stdio.h>

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

#if defined(_M_X64) || defined(_M_IX86)
#include <intrin.h>
#endif

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace information;

namespace {

std::wstring registryString(const wchar_t* key, const wchar_t* value) {
    DWORD size = 0;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || size == 0) {
        return {};
    }
    std::wstring buf(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_SZ, nullptr, buf.data(), &size) != ERROR_SUCCESS) {
        return {};
    }
    while (!buf.empty() && buf.back() == L'\0') {
        buf.pop_back();
    }
    return buf;
}

std::optional<DWORD> registryDword(const wchar_t* key, const wchar_t* value) {
    DWORD data = 0;
    DWORD size = sizeof(data);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_DWORD, nullptr, &data, &size) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    return data;
}

Architecture fromMachine(USHORT m) noexcept {
    switch (m) {
    case IMAGE_FILE_MACHINE_AMD64: return Architecture::X64;
    case IMAGE_FILE_MACHINE_ARM64: return Architecture::Arm64;
    case IMAGE_FILE_MACHINE_I386: return Architecture::X86;
    case IMAGE_FILE_MACHINE_ARMNT: return Architecture::Arm32;
    default: return Architecture::Unknown;
    }
}

constexpr const wchar_t* kVersionKey = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";

} // namespace

std::string_view backendName() noexcept {
    return "windows";
}

std::string_view apiFamily() noexcept {
    return "Win32";
}

void queryPlatformInfo(PlatformInfo& info) {
    // GetVersionEx 는 매니페스트 없이 6.2 로 속인다 — ntdll RtlGetVersion 은 실제 값을 준다
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOEXW*);
    OSVERSIONINFOEXW v{};
    v.dwOSVersionInfoSize = sizeof(v);
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
        if (auto fn = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion")))) {
            fn(&v);
        }
    }
    info.version.major = v.dwMajorVersion;
    info.version.minor = v.dwMinorVersion;
    info.version.patch = v.dwBuildNumber;
    info.type = v.wProductType == VER_NT_WORKSTATION ? PlatformType::Desktop
                : v.wProductType != 0                ? PlatformType::Server
                                                     : PlatformType::Unknown;
    const auto ubr = registryDword(kVersionKey, L"UBR");
    info.version.build = ubr.value_or(0);
    info.kernel.name = "Windows NT";
    info.kernel.release = std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion) + "." +
                          std::to_string(v.dwBuildNumber);
    info.buildNumber = std::to_string(v.dwBuildNumber);
    if (ubr) {
        info.buildNumber += "." + std::to_string(*ubr);
    }
    std::string product = narrow(registryString(kVersionKey, L"ProductName"));
    // Windows 11 도 ProductName 은 "Windows 10 …" 이다 (Microsoft 문서화된 동작) — 빌드 22000 이상이면 고친다
    if (v.dwMajorVersion == 10 && v.dwBuildNumber >= 22000 && product.starts_with("Windows 10")) {
        product.replace(0, 10, "Windows 11");
    }
    if (product.empty()) {
        product = "Windows";
    }
    const std::string display = narrow(registryString(kVersionKey, L"DisplayVersion"));
    info.name = display.empty() ? product : product + " " + display;

    // 실제 하드웨어 아키텍처 (WOW64 · ARM64 에뮬레이션)
    using IsWow64Process2Fn = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
    USHORT processMachine = 0;
    USHORT nativeMachine = 0;
    bool known = false;
    if (HMODULE k32 = GetModuleHandleW(L"kernel32.dll")) {
        if (auto fn = reinterpret_cast<IsWow64Process2Fn>(reinterpret_cast<void*>(GetProcAddress(k32, "IsWow64Process2")))) {
            known = fn(GetCurrentProcess(), &processMachine, &nativeMachine) != FALSE;
        }
    }
    if (known) {
        info.nativeArchitecture = fromMachine(nativeMachine);
    } else {
        SYSTEM_INFO si{};
        GetNativeSystemInfo(&si);
        switch (si.wProcessorArchitecture) {
        case PROCESSOR_ARCHITECTURE_AMD64: info.nativeArchitecture = Architecture::X64; break;
        case PROCESSOR_ARCHITECTURE_ARM64: info.nativeArchitecture = Architecture::Arm64; break;
        case PROCESSOR_ARCHITECTURE_INTEL: info.nativeArchitecture = Architecture::X86; break;
        case PROCESSOR_ARCHITECTURE_ARM: info.nativeArchitecture = Architecture::Arm32; break;
        default: break;
        }
    }
    info.is64BitOperatingSystem =
        info.nativeArchitecture == Architecture::X64 || info.nativeArchitecture == Architecture::Arm64;
    info.emulated = info.nativeArchitecture != Architecture::Unknown && info.nativeArchitecture != info.binaryArchitecture;
}

void queryRuntimeEnvironment(RuntimeEnvironment& env) {
#if defined(_M_X64) || defined(_M_IX86)
    int r[4] = {};
    __cpuid(r, 1);
    const bool hypervisor = (static_cast<unsigned>(r[2]) >> 31) & 1u;
    if (hypervisor) {
        int h[4] = {};
        __cpuid(h, 0x40000000);
        char vendor[13] = {};
        std::memcpy(vendor + 0, &h[1], 4);
        std::memcpy(vendor + 4, &h[2], 4);
        std::memcpy(vendor + 8, &h[3], 4);
        env.hypervisorVendor = trim(vendor);
        bool rootPartition = false;
        if (env.hypervisorVendor == "Microsoft Hv" && static_cast<unsigned>(h[0]) >= 0x40000003u) {
            int f[4] = {};
            __cpuid(f, 0x40000003);
            rootPartition = (f[1] & 1) != 0; // CreatePartitions 권한 = Hyper-V 루트 (VBS 가 켜진 실제 하드웨어)
        }
        env.virtualMachine = !rootPartition;
    } else {
        env.virtualMachine = false;
    }
#endif
    DWORD mode = 0;
    env.interactiveSession = GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) != FALSE;
    env.graphicalSession = win::interactiveDesktop();
    env.sessionType = env.graphicalSession ? "windows" : "service";
}

void queryCapabilities(PlatformCapabilities& c) {
    using enum Capability;
    for (Capability cap : {SymbolicLinks, HardLinks, FileLocking, MemoryMappedFiles, FileSystemWatcher,
                           RecursiveFileSystemWatcher, ProcessPriority, ProcessAffinity, ThreadAffinity, ThreadPriority,
                           DynamicLibraries, PowerStatus, SuspendResumeNotification, NativeDialogs, Clipboard,
                           SystemIntegration, DesktopNotifications, LongPaths}) {
        c.set(cap);
    }
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    c.set(ThreadNaming, k32 != nullptr && GetProcAddress(k32, "SetThreadDescription") != nullptr);
    HANDLE t = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    c.set(HighResolutionSleep, t != nullptr);
    if (t != nullptr) {
        CloseHandle(t);
    }
}

Result<bool> debuggerAttached() {
    return IsDebuggerPresent() != FALSE;
}

} // namespace platformoryta::detail::backend
