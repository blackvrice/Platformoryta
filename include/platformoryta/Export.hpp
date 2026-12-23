#pragma once
// 심볼 내보내기 · ABI 네임스페이스. 모든 공개 헤더가 (직접 또는 error/PlatformError.hpp 를 통해) include 한다.
//
// - 정적 라이브러리 (기본): PLATFORMORYTA_API 는 비어 있다.
// - 동적 라이브러리 (BUILD_SHARED_LIBS=ON): Windows __declspec(dllexport/dllimport), 그 밖 visibility("default").
//   라이브러리는 -fvisibility=hidden 으로 빌드된다 — PLATFORMORYTA_API 가 붙은 함수만 바깥에서 보인다.
// - 클래스 전체를 내보내지 않고 비인라인 멤버 함수마다 붙인다 (MSVC C4251: 표준 라이브러리 멤버를 가진 클래스 내보내기 경고를 피한다).

#include <platformoryta/Config.hpp>
#include <platformoryta/Version.hpp>

#if PLATFORMORYTA_SHARED
#if defined(_WIN32)
#if defined(PLATFORMORYTA_BUILDING)
#define PLATFORMORYTA_API __declspec(dllexport)
#else
#define PLATFORMORYTA_API __declspec(dllimport)
#endif
#else
#define PLATFORMORYTA_API __attribute__((visibility("default")))
#endif
#else
#define PLATFORMORYTA_API
#endif

// 빌드 구성 불일치 검출 (MSVC): Debug 라이브러리와 Release 소비자를 섞으면 링크 오류
#if defined(_MSC_VER) && !defined(PLATFORMORYTA_NO_CONFIG_MISMATCH_CHECK)
#if defined(_DEBUG)
#pragma detect_mismatch("platformoryta_debug", "1")
#else
#pragma detect_mismatch("platformoryta_debug", "0")
#endif
#endif
