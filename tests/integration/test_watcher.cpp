#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>

#include <doctest/doctest.h>

#include <platformoryta/filesystem/FileSystem.hpp>
#include <platformoryta/watcher/FileWatcher.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::watcher;
using namespace std::chrono_literals;
namespace stdfs = std::filesystem;

namespace {

// 조건에 맞는 이벤트가 올 때까지 모은다 (최대 timeout)
bool waitFor(FileWatcher& w, std::vector<FileChangeEvent>& seen, const std::function<bool(const FileChangeEvent&)>& match,
             std::chrono::milliseconds timeout = 5000ms) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (std::any_of(seen.begin(), seen.end(), match)) {
            return true;
        }
        auto batch = w.wait(100ms);
        if (batch) {
            seen.insert(seen.end(), batch->begin(), batch->end());
        }
    }
    return std::any_of(seen.begin(), seen.end(), match);
}

auto is(FileChangeKind kind, const stdfs::path& name) {
    return [kind, name](const FileChangeEvent& e) { return e.kind == kind && e.path.filename() == name; };
}

std::string dump(const std::vector<FileChangeEvent>& events) {
    std::string s;
    for (const auto& e : events) {
        s += std::string(fileChangeKindName(e.kind)) + " " + platformoryta::filesystem::toUtf8(e.path.filename()) + "; ";
    }
    return s;
}

} // namespace

TEST_CASE("watcher: reports created, modified, renamed and deleted files") {
    test::TempDir dir;
    auto w = FileWatcher::create();
    PLATFORMORYTA_REQUIRE_OK(w);
    auto id = w->add(dir.path());
    PLATFORMORYTA_REQUIRE_OK(id);
    std::vector<FileChangeEvent> seen;

    test::writeText(dir / "a.txt", "1");
    CHECK_MESSAGE(waitFor(*w, seen, is(FileChangeKind::Created, "a.txt")), dump(seen));

    std::this_thread::sleep_for(150ms); // 묶음 창 (coalesceWindow) 을 넘긴다
    seen.clear();
    test::writeText(dir / "a.txt", "22");
    CHECK_MESSAGE(waitFor(*w, seen, is(FileChangeKind::Modified, "a.txt")), dump(seen));

    std::this_thread::sleep_for(150ms);
    seen.clear();
    stdfs::rename(dir / "a.txt", dir / "b.txt");
    const bool renamed = waitFor(*w, seen, [](const FileChangeEvent& e) {
        return e.kind == FileChangeKind::Renamed && e.path.filename() == "b.txt" && e.oldPath.filename() == "a.txt";
    });
    CHECK_MESSAGE(renamed, dump(seen));

    std::this_thread::sleep_for(150ms);
    seen.clear();
    stdfs::remove(dir / "b.txt");
    CHECK_MESSAGE(waitFor(*w, seen, is(FileChangeKind::Deleted, "b.txt")), dump(seen));
    for (const auto& e : seen) {
        CHECK(e.watchId == *id);
        CHECK(e.sequence > 0);
    }
}

TEST_CASE("watcher: recursive watches see nested changes; non-recursive do not") {
    test::TempDir dir;
    stdfs::create_directories(dir / "sub/deeper");
    auto w = FileWatcher::create();
    PLATFORMORYTA_REQUIRE_OK(w);
    WatchOptions flat;
    flat.recursive = false;
    PLATFORMORYTA_REQUIRE_OK(w->add(dir.path(), flat));
    std::vector<FileChangeEvent> seen;
    test::writeText(dir / "sub/deeper/n.txt", "x");
    test::writeText(dir / "top.txt", "x");
    CHECK(waitFor(*w, seen, is(FileChangeKind::Created, "top.txt")));
    std::this_thread::sleep_for(200ms);
    for (auto& e : w->poll()) {
        seen.push_back(std::move(e));
    }
    CHECK_MESSAGE(std::none_of(seen.begin(), seen.end(), [](const FileChangeEvent& e) { return e.path.filename() == "n.txt"; }),
                  dump(seen));

    test::TempDir dir2;
    stdfs::create_directories(dir2 / "sub/deeper");
    auto r = FileWatcher::create();
    PLATFORMORYTA_REQUIRE_OK(r);
    PLATFORMORYTA_REQUIRE_OK(r->add(dir2.path()));
    std::vector<FileChangeEvent> deep;
    test::writeText(dir2 / "sub/deeper/n.txt", "x");
    CHECK_MESSAGE(waitFor(*r, deep, is(FileChangeKind::Created, "n.txt")), dump(deep));
}

TEST_CASE("watcher: kind and path filters drop unwanted events") {
    test::TempDir dir;
    auto w = FileWatcher::create();
    PLATFORMORYTA_REQUIRE_OK(w);
    WatchOptions o;
    o.kinds = kindMask(FileChangeKind::Deleted);
    o.filter = [](const stdfs::path& p) { return p.extension() == ".keep"; };
    PLATFORMORYTA_REQUIRE_OK(w->add(dir.path(), o));
    test::writeText(dir / "x.keep", "1");
    test::writeText(dir / "y.drop", "1");
    std::this_thread::sleep_for(150ms);
    stdfs::remove(dir / "y.drop");
    stdfs::remove(dir / "x.keep");
    std::vector<FileChangeEvent> seen;
    CHECK(waitFor(*w, seen, is(FileChangeKind::Deleted, "x.keep")));
    std::this_thread::sleep_for(200ms);
    for (auto& e : w->poll()) {
        seen.push_back(std::move(e));
    }
    for (const auto& e : seen) {
        CHECK_MESSAGE(e.kind == FileChangeKind::Deleted, dump(seen));
        CHECK(e.path.extension() == ".keep");
    }
}

TEST_CASE("watcher: a single file watch reports only that file") {
    test::TempDir dir;
    test::writeText(dir / "one.txt", "a");
    test::writeText(dir / "two.txt", "a");
    auto w = FileWatcher::create();
    PLATFORMORYTA_REQUIRE_OK(w);
    PLATFORMORYTA_REQUIRE_OK(w->add(dir / "one.txt"));
    test::writeText(dir / "two.txt", "bb");
    test::writeText(dir / "one.txt", "bb");
    std::vector<FileChangeEvent> seen;
    CHECK(waitFor(*w, seen, is(FileChangeKind::Modified, "one.txt")));
    std::this_thread::sleep_for(200ms);
    for (auto& e : w->poll()) {
        seen.push_back(std::move(e));
    }
    for (const auto& e : seen) {
        CHECK_MESSAGE(e.path.filename() == "one.txt", dump(seen));
    }
}

TEST_CASE("watcher: multiple roots and removal") {
    test::TempDir a;
    test::TempDir b;
    auto w = FileWatcher::create();
    PLATFORMORYTA_REQUIRE_OK(w);
    auto ia = w->add(a.path());
    auto ib = w->add(b.path());
    PLATFORMORYTA_REQUIRE_OK(ia);
    PLATFORMORYTA_REQUIRE_OK(ib);
    CHECK(*ia != *ib);
    std::vector<FileChangeEvent> seen;
    test::writeText(b / "fromb.txt", "x");
    CHECK(waitFor(*w, seen, [&](const FileChangeEvent& e) { return e.watchId == *ib && e.path.filename() == "fromb.txt"; }));
    PLATFORMORYTA_REQUIRE_OK(w->remove(*ia));
    auto again = w->remove(*ia);
    REQUIRE(!again);
    CHECK(again.error().code == PlatformErrorCode::NotFound);
    seen.clear();
    test::writeText(a / "froma.txt", "x");
    test::writeText(b / "fromb2.txt", "x");
    CHECK(waitFor(*w, seen, is(FileChangeKind::Created, "fromb2.txt")));
    std::this_thread::sleep_for(200ms);
    for (auto& e : w->poll()) {
        seen.push_back(std::move(e));
    }
    CHECK(std::none_of(seen.begin(), seen.end(), [](const FileChangeEvent& e) { return e.path.filename() == "froma.txt"; }));
}

TEST_CASE("watcher: callback mode delivers batches on the dispatcher thread") {
    test::TempDir dir;
    std::mutex m;
    std::vector<FileChangeEvent> got;
    std::atomic<bool> otherThread{false};
    const auto self = std::this_thread::get_id();
    WatcherOptions opts;
    opts.callback = [&](std::span<const FileChangeEvent> batch) {
        std::lock_guard lock(m);
        otherThread = std::this_thread::get_id() != self;
        got.insert(got.end(), batch.begin(), batch.end());
    };
    auto w = FileWatcher::create(opts);
    PLATFORMORYTA_REQUIRE_OK(w);
    PLATFORMORYTA_REQUIRE_OK(w->add(dir.path()));
    test::writeText(dir / "cb.txt", "x");
    const bool ok = test::waitUntil(
        [&] {
            std::lock_guard lock(m);
            return std::any_of(got.begin(), got.end(), [](const FileChangeEvent& e) { return e.path.filename() == "cb.txt"; });
        },
        5000ms);
    CHECK(ok);
    CHECK(otherThread);
    CHECK(w->poll().empty());
    w->stop();
    CHECK(!w->running());
}

TEST_CASE("watcher: invalid arguments and safe shutdown") {
    test::TempDir dir;
    auto w = FileWatcher::create();
    PLATFORMORYTA_REQUIRE_OK(w);
    auto missing = w->add(dir / "missing");
    REQUIRE(!missing);
    CHECK(missing.error().code == PlatformErrorCode::NotFound);
    auto relative = w->add("");
    REQUIRE(!relative);
    CHECK(relative.error().code == PlatformErrorCode::InvalidArgument);
    PLATFORMORYTA_REQUIRE_OK(w->add(dir.path()));
    w->requestStop();
    w->stop();
    w->stop(); // 두 번 불러도 안전
    CHECK(!w->running());
    auto after = w->add(dir.path());
    REQUIRE(!after);
    CHECK(after.error().code == PlatformErrorCode::InvalidHandle);
}

TEST_CASE("watcher: deleting the watched root is reported") {
    test::TempDir parent;
    stdfs::create_directory(parent / "root");
    auto w = FileWatcher::create();
    PLATFORMORYTA_REQUIRE_OK(w);
    PLATFORMORYTA_REQUIRE_OK(w->add(parent / "root"));
    std::this_thread::sleep_for(100ms);
    stdfs::remove_all(parent / "root");
    std::vector<FileChangeEvent> seen;
    const bool reported = waitFor(*w, seen, [](const FileChangeEvent& e) {
        return e.kind == FileChangeKind::Error || e.kind == FileChangeKind::Deleted;
    });
    CHECK_MESSAGE(reported, dump(seen));
}
