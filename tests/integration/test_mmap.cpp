#include <cstring>

#include <doctest/doctest.h>

#include <platformoryta/filesystem/File.hpp>
#include <platformoryta/filesystem/MemoryMappedFile.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::filesystem;

TEST_CASE("mmap: read-only mapping sees file contents") {
    test::TempDir dir;
    test::writeText(dir / "m.bin", "memory mapped");
    auto m = MemoryMappedFile::open(dir / "m.bin", MapAccess::ReadOnly);
    PLATFORMORYTA_REQUIRE_OK(m);
    CHECK(m->isMapped());
    REQUIRE(m->size() == 13);
    CHECK(std::memcmp(m->data().data(), "memory mapped", 13) == 0);
}

TEST_CASE("mmap: read-write mapping writes through to the file") {
    test::TempDir dir;
    test::writeText(dir / "m.bin", "aaaaaaaaaa");
    {
        auto m = MemoryMappedFile::open(dir / "m.bin", MapAccess::ReadWrite);
        PLATFORMORYTA_REQUIRE_OK(m);
        std::memcpy(m->data().data() + 2, "XYZ", 3);
        PLATFORMORYTA_REQUIRE_OK(m->flush());
    }
    CHECK(test::readText(dir / "m.bin") == "aaXYZaaaaa");
}

TEST_CASE("mmap: copy-on-write mapping does not modify the file") {
    test::TempDir dir;
    test::writeText(dir / "m.bin", "original");
    {
        auto m = MemoryMappedFile::open(dir / "m.bin", MapAccess::CopyOnWrite);
        PLATFORMORYTA_REQUIRE_OK(m);
        std::memcpy(m->data().data(), "CHANGED!", 8);
        CHECK(std::memcmp(m->data().data(), "CHANGED!", 8) == 0);
    }
    CHECK(test::readText(dir / "m.bin") == "original");
}

TEST_CASE("mmap: unaligned offsets are handled internally") {
    test::TempDir dir;
    const usize gran = MemoryMappedFile::allocationGranularity();
    CHECK(gran >= 4096);
    std::string content(gran + 100, '.');
    content.replace(gran + 7, 5, "HELLO");
    test::writeText(dir / "big.bin", content);
    auto m = MemoryMappedFile::open(dir / "big.bin", MapAccess::ReadOnly, gran + 7, 5);
    PLATFORMORYTA_REQUIRE_OK(m);
    REQUIRE(m->size() == 5);
    CHECK(std::memcmp(m->data().data(), "HELLO", 5) == 0);
    auto adv = m->advise(MapAdvice::WillNeed);
    if (!adv) {
        CHECK(adv.error().code == PlatformErrorCode::Unsupported);
    }
}

TEST_CASE("mmap: invalid requests are rejected") {
    test::TempDir dir;
    test::writeText(dir / "empty.bin", "");
    auto empty = MemoryMappedFile::open(dir / "empty.bin", MapAccess::ReadOnly);
    REQUIRE(!empty);
    CHECK(empty.error().code == PlatformErrorCode::InvalidArgument);
    test::writeText(dir / "small.bin", "abc");
    auto beyond = MemoryMappedFile::open(dir / "small.bin", MapAccess::ReadOnly, 10);
    REQUIRE(!beyond);
    CHECK(beyond.error().code == PlatformErrorCode::InvalidArgument);
    auto missing = MemoryMappedFile::open(dir / "missing.bin", MapAccess::ReadOnly);
    REQUIRE(!missing);
    CHECK(missing.error().code == PlatformErrorCode::NotFound);
    File closed;
    auto bad = MemoryMappedFile::map(closed, MapAccess::ReadOnly);
    REQUIRE(!bad);
    CHECK(bad.error().code == PlatformErrorCode::InvalidHandle);
}

TEST_CASE("mmap: moving transfers the mapping") {
    test::TempDir dir;
    test::writeText(dir / "m.bin", "move");
    auto m = MemoryMappedFile::open(dir / "m.bin", MapAccess::ReadOnly);
    PLATFORMORYTA_REQUIRE_OK(m);
    MemoryMappedFile moved = std::move(*m);
    CHECK(moved.isMapped());
    CHECK(!m->isMapped()); // NOLINT(bugprone-use-after-move) 이동 후 상태를 검증한다
    moved.unmap();
    CHECK(!moved.isMapped());
}
