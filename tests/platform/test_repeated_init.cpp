// 반복 초기화: 캐시된 조회 · RAII 객체를 여러 번 만들고 없애도 상태가 같고 오류가 없어야 한다.

#include <doctest/doctest.h>

#include <platformoryta/platform.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;

TEST_CASE("repeated init: cached queries are stable") {
    const auto first = hardware::cpuInfo();
    PLATFORMORYTA_REQUIRE_OK(first);
    for (int i = 0; i < 100; ++i) {
        auto again = hardware::cpuInfo();
        PLATFORMORYTA_REQUIRE_OK(again);
        CHECK(again->model == first->model);
        CHECK(again->logicalCores == first->logicalCores);
        CHECK(&information::platformInfo() == &information::platformInfo());
    }
}

TEST_CASE("repeated init: watchers, notifiers and libraries can be created and destroyed repeatedly") {
    test::TempDir dir;
    for (int i = 0; i < 25; ++i) {
        auto w = watcher::FileWatcher::create();
        PLATFORMORYTA_REQUIRE_OK(w);
        PLATFORMORYTA_REQUIRE_OK(w->add(dir.path()));
        // 소멸이 곧 정지 (스레드 합류 · 핸들 해제)
    }
    for (int i = 0; i < 25; ++i) {
        auto lib = library::DynamicLibrary::load(test::testLibrary());
        PLATFORMORYTA_REQUIRE_OK(lib);
        auto add = lib->function<int(int, int)>("platformoryta_test_add");
        PLATFORMORYTA_REQUIRE_OK(add);
        CHECK((*add)(i, 1) == i + 1);
    }
    if (power::powerCapabilities().suspendResumeNotifications) {
        for (int i = 0; i < 10; ++i) {
            auto n = power::PowerNotifier::create([](power::PowerEvent) {});
            PLATFORMORYTA_REQUIRE_OK(n);
        }
    }
}

TEST_CASE("repeated init: many short child processes") {
    for (int i = 0; i < 20; ++i) {
        auto r = process::ProcessBuilder(test::childExecutable()).args({"exit", "3"}).run();
        PLATFORMORYTA_REQUIRE_OK(r);
        CHECK(r->status.code == 3);
    }
}
