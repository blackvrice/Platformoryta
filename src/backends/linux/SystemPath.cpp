// Linux Backend — 표준 디렉터리 (XDG Base Directory · xdg-user-dirs).
//   XDG_*_HOME 은 절대 경로일 때만 쓴다 (명세: 상대 경로는 무시). user-dirs.dirs 의 "$HOME/..." 만 해석한다.

#include <pwd.h>
#include <unistd.h>

#include "../posix/PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using path::StandardDirectory;
namespace stdfs = std::filesystem;

namespace {

Result<stdfs::path> home() {
    if (const char* h = ::getenv("HOME"); h != nullptr && h[0] == '/') {
        return stdfs::path(h);
    }
    long size = ::sysconf(_SC_GETPW_R_SIZE_MAX);
    std::string buf(size > 0 ? static_cast<usize>(size) : 16384, '\0');
    passwd pw{};
    passwd* found = nullptr;
    if (::getpwuid_r(::geteuid(), &pw, buf.data(), buf.size(), &found) == 0 && found != nullptr && found->pw_dir != nullptr &&
        found->pw_dir[0] == '/') {
        return stdfs::path(found->pw_dir);
    }
    return makeError(PlatformErrorCode::NotFound, "HOME is not set and the user has no passwd home directory");
}

Result<stdfs::path> xdgBase(const char* var, const char* fallback) {
    if (const char* v = ::getenv(var); v != nullptr && v[0] == '/') {
        return stdfs::path(v);
    }
    auto h = home();
    if (!h) {
        return h;
    }
    return *h / fallback;
}

// ~/.config/user-dirs.dirs: XDG_DOWNLOAD_DIR="$HOME/Downloads"
Result<stdfs::path> userDir(const char* key, const char* fallback) {
    auto h = home();
    if (!h) {
        return h;
    }
    auto config = xdgBase("XDG_CONFIG_HOME", ".config");
    if (config) {
        if (auto content = posix::readSmallFile((*config / "user-dirs.dirs").c_str())) {
            for (auto line : split(*content, '\n')) {
                line = trim(line);
                if (line.empty() || line.front() == '#' || !line.starts_with(key)) {
                    continue;
                }
                auto rest = trim(line.substr(std::string_view(key).size()));
                if (rest.empty() || rest.front() != '=') {
                    continue;
                }
                rest = trim(rest.substr(1));
                if (rest.size() >= 2 && rest.front() == '"' && rest.back() == '"') {
                    rest = rest.substr(1, rest.size() - 2);
                }
                std::string value;
                for (usize i = 0; i < rest.size(); ++i) {
                    if (rest[i] == '\\' && i + 1 < rest.size()) {
                        ++i;
                    }
                    value.push_back(rest[i]);
                }
                if (value.starts_with("$HOME")) {
                    return *h / stdfs::path(value.substr(5)).relative_path();
                }
                if (!value.empty() && value.front() == '/') {
                    return stdfs::path(value);
                }
            }
        }
    }
    return *h / fallback;
}

} // namespace

Result<std::filesystem::path> standardDirectory(StandardDirectory which) {
    switch (which) {
    case StandardDirectory::Home: return home();
    case StandardDirectory::Desktop: return userDir("XDG_DESKTOP_DIR", "Desktop");
    case StandardDirectory::Documents: return userDir("XDG_DOCUMENTS_DIR", "Documents");
    case StandardDirectory::Downloads: return userDir("XDG_DOWNLOAD_DIR", "Downloads");
    case StandardDirectory::Pictures: return userDir("XDG_PICTURES_DIR", "Pictures");
    case StandardDirectory::Music: return userDir("XDG_MUSIC_DIR", "Music");
    case StandardDirectory::Videos: return userDir("XDG_VIDEOS_DIR", "Videos");
    case StandardDirectory::Temporary: {
        if (const char* t = ::getenv("TMPDIR"); t != nullptr && t[0] == '/') {
            return stdfs::path(t);
        }
        return stdfs::path("/tmp");
    }
    case StandardDirectory::Cache: return xdgBase("XDG_CACHE_HOME", ".cache");
    case StandardDirectory::Configuration: return xdgBase("XDG_CONFIG_HOME", ".config");
    case StandardDirectory::ApplicationData: return xdgBase("XDG_DATA_HOME", ".local/share");
    case StandardDirectory::LocalApplicationData: return xdgBase("XDG_DATA_HOME", ".local/share");
    case StandardDirectory::SharedData: {
        // XDG_DATA_DIRS 의 첫 절대 경로 (기본 /usr/local/share:/usr/share)
        if (const char* v = ::getenv("XDG_DATA_DIRS"); v != nullptr) {
            for (auto part : split(v, ':')) {
                if (!part.empty() && part.front() == '/') {
                    return stdfs::path(std::string(part));
                }
            }
        }
        return stdfs::path("/usr/local/share");
    }
    case StandardDirectory::System: return stdfs::path("/usr/lib");
    }
    return makeError(PlatformErrorCode::InvalidArgument, "unknown standard directory");
}

} // namespace platformoryta::detail::backend
