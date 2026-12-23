// File · FileLock · MemoryMappedFile — RAII 와 인자 검증. 운영체제 호출은 Backend.

#include <cstdint>
#include <utility>

#include <platformoryta/filesystem/File.hpp>
#include <platformoryta/filesystem/MemoryMappedFile.hpp>
#include <platformoryta/hardware/Hardware.hpp>

#include "internal/Backend.hpp"
#include "internal/Text.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::filesystem {

namespace be = detail::backend;

namespace {
std::unexpected<PlatformError> closedError() {
    return makeError(PlatformErrorCode::InvalidHandle, "file is not open");
}
} // namespace

File::File(File&& other) noexcept
    : m_handle(std::exchange(other.m_handle, kInvalidFileHandle)), m_path(std::move(other.m_path)) {}

File& File::operator=(File&& other) noexcept {
    if (this != &other) {
        close();
        m_handle = std::exchange(other.m_handle, kInvalidFileHandle);
        m_path = std::move(other.m_path);
    }
    return *this;
}

File::~File() {
    close();
}

Result<File> File::open(const std::filesystem::path& path, const FileOpenOptions& options) {
    if (path.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "empty path");
    }
    if ((static_cast<u8>(options.access) & 3u) == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "file access must include read or write");
    }
    if (options.creation != FileCreation::OpenExisting && (static_cast<u8>(options.access) & 2u) == 0 &&
        options.creation != FileCreation::OpenAlways) {
        return makeError(PlatformErrorCode::InvalidArgument, "creating or truncating a file needs write access");
    }
    auto h = be::fileOpen(path, options);
    if (!h) {
        return std::unexpected(std::move(h).error());
    }
    File f;
    f.m_handle = *h;
    f.m_path = path;
    return f;
}

File File::adopt(NativeFileHandle handle) noexcept {
    File f;
    f.m_handle = handle;
    return f;
}

Result<usize> File::read(std::span<std::byte> buffer) {
    if (!isOpen()) return closedError();
    return be::fileRead(m_handle, buffer);
}

Result<usize> File::write(std::span<const std::byte> data) {
    if (!isOpen()) return closedError();
    return be::fileWrite(m_handle, data);
}

Result<usize> File::readAt(u64 offset, std::span<std::byte> buffer) {
    if (!isOpen()) return closedError();
    return be::fileReadAt(m_handle, offset, buffer);
}

Result<usize> File::writeAt(u64 offset, std::span<const std::byte> data) {
    if (!isOpen()) return closedError();
    return be::fileWriteAt(m_handle, offset, data);
}

Result<void> File::writeAll(std::span<const std::byte> data) {
    while (!data.empty()) {
        auto n = write(data);
        if (!n) {
            return std::unexpected(std::move(n).error());
        }
        if (*n == 0) {
            return makeError(PlatformErrorCode::IOError, "write made no progress", detail::pathToUtf8(m_path));
        }
        data = data.subspan(*n);
    }
    return {};
}

Result<u64> File::seek(i64 offset, SeekOrigin origin) {
    if (!isOpen()) return closedError();
    return be::fileSeek(m_handle, offset, origin);
}

Result<u64> File::size() const {
    if (!isOpen()) return closedError();
    return be::fileSize(m_handle);
}

Result<void> File::resize(u64 newSize) {
    if (!isOpen()) return closedError();
    return be::fileResize(m_handle, newSize);
}

Result<void> File::flush() {
    if (!isOpen()) return closedError();
    return be::fileFlush(m_handle);
}

Result<FileInfo> File::info() const {
    if (!isOpen()) return closedError();
    return be::fileInfo(m_handle, m_path);
}

Result<void> File::lock(LockMode mode, u64 offset, u64 length) {
    if (!isOpen()) return closedError();
    auto r = be::fileLock(m_handle, mode, offset, length, true);
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    return {};
}

Result<bool> File::tryLock(LockMode mode, u64 offset, u64 length) {
    if (!isOpen()) return closedError();
    return be::fileLock(m_handle, mode, offset, length, false);
}

Result<void> File::unlock(u64 offset, u64 length) {
    if (!isOpen()) return closedError();
    return be::fileUnlock(m_handle, offset, length);
}

void File::close() noexcept {
    if (m_handle != kInvalidFileHandle) {
        be::fileClose(m_handle);
        m_handle = kInvalidFileHandle;
    }
}

NativeFileHandle File::release() noexcept {
    return std::exchange(m_handle, kInvalidFileHandle);
}

// --- FileLock ------------------------------------------------------------------------------------
FileLock::FileLock(FileLock&& other) noexcept
    : m_file(std::exchange(other.m_file, nullptr)), m_offset(other.m_offset), m_length(other.m_length) {}

FileLock& FileLock::operator=(FileLock&& other) noexcept {
    if (this != &other) {
        (void)unlock();
        m_file = std::exchange(other.m_file, nullptr);
        m_offset = other.m_offset;
        m_length = other.m_length;
    }
    return *this;
}

FileLock::~FileLock() {
    (void)unlock();
}

Result<FileLock> FileLock::acquire(File& file, LockMode mode, u64 offset, u64 length) {
    if (auto r = file.lock(mode, offset, length); !r) {
        return std::unexpected(std::move(r).error());
    }
    FileLock l;
    l.m_file = &file;
    l.m_offset = offset;
    l.m_length = length;
    return l;
}

Result<FileLock> FileLock::tryAcquire(File& file, LockMode mode, u64 offset, u64 length) {
    auto r = file.tryLock(mode, offset, length);
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    if (!*r) {
        return makeError(PlatformErrorCode::ResourceBusy, "file is locked by another owner", detail::pathToUtf8(file.path()));
    }
    FileLock l;
    l.m_file = &file;
    l.m_offset = offset;
    l.m_length = length;
    return l;
}

Result<void> FileLock::unlock() {
    if (m_file == nullptr) {
        return {};
    }
    File* f = std::exchange(m_file, nullptr);
    if (!f->isOpen()) {
        return {}; // 닫힌 파일의 잠금은 운영체제가 이미 풀었다
    }
    return f->unlock(m_offset, m_length);
}

// --- MemoryMappedFile ----------------------------------------------------------------------------
MemoryMappedFile::MemoryMappedFile(MemoryMappedFile&& o) noexcept
    : m_base(std::exchange(o.m_base, nullptr)), m_mappedSize(std::exchange(o.m_mappedSize, 0)),
      m_data(std::exchange(o.m_data, nullptr)), m_size(std::exchange(o.m_size, 0)), m_access(o.m_access) {}

MemoryMappedFile& MemoryMappedFile::operator=(MemoryMappedFile&& o) noexcept {
    if (this != &o) {
        unmap();
        m_base = std::exchange(o.m_base, nullptr);
        m_mappedSize = std::exchange(o.m_mappedSize, 0);
        m_data = std::exchange(o.m_data, nullptr);
        m_size = std::exchange(o.m_size, 0);
        m_access = o.m_access;
    }
    return *this;
}

MemoryMappedFile::~MemoryMappedFile() {
    unmap();
}

usize MemoryMappedFile::allocationGranularity() noexcept {
    static const usize g = static_cast<usize>(be::queryAllocationGranularity());
    return g;
}

Result<MemoryMappedFile> MemoryMappedFile::map(const File& file, MapAccess access, u64 offset, usize length) {
    if (!file.isOpen()) {
        return makeError(PlatformErrorCode::InvalidHandle, "file is not open");
    }
    auto fileSize = file.size();
    if (!fileSize) {
        return std::unexpected(std::move(fileSize).error());
    }
    if (*fileSize == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "cannot map an empty file", detail::pathToUtf8(file.path()));
    }
    if (offset >= *fileSize) {
        return makeError(PlatformErrorCode::InvalidArgument, "offset is past the end of the file");
    }
    u64 want = length == 0 ? *fileSize - offset : length;
    if (offset + want > *fileSize) {
        return makeError(PlatformErrorCode::InvalidArgument, "mapping range exceeds the file size");
    }
    if (want > static_cast<u64>(static_cast<usize>(-1))) {
        return makeError(PlatformErrorCode::ResourceExhausted, "mapping does not fit in the address space");
    }
    const u64 gran = allocationGranularity();
    const u64 aligned = offset - (offset % gran);
    const u64 delta = offset - aligned;
    auto region = be::mapFile(file.nativeHandle(), access, aligned, static_cast<usize>(want + delta));
    if (!region) {
        return std::unexpected(std::move(region).error());
    }
    MemoryMappedFile m;
    m.m_base = region->base;
    m.m_mappedSize = region->size;
    m.m_data = static_cast<std::byte*>(region->base) + delta;
    m.m_size = static_cast<usize>(want);
    m.m_access = access;
    return m;
}

Result<MemoryMappedFile> MemoryMappedFile::open(const std::filesystem::path& path, MapAccess access, u64 offset,
                                                usize length) {
    FileOpenOptions opt;
    opt.access = access == MapAccess::ReadWrite ? FileAccess::ReadWrite : FileAccess::Read;
    auto f = File::open(path, opt);
    if (!f) {
        return std::unexpected(std::move(f).error());
    }
    return map(*f, access, offset, length); // 매핑은 파일 핸들과 독립 — f 는 여기서 닫혀도 된다
}

Result<void> MemoryMappedFile::flush(usize offset, usize length) {
    if (!isMapped()) {
        return makeError(PlatformErrorCode::InvalidHandle, "not mapped");
    }
    if (m_access != MapAccess::ReadWrite) {
        return {}; // 읽기 전용 · copy-on-write 는 파일에 쓸 것이 없다
    }
    if (offset > m_size || (length != 0 && offset + length > m_size)) {
        return makeError(PlatformErrorCode::InvalidArgument, "flush range is outside the mapping");
    }
    const usize len = length == 0 ? m_size - offset : length;
    // 페이지 경계로 내려 맞춘다 (msync 는 페이지 정렬 주소가 필요하다)
    auto* start = m_data + offset;
    const auto page = static_cast<usize>(hardware::pageSize());
    const auto addr = reinterpret_cast<std::uintptr_t>(start);
    const auto alignedAddr = addr - (addr % page);
    return be::flushMapping(reinterpret_cast<void*>(alignedAddr), len + (addr - alignedAddr));
}

Result<void> MemoryMappedFile::advise(MapAdvice advice) {
    if (!isMapped()) {
        return makeError(PlatformErrorCode::InvalidHandle, "not mapped");
    }
    return be::adviseMapping(m_base, m_mappedSize, advice);
}

void MemoryMappedFile::unmap() noexcept {
    if (m_base != nullptr) {
        be::unmapFile({m_base, m_mappedSize});
        m_base = nullptr;
        m_mappedSize = 0;
        m_data = nullptr;
        m_size = 0;
    }
}

} // namespace platformoryta::filesystem
