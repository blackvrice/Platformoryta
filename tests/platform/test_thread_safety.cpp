// 스레드 안전성: 문서에 "여러 스레드에서 불러도 된다" 고 한 API 를 동시에 부른다.
// (ThreadSanitizer 프리셋 linux-clang-tsan 에서 경합 검출 — Windows 에서는 결과 일관성만 확인한다)

#include <atomic>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include <platformoryta/platform.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;

namespace {
template <class F>
void runConcurrently(int threads, F&& body) {
    std::vector<std::thread> pool;
    std::atomic<bool> go{false};
    for (int t = 0; t < threads; ++t) {
        pool.emplace_back([&, t] {
            while (!go.load()) {
                std::this_thread::yield();
            }
            body(t);
        });
    }
    go = true;
    for (auto& th : pool) {
        th.join();
    }
}
} // namespace

TEST_CASE("thread safety: first-time cached queries race safely") {
    std::atomic<int> failures{0};
    runConcurrently(8, [&](int) {
        for (int i = 0; i < 50; ++i) {
            if (information::platformInfo().name.empty() || !hardware::cpuInfo() || hardware::pageSize() == 0) {
                ++failures;
            }
            (void)information::capabilities();
            (void)information::runtimeEnvironment();
        }
    });
    CHECK(failures == 0);
}

TEST_CASE("thread safety: environment reads and writes are serialized") {
    std::atomic<int> failures{0};
    runConcurrently(8, [&](int t) {
        const std::string name = "PLATFORMORYTA_TS_" + std::to_string(t);
        for (int i = 0; i < 200; ++i) {
            const std::string value = std::to_string(i);
            if (!environment::setVariable(name, value)) {
                ++failures;
            }
            if (environment::variable(name) != value) {
                ++failures;
            }
            if (!environment::variables()) {
                ++failures;
            }
        }
        (void)environment::removeVariable(name);
    });
    CHECK(failures == 0);
}

TEST_CASE("thread safety: concurrent child processes do not leak handles into each other") {
    std::atomic<int> failures{0};
    runConcurrently(6, [&](int t) {
        for (int i = 0; i < 5; ++i) {
            const std::string token = "t" + std::to_string(t) + "-" + std::to_string(i);
            auto r = process::ProcessBuilder(test::childExecutable()).arg("cat").input(token).timeout(std::chrono::seconds(30)).run();
            // 다른 스레드의 자식이 우리 stdin 쓰기 끝을 물려받으면 cat 이 EOF 를 보지 못해 시간 초과가 난다
            if (!r || r->timedOut || r->standardOutput != token) {
                ++failures;
            }
        }
    });
    CHECK(failures == 0);
}

TEST_CASE("thread safety: one watcher fed from many threads") {
    test::TempDir dir;
    auto w = watcher::FileWatcher::create();
    PLATFORMORYTA_REQUIRE_OK(w);
    PLATFORMORYTA_REQUIRE_OK(w->add(dir.path()));
    runConcurrently(4, [&](int t) {
        for (int i = 0; i < 20; ++i) {
            test::writeText(dir / ("f" + std::to_string(t) + "_" + std::to_string(i)), "x");
        }
    });
    std::atomic<bool> stop{false};
    std::thread poller([&] {
        while (!stop) {
            (void)w->poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    stop = true;
    poller.join();
    w->stop();
    CHECK(!w->running());
}
