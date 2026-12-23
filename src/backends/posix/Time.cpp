// POSIX Backend — clock_gettime (MONOTONIC · BOOTTIME) · clock_nanosleep / nanosleep.
//   nativeTimestamp: Linux CLOCK_MONOTONIC_RAW (NTP 주파수 보정 없음), macOS mach_absolute_time 대신 CLOCK_UPTIME_RAW
//   (같은 원천 — 단위가 ns 로 정해져 있다). 둘 다 1 틱 = 1 ns.

#include <ctime>

#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif

#include "PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

namespace {
#if defined(__APPLE__)
constexpr clockid_t kNativeClock = CLOCK_UPTIME_RAW;
#elif defined(CLOCK_MONOTONIC_RAW)
constexpr clockid_t kNativeClock = CLOCK_MONOTONIC_RAW;
#else
constexpr clockid_t kNativeClock = CLOCK_MONOTONIC;
#endif

std::chrono::nanoseconds toNs(const timespec& ts) noexcept {
    return std::chrono::seconds(ts.tv_sec) + std::chrono::nanoseconds(ts.tv_nsec);
}
} // namespace

u64 nativeTicks() noexcept {
    timespec ts{};
    ::clock_gettime(kNativeClock, &ts);
    return static_cast<u64>(toNs(ts).count());
}

u64 nativeFrequency() noexcept {
    return 1'000'000'000ull;
}

Result<time::TimeResolution> timeResolution() {
    time::TimeResolution r;
    timespec ts{};
    if (::clock_getres(CLOCK_MONOTONIC, &ts) != 0) {
        return posix::lastError("clock_getres(CLOCK_MONOTONIC) failed");
    }
    r.monotonic = toNs(ts);
    if (::clock_getres(CLOCK_REALTIME, &ts) != 0) {
        return posix::lastError("clock_getres(CLOCK_REALTIME) failed");
    }
    r.system = toNs(ts);
    if (::clock_getres(kNativeClock, &ts) != 0) {
        return posix::lastError("clock_getres(native) failed");
    }
    r.native = toNs(ts);
    return r;
}

Result<std::chrono::nanoseconds> systemUptime() {
#if defined(__APPLE__)
    // 절전 시간을 포함하는 기준: kern.boottime (벽시계) 와 지금의 차이. CLOCK_MONOTONIC (macOS) 도 절전을 포함한다
    timespec ts{};
    if (::clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return posix::lastError("clock_gettime(CLOCK_MONOTONIC) failed");
    }
    return toNs(ts);
#else
    timespec ts{};
    if (::clock_gettime(CLOCK_BOOTTIME, &ts) != 0) {
        return posix::lastError("clock_gettime(CLOCK_BOOTTIME) failed");
    }
    return toNs(ts);
#endif
}

void sleepFor(std::chrono::nanoseconds duration) noexcept {
    if (duration.count() <= 0) {
        return;
    }
    timespec req{static_cast<time_t>(duration.count() / 1'000'000'000), static_cast<long>(duration.count() % 1'000'000'000)};
#if defined(__linux__)
    // 절대 마감 시각으로 자야 EINTR 재시도에서 시간이 늘어나지 않는다
    timespec now{};
    ::clock_gettime(CLOCK_MONOTONIC, &now);
    timespec deadline{now.tv_sec + req.tv_sec, now.tv_nsec + req.tv_nsec};
    if (deadline.tv_nsec >= 1'000'000'000) {
        deadline.tv_sec += 1;
        deadline.tv_nsec -= 1'000'000'000;
    }
    while (::clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, nullptr) == EINTR) {
    }
#else
    timespec rem{};
    while (::nanosleep(&req, &rem) != 0 && errno == EINTR) {
        req = rem;
    }
#endif
}

void sleepUntilSystem(time::SystemClock::time_point deadline) noexcept {
#if defined(__linux__)
    // CLOCK_REALTIME 절대 대기: 벽시계가 바뀌면 커널이 깨워 준다 (TIMER_ABSTIME)
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline.time_since_epoch()).count();
    if (ns <= 0) {
        return;
    }
    const timespec ts{static_cast<time_t>(ns / 1'000'000'000), static_cast<long>(ns % 1'000'000'000)};
    while (::clock_nanosleep(CLOCK_REALTIME, TIMER_ABSTIME, &ts, nullptr) == EINTR) {
    }
#else
    while (true) {
        const auto now = time::SystemClock::now();
        if (now >= deadline) {
            return;
        }
        const auto left = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now);
        sleepFor(std::min<std::chrono::nanoseconds>(left, std::chrono::milliseconds(100)));
    }
#endif
}

} // namespace platformoryta::detail::backend
