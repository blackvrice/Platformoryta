#include <thread>

#include <doctest/doctest.h>

#include <platformoryta/information/PlatformInfo.hpp>
#include <platformoryta/thread/Thread.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::thread;

TEST_CASE("thread: ids differ between threads") {
    const auto mine = thread::currentThreadId();
    ThreadId other = 0;
    std::thread t([&] { other = thread::currentThreadId(); });
    t.join();
    CHECK(mine != 0);
    CHECK(other != 0);
    CHECK(mine != other);
    CHECK(hardwareConcurrency() >= 1);
    yield();
}

TEST_CASE("thread: naming round trips (UTF-8)") {
    std::thread t([] {
        auto set = thread::setCurrentThreadName("worker-작업");
        if (!information::capabilities().has(information::Capability::ThreadNaming)) {
            REQUIRE(!set);
            CHECK(set.error().code == PlatformErrorCode::Unsupported);
            return;
        }
        PLATFORMORYTA_REQUIRE_OK(set);
        auto name = thread::currentThreadName();
        PLATFORMORYTA_REQUIRE_OK(name);
#if defined(__linux__)
        CHECK(*name == std::string("worker-작업").substr(0, 15)); // Linux 는 15 바이트 제한 (문자 경계는 Axiontela 가 맞춘다)
#else
        CHECK(*name == "worker-작업");
#endif
        const auto info = currentThreadInfo();
        CHECK(info.id == thread::currentThreadId());
    });
    t.join();
}

TEST_CASE("thread: priority and affinity on a worker thread") {
    std::thread t([] {
        auto set = thread::setCurrentThreadPriority(ThreadPriority::BelowNormal);
        PLATFORMORYTA_CHECK_OK(set);
        if (set) {
            auto p = thread::currentThreadPriority();
            PLATFORMORYTA_REQUIRE_OK(p);
            CHECK(*p == ThreadPriority::BelowNormal);
        }
        auto aff = thread::setCurrentThreadAffinity(1);
        if (information::capabilities().has(information::Capability::ThreadAffinity)) {
            PLATFORMORYTA_CHECK_OK(aff);
            auto got = thread::currentThreadAffinity();
            PLATFORMORYTA_REQUIRE_OK(got);
            CHECK(*got == 1);
        } else {
            REQUIRE(!aff);
            CHECK(aff.error().code == PlatformErrorCode::Unsupported);
        }
        auto zero = thread::setCurrentThreadAffinity(0);
        CHECK(!zero);
    });
    t.join();
}

TEST_CASE("thread: ThreadHandle refers to the current thread") {
    auto h = ThreadHandle::current();
    PLATFORMORYTA_REQUIRE_OK(h);
    CHECK(h->valid());
    CHECK(h->id() == thread::currentThreadId());
    auto p = h->priority();
    PLATFORMORYTA_CHECK_OK(p);
    ThreadHandle moved = std::move(*h);
    CHECK(moved.valid());
}
