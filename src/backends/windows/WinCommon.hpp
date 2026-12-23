#pragma once
// Windows Backend 내부 도구. windows.h 는 이 파일과 src/backends/windows 안에서만 include 한다.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include <platformoryta/error/PlatformError.hpp>

#include "internal/Text.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::win {

[[nodiscard]] inline NativeErrorCode win32(DWORD e) noexcept {
    return {ErrorCategory::Win32, static_cast<i64>(e)};
}
[[nodiscard]] inline NativeErrorCode hresult(HRESULT hr) noexcept {
    return {ErrorCategory::HResult, static_cast<i64>(static_cast<u32>(hr))};
}
[[nodiscard]] inline std::unexpected<PlatformError> lastError(std::string message, std::string context = {}) {
    return nativeError(win32(GetLastError()), std::move(message), std::move(context));
}
[[nodiscard]] inline std::unexpected<PlatformError> hrError(HRESULT hr, std::string message, std::string context = {}) {
    return nativeError(hresult(hr), std::move(message), std::move(context));
}

// HANDLE 소유 (INVALID_HANDLE_VALUE 와 NULL 모두 "없음")
class Handle {
public:
    Handle() noexcept = default;
    explicit Handle(HANDLE h) noexcept : m_h(h) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& o) noexcept : m_h(std::exchange(o.m_h, nullptr)) {}
    Handle& operator=(Handle&& o) noexcept {
        if (this != &o) {
            reset();
            m_h = std::exchange(o.m_h, nullptr);
        }
        return *this;
    }
    ~Handle() { reset(); }
    void reset(HANDLE h = nullptr) noexcept {
        if (valid()) {
            CloseHandle(m_h);
        }
        m_h = h;
    }
    [[nodiscard]] HANDLE get() const noexcept { return m_h; }
    [[nodiscard]] HANDLE release() noexcept { return std::exchange(m_h, nullptr); }
    [[nodiscard]] bool valid() const noexcept { return m_h != nullptr && m_h != INVALID_HANDLE_VALUE; }
    explicit operator bool() const noexcept { return valid(); }

private:
    HANDLE m_h = nullptr;
};

[[nodiscard]] inline HANDLE toHandle(std::intptr_t v) noexcept {
    return reinterpret_cast<HANDLE>(v);
}
[[nodiscard]] inline std::intptr_t fromHandle(HANDLE h) noexcept {
    return reinterpret_cast<std::intptr_t>(h);
}

// FILETIME (1601 기준 100ns) → system_clock
[[nodiscard]] inline std::chrono::system_clock::time_point fromFileTime(const FILETIME& ft) noexcept {
    const u64 v = (static_cast<u64>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    constexpr u64 kEpochDiff = 116444736000000000ull; // 1601 → 1970 (100ns 단위)
    const i64 since1970 = static_cast<i64>(v) - static_cast<i64>(kEpochDiff);
    return std::chrono::system_clock::time_point(
        std::chrono::duration_cast<std::chrono::system_clock::duration>(std::chrono::nanoseconds(since1970 * 100)));
}
[[nodiscard]] inline std::chrono::system_clock::time_point fromFileTime(LARGE_INTEGER li) noexcept {
    FILETIME ft;
    ft.dwLowDateTime = static_cast<DWORD>(li.QuadPart & 0xFFFFFFFF);
    ft.dwHighDateTime = static_cast<DWORD>(static_cast<u64>(li.QuadPart) >> 32);
    return fromFileTime(ft);
}

// W 함수의 "버퍼 크기를 돌려주는" 관용구
template <class F>
[[nodiscard]] std::wstring growBuffer(F&& call, DWORD initial = MAX_PATH) {
    std::wstring buf(initial, L'\0');
    for (int i = 0; i < 8; ++i) {
        const DWORD n = call(buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) {
            return {};
        }
        if (n < buf.size()) {
            buf.resize(n);
            return buf;
        }
        buf.resize(static_cast<usize>(n) + 1);
    }
    return {};
}

[[nodiscard]] inline bool interactiveDesktop() noexcept {
    HWINSTA ws = GetProcessWindowStation();
    if (ws == nullptr) {
        return false;
    }
    USEROBJECTFLAGS flags{};
    DWORD needed = 0;
    if (!GetUserObjectInformationW(ws, UOI_FLAGS, &flags, sizeof(flags), &needed)) {
        return false;
    }
    return (flags.dwFlags & WSF_VISIBLE) != 0;
}

} // namespace platformoryta::detail::win
