// Power Management 모듈 — 이름 표와 PowerNotifier RAII. 운영체제 호출은 Backend.

#include <utility>

#include <platformoryta/power/Power.hpp>

#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::power {

namespace be = detail::backend;

Result<PowerStatus> powerStatus() {
    return be::powerStatus();
}

PowerCapabilities powerCapabilities() noexcept {
    return be::powerCapabilities();
}

// create · 생성자 · 이동 · 소멸자는 src/internal/PowerNotifierMembers.inl (Backend 가 Impl 정의 뒤 include)

std::string_view powerSourceName(PowerSource s) noexcept {
    switch (s) {
    case PowerSource::AC: return "ac";
    case PowerSource::Battery: return "battery";
    case PowerSource::Unknown: break;
    }
    return "unknown";
}

std::string_view chargingStateName(ChargingState s) noexcept {
    switch (s) {
    case ChargingState::Charging: return "charging";
    case ChargingState::Discharging: return "discharging";
    case ChargingState::Full: return "full";
    case ChargingState::NotCharging: return "not-charging";
    case ChargingState::Unknown: break;
    }
    return "unknown";
}

} // namespace platformoryta::power
