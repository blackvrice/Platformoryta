// Clipboard 모듈 — 공통 부분: 인자 검증 · 직렬화 (Backend 는 선택 모듈).

#include <mutex>

#include <platformoryta/clipboard/Clipboard.hpp>

#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::clipboard {

namespace be = detail::backend;

namespace {
std::mutex& clipboardMutex() {
    static std::mutex m;
    return m;
}
Result<void> validFormat(std::string_view format) {
    if (format.empty() || format.size() > 255 || format.find('\0') != std::string_view::npos) {
        return makeError(PlatformErrorCode::InvalidArgument, "invalid clipboard format name", std::string(format));
    }
    return {};
}
} // namespace

Result<void> availability() {
    return be::clipboardAvailability();
}

Result<std::vector<std::string>> formats() {
    std::lock_guard lock(clipboardMutex());
    return be::clipboardFormats();
}

Result<bool> hasText() {
    auto f = formats();
    if (!f) {
        return std::unexpected(std::move(f).error());
    }
    for (const auto& name : *f) {
        if (name == kTextFormat) {
            return true;
        }
    }
    return false;
}

Result<std::optional<std::string>> text() {
    std::lock_guard lock(clipboardMutex());
    return be::clipboardText();
}

Result<void> setText(std::string_view utf8) {
    if (utf8.find('\0') != std::string_view::npos) {
        return makeError(PlatformErrorCode::InvalidArgument, "clipboard text contains NUL");
    }
    std::lock_guard lock(clipboardMutex());
    return be::clipboardSetText(utf8);
}

Result<std::optional<std::vector<std::byte>>> data(std::string_view format) {
    if (auto v = validFormat(format); !v) {
        return std::unexpected(std::move(v).error());
    }
    std::lock_guard lock(clipboardMutex());
    return be::clipboardData(format);
}

Result<void> setData(std::string_view format, std::span<const std::byte> bytes) {
    if (auto v = validFormat(format); !v) {
        return v;
    }
    std::lock_guard lock(clipboardMutex());
    return be::clipboardSetData(format, bytes);
}

Result<void> clear() {
    std::lock_guard lock(clipboardMutex());
    return be::clipboardClear();
}

} // namespace platformoryta::clipboard
