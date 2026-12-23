// 디렉터리 감시: 이벤트를 출력한다. Ctrl+C 로 끝낸다.
//   platformoryta_example_watch_directory <directory>

#include <cstdio>

#include <platformoryta/filesystem/FileSystem.hpp>
#include <platformoryta/watcher/FileWatcher.hpp>

int main(int argc, char** argv) {
    using namespace platformoryta;
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <directory>\n", argv[0]);
        return 2;
    }
    auto w = watcher::FileWatcher::create();
    if (!w) {
        std::fprintf(stderr, "error: %s\n", w.error().describe().c_str());
        return 1;
    }
    if (auto id = w->add(filesystem::fromUtf8(argv[1])); !id) {
        std::fprintf(stderr, "error: %s\n", id.error().describe().c_str());
        return 1;
    }
    for (;;) {
        auto events = w->wait(std::chrono::seconds(1));
        if (!events) {
            std::fprintf(stderr, "error: %s\n", events.error().describe().c_str());
            return 1;
        }
        for (const auto& e : *events) {
            std::printf("%-9s %s%s%s\n", std::string(watcher::fileChangeKindName(e.kind)).c_str(),
                        e.oldPath.empty() ? "" : (filesystem::toUtf8(e.oldPath) + " -> ").c_str(),
                        filesystem::toUtf8(e.path).c_str(),
                        e.kind == watcher::FileChangeKind::Overflow ? "  (events lost: rescan the tree)" : "");
            std::fflush(stdout);
        }
    }
}
