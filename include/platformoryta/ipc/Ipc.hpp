#pragma once
// 프로세스 간 통신 (IPC) 모듈 — 공유 메모리(SharedMemory) 및 명명된 파이프(NamedPipe) (v0.2.0).
//
// - Windows: Win32 FileMapping (CreateFileMappingW / OpenFileMappingW / MapViewOfFile) 및
//            Win32 Named Pipe (\\.\pipe\<name>, CreateNamedPipeW / ConnectNamedPipe / CreateFileW).
// - POSIX:   아직 구현되지 않았다. 모든 생성 · 연결 호출이 PlatformErrorCode::Unsupported 를 반환한다
//            (shm_open / mmap 및 FIFO 기반 구현 예정).

#include <cstddef>
#include <memory>
#include <span>
#include <string_view>

#include <platformoryta/Export.hpp>
#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::ipc {

// 명명된 공유 메모리 영역 (RAII, 이동 전용)
class PLATFORMORYTA_API SharedMemory {
public:
    SharedMemory() noexcept;
    SharedMemory(SharedMemory&& other) noexcept;
    SharedMemory& operator=(SharedMemory&& other) noexcept;
    SharedMemory(const SharedMemory&) = delete;
    SharedMemory& operator=(const SharedMemory&) = delete;
    ~SharedMemory();

    // 새 공유 메모리를 생성(또는 기존 매핑 열기)한다.
    [[nodiscard]] static Result<SharedMemory> create(std::string_view name, usize sizeBytes);
    // 이미 존재하는 공유 메모리를 연다.
    [[nodiscard]] static Result<SharedMemory> open(std::string_view name, usize sizeBytes);

    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] usize size() const noexcept;
    [[nodiscard]] std::span<std::byte> bytes() noexcept;
    [[nodiscard]] std::span<const std::byte> bytes() const noexcept;
    void close() noexcept;

private:
    struct Impl;
    explicit SharedMemory(std::unique_ptr<Impl> impl) noexcept;
    std::unique_ptr<Impl> m_impl;
};

// 명명된 파이프 서버 (단일 연결 동기 스트림, RAII)
class PLATFORMORYTA_API NamedPipeServer {
public:
    NamedPipeServer() noexcept;
    NamedPipeServer(NamedPipeServer&& other) noexcept;
    NamedPipeServer& operator=(NamedPipeServer&& other) noexcept;
    NamedPipeServer(const NamedPipeServer&) = delete;
    NamedPipeServer& operator=(const NamedPipeServer&) = delete;
    ~NamedPipeServer();

    [[nodiscard]] static Result<NamedPipeServer> create(std::string_view name, usize bufferSize = 65536u);

    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] Result<void> waitForConnection();
    [[nodiscard]] Result<usize> read(std::span<std::byte> dst);
    [[nodiscard]] Result<usize> write(std::span<const std::byte> src);
    void disconnect() noexcept;
    void close() noexcept;

private:
    struct Impl;
    explicit NamedPipeServer(std::unique_ptr<Impl> impl) noexcept;
    std::unique_ptr<Impl> m_impl;
};

// 명명된 파이프 클라이언트 (RAII)
class PLATFORMORYTA_API NamedPipeClient {
public:
    NamedPipeClient() noexcept;
    NamedPipeClient(NamedPipeClient&& other) noexcept;
    NamedPipeClient& operator=(NamedPipeClient&& other) noexcept;
    NamedPipeClient(const NamedPipeClient&) = delete;
    NamedPipeClient& operator=(const NamedPipeClient&) = delete;
    ~NamedPipeClient();

    [[nodiscard]] static Result<NamedPipeClient> connect(std::string_view name, u32 timeoutMs = 5000u);

    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] Result<usize> read(std::span<std::byte> dst);
    [[nodiscard]] Result<usize> write(std::span<const std::byte> src);
    void close() noexcept;

private:
    struct Impl;
    explicit NamedPipeClient(std::unique_ptr<Impl> impl) noexcept;
    std::unique_ptr<Impl> m_impl;
};

} // namespace platformoryta::ipc
