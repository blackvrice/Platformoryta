// Windows IPC 백엔드 — Win32 FileMapping (SharedMemory) 및 Named Pipe 구현 (v0.2.0).

#include <platformoryta/ipc/Ipc.hpp>

#include <windows.h>

#include <string>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::ipc {

namespace {

std::wstring utf8ToWide(std::string_view s) {
    if (s.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<usize>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

PlatformError win32Err(PlatformErrorCode code, std::string msg, DWORD err = GetLastError()) {
    PlatformError pe;
    pe.code = code;
    pe.message = std::move(msg);
    pe.native = NativeErrorCode{ErrorCategory::Win32, static_cast<i64>(err)};
    return pe;
}

std::wstring makeShmName(std::string_view name) {
    return L"Local\\" + utf8ToWide(name);
}

std::wstring makePipePath(std::string_view name) {
    return L"\\\\.\\pipe\\" + utf8ToWide(name);
}

} // namespace

// --- SharedMemory -----------------------------------------------------------

struct SharedMemory::Impl {
    HANDLE mapping = nullptr;
    void* view = nullptr;
    usize size = 0;

    void close() noexcept {
        if (view != nullptr) {
            UnmapViewOfFile(view);
            view = nullptr;
        }
        if (mapping != nullptr) {
            CloseHandle(mapping);
            mapping = nullptr;
        }
        size = 0;
    }

    ~Impl() { close(); }
};

SharedMemory::SharedMemory() noexcept = default;
SharedMemory::SharedMemory(std::unique_ptr<Impl> impl) noexcept : m_impl(std::move(impl)) {}
SharedMemory::SharedMemory(SharedMemory&& other) noexcept = default;
SharedMemory& SharedMemory::operator=(SharedMemory&& other) noexcept = default;
SharedMemory::~SharedMemory() = default;

Result<SharedMemory> SharedMemory::create(std::string_view name, usize sizeBytes) {
    if (name.empty() || sizeBytes == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "SharedMemory: invalid name or size");
    }
    const std::wstring wname = makeShmName(name);
    const DWORD hi = static_cast<DWORD>((static_cast<u64>(sizeBytes) >> 32u) & 0xFFFFFFFFu);
    const DWORD lo = static_cast<DWORD>(static_cast<u64>(sizeBytes) & 0xFFFFFFFFu);

    HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, hi, lo, wname.c_str());
    if (h == nullptr) {
        return std::unexpected(win32Err(PlatformErrorCode::IOError, "CreateFileMappingW failed"));
    }
    void* view = MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeBytes);
    if (view == nullptr) {
        const DWORD err = GetLastError();
        CloseHandle(h);
        return std::unexpected(win32Err(PlatformErrorCode::IOError, "MapViewOfFile failed", err));
    }
    auto impl = std::make_unique<Impl>();
    impl->mapping = h;
    impl->view = view;
    impl->size = sizeBytes;
    return SharedMemory(std::move(impl));
}

Result<SharedMemory> SharedMemory::open(std::string_view name, usize sizeBytes) {
    if (name.empty() || sizeBytes == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "SharedMemory: invalid name or size");
    }
    const std::wstring wname = makeShmName(name);
    HANDLE h = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, wname.c_str());
    if (h == nullptr) {
        const DWORD err = GetLastError();
        const auto code = (err == ERROR_FILE_NOT_FOUND) ? PlatformErrorCode::NotFound : PlatformErrorCode::IOError;
        return std::unexpected(win32Err(code, "OpenFileMappingW failed", err));
    }
    void* view = MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeBytes);
    if (view == nullptr) {
        const DWORD err = GetLastError();
        CloseHandle(h);
        return std::unexpected(win32Err(PlatformErrorCode::IOError, "MapViewOfFile failed", err));
    }
    auto impl = std::make_unique<Impl>();
    impl->mapping = h;
    impl->view = view;
    impl->size = sizeBytes;
    return SharedMemory(std::move(impl));
}

bool SharedMemory::isOpen() const noexcept { return m_impl && m_impl->view != nullptr; }
usize SharedMemory::size() const noexcept { return m_impl ? m_impl->size : 0u; }

std::span<std::byte> SharedMemory::bytes() noexcept {
    if (!isOpen()) return {};
    return {static_cast<std::byte*>(m_impl->view), m_impl->size};
}

std::span<const std::byte> SharedMemory::bytes() const noexcept {
    if (!isOpen()) return {};
    return {static_cast<const std::byte*>(m_impl->view), m_impl->size};
}

void SharedMemory::close() noexcept {
    if (m_impl) m_impl->close();
}

// --- NamedPipeServer --------------------------------------------------------

struct NamedPipeServer::Impl {
    HANDLE pipe = INVALID_HANDLE_VALUE;

    void disconnect() noexcept {
        if (pipe != INVALID_HANDLE_VALUE) {
            FlushFileBuffers(pipe);
            DisconnectNamedPipe(pipe);
        }
    }

    void close() noexcept {
        if (pipe != INVALID_HANDLE_VALUE) {
            CloseHandle(pipe);
            pipe = INVALID_HANDLE_VALUE;
        }
    }

    ~Impl() { close(); }
};

NamedPipeServer::NamedPipeServer() noexcept = default;
NamedPipeServer::NamedPipeServer(std::unique_ptr<Impl> impl) noexcept : m_impl(std::move(impl)) {}
NamedPipeServer::NamedPipeServer(NamedPipeServer&& other) noexcept = default;
NamedPipeServer& NamedPipeServer::operator=(NamedPipeServer&& other) noexcept = default;
NamedPipeServer::~NamedPipeServer() = default;

Result<NamedPipeServer> NamedPipeServer::create(std::string_view name, usize bufferSize) {
    if (name.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "NamedPipeServer: empty name");
    }
    const std::wstring path = makePipePath(name);
    const DWORD buf = static_cast<DWORD>(bufferSize > 0 ? bufferSize : 65536u);
    HANDLE h = CreateNamedPipeW(
        path.c_str(),
        PIPE_ACCESS_DUPLEX,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
        PIPE_UNLIMITED_INSTANCES,
        buf,
        buf,
        0,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return std::unexpected(win32Err(PlatformErrorCode::IOError, "CreateNamedPipeW failed"));
    }
    auto impl = std::make_unique<Impl>();
    impl->pipe = h;
    return NamedPipeServer(std::move(impl));
}

bool NamedPipeServer::isOpen() const noexcept { return m_impl && m_impl->pipe != INVALID_HANDLE_VALUE; }

Result<void> NamedPipeServer::waitForConnection() {
    if (!isOpen()) {
        return makeError(PlatformErrorCode::InvalidHandle, "NamedPipeServer: closed");
    }
    const BOOL ok = ConnectNamedPipe(m_impl->pipe, nullptr);
    if (!ok) {
        const DWORD err = GetLastError();
        if (err != ERROR_PIPE_CONNECTED) {
            return std::unexpected(win32Err(PlatformErrorCode::IOError, "ConnectNamedPipe failed", err));
        }
    }
    return {};
}

Result<usize> NamedPipeServer::read(std::span<std::byte> dst) {
    if (!isOpen()) {
        return makeError(PlatformErrorCode::InvalidHandle, "NamedPipeServer: closed");
    }
    DWORD got = 0;
    if (!ReadFile(m_impl->pipe, dst.data(), static_cast<DWORD>(dst.size()), &got, nullptr)) {
        const DWORD err = GetLastError();
        if (err == ERROR_BROKEN_PIPE) return usize{0};
        return std::unexpected(win32Err(PlatformErrorCode::IOError, "NamedPipeServer::read failed", err));
    }
    return static_cast<usize>(got);
}

Result<usize> NamedPipeServer::write(std::span<const std::byte> src) {
    if (!isOpen()) {
        return makeError(PlatformErrorCode::InvalidHandle, "NamedPipeServer: closed");
    }
    DWORD sent = 0;
    if (!WriteFile(m_impl->pipe, src.data(), static_cast<DWORD>(src.size()), &sent, nullptr)) {
        return std::unexpected(win32Err(PlatformErrorCode::IOError, "NamedPipeServer::write failed"));
    }
    return static_cast<usize>(sent);
}

void NamedPipeServer::disconnect() noexcept {
    if (m_impl) m_impl->disconnect();
}

void NamedPipeServer::close() noexcept {
    if (m_impl) m_impl->close();
}

// --- NamedPipeClient --------------------------------------------------------

struct NamedPipeClient::Impl {
    HANDLE pipe = INVALID_HANDLE_VALUE;

    void close() noexcept {
        if (pipe != INVALID_HANDLE_VALUE) {
            CloseHandle(pipe);
            pipe = INVALID_HANDLE_VALUE;
        }
    }

    ~Impl() { close(); }
};

NamedPipeClient::NamedPipeClient() noexcept = default;
NamedPipeClient::NamedPipeClient(std::unique_ptr<Impl> impl) noexcept : m_impl(std::move(impl)) {}
NamedPipeClient::NamedPipeClient(NamedPipeClient&& other) noexcept = default;
NamedPipeClient& NamedPipeClient::operator=(NamedPipeClient&& other) noexcept = default;
NamedPipeClient::~NamedPipeClient() = default;

Result<NamedPipeClient> NamedPipeClient::connect(std::string_view name, u32 timeoutMs) {
    if (name.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "NamedPipeClient: empty name");
    }
    const std::wstring path = makePipePath(name);
    while (true) {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            auto impl = std::make_unique<Impl>();
            impl->pipe = h;
            return NamedPipeClient(std::move(impl));
        }
        const DWORD err = GetLastError();
        if (err == ERROR_PIPE_BUSY) {
            if (!WaitNamedPipeW(path.c_str(), timeoutMs)) {
                return std::unexpected(win32Err(PlatformErrorCode::Timeout, "WaitNamedPipeW timed out"));
            }
            continue;
        }
        const auto code = (err == ERROR_FILE_NOT_FOUND) ? PlatformErrorCode::NotFound : PlatformErrorCode::IOError;
        return std::unexpected(win32Err(code, "NamedPipeClient::connect failed", err));
    }
}

bool NamedPipeClient::isOpen() const noexcept { return m_impl && m_impl->pipe != INVALID_HANDLE_VALUE; }

Result<usize> NamedPipeClient::read(std::span<std::byte> dst) {
    if (!isOpen()) {
        return makeError(PlatformErrorCode::InvalidHandle, "NamedPipeClient: closed");
    }
    DWORD got = 0;
    if (!ReadFile(m_impl->pipe, dst.data(), static_cast<DWORD>(dst.size()), &got, nullptr)) {
        const DWORD err = GetLastError();
        if (err == ERROR_BROKEN_PIPE) return usize{0};
        return std::unexpected(win32Err(PlatformErrorCode::IOError, "NamedPipeClient::read failed", err));
    }
    return static_cast<usize>(got);
}

Result<usize> NamedPipeClient::write(std::span<const std::byte> src) {
    if (!isOpen()) {
        return makeError(PlatformErrorCode::InvalidHandle, "NamedPipeClient: closed");
    }
    DWORD sent = 0;
    if (!WriteFile(m_impl->pipe, src.data(), static_cast<DWORD>(src.size()), &sent, nullptr)) {
        return std::unexpected(win32Err(PlatformErrorCode::IOError, "NamedPipeClient::write failed"));
    }
    return static_cast<usize>(sent);
}

void NamedPipeClient::close() noexcept {
    if (m_impl) m_impl->close();
}

} // namespace platformoryta::ipc
