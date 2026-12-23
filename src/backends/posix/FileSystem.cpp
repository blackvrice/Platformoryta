// POSIX Backend — 파일 메타데이터 · 읽기 전용 · 심볼릭 링크 · 경로 길이 (Linux statx · macOS stat).
// 볼륨 · 파일 시스템 기능 · 숨김 속성은 운영체제별 (src/backends/linux · macos).

#include <climits>

#include <sys/stat.h>
#if defined(__linux__)
#include <sys/sysmacros.h>
#endif

#include "PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace filesystem;
namespace stdfs = std::filesystem;

namespace {

FileType typeFromMode(mode_t m) noexcept {
    if (S_ISREG(m)) return FileType::Regular;
    if (S_ISDIR(m)) return FileType::Directory;
    if (S_ISLNK(m)) return FileType::Symlink;
    if (S_ISBLK(m)) return FileType::BlockDevice;
    if (S_ISCHR(m)) return FileType::CharacterDevice;
    if (S_ISFIFO(m)) return FileType::Fifo;
    if (S_ISSOCK(m)) return FileType::Socket;
    return FileType::Unknown;
}

void fillCommon(FileInfo& info, const struct stat& st) {
    info.type = typeFromMode(st.st_mode);
    info.size = S_ISREG(st.st_mode) || S_ISLNK(st.st_mode) ? static_cast<u64>(st.st_size) : 0;
    info.permissions = static_cast<Permissions>(st.st_mode & 07777);
    info.hardLinkCount = static_cast<u64>(st.st_nlink);
    info.fileId = static_cast<u64>(st.st_ino);
    info.deviceId = static_cast<u64>(st.st_dev);
    info.ownerId = static_cast<u32>(st.st_uid);
    info.groupId = static_cast<u32>(st.st_gid);
#if defined(__APPLE__)
    info.times.modified = posix::fromTimespec(st.st_mtimespec);
    info.times.accessed = posix::fromTimespec(st.st_atimespec);
    info.times.statusChanged = posix::fromTimespec(st.st_ctimespec);
    info.times.created = posix::fromTimespec(st.st_birthtimespec);
    info.attributes.set(FileAttribute::Hidden, (st.st_flags & UF_HIDDEN) != 0);
    info.attributes.set(FileAttribute::Immutable, (st.st_flags & (UF_IMMUTABLE | SF_IMMUTABLE)) != 0);
    info.attributes.set(FileAttribute::AppendOnly, (st.st_flags & (UF_APPEND | SF_APPEND)) != 0);
    info.attributes.set(FileAttribute::Compressed, (st.st_flags & UF_COMPRESSED) != 0);
#else
    info.times.modified = posix::fromTimespec(st.st_mtim);
    info.times.accessed = posix::fromTimespec(st.st_atim);
    info.times.statusChanged = posix::fromTimespec(st.st_ctim);
#endif
    // 읽기 전용: 소유자 쓰기 권한이 없다 (Windows 의 READONLY 속성과 같은 뜻으로 맞춘다)
    info.attributes.set(FileAttribute::ReadOnly, (st.st_mode & S_IWUSR) == 0);
}

#if defined(__linux__) && defined(STATX_BTIME)
// statx: 생성 시간 (btime) 과 파일 속성 (immutable · append · compressed · encrypted). 커널 · 파일 시스템이 주지 않으면 비워 둔다
void fillStatx(FileInfo& info, int dirfd, const char* path, int flags) {
    struct statx sx{};
    if (::statx(dirfd, path, flags | AT_STATX_SYNC_AS_STAT, STATX_BTIME, &sx) != 0) {
        return;
    }
    if ((sx.stx_mask & STATX_BTIME) != 0) {
        timespec ts{static_cast<time_t>(sx.stx_btime.tv_sec), static_cast<long>(sx.stx_btime.tv_nsec)};
        info.times.created = posix::fromTimespec(ts);
    }
    auto attr = [&](u64 bit, FileAttribute a) {
        if ((sx.stx_attributes_mask & bit) != 0) {
            info.attributes.set(a, (sx.stx_attributes & bit) != 0);
        }
    };
    attr(STATX_ATTR_IMMUTABLE, FileAttribute::Immutable);
    attr(STATX_ATTR_APPEND, FileAttribute::AppendOnly);
    attr(STATX_ATTR_COMPRESSED, FileAttribute::Compressed);
    attr(STATX_ATTR_ENCRYPTED, FileAttribute::Encrypted);
}
#endif

} // namespace

std::filesystem::path toNativeLongPath(const std::filesystem::path& path) {
    return path; // POSIX 는 경로 길이를 접두어로 늘리지 않는다 (PATH_MAX 는 시스템 호출 한 번의 한도일 뿐)
}

usize maxPathLength() noexcept {
    return PATH_MAX;
}

bool isHiddenName(const std::filesystem::path& path, const std::filesystem::directory_entry*) noexcept {
    const auto name = path.filename().native();
    if (!name.empty() && name.front() == '.' && name != "." && name != "..") {
        return true;
    }
#if defined(__APPLE__)
    struct stat st{};
    if (::lstat(path.c_str(), &st) == 0 && (st.st_flags & UF_HIDDEN) != 0) {
        return true;
    }
#endif
    return false;
}

Result<FileInfo> queryFileInfo(const std::filesystem::path& path, FollowSymlinks follow) {
    struct stat st{};
    const int rc = follow == FollowSymlinks::Yes ? ::stat(path.c_str(), &st) : ::lstat(path.c_str(), &st);
    if (rc != 0) {
        return posix::lastError(follow == FollowSymlinks::Yes ? "stat failed" : "lstat failed", pathToUtf8(path));
    }
    FileInfo info;
    info.path = path;
    fillCommon(info, st);
#if defined(__linux__) && defined(STATX_BTIME)
    fillStatx(info, AT_FDCWD, path.c_str(), follow == FollowSymlinks::Yes ? 0 : AT_SYMLINK_NOFOLLOW);
#endif
    const auto name = path.filename().native();
    if (!name.empty() && name.front() == '.' && name != "." && name != "..") {
        info.attributes.set(FileAttribute::Hidden);
    }
    if (info.type == FileType::Symlink) {
        std::error_code ec;
        auto target = stdfs::read_symlink(path, ec);
        if (!ec) {
            info.symlinkTarget = std::move(target);
        }
    }
    return info;
}

Result<FileInfo> fileInfo(NativeFileHandle handle, const std::filesystem::path& path) {
    struct stat st{};
    if (::fstat(static_cast<int>(handle), &st) != 0) {
        return posix::lastError("fstat failed", pathToUtf8(path));
    }
    FileInfo info;
    info.path = path;
    fillCommon(info, st);
#if defined(__linux__) && defined(STATX_BTIME)
    fillStatx(info, static_cast<int>(handle), "", AT_EMPTY_PATH);
#endif
    return info;
}

Result<void> setReadOnly(const std::filesystem::path& path, bool readOnly) {
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0) {
        return posix::lastError("stat failed", pathToUtf8(path));
    }
    mode_t mode = st.st_mode & 07777;
    if (readOnly) {
        mode &= static_cast<mode_t>(~(S_IWUSR | S_IWGRP | S_IWOTH));
    } else {
        mode |= S_IWUSR; // 그룹 · 기타 쓰기는 복원하지 않는다 (원래 값을 알 수 없다 — 가장 좁게)
    }
    if (::chmod(path.c_str(), mode) != 0) {
        return posix::lastError("chmod failed", pathToUtf8(path));
    }
    return {};
}

Result<void> createSymbolicLink(const std::filesystem::path& target, const std::filesystem::path& link, bool /*directory*/) {
    if (::symlink(target.c_str(), link.c_str()) != 0) {
        return posix::lastError("symlink failed", pathToUtf8(link));
    }
    return {};
}

} // namespace platformoryta::detail::backend
