// 패키지 소비 검증: 공개 헤더 · 링크 · 실행 시 동작을 확인한다. 실패하면 0 이 아닌 값으로 끝난다.

#include <cstdio>
#include <string>

#include <platformoryta/platform.hpp>
#include <platformoryta/c/platformoryta.h>

using namespace platformoryta;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) {
        ++failures;
    }
}
} // namespace

int main() {
    const auto& build = information::buildInfo();
    check(std::string(build.sdkVersion) == PLATFORMORYTA_VERSION_STRING, "SDK version matches the headers");
    check(std::string(platformoryta_version_string()) == PLATFORMORYTA_VERSION_STRING, "C ABI version string");
    const auto& info = information::platformInfo();
    check(!info.name.empty(), "platform name");
    auto cpu = hardware::cpuInfo();
    check(cpu.has_value() && cpu->logicalCores > 0, "CPU information");
    auto mem = hardware::memoryInfo();
    check(mem.has_value() && mem->totalPhysicalBytes > 0, "memory information");
    auto tmp = path::temporaryDirectory();
    check(tmp.has_value() && filesystem::exists(*tmp).value_or(false), "temporary directory exists");
    auto env = environment::setVariable("PLATFORMORYTA_CONSUMER", "1");
    check(env.has_value() && environment::variable("PLATFORMORYTA_CONSUMER") == "1", "environment round trip");
    const auto t0 = time::MonotonicClock::now();
    time::sleepFor(std::chrono::milliseconds(2));
    check(time::MonotonicClock::now() - t0 >= std::chrono::milliseconds(1), "monotonic clock and sleep");
    auto missing = library::DynamicLibrary::load("relative/not/allowed");
    check(!missing && missing.error().code == PlatformErrorCode::InvalidArgument, "library loader rejects relative paths");
    std::printf("%s %s (%s, %s)\n", info.name.c_str(), std::string(build.sdkVersion).c_str(),
                std::string(build.backend).c_str(), build.sharedLibrary ? "shared" : "static");
    return failures == 0 ? 0 : 1;
}
