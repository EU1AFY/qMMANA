@echo off
setlocal EnableExtensions DisableDelayedExpansion

set "QMMANA_BUILD=%~dp0build\gui-tests-debug"
set "QMMANA_BIN=%QMMANA_BUILD%\bin"
set "QMMANA_EXE=%QMMANA_BIN%\qmmana.exe"
set "QMMANA_CACHE=%QMMANA_BUILD%\CMakeCache.txt"
if not exist "%QMMANA_EXE%" (
    echo qmmana.exe was not found. Run build_gui.bat first. 1>&2
    exit /b 1
)

rem windeployqt puts Qt DLLs and the platforms directory beside the executable.
set "QMMANA_QT_BIN=%QMMANA_BIN%"
set "QMMANA_QT_PLUGINS=%QMMANA_BIN%"
call :check_runtime
if not errorlevel 1 goto :launch

if defined QMMANA_QT_ROOT (
    set "QMMANA_QT=%QMMANA_QT_ROOT%"
    call :check_kit
    if not errorlevel 1 goto :launch
    echo QMMANA_QT_ROOT does not contain a complete Debug Qt kit: "%QMMANA_QT_ROOT%". 1>&2
    exit /b 1
)

set "QMMANA_QT6_DIR="
set "QMMANA_CACHED_QT="
if exist "%QMMANA_CACHE%" (
    for /f "usebackq tokens=1,* delims==" %%A in ("%QMMANA_CACHE%") do (
        if "%%A"=="Qt6_DIR:PATH" set "QMMANA_QT6_DIR=%%B"
    )
)
if /i "%QMMANA_QT6_DIR%"=="Qt6_DIR-NOTFOUND" set "QMMANA_QT6_DIR="
if defined QMMANA_QT6_DIR (
    for %%I in ("%QMMANA_QT6_DIR%\..\..\..") do set "QMMANA_CACHED_QT=%%~fI"
)

rem Check the same kit under this copy of the project before using the cached path.
set "QMMANA_LOCAL_QT=%~dp0build\deps\qt-6.8.3"
if defined QMMANA_CACHED_QT (
    for %%I in ("%QMMANA_CACHED_QT%") do set "QMMANA_LOCAL_QT=%~dp0build\deps\%%~nxI"
)
set "QMMANA_QT=%QMMANA_LOCAL_QT%"
call :check_kit
if not errorlevel 1 goto :launch

if defined QMMANA_CACHED_QT (
    set "QMMANA_QT=%QMMANA_CACHED_QT%"
    call :check_kit
    if not errorlevel 1 goto :launch
)

echo Debug Qt runtime was not found. 1>&2
echo Copy the matching Qt kit to "%QMMANA_LOCAL_QT%" or set QMMANA_QT_ROOT to its location. 1>&2
exit /b 1

:launch
set "PATH=%QMMANA_QT_BIN%;%PATH%"
set "QT_PLUGIN_PATH=%QMMANA_QT_PLUGINS%"
set "QT_QPA_PLATFORM_PLUGIN_PATH=%QMMANA_QT_PLUGINS%\platforms"
set "QT_QPA_PLATFORM=windows"

pushd "%~dp0" || exit /b 1
"%QMMANA_EXE%"
set "QMMANA_RUN_RESULT=%ERRORLEVEL%"
popd
exit /b %QMMANA_RUN_RESULT%

:check_kit
set "QMMANA_QT_BIN=%QMMANA_QT%\bin"
set "QMMANA_QT_PLUGINS=%QMMANA_QT%\plugins"

:check_runtime
if not exist "%QMMANA_QT_BIN%\Qt6Cored.dll" exit /b 1
if not exist "%QMMANA_QT_BIN%\Qt6Guid.dll" exit /b 1
if not exist "%QMMANA_QT_BIN%\Qt6Widgetsd.dll" exit /b 1
if not exist "%QMMANA_QT_PLUGINS%\platforms\qwindowsd.dll" exit /b 1
exit /b 0
