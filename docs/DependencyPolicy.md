# Dependency Policy

## 허용되는 의존성

| 의존성 | 범위 | 방식 |
|---|---|---|
| C++23 표준 라이브러리 | 전체 | — |
| **Axiontela 0.3.0** (Base · Text · Platform · Threading · System) | 전체 | `axiontela.lock.json` 의 정확한 버전. 기본 PACKAGE 모드 (잠금 파일의 아카이브를 SHA-256 확인 후 사용자 캐시에 풀어 `find_package`), SYSTEM (이미 설치된 패키지), SOURCE (로컬 체크아웃 — SDK 개발 전용, 패키지 생성 거부). `cmake/AxiontelaDependency.cmake` 는 Axiontela 원본 사본이다 |
| 운영체제 시스템 라이브러리 | Backend 안 | Windows: shell32 · ole32 · advapi32 · powrprof (+ user32 · shlwapi · uuid 는 데스크톱 모듈을 켰을 때). Linux: libdl · pthread. macOS: CoreFoundation · CoreServices · IOKit · Foundation (+ AppKit · UniformTypeIdentifiers 는 Dialog/Clipboard 를 켰을 때) |
| doctest | 테스트만 | `tests/third_party/doctest` (MIT, 배포 패키지에 없음) |

Linux 데스크톱 모듈은 GUI 라이브러리 (GTK · Qt · X11 · Wayland · D-Bus 클라이언트) 를 **링크하지 않는다**. 실행 시 zenity · xclip 같은
외부 프로그램을 셸 없이 띄우고, 없으면 `Unavailable` 을 돌려준다. 그래서 서버 · headless 빌드에도 GUI 시스템 라이브러리 의존이 생기지 않는다.
`PLATFORMORYTA_ENABLE_DIALOG/CLIPBOARD/INTEGRATION=OFF` 로 그 코드 자체를 뺄 수 있다 (`*-headless` 프리셋).

## 금지되는 의존성

Mathoryta · Serivexa · Nexoryta · Cytoryta · Dynamoryta · Thesoryta · Sonoryta · Graphics SDK · Graphics UI · Sandbox 에 의존하지 않는다.
Platformoryta 는 이 SDK 들이 의존할 수 있는 하위 기반 SDK 다 (역방향 의존 금지). 새 의존성을 넣으려면 이 문서에 이유와 영향 범위를 먼저 적는다.

## Axiontela 와의 중복 검토 (v0.1.0)

| 영역 | Axiontela 에 있는 것 | Platformoryta 의 처리 |
|---|---|---|
| Result / Error | `axiontela::Result`, `Error`, `ErrorCode` | 다시 만들지 않음. `PlatformError` 는 원시 오류 범주 · 값과 13 개 공통 코드를 더하고 양방향 변환 |
| UTF-8/UTF-16 | Text | 감싸서 사용 |
| 실행 파일 경로 · 플랫폼 기본값 | Platform (`executablePath`, `PlatformInfo`, `environmentVariable`) | 실행 파일 경로는 위임. 환경 변수는 Axiontela 가 빈 값과 "없음" 을 구분하지 않아 Backend 가 직접 조회 (차이 문서화) |
| 현재 스레드 제어 · 스레드 ID · 하드웨어 동시성 | Threading | 위임. 다른 스레드 제어 · 조회 함수만 추가 |
| CPU 기본 정보 · 물리 메모리 | System | 위임. 캐시 계층 · SIMD · 가상 메모리 · 볼륨만 추가 |
| 스레드 풀 · 스케줄러 · 동기화 · 타이머 · 시간 계산 | Threading · Task · Utility | 만들지 않음 |
| 직렬화 · 고수준 저장 · 캐싱 | (Serivexa · 향후 Storage SDK) | 만들지 않음 |
| GPU 정보 | (Graphics SDK) | 만들지 않음 |

## 버전 검증

- 구성 시 `cmake/PlatformorytaAxiontelaVersion.cmake` 가 찾은 Axiontela 버전이 잠금 파일과 같은지 확인한다 (다르면 구성 실패).
- 설치된 `PlatformorytaConfig.cmake` 는 `find_dependency(Axiontela <빌드 때 버전> EXACT ...)` 로 같은 버전을 요구한다.
- ABI 이름공간 (`abi_v0_1`) 과 MSVC `detect_mismatch` 가 다른 버전 · 다른 구성 (Debug/Release) 의 오브젝트 혼합을 링크 오류로 만든다.
