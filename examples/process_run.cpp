// 외부 프로그램 실행 (셸 없이) 과 출력 수집.
//   platformoryta_example_process_run <program> [args...]

#include <cstdio>

#include <platformoryta/process/Process.hpp>

int main(int argc, char** argv) {
    using namespace platformoryta;
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <program> [args...]\n", argv[0]);
        return 2;
    }
    process::ProcessBuilder builder(argv[1]);
    for (int i = 2; i < argc; ++i) {
        builder.arg(argv[i]);
    }
    builder.timeout(std::chrono::seconds(30));
    auto result = builder.run();
    if (!result) {
        std::fprintf(stderr, "error: %s\n", result.error().describe().c_str());
        return 1;
    }
    std::fwrite(result->standardOutput.data(), 1, result->standardOutput.size(), stdout);
    std::fwrite(result->standardError.data(), 1, result->standardError.size(), stderr);
    std::printf("[exit %d%s, %lld ms]\n", result->status.code, result->timedOut ? ", timed out" : "",
                static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(result->elapsed).count()));
    return result->status.success() ? 0 : 1;
}
