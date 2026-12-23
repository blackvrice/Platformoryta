// macOS Backend — 볼륨 (getmntinfo · statfs) · 파일 시스템 기능 (pathconf · getattrlist) · 숨김 속성 (chflags UF_HIDDEN).

#include <sys/attr.h>
#include <sys/mount.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <unistd.h>

#include "MacCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace filesystem;
namespace stdfs = std::filesystem;

namespace {

bool isVirtualFs(std::string_view fs) noexcept {
    return fs == "devfs" || fs == "autofs" || fs == "nullfs" || fs == "fdesc" || fs == "volfs";
}

VolumeInfo fromStatfs(const struct statfs& s) {
    VolumeInfo v;
    v.mountPoint = s.f_mntonname;
    v.device = s.f_mntfromname;
    v.fileSystem = s.f_fstypename;
    v.totalBytes = static_cast<u64>(s.f_blocks) * s.f_bsize;
    v.freeBytes = static_cast<u64>(s.f_bfree) * s.f_bsize;
    v.availableBytes = static_cast<u64>(s.f_bavail) * s.f_bsize;
    v.readOnly = (s.f_flags & MNT_RDONLY) != 0;
    const std::string_view fs = v.fileSystem;
    if (fs == "smbfs" || fs == "nfs" || fs == "afpfs" || fs == "webdav" || fs == "ftp") {
        v.driveType = DriveType::Network;
        v.removable = false;
    } else if (isVirtualFs(fs)) {
        v.driveType = DriveType::Virtual;
        v.removable = false;
    } else if (fs == "cd9660" || fs == "udf" || fs == "cddafs") {
        v.driveType = DriveType::Optical;
        v.removable = true;
    } else if ((s.f_flags & MNT_LOCAL) != 0) {
        // 내장 디스크는 / 와 /System/Volumes/* 에, 외장 · 이동식은 /Volumes/* 에 붙는다. (IOKit 없이 판별할 수 있는 범위)
        // /Volumes 아래는 외장 · 이동식 · 디스크 이미지 · 내장 보조 파티션이 섞여 있어 IOKit 없이 구분할 수 없다 — 모른다로 둔다
        if (!v.mountPoint.native().starts_with("/Volumes/")) {
            v.driveType = DriveType::Fixed;
            v.removable = false;
        }
    }
    // 볼륨 이름: getattrlist(ATTR_VOL_NAME)
    struct {
        u32 length;
        attrreference_t name;
        char buffer[MAXPATHLEN];
    } __attribute__((aligned(4), packed)) buf{};
    attrlist req{};
    req.bitmapcount = ATTR_BIT_MAP_COUNT;
    req.volattr = ATTR_VOL_INFO | ATTR_VOL_NAME;
    if (::getattrlist(s.f_mntonname, &req, &buf, sizeof(buf), 0) == 0) {
        const char* name = reinterpret_cast<const char*>(&buf.name) + buf.name.attr_dataoffset;
        v.label = std::string(name);
    }
    return v;
}

} // namespace

Result<std::vector<VolumeInfo>> listVolumes(bool includeVirtual) {
    struct statfs* mounts = nullptr;
    const int n = ::getmntinfo(&mounts, MNT_NOWAIT);
    if (n <= 0) {
        return posix::lastError("getmntinfo failed");
    }
    std::vector<VolumeInfo> out;
    for (int i = 0; i < n; ++i) {
        const std::string_view fs = mounts[i].f_fstypename;
        const std::string_view mp = mounts[i].f_mntonname;
        if (!includeVirtual && (isVirtualFs(fs) || mp.starts_with("/System/Volumes/") || (mounts[i].f_flags & MNT_DONTBROWSE) != 0)) {
            continue; // 시스템 내부 볼륨 (VM · Preboot · Update) 과 숨긴 마운트
        }
        out.push_back(fromStatfs(mounts[i]));
    }
    return out;
}

Result<VolumeInfo> queryVolume(const std::filesystem::path& path) {
    struct statfs s{};
    if (::statfs(path.c_str(), &s) != 0) {
        return posix::lastError("statfs failed", pathToUtf8(path));
    }
    return fromStatfs(s);
}

Result<FileSystemCapabilities> queryCapabilities(const std::filesystem::path& path) {
    struct statfs s{};
    if (::statfs(path.c_str(), &s) != 0) {
        return posix::lastError("statfs failed", pathToUtf8(path));
    }
    FileSystemCapabilities c;
    c.fileSystemName = s.f_fstypename;
    const long cs = ::pathconf(path.c_str(), _PC_CASE_SENSITIVE);
    const long cp = ::pathconf(path.c_str(), _PC_CASE_PRESERVING);
    if (cs >= 0) c.caseSensitive = cs == 1;
    if (cp >= 0) c.casePreserving = cp == 1;
    const std::string_view fs = c.fileSystemName;
    const bool fat = fs == "msdos" || fs == "exfat";
    c.symbolicLinks = !fat;
    c.hardLinks = !fat && fs != "smbfs";
    c.unicodeNames = true;
    c.sparseFiles = fs == "apfs";
    c.extendedAttributes = ::pathconf(path.c_str(), _PC_XATTR_SIZE_BITS) > 0;
    c.compression = fs == "apfs" || fs == "hfs"; // 투명 압축 (decmpfs)
    c.encryption = fs == "apfs";
    c.readOnly = (s.f_flags & MNT_RDONLY) != 0;
    const long nameMax = ::pathconf(path.c_str(), _PC_NAME_MAX);
    c.maxComponentLength = nameMax > 0 ? static_cast<u32>(nameMax) : 0;
    return c;
}

Result<void> setHidden(const std::filesystem::path& path, bool hidden) {
    struct stat st{};
    if (::lstat(path.c_str(), &st) != 0) {
        return posix::lastError("lstat failed", pathToUtf8(path));
    }
    const u32 flags = hidden ? (st.st_flags | UF_HIDDEN) : (st.st_flags & ~static_cast<u32>(UF_HIDDEN));
    if (::lchflags(path.c_str(), flags) != 0) {
        return posix::lastError("lchflags failed", pathToUtf8(path));
    }
    return {};
}

} // namespace platformoryta::detail::backend
