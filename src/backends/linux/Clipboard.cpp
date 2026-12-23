// Linux Backend — 클립보드 (Wayland wl-clipboard · X11 xclip → xsel). 셸 없이 실행한다.
//   X11 · Wayland 의 클립보드는 "소유 프로그램이 살아서 요청에 답하는" 구조라, 설정 도구가 백그라운드에 남아 선택을 지킨다.
//   xsel 은 텍스트만 다룬다 — 사용자 정의 형식은 Unsupported.

#include "DesktopTools.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

namespace ld = detail::linux_desktop;
namespace stdfs = std::filesystem;
using clipboard::kTextFormat;

namespace {

enum class Kind : u8 { Wayland, XClip, XSel };
struct Tools {
    Kind kind;
    stdfs::path get; // wl-paste · xclip · xsel
    stdfs::path set; // wl-copy · xclip · xsel
};

constexpr usize kMaxClipboardBytes = 256u << 20;
constexpr std::chrono::milliseconds kReadTimeout{5000};

Result<Tools> tools() {
    if (ld::hasWayland()) {
        auto paste = ld::findTool({"wl-paste"});
        auto copy = ld::findTool({"wl-copy"});
        if (paste && copy) {
            return Tools{Kind::Wayland, *paste, *copy};
        }
        if (!ld::hasX11()) {
            return ld::noTool("the clipboard on Wayland", "wl-copy and wl-paste (wl-clipboard)");
        }
        // XWayland 가 있으면 X11 도구로 이어간다
    }
    if (ld::hasX11()) {
        if (auto x = ld::findTool({"xclip"})) {
            return Tools{Kind::XClip, *x, *x};
        }
        if (auto s = ld::findTool({"xsel"})) {
            return Tools{Kind::XSel, *s, *s};
        }
        return ld::noTool("the clipboard on X11", "xclip, xsel");
    }
    return ld::noDisplay("the clipboard");
}

// 운영체제 대상 이름 → 공통 이름
std::string waylandType(std::string_view format) {
    return format == kTextFormat ? std::string("text/plain;charset=utf-8") : std::string(format);
}
std::string x11Target(std::string_view format) {
    return format == kTextFormat ? std::string("UTF8_STRING") : std::string(format);
}

bool isTextTarget(std::string_view t) noexcept {
    return t == "UTF8_STRING" || t == "text/plain;charset=utf-8" || t == "text/plain" || t == "STRING" || t == "TEXT" ||
           t == "text/plain;charset=UTF-8";
}

// "비어 있음 · 그 형식 없음" 으로 끝난 읽기인지 (도구가 1 로 끝나고 이렇게 말한다)
bool isEmptyResult(const process::ProcessResult& r) {
    if (r.status.reason != process::ProcessExitStatus::Reason::Exited || r.status.code == 0) {
        return false;
    }
    const std::string e = toLower(r.standardError);
    return e.find("nothing is copied") != std::string::npos || e.find("no selection") != std::string::npos ||
           e.find("not available") != std::string::npos || e.find("no suitable type") != std::string::npos ||
           e.find("clipboard content is not available") != std::string::npos || e.empty();
}

std::unexpected<PlatformError> toolFailed(const process::ProcessResult& r, const stdfs::path& tool) {
    return makeError(PlatformErrorCode::UnknownError,
                     "clipboard program failed (exit " + std::to_string(r.status.code) + "): " + std::string(trim(r.standardError)),
                     pathToUtf8(tool));
}

Result<std::optional<std::string>> read(const Tools& t, std::string_view format) {
    std::vector<std::string> args;
    switch (t.kind) {
    case Kind::Wayland: args = {"--no-newline", "--type", waylandType(format)}; break;
    case Kind::XClip: args = {"-selection", "clipboard", "-o", "-t", x11Target(format)}; break;
    case Kind::XSel:
        if (format != kTextFormat) {
            return makeError(PlatformErrorCode::Unsupported, "xsel only handles text; install xclip for other formats");
        }
        args = {"--clipboard", "--output"};
        break;
    }
    auto r = ld::runTool(t.get, args, std::nullopt, kReadTimeout, kMaxClipboardBytes);
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    if (r->timedOut) {
        return makeError(PlatformErrorCode::Timeout, "the clipboard owner did not answer", pathToUtf8(t.get));
    }
    if (r->outputTruncated) {
        return makeError(PlatformErrorCode::ResourceExhausted, "clipboard content is larger than 256 MiB");
    }
    if (isEmptyResult(*r)) {
        return std::optional<std::string>{};
    }
    if (r->status.code != 0) {
        return toolFailed(*r, t.get);
    }
    if (t.kind == Kind::XSel && r->standardOutput.empty()) {
        return std::optional<std::string>{}; // xsel 은 빈 선택에도 0 으로 끝난다
    }
    return std::optional<std::string>(std::move(r->standardOutput));
}

Result<void> write(const Tools& t, std::string_view format, std::string data) {
    std::vector<std::string> args;
    switch (t.kind) {
    case Kind::Wayland: args = {"--type", waylandType(format)}; break;
    case Kind::XClip: args = {"-selection", "clipboard", "-i", "-t", x11Target(format)}; break;
    case Kind::XSel:
        if (format != kTextFormat) {
            return makeError(PlatformErrorCode::Unsupported, "xsel only handles text; install xclip for other formats");
        }
        args = {"--clipboard", "--input"};
        break;
    }
    auto r = ld::runTool(t.set, args, std::move(data), std::chrono::milliseconds(10000), process::kDefaultMaxOutputBytes, false);
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    if (r->timedOut) {
        return makeError(PlatformErrorCode::Timeout, "clipboard program did not finish", pathToUtf8(t.set));
    }
    if (r->status.reason != process::ProcessExitStatus::Reason::Exited || r->status.code != 0) {
        return makeError(PlatformErrorCode::UnknownError, "clipboard program failed (exit " + std::to_string(r->status.code) + ")",
                         pathToUtf8(t.set));
    }
    return {};
}

} // namespace

Result<void> clipboardAvailability() {
    auto t = tools();
    if (!t) {
        return std::unexpected(std::move(t).error());
    }
    return {};
}

Result<std::vector<std::string>> clipboardFormats() {
    auto t = tools();
    if (!t) {
        return std::unexpected(std::move(t).error());
    }
    std::vector<std::string> out;
    if (t->kind == Kind::XSel) {
        auto text = read(*t, kTextFormat);
        if (!text) {
            return std::unexpected(std::move(text).error());
        }
        if (*text) {
            out.emplace_back(kTextFormat);
        }
        return out;
    }
    const std::vector<std::string> args = t->kind == Kind::Wayland
                                              ? std::vector<std::string>{"--list-types"}
                                              : std::vector<std::string>{"-selection", "clipboard", "-o", "-t", "TARGETS"};
    auto r = ld::runTool(t->get, args, std::nullopt, kReadTimeout);
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    if (r->timedOut) {
        return makeError(PlatformErrorCode::Timeout, "the clipboard owner did not answer", pathToUtf8(t->get));
    }
    if (isEmptyResult(*r)) {
        return out;
    }
    if (r->status.code != 0) {
        return toolFailed(*r, t->get);
    }
    bool text = false;
    for (auto line : split(r->standardOutput, '\n')) {
        line = trim(line);
        if (line.empty() || line == "TARGETS" || line == "TIMESTAMP" || line == "MULTIPLE" || line == "SAVE_TARGETS") {
            continue;
        }
        if (isTextTarget(line)) {
            text = true;
            continue;
        }
        out.emplace_back(line);
    }
    if (text) {
        out.insert(out.begin(), std::string(kTextFormat));
    }
    return out;
}

Result<std::optional<std::string>> clipboardText() {
    auto t = tools();
    if (!t) {
        return std::unexpected(std::move(t).error());
    }
    return read(*t, kTextFormat);
}

Result<void> clipboardSetText(std::string_view utf8) {
    auto t = tools();
    if (!t) {
        return std::unexpected(std::move(t).error());
    }
    return write(*t, kTextFormat, std::string(utf8));
}

Result<std::optional<std::vector<std::byte>>> clipboardData(std::string_view format) {
    auto t = tools();
    if (!t) {
        return std::unexpected(std::move(t).error());
    }
    auto r = read(*t, format);
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    const auto& text = *r;
    if (!text) {
        return std::optional<std::vector<std::byte>>{};
    }
    const auto* p = reinterpret_cast<const std::byte*>(text->data());
    return std::optional<std::vector<std::byte>>(std::vector<std::byte>(p, p + text->size()));
}

Result<void> clipboardSetData(std::string_view format, std::span<const std::byte> bytes) {
    auto t = tools();
    if (!t) {
        return std::unexpected(std::move(t).error());
    }
    return write(*t, format, std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

Result<void> clipboardClear() {
    auto t = tools();
    if (!t) {
        return std::unexpected(std::move(t).error());
    }
    std::vector<std::string> args;
    switch (t->kind) {
    case Kind::Wayland: args = {"--clear"}; break;
    case Kind::XSel: args = {"--clipboard", "--clear"}; break;
    case Kind::XClip:
        if (auto xsel = ld::findTool({"xsel"})) {
            t->set = *xsel;
            args = {"--clipboard", "--clear"};
            break;
        }
        return makeError(PlatformErrorCode::Unsupported, "xclip cannot clear the clipboard; install xsel");
    }
    auto r = ld::runTool(t->set, args, std::nullopt, std::chrono::milliseconds(10000), process::kDefaultMaxOutputBytes, false);
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    if (r->status.code != 0) {
        return makeError(PlatformErrorCode::UnknownError, "clearing the clipboard failed", pathToUtf8(t->set));
    }
    return {};
}

} // namespace platformoryta::detail::backend
