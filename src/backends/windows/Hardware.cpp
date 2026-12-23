// Windows Backend — 하드웨어 (GetLogicalProcessorInformationEx · GlobalMemoryStatusEx · IsProcessorFeaturePresent).

#include <map>
#include <memory>
#include <vector>

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace hardware;

void queryCpuDetails(CpuInfo& cpu) {
    cpu.affinitySupported = true;
    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &len);
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && len > 0) {
        std::vector<std::byte> buf(len);
        auto* first = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf.data());
        if (GetLogicalProcessorInformationEx(RelationAll, first, &len)) {
            u32 cores = 0;
            u32 packages = 0;
            std::map<std::pair<u32, CacheType>, CacheInfo> caches;
            for (DWORD off = 0; off < len;) {
                auto* e = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf.data() + off);
                if (e->Size == 0) {
                    break;
                }
                switch (e->Relationship) {
                case RelationProcessorCore: ++cores; break;
                case RelationProcessorPackage: ++packages; break;
                case RelationCache: {
                    const CACHE_RELATIONSHIP& c = e->Cache;
                    CacheType type = CacheType::Unknown;
                    switch (c.Type) {
                    case CacheUnified: type = CacheType::Unified; break;
                    case CacheInstruction: type = CacheType::Instruction; break;
                    case CacheData: type = CacheType::Data; break;
                    default: break;
                    }
                    auto& ci = caches[{static_cast<u32>(c.Level), type}];
                    ci.level = c.Level;
                    ci.type = type;
                    ci.sizeBytes = c.CacheSize;
                    ci.lineSizeBytes = c.LineSize;
                    ci.associativity = c.Associativity;
                    ++ci.count;
                    break;
                }
                default: break;
                }
                off += e->Size;
            }
            if (cpu.physicalCores == 0) {
                cpu.physicalCores = cores;
            }
            cpu.packages = packages;
            cpu.caches.clear();
            for (auto& [key, ci] : caches) {
                cpu.caches.push_back(ci);
            }
        }
    }
#if defined(_M_ARM64)
    // PF_ARM_* (winnt.h). 오래된 SDK 에 없는 값은 숫자로
    auto pf = [](DWORD f) { return IsProcessorFeaturePresent(f) != FALSE; };
    cpu.simd.set(SimdFeature::NEON, pf(19));          // PF_ARM_NEON_INSTRUCTIONS_AVAILABLE
    cpu.simd.set(SimdFeature::ARM_CRC32, pf(31));     // PF_ARM_V8_CRC32_INSTRUCTIONS_AVAILABLE
    cpu.simd.set(SimdFeature::ARM_AES, pf(30));       // PF_ARM_V8_CRYPTO_INSTRUCTIONS_AVAILABLE
    cpu.simd.set(SimdFeature::ARM_SHA2, pf(30));
    cpu.simd.set(SimdFeature::ARM_ATOMICS, pf(34));   // PF_ARM_V81_ATOMIC_INSTRUCTIONS_AVAILABLE
    cpu.simd.set(SimdFeature::ARM_DOTPROD, pf(43));   // PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE
    cpu.simd.set(SimdFeature::SVE, pf(46));           // PF_ARM_SVE_INSTRUCTIONS_AVAILABLE
    cpu.simd.set(SimdFeature::SVE2, pf(47));          // PF_ARM_SVE2_INSTRUCTIONS_AVAILABLE
#endif
}

Result<void> queryVirtualMemory(MemoryInfo& mem) {
    MEMORYSTATUSEX s{};
    s.dwLength = sizeof(s);
    if (!GlobalMemoryStatusEx(&s)) {
        return win::lastError("GlobalMemoryStatusEx failed");
    }
    mem.totalVirtualBytes = s.ullTotalPageFile; // 커밋 한도 (물리 + 페이지 파일)
    mem.availableVirtualBytes = s.ullAvailPageFile;
    return {};
}

u64 queryPageSize() noexcept {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    return si.dwPageSize;
}

u64 queryAllocationGranularity() noexcept {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    return si.dwAllocationGranularity;
}

} // namespace platformoryta::detail::backend
