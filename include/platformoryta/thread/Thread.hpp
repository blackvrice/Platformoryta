#pragma once
// 스레드 플랫폼 기능 (Thread Platform 모듈). docs/API.md "thread"
//
// 운영체제에 직접 접근해야 하는 스레드 기능만 다룬다. 스레드 풀 · 작업 스케줄러 · 동기화 도구는 Axiontela (Task · Threading) 와
// 표준 라이브러리를 쓴다. 현재 스레드의 이름 · 우선순위 · affinity · ID 는 Axiontela::Threading 을 그대로 쓰고 (중복 구현 없음),
// Axiontela 에 없는 조회 (우선순위 · affinity 읽기) 와 다른 스레드 제어 (ThreadHandle) 를 더한다.
//
//   using namespace platformoryta::thread;
//   (void)setCurrentThreadName("io-worker");
//   auto prio = currentThreadPriority();
//   auto self = ThreadHandle::current();       // 다른 스레드에 넘겨 우선순위 · affinity 를 바꿀 수 있다
//
// 플랫폼 제한: macOS 는 affinity 를 지원하지 않고 (Unsupported), 이름은 자기 스레드만 바꿀 수 있다.
// Linux 의 스레드 우선순위는 스레드별 nice 값이다 (Axiontela 와 같은 대응: Lowest 10 · BelowNormal 5 · Normal 0 · AboveNormal -5 · Highest -10).
// 스레드 안전: current* 함수는 호출한 스레드에만 작용한다. ThreadHandle 은 이동 전용 RAII (Windows 는 복제한 HANDLE 을 닫는다).

#include <cstdint>
#include <string>
#include <string_view>

#include <axiontela/threading/Thread.hpp>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::thread {

using ThreadId = u64;
using ThreadPriority = axiontela::threading::ThreadPriority; // Axiontela 의 타입을 그대로 쓴다

// Windows HANDLE · pthread_t (정수로). ThreadHandle 이 소유한다
using NativeThreadHandle = std::uintptr_t;

[[nodiscard]] PLATFORMORYTA_API ThreadId currentThreadId() noexcept;
[[nodiscard]] PLATFORMORYTA_API Result<void> setCurrentThreadName(std::string_view name);
[[nodiscard]] PLATFORMORYTA_API Result<std::string> currentThreadName();
[[nodiscard]] PLATFORMORYTA_API Result<void> setCurrentThreadPriority(ThreadPriority priority);
[[nodiscard]] PLATFORMORYTA_API Result<ThreadPriority> currentThreadPriority();
[[nodiscard]] PLATFORMORYTA_API Result<void> setCurrentThreadAffinity(u64 cpuMask);
[[nodiscard]] PLATFORMORYTA_API Result<u64> currentThreadAffinity();
// 다른 실행 가능한 스레드에 CPU 를 양보 (std::this_thread::yield)
PLATFORMORYTA_API void yield() noexcept;
// 논리 프로세서 수 (0 대신 최소 1)
[[nodiscard]] PLATFORMORYTA_API unsigned hardwareConcurrency() noexcept;

struct ThreadInfo {
    ThreadId id = 0;
    std::string name;
    ThreadPriority priority = ThreadPriority::Normal;
    bool priorityKnown = false;
    u64 affinityMask = 0; // 0 = 알 수 없음 · 미지원
};
[[nodiscard]] PLATFORMORYTA_API ThreadInfo currentThreadInfo();

// 스레드를 가리키는 핸들. 다른 스레드에서 그 스레드의 우선순위 · affinity · 이름을 바꿀 때 쓴다.
// 핸들이 가리키는 스레드가 끝난 뒤에 쓰면: Windows 는 오류 (핸들은 유효하다), POSIX 는 정의되지 않은 동작 — 수명은 호출자가 보장한다.
class ThreadHandle {
public:
    ThreadHandle() noexcept = default;
    ThreadHandle(const ThreadHandle&) = delete;
    ThreadHandle& operator=(const ThreadHandle&) = delete;
    PLATFORMORYTA_API ThreadHandle(ThreadHandle&& other) noexcept;
    PLATFORMORYTA_API ThreadHandle& operator=(ThreadHandle&& other) noexcept;
    PLATFORMORYTA_API ~ThreadHandle();

    [[nodiscard]] PLATFORMORYTA_API static Result<ThreadHandle> current();

    [[nodiscard]] ThreadId id() const noexcept { return m_id; }
    [[nodiscard]] NativeThreadHandle nativeHandle() const noexcept { return m_native; }
    [[nodiscard]] bool valid() const noexcept { return m_valid; }

    [[nodiscard]] PLATFORMORYTA_API Result<void> setPriority(ThreadPriority priority);
    [[nodiscard]] PLATFORMORYTA_API Result<ThreadPriority> priority() const;
    [[nodiscard]] PLATFORMORYTA_API Result<void> setAffinity(u64 cpuMask);
    [[nodiscard]] PLATFORMORYTA_API Result<u64> affinity() const;
    [[nodiscard]] PLATFORMORYTA_API Result<void> setName(std::string_view name);
    [[nodiscard]] PLATFORMORYTA_API Result<std::string> name() const;

private:
    NativeThreadHandle m_native = 0;
    ThreadId m_id = 0;
    bool m_valid = false;
};

} // namespace platformoryta::thread
