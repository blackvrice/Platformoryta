#include <doctest/doctest.h>

#include <platformoryta/watcher/FileWatcher.hpp>

using namespace platformoryta::watcher;

TEST_CASE("watcher: kind masks always include Overflow and Error") {
    constexpr auto m = kindMask(FileChangeKind::Created);
    static_assert((m & kindBit(FileChangeKind::Created)) != 0);
    static_assert((m & kindBit(FileChangeKind::Overflow)) != 0);
    static_assert((m & kindBit(FileChangeKind::Error)) != 0);
    static_assert((m & kindBit(FileChangeKind::Deleted)) == 0);
    CHECK(kAllKinds == (kindBit(FileChangeKind::Created) | kindBit(FileChangeKind::Modified) |
                        kindBit(FileChangeKind::Deleted) | kindBit(FileChangeKind::Renamed) |
                        kindBit(FileChangeKind::Overflow) | kindBit(FileChangeKind::Error)));
}

TEST_CASE("watcher: kind names are stable") {
    CHECK(fileChangeKindName(FileChangeKind::Created) == "created");
    CHECK(fileChangeKindName(FileChangeKind::Renamed) == "renamed");
    CHECK(fileChangeKindName(FileChangeKind::Overflow) == "overflow");
}
