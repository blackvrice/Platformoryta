# 바이너리 SDK 패키지를 만든다 (Debug + Release 를 한 패키지에, MSVC 심볼은 별도 아카이브).
#
#   cmake -DPRESET=windows-msvc [-DOUTPUT_DIR=out/packages] -P tools/package.cmake
#
# 앞서 빌드되어 있어야 한다: cmake --build --preset <PRESET>-debug 와 <PRESET>-release (이 스크립트는 다시 빌드하지 않는다)
# 결과 (OUTPUT_DIR):
#   Platformoryta-<ver>-<platform>/              include · lib · lib/cmake/Platformoryta · docs · manifest.json · checksums.sha256 · LICENSE
#   Platformoryta-<ver>-<platform>.zip           (Windows) / .tar.gz (그 밖)
#   Platformoryta-<ver>-<platform>-symbols.zip   (MSVC — PDB)
#   *.sha256                                     아카이브 자체의 체크섬
cmake_minimum_required(VERSION 3.28)

get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT PRESET)
    message(FATAL_ERROR "usage: cmake -DPRESET=<configure preset> -P tools/package.cmake")
endif()
if(NOT OUTPUT_DIR)
    set(OUTPUT_DIR "${ROOT}/out/packages")
endif()
get_filename_component(OUTPUT_DIR "${OUTPUT_DIR}" ABSOLUTE BASE_DIR "${ROOT}")
set(BUILD_DIR "${ROOT}/build/${PRESET}")
if(NOT EXISTS "${BUILD_DIR}/CMakeCache.txt")
    message(FATAL_ERROR "not configured: ${BUILD_DIR} (run cmake --preset ${PRESET})")
endif()

load_cache("${BUILD_DIR}" READ_WITH_PREFIX C_ PLATFORMORYTA_MSVC_STATIC_RUNTIME PLATFORMORYTA_AXIONTELA_MODE)
file(STRINGS "${BUILD_DIR}/CMakeFiles/platformoryta-package-info.txt" info_lines)
foreach(line IN LISTS info_lines)
    if(line MATCHES "^([A-Z_]+)=(.*)$")
        set(INFO_${CMAKE_MATCH_1} "${CMAKE_MATCH_2}")
    endif()
endforeach()
if(C_PLATFORMORYTA_AXIONTELA_MODE STREQUAL "SOURCE")
    message(FATAL_ERROR "package: build against a released Axiontela package (PLATFORMORYTA_AXIONTELA_MODE=PACKAGE or SYSTEM), "
                        "not SOURCE — the package pins the exact Axiontela version it was built with")
endif()

set(name "Platformoryta-${INFO_VERSION}-${INFO_PLATFORM}")
set(stage "${OUTPUT_DIR}/${name}")
set(symstage "${OUTPUT_DIR}/${name}-symbols")
file(REMOVE_RECURSE "${stage}" "${symstage}")

foreach(config Debug Release)
    execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIR}" --config ${config} --prefix "${stage}"
        --component Development RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "install (${config}) failed — build it first: cmake --build --preset ${PRESET}-${config}")
    endif()
    if(INFO_MSVC)
        execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIR}" --config ${config} --prefix "${symstage}"
            --component Symbols RESULT_VARIABLE rc)
        if(NOT rc EQUAL 0)
            message(FATAL_ERROR "install symbols (${config}) failed")
        endif()
    endif()
endforeach()
# 두 구성의 라이브러리가 모두 있어야 한다 (Debug 는 접미사 d)
file(GLOB debug_libs "${stage}/lib/*Platformorytad.*" "${stage}/bin/*Platformorytad.*")
file(GLOB all_libs "${stage}/lib/*Platformoryta*" "${stage}/bin/*Platformoryta*")
list(LENGTH all_libs n_all)
list(LENGTH debug_libs n_debug)
if(n_debug EQUAL 0 OR n_all LESS_EQUAL n_debug)
    message(FATAL_ERROR "package must contain both Debug and Release libraries (found: ${all_libs})")
endif()

file(GLOB_RECURSE all_files RELATIVE "${stage}" "${stage}/*")
list(SORT all_files)
set(checksums "")
set(libs_json "")
foreach(f IN LISTS all_files)
    file(SHA256 "${stage}/${f}" h)
    string(APPEND checksums "${h}  ${f}\n")
    if(f MATCHES "^(lib|bin)/[^/]+\\.(lib|a|so[.0-9]*|dylib|dll)$")
        if(libs_json)
            string(APPEND libs_json ",\n    ")
        endif()
        string(APPEND libs_json "{\"file\": \"${f}\", \"sha256\": \"${h}\"}")
    endif()
endforeach()

set(modules_json "\"information\", \"error\", \"path\", \"environment\", \"time\", \"hardware\", \"process\", \"thread\", \"library\", \"filesystem\", \"watcher\", \"power\"")
foreach(m IN ITEMS DIALOG CLIPBOARD INTEGRATION)
    if(INFO_HAS_${m})
        string(TOLOWER "${m}" lm)
        string(APPEND modules_json ", \"${lm}\"")
    endif()
endforeach()
set(runtime "n/a")
if(INFO_MSVC)
    if(C_PLATFORMORYTA_MSVC_STATIC_RUNTIME)
        set(runtime "static (/MT, /MTd)")
    else()
        set(runtime "dynamic (/MD, /MDd)")
    endif()
endif()
set(sysdeps "[]")
if(INFO_BACKEND STREQUAL "windows")
    set(sysdeps "[\"shell32\", \"ole32\", \"advapi32\", \"powrprof\", \"user32 (desktop modules)\", \"shlwapi (integration)\", \"uuid (dialog)\"]")
elseif(INFO_BACKEND STREQUAL "linux")
    set(sysdeps "[\"libdl\", \"pthread\"]")
elseif(INFO_BACKEND STREQUAL "macos")
    set(sysdeps "[\"CoreFoundation\", \"CoreServices\", \"IOKit\", \"Foundation\", \"AppKit (dialog/clipboard)\", \"UniformTypeIdentifiers (dialog)\"]")
endif()
string(TIMESTAMP now "%Y-%m-%dT%H:%M:%SZ" UTC)
file(WRITE "${stage}/manifest.json" "{
  \"format\": 1,
  \"name\": \"Platformoryta\",
  \"version\": \"${INFO_VERSION}\",
  \"gitCommit\": \"${INFO_GIT_COMMIT}\",
  \"createdUtc\": \"${now}\",
  \"platform\": \"${INFO_PLATFORM}\",
  \"backend\": \"${INFO_BACKEND}\",
  \"compiler\": {\"id\": \"${INFO_COMPILER_ID}\", \"version\": \"${INFO_COMPILER_VERSION}\"},
  \"cxxStandard\": 23,
  \"abi\": {\"tag\": \"${INFO_ABI_TAG}\", \"compatibility\": \"same MAJOR.MINOR (0.x)\", \"msvcRuntime\": \"${runtime}\"},
  \"configurations\": [\"Debug\", \"Release\"],
  \"debugPostfix\": \"d\",
  \"libraryType\": \"${INFO_LIBRARY_TYPE}\",
  \"modules\": [${modules_json}],
  \"dependencies\": [{\"name\": \"Axiontela\", \"version\": \"${INFO_AXIONTELA_VERSION}\", \"match\": \"exact\", \"components\": [\"Base\", \"Text\", \"Platform\", \"Threading\", \"System\"]}],
  \"systemDependencies\": ${sysdeps},
  \"libraries\": [
    ${libs_json}
  ],
  \"checksums\": \"checksums.sha256\"
}
")
file(SHA256 "${stage}/manifest.json" mh)
string(APPEND checksums "${mh}  manifest.json\n")
file(WRITE "${stage}/checksums.sha256" "${checksums}")

if(INFO_BACKEND STREQUAL "windows")
    set(ext zip)
else()
    set(ext tar.gz)
endif()
function(make_archive dir out)
    get_filename_component(base "${dir}" NAME)
    file(REMOVE "${out}")
    if(ext STREQUAL "zip")
        execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf "${out}" --format=zip "${base}"
            WORKING_DIRECTORY "${OUTPUT_DIR}" RESULT_VARIABLE rc)
    else()
        execute_process(COMMAND "${CMAKE_COMMAND}" -E tar czf "${out}" "${base}"
            WORKING_DIRECTORY "${OUTPUT_DIR}" RESULT_VARIABLE rc)
    endif()
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "archive failed: ${out}")
    endif()
    file(SHA256 "${out}" h)
    get_filename_component(fname "${out}" NAME)
    file(WRITE "${out}.sha256" "${h}  ${fname}\n")
    message(STATUS "package: ${out}")
endfunction()
make_archive("${stage}" "${OUTPUT_DIR}/${name}.${ext}")
if(INFO_MSVC AND EXISTS "${symstage}")
    make_archive("${symstage}" "${OUTPUT_DIR}/${name}-symbols.${ext}")
endif()
