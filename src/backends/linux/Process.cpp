// Linux Backend — 프로세스 도우미 (sched_setaffinity · 스레드별 nice · /proc/<pid>/status · stat).

#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>

#include "../posix/PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE {

namespace px = detail::posix;
using namespace process;
using detail::parseNumber;
using detail::split;
using detail::trim;

namespace {

cpu_set_t toSet(u64 mask) noexcept {
    cpu_set_t set;
    CPU_ZERO(&set);
    for (usize i = 0; i < 64; ++i) {
        if ((mask >> i) & 1u) {
            CPU_SET(i, &set);
        }
    }
    return set;
}

std::string procPath(i64 pid, const char* leaf) {
    return pid == 0 ? std::string("/proc/self/") + leaf : "/proc/" + std::to_string(pid) + "/" + leaf;
}

// 프로세스의 모든 스레드 ID (/proc/<pid>/task)
std::vector<pid_t> threadsOf(i64 pid) {
    std::vector<pid_t> out;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(procPath(pid, "task"), ec)) {
        if (auto t = parseNumber<i64>(e.path().filename().string())) {
            out.push_back(static_cast<pid_t>(*t));
        }
    }
    return out;
}

} // namespace

namespace detail::posix {

// affinity 와 nice 는 Linux 에서 스레드 속성이다 — 프로세스 전체에 적용하려면 모든 스레드에 건다.
// 스레드가 이 사이에 생기면 (생성은 부모 스레드의 값을 물려받으므로) 대부분 같은 값이 된다.
Result<void> setProcessAffinity(i64 pid, u64 mask) {
    if (mask == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "affinity mask is empty");
    }
    const cpu_set_t set = toSet(mask);
    auto threads = threadsOf(pid);
    if (threads.empty()) {
        threads.push_back(static_cast<pid_t>(pid));
    }
    for (pid_t t : threads) {
        if (::sched_setaffinity(t, sizeof(set), &set) != 0) {
            const int e = errno;
            if (e == ESRCH && t != static_cast<pid_t>(pid)) {
                continue; // 그 사이 끝난 스레드
            }
            return errnoError(e, "sched_setaffinity failed", std::to_string(t));
        }
    }
    return {};
}

Result<void> setProcessNice(i64 pid, int nice) {
    auto threads = threadsOf(pid);
    if (threads.empty()) {
        threads.push_back(static_cast<pid_t>(pid));
    }
    for (pid_t t : threads) {
        if (::setpriority(PRIO_PROCESS, static_cast<id_t>(t), nice) != 0) {
            const int e = errno;
            if (e == ESRCH && t != static_cast<pid_t>(pid)) {
                continue;
            }
            return errnoError(e, nice < 0 ? "setpriority failed (raising priority needs CAP_SYS_NICE or RLIMIT_NICE)"
                                          : "setpriority failed",
                              std::to_string(t));
        }
    }
    return {};
}

} // namespace detail::posix

namespace detail::backend {

Result<u64> currentProcessAffinity() {
    cpu_set_t set;
    CPU_ZERO(&set);
    if (::sched_getaffinity(0, sizeof(set), &set) != 0) {
        return px::lastError("sched_getaffinity failed");
    }
    u64 mask = 0;
    for (usize i = 0; i < 64; ++i) {
        if (CPU_ISSET(i, &set)) {
            mask |= u64{1} << i;
        }
    }
    return mask;
}

Result<void> setCurrentProcessAffinity(u64 mask) {
    return px::setProcessAffinity(::getpid(), mask);
}

Result<ProcessMemoryUsage> processMemory(ProcessId pid) {
    auto status = px::readSmallFile(procPath(static_cast<i64>(pid), "status").c_str());
    if (!status) {
        const int e = errno;
        return px::errnoError(e == ENOENT ? ESRCH : e, "cannot read /proc/<pid>/status", std::to_string(pid));
    }
    ProcessMemoryUsage m;
    u64 anon = 0, swap = 0;
    bool haveAnon = false;
    for (auto line : split(*status, '\n')) {
        auto kb = [&](std::string_view key) -> std::optional<u64> {
            if (!line.starts_with(key)) {
                return std::nullopt;
            }
            auto v = trim(line.substr(key.size()));
            if (v.ends_with("kB")) {
                v = trim(v.substr(0, v.size() - 2));
            }
            auto n = parseNumber<u64>(v);
            return n ? std::optional<u64>(*n * 1024) : std::nullopt;
        };
        if (auto v = kb("VmRSS:")) m.residentBytes = *v;
        else if (auto v2 = kb("VmHWM:")) m.peakResidentBytes = *v2;
        else if (auto v3 = kb("RssAnon:")) { anon = *v3; haveAnon = true; }
        else if (auto v4 = kb("VmSwap:")) swap = *v4;
    }
    if (haveAnon) {
        m.privateBytes = anon + swap;
    }
    return m;
}

Result<ProcessCpuTimes> processCpuTimes(ProcessId pid) {
    auto stat = px::readSmallFile(procPath(static_cast<i64>(pid), "stat").c_str());
    if (!stat) {
        const int e = errno;
        return px::errnoError(e == ENOENT ? ESRCH : e, "cannot read /proc/<pid>/stat", std::to_string(pid));
    }
    // comm 에 공백 · 괄호가 들어갈 수 있다 — 마지막 ')' 뒤부터 센다. 그 뒤 3 번째 필드가 state, utime 은 14 번째
    const usize close = stat->rfind(')');
    if (close == std::string::npos) {
        return makeError(PlatformErrorCode::IOError, "malformed /proc/<pid>/stat");
    }
    const auto fields = split(std::string_view(*stat).substr(close + 2), ' ');
    if (fields.size() < 13) {
        return makeError(PlatformErrorCode::IOError, "malformed /proc/<pid>/stat");
    }
    const long hz = ::sysconf(_SC_CLK_TCK);
    const auto utime = parseNumber<u64>(fields[11]).value_or(0);
    const auto stime = parseNumber<u64>(fields[12]).value_or(0);
    const auto toNs = [&](u64 ticks) {
        return std::chrono::nanoseconds(static_cast<i64>(ticks * 1'000'000'000ull / static_cast<u64>(hz > 0 ? hz : 100)));
    };
    return ProcessCpuTimes{toNs(utime), toNs(stime)};
}

} // namespace detail::backend

} // namespace platformoryta
