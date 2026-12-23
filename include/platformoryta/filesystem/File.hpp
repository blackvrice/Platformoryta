#pragma once
// 네이티브 파일 핸들 · 파일 잠금 (File System Platform 모듈). docs/API.md "filesystem", docs/ResourceOwnership.md
//
//   namespace fs = platformoryta::filesystem;
//   auto file = fs::File::open(path, {.access = fs::FileAccess::ReadWrite, .creation = fs::FileCreation::OpenAlways});
//   if (!file) return file.error();
//   auto guard = fs::FileLock::acquire(*file, fs::LockMode::Exclusive);   // 다른 프로세스와 배타
//   file->writeAt(0, std::as_bytes(std::span(data)));
//   // guard → file 순서로 소멸: 잠금 해제 후 닫힘
//
// 소유권: File 은 핸들 하나를 소유하는 이동 전용 RAII 타입이다. 소멸자 · close() 가 닫는다. release() 는 소유권을 넘기고
// (호출자가 닫는다), adopt() 는 받은 핸들의 소유권을 가져온다. 자식 프로세스에 상속되지 않게 연다 (O_CLOEXEC · bInheritHandle=FALSE).
//
// 잠금 의미 (docs/PlatformSupport.md):
//   Windows  LockFileEx — 핸들 단위, 강제 (mandatory) 잠금: 잠긴 범위를 다른 핸들이 읽고 쓰면 실패한다.
//   Linux    fcntl F_OFD_SETLK(W) — 열린 파일 설명 단위, 권고 (advisory) 잠금. 같은 프로세스의 다른 File 과도 충돌한다.
//   macOS    flock (파일 전체) / fcntl F_SETLK (범위, 프로세스 단위 — 같은 프로세스 안에서는 충돌하지 않는다), 권고 잠금.
// length == 0 은 "offset 부터 끝까지 (앞으로 늘어나는 부분 포함)" 이다.
//
// 스레드 안전: File 객체 하나를 여러 스레드가 동시에 쓰면 seek 위치가 섞인다 — 동시 사용에는 readAt/writeAt (위치 독립) 을 쓴다.
// close/move 는 다른 호출과 동시에 하지 않는다.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>

#include <platformoryta/error/PlatformError.hpp>
#include <platformoryta/filesystem/FileSystem.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::filesystem {

// Windows HANDLE (정수로) · POSIX 파일 설명자
using NativeFileHandle = std::intptr_t;
inline constexpr NativeFileHandle kInvalidFileHandle = -1;

enum class FileAccess : u8 { Read = 1, Write = 2, ReadWrite = 3 };
enum class FileCreation : u8 {
    OpenExisting,     // 없으면 NotFound
    CreateNew,        // 있으면 AlreadyExists
    CreateAlways,     // 없으면 만들고 있으면 비운다
    OpenAlways,       // 없으면 만든다
    TruncateExisting, // 있어야 하고 비운다
};
enum class FileShare : u8 { None = 0, Read = 1, Write = 2, Delete = 4, All = 7 }; // Windows 공유 모드 (POSIX 는 무시)
enum class SeekOrigin : u8 { Begin, Current, End };
enum class LockMode : u8 { Shared, Exclusive };

struct FileOpenOptions {
    FileAccess access = FileAccess::Read;
    FileCreation creation = FileCreation::OpenExisting;
    FileShare share = FileShare::All;
    bool append = false;                              // 모든 쓰기를 끝에 (write 만; writeAt 은 위치를 따른다)
    Permissions createPermissions = static_cast<Permissions>(0644); // 새 파일 (POSIX, umask 적용)
};

class File {
public:
    File() noexcept = default;
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    PLATFORMORYTA_API File(File&& other) noexcept;
    PLATFORMORYTA_API File& operator=(File&& other) noexcept;
    PLATFORMORYTA_API ~File();

    [[nodiscard]] PLATFORMORYTA_API static Result<File> open(const std::filesystem::path& path,
                                                             const FileOpenOptions& options = {});
    // 소유권을 가져온다 (handle 은 이 객체가 닫는다)
    [[nodiscard]] PLATFORMORYTA_API static File adopt(NativeFileHandle handle) noexcept;

    [[nodiscard]] PLATFORMORYTA_API Result<usize> read(std::span<std::byte> buffer);
    [[nodiscard]] PLATFORMORYTA_API Result<usize> write(std::span<const std::byte> data);
    // 위치 지정 입출력 (pread · pwrite · OVERLAPPED 오프셋): 여러 스레드가 같은 File 에 동시에 불러도 서로의 위치에 영향이 없다.
    // ★ Windows 제한: 동기 핸들에 OVERLAPPED 오프셋을 주면 운영체제가 파일 포인터를 전송한 범위의 끝으로 옮긴다 (ReadFile/WriteFile
    //   문서화된 동작). readAt/writeAt 뒤에 read/write 를 섞어 쓰면 seek 로 위치를 다시 정한다. POSIX 는 파일 포인터를 바꾸지 않는다.
    [[nodiscard]] PLATFORMORYTA_API Result<usize> readAt(u64 offset, std::span<std::byte> buffer);
    [[nodiscard]] PLATFORMORYTA_API Result<usize> writeAt(u64 offset, std::span<const std::byte> data);
    // data 전체를 쓴다 (부분 쓰기를 반복)
    [[nodiscard]] PLATFORMORYTA_API Result<void> writeAll(std::span<const std::byte> data);
    [[nodiscard]] PLATFORMORYTA_API Result<u64> seek(i64 offset, SeekOrigin origin = SeekOrigin::Begin);
    [[nodiscard]] PLATFORMORYTA_API Result<u64> size() const;
    [[nodiscard]] PLATFORMORYTA_API Result<void> resize(u64 newSize);
    // 운영체제 캐시를 저장 장치에 (FlushFileBuffers · fsync · macOS F_FULLFSYNC)
    [[nodiscard]] PLATFORMORYTA_API Result<void> flush();
    [[nodiscard]] PLATFORMORYTA_API Result<FileInfo> info() const;

    [[nodiscard]] PLATFORMORYTA_API Result<void> lock(LockMode mode, u64 offset = 0, u64 length = 0);
    // 잠그면 true, 다른 곳이 잠그고 있으면 false (오류 아님)
    [[nodiscard]] PLATFORMORYTA_API Result<bool> tryLock(LockMode mode, u64 offset = 0, u64 length = 0);
    [[nodiscard]] PLATFORMORYTA_API Result<void> unlock(u64 offset = 0, u64 length = 0);

    PLATFORMORYTA_API void close() noexcept;
    [[nodiscard]] PLATFORMORYTA_API NativeFileHandle release() noexcept;
    [[nodiscard]] bool isOpen() const noexcept { return m_handle != kInvalidFileHandle; }
    [[nodiscard]] NativeFileHandle nativeHandle() const noexcept { return m_handle; }
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return m_path; }

private:
    NativeFileHandle m_handle = kInvalidFileHandle;
    std::filesystem::path m_path;
};

// 잠금 RAII. File 보다 먼저 소멸해야 한다 (File 을 참조한다)
class FileLock {
public:
    FileLock() noexcept = default;
    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;
    PLATFORMORYTA_API FileLock(FileLock&& other) noexcept;
    PLATFORMORYTA_API FileLock& operator=(FileLock&& other) noexcept;
    PLATFORMORYTA_API ~FileLock();

    // 기다려서 잠근다
    [[nodiscard]] PLATFORMORYTA_API static Result<FileLock> acquire(File& file, LockMode mode, u64 offset = 0,
                                                                    u64 length = 0);
    // 바로 잠글 수 없으면 ResourceBusy
    [[nodiscard]] PLATFORMORYTA_API static Result<FileLock> tryAcquire(File& file, LockMode mode, u64 offset = 0,
                                                                       u64 length = 0);
    PLATFORMORYTA_API Result<void> unlock();
    [[nodiscard]] bool owns() const noexcept { return m_file != nullptr; }

private:
    File* m_file = nullptr;
    u64 m_offset = 0;
    u64 m_length = 0;
};

} // namespace platformoryta::filesystem
