#include <doctest/doctest.h>

#include <platformoryta/process/Process.hpp>

using platformoryta::process::quoteWindowsArgument;

// CommandLineToArgvW · MSVC CRT 규칙: 따옴표 앞 역슬래시는 두 배 + 1, 끝의 역슬래시는 두 배
TEST_CASE("process: Windows argument quoting follows the CRT parsing rules") {
    CHECK(quoteWindowsArgument("plain") == "plain");
    CHECK(quoteWindowsArgument("") == "\"\"");
    CHECK(quoteWindowsArgument("with space") == "\"with space\"");
    CHECK(quoteWindowsArgument("tab\there") == "\"tab\there\"");
    CHECK(quoteWindowsArgument("say \"hi\"") == "\"say \\\"hi\\\"\"");
    CHECK(quoteWindowsArgument("C:\\dir\\") == "C:\\dir\\");             // 공백 없으면 그대로
    CHECK(quoteWindowsArgument("C:\\my dir\\") == "\"C:\\my dir\\\\\""); // 끝 역슬래시 두 배
    CHECK(quoteWindowsArgument("a\\\"b") == "\"a\\\\\\\"b\"");          // a\"b → "a\\\"b"
    CHECK(quoteWindowsArgument("한글 인자") == "\"한글 인자\"");
}

TEST_CASE("process: priority names are stable") {
    using platformoryta::process::ProcessPriority;
    CHECK(platformoryta::process::processPriorityName(ProcessPriority::Normal) == "normal");
    CHECK(platformoryta::process::processPriorityName(ProcessPriority::Idle) == "idle");
}

TEST_CASE("process: builder records arguments and environment changes without running anything") {
    platformoryta::process::ProcessBuilder b("tool");
    b.arg("a").args({"b", "c d"});
    CHECK(b.arguments().size() == 3);
    CHECK(b.arguments()[2] == "c d");
    CHECK(b.executable() == std::filesystem::path("tool"));
}
