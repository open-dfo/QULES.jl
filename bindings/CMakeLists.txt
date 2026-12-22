# QULES for C and C++: defines qules::c and qules::cpp. The native bundle for
# the target platform is downloaded from the matching GitHub release on the
# first configure, checked against its SHA-256 and unpacked into the build
# directory. Released as qules-cpp.zip, for use with FetchContent.
# qules::c is defined only if the project has enabled the C language; call
# FetchContent_MakeAvailable after project().
cmake_minimum_required(VERSION 3.21)
project(qules LANGUAGES NONE)

include("${CMAKE_CURRENT_LIST_DIR}/qules_bundles.cmake")

set(QULES_BUNDLE_DIR "" CACHE PATH
    "Unpacked QULES bundle to use instead of downloading one")

# ---- Platform ----------------------------------------------------------------

# Set by MSVC: x64, ARM64, X86.
set(arch "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
if(NOT arch)
    set(arch "${CMAKE_C_COMPILER_ARCHITECTURE_ID}")
endif()
if(APPLE AND CMAKE_OSX_ARCHITECTURES)
    set(arch "${CMAKE_OSX_ARCHITECTURES}")
elseif(NOT arch)
    set(arch "${CMAKE_SYSTEM_PROCESSOR}")
endif()
string(TOLOWER "${arch}" arch)

set(platform "")
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    if(WIN32 AND arch MATCHES "^(x64|amd64|x86_64)$")
        set(platform windows-x86_64)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND arch MATCHES "^(arm64|x86_64)$")
        set(platform "macos-${arch}")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND arch MATCHES "^(x86_64|amd64)$")
        set(platform linux-x86_64)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND arch MATCHES "^(aarch64|arm64)$")
        set(platform linux-aarch64)
    endif()
endif()

if(WIN32)
    set(library bin/qules.dll)
elseif(APPLE)
    set(library lib/libqules.dylib)
else()
    set(library lib/libqules.so)
endif()

# ---- Bundle ------------------------------------------------------------------

if(QULES_BUNDLE_DIR)
    get_filename_component(bundle "${QULES_BUNDLE_DIR}" ABSOLUTE
                           BASE_DIR "${CMAKE_BINARY_DIR}")
    if(NOT EXISTS "${bundle}/${library}")
        message(FATAL_ERROR
            "QULES: QULES_BUNDLE_DIR is not an unpacked bundle: "
            "${bundle}/${library} does not exist.")
    endif()
else()
    if(NOT platform)
        message(FATAL_ERROR
            "QULES: there is no bundle for ${CMAKE_SYSTEM_NAME} '${arch}'. "
            "Supported: Windows x86-64, Linux x86-64 and aarch64, macOS "
            "x86-64 and arm64.")
    endif()
    string(REPLACE "-" "_" key "${platform}")
    set(digest "${QULES_SHA256_${key}}")
    if(NOT digest)
        message(FATAL_ERROR
            "QULES: this copy of the package has no SHA-256 for the ${platform} "
            "bundle. Use qules-cpp.zip from a release, or set QULES_BUNDLE_DIR.")
    endif()

    set(bundle "${CMAKE_BINARY_DIR}/_deps/qules-bundle")
    set(installed "")
    if(EXISTS "${bundle}/.sha256")
        file(READ "${bundle}/.sha256" installed)
    endif()
    if(NOT installed STREQUAL digest)
        set(url "https://github.com/open-dfo/QULES.jl/releases/download/${QULES_VERSION}/qules-bundle-${platform}.zip")
        set(archive "${CMAKE_BINARY_DIR}/_deps/qules-bundle.zip")
        set(actual "")
        if(EXISTS "${archive}")
            file(SHA256 "${archive}" actual)
        endif()
        if(NOT actual STREQUAL digest)
            message(STATUS "QULES: downloading ${url}")
            file(DOWNLOAD "${url}" "${archive}" TLS_VERIFY ON
                 INACTIVITY_TIMEOUT 60 STATUS status)
            list(GET status 0 code)
            if(NOT code EQUAL 0)
                file(REMOVE "${archive}")
                message(FATAL_ERROR
                    "QULES: download failed: ${status}\n  ${url}\n"
                    "If CMake cannot verify the certificate, set CMAKE_TLS_CAINFO "
                    "to a CA bundle file. Without internet access, set "
                    "QULES_BUNDLE_DIR.")
            endif()
            file(SHA256 "${archive}" actual)
            if(NOT actual STREQUAL digest)
                file(REMOVE "${archive}")
                message(FATAL_ERROR
                    "QULES: SHA-256 mismatch for ${url}\n"
                    "  expected ${digest}\n  got      ${actual}")
            endif()
        endif()
        # Unpack beside the final folder and rename it into place, so that an
        # interrupted configure never leaves a half-unpacked bundle behind.
        set(staging "${CMAKE_BINARY_DIR}/_deps/qules-new")
        file(REMOVE_RECURSE "${staging}")
        file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${staging}")
        file(WRITE "${staging}/.sha256" "${digest}")
        file(REMOVE_RECURSE "${bundle}")
        file(RENAME "${staging}" "${bundle}")
        file(REMOVE "${archive}")
    endif()
endif()
set(QULES_BUNDLE_PATH "${bundle}" CACHE INTERNAL "QULES bundle in use")

# The bundle path as a C string literal. Bytes outside ASCII are written as
# octal escapes, so that the program holds the path in UTF-8 whatever code page
# the compiler uses.
string(HEX "${bundle}" hex)
string(REGEX MATCHALL ".." bytes "${hex}")
set(literal "")
foreach(byte IN LISTS bytes)
    math(EXPR value "0x${byte}")
    if(value GREATER 127 OR value EQUAL 34 OR value EQUAL 92)
        math(EXPR high "${value} / 64")
        math(EXPR middle "${value} / 8 % 8")
        math(EXPR low "${value} % 8")
        string(APPEND literal "\\${high}${middle}${low}")
    else()
        string(ASCII ${value} character)
        string(APPEND literal "${character}")
    endif()
endforeach()

# ---- Targets -----------------------------------------------------------------

get_property(languages GLOBAL PROPERTY ENABLED_LANGUAGES)
if(C IN_LIST languages)
    add_library(qules_c STATIC EXCLUDE_FROM_ALL c/src/qules_client.c)
    add_library(qules::c ALIAS qules_c)
    set_target_properties(qules_c PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_include_directories(qules_c PUBLIC "${CMAKE_CURRENT_LIST_DIR}/c/include")
    target_compile_features(qules_c PUBLIC c_std_11)
    target_compile_definitions(qules_c PUBLIC "QULES_BUNDLE_DIR=\"${literal}\"")
    target_link_libraries(qules_c PUBLIC ${CMAKE_DL_LIBS})
    if(MSVC)
        target_compile_definitions(qules_c PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    if(UNIX)
        target_link_libraries(qules_c PUBLIC m)
    endif()
endif()

add_library(qules_cpp INTERFACE)
add_library(qules::cpp ALIAS qules_cpp)
target_include_directories(qules_cpp INTERFACE "${CMAKE_CURRENT_LIST_DIR}/cpp/include")
target_compile_features(qules_cpp INTERFACE cxx_std_17)
target_compile_definitions(qules_cpp INTERFACE "QULES_BUNDLE_DIR=\"${literal}\"")
# GCC 8 (the system compiler of RHEL 8) keeps std::filesystem in its own library.
target_link_libraries(qules_cpp INTERFACE ${CMAKE_DL_LIBS}
    "$<$<AND:$<CXX_COMPILER_ID:GNU>,$<VERSION_LESS:$<CXX_COMPILER_VERSION>,9>>:stdc++fs>")
# Julia's DLLs would bind to MinGW's runtime DLLs, not the bundle's, if the
# program loaded them first; the library then fails.
if(MINGW)
    target_link_options(qules_cpp INTERFACE -static-libgcc -static-libstdc++)
endif()
