@echo off
setlocal EnableExtensions DisableDelayedExpansion

set "QMMANA_PRESET=%~1"
if not defined QMMANA_PRESET (
    if exist "%~dp0build\gui-release\bin\qmmana.exe" (
        set "QMMANA_PRESET=gui-release"
    ) else if exist "%~dp0build\gui-tests-debug\bin\qmmana.exe" (
        set "QMMANA_PRESET=gui-tests-debug"
    ) else (
        set "QMMANA_PRESET=gui-debug"
    )
)

if /i "%QMMANA_PRESET%"=="gui-release" goto :release
if /i "%QMMANA_PRESET%"=="gui-debug" goto :debug
if /i "%QMMANA_PRESET%"=="gui-tests-debug" goto :debug
echo Usage: %~nx0 [gui-release ^| gui-debug ^| gui-tests-debug] [new destination directory]
if "%QMMANA_PRESET%"=="/?" exit /b 0
exit /b 1

:release
set "QMMANA_MODE=release"
set "QMMANA_DLL_SUFFIX="
set "QMMANA_CRT_SUBDIR=x64"
set "QMMANA_CRT_SUFFIX=CRT"
goto :find_inputs

:debug
set "QMMANA_MODE=debug"
set "QMMANA_DLL_SUFFIX=d"
set "QMMANA_CRT_SUBDIR=debug_nonredist\x64"
set "QMMANA_CRT_SUFFIX=DebugCRT"

:find_inputs
set "QMMANA_BUILD=%~dp0build\%QMMANA_PRESET%"
set "QMMANA_EXE=%QMMANA_BUILD%\bin\qmmana.exe"
set "QMMANA_CACHE=%QMMANA_BUILD%\CMakeCache.txt"
if not exist "%QMMANA_EXE%" (
    echo GUI executable not found: "%QMMANA_EXE%". 1>&2
    exit /b 1
)
if not exist "%QMMANA_CACHE%" (
    echo CMake cache not found: "%QMMANA_CACHE%". 1>&2
    exit /b 1
)

set "QMMANA_QT6_DIR="
set "QMMANA_CXX="
set "QMMANA_RC="
set "QMMANA_BUILD_TYPE="
set "QMMANA_SLEEF_ENABLED="
set "QMMANA_SLEEF_DIR="
for /f "usebackq tokens=1,* delims==" %%A in ("%QMMANA_CACHE%") do (
    if "%%A"=="Qt6_DIR:PATH" set "QMMANA_QT6_DIR=%%B"
    if "%%A"=="Qt6_DIR:UNINITIALIZED" set "QMMANA_QT6_DIR=%%B"
    if "%%A"=="CMAKE_CXX_COMPILER:FILEPATH" set "QMMANA_CXX=%%B"
    if "%%A"=="CMAKE_RC_COMPILER:FILEPATH" set "QMMANA_RC=%%B"
    if "%%A"=="CMAKE_BUILD_TYPE:STRING" set "QMMANA_BUILD_TYPE=%%B"
    if "%%A"=="CMAKE_BUILD_TYPE:UNINITIALIZED" set "QMMANA_BUILD_TYPE=%%B"
    if "%%A"=="QMMANA_USE_SLEEF:BOOL" set "QMMANA_SLEEF_ENABLED=%%B"
    if "%%A"=="sleef_DIR:PATH" set "QMMANA_SLEEF_DIR=%%B"
    if "%%A"=="sleef_DIR:UNINITIALIZED" set "QMMANA_SLEEF_DIR=%%B"
)
if /i not "%QMMANA_BUILD_TYPE%"=="%QMMANA_MODE%" (
    echo Expected a %QMMANA_MODE% build in "%QMMANA_BUILD%". 1>&2
    exit /b 1
)

set "QMMANA_QT=%QMMANA_QT_ROOT%"
if not defined QMMANA_QT if defined QMMANA_QT6_DIR (
    for %%I in ("%QMMANA_QT6_DIR%\..\..\..") do set "QMMANA_QT=%%~fI"
)
if not defined QMMANA_QT set "QMMANA_QT=%~dp0build\deps\qt-6.8.3"
if not defined QMMANA_QT_ROOT if not exist "%QMMANA_QT%\bin\windeployqt.exe" (
    for %%I in ("%QMMANA_QT%") do set "QMMANA_QT=%~dp0build\deps\%%~nxI"
)
set "QMMANA_QT_BIN=%QMMANA_QT%\bin"
if not exist "%QMMANA_QT_BIN%\windeployqt.exe" (
    echo windeployqt.exe not found in "%QMMANA_QT_BIN%". Set QMMANA_QT_ROOT to the Qt kit used for this build. 1>&2
    exit /b 1
)

rem Locate the app-local CRT in the same Visual Studio installation as cl.exe.
if not defined QMMANA_CXX goto :missing_crt
for %%I in ("%QMMANA_CXX%") do set "QMMANA_COMPILER_DIR=%%~dpI"
for %%I in ("%QMMANA_COMPILER_DIR%..\..\..") do set "QMMANA_TOOLSET_DIR=%%~fI"
for %%I in ("%QMMANA_TOOLSET_DIR%\..\..\..") do set "QMMANA_VC=%%~fI"
for %%I in ("%QMMANA_TOOLSET_DIR%") do set "QMMANA_CRT_VERSION=%%~nxI"
set "QMMANA_CRT="
call :find_crt
if not defined QMMANA_CRT if exist "%QMMANA_VC%\Auxiliary\Build\Microsoft.VCRedistVersion.default.txt" (
    set /p "QMMANA_CRT_VERSION="<"%QMMANA_VC%\Auxiliary\Build\Microsoft.VCRedistVersion.default.txt"
    call :find_crt
)
if not defined QMMANA_CRT goto :missing_crt

set "QMMANA_UCRT="
if "%QMMANA_MODE%"=="debug" (
    if not defined QMMANA_RC goto :missing_ucrt
    for %%I in ("%QMMANA_RC%") do set "QMMANA_UCRT=%%~dpIucrt\ucrtbased.dll"
)
if defined QMMANA_UCRT if not exist "%QMMANA_UCRT%" goto :missing_ucrt

if not "%~2"=="" (
    set "QMMANA_STAGE=%~f2"
    goto :create_stage
)

set "QMMANA_DEPLOY=%~dp0deploy"
set "QMMANA_TAG=%RANDOM%-%RANDOM%"
set "QMMANA_STAGE=%~dp0deploy.stage-%QMMANA_TAG%"
set "QMMANA_PREVIOUS=deploy.previous-%QMMANA_TAG%"
if exist "%QMMANA_DEPLOY%" if not exist "%QMMANA_DEPLOY%\" (
    echo Destination is not a directory: "%QMMANA_DEPLOY%". 1>&2
    exit /b 1
)
:create_stage
if exist "%QMMANA_STAGE%" (
    echo Staging destination already exists: "%QMMANA_STAGE%". 1>&2
    exit /b 1
)
mkdir "%QMMANA_STAGE%" || exit /b 1

set "PATH=%QMMANA_QT_BIN%;%PATH%"
echo Staging %QMMANA_PRESET% in "%QMMANA_STAGE%"...
"%QMMANA_QT_BIN%\windeployqt.exe" --%QMMANA_MODE% --no-compiler-runtime --dir "%QMMANA_STAGE%" "%QMMANA_EXE%"
if errorlevel 1 goto :failed
if not exist "%QMMANA_STAGE%\Qt6Core%QMMANA_DLL_SUFFIX%.dll" goto :failed
if not exist "%QMMANA_STAGE%\Qt6Gui%QMMANA_DLL_SUFFIX%.dll" goto :failed
if not exist "%QMMANA_STAGE%\Qt6Widgets%QMMANA_DLL_SUFFIX%.dll" goto :failed
if not exist "%QMMANA_STAGE%\Qt6PrintSupport%QMMANA_DLL_SUFFIX%.dll" goto :failed
if not exist "%QMMANA_STAGE%\platforms\qwindows%QMMANA_DLL_SUFFIX%.dll" goto :failed
copy /y "%QMMANA_CRT%\*.dll" "%QMMANA_STAGE%\" >nul || goto :failed
if defined QMMANA_UCRT (
    copy /y "%QMMANA_UCRT%" "%QMMANA_STAGE%\" >nul || goto :failed
)
copy /y "%QMMANA_EXE%" "%QMMANA_STAGE%\" >nul || goto :failed
if /i "%QMMANA_SLEEF_ENABLED%"=="ON" if defined QMMANA_SLEEF_DIR (
    for %%I in ("%QMMANA_SLEEF_DIR%\..\..\..\share\sleef\LICENSE.txt") do (
        if exist "%%~fI" copy /y "%%~fI" "%QMMANA_STAGE%\SLEEF-LICENSE.txt" >nul || goto :failed
    )
)

if not "%~2"=="" (
    echo Deployed "%QMMANA_STAGE%\qmmana.exe".
    if "%QMMANA_MODE%"=="debug" echo Debug deployment for local testing.
    exit /b 0
)

rem Publish a complete directory and preserve any previous deployment.
set "QMMANA_SAVED="
if exist "%QMMANA_DEPLOY%\" (
    ren "%QMMANA_DEPLOY%" "%QMMANA_PREVIOUS%" || goto :failed
    set "QMMANA_SAVED=1"
)
ren "%QMMANA_STAGE%" deploy
if errorlevel 1 (
    if defined QMMANA_SAVED ren "%~dp0%QMMANA_PREVIOUS%" deploy
    goto :failed
)
if defined QMMANA_SAVED echo Previous deployment: "%~dp0%QMMANA_PREVIOUS%"
echo Deployed "%QMMANA_DEPLOY%\qmmana.exe".
if "%QMMANA_MODE%"=="debug" echo Debug package for local testing. Select gui-release for distribution.
exit /b 0

:find_crt
for /d %%I in ("%QMMANA_VC%\Redist\MSVC\%QMMANA_CRT_VERSION%\%QMMANA_CRT_SUBDIR%\Microsoft.VC*.%QMMANA_CRT_SUFFIX%") do (
    if exist "%%~fI\msvcp140%QMMANA_DLL_SUFFIX%.dll" if exist "%%~fI\vcruntime140%QMMANA_DLL_SUFFIX%.dll" if exist "%%~fI\vcruntime140_1%QMMANA_DLL_SUFFIX%.dll" set "QMMANA_CRT=%%~fI"
)
exit /b 0

:missing_crt
echo MSVC x64 %QMMANA_MODE% runtime not found for "%QMMANA_CXX%". 1>&2
exit /b 1

:missing_ucrt
echo Windows SDK Debug UCRT not found: "%QMMANA_UCRT%". 1>&2
exit /b 1

:failed
echo Deployment failed. Staging files are in "%QMMANA_STAGE%". 1>&2
exit /b 1
