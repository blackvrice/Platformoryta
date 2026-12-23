// Windows Backend — 파일 시스템 정보 · 볼륨 · 링크 · 긴 경로.

#include <system_error>
#include <vector>

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace filesystem;
namespace stdfs = std::filesystem;

std::filesystem::path toNativeLongPath(const std::filesystem::path& path) {
    const std::wstring& s = path.native();
    if (s.size() < MAX_PATH - 12 || s.starts_with(L"\\\\?\\") || !path.is_absolute()) {
        return path;
    }
    // \\?\ 경로는 정규화 (구분자 · . · ..) 를 하지 않는다 — 미리 해 둔다
    std::wstring norm = path.lexically_normal().make_preferred().native();
    if (norm.starts_with(L"\\\\")) {
        return stdfs::path(L"\\\\?\\UNC\\" + norm.substr(2));
    }
    return stdfs::path(L"\\\\?\\" + norm);
}

usize maxPathLength() noexcept {
    return 32767;
}

bool isHiddenName(const std::filesystem::path& path, const std::filesystem::directory_entry*) noexcept {
    const DWORD a = GetFileAttributesW(toNativeLongPath(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_HIDDEN) != 0;
}

namespace {

FileAttributes attributesFrom(DWORD a) noexcept {
    FileAttributes f;
    f.set(FileAttribute::ReadOnly, (a & FILE_ATTRIBUTE_READONLY) != 0);
    f.set(FileAttribute::Hidden, (a & FILE_ATTRIBUTE_HIDDEN) != 0);
    f.set(FileAttribute::System, (a & FILE_ATTRIBUTE_SYSTEM) != 0);
    f.set(FileAttribute::Archive, (a & FILE_ATTRIBUTE_ARCHIVE) != 0);
    f.set(FileAttribute::Compressed, (a & FILE_ATTRIBUTE_COMPRESSED) != 0);
    f.set(FileAttribute::Encrypted, (a & FILE_ATTRIBUTE_ENCRYPTED) != 0);
    f.set(FileAttribute::Sparse, (a & FILE_ATTRIBUTE_SPARSE_FILE) != 0);
    f.set(FileAttribute::Temporary, (a & FILE_ATTRIBUTE_TEMPORARY) != 0);
    f.set(FileAttribute::ReparsePoint, (a & FILE_ATTRIBUTE_REPARSE_POINT) != 0);
    f.set(FileAttribute::Offline, (a & FILE_ATTRIBUTE_OFFLINE) != 0);
    f.set(FileAttribute::NotContentIndexed, (a & FILE_ATTRIBUTE_NOT_CONTENT_INDEXED) != 0);
    return f;
}

Permissions permissionsFrom(DWORD a) noexcept {
    // std::filesystem (MSVC) 과 같은 의미: 읽기 전용이면 쓰기 비트 없음
    return (a & FILE_ATTRIBUTE_READONLY) != 0 ? (Permissions::owner_read | Permissions::group_read | Permissions::others_read |
                                                 Permissions::owner_exec | Permissions::group_exec | Permissions::others_exec)
                                              : Permissions::all;
}

Result<FileInfo> infoFromHandle(HANDLE h, const stdfs::path& path) {
    FILE_BASIC_INFO basic{};
    FILE_STANDARD_INFO standard{};
    FILE_ATTRIBUTE_TAG_INFO tag{};
    BY_HANDLE_FILE_INFORMATION byHandle{};
    if (!GetFileInformationByHandleEx(h, FileBasicInfo, &basic, sizeof(basic)) ||
        !GetFileInformationByHandleEx(h, FileStandardInfo, &standard, sizeof(standard))) {
        return win::lastError("GetFileInformationByHandleEx failed", pathToUtf8(path));
    }
    const bool haveTag = GetFileInformationByHandleEx(h, FileAttributeTagInfo, &tag, sizeof(tag)) != FALSE;
    const bool haveIds = GetFileInformationByHandle(h, &byHandle) != FALSE;
    FileInfo info;
    info.path = path;
    info.size = standard.Directory ? 0 : static_cast<u64>(standard.EndOfFile.QuadPart);
    info.hardLinkCount = standard.NumberOfLinks;
    info.attributes = attributesFrom(basic.FileAttributes);
    info.permissions = permissionsFrom(basic.FileAttributes);
    info.times.created = win::fromFileTime(basic.CreationTime);
    info.times.modified = win::fromFileTime(basic.LastWriteTime);
    info.times.accessed = win::fromFileTime(basic.LastAccessTime);
    info.times.statusChanged = win::fromFileTime(basic.ChangeTime);
    if (haveIds) {
        info.fileId = (static_cast<u64>(byHandle.nFileIndexHigh) << 32) | byHandle.nFileIndexLow;
        info.deviceId = byHandle.dwVolumeSerialNumber;
    }
    if ((basic.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 && haveTag) {
        if (tag.ReparseTag == IO_REPARSE_TAG_SYMLINK) {
            info.type = FileType::Symlink;
        } else if (tag.ReparseTag == IO_REPARSE_TAG_MOUNT_POINT) {
            info.type = FileType::Junction;
        }
    }
    if (info.type == FileType::Unknown) {
        const DWORD ft = GetFileType(h);
        if (standard.Directory) {
            info.type = FileType::Directory;
        } else if (ft == FILE_TYPE_DISK) {
            info.type = FileType::Regular;
        } else if (ft == FILE_TYPE_CHAR) {
            info.type = FileType::CharacterDevice;
        } else if (ft == FILE_TYPE_PIPE) {
            info.type = FileType::Fifo;
        }
    }
    if (info.type == FileType::Symlink || info.type == FileType::Junction) {
        std::error_code ec;
        auto target = stdfs::read_symlink(toNativeLongPath(path), ec);
        if (!ec) {
            info.symlinkTarget = std::move(target);
        }
    }
    return info;
}

DriveType driveTypeFrom(UINT t) noexcept {
    switch (t) {
    case DRIVE_FIXED: return DriveType::Fixed;
    case DRIVE_REMOVABLE: return DriveType::Removable;
    case DRIVE_REMOTE: return DriveType::Network;
    case DRIVE_CDROM: return DriveType::Optical;
    case DRIVE_RAMDISK: return DriveType::RamDisk;
    default: return DriveType::Unknown;
    }
}

Result<VolumeInfo> volumeFromRoot(const std::wstring& root) {
    VolumeInfo v;
    v.mountPoint = stdfs::path(root);
    const UINT type = GetDriveTypeW(root.c_str());
    if (type == DRIVE_NO_ROOT_DIR) {
        return makeError(PlatformErrorCode::NotFound, "not a volume root", narrow(root));
    }
    v.driveType = driveTypeFrom(type);
    v.removable = type == DRIVE_REMOVABLE || type == DRIVE_CDROM;
    wchar_t label[MAX_PATH + 1] = {};
    wchar_t fsName[MAX_PATH + 1] = {};
    DWORD serial = 0, maxComponent = 0, flags = 0;
    // 매체가 없는 이동식 드라이브는 실패한다 (ERROR_NOT_READY) — 종류만 채운다
    if (GetVolumeInformationW(root.c_str(), label, MAX_PATH, &serial, &maxComponent, &flags, fsName, MAX_PATH)) {
        v.label = narrow(label);
        v.fileSystem = narrow(fsName);
        v.readOnly = (flags & FILE_READ_ONLY_VOLUME) != 0;
    }
    wchar_t volumeName[64] = {};
    if (GetVolumeNameForVolumeMountPointW(root.c_str(), volumeName, 64)) {
        v.device = narrow(volumeName);
    } else if (type == DRIVE_REMOTE) {
        v.device = narrow(root);
    }
    ULARGE_INTEGER avail{}, total{}, freeAll{};
    if (GetDiskFreeSpaceExW(root.c_str(), &avail, &total, &freeAll)) {
        v.totalBytes = total.QuadPart;
        v.freeBytes = freeAll.QuadPart;
        v.availableBytes = avail.QuadPart;
    }
    return v;
}

} // namespace

Result<std::vector<VolumeInfo>> listVolumes(bool) {
    const DWORD needed = GetLogicalDriveStringsW(0, nullptr);
    if (needed == 0) {
        return win::lastError("GetLogicalDriveStringsW failed");
    }
    std::wstring buf(needed, L'\0');
    const DWORD n = GetLogicalDriveStringsW(needed, buf.data());
    if (n == 0 || n > needed) {
        return win::lastError("GetLogicalDriveStringsW failed");
    }
    std::vector<VolumeInfo> out;
    // 매체 없는 드라이브에서 "디스크를 넣으십시오" 대화 상자가 뜨지 않게 한다
    const UINT oldMode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    for (const wchar_t* p = buf.c_str(); *p != L'\0'; p += wcslen(p) + 1) {
        if (auto v = volumeFromRoot(p)) {
            out.push_back(std::move(*v));
        }
    }
    SetErrorMode(oldMode);
    return out;
}

Result<VolumeInfo> queryVolume(const std::filesystem::path& path) {
    std::error_code ec;
    const stdfs::path abs = stdfs::absolute(path, ec);
    std::wstring root(32768, L'\0');
    if (!GetVolumePathNameW(toNativeLongPath(ec ? path : abs).c_str(), root.data(), static_cast<DWORD>(root.size()))) {
        return win::lastError("GetVolumePathNameW failed", pathToUtf8(path));
    }
    root.resize(wcslen(root.c_str()));
    if (root.starts_with(L"\\\\?\\") && !root.starts_with(L"\\\\?\\Volume")) {
        root = root.substr(4);
    }
    return volumeFromRoot(root);
}

Result<FileInfo> queryFileInfo(const std::filesystem::path& path, FollowSymlinks follow) {
    DWORD flags = FILE_FLAG_BACKUP_SEMANTICS; // 디렉터리도 연다
    if (follow == FollowSymlinks::No) {
        flags |= FILE_FLAG_OPEN_REPARSE_POINT;
    }
    win::Handle h(CreateFileW(toNativeLongPath(path).c_str(), FILE_READ_ATTRIBUTES,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, flags, nullptr));
    if (!h) {
        const DWORD err = GetLastError();
        // 페이지 파일처럼 속성 읽기용으로도 열 수 없는 파일: 디렉터리 항목 정보로 대신한다
        if (err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED) {
            WIN32_FILE_ATTRIBUTE_DATA d{};
            if (GetFileAttributesExW(toNativeLongPath(path).c_str(), GetFileExInfoStandard, &d)) {
                FileInfo info;
                info.path = path;
                info.type = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? FileType::Directory : FileType::Regular;
                info.size = info.type == FileType::Directory ? 0 : (static_cast<u64>(d.nFileSizeHigh) << 32) | d.nFileSizeLow;
                info.attributes = attributesFrom(d.dwFileAttributes);
                info.permissions = permissionsFrom(d.dwFileAttributes);
                info.times.created = win::fromFileTime(d.ftCreationTime);
                info.times.modified = win::fromFileTime(d.ftLastWriteTime);
                info.times.accessed = win::fromFileTime(d.ftLastAccessTime);
                return info;
            }
        }
        return nativeError(win::win32(err), "cannot open file for metadata", pathToUtf8(path));
    }
    return infoFromHandle(h.get(), path);
}

Result<FileInfo> fileInfo(NativeFileHandle handle, const std::filesystem::path& path) {
    return infoFromHandle(win::toHandle(handle), path);
}

namespace {
Result<void> changeAttribute(const stdfs::path& path, DWORD bit, bool on) {
    const stdfs::path native = toNativeLongPath(path);
    const DWORD a = GetFileAttributesW(native.c_str());
    if (a == INVALID_FILE_ATTRIBUTES) {
        return win::lastError("GetFileAttributesW failed", pathToUtf8(path));
    }
    const DWORD next = on ? (a | bit) : (a & ~bit);
    if (next == a) {
        return {};
    }
    if (!SetFileAttributesW(native.c_str(), next == 0 ? FILE_ATTRIBUTE_NORMAL : next)) {
        return win::lastError("SetFileAttributesW failed", pathToUtf8(path));
    }
    return {};
}
} // namespace

Result<void> setReadOnly(const std::filesystem::path& path, bool readOnly) {
    return changeAttribute(path, FILE_ATTRIBUTE_READONLY, readOnly);
}

Result<void> setHidden(const std::filesystem::path& path, bool hidden) {
    return changeAttribute(path, FILE_ATTRIBUTE_HIDDEN, hidden);
}

Result<void> createSymbolicLink(const std::filesystem::path& target, const std::filesystem::path& link, bool directory) {
    constexpr DWORD kAllowUnprivileged = 0x2; // SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE (개발자 모드)
    DWORD flags = (directory ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0) | kAllowUnprivileged;
    // 대상은 상대 경로를 그대로 저장해야 한다 (\\?\ 를 붙이지 않는다)
    const stdfs::path targetNative = target.is_absolute() ? toNativeLongPath(target) : stdfs::path(target).make_preferred();
    if (CreateSymbolicLinkW(toNativeLongPath(link).c_str(), targetNative.c_str(), flags)) {
        return {};
    }
    DWORD err = GetLastError();
    if (err == ERROR_INVALID_PARAMETER) { // 플래그를 모르는 오래된 Windows
        flags &= ~kAllowUnprivileged;
        if (CreateSymbolicLinkW(toNativeLongPath(link).c_str(), targetNative.c_str(), flags)) {
            return {};
        }
        err = GetLastError();
    }
    auto e = makeNativeError(win::win32(err), "CreateSymbolicLinkW failed", pathToUtf8(link));
    if (err == ERROR_PRIVILEGE_NOT_HELD) {
        e.message += " (enable Developer Mode or run elevated)";
    }
    return std::unexpected(std::move(e));
}

Result<FileSystemCapabilities> queryCapabilities(const std::filesystem::path& path) {
    std::wstring root(32768, L'\0');
    if (!GetVolumePathNameW(toNativeLongPath(path).c_str(), root.data(), static_cast<DWORD>(root.size()))) {
        return win::lastError("GetVolumePathNameW failed", pathToUtf8(path));
    }
    root.resize(wcslen(root.c_str()));
    wchar_t fsName[MAX_PATH + 1] = {};
    DWORD serial = 0, maxComponent = 0, flags = 0;
    if (!GetVolumeInformationW(root.c_str(), nullptr, 0, &serial, &maxComponent, &flags, fsName, MAX_PATH)) {
        return win::lastError("GetVolumeInformationW failed", pathToUtf8(path));
    }
    FileSystemCapabilities c;
    c.fileSystemName = narrow(fsName);
    c.casePreserving = (flags & FILE_CASE_PRESERVED_NAMES) != 0;
    c.unicodeNames = (flags & FILE_UNICODE_ON_DISK) != 0;
    c.symbolicLinks = (flags & FILE_SUPPORTS_REPARSE_POINTS) != 0;
    c.hardLinks = (flags & FILE_SUPPORTS_HARD_LINKS) != 0;
    c.sparseFiles = (flags & FILE_SUPPORTS_SPARSE_FILES) != 0;
    c.extendedAttributes = (flags & FILE_SUPPORTS_EXTENDED_ATTRIBUTES) != 0;
    c.compression = (flags & FILE_FILE_COMPRESSION) != 0;
    c.encryption = (flags & FILE_SUPPORTS_ENCRYPTION) != 0;
    c.readOnly = (flags & FILE_READ_ONLY_VOLUME) != 0;
    c.maxComponentLength = maxComponent;
    // FILE_CASE_SENSITIVE_SEARCH 는 "할 수 있다" 일 뿐 Win32 기본 동작은 대소문자 무시. 디렉터리별 설정 (Windows 10 1803+) 을 본다
    c.caseSensitive = false;
    std::error_code ec;
    const stdfs::path dir = stdfs::is_directory(path, ec) ? path : path.parent_path();
    win::Handle h(CreateFileW(toNativeLongPath(dir).c_str(), FILE_READ_ATTRIBUTES,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (h) {
        FILE_CASE_SENSITIVE_INFO cs{};
        if (GetFileInformationByHandleEx(h.get(), FileCaseSensitiveInfo, &cs, sizeof(cs))) {
            c.caseSensitive = (cs.Flags & FILE_CS_FLAG_CASE_SENSITIVE_DIR) != 0;
        }
    }
    return c;
}

} // namespace platformoryta::detail::backend
