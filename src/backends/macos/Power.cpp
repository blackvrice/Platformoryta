// macOS Backend — 전원 (IOKit IOPSCopyPowerSourcesInfo · IORegisterForSystemPower · NSProcessInfo 저전력 모드).

#include <mutex>

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOMessage.h>
#include <IOKit/ps/IOPSKeys.h>
#include <IOKit/ps/IOPowerSources.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <dispatch/dispatch.h>
#include <objc/message.h>
#include <objc/runtime.h>

#include "MacCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE {

using namespace power;

struct PowerNotifier::Impl {
    std::function<void(PowerEvent)> callback;
    io_connect_t root = MACH_PORT_NULL;
    IONotificationPortRef port = nullptr;
    io_object_t notifier = MACH_PORT_NULL;
    dispatch_queue_t queue = nullptr;
    std::mutex mutex;
    bool stopped = false;
};

namespace detail::backend {

namespace {

std::optional<bool> lowPowerMode() {
    // [[NSProcessInfo processInfo] isLowPowerModeEnabled] (macOS 12+) — Objective-C 런타임으로 직접 부른다 (.mm 없이)
    Class cls = objc_getClass("NSProcessInfo");
    SEL info = sel_registerName("processInfo");
    SEL low = sel_registerName("isLowPowerModeEnabled");
    if (cls == nullptr) {
        return std::nullopt;
    }
    using GetObj = id (*)(Class, SEL);
    using GetBool = BOOL (*)(id, SEL);
    id pi = reinterpret_cast<GetObj>(objc_msgSend)(cls, info);
    if (pi == nullptr || !class_respondsToSelector(object_getClass(pi), low)) {
        return std::nullopt;
    }
    return reinterpret_cast<GetBool>(objc_msgSend)(pi, low) != NO;
}

bool cfBool(CFDictionaryRef d, CFStringRef key, bool fallback) {
    auto v = static_cast<CFBooleanRef>(CFDictionaryGetValue(d, key));
    return v != nullptr && CFGetTypeID(v) == CFBooleanGetTypeID() ? CFBooleanGetValue(v) != 0 : fallback;
}
std::optional<int> cfInt(CFDictionaryRef d, CFStringRef key) {
    auto v = static_cast<CFNumberRef>(CFDictionaryGetValue(d, key));
    int n = 0;
    if (v != nullptr && CFGetTypeID(v) == CFNumberGetTypeID() && CFNumberGetValue(v, kCFNumberIntType, &n)) {
        return n;
    }
    return std::nullopt;
}
bool cfStringEquals(CFDictionaryRef d, CFStringRef key, CFStringRef value) {
    auto v = static_cast<CFStringRef>(CFDictionaryGetValue(d, key));
    return v != nullptr && CFGetTypeID(v) == CFStringGetTypeID() && CFStringCompare(v, value, 0) == kCFCompareEqualTo;
}

void powerCallback(void* refcon, io_service_t, natural_t type, void* argument) {
    auto* impl = static_cast<PowerNotifier::Impl*>(refcon);
    switch (type) {
    case kIOMessageCanSystemSleep:
        IOAllowPowerChange(impl->root, reinterpret_cast<long>(argument)); // 잠들기를 막지 않는다
        break;
    case kIOMessageSystemWillSleep: {
        {
            std::lock_guard lock(impl->mutex);
            if (!impl->stopped) {
                try {
                    impl->callback(PowerEvent::Suspending);
                } catch (...) {
                }
            }
        }
        IOAllowPowerChange(impl->root, reinterpret_cast<long>(argument));
        break;
    }
    case kIOMessageSystemHasPoweredOn: {
        std::lock_guard lock(impl->mutex);
        if (!impl->stopped) {
            try {
                impl->callback(PowerEvent::Resumed);
            } catch (...) {
            }
        }
        break;
    }
    default: break;
    }
}

} // namespace

Result<PowerStatus> powerStatus() {
    PowerStatus out;
    CFTypeRef blob = IOPSCopyPowerSourcesInfo();
    if (blob == nullptr) {
        return makeError(PlatformErrorCode::Unavailable, "IOPSCopyPowerSourcesInfo failed");
    }
    CFStringRef providing = IOPSGetProvidingPowerSourceType(blob);
    if (providing != nullptr) {
        if (CFStringCompare(providing, CFSTR(kIOPMACPowerKey), 0) == kCFCompareEqualTo) {
            out.acConnected = true;
            out.source = PowerSource::AC;
        } else if (CFStringCompare(providing, CFSTR(kIOPMBatteryPowerKey), 0) == kCFCompareEqualTo) {
            out.acConnected = false;
            out.source = PowerSource::Battery;
        }
    }
    CFArrayRef list = IOPSCopyPowerSourcesList(blob);
    f64 capSum = 0, maxSum = 0;
    bool charging = false, charged = false, discharging = false;
    std::optional<int> minutesLeft;
    if (list != nullptr) {
        for (CFIndex i = 0; i < CFArrayGetCount(list); ++i) {
            CFDictionaryRef d = IOPSGetPowerSourceDescription(blob, CFArrayGetValueAtIndex(list, i));
            if (d == nullptr || !cfStringEquals(d, CFSTR(kIOPSTypeKey), CFSTR(kIOPSInternalBatteryType)) ||
                !cfBool(d, CFSTR(kIOPSIsPresentKey), true)) {
                continue;
            }
            out.battery.present = true;
            const auto cur = cfInt(d, CFSTR(kIOPSCurrentCapacityKey));
            const auto max = cfInt(d, CFSTR(kIOPSMaxCapacityKey));
            if (cur && max && *max > 0) {
                capSum += *cur;
                maxSum += *max;
            }
            const bool isCharging = cfBool(d, CFSTR(kIOPSIsChargingKey), false);
            const bool isCharged = cfBool(d, CFSTR(kIOPSIsChargedKey), false);
            charging = charging || isCharging;
            charged = charged || isCharged;
            discharging = discharging || cfStringEquals(d, CFSTR(kIOPSPowerSourceStateKey), CFSTR(kIOPSBatteryPowerValue));
            if (auto t = cfInt(d, CFSTR(kIOPSTimeToEmptyKey)); t && *t > 0) {
                minutesLeft = minutesLeft.value_or(0) + *t;
            }
        }
        CFRelease(list);
    }
    CFRelease(blob);
    if (out.battery.present) {
        if (maxSum > 0) {
            out.battery.percentage = static_cast<f32>(100.0 * capSum / maxSum);
        }
        out.battery.charging = charging      ? ChargingState::Charging
                               : charged     ? ChargingState::Full
                               : discharging ? ChargingState::Discharging
                               : out.acConnected == true ? ChargingState::NotCharging
                                                         : ChargingState::Unknown;
        if (discharging && minutesLeft) {
            out.battery.timeRemaining = std::chrono::minutes(*minutesLeft);
        }
    }
    out.powerSavingMode = lowPowerMode();
    return out;
}

PowerCapabilities powerCapabilities() noexcept {
    PowerCapabilities c;
    c.batteryStatus = true;
    c.acStatus = true;
    c.powerSavingMode = lowPowerMode().has_value();
    c.suspendResumeNotifications = true;
    return c;
}

Result<std::unique_ptr<PowerNotifier::Impl>> createPowerNotifier(std::function<void(PowerEvent)> callback) {
    auto impl = std::make_unique<PowerNotifier::Impl>();
    impl->callback = std::move(callback);
    impl->root = IORegisterForSystemPower(impl.get(), &impl->port, &powerCallback, &impl->notifier);
    if (impl->root == MACH_PORT_NULL) {
        return makeError(PlatformErrorCode::Unavailable, "IORegisterForSystemPower failed");
    }
    impl->queue = dispatch_queue_create("platformoryta.power", DISPATCH_QUEUE_SERIAL);
    IONotificationPortSetDispatchQueue(impl->port, impl->queue);
    return impl;
}

void destroyPowerNotifier(PowerNotifier::Impl* impl) noexcept {
    if (impl == nullptr || impl->root == MACH_PORT_NULL) {
        return;
    }
    {
        std::lock_guard lock(impl->mutex); // 진행 중인 콜백이 끝나기를 기다린다
        impl->stopped = true;
    }
    IODeregisterForSystemPower(&impl->notifier);
    IONotificationPortSetDispatchQueue(impl->port, nullptr);
    IONotificationPortDestroy(impl->port);
    IOServiceClose(impl->root);
    impl->root = MACH_PORT_NULL;
    dispatch_sync_f(impl->queue, nullptr, [](void*) {}); // 큐에 남은 콜백 비우기
    dispatch_release(impl->queue);
}

} // namespace detail::backend

} // namespace platformoryta

#include "internal/PowerNotifierMembers.inl"
