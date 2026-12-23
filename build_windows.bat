@echo off
rem build_windows.bat - build worklog.exe with MinGW-w64 (gcc on PATH).
rem
rem   build_windows.bat          builds build-win\worklog.exe
rem   build_windows.bat test     ... and runs the unit tests
rem   build_windows.bat clean    removes build-win
rem
rem Install MinGW-w64 (for example from https://winlibs.com or MSYS2) and
rem make sure "gcc --version" works in this console first.

setlocal EnableDelayedExpansion
cd /d "%~dp0"

if /i "%1"=="clean" (
    if exist build-win rmdir /s /q build-win
    echo Removed build-win.
    exit /b 0
)

where gcc >nul 2>nul
if errorlevel 1 (
    echo error: gcc was not found on PATH. Install MinGW-w64 first.
    exit /b 1
)

set OUT=build-win
set WARN=-std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wstrict-prototypes -Werror
set FLAGS=%WARN% -O2 -g -D__USE_MINGW_ANSI_STDIO=1 -Iinclude
if not exist %OUT% mkdir %OUT%

set LIB=
for %%f in (src\*.c) do (
    if /i not "%%~nxf"=="main.c" set LIB=!LIB! %%f
)

echo Building %OUT%\worklog.exe ...
gcc %FLAGS% -o %OUT%\worklog.exe src\main.c %LIB%
if errorlevel 1 exit /b 1
echo Built %OUT%\worklog.exe

if /i "%1"=="test" (
    echo Building %OUT%\test_runner.exe ...
    set TESTS=
    for %%f in (tests\*.c) do set TESTS=!TESTS! %%f
    gcc %FLAGS% -Itests -o %OUT%\test_runner.exe !TESTS! %LIB%
    if errorlevel 1 exit /b 1
    %OUT%\test_runner.exe
    if errorlevel 1 exit /b 1
    set WL=%OUT%\worklog.exe
    call tests\e2e.bat
    if errorlevel 1 exit /b 1
)
endlocal
