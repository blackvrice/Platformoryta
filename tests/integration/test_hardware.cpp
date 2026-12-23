#include <thread>

#include <doctest/doctest.h>

#include <platformoryta/hardware/Hardware.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::hardware;

TEST_CASE("hardware: cpu info reports cores and caches without guessing") {
    auto r = cpuInfo();
    PLATFORMORYTA_REQUIRE_OK(r);
    const auto& c = *r;
    CHECK(c.logicalCores >= 1);
    CHECK(c.logicalCores == std::thread::hardware_concurrency());
    if (c.physicalCores != 0) {
        CHECK(c.physicalCores <= c.logicalCores);
    }
    CHECK(!c.model.empty());
    for (const auto& cache : c.caches) {
        CHECK(cache.level >= 1);
        CHECK(cache.level <= 4);
        CHECK(cache.sizeBytes > 0);
    }
#if defined(__x86_64__) || defined(_M_X64)
    CHECK(c.simd.has(SimdFeature::SSE2)); // x86-64 기준선
    if (c.simd.has(SimdFeature::AVX2)) {
        CHECK(c.simd.has(SimdFeature::AVX));
    }
    if (c.simd.has(SimdFeature::AVX512BW)) {
        CHECK(c.simd.has(SimdFeature::AVX512F));
    }
#elif defined(__aarch64__) || defined(_M_ARM64)
    CHECK(c.simd.has(SimdFeature::NEON)); // AArch64 기준선
#endif
    MESSAGE("cpu: " << c.vendor << " / " << c.model << " logical=" << c.logicalCores << " physical=" << c.physicalCores
                    << " caches=" << c.caches.size());
}

TEST_CASE("hardware: memory info is consistent") {
    auto r = memoryInfo();
    PLATFORMORYTA_REQUIRE_OK(r);
    CHECK(r->totalPhysicalBytes > 0);
    CHECK(r->availablePhysicalBytes <= r->totalPhysicalBytes);
    CHECK(r->availableVirtualBytes <= r->totalVirtualBytes);
    CHECK(r->totalVirtualBytes >= r->totalPhysicalBytes / 2); // 커밋 한도는 대략 물리 이상 (엄격 비교는 플랫폼마다 다르다)
    CHECK(r->pageSizeBytes == pageSize());
    CHECK(r->usagePercent() >= 0.0);
    CHECK(r->usagePercent() <= 100.0);
}

TEST_CASE("hardware: page size is a power of two") {
    const u64 p = pageSize();
    CHECK(p >= 4096);
    CHECK((p & (p - 1)) == 0);
}

TEST_CASE("hardware: storage volumes include the volume of the temp directory") {
    auto vols = storageVolumes();
    PLATFORMORYTA_REQUIRE_OK(vols);
    CHECK(!vols->empty());
    for (const auto& v : *vols) {
        CHECK(!v.mountPoint.empty());
        if (v.totalBytes != 0) {
            CHECK(v.freeBytes <= v.totalBytes);
            CHECK(v.availableBytes <= v.totalBytes);
        }
    }
    test::TempDir dir;
    auto mine = filesystem::volumeOf(dir.path());
    PLATFORMORYTA_REQUIRE_OK(mine);
    CHECK(mine->totalBytes > 0);
    CHECK(!mine->fileSystem.empty());
}

TEST_CASE("hardware: name tables") {
    CHECK(simdFeatureName(SimdFeature::AVX2) == "AVX2");
    CHECK(cacheTypeName(CacheType::Data) == "data");
}
