@echo off
rem Build Managerer with MSVC (no third-party dependencies).
rem   build.bat          release build -> build\Managerer.exe
rem   build.bat debug    debug build with symbols
setlocal
cd /d "%~dp0"

if not defined VSROOT set "VSROOT=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
if not defined CL_EXE set "CL_EXE=%VSROOT%\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64\cl.exe"

if not defined INCLUDE (
    call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || (echo vcvars64.bat failed & exit /b 1)
)
if not exist "%CL_EXE%" set "CL_EXE=cl.exe"
if not exist build mkdir build

set "FLAGS=/nologo /std:c17 /W4 /utf-8 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /wd4100 /wd4201"
if /i "%1"=="debug" (
    set "FLAGS=%FLAGS% /Zi /Od /MTd /D_DEBUG"
    set "LFLAGS=/DEBUG"
) else (
    set "FLAGS=%FLAGS% /O2 /MT /GL /DNDEBUG"
    set "LFLAGS=/LTCG /OPT:REF /OPT:ICF"
)

"%CL_EXE%" %FLAGS% /Fo:build\ /Fd:build\ /Fe:build\Managerer.exe src\*.c ^
    /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED %LFLAGS%
if errorlevel 1 (echo. & echo BUILD FAILED & exit /b 1)
echo.
echo Built build\Managerer.exe
