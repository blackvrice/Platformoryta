// POSIX Backend — 스레드 조회 · 다른 스레드 제어.
//   Linux: NativeThreadHandle = 커널 스레드 ID (gettid). 우선순위 = 스레드 nice (Axiontela 와 같은 표: 10/5/0/-5/-10),
//          affinity = sched_{get,set}affinity(tid), 이름 = /proc/self/task/<tid>/comm.
//   macOS: NativeThreadHandle = pthread_t. 다른 스레드의 이름 · affinity 는 운영체제가 제공하지 않는다 (Unsupported),
//          우선순위는 pthread_{get,set}schedparam (SCHED_OTHER 범위 안에서 5 단계로 나눔).

#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif

#include "PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using thread::NativeThreadHandle;
using thread::ThreadPriority;

namespace {

#if defined(__linux__)
pid_t currentTid() noexcept {
    return static_cast<pid_t>(::syscall(SYS_gettid));
}
int niceOf(ThreadPriority p) noexcept {
    switch (p) {
    case ThreadPriority::Lowest: return 10;
    case ThreadPriority::BelowNormal: return 5;
    case ThreadPriority::Normal: return 0;
    case ThreadPriority::AboveNormal: return -5;
    case ThreadPriority::Highest: return -10;
    }
    return 0;
}
ThreadPriority fromNice(int n) noexcept {
    if (n >= 8) return ThreadPriority::Lowest;
    if (n >= 3) return ThreadPriority::BelowNormal;
    if (n > -3) return ThreadPriority::Normal;
    if (n > -8) return ThreadPriority::AboveNormal;
    return ThreadPriority::Highest;
}
Result<ThreadPriority> priorityOfTid(pid_t tid) {
    errno = 0;
    const int n = ::getpriority(PRIO_PROCESS, static_cast<id_t>(tid));
    if (n == -1 && errno != 0) {
        return posix::lastError("getpriority failed");
    }
    return fromNice(n);
}
Result<u64> affinityOfTid(pid_t tid) {
    cpu_set_t set;
    CPU_ZERO(&set);
    if (::sched_getaffinity(tid, sizeof(set), &set) != 0) {
        return posix::lastError("sched_getaffinity failed");
    }
    u64 mask = 0;
    for (usize i = 0; i < 64; ++i) {
        if (CPU_ISSET(i, &set)) {
            mask |= u64{1} << i;
        }
    }
    return mask;
}
#else
int schedValue(ThreadPriority p, int lo, int hi) noexcept {
    const int mid = (lo + hi) / 2;
    switch (p) {
    case ThreadPriority::Lowest: return lo;
    case ThreadPriority::BelowNormal: return (lo + mid) / 2;
    case ThreadPriority::Normal: return mid;
    case ThreadPriority::AboveNormal: return (mid + hi) / 2;
    case ThreadPriority::Highest: return hi;
    }
    return mid;
}
Result<ThreadPriority> priorityOfPthread(pthread_t t) {
    int policy = 0;
    sched_param sp{};
    if (const int rc = pthread_getschedparam(t, &policy, &sp); rc != 0) {
        return posix::errnoError(rc, "pthread_getschedparam failed");
    }
    const int lo = sched_get_priority_min(policy);
    const int hi = sched_get_priority_max(policy);
    const int v = sp.sched_priority;
    const ThreadPriority all[] = {ThreadPriority::Lowest, ThreadPriority::BelowNormal, ThreadPriority::Normal,
                                  ThreadPriority::AboveNormal, ThreadPriority::Highest};
    ThreadPriority best = ThreadPriority::Normal;
    int bestDist = 1 << 30;
    for (auto p : all) {
        const int d = std::abs(schedValue(p, lo, hi) - v);
        if (d < bestDist) {
            bestDist = d;
            best = p;
        }
    }
    return best;
}
#endif

} // namespace

Result<ThreadPriority> currentThreadPriority() {
#if defined(__linux__)
    return priorityOfTid(currentTid());
#else
    return priorityOfPthread(pthread_self());
#endif
}

Result<u64> currentThreadAffinity() {
#if defined(__linux__)
    return affinityOfTid(currentTid());
#else
    return makeError(PlatformErrorCode::Unsupported, "macOS does not expose thread CPU affinity");
#endif
}

Result<NativeThreadHandle> openCurrentThread() {
#if defined(__linux__)
    return static_cast<NativeThreadHandle>(currentTid());
#else
    return reinterpret_cast<NativeThreadHandle>(pthread_self());
#endif
}

void closeThread(NativeThreadHandle) noexcept {
    // tid · pthread_t 는 소유하는 자원이 아니다
}

Result<void> setThreadPriority(NativeThreadHandle handle, ThreadPriority priority) {
#if defined(__linux__)
    if (::setpriority(PRIO_PROCESS, static_cast<id_t>(handle), niceOf(priority)) != 0) {
        return posix::lastError("setpriority failed");
    }
    return {};
#else
    auto t = reinterpret_cast<pthread_t>(handle);
    int policy = 0;
    sched_param sp{};
    if (const int rc = pthread_getschedparam(t, &policy, &sp); rc != 0) {
        return posix::errnoError(rc, "pthread_getschedparam failed");
    }
    sp.sched_priority = schedValue(priority, sched_get_priority_min(policy), sched_get_priority_max(policy));
    if (const int rc = pthread_setschedparam(t, policy, &sp); rc != 0) {
        return posix::errnoError(rc, "pthread_setschedparam failed");
    }
    return {};
#endif
}

Result<ThreadPriority> threadPriority(NativeThreadHandle handle) {
#if defined(__linux__)
    return priorityOfTid(static_cast<pid_t>(handle));
#else
    return priorityOfPthread(reinterpret_cast<pthread_t>(handle));
#endif
}

Result<void> setThreadAffinity(NativeThreadHandle handle, u64 mask) {
#if defined(__linux__)
    if (mask == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "affinity mask is empty");
    }
    cpu_set_t set;
    CPU_ZERO(&set);
    for (usize i = 0; i < 64; ++i) {
        if ((mask >> i) & 1u) {
            CPU_SET(i, &set);
        }
    }
    if (::sched_setaffinity(static_cast<pid_t>(handle), sizeof(set), &set) != 0) {
        return posix::lastError("sched_setaffinity failed");
    }
    return {};
#else
    (void)handle;
    (void)mask;
    return makeError(PlatformErrorCode::Unsupported, "macOS does not support thread CPU affinity");
#endif
}

Result<u64> threadAffinity(NativeThreadHandle handle) {
#if defined(__linux__)
    return affinityOfTid(static_cast<pid_t>(handle));
#else
    (void)handle;
    return makeError(PlatformErrorCode::Unsupported, "macOS does not expose thread CPU affinity");
#endif
}

Result<void> setThreadName(NativeThreadHandle handle, std::string_view name) {
#if defined(__linux__)
    // comm 은 15 바이트 + NUL. UTF-8 문자 중간에서 자르지 않는다
    std::string n(name.substr(0, 15));
    while (!n.empty() && (static_cast<unsigned char>(n.back()) & 0xC0) == 0x80) {
        n.pop_back();
    }
    if (!n.empty() && (static_cast<unsigned char>(n.back()) & 0x80) != 0) {
        n.pop_back(); // 잘린 다중 바이트 문자의 첫 바이트
    }
    const std::string path = "/proc/self/task/" + std::to_string(handle) + "/comm";
    posix::Fd fd(posix::retry([&] { return ::open(path.c_str(), O_WRONLY | O_CLOEXEC); }));
    if (!fd) {
        return posix::lastError("cannot open thread comm", path);
    }
    if (posix::retry([&] { return ::write(fd.get(), n.data(), n.size()); }) < 0) {
        return posix::lastError("writing thread comm failed", path);
    }
    return {};
#else
    if (reinterpret_cast<pthread_t>(handle) != pthread_self()) {
        return makeError(PlatformErrorCode::Unsupported, "macOS can only name the calling thread");
    }
    if (const int rc = pthread_setname_np(std::string(name.substr(0, 63)).c_str()); rc != 0) {
        return posix::errnoError(rc, "pthread_setname_np failed");
    }
    return {};
#endif
}

Result<std::string> threadName(NativeThreadHandle handle) {
#if defined(__linux__)
    auto s = posix::readTrimmed("/proc/self/task/" + std::to_string(handle) + "/comm");
    if (!s) {
        return posix::lastError("cannot read thread comm");
    }
    return *s;
#else
    char buf[64] = {};
    if (const int rc = pthread_getname_np(reinterpret_cast<pthread_t>(handle), buf, sizeof(buf)); rc != 0) {
        return posix::errnoError(rc, "pthread_getname_np failed");
    }
    return std::string(buf);
#endif
}

} // namespace platformoryta::detail::backend
