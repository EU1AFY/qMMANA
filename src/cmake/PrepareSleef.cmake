cmake_minimum_required(VERSION 3.24)

if(NOT "$ENV{VSCMD_ARG_TGT_ARCH}" STREQUAL "x64")
    message(FATAL_ERROR "Run PrepareSleef.cmake from an MSVC x64 Developer Command Prompt.")
endif()

set(version 3.9.0)
get_filename_component(deps "${CMAKE_CURRENT_LIST_DIR}/../../build/deps" ABSOLUTE)
get_filename_component(source_dir "${CMAKE_CURRENT_LIST_DIR}/../3rdparty/sleef-${version}" ABSOLUTE)
set(build_dir "${deps}/sleef-${version}-bundled-build")
set(install_dir "${deps}/sleef-${version}-install")
set(notice "${install_dir}/share/sleef/LICENSE.txt")

if(NOT EXISTS "${source_dir}/CMakeLists.txt")
    message(FATAL_ERROR "Bundled SLEEF sources were not found in ${source_dir}.")
endif()

file(MAKE_DIRECTORY "${deps}")
file(LOCK "${deps}/sleef-${version}.lock" GUARD PROCESS TIMEOUT 300)

# MSVC supplies the standard math functions without the GNU builtins.
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${source_dir}" -B "${build_dir}" -G Ninja
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL
    -DCMAKE_INSTALL_LIBDIR=lib "-DCMAKE_INSTALL_PREFIX=${install_dir}"
    -DBUILD_SHARED_LIBS=OFF -DSLEEF_BUILD_TESTS=OFF -DSLEEF_ENABLE_TLFLOAT=OFF
    -DSLEEF_BUILD_WITH_LIBM=OFF -DSLEEF_DISABLE_OPENMP=ON -DSLEEF_DISABLE_SSL=ON
    -DCOMPILER_SUPPORTS_BUILTIN_MATH=OFF
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build_dir}" --target sleef
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" --install "${build_dir}"
    COMMAND_ERROR_IS_FATAL ANY)
configure_file("${source_dir}/LICENSE.txt" "${notice}" COPYONLY)
