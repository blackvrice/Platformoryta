// Linux Backend — 전원 (/sys/class/power_supply · /sys/firmware/acpi/platform_profile).
// 절전 · 재개 알림: logind 의 PrepareForSleep D-Bus 신호가 필요하다. v0.1.0 은 D-Bus 의존성을 두지 않아 Unsupported.

#include <mutex>

#include "../posix/PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE {

using namespace power;
namespace stdfs = std::filesystem;

struct PowerNotifier::Impl {
    std::function<void(PowerEvent)> callback;
};

namespace detail::backend {

namespace {
constexpr const char* kSupplyDir = "/sys/class/power_supply";

std::optional<u64> readU64(const stdfs::path& p) {
    auto s = posix::readTrimmed(p.string());
    return s ? parseNumber<u64>(*s) : std::nullopt;
}
} // namespace

Result<PowerStatus> powerStatus() {
    PowerStatus out;
    std::error_code ec;
    if (!stdfs::is_directory(kSupplyDir, ec)) {
        // sysfs 가 없다 (일부 컨테이너): 전원 장치를 모른다 — 오류가 아니라 "알 수 없음" 으로 돌려준다
        return out;
    }
    bool anyMains = false;
    bool mainsOnline = false;
    f64 energyNow = 0, energyFull = 0;
    bool haveEnergy = false;
    std::optional<f32> capacityOnly;
    bool charging = false, discharging = false, full = false, notCharging = false;
    std::optional<i64> secondsLeft;
    for (const auto& e : stdfs::directory_iterator(kSupplyDir, ec)) {
        const auto& dir = e.path();
        const std::string type = posix::readTrimmed((dir / "type").string()).value_or("");
        if (type == "Mains" || type == "USB" || type == "USB_C" || type == "USB_PD") {
            if (auto online = readU64(dir / "online")) {
                anyMains = true;
                mainsOnline = mainsOnline || *online != 0;
            }
            continue;
        }
        if (type != "Battery") {
            continue;
        }
        // 주변 장치 (마우스 · 키보드 · 헤드셋) 배터리는 시스템 배터리가 아니다
        if (posix::readTrimmed((dir / "scope").string()).value_or("") == "Device") {
            continue;
        }
        if (readU64(dir / "present").value_or(1) == 0) {
            continue;
        }
        out.battery.present = true;
        const std::string status = posix::readTrimmed((dir / "status").string()).value_or("");
        charging = charging || status == "Charging";
        discharging = discharging || status == "Discharging";
        full = full || status == "Full";
        notCharging = notCharging || status == "Not charging";
        auto now = readU64(dir / "energy_now");
        auto fullCap = readU64(dir / "energy_full");
        auto power = readU64(dir / "power_now");
        if (!now || !fullCap) {
            now = readU64(dir / "charge_now");
            fullCap = readU64(dir / "charge_full");
            power = readU64(dir / "current_now");
        }
        if (now && fullCap && *fullCap > 0) {
            energyNow += static_cast<f64>(*now);
            energyFull += static_cast<f64>(*fullCap);
            haveEnergy = true;
            if (status == "Discharging" && power && *power > 0) {
                secondsLeft = secondsLeft.value_or(0) + static_cast<i64>(static_cast<f64>(*now) / static_cast<f64>(*power) * 3600.0);
            }
        } else if (auto cap = readU64(dir / "capacity")) {
            capacityOnly = static_cast<f32>(*cap);
        }
    }
    if (anyMains) {
        out.acConnected = mainsOnline;
    } else if (out.battery.present && discharging) {
        out.acConnected = false;
    }
    if (out.battery.present) {
        if (haveEnergy) {
            out.battery.percentage = static_cast<f32>(std::min(100.0, 100.0 * energyNow / energyFull));
        } else if (capacityOnly) {
            out.battery.percentage = capacityOnly;
        }
        out.battery.charging = charging      ? ChargingState::Charging
                               : discharging ? ChargingState::Discharging
                               : full        ? ChargingState::Full
                               : notCharging ? ChargingState::NotCharging
                                             : ChargingState::Unknown;
        if (secondsLeft) {
            out.battery.timeRemaining = std::chrono::seconds(*secondsLeft);
        }
    }
    if (out.acConnected == true) {
        out.source = PowerSource::AC;
    } else if (out.acConnected == false && out.battery.present) {
        out.source = PowerSource::Battery;
    }
    if (auto profile = posix::readTrimmed("/sys/firmware/acpi/platform_profile")) {
        out.powerSavingMode = *profile == "low-power" || *profile == "quiet" || *profile == "cool";
    }
    return out;
}

PowerCapabilities powerCapabilities() noexcept {
    PowerCapabilities c;
    std::error_code ec;
    const bool sysfs = std::filesystem::is_directory(kSupplyDir, ec);
    c.batteryStatus = sysfs;
    c.acStatus = sysfs;
    c.powerSavingMode = std::filesystem::exists("/sys/firmware/acpi/platform_profile", ec);
    c.suspendResumeNotifications = false;
    return c;
}

Result<std::unique_ptr<PowerNotifier::Impl>> createPowerNotifier(std::function<void(PowerEvent)>) { // NOLINT(performance-unnecessary-value-param) — 모든 백엔드가 같은 시그니처
    return makeError(PlatformErrorCode::Unsupported,
                     "suspend/resume notifications on Linux need the logind D-Bus API, which this build does not use");
}

void destroyPowerNotifier(PowerNotifier::Impl*) noexcept {}

} // namespace detail::backend

} // namespace platformoryta

#include "internal/PowerNotifierMembers.inl"
