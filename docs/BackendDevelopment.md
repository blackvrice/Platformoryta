# Backend Development

새 운영체제 (예: FreeBSD, Android) 를 추가하거나 기존 Backend 를 고칠 때의 규칙.

## 1. 계약

`src/internal/Backend.hpp` 의 `detail::backend::*` 함수를 **모두** 정의한다. 하나라도 빠지면 링크 오류로 드러난다.
추가로 Backend 가 정의하는 것:

| 정의할 것 | 위치 예 |
|---|---|
| `struct Process::Impl` 과 `Process` 의 멤버 함수, `spawnProcess` | `posix/Process.cpp` |
| `NativeWatcher` 구현과 `createNativeWatcher` | `linux/Watcher.cpp` |
| `struct PowerNotifier::Impl`, `createPowerNotifier` · `destroyPowerNotifier` — 정의 뒤에 `#include "internal/PowerNotifierMembers.inl"` | `macos/Power.cpp` |
| 선택 모듈 (Dialog · Clipboard · Integration) 의 Backend 함수 | `windows/Dialog.cpp` … |

## 2. 파일 배치 · CMake

1. `src/backends/<os>/` 를 만든다. POSIX 계열이면 `src/backends/posix` 를 함께 쓰고 차이만 `<os>/` 에 둔다
   (`detail::posix::setProcessAffinity` · `setProcessNice` 같은 도우미를 운영체제 폴더에서 정의).
2. `cmake/PlatformorytaSources.cmake` 의 Backend 선택에 분기를 더하고, 시스템 라이브러리를 `--- 운영체제 시스템 라이브러리 ---` 에 적는다.
3. 선택 모듈 파일 이름은 `Dialog` · `Clipboard` · `Integration` 그대로 (모듈을 끄면 같은 이름의 `unsupported/` 파일로 바뀐다).
4. `cmake/PlatformorytaPlatformId.cmake` 에 패키지 이름 (`<os>-<arch>-<compiler>`) 을 더한다.

## 3. 구현 규칙

- **공개 헤더에 운영체제 헤더를 넣지 않는다.** 원시 타입은 Backend 안에서만.
- **가짜 성공 금지.** 구현하지 않았거나 운영체제가 제공하지 않으면 `PlatformErrorCode::Unsupported`, 지원하지만 지금 쓸 수 없으면
  `Unavailable`. 그리고 `queryCapabilities` 의 해당 Capability 를 끈다 — `tests/platform/test_capabilities.cpp` 가 "켜진 것은 실제로 동작" 을 검사한다.
- **추정 금지.** 운영체제가 주지 않는 값은 0 / 빈 문자열 / `nullopt` / `Unknown`.
- **오류는 원시 값과 함께**: `nativeError(errnoCode(e), "what failed", context)` — 메시지는 "무엇이 실패했는지", context 는 경로 · 이름.
  errno 는 다른 호출 전에 읽는다 (`posix::lastError`).
- **자원은 RAII**: `posix::Fd`, `win::Handle`, `win::ComPtr`. 모든 기술자 · 핸들은 상속되지 않게 연다 (`O_CLOEXEC`, `bInheritHandle=FALSE`).
- **셸 금지**: 외부 프로그램은 실행 파일 + 인자로 (`ProcessBuilder`).
- **바쁜 대기 금지**: 대기는 운영체제 대기 객체 (IOCP, poll, kqueue, dispatch) 로. 대체 경로의 polling 은 간격을 늘려 간다.
- **문자열**: 공개 API 는 UTF-8. Windows 는 경계에서 한 번만 `widen` / `narrow`.
- 경고: `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast` / `/W4` 에서 경고 없이 (CI 는 경고를 오류로).

## 4. 검증

1. `tests/` 전체 (unit · integration · platform) 를 새 환경에서 실행한다. 실행할 수 없는 기능 (데스크톱 없는 CI 등) 은 테스트가
   `Unavailable` 을 확인하고 이유를 `MESSAGE` 로 남긴다 — 성공으로 치지 않는다.
2. `tests/platform/test_resource_leak.cpp` 의 핸들 · 기술자 수 검사를 그 운영체제에 맞게 구현한다 (Windows `GetProcessHandleCount`,
   Linux `/proc/self/fd`, macOS `proc_pidinfo(PROC_PIDLISTFDS)`).
3. [PlatformSupport.md](PlatformSupport.md) 의 검증 표와 기능 표를 갱신한다. 실행하지 못했으면 "미검증" 으로 적는다.

## 5. CMake 없이 빠르게 확인 (Linux 컨테이너)

```powershell
docker run --rm -v "E:/source/Platformoryta:/src:ro" -v "E:/source/Axiontela:/axiontela:ro" -v platformoryta-linux-out:/out nova-verify:llvm-21.1.8 sh /src/tools/linux_verify.sh all
```

출력 폴더는 Docker **이름 있는 볼륨** 으로 둔다 — Windows 폴더 바인드 마운트에 컴파일 결과를 쓰면 Docker Desktop 파일 공유가 멈추는 일이 있었다.
