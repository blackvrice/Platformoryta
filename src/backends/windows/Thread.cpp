// Windows Backend — 스레드 조회 · 다른 스레드 제어 (GetThreadPriority · GetThreadGroupAffinity · SetThreadDescription).

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using thread::NativeThreadHandle;
using thread::ThreadPriority;

namespace {

int toWin(ThreadPriority p) noexcept {
    switch (p) {
    case ThreadPriority::Lowest: return THREAD_PRIORITY_LOWEST;
    case ThreadPriority::BelowNormal: return THREAD_PRIORITY_BELOW_NORMAL;
    case ThreadPriority::Normal: return THREAD_PRIORITY_NORMAL;
    case ThreadPriority::AboveNormal: return THREAD_PRIORITY_ABOVE_NORMAL;
    case ThreadPriority::Highest: return THREAD_PRIORITY_HIGHEST;
    }
    return THREAD_PRIORITY_NORMAL;
}

Result<ThreadPriority> priorityOf(HANDLE h) {
    const int p = GetThreadPriority(h);
    if (p == THREAD_PRIORITY_ERROR_RETURN) {
        return win::lastError("GetThreadPriority failed");
    }
    if (p <= THREAD_PRIORITY_LOWEST) return ThreadPriority::Lowest; // IDLE 포함
    if (p == THREAD_PRIORITY_BELOW_NORMAL) return ThreadPriority::BelowNormal;
    if (p == THREAD_PRIORITY_NORMAL) return ThreadPriority::Normal;
    if (p == THREAD_PRIORITY_ABOVE_NORMAL) return ThreadPriority::AboveNormal;
    return ThreadPriority::Highest; // HIGHEST · TIME_CRITICAL
}

Result<u64> affinityOf(HANDLE h) {
    GROUP_AFFINITY ga{};
    if (!GetThreadGroupAffinity(h, &ga)) {
        return win::lastError("GetThreadGroupAffinity failed");
    }
    return static_cast<u64>(ga.Mask);
}

HANDLE asHandle(NativeThreadHandle h) noexcept {
    return reinterpret_cast<HANDLE>(h);
}

using SetDescFn = HRESULT(WINAPI*)(HANDLE, PCWSTR);
using GetDescFn = HRESULT(WINAPI*)(HANDLE, PWSTR*);

template <class Fn>
Fn kernelFunction(const char* name) noexcept {
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    return k ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(k, name))) : nullptr;
}

} // namespace

Result<ThreadPriority> currentThreadPriority() {
    return priorityOf(GetCurrentThread());
}

Result<u64> currentThreadAffinity() {
    return affinityOf(GetCurrentThread());
}

Result<NativeThreadHandle> openCurrentThread() {
    HANDLE real = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &real, 0, FALSE,
                         DUPLICATE_SAME_ACCESS)) {
        return win::lastError("DuplicateHandle(thread) failed");
    }
    return reinterpret_cast<NativeThreadHandle>(real);
}

void closeThread(NativeThreadHandle handle) noexcept {
    CloseHandle(asHandle(handle));
}

Result<void> setThreadPriority(NativeThreadHandle handle, ThreadPriority priority) {
    if (!SetThreadPriority(asHandle(handle), toWin(priority))) {
        return win::lastError("SetThreadPriority failed");
    }
    return {};
}

Result<ThreadPriority> threadPriority(NativeThreadHandle handle) {
    return priorityOf(asHandle(handle));
}

Result<void> setThreadAffinity(NativeThreadHandle handle, u64 mask) {
    if (SetThreadAffinityMask(asHandle(handle), static_cast<DWORD_PTR>(mask)) == 0) {
        return win::lastError("SetThreadAffinityMask failed");
    }
    return {};
}

Result<u64> threadAffinity(NativeThreadHandle handle) {
    return affinityOf(asHandle(handle));
}

Result<void> setThreadName(NativeThreadHandle handle, std::string_view name) {
    auto fn = kernelFunction<SetDescFn>("SetThreadDescription");
    if (fn == nullptr) {
        return makeError(PlatformErrorCode::Unsupported, "SetThreadDescription needs Windows 10 1607+");
    }
    const HRESULT hr = fn(asHandle(handle), widen(name).c_str());
    if (FAILED(hr)) {
        return win::hrError(hr, "SetThreadDescription failed");
    }
    return {};
}

Result<std::string> threadName(NativeThreadHandle handle) {
    auto fn = kernelFunction<GetDescFn>("GetThreadDescription");
    if (fn == nullptr) {
        return makeError(PlatformErrorCode::Unsupported, "GetThreadDescription needs Windows 10 1607+");
    }
    PWSTR desc = nullptr;
    const HRESULT hr = fn(asHandle(handle), &desc);
    if (FAILED(hr)) {
        return win::hrError(hr, "GetThreadDescription failed");
    }
    std::string out = narrow(desc ? desc : L"");
    LocalFree(desc);
    return out;
}

} // namespace platformoryta::detail::backend
