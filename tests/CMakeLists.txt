# Platformoryta 테스트.
#   PlatformorytaUnitTests        순수 로직 (오류 변환 · 문자열 · 인자 따옴표 · URL scheme · C ABI) — 운영체제 상태와 무관
#   PlatformorytaIntegrationTests 실제 운영체제 기능 (파일 · 프로세스 · Watcher · 동적 라이브러리 · 환경 · 경로 · 시간 · 전원)
#   PlatformorytaPlatformTests    플랫폼 호환성 · 정직성 (Capability 와 실제 동작 일치, Unsupported 의 정확성, 반복 초기화)
# Mock 과 Native 의 구분: Unit 은 운영체제 호출 없이 검증 가능한 것만, Integration/Platform 은 실제 Backend 를 호출한다.
# 실행 환경에서 쓸 수 없는 기능 (예: headless 에서 다이얼로그) 은 "Unavailable/Unsupported 를 정확히 돌려주는가" 를 검증하며
# 성공으로 간주하지 않는다 (doctest 의 MESSAGE 로 건너뛴 이유를 남긴다).

add_library(platformoryta_doctest_main STATIC main.cpp support/TestSupport.cpp)
target_include_directories(platformoryta_doctest_main SYSTEM PUBLIC third_party)
target_include_directories(platformoryta_doctest_main PUBLIC support)
target_compile_definitions(platformoryta_doctest_main PUBLIC DOCTEST_CONFIG_USE_STD_HEADERS)
target_compile_features(platformoryta_doctest_main PUBLIC cxx_std_23)
target_compile_options(platformoryta_doctest_main PUBLIC "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
target_link_libraries(platformoryta_doctest_main PUBLIC Platformoryta::Platform)
target_compile_definitions(platformoryta_doctest_main PUBLIC
    PLATFORMORYTA_TEST_CHILD="$<TARGET_FILE:platformoryta_test_child>"
    PLATFORMORYTA_TEST_LIBRARY="$<TARGET_FILE:platformoryta_test_library>")

# 자식 프로세스 도우미 (Process 테스트) — 라이브러리를 링크하지 않는 독립 실행 파일
add_executable(platformoryta_test_child support/TestChild.cpp)
target_compile_features(platformoryta_test_child PRIVATE cxx_std_23)
target_compile_options(platformoryta_test_child PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

# 동적 라이브러리 테스트용 모듈
add_library(platformoryta_test_library MODULE support/TestLibrary.cpp)
target_compile_features(platformoryta_test_library PRIVATE cxx_std_23)
target_compile_options(platformoryta_test_library PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
set_target_properties(platformoryta_test_library PROPERTIES PREFIX "" OUTPUT_NAME "platformoryta_test_library" DEBUG_POSTFIX "")

set(PLATFORMORYTA_UNIT_TESTS
    unit/test_error.cpp
    unit/test_text.cpp
    unit/test_version.cpp
    unit/test_process_args.cpp
    unit/test_integration_scheme.cpp
    unit/test_c_api.cpp
    unit/test_watcher_kinds.cpp)
set(PLATFORMORYTA_INTEGRATION_TESTS
    integration/test_information.cpp
    integration/test_hardware.cpp
    integration/test_filesystem.cpp
    integration/test_file.cpp
    integration/test_mmap.cpp
    integration/test_watcher.cpp
    integration/test_process.cpp
    integration/test_thread.cpp
    integration/test_path.cpp
    integration/test_environment.cpp
    integration/test_library.cpp
    integration/test_time.cpp
    integration/test_power.cpp
    integration/test_desktop.cpp
    integration/test_ipc.cpp)
set(PLATFORMORYTA_PLATFORM_TESTS
    platform/test_capabilities.cpp
    platform/test_repeated_init.cpp
    platform/test_thread_safety.cpp
    platform/test_resource_leak.cpp
    platform/test_optional_modules.cpp)

foreach(kind IN ITEMS UNIT INTEGRATION PLATFORM)
    string(TOLOWER ${kind} label)
    if(kind STREQUAL "UNIT")
        set(exe PlatformorytaUnitTests)
    elseif(kind STREQUAL "INTEGRATION")
        set(exe PlatformorytaIntegrationTests)
    else()
        set(exe PlatformorytaPlatformTests)
    endif()
    add_executable(${exe} ${PLATFORMORYTA_${kind}_TESTS})
    target_link_libraries(${exe} PRIVATE platformoryta_doctest_main platformoryta_warnings)
    # 내부 헤더 (src/internal) 의 순수 함수를 단위 테스트한다
    target_include_directories(${exe} PRIVATE ${PROJECT_SOURCE_DIR}/src)
    add_dependencies(${exe} platformoryta_test_child platformoryta_test_library)
    set_target_properties(${exe} PROPERTIES FOLDER "Platformoryta/Tests")
    add_test(NAME ${label} COMMAND ${exe} --no-intro=true)
    set_tests_properties(${label} PROPERTIES LABELS "${label}" TIMEOUT 300)
    if(BUILD_SHARED_LIBS AND WIN32)
        # 공유 라이브러리 빌드: DLL (Platformoryta · Axiontela 가 공유일 때) 이 실행 파일 옆에 있도록
        add_custom_command(TARGET ${exe} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:${exe}> $<TARGET_FILE_DIR:${exe}>
            COMMAND_EXPAND_LISTS)
    endif()
endforeach()

# MSVC AddressSanitizer: 계측된 실행 파일은 clang_rt.asan_dynamic DLL 을 PATH 에서 찾는다. 환경을 비우는 Process 테스트
# (removeEnvironment("PATH") · clearEnvironment) 에서도 자식 도우미가 뜨도록 런타임을 실행 파일 옆에 둔다.
if(MSVC AND PLATFORMORYTA_ENABLE_SANITIZERS)
    get_filename_component(_platformoryta_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    file(GLOB _platformoryta_asan_dlls "${_platformoryta_cl_dir}/clang_rt.asan_dynamic-*.dll" "${_platformoryta_cl_dir}/clang_rt.asan_dbg_dynamic-*.dll")
    if(_platformoryta_asan_dlls)
        add_custom_command(TARGET platformoryta_test_child POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_platformoryta_asan_dlls} $<TARGET_FILE_DIR:platformoryta_test_child>)
    else()
        message(WARNING "Platformoryta: ASan runtime DLL not found next to ${CMAKE_CXX_COMPILER}")
    endif()
endif()
