#pragma once
// POSIX Backend 공통 도구 (Linux · macOS). 운영체제 헤더는 src/backends/{posix,linux,macos} 안에서만 include 한다.

#include <cerrno>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <platformoryta/error/PlatformError.hpp>

#include "internal/Text.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::posix {

[[nodiscard]] inline NativeErrorCode errnoCode(int e) noexcept {
    return {ErrorCategory::Posix, static_cast<i64>(e)};
}
[[nodiscard]] inline std::unexpected<PlatformError> errnoError(int e, std::string message, std::string context = {}) {
    return nativeError(errnoCode(e), std::move(message), std::move(context));
}
// errno 를 읽어 오류로 (부르기 직전 errno 가 바뀌지 않도록 바로 호출한다)
[[nodiscard]] inline std::unexpected<PlatformError> lastError(std::string message, std::string context = {}) {
    const int e = errno;
    return errnoError(e, std::move(message), std::move(context));
}

// 파일 기술자 소유
class Fd {
public:
    Fd() noexcept = default;
    explicit Fd(int fd) noexcept : m_fd(fd) {}
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    Fd(Fd&& o) noexcept : m_fd(std::exchange(o.m_fd, -1)) {}
    Fd& operator=(Fd&& o) noexcept {
        if (this != &o) {
            reset(std::exchange(o.m_fd, -1));
        }
        return *this;
    }
    ~Fd() { reset(); }
    void reset(int fd = -1) noexcept {
        if (m_fd >= 0) {
            ::close(m_fd);
        }
        m_fd = fd;
    }
    [[nodiscard]] int get() const noexcept { return m_fd; }
    [[nodiscard]] int release() noexcept { return std::exchange(m_fd, -1); }
    [[nodiscard]] bool valid() const noexcept { return m_fd >= 0; }
    explicit operator bool() const noexcept { return valid(); }

private:
    int m_fd = -1;
};

// EINTR 재시도
template <class F>
auto retry(F&& f) -> decltype(f()) {
    decltype(f()) r;
    do {
        r = f();
    } while (r == -1 && errno == EINTR);
    return r;
}

[[nodiscard]] inline std::chrono::system_clock::time_point fromTimespec(const timespec& ts) noexcept {
    return std::chrono::system_clock::time_point(std::chrono::duration_cast<std::chrono::system_clock::duration>(
        std::chrono::seconds(ts.tv_sec) + std::chrono::nanoseconds(ts.tv_nsec)));
}

// 파일 하나를 통째로 읽는다 (/proc · /sys 처럼 크기를 알 수 없는 가상 파일 포함). 실패하면 nullopt
[[nodiscard]] inline std::optional<std::string> readSmallFile(const char* path, std::size_t limit = 1 << 20) {
    Fd fd(retry([&] { return ::open(path, O_RDONLY | O_CLOEXEC); }));
    if (!fd) {
        return std::nullopt;
    }
    std::string out;
    char buf[4096];
    while (out.size() < limit) {
        const ssize_t n = retry([&] { return ::read(fd.get(), buf, sizeof(buf)); });
        if (n < 0) {
            return std::nullopt;
        }
        if (n == 0) {
            break;
        }
        out.append(buf, static_cast<std::size_t>(n));
    }
    return out;
}

[[nodiscard]] inline std::optional<std::string> readTrimmed(const std::string& path) {
    auto s = readSmallFile(path.c_str());
    if (!s) {
        return std::nullopt;
    }
    return std::string(trim(*s));
}

} // namespace platformoryta::detail::posix

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::posix {
// 운영체제별 (src/backends/linux · macos) 에서 정의하는 프로세스 도우미
Result<void> setProcessAffinity(i64 pid, u64 mask);             // macOS: Unsupported
Result<void> setProcessNice(i64 pid, int nice);                 // Linux 는 모든 스레드 (nice 가 스레드 단위)
} // namespace platformoryta::detail::posix

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::posix {
// macOS (src/backends/macos) 만 정의: LANG 이 없을 때 (GUI 실행) CFLocale 식별자 "ko_KR"
#if defined(__APPLE__)
std::string appleLocaleIdentifier();
#endif
} // namespace platformoryta::detail::posix
