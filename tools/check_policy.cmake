# 정책 검사 (docs/DependencyPolicy.md · docs/Architecture.md):
#   1) 공개 헤더가 운영체제 헤더 · 내부 헤더를 include 하지 않는다
#   2) 공개 헤더 · 소스 · CMake 가 금지된 SDK 를 참조하지 않는다
#   3) 공개 헤더가 운영체제 전처리 분기 (_WIN32 · __linux__ · __APPLE__) 로 다른 선언을 내보내지 않는다 (Export.hpp · C 헤더 제외)
#   cmake -P tools/check_policy.cmake
cmake_minimum_required(VERSION 3.28)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

set(errors "")
set(native_headers windows\\.h winnt\\.h shlobj objbase unistd\\.h pthread\\.h sys/ fcntl\\.h dlfcn\\.h mach/ CoreFoundation
    Foundation/ AppKit/ IOKit/ CoreServices/ dispatch/ X11/ wayland gtk/ "internal/" "backends/")
set(forbidden Mathoryta Serivexa Nexoryta Cytoryta Dynamoryta Thesoryta Sonoryta GraphicsSDK "Graphics SDK" GraphicsUI Sandbox)

file(GLOB_RECURSE public_headers "${ROOT}/include/*.hpp" "${ROOT}/include/*.h")
foreach(h IN LISTS public_headers)
    file(RELATIVE_PATH rel "${ROOT}" "${h}")
    file(STRINGS "${h}" includes REGEX "^[ \t]*#[ \t]*include")
    foreach(line IN LISTS includes)
        foreach(n IN LISTS native_headers)
            if(line MATCHES "[<\"/]${n}")
                list(APPEND errors "${rel}: native/internal include: ${line}")
            endif()
        endforeach()
    endforeach()
    file(STRINGS "${h}" allow REGEX "policy-allow: os-detect")
    if(NOT allow AND NOT rel MATCHES "Export\\.hpp$|/c/platformoryta\\.h$")
        file(STRINGS "${h}" ifs REGEX "^[ \t]*#[ \t]*(if|elif|ifdef|ifndef).*(_WIN32|__linux__|__APPLE__)")
        if(ifs)
            list(APPEND errors "${rel}: OS preprocessor branch in public header: ${ifs}")
        endif()
    endif()
endforeach()

file(GLOB_RECURSE scanned "${ROOT}/include/*" "${ROOT}/src/*" "${ROOT}/cmake/*" "${ROOT}/CMakeLists.txt" "${ROOT}/tests/CMakeLists.txt"
    "${ROOT}/packaging/*")
foreach(f IN LISTS scanned)
    file(RELATIVE_PATH rel "${ROOT}" "${f}")
    file(STRINGS "${f}" lines)
    foreach(sdk IN LISTS forbidden)
        foreach(line IN LISTS lines)
            # 주석의 "Serivexa 와 같은 규칙" 같은 설명은 허용, include · link · find_package 는 금지
            if(line MATCHES "(#include|find_package|target_link_libraries|add_subdirectory|FetchContent).*${sdk}")
                list(APPEND errors "${rel}: forbidden dependency on ${sdk}: ${line}")
            endif()
        endforeach()
    endforeach()
endforeach()

if(errors)
    list(JOIN errors "\n  " msg)
    message(FATAL_ERROR "policy check failed:\n  ${msg}")
endif()
list(LENGTH public_headers n)
message(STATUS "policy check passed (${n} public headers)")
