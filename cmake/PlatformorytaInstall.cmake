# 설치 · export. 빌드 트리와 설치 트리가 같은 타깃 이름 (Platformoryta::Platform) 을 쓴다.

set(PLATFORMORYTA_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/Platformoryta")

install(TARGETS PlatformorytaPlatform
    EXPORT PlatformorytaTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development
    INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")

install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/platformoryta"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}" COMPONENT Development
    FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
install(FILES
    "${PLATFORMORYTA_GENERATED_INCLUDE_DIR}/platformoryta/Version.hpp"
    "${PLATFORMORYTA_GENERATED_INCLUDE_DIR}/platformoryta/Config.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/platformoryta" COMPONENT Development)

if(MSVC)
    if(BUILD_SHARED_LIBS)
        install(FILES "$<TARGET_PDB_FILE:PlatformorytaPlatform>" DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Symbols OPTIONAL)
    else()
        install(DIRECTORY "${PROJECT_BINARY_DIR}/pdb/$<CONFIG>/"
            DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Symbols
            FILES_MATCHING PATTERN "*.pdb")
    endif()
endif()

install(EXPORT PlatformorytaTargets
    NAMESPACE Platformoryta::
    DESTINATION "${PLATFORMORYTA_CMAKE_INSTALL_DIR}"
    COMPONENT Development)

set(PLATFORMORYTA_AXIONTELA_TARGETS "")
foreach(_component IN LISTS PLATFORMORYTA_AXIONTELA_COMPONENTS)
    string(APPEND PLATFORMORYTA_AXIONTELA_TARGETS " Axiontela::${_component}")
endforeach()
configure_package_config_file(cmake/PlatformorytaConfig.cmake.in
    "${PROJECT_BINARY_DIR}/PlatformorytaConfig.cmake"
    INSTALL_DESTINATION "${PLATFORMORYTA_CMAKE_INSTALL_DIR}")
# 0.x: MINOR 가 같아야 호환 (ABI 가 MINOR 마다 바뀔 수 있다 — Axiontela 와 같은 정책)
write_basic_package_version_file("${PROJECT_BINARY_DIR}/PlatformorytaConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion)
install(FILES
    "${PROJECT_BINARY_DIR}/PlatformorytaConfig.cmake"
    "${PROJECT_BINARY_DIR}/PlatformorytaConfigVersion.cmake"
    "${PROJECT_SOURCE_DIR}/axiontela.lock.json"
    DESTINATION "${PLATFORMORYTA_CMAKE_INSTALL_DIR}"
    COMPONENT Development)
install(FILES "${PROJECT_SOURCE_DIR}/cmake/AxiontelaDependency.cmake"
    DESTINATION "${PLATFORMORYTA_CMAKE_INSTALL_DIR}/consumer" COMPONENT Development)

install(FILES LICENSE THIRD_PARTY_NOTICES.md VERSION CHANGELOG.md DESTINATION "." COMPONENT Development)
install(FILES docs/API.md docs/PlatformSupport.md docs/BinaryPackageGuide.md docs/ThreadSafety.md
    docs/ResourceOwnership.md docs/ErrorHandling.md docs/SecurityConsiderations.md
    DESTINATION "docs" COMPONENT Development)

# tools/package.cmake 가 읽는 패키지 식별 정보
include(cmake/PlatformorytaPlatformId.cmake)
platformoryta_platform_id(_platformoryta_platform)
if(BUILD_SHARED_LIBS)
    string(APPEND _platformoryta_platform "-shared")
    set(_platformoryta_library_type shared)
else()
    set(_platformoryta_library_type static)
endif()
if(MSVC)
    set(_platformoryta_is_msvc 1)
else()
    set(_platformoryta_is_msvc "")
endif()
file(WRITE "${PROJECT_BINARY_DIR}/CMakeFiles/platformoryta-package-info.txt"
"VERSION=${PROJECT_VERSION}
PLATFORM=${_platformoryta_platform}
BACKEND=${PLATFORMORYTA_BACKEND}
COMPILER_ID=${CMAKE_CXX_COMPILER_ID}
COMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}
ABI_TAG=${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
GIT_COMMIT=${PLATFORMORYTA_GIT_COMMIT}
LIBRARY_TYPE=${_platformoryta_library_type}
AXIONTELA_VERSION=${PLATFORMORYTA_AXIONTELA_FOUND_VERSION}
HAS_DIALOG=${PLATFORMORYTA_HAS_DIALOG}
HAS_CLIPBOARD=${PLATFORMORYTA_HAS_CLIPBOARD}
HAS_INTEGRATION=${PLATFORMORYTA_HAS_INTEGRATION}
MSVC=${_platformoryta_is_msvc}
")
