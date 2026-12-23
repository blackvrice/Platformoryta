// Native Dialog 모듈 — 공통 부분 (Backend 는 선택 모듈: 빌드에서 빼면 src/backends/unsupported/Dialog.cpp).

#include <platformoryta/dialog/Dialog.hpp>

#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::dialog {

namespace be = detail::backend;

namespace {
Result<void> validate(const FileDialogOptions& options) {
    for (const auto& f : options.filters) {
        for (const auto& ext : f.extensions) {
            if (ext.empty() || ext.find_first_of(std::string_view("/\\;|\0*?", 7)) != std::string::npos) {
                return makeError(PlatformErrorCode::InvalidArgument, "invalid filter extension (use \"png\", not \"*.png\")",
                                 ext);
            }
        }
    }
    return {};
}

Result<std::optional<std::filesystem::path>> single(be::FileDialogKind kind, const FileDialogOptions& options) {
    if (auto v = validate(options); !v) {
        return std::unexpected(std::move(v).error());
    }
    auto r = be::fileDialog(kind, options);
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    if (r->empty()) {
        return std::optional<std::filesystem::path>{};
    }
    return std::optional<std::filesystem::path>(std::move(r->front()));
}
} // namespace

Result<void> availability() {
    return be::dialogAvailability();
}

Result<std::optional<std::filesystem::path>> openFile(const FileDialogOptions& options) {
    return single(be::FileDialogKind::Open, options);
}

Result<std::vector<std::filesystem::path>> openFiles(const FileDialogOptions& options) {
    if (auto v = validate(options); !v) {
        return std::unexpected(std::move(v).error());
    }
    return be::fileDialog(be::FileDialogKind::OpenMultiple, options);
}

Result<std::optional<std::filesystem::path>> saveFile(const FileDialogOptions& options) {
    return single(be::FileDialogKind::Save, options);
}

Result<std::optional<std::filesystem::path>> selectDirectory(const FileDialogOptions& options) {
    return single(be::FileDialogKind::Directory, options);
}

Result<MessageResponse> showMessage(const MessageDialogOptions& options) {
    return be::messageDialog(options);
}

Result<bool> confirm(std::string_view title, std::string_view message, NativeWindowHandle parent) {
    MessageDialogOptions o;
    o.title = std::string(title);
    o.message = std::string(message);
    o.level = MessageLevel::Question;
    o.buttons = MessageButtons::YesNo;
    o.parent = parent;
    auto r = be::messageDialog(o);
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    return *r == MessageResponse::Yes || *r == MessageResponse::Ok;
}

} // namespace platformoryta::dialog
