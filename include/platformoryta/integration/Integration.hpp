#pragma once
// 시스템 연동 (System Integration 모듈 — 선택, PLATFORMORYTA_ENABLE_INTEGRATION). docs/API.md "integration"
//
//   using namespace platformoryta::integration;
//   (void)openUrl("https://example.com");
//   (void)revealInFileManager(savedFile);          // 탐색기 · Finder · 파일 관리자에서 파일 선택
//   (void)showNotification({.title = "빌드 완료", .body = "0 errors"});
//
// 보안: openUrl 은 기본으로 http · https · mailto 만 연다 (file: · 사용자 정의 프로토콜 처리기로 임의 프로그램이 실행되는 것을 막는다).
//       openFile 은 실행 파일 형식 (Windows AssocIsDangerous, POSIX 실행 비트 · .app · .command · .desktop) 을 기본으로 거부한다.
// 권한 상승 · 시스템 설정 변경은 범위 밖이다.
// Backend: Windows ShellExecuteExW · SHOpenFolderAndSelectItems · Shell_NotifyIconW (알림 영역 풍선 → Windows 10+ 토스트),
//          macOS /usr/bin/open · osascript (알림), Linux xdg-open · gio · D-Bus FileManager1 (gdbus) · notify-send · 터미널 후보 목록.
//          외부 도구는 모두 셸 없이 인자를 나눠 실행한다. 도구가 없거나 데스크톱 세션이 없으면 Unavailable.
// 비동기: 열기 · 알림은 요청을 넘기고 돌아온다 (열린 프로그램을 기다리지 않는다). 스레드 안전: 재진입 가능.

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::integration {

struct OpenUrlOptions {
    std::vector<std::string> allowedSchemes{"http", "https", "mailto"}; // 소문자
};
struct OpenFileOptions {
    bool allowExecutable = false;
};

[[nodiscard]] PLATFORMORYTA_API Result<void> availability();
[[nodiscard]] PLATFORMORYTA_API Result<void> openUrl(std::string_view url, const OpenUrlOptions& options = {});
[[nodiscard]] PLATFORMORYTA_API Result<void> openFile(const std::filesystem::path& file, const OpenFileOptions& options = {});
// 디렉터리를 파일 관리자로 연다
[[nodiscard]] PLATFORMORYTA_API Result<void> openDirectory(const std::filesystem::path& directory);
// 파일 관리자를 연다 (위치를 주지 않으면 홈 디렉터리)
[[nodiscard]] PLATFORMORYTA_API Result<void> openFileManager(const std::filesystem::path& location = {});
// 파일 관리자에서 항목을 선택해 보여 준다 (Linux 는 FileManager1 D-Bus 가 없으면 상위 폴더를 연다)
[[nodiscard]] PLATFORMORYTA_API Result<void> revealInFileManager(const std::filesystem::path& item);
// 터미널을 연다 (작업 폴더를 주지 않으면 홈). Windows: Windows Terminal (wt.exe) → cmd.exe 새 콘솔, macOS Terminal.app,
// Linux $TERMINAL → x-terminal-emulator → gnome-terminal → konsole → xfce4-terminal → xterm
[[nodiscard]] PLATFORMORYTA_API Result<void> openTerminal(const std::filesystem::path& workingDirectory = {});

struct Notification {
    std::string title;
    std::string body;
    std::string applicationName; // 비면 실행 파일 이름
};
[[nodiscard]] PLATFORMORYTA_API Result<void> showNotification(const Notification& notification);

// URL 의 scheme (소문자) — 올바른 scheme 이 없으면 빈 문자열 (순수 함수 — 테스트용)
[[nodiscard]] PLATFORMORYTA_API std::string urlScheme(std::string_view url);

} // namespace platformoryta::integration
