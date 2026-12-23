#include <doctest/doctest.h>

#include <platformoryta/library/DynamicLibrary.hpp>

#include "TestSupport.hpp"

using namespace platformoryta;
using namespace platformoryta::library;

TEST_CASE("library: load by exact path and call typed symbols") {
    auto lib = DynamicLibrary::load(test::testLibrary());
    PLATFORMORYTA_REQUIRE_OK(lib);
    CHECK(lib->isLoaded());
    CHECK(lib->nativeHandle().value != nullptr);
    CHECK(std::filesystem::equivalent(lib->path(), test::testLibrary()));
    auto add = lib->function<int(int, int)>("platformoryta_test_add");
    PLATFORMORYTA_REQUIRE_OK(add);
    CHECK((*add)(2, 3) == 5);
    auto counter = lib->variable<int>("platformoryta_test_counter");
    PLATFORMORYTA_REQUIRE_OK(counter);
    CHECK(**counter == 42);
    auto missing = lib->symbol("platformoryta_no_such_symbol");
    REQUIRE(!missing);
    CHECK(missing.error().code == PlatformErrorCode::NotFound);
    lib->unload();
    CHECK(!lib->isLoaded());
    auto afterUnload = lib->symbol("platformoryta_test_add");
    REQUIRE(!afterUnload);
    CHECK(afterUnload.error().code == PlatformErrorCode::InvalidHandle);
}

TEST_CASE("library: ExactPath refuses relative paths and bare names") {
    auto rel = DynamicLibrary::load("platformoryta_test_library");
    REQUIRE(!rel);
    CHECK(rel.error().code == PlatformErrorCode::InvalidArgument);
    test::TempDir dir;
    auto missing = DynamicLibrary::load(dir / libraryFileName("missing"));
    REQUIRE(!missing);
    CHECK(missing.error().code == PlatformErrorCode::NotFound);
}

TEST_CASE("library: a file that is not a library fails with a descriptive error") {
    test::TempDir dir;
    const auto fake = dir / libraryFileName("fake");
    test::writeText(fake, "this is not a shared library");
    auto r = DynamicLibrary::load(fake);
    REQUIRE(!r);
    CHECK(r.error().code != PlatformErrorCode::None);
    CHECK(!r.error().message.empty());
    MESSAGE(r.error().describe());
}

TEST_CASE("library: LibraryLoader searches only trusted directories") {
    LibraryLoader loader;
    auto relative = loader.addTrustedDirectory("relative/dir");
    REQUIRE(!relative);
    CHECK(relative.error().code == PlatformErrorCode::InvalidArgument);
    test::TempDir empty;
    PLATFORMORYTA_REQUIRE_OK(loader.addTrustedDirectory(empty.path()));
    PLATFORMORYTA_REQUIRE_OK(loader.addTrustedDirectory(test::testLibrary().parent_path()));
    CHECK(loader.trustedDirectories().size() == 2);
    auto lib = loader.load(test::testLibrary().filename().string());
    PLATFORMORYTA_REQUIRE_OK(lib);
    auto name = lib->function<const char*()>("platformoryta_test_name");
    PLATFORMORYTA_REQUIRE_OK(name);
    CHECK(std::string((*name)()) == "platformoryta-test-library");

    auto traversal = loader.load("../platformoryta_test_library");
    REQUIRE(!traversal);
    CHECK(traversal.error().code == PlatformErrorCode::InvalidArgument);
    auto none = loader.load("platformoryta_missing_library");
    REQUIRE(!none);
    CHECK(none.error().code == PlatformErrorCode::NotFound);
    CHECK(!none.error().context.empty());
}

TEST_CASE("library: SystemOnly loads an OS library by bare name") {
    LibraryLoadOptions o;
    o.search = LibrarySearch::SystemOnly;
#if defined(_WIN32)
    auto lib = DynamicLibrary::load("kernel32.dll", o);
#elif defined(__APPLE__)
    auto lib = DynamicLibrary::load("libSystem.B.dylib", o);
#else
    auto lib = DynamicLibrary::load("libc.so.6", o);
#endif
    PLATFORMORYTA_REQUIRE_OK(lib);
    CHECK(lib->path().is_absolute());
    auto withDir = DynamicLibrary::load(test::testLibrary(), o);
    REQUIRE(!withDir);
    CHECK(withDir.error().code == PlatformErrorCode::InvalidArgument);
}

TEST_CASE("library: platform file names") {
#if defined(_WIN32)
    CHECK(libraryFileName("foo") == "foo.dll");
#elif defined(__APPLE__)
    CHECK(libraryFileName("foo") == "libfoo.dylib");
#else
    CHECK(libraryFileName("foo") == "libfoo.so");
#endif
}
