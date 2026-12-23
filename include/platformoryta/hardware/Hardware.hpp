#pragma once
// 하드웨어 정보 (Hardware Information 모듈). docs/API.md "hardware"
//
//   using namespace platformoryta::hardware;
//   if (auto cpu = cpuInfo()) {
//       std::println("{} / {} cores ({} logical)", cpu->model, cpu->physicalCores, cpu->logicalCores);
//       if (cpu->simd.has(SimdFeature::AVX2)) { ... }
//   }
//   if (auto mem = memoryInfo()) std::println("{:.1f}% used", mem->usagePercent());
//   auto vols = storageVolumes();                       // = filesystem::volumes()
//
// GPU 정보는 Graphics SDK 의 책임이라 다루지 않는다.
// Axiontela 연동: vendor · 모델 · 코어 수 · 캐시 라인은 axiontela::system::cpuInfo(), 물리 메모리는 axiontela::system::memoryInfo()
// 에서 가져온다. 이 모듈은 Axiontela 에 없는 캐시 계층 · SIMD · 가상 메모리 · 페이지 크기 · 저장 장치를 더한다.
// 운영체제가 정확히 주지 않는 값은 추정하지 않는다: 0 / 빈 문자열 / 빈 목록 = 알 수 없음.
// 캐시 정책: cpuInfo 는 바뀌지 않으므로 첫 호출에서 캐시한다. memoryInfo · 저장 공간은 매번 조회한다.
// 스레드 안전: 모든 함수가 재진입 가능.

#include <string>
#include <vector>

#include <platformoryta/error/PlatformError.hpp>
#include <platformoryta/filesystem/Volume.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::hardware {

enum class CacheType : u8 { Unknown, Unified, Data, Instruction };

struct CacheInfo {
    u32 level = 0;               // 1 · 2 · 3
    CacheType type = CacheType::Unknown;
    u64 sizeBytes = 0;           // 캐시 한 개의 크기
    u32 lineSizeBytes = 0;       // 0 = 알 수 없음
    u32 associativity = 0;       // 0 = 알 수 없음 (0xFF 완전 연관은 0xFF 그대로)
    u32 count = 0;               // 시스템 전체의 같은 캐시 개수 (0 = 알 수 없음)
};

enum class SimdFeature : u32 {
    // x86
    SSE = 0, SSE2, SSE3, SSSE3, SSE41, SSE42, POPCNT, AVX, F16C, FMA3, AVX2, BMI1, BMI2,
    AVX512F, AVX512CD, AVX512BW, AVX512DQ, AVX512VL, AVX512VNNI, AVXVNNI, AES, SHA,
    // ARM
    NEON = 32, ARM_CRC32, ARM_AES, ARM_SHA2, ARM_DOTPROD, ARM_FP16, SVE, SVE2, ARM_ATOMICS,
    Count
};

struct SimdCapabilities {
    u64 bits = 0;
    [[nodiscard]] constexpr bool has(SimdFeature f) const noexcept { return (bits >> static_cast<u32>(f)) & 1u; }
    constexpr void set(SimdFeature f, bool on = true) noexcept {
        const u64 m = u64{1} << static_cast<u32>(f);
        bits = on ? (bits | m) : (bits & ~m);
    }
};

struct CpuInfo {
    std::string vendor;        // "GenuineIntel" · "AuthenticAMD" · "Apple" · "ARM" (모르면 빈 문자열)
    std::string model;         // 사람이 읽는 모델 이름
    u32 logicalCores = 0;      // 운영체제가 보는 논리 프로세서 수
    u32 physicalCores = 0;     // 0 = 알 수 없음
    u32 packages = 0;          // 물리 소켓 수 (0 = 알 수 없음)
    u32 cacheLineBytes = 0;    // 0 = 알 수 없음
    std::vector<CacheInfo> caches; // 레벨 · 종류별 하나씩 (모르면 비어 있음)
    SimdCapabilities simd;     // 실행 시점 감지 (운영체제가 AVX 상태 저장을 켰는지까지 확인한다 — XGETBV)
    bool affinitySupported = false; // 이 운영체제에서 스레드 · 프로세스 CPU affinity 를 설정할 수 있는가
};

struct MemoryInfo {
    u64 totalPhysicalBytes = 0;
    u64 availablePhysicalBytes = 0;
    // 가상 메모리 = 시스템 커밋 한도 (물리 + 페이지 파일/스왑). Windows ullTotalPageFile/ullAvailPageFile,
    // Linux MemTotal+SwapTotal / MemAvailable+SwapFree, macOS 물리 + vm.swapusage
    u64 totalVirtualBytes = 0;
    u64 availableVirtualBytes = 0;
    u64 pageSizeBytes = 0;

    // 물리 메모리 사용률 0~100 (total 이 0 이면 0)
    [[nodiscard]] constexpr f64 usagePercent() const noexcept {
        return totalPhysicalBytes == 0 ? 0.0
                                       : 100.0 * static_cast<f64>(totalPhysicalBytes - availablePhysicalBytes) /
                                             static_cast<f64>(totalPhysicalBytes);
    }
};

// 처음 한 번 조회하고 캐시한다. 실패는 vendor · 모델 · 코어 수를 모두 얻지 못했을 때만
[[nodiscard]] PLATFORMORYTA_API Result<CpuInfo> cpuInfo();
[[nodiscard]] PLATFORMORYTA_API Result<MemoryInfo> memoryInfo();
[[nodiscard]] PLATFORMORYTA_API u64 pageSize() noexcept; // 캐시됨
[[nodiscard]] PLATFORMORYTA_API std::string_view simdFeatureName(SimdFeature feature) noexcept;
[[nodiscard]] PLATFORMORYTA_API std::string_view cacheTypeName(CacheType type) noexcept;

// 저장 장치 (filesystem::volumes 와 같다 — 한 곳에서 구현)
[[nodiscard]] inline Result<std::vector<filesystem::VolumeInfo>> storageVolumes(bool includeVirtual = false) {
    return filesystem::volumes(includeVirtual);
}

} // namespace platformoryta::hardware
