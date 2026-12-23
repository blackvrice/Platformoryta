cmake_minimum_required(VERSION 3.28)

file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/VERSION" _platformoryta_version LIMIT_COUNT 1)
project(Platformoryta VERSION ${_platformoryta_version} DESCRIPTION "Cross-platform C++23 system SDK" LANGUAGES CXX)

# Platformoryta — 독립 C++23 범용 Platform SDK (Axiontela 기반). docs/Architecture.md
# 타깃은 하나: Platformoryta::Platform. 데스크톱 전용 모듈 (Dialog · Clipboard · Integration) 은 옵션으로 뺄 수 있다 —
# 빼면 해당 API 는 링크되지만 PlatformErrorCode::Unsupported 를 돌려주고 GUI 시스템 라이브러리를 링크하지 않는다.

set(PLATFORMORYTA_IS_TOP_LEVEL ${PROJECT_IS_TOP_LEVEL})

option(PLATFORMORYTA_BUILD_TESTS "Build Platformoryta tests" ${PLATFORMORYTA_IS_TOP_LEVEL})
option(PLATFORMORYTA_BUILD_EXAMPLES "Build Platformoryta examples" ${PLATFORMORYTA_IS_TOP_LEVEL})
option(PLATFORMORYTA_BUILD_BENCHMARKS "Build Platformoryta benchmarks" OFF)
option(PLATFORMORYTA_INSTALL "Generate Platformoryta install rules" ON)
option(PLATFORMORYTA_WARNINGS_AS_ERRORS "Treat warnings as errors" OFF)
option(PLATFORMORYTA_ENABLE_SANITIZERS "Build with ASan + UBSan (GCC/Clang) or ASan (MSVC)" OFF)
option(PLATFORMORYTA_ENABLE_TSAN "Build with ThreadSanitizer (GCC/Clang)" OFF)
option(PLATFORMORYTA_ENABLE_DIALOG "Build the Native Dialog module (desktop)" ON)
option(PLATFORMORYTA_ENABLE_CLIPBOARD "Build the Clipboard module (desktop)" ON)
option(PLATFORMORYTA_ENABLE_INTEGRATION "Build the System Integration module (open URL/file, notifications)" ON)
# 원격 측정 · 네트워크 없음. 이 옵션들은 링크되는 시스템 라이브러리만 바꾼다.

# 정적 라이브러리가 기본이다. BUILD_SHARED_LIBS=ON 이면 동적 라이브러리 — 공개 심볼은 PLATFORMORYTA_API 로만 내보낸다
# (Windows dllexport/dllimport, 그 밖 -fvisibility=hidden + default). Axiontela 는 정적으로 안에 들어간다.
if(BUILD_SHARED_LIBS)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
        set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
    endif()
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(cmake/PlatformorytaCompilerSettings.cmake)

# --- Axiontela ---------------------------------------------------------------
# PACKAGE (기본): axiontela.lock.json 의 정확한 버전 · SHA-256 의 바이너리 패키지. SYSTEM: 설치된 패키지 (CMAKE_PREFIX_PATH).
# SOURCE: 로컬 체크아웃 add_subdirectory (SDK 개발 전용). Serivexa 와 같은 규칙 (cmake/AxiontelaDependency.cmake 는 Axiontela 원본 사본).
set(PLATFORMORYTA_AXIONTELA_MODE "PACKAGE" CACHE STRING "How to obtain Axiontela (PACKAGE | SYSTEM | SOURCE)")
set_property(CACHE PLATFORMORYTA_AXIONTELA_MODE PROPERTY STRINGS PACKAGE SYSTEM SOURCE)
set(PLATFORMORYTA_AXIONTELA_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../Axiontela" CACHE PATH "Axiontela checkout (SOURCE mode)")
set(PLATFORMORYTA_AXIONTELA_COMPONENTS Base Text Platform Threading System)
# 바이너리 패키지는 Debug · Release 만 담는다. RelWithDebInfo · MinSizeRel 은 같은 런타임 (/MD, NDEBUG) 인 Release 를 쓴다
# (매핑이 없으면 CMake 가 첫 구성 Debug 를 골라 _ITERATOR_DEBUG_LEVEL · RuntimeLibrary 불일치로 링크가 실패한다).
foreach(_cfg IN ITEMS RELWITHDEBINFO MINSIZEREL)
    if(NOT DEFINED CMAKE_MAP_IMPORTED_CONFIG_${_cfg})
        set(CMAKE_MAP_IMPORTED_CONFIG_${_cfg} "${_cfg};Release;RelWithDebInfo;MinSizeRel")
    endif()
endforeach()
include(cmake/AxiontelaDependency.cmake)
# 공유 빌드에서도 Axiontela 는 정적으로 안에 들어간다. SOURCE 모드의 하위 프로젝트가 BUILD_SHARED_LIBS 와 hidden 가시성을 함께
# 물려받으면 심볼을 내보내지 않는 .so 가 되어 링크가 실패한다.
set(_platformoryta_shared "${BUILD_SHARED_LIBS}")
set(BUILD_SHARED_LIBS OFF)
axiontela_dependency(
    MODE ${PLATFORMORYTA_AXIONTELA_MODE}
    LOCKFILE "${PROJECT_SOURCE_DIR}/axiontela.lock.json"
    SOURCE_DIR "${PLATFORMORYTA_AXIONTELA_SOURCE_DIR}"
    COMPONENTS ${PLATFORMORYTA_AXIONTELA_COMPONENTS})
set(BUILD_SHARED_LIBS "${_platformoryta_shared}")
include(cmake/PlatformorytaAxiontelaVersion.cmake)
platformoryta_validate_axiontela_version()

# --- 버전 · 설정 헤더 (설치된다) ------------------------------------------
set(PLATFORMORYTA_GENERATED_INCLUDE_DIR "${PROJECT_BINARY_DIR}/generated/include")
if(NOT DEFINED PLATFORMORYTA_GIT_COMMIT)
    find_package(Git QUIET)
    set(PLATFORMORYTA_GIT_COMMIT "unknown")
    if(GIT_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE PLATFORMORYTA_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(NOT PLATFORMORYTA_GIT_COMMIT)
            set(PLATFORMORYTA_GIT_COMMIT "unknown")
        endif()
    endif()
endif()
foreach(_feature DIALOG CLIPBOARD INTEGRATION)
    if(PLATFORMORYTA_ENABLE_${_feature})
        set(PLATFORMORYTA_HAS_${_feature} 1)
    else()
        set(PLATFORMORYTA_HAS_${_feature} 0)
    endif()
endforeach()
if(BUILD_SHARED_LIBS)
    set(PLATFORMORYTA_SHARED 1)
else()
    set(PLATFORMORYTA_SHARED 0)
endif()
configure_file(cmake/Version.hpp.in "${PLATFORMORYTA_GENERATED_INCLUDE_DIR}/platformoryta/Version.hpp" @ONLY)
configure_file(cmake/Config.hpp.in "${PLATFORMORYTA_GENERATED_INCLUDE_DIR}/platformoryta/Config.hpp" @ONLY)

# --- 라이브러리 --------------------------------------------------------------
include(cmake/PlatformorytaSources.cmake)

message(STATUS "Platformoryta ${PROJECT_VERSION}: backend = ${PLATFORMORYTA_BACKEND}, "
    "dialog=${PLATFORMORYTA_HAS_DIALOG} clipboard=${PLATFORMORYTA_HAS_CLIPBOARD} integration=${PLATFORMORYTA_HAS_INTEGRATION}, "
    "shared=${PLATFORMORYTA_SHARED}, Axiontela ${PLATFORMORYTA_AXIONTELA_FOUND_VERSION} (${PLATFORMORYTA_AXIONTELA_MODE})")

# --- 테스트 · 예제 · 벤치마크 --------------------------------------------
if(PLATFORMORYTA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(PLATFORMORYTA_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
if(PLATFORMORYTA_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

# --- 설치 · 패키지 --------------------------------------------------------
if(PLATFORMORYTA_INSTALL)
    include(cmake/PlatformorytaInstall.cmake)
endif()
