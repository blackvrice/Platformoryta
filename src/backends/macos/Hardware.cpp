// macOS Backend — 하드웨어 (sysctl hw.* · hw.perflevel* · hw.optional.* · vm.swapusage).

#include <mach/mach.h>
#include <sys/sysctl.h>
#include <unistd.h>

#include "MacCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace hardware;

namespace {
u64 sysU64(const char* name) {
    if (auto v = posix::sysctlValue<i64>(name)) {
        return static_cast<u64>(*v);
    }
    if (auto v32 = posix::sysctlValue<i32>(name)) {
        return static_cast<u64>(*v32);
    }
    return 0;
}
bool sysFlag(const char* name) {
    return posix::sysctlValue<i32>(name).value_or(0) != 0;
}
void addCache(CpuInfo& cpu, u32 level, CacheType type, u64 size, u32 line, u32 count) {
    if (size == 0) {
        return;
    }
    CacheInfo c;
    c.level = level;
    c.type = type;
    c.sizeBytes = size;
    c.lineSizeBytes = line;
    c.count = count;
    cpu.caches.push_back(c);
}
} // namespace

void queryCpuDetails(CpuInfo& cpu) {
    cpu.affinitySupported = false;
    if (cpu.model.empty()) {
        cpu.model = posix::sysctlString("machdep.cpu.brand_string");
    }
    if (cpu.vendor.empty()) {
        const std::string v = posix::sysctlString("machdep.cpu.vendor");
        cpu.vendor = v.empty() ? std::string("Apple") : v;
    }
    if (cpu.physicalCores == 0) {
        cpu.physicalCores = static_cast<u32>(sysU64("hw.physicalcpu"));
    }
    cpu.packages = static_cast<u32>(sysU64("hw.packages"));
    const u32 line = static_cast<u32>(sysU64("hw.cachelinesize"));
    cpu.caches.clear();
    // Apple Silicon: 성능 단계 (P · E 코어) 별 캐시. hw.perflevelN.l1dcachesize · l2cachesize · cpusperl2
    const u64 levels = sysU64("hw.nperflevels");
    if (levels > 0) {
        for (u64 i = 0; i < levels; ++i) {
            const std::string p = "hw.perflevel" + std::to_string(i) + ".";
            const u32 cores = static_cast<u32>(sysU64((p + "physicalcpu").c_str()));
            const u32 perL2 = static_cast<u32>(sysU64((p + "cpusperl2").c_str()));
            addCache(cpu, 1, CacheType::Data, sysU64((p + "l1dcachesize").c_str()), line, cores);
            addCache(cpu, 1, CacheType::Instruction, sysU64((p + "l1icachesize").c_str()), line, cores);
            addCache(cpu, 2, CacheType::Unified, sysU64((p + "l2cachesize").c_str()), line, perL2 != 0 ? cores / perL2 : 0);
        }
    } else {
        addCache(cpu, 1, CacheType::Data, sysU64("hw.l1dcachesize"), line, 0);
        addCache(cpu, 1, CacheType::Instruction, sysU64("hw.l1icachesize"), line, 0);
        addCache(cpu, 2, CacheType::Unified, sysU64("hw.l2cachesize"), line, 0);
        addCache(cpu, 3, CacheType::Unified, sysU64("hw.l3cachesize"), line, 0);
    }
#if defined(__aarch64__)
    cpu.simd.set(SimdFeature::NEON, sysFlag("hw.optional.AdvSIMD") || sysFlag("hw.optional.neon"));
    cpu.simd.set(SimdFeature::ARM_CRC32, sysFlag("hw.optional.armv8_crc32"));
    cpu.simd.set(SimdFeature::ARM_AES, sysFlag("hw.optional.arm.FEAT_AES"));
    cpu.simd.set(SimdFeature::ARM_SHA2, sysFlag("hw.optional.arm.FEAT_SHA256"));
    cpu.simd.set(SimdFeature::ARM_DOTPROD, sysFlag("hw.optional.arm.FEAT_DotProd"));
    cpu.simd.set(SimdFeature::ARM_FP16, sysFlag("hw.optional.arm.FEAT_FP16") || sysFlag("hw.optional.neon_fp16"));
    cpu.simd.set(SimdFeature::ARM_ATOMICS, sysFlag("hw.optional.arm.FEAT_LSE") || sysFlag("hw.optional.armv8_1_atomics"));
    cpu.simd.set(SimdFeature::SVE, sysFlag("hw.optional.arm.FEAT_SVE"));
    cpu.simd.set(SimdFeature::SVE2, sysFlag("hw.optional.arm.FEAT_SVE2"));
#else
    (void)sysFlag;
#endif
}

Result<void> queryVirtualMemory(MemoryInfo& mem) {
    xsw_usage swap{};
    usize size = sizeof(swap);
    if (::sysctlbyname("vm.swapusage", &swap, &size, nullptr, 0) != 0) {
        return posix::lastError("sysctl(vm.swapusage) failed");
    }
    mem.totalVirtualBytes = mem.totalPhysicalBytes + swap.xsu_total;
    mem.availableVirtualBytes = mem.availablePhysicalBytes + swap.xsu_avail;
    return {};
}

u64 queryPageSize() noexcept {
    const long p = ::sysconf(_SC_PAGESIZE);
    return p > 0 ? static_cast<u64>(p) : 0;
}

u64 queryAllocationGranularity() noexcept {
    return queryPageSize();
}

} // namespace platformoryta::detail::backend
