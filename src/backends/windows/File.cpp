// Windows Backend — 파일 핸들 · 잠금 (LockFileEx) · 메모리 매핑 (CreateFileMappingW).

#include <algorithm>
#include <limits>

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace filesystem;

namespace {
constexpr DWORD kMaxChunk = 1u << 30;

OVERLAPPED overlappedAt(u64 offset) noexcept {
    OVERLAPPED ov{};
    ov.Offset = static_cast<DWORD>(offset & 0xFFFFFFFFu);
    ov.OffsetHigh = static_cast<DWORD>(offset >> 32);
    return ov;
}

// length 0 = offset 부터 끝까지 (앞으로 늘어나는 부분 포함)
void lockRange(u64 offset, u64 length, DWORD& low, DWORD& high) noexcept {
    const u64 len = length == 0 ? std::numeric_limits<u64>::max() - offset : length;
    low = static_cast<DWORD>(len & 0xFFFFFFFFu);
    high = static_cast<DWORD>(len >> 32);
}
} // namespace

Result<NativeFileHandle> fileOpen(const std::filesystem::path& path, const FileOpenOptions& o) {
    DWORD access = 0;
    if ((static_cast<u8>(o.access) & 1u) != 0) {
        access |= GENERIC_READ;
    }
    if ((static_cast<u8>(o.access) & 2u) != 0) {
        access |= o.append ? (FILE_APPEND_DATA | FILE_WRITE_ATTRIBUTES | SYNCHRONIZE) : GENERIC_WRITE;
    }
    DWORD share = 0;
    if ((static_cast<u8>(o.share) & 1u) != 0) share |= FILE_SHARE_READ;
    if ((static_cast<u8>(o.share) & 2u) != 0) share |= FILE_SHARE_WRITE;
    if ((static_cast<u8>(o.share) & 4u) != 0) share |= FILE_SHARE_DELETE;
    DWORD disposition = OPEN_EXISTING;
    switch (o.creation) {
    case FileCreation::OpenExisting: disposition = OPEN_EXISTING; break;
    case FileCreation::CreateNew: disposition = CREATE_NEW; break;
    case FileCreation::CreateAlways: disposition = CREATE_ALWAYS; break;
    case FileCreation::OpenAlways: disposition = OPEN_ALWAYS; break;
    case FileCreation::TruncateExisting: disposition = TRUNCATE_EXISTING; break;
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, FALSE}; // 자식 프로세스에 상속하지 않는다
    HANDLE h = CreateFileW(toNativeLongPath(path).c_str(), access, share, &sa, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return win::lastError("CreateFileW failed", pathToUtf8(path));
    }
    return win::fromHandle(h);
}

void fileClose(NativeFileHandle handle) noexcept {
    CloseHandle(win::toHandle(handle));
}

Result<usize> fileRead(NativeFileHandle handle, std::span<std::byte> buffer) {
    DWORD got = 0;
    const DWORD want = static_cast<DWORD>(std::min<usize>(buffer.size(), kMaxChunk));
    if (!ReadFile(win::toHandle(handle), buffer.data(), want, &got, nullptr)) {
        const DWORD err = GetLastError();
        if (err == ERROR_BROKEN_PIPE || err == ERROR_HANDLE_EOF) {
            return usize{0};
        }
        return nativeError(win::win32(err), "ReadFile failed");
    }
    return static_cast<usize>(got);
}

Result<usize> fileWrite(NativeFileHandle handle, std::span<const std::byte> data) {
    DWORD put = 0;
    const DWORD want = static_cast<DWORD>(std::min<usize>(data.size(), kMaxChunk));
    if (!WriteFile(win::toHandle(handle), data.data(), want, &put, nullptr)) {
        return win::lastError("WriteFile failed");
    }
    return static_cast<usize>(put);
}

Result<usize> fileReadAt(NativeFileHandle handle, u64 offset, std::span<std::byte> buffer) {
    OVERLAPPED ov = overlappedAt(offset);
    DWORD got = 0;
    const DWORD want = static_cast<DWORD>(std::min<usize>(buffer.size(), kMaxChunk));
    if (!ReadFile(win::toHandle(handle), buffer.data(), want, &got, &ov)) {
        const DWORD err = GetLastError();
        if (err == ERROR_HANDLE_EOF) {
            return usize{0};
        }
        return nativeError(win::win32(err), "ReadFile failed");
    }
    return static_cast<usize>(got);
}

Result<usize> fileWriteAt(NativeFileHandle handle, u64 offset, std::span<const std::byte> data) {
    OVERLAPPED ov = overlappedAt(offset);
    DWORD put = 0;
    const DWORD want = static_cast<DWORD>(std::min<usize>(data.size(), kMaxChunk));
    if (!WriteFile(win::toHandle(handle), data.data(), want, &put, &ov)) {
        return win::lastError("WriteFile failed");
    }
    return static_cast<usize>(put);
}

Result<u64> fileSeek(NativeFileHandle handle, i64 offset, SeekOrigin origin) {
    LARGE_INTEGER dist;
    dist.QuadPart = offset;
    LARGE_INTEGER pos{};
    const DWORD method = origin == SeekOrigin::Begin ? FILE_BEGIN : origin == SeekOrigin::Current ? FILE_CURRENT : FILE_END;
    if (!SetFilePointerEx(win::toHandle(handle), dist, &pos, method)) {
        return win::lastError("SetFilePointerEx failed");
    }
    return static_cast<u64>(pos.QuadPart);
}

Result<u64> fileSize(NativeFileHandle handle) {
    LARGE_INTEGER s{};
    if (!GetFileSizeEx(win::toHandle(handle), &s)) {
        return win::lastError("GetFileSizeEx failed");
    }
    return static_cast<u64>(s.QuadPart);
}

Result<void> fileResize(NativeFileHandle handle, u64 size) {
    FILE_END_OF_FILE_INFO eof{};
    eof.EndOfFile.QuadPart = static_cast<LONGLONG>(size);
    if (!SetFileInformationByHandle(win::toHandle(handle), FileEndOfFileInfo, &eof, sizeof(eof))) {
        return win::lastError("SetFileInformationByHandle(EndOfFile) failed");
    }
    return {};
}

Result<void> fileFlush(NativeFileHandle handle) {
    if (!FlushFileBuffers(win::toHandle(handle))) {
        return win::lastError("FlushFileBuffers failed");
    }
    return {};
}

Result<bool> fileLock(NativeFileHandle handle, LockMode mode, u64 offset, u64 length, bool wait) {
    DWORD low = 0, high = 0;
    lockRange(offset, length, low, high);
    OVERLAPPED ov = overlappedAt(offset);
    DWORD flags = mode == LockMode::Exclusive ? LOCKFILE_EXCLUSIVE_LOCK : 0;
    if (!wait) {
        flags |= LOCKFILE_FAIL_IMMEDIATELY;
    }
    if (!LockFileEx(win::toHandle(handle), flags, 0, low, high, &ov)) {
        const DWORD err = GetLastError();
        if (!wait && (err == ERROR_LOCK_VIOLATION || err == ERROR_IO_PENDING)) {
            return false;
        }
        return nativeError(win::win32(err), "LockFileEx failed");
    }
    return true;
}

Result<void> fileUnlock(NativeFileHandle handle, u64 offset, u64 length) {
    DWORD low = 0, high = 0;
    lockRange(offset, length, low, high);
    OVERLAPPED ov = overlappedAt(offset);
    if (!UnlockFileEx(win::toHandle(handle), 0, low, high, &ov)) {
        return win::lastError("UnlockFileEx failed");
    }
    return {};
}

Result<MappedRegion> mapFile(NativeFileHandle handle, MapAccess access, u64 alignedOffset, usize length) {
    DWORD protect = PAGE_READONLY;
    DWORD viewAccess = FILE_MAP_READ;
    if (access == MapAccess::ReadWrite) {
        protect = PAGE_READWRITE;
        viewAccess = FILE_MAP_WRITE;
    } else if (access == MapAccess::CopyOnWrite) {
        protect = PAGE_WRITECOPY;
        viewAccess = FILE_MAP_COPY;
    }
    win::Handle mapping(CreateFileMappingW(win::toHandle(handle), nullptr, protect, 0, 0, nullptr));
    if (!mapping) {
        return win::lastError("CreateFileMappingW failed");
    }
    void* base = MapViewOfFile(mapping.get(), viewAccess, static_cast<DWORD>(alignedOffset >> 32),
                               static_cast<DWORD>(alignedOffset & 0xFFFFFFFFu), length);
    if (base == nullptr) {
        return win::lastError("MapViewOfFile failed");
    }
    return MappedRegion{base, length}; // 매핑 객체 핸들은 닫아도 뷰가 살아 있는 동안 유지된다
}

void unmapFile(MappedRegion region) noexcept {
    UnmapViewOfFile(region.base);
}

Result<void> flushMapping(void* address, usize length) {
    if (!FlushViewOfFile(address, length)) {
        return win::lastError("FlushViewOfFile failed");
    }
    return {};
}

Result<void> adviseMapping(void* address, usize length, MapAdvice advice) {
    switch (advice) {
    case MapAdvice::Normal:
        return {};
    case MapAdvice::WillNeed: {
        WIN32_MEMORY_RANGE_ENTRY range{address, length};
        if (!PrefetchVirtualMemory(GetCurrentProcess(), 1, &range, 0)) {
            return win::lastError("PrefetchVirtualMemory failed");
        }
        return {};
    }
    case MapAdvice::Sequential:
    case MapAdvice::Random:
        break;
    }
    return makeError(PlatformErrorCode::Unsupported, "Windows has no sequential/random access hint for mapped views");
}

} // namespace platformoryta::detail::backend
