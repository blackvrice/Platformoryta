// POSIX Backend — dlopen · dlsym · dladdr.

#include <cstdint>

#include <dlfcn.h>
#if defined(__linux__)
#include <link.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include "PosixCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace library;

namespace {
// dlerror 는 스레드별 상태 (glibc · macOS). 메시지를 바로 복사한다
std::string takeDlError() {
    const char* e = ::dlerror();
    return e != nullptr ? std::string(e) : std::string("unknown dynamic loader error");
}

PlatformErrorCode classify(const std::string& message) noexcept {
    if (message.find("No such file") != std::string::npos || message.find("not found") != std::string::npos ||
        message.find("image not found") != std::string::npos || message.find("no such file") != std::string::npos) {
        return PlatformErrorCode::NotFound;
    }
    if (message.find("Permission denied") != std::string::npos || message.find("not permitted") != std::string::npos) {
        return PlatformErrorCode::PermissionDenied;
    }
    if (message.find("wrong ELF class") != std::string::npos || message.find("invalid ELF header") != std::string::npos ||
        message.find("incompatible architecture") != std::string::npos || message.find("not a mach-o") != std::string::npos ||
        message.find("too short") != std::string::npos) {
        return PlatformErrorCode::InvalidArgument;
    }
    return PlatformErrorCode::IOError;
}
} // namespace

Result<void*> libraryLoad(const std::filesystem::path& path, const LibraryLoadOptions& options) {
    int flags = options.binding == SymbolBinding::Lazy ? RTLD_LAZY : RTLD_NOW;
    flags |= options.scope == SymbolScope::Global ? RTLD_GLOBAL : RTLD_LOCAL;
    std::filesystem::path target = path;
    if (options.search == LibrarySearch::ExactPath) {
        target = path.lexically_normal(); // 절대 경로 (공통 코드가 검사) — '/' 가 있으면 dlopen 은 검색하지 않는다
    } else if (options.search == LibrarySearch::SystemOnly && path.has_parent_path()) {
        return makeError(PlatformErrorCode::InvalidArgument, "LibrarySearch::SystemOnly takes a bare library name",
                         pathToUtf8(path));
    }
    (void)::dlerror(); // 이전 오류 지우기
    void* h = ::dlopen(target.c_str(), flags);
    if (h == nullptr) {
        std::string message = takeDlError();
        const PlatformErrorCode code = classify(message);
        return makeError(code, "dlopen failed: " + message, pathToUtf8(path));
    }
    return h;
}

Result<void*> librarySymbol(void* handle, const std::string& name) {
    (void)::dlerror();
    void* p = ::dlsym(handle, name.c_str());
    if (p == nullptr) {
        // 값이 NULL 인 심볼도 있을 수 있다 — dlerror 가 비어 있으면 그 경우다
        if (const char* e = ::dlerror(); e != nullptr) {
            return makeError(PlatformErrorCode::NotFound, std::string("dlsym failed: ") + e, name);
        }
        return makeError(PlatformErrorCode::NotFound, "symbol resolves to a null address", name);
    }
    return p;
}

void libraryUnload(void* handle) noexcept {
    ::dlclose(handle);
}

std::filesystem::path libraryPath(void* handle, const std::filesystem::path& requested) {
#if defined(__linux__)
    link_map* map = nullptr;
    if (::dlinfo(handle, RTLD_DI_LINKMAP, static_cast<void*>(&map)) == 0 && map != nullptr && map->l_name != nullptr && map->l_name[0] != '\0') {
        return std::filesystem::path(map->l_name);
    }
#else
    // macOS: 핸들 → 경로 API 가 없다. 이름만으로 연 라이브러리는 dyld 이미지 목록에서 같은 핸들을 찾는다 (핸들의 아래 비트는 열기 모드)
    if (!requested.has_parent_path()) {
        const auto key = [](void* h) { return reinterpret_cast<std::uintptr_t>(h) & ~std::uintptr_t{3}; };
        for (std::uint32_t i = ::_dyld_image_count(); i-- > 0;) {
            const char* name = ::_dyld_get_image_name(i);
            void* h = name != nullptr ? ::dlopen(name, RTLD_LAZY | RTLD_NOLOAD) : nullptr;
            if (h == nullptr) {
                continue;
            }
            const bool same = key(h) == key(handle);
            std::filesystem::path found = same ? std::filesystem::path(name) : std::filesystem::path();
            ::dlclose(h);
            if (same) {
                return found;
            }
        }
    }
#endif
    std::error_code ec;
    auto canonical = std::filesystem::canonical(requested, ec);
    return ec ? requested : canonical;
}

std::string_view libraryPrefix() noexcept {
    return "lib";
}

std::string_view libraryExtension() noexcept {
#if defined(__APPLE__)
    return ".dylib";
#else
    return ".so";
#endif
}

} // namespace platformoryta::detail::backend
