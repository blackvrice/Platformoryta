// Linux Backend — 볼륨 (/proc/self/mountinfo · statvfs · sysfs removable) · 파일 시스템 기능 · 숨김 속성.

#include <set>

#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>

#include "../posix/PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace filesystem;
namespace stdfs = std::filesystem;

namespace {

// mountinfo 의 경로는 공백 · 탭 · 줄바꿈 · 역슬래시를 8진 이스케이프 (\040) 로 쓴다
std::string unescapeMount(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (usize i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 3 < s.size()) {
            if (auto v = parseNumber<u32>(s.substr(i + 1, 3), 8); v && *v < 256) {
                out.push_back(static_cast<char>(*v));
                i += 3;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

struct MountEntry {
    std::string mountPoint;
    std::string fsType;
    std::string source;
    std::string options;
    u32 major = 0;
    u32 minor = 0;
};

std::vector<MountEntry> readMounts() {
    std::vector<MountEntry> out;
    auto content = posix::readSmallFile("/proc/self/mountinfo", 16u << 20);
    if (!content) {
        return out;
    }
    for (auto line : split(*content, '\n')) {
        if (line.empty()) {
            continue;
        }
        // 36 35 98:0 /mnt1 /mnt2 rw,noatime master:1 - ext3 /dev/root rw,errors=continue
        const usize dash = line.find(" - ");
        if (dash == std::string_view::npos) {
            continue;
        }
        const auto left = split(line.substr(0, dash), ' ');
        const auto right = split(line.substr(dash + 3), ' ');
        if (left.size() < 6 || right.size() < 2) {
            continue;
        }
        MountEntry e;
        const auto dev = split(left[2], ':');
        if (dev.size() == 2) {
            e.major = parseNumber<u32>(dev[0]).value_or(0);
            e.minor = parseNumber<u32>(dev[1]).value_or(0);
        }
        e.mountPoint = unescapeMount(left[4]);
        e.options = std::string(left[5]);
        e.fsType = std::string(right[0]);
        e.source = unescapeMount(right[1]);
        out.push_back(std::move(e));
    }
    return out;
}

bool isVirtualFs(std::string_view fs) noexcept {
    static constexpr std::string_view kVirtual[] = {
        "proc", "sysfs", "devtmpfs", "devpts", "tmpfs", "cgroup", "cgroup2", "securityfs", "pstore", "debugfs",
        "tracefs", "configfs", "fusectl", "mqueue", "hugetlbfs", "bpf", "binfmt_misc", "autofs", "efivarfs",
        "rpc_pipefs", "nsfs", "ramfs", "squashfs", "overlay", "selinuxfs", "fuse.gvfsd-fuse", "fuse.portal", "nfsd"};
    for (auto v : kVirtual) {
        if (fs == v) {
            return true;
        }
    }
    return false;
}

bool isNetworkFs(std::string_view fs) noexcept {
    return fs == "nfs" || fs == "nfs4" || fs == "cifs" || fs == "smb3" || fs == "smbfs" || fs == "9p" ||
           fs == "fuse.sshfs" || fs == "ceph" || fs == "glusterfs" || fs == "afs" || fs == "virtiofs";
}

// 블록 장치의 디스크 (파티션이면 부모) 에서 removable 속성 · 장치 종류
void classifyDevice(VolumeInfo& v, u32 major, u32 minor) {
    if (major == 0) {
        return;
    }
    std::error_code ec;
    stdfs::path dev = stdfs::canonical("/sys/dev/block/" + std::to_string(major) + ":" + std::to_string(minor), ec);
    if (ec) {
        return;
    }
    if (stdfs::exists(dev / "partition", ec)) {
        dev = dev.parent_path();
    }
    const std::string name = dev.filename().string();
    if (name.starts_with("loop")) {
        v.driveType = DriveType::Virtual;
        v.removable = false;
        return;
    }
    if (name.starts_with("zram") || name.starts_with("ram")) {
        v.driveType = DriveType::RamDisk;
        v.removable = false;
        return;
    }
    if (name.starts_with("sr")) {
        v.driveType = DriveType::Optical;
        v.removable = true;
        return;
    }
    if (auto r = posix::readTrimmed((dev / "removable").string())) {
        v.removable = *r == "1";
    }
    // USB 연결 디스크는 removable=0 으로 보고되는 경우가 많다 — 장치 경로에 usb 가 있으면 이동식으로 본다
    if (dev.string().find("/usb") != std::string::npos) {
        v.removable = true;
    }
    v.driveType = v.removable.value_or(false) ? DriveType::Removable : DriveType::Fixed;
}

void fillSpace(VolumeInfo& v) {
    struct statvfs s{};
    if (::statvfs(v.mountPoint.c_str(), &s) == 0) {
        const u64 frag = s.f_frsize != 0 ? s.f_frsize : s.f_bsize;
        v.totalBytes = static_cast<u64>(s.f_blocks) * frag;
        v.freeBytes = static_cast<u64>(s.f_bfree) * frag;
        v.availableBytes = static_cast<u64>(s.f_bavail) * frag;
        v.readOnly = v.readOnly || (s.f_flag & ST_RDONLY) != 0;
    }
}

VolumeInfo fromMount(const MountEntry& m) {
    VolumeInfo v;
    v.mountPoint = m.mountPoint;
    v.device = m.source;
    v.fileSystem = m.fsType;
    v.readOnly = m.options == "ro" || m.options.starts_with("ro,");
    if (isNetworkFs(m.fsType)) {
        v.driveType = DriveType::Network;
        v.removable = false;
    } else if (m.fsType == "tmpfs" || m.fsType == "ramfs") {
        v.driveType = DriveType::RamDisk;
        v.removable = false;
    } else if (isVirtualFs(m.fsType)) {
        v.driveType = DriveType::Virtual;
        v.removable = false;
    } else {
        classifyDevice(v, m.major, m.minor);
    }
    // 레이블: /dev/disk/by-label 의 링크 대상이 이 장치인지 본다
    if (m.source.starts_with("/dev/")) {
        std::error_code ec;
        const auto devReal = stdfs::canonical(m.source, ec);
        if (!ec) {
            for (const auto& e : stdfs::directory_iterator("/dev/disk/by-label", ec)) {
                std::error_code ec2;
                if (stdfs::canonical(e.path(), ec2) == devReal && !ec2) {
                    v.label = unescapeMount(e.path().filename().string()); // udev 도 \x20 식으로 이스케이프하지만 드물다
                    break;
                }
            }
        }
    }
    fillSpace(v);
    return v;
}

} // namespace

Result<std::vector<VolumeInfo>> listVolumes(bool includeVirtual) {
    const auto mounts = readMounts();
    if (mounts.empty()) {
        return posix::lastError("cannot read /proc/self/mountinfo");
    }
    std::vector<VolumeInfo> out;
    std::set<std::string> seenMountPoints;
    for (const auto& m : mounts) {
        if (!includeVirtual && (isVirtualFs(m.fsType) || m.mountPoint.starts_with("/proc") || m.mountPoint.starts_with("/sys"))) {
            continue;
        }
        if (!seenMountPoints.insert(m.mountPoint).second) {
            continue; // 같은 위치에 겹쳐 마운트 — 마지막이 보이지만 목록은 하나만
        }
        out.push_back(fromMount(m));
    }
    return out;
}

Result<VolumeInfo> queryVolume(const std::filesystem::path& path) {
    std::error_code ec;
    const auto canonical = stdfs::canonical(path, ec);
    if (ec) {
        return posix::errnoError(ec.value(), "canonical failed", pathToUtf8(path));
    }
    const auto mounts = readMounts();
    const MountEntry* best = nullptr;
    const std::string p = canonical.string();
    for (const auto& m : mounts) {
        const bool under = p == m.mountPoint || m.mountPoint == "/" ||
                           (p.starts_with(m.mountPoint) && p.size() > m.mountPoint.size() && p[m.mountPoint.size()] == '/');
        if (under && (best == nullptr || m.mountPoint.size() >= best->mountPoint.size())) {
            best = &m; // 가장 긴 (같으면 나중의 — 위에 겹친) 마운트 지점
        }
    }
    if (best == nullptr) {
        return makeError(PlatformErrorCode::NotFound, "no mount point contains the path", pathToUtf8(path));
    }
    return fromMount(*best);
}

Result<FileSystemCapabilities> queryCapabilities(const std::filesystem::path& path) {
    struct statfs fs{};
    if (::statfs(path.c_str(), &fs) != 0) {
        return posix::lastError("statfs failed", pathToUtf8(path));
    }
    FileSystemCapabilities c;
    auto vol = queryVolume(path);
    if (vol) {
        c.fileSystemName = vol->fileSystem;
    }
    const std::string_view name = c.fileSystemName;
    const bool fat = name == "vfat" || name == "msdos" || name == "exfat" || name == "fat";
    const bool ntfs = name == "ntfs" || name == "ntfs3" || name == "fuseblk";
    c.caseSensitive = !(fat || ntfs);
    c.casePreserving = name != "msdos";
    c.symbolicLinks = !fat;
    c.hardLinks = !fat;
    c.unicodeNames = true;
    c.sparseFiles = !fat;
    c.extendedAttributes = !fat;
    c.compression = name == "btrfs" || name == "zfs" || name == "f2fs";
    c.encryption = name == "ext4" || name == "f2fs" || name == "ubifs"; // fscrypt 지원 파일 시스템
    c.readOnly = (fs.f_flags & ST_RDONLY) != 0;
    c.maxComponentLength = static_cast<u32>(fs.f_namelen);
    return c;
}

Result<void> setHidden(const std::filesystem::path& path, bool) {
    std::error_code ec;
    if (!stdfs::exists(stdfs::symlink_status(path, ec))) {
        return makeError(PlatformErrorCode::NotFound, "path does not exist", pathToUtf8(path));
    }
    return makeError(PlatformErrorCode::Unsupported,
                     "Linux has no hidden attribute; hidden means a name starting with '.' (rename the file instead)",
                     pathToUtf8(path));
}

} // namespace platformoryta::detail::backend
