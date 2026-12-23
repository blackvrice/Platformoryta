// POSIX Backend — 오류 메시지 (strerror_r).

#include <cstring>

#include "PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

namespace {
// strerror_r 는 glibc (_GNU_SOURCE) 에서 char* 를, XSI 에서 int 를 돌려준다 — 두 형태를 모두 받는다
[[maybe_unused]] const char* pick(int /*rc*/, const char* buf) noexcept {
    return buf;
}
[[maybe_unused]] const char* pick(const char* msg, const char* /*buf*/) noexcept {
    return msg;
}
} // namespace

std::string nativeMessage(NativeErrorCode native) {
    if (native.category != ErrorCategory::Posix) {
        return {};
    }
    char buf[256] = {};
    const char* msg = pick(::strerror_r(static_cast<int>(native.value), buf, sizeof(buf)), buf);
    return msg != nullptr ? std::string(msg) : std::string();
}

NativeErrorCode lastErrorCode() noexcept {
    return posix::errnoCode(errno);
}

} // namespace platformoryta::detail::backend
