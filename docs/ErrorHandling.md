# Error Handling

## 모양

```cpp
template <class T> using Result = std::expected<T, PlatformError>;   // platformoryta::Result

struct PlatformError {
    PlatformErrorCode code;     // 공통 분류 — 분기는 이것으로
    NativeErrorCode  native;    // {category, value} — 운영체제가 준 원래 값 (없으면 category None)
    std::string      message;   // 무엇이 실패했는지 ("CreateFileW failed", "dlopen failed: <dlerror>")
    std::string      context;   // 대상 (경로 · 이름 · 프로세스)
    std::string describe() const;   // "NotFound: CreateFileW failed [C:\x] (win32 2: The system cannot find the file specified.)"
};
```

Platformoryta 는 예외를 던지지 않는다 (메모리 부족 `std::bad_alloc` 과 사용자 콜백이 던진 예외는 예외 — 콜백 예외는 잡아서 버린다).
`[[nodiscard]]` 이므로 결과를 무시하면 경고가 난다.

## 공통 오류 코드

| 코드 | 뜻 | 대표 원인 |
|---|---|---|
| `Unsupported` | 이 운영체제 · 빌드에 구현되지 않음 (영구적) | macOS affinity, Linux 절전 알림, 꺼진 선택 모듈 |
| `Unavailable` | 지원하지만 지금 쓸 수 없음 | headless (DISPLAY 없음), 외부 도구 없음, 알림 영역 없음 |
| `PermissionDenied` | 권한 · 접근 거부 · 샌드박스 | EACCES/EPERM, ERROR_ACCESS_DENIED, 심볼릭 링크 권한 (1314) |
| `NotFound` | 없음 | ENOENT, ERROR_FILE_NOT_FOUND, 심볼 없음, 프로세스 없음 |
| `AlreadyExists` | 이미 있음 | EEXIST, ERROR_ALREADY_EXISTS |
| `InvalidArgument` | 잘못된 인자 · 형식 | 빈 경로, 상대 경로 (ExactPath), 잘못된 환경 변수 이름, 필터 형식 |
| `InvalidHandle` | 닫힌 · 잘못된 핸들 | 이동된 `File`, EBADF, ERROR_INVALID_HANDLE |
| `ResourceBusy` | 사용 중 · 잠금 충돌 · 공유 위반 | `tryLock` 실패, ERROR_SHARING_VIOLATION, EBUSY, ENOTEMPTY |
| `Timeout` | 시간 초과 | ETIMEDOUT, WAIT_TIMEOUT, 대기 함수 |
| `Cancelled` | 취소 | ERROR_OPERATION_ABORTED, ECANCELED, EINTR, userCanceledErr |
| `ResourceExhausted` | 한도 | ENOMEM/ENOSPC/EMFILE, inotify watch 한도 (ENOSPC), ERROR_DISK_FULL |
| `IOError` | 입출력 실패 | EIO, EPIPE, ERROR_CRC |
| `UnknownError` | 분류 못함 | 원래 값은 `native` 에 |

다이얼로그 취소는 오류가 아니다 (`nullopt` 반환). `Cancelled` 는 진행 중인 작업이 취소되었을 때.

## 원시 오류 변환

| 범주 | 변환 함수 | 메시지 |
|---|---|---|
| `Win32` (GetLastError) | `codeFromWin32` | FormatMessageW (시스템 언어) |
| `HResult` (COM) | `codeFromHResult` — FACILITY_WIN32 는 Win32 표로, E_ABORT · HRESULT(ERROR_CANCELLED) 는 Cancelled, E_NOTIMPL 은 Unsupported | FormatMessageW |
| `Posix` (errno) | `codeFromErrno` | strerror_r (GNU · XSI 둘 다 처리) |
| `MacOS` (kern_return_t · OSStatus · IOReturn) | `codeFromMacOS` | 숫자 (Backend 가 메시지에 함수 이름) |
| `DynamicLoader` | — (dlerror 는 숫자가 없다) | dlerror 문자열을 message 에, 내용으로 NotFound · PermissionDenied · InvalidArgument 분류 |
| `Axiontela` | `fromAxiontelaCode` | Axiontela message |

전체 표는 `src/common/Error.cpp`. 표에 없는 값은 `UnknownError` 로, 원래 값은 남는다 — 정보를 버리지 않는다.

## Axiontela 와의 연동

- `toAxiontelaError(PlatformError)` → `axiontela::Error` (code · message · context · systemCode). Axiontela 에 대응하는 코드가 없는
  `Unavailable` · `InvalidHandle` · `ResourceBusy` · `ResourceExhausted` · `UnknownError` 는 가까운 코드로 바꾸고 message 앞에
  `[ResourceBusy]` 처럼 원래 이름을 붙인다. HRESULT 같은 32 비트 값은 비트 그대로 `systemCode` 에.
- `fromAxiontelaError(axiontela::Error)` → category `Axiontela` 로 원래 코드를 보존한다.
- Axiontela API 를 부르는 Backend 는 이 변환으로 오류를 넘긴다 — 사용자는 한 종류의 오류만 본다.

## 권장 사용

```cpp
auto info = filesystem::fileInfo(p);
if (!info) {
    switch (info.error().code) {
    case PlatformErrorCode::NotFound: return createDefault();
    case PlatformErrorCode::PermissionDenied: return askUser(info.error().describe());
    default: log(info.error().describe()); return std::unexpected(info.error());
    }
}
if (!dialog::availability()) { /* headless — 명령줄 인자로 경로를 받는다 */ }
```

- `Unsupported` 는 다시 시도해도 같다 — Capability (`information::capabilities().has(...)`) 로 미리 확인한다.
- `Unavailable` 은 환경이 바뀌면 (도구 설치, 데스크톱 세션) 될 수 있다.
- `ResourceBusy` · `Timeout` 은 재시도할 만하다.
