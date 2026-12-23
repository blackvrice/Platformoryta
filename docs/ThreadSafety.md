# Thread Safety

용어
- **재진입 가능**: 서로 다른 스레드에서 동시에 불러도 된다 (공유 상태 없음 또는 내부 동기화).
- **객체 단위**: 서로 다른 객체는 동시에 써도 되지만 한 객체를 여러 스레드가 동시에 쓰면 안 된다 (`std::vector` 와 같은 규칙).
- **프로세스 전역**: 운영체제 상태를 바꾼다 — 다른 스레드 · 라이브러리의 동작에 영향을 준다.

| 모듈 · 타입 | 정책 | 비고 |
|---|---|---|
| information | 재진입 가능 | 캐시 값은 스레드 안전한 지역 static 으로 한 번 초기화, 반환 참조는 프로세스 끝까지 유효 |
| error | 재진입 가능 | 값 타입. `lastNativeError()` 는 호출한 스레드의 errno / GetLastError |
| path · hardware · time · volume · filesystem 함수 | 재진입 가능 | path · `userName` · `locale` 은 환경 변수를 읽는다 — 아래 "환경 변수" |
| environment 조회 | 재진입 가능 (조건) | 다른 스레드가 동시에 환경을 바꾸지 않을 때 |
| `setVariable` · `removeVariable` · `setCurrentDirectory` | **프로세스 전역** | 아래 |
| `ProcessBuilder` | 값 타입 | 복사해서 여러 스레드에서 `run` 해도 된다 |
| `Process` | 객체 단위 | 내부 읽기 스레드와의 동기화는 SDK 가 처리 |
| `ThreadHandle` | 객체 단위 | 대상 스레드가 끝난 뒤의 호출은 운영체제가 `InvalidHandle` / `NotFound` 를 돌려준다 |
| `DynamicLibrary` | 객체 단위, `load`/`symbol` 은 재진입 가능 | POSIX dlerror 는 glibc · macOS 에서 스레드별 |
| `LibraryLoader` | 설정 뒤 읽기 전용 | `addTrustedDirectory` 와 `load` 를 동시에 하지 않는다 |
| `File` | 객체 단위 | `read`/`write`/`seek` 은 공유 위치를 쓴다. 여러 스레드가 한 `File` 을 쓰려면 `readAt`/`writeAt` (운영체제 수준에서 원자적인 오프셋 입출력) |
| `FileLock` | 객체 단위 | 잠금은 다른 프로세스 · 다른 핸들에 대한 것. 같은 프로세스 안 스레드 간 동기화에 쓰지 않는다 (macOS 범위 잠금은 프로세스 단위라 같은 프로세스에서 겹쳐도 막히지 않는다) |
| `MemoryMappedFile` | 객체 단위 | 매핑된 바이트에 대한 동기화는 호출자 책임 |
| `FileWatcher` | `add` · `remove` · `poll` · `wait` · `stop` 은 재진입 가능 | 콜백은 전용 스레드 하나에서 차례로. 콜백 안에서 `stop()` · 소멸 금지 (교착) — `requestStop()` |
| `PowerNotifier` | 객체 단위 | 콜백은 운영체제 / 내부 스레드에서. 빨리 돌아와야 하고 notifier 를 소멸시키면 안 된다 |
| dialog | 재진입 가능 | 여러 스레드에서 동시에 부르면 다이얼로그가 여러 개 뜬다 (모달 순서는 운영체제가 정한다). macOS 는 주 스레드로 보내므로 **주 스레드가 막혀 있으면 기다리다 교착** — 주 스레드가 이벤트 루프를 돌 때 부른다 |
| clipboard | 재진입 가능 (직렬화) | 시스템 전역 — 다른 프로그램이 언제든 바꾼다. `text()` 뒤 `formats()` 의 일관성은 보장하지 않는다 |
| integration | 재진입 가능 | |
| C ABI | 재진입 가능 | `platformoryta_get_environment_variable` 은 환경 변수 규칙을 따른다 |

## 환경 변수 · 현재 디렉터리 (프로세스 전역)

- POSIX `setenv`/`unsetenv` 는 다른 스레드의 `getenv` 와 동시에 실행하면 정의되지 않은 동작이다 (glibc 는 이전 문자열을 해제하지 않아
  충돌은 드물지만 표준은 보장하지 않는다). Platformoryta 의 환경 함수끼리는 내부 잠금으로 직렬화하지만, **다른 라이브러리 · 표준 라이브러리
  (`std::getenv`, `localtime`, DNS 해석 등) 의 동시 읽기까지 막을 수는 없다.**
- 권장: 환경 변경은 스레드를 만들기 전 (시작 단계) 에 끝낸다. 자식 프로세스의 환경은 `ProcessBuilder::setEnvironment` 로 — 부모를 바꾸지 않는다.
- Windows 는 환경 블록 · 현재 디렉터리 접근을 운영체제가 잠그지만, CRT 의 `_environ` 사본과는 동기화되지 않는다 (`getenv` 와 `GetEnvironmentVariableW` 결과가 다를 수 있다).
- `setCurrentDirectory` 는 모든 스레드의 상대 경로 해석을 바꾼다. 라이브러리 코드에서는 쓰지 말고 절대 경로를 쓴다.

## 검증

`tests/platform/test_thread_safety.cpp` 가 정보 조회 · 환경 · 파일 · 감시 · 프로세스 실행을 여러 스레드에서 동시에 돌린다.
TSan 프리셋 (`PLATFORMORYTA_ENABLE_TSAN`, GCC/Clang) 은 CI 에 구성되어 있으나 이 릴리스에서 실행하지 못했다 (미검증).
