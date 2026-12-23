// Windows Backend — GetSystemPowerStatus · PowerRegisterSuspendResumeNotification.

#include "WinCommon.hpp" // windows.h 를 다른 Windows 헤더보다 먼저

#include <powrprof.h>

#include <mutex>

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE {

using namespace power;

struct PowerNotifier::Impl {
    std::function<void(PowerEvent)> callback;
    HPOWERNOTIFY handle = nullptr;
    std::mutex mutex; // 진행 중인 콜백과 해제를 직렬화
};

namespace detail::backend {

Result<PowerStatus> powerStatus() {
    SYSTEM_POWER_STATUS s{};
    if (!GetSystemPowerStatus(&s)) {
        return win::lastError("GetSystemPowerStatus failed");
    }
    PowerStatus out;
    if (s.ACLineStatus == 1) {
        out.acConnected = true;
    } else if (s.ACLineStatus == 0) {
        out.acConnected = false;
    }
    const bool noBattery = (s.BatteryFlag & 128) != 0;
    const bool unknownBattery = s.BatteryFlag == 255;
    out.battery.present = !noBattery && !unknownBattery;
    if (out.battery.present) {
        if (s.BatteryLifePercent != 255) {
            out.battery.percentage = static_cast<f32>(s.BatteryLifePercent);
        }
        if ((s.BatteryFlag & 8) != 0) {
            out.battery.charging = ChargingState::Charging;
        } else if (out.acConnected == false) {
            out.battery.charging = ChargingState::Discharging;
        } else if (out.acConnected == true) {
            out.battery.charging = s.BatteryLifePercent == 100 ? ChargingState::Full : ChargingState::NotCharging;
        }
        if (s.BatteryLifeTime != static_cast<DWORD>(-1)) {
            out.battery.timeRemaining = std::chrono::seconds(s.BatteryLifeTime);
        }
    }
    if (out.acConnected == true) {
        out.source = PowerSource::AC;
    } else if (out.acConnected == false) {
        out.source = out.battery.present ? PowerSource::Battery : PowerSource::Unknown;
    }
    out.powerSavingMode = (s.SystemStatusFlag & 1) != 0; // 배터리 절약 모드 (Windows 10+)
    return out;
}

PowerCapabilities powerCapabilities() noexcept {
    return PowerCapabilities{true, true, true, true};
}

namespace {
ULONG CALLBACK suspendResumeCallback(PVOID context, ULONG type, PVOID) {
    auto* impl = static_cast<PowerNotifier::Impl*>(context);
    std::optional<PowerEvent> e;
    if (type == PBT_APMSUSPEND) {
        e = PowerEvent::Suspending;
    } else if (type == PBT_APMRESUMEAUTOMATIC) { // 모든 재개에 온다 (RESUMESUSPEND 는 사용자 입력이 있을 때만 — 중복)
        e = PowerEvent::Resumed;
    }
    if (e) {
        std::lock_guard lock(impl->mutex);
        if (impl->callback) {
            try {
                impl->callback(*e);
            } catch (...) { // 운영체제 스레드로 예외를 넘기지 않는다
            }
        }
    }
    return ERROR_SUCCESS;
}
} // namespace

Result<std::unique_ptr<PowerNotifier::Impl>> createPowerNotifier(std::function<void(PowerEvent)> callback) {
    auto impl = std::make_unique<PowerNotifier::Impl>();
    impl->callback = std::move(callback);
    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS params{};
    params.Callback = suspendResumeCallback;
    params.Context = impl.get();
    HPOWERNOTIFY handle = nullptr;
    const DWORD rc = PowerRegisterSuspendResumeNotification(DEVICE_NOTIFY_CALLBACK, &params, &handle);
    if (rc != ERROR_SUCCESS) {
        return nativeError(win::win32(rc), "PowerRegisterSuspendResumeNotification failed");
    }
    impl->handle = handle;
    return impl;
}

void destroyPowerNotifier(PowerNotifier::Impl* impl) noexcept {
    if (impl->handle != nullptr) {
        PowerUnregisterSuspendResumeNotification(impl->handle);
        impl->handle = nullptr;
    }
    std::lock_guard lock(impl->mutex); // 진행 중인 콜백이 끝나기를 기다린다
    impl->callback = nullptr;
}

} // namespace detail::backend
} // namespace platformoryta

#include "internal/PowerNotifierMembers.inl"
