// Linux Backend — 하드웨어 (sysfs 캐시 · 토폴로지, /proc/meminfo, getauxval HWCAP).

#include <map>
#include <set>
#include <utility>

#include <unistd.h>
#if defined(__aarch64__) || defined(__arm__)
#include <sys/auxv.h>
#endif

#include "../posix/PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace hardware;
namespace stdfs = std::filesystem;

namespace {

// "32K" · "1024K" · "8M" → 바이트
u64 parseSize(std::string_view s) noexcept {
    s = trim(s);
    if (s.empty()) {
        return 0;
    }
    u64 mult = 1;
    const char last = s.back();
    if (last == 'K' || last == 'k') {
        mult = 1024;
        s.remove_suffix(1);
    } else if (last == 'M' || last == 'm') {
        mult = 1024ull * 1024;
        s.remove_suffix(1);
    } else if (last == 'G' || last == 'g') {
        mult = 1024ull * 1024 * 1024;
        s.remove_suffix(1);
    }
    return parseNumber<u64>(s).value_or(0) * mult;
}

std::string readAttr(const stdfs::path& p) {
    return posix::readTrimmed(p.string()).value_or("");
}

// /sys/devices/system/cpu/cpuN/cache/indexM — shared_cpu_list 로 같은 캐시를 한 번만 센다
void readCaches(CpuInfo& cpu) {
    struct Key {
        u32 level;
        CacheType type;
        auto operator<=>(const Key&) const = default;
    };
    std::map<Key, CacheInfo> caches;
    std::map<Key, std::set<std::string>> seen; // 공유 CPU 목록으로 같은 물리 캐시 판별
    std::error_code ec;
    for (const auto& cpuDir : stdfs::directory_iterator("/sys/devices/system/cpu", ec)) {
        const std::string name = cpuDir.path().filename().string();
        if (name.size() < 4 || !name.starts_with("cpu") || !parseNumber<u32>(name.substr(3))) {
            continue;
        }
        std::error_code ec2;
        for (const auto& idx : stdfs::directory_iterator(cpuDir.path() / "cache", ec2)) {
            if (!idx.path().filename().string().starts_with("index")) {
                continue;
            }
            const auto level = parseNumber<u32>(readAttr(idx.path() / "level"));
            if (!level) {
                continue;
            }
            const std::string t = readAttr(idx.path() / "type");
            const CacheType type = t == "Data"          ? CacheType::Data
                                   : t == "Instruction" ? CacheType::Instruction
                                   : t == "Unified"     ? CacheType::Unified
                                                        : CacheType::Unknown;
            const Key key{*level, type};
            auto& ci = caches[key];
            ci.level = *level;
            ci.type = type;
            if (ci.sizeBytes == 0) {
                ci.sizeBytes = parseSize(readAttr(idx.path() / "size"));
                ci.lineSizeBytes = parseNumber<u32>(readAttr(idx.path() / "coherency_line_size")).value_or(0);
                ci.associativity = parseNumber<u32>(readAttr(idx.path() / "ways_of_associativity")).value_or(0);
            }
            const std::string shared = readAttr(idx.path() / "shared_cpu_list");
            if (shared.empty()) {
                ci.count = 0; // 공유 정보가 없으면 개수를 모른다
                continue;
            }
            if (seen[key].insert(shared).second) {
                ++ci.count;
            }
        }
    }
    cpu.caches.clear();
    for (auto& [k, ci] : caches) {
        cpu.caches.push_back(ci);
    }
}

void readTopology(CpuInfo& cpu) {
    std::set<std::string> packages;
    std::set<std::string> cores;
    std::error_code ec;
    for (const auto& cpuDir : stdfs::directory_iterator("/sys/devices/system/cpu", ec)) {
        const std::string name = cpuDir.path().filename().string();
        if (name.size() < 4 || !name.starts_with("cpu") || !parseNumber<u32>(name.substr(3))) {
            continue;
        }
        const std::string pkg = readAttr(cpuDir.path() / "topology" / "physical_package_id");
        const std::string core = readAttr(cpuDir.path() / "topology" / "core_cpus_list");
        const std::string coreAlt = core.empty() ? readAttr(cpuDir.path() / "topology" / "thread_siblings_list") : core;
        if (!pkg.empty() && pkg != "-1") {
            packages.insert(pkg);
        }
        if (!coreAlt.empty()) {
            cores.insert(coreAlt);
        }
    }
    if (!packages.empty()) {
        cpu.packages = static_cast<u32>(packages.size());
    }
    if (cpu.physicalCores == 0 && !cores.empty()) {
        cpu.physicalCores = static_cast<u32>(cores.size());
    }
}

#if defined(__aarch64__)
void readArmFeatures(CpuInfo& cpu) {
    const unsigned long hw = ::getauxval(AT_HWCAP);
    const unsigned long hw2 = ::getauxval(AT_HWCAP2);
    // asm/hwcap.h 비트 (커널 ABI — 바뀌지 않는다)
    cpu.simd.set(SimdFeature::NEON, (hw & (1ul << 1)) != 0);       // HWCAP_ASIMD
    cpu.simd.set(SimdFeature::ARM_AES, (hw & (1ul << 3)) != 0);    // HWCAP_AES
    cpu.simd.set(SimdFeature::ARM_SHA2, (hw & (1ul << 6)) != 0);   // HWCAP_SHA2
    cpu.simd.set(SimdFeature::ARM_CRC32, (hw & (1ul << 7)) != 0);  // HWCAP_CRC32
    cpu.simd.set(SimdFeature::ARM_ATOMICS, (hw & (1ul << 8)) != 0);// HWCAP_ATOMICS
    cpu.simd.set(SimdFeature::ARM_FP16, (hw & (1ul << 10)) != 0);  // HWCAP_ASIMDHP
    cpu.simd.set(SimdFeature::ARM_DOTPROD, (hw & (1ul << 20)) != 0);// HWCAP_ASIMDDP
    cpu.simd.set(SimdFeature::SVE, (hw & (1ul << 22)) != 0);       // HWCAP_SVE
    cpu.simd.set(SimdFeature::SVE2, (hw2 & (1ul << 1)) != 0);      // HWCAP2_SVE2
}
#elif defined(__arm__)
void readArmFeatures(CpuInfo& cpu) {
    const unsigned long hw = ::getauxval(AT_HWCAP);
    const unsigned long hw2 = ::getauxval(AT_HWCAP2);
    cpu.simd.set(SimdFeature::NEON, (hw & (1ul << 12)) != 0);      // HWCAP_NEON
    cpu.simd.set(SimdFeature::ARM_AES, (hw2 & (1ul << 0)) != 0);   // HWCAP2_AES
    cpu.simd.set(SimdFeature::ARM_SHA2, (hw2 & (1ul << 3)) != 0);  // HWCAP2_SHA2
    cpu.simd.set(SimdFeature::ARM_CRC32, (hw2 & (1ul << 4)) != 0); // HWCAP2_CRC32
}
#endif

// /proc/meminfo 값 (kB) → 바이트
std::map<std::string, u64, std::less<>> readMeminfo() {
    std::map<std::string, u64, std::less<>> out;
    auto content = posix::readSmallFile("/proc/meminfo");
    if (!content) {
        return out;
    }
    for (auto line : split(*content, '\n')) {
        const usize colon = line.find(':');
        if (colon == std::string_view::npos) {
            continue;
        }
        auto value = trim(line.substr(colon + 1));
        u64 mult = 1;
        if (value.ends_with("kB")) {
            mult = 1024;
            value = trim(value.substr(0, value.size() - 2));
        }
        if (auto n = parseNumber<u64>(value)) {
            out.emplace(std::string(line.substr(0, colon)), *n * mult);
        }
    }
    return out;
}

// ARM 의 /proc/cpuinfo 는 이름 대신 MIDR 필드 (implementer · part) 만 준다. 아는 Arm 코어는 이름으로, 나머지는 식별자 그대로.
std::string armModelName(std::string_view cpuinfo) {
    std::string_view implementer;
    std::string_view part;
    for (auto line : split(cpuinfo, '\n')) {
        const usize colon = line.find(':');
        if (colon == std::string_view::npos) {
            continue;
        }
        if (implementer.empty() && line.starts_with("CPU implementer")) {
            implementer = trim(line.substr(colon + 1));
        } else if (part.empty() && line.starts_with("CPU part")) {
            part = trim(line.substr(colon + 1));
        }
    }
    if (implementer.empty() || part.empty()) {
        return {};
    }
    if (implementer == "0x41") {
        constexpr std::pair<std::string_view, std::string_view> kArmCores[] = {
            {"0xd03", "Cortex-A53"},  {"0xd05", "Cortex-A55"},  {"0xd07", "Cortex-A57"},  {"0xd08", "Cortex-A72"},
            {"0xd0b", "Cortex-A76"},  {"0xd0c", "Neoverse-N1"}, {"0xd40", "Neoverse-V1"}, {"0xd49", "Neoverse-N2"},
            {"0xd4f", "Neoverse-V2"},
        };
        for (const auto& [id, name] : kArmCores) {
            if (part == id) {
                return "ARM " + std::string(name);
            }
        }
    }
    return "ARM implementer " + std::string(implementer) + " part " + std::string(part);
}

} // namespace

void queryCpuDetails(CpuInfo& cpu) {
    cpu.affinitySupported = true;
    readCaches(cpu);
    readTopology(cpu);
#if defined(__aarch64__) || defined(__arm__)
    readArmFeatures(cpu);
    if (cpu.vendor.empty()) {
        cpu.vendor = "ARM";
    }
#endif
    if (cpu.model.empty()) {
        // ARM /proc/cpuinfo 에는 "model name" 이 없을 수 있다 — 장치 트리 모델 (보드 이름) 은 CPU 모델이 아니라 쓰지 않는다
        if (auto info = posix::readSmallFile("/proc/cpuinfo")) {
            for (auto line : split(*info, '\n')) {
                if (line.starts_with("model name") || line.starts_with("Processor")) {
                    const usize colon = line.find(':');
                    if (colon != std::string_view::npos) {
                        cpu.model = std::string(trim(line.substr(colon + 1)));
                        break;
                    }
                }
            }
            if (cpu.model.empty()) {
                cpu.model = armModelName(*info);
            }
        }
    }
}

Result<void> queryVirtualMemory(MemoryInfo& mem) {
    const auto m = readMeminfo();
    auto get = [&](std::string_view k) -> std::optional<u64> {
        auto it = m.find(k);
        return it == m.end() ? std::nullopt : std::optional<u64>(it->second);
    };
    const auto total = get("MemTotal");
    const auto avail = get("MemAvailable");
    const auto swapTotal = get("SwapTotal");
    const auto swapFree = get("SwapFree");
    if (!total || !swapTotal || !swapFree) {
        return makeError(PlatformErrorCode::Unavailable, "/proc/meminfo is missing MemTotal or swap fields");
    }
    mem.totalVirtualBytes = *total + *swapTotal;
    if (avail) {
        mem.availableVirtualBytes = *avail + *swapFree;
    }
    return {};
}

u64 queryPageSize() noexcept {
    const long p = ::sysconf(_SC_PAGESIZE);
    return p > 0 ? static_cast<u64>(p) : 0;
}

u64 queryAllocationGranularity() noexcept {
    return queryPageSize(); // mmap 오프셋 정렬 단위 = 페이지
}

} // namespace platformoryta::detail::backend
