// Windows Backend — QueryPerformanceCounter · 고해상도 대기 타이머 · GetTickCount64.

#include <algorithm>

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

u64 nativeTicks() noexcept {
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c); // Windows XP 이후 실패하지 않는다
    return static_cast<u64>(c.QuadPart);
}

u64 nativeFrequency() noexcept {
    LARGE_INTEGER f{};
    QueryPerformanceFrequency(&f);
    return f.QuadPart > 0 ? static_cast<u64>(f.QuadPart) : 1;
}

Result<time::TimeResolution> timeResolution() {
    time::TimeResolution r;
    const u64 f = nativeFrequency();
    r.native = std::chrono::nanoseconds(std::max<u64>(1, 1'000'000'000ull / f));
    r.monotonic = r.native; // steady_clock (MSVC) = QPC
    DWORD adjustment = 0, increment = 0;
    BOOL disabled = FALSE;
    if (!GetSystemTimeAdjustment(&adjustment, &increment, &disabled)) {
        return win::lastError("GetSystemTimeAdjustment failed");
    }
    r.system = std::chrono::nanoseconds(static_cast<i64>(increment) * 100);
    return r;
}

Result<std::chrono::nanoseconds> systemUptime() {
    return std::chrono::nanoseconds(std::chrono::milliseconds(GetTickCount64()));
}

namespace {
struct ThreadTimer {
    HANDLE handle = nullptr;
    bool tried = false;
    ~ThreadTimer() {
        if (handle != nullptr) {
            CloseHandle(handle);
        }
    }
};
} // namespace

void sleepFor(std::chrono::nanoseconds duration) noexcept {
    thread_local ThreadTimer timer;
    if (!timer.tried) {
        timer.tried = true;
        timer.handle = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    }
    if (timer.handle != nullptr) {
        LARGE_INTEGER due;
        due.QuadPart = -std::max<i64>(1, (duration.count() + 99) / 100); // 음수 = 상대 시간 (100ns)
        if (SetWaitableTimerEx(timer.handle, &due, 0, nullptr, nullptr, nullptr, 0)) {
            WaitForSingleObject(timer.handle, INFINITE);
            return;
        }
    }
    const auto ms = std::chrono::ceil<std::chrono::milliseconds>(duration).count();
    Sleep(static_cast<DWORD>(std::clamp<i64>(ms, 1, INFINITE - 1)));
}

void sleepUntilSystem(time::SystemClock::time_point deadline) noexcept {
    // 벽시계는 바뀔 수 있다 — 짧게 나눠 자고 다시 확인한다 (최대 100 ms 마다)
    while (true) {
        const auto now = time::SystemClock::now();
        if (now >= deadline) {
            return;
        }
        const auto left = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now);
        sleepFor(std::min<std::chrono::nanoseconds>(left, std::chrono::milliseconds(100)));
    }
}

} // namespace platformoryta::detail::backend
