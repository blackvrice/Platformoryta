// Clipboard 모듈을 빌드에서 뺐을 때 (PLATFORMORYTA_ENABLE_CLIPBOARD=OFF) 의 Backend: 모든 함수가 Unsupported.

#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

namespace {
std::unexpected<PlatformError> disabled() {
    return std::unexpected(PlatformError{PlatformErrorCode::Unsupported, {}, "the Clipboard module was disabled at build time (PLATFORMORYTA_ENABLE_CLIPBOARD=OFF)", {}});
}
} // namespace

Result<void> clipboardAvailability() { return disabled(); }
Result<std::vector<std::string>> clipboardFormats() { return disabled(); }
Result<std::optional<std::string>> clipboardText() { return disabled(); }
Result<void> clipboardSetText(std::string_view) { return disabled(); }
Result<std::optional<std::vector<std::byte>>> clipboardData(std::string_view) { return disabled(); }
Result<void> clipboardSetData(std::string_view, std::span<const std::byte>) { return disabled(); }
Result<void> clipboardClear() { return disabled(); }

} // namespace platformoryta::detail::backend
