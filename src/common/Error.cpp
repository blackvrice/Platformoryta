// Platform Error 모듈 — 운영체제 오류 값 → 공통 코드. 숫자 표는 모든 플랫폼에서 컴파일된다 (errno 표만 이 플랫폼의 errno 값).

#include <cerrno>
#include <limits>
#include <string>

#include <platformoryta/error/PlatformError.hpp>

#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE {

using C = PlatformErrorCode;

std::string_view errorCodeName(PlatformErrorCode code) noexcept {
    switch (code) {
    case C::None: return "None";
    case C::Unsupported: return "Unsupported";
    case C::Unavailable: return "Unavailable";
    case C::PermissionDenied: return "PermissionDenied";
    case C::NotFound: return "NotFound";
    case C::AlreadyExists: return "AlreadyExists";
    case C::InvalidArgument: return "InvalidArgument";
    case C::InvalidHandle: return "InvalidHandle";
    case C::ResourceBusy: return "ResourceBusy";
    case C::Timeout: return "Timeout";
    case C::Cancelled: return "Cancelled";
    case C::ResourceExhausted: return "ResourceExhausted";
    case C::IOError: return "IOError";
    case C::UnknownError: return "UnknownError";
    }
    return "UnknownError";
}

std::string_view errorCategoryName(ErrorCategory category) noexcept {
    switch (category) {
    case ErrorCategory::None: return "none";
    case ErrorCategory::Win32: return "win32";
    case ErrorCategory::HResult: return "hresult";
    case ErrorCategory::Posix: return "errno";
    case ErrorCategory::MacOS: return "macos";
    case ErrorCategory::DynamicLoader: return "dl";
    case ErrorCategory::Axiontela: return "axiontela";
    }
    return "none";
}

std::string PlatformError::describe() const {
    std::string out(errorCodeName(code));
    if (!message.empty()) {
        out += ": ";
        out += message;
    }
    if (!context.empty()) {
        out += " [";
        out += context;
        out += ']';
    }
    if (!native.empty() && native.category != ErrorCategory::DynamicLoader) {
        out += " (";
        out += errorCategoryName(native.category);
        out += ' ';
        if (native.category == ErrorCategory::HResult) {
            static constexpr char hex[] = "0123456789ABCDEF";
            const auto v = static_cast<u32>(native.value);
            out += "0x";
            for (int shift = 28; shift >= 0; shift -= 4) {
                out += hex[(v >> shift) & 0xFu];
            }
        } else {
            out += std::to_string(native.value);
        }
        out += ')';
    }
    return out;
}

PlatformErrorCode codeFromWin32(u32 e) noexcept {
    switch (e) {
    case 0: return C::None;
    case 2: case 3: case 15: case 53: case 67: case 126: case 127: case 161: case 203: case 1168: case 1921:
    case 1155: // ERROR_NO_ASSOCIATION
        return C::NotFound;
    case 5: case 19: case 65: case 740: case 998: case 1314: case 1312:
        return C::PermissionDenied;
    case 6: case 1400: case 1418:
        return C::InvalidHandle;
    case 4: case 8: case 14: case 39: case 112: case 1450: case 1455: case 1816:
        return C::ResourceExhausted;
    case 32: case 33: case 170: case 231: case 145: case 148:
        return C::ResourceBusy;
    case 80: case 183:
        return C::AlreadyExists;
    case 13: case 87: case 122: case 123: case 193: case 206: case 267: case 1004: case 216: case 1:
    case 4390: // ERROR_NOT_A_REPARSE_POINT — 심볼릭 링크가 아닌 경로에 read_symlink
        return C::InvalidArgument;
    case 50: case 120: case 1150: case 4317:
        return C::Unsupported;
    case 21: case 1167: case 1062:
        return C::Unavailable;
    case 121: case 258: case 1460:
        return C::Timeout;
    case 995: case 1223:
        return C::Cancelled;
    case 23: case 25: case 29: case 30: case 31: case 38: case 109: case 131: case 232: case 1117:
        return C::IOError;
    default:
        return C::UnknownError;
    }
}

PlatformErrorCode codeFromHResult(i32 hr) noexcept {
    const auto u = static_cast<u32>(hr);
    if (hr >= 0) {
        return C::None;
    }
    switch (u) {
    case 0x80004001u: case 0x80004002u: return C::Unsupported;      // E_NOTIMPL · E_NOINTERFACE
    case 0x80004003u: return C::InvalidArgument;                    // E_POINTER
    case 0x80004004u: return C::Cancelled;                          // E_ABORT
    case 0x80004005u:                                               // E_FAIL
    case 0x8000FFFFu: return C::UnknownError;                       // E_UNEXPECTED
    case 0x80010106u: return C::InvalidArgument;                    // RPC_E_CHANGED_MODE
    case 0x800401F0u:                                               // CO_E_NOTINITIALIZED
    case 0x80040154u: return C::Unavailable;                        // REGDB_E_CLASSNOTREG
    default: break;
    }
    if ((u & 0xFFFF0000u) == 0x80070000u) { // FACILITY_WIN32
        return codeFromWin32(u & 0xFFFFu);
    }
    return C::UnknownError;
}

PlatformErrorCode codeFromErrno(int e) noexcept {
    switch (e) {
    case 0: return C::None;
    case ENOENT: case ESRCH: case ENXIO: case ENODEV:
        return C::NotFound;
    case EACCES: case EPERM: case EROFS:
        return C::PermissionDenied;
    case EEXIST: case ENOTEMPTY:
        return e == EEXIST ? C::AlreadyExists : C::ResourceBusy;
    case EINVAL: case ENAMETOOLONG: case ENOTDIR: case EISDIR: case ELOOP: case EXDEV: case EDOM: case ERANGE:
    case ENOEXEC: case E2BIG:
        return C::InvalidArgument;
    case EBADF:
        return C::InvalidHandle;
    case EBUSY: case ETXTBSY: case EDEADLK: case EAGAIN:
#if defined(EWOULDBLOCK) && EWOULDBLOCK != EAGAIN
    case EWOULDBLOCK:
#endif
        return C::ResourceBusy;
    case ETIMEDOUT:
        return C::Timeout;
    case ECANCELED: case EINTR:
        return C::Cancelled;
    case ENOMEM: case ENOSPC: case EMFILE: case ENFILE: case EFBIG: case EMLINK:
#if defined(EDQUOT)
    case EDQUOT:
#endif
        return C::ResourceExhausted;
    case ENOSYS: case ENOTSUP:
#if defined(EOPNOTSUPP) && EOPNOTSUPP != ENOTSUP
    case EOPNOTSUPP:
#endif
#if defined(EAFNOSUPPORT)
    case EAFNOSUPPORT:
#endif
        return C::Unsupported;
    case EIO: case EPIPE: case ESPIPE:
        return C::IOError;
    default:
        return C::UnknownError;
    }
}

PlatformErrorCode codeFromMacOS(i64 s) noexcept {
    switch (s) {
    case 0: return C::None;
    // kern_return_t
    case 1: case 2: return C::PermissionDenied;     // KERN_INVALID_ADDRESS · KERN_PROTECTION_FAILURE
    case 3: case 6: return C::ResourceExhausted;    // KERN_NO_SPACE · KERN_RESOURCE_SHORTAGE
    case 4: return C::InvalidArgument;              // KERN_INVALID_ARGUMENT
    case 46: return C::Unsupported;                 // KERN_NOT_SUPPORTED
    case 49: return C::Timeout;                     // KERN_OPERATION_TIMED_OUT
    // OSStatus
    case -50: return C::InvalidArgument;            // paramErr
    case -108: return C::ResourceExhausted;         // memFullErr
    case -43: return C::NotFound;                   // fnfErr
    case -54: return C::PermissionDenied;           // permErr
    case -128: return C::Cancelled;                 // userCanceledErr
    case -4: return C::Unsupported;                 // unimpErr
    // IOReturn
    case 0xE00002E2: case 0xE00002C1: return C::PermissionDenied; // kIOReturnNotPermitted · NotPrivileged
    case 0xE00002BD: return C::ResourceExhausted;   // kIOReturnNoMemory
    case 0xE00002C7: return C::Unsupported;         // kIOReturnUnsupported
    case 0xE00002C2: return C::InvalidArgument;     // kIOReturnBadArgument
    case 0xE00002D6: return C::Timeout;             // kIOReturnTimeout
    case 0xE00002D5: return C::ResourceBusy;        // kIOReturnBusy
    case 0xE00002F0: return C::NotFound;            // kIOReturnNotFound
    default: return C::UnknownError;
    }
}

PlatformErrorCode codeFromNative(NativeErrorCode native) noexcept {
    switch (native.category) {
    case ErrorCategory::None: return C::None;
    case ErrorCategory::Win32: return codeFromWin32(static_cast<u32>(native.value));
    case ErrorCategory::HResult: return codeFromHResult(static_cast<i32>(native.value));
    case ErrorCategory::Posix: return codeFromErrno(static_cast<int>(native.value));
    case ErrorCategory::MacOS: return codeFromMacOS(native.value);
    case ErrorCategory::DynamicLoader: return C::UnknownError;
    case ErrorCategory::Axiontela:
        return fromAxiontelaCode(static_cast<axiontela::ErrorCode>(native.value));
    }
    return C::UnknownError;
}

std::string nativeErrorMessage(NativeErrorCode native) {
    return detail::backend::nativeMessage(native);
}

PlatformError makeNativeError(NativeErrorCode native, std::string message, std::string context) {
    PlatformError e;
    e.code = codeFromNative(native);
    if (e.code == C::None) {
        e.code = C::UnknownError; // 실패 경로에서 값이 0 이면 (운영체제가 코드를 남기지 않음) 성공으로 보이지 않게
    }
    e.native = native;
    e.message = std::move(message);
    std::string text = nativeErrorMessage(native);
    if (!text.empty()) {
        e.message += ": ";
        e.message += text;
    }
    e.context = std::move(context);
    return e;
}

PlatformError lastNativeError(std::string message, std::string context) {
    return makeNativeError(detail::backend::lastErrorCode(), std::move(message), std::move(context));
}

// --- Axiontela ---------------------------------------------------------------------------------------
axiontela::ErrorCode toAxiontelaCode(PlatformErrorCode code) noexcept {
    using A = axiontela::ErrorCode;
    switch (code) {
    case C::None: return A::Unknown;
    case C::Unsupported:
    case C::Unavailable: return A::Unsupported;
    case C::PermissionDenied: return A::PermissionDenied;
    case C::NotFound: return A::NotFound;
    case C::AlreadyExists: return A::AlreadyExists;
    case C::InvalidArgument:
    case C::InvalidHandle: return A::InvalidArgument;
    case C::ResourceBusy: return A::SystemError;
    case C::Timeout: return A::Timeout;
    case C::Cancelled: return A::Cancelled;
    case C::ResourceExhausted: return A::OutOfMemory;
    case C::IOError: return A::IoError;
    case C::UnknownError: return A::SystemError;
    }
    return A::Unknown;
}

namespace {
bool lossless(PlatformErrorCode code) noexcept {
    switch (code) {
    case C::Unavailable: case C::InvalidHandle: case C::ResourceBusy: case C::ResourceExhausted: case C::UnknownError:
        return false;
    default:
        return true;
    }
}
} // namespace

axiontela::Error toAxiontelaError(const PlatformError& error) {
    axiontela::Error out;
    out.code = toAxiontelaCode(error.code);
    if (!lossless(error.code)) {
        out.message = "[";
        out.message += errorCodeName(error.code);
        out.message += "] ";
    }
    out.message += error.message;
    out.context = error.context;
    if (!error.native.empty() && error.native.category != ErrorCategory::Axiontela) {
        const i64 v = error.native.value;
        out.systemCode = (v > std::numeric_limits<i32>::max() || v < std::numeric_limits<i32>::min())
                             ? static_cast<i32>(static_cast<u32>(v)) // HRESULT 등 32 비트 값은 비트 그대로
                             : static_cast<i32>(v);
    }
    return out;
}

PlatformErrorCode fromAxiontelaCode(axiontela::ErrorCode code) noexcept {
    using A = axiontela::ErrorCode;
    switch (code) {
    case A::Unknown: return C::UnknownError;
    case A::InvalidArgument: case A::ParseError: case A::ValidationFailed: case A::VersionMismatch: case A::OutOfRange:
        return C::InvalidArgument;
    case A::NotFound: return C::NotFound;
    case A::AlreadyExists: return C::AlreadyExists;
    case A::IoError: return C::IOError;
    case A::Unsupported: return C::Unsupported;
    case A::PermissionDenied: return C::PermissionDenied;
    case A::RateLimited: return C::ResourceBusy;
    case A::Timeout: return C::Timeout;
    case A::Cancelled: return C::Cancelled;
    case A::OutOfMemory: return C::ResourceExhausted;
    case A::SystemError: return C::UnknownError;
    }
    return C::UnknownError;
}

PlatformError fromAxiontelaError(const axiontela::Error& error) {
    PlatformError out;
    out.code = fromAxiontelaCode(error.code);
    out.message = error.message;
    out.context = error.context;
    if (error.systemCode != 0) {
        // Axiontela 의 systemCode 는 운영체제 원래 값 (errno · GetLastError) — 이 플랫폼의 기본 범주로 본다
#if defined(_WIN32)
        out.native = {ErrorCategory::Win32, error.systemCode};
#else
        out.native = {ErrorCategory::Posix, error.systemCode};
#endif
        if (out.code == C::UnknownError) {
            out.code = codeFromNative(out.native);
            if (out.code == C::None) {
                out.code = C::UnknownError;
            }
        }
    } else {
        out.native = {ErrorCategory::Axiontela, static_cast<i64>(error.code)};
    }
    return out;
}

} // namespace platformoryta
