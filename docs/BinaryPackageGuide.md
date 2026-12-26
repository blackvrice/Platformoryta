# Binary Package Guide

## 만들기

```powershell
.\build.cmd --build --preset windows-msvc-debug
```

```powershell
.\build.cmd --build --preset windows-msvc-release
```

```powershell
.\build.cmd -DPRESET=windows-msvc -P tools/package.cmake
```

`tools/package.cmake` 는 다시 빌드하지 않는다. 같은 빌드 폴더의 Debug 와 Release 를 한 패키지에 설치하고 (Debug 라이브러리는 접미사 `d`),
SOURCE 모드 빌드 (Axiontela 를 함께 컴파일한 것) 는 거부한다 — 패키지는 정확한 Axiontela 릴리스 버전에 고정되어야 하기 때문이다.

결과 (`out/packages/`):

| 파일 | 내용 |
|---|---|
| `Platformoryta-<ver>-<platform>/` | 펼친 패키지 |
| `Platformoryta-<ver>-<platform>.zip` (Windows) · `.tar.gz` (그 밖) | 배포 아카이브 |
| `Platformoryta-<ver>-<platform>-symbols.zip` | MSVC PDB (Debug · Release) |
| `*.sha256` | 아카이브 체크섬 |

`<platform>` 은 `windows-x64-msvc`, `linux-x64-gcc`, `macos-arm64-appleclang` 처럼 `<os>-<arch>-<compiler>` 이고, 공유 빌드는 `-shared` 가 붙는다.

## 패키지 구조

```
include/platformoryta/...            공개 헤더 + 생성된 Version.hpp · Config.hpp
lib/Platformoryta.lib · Platformorytad.lib      (공유: bin/*.dll + lib/*.lib 가져오기 라이브러리)
lib/cmake/Platformoryta/
    PlatformorytaConfig.cmake · PlatformorytaConfigVersion.cmake · PlatformorytaTargets*.cmake
    axiontela.lock.json · consumer/AxiontelaDependency.cmake
docs/   API · PlatformSupport · BinaryPackageGuide · ThreadSafety · ResourceOwnership · ErrorHandling · SecurityConsiderations
LICENSE · THIRD_PARTY_NOTICES.md · VERSION · CHANGELOG.md
manifest.json          이름 · 버전 · 플랫폼 · 라이브러리 종류 · 컴파일러 · ABI 태그 · 선택 모듈 · Axiontela 의존 버전 · 라이브러리 SHA-256
checksums.sha256       모든 파일의 SHA-256
```

## 쓰기

```cmake
find_package(Platformoryta 0.2 CONFIG REQUIRED)
target_link_libraries(Application PRIVATE Platformoryta::Platform)
```

`CMAKE_PREFIX_PATH` 에 Platformoryta 패키지와 **같은 버전의 Axiontela 패키지** 를 함께 둔다. `PlatformorytaConfig.cmake` 는
`find_dependency(Axiontela <ver> EXACT)` 로 빌드 때와 같은 Axiontela 를 요구하고, 없으면 패키지 안의 잠금 파일로 Axiontela 를
받아 오는 방법 (`consumer/AxiontelaDependency.cmake`) 을 오류 메시지로 알려 준다.

- 버전 호환: `SameMinorVersion` — 0.1.x 끼리만 맞는다 (0.x 에서는 MINOR 마다 ABI 가 바뀔 수 있다).
- 구성: Debug 앱은 `Platformorytad`, Release · RelWithDebInfo · MinSizeRel 은 Release 라이브러리 (`MAP_IMPORTED_CONFIG_*`).
- MSVC 런타임: 패키지는 `/MD` (동적 CRT). 같은 런타임으로 빌드한다. 다르면 링크 시 `detect_mismatch` 오류가 난다.
- 정적 패키지를 링크하면 운영체제 라이브러리 (shell32 · ole32 · advapi32 · powrprof …) 는 타깃의 `INTERFACE_LINK_LIBRARIES` 로 따라온다.

## 소비 검증

```powershell
.\build.cmd -DPACKAGE_DIR=out/packages/Platformoryta-0.1.0-windows-x64-msvc -P tools/test_consumer.cmake
```

`tools/test_consumer.cmake` 가 하는 일:
1. `checksums.sha256` 로 모든 파일을 확인하고 `manifest.json` 의 필수 항목을 읽는다.
2. 패키지에 소스 (`.cpp` · `.mm` · `.inl`) 가 새어 들어가지 않았는지, 필수 파일이 있는지, 공개 헤더가 운영체제 · 내부 헤더를 include 하지 않는지 본다.
3. 소스 트리를 보지 않고 `CMAKE_PREFIX_PATH = 패키지 + Axiontela 패키지` 로 `packaging/consumer` 를 Debug · Release · RelWithDebInfo 로
   구성 · 빌드 · 실행한다 (실행 파일이 버전 · 플랫폼 정보 · 오류 변환 · 파일 입출력 · 프로세스 · C ABI 를 확인).

Axiontela 패키지 위치는 기본적으로 PACKAGE 모드의 캐시에서 찾고, 다르면 `-DAXIONTELA_DIR=<경로>` 로 준다.
