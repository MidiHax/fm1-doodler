@echo off
rem Host (PC) tests of Doodler's core: the parts of src\app that make no SDK
rem calls (dd_core.h). Needs Visual Studio Build Tools (C++).
rem Builds in %TEMP%\doodler_host_tests.
setlocal
set "OUT=%TEMP%\doodler_host_tests"
set "APP=%~dp0..\..\src\app"
set "VSWHERE=C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual Studio C++ build tools not found & exit /b 1)
set "PATH=C:\Program Files (x86)\Microsoft Visual Studio\Installer;%PATH%"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%OUT%" mkdir "%OUT%"
pushd "%OUT%"
cl /nologo /W4 /WX /wd4214 /O2 /std:c11 /D_CRT_SECURE_NO_WARNINGS /I"%APP%" "%~dp0core_test.c" "%APP%\harmony.c" "%APP%\factory.c" "%APP%\motif.c" "%APP%\pad.c" "%APP%\drone.c" "%APP%\seq.c" "%APP%\sched.c" "%APP%\router.c" "%APP%\library.c" "%APP%\preset.c" "%APP%\storage.c" "%APP%\sysex.c" "%APP%\lfo.c" "%APP%\modmatrix.c" "%APP%\noise.c" "%APP%\chordseq.c" "%APP%\midiin.c" /Fe:core_test.exe > build.log 2>&1
if errorlevel 1 (type build.log & popd & exit /b 1)
popd
rem Golden files: a missing one is written from this run (check it, then
rem keep it); delete one to accept a deliberate change.
"%OUT%\core_test.exe" "%~dp0golden"
exit /b %errorlevel%
