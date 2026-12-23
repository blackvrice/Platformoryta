// System Integration 모듈을 빌드에서 뺐을 때 (PLATFORMORYTA_ENABLE_INTEGRATION=OFF) 의 Backend: 모든 함수가 Unsupported.

#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

namespace {
std::unexpected<PlatformError> disabled() {
    return std::unexpected(PlatformError{PlatformErrorCode::Unsupported, {}, "the System Integration module was disabled at build time (PLATFORMORYTA_ENABLE_INTEGRATION=OFF)", {}});
}
} // namespace

Result<void> integrationAvailability() { return disabled(); }
Result<void> openUrl(std::string_view) { return disabled(); }
Result<void> openFile(const std::filesystem::path&, bool) { return disabled(); }
Result<void> openDirectory(const std::filesystem::path&) { return disabled(); }
Result<void> revealInFileManager(const std::filesystem::path&) { return disabled(); }
Result<void> openTerminal(const std::filesystem::path&) { return disabled(); }
Result<void> showNotification(const integration::Notification&) { return disabled(); }

} // namespace platformoryta::detail::backend
