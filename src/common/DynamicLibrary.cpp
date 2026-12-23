// Dynamic Library 모듈 — 검색 정책 (보안) 과 이름 규칙. 운영체제 로딩은 Backend.

#include <system_error>

#include <platformoryta/library/DynamicLibrary.hpp>

#include "internal/Backend.hpp"
#include "internal/Text.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::library {

namespace be = detail::backend;
namespace stdfs = std::filesystem;

Result<DynamicLibrary> DynamicLibrary::load(const stdfs::path& path, const LibraryLoadOptions& options) {
    if (path.empty()) {
        return makeError(PlatformErrorCode::InvalidArgument, "empty library path");
    }
    const std::string utf8 = detail::pathToUtf8(path);
    if (utf8.find('\0') != std::string::npos) {
        return makeError(PlatformErrorCode::InvalidArgument, "library path contains NUL");
    }
    if (options.search == LibrarySearch::ExactPath) {
        if (!path.is_absolute()) {
            return makeError(PlatformErrorCode::InvalidArgument,
                             "library path must be absolute (LibrarySearch::ExactPath); use LibraryLoader for names", utf8);
        }
        std::error_code ec;
        if (!stdfs::exists(path, ec)) {
            return makeError(PlatformErrorCode::NotFound, "library file does not exist", utf8);
        }
    } else if (options.search == LibrarySearch::SystemOnly && path.has_parent_path()) {
        return makeError(PlatformErrorCode::InvalidArgument, "LibrarySearch::SystemOnly takes a bare file name", utf8);
    }
    auto h = be::libraryLoad(path, options);
    if (!h) {
        return std::unexpected(std::move(h).error());
    }
    DynamicLibrary lib;
    lib.m_handle = *h;
    lib.m_path = be::libraryPath(*h, path);
    return lib;
}

Result<SymbolHandle> DynamicLibrary::symbol(std::string_view name) const {
    if (m_handle == nullptr) {
        return makeError(PlatformErrorCode::InvalidHandle, "library is not loaded");
    }
    if (name.empty() || name.find('\0') != std::string_view::npos) {
        return makeError(PlatformErrorCode::InvalidArgument, "invalid symbol name");
    }
    auto s = be::librarySymbol(m_handle, std::string(name));
    if (!s) {
        auto e = std::move(s).error();
        if (e.context.empty()) {
            e.context = std::string(name);
        }
        return std::unexpected(std::move(e));
    }
    return SymbolHandle{*s};
}

void DynamicLibrary::unload() noexcept {
    if (m_handle != nullptr) {
        be::libraryUnload(m_handle);
        m_handle = nullptr;
    }
}

Result<void> LibraryLoader::addTrustedDirectory(const stdfs::path& directory) {
    if (directory.empty() || !directory.is_absolute()) {
        return makeError(PlatformErrorCode::InvalidArgument, "trusted directory must be an absolute path",
                         detail::pathToUtf8(directory));
    }
    m_dirs.push_back(directory.lexically_normal());
    return {};
}

Result<DynamicLibrary> LibraryLoader::load(std::string_view name, const LibraryLoadOptions& options) const {
    if (!detail::safeSingleComponent(name)) {
        return makeError(PlatformErrorCode::InvalidArgument, "library name must be a single file name", std::string(name));
    }
    const stdfs::path given = detail::pathFromUtf8(name);
    const std::string ext = detail::pathToUtf8(given.extension());
    const bool hasLibraryExtension = !ext.empty() && (ext == be::libraryExtension() || ext.starts_with(".so"));
    const stdfs::path fileName = hasLibraryExtension ? given : detail::pathFromUtf8(libraryFileName(name));
    std::string searched;
    for (const auto& dir : m_dirs) {
        const stdfs::path candidate = dir / fileName;
        std::error_code ec;
        if (stdfs::is_regular_file(candidate, ec)) {
            LibraryLoadOptions exact = options;
            exact.search = LibrarySearch::ExactPath;
            return DynamicLibrary::load(candidate, exact);
        }
        if (!searched.empty()) {
            searched += "; ";
        }
        searched += detail::pathToUtf8(candidate);
    }
    return makeError(PlatformErrorCode::NotFound, "library not found in trusted directories",
                     searched.empty() ? std::string("no trusted directories") : searched);
}

std::string libraryFileName(std::string_view baseName) {
    std::string out(be::libraryPrefix());
    out += baseName;
    out += be::libraryExtension();
    return out;
}

} // namespace platformoryta::library
