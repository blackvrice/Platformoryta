# Platform Support

## 검증 상태 (v0.1.0)

"검증" = 이 저장소에서 실제로 빌드하고 테스트 (`unit` · `integration` · `platform`) 를 실행해 통과한 것. 작성만 하고 실행하지 못한 것은
**미검증** 으로 적는다. 측정하지 않은 성능은 적지 않는다 ([BenchmarkResults.md](BenchmarkResults.md)).

| 환경 | 컴파일러 | 아키텍처 | 상태 | 내용 |
|---|---|---|---|---|
| Windows 11 Pro 26H2 (10.0.26300) | MSVC 19.44 (VS 2022) | x86-64 | **검증** | 정적 Debug · Release · RelWithDebInfo, 공유 Debug · Release, headless (선택 모듈 끔), ASan Debug — 모두 3/3 테스트 통과 (경고를 오류로). 바이너리 패키지 생성 · 소비 프로젝트 검증 |
| Linux (Ubuntu 26.04 컨테이너) | Clang 21.1.8 + libstdc++ 15 | x86-64 | **검증 (컨테이너)** — 아래 "Linux 컨테이너 검증" | CMake 없이 `tools/linux_verify.sh` 로 정적 라이브러리 · 테스트를 빌드, unit 27 · integration 86 · platform 13 테스트 케이스 모두 통과 (비 root 사용자) |
| Linux | GCC | x86-64 | 미검증 | CI 구성 (`.github/workflows/ci.yml`) 만 |
| Linux | GCC / Clang | ARM64 | 미검증 | CI 구성만 |
| macOS | Apple Clang | ARM64 · x86-64 | **미검증** | Backend (`src/backends/macos`, `.mm` 2 개) 를 작성했으나 이 릴리스에서 컴파일하지 못했다. CI 구성만 |
| Windows | MSVC / Clang | ARM64 | 미검증 | ARM64 경로 (IsProcessorFeaturePresent SIMD, IsWow64Process2) 는 코드만 있다 |
| Android · iOS · FreeBSD | — | — | 미지원 | Backend 추가 방법: [BackendDevelopment.md](BackendDevelopment.md). 구성하면 CMake 가 명확한 오류로 멈춘다 |

### Linux 컨테이너 검증

`tools/linux_verify.sh` (clang++ 직접 호출, `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wold-style-cast`) 로
Axiontela (읽기 전용) + Platformoryta + 테스트를 컴파일한다. 1 차 실행에서 Linux · POSIX Backend 의 컴파일 오류를 찾아 고쳤다
(C 헤더의 typedef/함수 이름 충돌 포함 — MSVC 가 놓친 실제 결함). 2026-12-17 재실행: 경고 0 으로 컴파일 · 링크, 세 테스트 실행 파일 모두 통과 (unit 284 · integration 432 · platform 745 assertions).
환경: Ubuntu 26.04.1 컨테이너, WSL2 커널 6.18, Docker overlay 파일 시스템, 그래픽 세션 없음.
이 환경에서 검증되지 않은 것: 다이얼로그 · 클립보드 · 시스템 연동 (표시 서버가 없어 `Unavailable` 을 확인하는 데 그침), 배터리 (없음),
CMake 빌드 · 설치 · 패키지 (컨테이너에 CMake 가 없다 — CI 의 linux 작업), GCC, 공유 라이브러리, ASan / TSan.
출력 폴더는 이름 있는 볼륨으로 둔다 — Windows 폴더 바인드 마운트에 쓰는 동안 Docker Desktop 이 멈춘 적이 있다.

## 기능 지원 표

○ 지원 · △ 제한 있음 (비고) · ✕ `Unsupported` · ◇ 외부 도구가 있을 때 (없으면 `Unavailable`)

| 기능 | Windows | Linux | macOS | 비고 |
|---|---|---|---|---|
| 플랫폼 · 런타임 정보 | ○ | ○ | ○ | 컨테이너 · WSL 판별은 Linux 만 |
| 오류 변환 | ○ Win32 · HRESULT · errno | ○ errno | ○ errno · OSStatus/kern_return 범주 | |
| 표준 디렉터리 | ○ Known Folder | ○ XDG · user-dirs | ○ 표준 위치 | |
| 환경 · 로캘 · 시간대 | ○ | ○ | ○ | |
| 원시 시계 · 고해상도 대기 | ○ | ○ | ○ | |
| CPU · 캐시 · SIMD | ○ | ○ sysfs · HWCAP | ○ sysctl (perflevel) | |
| 메모리 · 가상 메모리 | ○ | ○ /proc/meminfo | ○ vm.swapusage | |
| 볼륨 · 이동식 판별 | ○ | ○ mountinfo · sysfs | △ /Volumes 이동식 여부 모름 | |
| 프로세스 실행 · 파이프 · 시간 제한 | ○ | ○ posix_spawn · pidfd | ○ posix_spawn · kqueue | |
| SIGTERM 식 정상 종료 요청 | △ kill 과 같음 | ○ | ○ | |
| 프로세스 우선순위 | ○ | ○ (올리기는 권한) | ○ (올리기는 권한) | |
| 프로세스 · 스레드 affinity | ○ | ○ | ✕ | 운영체제에 API 없음 |
| 다른 스레드 이름 설정 | ○ (1607+) | ○ /proc comm | ✕ | macOS 는 자기 스레드만 |
| 동적 라이브러리 | ○ | ○ | ○ | |
| 파일 생성 시각 | ○ | △ statx 가 줄 때 | ○ | |
| 숨김 속성 설정 | ○ | ✕ (이름 규칙) | ○ UF_HIDDEN | |
| 심볼릭 링크 생성 | △ 개발자 모드 · 권한 | ○ | ○ | |
| 파일 잠금 | ○ 핸들 단위 | ○ OFD (핸들 단위) | △ 범위 잠금은 프로세스 단위 | |
| 메모리 매핑 | ○ | ○ | ○ | |
| 파일 감시 (재귀) | ○ | ○ (watch 한도) | ○ | |
| 전원 상태 | ○ | ○ sysfs | ○ IOKit | |
| 절전/재개 알림 | ○ | ✕ | ○ | Linux 는 logind D-Bus 필요 |
| 네이티브 다이얼로그 | ○ IFileDialog | ◇ zenity · kdialog | ○ AppKit | XDG Portal 은 로드맵 |
| 클립보드 | ○ | ◇ wl-clipboard · xclip · xsel | ○ NSPasteboard | |
| URL · 파일 열기 · 파일 관리자 | ○ | ◇ xdg-open · gio · gdbus | ○ open | |
| 터미널 | ○ wt → cmd | ◇ $TERMINAL → 후보 목록 | ○ Terminal.app | |
| 데스크톱 알림 | △ 알림 영역 풍선 (Windows 10+ 는 토스트로 표시) | ◇ notify-send · gdbus | ○ osascript | |
| 긴 경로 | ○ `\\?\` | ○ | ○ | |

## 알려진 동작 차이

- Windows `File::readAt`/`writeAt` 은 동기 핸들의 OVERLAPPED 오프셋 입출력이라 파일 위치를 옮긴다 (위치 독립 동시 호출은 안전).
- Windows 심볼릭 링크는 개발자 모드 또는 SeCreateSymbolicLinkPrivilege 가 없으면 `PermissionDenied` (win32 1314) — 정확한 결과로 돌려준다.
- ASan 빌드 (MSVC) 는 PACKAGE 모드 Axiontela 가 계측되지 않아 Axiontela 내부 코드는 검사하지 않는다 (STL 주석 끔: `_DISABLE_*_ANNOTATION`).
- macOS 의 스레드 우선순위는 Axiontela 가 처리하는 현재 스레드와 `ThreadHandle` 의 `pthread_setschedparam` 이 SCHED_OTHER 범위 안에서 동작한다.
- Linux `userName` 은 passwd 항목이 없는 uid 에서 `NotFound`.
