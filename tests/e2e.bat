@echo off
rem End-to-end test of worklog.exe for Windows (the batch twin of e2e.sh).
rem
rem   set WL=build-win\worklog.exe & tests\e2e.bat
rem
rem Each test line is:  call :t NAME EXPECTED_EXIT_CODE ARGS...
rem NAME must not contain spaces.  Follow it with :has / :lacks / :errhas.

setlocal EnableDelayedExpansion
if "%WL%"=="" set WL=build-win\worklog.exe
set DIR=%TEMP%\worklog-e2e-%RANDOM%%RANDOM%
mkdir "%DIR%"
set WORKLOG_FILE=%DIR%\test.dat
set NO_COLOR=
set CHECKS=0
set FAILED=0
goto :main

:t
set NAME=%~1
set WANT=%~2
set REST=
for /f "tokens=1,2,* delims= " %%a in ("%*") do set REST=%%c
"%WL%" --today 2026-12-23 !REST! >"%DIR%\out.txt" 2>"%DIR%\err.txt"
set CODE=!errorlevel!
set /a CHECKS+=1
if not "!CODE!"=="!WANT!" (
    echo FAIL: !NAME! ^(exit !CODE!, wanted !WANT!^)
    echo   command: worklog !REST!
    type "%DIR%\err.txt"
    set /a FAILED+=1
)
exit /b 0

:has
set /a CHECKS+=1
findstr /C:"%~1" "%DIR%\out.txt" >nul 2>nul
if errorlevel 1 (
    echo FAIL: !NAME! - stdout lacks "%~1"
    set /a FAILED+=1
)
exit /b 0

:lacks
set /a CHECKS+=1
findstr /C:"%~1" "%DIR%\out.txt" >nul 2>nul
if not errorlevel 1 (
    echo FAIL: !NAME! - stdout has "%~1"
    set /a FAILED+=1
)
exit /b 0

:errhas
set /a CHECKS+=1
findstr /C:"%~1" "%DIR%\err.txt" >nul 2>nul
if errorlevel 1 (
    echo FAIL: !NAME! - stderr lacks "%~1"
    set /a FAILED+=1
)
exit /b 0

:main
call :t version 0 --version
call :has "worklog 1."
call :t help 0 --help
call :has "Commands:"
call :t leaf_help 0 ticket add --help
call :has "--epic"
call :t no_subcommand 2 ticket
call :t unknown_option 2 ticket ls --bogus
call :errhas "unknown option"

call :t add_ticket 0 ticket add ISW-95080 Fix the login page --epic Auth --assignee alice
call :has "Added ticket ISW-95080"
call :t add_second 0 ticket add isw-95081 "Dark mode" --epic UI --status in-progress
call :t duplicate 6 ticket add ISW-95080 again
call :errhas "already exists"
call :t bad_id 2 ticket add nonsense x
call :t list 0 ticket ls
call :has "ISW-95080"
call :has "2 tickets"
call :t filter_status 0 ticket ls --status in-progress
call :has "ISW-95081"
call :lacks "ISW-95080"
call :t search 0 ticket ls --search dark
call :has "ISW-95081"
call :t show 0 ticket show ISW-95080
call :has "Fix the login page"
call :t show_missing 3 ticket show ISW-1
call :t edit_done 0 ticket edit ISW-95080 --status done
call :t show_resolved 0 ticket show ISW-95080
call :has "Resolved    2026-12-23"
call :t edit_nothing 2 ticket edit ISW-95080
call :t rm 0 ticket rm ISW-95081
call :t rm_missing 3 ticket rm ISW-95081

call :t log_today 0 log add --mood 4 --achievement "Shipped login fix" --ticket ISW-95080 Fixed the redirect loop
call :t log_other_day 0 log add --date 2026-12-22 rough day
call :t log_bad_mood 2 log add --mood 9 x
call :t view_today 0 view
call :has "Wednesday 2026-12-23"
call :has "Shipped login fix"
call :t view_past 0 view 2026-12-22
call :has "rough day"
call :t view_week 0 view --week
call :has "2026-12-22"
call :t view_month 0 view --month 2026-12
call :has "rough day"
call :t view_bad_date 2 view 2026-02-30

call :t todo_add 0 todo add Write release notes --due 2026-12-24
call :t todo_ls 0 todo ls
call :has "Write release notes"
call :t todo_done 0 todo done 1
call :t todo_ls_open 0 todo ls
call :lacks "Write release notes"
call :t todo_done_missing 3 todo done 77
call :t todo_carry 0 todo carry

call :t summary 0 summary
call :has "Current streak"
call :t export_brag 0 export brag "%DIR%\brag.md"
findstr /C:"Shipped login fix" "%DIR%\brag.md" >nul
set /a CHECKS+=1
if errorlevel 1 ( echo FAIL: brag content & set /a FAILED+=1 )
call :t export_csv 0 export csv "%DIR%\all.csv"
set WORKLOG_FILE=%DIR%\other.dat
call :t import_csv 0 import "%DIR%\all.csv"
call :has "Imported"
call :t imported_listing 0 ticket ls
call :has "ISW-95080"
set WORKLOG_FILE=%DIR%\test.dat

rem --- data file: header, LF only, backup, no temp file ----------------------
set /a CHECKS+=1
findstr /N /B /C:"#worklog v1" "%DIR%\test.dat" | findstr /B /C:"1:" >nul
if errorlevel 1 ( echo FAIL: header line & set /a FAILED+=1 )
set /a CHECKS+=1
if not exist "%DIR%\test.dat.bak" ( echo FAIL: no .bak file & set /a FAILED+=1 )
set /a CHECKS+=1
if exist "%DIR%\test.dat.tmp" ( echo FAIL: temp file left behind & set /a FAILED+=1 )

where powershell >nul 2>nul
if not errorlevel 1 (
    set /a CHECKS+=1
    powershell -NoProfile -Command "if ([IO.File]::ReadAllBytes('%DIR%\test.dat') -contains 13) { exit 1 }"
    if errorlevel 1 ( echo FAIL: data file contains CR & set /a FAILED+=1 )
)

rem find /v "" is the classic way to turn LF line ends into CRLF.
type "%DIR%\test.dat" | find /v "" > "%DIR%\crlf.dat"
call :t crlf_input 0 --file "%DIR%\crlf.dat" ticket ls
call :has "ISW-95080"

copy /y "%DIR%\test.dat" "%DIR%\copy.dat" >nul
call :t copied_file 0 --file "%DIR%\copy.dat" ticket ls
call :has "ISW-95080"

rem --- corrupt and missing files ---------------------------------------------
> "%DIR%\bad.dat" echo not a worklog file
call :t corrupt_file 4 --file "%DIR%\bad.dat" ticket ls
call :errhas "not a worklog file"
call :t missing_file 0 --file "%DIR%\nothing.dat" ticket ls
call :has "No tickets found"
call :t bad_today 2 --today nonsense summary

rem --- colour only on a terminal ---------------------------------------------
call :t piped_plain 0 ticket ls
findstr /C:"[" "%DIR%\out.txt" >nul
set /a CHECKS+=1
if not errorlevel 1 ( echo FAIL: colour codes in piped output & set /a FAILED+=1 )

rem --- interactive menu -------------------------------------------------------
(echo 2&echo MNU-1&echo Menu made ticket&echo.&echo.&echo q)>"%DIR%\menu.in"
"%WL%" --file "%DIR%\menu.dat" <"%DIR%\menu.in" >"%DIR%\menu.out" 2>&1
set /a CHECKS+=1
if errorlevel 1 ( echo FAIL: menu exit status & set /a FAILED+=1 )
findstr /C:"Added ticket MNU-1" "%DIR%\menu.out" >nul
set /a CHECKS+=1
if errorlevel 1 ( echo FAIL: menu did not add the ticket & set /a FAILED+=1 )

rmdir /s /q "%DIR%"
echo e2e: !CHECKS! checks, !FAILED! failed
if not "!FAILED!"=="0" exit /b 1
exit /b 0
