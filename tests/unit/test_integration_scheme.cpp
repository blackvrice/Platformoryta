#include <doctest/doctest.h>

#include <platformoryta/integration/Integration.hpp>

using platformoryta::integration::urlScheme;

TEST_CASE("integration: urlScheme follows RFC 3986 and lower-cases") {
    CHECK(urlScheme("https://example.com") == "https");
    CHECK(urlScheme("HTTP://EXAMPLE.COM") == "http");
    CHECK(urlScheme("mailto:someone@example.com") == "mailto");
    CHECK(urlScheme("x-custom+v1.2:payload") == "x-custom+v1.2");
    CHECK(urlScheme("no-scheme") == "");
    CHECK(urlScheme(":empty") == "");
    CHECK(urlScheme("1http://x") == "");
    CHECK(urlScheme("ht tp://x") == "");
    CHECK(urlScheme("C:\\Windows\\notepad.exe") == ""); // 드라이브 문자는 scheme 이 아니다
}

TEST_CASE("integration: openUrl rejects schemes outside the allowlist before touching the OS") {
    using namespace platformoryta;
    auto r = integration::openUrl("file:///etc/passwd");
    REQUIRE(!r);
    // 모듈을 뺀 빌드는 Unsupported 가 먼저일 수 있다. 포함된 빌드는 PermissionDenied (OS 호출 전 거부)
    CHECK((r.error().code == PlatformErrorCode::PermissionDenied || r.error().code == PlatformErrorCode::Unsupported));
    auto bad = integration::openUrl("not a url");
    REQUIRE(!bad);
    CHECK((bad.error().code == PlatformErrorCode::InvalidArgument || bad.error().code == PlatformErrorCode::Unsupported));
}
