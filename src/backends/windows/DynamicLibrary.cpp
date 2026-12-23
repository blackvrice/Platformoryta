// Windows Backend — LoadLibraryExW (안전한 검색 플래그) · GetProcAddress.

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace library;

Result<void*> libraryLoad(const std::filesystem::path& path, const LibraryLoadOptions& options) {
    DWORD flags = 0;
    std::filesystem::path target = path;
    switch (options.search) {
    case LibrarySearch::ExactPath:
        // 의존 DLL: 라이브러리 폴더 → 응용 프로그램 폴더 · System32 · AddDllDirectory (현재 폴더 · PATH 없음)
        flags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;
        target = toNativeLongPath(path.lexically_normal().make_preferred());
        break;
    case LibrarySearch::SystemOnly:
        flags = LOAD_LIBRARY_SEARCH_SYSTEM32;
        break;
    case LibrarySearch::OsDefault:
        flags = 0;
        break;
    }
    // 실패 시 "모듈을 찾을 수 없습니다" 대화 상자를 띄우지 않는다
    DWORD oldMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &oldMode);
    HMODULE m = LoadLibraryExW(target.c_str(), nullptr, flags);
    const DWORD err = GetLastError();
    SetThreadErrorMode(oldMode, nullptr);
    if (m == nullptr) {
        auto e = makeNativeError(win::win32(err), "LoadLibraryExW failed", pathToUtf8(path));
        if (err == ERROR_MOD_NOT_FOUND) {
            e.message += " (the library or one of its dependencies was not found)";
        } else if (err == ERROR_BAD_EXE_FORMAT) {
            e.message += " (architecture mismatch or not a DLL)";
        }
        return std::unexpected(std::move(e));
    }
    return static_cast<void*>(m);
}

Result<void*> librarySymbol(void* handle, const std::string& name) {
    FARPROC p = GetProcAddress(static_cast<HMODULE>(handle), name.c_str());
    if (p == nullptr) {
        return win::lastError("GetProcAddress failed", name);
    }
    return reinterpret_cast<void*>(p);
}

void libraryUnload(void* handle) noexcept {
    FreeLibrary(static_cast<HMODULE>(handle));
}

std::filesystem::path libraryPath(void* handle, const std::filesystem::path& requested) {
    std::wstring p = win::growBuffer([&](wchar_t* buf, DWORD size) {
        return GetModuleFileNameW(static_cast<HMODULE>(handle), buf, size);
    });
    if (p.empty()) {
        return requested;
    }
    if (p.starts_with(L"\\\\?\\")) {
        p = p.substr(4);
    }
    return std::filesystem::path(p);
}

std::string_view libraryPrefix() noexcept {
    return "";
}

std::string_view libraryExtension() noexcept {
    return ".dll";
}

} // namespace platformoryta::detail::backend
