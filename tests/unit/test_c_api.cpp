#include <cstring>
#include <string>

#include <doctest/doctest.h>

#include <platformoryta/c/platformoryta.h>
#include <platformoryta/Version.hpp>

TEST_CASE("c api: version and enum values are stable") {
    CHECK(platformoryta_c_abi_version() == PLATFORMORYTA_C_ABI_VERSION);
    CHECK(std::string(platformoryta_version_string()) == PLATFORMORYTA_VERSION_STRING);
    CHECK(std::string(platformoryta_error_code_name(PLATFORMORYTA_ERROR_NOT_FOUND)) == "NotFound");
    CHECK(std::string(platformoryta_error_code_name(9999)) == "UnknownError");
#if defined(_WIN32)
    CHECK(platformoryta_operating_system() == PLATFORMORYTA_OS_WINDOWS);
#elif defined(__APPLE__)
    CHECK(platformoryta_operating_system() == PLATFORMORYTA_OS_MACOS);
#elif defined(__linux__)
    CHECK(platformoryta_operating_system() == PLATFORMORYTA_OS_LINUX);
#endif
    CHECK(platformoryta_logical_cores() >= 1);
}

TEST_CASE("c api: monotonic clock does not go backwards") {
    const auto a = platformoryta_monotonic_nanoseconds();
    const auto b = platformoryta_monotonic_nanoseconds();
    CHECK(b >= a);
}

TEST_CASE("c api: buffer protocol reports the required size") {
    REQUIRE(platformoryta_set_environment_variable("PLATFORMORYTA_C_TEST", "값-value") == PLATFORMORYTA_OK);
    size_t required = 0;
    CHECK(platformoryta_get_environment_variable("PLATFORMORYTA_C_TEST", nullptr, 0, &required) ==
          PLATFORMORYTA_ERROR_RESOURCE_EXHAUSTED);
    CHECK(required == std::strlen("값-value") + 1);
    std::string buf(required, '\0');
    CHECK(platformoryta_get_environment_variable("PLATFORMORYTA_C_TEST", buf.data(), buf.size(), &required) == PLATFORMORYTA_OK);
    CHECK(std::string(buf.c_str()) == "값-value");

    CHECK(platformoryta_get_environment_variable("PLATFORMORYTA_C_TEST_MISSING_ZZZ", buf.data(), buf.size(), &required) ==
          PLATFORMORYTA_ERROR_NOT_FOUND);
    CHECK(platformoryta_get_environment_variable(nullptr, buf.data(), buf.size(), &required) ==
          PLATFORMORYTA_ERROR_INVALID_ARGUMENT);
    CHECK(platformoryta_set_environment_variable("BAD=NAME", "x") == PLATFORMORYTA_ERROR_INVALID_ARGUMENT);

    char path[4096];
    CHECK(platformoryta_executable_path(path, sizeof(path), &required) == PLATFORMORYTA_OK);
    CHECK(std::strlen(path) + 1 == required);
    char host[512];
    CHECK(platformoryta_host_name(host, sizeof(host), &required) == PLATFORMORYTA_OK);
    CHECK(std::strlen(host) > 0);
}
