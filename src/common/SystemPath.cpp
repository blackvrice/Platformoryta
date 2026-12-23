// System Path 모듈 — 실행 파일 경로는 Axiontela, 표준 디렉터리는 Backend.

#include <system_error>

#include <axiontela/platform/AppPaths.hpp>

#include <platformoryta/environment/Environment.hpp>
#include <platformoryta/path/SystemPath.hpp>

#include "internal/Backend.hpp"
#include "internal/Text.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::path {

namespace stdfs = std::filesystem;

Result<stdfs::path> executablePath() {
    stdfs::path p = axiontela::platform::executablePath();
    if (p.empty()) {
        return makeError(PlatformErrorCode::Unavailable, "executable path is not available");
    }
    return p;
}

Result<stdfs::path> applicationDirectory() {
    auto exe = executablePath();
    if (!exe) {
        return exe;
    }
    return exe->parent_path();
}

Result<stdfs::path> currentDirectory() {
    return environment::currentDirectory();
}

Result<stdfs::path> standardDirectory(StandardDirectory which) {
    return detail::backend::standardDirectory(which);
}

Result<stdfs::path> applicationDirectoryFor(StandardDirectory base, std::string_view appName, bool create) {
    if (!detail::safeSingleComponent(appName)) {
        return makeError(PlatformErrorCode::InvalidArgument, "application name must be a single path component",
                         std::string(appName));
    }
    auto dir = standardDirectory(base);
    if (!dir) {
        return dir;
    }
    stdfs::path out = *dir / detail::pathFromUtf8(appName);
    if (create) {
        std::error_code ec;
        stdfs::create_directories(out, ec);
        if (ec) {
#if defined(_WIN32)
            const NativeErrorCode native{ErrorCategory::Win32, ec.value()};
#else
            const NativeErrorCode native{ErrorCategory::Posix, ec.value()};
#endif
            return nativeError(native, "cannot create directory", detail::pathToUtf8(out));
        }
    }
    return out;
}

std::string_view standardDirectoryName(StandardDirectory which) noexcept {
    switch (which) {
    case StandardDirectory::Home: return "home";
    case StandardDirectory::Desktop: return "desktop";
    case StandardDirectory::Documents: return "documents";
    case StandardDirectory::Downloads: return "downloads";
    case StandardDirectory::Pictures: return "pictures";
    case StandardDirectory::Music: return "music";
    case StandardDirectory::Videos: return "videos";
    case StandardDirectory::Temporary: return "temporary";
    case StandardDirectory::Cache: return "cache";
    case StandardDirectory::Configuration: return "configuration";
    case StandardDirectory::ApplicationData: return "application-data";
    case StandardDirectory::LocalApplicationData: return "local-application-data";
    case StandardDirectory::SharedData: return "shared-data";
    case StandardDirectory::System: return "system";
    }
    return "unknown";
}

} // namespace platformoryta::path
