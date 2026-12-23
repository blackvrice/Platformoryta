// Capability 정직성: Capability 가 켜져 있으면 실제로 동작해야 하고, 꺼져 있으면 Unsupported 를 돌려줘야 한다.

#include <doctest/doctest.h>

#include <platformoryta/platform.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::information;

TEST_CASE("capabilities: claimed features actually work") {
    const auto& caps = capabilities();
    test::TempDir dir;
    test::writeText(dir / "f", "0123456789");

    CHECK(caps.has(Capability::HardLinks) == static_cast<bool>(filesystem::createHardLink(dir / "f", dir / "h")));

    if (caps.has(Capability::FileLocking)) {
        auto f = filesystem::File::open(dir / "f", {.access = filesystem::FileAccess::ReadWrite});
        PLATFORMORYTA_REQUIRE_OK(f);
        PLATFORMORYTA_CHECK_OK(filesystem::FileLock::acquire(*f, filesystem::LockMode::Exclusive));
    }
    if (caps.has(Capability::MemoryMappedFiles)) {
        PLATFORMORYTA_CHECK_OK(filesystem::MemoryMappedFile::open(dir / "f", filesystem::MapAccess::ReadOnly));
    }
    if (caps.has(Capability::FileSystemWatcher)) {
        auto w = watcher::FileWatcher::create();
        PLATFORMORYTA_REQUIRE_OK(w);
        watcher::WatchOptions o;
        o.recursive = caps.has(Capability::RecursiveFileSystemWatcher);
        PLATFORMORYTA_CHECK_OK(w->add(dir.path(), o));
    }
    if (caps.has(Capability::DynamicLibraries)) {
        PLATFORMORYTA_CHECK_OK(library::DynamicLibrary::load(test::testLibrary()));
    }
    if (caps.has(Capability::ProcessAffinity)) {
        auto mask = process::currentProcessAffinity();
        PLATFORMORYTA_REQUIRE_OK(mask);
        PLATFORMORYTA_CHECK_OK(process::setCurrentProcessAffinity(*mask));
    } else {
        auto mask = process::currentProcessAffinity();
        REQUIRE(!mask);
        CHECK(mask.error().code == PlatformErrorCode::Unsupported);
    }
    if (caps.has(Capability::PowerStatus)) {
        PLATFORMORYTA_CHECK_OK(power::powerStatus());
    }
    CHECK(caps.has(Capability::NativeDialogs) <= static_cast<bool>(PLATFORMORYTA_HAS_DIALOG));
    CHECK(caps.has(Capability::Clipboard) <= static_cast<bool>(PLATFORMORYTA_HAS_CLIPBOARD));
    CHECK(caps.has(Capability::SystemIntegration) <= static_cast<bool>(PLATFORMORYTA_HAS_INTEGRATION));
    CHECK(caps.has(Capability::DesktopNotifications) <= static_cast<bool>(PLATFORMORYTA_HAS_INTEGRATION));

    std::string list;
    for (u32 c = 0; c < static_cast<u32>(Capability::Count); ++c) {
        if (caps.has(static_cast<Capability>(c))) {
            list += std::string(capabilityName(static_cast<Capability>(c))) + " ";
        }
    }
    MESSAGE("capabilities: " << list);
}

TEST_CASE("capabilities: the build info matches the compiled configuration") {
    const auto& b = buildInfo();
    CHECK(b.hasDialog == static_cast<bool>(PLATFORMORYTA_HAS_DIALOG));
    CHECK(b.hasClipboard == static_cast<bool>(PLATFORMORYTA_HAS_CLIPBOARD));
    CHECK(b.hasIntegration == static_cast<bool>(PLATFORMORYTA_HAS_INTEGRATION));
    CHECK(b.sharedLibrary == static_cast<bool>(PLATFORMORYTA_SHARED));
}
