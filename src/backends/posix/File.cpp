// POSIX Backend — 파일 핸들 (open · pread/pwrite · OFD/flock 잠금) · 메모리 매핑 (mmap).
//
// 잠금: Linux 는 열린 파일 설명 (OFD) 잠금 (F_OFD_SETLK) — Windows LockFileEx 처럼 같은 프로세스 안의 다른 핸들끼리도 충돌한다.
// macOS 에는 OFD 잠금이 없다: 파일 전체 잠금 (offset 0 · length 0) 은 flock (열린 파일 설명 단위 — 같은 의미),
// 바이트 범위 잠금은 fcntl F_SETLK (프로세스 단위 — 같은 프로세스의 다른 핸들끼리는 충돌하지 않는다. 문서화된 제한).

#include <algorithm>
#include <climits>

#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>

#include "PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace filesystem;

namespace {
constexpr usize kMaxChunk = static_cast<usize>(1) << 30; // 한 번의 read/write (SSIZE_MAX 이하 · macOS INT_MAX 한도)
int fdOf(NativeFileHandle h) noexcept {
    return static_cast<int>(h);
}
} // namespace

Result<NativeFileHandle> fileOpen(const std::filesystem::path& path, const FileOpenOptions& o) {
    int flags = O_CLOEXEC;
    switch (o.access) {
    case FileAccess::Read: flags |= O_RDONLY; break;
    case FileAccess::Write: flags |= O_WRONLY; break;
    case FileAccess::ReadWrite: flags |= O_RDWR; break;
    }
    switch (o.creation) {
    case FileCreation::OpenExisting: break;
    case FileCreation::CreateNew: flags |= O_CREAT | O_EXCL; break;
    case FileCreation::CreateAlways: flags |= O_CREAT | O_TRUNC; break;
    case FileCreation::OpenAlways: flags |= O_CREAT; break;
    case FileCreation::TruncateExisting: flags |= O_TRUNC; break;
    }
    if (o.append) {
        flags |= O_APPEND;
    }
    const auto mode = static_cast<mode_t>(static_cast<unsigned>(o.createPermissions) & 07777);
    const int fd = posix::retry([&] { return ::open(path.c_str(), flags, mode); });
    if (fd < 0) {
        return posix::lastError("open failed", pathToUtf8(path));
    }
    return static_cast<NativeFileHandle>(fd);
}

void fileClose(NativeFileHandle handle) noexcept {
    ::close(fdOf(handle)); // EINTR 이어도 다시 닫지 않는다 (Linux · macOS 에서 이미 닫혔다)
}

Result<usize> fileRead(NativeFileHandle handle, std::span<std::byte> buffer) {
    const ssize_t n = posix::retry([&] { return ::read(fdOf(handle), buffer.data(), std::min(buffer.size(), kMaxChunk)); });
    if (n < 0) {
        return posix::lastError("read failed");
    }
    return static_cast<usize>(n);
}

Result<usize> fileWrite(NativeFileHandle handle, std::span<const std::byte> data) {
    const ssize_t n = posix::retry([&] { return ::write(fdOf(handle), data.data(), std::min(data.size(), kMaxChunk)); });
    if (n < 0) {
        return posix::lastError("write failed");
    }
    return static_cast<usize>(n);
}

Result<usize> fileReadAt(NativeFileHandle handle, u64 offset, std::span<std::byte> buffer) {
    const ssize_t n = posix::retry(
        [&] { return ::pread(fdOf(handle), buffer.data(), std::min(buffer.size(), kMaxChunk), static_cast<off_t>(offset)); });
    if (n < 0) {
        return posix::lastError("pread failed");
    }
    return static_cast<usize>(n);
}

Result<usize> fileWriteAt(NativeFileHandle handle, u64 offset, std::span<const std::byte> data) {
    const ssize_t n = posix::retry(
        [&] { return ::pwrite(fdOf(handle), data.data(), std::min(data.size(), kMaxChunk), static_cast<off_t>(offset)); });
    if (n < 0) {
        return posix::lastError("pwrite failed");
    }
    return static_cast<usize>(n);
}

Result<u64> fileSeek(NativeFileHandle handle, i64 offset, SeekOrigin origin) {
    const int whence = origin == SeekOrigin::Begin ? SEEK_SET : origin == SeekOrigin::Current ? SEEK_CUR : SEEK_END;
    const off_t r = ::lseek(fdOf(handle), static_cast<off_t>(offset), whence);
    if (r < 0) {
        return posix::lastError("lseek failed");
    }
    return static_cast<u64>(r);
}

Result<u64> fileSize(NativeFileHandle handle) {
    struct stat st{};
    if (::fstat(fdOf(handle), &st) != 0) {
        return posix::lastError("fstat failed");
    }
    return static_cast<u64>(st.st_size);
}

Result<void> fileResize(NativeFileHandle handle, u64 size) {
    if (posix::retry([&] { return ::ftruncate(fdOf(handle), static_cast<off_t>(size)); }) != 0) {
        return posix::lastError("ftruncate failed");
    }
    return {};
}

Result<void> fileFlush(NativeFileHandle handle) {
#if defined(__APPLE__)
    // macOS 의 fsync 는 장치 캐시까지 비우지 않는다 — F_FULLFSYNC 를 먼저 시도하고, 지원하지 않는 파일 시스템이면 fsync
    if (::fcntl(fdOf(handle), F_FULLFSYNC) == 0) {
        return {};
    }
#endif
    if (posix::retry([&] { return ::fsync(fdOf(handle)); }) != 0) {
        return posix::lastError("fsync failed");
    }
    return {};
}

namespace {

struct flock rangeLock(short type, u64 offset, u64 length) noexcept {
    struct flock fl{};
    fl.l_type = type;
    fl.l_whence = SEEK_SET;
    fl.l_start = static_cast<off_t>(offset);
    fl.l_len = static_cast<off_t>(length); // 0 = 파일 끝까지 (이후 늘어나는 부분 포함)
    return fl;
}

bool wouldBlock(int e) noexcept {
    return e == EAGAIN || e == EACCES || e == EWOULDBLOCK;
}

} // namespace

Result<bool> fileLock(NativeFileHandle handle, LockMode mode, u64 offset, u64 length, bool wait) {
    const int fd = fdOf(handle);
#if defined(__linux__) && defined(F_OFD_SETLK)
    struct flock fl = rangeLock(mode == LockMode::Exclusive ? F_WRLCK : F_RDLCK, offset, length);
    const int rc = posix::retry([&] { return ::fcntl(fd, wait ? F_OFD_SETLKW : F_OFD_SETLK, &fl); });
    if (rc != 0) {
        const int e = errno;
        if (!wait && wouldBlock(e)) {
            return false;
        }
        return posix::errnoError(e, "fcntl(F_OFD_SETLK) failed");
    }
    return true;
#else
    if (offset == 0 && length == 0) {
        const int op = (mode == LockMode::Exclusive ? LOCK_EX : LOCK_SH) | (wait ? 0 : LOCK_NB);
        if (posix::retry([&] { return ::flock(fd, op); }) != 0) {
            const int e = errno;
            if (!wait && wouldBlock(e)) {
                return false;
            }
            return posix::errnoError(e, "flock failed");
        }
        return true;
    }
    struct flock fl = rangeLock(mode == LockMode::Exclusive ? F_WRLCK : F_RDLCK, offset, length);
    if (posix::retry([&] { return ::fcntl(fd, wait ? F_SETLKW : F_SETLK, &fl); }) != 0) {
        const int e = errno;
        if (!wait && wouldBlock(e)) {
            return false;
        }
        return posix::errnoError(e, "fcntl(F_SETLK) failed");
    }
    return true;
#endif
}

Result<void> fileUnlock(NativeFileHandle handle, u64 offset, u64 length) {
    const int fd = fdOf(handle);
#if defined(__linux__) && defined(F_OFD_SETLK)
    struct flock fl = rangeLock(F_UNLCK, offset, length);
    if (::fcntl(fd, F_OFD_SETLK, &fl) != 0) {
        return posix::lastError("fcntl(F_OFD_SETLK, F_UNLCK) failed");
    }
#else
    if (offset == 0 && length == 0) {
        if (::flock(fd, LOCK_UN) != 0) {
            return posix::lastError("flock(LOCK_UN) failed");
        }
        return {};
    }
    struct flock fl = rangeLock(F_UNLCK, offset, length);
    if (::fcntl(fd, F_SETLK, &fl) != 0) {
        return posix::lastError("fcntl(F_SETLK, F_UNLCK) failed");
    }
#endif
    return {};
}

Result<MappedRegion> mapFile(NativeFileHandle handle, MapAccess access, u64 alignedOffset, usize length) {
    int prot = PROT_READ;
    int flags = MAP_SHARED;
    if (access == MapAccess::ReadWrite) {
        prot |= PROT_WRITE;
    } else if (access == MapAccess::CopyOnWrite) {
        prot |= PROT_WRITE;
        flags = MAP_PRIVATE;
    }
    void* p = ::mmap(nullptr, length, prot, flags, fdOf(handle), static_cast<off_t>(alignedOffset));
    if (p == MAP_FAILED) {
        return posix::lastError("mmap failed");
    }
    return MappedRegion{p, length};
}

void unmapFile(MappedRegion region) noexcept {
    if (region.base != nullptr) {
        ::munmap(region.base, region.size);
    }
}

Result<void> flushMapping(void* address, usize length) {
    if (::msync(address, length, MS_SYNC) != 0) {
        return posix::lastError("msync failed");
    }
    return {};
}

Result<void> adviseMapping(void* address, usize length, MapAdvice advice) {
    int a = MADV_NORMAL;
    switch (advice) {
    case MapAdvice::Normal: a = MADV_NORMAL; break;
    case MapAdvice::Sequential: a = MADV_SEQUENTIAL; break;
    case MapAdvice::Random: a = MADV_RANDOM; break;
    case MapAdvice::WillNeed: a = MADV_WILLNEED; break;
    }
    if (::madvise(address, length, a) != 0) {
        return posix::lastError("madvise failed");
    }
    return {};
}

} // namespace platformoryta::detail::backend
