# Resource Ownership

모든 운영체제 자원은 이동 전용 RAII 타입이 소유한다. 복사는 막혀 있고, 이동하면 원래 객체는 빈 상태 (`valid()` false, 연산은 `InvalidHandle`) 가 된다.
원시 핸들을 꺼내는 함수 (`nativeHandle()`) 는 **빌려준다** — 받은 쪽이 닫으면 안 된다.

| 타입 | 소유하는 것 | 해제 시점 | 소유권 넘기기 |
|---|---|---|---|
| `filesystem::File` | 파일 핸들 / 기술자 | 소멸자 · `close()` | `release()` → `NativeFileHandle` (호출자가 닫는다), `File::adopt(handle)` (가져온다) |
| `filesystem::FileLock` | 잠금 하나 (File 을 빌림) | 소멸자 · `release()` | — File 보다 먼저 소멸해야 한다 |
| `filesystem::MemoryMappedFile` | 매핑 (+ Windows 매핑 객체) | 소멸자 · `unmap()` | — map 뒤 File 을 닫아도 매핑은 유효 |
| `process::Process` | 자식 프로세스 핸들 · pid, 파이프, 읽기 스레드 | 소멸자: 실행 중이면 **강제 종료 후 기다린다** (좀비 · 고아 없음) | `detach()` — 자식을 그대로 두고 손을 뗀다 (POSIX 는 거둬 갈 스레드를 남긴다) |
| `thread::ThreadHandle` | Windows: 복제한 스레드 HANDLE. Linux: tid (소유 없음). macOS: pthread_t | 소멸자 (Windows CloseHandle) | — |
| `library::DynamicLibrary` | 모듈 참조 하나 | 소멸자 · `unload()` — 그 뒤 얻은 함수 포인터 · 데이터 사용 금지 | — |
| `watcher::FileWatcher` | Backend 스레드 · 운영체제 감시 핸들 · 콜백 스레드 · 큐 | 소멸자 · `stop()` — 스레드를 멈추고 합류 | — |
| `power::PowerNotifier` | 운영체제 알림 등록 | 소멸자 — 진행 중 콜백이 끝날 때까지 기다린다 | — |

## 원시 핸들 별칭

공개 헤더는 운영체제 헤더를 쓰지 않으므로 원시 핸들은 정수 / 포인터 별칭이다.

| 별칭 | Windows | POSIX |
|---|---|---|
| `NativeFileHandle` | `HANDLE` (`void*` 비트) | `int` 기술자 (`intptr_t` 로) |
| `ProcessHandle` | 프로세스 `HANDLE` | pid |
| `NativeThreadHandle` | 스레드 `HANDLE` | Linux tid · macOS `pthread_t` |
| `NativeWindowHandle` (다이얼로그 부모) | `HWND` | macOS `NSWindow*` · Linux X11 window id (zenity `--attach`) |

## 상속 · 누수 방지

- 열린 핸들 · 기술자는 자식 프로세스에 상속되지 않는다 (`O_CLOEXEC`, `bInheritHandle = FALSE`, `pipe2(O_CLOEXEC)`).
  자식에게는 `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` / `posix_spawn_file_actions` 로 표준 스트림 세 개만 넘긴다.
- `tests/platform/test_resource_leak.cpp` 가 반복 사용 (파일 · 매핑 · 프로세스 · 감시 · 라이브러리 · 스레드 핸들) 전후의
  핸들 수 (Windows `GetProcessHandleCount`, Linux `/proc/self/fd`, macOS `proc_pidinfo`) 를 비교한다. Windows 에서 통과. 
- ASan 빌드 (Windows) 에서 전체 테스트를 통과했다. LeakSanitizer (Linux) 는 미검증.

## 메모리

공개 API 는 값을 `std::string` · `std::vector` 로 돌려준다 (호출자 소유). 반복 조회 경로에서 할당을 줄이기 위해 불변 값은 캐시하고
(`platformInfo` 는 참조를 돌려준다 — 할당 없음), 파이프 · 감시 버퍼는 재사용한다.
