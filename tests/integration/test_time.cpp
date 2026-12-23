#include <doctest/doctest.h>

#include <platformoryta/time/PlatformTime.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::time;
using namespace std::chrono_literals;

TEST_CASE("time: native timestamps are monotonic and convertible") {
    const auto f = nativeTimestampFrequency();
    CHECK(f > 0);
    const auto a = nativeTimestamp();
    sleepFor(20ms);
    const auto b = nativeTimestamp();
    CHECK(b.ticks >= a.ticks);
    const auto d = elapsed(a, b);
    CHECK(d >= 15ms);
    CHECK(d < 5s);
    CHECK(elapsed(b, a) == -d); // 거꾸로 주면 음수
}

TEST_CASE("time: resolution and uptime") {
    auto r = timeResolution();
    PLATFORMORYTA_REQUIRE_OK(r);
    CHECK(r->monotonic.count() > 0);
    CHECK(r->monotonic <= 1ms);
    CHECK(r->system.count() > 0);
    CHECK(r->native.count() >= 0);
    auto up = systemUptime();
    PLATFORMORYTA_REQUIRE_OK(up);
    CHECK(*up > 0ns);
    auto up2 = systemUptime();
    PLATFORMORYTA_REQUIRE_OK(up2);
    CHECK(*up2 >= *up - 1ms);
}

TEST_CASE("time: sleepUntil reaches the deadline on both clocks") {
    const auto start = MonotonicClock::now();
    sleepUntil(start + 30ms);
    CHECK(MonotonicClock::now() >= start + 30ms);

    const auto sysDeadline = SystemClock::now() + 30ms;
    sleepUntil(sysDeadline);
    CHECK(SystemClock::now() >= sysDeadline - 1ms);

    const auto before = MonotonicClock::now();
    sleepUntil(before - 1s); // 지난 시각이면 바로 돌아온다
    sleepFor(-5ms);
    CHECK(MonotonicClock::now() - before < 100ms);
}
