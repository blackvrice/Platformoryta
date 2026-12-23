# Platformoryta

C++23 범용 Platform SDK — Windows · Linux · macOS 의 운영체제 기능을 하나의 API 로 감싼다.
게임 엔진 전용이 아니라 데스크톱 · 서버 · 개발 도구 · 상위 SDK (Sandbox, Nova, Graphics SDK, ASTELUN …) 가 함께 쓰는 하위 기반 SDK 다.

- 버전 0.1.0 · 네임스페이스 `platformoryta` · CMake 타깃 `Platformoryta::Platform`
- 필수 의존성: Axiontela 0.3.0 (정확한 버전, 잠금 파일 `axiontela.lock.json`), C++ 표준 라이브러리, 운영체제 시스템 라이브러리
- 정적 · 공유 라이브러리, Debug · Release · RelWithDebInfo, 데스크톱 모듈을 뺀 headless 빌드

```cpp
#include <platformoryta/platform.hpp>
using namespace platformoryta;

int main() {
    const auto& os = information::platformInfo();               // "Windows 11 Pro 26H2" · "Ubuntu 24.04.1 LTS"
    auto cpu = hardware::cpuInfo();                              // Result<CpuInfo> (= std::expected<CpuInfo, PlatformError>)
    auto r = process::ProcessBuilder("git").args({"status", "--short"}).timeout(std::chrono::seconds(10)).run();
    if (!r) std::println("{}", r.error().describe());            // "NotFound: … (win32 2)"
    auto w = watcher::FileWatcher::create();
    (void)w->add(path::currentDirectory().value(), {.recursive = true});
}
```

```cmake
find_package(Platformoryta 0.1 CONFIG REQUIRED)
target_link_libraries(Application PRIVATE Platformoryta::Platform)
```

## 모듈

| 모듈 | 헤더 | 요약 |
|---|---|---|
| Platform Information | `information/PlatformInfo.hpp` | 운영체제 · 버전 · 아키텍처 · 가상화 · Capability · 빌드 정보 |
| Platform Error | `error/PlatformError.hpp` | `PlatformError`, 공통 오류 코드 13 종, 원시 오류 변환, Axiontela 연동 |
| System Path | `path/SystemPath.hpp` | 실행 파일 · 표준 디렉터리 16 종 |
| Environment | `environment/Environment.hpp` | 환경 변수 · 명령줄 · 호스트 · 사용자 · 로캘 · 시간대 · 현재 디렉터리 |
| Platform Time | `time/PlatformTime.hpp` | 원시 타임스탬프 · 해상도 · 부팅 후 경과 · 고해상도 대기 |
| Hardware | `hardware/Hardware.hpp` | CPU · 캐시 · SIMD · 메모리 · 저장 장치 |
| Process | `process/Process.hpp` | 셸 없는 프로세스 실행 · 파이프 · 시간 제한 · 우선순위 · affinity · 사용량 |
| Thread Platform | `thread/Thread.hpp` | 스레드 ID · 이름 · 우선순위 · affinity |
| Dynamic Library | `library/DynamicLibrary.hpp` | 안전한 동적 라이브러리 로딩 · 형식 있는 심볼 |
| File System | `filesystem/*.hpp` | 메타데이터 · 권한 · 링크 · 잠금 · 메모리 매핑 · 볼륨 |
| File System Watcher | `watcher/FileWatcher.hpp` | 재귀 · 다중 경로 감시, 중복 완화, Overflow 통지 |
| Power | `power/Power.hpp` | 전원 · 배터리 · 절전 모드 · 절전/재개 알림 |
| Native Dialog (선택) | `dialog/Dialog.hpp` | 파일 · 폴더 · 메시지 다이얼로그 |
| Clipboard (선택) | `clipboard/Clipboard.hpp` | 텍스트 · 이진 · 사용자 정의 형식 |
| System Integration (선택) | `integration/Integration.hpp` | URL · 파일 · 폴더 열기, 터미널, 알림 |
| C ABI | `c/platformoryta.h` | Nova FFI 를 위한 최소 C 인터페이스 |

## 빌드

```powershell
.\build.cmd --preset windows-msvc
```

```powershell
.\build.cmd --build --preset windows-msvc-debug
```

```powershell
.\build.cmd ctest --preset windows-msvc-debug
```

Linux · macOS 는 `cmake --preset linux-gcc` / `macos-appleclang` 등. 자세한 내용: [docs/BuildGuide.md](docs/BuildGuide.md).

## 문서

[Architecture](docs/Architecture.md) · [API](docs/API.md) · [PlatformSupport](docs/PlatformSupport.md) ·
[DependencyPolicy](docs/DependencyPolicy.md) · [BackendDevelopment](docs/BackendDevelopment.md) · [ThreadSafety](docs/ThreadSafety.md) ·
[ResourceOwnership](docs/ResourceOwnership.md) · [ErrorHandling](docs/ErrorHandling.md) · [BuildGuide](docs/BuildGuide.md) ·
[BinaryPackageGuide](docs/BinaryPackageGuide.md) · [SecurityConsiderations](docs/SecurityConsiderations.md) · [Roadmap](docs/Roadmap.md) ·
[BenchmarkResults](docs/BenchmarkResults.md) · [CHANGELOG](CHANGELOG.md)

## 지원 상태 (요약)

검증한 환경과 검증하지 못한 환경은 [docs/PlatformSupport.md](docs/PlatformSupport.md) 에 구분해서 적는다.
이 릴리스에서 실제로 빌드하고 모든 테스트를 통과시킨 환경은 Windows 11 x64 (MSVC 19.44) 와 Linux x64 컨테이너 (Clang 21) 이다. macOS 는 미검증.

## 라이선스

MIT — [LICENSE](LICENSE), [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)
