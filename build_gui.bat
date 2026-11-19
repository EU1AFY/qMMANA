@echo off
setlocal EnableExtensions DisableDelayedExpansion

if not "%~1"=="" if /i not "%~1"=="gui-release" (
    echo Usage: %~nx0 [gui-release]
    exit /b 1
)

set "QMMANA_VS="
set "QMMANA_VS_INSTALLER=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
if exist "%QMMANA_VS_INSTALLER%\vswhere.exe" (
    for /f "usebackq delims=" %%I in (`"%QMMANA_VS_INSTALLER%\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "QMMANA_VS=%%I"
)
if not defined QMMANA_VS (
    echo Visual Studio with MSVC x64 tools was not found. 1>&2
    exit /b 1
)

set "QMMANA_VSDEVCMD=%QMMANA_VS%\Common7\Tools\VsDevCmd.bat"
if not exist "%QMMANA_VSDEVCMD%" (
    echo VsDevCmd.bat was not found in "%QMMANA_VS%". 1>&2
    exit /b 1
)

rem Start with clean library paths even from an x86 Developer PowerShell.
if defined VSCMD_VER (
    call "%QMMANA_VSDEVCMD%" -clean_env
    if errorlevel 1 exit /b 1
)
set "LIB="
set "LIBPATH="
set "INCLUDE="
set "EXTERNAL_INCLUDE="
set "PATH=%QMMANA_VS_INSTALLER%;%PATH%"
set "VSLANG=1033"
call "%QMMANA_VSDEVCMD%" -arch=x64 -host_arch=x64 -startdir=none
if errorlevel 1 exit /b 1
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    echo Failed to initialize the MSVC x64 environment. 1>&2
    exit /b 1
)

pushd "%~dp0src" || exit /b 1
if /i "%~1"=="gui-release" goto :build_release

set "QMMANA_GTEST_CACHE_UPDATE="
call :prepare_gtest "%~dp0build\deps"
if errorlevel 1 goto :configure_failed

for %%I in ("..\build\gui-tests-debug") do set "QMMANA_BUILD=%%~fI"
set "QMMANA_CACHE=%QMMANA_BUILD%\CMakeCache.txt"
set "QMMANA_CACHED_BUILD="
set "QMMANA_CACHED_SOURCE="
if exist "%QMMANA_CACHE%" (
    for /f "usebackq tokens=1,* delims==" %%A in ("%QMMANA_CACHE%") do (
        if "%%A"=="CMAKE_CACHEFILE_DIR:INTERNAL" for %%I in ("%%B") do set "QMMANA_CACHED_BUILD=%%~fI"
        if "%%A"=="CMAKE_HOME_DIRECTORY:INTERNAL" for %%I in ("%%B") do set "QMMANA_CACHED_SOURCE=%%~fI"
    )
)

set "QMMANA_FRESH="
if /i not "%QMMANA_CACHED_BUILD%"=="%QMMANA_BUILD%" set "QMMANA_FRESH=--fresh"
if /i not "%QMMANA_CACHED_SOURCE%"=="%CD%" set "QMMANA_FRESH=--fresh"
if not defined QMMANA_FRESH if not defined QMMANA_GTEST_CACHE_UPDATE if exist "%QMMANA_BUILD%\build.ninja" goto :build
if defined QMMANA_FRESH if exist "%QMMANA_CACHE%" echo Reconfiguring CMake for this checkout.

rem Clear the old manifest so a failed configure will be retried on the next run.
if exist "%QMMANA_BUILD%\build.ninja" (
    cmake.exe -E rm -f -- "%QMMANA_BUILD%\build.ninja"
    if errorlevel 1 goto :configure_failed
)
if not defined Qt6_DIR if exist "%~dp0build\deps\qt-6.8.3\lib\cmake\Qt6\Qt6Config.cmake" set "Qt6_DIR=%~dp0build\deps\qt-6.8.3\lib\cmake\Qt6"
cmake.exe %QMMANA_FRESH% %QMMANA_GTEST_CACHE_UPDATE% --preset gui-tests-debug
if errorlevel 1 goto :configure_failed

:build
cmake.exe --build --preset gui-tests-debug --target qmmana_gui
set "QMMANA_BUILD_RESULT=%ERRORLEVEL%"
popd
if "%QMMANA_BUILD_RESULT%"=="0" echo Built "%QMMANA_BUILD%\bin\qmmana.exe"
exit /b %QMMANA_BUILD_RESULT%

:build_release
cmake.exe -P cmake/PrepareSleef.cmake
if errorlevel 1 goto :configure_failed
if not defined Qt6_DIR if exist "%~dp0build\deps\qt-6.8.3\lib\cmake\Qt6\Qt6Config.cmake" set "Qt6_DIR=%~dp0build\deps\qt-6.8.3\lib\cmake\Qt6"
cmake.exe --preset gui-release
if errorlevel 1 goto :configure_failed
cmake.exe --build --preset gui-release --target qmmana_gui qmmana_cli
set "QMMANA_BUILD_RESULT=%ERRORLEVEL%"
popd
if "%QMMANA_BUILD_RESULT%"=="0" echo Built "%~dp0build\gui-release\bin\qmmana.exe"
exit /b %QMMANA_BUILD_RESULT%

:configure_failed
popd
exit /b 1

:prepare_gtest
if defined GTest_DIR exit /b 0

set "QMMANA_GTEST_BUILD=%~1\gtest-1.14.0-build"
set "QMMANA_GTEST_INSTALL=%~1\gtest-1.14.0-install"
set "GTest_DIR=%QMMANA_GTEST_INSTALL%\lib\cmake\GTest"
call :check_gtest_install
if not errorlevel 1 exit /b 0

echo Building bundled GoogleTest in "%QMMANA_GTEST_BUILD%"...
cmake.exe --fresh -S "3rdparty/googletest" -B "%QMMANA_GTEST_BUILD%" -G Ninja ^
    -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_STANDARD=20 ^
    -DCMAKE_POLICY_DEFAULT_CMP0091=NEW -Dgtest_force_shared_crt=ON ^
    -DBUILD_SHARED_LIBS=OFF -DBUILD_GMOCK=OFF -Dgtest_build_tests=OFF -DINSTALL_GTEST=ON ^
    -DCMAKE_INSTALL_LIBDIR=lib "-DCMAKE_INSTALL_PREFIX=%QMMANA_GTEST_INSTALL%"
if errorlevel 1 goto :gtest_failed
cmake.exe --build "%QMMANA_GTEST_BUILD%"
if errorlevel 1 goto :gtest_failed
cmake.exe --install "%QMMANA_GTEST_BUILD%"
if errorlevel 1 goto :gtest_failed
call :check_gtest_install
if errorlevel 1 goto :gtest_failed

set "QMMANA_GTEST_CACHE_UPDATE=-U GTest_DIR"
exit /b 0

:check_gtest_install
for %%I in (
    "%GTest_DIR%\GTestConfig.cmake"
    "%GTest_DIR%\GTestTargets.cmake"
    "%GTest_DIR%\GTestTargets-debug.cmake"
    "%QMMANA_GTEST_INSTALL%\include\gtest\gtest.h"
    "%QMMANA_GTEST_INSTALL%\lib\gtest.lib"
    "%QMMANA_GTEST_INSTALL%\lib\gtest_main.lib"
) do if not exist "%%~I" exit /b 1
exit /b 0

:gtest_failed
echo Failed to build or install bundled GoogleTest in "%QMMANA_GTEST_INSTALL%". 1>&2
exit /b 1
