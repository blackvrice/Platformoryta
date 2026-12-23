#pragma once
// 동적 라이브러리 (Dynamic Library 모듈). docs/API.md "library", docs/SecurityConsiderations.md
//
//   using namespace platformoryta::library;
//   LibraryLoader loader;
//   loader.addTrustedDirectory(*platformoryta::path::applicationDirectory() / "plugins");
//   auto lib = loader.load("render_vk");                  // plugins/render_vk.dll · librender_vk.so · librender_vk.dylib
//   auto init = lib->function<int(int)>("plugin_init");   // Result<int(*)(int)>
//
// 보안 (DLL 검색 순서 공격 방지):
//   - 기본 정책 (LibrarySearch::ExactPath) 은 절대 경로만 받는다. 상대 경로 · 이름만 주면 InvalidArgument.
//   - Windows: LoadLibraryExW(LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS) — 현재 폴더 · PATH 를 검색하지 않는다.
//     의존 DLL 은 라이브러리 폴더 · 응용 프로그램 폴더 · System32 에서만 찾는다.
//   - POSIX: dlopen 에 항상 절대 경로를 넘긴다 (LD_LIBRARY_PATH · DYLD_* 검색을 타지 않는다. 의존 라이브러리는 운영체제 규칙).
//   - LibraryLoader 는 호출자가 등록한 신뢰 디렉터리만 순서대로 찾는다. SystemOnly 는 운영체제 시스템 라이브러리 폴더
//     (System32 · 기본 dlopen 검색) 만 쓴다 — 시스템 라이브러리 이름 ("kernel32.dll", "libc.so.6") 에.
// Axiontela::Plugin 의 DynamicLibrary 는 기본 운영체제 검색을 쓰는 얇은 포장이라 이 모듈은 위 정책 · 오류 상세 · 실제 로드 경로를
// 위해 따로 구현한다 (Nova FFI · Plugin SDK 가 쓸 정책 계층).
//
// 소유권: DynamicLibrary 는 이동 전용 RAII. 소멸자 · unload() 가 운영체제 참조 카운트를 하나 내린다. 그 뒤 함수 포인터 · 라이브러리 안의
// 객체를 쓰면 안 된다. 같은 라이브러리를 두 번 load 하면 운영체제 참조 카운트가 늘 뿐 같은 모듈이다.
// 스레드 안전: load/unload/symbol 은 여러 스레드에서 불러도 된다 (POSIX dlerror 상태는 glibc · macOS 에서 스레드별이다). 객체 하나를 동시에 이동 · unload 하지 않는다.

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::library {

enum class LibrarySearch : u8 {
    ExactPath,   // 절대 경로만 (기본, 권장)
    SystemOnly,  // 이름 → 운영체제 시스템 라이브러리 폴더만 (Windows System32, POSIX 기본 dlopen 검색 — 아래 주의)
    OsDefault,   // 운영체제 기본 검색 순서 (안전하지 않다 — 레거시 호환용, 문서에 이유를 남길 것)
};
// POSIX 의 SystemOnly 는 dlopen 기본 검색 (LD_LIBRARY_PATH · ld.so.cache · /lib · /usr/lib, macOS DYLD_*) 이라
// 환경 변수의 영향을 받는다 — 신뢰할 수 없는 환경에서는 ExactPath 를 쓴다.

enum class SymbolBinding : u8 { Now, Lazy };       // POSIX RTLD_NOW / RTLD_LAZY (Windows 는 무시)
enum class SymbolScope : u8 { Local, Global };     // POSIX RTLD_LOCAL / RTLD_GLOBAL (Windows 는 무시)

struct LibraryLoadOptions {
    LibrarySearch search = LibrarySearch::ExactPath;
    SymbolBinding binding = SymbolBinding::Now;
    SymbolScope scope = SymbolScope::Local;
};

struct LibraryHandle {
    void* value = nullptr; // HMODULE · dlopen 핸들 (소유하지 않는 보기)
};
struct SymbolHandle {
    void* value = nullptr;
};

class DynamicLibrary {
public:
    DynamicLibrary() noexcept = default;
    DynamicLibrary(const DynamicLibrary&) = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;
    DynamicLibrary(DynamicLibrary&& o) noexcept : m_handle(std::exchange(o.m_handle, nullptr)), m_path(std::move(o.m_path)) {}
    DynamicLibrary& operator=(DynamicLibrary&& o) noexcept {
        if (this != &o) {
            unload();
            m_handle = std::exchange(o.m_handle, nullptr);
            m_path = std::move(o.m_path);
        }
        return *this;
    }
    ~DynamicLibrary() { unload(); }

    // 오류: 파일 없음 NotFound, 권한 PermissionDenied, 아키텍처 · 형식이 맞지 않음 InvalidArgument, 의존 라이브러리 없음 NotFound
    // (메시지에 운영체제 설명 — Windows FormatMessage, POSIX dlerror)
    [[nodiscard]] PLATFORMORYTA_API static Result<DynamicLibrary> load(const std::filesystem::path& path,
                                                                       const LibraryLoadOptions& options = {});

    [[nodiscard]] PLATFORMORYTA_API Result<SymbolHandle> symbol(std::string_view name) const;

    template <class Signature>
    [[nodiscard]] Result<Signature*> function(std::string_view name) const {
        auto s = symbol(name);
        if (!s) {
            return std::unexpected(std::move(s).error());
        }
        return reinterpret_cast<Signature*>(s->value); // 함수 포인터 ↔ void* 변환은 POSIX · Windows 가 보장
    }
    template <class T>
    [[nodiscard]] Result<T*> variable(std::string_view name) const {
        auto s = symbol(name);
        if (!s) {
            return std::unexpected(std::move(s).error());
        }
        return static_cast<T*>(s->value);
    }

    PLATFORMORYTA_API void unload() noexcept;
    [[nodiscard]] bool isLoaded() const noexcept { return m_handle != nullptr; }
    [[nodiscard]] LibraryHandle nativeHandle() const noexcept { return {m_handle}; }
    // 운영체제가 실제로 로드한 파일 경로 (GetModuleFileNameW · dladdr). 요청한 경로와 다를 수 있다 (심볼릭 링크 등)
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return m_path; }

private:
    void* m_handle = nullptr;
    std::filesystem::path m_path;
};

// 신뢰 디렉터리 목록으로 이름을 찾는 로더. 찾는 순서 = addTrustedDirectory 순서. 현재 폴더 · PATH · LD_LIBRARY_PATH 는 보지 않는다.
// 스레드 안전: 설정 (addTrustedDirectory) 과 load 를 동시에 하지 않는다. 설정이 끝난 뒤 load 는 여러 스레드에서 불러도 된다.
class LibraryLoader {
public:
    // 절대 경로여야 한다 (아니면 InvalidArgument). 없는 디렉터리도 등록은 된다 (load 때 건너뛴다)
    PLATFORMORYTA_API Result<void> addTrustedDirectory(const std::filesystem::path& directory);
    [[nodiscard]] const std::vector<std::filesystem::path>& trustedDirectories() const noexcept { return m_dirs; }

    // baseName → 플랫폼 파일 이름 (libraryFileName) 으로 각 신뢰 디렉터리를 찾는다. fileName 에 확장자가 있으면 그대로 쓴다.
    // 경로 구분자 · ".." 가 든 이름은 InvalidArgument. 어디에도 없으면 NotFound (찾아본 경로를 context 에)
    [[nodiscard]] PLATFORMORYTA_API Result<DynamicLibrary> load(std::string_view name,
                                                                const LibraryLoadOptions& options = {}) const;

private:
    std::vector<std::filesystem::path> m_dirs;
};

// "name.dll" · "libname.so" · "libname.dylib"
[[nodiscard]] PLATFORMORYTA_API std::string libraryFileName(std::string_view baseName);

} // namespace platformoryta::library
