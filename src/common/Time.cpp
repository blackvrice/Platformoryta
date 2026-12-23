// Platform Time 모듈 — 원시 타임스탬프 변환 · 단조 시각 대기. 운영체제 호출은 Backend.

#include <platformoryta/time/PlatformTime.hpp>

#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::time {

namespace be = detail::backend;

NativeTimestamp nativeTimestamp() noexcept {
    return {be::nativeTicks()};
}

u64 nativeTimestampFrequency() noexcept {
    static const u64 f = be::nativeFrequency();
    return f;
}

std::chrono::nanoseconds elapsed(NativeTimestamp start, NativeTimestamp end) noexcept {
    const u64 freq = nativeTimestampFrequency();
    const bool negative = end.ticks < start.ticks;
    const u64 d = negative ? start.ticks - end.ticks : end.ticks - start.ticks;
    // (d / f) * 1e9 + (d % f) * 1e9 / f — 곱셈 오버플로를 피한다
    const u64 whole = d / freq;
    const u64 rem = d % freq;
    const u64 ns = whole * 1'000'000'000ull + (rem * 1'000'000'000ull) / freq;
    const auto value = static_cast<std::chrono::nanoseconds::rep>(ns);
    return std::chrono::nanoseconds(negative ? -value : value);
}

Result<TimeResolution> timeResolution() {
    return be::timeResolution();
}

Result<std::chrono::nanoseconds> systemUptime() {
    return be::systemUptime();
}

void sleepFor(std::chrono::nanoseconds duration) noexcept {
    if (duration.count() <= 0) {
        return;
    }
    be::sleepFor(duration);
}

void sleepUntil(MonotonicClock::time_point deadline) noexcept {
    // 일찍 깨어나도 (신호 · 타이머 해상도) 마감까지 다시 잔다
    while (true) {
        const auto now = MonotonicClock::now();
        if (now >= deadline) {
            return;
        }
        be::sleepFor(std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now));
    }
}

void sleepUntil(SystemClock::time_point deadline) noexcept {
    be::sleepUntilSystem(deadline);
}

} // namespace platformoryta::time
