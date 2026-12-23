// System Integration 모듈 — 공통 부분: URL scheme 검사 · 경로 확인 (Backend 는 선택 모듈).

#include <algorithm>
#include <system_error>

#include <platformoryta/integration/Integration.hpp>
#include <platformoryta/path/SystemPath.hpp>

#include "internal/Backend.hpp"
#include "internal/Text.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::integration {

namespace be = detail::backend;
namespace stdfs = std::filesystem;

std::string urlScheme(std::string_view url) {
    // RFC 3986: scheme = ALPHA *( ALPHA / DIGIT / "+" / "-" / "." ) ":"
    const usize colon = url.find(':');
    if (colon == std::string_view::npos || colon == 0) {
        return {};
    }
    const std::string_view scheme = url.substr(0, colon);
    if (!((scheme[0] >= 'a' && scheme[0] <= 'z') || (scheme[0] >= 'A' && scheme[0] <= 'Z'))) {
        return {};
    }
    for (char c : scheme) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '+' ||
                        c == '-' || c == '.';
        if (!ok) {
            return {};
        }
    }
    if (scheme.size() == 1) {
        return {}; // "C:\path" 같은 Windows 드라이브 문자
    }
    return detail::toLower(scheme);
}

namespace {
Result<stdfs::path> existingAbsolute(const stdfs::path& p, bool wantDirectory) {
    if (p.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "empty path");
    }
    std::error_code ec;
    stdfs::path abs = stdfs::absolute(p, ec);
    if (ec) {
        return makeError(PlatformErrorCode::InvalidArgument, "cannot make path absolute", detail::pathToUtf8(p));
    }
    const auto st = stdfs::status(abs, ec);
    if (ec || !stdfs::exists(st)) {
        return makeError(PlatformErrorCode::NotFound, "path does not exist", detail::pathToUtf8(p));
    }
    if (wantDirectory && !stdfs::is_directory(st)) {
        return makeError(PlatformErrorCode::InvalidArgument, "not a directory", detail::pathToUtf8(p));
    }
    return abs.lexically_normal();
}
} // namespace

Result<void> availability() {
    return be::integrationAvailability();
}

Result<void> openUrl(std::string_view url, const OpenUrlOptions& options) {
    if (url.empty() || url.size() > 32768 || url.find_first_of(std::string_view("\0\r\n", 3)) != std::string_view::npos) {
        return makeError(PlatformErrorCode::InvalidArgument, "invalid URL");
    }
    const std::string scheme = urlScheme(url);
    if (scheme.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "URL has no scheme", std::string(url));
    }
    const bool allowed = std::any_of(options.allowedSchemes.begin(), options.allowedSchemes.end(),
                                     [&](const std::string& s) { return detail::toLower(s) == scheme; });
    if (!allowed) {
        return makeError(PlatformErrorCode::PermissionDenied, "URL scheme is not allowed: " + scheme, std::string(url));
    }
    return be::openUrl(url);
}

Result<void> openFile(const stdfs::path& file, const OpenFileOptions& options) {
    auto abs = existingAbsolute(file, false);
    if (!abs) {
        return std::unexpected(std::move(abs).error());
    }
    return be::openFile(*abs, options.allowExecutable);
}

Result<void> openDirectory(const stdfs::path& directory) {
    auto abs = existingAbsolute(directory, true);
    if (!abs) {
        return std::unexpected(std::move(abs).error());
    }
    return be::openDirectory(*abs);
}

Result<void> openFileManager(const stdfs::path& location) {
    if (location.empty()) {
        auto home = path::homeDirectory();
        if (!home) {
            return std::unexpected(std::move(home).error());
        }
        return openDirectory(*home);
    }
    return openDirectory(location);
}

Result<void> revealInFileManager(const stdfs::path& item) {
    auto abs = existingAbsolute(item, false);
    if (!abs) {
        return std::unexpected(std::move(abs).error());
    }
    return be::revealInFileManager(*abs);
}

Result<void> openTerminal(const stdfs::path& workingDirectory) {
    stdfs::path dir = workingDirectory;
    if (dir.empty()) {
        auto home = path::homeDirectory();
        if (!home) {
            return std::unexpected(std::move(home).error());
        }
        dir = *home;
    }
    auto abs = existingAbsolute(dir, true);
    if (!abs) {
        return std::unexpected(std::move(abs).error());
    }
    return be::openTerminal(*abs);
}

Result<void> showNotification(const Notification& notification) {
    if (notification.title.empty() && notification.body.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "notification has no text");
    }
    for (const std::string* s : {&notification.title, &notification.body, &notification.applicationName}) {
        if (s->find('\0') != std::string::npos) {
            return makeError(PlatformErrorCode::InvalidArgument, "notification text contains NUL");
        }
    }
    return be::showNotification(notification);
}

} // namespace platformoryta::integration
