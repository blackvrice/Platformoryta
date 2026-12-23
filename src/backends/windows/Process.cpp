// Windows Backend — 프로세스 (CreateProcessW · 익명 파이프 · 상속 핸들 목록 제한).

#include "WinCommon.hpp" // windows.h 를 다른 Windows 헤더보다 먼저

#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <axiontela/platform/AppPaths.hpp>

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE {

namespace be = detail::backend;
namespace win = detail::win;
using namespace process;

namespace {

DWORD priorityClass(ProcessPriority p) noexcept {
    switch (p) {
    case ProcessPriority::Idle: return IDLE_PRIORITY_CLASS;
    case ProcessPriority::BelowNormal: return BELOW_NORMAL_PRIORITY_CLASS;
    case ProcessPriority::Normal: return NORMAL_PRIORITY_CLASS;
    case ProcessPriority::AboveNormal: return ABOVE_NORMAL_PRIORITY_CLASS;
    case ProcessPriority::High: return HIGH_PRIORITY_CLASS;
    case ProcessPriority::Realtime: return REALTIME_PRIORITY_CLASS;
    }
    return NORMAL_PRIORITY_CLASS;
}

std::optional<ProcessPriority> fromPriorityClass(DWORD c) noexcept {
    switch (c) {
    case IDLE_PRIORITY_CLASS: return ProcessPriority::Idle;
    case BELOW_NORMAL_PRIORITY_CLASS: return ProcessPriority::BelowNormal;
    case NORMAL_PRIORITY_CLASS: return ProcessPriority::Normal;
    case ABOVE_NORMAL_PRIORITY_CLASS: return ProcessPriority::AboveNormal;
    case HIGH_PRIORITY_CLASS: return ProcessPriority::High;
    case REALTIME_PRIORITY_CLASS: return ProcessPriority::Realtime;
    default: return std::nullopt;
    }
}

std::chrono::nanoseconds fromFileTimeDuration(const FILETIME& ft) noexcept {
    const u64 v = (static_cast<u64>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    return std::chrono::nanoseconds(static_cast<i64>(v) * 100);
}

Result<ProcessMemoryUsage> memoryOf(HANDLE h) {
    PROCESS_MEMORY_COUNTERS_EX c{};
    c.cb = sizeof(c);
    if (!GetProcessMemoryInfo(h, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), sizeof(c))) {
        return win::lastError("GetProcessMemoryInfo failed");
    }
    return ProcessMemoryUsage{c.WorkingSetSize, c.PeakWorkingSetSize, c.PrivateUsage};
}

Result<ProcessCpuTimes> cpuOf(HANDLE h) {
    FILETIME creation{}, exitTime{}, kernel{}, user{};
    if (!GetProcessTimes(h, &creation, &exitTime, &kernel, &user)) {
        return win::lastError("GetProcessTimes failed");
    }
    return ProcessCpuTimes{fromFileTimeDuration(user), fromFileTimeDuration(kernel)};
}

// 파이프 하나를 비우는 읽기 스레드
struct PipeReader {
    win::Handle read;
    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    std::string data;
    usize maxBytes = kDefaultMaxOutputBytes;
    usize total = 0;
    bool truncated = false;
    bool eof = false;

    void start() {
        thread = std::thread([this] {
            char buf[16384];
            while (true) {
                DWORD got = 0;
                if (!ReadFile(read.get(), buf, sizeof(buf), &got, nullptr) || got == 0) {
                    break; // ERROR_BROKEN_PIPE: 쓰는 쪽이 모두 닫힘 · CancelSynchronousIo
                }
                std::lock_guard lock(mutex);
                const usize room = total < maxBytes ? maxBytes - total : 0;
                const usize keep = std::min<usize>(room, got);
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

    // 자식이 끝난 뒤: 손자 프로세스가 쓰기 끝을 물려받아 열어 두면 EOF 가 오지 않는다 — grace 뒤에 읽기를 취소한다
    void finish(std::chrono::milliseconds grace) {
        if (!thread.joinable()) {
            return;
        }
        {
            std::unique_lock lock(mutex);
            if (!cv.wait_for(lock, grace, [&] { return eof; })) {
                CancelSynchronousIo(thread.native_handle());
            }
        }
        thread.join();
    }

    std::string take() {
        std::lock_guard lock(mutex);
        return std::exchange(data, {});
    }
};

std::wstring buildCommandLine(const std::filesystem::path& exe, const std::vector<std::string>& args) {
    std::string cmd = quoteWindowsArgument(detail::pathToUtf8(exe));
    for (const auto& a : args) {
        cmd += ' ';
        cmd += quoteWindowsArgument(a);
    }
    return detail::widen(cmd);
}

std::wstring buildEnvironmentBlock(const std::vector<std::pair<std::string, std::string>>& env) {
    std::vector<std::wstring> entries;
    entries.reserve(env.size());
    for (const auto& [name, value] : env) {
        entries.push_back(detail::widen(name) + L"=" + detail::widen(value));
    }
    // CreateProcess 문서: 대소문자를 무시한 정렬을 권장
    std::sort(entries.begin(), entries.end(), [](const std::wstring& a, const std::wstring& b) {
        return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) ==
               CSTR_LESS_THAN;
    });
    std::wstring block;
    for (const auto& e : entries) {
        block += e;
        block.push_back(L'\0');
    }
    if (entries.empty()) {
        block.push_back(L'\0');
    }
    block.push_back(L'\0');
    return block;
}

// 자식에게 줄 상속 가능 핸들
Result<win::Handle> inheritableCopy(HANDLE h) {
    HANDLE dup = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &dup, 0, TRUE, DUPLICATE_SAME_ACCESS)) {
        return win::lastError("DuplicateHandle failed");
    }
    return win::Handle(dup);
}

Result<win::Handle> openNul(bool write) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE h = CreateFileW(L"NUL", write ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                           OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return win::lastError("cannot open NUL");
    }
    return win::Handle(h);
}

// 파이프: parentEnd 는 상속 안 함, childEnd 는 상속
Result<std::pair<win::Handle, win::Handle>> makePipe(bool childReads) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE r = nullptr, w = nullptr;
    if (!CreatePipe(&r, &w, &sa, 0)) {
        return win::lastError("CreatePipe failed");
    }
    win::Handle rh(r), wh(w);
    win::Handle& parentEnd = childReads ? wh : rh;
    if (!SetHandleInformation(parentEnd.get(), HANDLE_FLAG_INHERIT, 0)) {
        return win::lastError("SetHandleInformation failed");
    }
    return childReads ? std::pair{std::move(wh), std::move(rh)} : std::pair{std::move(rh), std::move(wh)};
}

Result<win::Handle> childStream(DWORD stdId, StreamMode mode, bool write) {
    if (mode == StreamMode::Null) {
        return openNul(write);
    }
    HANDLE parent = GetStdHandle(stdId);
    if (parent == nullptr || parent == INVALID_HANDLE_VALUE) {
        return openNul(write); // GUI 프로세스 등 표준 스트림이 없음
    }
    auto dup = inheritableCopy(parent);
    if (!dup) {
        return openNul(write);
    }
    return dup;
}

} // namespace

struct Process::Impl {
    win::Handle process;
    DWORD pid = 0;
    win::Handle stdinWrite;
    std::unique_ptr<PipeReader> out;
    std::unique_ptr<PipeReader> err;
    std::optional<ProcessExitStatus> exit;
    bool detached = false;
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

    Result<std::optional<ProcessExitStatus>> poll(DWORD ms) {
        if (exit) {
            return exit;
        }
        const DWORD w = WaitForSingleObject(process.get(), ms);
        if (w == WAIT_TIMEOUT) {
            return std::optional<ProcessExitStatus>{};
        }
        if (w != WAIT_OBJECT_0) {
            return win::lastError("WaitForSingleObject failed");
        }
        DWORD code = 0;
        if (!GetExitCodeProcess(process.get(), &code)) {
            return win::lastError("GetExitCodeProcess failed");
        }
        exit = ProcessExitStatus{ProcessExitStatus::Reason::Exited, static_cast<i32>(code)};
        return exit;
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
        Process old(std::move(*this)); // 이전 자식은 old 의 소멸자가 정리한다
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

Process::~Process() {
    if (!m_impl) {
        return;
    }
    if (!m_impl->detached && m_impl->process) {
        auto st = m_impl->poll(0);
        if (st && !*st) {
            TerminateProcess(m_impl->process.get(), 1);
            (void)m_impl->poll(INFINITE);
        }
    }
    m_impl->stdinWrite.reset();
    m_impl->finishReaders();
}

ProcessId Process::id() const noexcept {
    return m_impl ? m_impl->pid : 0;
}

ProcessHandle Process::nativeHandle() const noexcept {
    return m_impl ? ProcessHandle{win::fromHandle(m_impl->process.get())} : ProcessHandle{};
}

bool Process::valid() const noexcept {
    return m_impl && m_impl->process.valid();
}

namespace {
std::unexpected<PlatformError> noProcess() {
    return makeError(PlatformErrorCode::InvalidHandle, "process object is empty or detached");
}
} // namespace

Result<std::optional<ProcessExitStatus>> Process::tryWait() {
    if (!valid()) return noProcess();
    return m_impl->poll(0);
}

Result<ProcessExitStatus> Process::wait() {
    if (!valid()) return noProcess();
    auto r = m_impl->poll(INFINITE);
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    return **r;
}

Result<std::optional<ProcessExitStatus>> Process::waitFor(std::chrono::milliseconds timeout) {
    if (!valid()) return noProcess();
    const auto ms = std::clamp<i64>(timeout.count(), 0, INFINITE - 1);
    return m_impl->poll(static_cast<DWORD>(ms));
}

Result<void> Process::terminate() {
    return kill(); // Windows 에는 정상 종료 요청 신호가 없다 (콘솔 Ctrl 이벤트는 프로세스 그룹 전체에 간다)
}

Result<void> Process::kill() {
    if (!valid()) return noProcess();
    if (auto st = m_impl->poll(0); st && *st) {
        return {}; // 이미 끝났다
    }
    if (!TerminateProcess(m_impl->process.get(), 1)) {
        const DWORD e = GetLastError();
        if (auto st = m_impl->poll(0); st && *st) {
            return {};
        }
        return nativeError(win::win32(e), "TerminateProcess failed");
    }
    return {};
}

Result<void> Process::writeInput(std::string_view data) {
    if (!m_impl || !m_impl->stdinWrite) {
        return makeError(PlatformErrorCode::InvalidHandle, "standard input is not a pipe or is closed");
    }
    while (!data.empty()) {
        DWORD put = 0;
        const DWORD want = static_cast<DWORD>(std::min<usize>(data.size(), 1u << 20));
        if (!WriteFile(m_impl->stdinWrite.get(), data.data(), want, &put, nullptr)) {
            const DWORD e = GetLastError();
            return nativeError(win::win32(e), "writing to child standard input failed");
        }
        data.remove_prefix(put);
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
    m_impl->stdinWrite.reset(); // 자식이 입력 끝 (EOF) 을 기다리며 멈추지 않게
    ProcessResult result;
    DWORD ms = INFINITE;
    if (timeout) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() -
                                                                                   m_impl->started);
        ms = static_cast<DWORD>(std::clamp<i64>((*timeout - elapsed).count(), 0, INFINITE - 1));
    }
    auto st = m_impl->poll(ms);
    if (!st) {
        return std::unexpected(std::move(st).error());
    }
    if (!*st) {
        result.timedOut = true;
        TerminateProcess(m_impl->process.get(), 1);
        st = m_impl->poll(INFINITE);
        if (!st || !*st) {
            return makeError(PlatformErrorCode::UnknownError, "child did not exit after TerminateProcess");
        }
    }
    m_impl->finishReaders();
    result.status = **st;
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
    if (!SetPriorityClass(m_impl->process.get(), priorityClass(priority))) {
        return win::lastError("SetPriorityClass failed");
    }
    return {};
}

Result<void> Process::setAffinity(u64 cpuMask) {
    if (!valid()) return noProcess();
    if (cpuMask == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "affinity mask is empty");
    }
    if (!SetProcessAffinityMask(m_impl->process.get(), static_cast<DWORD_PTR>(cpuMask))) {
        return win::lastError("SetProcessAffinityMask failed");
    }
    return {};
}

Result<ProcessMemoryUsage> Process::memoryUsage() const {
    if (!valid()) return noProcess();
    return memoryOf(m_impl->process.get());
}

Result<ProcessCpuTimes> Process::cpuTimes() const {
    if (!valid()) return noProcess();
    return cpuOf(m_impl->process.get());
}

void Process::detach() noexcept {
    if (!m_impl) {
        return;
    }
    m_impl->detached = true;
    m_impl->stdinWrite.reset();
    m_impl->cancelReaders();
    m_impl->process.reset();
}

namespace detail::backend {

Result<Process> spawnProcess(const SpawnRequest& req) {
    auto impl = std::make_unique<Process::Impl>();

    // 표준 스트림
    win::Handle childIn, childOut, childErr;
    if (req.stdinMode == StreamMode::Pipe) {
        auto p = makePipe(true);
        if (!p) return std::unexpected(std::move(p).error());
        impl->stdinWrite = std::move(p->first);
        childIn = std::move(p->second);
    } else {
        auto h = childStream(STD_INPUT_HANDLE, req.stdinMode, false);
        if (!h) return std::unexpected(std::move(h).error());
        childIn = std::move(*h);
    }
    if (req.stdoutMode == StreamMode::Pipe) {
        auto p = makePipe(false);
        if (!p) return std::unexpected(std::move(p).error());
        impl->out = std::make_unique<PipeReader>();
        impl->out->read = std::move(p->first);
        impl->out->maxBytes = req.maxOutputBytes;
        childOut = std::move(p->second);
    } else {
        auto h = childStream(STD_OUTPUT_HANDLE, req.stdoutMode, true);
        if (!h) return std::unexpected(std::move(h).error());
        childOut = std::move(*h);
    }
    if (req.mergeErrorIntoOutput) {
        auto dup = inheritableCopy(childOut.get());
        if (!dup) return std::unexpected(std::move(dup).error());
        childErr = std::move(*dup);
    } else if (req.stderrMode == StreamMode::Pipe) {
        auto p = makePipe(false);
        if (!p) return std::unexpected(std::move(p).error());
        impl->err = std::make_unique<PipeReader>();
        impl->err->read = std::move(p->first);
        impl->err->maxBytes = req.maxOutputBytes;
        childErr = std::move(p->second);
    } else {
        auto h = childStream(STD_ERROR_HANDLE, req.stderrMode, true);
        if (!h) return std::unexpected(std::move(h).error());
        childErr = std::move(*h);
    }

    // 자식이 물려받는 핸들을 이 세 개로 제한한다 (다른 스레드가 동시에 만든 상속 가능 핸들이 새지 않게)
    HANDLE inheritList[3] = {childIn.get(), childOut.get(), childErr.get()};
    SIZE_T attrSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attrSize);
    std::vector<std::byte> attrBuf(attrSize);
    auto* attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrBuf.data());
    if (!InitializeProcThreadAttributeList(attrs, 1, 0, &attrSize)) {
        return win::lastError("InitializeProcThreadAttributeList failed");
    }
    struct AttrGuard {
        LPPROC_THREAD_ATTRIBUTE_LIST a;
        ~AttrGuard() { DeleteProcThreadAttributeList(a); }
    } attrGuard{attrs};
    // 같은 핸들이 두 번 들어가면 (merge) 실패하므로 중복을 뺀다
    usize count = 0;
    HANDLE unique[3] = {};
    for (HANDLE h : inheritList) {
        if (std::find(unique, unique + count, h) == unique + count) {
            unique[count++] = h;
        }
    }
    if (!UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, unique, count * sizeof(HANDLE), nullptr,
                                   nullptr)) {
        return win::lastError("UpdateProcThreadAttribute failed");
    }

    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = childIn.get();
    si.StartupInfo.hStdOutput = childOut.get();
    si.StartupInfo.hStdError = childErr.get();
    si.lpAttributeList = attrs;

    std::wstring cmdLine = buildCommandLine(req.executable, req.arguments);
    std::wstring envBlock;
    if (req.environment) {
        envBlock = buildEnvironmentBlock(*req.environment);
    }
    const std::wstring appName = toNativeLongPath(req.executable).native();
    const std::wstring cwd = req.workingDirectory.empty() ? std::wstring{} : req.workingDirectory.native();

    DWORD flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED;
    if (req.hideConsoleWindow) {
        flags |= CREATE_NO_WINDOW;
    }
    if (req.priority) {
        flags |= priorityClass(*req.priority);
    }
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(appName.c_str(), cmdLine.data(), nullptr, nullptr, TRUE, flags,
                        req.environment ? envBlock.data() : nullptr, cwd.empty() ? nullptr : cwd.c_str(),
                        &si.StartupInfo, &pi)) {
        return win::lastError("CreateProcessW failed", detail::pathToUtf8(req.executable));
    }
    win::Handle thread(pi.hThread);
    impl->process.reset(pi.hProcess);
    impl->pid = pi.dwProcessId;
    impl->started = std::chrono::steady_clock::now();
    if (req.affinity) {
        if (!SetProcessAffinityMask(pi.hProcess, static_cast<DWORD_PTR>(*req.affinity))) {
            auto e = win::lastError("SetProcessAffinityMask failed");
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, INFINITE);
            return e;
        }
    }
    ResumeThread(thread.get());
    // 자식 쪽 끝을 닫아야 자식이 끝날 때 읽기 스레드가 EOF 를 받는다
    childIn.reset();
    childOut.reset();
    childErr.reset();
    if (impl->out) impl->out->start();
    if (impl->err) impl->err->start();
    return Process(std::move(impl));
}

std::string_view pathListSeparator() noexcept {
    return ";";
}

std::vector<std::string> executableExtensions() {
    std::string pathext = getVariable("PATHEXT").value_or(".COM;.EXE;.BAT;.CMD");
    std::vector<std::string> out;
    for (auto e : split(pathext, ';')) {
        e = trim(e);
        if (!e.empty() && e.front() == '.') {
            out.push_back(toLower(e));
        }
    }
    return out;
}

bool isExecutableFile(const std::filesystem::path& path) noexcept {
    const DWORD a = GetFileAttributesW(toNativeLongPath(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

ProcessId currentProcessId() noexcept {
    return GetCurrentProcessId();
}

Result<ProcessInfo> currentProcessInfo() {
    ProcessInfo info;
    info.id = GetCurrentProcessId();
    info.executable = axiontela::platform::executablePath();
    info.name = pathToUtf8(info.executable.filename());
    win::Handle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (snap) {
        PROCESSENTRY32W e{};
        e.dwSize = sizeof(e);
        for (BOOL ok = Process32FirstW(snap.get(), &e); ok; ok = Process32NextW(snap.get(), &e)) {
            if (e.th32ProcessID == info.id) {
                info.parentId = e.th32ParentProcessID;
                break;
            }
        }
    }
    if (auto args = commandLineArguments()) {
        info.arguments = std::move(*args);
    }
    return info;
}

Result<ProcessPriority> currentProcessPriority() {
    const DWORD c = GetPriorityClass(GetCurrentProcess());
    if (c == 0) {
        return win::lastError("GetPriorityClass failed");
    }
    if (auto p = fromPriorityClass(c)) {
        return *p;
    }
    return makeError(PlatformErrorCode::UnknownError, "unknown priority class");
}

Result<void> setCurrentProcessPriority(ProcessPriority priority) {
    if (!SetPriorityClass(GetCurrentProcess(), priorityClass(priority))) {
        return win::lastError("SetPriorityClass failed");
    }
    return {};
}

Result<u64> currentProcessAffinity() {
    DWORD_PTR processMask = 0, systemMask = 0;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &processMask, &systemMask)) {
        return win::lastError("GetProcessAffinityMask failed");
    }
    return static_cast<u64>(processMask);
}

Result<void> setCurrentProcessAffinity(u64 mask) {
    if (!SetProcessAffinityMask(GetCurrentProcess(), static_cast<DWORD_PTR>(mask))) {
        return win::lastError("SetProcessAffinityMask failed");
    }
    return {};
}

Result<ProcessMemoryUsage> processMemory(ProcessId pid) {
    if (pid == 0) {
        return memoryOf(GetCurrentProcess());
    }
    win::Handle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, static_cast<DWORD>(pid)));
    if (!h) {
        return win::lastError("OpenProcess failed", std::to_string(pid));
    }
    return memoryOf(h.get());
}

Result<ProcessCpuTimes> processCpuTimes(ProcessId pid) {
    if (pid == 0) {
        return cpuOf(GetCurrentProcess());
    }
    win::Handle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid)));
    if (!h) {
        return win::lastError("OpenProcess failed", std::to_string(pid));
    }
    return cpuOf(h.get());
}

} // namespace detail::backend

} // namespace platformoryta
