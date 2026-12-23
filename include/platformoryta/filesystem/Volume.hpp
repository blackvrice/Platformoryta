#pragma once
// 볼륨 · 저장 장치 정보 (File System 모듈, Hardware 의 Storage 가 같이 쓴다). docs/API.md "filesystem"
//
//   auto vols = platformoryta::filesystem::volumes();          // 마운트된 볼륨 목록
//   auto v = platformoryta::filesystem::volumeOf("C:/work");   // 경로가 속한 볼륨
//   if (v) std::println("{} free {} / {}", v->fileSystem, v->availableBytes, v->totalBytes);
//
// 공간 값은 조회 시점의 값이다 (캐시하지 않는다). removable 은 운영체제가 알려 줄 때만 값이 있다.
// Windows GetLogicalDriveStringsW · GetVolumeInformationW · GetDiskFreeSpaceExW · GetDriveTypeW,
// Linux /proc/self/mountinfo + statvfs + /sys/block/<dev>/removable, macOS getmntinfo + statfs (MNT_REMOVABLE 플래그 없음 → DiskArbitration 없이 판별 불가).
// 스레드 안전: 재진입 가능.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::filesystem {

enum class DriveType : u8 { Unknown, Fixed, Removable, Network, Optical, RamDisk, Virtual };

struct VolumeInfo {
    std::filesystem::path mountPoint;  // "C:\\" · "/" · "/Volumes/USB"
    std::string label;                 // 볼륨 이름 (없으면 빈 문자열)
    std::string device;                // "\\\\?\\Volume{…}\\" · "/dev/nvme0n1p2" · "/dev/disk3s1"
    std::string fileSystem;            // "NTFS" · "ext4" · "apfs"
    u64 totalBytes = 0;
    u64 freeBytes = 0;                 // 전체 여유 공간
    u64 availableBytes = 0;            // 호출한 사용자가 쓸 수 있는 공간 (할당량 · 예약 제외)
    DriveType driveType = DriveType::Unknown;
    std::optional<bool> removable;     // 판별 불가면 nullopt
    bool readOnly = false;
};

// 실제 저장 장치 볼륨만 (Linux 의 proc · sysfs · cgroup · tmpfs 같은 가상 파일 시스템은 includeVirtual=true 일 때만)
[[nodiscard]] PLATFORMORYTA_API Result<std::vector<VolumeInfo>> volumes(bool includeVirtual = false);
[[nodiscard]] PLATFORMORYTA_API Result<VolumeInfo> volumeOf(const std::filesystem::path& path);
[[nodiscard]] PLATFORMORYTA_API std::string_view driveTypeName(DriveType type) noexcept;

} // namespace platformoryta::filesystem
