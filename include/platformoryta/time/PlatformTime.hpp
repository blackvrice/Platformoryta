#pragma once
// 운영체제 시간 (Platform Time 모듈). docs/API.md "time"
//
//   using namespace platformoryta::time;
//   auto t0 = nativeTimestamp();
//   work();
//   auto ns = elapsed(t0, nativeTimestamp());          // std::chrono::nanoseconds
//   auto up = systemUptime();                          // 부팅 후 경과 (절전 시간 포함)
//   sleepFor(std::chrono::microseconds(500));          // 고해상도 대기 (Windows 고해상도 대기 타이머)
//
// 시계: SystemClock (벽시계, 시스템 시간 변경의 영향을 받는다), MonotonicClock (단조, 간격 측정용), HighResolutionClock
// (표준 high_resolution_clock — 단조라는 보장이 없으므로 간격 측정에는 MonotonicClock 을 쓴다). 모두 std::chrono 의 별칭이다.
// 경과 시간 측정 · 프레임 페이싱 · 고정 시간 간격은 Axiontela::Time (Stopwatch · FramePacer · FixedTimestep) 을 쓴다 — 여기서 다시 만들지 않는다.
// 스레드 안전: 모든 함수가 재진입 가능.

#include <chrono>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::time {

using SystemClock = std::chrono::system_clock;
using MonotonicClock = std::chrono::steady_clock;
using HighResolutionClock = std::chrono::high_resolution_clock;

// 운영체제 원시 타임스탬프: Windows QueryPerformanceCounter, Linux clock_gettime(CLOCK_MONOTONIC_RAW), macOS clock_gettime(CLOCK_UPTIME_RAW) (mach_absolute_time 과 같은 원천, ns 단위)
struct NativeTimestamp {
    u64 ticks = 0;
};

[[nodiscard]] PLATFORMORYTA_API NativeTimestamp nativeTimestamp() noexcept;
// 1 초당 틱 수 (캐시됨)
[[nodiscard]] PLATFORMORYTA_API u64 nativeTimestampFrequency() noexcept;
// end - start 를 나노초로 (오버플로 없이 계산)
[[nodiscard]] PLATFORMORYTA_API std::chrono::nanoseconds elapsed(NativeTimestamp start, NativeTimestamp end) noexcept;

struct TimeResolution {
    std::chrono::nanoseconds monotonic{0}; // 단조 시계 해상도 (QPC 주기 · clock_getres)
    std::chrono::nanoseconds system{0};    // 벽시계 갱신 간격 (Windows GetSystemTimeAdjustment, POSIX clock_getres(REALTIME))
    std::chrono::nanoseconds native{0};    // nativeTimestamp 한 틱
};
[[nodiscard]] PLATFORMORYTA_API Result<TimeResolution> timeResolution();

// 부팅 후 경과 (절전 · 최대 절전 시간 포함). Windows GetTickCount64 (ms 해상도), Linux CLOCK_BOOTTIME,
// macOS sysctl kern.boottime 기준
[[nodiscard]] PLATFORMORYTA_API Result<std::chrono::nanoseconds> systemUptime();

// 최소 duration 만큼 잔다 (더 길게 잘 수 있다). 음수 · 0 이면 바로 돌아온다 (yield 하지 않는다).
// Windows 는 고해상도 대기 타이머 (CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, Windows 10 1803+) — 없으면 Sleep (약 1~16 ms 해상도).
PLATFORMORYTA_API void sleepFor(std::chrono::nanoseconds duration) noexcept;
// MonotonicClock 시각까지 잔다 (시스템 시간 변경과 무관)
PLATFORMORYTA_API void sleepUntil(MonotonicClock::time_point deadline) noexcept;
// 벽시계 시각까지 잔다 — 시스템 시간이 바뀌면 그에 맞춰 일찍 · 늦게 깨어날 수 있다 (Linux CLOCK_REALTIME 절대 대기, 그 밖은 짧게 나눠 재확인)
PLATFORMORYTA_API void sleepUntil(SystemClock::time_point deadline) noexcept;

} // namespace platformoryta::time
