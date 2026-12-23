#include <chrono>

#include <doctest/doctest.h>

#include <platformoryta/filesystem/FileSystem.hpp>
#include <platformoryta/path/SystemPath.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::path;
namespace stdfs = std::filesystem;

TEST_CASE("path: executable and application directories") {
    auto exe = executablePath();
    PLATFORMORYTA_REQUIRE_OK(exe);
    CHECK(exe->is_absolute());
    CHECK(stdfs::exists(*exe));
    auto dir = applicationDirectory();
    PLATFORMORYTA_REQUIRE_OK(dir);
    CHECK(*dir == exe->parent_path());
    auto cwd = currentDirectory();
    PLATFORMORYTA_REQUIRE_OK(cwd);
    CHECK(*cwd == stdfs::current_path());
}

TEST_CASE("path: every standard directory is absolute or explicitly unavailable") {
    for (u8 v = 0; v <= static_cast<u8>(StandardDirectory::System); ++v) {
        const auto which = static_cast<StandardDirectory>(v);
        auto p = standardDirectory(which);
        CHECK(!standardDirectoryName(which).empty());
        if (!p) {
            // 사용자 디렉터리가 없는 서비스 계정 · 최소 컨테이너에서는 NotFound/Unavailable 이 정답이다
            CHECK((p.error().code == PlatformErrorCode::NotFound || p.error().code == PlatformErrorCode::Unavailable));
            MESSAGE(standardDirectoryName(which) << ": " << p.error().describe());
            continue;
        }
        CHECK_MESSAGE(p->is_absolute(), standardDirectoryName(which));
    }
    // 항상 있어야 하는 것
    PLATFORMORYTA_CHECK_OK(homeDirectory());
    PLATFORMORYTA_CHECK_OK(temporaryDirectory());
    auto tmp = temporaryDirectory();
    if (tmp) {
        CHECK(stdfs::is_directory(*tmp));
    }
    PLATFORMORYTA_CHECK_OK(systemDirectory());
}

TEST_CASE("path: applicationDirectoryFor validates the name and creates on request") {
    auto bad = applicationDirectoryFor(StandardDirectory::Cache, "../escape");
    REQUIRE(!bad);
    CHECK(bad.error().code == PlatformErrorCode::InvalidArgument);
    auto empty = applicationDirectoryFor(StandardDirectory::Cache, "");
    REQUIRE(!empty);
    CHECK(empty.error().code == PlatformErrorCode::InvalidArgument);

    const std::string name = "PlatformorytaTest-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    auto p = applicationDirectoryFor(StandardDirectory::Cache, name, true);
    PLATFORMORYTA_REQUIRE_OK(p);
    CHECK(stdfs::is_directory(*p));
    CHECK(filesystem::toUtf8(p->filename()) == name);
    std::error_code ec;
    stdfs::remove(*p, ec);
}
