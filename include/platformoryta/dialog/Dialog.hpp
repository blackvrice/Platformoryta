#pragma once
// 네이티브 다이얼로그 (Native Dialog 모듈 — 선택, PLATFORMORYTA_ENABLE_DIALOG). docs/API.md "dialog"
//
//   using namespace platformoryta::dialog;
//   auto file = openFile({.title = "이미지 열기", .filters = {{"Images", {"png", "jpg"}}}});
//   if (!file) { /* 오류: Unavailable (headless) · Unsupported (빌드에서 뺌) */ }
//   else if (!*file) { /* 사용자가 취소 */ }
//   else use(**file);
//
// Backend: Windows IFileOpenDialog · IFileSaveDialog (COM) · MessageBoxW, macOS NSOpenPanel · NSSavePanel · NSAlert,
//          Linux zenity → kdialog (설치되어 있고 표시 서버가 있을 때, 셸 없이 실행). XDG Desktop Portal (D-Bus) Backend 는 [계획]
//          — D-Bus 클라이언트 의존을 넣지 않기 위해 v0.1.0 에서는 GTK/KDE 도구를 쓴다 (zenity 는 샌드박스 안에서 포털을 쓴다).
// 취소는 오류가 아니다: 파일 다이얼로그는 std::nullopt (여러 파일은 빈 목록), 메시지는 MessageResponse::Cancel/No.
// headless (표시 서버 없음 · Windows 서비스 세션 · macOS 로그인 창 없음) 는 Unavailable.
// 스레드: 다이얼로그는 호출한 스레드를 막는다 (모달). Windows 는 호출 스레드가 MTA 면 내부 STA 스레드에서 띄운다.
//         macOS 는 AppKit 규칙상 주 스레드에서 불러야 한다 (아니면 InvalidArgument). 동시에 여러 다이얼로그를 띄우지 않는다.

#include <filesystem>
#include <optional>
#include <string_view>
#include <string>
#include <vector>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::dialog {

// HWND · NSWindow* · X11 Window (정수를 포인터로). Linux 도구 Backend 는 X11 창 ID 만 쓴다 (--attach)
struct NativeWindowHandle {
    void* value = nullptr;
};

struct FileFilter {
    std::string name;                   // "Images"
    std::vector<std::string> extensions; // "png" · "jpg" (점 · 별표 없이). 비면 모든 파일
};

struct FileDialogOptions {
    std::string title;
    std::filesystem::path initialDirectory;
    std::string defaultFileName;        // Save 의 기본 이름
    std::vector<FileFilter> filters;
    NativeWindowHandle parent;
    bool confirmOverwrite = true;       // Save: 이미 있는 파일을 고르면 덮어쓰기 확인
};

enum class MessageLevel : u8 { Info, Warning, Error, Question };
enum class MessageButtons : u8 { Ok, OkCancel, YesNo, YesNoCancel };
enum class MessageResponse : u8 { Ok, Cancel, Yes, No };

struct MessageDialogOptions {
    std::string title;
    std::string message;
    MessageLevel level = MessageLevel::Info;
    MessageButtons buttons = MessageButtons::Ok;
    NativeWindowHandle parent;
};

// 지금 다이얼로그를 띄울 수 있는가: 성공 / Unavailable / Unsupported
[[nodiscard]] PLATFORMORYTA_API Result<void> availability();

[[nodiscard]] PLATFORMORYTA_API Result<std::optional<std::filesystem::path>> openFile(const FileDialogOptions& options = {});
// 빈 목록 = 취소
[[nodiscard]] PLATFORMORYTA_API Result<std::vector<std::filesystem::path>> openFiles(const FileDialogOptions& options = {});
[[nodiscard]] PLATFORMORYTA_API Result<std::optional<std::filesystem::path>> saveFile(const FileDialogOptions& options = {});
[[nodiscard]] PLATFORMORYTA_API Result<std::optional<std::filesystem::path>> selectDirectory(const FileDialogOptions& options = {});

[[nodiscard]] PLATFORMORYTA_API Result<MessageResponse> showMessage(const MessageDialogOptions& options);
// 예/아니요 확인. 예 → true
[[nodiscard]] PLATFORMORYTA_API Result<bool> confirm(std::string_view title, std::string_view message,
                                                     NativeWindowHandle parent = {});

} // namespace platformoryta::dialog
