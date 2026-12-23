#pragma once
// 플랫폼 오류 (Platform Error 모듈). docs/ErrorHandling.md
//
// 모든 실패할 수 있는 Platformoryta 함수는 platformoryta::Result<T> = std::expected<T, PlatformError> 를 돌려준다.
// 예외를 밖으로 던지지 않는다. 지원하지 않는 기능은 성공처럼 처리하지 않고 PlatformErrorCode::Unsupported 를,
// 지원하지만 지금 쓸 수 없는 기능 (headless 세션의 Dialog 등) 은 Unavailable 을 돌려준다.
//
//   auto host = platformoryta::environment::hostName();
//   if (!host) {
//       std::println("{}", host.error().describe());          // "PermissionDenied: ... (win32 5: Access is denied.)"
//       if (host.error().code == platformoryta::PlatformErrorCode::Unsupported) { ... }
//   }
//
// 운영체제 오류 (Windows GetLastError · HRESULT, POSIX errno, macOS OSStatus · kern_return_t) 는 NativeErrorCode 로 원래 값을
// 보존하고 PlatformErrorCode 로 분류한다. Axiontela 와의 연동: toAxiontelaError / fromAxiontelaError / toAxiontela.
//
// 스레드 안전: 값 타입. 변환 함수는 순수 함수 (nativeErrorMessage 는 운영체제 메시지 표를 읽는다 — 재진입 가능).

#include <expected>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <axiontela/base/Error.hpp>
#include <axiontela/base/Types.hpp>

#include <platformoryta/Export.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE {

using axiontela::f32;
using axiontela::f64;
using axiontela::i16;
using axiontela::i32;
using axiontela::i64;
using axiontela::i8;
using axiontela::u16;
using axiontela::u32;
using axiontela::u64;
using axiontela::u8;
using axiontela::usize;

// ★ 값은 바꾸거나 재사용하지 않는다 — 끝에 추가만 한다 (C ABI 가 숫자로 노출한다).
enum class PlatformErrorCode : u16 {
    None = 0,          // 오류 아님 (기본값)
    Unsupported,       // 이 운영체제 · 빌드에서 구현되지 않음 (영구적)
    Unavailable,       // 지원하지만 지금 이 환경에서 쓸 수 없음 (headless, 데몬 없음, 도구 없음)
    PermissionDenied,  // 권한 없음 · 접근 거부 · 샌드박스
    NotFound,          // 파일 · 경로 · 심볼 · 프로세스 · 환경 변수 없음
    AlreadyExists,     // 이미 있음
    InvalidArgument,   // 잘못된 인자 · 형식
    InvalidHandle,     // 닫힌 · 잘못된 핸들 · 객체
    ResourceBusy,      // 사용 중 (잠금 충돌, 공유 위반)
    Timeout,           // 시간 초과
    Cancelled,         // 사용자 · 호출자가 취소
    ResourceExhausted, // 메모리 · 핸들 · 디스크 공간 · 프로세스 수 한도
    IOError,           // 입출력 실패
    UnknownError,      // 분류할 수 없는 운영체제 오류 (NativeErrorCode 에 원래 값)
};
inline constexpr PlatformErrorCode kLastPlatformErrorCode = PlatformErrorCode::UnknownError;

// 원래 오류 값이 어느 체계의 것인가
enum class ErrorCategory : u8 {
    None = 0,      // 원래 운영체제 값이 없음 (Platformoryta 가 만든 오류)
    Win32,         // GetLastError (DWORD)
    HResult,       // COM HRESULT
    Posix,         // errno
    MacOS,         // OSStatus · kern_return_t · IOReturn
    DynamicLoader, // dlopen/dlsym (dlerror 는 숫자가 없다 — 메시지만)
    Axiontela,     // axiontela::ErrorCode 에서 온 것 (value = 그 숫자)
};

struct NativeErrorCode {
    ErrorCategory category = ErrorCategory::None;
    i64 value = 0;

    [[nodiscard]] constexpr bool empty() const noexcept { return category == ErrorCategory::None; }
    friend constexpr bool operator==(const NativeErrorCode&, const NativeErrorCode&) = default;
};

struct PlatformError {
    PlatformErrorCode code = PlatformErrorCode::None;
    NativeErrorCode native;  // 원래 운영체제 값 (없으면 empty)
    std::string message;     // 사람이 읽는 원인 (운영체제 메시지 포함)
    std::string context;     // 경로 · 이름 등 대상. 없으면 빈 문자열

    // "NotFound: open failed [C:/x.txt] (win32 2: The system cannot find the file specified.)"
    [[nodiscard]] PLATFORMORYTA_API std::string describe() const;
};

template <class T>
using Result = std::expected<T, PlatformError>;

[[nodiscard]] PLATFORMORYTA_API std::string_view errorCodeName(PlatformErrorCode code) noexcept;
[[nodiscard]] PLATFORMORYTA_API std::string_view errorCategoryName(ErrorCategory category) noexcept;

[[nodiscard]] inline std::unexpected<PlatformError> makeError(PlatformErrorCode code, std::string message,
                                                              std::string context = {}) {
    return std::unexpected<PlatformError>(PlatformError{code, {}, std::move(message), std::move(context)});
}

// 운영체제 오류 값 → 공통 코드. 모든 플랫폼에서 쓸 수 있다 (숫자 표는 플랫폼과 무관하게 컴파일된다 — 테스트 가능).
[[nodiscard]] PLATFORMORYTA_API PlatformErrorCode codeFromWin32(u32 error) noexcept;
[[nodiscard]] PLATFORMORYTA_API PlatformErrorCode codeFromHResult(i32 hr) noexcept;
[[nodiscard]] PLATFORMORYTA_API PlatformErrorCode codeFromErrno(int error) noexcept; // 이 플랫폼의 errno 값
[[nodiscard]] PLATFORMORYTA_API PlatformErrorCode codeFromMacOS(i64 status) noexcept;
[[nodiscard]] PLATFORMORYTA_API PlatformErrorCode codeFromNative(NativeErrorCode native) noexcept;

// 운영체제가 주는 설명 (UTF-8). Win32 · HRESULT 는 Windows 에서만, errno 는 모든 플랫폼. 모르면 빈 문자열
[[nodiscard]] PLATFORMORYTA_API std::string nativeErrorMessage(NativeErrorCode native);

// code = codeFromNative(native), message 끝에 운영체제 설명을 붙인다
[[nodiscard]] PLATFORMORYTA_API PlatformError makeNativeError(NativeErrorCode native, std::string message,
                                                               std::string context = {});
[[nodiscard]] inline std::unexpected<PlatformError> nativeError(NativeErrorCode native, std::string message,
                                                                std::string context = {}) {
    return std::unexpected<PlatformError>(makeNativeError(native, std::move(message), std::move(context)));
}
// 호출 직후의 마지막 운영체제 오류 (Windows GetLastError, POSIX errno) 로 만든다
[[nodiscard]] PLATFORMORYTA_API PlatformError lastNativeError(std::string message, std::string context = {});

// --- Axiontela 연동 -----------------------------------------------------------------------------
// PlatformErrorCode → axiontela::ErrorCode. 대응이 없는 코드 (Unavailable · InvalidHandle · ResourceBusy · ResourceExhausted ·
// UnknownError) 는 가장 가까운 코드로 옮기고 message 앞에 "[<원래 코드 이름>] " 를 붙인다 (정보를 잃지 않는다).
// systemCode = native.value (i32 범위로 자른다).
[[nodiscard]] PLATFORMORYTA_API axiontela::ErrorCode toAxiontelaCode(PlatformErrorCode code) noexcept;
[[nodiscard]] PLATFORMORYTA_API axiontela::Error toAxiontelaError(const PlatformError& error);
[[nodiscard]] PLATFORMORYTA_API PlatformErrorCode fromAxiontelaCode(axiontela::ErrorCode code) noexcept;
[[nodiscard]] PLATFORMORYTA_API PlatformError fromAxiontelaError(const axiontela::Error& error);

template <class T>
[[nodiscard]] axiontela::Result<T> toAxiontela(Result<T> result) {
    if (!result) {
        return std::unexpected(toAxiontelaError(result.error()));
    }
    if constexpr (std::is_void_v<T>) {
        return {};
    } else {
        return std::move(*result);
    }
}

template <class T>
[[nodiscard]] Result<T> fromAxiontela(axiontela::Result<T> result) {
    if (!result) {
        return std::unexpected(fromAxiontelaError(result.error()));
    }
    if constexpr (std::is_void_v<T>) {
        return {};
    } else {
        return std::move(*result);
    }
}

} // namespace platformoryta
