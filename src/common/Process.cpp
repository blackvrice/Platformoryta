// Process Management 모듈 — 공통 부분: ProcessBuilder 검증 · 실행 파일 찾기 · 환경 병합 · Windows 인자 따옴표 · CPU 사용률.
// 자식 만들기 · 대기 · 파이프는 Backend (Process::Impl).

#include <algorithm>
#include <chrono>

#include <platformoryta/process/Process.hpp>
#include <platformoryta/thread/Thread.hpp>

#include "internal/Backend.hpp"
#include "internal/Text.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::process {

namespace be = detail::backend;
namespace stdfs = std::filesystem;

namespace {

bool nameEquals(std::string_view a, std::string_view b) {
#if defined(_WIN32)
    return detail::iequals(a, b); // Windows 환경 변수 이름은 대소문자를 구별하지 않는다
#else
    return a == b;
#endif
}

bool hasDirectoryPart(const stdfs::path& p) {
    return p.has_parent_path() || p.is_absolute();
}

bool isBatchFile(const stdfs::path& p) {
#if defined(_WIN32)
    const std::string ext = detail::toLower(detail::pathToUtf8(p.extension()));
    return ext == ".bat" || ext == ".cmd";
#else
    (void)p;
    return false;
#endif
}

} // namespace

ProcessBuilder::ProcessBuilder(stdfs::path executable) : m_executable(std::move(executable)) {}

Result<stdfs::path> findExecutable(std::string_view name) {
    if (name.empty() || name.find('\0') != std::string_view::npos) {
        return makeError(PlatformErrorCode::InvalidArgument, "empty executable name");
    }
    const stdfs::path p = detail::pathFromUtf8(name);
    const std::vector<std::string> exts = be::executableExtensions();
    auto tryCandidate = [&](const stdfs::path& base) -> std::optional<stdfs::path> {
        if (be::isExecutableFile(base)) {
            return base;
        }
        const std::string baseExt = detail::toLower(detail::pathToUtf8(base.extension()));
        const bool knownExt = std::find(exts.begin(), exts.end(), baseExt) != exts.end();
        if (!knownExt) { // Windows: 확장자가 PATHEXT 에 없으면 PATHEXT 를 차례로 붙여 본다
            for (const auto& ext : exts) {
                stdfs::path c = base;
                c += detail::pathFromUtf8(ext);
                if (be::isExecutableFile(c)) {
                    return c;
                }
            }
        }
        return std::nullopt;
    };
    if (hasDirectoryPart(p)) {
        if (auto c = tryCandidate(p)) {
            std::error_code ec;
            auto abs = stdfs::absolute(*c, ec);
            return ec ? *c : abs;
        }
        return makeError(PlatformErrorCode::NotFound, "executable not found", std::string(name));
    }
    const auto pathVar = be::getVariable("PATH");
    if (!pathVar || pathVar->empty()) {
        return makeError(PlatformErrorCode::NotFound, "executable not found (PATH is empty)", std::string(name));
    }
    const char sep = be::pathListSeparator().front();
    for (std::string_view dir : detail::split(*pathVar, sep)) {
        dir = detail::trim(dir);
        if (dir.size() >= 2 && dir.front() == '"' && dir.back() == '"') {
            dir = dir.substr(1, dir.size() - 2);
        }
        if (dir.empty() || dir == ".") {
            continue; // 현재 폴더는 찾지 않는다 (보안)
        }
        const stdfs::path d = detail::pathFromUtf8(dir);
        if (!d.is_absolute()) {
            continue; // 상대 PATH 항목은 현재 폴더에 따라 바뀐다 — 무시
        }
        if (auto c = tryCandidate(d / p)) {
            return *c;
        }
    }
    return makeError(PlatformErrorCode::NotFound, "executable not found in PATH", std::string(name));
}

Result<Process> ProcessBuilder::spawn() const {
    if (m_executable.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "executable is empty");
    }
    for (const auto& a : m_args) {
        if (a.find('\0') != std::string::npos) {
            return makeError(PlatformErrorCode::InvalidArgument, "argument contains NUL");
        }
    }
    auto exe = findExecutable(detail::pathToUtf8(m_executable));
    if (!exe) {
        return std::unexpected(std::move(exe).error());
    }
    if (isBatchFile(*exe)) {
        return makeError(PlatformErrorCode::InvalidArgument,
                         "batch files are run by cmd.exe, which re-parses arguments; run cmd.exe /c explicitly",
                         detail::pathToUtf8(*exe));
    }
    if (!m_cwd.empty()) {
        std::error_code ec;
        if (!stdfs::is_directory(m_cwd, ec)) {
            return makeError(PlatformErrorCode::NotFound, "working directory does not exist", detail::pathToUtf8(m_cwd));
        }
    }

    be::SpawnRequest req;
    req.executable = std::move(*exe);
    req.arguments = m_args;
    req.workingDirectory = m_cwd;
    req.stdinMode = m_stdin;
    req.stdoutMode = m_stdout.value_or(StreamMode::Inherit);
    req.stderrMode = m_stderr.value_or(StreamMode::Inherit);
    req.mergeErrorIntoOutput = m_merge;
    req.maxOutputBytes = m_maxOutput;
    req.priority = m_priority;
    req.affinity = m_affinity;
    req.hideConsoleWindow = m_hideWindow;
    if (m_merge && req.stdoutMode != StreamMode::Pipe) {
        return makeError(PlatformErrorCode::InvalidArgument, "mergeErrorIntoOutput needs standardOutput(Pipe)");
    }

    if (m_clearEnv || !m_envChanges.empty()) {
        std::vector<std::pair<std::string, std::string>> env;
        if (!m_clearEnv) {
            auto current = be::listVariables();
            if (!current) {
                return std::unexpected(std::move(current).error());
            }
            for (auto& v : *current) {
                env.emplace_back(std::move(v.name), std::move(v.value));
            }
        }
        for (const auto& [name, value] : m_envChanges) {
            if (!detail::validEnvironmentName(name) || (value && value->find('\0') != std::string::npos)) {
                return makeError(PlatformErrorCode::InvalidArgument, "invalid environment variable", name);
            }
            auto it = std::find_if(env.begin(), env.end(), [&](const auto& e) { return nameEquals(e.first, name); });
            if (value) {
                if (it != env.end()) {
                    it->second = *value;
                } else {
                    env.emplace_back(name, *value);
                }
            } else if (it != env.end()) {
                env.erase(it);
            }
        }
        req.environment = std::move(env);
    }
    return be::spawnProcess(req);
}

Result<ProcessResult> ProcessBuilder::run() const {
    ProcessBuilder copy = *this;
    if (!copy.m_stdout) {
        copy.m_stdout = StreamMode::Pipe;
    }
    if (!copy.m_stderr) {
        copy.m_stderr = StreamMode::Pipe;
    }
    const bool sendInput = copy.m_stdin == StreamMode::Pipe;
    auto child = copy.spawn();
    if (!child) {
        return std::unexpected(std::move(child).error());
    }
    if (sendInput) {
        if (!copy.m_input.empty()) {
            // 자식이 입력을 읽지 않고 끝나면 broken pipe — 결과는 종료 상태로 판단하므로 무시한다
            (void)child->writeInput(copy.m_input);
        }
        child->closeInput();
    }
    return child->collect(copy.m_timeout);
}

ProcessId currentProcessId() noexcept {
    return be::currentProcessId();
}

Result<ProcessInfo> currentProcessInfo() {
    return be::currentProcessInfo();
}

Result<ProcessPriority> currentProcessPriority() {
    return be::currentProcessPriority();
}

Result<void> setCurrentProcessPriority(ProcessPriority priority) {
    return be::setCurrentProcessPriority(priority);
}

Result<u64> currentProcessAffinity() {
    return be::currentProcessAffinity();
}

Result<void> setCurrentProcessAffinity(u64 cpuMask) {
    if (cpuMask == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "affinity mask is empty");
    }
    return be::setCurrentProcessAffinity(cpuMask);
}

Result<ProcessMemoryUsage> currentProcessMemory() {
    return be::processMemory(0);
}

Result<ProcessCpuTimes> currentProcessCpuTimes() {
    return be::processCpuTimes(0);
}

Result<ProcessMemoryUsage> processMemory(ProcessId pid) {
    if (pid == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "pid 0");
    }
    return be::processMemory(pid == currentProcessId() ? 0 : pid);
}

Result<ProcessCpuTimes> processCpuTimes(ProcessId pid) {
    if (pid == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "pid 0");
    }
    return be::processCpuTimes(pid == currentProcessId() ? 0 : pid);
}

Result<f64> CpuUsageMeter::sample() {
    auto t = be::processCpuTimes(m_pid == currentProcessId() ? 0 : m_pid);
    if (!t) {
        return std::unexpected(std::move(t).error());
    }
    const auto now = std::chrono::steady_clock::now();
    const auto cpu = t->user + t->kernel;
    f64 usage = 0.0;
    if (m_hasPrevious) {
        const auto wall = std::chrono::duration_cast<std::chrono::nanoseconds>(now - m_prevWall);
        const f64 cores = static_cast<f64>(thread::hardwareConcurrency());
        if (wall.count() > 0) {
            usage = 100.0 * static_cast<f64>((cpu - m_prevCpu).count()) / (static_cast<f64>(wall.count()) * cores);
            usage = std::clamp(usage, 0.0, 100.0);
        }
    }
    m_prevCpu = cpu;
    m_prevWall = now;
    m_hasPrevious = true;
    return usage;
}

std::string_view processPriorityName(ProcessPriority p) noexcept {
    switch (p) {
    case ProcessPriority::Idle: return "idle";
    case ProcessPriority::BelowNormal: return "below-normal";
    case ProcessPriority::Normal: return "normal";
    case ProcessPriority::AboveNormal: return "above-normal";
    case ProcessPriority::High: return "high";
    case ProcessPriority::Realtime: return "realtime";
    }
    return "normal";
}

// CommandLineToArgvW / MSVC CRT 규칙: 공백 · 탭 · 따옴표가 없고 비어 있지 않으면 그대로. 아니면 따옴표로 감싸고,
// 따옴표 앞의 역슬래시는 2n+1 개로, 끝 따옴표 앞의 역슬래시는 2n 개로 늘린다.
std::string quoteWindowsArgument(std::string_view arg) {
    if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string_view::npos) {
        return std::string(arg);
    }
    std::string out;
    out.reserve(arg.size() + 2);
    out.push_back('"');
    for (usize i = 0;; ++i) {
        usize backslashes = 0;
        while (i < arg.size() && arg[i] == '\\') {
            ++i;
            ++backslashes;
        }
        if (i == arg.size()) {
            out.append(backslashes * 2, '\\');
            break;
        }
        if (arg[i] == '"') {
            out.append(backslashes * 2 + 1, '\\');
            out.push_back('"');
        } else {
            out.append(backslashes, '\\');
            out.push_back(arg[i]);
        }
    }
    out.push_back('"');
    return out;
}

} // namespace platformoryta::process
