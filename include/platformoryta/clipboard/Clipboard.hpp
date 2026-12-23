#pragma once
// 클립보드 (Clipboard 모듈 — 선택, PLATFORMORYTA_ENABLE_CLIPBOARD). docs/API.md "clipboard"
//
//   using namespace platformoryta::clipboard;
//   (void)setText("안녕하세요");
//   if (auto t = text(); t && *t) std::println("{}", **t);
//   (void)setData("application/x-myapp", bytes);     // 사용자 정의 형식 (이진)
//
// 형식 이름: 텍스트는 kTextFormat ("text/plain;charset=utf-8") 로 통일한다. 사용자 정의 형식은 MIME 모양 문자열 —
//   Windows RegisterClipboardFormatW(이름), macOS 같은 이름의 UTI/pasteboard 형식, Linux MIME 대상.
// Backend: Windows OpenClipboard (CF_UNICODETEXT, 다른 프로세스가 열고 있으면 짧게 재시도 후 ResourceBusy),
//          macOS NSPasteboard, Linux Wayland wl-copy/wl-paste · X11 xclip → xsel (셸 없이 실행; X11 선택은 소유 프로세스가 살아 있어야
//          하므로 도구가 그 역할을 한다). 도구가 없거나 표시 서버가 없으면 Unavailable.
// 스레드 안전: 함수끼리는 내부 잠금으로 직렬화된다. 클립보드는 시스템 전역이라 다른 프로그램이 언제든 바꿀 수 있다.

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::clipboard {

inline constexpr std::string_view kTextFormat = "text/plain;charset=utf-8";

[[nodiscard]] PLATFORMORYTA_API Result<void> availability();
// 지금 클립보드에 있는 형식 이름들 (텍스트가 있으면 kTextFormat 을 포함한다)
[[nodiscard]] PLATFORMORYTA_API Result<std::vector<std::string>> formats();
[[nodiscard]] PLATFORMORYTA_API Result<bool> hasText();
// 텍스트가 없으면 nullopt
[[nodiscard]] PLATFORMORYTA_API Result<std::optional<std::string>> text();
[[nodiscard]] PLATFORMORYTA_API Result<void> setText(std::string_view utf8);
[[nodiscard]] PLATFORMORYTA_API Result<std::optional<std::vector<std::byte>>> data(std::string_view format);
[[nodiscard]] PLATFORMORYTA_API Result<void> setData(std::string_view format, std::span<const std::byte> bytes);
[[nodiscard]] PLATFORMORYTA_API Result<void> clear();

} // namespace platformoryta::clipboard
