#pragma once
// Linux 데스크톱 도구 실행 도우미 (Dialog · Clipboard · Integration). 셸을 쓰지 않고 실행 파일 + 인자로 띄운다.

#include <cstdlib>
#include <initializer_list>
#include <string>
#include <vector>

#include <platformoryta/process/Process.hpp>

#include "internal/Backend.hpp"
#include "internal/Text.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::linux_desktop {

inline bool hasWayland() noexcept {
    const char* w = std::getenv("WAYLAND_DISPLAY");
    return w != nullptr && w[0] != '\0';
}
inline bool hasX11() noexcept {
    const char* d = std::getenv("DISPLAY");
    return d != nullptr && d[0] != '\0';
}
inline bool hasDisplay() noexcept {
    return hasWayland() || hasX11();
}

// PATH 에서 첫 번째로 찾은 도구
inline std::optional<std::filesystem::path> findTool(std::initializer_list<std::string_view> names) {
    for (auto n : names) {
        if (auto p = process::findExecutable(n)) {
            return *p;
        }
    }
    return std::nullopt;
}

inline std::unexpected<PlatformError> noDisplay(std::string_view what) {
    return makeError(PlatformErrorCode::Unavailable,
                     std::string(what) + " needs a graphical session (neither WAYLAND_DISPLAY nor DISPLAY is set)");
}

inline std::unexpected<PlatformError> noTool(std::string_view what, std::string_view tools) {
    return makeError(PlatformErrorCode::Unavailable, std::string(what) + " needs one of these programs on PATH: " + std::string(tools));
}

// 실행하고 끝날 때까지 기다린다
inline Result<process::ProcessResult> runTool(const std::filesystem::path& exe, const std::vector<std::string>& args,
                                              std::optional<std::string> input = std::nullopt,
                                              std::optional<std::chrono::milliseconds> timeout = std::nullopt,
                                              usize maxOutput = process::kDefaultMaxOutputBytes, bool captureOutput = true) {
    process::ProcessBuilder b(exe);
    if (!captureOutput) {
        // 백그라운드로 남아 선택을 지키는 도구 (xclip · wl-copy) 는 표준 출력을 물려받은 채 살아 있어 EOF 가 오지 않는다
        b.standardOutput(process::StreamMode::Null).standardError(process::StreamMode::Null);
    }
    b.args(std::span<const std::string>(args));
    if (input) {
        b.input(std::move(*input));
    } else {
        b.standardInput(process::StreamMode::Null);
    }
    if (timeout) {
        b.timeout(*timeout);
    }
    b.maxOutputBytes(maxOutput);
    return b.run();
}

// 실행만 하고 기다리지 않는다 (파일 열기 · 터미널 — 프로그램이 오래 산다). 출력은 버린다
inline Result<void> launchDetached(const std::filesystem::path& exe, const std::vector<std::string>& args,
                                   const std::filesystem::path& cwd = {}) {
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
    p->detach();
    return {};
}

} // namespace platformoryta::detail::linux_desktop
