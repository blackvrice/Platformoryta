#include <cerrno>

#include <doctest/doctest.h>

#include <platformoryta/error/PlatformError.hpp>

using namespace platformoryta;

TEST_CASE("error: every code has a distinct non-empty name") {
    for (u16 v = 0; v <= static_cast<u16>(kLastPlatformErrorCode); ++v) {
        const auto name = errorCodeName(static_cast<PlatformErrorCode>(v));
        CHECK(!name.empty());
        for (u16 w = 0; w < v; ++w) {
            CHECK(name != errorCodeName(static_cast<PlatformErrorCode>(w)));
        }
    }
    CHECK(errorCodeName(PlatformErrorCode::Unsupported) == "Unsupported");
    CHECK(errorCodeName(PlatformErrorCode::IOError) == "IOError");
}

TEST_CASE("error: Win32 codes map to the common categories") {
    CHECK(codeFromWin32(0) == PlatformErrorCode::None);
    CHECK(codeFromWin32(2) == PlatformErrorCode::NotFound);          // ERROR_FILE_NOT_FOUND
    CHECK(codeFromWin32(3) == PlatformErrorCode::NotFound);          // ERROR_PATH_NOT_FOUND
    CHECK(codeFromWin32(5) == PlatformErrorCode::PermissionDenied);  // ERROR_ACCESS_DENIED
    CHECK(codeFromWin32(6) == PlatformErrorCode::InvalidHandle);     // ERROR_INVALID_HANDLE
    CHECK(codeFromWin32(8) == PlatformErrorCode::ResourceExhausted); // ERROR_NOT_ENOUGH_MEMORY
    CHECK(codeFromWin32(32) == PlatformErrorCode::ResourceBusy);     // ERROR_SHARING_VIOLATION
    CHECK(codeFromWin32(33) == PlatformErrorCode::ResourceBusy);     // ERROR_LOCK_VIOLATION
    CHECK(codeFromWin32(50) == PlatformErrorCode::Unsupported);      // ERROR_NOT_SUPPORTED
    CHECK(codeFromWin32(80) == PlatformErrorCode::AlreadyExists);    // ERROR_FILE_EXISTS
    CHECK(codeFromWin32(183) == PlatformErrorCode::AlreadyExists);   // ERROR_ALREADY_EXISTS
    CHECK(codeFromWin32(87) == PlatformErrorCode::InvalidArgument);  // ERROR_INVALID_PARAMETER
    CHECK(codeFromWin32(112) == PlatformErrorCode::ResourceExhausted); // ERROR_DISK_FULL
    CHECK(codeFromWin32(258) == PlatformErrorCode::Timeout);         // WAIT_TIMEOUT
    CHECK(codeFromWin32(1223) == PlatformErrorCode::Cancelled);      // ERROR_CANCELLED
    CHECK(codeFromWin32(0x7FFF0000u) == PlatformErrorCode::UnknownError);
}

TEST_CASE("error: HRESULT unwraps FACILITY_WIN32 and maps common values") {
    CHECK(codeFromHResult(0) == PlatformErrorCode::None);
    CHECK(codeFromHResult(static_cast<i32>(0x80070002u)) == PlatformErrorCode::NotFound); // HRESULT_FROM_WIN32(2)
    CHECK(codeFromHResult(static_cast<i32>(0x800704C7u)) == PlatformErrorCode::Cancelled); // ERROR_CANCELLED
    CHECK(codeFromHResult(static_cast<i32>(0x80070005u)) == PlatformErrorCode::PermissionDenied);
    CHECK(codeFromHResult(static_cast<i32>(0x8007000Eu)) == PlatformErrorCode::ResourceExhausted); // E_OUTOFMEMORY
    CHECK(codeFromHResult(static_cast<i32>(0x80004001u)) == PlatformErrorCode::Unsupported);       // E_NOTIMPL
    CHECK(codeFromHResult(static_cast<i32>(0x80070057u)) == PlatformErrorCode::InvalidArgument);   // E_INVALIDARG
}

TEST_CASE("error: errno values of this platform map to the common categories") {
    CHECK(codeFromErrno(0) == PlatformErrorCode::None);
    CHECK(codeFromErrno(ENOENT) == PlatformErrorCode::NotFound);
    CHECK(codeFromErrno(EACCES) == PlatformErrorCode::PermissionDenied);
    CHECK(codeFromErrno(EPERM) == PlatformErrorCode::PermissionDenied);
    CHECK(codeFromErrno(EEXIST) == PlatformErrorCode::AlreadyExists);
    CHECK(codeFromErrno(EINVAL) == PlatformErrorCode::InvalidArgument);
    CHECK(codeFromErrno(EBADF) == PlatformErrorCode::InvalidHandle);
    CHECK(codeFromErrno(EBUSY) == PlatformErrorCode::ResourceBusy);
    CHECK(codeFromErrno(ETIMEDOUT) == PlatformErrorCode::Timeout);
    CHECK(codeFromErrno(ENOMEM) == PlatformErrorCode::ResourceExhausted);
    CHECK(codeFromErrno(ENOSPC) == PlatformErrorCode::ResourceExhausted);
    CHECK(codeFromErrno(EIO) == PlatformErrorCode::IOError);
    CHECK(codeFromErrno(ENOSYS) == PlatformErrorCode::Unsupported);
    CHECK(codeFromErrno(ECANCELED) == PlatformErrorCode::Cancelled);
}

TEST_CASE("error: makeNativeError keeps the native value and never yields None") {
    const auto e = makeNativeError({ErrorCategory::Win32, 2}, "open failed", "C:/x.txt");
    CHECK(e.code == PlatformErrorCode::NotFound);
    CHECK(e.native.category == ErrorCategory::Win32);
    CHECK(e.native.value == 2);
    CHECK(e.context == "C:/x.txt");
    const std::string d = e.describe();
    MESSAGE(d);
    CHECK(d.starts_with("NotFound: open failed")); // 뒤에 운영체제 메시지가 붙는다
    CHECK(d.find("[C:/x.txt]") != std::string::npos);
    CHECK(d.ends_with("(win32 2)"));

    const auto none = makeNativeError({ErrorCategory::Win32, 0}, "strange");
    CHECK(none.code == PlatformErrorCode::UnknownError);
}

TEST_CASE("error: describe prints HRESULT as hex") {
    const auto e = makeNativeError({ErrorCategory::HResult, 0x80070005}, "denied");
    CHECK(e.describe().find("0x80070005") != std::string::npos);
}

TEST_CASE("error: Axiontela round trip keeps lossless codes and tags lossy ones") {
    for (const auto code : {PlatformErrorCode::NotFound, PlatformErrorCode::PermissionDenied, PlatformErrorCode::AlreadyExists,
                            PlatformErrorCode::InvalidArgument, PlatformErrorCode::Timeout, PlatformErrorCode::Cancelled,
                            PlatformErrorCode::Unsupported, PlatformErrorCode::IOError}) {
        PlatformError e{code, {}, "m", "ctx"};
        const auto a = toAxiontelaError(e);
        CHECK(a.message == "m");
        CHECK(a.context == "ctx");
        CHECK(fromAxiontelaCode(a.code) == code);
    }
    PlatformError busy{PlatformErrorCode::ResourceBusy, {ErrorCategory::Win32, 32}, "locked", {}};
    const auto a = toAxiontelaError(busy);
    CHECK(a.message == "[ResourceBusy] locked");
    CHECK(a.systemCode == 32);

    const auto back = fromAxiontelaError(axiontela::Error{axiontela::ErrorCode::NotFound, "gone", "p", 0});
    CHECK(back.code == PlatformErrorCode::NotFound);
    CHECK(back.native.category == ErrorCategory::Axiontela);
}

TEST_CASE("error: toAxiontela converts a Result") {
    Result<int> ok = 5;
    CHECK(toAxiontela(ok).value() == 5);
    Result<int> bad = makeError(PlatformErrorCode::Timeout, "slow");
    const auto conv = toAxiontela(bad);
    REQUIRE(!conv);
    CHECK(conv.error().code == axiontela::ErrorCode::Timeout);
}
