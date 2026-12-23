# Platformoryta::Platform 라이브러리 — 공통 코드 (src/common) + 이 운영체제의 Backend (src/backends/<os>).
#
# Backend 선택은 구성 시점에 한 번: 한 바이너리에는 한 운영체제의 Backend 만 들어간다.
#   windows  : src/backends/windows
#   linux    : src/backends/posix + src/backends/linux
#   macos    : src/backends/posix + src/backends/macos (Objective-C++ .mm 는 Dialog · Clipboard 만)
# 선택 모듈 (Dialog · Clipboard · Integration) 을 끄면 그 Backend 파일 대신 src/backends/unsupported 의 같은 이름 파일이
# 들어간다 (Unsupported 를 돌려준다). 새 운영체제 추가: docs/BackendDevelopment.md

set(_root "${PROJECT_SOURCE_DIR}")
set(_optional_modules Dialog Clipboard Integration)

if(WIN32)
    set(PLATFORMORYTA_BACKEND windows)
    set(_backend_dirs windows)
elseif(APPLE AND CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    set(PLATFORMORYTA_BACKEND macos)
    set(_backend_dirs posix macos)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(PLATFORMORYTA_BACKEND linux)
    set(_backend_dirs posix linux)
else()
    message(FATAL_ERROR "Platformoryta: no backend for ${CMAKE_SYSTEM_NAME} yet — see docs/BackendDevelopment.md")
endif()

if(PLATFORMORYTA_BACKEND STREQUAL "macos" AND (PLATFORMORYTA_ENABLE_DIALOG OR PLATFORMORYTA_ENABLE_CLIPBOARD))
    enable_language(OBJCXX) # Dialog.mm · Clipboard.mm (AppKit)
endif()

file(GLOB _common_sources CONFIGURE_DEPENDS "${_root}/src/common/*.cpp")
set(_sources ${_common_sources})
foreach(_dir IN LISTS _backend_dirs)
    file(GLOB _backend_sources CONFIGURE_DEPENDS "${_root}/src/backends/${_dir}/*.cpp" "${_root}/src/backends/${_dir}/*.mm")
    list(APPEND _sources ${_backend_sources})
endforeach()

foreach(_module IN LISTS _optional_modules)
    string(TOUPPER "${_module}" _upper)
    if(NOT PLATFORMORYTA_ENABLE_${_upper})
        list(FILTER _sources EXCLUDE REGEX "/src/backends/(windows|posix|linux|macos)/${_module}\\.(cpp|mm)$")
        list(APPEND _sources "${_root}/src/backends/unsupported/${_module}.cpp")
    endif()
endforeach()

file(GLOB_RECURSE _public_headers CONFIGURE_DEPENDS "${_root}/include/platformoryta/*.hpp" "${_root}/include/platformoryta/*.h")
file(GLOB _internal_headers CONFIGURE_DEPENDS "${_root}/src/internal/*.hpp")

add_library(PlatformorytaPlatform ${_sources} ${_public_headers} ${_internal_headers})
add_library(Platformoryta::Platform ALIAS PlatformorytaPlatform)
set_target_properties(PlatformorytaPlatform PROPERTIES
    EXPORT_NAME Platform
    OUTPUT_NAME Platformoryta
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    FOLDER "Platformoryta")
target_compile_features(PlatformorytaPlatform PUBLIC cxx_std_23)
target_include_directories(PlatformorytaPlatform
    PUBLIC
        "$<BUILD_INTERFACE:${_root}/include>"
        "$<BUILD_INTERFACE:${PLATFORMORYTA_GENERATED_INCLUDE_DIR}>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
    PRIVATE
        "${_root}/src")
target_compile_definitions(PlatformorytaPlatform PRIVATE PLATFORMORYTA_BUILDING=1)
target_link_libraries(PlatformorytaPlatform
    PUBLIC Axiontela::Base Axiontela::Threading
    PRIVATE Axiontela::Text Axiontela::Platform Axiontela::System
            "$<BUILD_INTERFACE:platformoryta_warnings>")
# 공개 헤더는 Axiontela::Base · Threading (ThreadPriority) 만 include 한다. 정적 라이브러리면 PRIVATE 의존도 소비자 링크에 따라간다 (CMake 가 처리).
find_package(Threads REQUIRED)
target_link_libraries(PlatformorytaPlatform PRIVATE Threads::Threads)
if(MSVC)
    # 정적 라이브러리의 컴파일 PDB 를 설치 가능한 위치에 (Symbols 컴포넌트)
    set_target_properties(PlatformorytaPlatform PROPERTIES
        COMPILE_PDB_NAME "Platformoryta"
        COMPILE_PDB_NAME_DEBUG "Platformorytad"
        COMPILE_PDB_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/pdb/$<CONFIG>")
    target_compile_definitions(PlatformorytaPlatform PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
endif()

# --- 운영체제 시스템 라이브러리 ---------------------------------------------
if(PLATFORMORYTA_BACKEND STREQUAL "windows")
    # 핵심: Known Folder (shell32 · ole32), 사용자 이름 (advapi32), 전원 알림 (powrprof)
    target_link_libraries(PlatformorytaPlatform PRIVATE shell32 ole32 advapi32 powrprof)
    if(PLATFORMORYTA_ENABLE_DIALOG OR PLATFORMORYTA_ENABLE_CLIPBOARD OR PLATFORMORYTA_ENABLE_INTEGRATION)
        target_link_libraries(PlatformorytaPlatform PRIVATE user32)
    endif()
    if(PLATFORMORYTA_ENABLE_INTEGRATION)
        target_link_libraries(PlatformorytaPlatform PRIVATE shlwapi)
    endif()
    if(PLATFORMORYTA_ENABLE_DIALOG)
        target_link_libraries(PlatformorytaPlatform PRIVATE uuid)
    endif()
elseif(PLATFORMORYTA_BACKEND STREQUAL "linux")
    # GUI 라이브러리를 링크하지 않는다 — Dialog · Clipboard · Integration 은 데스크톱 도구 (실행 파일) 를 셸 없이 띄운다
    target_link_libraries(PlatformorytaPlatform PRIVATE ${CMAKE_DL_LIBS})
elseif(PLATFORMORYTA_BACKEND STREQUAL "macos")
    # Foundation: 저전력 모드 (NSProcessInfo, Objective-C 런타임으로 호출). AppKit 은 Dialog · Clipboard 를 켰을 때만
    target_link_libraries(PlatformorytaPlatform PRIVATE "-framework CoreFoundation" "-framework CoreServices" "-framework IOKit"
        "-framework Foundation")
    if(PLATFORMORYTA_ENABLE_DIALOG OR PLATFORMORYTA_ENABLE_CLIPBOARD)
        target_link_libraries(PlatformorytaPlatform PRIVATE "-framework AppKit")
        if(PLATFORMORYTA_ENABLE_DIALOG)
            target_link_libraries(PlatformorytaPlatform PRIVATE "-framework UniformTypeIdentifiers") # NSSavePanel.allowedContentTypes (macOS 11+)
        endif()
    endif()
endif()

set(PLATFORMORYTA_TARGET PlatformorytaPlatform)
