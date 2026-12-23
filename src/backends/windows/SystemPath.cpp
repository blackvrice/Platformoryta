// Windows Backend — 표준 디렉터리 (SHGetKnownFolderPath · GetTempPath2W).

#include "WinCommon.hpp" // windows.h 를 다른 Windows 헤더보다 먼저

#include <shlobj.h>

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using path::StandardDirectory;

namespace {

Result<std::filesystem::path> knownFolder(REFKNOWNFOLDERID id, const char* what) {
    PWSTR p = nullptr;
    const HRESULT hr = SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &p);
    if (FAILED(hr)) {
        CoTaskMemFree(p);
        return win::hrError(hr, "SHGetKnownFolderPath failed", what);
    }
    std::filesystem::path out(p);
    CoTaskMemFree(p);
    return out;
}

Result<std::filesystem::path> temporary() {
    using GetTempPath2Fn = DWORD(WINAPI*)(DWORD, LPWSTR);
    auto fn2 = reinterpret_cast<GetTempPath2Fn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetTempPath2W")));
    std::wstring buf(MAX_PATH + 2, L'\0');
    const DWORD n = fn2 ? fn2(static_cast<DWORD>(buf.size()), buf.data()) : GetTempPathW(static_cast<DWORD>(buf.size()), buf.data());
    if (n == 0 || n >= buf.size()) {
        return win::lastError("GetTempPathW failed");
    }
    buf.resize(n);
    while (buf.size() > 3 && (buf.back() == L'\\' || buf.back() == L'/')) {
        buf.pop_back();
    }
    return std::filesystem::path(buf);
}

} // namespace

Result<std::filesystem::path> standardDirectory(StandardDirectory which) {
    switch (which) {
    case StandardDirectory::Home: return knownFolder(FOLDERID_Profile, "Profile");
    case StandardDirectory::Desktop: return knownFolder(FOLDERID_Desktop, "Desktop");
    case StandardDirectory::Documents: return knownFolder(FOLDERID_Documents, "Documents");
    case StandardDirectory::Downloads: return knownFolder(FOLDERID_Downloads, "Downloads");
    case StandardDirectory::Pictures: return knownFolder(FOLDERID_Pictures, "Pictures");
    case StandardDirectory::Music: return knownFolder(FOLDERID_Music, "Music");
    case StandardDirectory::Videos: return knownFolder(FOLDERID_Videos, "Videos");
    case StandardDirectory::Temporary: return temporary();
    case StandardDirectory::Cache: return knownFolder(FOLDERID_LocalAppData, "LocalAppData");
    case StandardDirectory::Configuration: return knownFolder(FOLDERID_RoamingAppData, "RoamingAppData");
    case StandardDirectory::ApplicationData: return knownFolder(FOLDERID_RoamingAppData, "RoamingAppData");
    case StandardDirectory::LocalApplicationData: return knownFolder(FOLDERID_LocalAppData, "LocalAppData");
    case StandardDirectory::SharedData: return knownFolder(FOLDERID_ProgramData, "ProgramData");
    case StandardDirectory::System: return knownFolder(FOLDERID_System, "System");
    }
    return makeError(PlatformErrorCode::InvalidArgument, "unknown standard directory");
}

} // namespace platformoryta::detail::backend
