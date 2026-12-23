// macOS Backend — 시스템 연동 (/usr/bin/open · osascript). 셸 없이 실행 파일 + 인자로 실행한다.

#include <sys/stat.h>
#include <unistd.h>

#include <platformoryta/process/Process.hpp>

#include "MacCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

namespace stdfs = std::filesystem;

namespace {

bool graphicalSession() {
    struct stat console{};
    return ::stat("/dev/console", &console) == 0 && console.st_uid == ::getuid() && ::getenv("SSH_CONNECTION") == nullptr;
}

Result<void> run(const char* exe, std::vector<std::string> args) {
    process::ProcessBuilder b{stdfs::path(exe)};
    b.args(std::span<const std::string>(args));
    b.standardInput(process::StreamMode::Null).timeout(std::chrono::milliseconds(15000));
    auto r = b.run();
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    if (r->timedOut) {
        return makeError(PlatformErrorCode::Timeout, "launcher did not finish", exe);
    }
    if (r->status.reason != process::ProcessExitStatus::Reason::Exited || r->status.code != 0) {
        return makeError(PlatformErrorCode::UnknownError,
                         "launcher failed (exit " + std::to_string(r->status.code) + "): " + std::string(trim(r->standardError)), exe);
    }
    return {};
}

bool looksExecutable(const stdfs::path& file) {
    struct stat st{};
    if (::stat(file.c_str(), &st) == 0 && S_ISREG(st.st_mode) && (st.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) != 0) {
        return true;
    }
    const std::string ext = toLower(pathToUtf8(file.extension()));
    return ext == ".app" || ext == ".command" || ext == ".tool" || ext == ".pkg" || ext == ".mpkg" || ext == ".terminal" ||
           ext == ".workflow" || ext == ".scpt" || ext == ".applescript" || ext == ".sh" || ext == ".jar" || ext == ".prefpane";
}

} // namespace

Result<void> integrationAvailability() {
    if (!graphicalSession()) {
        return makeError(PlatformErrorCode::Unavailable, "no Aqua (window server) session for this user — SSH or background daemon");
    }
    return {};
}

Result<void> openUrl(std::string_view url) {
    if (auto a = integrationAvailability(); !a) return a;
    return run("/usr/bin/open", {std::string(url)});
}

Result<void> openFile(const std::filesystem::path& file, bool allowExecutable) {
    if (!allowExecutable && looksExecutable(file)) {
        return makeError(PlatformErrorCode::PermissionDenied,
                         "refusing to open an executable file type without OpenFileOptions::allowExecutable", pathToUtf8(file));
    }
    if (auto a = integrationAvailability(); !a) return a;
    return run("/usr/bin/open", {"--", pathToUtf8(file)});
}

Result<void> openDirectory(const std::filesystem::path& directory) {
    if (auto a = integrationAvailability(); !a) return a;
    return run("/usr/bin/open", {"--", pathToUtf8(directory)});
}

Result<void> revealInFileManager(const std::filesystem::path& item) {
    if (auto a = integrationAvailability(); !a) return a;
    return run("/usr/bin/open", {"-R", "--", pathToUtf8(item)});
}

Result<void> openTerminal(const std::filesystem::path& workingDirectory) {
    if (auto a = integrationAvailability(); !a) return a;
    return run("/usr/bin/open", {"-a", "Terminal", "--", pathToUtf8(workingDirectory)});
}

Result<void> showNotification(const integration::Notification& n) {
    if (auto a = integrationAvailability(); !a) return a;
    // 문자열은 argv 로 넘긴다 — AppleScript 소스에 끼워 넣지 않으므로 이스케이프 문제가 없다
    return run("/usr/bin/osascript", {"-e", "on run argv", "-e",
                                      "display notification (item 2 of argv) with title (item 1 of argv)", "-e", "end run",
                                      n.title, n.body});
}

} // namespace platformoryta::detail::backend
