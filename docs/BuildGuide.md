# Build Guide

## 요구 사항

| | 최소 |
|---|---|
| CMake | 3.28 |
| C++ | C++23 (`std::expected`, `std::print` 불필요). MSVC 19.40+ (VS 2022 17.10+), GCC 14+, Clang 19+ (libstdc++ 14+ 또는 libc++ 19+), Apple Clang 16+ (Xcode 16) |
| 생성기 | Ninja Multi-Config (프리셋 기본) |
| Axiontela | 0.3.0 — 기본적으로 잠금 파일에서 받는다 (아래) |
| 운영체제 | Windows 10 1809+ · Linux (glibc 2.28+; 작업 디렉터리 지정은 2.29+) · macOS 12+ (UniformTypeIdentifiers 는 11+) |

## 프리셋

```powershell
.\build.cmd --preset windows-msvc
```

```powershell
.\build.cmd --build --preset windows-msvc-debug
```

```powershell
.\build.cmd ctest --preset windows-msvc-debug
```

`build.cmd` 는 Visual Studio 개발자 환경 (vcvars64) 을 불러 cmake 를 실행하는 얇은 래퍼다 (개발자 명령 프롬프트에서는 `cmake` 를 바로 써도 된다).

| 구성 프리셋 | 내용 |
|---|---|
| `windows-msvc` | 정적, 정적 CRT 아님 (`/MD`) |
| `windows-msvc-shared` | `BUILD_SHARED_LIBS=ON` (Platformoryta.dll) |
| `windows-msvc-headless` | Dialog · Clipboard · Integration 끔 (user32 · shlwapi · uuid 링크 안 함) |
| `windows-msvc-asan` | `/fsanitize=address` |
| `windows-msvc-axiontela-source` | Axiontela 를 `../Axiontela` 소스로 (SDK 개발용) |
| `linux-gcc` · `linux-clang` · `linux-gcc-headless` · `linux-clang-asan` · `linux-clang-tsan` | Linux |
| `macos-appleclang` (arm64) · `macos-appleclang-x64` | macOS |

빌드 프리셋은 `<구성>-debug` · `-release` · `-relwithdebinfo` (Windows). 한 빌드 폴더에서 세 구성을 모두 만들 수 있다.

## 옵션

| 옵션 | 기본 | 뜻 |
|---|---|---|
| `BUILD_SHARED_LIBS` | OFF | 공유 라이브러리 |
| `PLATFORMORYTA_ENABLE_DIALOG` · `_CLIPBOARD` · `_INTEGRATION` | ON | 데스크톱 모듈 (끄면 `Unsupported` 구현으로 대체) |
| `PLATFORMORYTA_BUILD_TESTS` · `_EXAMPLES` | 최상위일 때 ON | |
| `PLATFORMORYTA_BUILD_BENCHMARKS` | OFF | `benchmarks/` |
| `PLATFORMORYTA_WARNINGS_AS_ERRORS` | OFF | CI 는 ON |
| `PLATFORMORYTA_ENABLE_SANITIZERS` · `_TSAN` | OFF | |
| `PLATFORMORYTA_AXIONTELA_MODE` | PACKAGE | PACKAGE · SYSTEM · SOURCE ([DependencyPolicy.md](DependencyPolicy.md)) |
| `PLATFORMORYTA_AXIONTELA_SOURCE_DIR` | `../Axiontela` | SOURCE 모드 |
| `AXIONTELA_CACHE_DIR` | 사용자 캐시 | PACKAGE 모드의 압축 해제 위치 |
| `PLATFORMORYTA_MSVC_STATIC_RUNTIME` | OFF | `/MT` (Axiontela 패키지와 맞아야 한다) |

## Axiontela 가져오기

- **PACKAGE** (기본): `axiontela.lock.json` 의 플랫폼별 URL 에서 받아 SHA-256 을 확인하고 캐시에 푼다. 현재 잠금 파일에는
  `windows-x64-msvc` 패키지만 있다 (개발 기계의 `file://` 경로). 다른 플랫폼은 SYSTEM 이나 SOURCE 를 쓴다.
- **SYSTEM**: Axiontela 를 직접 빌드 · 설치하고 `-DPLATFORMORYTA_AXIONTELA_MODE=SYSTEM -DCMAKE_PREFIX_PATH=<설치 경로>`.
  CI 가 이 방식이다 (`.github/workflows/ci.yml`).
- **SOURCE**: `-DPLATFORMORYTA_AXIONTELA_MODE=SOURCE` — 같은 빌드 안에서 Axiontela 를 함께 컴파일한다 (새니타이저 계측에 필요).
  이 모드의 결과로는 바이너리 패키지를 만들 수 없다 (`tools/package.cmake` 가 거부).

## 테스트

```powershell
.\build.cmd ctest --preset windows-msvc-debug
```

| ctest 이름 | 실행 파일 | 내용 |
|---|---|---|
| `unit` | `PlatformorytaUnitTests` | 운영체제를 거의 쓰지 않는 단위 테스트 (오류 변환 · 인자 인용 · 텍스트 · C ABI · 버전) |
| `integration` | `PlatformorytaIntegrationTests` | 실제 운영체제 기능 (유니코드 · 긴 경로 · 잘못된 입력 포함) |
| `platform` | `PlatformorytaPlatformTests` | Capability 정직성 · 반복 초기화 · 스레드 안전 · 자원 누수 · 선택 모듈 |

데스크톱이 없는 CI 에서 다이얼로그 · 클립보드 테스트는 `Unavailable` 을 확인하고 (성공으로 치지 않고) 메시지로 남긴다.
대화형 다이얼로그를 띄우는 테스트는 없다 (사람이 눌러야 하므로). doctest 옵션 (`-tc=`, `-s`) 을 실행 파일에 넘길 수 있다.

## Linux 를 CMake 없이 확인 (Docker)

[BackendDevelopment.md](BackendDevelopment.md) "CMake 없이 빠르게 확인".

## 벤치마크

```powershell
.\build.cmd --preset windows-msvc -DPLATFORMORYTA_BUILD_BENCHMARKS=ON
```

```powershell
.\build.cmd --build --preset windows-msvc-release --target platformoryta_benchmarks
```

```powershell
.\build\windows-msvc\benchmarks\Release\platformoryta_benchmarks.exe
```
