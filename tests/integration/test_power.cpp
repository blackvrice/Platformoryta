#include <doctest/doctest.h>

#include <platformoryta/information/PlatformInfo.hpp>
#include <platformoryta/power/Power.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::power;

TEST_CASE("power: status is consistent with the reported capabilities") {
    const auto caps = powerCapabilities();
    auto s = powerStatus();
    if (!caps.batteryStatus && !caps.acStatus) {
        REQUIRE(!s);
        CHECK((s.error().code == PlatformErrorCode::Unsupported || s.error().code == PlatformErrorCode::Unavailable));
        return;
    }
    PLATFORMORYTA_REQUIRE_OK(s);
    if (s->battery.percentage) {
        CHECK(*s->battery.percentage >= 0.0f);
        CHECK(*s->battery.percentage <= 100.0f);
        CHECK(s->battery.present);
    }
    if (!s->battery.present) {
        CHECK(!s->battery.percentage.has_value());
        CHECK(s->battery.charging == ChargingState::Unknown);
    }
    if (s->source == PowerSource::Battery) {
        CHECK(s->battery.present);
    }
    if (s->powerSavingMode.has_value()) {
        CHECK(caps.powerSavingMode);
    }
    MESSAGE("power: source=" << powerSourceName(s->source) << " battery=" << s->battery.present << " "
                             << (s->battery.percentage ? *s->battery.percentage : -1.0f) << "% "
                             << chargingStateName(s->battery.charging));
}

TEST_CASE("power: suspend/resume notifier registers or reports Unsupported") {
    const bool supported = powerCapabilities().suspendResumeNotifications;
    CHECK(supported == information::capabilities().has(information::Capability::SuspendResumeNotification));
    auto n = PowerNotifier::create([](PowerEvent) {});
    if (!supported) {
        REQUIRE(!n);
        CHECK(n.error().code == PlatformErrorCode::Unsupported);
        return;
    }
    PLATFORMORYTA_REQUIRE_OK(n);
    PowerNotifier moved = std::move(*n);
    auto empty = PowerNotifier::create(nullptr);
    REQUIRE(!empty);
    CHECK(empty.error().code == PlatformErrorCode::InvalidArgument);
}
