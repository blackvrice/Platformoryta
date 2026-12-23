// macOS Backend — 표준 디렉터리 (Apple 파일 시스템 프로그래밍 가이드의 고정 위치 · HOME 기준).
//   샌드박스 앱은 HOME 이 컨테이너 (~/Library/Containers/<id>/Data) 를 가리키므로 같은 규칙으로 컨테이너 안의 경로가 된다.

#include <pwd.h>
#include <unistd.h>

#include "MacCommon.hpp"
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
    if (::getpwuid_r(::geteuid(), &pw, buf.data(), buf.size(), &found) == 0 && found != nullptr && found->pw_dir != nullptr) {
        return stdfs::path(found->pw_dir);
    }
    return makeError(PlatformErrorCode::NotFound, "HOME is not set and the user has no home directory");
}
Result<stdfs::path> underHome(const char* rel) {
    auto h = home();
    if (!h) {
        return h;
    }
    return *h / rel;
}
} // namespace

Result<std::filesystem::path> standardDirectory(StandardDirectory which) {
    switch (which) {
    case StandardDirectory::Home: return home();
    case StandardDirectory::Desktop: return underHome("Desktop");
    case StandardDirectory::Documents: return underHome("Documents");
    case StandardDirectory::Downloads: return underHome("Downloads");
    case StandardDirectory::Pictures: return underHome("Pictures");
    case StandardDirectory::Music: return underHome("Music");
    case StandardDirectory::Videos: return underHome("Movies");
    case StandardDirectory::Temporary: {
        // 사용자별 임시 폴더 (/var/folders/…/T/) — confstr 가 TMPDIR 보다 믿을 만하다
        char buf[1024] = {};
        if (::confstr(_CS_DARWIN_USER_TEMP_DIR, buf, sizeof(buf)) > 0) {
            return stdfs::path(buf);
        }
        if (const char* t = ::getenv("TMPDIR"); t != nullptr && t[0] == '/') {
            return stdfs::path(t);
        }
        return stdfs::path("/tmp");
    }
    case StandardDirectory::Cache: return underHome("Library/Caches");
    case StandardDirectory::Configuration: return underHome("Library/Preferences");
    case StandardDirectory::ApplicationData: return underHome("Library/Application Support");
    case StandardDirectory::LocalApplicationData: return underHome("Library/Application Support");
    case StandardDirectory::SharedData: return stdfs::path("/Library/Application Support");
    case StandardDirectory::System: return stdfs::path("/System/Library");
    }
    return makeError(PlatformErrorCode::InvalidArgument, "unknown standard directory");
}

} // namespace platformoryta::detail::backend
