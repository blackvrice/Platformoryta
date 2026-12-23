#pragma once
// 프로세스 실행 환경 (Environment 모듈). docs/API.md "environment", docs/ThreadSafety.md
//
//   using namespace platformoryta::environment;
//   auto home = variable("HOME");                 // std::optional<std::string> — 없음과 빈 값을 구별한다
//   (void)setVariable("MYAPP_MODE", "test");
//   auto args = commandLineArguments();           // UTF-8, argc/argv 없이
//   auto tz = timeZone();                         // IANA 이름 ("Asia/Seoul") · 운영체제 이름 · UTC 오프셋
//
// 프로세스 전체 상태 (환경 변수 · 현재 작업 디렉터리) 를 바꾸는 함수의 제한:
//   - 이 모듈의 함수끼리는 내부 잠금으로 직렬화된다 (여러 스레드에서 setVariable/variable 을 동시에 불러도 된다).
//   - POSIX: setenv/unsetenv 는 다른 코드 (서드파티 라이브러리 · 표준 라이브러리의 std::getenv · localtime) 가 동시에 환경을 읽으면
//     정의되지 않은 동작이다 — 이 모듈이 막을 수 없다. 환경 변경은 스레드를 만들기 전 (프로그램 시작 시) 에 하는 것을 권한다.
//   - Windows: Win32 환경 블록 (SetEnvironmentVariableW) 과 CRT 사본 (_wputenv_s) 을 함께 바꾼다 — getenv 로도 보인다.
//   - setCurrentDirectory 는 모든 스레드의 상대 경로 해석을 바꾼다.
// 문자열은 모두 UTF-8. 이름이 비었거나 '=' · NUL 을 포함하면 InvalidArgument.

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::environment {

struct EnvironmentVariable {
    std::string name;
    std::string value;
};

[[nodiscard]] PLATFORMORYTA_API std::optional<std::string> variable(std::string_view name);
[[nodiscard]] PLATFORMORYTA_API Result<void> setVariable(std::string_view name, std::string_view value,
                                                         bool overwrite = true);
// 없는 변수를 지워도 성공
[[nodiscard]] PLATFORMORYTA_API Result<void> removeVariable(std::string_view name);
// 이름 순 정렬 (Windows 는 대소문자 무시 순)
[[nodiscard]] PLATFORMORYTA_API Result<std::vector<EnvironmentVariable>> variables();

// 명령줄 인자 (0 번 = 실행 파일). Windows GetCommandLineW, Linux /proc/self/cmdline, macOS _NSGetArgv
[[nodiscard]] PLATFORMORYTA_API Result<std::vector<std::string>> commandLineArguments();

[[nodiscard]] PLATFORMORYTA_API Result<std::string> hostName();
// 로그인 사용자 이름 (Windows GetUserNameW, POSIX getpwuid_r(geteuid))
[[nodiscard]] PLATFORMORYTA_API Result<std::string> userName();

struct LocaleInfo {
    std::string name;     // "ko-KR" (BCP 47 모양, POSIX 는 LANG 에서 변환)
    std::string language; // "ko"
    std::string region;   // "KR" (없으면 빈 문자열)
    std::string encoding; // "UTF-8" (POSIX LANG 의 .뒤, Windows 는 ANSI 코드 페이지 "cp949" 등)
    std::string native;   // 운영체제가 준 원래 문자열 ("ko_KR.UTF-8" · "ko-KR")
};
[[nodiscard]] PLATFORMORYTA_API Result<LocaleInfo> locale();

struct TimeZoneInfo {
    std::string ianaName;              // "Asia/Seoul" (판별할 수 없으면 빈 문자열)
    std::string nativeName;            // Windows "Korea Standard Time", POSIX 는 TZ 또는 /etc/localtime 대상
    std::chrono::seconds utcOffset{0}; // 지금의 UTC 대비 오프셋 (서머타임 포함)
    bool daylightSavingActive = false;
};
[[nodiscard]] PLATFORMORYTA_API Result<TimeZoneInfo> timeZone();

[[nodiscard]] PLATFORMORYTA_API Result<std::filesystem::path> currentDirectory();
[[nodiscard]] PLATFORMORYTA_API Result<void> setCurrentDirectory(const std::filesystem::path& path);

} // namespace platformoryta::environment
