cmake_minimum_required(VERSION 3.24)

project(qMMANA VERSION 1.1.0 LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR "Use an out-of-source build directory or a provided preset.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

option(QMMANA_BUILD_GUI "Build the Qt Widgets application" OFF)
option(QMMANA_BUILD_CLI "Build the command-line application" ON)
if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID)
    string(TOLOWER "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}" qmmana_target_arch)
elseif(APPLE AND CMAKE_OSX_ARCHITECTURES)
    string(TOLOWER "${CMAKE_OSX_ARCHITECTURES}" qmmana_target_arch)
else()
    string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" qmmana_target_arch)
endif()
set(qmmana_x64 OFF)
if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND qmmana_target_arch MATCHES "^(x64|x86_64|amd64)$")
    set(qmmana_x64 ON)
endif()
option(QMMANA_USE_AVX2 "Build the runtime-dispatched AVX2 LU kernel on x64" ${qmmana_x64})
set(qmmana_sleef_default OFF)
string(TOLOWER "${CMAKE_BUILD_TYPE}" qmmana_build_type)
if(WIN32 AND qmmana_build_type STREQUAL "release" AND qmmana_x64)
    set(qmmana_sleef_default ON)
endif()
option(QMMANA_USE_SLEEF "Use SLEEF for paired MININEC quadrature nodes on x86 with SSE2" ${qmmana_sleef_default})
option(BUILD_TESTING "Build tests using an installed GoogleTest package" OFF)

include("${CMAKE_CURRENT_SOURCE_DIR}/local.cmake" OPTIONAL)

set(QMMANA_SANITIZER "none" CACHE STRING "Instrumentation: none, address-undefined, or thread")
set_property(CACHE QMMANA_SANITIZER PROPERTY STRINGS none address-undefined thread)

if(NOT QMMANA_SANITIZER STREQUAL "none")
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
        message(FATAL_ERROR "QMMANA_SANITIZER requires GCC or Clang on Linux.")
    endif()

    if(QMMANA_SANITIZER STREQUAL "address-undefined")
        set(qmmana_sanitizer_flag -fsanitize=address,undefined)
        add_compile_options(-fno-sanitize-recover=undefined)
    elseif(QMMANA_SANITIZER STREQUAL "thread")
        set(qmmana_sanitizer_flag -fsanitize=thread)
    else()
        message(FATAL_ERROR "Unknown QMMANA_SANITIZER value: ${QMMANA_SANITIZER}")
    endif()

    add_compile_options(${qmmana_sanitizer_flag} -fno-omit-frame-pointer)
    add_link_options(${qmmana_sanitizer_flag})
endif()

include(cmake/CompilerWarnings.cmake)

file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/generated/qmmana")
configure_file(
    cmake/version.h.in
    "${PROJECT_BINARY_DIR}/generated/qmmana/version.h"
    @ONLY
)
if(WIN32)
    set(qmmana_version_resource "${PROJECT_BINARY_DIR}/generated/qmmana/version.rc")
    configure_file(cmake/version.rc.in "${qmmana_version_resource}" @ONLY)
endif()

add_subdirectory(core)
add_subdirectory(io)

if(QMMANA_BUILD_CLI OR BUILD_TESTING)
    add_subdirectory(cli)
endif()

if(QMMANA_BUILD_GUI)
    add_subdirectory(app)
endif()

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
