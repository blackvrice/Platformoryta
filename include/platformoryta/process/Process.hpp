#pragma once
// 프로세스 관리 (Process Management 모듈). docs/API.md "process", docs/SecurityConsiderations.md
//
//   using namespace platformoryta::process;
//   auto r = ProcessBuilder("git").args({"status", "--short"}).workingDirectory(repo)
//                .timeout(std::chrono::seconds(10)).run();
//   if (r && r->status.success()) std::print("{}", r->standardOutput);
//
//   auto child = ProcessBuilder(exe).standardInput(StreamMode::Pipe).standardOutput(StreamMode::Pipe).spawn();
//   child->writeInput("hello\n"); child->closeInput();
//   auto done = child->collect(std::chrono::seconds(5));  // 종료 대기 + 남은 출력
//
// 셸을 쓰지 않는다: 실행 파일과 인자를 따로 넘긴다 (인자가 셸 문법으로 해석되지 않는다).
//   Windows: 인자를 CommandLineToArgvW 규칙으로 따옴표 처리, lpApplicationName 에 찾은 전체 경로를 넣는다 (현재 폴더 검색 없음).
//            .bat/.cmd 는 cmd.exe 를 거쳐 인자가 다시 해석되므로 거부한다 (InvalidArgument) — 필요하면 cmd.exe 를 명시적으로 실행한다.
//   POSIX:   posix_spawn. 실행 파일 이름에 '/' 가 없으면 PATH 에서 찾는다 (현재 폴더 "." 항목은 무시).
// 교착 방지: 파이프마다 읽기 스레드가 출력을 비우고, 표준 입력 쓰기는 호출한 스레드에서 한다 → 자식이 출력 버퍼가 차서 멈추지 않는다.
// 출력 상한: maxOutputBytes (스트림마다) 를 넘는 출력은 읽어서 버린다 (outputTruncated = true) — 자식은 막히지 않는다.
// Timeout: run · collect 는 시간이 지나면 자식을 강제 종료하고 timedOut = true 로 돌려준다 (오류가 아니다).
//
// 소유권: Process 는 자식 핸들 (Windows HANDLE · POSIX pid) 과 파이프를 소유하는 이동 전용 RAII 타입이다.
// 소멸자: 아직 실행 중이면 강제 종료하고 기다린다 (좀비 · 고아를 남기지 않는다). detach() 하면 그대로 둔다.
// 스레드 안전: ProcessBuilder 는 값 타입. Process 객체 하나를 여러 스레드가 동시에 쓰지 않는다 (서로 다른 객체는 자유).

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::process {

using ProcessId = u64;

// Windows 프로세스 HANDLE (정수로) · POSIX pid. 소유하지 않는 보기
struct ProcessHandle {
    std::intptr_t value = 0;
    friend constexpr bool operator==(const ProcessHandle&, const ProcessHandle&) = default;
};

// Windows 우선순위 클래스 / POSIX nice (Idle 19, BelowNormal 10, Normal 0, AboveNormal -5, High -10, Realtime -20).
// 음수 nice (AboveNormal 이상) 는 POSIX 에서 보통 권한이 필요하다 (PermissionDenied). Realtime 은 Windows 에서도 관리자 권한이 필요하다.
enum class ProcessPriority : u8 { Idle, BelowNormal, Normal, AboveNormal, High, Realtime };

struct ProcessExitStatus {
    enum class Reason : u8 { Exited, Signaled };
    Reason reason = Reason::Exited;
    i32 code = 0; // Exited: 종료 코드, Signaled: 신호 번호 (POSIX)

    [[nodiscard]] constexpr bool success() const noexcept { return reason == Reason::Exited && code == 0; }
    friend constexpr bool operator==(const ProcessExitStatus&, const ProcessExitStatus&) = default;
};

struct ProcessResult {
    ProcessExitStatus status;
    std::string standardOutput;
    std::string standardError;       // mergeErrorIntoOutput 이면 비어 있다
    bool timedOut = false;           // 시간 초과로 강제 종료됨
    bool outputTruncated = false;    // maxOutputBytes 를 넘어 일부를 버렸다
    std::chrono::nanoseconds elapsed{0};
};

enum class StreamMode : u8 {
    Inherit, // 부모의 표준 스트림을 그대로
    Null,    // NUL · /dev/null
    Pipe,    // 표준 입력: writeInput 으로 보낸다. 출력: 모은다
};

inline constexpr usize kDefaultMaxOutputBytes = usize{16} << 20; // 16 MiB / 스트림

struct ProcessMemoryUsage {
    u64 residentBytes = 0;     // working set · RSS
    u64 peakResidentBytes = 0; // 0 = 알 수 없음
    u64 privateBytes = 0;      // 커밋된 전용 메모리 (Windows PrivateUsage · Linux RssAnon+VmSwap · macOS phys_footprint). 0 = 알 수 없음
};

struct ProcessCpuTimes {
    std::chrono::nanoseconds user{0};
    std::chrono::nanoseconds kernel{0};
};

class Process;

class ProcessBuilder {
public:
    // 실행 파일 경로 또는 이름 (이름이면 PATH 에서 찾는다)
    PLATFORMORYTA_API explicit ProcessBuilder(std::filesystem::path executable);

    ProcessBuilder& arg(std::string argument) & { m_args.push_back(std::move(argument)); return *this; }
    ProcessBuilder&& arg(std::string argument) && { return std::move(arg(std::move(argument))); }
    ProcessBuilder& args(std::initializer_list<std::string_view> list) & {
        for (auto a : list) m_args.emplace_back(a);
        return *this;
    }
    ProcessBuilder&& args(std::initializer_list<std::string_view> list) && { return std::move(args(list)); }
    ProcessBuilder& args(std::span<const std::string> list) & {
        m_args.insert(m_args.end(), list.begin(), list.end());
        return *this;
    }
    ProcessBuilder&& args(std::span<const std::string> list) && { return std::move(args(list)); }

    // 환경: 기본은 부모 환경을 물려받고 setEnvironment/removeEnvironment 를 적용한다. clearEnvironment 는 빈 환경에서 시작
    ProcessBuilder& setEnvironment(std::string name, std::string value) & {
        m_envChanges.emplace_back(std::move(name), std::optional<std::string>(std::move(value)));
        return *this;
    }
    ProcessBuilder&& setEnvironment(std::string name, std::string value) && {
        return std::move(setEnvironment(std::move(name), std::move(value)));
    }
    ProcessBuilder& removeEnvironment(std::string name) & {
        m_envChanges.emplace_back(std::move(name), std::nullopt);
        return *this;
    }
    ProcessBuilder&& removeEnvironment(std::string name) && { return std::move(removeEnvironment(std::move(name))); }
    ProcessBuilder& clearEnvironment() & { m_clearEnv = true; m_envChanges.clear(); return *this; }
    ProcessBuilder&& clearEnvironment() && { return std::move(clearEnvironment()); }

    ProcessBuilder& workingDirectory(std::filesystem::path dir) & { m_cwd = std::move(dir); return *this; }
    ProcessBuilder&& workingDirectory(std::filesystem::path dir) && { return std::move(workingDirectory(std::move(dir))); }

    ProcessBuilder& standardInput(StreamMode mode) & { m_stdin = mode; return *this; }
    ProcessBuilder&& standardInput(StreamMode mode) && { return std::move(standardInput(mode)); }
    // run() 이 표준 입력으로 보낼 데이터 (standardInput 을 Pipe 로 바꾼다)
    ProcessBuilder& input(std::string data) & { m_stdin = StreamMode::Pipe; m_input = std::move(data); return *this; }
    ProcessBuilder&& input(std::string data) && { return std::move(input(std::move(data))); }
    ProcessBuilder& standardOutput(StreamMode mode) & { m_stdout = mode; return *this; }
    ProcessBuilder&& standardOutput(StreamMode mode) && { return std::move(standardOutput(mode)); }
    ProcessBuilder& standardError(StreamMode mode) & { m_stderr = mode; return *this; }
    ProcessBuilder&& standardError(StreamMode mode) && { return std::move(standardError(mode)); }
    // stderr 를 stdout 파이프로 합친다 (standardOutput 이 Pipe 일 때)
    ProcessBuilder& mergeErrorIntoOutput(bool on = true) & { m_merge = on; return *this; }
    ProcessBuilder&& mergeErrorIntoOutput(bool on = true) && { return std::move(mergeErrorIntoOutput(on)); }

    ProcessBuilder& timeout(std::chrono::milliseconds t) & { m_timeout = t; return *this; }
    ProcessBuilder&& timeout(std::chrono::milliseconds t) && { return std::move(timeout(t)); }
    ProcessBuilder& maxOutputBytes(usize bytes) & { m_maxOutput = bytes; return *this; }
    ProcessBuilder&& maxOutputBytes(usize bytes) && { return std::move(maxOutputBytes(bytes)); }
    ProcessBuilder& priority(ProcessPriority p) & { m_priority = p; return *this; }
    ProcessBuilder&& priority(ProcessPriority p) && { return std::move(priority(p)); }
    // 시작 직후 설정 (Windows 는 일시 정지 상태로 만들어 설정한 뒤 재개 — 첫 명령부터 적용)
    ProcessBuilder& affinity(u64 cpuMask) & { m_affinity = cpuMask; return *this; }
    ProcessBuilder&& affinity(u64 cpuMask) && { return std::move(affinity(cpuMask)); }
    // Windows: 콘솔 자식에 새 콘솔 창을 만들지 않는다 (CREATE_NO_WINDOW). 기본 true. 그 밖 무시
    ProcessBuilder& hideConsoleWindow(bool on) & { m_hideWindow = on; return *this; }
    ProcessBuilder&& hideConsoleWindow(bool on) && { return std::move(hideConsoleWindow(on)); }

    // 끝날 때까지 실행하고 출력을 모은다 (standardOutput/Error 기본은 Pipe 로 바뀐다 — Inherit/Null 을 명시하면 그대로)
    [[nodiscard]] PLATFORMORYTA_API Result<ProcessResult> run() const;
    // 띄우고 바로 돌려준다
    [[nodiscard]] PLATFORMORYTA_API Result<Process> spawn() const;

    [[nodiscard]] const std::filesystem::path& executable() const noexcept { return m_executable; }
    [[nodiscard]] const std::vector<std::string>& arguments() const noexcept { return m_args; }

private:
    friend struct ProcessBuilderAccess;
    std::filesystem::path m_executable;
    std::vector<std::string> m_args;
    std::vector<std::pair<std::string, std::optional<std::string>>> m_envChanges;
    bool m_clearEnv = false;
    std::filesystem::path m_cwd;
    StreamMode m_stdin = StreamMode::Inherit;
    std::optional<StreamMode> m_stdout;
    std::optional<StreamMode> m_stderr;
    bool m_merge = false;
    std::string m_input;
    std::optional<std::chrono::milliseconds> m_timeout;
    usize m_maxOutput = kDefaultMaxOutputBytes;
    std::optional<ProcessPriority> m_priority;
    std::optional<u64> m_affinity;
    bool m_hideWindow = true;
};

class Process {
public:
    PLATFORMORYTA_API Process() noexcept;
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;
    PLATFORMORYTA_API Process(Process&& other) noexcept;
    PLATFORMORYTA_API Process& operator=(Process&& other) noexcept;
    PLATFORMORYTA_API ~Process();

    [[nodiscard]] PLATFORMORYTA_API ProcessId id() const noexcept;
    [[nodiscard]] PLATFORMORYTA_API ProcessHandle nativeHandle() const noexcept;
    [[nodiscard]] PLATFORMORYTA_API bool valid() const noexcept;

    // 끝났으면 상태, 실행 중이면 nullopt
    [[nodiscard]] PLATFORMORYTA_API Result<std::optional<ProcessExitStatus>> tryWait();
    [[nodiscard]] PLATFORMORYTA_API Result<ProcessExitStatus> wait();
    // timeout 안에 끝나면 상태, 아니면 nullopt (자식은 계속 실행)
    [[nodiscard]] PLATFORMORYTA_API Result<std::optional<ProcessExitStatus>> waitFor(std::chrono::milliseconds timeout);

    // 종료 요청: POSIX SIGTERM (자식이 정리하고 끝낼 수 있다), Windows 는 정상 종료 요청 수단이 없어 kill 과 같다 (종료 코드 1)
    [[nodiscard]] PLATFORMORYTA_API Result<void> terminate();
    // 강제 종료: POSIX SIGKILL, Windows TerminateProcess(1)
    [[nodiscard]] PLATFORMORYTA_API Result<void> kill();

    // 표준 입력 (StreamMode::Pipe). 자식이 입력을 읽지 않고 끝났으면 IOError (broken pipe)
    [[nodiscard]] PLATFORMORYTA_API Result<void> writeInput(std::string_view data);
    PLATFORMORYTA_API void closeInput() noexcept;
    // 지금까지 모인 출력을 가져간다 (비운다). 기다리지 않는다
    [[nodiscard]] PLATFORMORYTA_API std::string takeOutput();
    [[nodiscard]] PLATFORMORYTA_API std::string takeError();
    // 종료를 기다리고 (timeout 이 지나면 강제 종료) 남은 출력을 모두 모은다
    [[nodiscard]] PLATFORMORYTA_API Result<ProcessResult> collect(
        std::optional<std::chrono::milliseconds> timeout = std::nullopt);

    [[nodiscard]] PLATFORMORYTA_API Result<void> setPriority(ProcessPriority priority);
    [[nodiscard]] PLATFORMORYTA_API Result<void> setAffinity(u64 cpuMask);
    [[nodiscard]] PLATFORMORYTA_API Result<ProcessMemoryUsage> memoryUsage() const;
    [[nodiscard]] PLATFORMORYTA_API Result<ProcessCpuTimes> cpuTimes() const;

    // 소유를 포기한다: 소멸자가 종료 · 대기하지 않는다. 파이프는 닫힌다 (POSIX 는 끝난 자식을 거두는 스레드를 남긴다)
    PLATFORMORYTA_API void detach() noexcept;

    struct Impl;
    PLATFORMORYTA_API explicit Process(std::unique_ptr<Impl> impl) noexcept;

private:
    std::unique_ptr<Impl> m_impl;
};

struct ProcessInfo {
    ProcessId id = 0;
    ProcessId parentId = 0;            // 0 = 알 수 없음
    std::filesystem::path executable;  // 실행 파일 전체 경로
    std::string name;                  // 실행 파일 이름
    std::vector<std::string> arguments; // 현재 프로세스만 (UTF-8, 0 번 = 실행 파일)
};

[[nodiscard]] PLATFORMORYTA_API ProcessId currentProcessId() noexcept;
[[nodiscard]] PLATFORMORYTA_API Result<ProcessInfo> currentProcessInfo();
[[nodiscard]] PLATFORMORYTA_API Result<ProcessPriority> currentProcessPriority();
[[nodiscard]] PLATFORMORYTA_API Result<void> setCurrentProcessPriority(ProcessPriority priority);
// macOS 는 프로세스 affinity 가 없다 (Unsupported)
[[nodiscard]] PLATFORMORYTA_API Result<u64> currentProcessAffinity();
[[nodiscard]] PLATFORMORYTA_API Result<void> setCurrentProcessAffinity(u64 cpuMask);
[[nodiscard]] PLATFORMORYTA_API Result<ProcessMemoryUsage> currentProcessMemory();
[[nodiscard]] PLATFORMORYTA_API Result<ProcessCpuTimes> currentProcessCpuTimes();
// 다른 프로세스 (권한이 있을 때)
[[nodiscard]] PLATFORMORYTA_API Result<ProcessMemoryUsage> processMemory(ProcessId pid);
[[nodiscard]] PLATFORMORYTA_API Result<ProcessCpuTimes> processCpuTimes(ProcessId pid);
// PATH (Windows 는 PATHEXT 도) 에서 실행 파일을 찾는다. 현재 폴더는 찾지 않는다
[[nodiscard]] PLATFORMORYTA_API Result<std::filesystem::path> findExecutable(std::string_view name);

// CPU 사용률 측정: 두 번 sample() 사이의 (user+kernel) / (경과 시간 × 논리 코어 수) × 100. 첫 호출은 0
class CpuUsageMeter {
public:
    // pid 0 = 현재 프로세스
    explicit CpuUsageMeter(ProcessId pid = 0) noexcept : m_pid(pid) {}
    // 0 ~ 100 (전체 시스템 용량 대비). 프로세스가 사라지면 오류
    [[nodiscard]] PLATFORMORYTA_API Result<f64> sample();

private:
    ProcessId m_pid;
    bool m_hasPrevious = false;
    std::chrono::nanoseconds m_prevCpu{0};
    std::chrono::steady_clock::time_point m_prevWall{};
};

[[nodiscard]] PLATFORMORYTA_API std::string_view processPriorityName(ProcessPriority priority) noexcept;

// Windows 명령줄 한 인자를 CommandLineToArgvW 가 원래대로 되돌리는 형태로 따옴표 처리한다 (모든 플랫폼에서 순수 함수 — 테스트용)
[[nodiscard]] PLATFORMORYTA_API std::string quoteWindowsArgument(std::string_view argument);

} // namespace platformoryta::process
