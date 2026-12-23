# API

모든 공개 선언은 `namespace platformoryta::inline abi_v0_1::<module>` 에 있고 사용자는 `platformoryta::<module>` 로 쓴다.
`#include <platformoryta/platform.hpp>` 는 모든 모듈을, 각 모듈 헤더는 그 모듈만 가져온다. 헤더 맨 위 주석에 사용 예 · Backend ·
스레드 안전 · 소유권이 있다 — 이 문서는 모듈마다 사용법 · 자원 소유권 · 오류 · 플랫폼 제한을 정리한다.

공통 규칙
- 실패할 수 있는 함수는 `Result<T>` (= `std::expected<T, PlatformError>`) 를 돌려준다. 오류 코드는 [ErrorHandling.md](ErrorHandling.md).
- 경로는 `std::filesystem::path`, 문자열은 UTF-8 `std::string`. Windows 에서 `path` 는 UTF-16 이며 `filesystem::toUtf8` / `fromUtf8` 로 바꾼다.
- 운영체제가 정확한 값을 주지 않으면 추정하지 않는다: `std::optional` 이 비거나 0 · 빈 문자열 · `Unknown` 이다.
- 이 버전에서 구현하지 않은 기능은 성공을 흉내 내지 않고 `Unsupported` 를, 지금 쓸 수 없는 환경 (headless 등) 은 `Unavailable` 을 돌려준다.
- 스레드 안전 요약은 [ThreadSafety.md](ThreadSafety.md), 소유권은 [ResourceOwnership.md](ResourceOwnership.md).

---

## information — `information/PlatformInfo.hpp`

| 함수 | 반환 | 비고 |
|---|---|---|
| `platformInfo()` | `const PlatformInfo&` | 운영체제 · 종류 · 제품 이름 · 배포판 ID · 버전 · 커널 · 빌드 번호 · 바이너리/실제 아키텍처 · 포인터 비트 · 64 비트 OS · 에뮬레이션. 캐시 |
| `runtimeEnvironment()` | `const RuntimeEnvironment&` | 가상 머신 · 하이퍼바이저 · 컨테이너 · WSL · 대화형/그래픽 세션 · CI · 데스크톱 환경. 캐시 |
| `capabilities()` | `const PlatformCapabilities&` | `has(Capability)` — "구현되어 있고 운영체제가 지원한다". 지금 쓸 수 있는지는 모듈의 `availability()` |
| `buildInfo()` | `const BuildInfo&` | SDK · Axiontela 버전, git 커밋, 컴파일러, Backend, Debug/Release, 정적/공유, 선택 모듈 |
| `isDebuggerAttached()` | `Result<bool>` | 매번 조회 |
| `sdkVersion()` · `sdkVersionString()` · `nativePlatform()` · `compiledOperatingSystem()` · `*Name()` | | |

제한: 컨테이너 · WSL 판별은 Linux 만 (그 밖 `nullopt`). macOS 의 가상 머신 판별은 `kern.hv_vmm_present` (macOS 11+).
ARM Linux 는 CPUID 가 없어 DMI · `/sys/hypervisor` 로만 판별한다 (모르면 `nullopt`).

## error — `error/PlatformError.hpp`

`PlatformError{code, native, message, context}` · `PlatformErrorCode` · `NativeErrorCode{category, value}` · `ErrorCategory`.
`describe()` 는 `"NotFound: open failed [C:\x] (win32 2: 지정된 파일을 찾을 수 없습니다.)"` 모양. 변환:
`codeFromWin32` · `codeFromHResult` · `codeFromErrno` · `codeFromMacOS` · `codeFromNative`, `lastNativeError()`, `nativeErrorMessage()`,
`toAxiontelaError` · `fromAxiontelaError` · `toAxiontelaCode` · `fromAxiontelaCode`. 자세한 표는 [ErrorHandling.md](ErrorHandling.md).

## path — `path/SystemPath.hpp`

`executablePath()` · `applicationDirectory()` (실행 파일 폴더) · `currentDirectory()` · `standardDirectory(StandardDirectory)` 와
`homeDirectory()` … `systemDirectory()` 단축 함수 16 종 · `applicationDirectoryFor(base, appName, create)` (앱 이름 검증 — 경로 구분자 · `..` 거부).

| StandardDirectory | Windows | Linux | macOS |
|---|---|---|---|
| Home | FOLDERID_Profile | `$HOME` → passwd | `$HOME` → passwd |
| Desktop · Documents · Downloads · Pictures · Music · Videos | Known Folder | `user-dirs.dirs` (XDG_*_DIR) → `~/Desktop` … | `~/Desktop` … `~/Movies` |
| Temporary | GetTempPathW | `$TMPDIR` (절대 경로) → `/tmp` | `_CS_DARWIN_USER_TEMP_DIR` → `$TMPDIR` |
| Cache | LocalAppData | `$XDG_CACHE_HOME` → `~/.cache` | `~/Library/Caches` |
| Configuration | RoamingAppData | `$XDG_CONFIG_HOME` → `~/.config` | `~/Library/Preferences` |
| ApplicationData · LocalApplicationData | RoamingAppData · LocalAppData | `$XDG_DATA_HOME` → `~/.local/share` | `~/Library/Application Support` |
| SharedData | ProgramData | `$XDG_DATA_DIRS` 첫 절대 경로 → `/usr/local/share` | `/Library/Application Support` |
| System | System32 | `/usr/lib` | `/System/Library` |

XDG 변수는 절대 경로일 때만 쓴다 (명세). 값은 캐시하지 않는다.

## environment — `environment/Environment.hpp`

`variable(name)` → `std::optional<std::string>` (빈 값과 없음 구분) · `setVariable(name, value, overwrite)` · `removeVariable` (없어도 성공) ·
`variables()` (이름 순) · `commandLineArguments()` · `hostName()` · `userName()` · `locale()` · `timeZone()` · `currentDirectory()` ·
`setCurrentDirectory()`. 이름 검증: 빈 이름 · `=` · NUL 은 `InvalidArgument`.

제한: 프로세스 전역 상태를 바꾼다 — [ThreadSafety.md](ThreadSafety.md) "환경 변수". Linux `userName` 은 passwd 항목이 없는 uid
(일부 컨테이너) 에서 `NotFound` (바꿀 수 있는 `USER` 를 믿지 않는다). POSIX 로캘은 `LC_ALL` > `LC_MESSAGES` > `LANG`, 없으면 `"C"`
(macOS 는 GUI 실행 시 CFLocale). 시간대 IANA 이름은 `TZ` · `/etc/localtime` 링크 · `/etc/timezone` · tzdb 순으로 찾고, 모르면 빈 문자열.

## time — `time/PlatformTime.hpp`

`SystemClock` · `MonotonicClock` · `HighResolutionClock` (std::chrono 별칭) · `nativeTimestamp()` / `nativeTimestampFrequency()` / `elapsed()` ·
`timeResolution()` · `systemUptime()` (절전 포함) · `sleepFor()` · `sleepUntil(MonotonicClock)` · `sleepUntil(SystemClock)`.

| | Windows | Linux | macOS |
|---|---|---|---|
| nativeTimestamp | QueryPerformanceCounter | CLOCK_MONOTONIC_RAW (ns) | CLOCK_UPTIME_RAW (ns) |
| systemUptime | GetTickCount64 (ms 해상도) | CLOCK_BOOTTIME | CLOCK_MONOTONIC (절전 포함) |
| sleepFor | 고해상도 대기 타이머 (없으면 Sleep) | clock_nanosleep (절대 마감, EINTR 재시도) | nanosleep |
| sleepUntil(SystemClock) | 100 ms 단위로 나눠 다시 확인 | CLOCK_REALTIME 절대 대기 | 100 ms 단위 |

범용 타이머 · 시간 계산은 Axiontela 의 책임이다.

## hardware — `hardware/Hardware.hpp`

`cpuInfo()` (캐시) · `memoryInfo()` · `pageSize()` · `storageVolumes()` (= `filesystem::volumes`) · `simdFeatureName` · `cacheTypeName`.
SIMD 는 실행 시점 감지 (x86 CPUID + XGETBV 로 운영체제의 AVX/AVX-512 상태 저장 확인, ARM 은 Windows `IsProcessorFeaturePresent` ·
Linux `getauxval(AT_HWCAP)` · macOS `hw.optional.*`). `affinitySupported` 는 macOS 에서 false. GPU 는 다루지 않는다 (Graphics SDK).

## process — `process/Process.hpp`

```cpp
auto r = process::ProcessBuilder("cmake")              // 이름이면 PATH 에서 찾는다 (Windows 는 PATHEXT)
             .args({"--build", "build"})
             .workingDirectory(root)
             .setEnvironment("CLICOLOR", "0")
             .timeout(std::chrono::minutes(5))
             .run();                                    // Result<ProcessResult>: status · stdout · stderr · timedOut · elapsed
auto child = process::ProcessBuilder(exe).standardInput(StreamMode::Pipe).spawn();   // Result<Process>
(void)child->writeInput("data"); child->closeInput(); auto status = child->wait();
```

- 셸을 쓰지 않는다: 실행 파일과 인자를 따로 넘긴다 (Windows 는 `quoteWindowsArgument` 규칙으로 명령줄을 만든다 —
  `.bat`/`.cmd` 는 cmd.exe 가 인자를 다시 해석하므로 `InvalidArgument` 로 거부한다 — 필요하면 `cmd.exe /c` 를 명시적으로 실행한다, [SecurityConsiderations.md](SecurityConsiderations.md)).
- 파이프는 읽기 스레드가 비운다 (교착 없음). `maxOutputBytes` 를 넘는 출력은 읽어서 버리고 `outputTruncated`.
- 자식에게 상속되는 핸들은 표준 스트림 세 개뿐이다.
- `terminate()` 는 POSIX SIGTERM, Windows 는 `kill()` 과 같다 (정상 종료 요청 신호가 없다). 종료 상태 `Signaled` 는 POSIX 만.
- `priority` · `affinity`: Windows 는 일시 정지 상태로 만들어 설정한 뒤 재개 (첫 명령부터 적용), POSIX 는 시작 직후 설정.
  macOS affinity 는 `Unsupported`. 우선순위를 올리는 것 (POSIX nice < 0) 은 권한이 필요할 수 있다 (`PermissionDenied`).
- `currentProcess*`, `processMemory(pid)` · `processCpuTimes(pid)`, `findExecutable`, `CpuUsageMeter` (두 번의 `sample()` 사이 CPU 사용률).

## thread — `thread/Thread.hpp`

현재 스레드: `currentThreadId` · `currentThreadName` / `setCurrentThreadName` · 우선순위 · affinity · `yield` · `hardwareConcurrency`
(Axiontela Threading 위임). 다른 스레드: `ThreadHandle::current()` 로 얻은 핸들을 다른 스레드에서 `setPriority` · `setAffinity` ·
`setName` · `name`. 제한: macOS 는 다른 스레드의 이름 설정 · affinity 가 `Unsupported`, Linux 스레드 이름은 15 바이트 (UTF-8 문자 경계에서 자름).

## library — `library/DynamicLibrary.hpp`

```cpp
auto lib = library::DynamicLibrary::load(pluginDir / library::libraryFileName("myplugin"));   // 절대 경로 (ExactPath, 기본)
auto add = lib->symbol<int (*)(int, int)>("plugin_add");                                     // Result<함수 포인터>
library::LibraryLoader loader; (void)loader.addTrustedDirectory(pluginDir); auto p = loader.load("myplugin");
```

`LibrarySearch::ExactPath` (기본 — 상대 경로는 `InvalidArgument`), `SystemOnly` (Windows System32 · POSIX 기본 검색 — 환경 변수 영향),
`OsDefault` (레거시). 오류 메시지에 운영체제 로더의 설명 (dlerror · Win32) 이 들어간다. 소유권: 이동 전용, 소멸 시 참조 카운트 감소.

## filesystem — `filesystem/FileSystem.hpp` · `File.hpp` · `MemoryMappedFile.hpp` · `Volume.hpp`

- 메타데이터: `fileInfo(path, FollowSymlinks)` → 종류 · 크기 · 권한 · 속성 (ReadOnly · Hidden · System · Archive · Compressed · Encrypted ·
  Sparse · Immutable · AppendOnly …) · 시각 (생성 · 수정 · 접근 · 상태 변경) · 링크 수 · 파일/장치 ID · 소유자 · 링크 대상.
  생성 시각: Windows · macOS 항상, Linux 는 statx 가 주면 (커널 4.11+ · 파일 시스템 지원).
- 바꾸기: `setPermissions` · `setReadOnly` · `setHidden` (Linux 는 속성이 없어 `Unsupported` — 이름의 `.` 이 숨김) · `setModifiedTime`.
- 링크: `createSymbolicLink` (Windows 는 개발자 모드나 권한이 없으면 `PermissionDenied`) · `createHardLink` · `readSymbolicLink` · `isSymbolicLink`.
- 열거: `listDirectory` · `forEachEntry` (재귀 · 깊이 · 숨김 · 링크 따라가기 옵션). 기능: `capabilities(path)`. 경로: `toNativeLongPath`
  (Windows `\\?\`) · `maxPathLength` · `toUtf8` / `fromUtf8`.
- `File`: `open(path, FileOpenOptions)` · `read` / `write` / `writeAll` · `readAt` / `writeAt` · `seek` · `size` · `resize` · `flush`
  (macOS F_FULLFSYNC) · `info` · `lock` / `tryLock` / `unlock` · `release` / `adopt`. `FileLock` = RAII 잠금.
  잠금 의미: Windows LockFileEx, Linux OFD 잠금 (핸들 단위), macOS 파일 전체는 flock (핸들 단위) · 범위는 fcntl (프로세스 단위).
  Windows `readAt`/`writeAt` 은 파일 위치를 옮긴다 (동시 호출은 안전).
- `MemoryMappedFile`: `open(path, MapAccess)` · `map(file, access, offset, length)` (오프셋 정렬은 내부 처리) · `data()` · `flush` · `advise`.
- `volumes(includeVirtual)` · `volumeOf(path)`: 마운트 지점 · 레이블 · 장치 · 파일 시스템 · 전체/여유/사용 가능 공간 · 종류 · 이동식 · 읽기 전용.
  macOS 의 `/Volumes` 아래 이동식 여부는 IOKit 없이 알 수 없어 `nullopt`.

## watcher — `watcher/FileWatcher.hpp`

```cpp
auto w = watcher::FileWatcher::create({.coalesceWindow = std::chrono::milliseconds(50)});
auto id = w->add(dir, {.recursive = true});
for (const auto& e : w->wait(std::chrono::milliseconds(500)).value()) { /* e.kind · e.path · e.oldPath · e.watchRoot */ }
```

이벤트: Created · Modified · Deleted · Renamed (oldPath) · Overflow (다시 훑어야 함) · Error (루트가 사라져 감시 종료 등).
옵션: 재귀 · 종류 마스크 · 경로 필터 · 콜백 (전용 스레드) · 큐 상한. 단일 파일도 감시할 수 있다 (부모 폴더를 보고 그 파일만 넘긴다).
Backend 별 차이: inotify 는 하위 디렉터리마다 감시를 등록한다 (`fs.inotify.max_user_watches` 초과 시 `ResourceExhausted`);
FSEvents 는 항상 재귀라 재귀가 아닌 감시는 바로 아래 항목만 거른다; 이름 바꾸기 짝을 찾지 못하면 Deleted + Created 로 나뉜다.

## power — `power/Power.hpp`

`powerStatus()` → 전원 (AC · Battery · Unknown) · AC 연결 · 배터리 (있음 · 잔량 · 충전 상태 · 남은 시간) · 절전 모드.
`powerCapabilities()`, `PowerNotifier::create(callback)` (Suspending · Resumed). Linux 절전/재개 알림은 `Unsupported` (logind D-Bus 필요).
배터리가 여러 개면 용량 가중 평균. 주변 장치 (마우스 등) 배터리는 제외.

## dialog (선택) — `dialog/Dialog.hpp`

`availability()` · `openFile` · `openFiles` · `saveFile` · `selectDirectory` · `showMessage` · `confirm`. 취소는 오류가 아니다
(`nullopt` / 빈 목록 / `MessageResponse::Cancel`). 필터 확장자는 점 · 별표 없이 (`"png"`) — 아니면 `InvalidArgument` (다이얼로그를 띄우기 전에 검사).
Windows IFileDialog (MTA 스레드에서 불러도 내부에서 STA 스레드를 쓴다), macOS NSOpenPanel/NSSavePanel/NSAlert (주 스레드로 보낸다),
Linux zenity → kdialog. 표시 서버 · 대화형 데스크톱이 없으면 `Unavailable`.

## clipboard (선택) — `clipboard/Clipboard.hpp`

`availability()` · `formats()` · `hasText()` · `text()` · `setText()` · `data(format)` · `setData(format, bytes)` · `clear()`.
텍스트 형식 이름은 `kTextFormat` 로 통일. Windows 는 다른 프로세스가 클립보드를 열고 있으면 짧게 재시도 후 `ResourceBusy`.
Linux 는 wl-clipboard (Wayland) → xclip → xsel (xsel 은 텍스트만, xclip 만 있으면 `clear` 가 `Unsupported`).

## integration (선택) — `integration/Integration.hpp`

`availability()` · `openUrl(url, {allowedSchemes})` (기본 http · https · mailto) · `openFile(file, {allowExecutable})` (실행 형식 거부) ·
`openDirectory` · `openFileManager` · `revealInFileManager` · `openTerminal` · `showNotification` · `urlScheme`.
요청을 넘기고 돌아온다 (열린 프로그램을 기다리지 않는다). 권한 상승 · 시스템 설정 변경은 없다.

## C ABI — `c/platformoryta.h`

`platformoryta_c_abi_version` · `platformoryta_version_string` · `platformoryta_error_code_name` · `platformoryta_operating_system` ·
`platformoryta_logical_cores` · `platformoryta_monotonic_nanoseconds` · `platformoryta_get_environment_variable` (버퍼 + 필요 크기).
오류 값은 `platformoryta_error_code_t` (= `PlatformErrorCode` 숫자). C++ 예외는 경계를 넘지 않는다.
