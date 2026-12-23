// POSIX Backend — 환경 변수 (getenv · setenv · environ) · 명령줄 · 호스트 · 사용자 · 로캘 · 시간대.
//
// 스레드 안전: setenv · unsetenv 는 다른 스레드의 getenv 와 경쟁한다. 이 SDK 의 호출은 공통 코드의 environmentMutex 로
// 직렬화되지만, SDK 밖의 getenv (C 라이브러리 내부 포함) 와는 운영체제 차원에서 보호할 수 없다 — docs/ThreadSafety.md.

#include <climits>
#include <cstdlib>
#include <ctime>

#include <netdb.h>
#include <pwd.h>
#include <sys/types.h>
#if defined(__APPLE__)
#include <crt_externs.h>
#endif

#include "PosixCommon.hpp"
#include "internal/Backend.hpp"

extern char** environ; // NOLINT(readability-redundant-declaration)

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace environment;

namespace {
char** environmentBlock() noexcept {
#if defined(__APPLE__)
    return *_NSGetEnviron(); // 공유 라이브러리에서는 environ 심볼을 직접 쓸 수 없다
#else
    return environ;
#endif
}
} // namespace

std::optional<std::string> getVariable(std::string_view name) {
    const char* v = ::getenv(std::string(name).c_str());
    if (v == nullptr) {
        return std::nullopt;
    }
    return std::string(v);
}

Result<void> setVariable(std::string_view name, std::string_view value) {
    if (::setenv(std::string(name).c_str(), std::string(value).c_str(), 1) != 0) {
        return posix::lastError("setenv failed", std::string(name));
    }
    return {};
}

Result<void> removeVariable(std::string_view name) {
    if (::unsetenv(std::string(name).c_str()) != 0) {
        return posix::lastError("unsetenv failed", std::string(name));
    }
    return {};
}

Result<std::vector<EnvironmentVariable>> listVariables() {
    std::vector<EnvironmentVariable> out;
    for (char** p = environmentBlock(); p != nullptr && *p != nullptr; ++p) {
        const std::string_view entry(*p);
        const usize eq = entry.find('=');
        if (eq == std::string_view::npos || eq == 0) {
            continue;
        }
        out.push_back({std::string(entry.substr(0, eq)), std::string(entry.substr(eq + 1))});
    }
    return out;
}

Result<std::vector<std::string>> commandLineArguments() {
    std::vector<std::string> out;
#if defined(__APPLE__)
    const int argc = *_NSGetArgc();
    char** argv = *_NSGetArgv();
    for (int i = 0; i < argc; ++i) {
        out.emplace_back(argv[i] != nullptr ? argv[i] : "");
    }
#else
    auto raw = posix::readSmallFile("/proc/self/cmdline", 4u << 20);
    if (!raw) {
        return posix::lastError("cannot read /proc/self/cmdline");
    }
    usize start = 0;
    for (usize i = 0; i < raw->size(); ++i) {
        if ((*raw)[i] == '\0') {
            out.emplace_back(raw->substr(start, i - start));
            start = i + 1;
        }
    }
    if (start < raw->size()) {
        out.emplace_back(raw->substr(start));
    }
#endif
    return out;
}

Result<std::string> hostName() {
    char buf[256] = {};
    if (::gethostname(buf, sizeof(buf) - 1) != 0) {
        return posix::lastError("gethostname failed");
    }
    return std::string(buf);
}

Result<std::string> userName() {
    const uid_t uid = ::geteuid();
    long size = ::sysconf(_SC_GETPW_R_SIZE_MAX);
    std::string buf(size > 0 ? static_cast<usize>(size) : 16384, '\0');
    passwd pw{};
    passwd* found = nullptr;
    for (int attempt = 0; attempt < 4; ++attempt) {
        const int rc = ::getpwuid_r(uid, &pw, buf.data(), buf.size(), &found);
        if (rc == ERANGE) {
            buf.resize(buf.size() * 2);
            continue;
        }
        if (rc != 0) {
            return posix::errnoError(rc, "getpwuid_r failed");
        }
        break;
    }
    if (found != nullptr && found->pw_name != nullptr && found->pw_name[0] != '\0') {
        return std::string(found->pw_name);
    }
    // 컨테이너 등 passwd 항목이 없는 uid: USER · LOGNAME 은 바꿀 수 있는 값이라 쓰지 않는다
    return makeError(PlatformErrorCode::NotFound, "no passwd entry for the effective user id", std::to_string(uid));
}

Result<LocaleInfo> locale() {
    // 표시 언어 우선순위 (POSIX): LC_ALL > LC_MESSAGES > LANG
    std::string raw;
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        if (const char* v = ::getenv(name); v != nullptr && v[0] != '\0') {
            raw = v;
            break;
        }
    }
#if defined(__APPLE__)
    if (raw.empty()) {
        raw = posix::appleLocaleIdentifier(); // Finder 에서 실행한 앱에는 LANG 이 없다
        if (!raw.empty()) {
            raw += ".UTF-8";
        }
    }
#endif
    if (raw.empty()) {
        raw = "C";
    }
    LocaleInfo info;
    info.native = raw;
    std::string_view s = raw;
    if (const usize at = s.find('@'); at != std::string_view::npos) {
        s = s.substr(0, at); // "@euro" 등 변형자
    }
    if (const usize dot = s.find('.'); dot != std::string_view::npos) {
        info.encoding = std::string(s.substr(dot + 1));
        s = s.substr(0, dot);
    }
    if (s == "C" || s == "POSIX") {
        info.name = std::string(s);
        if (info.encoding.empty()) {
            info.encoding = "ASCII";
        }
        return info;
    }
    if (const usize us = s.find('_'); us != std::string_view::npos) {
        info.language = std::string(s.substr(0, us));
        info.region = std::string(s.substr(us + 1));
        info.name = info.language + "-" + info.region;
    } else {
        info.language = std::string(s);
        info.name = info.language;
    }
    return info;
}

Result<TimeZoneInfo> timeZone() {
    TimeZoneInfo info;
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    if (::localtime_r(&now, &local) == nullptr) {
        return posix::lastError("localtime_r failed");
    }
    info.utcOffset = std::chrono::seconds(local.tm_gmtoff);
    info.daylightSavingActive = local.tm_isdst > 0;
    std::string iana;
    if (const char* tz = ::getenv("TZ"); tz != nullptr && tz[0] != '\0') {
        info.nativeName = tz;
        std::string_view v = tz;
        if (v.front() == ':') {
            v.remove_prefix(1);
        }
        if (const usize z = v.find("zoneinfo/"); z != std::string_view::npos) {
            v = v.substr(z + 9);
        }
        // IANA 이름은 "Area/Location" 모양 (POSIX 규칙 문자열 "KST-9" 은 아니다)
        const bool areaLocation = v.find('/') != std::string_view::npos && v.find_first_of("0123456789,+") == std::string_view::npos;
        if (areaLocation || v == "UTC" || v == "GMT") {
            iana = std::string(v);
        }
    } else {
        std::error_code ec;
        const auto target = std::filesystem::read_symlink("/etc/localtime", ec);
        if (!ec) {
            info.nativeName = target.string();
            const std::string t = target.generic_string();
            if (const usize z = t.find("zoneinfo/"); z != std::string::npos) {
                iana = t.substr(z + 9);
            }
        } else if (auto tzfile = posix::readTrimmed("/etc/timezone")) { // Debian 계열 (localtime 이 사본일 때)
            info.nativeName = "/etc/timezone";
            iana = *tzfile;
        } else {
            info.nativeName = "/etc/localtime";
        }
    }
    info.ianaName = iana;
#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L // Apple libc++ 에는 tzdb 가 없다 (위의 /etc/localtime 으로 충분)
    if (info.ianaName.empty()) {
        try {
            info.ianaName = std::string(std::chrono::current_zone()->name());
        } catch (...) {
            info.ianaName.clear(); // tzdb 가 없는 최소 이미지 — 이름만 비운다
        }
    }
#endif
    return info;
}

} // namespace platformoryta::detail::backend
