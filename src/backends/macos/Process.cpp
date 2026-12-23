// macOS Backend — 프로세스 도우미 (setpriority · proc_pid_rusage · proc_pidinfo). CPU affinity 는 Unsupported.

#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/resource.h>
#include <unistd.h>

#include "MacCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE {

namespace px = detail::posix;
using namespace process;

namespace detail::posix {

Result<void> setProcessAffinity(i64, u64) {
    return makeError(PlatformErrorCode::Unsupported, "macOS does not support CPU affinity for processes");
}

// macOS 의 nice 는 프로세스 단위
Result<void> setProcessNice(i64 pid, int nice) {
    if (::setpriority(PRIO_PROCESS, static_cast<id_t>(pid), nice) != 0) {
        return lastError("setpriority failed", std::to_string(pid));
    }
    return {};
}

} // namespace detail::posix

namespace detail::backend {

Result<u64> currentProcessAffinity() {
    return makeError(PlatformErrorCode::Unsupported, "macOS does not expose CPU affinity");
}

Result<void> setCurrentProcessAffinity(u64) {
    return makeError(PlatformErrorCode::Unsupported, "macOS does not support CPU affinity for processes");
}

Result<ProcessMemoryUsage> processMemory(ProcessId pid) {
    const int p = pid == 0 ? ::getpid() : static_cast<int>(pid);
    rusage_info_v4 ri{};
    if (::proc_pid_rusage(p, RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&ri)) != 0) {
        return px::lastError("proc_pid_rusage failed", std::to_string(p));
    }
    proc_taskinfo ti{};
    ProcessMemoryUsage m;
    if (::proc_pidinfo(p, PROC_PIDTASKINFO, 0, &ti, sizeof(ti)) == static_cast<int>(sizeof(ti))) {
        m.residentBytes = ti.pti_resident_size;
    }
    m.privateBytes = ri.ri_phys_footprint;
    m.peakResidentBytes = ri.ri_lifetime_max_phys_footprint; // 최대 phys_footprint (RSS 최대값은 제공되지 않는다)
    return m;
}

Result<ProcessCpuTimes> processCpuTimes(ProcessId pid) {
    const int p = pid == 0 ? ::getpid() : static_cast<int>(pid);
    rusage_info_v4 ri{};
    if (::proc_pid_rusage(p, RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&ri)) != 0) {
        return px::lastError("proc_pid_rusage failed", std::to_string(p));
    }
    // ri_user_time · ri_system_time 은 mach 절대 시간 단위 (Apple Silicon 에서 ns 가 아니다)
    mach_timebase_info_data_t tb{};
    mach_timebase_info(&tb);
    const auto toNs = [&](u64 t) { return std::chrono::nanoseconds(static_cast<i64>(t * tb.numer / tb.denom)); };
    return ProcessCpuTimes{toNs(ri.ri_user_time), toNs(ri.ri_system_time)};
}

} // namespace detail::backend

} // namespace platformoryta
