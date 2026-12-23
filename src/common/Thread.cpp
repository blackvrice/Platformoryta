// Thread Platform 모듈 — 현재 스레드 기능은 Axiontela::Threading 으로, 조회 · 다른 스레드 제어는 Backend 로.

#include <thread>
#include <utility>

#include <axiontela/threading/Thread.hpp>

#include <platformoryta/thread/Thread.hpp>

#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::thread {

namespace be = detail::backend;

ThreadId currentThreadId() noexcept {
    return axiontela::threading::currentThreadId();
}

Result<void> setCurrentThreadName(std::string_view name) {
    if (name.find('\0') != std::string_view::npos) {
        return makeError(PlatformErrorCode::InvalidArgument, "thread name contains NUL");
    }
    return fromAxiontela(axiontela::threading::setCurrentThreadName(name));
}

Result<std::string> currentThreadName() {
    return fromAxiontela(axiontela::threading::currentThreadName());
}

Result<void> setCurrentThreadPriority(ThreadPriority priority) {
#if defined(__APPLE__)
    // Axiontela 0.3.0 은 macOS 에서 setpriority(PRIO_PROCESS, 0) 을 쓴다 — 스레드가 아니라 프로세스 전체의 nice 가 바뀐다
    auto self = be::openCurrentThread();
    if (!self) {
        return std::unexpected(std::move(self).error());
    }
    return be::setThreadPriority(*self, priority);
#else
    return fromAxiontela(axiontela::threading::setCurrentThreadPriority(priority));
#endif
}

Result<ThreadPriority> currentThreadPriority() {
    return be::currentThreadPriority();
}

Result<void> setCurrentThreadAffinity(u64 cpuMask) {
    if (cpuMask == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "affinity mask is empty");
    }
    return fromAxiontela(axiontela::threading::setCurrentThreadAffinity(cpuMask));
}

Result<u64> currentThreadAffinity() {
    return be::currentThreadAffinity();
}

void yield() noexcept {
    std::this_thread::yield();
}

unsigned hardwareConcurrency() noexcept {
    return axiontela::threading::hardwareThreads();
}

ThreadInfo currentThreadInfo() {
    ThreadInfo info;
    info.id = currentThreadId();
    if (auto n = currentThreadName()) {
        info.name = std::move(*n);
    }
    if (auto p = currentThreadPriority()) {
        info.priority = *p;
        info.priorityKnown = true;
    }
    if (auto a = currentThreadAffinity()) {
        info.affinityMask = *a;
    }
    return info;
}

// --- ThreadHandle --------------------------------------------------------------------------------
ThreadHandle::ThreadHandle(ThreadHandle&& o) noexcept
    : m_native(std::exchange(o.m_native, 0)), m_id(std::exchange(o.m_id, 0)), m_valid(std::exchange(o.m_valid, false)) {}

ThreadHandle& ThreadHandle::operator=(ThreadHandle&& o) noexcept {
    if (this != &o) {
        if (m_valid) {
            be::closeThread(m_native);
        }
        m_native = std::exchange(o.m_native, 0);
        m_id = std::exchange(o.m_id, 0);
        m_valid = std::exchange(o.m_valid, false);
    }
    return *this;
}

ThreadHandle::~ThreadHandle() {
    if (m_valid) {
        be::closeThread(m_native);
    }
}

Result<ThreadHandle> ThreadHandle::current() {
    auto h = be::openCurrentThread();
    if (!h) {
        return std::unexpected(std::move(h).error());
    }
    ThreadHandle t;
    t.m_native = *h;
    t.m_id = currentThreadId();
    t.m_valid = true;
    return t;
}

namespace {
std::unexpected<PlatformError> invalidThread() {
    return makeError(PlatformErrorCode::InvalidHandle, "thread handle is empty");
}
} // namespace

Result<void> ThreadHandle::setPriority(ThreadPriority priority) {
    if (!m_valid) return invalidThread();
    return be::setThreadPriority(m_native, priority);
}

Result<ThreadPriority> ThreadHandle::priority() const {
    if (!m_valid) return invalidThread();
    return be::threadPriority(m_native);
}

Result<void> ThreadHandle::setAffinity(u64 cpuMask) {
    if (!m_valid) return invalidThread();
    if (cpuMask == 0) {
        return makeError(PlatformErrorCode::InvalidArgument, "affinity mask is empty");
    }
    return be::setThreadAffinity(m_native, cpuMask);
}

Result<u64> ThreadHandle::affinity() const {
    if (!m_valid) return invalidThread();
    return be::threadAffinity(m_native);
}

Result<void> ThreadHandle::setName(std::string_view name) {
    if (!m_valid) return invalidThread();
    if (name.find('\0') != std::string_view::npos) {
        return makeError(PlatformErrorCode::InvalidArgument, "thread name contains NUL");
    }
    return be::setThreadName(m_native, name);
}

Result<std::string> ThreadHandle::name() const {
    if (!m_valid) return invalidThread();
    return be::threadName(m_native);
}

} // namespace platformoryta::thread
