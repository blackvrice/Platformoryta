// File System Platform 모듈 — 공통 부분 (std::filesystem 위의 Result 포장, 열거, UTF-8 경로). 운영체제 정보는 Backend.

#include <chrono>
#include <system_error>

#include <platformoryta/filesystem/FileSystem.hpp>

#include "internal/Backend.hpp"
#include "internal/Text.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::filesystem {

namespace stdfs = std::filesystem;

namespace {

PlatformError fromErrorCode(const std::error_code& ec, std::string message, const stdfs::path& context) {
#if defined(_WIN32)
    // MSVC 의 std::filesystem 은 system_category (Win32 오류) 를 쓴다
    const NativeErrorCode native{ec.category() == std::system_category() ? ErrorCategory::Win32 : ErrorCategory::Posix,
                                 ec.value()};
#else
    const NativeErrorCode native{ErrorCategory::Posix, ec.value()};
#endif
    return makeNativeError(native, std::move(message), detail::pathToUtf8(context));
}

FileType typeOf(stdfs::file_type t) noexcept {
    switch (t) {
    case stdfs::file_type::regular: return FileType::Regular;
    case stdfs::file_type::directory: return FileType::Directory;
    case stdfs::file_type::symlink: return FileType::Symlink;
    case stdfs::file_type::block: return FileType::BlockDevice;
    case stdfs::file_type::character: return FileType::CharacterDevice;
    case stdfs::file_type::fifo: return FileType::Fifo;
    case stdfs::file_type::socket: return FileType::Socket;
#if defined(_MSC_VER)
    case stdfs::file_type::junction: return FileType::Junction;
#endif
    default: return FileType::Unknown;
    }
}

} // namespace

Result<FileInfo> fileInfo(const stdfs::path& path, FollowSymlinks follow) {
    if (path.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "empty path");
    }
    return detail::backend::queryFileInfo(path, follow);
}

Result<bool> exists(const stdfs::path& path) {
    std::error_code ec;
    const auto st = stdfs::symlink_status(detail::backend::toNativeLongPath(path), ec);
    if (ec) {
        if (ec == std::errc::no_such_file_or_directory || ec == std::errc::not_a_directory) {
            return false;
        }
        return std::unexpected(fromErrorCode(ec, "status failed", path));
    }
    return st.type() != stdfs::file_type::not_found;
}

Result<void> setPermissions(const stdfs::path& path, Permissions perms, PermissionChange change) {
    stdfs::perm_options opt = stdfs::perm_options::replace;
    if (change == PermissionChange::Add) {
        opt = stdfs::perm_options::add;
    } else if (change == PermissionChange::Remove) {
        opt = stdfs::perm_options::remove;
    }
    std::error_code ec;
    stdfs::permissions(detail::backend::toNativeLongPath(path), perms, opt, ec);
    if (ec) {
        return std::unexpected(fromErrorCode(ec, "permissions failed", path));
    }
    return {};
}

Result<void> setReadOnly(const stdfs::path& path, bool readOnly) {
    return detail::backend::setReadOnly(path, readOnly);
}

Result<void> setHidden(const stdfs::path& path, bool hidden) {
    return detail::backend::setHidden(path, hidden);
}

Result<void> setModifiedTime(const stdfs::path& path, SystemTime time) {
    std::error_code ec;
#if defined(_LIBCPP_VERSION)
    // libc++ 에는 clock_cast 가 없다. libc++ 의 file_clock 은 Unix epoch 기준이라 경과 시간을 그대로 옮긴다
    const stdfs::file_time_type ft{std::chrono::duration_cast<stdfs::file_time_type::duration>(time.time_since_epoch())};
#else
    const auto ft = std::chrono::clock_cast<stdfs::file_time_type::clock>(time);
#endif
    stdfs::last_write_time(detail::backend::toNativeLongPath(path), ft, ec);
    if (ec) {
        return std::unexpected(fromErrorCode(ec, "last_write_time failed", path));
    }
    return {};
}

Result<void> createSymbolicLink(const stdfs::path& target, const stdfs::path& link, SymlinkKind kind) {
    if (target.empty() || link.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "empty path");
    }
    bool directory = kind == SymlinkKind::Directory;
    if (kind == SymlinkKind::Auto) {
        std::error_code ec;
        const stdfs::path resolved = target.is_absolute() ? target : link.parent_path() / target;
        directory = stdfs::is_directory(resolved, ec);
    }
    return detail::backend::createSymbolicLink(target, link, directory);
}

Result<stdfs::path> readSymbolicLink(const stdfs::path& link) {
    std::error_code ec;
    auto target = stdfs::read_symlink(detail::backend::toNativeLongPath(link), ec);
    if (ec) {
        return std::unexpected(fromErrorCode(ec, "read_symlink failed", link));
    }
    return stripLongPathPrefix(target);
}

Result<bool> isSymbolicLink(const stdfs::path& path) {
    std::error_code ec;
    const auto st = stdfs::symlink_status(detail::backend::toNativeLongPath(path), ec);
    if (ec) {
        return std::unexpected(fromErrorCode(ec, "symlink_status failed", path));
    }
    return st.type() == stdfs::file_type::symlink;
}

Result<void> createHardLink(const stdfs::path& target, const stdfs::path& link) {
    std::error_code ec;
    stdfs::create_hard_link(detail::backend::toNativeLongPath(target), detail::backend::toNativeLongPath(link), ec);
    if (ec) {
        return std::unexpected(fromErrorCode(ec, "create_hard_link failed", link));
    }
    return {};
}

Result<FileSystemCapabilities> capabilities(const stdfs::path& path) {
    if (path.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "empty path");
    }
    return detail::backend::queryCapabilities(path);
}

Result<void> forEachEntry(const stdfs::path& directory, const EnumerateOptions& options,
                          const std::function<bool(const DirectoryEntry&)>& callback) {
    if (!callback) {
        return makeError(PlatformErrorCode::InvalidArgument, "callback is empty");
    }
    const stdfs::path native = detail::backend::toNativeLongPath(directory);
    std::error_code ec;
    stdfs::directory_options dopt = stdfs::directory_options::none;
    if (options.skipPermissionDenied) {
        dopt |= stdfs::directory_options::skip_permission_denied;
    }
    if (options.followDirectorySymlinks) {
        dopt |= stdfs::directory_options::follow_directory_symlink;
    }
    auto visit = [&](const stdfs::directory_entry& e, u32 depth) -> bool {
        DirectoryEntry out;
        out.path = stripLongPathPrefix(e.path());
        std::error_code sec;
        out.type = typeOf(e.symlink_status(sec).type());
        if (out.type == FileType::Regular) {
            std::error_code zec;
            const auto sz = e.file_size(zec);
            if (!zec) {
                out.size = sz;
            }
        }
        out.depth = depth;
        return callback(out);
    };
    if (options.recursive) {
        stdfs::recursive_directory_iterator it(native, dopt, ec);
        if (ec) {
            return std::unexpected(fromErrorCode(ec, "cannot open directory", directory));
        }
        for (; it != stdfs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) {
                return std::unexpected(fromErrorCode(ec, "directory iteration failed", directory));
            }
            const auto depth = static_cast<u32>(it.depth());
            const bool hidden = detail::backend::isHiddenName(it->path(), &*it);
            if (!options.includeHidden && hidden) {
                std::error_code dec;
                if (it->is_directory(dec)) {
                    it.disable_recursion_pending();
                }
                continue;
            }
            if (static_cast<u64>(depth) >= options.maxDepth) {
                it.disable_recursion_pending(); // 자식은 maxDepth 를 넘는다
            }
            if (!visit(*it, depth)) {
                return {};
            }
        }
        if (ec) {
            return std::unexpected(fromErrorCode(ec, "directory iteration failed", directory));
        }
    } else {
        stdfs::directory_iterator it(native, dopt, ec);
        if (ec) {
            return std::unexpected(fromErrorCode(ec, "cannot open directory", directory));
        }
        for (; it != stdfs::directory_iterator(); it.increment(ec)) {
            if (ec) {
                return std::unexpected(fromErrorCode(ec, "directory iteration failed", directory));
            }
            if (!options.includeHidden && detail::backend::isHiddenName(it->path(), &*it)) {
                continue;
            }
            if (!visit(*it, 0)) {
                return {};
            }
        }
        if (ec) {
            return std::unexpected(fromErrorCode(ec, "directory iteration failed", directory));
        }
    }
    return {};
}

Result<std::vector<DirectoryEntry>> listDirectory(const stdfs::path& directory, const EnumerateOptions& options) {
    std::vector<DirectoryEntry> out;
    auto r = forEachEntry(directory, options, [&](const DirectoryEntry& e) {
        out.push_back(e);
        return true;
    });
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    return out;
}

stdfs::path fromUtf8(std::string_view utf8) {
    return detail::pathFromUtf8(utf8);
}

std::string toUtf8(const stdfs::path& path) {
    return detail::pathToUtf8(path);
}

stdfs::path toNativeLongPath(const stdfs::path& path) {
    return detail::backend::toNativeLongPath(path);
}

stdfs::path stripLongPathPrefix(const stdfs::path& path) {
#if defined(_WIN32)
    const std::wstring& s = path.native();
    if (s.starts_with(L"\\\\?\\UNC\\")) {
        return stdfs::path(L"\\\\" + s.substr(8));
    }
    if (s.starts_with(L"\\\\?\\")) {
        return stdfs::path(s.substr(4));
    }
#endif
    return path;
}

Result<stdfs::path> absolute(const stdfs::path& path) {
    std::error_code ec;
    auto p = stdfs::absolute(path, ec);
    if (ec) {
        return std::unexpected(fromErrorCode(ec, "absolute failed", path));
    }
    return p;
}

Result<stdfs::path> canonical(const stdfs::path& path) {
    std::error_code ec;
    auto p = stdfs::canonical(detail::backend::toNativeLongPath(path), ec);
    if (ec) {
        return std::unexpected(fromErrorCode(ec, "canonical failed", path));
    }
    return stripLongPathPrefix(p);
}

usize maxPathLength() noexcept {
    return detail::backend::maxPathLength();
}

std::string_view fileTypeName(FileType type) noexcept {
    switch (type) {
    case FileType::Regular: return "regular";
    case FileType::Directory: return "directory";
    case FileType::Symlink: return "symlink";
    case FileType::BlockDevice: return "block";
    case FileType::CharacterDevice: return "character";
    case FileType::Fifo: return "fifo";
    case FileType::Socket: return "socket";
    case FileType::Junction: return "junction";
    case FileType::Unknown: break;
    }
    return "unknown";
}

Result<std::vector<VolumeInfo>> volumes(bool includeVirtual) {
    return detail::backend::listVolumes(includeVirtual);
}

Result<VolumeInfo> volumeOf(const stdfs::path& path) {
    if (path.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "empty path");
    }
    return detail::backend::queryVolume(path);
}

std::string_view driveTypeName(DriveType type) noexcept {
    switch (type) {
    case DriveType::Fixed: return "fixed";
    case DriveType::Removable: return "removable";
    case DriveType::Network: return "network";
    case DriveType::Optical: return "optical";
    case DriveType::RamDisk: return "ramdisk";
    case DriveType::Virtual: return "virtual";
    case DriveType::Unknown: break;
    }
    return "unknown";
}

} // namespace platformoryta::filesystem
