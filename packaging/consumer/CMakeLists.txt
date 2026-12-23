# 바이너리 패키지 소비 검증 프로젝트 — 소스 트리를 보지 않고 설치된 패키지만으로 빌드한다 (tools/test_consumer.cmake 가 실행).
cmake_minimum_required(VERSION 3.28)
project(PlatformorytaConsumer LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Platformoryta 0.1 CONFIG REQUIRED)

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE Platformoryta::Platform)
if(MSVC)
    target_compile_options(consumer PRIVATE /W4 /WX /utf-8 /permissive-)
else()
    target_compile_options(consumer PRIVATE -Wall -Wextra -Werror)
endif()
if(WIN32 AND Platformoryta_SHARED)
    add_custom_command(TARGET consumer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:consumer> $<TARGET_FILE_DIR:consumer>
        COMMAND_EXPAND_LISTS)
endif()

enable_testing()
add_test(NAME consumer COMMAND consumer)
