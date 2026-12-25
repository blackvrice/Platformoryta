// POSIX IPC 백엔드 스텁 (v0.2.0 — 추후 shm_open / mkfifo 구현 확장 대상).

#include <platformoryta/ipc/Ipc.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::ipc {

struct SharedMemory::Impl {};
SharedMemory::SharedMemory() noexcept = default;
SharedMemory::SharedMemory(std::unique_ptr<Impl> impl) noexcept : m_impl(std::move(impl)) {}
SharedMemory::SharedMemory(SharedMemory&&) noexcept = default;
SharedMemory& SharedMemory::operator=(SharedMemory&&) noexcept = default;
SharedMemory::~SharedMemory() = default;
Result<SharedMemory> SharedMemory::create(std::string_view, usize) {
    return makeError(PlatformErrorCode::Unsupported, "POSIX SharedMemory not yet implemented");
}
Result<SharedMemory> SharedMemory::open(std::string_view, usize) {
    return makeError(PlatformErrorCode::Unsupported, "POSIX SharedMemory not yet implemented");
}
bool SharedMemory::isOpen() const noexcept { return false; }
usize SharedMemory::size() const noexcept { return 0; }
std::span<std::byte> SharedMemory::bytes() noexcept { return {}; }
std::span<const std::byte> SharedMemory::bytes() const noexcept { return {}; }
void SharedMemory::close() noexcept {}

struct NamedPipeServer::Impl {};
NamedPipeServer::NamedPipeServer() noexcept = default;
NamedPipeServer::NamedPipeServer(std::unique_ptr<Impl> impl) noexcept : m_impl(std::move(impl)) {}
NamedPipeServer::NamedPipeServer(NamedPipeServer&&) noexcept = default;
NamedPipeServer& NamedPipeServer::operator=(NamedPipeServer&&) noexcept = default;
NamedPipeServer::~NamedPipeServer() = default;
Result<NamedPipeServer> NamedPipeServer::create(std::string_view, usize) {
    return makeError(PlatformErrorCode::Unsupported, "POSIX NamedPipe not yet implemented");
}
bool NamedPipeServer::isOpen() const noexcept { return false; }
Result<void> NamedPipeServer::waitForConnection() {
    return makeError(PlatformErrorCode::Unsupported, "POSIX NamedPipe not yet implemented");
}
Result<usize> NamedPipeServer::read(std::span<std::byte>) {
    return makeError(PlatformErrorCode::Unsupported, "POSIX NamedPipe not yet implemented");
}
Result<usize> NamedPipeServer::write(std::span<const std::byte>) {
    return makeError(PlatformErrorCode::Unsupported, "POSIX NamedPipe not yet implemented");
}
void NamedPipeServer::disconnect() noexcept {}
void NamedPipeServer::close() noexcept {}

struct NamedPipeClient::Impl {};
NamedPipeClient::NamedPipeClient() noexcept = default;
NamedPipeClient::NamedPipeClient(std::unique_ptr<Impl> impl) noexcept : m_impl(std::move(impl)) {}
NamedPipeClient::NamedPipeClient(NamedPipeClient&&) noexcept = default;
NamedPipeClient& NamedPipeClient::operator=(NamedPipeClient&&) noexcept = default;
NamedPipeClient::~NamedPipeClient() = default;
Result<NamedPipeClient> NamedPipeClient::connect(std::string_view, u32) {
    return makeError(PlatformErrorCode::Unsupported, "POSIX NamedPipe not yet implemented");
}
bool NamedPipeClient::isOpen() const noexcept { return false; }
Result<usize> NamedPipeClient::read(std::span<std::byte>) {
    return makeError(PlatformErrorCode::Unsupported, "POSIX NamedPipe not yet implemented");
}
Result<usize> NamedPipeClient::write(std::span<const std::byte>) {
    return makeError(PlatformErrorCode::Unsupported, "POSIX NamedPipe not yet implemented");
}
void NamedPipeClient::close() noexcept {}

} // namespace platformoryta::ipc
