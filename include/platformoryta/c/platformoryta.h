/* Platformoryta C ABI (v0.1.0 — 최소 표면). docs/API.md "C ABI"
 *
 * Nova 언어 FFI · 다른 언어 바인딩을 위한 안정 C 인터페이스의 시작점이다. C++ 타입 (std::string · std::expected) 을 넘기지 않는다:
 *   - 문자열은 UTF-8, 호출자 버퍼 + 필요한 크기 (NUL 포함) 를 돌려주는 2 단계 방식.
 *   - 오류는 platformoryta_error_code (PlatformErrorCode 와 같은 숫자 — 값은 바뀌지 않는다).
 *   - 반환된 const char* 는 정적 문자열 (해제하지 않는다).
 * 버퍼가 작으면 PLATFORMORYTA_ERROR_RESOURCE_EXHAUSTED 를 돌려주고 *required 에 필요한 크기를 적는다 (buffer 는 건드리지 않는다).
 * 스레드 안전: 모든 함수가 재진입 가능 (environment 함수는 C++ API 와 같은 제한 — docs/ThreadSafety.md).
 */
#ifndef PLATFORMORYTA_C_PLATFORMORYTA_H
#define PLATFORMORYTA_C_PLATFORMORYTA_H

#include <stddef.h>
#include <stdint.h>

#include <platformoryta/Config.hpp>

#if PLATFORMORYTA_SHARED
#if defined(_WIN32)
#if defined(PLATFORMORYTA_BUILDING)
#define PLATFORMORYTA_C_API __declspec(dllexport)
#else
#define PLATFORMORYTA_C_API __declspec(dllimport)
#endif
#else
#define PLATFORMORYTA_C_API __attribute__((visibility("default")))
#endif
#else
#define PLATFORMORYTA_C_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum platformoryta_error_code {
    PLATFORMORYTA_OK = 0,
    PLATFORMORYTA_ERROR_UNSUPPORTED = 1,
    PLATFORMORYTA_ERROR_UNAVAILABLE = 2,
    PLATFORMORYTA_ERROR_PERMISSION_DENIED = 3,
    PLATFORMORYTA_ERROR_NOT_FOUND = 4,
    PLATFORMORYTA_ERROR_ALREADY_EXISTS = 5,
    PLATFORMORYTA_ERROR_INVALID_ARGUMENT = 6,
    PLATFORMORYTA_ERROR_INVALID_HANDLE = 7,
    PLATFORMORYTA_ERROR_RESOURCE_BUSY = 8,
    PLATFORMORYTA_ERROR_TIMEOUT = 9,
    PLATFORMORYTA_ERROR_CANCELLED = 10,
    PLATFORMORYTA_ERROR_RESOURCE_EXHAUSTED = 11,
    PLATFORMORYTA_ERROR_IO = 12,
    PLATFORMORYTA_ERROR_UNKNOWN = 13
} platformoryta_error_code_t;

typedef enum platformoryta_operating_system {
    PLATFORMORYTA_OS_UNKNOWN = 0,
    PLATFORMORYTA_OS_WINDOWS = 1,
    PLATFORMORYTA_OS_LINUX = 2,
    PLATFORMORYTA_OS_MACOS = 3,
    PLATFORMORYTA_OS_ANDROID = 4,
    PLATFORMORYTA_OS_IOS = 5,
    PLATFORMORYTA_OS_FREEBSD = 6
} platformoryta_operating_system_t;

/* C ABI 판 번호 — 호환되지 않게 바뀌면 올린다 */
#define PLATFORMORYTA_C_ABI_VERSION 1

PLATFORMORYTA_C_API uint32_t platformoryta_c_abi_version(void);
PLATFORMORYTA_C_API const char* platformoryta_version_string(void);
PLATFORMORYTA_C_API const char* platformoryta_error_code_name(int32_t code);
PLATFORMORYTA_C_API int32_t platformoryta_operating_system(void);
PLATFORMORYTA_C_API uint32_t platformoryta_logical_cores(void);
PLATFORMORYTA_C_API uint64_t platformoryta_monotonic_nanoseconds(void);

/* name 의 값을 buffer 에 (NUL 종료). 없으면 PLATFORMORYTA_ERROR_NOT_FOUND */
PLATFORMORYTA_C_API int32_t platformoryta_get_environment_variable(const char* name, char* buffer, size_t capacity,
                                                                   size_t* required);
PLATFORMORYTA_C_API int32_t platformoryta_set_environment_variable(const char* name, const char* value);
PLATFORMORYTA_C_API int32_t platformoryta_executable_path(char* buffer, size_t capacity, size_t* required);
PLATFORMORYTA_C_API int32_t platformoryta_host_name(char* buffer, size_t capacity, size_t* required);

#ifdef __cplusplus
}
#endif

#endif /* PLATFORMORYTA_C_PLATFORMORYTA_H */
