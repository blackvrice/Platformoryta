// Environment 모듈 — 인자 검증과 이 모듈 안의 직렬화 (환경 변경은 프로세스 전역). 운영체제 호출은 Backend.

#include <algorithm>
#include <mutex>
#include <shared_mutex>
#include <system_error>

#include <platformoryta/environment/Environment.hpp>

#include "internal/Backend.hpp"
#include "internal/Text.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::environment {

namespace be = detail::backend;
namespace stdfs = std::filesystem;

namespace {
std::shared_mutex& environmentMutex() {
    static std::shared_mutex m;
    return m;
}
std::unexpected<PlatformError> invalidName(std::string_view name) {
    return makeError(PlatformErrorCode::InvalidArgument, "invalid environment variable name", std::string(name));
}
} // namespace

std::optional<std::string> variable(std::string_view name) {
    if (!detail::validEnvironmentName(name)) {
        return std::nullopt;
    }
    std::shared_lock lock(environmentMutex());
    return be::getVariable(name);
}

Result<void> setVariable(std::string_view name, std::string_view value, bool overwrite) {
    if (!detail::validEnvironmentName(name)) {
        return invalidName(name);
    }
    if (value.find('\0') != std::string_view::npos) {
        return makeError(PlatformErrorCode::InvalidArgument, "environment value contains NUL", std::string(name));
    }
    std::unique_lock lock(environmentMutex());
    if (!overwrite && be::getVariable(name)) {
        return {};
    }
    return be::setVariable(name, value);
}

Result<void> removeVariable(std::string_view name) {
    if (!detail::validEnvironmentName(name)) {
        return invalidName(name);
    }
    std::unique_lock lock(environmentMutex());
    return be::removeVariable(name);
}

Result<std::vector<EnvironmentVariable>> variables() {
    std::shared_lock lock(environmentMutex());
    auto list = be::listVariables();
    if (!list) {
        return list;
    }
    std::sort(list->begin(), list->end(), [](const EnvironmentVariable& a, const EnvironmentVariable& b) {
#if defined(_WIN32)
        return detail::toLower(a.name) < detail::toLower(b.name);
#else
        return a.name < b.name;
#endif
    });
    return list;
}

Result<std::vector<std::string>> commandLineArguments() {
    return be::commandLineArguments();
}

Result<std::string> hostName() {
    return be::hostName();
}

Result<std::string> userName() {
    return be::userName();
}

Result<LocaleInfo> locale() {
    std::shared_lock lock(environmentMutex()); // POSIX 는 LANG · LC_* 를 읽는다
    return be::locale();
}

Result<TimeZoneInfo> timeZone() {
    std::shared_lock lock(environmentMutex()); // POSIX 는 TZ 를 읽는다
    return be::timeZone();
}

Result<stdfs::path> currentDirectory() {
    std::error_code ec;
    auto p = stdfs::current_path(ec);
    if (ec) {
#if defined(_WIN32)
        return nativeError({ErrorCategory::Win32, ec.value()}, "current_path failed");
#else
        return nativeError({ErrorCategory::Posix, ec.value()}, "current_path failed");
#endif
    }
    return p;
}

Result<void> setCurrentDirectory(const stdfs::path& path) {
    if (path.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "empty path");
    }
    std::unique_lock lock(environmentMutex());
    std::error_code ec;
    stdfs::current_path(path, ec);
    if (ec) {
#if defined(_WIN32)
        return nativeError({ErrorCategory::Win32, ec.value()}, "cannot change directory", detail::pathToUtf8(path));
#else
        return nativeError({ErrorCategory::Posix, ec.value()}, "cannot change directory", detail::pathToUtf8(path));
#endif
    }
    return {};
}

} // namespace platformoryta::environment
