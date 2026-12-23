# Security Considerations

Platformoryta 는 권한 상승 · 시스템 설정 변경 기능을 제공하지 않는다 (v0.1.0 범위 밖). 아래는 API 가 기본으로 막는 위험과 사용자가 알아야 할 것이다.

## 프로세스 실행

- **셸을 쓰지 않는다.** 실행 파일과 인자를 분리해 넘기므로 인자 안의 `;` `|` `&&` `$()` 가 해석되지 않는다.
  - POSIX: `posix_spawn(argv)` — 인자 그대로.
  - Windows: `CreateProcessW` 명령줄을 `quoteWindowsArgument` (CommandLineToArgvW / MSVC CRT 규칙) 로 만든다. 받는 프로그램이 다른 규칙으로
    명령줄을 해석하면 (일부 오래된 프로그램) 결과가 다를 수 있다.
  - Windows `.bat` / `.cmd` 는 `cmd.exe` 가 인자를 다시 해석하므로 (`BatBadBut` 류 주입) `InvalidArgument` 로 거부한다. 꼭 필요하면 호출자가
    `cmd.exe /c` 와 인자를 직접 구성하고 그 위험을 진다.
- **실행 파일 검색**: 이름만 주면 `PATH` 에서 찾는다 (Windows 는 현재 디렉터리를 먼저 보지 않는다 — `NoDefaultCurrentDirectoryInExePath` 와 같은 동작).
  신뢰할 수 없는 `PATH` 환경에서는 절대 경로를 쓴다.
- **핸들 상속**: 자식은 표준 스트림 세 개만 받는다 (다른 파일 · 소켓 · 파이프가 새지 않는다).
- **환경**: `ProcessBuilder::clearEnvironment()` 로 부모 환경 (비밀 값 포함) 을 넘기지 않을 수 있다.
- **출력 크기**: `maxOutputBytes` 로 자식이 메모리를 고갈시키지 못하게 한다 (기본 스트림마다 16 MiB).

## 동적 라이브러리

- 기본 `LibrarySearch::ExactPath` — **절대 경로만** 받는다. 상대 경로 · 이름만 주면 `InvalidArgument`. DLL 심기 (search-order hijacking) 를 막는다.
- Windows: `LoadLibraryExW` + `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS` (의존 DLL 도 현재 디렉터리 · PATH 에서 찾지 않는다).
  `SystemOnly` 는 `LOAD_LIBRARY_SEARCH_SYSTEM32`.
- POSIX: `SystemOnly` 는 이름만 허용하고 동적 로더 기본 검색을 쓴다 — `LD_LIBRARY_PATH` · `DYLD_*` 의 영향을 받는다 (운영체제 정책).
- `LibraryLoader` 는 호출자가 등록한 절대 경로 신뢰 디렉터리에서만 찾고, 이름에 경로 구분자 · `..` 가 있으면 거부한다.
- 라이브러리를 로드하면 그 초기화 코드가 실행된다. 서명 검증은 하지 않는다 — 신뢰 디렉터리의 쓰기 권한을 관리한다.

## 시스템 연동

- `openUrl` 은 허용 scheme 목록 (기본 `http` · `https` · `mailto`) 만 연다. `file:` · `javascript:` · 사용자 정의 프로토콜 처리기는 명시적으로 허용해야 한다.
- `openFile` 은 실행 형식 (Windows 는 `AssocIsDangerous` 가 위험하다고 보는 형식과 확장자 없는 파일, POSIX 실행 비트 · `.desktop` · `.sh` · `.AppImage` …) 을
  `PermissionDenied` 로 거부한다. `allowExecutable = true` 로만 연다.
- 알림 · Linux 도구 호출은 텍스트를 인자로 넘긴다 (셸 · AppleScript 소스에 끼워 넣지 않는다 — macOS `osascript` 는 argv 로 받는다).

## 파일 시스템

- 열린 파일은 상속되지 않는다. `File::open` 의 `CreateNew` 는 원자적 (`O_EXCL` · `CREATE_NEW`) — 확인 후 만들기 경쟁 (TOCTOU) 이 없다.
- 심볼릭 링크: `fileInfo(..., FollowSymlinks::No)` 로 링크 자체를 본다. 디렉터리 열거는 기본적으로 링크를 따라가지 않는다 (순환 · 경로 탈출 방지).
- `applicationDirectoryFor(base, appName)` 는 앱 이름에 구분자 · `..` · 드라이브 문자를 허용하지 않는다.
- 임시 파일 이름 생성 기능은 없다 — 표준 라이브러리나 `File::open(CreateNew)` 를 쓴다.

## 환경 변수

환경 변수는 같은 사용자의 다른 프로세스 (`/proc/<pid>/environ`) 와 자식에게 보인다. 비밀 값을 환경으로 넘기지 않는 것이 좋다.
`setVariable` 은 프로세스 전역이며 스레드 안전 제한이 있다 ([ThreadSafety.md](ThreadSafety.md)).

## 클립보드 · 다이얼로그

클립보드는 같은 데스크톱 세션의 모든 프로그램이 읽을 수 있다. 비밀 값을 복사하지 않는다 (Windows 클립보드 기록 · 클라우드 동기화 제외 형식은 v0.1.0 에서 지원하지 않는다).
