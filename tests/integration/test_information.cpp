#include <doctest/doctest.h>

#include <platformoryta/information/PlatformInfo.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::information;

TEST_CASE("information: platform info matches the compiled target") {
    const auto& p = platformInfo();
    CHECK(p.os == compiledOperatingSystem());
    CHECK(p.os != OperatingSystem::Unknown);
    CHECK(p.binaryArchitecture == compiledArchitecture());
    CHECK(p.nativeArchitecture != Architecture::Unknown);
    CHECK(p.pointerBits == sizeof(void*) * 8);
    if (p.pointerBits == 64) {
        CHECK(p.is64BitOperatingSystem);
    }
    CHECK(!p.name.empty());
    CHECK(p.version.major > 0);
    CHECK(!p.kernel.name.empty());
    CHECK(!p.kernel.release.empty());
    MESSAGE("platform: " << p.name << " " << p.version.toString() << " kernel " << p.kernel.name << " "
                         << p.kernel.release << " build " << p.buildNumber << " arch "
                         << architectureName(p.nativeArchitecture) << std::string(p.emulated ? " (emulated)" : ""));
#if defined(_WIN32)
    CHECK(p.version.major == 10); // Windows 10 · 11 모두 10.0
    CHECK(!p.buildNumber.empty());
#endif
}

TEST_CASE("information: repeated queries return the same cached object") {
    CHECK(&platformInfo() == &platformInfo());
    CHECK(&capabilities() == &capabilities());
    CHECK(&runtimeEnvironment() == &runtimeEnvironment());
}

TEST_CASE("information: runtime environment is plausible") {
    const auto& r = runtimeEnvironment();
    if (test::runningInCI()) {
        CHECK(r.continuousIntegration);
    }
#if !defined(__linux__)
    CHECK(!r.container.has_value());
    CHECK(!r.wsl.has_value());
#endif
    MESSAGE("vm=" << std::string(r.virtualMachine ? (*r.virtualMachine ? "yes" : "no") : "unknown") << " hypervisor='"
                  << r.hypervisorVendor << "' graphical=" << r.graphicalSession << " session=" << r.sessionType);
}

TEST_CASE("information: native platform and names") {
    const auto n = nativePlatform();
    CHECK(!n.backend.empty());
    CHECK(!n.apiFamily.empty());
    CHECK(operatingSystemName(OperatingSystem::Windows) == "windows");
    CHECK(architectureName(Architecture::Arm64) == "arm64");
    for (u32 c = 0; c < static_cast<u32>(Capability::Count); ++c) {
        CHECK(!capabilityName(static_cast<Capability>(c)).empty());
    }
}

TEST_CASE("information: debugger query succeeds or is explicitly unsupported") {
    auto d = isDebuggerAttached();
    if (!d) {
        CHECK(d.error().code == PlatformErrorCode::Unsupported);
    }
}
