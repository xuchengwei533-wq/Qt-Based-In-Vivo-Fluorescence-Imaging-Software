@echo off
rem Legacy entry point. Real logic lives in tools\build_local.ps1
rem (auto-detects Visual Studio, Qt and OpenCV).
rem Usage: build_msvc2017.bat BUILD_DIRECTORY [debug^|release]
setlocal

if "%~1"=="" goto usage

set "BUILD_DIR=%~1"
set "BUILD_CONFIG=%~2"
if "%BUILD_CONFIG%"=="" set "BUILD_CONFIG=debug"

if /I not "%BUILD_CONFIG%"=="debug" if /I not "%BUILD_CONFIG%"=="release" goto usage

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build_local.ps1" -Config %BUILD_CONFIG% -BuildDir "%BUILD_DIR%"
exit /b %ERRORLEVEL%

:usage
echo Usage: build_msvc2017.bat BUILD_DIRECTORY debug^|release
echo.
echo   BUILD_DIRECTORY  build directory, e.g. .\build-release
echo   debug^|release    build configuration
exit /b 2
