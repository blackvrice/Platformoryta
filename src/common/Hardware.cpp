// Hardware Information 모듈 — Axiontela::System 위에 캐시 계층 · SIMD · 가상 메모리를 더한다.
// x86 SIMD 는 CPUID + XGETBV 로 직접 (운영체제와 무관), ARM SIMD 는 운영체제가 알려 준다 (Backend).

#include <mutex>
#include <optional>

#include <axiontela/system/SystemInfo.hpp>

#include <platformoryta/hardware/Hardware.hpp>
#include <platformoryta/thread/Thread.hpp>

#include "internal/Backend.hpp"

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#define PLATFORMORYTA_X86 1
#if defined(_MSC_VER)
#include <intrin.h>
#else
#include <cpuid.h>
#endif
#endif

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::hardware {

namespace {

#if defined(PLATFORMORYTA_X86)
struct Regs {
    u32 a = 0, b = 0, c = 0, d = 0;
};

Regs cpuid(u32 leaf, u32 subleaf = 0) noexcept {
    Regs r;
#if defined(_MSC_VER)
    int out[4] = {};
    __cpuidex(out, static_cast<int>(leaf), static_cast<int>(subleaf));
    r.a = static_cast<u32>(out[0]);
    r.b = static_cast<u32>(out[1]);
    r.c = static_cast<u32>(out[2]);
    r.d = static_cast<u32>(out[3]);
#else
    __cpuid_count(leaf, subleaf, r.a, r.b, r.c, r.d);
#endif
    return r;
}

u64 xgetbv0() noexcept {
#if defined(_MSC_VER)
    return _xgetbv(0);
#else
    u32 lo = 0, hi = 0;
    __asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
    return (static_cast<u64>(hi) << 32) | lo;
#endif
}

void detectX86(SimdCapabilities& s) noexcept {
    const Regs l0 = cpuid(0);
    const u32 maxLeaf = l0.a;
    if (maxLeaf < 1) {
        return;
    }
    const Regs l1 = cpuid(1);
    auto bit = [](u32 v, int n) { return ((v >> n) & 1u) != 0; };
    s.set(SimdFeature::SSE, bit(l1.d, 25));
    s.set(SimdFeature::SSE2, bit(l1.d, 26));
    s.set(SimdFeature::SSE3, bit(l1.c, 0));
    s.set(SimdFeature::SSSE3, bit(l1.c, 9));
    s.set(SimdFeature::SSE41, bit(l1.c, 19));
    s.set(SimdFeature::SSE42, bit(l1.c, 20));
    s.set(SimdFeature::POPCNT, bit(l1.c, 23));
    s.set(SimdFeature::AES, bit(l1.c, 25));
    // AVX 계열은 운영체제가 YMM/ZMM 상태를 저장해야 쓸 수 있다 (OSXSAVE + XCR0)
    const bool osxsave = bit(l1.c, 27);
    const u64 xcr0 = osxsave ? xgetbv0() : 0;
    const bool ymm = (xcr0 & 0x6u) == 0x6u;
    const bool zmm = (xcr0 & 0xE6u) == 0xE6u;
    s.set(SimdFeature::AVX, ymm && bit(l1.c, 28));
    s.set(SimdFeature::F16C, ymm && bit(l1.c, 29));
    s.set(SimdFeature::FMA3, ymm && bit(l1.c, 12));
    if (maxLeaf >= 7) {
        const Regs l7 = cpuid(7, 0);
        s.set(SimdFeature::AVX2, ymm && bit(l7.b, 5));
        s.set(SimdFeature::BMI1, bit(l7.b, 3));
        s.set(SimdFeature::BMI2, bit(l7.b, 8));
        s.set(SimdFeature::SHA, bit(l7.b, 29));
        s.set(SimdFeature::AVX512F, zmm && bit(l7.b, 16));
        s.set(SimdFeature::AVX512DQ, zmm && bit(l7.b, 17));
        s.set(SimdFeature::AVX512CD, zmm && bit(l7.b, 28));
        s.set(SimdFeature::AVX512BW, zmm && bit(l7.b, 30));
        s.set(SimdFeature::AVX512VL, zmm && bit(l7.b, 31));
        s.set(SimdFeature::AVX512VNNI, zmm && bit(l7.c, 11));
        if (l7.a >= 1) {
            const Regs l71 = cpuid(7, 1);
            s.set(SimdFeature::AVXVNNI, ymm && bit(l71.a, 4));
        }
    }
}
#endif

} // namespace

Result<CpuInfo> cpuInfo() {
    static const Result<CpuInfo> cached = []() -> Result<CpuInfo> {
        const axiontela::system::CpuInfo base = axiontela::system::cpuInfo();
        CpuInfo cpu;
        cpu.vendor = base.vendor;
        cpu.model = base.brand;
        cpu.logicalCores = base.logicalCores;
        cpu.physicalCores = base.physicalCores;
        cpu.cacheLineBytes = base.cacheLineBytes;
#if defined(PLATFORMORYTA_X86)
        detectX86(cpu.simd);
#endif
        detail::backend::queryCpuDetails(cpu);
        if (cpu.logicalCores == 0) {
            cpu.logicalCores = thread::hardwareConcurrency();
        }
        if (cpu.cacheLineBytes == 0) {
            for (const auto& c : cpu.caches) {
                if (c.level == 1 && c.lineSizeBytes != 0) {
                    cpu.cacheLineBytes = c.lineSizeBytes;
                    break;
                }
            }
        }
        if (cpu.vendor.empty() && cpu.model.empty() && cpu.logicalCores == 0) {
            return makeError(PlatformErrorCode::Unavailable, "CPU information is not available");
        }
        return cpu;
    }();
    return cached;
}

Result<MemoryInfo> memoryInfo() {
    MemoryInfo mem;
    auto phys = axiontela::system::memoryInfo();
    if (!phys) {
        return std::unexpected(fromAxiontelaError(phys.error()));
    }
    mem.totalPhysicalBytes = phys->totalPhysicalBytes;
    mem.availablePhysicalBytes = phys->availablePhysicalBytes;
    mem.pageSizeBytes = pageSize();
    if (auto v = detail::backend::queryVirtualMemory(mem); !v) {
        return std::unexpected(std::move(v).error());
    }
    return mem;
}

u64 pageSize() noexcept {
    static const u64 size = detail::backend::queryPageSize();
    return size;
}

std::string_view simdFeatureName(SimdFeature f) noexcept {
    switch (f) {
    case SimdFeature::SSE: return "SSE";
    case SimdFeature::SSE2: return "SSE2";
    case SimdFeature::SSE3: return "SSE3";
    case SimdFeature::SSSE3: return "SSSE3";
    case SimdFeature::SSE41: return "SSE4.1";
    case SimdFeature::SSE42: return "SSE4.2";
    case SimdFeature::POPCNT: return "POPCNT";
    case SimdFeature::AVX: return "AVX";
    case SimdFeature::F16C: return "F16C";
    case SimdFeature::FMA3: return "FMA3";
    case SimdFeature::AVX2: return "AVX2";
    case SimdFeature::BMI1: return "BMI1";
    case SimdFeature::BMI2: return "BMI2";
    case SimdFeature::AVX512F: return "AVX-512F";
    case SimdFeature::AVX512CD: return "AVX-512CD";
    case SimdFeature::AVX512BW: return "AVX-512BW";
    case SimdFeature::AVX512DQ: return "AVX-512DQ";
    case SimdFeature::AVX512VL: return "AVX-512VL";
    case SimdFeature::AVX512VNNI: return "AVX-512VNNI";
    case SimdFeature::AVXVNNI: return "AVX-VNNI";
    case SimdFeature::AES: return "AES-NI";
    case SimdFeature::SHA: return "SHA";
    case SimdFeature::NEON: return "NEON";
    case SimdFeature::ARM_CRC32: return "CRC32";
    case SimdFeature::ARM_AES: return "ARM-AES";
    case SimdFeature::ARM_SHA2: return "ARM-SHA2";
    case SimdFeature::ARM_DOTPROD: return "DotProd";
    case SimdFeature::ARM_FP16: return "FP16";
    case SimdFeature::SVE: return "SVE";
    case SimdFeature::SVE2: return "SVE2";
    case SimdFeature::ARM_ATOMICS: return "LSE";
    case SimdFeature::Count: break;
    }
    return "Unknown";
}

std::string_view cacheTypeName(CacheType type) noexcept {
    switch (type) {
    case CacheType::Unified: return "unified";
    case CacheType::Data: return "data";
    case CacheType::Instruction: return "instruction";
    case CacheType::Unknown: break;
    }
    return "unknown";
}

} // namespace platformoryta::hardware
