#pragma once
// 전원 상태 (Power Management 모듈). docs/API.md "power"
//
//   using namespace platformoryta::power;
//   if (auto s = powerStatus()) {
//       if (s->battery.present && s->battery.percentage) std::println("{:.0f}%", *s->battery.percentage);
//   }
//   auto notifier = PowerNotifier::create([](PowerEvent e) { if (e == PowerEvent::Suspending) saveState(); });
//
// Backend: Windows GetSystemPowerStatus · PowerRegisterSuspendResumeNotification, Linux /sys/class/power_supply ·
//          /sys/firmware/acpi/platform_profile, macOS IOPowerSources (IOKit) · IORegisterForSystemPower.
// 판별할 수 없는 값은 nullopt / Unknown 이다. 데스크톱 (배터리 없음) 은 battery.present == false, source == AC.
// Linux 의 절전 · 재개 알림은 systemd-logind D-Bus (PrepareForSleep) 가 필요해 v0.1.0 에서는 Unsupported 이다 (D-Bus 의존을 넣지 않았다).
// 캐시하지 않는다. 스레드 안전: powerStatus 는 재진입 가능. PowerNotifier 콜백은 운영체제 / 내부 스레드에서 불린다 —
// 콜백은 빨리 돌아와야 하고 (Windows 는 콜백이 끝날 때까지 절전이 미뤄진다, 최대 약 2 초), PowerNotifier 를 소멸시키면 안 된다.

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::power {

enum class PowerSource : u8 { Unknown, AC, Battery };
enum class ChargingState : u8 { Unknown, Charging, Discharging, Full, NotCharging };

struct BatteryStatus {
    bool present = false;
    std::optional<f32> percentage;                 // 0 ~ 100
    ChargingState charging = ChargingState::Unknown;
    std::optional<std::chrono::seconds> timeRemaining; // 방전 중 남은 시간 (운영체제 추정치를 그대로)
};

struct PowerStatus {
    PowerSource source = PowerSource::Unknown;
    std::optional<bool> acConnected;
    BatteryStatus battery;                          // 여러 배터리는 하나로 합친다 (용량 가중 평균)
    std::optional<bool> powerSavingMode;            // Windows 배터리 절약 모드, Linux platform_profile=low-power, macOS 저전력 모드
};

struct PowerCapabilities {
    bool batteryStatus = false;
    bool acStatus = false;
    bool powerSavingMode = false;
    bool suspendResumeNotifications = false;
};

[[nodiscard]] PLATFORMORYTA_API Result<PowerStatus> powerStatus();
[[nodiscard]] PLATFORMORYTA_API PowerCapabilities powerCapabilities() noexcept;

enum class PowerEvent : u8 { Suspending, Resumed };

class PowerNotifier {
public:
    PowerNotifier(const PowerNotifier&) = delete;
    PowerNotifier& operator=(const PowerNotifier&) = delete;
    PLATFORMORYTA_API PowerNotifier(PowerNotifier&& other) noexcept;
    PLATFORMORYTA_API PowerNotifier& operator=(PowerNotifier&& other) noexcept;
    PLATFORMORYTA_API ~PowerNotifier(); // 등록을 해제하고 진행 중인 콜백이 끝나기를 기다린다

    [[nodiscard]] PLATFORMORYTA_API static Result<PowerNotifier> create(std::function<void(PowerEvent)> callback);

    struct Impl;

private:
    explicit PowerNotifier(std::unique_ptr<Impl> impl) noexcept;
    std::unique_ptr<Impl> m_impl;
};

[[nodiscard]] PLATFORMORYTA_API std::string_view powerSourceName(PowerSource s) noexcept;
[[nodiscard]] PLATFORMORYTA_API std::string_view chargingStateName(ChargingState s) noexcept;

} // namespace platformoryta::power
