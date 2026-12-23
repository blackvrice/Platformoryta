#include <array>
#include <cstring>
#include <thread>

#include <doctest/doctest.h>

#include <platformoryta/filesystem/File.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::filesystem;

namespace {
std::span<const std::byte> bytes(std::string_view s) {
    return std::as_bytes(std::span<const char>(s.data(), s.size()));
}
FileOpenOptions rw(FileCreation c) {
    FileOpenOptions o;
    o.access = FileAccess::ReadWrite;
    o.creation = c;
    return o;
}
} // namespace

TEST_CASE("file: create, write, seek, read, size, resize") {
    test::TempDir dir;
    auto f = File::open(dir / "f.bin", rw(FileCreation::CreateNew));
    PLATFORMORYTA_REQUIRE_OK(f);
    CHECK(f->isOpen());
    PLATFORMORYTA_REQUIRE_OK(f->writeAll(bytes("hello world")));
    auto size = f->size();
    PLATFORMORYTA_REQUIRE_OK(size);
    CHECK(*size == 11);
    auto pos = f->seek(6);
    PLATFORMORYTA_REQUIRE_OK(pos);
    CHECK(*pos == 6);
    std::array<std::byte, 16> buf{};
    auto n = f->read(buf);
    PLATFORMORYTA_REQUIRE_OK(n);
    CHECK(*n == 5);
    CHECK(std::memcmp(buf.data(), "world", 5) == 0);
    auto eof = f->read(buf);
    PLATFORMORYTA_REQUIRE_OK(eof);
    CHECK(*eof == 0);
    PLATFORMORYTA_REQUIRE_OK(f->resize(5));
    CHECK(f->size().value() == 5);
    PLATFORMORYTA_REQUIRE_OK(f->flush());
    auto info = f->info();
    PLATFORMORYTA_REQUIRE_OK(info);
    CHECK(info->size == 5);
    f->close();
    CHECK(!f->isOpen());
    CHECK(test::readText(dir / "f.bin") == "hello");
}

TEST_CASE("file: positional I/O uses its own offset") {
    test::TempDir dir;
    auto f = File::open(dir / "p.bin", rw(FileCreation::CreateAlways));
    PLATFORMORYTA_REQUIRE_OK(f);
    PLATFORMORYTA_REQUIRE_OK(f->writeAll(bytes("0123456789")));
    PLATFORMORYTA_REQUIRE_OK(f->seek(2));
    auto w = f->writeAt(8, bytes("XY"));
    PLATFORMORYTA_REQUIRE_OK(w);
    std::array<std::byte, 3> buf{};
    auto r = f->readAt(7, buf);
    PLATFORMORYTA_REQUIRE_OK(r);
    CHECK(*r == 3);
    CHECK(std::memcmp(buf.data(), "7XY", 3) == 0);
    auto cur = f->seek(0, SeekOrigin::Current);
    PLATFORMORYTA_REQUIRE_OK(cur);
#if defined(_WIN32)
    CHECK(*cur == 10); // 문서화된 Windows 제한: OVERLAPPED 오프셋 입출력이 파일 포인터를 범위 끝으로 옮긴다
#else
    CHECK(*cur == 2);
#endif
}

TEST_CASE("file: creation dispositions") {
    test::TempDir dir;
    auto missing = File::open(dir / "none");
    REQUIRE(!missing);
    CHECK(missing.error().code == PlatformErrorCode::NotFound);
    test::writeText(dir / "exists", "abc");
    auto dup = File::open(dir / "exists", rw(FileCreation::CreateNew));
    REQUIRE(!dup);
    CHECK(dup.error().code == PlatformErrorCode::AlreadyExists);
    auto trunc = File::open(dir / "exists", rw(FileCreation::TruncateExisting));
    PLATFORMORYTA_REQUIRE_OK(trunc);
    CHECK(trunc->size().value() == 0);
    trunc->close();
    auto oa = File::open(dir / "new", rw(FileCreation::OpenAlways));
    PLATFORMORYTA_REQUIRE_OK(oa);
}

TEST_CASE("file: append mode always writes at the end") {
    test::TempDir dir;
    test::writeText(dir / "log", "a");
    FileOpenOptions o;
    o.access = FileAccess::Write;
    o.creation = FileCreation::OpenExisting;
    o.append = true;
    auto f = File::open(dir / "log", o);
    PLATFORMORYTA_REQUIRE_OK(f);
    PLATFORMORYTA_REQUIRE_OK(f->writeAll(bytes("b")));
    PLATFORMORYTA_REQUIRE_OK(f->writeAll(bytes("c")));
    f->close();
    CHECK(test::readText(dir / "log") == "abc");
}

TEST_CASE("file: operations on a closed file are InvalidHandle") {
    File f;
    std::array<std::byte, 4> buf{};
    auto r = f.read(buf);
    REQUIRE(!r);
    CHECK(r.error().code == PlatformErrorCode::InvalidHandle);
    auto s = f.size();
    REQUIRE(!s);
    CHECK(s.error().code == PlatformErrorCode::InvalidHandle);
}

TEST_CASE("file: release and adopt transfer ownership") {
    test::TempDir dir;
    auto f = File::open(dir / "x", rw(FileCreation::CreateAlways));
    PLATFORMORYTA_REQUIRE_OK(f);
    const NativeFileHandle h = f->release();
    CHECK(h != kInvalidFileHandle);
    CHECK(!f->isOpen());
    File adopted = File::adopt(h);
    CHECK(adopted.isOpen());
    PLATFORMORYTA_REQUIRE_OK(adopted.writeAll(bytes("ok")));
}

TEST_CASE("file: exclusive lock conflicts are reported as ResourceBusy / false") {
    test::TempDir dir;
    test::writeText(dir / "lock", "0123456789");
    auto a = File::open(dir / "lock", rw(FileCreation::OpenExisting));
    auto b = File::open(dir / "lock", rw(FileCreation::OpenExisting));
    PLATFORMORYTA_REQUIRE_OK(a);
    PLATFORMORYTA_REQUIRE_OK(b);
    {
        auto lock = FileLock::acquire(*a, LockMode::Exclusive);
        PLATFORMORYTA_REQUIRE_OK(lock);
        CHECK(lock->owns());
        auto other = b->tryLock(LockMode::Exclusive);
        PLATFORMORYTA_REQUIRE_OK(other);
        CHECK(!*other);
        auto busy = FileLock::tryAcquire(*b, LockMode::Shared);
        REQUIRE(!busy);
        CHECK(busy.error().code == PlatformErrorCode::ResourceBusy);
    }
    // 잠금이 풀리면 다른 핸들이 잡을 수 있다
    auto later = FileLock::tryAcquire(*b, LockMode::Exclusive);
    PLATFORMORYTA_REQUIRE_OK(later);
}

TEST_CASE("file: shared locks coexist; byte ranges are independent") {
    test::TempDir dir;
    test::writeText(dir / "lock", std::string(100, 'x'));
    auto a = File::open(dir / "lock", rw(FileCreation::OpenExisting));
    auto b = File::open(dir / "lock", rw(FileCreation::OpenExisting));
    PLATFORMORYTA_REQUIRE_OK(a);
    PLATFORMORYTA_REQUIRE_OK(b);
    auto s1 = FileLock::acquire(*a, LockMode::Shared);
    PLATFORMORYTA_REQUIRE_OK(s1);
    auto s2 = FileLock::tryAcquire(*b, LockMode::Shared);
    PLATFORMORYTA_REQUIRE_OK(s2);
    PLATFORMORYTA_REQUIRE_OK(s1->unlock());
    PLATFORMORYTA_REQUIRE_OK(s2->unlock());

    auto r1 = FileLock::acquire(*a, LockMode::Exclusive, 0, 10);
    PLATFORMORYTA_REQUIRE_OK(r1);
    auto r2 = FileLock::tryAcquire(*b, LockMode::Exclusive, 50, 10);
    PLATFORMORYTA_REQUIRE_OK(r2);
}

TEST_CASE("file: a blocking lock waits until the holder releases") {
    test::TempDir dir;
    test::writeText(dir / "lock", "x");
    auto a = File::open(dir / "lock", rw(FileCreation::OpenExisting));
    auto b = File::open(dir / "lock", rw(FileCreation::OpenExisting));
    PLATFORMORYTA_REQUIRE_OK(a);
    PLATFORMORYTA_REQUIRE_OK(b);
    auto held = FileLock::acquire(*a, LockMode::Exclusive);
    PLATFORMORYTA_REQUIRE_OK(held);
    std::thread releaser([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        (void)held->unlock();
    });
    const auto start = std::chrono::steady_clock::now();
    auto waited = FileLock::acquire(*b, LockMode::Exclusive);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    releaser.join();
    PLATFORMORYTA_REQUIRE_OK(waited);
    CHECK(elapsed >= std::chrono::milliseconds(50));
}
