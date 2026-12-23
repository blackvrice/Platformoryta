#pragma once
// 파일 시스템 (File System Platform 모듈). docs/API.md "filesystem"
//
// std::filesystem 에 있는 것 (경로 조작, 복사, 디렉터리 만들기) 은 다시 만들지 않는다. 이 모듈은 std 에 없는 운영체제 정보
// (생성 시간, 파일 속성, 파일 ID, 하드 링크 수, 볼륨 기능) 와 Result 기반 오류 · UTF-8 경로 · Windows 긴 경로를 더한다.
//
//   namespace fs = platformoryta::filesystem;
//   auto info = fs::fileInfo(fs::fromUtf8("데이터/설정.json"));
//   if (info && info->times.created) { ... }                 // 생성 시간: Windows · macOS · Linux statx (커널 4.11+, 파일 시스템 지원 시)
//   auto caps = fs::capabilities("D:/");                      // 대소문자 구분, 심볼릭 링크 지원 …
//   fs::forEachEntry(dir, {.recursive = true}, [](const fs::DirectoryEntry& e) { return true; });
//
// 경로 인코딩: 공개 API 의 std::string 은 항상 UTF-8 이다. std::filesystem::path 는 운영체제 원시 인코딩 (Windows UTF-16) —
// 변환은 fromUtf8 / toUtf8 로 (std::filesystem::path(std::string) 은 Windows 에서 ANSI 코드 페이지로 읽혀 한글이 깨진다).
// 긴 경로: Windows 에서 MAX_PATH(260) 를 넘는 경로는 내부에서 \\?\ 접두어를 붙여 연다 (toNativeLongPath).
// 스레드 안전: 모든 함수가 재진입 가능. 같은 파일을 동시에 바꾸는 경쟁은 운영체제 의미를 따른다.

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <platformoryta/error/PlatformError.hpp>
#include <platformoryta/filesystem/Volume.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::filesystem {

using SystemTime = std::chrono::system_clock::time_point;
using Permissions = std::filesystem::perms;

enum class FileType : u8 { Unknown, Regular, Directory, Symlink, BlockDevice, CharacterDevice, Fifo, Socket, Junction };

enum class FileAttribute : u32 {
    ReadOnly = 1u << 0,
    Hidden = 1u << 1,       // Windows HIDDEN · macOS UF_HIDDEN · 그 밖 이름이 '.' 으로 시작
    System = 1u << 2,
    Archive = 1u << 3,
    Compressed = 1u << 4,
    Encrypted = 1u << 5,
    Sparse = 1u << 6,
    Temporary = 1u << 7,
    ReparsePoint = 1u << 8,
    Offline = 1u << 9,
    NotContentIndexed = 1u << 10,
    Immutable = 1u << 11,   // Linux FS_IMMUTABLE_FL · macOS UF_IMMUTABLE
    AppendOnly = 1u << 12,
};

struct FileAttributes {
    u32 bits = 0;
    [[nodiscard]] constexpr bool has(FileAttribute a) const noexcept { return (bits & static_cast<u32>(a)) != 0; }
    constexpr void set(FileAttribute a, bool on = true) noexcept {
        bits = on ? (bits | static_cast<u32>(a)) : (bits & ~static_cast<u32>(a));
    }
};

struct FileTimes {
    std::optional<SystemTime> created;       // 생성 (birth) 시간 — 지원하지 않는 파일 시스템이면 nullopt
    SystemTime modified{};                   // 내용 수정
    SystemTime accessed{};                   // 마지막 접근 (마운트 옵션 noatime/relatime 이면 부정확)
    std::optional<SystemTime> statusChanged; // POSIX ctime · Windows ChangeTime
};

struct FileInfo {
    std::filesystem::path path;
    FileType type = FileType::Unknown;
    u64 size = 0;
    FileTimes times;
    Permissions permissions = Permissions::unknown; // Windows 는 읽기 전용 여부만 반영 (std::filesystem 과 같은 의미)
    FileAttributes attributes;
    u64 hardLinkCount = 0;
    u64 fileId = 0;    // inode · Windows FileIndex (같은 deviceId 안에서 유일)
    u64 deviceId = 0;  // st_dev · Windows 볼륨 일련번호
    std::optional<u32> ownerId; // POSIX uid (Windows nullopt)
    std::optional<u32> groupId; // POSIX gid
    std::optional<std::filesystem::path> symlinkTarget; // type == Symlink 일 때 링크 내용
};

enum class FollowSymlinks : u8 { No, Yes };

[[nodiscard]] PLATFORMORYTA_API Result<FileInfo> fileInfo(const std::filesystem::path& path,
                                                          FollowSymlinks follow = FollowSymlinks::Yes);
// 없으면 false (오류 아님). 권한 등으로 판별할 수 없으면 오류
[[nodiscard]] PLATFORMORYTA_API Result<bool> exists(const std::filesystem::path& path);

// --- 권한 · 속성 · 시간 ---------------------------------------------------------------------------
enum class PermissionChange : u8 { Replace, Add, Remove };
[[nodiscard]] PLATFORMORYTA_API Result<void> setPermissions(const std::filesystem::path& path, Permissions perms,
                                                            PermissionChange change = PermissionChange::Replace);
[[nodiscard]] PLATFORMORYTA_API Result<void> setReadOnly(const std::filesystem::path& path, bool readOnly);
// Windows FILE_ATTRIBUTE_HIDDEN · macOS chflags(UF_HIDDEN). Linux 는 이름 규칙뿐이라 Unsupported
[[nodiscard]] PLATFORMORYTA_API Result<void> setHidden(const std::filesystem::path& path, bool hidden);
[[nodiscard]] PLATFORMORYTA_API Result<void> setModifiedTime(const std::filesystem::path& path, SystemTime time);

// --- 링크 ------------------------------------------------------------------------------------------
enum class SymlinkKind : u8 { Auto, File, Directory }; // Windows 는 대상 종류가 필요하다 (Auto: 대상이 있으면 그 종류, 없으면 File)
// Windows: 개발자 모드가 아니고 관리자도 아니면 PermissionDenied (SeCreateSymbolicLinkPrivilege 필요)
[[nodiscard]] PLATFORMORYTA_API Result<void> createSymbolicLink(const std::filesystem::path& target,
                                                                const std::filesystem::path& link,
                                                                SymlinkKind kind = SymlinkKind::Auto);
[[nodiscard]] PLATFORMORYTA_API Result<std::filesystem::path> readSymbolicLink(const std::filesystem::path& link);
[[nodiscard]] PLATFORMORYTA_API Result<bool> isSymbolicLink(const std::filesystem::path& path);
[[nodiscard]] PLATFORMORYTA_API Result<void> createHardLink(const std::filesystem::path& target,
                                                            const std::filesystem::path& link);

// --- 파일 시스템 기능 -------------------------------------------------------------------------------
struct FileSystemCapabilities {
    std::string fileSystemName;       // "NTFS" · "ext4" · "apfs"
    std::optional<bool> caseSensitive;
    std::optional<bool> casePreserving;
    bool symbolicLinks = false;
    bool hardLinks = false;
    bool unicodeNames = false;
    bool sparseFiles = false;
    bool extendedAttributes = false;
    bool compression = false;
    bool encryption = false;
    bool readOnly = false;
    u32 maxComponentLength = 0;       // 경로 요소 하나의 최대 길이 (0 = 알 수 없음)
};
[[nodiscard]] PLATFORMORYTA_API Result<FileSystemCapabilities> capabilities(const std::filesystem::path& path);

// --- 디렉터리 열거 ---------------------------------------------------------------------------------
struct DirectoryEntry {
    std::filesystem::path path;
    FileType type = FileType::Unknown; // 링크 자체의 종류 (followSymlinks 와 무관)
    std::optional<u64> size;           // 일반 파일만 (디렉터리 항목에서 싸게 얻을 수 있을 때)
    u32 depth = 0;                     // 시작 디렉터리 바로 아래 = 0
};

struct EnumerateOptions {
    bool recursive = false;
    bool includeHidden = true;
    bool followDirectorySymlinks = false; // 재귀 시 디렉터리 심볼릭 링크를 따라간다 (순환 위험)
    bool skipPermissionDenied = true;     // 읽을 수 없는 하위 디렉터리는 건너뛴다 (시작 디렉터리는 항상 오류)
    u32 maxDepth = 0xFFFFFFFFu;            // recursive 일 때 보고할 가장 깊은 depth (0 = 바로 아래만)
};

// 콜백이 false 를 돌려주면 멈춘다 (오류 아님). 전체 목록을 메모리에 모으지 않는다
[[nodiscard]] PLATFORMORYTA_API Result<void> forEachEntry(const std::filesystem::path& directory,
                                                          const EnumerateOptions& options,
                                                          const std::function<bool(const DirectoryEntry&)>& callback);
[[nodiscard]] PLATFORMORYTA_API Result<std::vector<DirectoryEntry>> listDirectory(
    const std::filesystem::path& directory, const EnumerateOptions& options = {});

// --- 경로 -------------------------------------------------------------------------------------------
[[nodiscard]] PLATFORMORYTA_API std::filesystem::path fromUtf8(std::string_view utf8);
[[nodiscard]] PLATFORMORYTA_API std::string toUtf8(const std::filesystem::path& path);
// Windows: 절대 경로가 MAX_PATH 이상이면 \\?\ (UNC 는 \\?\UNC\) 접두어. 그 밖 운영체제는 그대로
[[nodiscard]] PLATFORMORYTA_API std::filesystem::path toNativeLongPath(const std::filesystem::path& path);
// \\?\ 접두어를 뗀다 (사용자에게 보여 줄 때)
[[nodiscard]] PLATFORMORYTA_API std::filesystem::path stripLongPathPrefix(const std::filesystem::path& path);
[[nodiscard]] PLATFORMORYTA_API Result<std::filesystem::path> absolute(const std::filesystem::path& path);
[[nodiscard]] PLATFORMORYTA_API Result<std::filesystem::path> canonical(const std::filesystem::path& path);
// 운영체제의 경로 길이 한도 (Windows 긴 경로를 켰으면 32767, 아니면 260; Linux PATH_MAX 4096; macOS 1024)
[[nodiscard]] PLATFORMORYTA_API usize maxPathLength() noexcept;
[[nodiscard]] PLATFORMORYTA_API std::string_view fileTypeName(FileType type) noexcept;

} // namespace platformoryta::filesystem
