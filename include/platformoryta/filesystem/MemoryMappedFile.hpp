#pragma once
// 메모리 매핑 파일 (File System Platform 모듈). docs/API.md "filesystem"
//
//   namespace fs = platformoryta::filesystem;
//   auto map = fs::MemoryMappedFile::open(path, fs::MapAccess::ReadOnly);
//   if (map) { std::span<const std::byte> bytes = map->data(); }
//   // 큰 파일의 일부: offset 은 아무 값이어도 된다 (내부에서 할당 단위로 내려 맞추고 포인터를 보정한다)
//   auto part = fs::MemoryMappedFile::map(file, fs::MapAccess::ReadWrite, 1'000'000, 4096);
//
// 소유권: 이동 전용 RAII. 소멸자 · unmap() 이 매핑을 해제한다. 매핑은 File 과 독립적이다 (map 뒤에 File 을 닫아도 된다).
// 크기 0 파일은 매핑할 수 없다 (InvalidArgument). 매핑 범위 밖을 읽거나 파일이 다른 곳에서 잘리면 운영체제가 신호
// (SIGBUS) · 예외 (EXCEPTION_IN_PAGE_ERROR) 를 낸다 — 다른 프로세스가 같은 파일을 줄이지 않는 경우에만 쓴다.
// Windows ReadWrite 매핑은 파일 크기를 넘을 수 없다 (먼저 File::resize).
// 스레드 안전: 매핑된 메모리 접근의 동기화는 호출자 책임. 객체 자체는 이동 · 해제 중 다른 스레드가 쓰지 않는다.

#include <cstddef>
#include <filesystem>
#include <span>

#include <platformoryta/error/PlatformError.hpp>
#include <platformoryta/filesystem/File.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::filesystem {

enum class MapAccess : u8 { ReadOnly, ReadWrite, CopyOnWrite };
enum class MapAdvice : u8 { Normal, Sequential, Random, WillNeed };

class MemoryMappedFile {
public:
    MemoryMappedFile() noexcept = default;
    MemoryMappedFile(const MemoryMappedFile&) = delete;
    MemoryMappedFile& operator=(const MemoryMappedFile&) = delete;
    PLATFORMORYTA_API MemoryMappedFile(MemoryMappedFile&& other) noexcept;
    PLATFORMORYTA_API MemoryMappedFile& operator=(MemoryMappedFile&& other) noexcept;
    PLATFORMORYTA_API ~MemoryMappedFile();

    // length == 0: offset 부터 파일 끝까지
    [[nodiscard]] PLATFORMORYTA_API static Result<MemoryMappedFile> map(const File& file, MapAccess access,
                                                                        u64 offset = 0, usize length = 0);
    [[nodiscard]] PLATFORMORYTA_API static Result<MemoryMappedFile> open(const std::filesystem::path& path,
                                                                         MapAccess access, u64 offset = 0,
                                                                         usize length = 0);

    [[nodiscard]] std::span<std::byte> data() noexcept { return {m_data, m_size}; }
    [[nodiscard]] std::span<const std::byte> data() const noexcept { return {m_data, m_size}; }
    [[nodiscard]] usize size() const noexcept { return m_size; }
    [[nodiscard]] bool isMapped() const noexcept { return m_base != nullptr; }
    [[nodiscard]] MapAccess access() const noexcept { return m_access; }

    // 바뀐 페이지를 파일에 쓴다 (FlushViewOfFile + FlushFileBuffers 는 하지 않는다 · msync MS_SYNC). length 0 = 전체
    [[nodiscard]] PLATFORMORYTA_API Result<void> flush(usize offset = 0, usize length = 0);
    // 접근 패턴 힌트 (madvise · Windows PrefetchVirtualMemory 는 WillNeed 만). 지원하지 않는 힌트는 Unsupported
    [[nodiscard]] PLATFORMORYTA_API Result<void> advise(MapAdvice advice);
    PLATFORMORYTA_API void unmap() noexcept;

    // 매핑 offset 정렬 단위 (Windows 64 KiB · POSIX 페이지 크기)
    [[nodiscard]] PLATFORMORYTA_API static usize allocationGranularity() noexcept;

private:
    void* m_base = nullptr;   // 운영체제가 돌려준 (정렬된) 시작
    usize m_mappedSize = 0;   // 정렬 보정을 포함한 크기
    std::byte* m_data = nullptr;
    usize m_size = 0;
    MapAccess m_access = MapAccess::ReadOnly;
};

} // namespace platformoryta::filesystem
