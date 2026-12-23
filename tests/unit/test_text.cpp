#include <doctest/doctest.h>

#include <platformoryta/filesystem/FileSystem.hpp>

#include "internal/Text.hpp"

using namespace platformoryta;

TEST_CASE("text: trim · lower · iequals · split") {
    CHECK(detail::trim("  a b \t\n") == "a b");
    CHECK(detail::trim("") == "");
    CHECK(detail::toLower("HeLLo-1") == "hello-1");
    CHECK(detail::iequals("PATHEXT", "PathExt"));
    CHECK(!detail::iequals("abc", "abcd"));
    const auto parts = detail::split("a;;b;", ';');
    REQUIRE(parts.size() == 4);
    CHECK(parts[0] == "a");
    CHECK(parts[1] == "");
    CHECK(parts[2] == "b");
    CHECK(parts[3] == "");
}

TEST_CASE("text: parseNumber rejects garbage and overflow") {
    CHECK(detail::parseNumber<u32>("42") == 42u);
    CHECK(detail::parseNumber<u32>(" 42 ") == 42u); // 앞뒤 공백은 잘라낸다
    CHECK(detail::parseNumber<u32>("4x") == std::nullopt);
    CHECK(detail::parseNumber<u8>("256") == std::nullopt);
    CHECK(detail::parseNumber<u32>("ff", 16) == 255u);
    CHECK(detail::parseNumber<u32>("") == std::nullopt);
}

TEST_CASE("text: parseVersionNumbers takes leading numeric components") {
    const auto v = detail::parseVersionNumbers("6.8.0-45-generic");
    REQUIRE(v.size() >= 3);
    CHECK(v[0] == 6);
    CHECK(v[1] == 8);
    CHECK(v[2] == 0);
}

TEST_CASE("text: environment names and single path components are validated") {
    CHECK(detail::validEnvironmentName("PATH"));
    CHECK(!detail::validEnvironmentName(""));
    CHECK(!detail::validEnvironmentName("A=B"));
    CHECK(!detail::validEnvironmentName(std::string_view("A\0B", 3)));
    CHECK(detail::safeSingleComponent("MyApp"));
    CHECK(!detail::safeSingleComponent(".."));
    CHECK(!detail::safeSingleComponent("."));
    CHECK(!detail::safeSingleComponent("a/b"));
    CHECK(!detail::safeSingleComponent("a\\b"));
    CHECK(!detail::safeSingleComponent("C:"));
}

TEST_CASE("text: UTF-8 path round trip keeps non-ASCII names") {
    const std::string name = "플랫폼/テスト/😀";
    const auto p = filesystem::fromUtf8(name);
    CHECK(filesystem::toUtf8(p) == name);
    CHECK(detail::pathToUtf8(detail::pathFromUtf8(name)) == name);
}

TEST_CASE("text: long path prefix is added only when needed and stripped consistently") {
    const std::string longTail(300, 'x');
#ifdef _WIN32
    const auto shortPath = filesystem::fromUtf8("C:\\short\\path");
    CHECK(filesystem::toNativeLongPath(shortPath) == shortPath); // MAX_PATH 미만은 그대로
    const auto longPath = filesystem::fromUtf8("C:\\dir\\" + longTail);
    const auto native = filesystem::toNativeLongPath(longPath);
    CHECK(filesystem::toUtf8(native).starts_with("\\\\?\\C:\\dir\\"));
    CHECK(filesystem::stripLongPathPrefix(native) == longPath);
    const auto unc = filesystem::toNativeLongPath(filesystem::fromUtf8("\\\\server\\share\\" + longTail));
    CHECK(filesystem::toUtf8(unc).starts_with("\\\\?\\UNC\\server\\share\\"));
    CHECK(filesystem::stripLongPathPrefix(unc) == filesystem::fromUtf8("\\\\server\\share\\" + longTail));
    const auto relative = filesystem::fromUtf8(longTail);
    CHECK(filesystem::toNativeLongPath(relative) == relative); // 상대 경로에는 붙일 수 없다
#else
    const auto p = filesystem::fromUtf8("/dir/" + longTail);
    CHECK(filesystem::toNativeLongPath(p) == p);
    CHECK(filesystem::stripLongPathPrefix(p) == p);
#endif
}
