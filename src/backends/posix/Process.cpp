// POSIX Backend — 프로세스 (posix_spawn · O_CLOEXEC 파이프 · pidfd/kqueue 대기).
//
// 상속: 부모의 모든 기술자는 O_CLOEXEC 로 만들고, 자식에게는 file actions 의 dup2 로 표준 스트림 세 개만 넘긴다
//       (macOS 는 POSIX_SPAWN_CLOEXEC_DEFAULT 로 나머지를 모두 닫는다). 다른 스레드가 동시에 만든 기술자가 새지 않는다.
// 대기: Linux 5.3+ pidfd_open + poll, macOS kqueue EVFILT_PROC — 둘 다 없으면 waitpid(WNOHANG) 를 점점 긴 간격으로 (최대 20ms).
// SIGPIPE: 자식이 표준 입력을 닫은 뒤 쓰면 SIGPIPE 가 프로세스를 죽인다 — 쓰는 동안 그 스레드에서 SIGPIPE 를 막고 EPIPE 로 돌려준다.

#include <algorithm>
#include <atomic>
#include <climits>
#include <condition_variable>
#include <csignal>
#include <mutex>
#include <thread>

#include <poll.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/resource.h>
#include <sys/wait.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif
#if defined(__APPLE__)
#include <sys/event.h>
#endif

#include <axiontela/platform/AppPaths.hpp>

#include "PosixCommon.hpp"
#include "internal/Backend.hpp"

extern char** environ; // NOLINT(readability-redundant-declaration) POSIX 는 헤더에 선언하지 않는다

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE {

namespace be = detail::backend;
namespace px = detail::posix;
using namespace process;

namespace {

int niceOf(ProcessPriority p) noexcept {
    switch (p) {
    case ProcessPriority::Idle: return 19;
    case ProcessPriority::BelowNormal: return 10;
    case ProcessPriority::Normal: return 0;
    case ProcessPriority::AboveNormal: return -5;
    case ProcessPriority::High: return -10;
    case ProcessPriority::Realtime: return -20;
    }
    return 0;
}

ProcessPriority priorityFromNice(int n) noexcept {
    if (n >= 15) return ProcessPriority::Idle;
    if (n >= 5) return ProcessPriority::BelowNormal;
    if (n > -3) return ProcessPriority::Normal;
    if (n > -8) return ProcessPriority::AboveNormal;
    if (n > -15) return ProcessPriority::High;
    return ProcessPriority::Realtime;
}

Result<std::pair<px::Fd, px::Fd>> makePipe() {
    int fds[2] = {-1, -1};
#if defined(__linux__)
    if (::pipe2(fds, O_CLOEXEC) != 0) {
        return px::lastError("pipe2 failed");
    }
#else
    if (::pipe(fds) != 0) {
        return px::lastError("pipe failed");
    }
    ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(fds[1], F_SETFD, FD_CLOEXEC);
#endif
    return std::pair{px::Fd(fds[0]), px::Fd(fds[1])};
}

// 파이프 하나를 비우는 읽기 스레드. stop 이 켜지면 100ms 안에 끝난다 (손자 프로세스가 쓰기 끝을 물려받아 EOF 가 오지 않을 때)
struct PipeReader {
    px::Fd read;
    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    std::string data;
    usize maxBytes = kDefaultMaxOutputBytes;
    usize total = 0;
    bool truncated = false;
    bool eof = false;
    std::atomic<bool> stop{false};

    void start() {
        thread = std::thread([this] {
            char buf[16384];
            while (!stop.load(std::memory_order_relaxed)) {
                pollfd p{read.get(), POLLIN, 0};
                const int r = ::poll(&p, 1, 100);
                if (r < 0) {
                    if (errno == EINTR) {
                        continue;
                    }
                    break;
                }
                if (r == 0) {
                    continue;
                }
                const ssize_t n = px::retry([&] { return ::read(read.get(), buf, sizeof(buf)); });
                if (n <= 0) {
                    break; // EOF: 쓰는 쪽이 모두 닫힘
                }
                std::lock_guard lock(mutex);
                const usize got = static_cast<usize>(n);
                const usize room = total < maxBytes ? maxBytes - total : 0;
                const usize keep = std::min(room, got);
                data.append(buf, keep);
                total += keep;
                if (keep < got) {
                    truncated = true; // 넘친 부분은 읽어서 버린다 — 자식이 막히지 않게
                }
            }
            std::lock_guard lock(mutex);
            eof = true;
            cv.notify_all();
        });
    }

    void finish(std::chrono::milliseconds grace) {
        if (!thread.joinable()) {
            return;
        }
        {
            std::unique_lock lock(mutex);
            if (!cv.wait_for(lock, grace, [&] { return eof; })) {
                stop = true;
            }
        }
        thread.join();
    }

    std::string take() {
        std::lock_guard lock(mutex);
        return std::exchange(data, {});
    }
};

ProcessExitStatus decodeStatus(int status) noexcept {
    if (WIFSIGNALED(status)) {
        return {ProcessExitStatus::Reason::Signaled, WTERMSIG(status)};
    }
    return {ProcessExitStatus::Reason::Exited, WIFEXITED(status) ? WEXITSTATUS(status) : -1};
}

// SIGPIPE 를 막은 채 쓴다. EPIPE 면 대기 중인 SIGPIPE 를 소비해 프로세스로 전달되지 않게 한다
ssize_t writeNoSigpipe(int fd, const char* data, usize size) {
#if defined(__APPLE__)
    return px::retry([&] { return ::write(fd, data, size); }); // F_SETNOSIGPIPE 를 기술자에 켜 두었다
#else
    sigset_t block, old;
    sigemptyset(&block);
    sigaddset(&block, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &block, &old);
    const ssize_t n = px::retry([&] { return ::write(fd, data, size); });
    const int saved = errno;
    if (n < 0 && saved == EPIPE) {
        const timespec zero{0, 0};
        while (sigtimedwait(&block, nullptr, &zero) > 0) {
        }
    }
    pthread_sigmask(SIG_SETMASK, &old, nullptr);
    errno = saved;
    return n;
#endif
}

} // namespace

struct Process::Impl {
    pid_t pid = -1;
    px::Fd waitFd; // pidfd · kqueue (없으면 -1)
    px::Fd stdinWrite;
    std::unique_ptr<PipeReader> out;
    std::unique_ptr<PipeReader> err;
    std::optional<ProcessExitStatus> exit;
    bool detached = false;
    std::mutex waitMutex; // waitpid 를 한 번만 (reap 은 한 번)
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

    Result<std::optional<ProcessExitStatus>> reap(bool block) {
        std::lock_guard lock(waitMutex);
        if (exit) {
            return exit;
        }
        int status = 0;
        const pid_t r = px::retry([&] { return ::waitpid(pid, &status, block ? 0 : WNOHANG); });
        if (r == 0) {
            return std::optional<ProcessExitStatus>{};
        }
        if (r < 0) {
            return px::lastError("waitpid failed", std::to_string(pid));
        }
        exit = decodeStatus(status);
        return exit;
    }

    // timeout 음수 = 무한
    Result<std::optional<ProcessExitStatus>> poll(std::chrono::milliseconds timeout) {
        if (exit) {
            return exit;
        }
        if (timeout.count() < 0) {
            return reap(true);
        }
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        if (waitFd) {
            for (;;) {
                auto r = reap(false);
                if (!r || *r) {
                    return r;
                }
                const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
                if (left.count() <= 0) {
                    return std::optional<ProcessExitStatus>{};
                }
                const int ms = static_cast<int>(std::min<i64>(left.count(), INT_MAX));
#if defined(__APPLE__)
                struct kevent ev{};
                const timespec ts{ms / 1000, static_cast<long>(ms % 1000) * 1000000L};
                ::kevent(waitFd.get(), nullptr, 0, &ev, 1, &ts);
#else
                pollfd p{waitFd.get(), POLLIN, 0};
                ::poll(&p, 1, ms);
#endif
            }
        }
        // 대체 경로: 점점 길게 잔다 (1ms → 20ms). 바쁜 대기는 하지 않는다
        auto nap = std::chrono::milliseconds(1);
        for (;;) {
            auto r = reap(false);
            if (!r || *r) {
                return r;
            }
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline) {
                return std::optional<ProcessExitStatus>{};
            }
            std::this_thread::sleep_for(std::min<std::chrono::steady_clock::duration>(nap, deadline - now));
            nap = std::min(nap * 2, std::chrono::milliseconds(20));
        }
    }

    void finishReaders() {
        using namespace std::chrono_literals;
        if (out) out->finish(2000ms);
        if (err) err->finish(2000ms);
    }
    void cancelReaders() {
        using namespace std::chrono_literals;
        if (out) out->finish(0ms);
        if (err) err->finish(0ms);
    }
};

Process::Process() noexcept = default;
Process::Process(std::unique_ptr<Impl> impl) noexcept : m_impl(std::move(impl)) {}
Process::Process(Process&& other) noexcept = default;

Process& Process::operator=(Process&& other) noexcept {
    if (this != &other) {
        Process old(std::move(*this));
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

Process::~Process() {
    if (!m_impl) {
        return;
    }
    if (!m_impl->detached && m_impl->pid > 0) {
        auto st = m_impl->reap(false);
        if (st && !*st) {
            ::kill(m_impl->pid, SIGKILL);
            (void)m_impl->reap(true);
        }
    }
    m_impl->stdinWrite.reset();
    m_impl->finishReaders();
}

ProcessId Process::id() const noexcept {
    return (m_impl && m_impl->pid > 0) ? static_cast<ProcessId>(m_impl->pid) : 0;
}

ProcessHandle Process::nativeHandle() const noexcept {
    return m_impl ? ProcessHandle{static_cast<std::intptr_t>(m_impl->pid)} : ProcessHandle{};
}

bool Process::valid() const noexcept {
    return m_impl && m_impl->pid > 0 && !m_impl->detached;
}

namespace {
std::unexpected<PlatformError> noProcess() {
    return makeError(PlatformErrorCode::InvalidHandle, "process object is empty or detached");
}
} // namespace

Result<std::optional<ProcessExitStatus>> Process::tryWait() {
    if (!valid()) return noProcess();
    return m_impl->reap(false);
}

Result<ProcessExitStatus> Process::wait() {
    if (!valid()) return noProcess();
    auto r = m_impl->poll(std::chrono::milliseconds(-1));
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    const auto& status = *r;
    if (!status) {
        return makeError(PlatformErrorCode::UnknownError, "waiting for the child ended without an exit status");
    }
    return *status;
}

Result<std::optional<ProcessExitStatus>> Process::waitFor(std::chrono::milliseconds timeout) {
    if (!valid()) return noProcess();
    return m_impl->poll(std::max(timeout, std::chrono::milliseconds(0)));
}

namespace {
Result<void> sendSignal(Process::Impl& impl, int sig) {
    if (auto st = impl.reap(false); st && *st) {
        return {}; // 이미 끝났다
    }
    if (::kill(impl.pid, sig) != 0) {
        const int e = errno;
        if (e == ESRCH) {
            return {};
        }
        return px::errnoError(e, "kill failed", std::to_string(impl.pid));
    }
    return {};
}
} // namespace

Result<void> Process::terminate() {
    if (!valid()) return noProcess();
    return sendSignal(*m_impl, SIGTERM);
}

Result<void> Process::kill() {
    if (!valid()) return noProcess();
    return sendSignal(*m_impl, SIGKILL);
}

Result<void> Process::writeInput(std::string_view data) {
    if (!m_impl || !m_impl->stdinWrite) {
        return makeError(PlatformErrorCode::InvalidHandle, "standard input is not a pipe or is closed");
    }
    while (!data.empty()) {
        // NOLINTNEXTLINE(bugprone-suspicious-stringview-data-usage) — 길이를 따로 넘긴다
        const ssize_t n = writeNoSigpipe(m_impl->stdinWrite.get(), data.data(), std::min<usize>(data.size(), 1u << 20));
        if (n < 0) {
            return px::lastError("writing to child standard input failed");
        }
        data.remove_prefix(static_cast<usize>(n));
    }
    return {};
}

void Process::closeInput() noexcept {
    if (m_impl) {
        m_impl->stdinWrite.reset();
    }
}

std::string Process::takeOutput() {
    return (m_impl && m_impl->out) ? m_impl->out->take() : std::string{};
}

std::string Process::takeError() {
    return (m_impl && m_impl->err) ? m_impl->err->take() : std::string{};
}

Result<ProcessResult> Process::collect(std::optional<std::chrono::milliseconds> timeout) {
    if (!valid()) return noProcess();
    m_impl->stdinWrite.reset();
    ProcessResult result;
    std::chrono::milliseconds wait(-1);
    if (timeout) {
        const auto elapsed =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - m_impl->started);
        wait = std::max(*timeout - elapsed, std::chrono::milliseconds(0));
    }
    auto st = m_impl->poll(wait);
    if (!st) {
        return std::unexpected(std::move(st).error());
    }
    if (!*st) {
        result.timedOut = true;
        ::kill(m_impl->pid, SIGKILL);
        st = m_impl->poll(std::chrono::milliseconds(-1));
        if (!st || !*st) {
            return makeError(PlatformErrorCode::UnknownError, "child did not exit after SIGKILL");
        }
    }
    m_impl->finishReaders();
    if (const auto& status = *st) {
        result.status = *status;
    }
    if (m_impl->out) {
        result.standardOutput = m_impl->out->take();
        result.outputTruncated = m_impl->out->truncated;
    }
    if (m_impl->err) {
        result.standardError = m_impl->err->take();
        result.outputTruncated = result.outputTruncated || m_impl->err->truncated;
    }
    result.elapsed = std::chrono::steady_clock::now() - m_impl->started;
    return result;
}

Result<void> Process::setPriority(ProcessPriority priority) {
    if (!valid()) return noProcess();
    return px::setProcessNice(m_impl->pid, niceOf(priority));
}

Result<void> Process::setAffinity(u64 cpuMask) {
    if (!valid()) return noProcess();
    if (cpuMask == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "affinity mask is empty");
    }
    return px::setProcessAffinity(m_impl->pid, cpuMask);
}

Result<ProcessMemoryUsage> Process::memoryUsage() const {
    if (!valid()) return noProcess();
    return be::processMemory(static_cast<ProcessId>(m_impl->pid));
}

Result<ProcessCpuTimes> Process::cpuTimes() const {
    if (!valid()) return noProcess();
    return be::processCpuTimes(static_cast<ProcessId>(m_impl->pid));
}

void Process::detach() noexcept {
    if (!m_impl) {
        return;
    }
    m_impl->detached = true;
    m_impl->stdinWrite.reset();
    m_impl->cancelReaders();
    if (m_impl->pid > 0 && !m_impl->exit) {
        // 좀비가 남지 않도록 끝날 때 거두는 스레드를 둔다 (부모가 먼저 끝나면 init 이 거둔다)
        const pid_t pid = m_impl->pid;
        std::thread([pid] {
            int status = 0;
            px::retry([&] { return ::waitpid(pid, &status, 0); });
        }).detach();
    }
    m_impl->pid = -1;
}

namespace detail::backend {

namespace {

struct FileActions {
    posix_spawn_file_actions_t fa{};
    bool ok = false;
    FileActions() { ok = posix_spawn_file_actions_init(&fa) == 0; }
    ~FileActions() {
        if (ok) posix_spawn_file_actions_destroy(&fa);
    }
};
struct SpawnAttr {
    posix_spawnattr_t attr{};
    bool ok = false;
    SpawnAttr() { ok = posix_spawnattr_init(&attr) == 0; }
    ~SpawnAttr() {
        if (ok) posix_spawnattr_destroy(&attr);
    }
};

int addStream(posix_spawn_file_actions_t* fa, StreamMode mode, int target, int pipeEnd, bool write) {
    switch (mode) {
    case StreamMode::Pipe: return posix_spawn_file_actions_adddup2(fa, pipeEnd, target);
    case StreamMode::Null: return posix_spawn_file_actions_addopen(fa, target, "/dev/null", write ? O_WRONLY : O_RDONLY, 0);
    case StreamMode::Inherit:
#if defined(__APPLE__)
        // CLOEXEC_DEFAULT 가 0 · 1 · 2 도 닫으므로 자기 자신으로 dup2 해 "물려줌" 으로 표시한다 (macOS 확장)
        return posix_spawn_file_actions_addinherit_np(fa, target);
#else
        return 0;
#endif
    }
    return 0;
}

} // namespace

Result<Process> spawnProcess(const SpawnRequest& req) {
#if defined(__APPLE__)
    if (req.affinity) {
        return makeError(PlatformErrorCode::Unsupported, "macOS does not support CPU affinity for processes");
    }
#endif
    auto impl = std::make_unique<Process::Impl>();
    px::Fd childIn, childOut, childErr;
    if (req.stdinMode == StreamMode::Pipe) {
        auto p = makePipe();
        if (!p) return std::unexpected(std::move(p).error());
        childIn = std::move(p->first);
        impl->stdinWrite = std::move(p->second);
#if defined(__APPLE__)
        ::fcntl(impl->stdinWrite.get(), F_SETNOSIGPIPE, 1);
#endif
    }
    if (req.stdoutMode == StreamMode::Pipe) {
        auto p = makePipe();
        if (!p) return std::unexpected(std::move(p).error());
        impl->out = std::make_unique<PipeReader>();
        impl->out->read = std::move(p->first);
        impl->out->maxBytes = req.maxOutputBytes;
        childOut = std::move(p->second);
    }
    if (!req.mergeErrorIntoOutput && req.stderrMode == StreamMode::Pipe) {
        auto p = makePipe();
        if (!p) return std::unexpected(std::move(p).error());
        impl->err = std::make_unique<PipeReader>();
        impl->err->read = std::move(p->first);
        impl->err->maxBytes = req.maxOutputBytes;
        childErr = std::move(p->second);
    }

    FileActions fa;
    SpawnAttr sa;
    if (!fa.ok || !sa.ok) {
        return makeError(PlatformErrorCode::ResourceExhausted, "posix_spawn initialisation failed");
    }
    int rc = 0;
    rc = rc ? rc : addStream(&fa.fa, req.stdinMode, STDIN_FILENO, childIn.get(), false);
    rc = rc ? rc : addStream(&fa.fa, req.stdoutMode, STDOUT_FILENO, childOut.get(), true);
    if (req.mergeErrorIntoOutput) {
        rc = rc ? rc : posix_spawn_file_actions_adddup2(&fa.fa, STDOUT_FILENO, STDERR_FILENO);
    } else {
        rc = rc ? rc : addStream(&fa.fa, req.stderrMode, STDERR_FILENO, childErr.get(), true);
    }
    if (!req.workingDirectory.empty()) {
#if defined(__APPLE__) || (defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 29)))
        rc = rc ? rc : posix_spawn_file_actions_addchdir_np(&fa.fa, req.workingDirectory.c_str());
#else
        return makeError(PlatformErrorCode::Unsupported, "working directory needs posix_spawn_file_actions_addchdir_np (glibc 2.29+)");
#endif
    }
    if (rc != 0) {
        return px::errnoError(rc, "posix_spawn file actions failed");
    }
    // 신호: 자식은 기본 처리기와 빈 신호 마스크로 시작한다 (부모가 SIGPIPE 등을 무시 · 차단하고 있어도)
    sigset_t defaults, empty;
    sigfillset(&defaults);
    sigdelset(&defaults, SIGKILL);
    sigdelset(&defaults, SIGSTOP);
    sigemptyset(&empty);
    short flags = POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK;
#if defined(__APPLE__)
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
#endif
    posix_spawnattr_setsigdefault(&sa.attr, &defaults);
    posix_spawnattr_setsigmask(&sa.attr, &empty);
    posix_spawnattr_setflags(&sa.attr, flags);

    // argv · envp
    std::vector<std::string> argStorage;
    argStorage.reserve(req.arguments.size() + 1);
    argStorage.push_back(req.executable.native());
    argStorage.insert(argStorage.end(), req.arguments.begin(), req.arguments.end());
    std::vector<char*> argv;
    argv.reserve(argStorage.size() + 1);
    for (auto& a : argStorage) {
        argv.push_back(a.data());
    }
    argv.push_back(nullptr);
    std::vector<std::string> envStorage;
    std::vector<char*> envp;
    char** envArg = environ;
    if (req.environment) {
        for (const auto& [k, v] : *req.environment) {
            std::string& entry = envStorage.emplace_back(k);
            entry += '=';
            entry += v;
        }
        envp.reserve(envStorage.size() + 1);
        for (auto& e : envStorage) {
            envp.push_back(e.data());
        }
        envp.push_back(nullptr);
        envArg = envp.data();
    }

    pid_t pid = -1;
    rc = posix_spawn(&pid, req.executable.c_str(), &fa.fa, &sa.attr, argv.data(), envArg);
    if (rc != 0) {
        return px::errnoError(rc, "posix_spawn failed", pathToUtf8(req.executable));
    }
    impl->pid = pid;
    impl->started = std::chrono::steady_clock::now();
#if defined(__linux__)
#ifndef SYS_pidfd_open
#define SYS_pidfd_open 434 // 모든 아키텍처에서 같은 번호 (통합 시스템 호출 표)
#endif
    impl->waitFd.reset(static_cast<int>(::syscall(SYS_pidfd_open, pid, 0))); // 5.3 미만이면 -1 → 대체 경로
#elif defined(__APPLE__)
    {
        px::Fd kq(::kqueue());
        if (kq) {
            struct kevent ev{};
            EV_SET(&ev, static_cast<uintptr_t>(pid), EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT, 0, nullptr);
            if (::kevent(kq.get(), &ev, 1, nullptr, 0, nullptr) == 0) {
                impl->waitFd = std::move(kq);
            }
        }
    }
#endif
    // 시작 직후 우선순위 · affinity (posix_spawn 에는 이를 넘기는 표준 방법이 없다 — 첫 명령 몇 개는 기본값으로 돈다)
    auto failAfterSpawn = [&](PlatformError e) -> Result<Process> {
        ::kill(pid, SIGKILL);
        int status = 0;
        px::retry([&] { return ::waitpid(pid, &status, 0); });
        return std::unexpected(std::move(e));
    };
    if (req.priority) {
        if (auto r = px::setProcessNice(pid, niceOf(*req.priority)); !r) {
            return failAfterSpawn(std::move(r).error());
        }
    }
    if (req.affinity) {
        if (auto r = px::setProcessAffinity(pid, *req.affinity); !r) {
            return failAfterSpawn(std::move(r).error());
        }
    }
    childIn.reset();
    childOut.reset();
    childErr.reset();
    if (impl->out) impl->out->start();
    if (impl->err) impl->err->start();
    return Process(std::move(impl));
}

std::string_view pathListSeparator() noexcept {
    return ":";
}

std::vector<std::string> executableExtensions() {
    return {};
}

bool isExecutableFile(const std::filesystem::path& path) noexcept {
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && ::access(path.c_str(), X_OK) == 0;
}

ProcessId currentProcessId() noexcept {
    return static_cast<ProcessId>(::getpid());
}

Result<ProcessInfo> currentProcessInfo() {
    ProcessInfo info;
    info.id = static_cast<ProcessId>(::getpid());
    info.parentId = static_cast<ProcessId>(::getppid());
    info.executable = axiontela::platform::executablePath();
    info.name = pathToUtf8(info.executable.filename());
    if (auto args = commandLineArguments()) {
        info.arguments = std::move(*args);
    }
    return info;
}

Result<ProcessPriority> currentProcessPriority() {
    errno = 0;
    const int n = ::getpriority(PRIO_PROCESS, 0);
    if (n == -1 && errno != 0) {
        return px::lastError("getpriority failed");
    }
    return priorityFromNice(n);
}

Result<void> setCurrentProcessPriority(ProcessPriority priority) {
    return px::setProcessNice(::getpid(), niceOf(priority));
}

} // namespace detail::backend

} // namespace platformoryta
