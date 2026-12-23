# Benchmark Results

측정한 값만 적는다. 다른 환경 (Linux · macOS · ARM64) 은 **측정하지 않았다** — 숫자가 없으면 측정하지 않은 것이다.
측정값은 기계 · 운영체제 · 백신 · 전원 설정에 따라 크게 달라지며, 같은 환경 안의 비교에만 의미가 있다. 성능 목표는 이 값들을 기준으로 다음 릴리스에서 정한다.

## 방법

`benchmarks/bench_platform.cpp` (외부 프레임워크 없음, `std::chrono::steady_clock`). 항목마다 한 번 준비 실행 후 N 회 반복을 5 번 재고 **중앙값** 을 적는다.
파일 읽기 항목은 같은 파일을 반복하므로 운영체제 파일 캐시가 데워진 상태다 (디스크 속도가 아니다).

```powershell
.\build\windows-msvc\benchmarks\Release\platformoryta_benchmarks.exe
```

## Windows 11 Pro 26H2 · Intel Core i7-14700K (28 논리 코어) · MSVC 19.44 · Release · 정적 · 2026-12-17

| 항목 | 1 회당 | 비고 |
|---|---:|---|
| `information::platformInfo()` (캐시) | 2.2 ns | 참조 반환, 할당 없음 |
| `hardware::cpuInfo()` (캐시) | 105 ns | 캐시된 값을 `Result<CpuInfo>` 로 복사 (문자열 · 캐시 목록) |
| `hardware::memoryInfo()` | 1.3 µs | 매번 `GlobalMemoryStatusEx` |
| `environment::variable("PATH")` | 4.6 µs | UTF-16 ↔ UTF-8 변환 포함, PATH 가 긴 기계 |
| `time::nativeTimestamp()` | 18.7 ns | `QueryPerformanceCounter` |
| `process::currentProcessMemory()` | 264 ns | `GetProcessMemoryInfo` |
| `filesystem::fileInfo(path)` | 115 µs | 핸들을 열어 `GetFileInformationByHandleEx` 여러 번 — 아래 참고 |
| `File::open` + 닫기 | 142 µs | `CreateFileW` + `CloseHandle` |
| `File::read` 256 MiB (1 MiB 버퍼) | 100 ms (≈ 2.5 GiB/s) | 캐시 데워짐 |
| `MemoryMappedFile` 256 MiB (페이지마다 1 바이트) | 127 ms (≈ 2.0 GiB/s) | 매번 새로 매핑 — 페이지 폴트 비용이 지배 |
| `ProcessBuilder::run` (곧바로 끝나는 자식) | 68 ms | 아래 참고 |
| `FileWatcher` 쓰기 → `wait()` 반환 | 1.0 ~ 2.4 ms | 두 번 실행의 값 (실행마다 차이) |
| `time::sleepFor(1 ms)` 실제 (중앙값 / p99) | 1.51 ms / 1.98 ms | 고해상도 대기 타이머 |

## 해석

- **파일 열기 비용**: `fileInfo` · `File::open` 의 100 µs 대 비용은 대부분 Windows 의 파일 열기 경로 (필터 드라이버 · 백신 실시간 검사) 다.
  같은 기계에서 SDK 를 거치지 않고 PowerShell 로 재 본 값과 비교하지 않았으므로 SDK 오버헤드 비율은 주장하지 않는다.
- **프로세스 생성**: 같은 실행 파일을 PowerShell 에서 직접 20 번 띄운 평균이 42 ms, `cmd.exe /c exit` 는 106 ms 였다 (PowerShell
  `Measure-Command`, PowerShell 자체 오버헤드 포함). 68 ms 는 운영체제 · 백신의 프로세스 생성 비용이 대부분이며, 파이프 3 개와
  읽기 스레드 생성 · 종료 대기가 더해진 값이다.
- **메모리 매핑 vs 읽기**: 이 측정 (매번 새 매핑, 페이지마다 한 바이트) 에서는 `File::read` 가 더 빨랐다. 매핑은 같은 영역을 여러 번
  · 임의 순서로 읽을 때 유리하다. 큰 파일을 한 번 훑을 때는 `read` 를 권장한다.
- **캐시**: 불변 정보 (`platformInfo`) 는 캐시로 수 ns 다. 동적 정보 (`memoryInfo`) 는 캐시하지 않는다 (설계 — [Architecture.md](Architecture.md) "캐시 정책").
