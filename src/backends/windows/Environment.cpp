// Windows Backend — 환경 변수 (Win32 블록 + CRT 사본) · 명령줄 · 호스트 · 사용자 · 로캘 · 시간대.

#include "WinCommon.hpp" // windows.h 를 다른 Windows 헤더보다 먼저

#include <shellapi.h>
#include <stdlib.h>

#include <chrono>


#include "WinCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace environment;

// Axiontela platform::environmentVariable 은 빈 값과 "없음" 을 구분하지 않으므로 Win32 를 직접 부른다
std::optional<std::string> getVariable(std::string_view name) {
    const std::wstring wname = widen(name);
    std::wstring value(128, L'\0');
    for (int attempt = 0; attempt < 4; ++attempt) {
        SetLastError(ERROR_SUCCESS);
        const DWORD n = GetEnvironmentVariableW(wname.c_str(), value.data(), static_cast<DWORD>(value.size()));
        if (n == 0) {
            if (GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
                return std::nullopt;
            }
            return std::string(); // 빈 값
        }
        if (n < value.size()) {
            value.resize(n);
            return narrow(value);
        }
        value.resize(n); // n = NUL 을 포함한 필요 크기
    }
    return std::nullopt; // 다른 스레드가 계속 키우는 경우 — 실제로는 일어나지 않는다
}

Result<void> setVariable(std::string_view name, std::string_view value) {
    const std::wstring wname = widen(name);
    const std::wstring wvalue = widen(value);
    if (!SetEnvironmentVariableW(wname.c_str(), wvalue.c_str())) {
        return win::lastError("SetEnvironmentVariableW failed", std::string(name));
    }
    // CRT 의 사본 (getenv · _wgetenv) 도 맞춘다. 빈 값은 _wputenv_s 가 "지우기" 로 해석하므로 Win32 블록만 바꾼다
    if (!wvalue.empty()) {
        if (const errno_t e = _wputenv_s(wname.c_str(), wvalue.c_str()); e != 0) {
            return nativeError({ErrorCategory::Posix, e}, "_wputenv_s failed", std::string(name));
        }
    }
    return {};
}

Result<void> removeVariable(std::string_view name) {
    const std::wstring wname = widen(name);
    if (!SetEnvironmentVariableW(wname.c_str(), nullptr) && GetLastError() != ERROR_ENVVAR_NOT_FOUND) {
        return win::lastError("SetEnvironmentVariableW failed", std::string(name));
    }
    (void)_wputenv_s(wname.c_str(), L"");
    return {};
}

Result<std::vector<EnvironmentVariable>> listVariables() {
    wchar_t* block = GetEnvironmentStringsW();
    if (block == nullptr) {
        return win::lastError("GetEnvironmentStringsW failed");
    }
    std::vector<EnvironmentVariable> out;
    for (const wchar_t* p = block; *p != L'\0'; p += wcslen(p) + 1) {
        const std::wstring_view entry(p);
        if (entry.front() == L'=') {
            continue; // "=C:=C:\dir" 같은 숨은 드라이브별 현재 폴더
        }
        const usize eq = entry.find(L'=');
        if (eq == std::wstring_view::npos) {
            continue;
        }
        out.push_back({narrow(entry.substr(0, eq)), narrow(entry.substr(eq + 1))});
    }
    FreeEnvironmentStringsW(block);
    return out;
}

Result<std::vector<std::string>> commandLineArguments() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr) {
        return win::lastError("CommandLineToArgvW failed");
    }
    std::vector<std::string> out;
    out.reserve(static_cast<usize>(argc));
    for (int i = 0; i < argc; ++i) {
        out.push_back(narrow(argv[i]));
    }
    LocalFree(argv);
    return out;
}

Result<std::string> hostName() {
    DWORD size = 0;
    GetComputerNameExW(ComputerNameDnsHostname, nullptr, &size);
    std::wstring buf(size, L'\0');
    if (!GetComputerNameExW(ComputerNameDnsHostname, buf.data(), &size)) {
        return win::lastError("GetComputerNameExW failed");
    }
    buf.resize(size);
    return narrow(buf);
}

Result<std::string> userName() {
    DWORD size = 257; // UNLEN + 1
    std::wstring buf(size, L'\0');
    if (!GetUserNameW(buf.data(), &size)) {
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
            return win::lastError("GetUserNameW failed");
        }
        buf.assign(size, L'\0');
        if (!GetUserNameW(buf.data(), &size)) {
            return win::lastError("GetUserNameW failed");
        }
    }
    buf.resize(size > 0 ? size - 1 : 0);
    return narrow(buf);
}

Result<LocaleInfo> locale() {
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) == 0) {
        return win::lastError("GetUserDefaultLocaleName failed");
    }
    LocaleInfo info;
    info.native = narrow(name);
    info.name = info.native;
    const auto parts = split(info.native, '-');
    if (!parts.empty()) {
        info.language = std::string(parts[0]);
    }
    for (usize i = 1; i < parts.size(); ++i) {
        if (parts[i].size() == 2 || (parts[i].size() == 3 && parts[i][0] >= '0' && parts[i][0] <= '9')) {
            info.region = std::string(parts[i]); // "ko-KR" · "zh-Hans-CN" (스크립트는 건너뛴다)
        }
    }
    info.encoding = GetACP() == CP_UTF8 ? "UTF-8" : "cp" + std::to_string(GetACP());
    return info;
}

Result<TimeZoneInfo> timeZone() {
    DYNAMIC_TIME_ZONE_INFORMATION tz{};
    const DWORD id = GetDynamicTimeZoneInformation(&tz);
    if (id == TIME_ZONE_ID_INVALID) {
        return win::lastError("GetDynamicTimeZoneInformation failed");
    }
    TimeZoneInfo info;
    info.nativeName = narrow(tz.TimeZoneKeyName);
    info.daylightSavingActive = id == TIME_ZONE_ID_DAYLIGHT;
    const LONG bias = tz.Bias + (info.daylightSavingActive ? tz.DaylightBias : (id == TIME_ZONE_ID_STANDARD ? tz.StandardBias : 0));
    info.utcOffset = std::chrono::minutes(-bias);
    // IANA 이름: MSVC 의 tzdb 는 Windows ICU (Windows 10 1903+) 를 쓴다. 없으면 예외 — 이름만 비운다
    try {
        info.ianaName = std::string(std::chrono::current_zone()->name());
    } catch (...) {
        info.ianaName.clear();
    }
    return info;
}

} // namespace platformoryta::detail::backend
