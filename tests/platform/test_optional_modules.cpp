// 선택 모듈을 뺀 빌드 (headless 프리셋) 에서 모든 함수가 Unsupported 를 돌려주는지, 포함된 빌드에서는
// Unsupported 가 아닌지 (Unavailable 은 환경 문제로 허용) 확인한다.

#include <doctest/doctest.h>

#include <platformoryta/Config.hpp>
#include <platformoryta/clipboard/Clipboard.hpp>
#include <platformoryta/dialog/Dialog.hpp>
#include <platformoryta/integration/Integration.hpp>

using namespace platformoryta;

namespace {
template <class R>
void expectDisabled(const R& r, bool compiledIn) {
    if (compiledIn) {
        if (!r) {
            CHECK(r.error().code != PlatformErrorCode::Unsupported);
        }
    } else {
        REQUIRE(!r);
        CHECK(r.error().code == PlatformErrorCode::Unsupported);
    }
}
} // namespace

TEST_CASE("optional modules: disabled modules report Unsupported everywhere") {
    expectDisabled(dialog::availability(), PLATFORMORYTA_HAS_DIALOG);
    expectDisabled(clipboard::availability(), PLATFORMORYTA_HAS_CLIPBOARD);
    expectDisabled(integration::availability(), PLATFORMORYTA_HAS_INTEGRATION);
    if (!PLATFORMORYTA_HAS_CLIPBOARD) {
        expectDisabled(clipboard::text(), false);
        expectDisabled(clipboard::setText("x"), false);
        expectDisabled(clipboard::formats(), false);
        expectDisabled(clipboard::clear(), false);
    }
    if (!PLATFORMORYTA_HAS_INTEGRATION) {
        expectDisabled(integration::showNotification({"t", "b", "a"}), false);
        expectDisabled(integration::openUrl("https://example.com"), false);
    }
    if (!PLATFORMORYTA_HAS_DIALOG) {
        expectDisabled(dialog::openFile(), false);
        expectDisabled(dialog::showMessage({.title = "t", .message = "m", .level = {}, .buttons = {}, .parent = {}}), false);
    }
}
