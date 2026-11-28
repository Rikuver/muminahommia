@echo off
:: Compile-only check of the Mumble client: compiles the client objects but does
:: not link, so a running mumble.exe doesn't block it. Needs one earlier full
:: build_windows.bat run (build\build.ninja). Uses half the CPU threads.
::
:: Usage: build_windows_compile_only_no_link.bat [ninja targets...]
::   no targets   mumble_client_object_lib (all client .cpp files)
::   one file     src\mumble\CMakeFiles\mumble_client_object_lib.dir\MainWindow.cpp.obj

setlocal EnableExtensions
set "BUILD=%~dp0build"
if not exist "%BUILD%\build.ninja" (echo ERROR: run build_windows.bat once first & exit /b 2)

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSPATH="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH (echo ERROR: Visual Studio C++ tools not found & exit /b 2)
call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || (echo ERROR: vcvars64.bat failed & exit /b 2)
set "PATH=%PATH%;%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja"

set /a "JOBS=%NUMBER_OF_PROCESSORS% / 2"
if %JOBS% LSS 1 set "JOBS=1"
set "TARGETS=%*"
if "%TARGETS%"=="" set "TARGETS=mumble_client_object_lib"

:: -k 0: report every failing file in one run, not just the first
ninja -C "%BUILD%" -j %JOBS% -k 0 %TARGETS%
if errorlevel 1 (echo COMPILE FAILED & exit /b 1)
echo COMPILE OK
exit /b 0
