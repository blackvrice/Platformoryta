# Changelog

이 프로젝트는 [Semantic Versioning](https://semver.org/) 을 따른다. 0.x 에서는 MINOR 가 바뀌면 ABI · API 가 호환되지 않을 수 있다.

## [0.1.0] — 2026-12-17

첫 공개 버전. Axiontela 0.3.0 (PACKAGE 모드, 잠금 파일 `axiontela.lock.json`) 위에 만든 C++23 범용 Platform SDK.

### 추가

- **Platform Information**: 운영체제 · 제품 버전 · 커널 · 빌드 번호 · 바이너리/실제 아키텍처 · 에뮬레이션 (WOW64 · Rosetta 2) ·
  가상화 · 컨테이너 · WSL · 그래픽 세션 · CI 판별, Capability 목록, 빌드 정보 (SDK · Axiontela 버전, 컴파일러, Debug/Release, 정적/공유).
- **Platform Error**: `PlatformError` / `PlatformErrorCode` (Unsupported … UnknownError 13 개), Win32 · HRESULT · errno · macOS 오류 변환,
  Axiontela `Error` 와 양방향 변환.
- **System Path**: 실행 파일 · 응용 프로그램 폴더 · 표준 디렉터리 16 종 (Windows Known Folder, Linux XDG + user-dirs, macOS 표준 위치).
- **Environment**: 환경 변수 조회 · 설정 · 삭제 · 목록 (빈 값과 "없음" 구분), 명령줄, 호스트 · 사용자 이름, 로캘, 시간대, 현재 디렉터리.
- **Platform Time**: 원시 타임스탬프 · 주파수, 해상도, 부팅 후 경과 시간, 고해상도 `sleepFor` · `sleepUntil` (Axiontela 시간 유틸리티와 중복 없음).
- **Hardware**: CPU 제조사 · 모델 · 물리/논리 코어 · 패키지 · 캐시 계층 · SIMD (SSE~AVX-512, AVX-VNNI, NEON · SVE …), 메모리 (물리 · 가상 · 페이지), 볼륨.
- **Process**: 셸 없이 실행 (`ProcessBuilder`), 인자 · 환경 · 작업 디렉터리 · 표준 입출력 파이프, 시간 제한, 우선순위, CPU affinity,
  메모리 · CPU 사용량, 상속 핸들 제한 (Windows `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`, POSIX `O_CLOEXEC` + `posix_spawn`), 파이프 교착 방지.
- **Thread Platform**: 스레드 ID · 이름 · 우선순위 · affinity (현재 스레드는 Axiontela 위임, 다른 스레드는 `ThreadHandle`).
- **Dynamic Library**: 절대 경로 기본 (`LibrarySearch::ExactPath`), 안전한 검색 플래그, 신뢰 디렉터리, 형식 있는 심볼 조회, 상세 오류.
- **File System**: 메타데이터 (생성 시각 · 속성 · 링크 수 · 파일 ID), 권한, 읽기 전용 · 숨김, 심볼릭 · 하드 링크, 열거, 볼륨 · 파일 시스템 기능,
  `File` (위치 · 오프셋 입출력, 잠금), `FileLock`, `MemoryMappedFile`, Windows 긴 경로.
- **File System Watcher**: ReadDirectoryChangesW · inotify · FSEvents, 재귀 · 다중 경로, 종류 필터, 중복 완화, 큐 · 비동기 콜백, Overflow · Error 이벤트, 안전한 종료.
- **Power**: AC · 배터리 상태 · 잔량 · 충전 상태 · 남은 시간 · 절전 모드, 절전/재개 알림 (Windows · macOS).
- **Native Dialog** (선택): 파일 열기 · 여러 파일 · 저장 · 폴더 선택 · 메시지 · 확인 (Windows IFileDialog, macOS NSOpenPanel/NSSavePanel, Linux zenity · kdialog).
- **Clipboard** (선택): 텍스트 · 이진 · 사용자 정의 형식, 형식 목록, 지우기 (Windows, macOS NSPasteboard, Linux wl-clipboard · xclip · xsel).
- **System Integration** (선택): URL (허용 scheme 목록) · 파일 (실행 형식 거부) · 폴더 열기, 파일 관리자에서 보기, 터미널, 데스크톱 알림.
- **C ABI** (`platformoryta/c/platformoryta.h`): 버전 · 오류 이름 · 운영체제 · 코어 수 · 단조 시각 · 환경 변수 (Nova FFI 용 시작점).
- CMake: 정적 · 공유 라이브러리, install / export, Config · ConfigVersion (SameMinorVersion), 심볼 가시성, 버전 헤더, 선택 모듈 끄기 (headless),
  Axiontela 버전 검증 (EXACT), 바이너리 패키지 (`tools/package.cmake`), 소비 프로젝트 검증 (`tools/test_consumer.cmake`).
- 테스트: 단위 · 통합 · 플랫폼 (Capability 정직성 · 반복 초기화 · 스레드 안전 · 자원 누수 · 선택 모듈), 유니코드 · 긴 경로.
- 문서: `docs/` 13 종, 벤치마크 (`benchmarks/`, 측정값은 docs/BenchmarkResults.md).

### 알려진 제한 · 미검증

docs/PlatformSupport.md 의 "검증 상태" 와 docs/Roadmap.md 를 본다. 요약:
- 실제로 빌드 · 테스트한 환경은 Windows 11 x64 (MSVC 19.44, 8 구성) 와 Linux x64 컨테이너 (Clang 21, CMake 없이 — 데스크톱 모듈은 Unavailable 확인만) 이다.
  macOS · ARM64 Backend 는 작성했으나 이 릴리스에서 컴파일 · 실행을 검증하지 못했다 (CI 구성만 있다).
- Linux 절전/재개 알림, XDG Desktop Portal 다이얼로그는 v0.1.0 범위 밖 (Unsupported / 도구 Backend).
- Windows `File::readAt/writeAt` 은 파일 위치를 옮긴다 (동기 핸들의 OVERLAPPED 오프셋 입출력 특성).
