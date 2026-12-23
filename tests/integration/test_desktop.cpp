// Native Dialog · Clipboard · System Integration. 대화형 동작 (다이얼로그를 띄우거나 브라우저를 여는 것) 은 사람이 없는
// 테스트에서 실행하지 않는다 — 대신 가용성 · 인자 검증 · Unsupported/Unavailable 의 정확성을 확인한다.
// 클립보드는 대화형 데스크톱이 있을 때 실제로 읽고 쓴다 (원래 내용은 복원한다).

#include <cstring>

#include <doctest/doctest.h>

#include <platformoryta/Config.hpp>
#include <platformoryta/clipboard/Clipboard.hpp>
#include <platformoryta/dialog/Dialog.hpp>
#include <platformoryta/integration/Integration.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;

TEST_CASE("dialog: availability is accurate and arguments are validated before showing anything") {
    auto a = dialog::availability();
#if !PLATFORMORYTA_HAS_DIALOG
    REQUIRE(!a);
    CHECK(a.error().code == PlatformErrorCode::Unsupported);
#else
    if (!a) {
        CHECK(a.error().code == PlatformErrorCode::Unavailable);
    }
#endif
    dialog::FileDialogOptions bad;
    bad.filters = {{"Images", {"*.png"}}};
    auto r = dialog::openFile(bad);
    REQUIRE(!r);
    CHECK((r.error().code == PlatformErrorCode::InvalidArgument || r.error().code == PlatformErrorCode::Unsupported));
}

TEST_CASE("clipboard: text and custom data round trip when a desktop is available") {
    auto a = clipboard::availability();
#if !PLATFORMORYTA_HAS_CLIPBOARD
    REQUIRE(!a);
    CHECK(a.error().code == PlatformErrorCode::Unsupported);
    return;
#else
    if (!a) {
        CHECK(a.error().code == PlatformErrorCode::Unavailable);
        MESSAGE("clipboard unavailable here: " << a.error().describe());
        return;
    }
    auto original = clipboard::text();
    auto set = clipboard::setText("클립보드 테스트 ✓");
    if (!set && set.error().code == PlatformErrorCode::ResourceBusy) {
        MESSAGE("clipboard held by another process; skipping round trip");
        return;
    }
    PLATFORMORYTA_REQUIRE_OK(set);
    auto t = clipboard::text();
    PLATFORMORYTA_REQUIRE_OK(t);
    REQUIRE(t->has_value());
    CHECK(**t == "클립보드 테스트 ✓");
    auto has = clipboard::hasText();
    PLATFORMORYTA_REQUIRE_OK(has);
    CHECK(*has);

    const char payload[] = {'\x00', '\x01', '\xFF', 'z'};
    const auto bytes = std::as_bytes(std::span<const char>(payload, 4));
    auto setData = clipboard::setData("application/x-platformoryta-test", bytes);
    PLATFORMORYTA_REQUIRE_OK(setData);
    auto data = clipboard::data("application/x-platformoryta-test");
    PLATFORMORYTA_REQUIRE_OK(data);
    REQUIRE(data->has_value());
    REQUIRE((*data)->size() >= 4); // Windows HGLOBAL 은 할당 단위로 커질 수 있다
    CHECK(std::memcmp((*data)->data(), payload, 4) == 0);
    auto formats = clipboard::formats();
    PLATFORMORYTA_REQUIRE_OK(formats);
    CHECK(std::find(formats->begin(), formats->end(), "application/x-platformoryta-test") != formats->end());

    PLATFORMORYTA_REQUIRE_OK(clipboard::clear());
    auto cleared = clipboard::text();
    PLATFORMORYTA_REQUIRE_OK(cleared);
    CHECK(!cleared->has_value());

    if (original && original->has_value()) {
        (void)clipboard::setText(**original);
    }
#endif
}

TEST_CASE("clipboard: invalid format names are rejected") {
    auto r = clipboard::data("");
    REQUIRE(!r);
    CHECK(r.error().code == PlatformErrorCode::InvalidArgument);
    auto nul = clipboard::setText(std::string_view("a\0b", 3));
    REQUIRE(!nul);
    CHECK(nul.error().code == PlatformErrorCode::InvalidArgument);
}

TEST_CASE("integration: argument validation happens before any OS call") {
    auto a = integration::availability();
#if !PLATFORMORYTA_HAS_INTEGRATION
    REQUIRE(!a);
    CHECK(a.error().code == PlatformErrorCode::Unsupported);
#else
    if (!a) {
        CHECK(a.error().code == PlatformErrorCode::Unavailable);
    }
#endif
    test::TempDir dir;
    auto missing = integration::openFile(dir / "missing.txt");
    REQUIRE(!missing);
    CHECK((missing.error().code == PlatformErrorCode::NotFound || missing.error().code == PlatformErrorCode::Unsupported));
    auto notDir = integration::openDirectory(dir / "missing");
    REQUIRE(!notDir);
#if PLATFORMORYTA_HAS_INTEGRATION
    // 실행 파일 형식은 allowExecutable 없이 열지 않는다 (OS 를 부르기 전에 거부되어 아무것도 실행되지 않는다)
#if defined(_WIN32)
    test::writeText(dir / "evil.bat", "@echo off");
    auto exe = integration::openFile(dir / "evil.bat");
#else
    test::writeText(dir / "evil.sh", "#!/bin/sh\n");
    std::filesystem::permissions(dir / "evil.sh", std::filesystem::perms::owner_all);
    auto exe = integration::openFile(dir / "evil.sh");
#endif
    REQUIRE(!exe);
    CHECK((exe.error().code == PlatformErrorCode::PermissionDenied || exe.error().code == PlatformErrorCode::Unavailable));
#endif
}
