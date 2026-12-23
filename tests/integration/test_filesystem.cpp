#include <algorithm>
#include <chrono>
#include <set>

#include <doctest/doctest.h>

#include <platformoryta/filesystem/FileSystem.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::filesystem;
namespace stdfs = std::filesystem;

TEST_CASE("filesystem: file info reports type, size and times") {
    test::TempDir dir;
    const auto file = dir / "a.txt";
    test::writeText(file, "hello");
    auto info = fileInfo(file);
    PLATFORMORYTA_REQUIRE_OK(info);
    CHECK(info->type == FileType::Regular);
    CHECK(info->size == 5);
    CHECK(info->hardLinkCount >= 1);
    CHECK(info->fileId != 0);
    const auto now = std::chrono::system_clock::now();
    CHECK(info->times.modified <= now + std::chrono::minutes(1));
    CHECK(info->times.modified >= now - std::chrono::hours(1));
#if defined(_WIN32) || defined(__APPLE__)
    CHECK(info->times.created.has_value()); // NTFS · APFS 는 생성 시간을 준다
#endif
    auto d = fileInfo(dir.path());
    PLATFORMORYTA_REQUIRE_OK(d);
    CHECK(d->type == FileType::Directory);
}

TEST_CASE("filesystem: missing paths are NotFound, exists() is false") {
    test::TempDir dir;
    auto info = fileInfo(dir / "missing");
    REQUIRE(!info);
    CHECK(info.error().code == PlatformErrorCode::NotFound);
    auto e = filesystem::exists(dir / "missing");
    PLATFORMORYTA_REQUIRE_OK(e);
    CHECK(!*e);
}

TEST_CASE("filesystem: unicode file names round trip") {
    test::TempDir dir;
    const auto file = dir / (test::unicodeName() + ".txt");
    test::writeText(file, "유니코드");
    auto info = fileInfo(file);
    PLATFORMORYTA_REQUIRE_OK(info);
    CHECK(info->size == std::string("유니코드").size());
    auto list = listDirectory(dir.path());
    PLATFORMORYTA_REQUIRE_OK(list);
    REQUIRE(list->size() == 1);
    CHECK(toUtf8(list->front().path.filename()) == test::unicodeName() + ".txt");
}

TEST_CASE("filesystem: long paths beyond MAX_PATH work") {
    test::TempDir dir;
    stdfs::path deep = dir.path();
    const std::string component(60, 'd');
    for (int i = 0; i < 6; ++i) { // 6 * 61 > 260
        deep /= component;
    }
    std::error_code ec;
    stdfs::create_directories(toNativeLongPath(deep), ec);
    REQUIRE_MESSAGE(!ec, "create_directories failed: " << ec.message());
    CHECK(toUtf8(deep).size() > 260);
    const auto file = deep / "f.bin";
    test::writeText(toNativeLongPath(file), "x");
    auto info = fileInfo(file);
    PLATFORMORYTA_REQUIRE_OK(info);
    CHECK(info->size == 1);
    auto list = listDirectory(deep);
    PLATFORMORYTA_REQUIRE_OK(list);
    CHECK(list->size() == 1);
    CHECK(maxPathLength() >= 1024);
}

TEST_CASE("filesystem: read-only and permissions") {
    test::TempDir dir;
    const auto file = dir / "ro.txt";
    test::writeText(file, "x");
    PLATFORMORYTA_REQUIRE_OK(setReadOnly(file, true));
    auto info = fileInfo(file);
    PLATFORMORYTA_REQUIRE_OK(info);
    CHECK(info->attributes.has(FileAttribute::ReadOnly));
    CHECK((info->permissions & stdfs::perms::owner_write) == stdfs::perms::none);
    PLATFORMORYTA_REQUIRE_OK(setReadOnly(file, false));
    info = fileInfo(file);
    PLATFORMORYTA_REQUIRE_OK(info);
    CHECK(!info->attributes.has(FileAttribute::ReadOnly));
#if !defined(_WIN32)
    PLATFORMORYTA_REQUIRE_OK(setPermissions(file, stdfs::perms::owner_read | stdfs::perms::owner_write));
    info = fileInfo(file);
    PLATFORMORYTA_REQUIRE_OK(info);
    CHECK((info->permissions & stdfs::perms::all) == (stdfs::perms::owner_read | stdfs::perms::owner_write));
#endif
    auto missing = setReadOnly(dir / "none", true);
    REQUIRE(!missing);
    CHECK(missing.error().code == PlatformErrorCode::NotFound);
}

TEST_CASE("filesystem: hidden attribute") {
    test::TempDir dir;
    const auto file = dir / "h.txt";
    test::writeText(file, "x");
    auto r = setHidden(file, true);
#if defined(_WIN32) || defined(__APPLE__)
    PLATFORMORYTA_REQUIRE_OK(r);
    auto info = fileInfo(file);
    PLATFORMORYTA_REQUIRE_OK(info);
    CHECK(info->attributes.has(FileAttribute::Hidden));
    PLATFORMORYTA_REQUIRE_OK(setHidden(file, false));
    info = fileInfo(file);
    PLATFORMORYTA_REQUIRE_OK(info);
    CHECK(!info->attributes.has(FileAttribute::Hidden));
#else
    // Linux 는 이름 규칙 ('.' 접두사) 뿐이라 속성으로 숨길 수 없다
    REQUIRE(!r);
    CHECK(r.error().code == PlatformErrorCode::Unsupported);
    test::writeText(dir / ".dot", "x");
    auto info = fileInfo(dir / ".dot");
    PLATFORMORYTA_REQUIRE_OK(info);
    CHECK(info->attributes.has(FileAttribute::Hidden));
#endif
}

TEST_CASE("filesystem: modified time can be set") {
    test::TempDir dir;
    const auto file = dir / "t.txt";
    test::writeText(file, "x");
    const auto when = std::chrono::system_clock::time_point(std::chrono::seconds(1'600'000'000));
    PLATFORMORYTA_REQUIRE_OK(setModifiedTime(file, when));
    auto info = fileInfo(file);
    PLATFORMORYTA_REQUIRE_OK(info);
    const auto diff = info->times.modified - when;
    CHECK(std::chrono::abs(diff) < std::chrono::seconds(2));
}

TEST_CASE("filesystem: hard links share the file id") {
    test::TempDir dir;
    const auto file = dir / "orig.txt";
    test::writeText(file, "data");
    PLATFORMORYTA_REQUIRE_OK(createHardLink(file, dir / "link.txt"));
    auto a = fileInfo(file);
    auto b = fileInfo(dir / "link.txt");
    PLATFORMORYTA_REQUIRE_OK(a);
    PLATFORMORYTA_REQUIRE_OK(b);
    CHECK(a->fileId == b->fileId);
    CHECK(a->deviceId == b->deviceId);
    CHECK(a->hardLinkCount == 2);
    auto again = createHardLink(file, dir / "link.txt");
    REQUIRE(!again);
    CHECK(again.error().code == PlatformErrorCode::AlreadyExists);
}

TEST_CASE("filesystem: symbolic links (or an accurate PermissionDenied on Windows without the privilege)") {
    test::TempDir dir;
    const auto target = dir / "target.txt";
    test::writeText(target, "data");
    const auto link = dir / "link.txt";
    auto r = createSymbolicLink(target, link);
    if (!r) {
#if defined(_WIN32)
        // 개발자 모드가 꺼져 있고 관리자가 아니면 SeCreateSymbolicLinkPrivilege 가 없다 — 정확한 오류인지 확인한다
        CHECK(r.error().code == PlatformErrorCode::PermissionDenied);
        MESSAGE("symbolic link creation needs Developer Mode or elevation here: " << r.error().describe());
        return;
#else
        FAIL(r.error().describe());
#endif
    }
    auto isLink = isSymbolicLink(link);
    PLATFORMORYTA_REQUIRE_OK(isLink);
    CHECK(*isLink);
    auto content = readSymbolicLink(link);
    PLATFORMORYTA_REQUIRE_OK(content);
    CHECK(content->filename() == target.filename());
    auto noFollow = fileInfo(link, FollowSymlinks::No);
    PLATFORMORYTA_REQUIRE_OK(noFollow);
    CHECK(noFollow->type == FileType::Symlink);
    REQUIRE(noFollow->symlinkTarget.has_value());
    auto follow = fileInfo(link, FollowSymlinks::Yes);
    PLATFORMORYTA_REQUIRE_OK(follow);
    CHECK(follow->type == FileType::Regular);
    CHECK(follow->size == 4);

    // 디렉터리 링크
    stdfs::create_directory(dir / "sub");
    PLATFORMORYTA_REQUIRE_OK(createSymbolicLink(dir / "sub", dir / "sublink", SymlinkKind::Directory));
    auto dirFollow = fileInfo(dir / "sublink", FollowSymlinks::Yes);
    PLATFORMORYTA_REQUIRE_OK(dirFollow);
    CHECK(dirFollow->type == FileType::Directory);

    auto notLink = readSymbolicLink(target);
    REQUIRE(!notLink);
    CHECK(notLink.error().code == PlatformErrorCode::InvalidArgument);
}

TEST_CASE("filesystem: capabilities describe the temp volume") {
    test::TempDir dir;
    auto caps = capabilities(dir.path());
    PLATFORMORYTA_REQUIRE_OK(caps);
    CHECK(!caps->fileSystemName.empty());
    CHECK(caps->maxComponentLength >= 255);
    MESSAGE("fs=" << caps->fileSystemName << " symlinks=" << caps->symbolicLinks << " hardlinks=" << caps->hardLinks);
}

TEST_CASE("filesystem: enumeration honours recursion, depth, hidden and early stop") {
    test::TempDir dir;
    stdfs::create_directories(dir / "a/b/c");
    test::writeText(dir / "top.txt", "1");
    test::writeText(dir / "a/mid.txt", "22");
    test::writeText(dir / "a/b/c/deep.txt", "333");

    auto flat = listDirectory(dir.path());
    PLATFORMORYTA_REQUIRE_OK(flat);
    CHECK(flat->size() == 2);

    EnumerateOptions rec;
    rec.recursive = true;
    auto all = listDirectory(dir.path(), rec);
    PLATFORMORYTA_REQUIRE_OK(all);
    CHECK(all->size() == 6); // a, a/b, a/b/c, top, mid, deep
    for (const auto& e : *all) {
        if (e.path.filename() == "deep.txt") {
            CHECK(e.depth == 3);
            CHECK(e.type == FileType::Regular);
            if (e.size) {
                CHECK(*e.size == 3);
            }
        }
    }
    rec.maxDepth = 1;
    auto shallow = listDirectory(dir.path(), rec);
    PLATFORMORYTA_REQUIRE_OK(shallow);
    CHECK(shallow->size() == 4); // a, top, a/b, mid

    int seen = 0;
    EnumerateOptions any;
    any.recursive = true;
    PLATFORMORYTA_REQUIRE_OK(forEachEntry(dir.path(), any, [&](const DirectoryEntry&) { return ++seen < 2; }));
    CHECK(seen == 2);

    auto missing = listDirectory(dir / "missing");
    REQUIRE(!missing);
    CHECK(missing.error().code == PlatformErrorCode::NotFound);
    auto notDir = listDirectory(dir / "top.txt");
    REQUIRE(!notDir);
}

TEST_CASE("filesystem: absolute and canonical") {
    test::TempDir dir;
    test::writeText(dir / "x.txt", "1");
    auto c = filesystem::canonical(dir.path() / "." / "x.txt");
    PLATFORMORYTA_REQUIRE_OK(c);
    CHECK(c->filename() == "x.txt");
    auto bad = filesystem::canonical(dir / "nope");
    REQUIRE(!bad);
    CHECK(bad.error().code == PlatformErrorCode::NotFound);
    auto a = absolute("relative.txt");
    PLATFORMORYTA_REQUIRE_OK(a);
    CHECK(a->is_absolute());
}
