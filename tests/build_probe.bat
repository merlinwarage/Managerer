@echo off
rem Builds tests\probe.c -> build\probe.exe (console harness for runner + parsers).
setlocal
cd /d "%~dp0.."
if not defined VSROOT set "VSROOT=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
if not defined INCLUDE call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if not exist build mkdir build
cl /nologo /std:c17 /W3 /utf-8 /DUNICODE /D_UNICODE /Fo:build\ /Fe:build\probe.exe tests\probe.c ^
   src\util.c src\json.c src\parsers.c src\managers.c src\runner.c src\config.c ^
   /link /SUBSYSTEM:CONSOLE user32.lib shlwapi.lib advapi32.lib shell32.lib userenv.lib
