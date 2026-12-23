# Architecture

## 계층

```
 상위 애플리케이션 · SDK (Sandbox, Nova, Graphics SDK, Graphics UI, ASTELUN, 도구, 서버)
        │  #include <platformoryta/...>  — 운영체제 헤더 없음, 전처리 분기 불필요
        ▼
 Public API (include/platformoryta)      값 타입 · RAII 타입 · Result<T> = std::expected<T, PlatformError>
        │
 Common (src/common)                     인자 검증 · 캐시 · 공통 정책 (중복 완화, scheme 검사, 실행 형식 거부 …)
        │  detail::backend::* (src/internal/Backend.hpp — 운영체제마다 한 벌)
        ▼
 Backend (src/backends/<os>)             windows │ posix + linux │ posix + macos │ unsupported (꺼진 선택 모듈)
        │
 Axiontela 0.3.0 (Base · Text · Platform · Threading · System)  +  운영체제 시스템 라이브러리
```

- **Public API 와 Backend 분리**: 공개 헤더는 `<windows.h>` · `<unistd.h>` · CoreFoundation 같은 운영체제 헤더를 include 하지 않는다
  (`tools/test_consumer.cmake` 가 패키지의 공개 헤더를 검사한다). 원시 핸들은 정수 · `void*` 별칭 (`NativeFileHandle`, `ProcessHandle`,
  `NativeThreadHandle`, `NativeWindowHandle`) 으로만 노출한다.
- **Backend 계약**: `src/internal/Backend.hpp` 에 선언된 함수를 각 운영체제 Backend 가 모두 정의한다. 한 바이너리에는 한 운영체제의
  Backend 만 들어간다 (구성 시점 선택 — `cmake/PlatformorytaSources.cmake`). 정의가 빠지면 링크 오류로 드러난다.
  `Process::Impl`, `PowerNotifier::Impl`, `NativeWatcher` 처럼 운영체제 상태를 가진 타입은 Backend 가 정의한다.
- **POSIX 공유 계층**: `src/backends/posix` 는 Linux · macOS 가 함께 쓰는 코드 (open/pread/mmap/잠금, posix_spawn, dlopen, 환경, 시계,
  스레드). 운영체제별 차이는 `#if defined(__linux__)` / `__APPLE__` 로 그 파일 안에서, 또는 `detail::posix::*` 도우미
  (`setProcessAffinity`, `setProcessNice`) 를 운영체제 폴더에서 정의해 처리한다.
- **선택 모듈**: Dialog · Clipboard · Integration 을 끄면 (`PLATFORMORYTA_ENABLE_*=OFF`) 그 Backend 파일 대신
  `src/backends/unsupported/<Module>.cpp` 가 들어가 모든 함수가 `Unsupported` 를 돌려준다. API 는 그대로 링크되므로 사용하는 쪽에
  전처리 분기가 필요 없다. `Config.hpp` 의 `PLATFORMORYTA_HAS_*` 와 `information::buildInfo()` 가 무엇이 들어 있는지 알려 준다.

## Axiontela 와의 경계

Platformoryta 는 Axiontela 에 이미 있는 것을 다시 만들지 않는다 ([DependencyPolicy.md](DependencyPolicy.md)).

| 기능 | 출처 |
|---|---|
| `Result` · `Error` · 오류 코드 | Axiontela Base — `PlatformError` 는 원시 오류 코드 · 범주를 더하고 `toAxiontelaError` / `fromAxiontelaError` 로 오간다 |
| UTF-8 ↔ UTF-16 | Axiontela Text (`detail::widen` / `narrow` 가 감싼다) |
| 실행 파일 경로 · 콘솔 · 기본 플랫폼 정보 | Axiontela Platform (`executablePath`, `PlatformInfo`) |
| 현재 스레드 이름 · 우선순위 · affinity · ID · 하드웨어 동시성 | Axiontela Threading — Platformoryta 는 **다른 스레드** 제어 (`ThreadHandle`) 와 조회 함수를 더한다 |
| CPU 제조사 · 모델 · 코어 수 · 캐시 라인 · 물리 메모리 | Axiontela System — Platformoryta 는 캐시 계층 · SIMD · 가상 메모리 · 저장 장치를 더한다 |
| 스레드 풀 · 작업 스케줄러 · 동기화 · 범용 타이머 · 시간 계산 | Axiontela (Platformoryta 에 없음) |

## 캐시 정책

| 값 | 정책 |
|---|---|
| `platformInfo` · `capabilities` · `runtimeEnvironment` · `buildInfo` · `cpuInfo` · `pageSize` · `nativeTimestampFrequency` | 첫 호출에서 한 번 조회 (스레드 안전한 지역 static), 프로세스 끝까지 유효 |
| `memoryInfo` · 볼륨 · 전원 · 환경 변수 · 표준 디렉터리 · `isDebuggerAttached` | 매번 조회 (바뀔 수 있다) |

## 이벤트 · 스레드 모델

- **FileWatcher**: Backend 스레드 하나 (Windows IOCP, Linux inotify + eventfd 를 poll, macOS FSEvents 직렬 dispatch 큐) 가 원시 이벤트를
  공통 큐로 넘긴다. 공통 코드가 필터 · 중복 완화 (coalesceWindow) · 큐 상한 (넘치면 Overflow) 을 처리하고, 콜백을 쓰면 전용 콜백 스레드
  하나가 차례로 부른다.
- **Process**: 파이프마다 읽기 스레드가 하나씩 비워 자식이 출력 버퍼가 차서 멈추는 교착을 막는다. 손자 프로세스가 쓰기 끝을 물려받아
  EOF 가 오지 않으면 짧은 유예 뒤 읽기를 취소한다.
- **PowerNotifier**: Windows `PowerRegisterSuspendResumeNotification` 콜백, macOS IOKit 알림 포트의 dispatch 큐.

## 디렉터리

```
include/platformoryta/   공개 헤더 (모듈별 폴더) · c/platformoryta.h (C ABI) · platform.hpp (전체)
src/common/              공통 구현
src/internal/            Backend 계약 · 텍스트 도우미 · PowerNotifier 공통 멤버 (.inl)
src/backends/            windows · posix · linux · macos · unsupported
tests/                   unit · integration · platform · support (자식 프로세스 · 테스트 라이브러리) · third_party/doctest
benchmarks/ examples/ packaging/consumer/ tools/ cmake/ docs/
```
