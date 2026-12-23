// Windows Backend — 오류 메시지 (FormatMessageW).

#include <cstring>

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

std::string nativeMessage(NativeErrorCode native) {
    if (native.category == ErrorCategory::Win32 || native.category == ErrorCategory::HResult) {
        wchar_t* buffer = nullptr;
        const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                           FORMAT_MESSAGE_IGNORE_INSERTS,
                                       nullptr, static_cast<DWORD>(native.value), MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                                       reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
        if (n == 0 || buffer == nullptr) {
            return {};
        }
        std::string text = narrow(std::wstring_view(buffer, n));
        LocalFree(buffer);
        return std::string(trim(text));
    }
    if (native.category == ErrorCategory::Posix) {
        char buf[256] = {};
        if (strerror_s(buf, sizeof(buf), static_cast<int>(native.value)) == 0) {
            return buf;
        }
    }
    return {};
}

NativeErrorCode lastErrorCode() noexcept {
    return win::win32(GetLastError());
}

} // namespace platformoryta::detail::backend
