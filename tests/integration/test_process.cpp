#include <chrono>

#include <doctest/doctest.h>

#include <platformoryta/filesystem/FileSystem.hpp>
#include <platformoryta/process/Process.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::process;
using namespace std::chrono_literals;

namespace {
ProcessBuilder child() {
    return ProcessBuilder(test::childExecutable());
}
std::string normalizeNewlines(std::string s) {
    std::erase(s, '\r');
    return s;
}
} // namespace

TEST_CASE("process: arguments are passed verbatim without a shell") {
    auto r = child().args({"echo-args", "plain", "with space", "quote\"inside", "back\\slash\\", "", "한글 😀", "$HOME",
                           "%PATH%", "a&b|c>d"})
                 .run();
    PLATFORMORYTA_REQUIRE_OK(r);
    CHECK(r->status.success());
    CHECK(normalizeNewlines(r->standardOutput) ==
          "plain\nwith space\nquote\"inside\nback\\slash\\\n\n한글 😀\n$HOME\n%PATH%\na&b|c>d\n");
}

TEST_CASE("process: exit codes, stderr and stdin") {
    auto code = child().args({"stderr", "oops", "exit", "7"}).run();
    PLATFORMORYTA_REQUIRE_OK(code);
    CHECK(code->status.reason == ProcessExitStatus::Reason::Exited);
    CHECK(code->status.code == 7);
    CHECK(!code->status.success());
    CHECK(code->standardError == "oops");
    CHECK(code->standardOutput.empty());

    std::string big(200'000, 'q');
    big += "end";
    auto cat = child().arg("cat").input(big).run();
    PLATFORMORYTA_REQUIRE_OK(cat);
    CHECK(cat->standardOutput == big);
}

TEST_CASE("process: large output on both pipes does not deadlock") {
    auto r = child().args({"spam", "3000000"}).timeout(60s).run();
    PLATFORMORYTA_REQUIRE_OK(r);
    CHECK(!r->timedOut);
    CHECK(r->standardOutput.size() == 3'000'000);
    CHECK(r->standardError.size() == 3'000'000);
}

TEST_CASE("process: output beyond maxOutputBytes is truncated, not buffered unbounded") {
    auto r = child().args({"spam", "1000000"}).maxOutputBytes(1000).run();
    PLATFORMORYTA_REQUIRE_OK(r);
    CHECK(r->outputTruncated);
    CHECK(r->standardOutput.size() == 1000);
    CHECK(r->status.success()); // 자식은 막히지 않고 끝까지 쓴다
}

TEST_CASE("process: stderr can be merged into stdout") {
    auto r = child().args({"stderr", "E", "echo-args", "O"}).mergeErrorIntoOutput().run();
    PLATFORMORYTA_REQUIRE_OK(r);
    CHECK(normalizeNewlines(r->standardOutput) == "EO\n");
    CHECK(r->standardError.empty());
}

TEST_CASE("process: timeout kills the child and reports it") {
    const auto start = std::chrono::steady_clock::now();
    auto r = child().args({"sleep", "30000"}).timeout(300ms).run();
    const auto took = std::chrono::steady_clock::now() - start;
    PLATFORMORYTA_REQUIRE_OK(r);
    CHECK(r->timedOut);
    CHECK(!r->status.success());
    CHECK(took < 10s);
}

TEST_CASE("process: environment changes and clearing") {
    auto set = child().args({"env", "PLATFORMORYTA_CHILD_VAR"}).setEnvironment("PLATFORMORYTA_CHILD_VAR", "값 1").run();
    PLATFORMORYTA_REQUIRE_OK(set);
    CHECK(normalizeNewlines(set->standardOutput) == "값 1\n");

    auto removed = child().args({"env", "PATH"}).removeEnvironment("PATH").run();
    PLATFORMORYTA_REQUIRE_OK(removed);
    CHECK(normalizeNewlines(removed->standardOutput) == "<unset>\n");

    auto cleared = child().args({"env", "PLATFORMORYTA_ONLY"}).clearEnvironment().setEnvironment("PLATFORMORYTA_ONLY", "x").run();
    PLATFORMORYTA_REQUIRE_OK(cleared);
    CHECK(normalizeNewlines(cleared->standardOutput) == "x\n");

    auto bad = child().setEnvironment("BAD=NAME", "x").run();
    REQUIRE(!bad);
    CHECK(bad.error().code == PlatformErrorCode::InvalidArgument);
}

TEST_CASE("process: working directory (including a Unicode one)") {
    test::TempDir dir;
    const auto sub = dir / test::unicodeName();
    std::filesystem::create_directory(sub);
    auto r = child().arg("cwd").workingDirectory(sub).run();
    PLATFORMORYTA_REQUIRE_OK(r);
    auto expected = filesystem::canonical(sub);
    PLATFORMORYTA_REQUIRE_OK(expected);
    auto got = filesystem::canonical(filesystem::fromUtf8(normalizeNewlines(r->standardOutput).substr(
        0, normalizeNewlines(r->standardOutput).size() - 1)));
    PLATFORMORYTA_REQUIRE_OK(got);
    CHECK(*got == *expected);

    auto missing = child().arg("cwd").workingDirectory(dir / "missing").run();
    REQUIRE(!missing);
    CHECK(missing.error().code == PlatformErrorCode::NotFound);
}

TEST_CASE("process: spawn, interact, wait and query") {
    auto p = child().arg("cat").standardInput(StreamMode::Pipe).standardOutput(StreamMode::Pipe).spawn();
    PLATFORMORYTA_REQUIRE_OK(p);
    CHECK(p->valid());
    CHECK(p->id() != 0);
    CHECK(p->id() != currentProcessId());
    auto running = p->tryWait();
    PLATFORMORYTA_REQUIRE_OK(running);
    CHECK(!running->has_value());
    auto mem = p->memoryUsage();
    PLATFORMORYTA_REQUIRE_OK(mem);
    CHECK(mem->residentBytes > 0);
    auto byPid = processMemory(p->id());
    PLATFORMORYTA_REQUIRE_OK(byPid);
    PLATFORMORYTA_REQUIRE_OK(p->writeInput("ping"));
    p->closeInput();
    auto status = p->wait();
    PLATFORMORYTA_REQUIRE_OK(status);
    CHECK(status->success());
    CHECK(p->takeOutput() == "ping");
    // 끝난 뒤에도 wait 는 같은 결과
    auto again = p->wait();
    PLATFORMORYTA_REQUIRE_OK(again);
    CHECK(*again == *status);
}

TEST_CASE("process: terminate and kill end a running child") {
    auto p = child().args({"sleep", "30000"}).spawn();
    PLATFORMORYTA_REQUIRE_OK(p);
    PLATFORMORYTA_REQUIRE_OK(p->kill());
    auto st = p->waitFor(10s);
    PLATFORMORYTA_REQUIRE_OK(st);
    REQUIRE(st->has_value());
    CHECK(!(*st)->success());

    auto q = child().args({"sleep", "30000"}).spawn();
    PLATFORMORYTA_REQUIRE_OK(q);
    PLATFORMORYTA_REQUIRE_OK(q->terminate());
    auto st2 = q->waitFor(10s);
    PLATFORMORYTA_REQUIRE_OK(st2);
    CHECK(st2->has_value());

    auto timeout = child().args({"sleep", "2000"}).spawn();
    PLATFORMORYTA_REQUIRE_OK(timeout);
    auto none = timeout->waitFor(50ms);
    PLATFORMORYTA_REQUIRE_OK(none);
    CHECK(!none->has_value());
    PLATFORMORYTA_REQUIRE_OK(timeout->kill());
    PLATFORMORYTA_REQUIRE_OK(timeout->wait());
}

TEST_CASE("process: priority and affinity on a child") {
    auto p = child().args({"sleep", "2000"}).priority(ProcessPriority::BelowNormal).spawn();
    PLATFORMORYTA_REQUIRE_OK(p);
    PLATFORMORYTA_CHECK_OK(p->setPriority(ProcessPriority::Idle));
    auto aff = p->setAffinity(1);
#if defined(__APPLE__)
    REQUIRE(!aff);
    CHECK(aff.error().code == PlatformErrorCode::Unsupported);
#else
    PLATFORMORYTA_CHECK_OK(aff);
#endif
    auto zero = p->setAffinity(0);
    REQUIRE(!zero);
    CHECK((zero.error().code == PlatformErrorCode::InvalidArgument || zero.error().code == PlatformErrorCode::Unsupported));
    PLATFORMORYTA_REQUIRE_OK(p->kill());
    PLATFORMORYTA_REQUIRE_OK(p->wait());
}

TEST_CASE("process: missing executables and invalid arguments") {
    auto missing = ProcessBuilder("platformoryta-definitely-missing-tool").run();
    REQUIRE(!missing);
    CHECK(missing.error().code == PlatformErrorCode::NotFound);
    auto nul = child().arg(std::string("a\0b", 3)).run();
    REQUIRE(!nul);
    CHECK(nul.error().code == PlatformErrorCode::InvalidArgument);
    Process empty;
    CHECK(!empty.valid());
    auto w = empty.wait();
    REQUIRE(!w);
    CHECK(w.error().code == PlatformErrorCode::InvalidHandle);
}

TEST_CASE("process: current process information") {
    auto info = currentProcessInfo();
    PLATFORMORYTA_REQUIRE_OK(info);
    CHECK(info->id == currentProcessId());
    CHECK(info->executable.is_absolute());
    CHECK(!info->name.empty());
    CHECK(!info->arguments.empty());
    auto mem = currentProcessMemory();
    PLATFORMORYTA_REQUIRE_OK(mem);
    CHECK(mem->residentBytes > 0);
    // 커널의 CPU 시간은 틱 단위일 수 있다 (Linux 10 ms) — 값이 잡힐 때까지 조금 일한다
    auto cpu = currentProcessCpuTimes();
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (cpu && (cpu->user + cpu->kernel).count() == 0 && std::chrono::steady_clock::now() < until) {
        cpu = currentProcessCpuTimes();
    }
    PLATFORMORYTA_REQUIRE_OK(cpu);
    CHECK((cpu->user + cpu->kernel).count() > 0);
    auto prio = currentProcessPriority();
    PLATFORMORYTA_REQUIRE_OK(prio);
    // 테스트 러너가 우선순위를 바꿔 띄울 수 있다 (GitHub Windows = BelowNormal, macOS = High) — 정확한 값은 가정하지 않는다
    CHECK(*prio >= ProcessPriority::Idle);
    CHECK(*prio <= ProcessPriority::Realtime);
    auto aff = currentProcessAffinity();
#if defined(__APPLE__)
    REQUIRE(!aff);
    CHECK(aff.error().code == PlatformErrorCode::Unsupported);
#else
    PLATFORMORYTA_REQUIRE_OK(aff);
    CHECK(*aff != 0);
#endif
    CpuUsageMeter meter;
    PLATFORMORYTA_REQUIRE_OK(meter.sample());
    volatile double sink = 0;
    for (int i = 0; i < 2'000'000; ++i) {
        sink = sink + i * 0.5;
    }
    auto pct = meter.sample();
    PLATFORMORYTA_REQUIRE_OK(pct);
    CHECK(*pct >= 0.0);
    CHECK(*pct <= 100.0);
}

TEST_CASE("process: findExecutable resolves through PATH only") {
#if defined(_WIN32)
    auto cmd = findExecutable("cmd");
    PLATFORMORYTA_REQUIRE_OK(cmd);
    CHECK(cmd->is_absolute());
#else
    auto sh = findExecutable("sh");
    PLATFORMORYTA_REQUIRE_OK(sh);
    CHECK(sh->is_absolute());
#endif
    auto none = findExecutable("platformoryta-definitely-missing-tool");
    REQUIRE(!none);
    CHECK(none.error().code == PlatformErrorCode::NotFound);
    auto rel = findExecutable("no-such-dir/tool"); // 경로가 있으면 PATH 를 보지 않고 그 경로만
    REQUIRE(!rel);
    CHECK(rel.error().code == PlatformErrorCode::NotFound);
    auto empty = findExecutable("");
    REQUIRE(!empty);
    CHECK(empty.error().code == PlatformErrorCode::InvalidArgument);
}
