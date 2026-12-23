// Linux Backend — 시스템 연동 (xdg-open → gio · FileManager1 D-Bus (gdbus) · 터미널 후보 · notify-send → gdbus Notifications).
// 모두 셸 없이 실행 파일 + 인자로 실행한다.

#include <sys/stat.h>

#include "../posix/PosixCommon.hpp"
#include "DesktopTools.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

namespace ld = detail::linux_desktop;
namespace stdfs = std::filesystem;

namespace {

struct Opener {
    stdfs::path exe;
    std::vector<std::string> prefix; // gio 는 "open" 하위 명령
};

Result<Opener> opener() {
    if (!ld::hasDisplay()) {
        return ld::noDisplay("system integration");
    }
    if (auto x = ld::findTool({"xdg-open"})) {
        return Opener{*x, {}};
    }
    if (auto g = ld::findTool({"gio"})) {
        return Opener{*g, {"open"}};
    }
    return ld::noTool("system integration", "xdg-open (xdg-utils), gio");
}

// 띄운 뒤 잠시 기다린다: 빨리 실패하면 (종료 코드 != 0) 오류로 돌려주고, 계속 돌면 (응용 프로그램을 직접 실행한 경우) 놓아준다
Result<void> launchAndCheck(const stdfs::path& exe, const std::vector<std::string>& args, const stdfs::path& cwd = {}) {
    process::ProcessBuilder b(exe);
    b.args(std::span<const std::string>(args));
    b.standardInput(process::StreamMode::Null).standardOutput(process::StreamMode::Null).standardError(process::StreamMode::Null);
    if (!cwd.empty()) {
        b.workingDirectory(cwd);
    }
    auto p = b.spawn();
    if (!p) {
        return std::unexpected(std::move(p).error());
    }
    auto st = p->waitFor(std::chrono::milliseconds(3000));
    if (!st) {
        return std::unexpected(std::move(st).error());
    }
    const auto& status = *st;
    if (!status) {
        p->detach();
        return {};
    }
    if (status->reason == process::ProcessExitStatus::Reason::Exited && status->code == 0) {
        return {};
    }
    // xdg-open: 1 문법 · 2 파일 없음 · 3 도구 없음 · 4 실행 실패
    const int code = status->code;
    const PlatformErrorCode c = code == 2 ? PlatformErrorCode::NotFound
                                : code == 3 ? PlatformErrorCode::Unavailable
                                : code == 1 ? PlatformErrorCode::InvalidArgument
                                            : PlatformErrorCode::UnknownError;
    return makeError(c, "launcher failed (exit " + std::to_string(code) + ")", pathToUtf8(exe));
}

Result<void> openWith(std::string target) {
    auto o = opener();
    if (!o) {
        return std::unexpected(std::move(o).error());
    }
    std::vector<std::string> args = o->prefix;
    args.push_back(std::move(target));
    return launchAndCheck(o->exe, args);
}

// RFC 3986 비예약 문자 외에는 모두 퍼센트 인코딩 (GVariant 문자열 안에 따옴표 · 역슬래시가 들어가지 않는다)
std::string fileUri(const stdfs::path& p) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out = "file://";
    for (const char ch : p.native()) {
        const auto c = static_cast<unsigned char>(ch);
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' ||
            c == '~' || c == '/') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

// GVariant 텍스트 문자열 리터럴 ('…', 역슬래시 이스케이프)
std::string gvariantString(std::string_view s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\\' || c == '\'') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    out.push_back('\'');
    return out;
}

bool looksExecutable(const stdfs::path& file) {
    struct stat st{};
    if (::stat(file.c_str(), &st) == 0 && S_ISREG(st.st_mode) && (st.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) != 0) {
        return true;
    }
    const std::string ext = toLower(pathToUtf8(file.extension()));
    return ext == ".desktop" || ext == ".sh" || ext == ".run" || ext == ".appimage" || ext == ".bin" || ext == ".jar" ||
           ext == ".py" || ext == ".pl" || ext == ".exe";
}

} // namespace

Result<void> integrationAvailability() {
    auto o = opener();
    if (!o) {
        return std::unexpected(std::move(o).error());
    }
    return {};
}

Result<void> openUrl(std::string_view url) {
    return openWith(std::string(url));
}

Result<void> openFile(const std::filesystem::path& file, bool allowExecutable) {
    // 가용성보다 먼저: 표시 서버가 없어도 위험한 형식은 같은 이유로 거부한다
    if (!allowExecutable && looksExecutable(file)) {
        return makeError(PlatformErrorCode::PermissionDenied,
                         "refusing to open an executable file type without OpenFileOptions::allowExecutable", pathToUtf8(file));
    }
    return openWith(pathToUtf8(file));
}

Result<void> openDirectory(const std::filesystem::path& directory) {
    return openWith(pathToUtf8(directory));
}

Result<void> revealInFileManager(const std::filesystem::path& item) {
    auto o = opener();
    if (!o) {
        return std::unexpected(std::move(o).error());
    }
    if (auto gdbus = ld::findTool({"gdbus"})) {
        const std::vector<std::string> args = {"call", "--session", "--dest", "org.freedesktop.FileManager1",
                                               "--object-path", "/org/freedesktop/FileManager1",
                                               "--method", "org.freedesktop.FileManager1.ShowItems",
                                               "[" + gvariantString(fileUri(item)) + "]", "''"};
        auto r = ld::runTool(*gdbus, args, std::nullopt, std::chrono::milliseconds(5000));
        if (r && !r->timedOut && r->status.reason == process::ProcessExitStatus::Reason::Exited && r->status.code == 0) {
            return {};
        }
    }
    return openWith(pathToUtf8(item.parent_path())); // FileManager1 이 없다: 상위 폴더만 연다 (헤더에 문서화)
}

Result<void> openTerminal(const std::filesystem::path& workingDirectory) {
    if (!ld::hasDisplay()) {
        return ld::noDisplay("opening a terminal");
    }
    std::optional<stdfs::path> term;
    if (const char* t = std::getenv("TERMINAL"); t != nullptr && t[0] != '\0') {
        if (auto p = process::findExecutable(t)) {
            term = *p;
        }
    }
    if (!term) {
        term = ld::findTool({"x-terminal-emulator", "gnome-terminal", "konsole", "xfce4-terminal", "kitty", "alacritty", "foot", "xterm"});
    }
    if (!term) {
        return ld::noTool("opening a terminal", "$TERMINAL, x-terminal-emulator, gnome-terminal, konsole, xfce4-terminal, xterm");
    }
    return ld::launchDetached(*term, {}, workingDirectory);
}

Result<void> showNotification(const integration::Notification& n) {
    if (!ld::hasDisplay() && std::getenv("DBUS_SESSION_BUS_ADDRESS") == nullptr) {
        return ld::noDisplay("desktop notifications");
    }
    const std::string app = n.applicationName.empty()
                                ? pathToUtf8(process::currentProcessInfo().transform([](const process::ProcessInfo& i) { return i.executable.filename(); }).value_or("application"))
                                : n.applicationName;
    std::optional<process::ProcessResult> last;
    if (auto ns = ld::findTool({"notify-send"})) {
        // "--" 뒤는 옵션으로 해석하지 않는다 (제목이 '-' 로 시작해도)
        auto r = ld::runTool(*ns, {"--app-name=" + app, "--", n.title, n.body}, std::nullopt, std::chrono::milliseconds(10000));
        if (!r) {
            return std::unexpected(std::move(r).error());
        }
        if (r->status.reason == process::ProcessExitStatus::Reason::Exited && r->status.code == 0 && !r->timedOut) {
            return {};
        }
        last = std::move(*r);
    }
    if (auto gdbus = ld::findTool({"gdbus"})) {
        const std::vector<std::string> args = {"call", "--session", "--dest", "org.freedesktop.Notifications",
                                               "--object-path", "/org/freedesktop/Notifications",
                                               "--method", "org.freedesktop.Notifications.Notify",
                                               gvariantString(app), "0", "''", gvariantString(n.title), gvariantString(n.body),
                                               "[]", "{}", "-1"};
        auto r = ld::runTool(*gdbus, args, std::nullopt, std::chrono::milliseconds(10000));
        if (!r) {
            return std::unexpected(std::move(r).error());
        }
        if (r->status.reason == process::ProcessExitStatus::Reason::Exited && r->status.code == 0 && !r->timedOut) {
            return {};
        }
        last = std::move(*r);
    }
    if (!last) {
        return ld::noTool("desktop notifications", "notify-send (libnotify), gdbus");
    }
    return makeError(PlatformErrorCode::Unavailable,
                     "no notification service answered on the session bus: " + std::string(trim(last->standardError)));
}

} // namespace platformoryta::detail::backend
