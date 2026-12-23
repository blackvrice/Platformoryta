// Native Dialog 모듈을 빌드에서 뺐을 때 (PLATFORMORYTA_ENABLE_DIALOG=OFF) 의 Backend: 모든 함수가 Unsupported.

#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

namespace {
std::unexpected<PlatformError> disabled() {
    return std::unexpected(PlatformError{PlatformErrorCode::Unsupported, {}, "the Native Dialog module was disabled at build time (PLATFORMORYTA_ENABLE_DIALOG=OFF)", {}});
}
} // namespace

Result<void> dialogAvailability() { return disabled(); }
Result<std::vector<std::filesystem::path>> fileDialog(FileDialogKind, const dialog::FileDialogOptions&) { return disabled(); }
Result<dialog::MessageResponse> messageDialog(const dialog::MessageDialogOptions&) { return disabled(); }

} // namespace platformoryta::detail::backend
