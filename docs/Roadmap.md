# Roadmap

## v0.1.0 (이번 릴리스) — 완료 범위

Phase 0 ~ 6 의 15 개 모듈을 Windows · Linux · macOS Backend 로 구현했다. 검증 상태는 [PlatformSupport.md](PlatformSupport.md) 가 기준이다.

| Phase | 내용 | 상태 |
|---|---|---|
| 0 Architecture | Axiontela 분석, 책임 범위, 공개 API · Backend 계약 | 완료 |
| 1 Foundation | Information · Error · SystemPath · Environment · Time | 완료 (Windows · Linux 검증) |
| 2 System | Hardware · Process · Thread · DynamicLibrary | 완료 (Windows · Linux 검증) |
| 3 File System | FileSystem · FileLock · MemoryMappedFile · Watcher | 완료 (Windows · Linux 검증) |
| 4 Desktop | Dialog · Clipboard · Integration · Power | 완료 (Windows 검증, Linux 는 외부 도구 Backend) |
| 5 Optimization | 캐시 정책, 벤치마크, 스레드 안전 · 누수 테스트 | Windows 측정 · 검증 |
| 6 Release | 패키지 · 소비 검증 · 문서 · CHANGELOG · CI 구성 | Windows 패키지 검증, CI 미실행 |

## 미검증 — 다음 단계에서 가장 먼저

1. **Linux 데스크톱 · CMake 검증** — 컨테이너에서 라이브러리 · 테스트는 통과했다. 그래픽 세션에서의 다이얼로그 · 클립보드 · 연동, CMake 설치 · 패키지, GCC 는 CI 또는 실제 데스크톱에서.
2. **macOS 컴파일 · 실행** — Backend 는 작성됨, 컴파일한 적 없음. Objective-C++ (`Dialog.mm` · `Clipboard.mm`) 포함.
3. **ARM64** (Windows · Linux · macOS) — 실행 환경 없음.
4. **CI 첫 실행** — `.github/workflows/ci.yml` (GitHub 호스트 러너 이름 `windows-11-arm` · `ubuntu-24.04-arm` · `macos-15-intel` 은 실행 시 확인 필요).
5. TSan · LeakSanitizer · clang-tidy 결과.

## v0.2 후보

- Linux: XDG Desktop Portal 다이얼로그 · 알림 · 파일 열기 (D-Bus, sd-bus 또는 GDBus 를 선택적 의존으로 — 도입 시 DependencyPolicy 에 기록),
  systemd-logind `PrepareForSleep` 절전/재개 알림, 클립보드 변경 감지.
- Windows: 토스트 알림 (AUMID 등록 필요), `File::readAt` 의 위치 보존 (중첩 입출력 핸들 옵션).
- macOS: IOKit 으로 이동식 볼륨 판별, FSEvents 이름 바꾸기 짝 정확도 (inode 기반).
- 프로세스: 프로세스 그룹 / Job Object 로 손자까지 종료, 의사 터미널 (PTY).
- C ABI 확장 (Nova FFI): 파일 · 프로세스 · 동적 라이브러리 핸들.
- Axiontela PACKAGE 모드용 Linux · macOS 패키지 (잠금 파일에 플랫폼 추가).

## 계획 없음 (범위 밖)

권한 상승 · 시스템 설정 변경 · 서비스 / 데몬 관리, GPU 정보 (Graphics SDK), 직렬화 · 고수준 저장 (Serivexa / Storage SDK),
스레드 풀 · 스케줄러 (Axiontela).

## 플랫폼 추가 (Android · iOS · FreeBSD)

`OperatingSystem` 열거형에 값이 이미 있다. Backend 추가 방법은 [BackendDevelopment.md](BackendDevelopment.md). FreeBSD 는 `posix`
계층을 그대로 쓰고 Information · Hardware · FileSystem (getmntinfo) · Watcher (kqueue) · Power 를 더하는 것이 출발점이다.
