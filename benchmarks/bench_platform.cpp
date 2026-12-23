// Platformoryta 벤치마크 — 외부 프레임워크 없이 std::chrono 로 잰다.
//   platformoryta_benchmarks [--quick]
// 각 항목: 반복 N 번의 중앙값 (5 회 측정). 출력은 Markdown 표 (docs/BenchmarkResults.md 에 붙인다).
// 측정값은 기계 · 운영체제 · 빌드 구성에 따라 크게 달라진다 — 비교는 같은 환경 안에서만 의미가 있다.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <numeric>
#include <string>
#include <vector>

#include <platformoryta/platform.hpp>

using namespace platformoryta;
using Clock = std::chrono::steady_clock;

namespace {

bool quick = false;
volatile u64 sink = 0; // 최적화로 사라지지 않게

struct Row {
    std::string name;
    double nsPerOp;
    std::string note;
};
std::vector<Row> rows;

double measure(const char* name, u64 iterations, const std::function<void()>& body, std::string note = {}) {
    if (quick) {
        iterations = std::max<u64>(1, iterations / 10);
    }
    std::array<double, 5> runs{};
    body(); // 준비 (캐시 채우기)
    for (auto& r : runs) {
        const auto t0 = Clock::now();
        for (u64 i = 0; i < iterations; ++i) {
            body();
        }
        r = std::chrono::duration<double, std::nano>(Clock::now() - t0).count() / static_cast<double>(iterations);
    }
    std::sort(runs.begin(), runs.end());
    rows.push_back({name, runs[2], std::move(note)});
    return runs[2];
}

std::string human(double ns) {
    char buf[64];
    if (ns < 1e3) std::snprintf(buf, sizeof(buf), "%.1f ns", ns);
    else if (ns < 1e6) std::snprintf(buf, sizeof(buf), "%.2f µs", ns / 1e3);
    else std::snprintf(buf, sizeof(buf), "%.2f ms", ns / 1e6);
    return buf;
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--child") == 0) return 0; // 프로세스 생성 벤치마크의 자식
        if (std::strcmp(argv[i], "--quick") == 0) quick = true;
    }
    const auto tmpRoot = path::temporaryDirectory().value_or(std::filesystem::temp_directory_path()) / "platformoryta-bench";
    std::error_code ec;
    std::filesystem::remove_all(tmpRoot, ec);
    std::filesystem::create_directories(tmpRoot);

    // --- 캐시된 정보 조회
    measure("information::platformInfo() (cached)", 1'000'000, [] { sink = sink + information::platformInfo().name.size(); });
    measure("hardware::cpuInfo() (cached)", 1'000'000, [] { sink = sink + hardware::cpuInfo()->logicalCores; });
    measure("hardware::memoryInfo() (uncached)", 2'000, [] { sink = sink + hardware::memoryInfo()->availablePhysicalBytes; });
    measure("environment::variable(\"PATH\")", 100'000, [] { sink = sink + environment::variable("PATH").value_or("").size(); });
    measure("time::nativeTimestamp()", 1'000'000, [] { sink = sink + time::nativeTimestamp().ticks; });
    measure("process::currentProcessMemory()", 10'000, [] { sink = sink + process::currentProcessMemory()->residentBytes; });

    // --- 파일 시스템
    const auto small = tmpRoot / "small.txt";
    std::ofstream(small) << "hello";
    measure("filesystem::fileInfo(path)", 20'000, [&] { sink = sink + filesystem::fileInfo(small)->size; });
    measure("File::open + close", 5'000, [&] {
        auto f = filesystem::File::open(small);
        sink = sink + (f ? 1u : 0u);
    });

    // 큰 파일: 순차 읽기 (File::read 1 MiB 버퍼) vs 메모리 매핑 (페이지마다 한 바이트 접촉 · 전체 합)
    const usize bigSize = quick ? (16u << 20) : (256u << 20);
    const auto big = tmpRoot / "big.bin";
    {
        std::vector<char> chunk(1u << 20, 'x');
        std::ofstream out(big, std::ios::binary);
        for (usize i = 0; i < bigSize / chunk.size(); ++i) out.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
    }
    const double readNs = measure("File::read whole file (1 MiB buffer)", 3, [&] {
        auto f = filesystem::File::open(big);
        std::vector<std::byte> buf(1u << 20);
        u64 sum = 0;
        while (true) {
            auto n = f->read(buf);
            if (!n || *n == 0) break;
            for (usize i = 0; i < *n; i += 4096) sum += static_cast<u64>(buf[i]);
        }
        sink = sink + sum;
    }, std::to_string(bigSize >> 20) + " MiB, OS cache warm");
    const double mapNs = measure("MemoryMappedFile whole file (touch every page)", 3, [&] {
        auto m = filesystem::MemoryMappedFile::open(big, filesystem::MapAccess::ReadOnly);
        u64 sum = 0;
        const auto d = m->data();
        for (usize i = 0; i < d.size(); i += 4096) sum += static_cast<u64>(d[i]);
        sink = sink + sum;
    }, std::to_string(bigSize >> 20) + " MiB, OS cache warm");

    // --- 프로세스
    const auto self = process::currentProcessInfo()->executable;
    measure("ProcessBuilder::run (spawn + wait, trivial child)", quick ? 5 : 30, [&] {
        auto r = process::ProcessBuilder(self).arg("--child").run();
        sink = sink + (r ? 1u : 0u);
    }, "this benchmark binary with --child (exits at once)");

    // --- 파일 감시: 파일을 쓰고 이벤트를 받을 때까지
    {
        auto w = watcher::FileWatcher::create();
        if (w && w->add(tmpRoot)) {
            u64 n = 0;
            measure("FileWatcher write → event latency", quick ? 5 : 50, [&] {
                std::ofstream(tmpRoot / ("w" + std::to_string(n++) + ".txt")) << "x";
                auto ev = w->wait(std::chrono::milliseconds(2000));
                sink = sink + (ev ? ev->size() : 0u);
                while (!w->poll().empty()) {
                }
            }, "write → wait() returns, end to end");
        }
    }

    // --- 대기 정확도: 1 ms 를 요청했을 때 실제로 잔 시간
    {
        std::vector<double> slept;
        for (int i = 0; i < (quick ? 20 : 200); ++i) {
            const auto t0 = Clock::now();
            time::sleepFor(std::chrono::milliseconds(1));
            slept.push_back(std::chrono::duration<double, std::nano>(Clock::now() - t0).count());
        }
        std::sort(slept.begin(), slept.end());
        rows.push_back({"time::sleepFor(1 ms) actual (median)", slept[slept.size() / 2], ""});
        rows.push_back({"time::sleepFor(1 ms) actual (p99)", slept[slept.size() * 99 / 100], ""});
    }

    std::filesystem::remove_all(tmpRoot, ec);

    const auto& info = information::platformInfo();
    const auto cpu = hardware::cpuInfo();
    const auto& b = information::buildInfo();
    std::printf("Environment: %s, %s, %u logical cores, %s %s, Platformoryta %s (%s)\n\n", info.name.c_str(),
                cpu ? cpu->model.c_str() : "?", cpu ? cpu->logicalCores : 0u, std::string(b.compilerId).c_str(),
                std::string(b.compilerVersion).c_str(), std::string(b.sdkVersion).c_str(), b.sdkDebugBuild ? "Debug" : "Release");
    std::printf("| Benchmark | Time per op | Note |\n|---|---:|---|\n");
    for (const auto& r : rows) {
        std::printf("| %s | %s | %s |\n", r.name.c_str(), human(r.nsPerOp).c_str(), r.note.c_str());
    }
    std::printf("\nSequential read throughput: File::read %.2f GiB/s, mapped %.2f GiB/s\n",
                static_cast<double>(bigSize) / readNs / 1.073741824, static_cast<double>(bigSize) / mapNs / 1.073741824);
    return sink == 0xFFFFFFFFFFFFFFFFull ? 1 : 0;
}
