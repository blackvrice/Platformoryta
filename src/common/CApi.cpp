// C ABI (include/platformoryta/c/platformoryta.h). C++ API 위의 얇은 층 — 예외 · C++ 타입을 넘기지 않는다.

#include <cstring>
#include <string>

#include <platformoryta/c/platformoryta.h>
#include <platformoryta/environment/Environment.hpp>
#include <platformoryta/information/PlatformInfo.hpp>
#include <platformoryta/path/SystemPath.hpp>
#include <platformoryta/thread/Thread.hpp>
#include <platformoryta/time/PlatformTime.hpp>

#include "internal/Text.hpp"

using namespace platformoryta;

namespace {

static_assert(static_cast<int>(PlatformErrorCode::UnknownError) == PLATFORMORYTA_ERROR_UNKNOWN,
              "C error codes must match PlatformErrorCode");
static_assert(static_cast<int>(information::OperatingSystem::FreeBSD) == PLATFORMORYTA_OS_FREEBSD,
              "C OS codes must match OperatingSystem");

int32_t copyOut(const std::string& value, char* buffer, size_t capacity, size_t* required) {
    const size_t need = value.size() + 1;
    if (required != nullptr) {
        *required = need;
    }
    if (buffer == nullptr || capacity < need) {
        return PLATFORMORYTA_ERROR_RESOURCE_EXHAUSTED;
    }
    std::memcpy(buffer, value.c_str(), need);
    return PLATFORMORYTA_OK;
}

int32_t codeOf(const PlatformError& e) {
    return static_cast<int32_t>(e.code);
}

template <class F>
int32_t guarded(F&& f) noexcept {
    try {
        return f();
    } catch (...) {
        return PLATFORMORYTA_ERROR_RESOURCE_EXHAUSTED; // std::bad_alloc 만 가능하다
    }
}

} // namespace

extern "C" {

uint32_t platformoryta_c_abi_version(void) {
    return PLATFORMORYTA_C_ABI_VERSION;
}

const char* platformoryta_version_string(void) {
    return PLATFORMORYTA_VERSION_STRING;
}

const char* platformoryta_error_code_name(int32_t code) {
    if (code < 0 || code > static_cast<int32_t>(kLastPlatformErrorCode)) {
        return "UnknownError";
    }
    return errorCodeName(static_cast<PlatformErrorCode>(code)).data(); // 정적 NUL 종료 문자열
}

int32_t platformoryta_operating_system(void) {
    return static_cast<int32_t>(information::compiledOperatingSystem());
}

uint32_t platformoryta_logical_cores(void) {
    return thread::hardwareConcurrency();
}

uint64_t platformoryta_monotonic_nanoseconds(void) {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(time::MonotonicClock::now().time_since_epoch()).count());
}

int32_t platformoryta_get_environment_variable(const char* name, char* buffer, size_t capacity, size_t* required) {
    if (name == nullptr) {
        return PLATFORMORYTA_ERROR_INVALID_ARGUMENT;
    }
    return guarded([&]() -> int32_t {
        auto v = environment::variable(name);
        if (!v) {
            if (required != nullptr) {
                *required = 0;
            }
            return PLATFORMORYTA_ERROR_NOT_FOUND;
        }
        return copyOut(*v, buffer, capacity, required);
    });
}

int32_t platformoryta_set_environment_variable(const char* name, const char* value) {
    if (name == nullptr || value == nullptr) {
        return PLATFORMORYTA_ERROR_INVALID_ARGUMENT;
    }
    return guarded([&]() -> int32_t {
        auto r = environment::setVariable(name, value);
        return r ? PLATFORMORYTA_OK : codeOf(r.error());
    });
}

int32_t platformoryta_executable_path(char* buffer, size_t capacity, size_t* required) {
    return guarded([&]() -> int32_t {
        auto p = path::executablePath();
        if (!p) {
            return codeOf(p.error());
        }
        return copyOut(detail::pathToUtf8(*p), buffer, capacity, required);
    });
}

int32_t platformoryta_host_name(char* buffer, size_t capacity, size_t* required) {
    return guarded([&]() -> int32_t {
        auto h = environment::hostName();
        if (!h) {
            return codeOf(h.error());
        }
        return copyOut(*h, buffer, capacity, required);
    });
}

} // extern "C"
