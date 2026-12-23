#pragma once
// 운영체제 표준 디렉터리 (System Path 모듈). docs/API.md "path"
//
//   using namespace platformoryta::path;
//   auto docs = standardDirectory(StandardDirectory::Documents);   // Result<std::filesystem::path>
//   auto cfg  = applicationDirectoryFor(StandardDirectory::Configuration, "MyApp", /*create=*/true);
//
// 규칙:
//   Windows  Known Folder (SHGetKnownFolderPath). 임시 폴더 GetTempPath2W (없으면 GetTempPathW).
//   Linux    XDG Base Directory (XDG_CONFIG_HOME · XDG_DATA_HOME · XDG_CACHE_HOME · XDG_DATA_DIRS) 와
//            xdg-user-dirs (~/.config/user-dirs.dirs 의 XDG_DESKTOP_DIR 등). 설정이 없으면 관례 경로 ($HOME/Desktop …) 가
//            있을 때만 그것, 없으면 NotFound — 추측한 경로를 돌려주지 않는다.
//   macOS    sysdir (NSSearchPathForDirectoriesInDomains 의 C API) — ~/Library/Application Support · ~/Library/Caches …
//
// | StandardDirectory | Windows | Linux | macOS |
// |---|---|---|---|
// | Configuration | %APPDATA% (Roaming) | $XDG_CONFIG_HOME (~/.config) | ~/Library/Application Support |
// | ApplicationData | %APPDATA% (Roaming) | $XDG_DATA_HOME (~/.local/share) | ~/Library/Application Support |
// | LocalApplicationData | %LOCALAPPDATA% | $XDG_DATA_HOME | ~/Library/Application Support |
// | Cache | %LOCALAPPDATA% | $XDG_CACHE_HOME (~/.cache) | ~/Library/Caches |
// | SharedData | %PROGRAMDATA% | $XDG_DATA_DIRS 첫 항목 (/usr/local/share) | /Library/Application Support |
// | System | %SystemRoot%\System32 | /usr/lib | /System/Library |
// | Temporary | GetTempPath2W | $TMPDIR · /tmp | $TMPDIR |
//
// 돌려준 디렉터리가 실제로 있다는 보장은 없다 (Desktop 등은 있을 때만 돌려준다 — 위 Linux 규칙). 결과를 캐시하지 않는다
// (환경 변수 · 사용자 설정이 바뀔 수 있다). 스레드 안전: 재진입 가능 (환경 변수를 동시에 바꾸지 않는다면).

#include <filesystem>
#include <string_view>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::path {

enum class StandardDirectory : u8 {
    Home,
    Desktop,
    Documents,
    Downloads,
    Pictures,
    Music,
    Videos,
    Temporary,
    Cache,
    Configuration,
    ApplicationData,
    LocalApplicationData,
    SharedData,
    System,
};

// 실행 파일 전체 경로 (Axiontela platform::executablePath)
[[nodiscard]] PLATFORMORYTA_API Result<std::filesystem::path> executablePath();
// 실행 파일이 있는 폴더
[[nodiscard]] PLATFORMORYTA_API Result<std::filesystem::path> applicationDirectory();
[[nodiscard]] PLATFORMORYTA_API Result<std::filesystem::path> currentDirectory();
[[nodiscard]] PLATFORMORYTA_API Result<std::filesystem::path> standardDirectory(StandardDirectory which);
// <standardDirectory(base)>/<appName>. create 면 폴더를 만든다 (이미 있으면 그대로). appName 에 경로 구분자 · ".." 금지
[[nodiscard]] PLATFORMORYTA_API Result<std::filesystem::path> applicationDirectoryFor(StandardDirectory base,
                                                                                     std::string_view appName,
                                                                                     bool create = false);

[[nodiscard]] inline Result<std::filesystem::path> homeDirectory() { return standardDirectory(StandardDirectory::Home); }
[[nodiscard]] inline Result<std::filesystem::path> desktopDirectory() { return standardDirectory(StandardDirectory::Desktop); }
[[nodiscard]] inline Result<std::filesystem::path> documentsDirectory() { return standardDirectory(StandardDirectory::Documents); }
[[nodiscard]] inline Result<std::filesystem::path> downloadsDirectory() { return standardDirectory(StandardDirectory::Downloads); }
[[nodiscard]] inline Result<std::filesystem::path> picturesDirectory() { return standardDirectory(StandardDirectory::Pictures); }
[[nodiscard]] inline Result<std::filesystem::path> musicDirectory() { return standardDirectory(StandardDirectory::Music); }
[[nodiscard]] inline Result<std::filesystem::path> videosDirectory() { return standardDirectory(StandardDirectory::Videos); }
[[nodiscard]] inline Result<std::filesystem::path> temporaryDirectory() { return standardDirectory(StandardDirectory::Temporary); }
[[nodiscard]] inline Result<std::filesystem::path> cacheDirectory() { return standardDirectory(StandardDirectory::Cache); }
[[nodiscard]] inline Result<std::filesystem::path> configurationDirectory() { return standardDirectory(StandardDirectory::Configuration); }
[[nodiscard]] inline Result<std::filesystem::path> applicationDataDirectory() { return standardDirectory(StandardDirectory::ApplicationData); }
[[nodiscard]] inline Result<std::filesystem::path> systemDirectory() { return standardDirectory(StandardDirectory::System); }
[[nodiscard]] inline Result<std::filesystem::path> sharedDataDirectory() { return standardDirectory(StandardDirectory::SharedData); }

[[nodiscard]] PLATFORMORYTA_API std::string_view standardDirectoryName(StandardDirectory which) noexcept;

} // namespace platformoryta::path
