#include <string>

#include <doctest/doctest.h>

#include <platformoryta/Version.hpp>
#include <platformoryta/information/PlatformInfo.hpp>

using namespace platformoryta;

TEST_CASE("version: header, runtime and SDK constants agree") {
    CHECK(PLATFORMORYTA_VERSION_MAJOR == 0);
    CHECK(PLATFORMORYTA_VERSION_MINOR == 1);
    CHECK(PLATFORMORYTA_VERSION_PATCH == 0);
    CHECK(std::string(PLATFORMORYTA_VERSION_STRING) == "0.1.0");
    const auto v = information::sdkVersion();
    CHECK(v.major == information::kSdkVersion.major);
    CHECK(v.minor == information::kSdkVersion.minor);
    CHECK(v.patch == information::kSdkVersion.patch);
    CHECK(information::sdkVersionString() == PLATFORMORYTA_VERSION_STRING);
}

TEST_CASE("version: build info reports the configuration the library was built with") {
    const auto& b = information::buildInfo();
    CHECK(!b.compilerId.empty());
    CHECK(b.sdkVersion == std::string_view(PLATFORMORYTA_VERSION_STRING));
    CHECK(!b.backend.empty());
    CHECK(b.sdkDebugBuild == information::kCallerDebugBuild); // 테스트는 라이브러리와 같은 구성으로 빌드된다
    CHECK(!b.axiontelaVersion.empty());
}

TEST_CASE("version: PlatformVersion formatting omits a zero build") {
    information::PlatformVersion v{10, 0, 26100, 0};
    CHECK(v.toString() == "10.0.26100");
    information::PlatformVersion w{10, 0, 26100, 4351};
    CHECK(w.toString() == "10.0.26100.4351");
    CHECK(v < w);
}
