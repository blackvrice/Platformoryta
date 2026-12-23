// 자원 누수: 많이 만들고 없앤 뒤 프로세스의 핸들 수 (Windows) · 열린 fd 수 (Linux) 가 늘지 않아야 한다.
// macOS 는 proc_pidinfo 로 fd 수를 센다. 측정할 수 없는 플랫폼에서는 MESSAGE 로 미검증을 남긴다.

#include <doctest/doctest.h>

#include <platformoryta/platform.hpp>

#include "TestSupport.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <filesystem>
#elif defined(__APPLE__)
#include <libproc.h>
#include <unistd.h>
#endif

using namespace platformoryta;

namespace {
std::optional<long> openHandleCount() {
#if defined(_WIN32)
    DWORD n = 0;
    if (GetProcessHandleCount(GetCurrentProcess(), &n)) {
        return static_cast<long>(n);
    }
    return std::nullopt;
#elif defined(__linux__)
    std::error_code ec;
    long n = 0;
    for (auto it = std::filesystem::directory_iterator("/proc/self/fd", ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        ++n;
    }
    return ec ? std::nullopt : std::optional<long>(n);
#elif defined(__APPLE__)
    const int bytes = proc_pidinfo(getpid(), PROC_PIDLISTFDS, 0, nullptr, 0);
    return bytes > 0 ? std::optional<long>(bytes / static_cast<int>(sizeof(proc_fdinfo))) : std::nullopt;
#else
    return std::nullopt;
#endif
}

template <class F>
void checkNoLeak(const char* what, F&& body) {
    body(); // 한 번 데워서 지연 초기화 (캐시 · 스레드 풀) 를 측정에서 뺀다
    const auto before = openHandleCount();
    if (!before) {
        MESSAGE(what << ": handle count is not measurable on this platform (unverified)");
        body();
        return;
    }
    for (int i = 0; i < 30; ++i) {
        body();
    }
    const auto after = openHandleCount();
    REQUIRE(after.has_value());
    // 운영체제 · 런타임이 내부적으로 잡는 소수의 핸들 변동 (스레드 풀 등) 은 허용한다
    CHECK_MESSAGE(*after - *before <= 8, what << ": handles before=" << *before << " after=" << *after);
}
} // namespace

TEST_CASE("resource leak: files, locks and mappings") {
    test::TempDir dir;
    test::writeText(dir / "f", "0123456789");
    checkNoLeak("file", [&] {
        auto f = filesystem::File::open(dir / "f", {.access = filesystem::FileAccess::ReadWrite});
        REQUIRE(f);
        auto l = filesystem::FileLock::acquire(*f, filesystem::LockMode::Exclusive);
        REQUIRE(l);
        auto m = filesystem::MemoryMappedFile::map(*f, filesystem::MapAccess::ReadOnly);
        REQUIRE(m);
    });
}

TEST_CASE("resource leak: child processes with pipes") {
    checkNoLeak("process", [&] {
        auto r = process::ProcessBuilder(test::childExecutable()).arg("cat").input("abc").run();
        REQUIRE(r);
        CHECK(r->standardOutput == "abc");
    });
    checkNoLeak("killed process", [&] {
        auto p = process::ProcessBuilder(test::childExecutable()).args({"sleep", "10000"}).standardOutput(process::StreamMode::Pipe).spawn();
        REQUIRE(p);
        REQUIRE(p->kill());
        REQUIRE(p->wait());
    });
}

TEST_CASE("resource leak: watchers and libraries") {
    test::TempDir dir;
    checkNoLeak("watcher", [&] {
        auto w = watcher::FileWatcher::create();
        REQUIRE(w);
        REQUIRE(w->add(dir.path()));
    });
    checkNoLeak("library", [&] {
        auto lib = library::DynamicLibrary::load(test::testLibrary());
        REQUIRE(lib);
    });
    checkNoLeak("directory listing", [&] {
        auto l = filesystem::listDirectory(dir.path(), {.recursive = true});
        REQUIRE(l);
    });
}
