#include <algorithm>

#include <doctest/doctest.h>

#include <platformoryta/environment/Environment.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::environment;

TEST_CASE("environment: set, read, overwrite and remove (UTF-8)") {
    const std::string name = "PLATFORMORYTA_ENV_TEST";
    PLATFORMORYTA_REQUIRE_OK(setVariable(name, "첫 번째"));
    CHECK(variable(name) == "첫 번째");
    PLATFORMORYTA_REQUIRE_OK(setVariable(name, "second", false)); // overwrite=false: 그대로
    CHECK(variable(name) == "첫 번째");
    PLATFORMORYTA_REQUIRE_OK(setVariable(name, "second"));
    CHECK(variable(name) == "second");
    auto list = variables();
    PLATFORMORYTA_REQUIRE_OK(list);
    CHECK(std::any_of(list->begin(), list->end(), [&](const EnvironmentVariable& v) { return v.name == name && v.value == "second"; }));
    const auto ordered = [](const EnvironmentVariable& a, const EnvironmentVariable& b) {
#if defined(_WIN32)
        auto lower = [](std::string s) {
            for (auto& c : s) c = static_cast<char>((c >= 'A' && c <= 'Z') ? c + 32 : c);
            return s;
        };
        return lower(a.name) < lower(b.name);
#else
        return a.name < b.name;
#endif
    };
    CHECK(std::is_sorted(list->begin(), list->end(), ordered));
    PLATFORMORYTA_REQUIRE_OK(removeVariable(name));
    CHECK(!variable(name).has_value());
    PLATFORMORYTA_REQUIRE_OK(removeVariable(name)); // 없는 변수 삭제도 성공
}

TEST_CASE("environment: empty values are distinct from missing ones") {
    PLATFORMORYTA_REQUIRE_OK(setVariable("PLATFORMORYTA_EMPTY", ""));
#if defined(_WIN32)
    // Windows 는 빈 값을 저장할 수 있다 (SetEnvironmentVariableW 에 L"")
#endif
    auto v = variable("PLATFORMORYTA_EMPTY");
    REQUIRE(v.has_value());
    CHECK(v->empty());
    PLATFORMORYTA_REQUIRE_OK(removeVariable("PLATFORMORYTA_EMPTY"));
}

TEST_CASE("environment: invalid names are rejected") {
    for (std::string_view bad : {std::string_view(""), std::string_view("A=B"), std::string_view("A\0B", 3)}) {
        auto r = setVariable(bad, "x");
        REQUIRE(!r);
        CHECK(r.error().code == PlatformErrorCode::InvalidArgument);
    }
    auto nulValue = setVariable("PLATFORMORYTA_OK", std::string_view("a\0b", 3));
    REQUIRE(!nulValue);
    CHECK(nulValue.error().code == PlatformErrorCode::InvalidArgument);
}

TEST_CASE("environment: command line, host, user, locale and time zone") {
    auto args = commandLineArguments();
    PLATFORMORYTA_REQUIRE_OK(args);
    REQUIRE(!args->empty());
    CHECK(std::any_of(args->begin(), args->end(), [](const std::string& a) { return a.find("no-intro") != std::string::npos; }));
    auto host = hostName();
    PLATFORMORYTA_REQUIRE_OK(host);
    CHECK(!host->empty());
    auto user = userName();
    PLATFORMORYTA_REQUIRE_OK(user);
    CHECK(!user->empty());
    auto loc = locale();
    PLATFORMORYTA_REQUIRE_OK(loc);
    CHECK(!loc->native.empty());
    auto tz = timeZone();
    PLATFORMORYTA_REQUIRE_OK(tz);
    CHECK(std::chrono::abs(tz->utcOffset) <= std::chrono::hours(14));
    MESSAGE("locale=" << loc->name << " (" << loc->native << ") tz=" << tz->ianaName << " / " << tz->nativeName);
}

TEST_CASE("environment: current directory can be changed and restored") {
    test::TempDir dir;
    auto before = currentDirectory();
    PLATFORMORYTA_REQUIRE_OK(before);
    const auto target = dir / test::unicodeName();
    std::filesystem::create_directory(target);
    PLATFORMORYTA_REQUIRE_OK(setCurrentDirectory(target));
    auto now = currentDirectory();
    PLATFORMORYTA_REQUIRE_OK(now);
    CHECK(std::filesystem::equivalent(*now, target));
    PLATFORMORYTA_REQUIRE_OK(setCurrentDirectory(*before));
    auto missing = setCurrentDirectory(dir / "missing");
    REQUIRE(!missing);
    CHECK(missing.error().code == PlatformErrorCode::NotFound);
}
