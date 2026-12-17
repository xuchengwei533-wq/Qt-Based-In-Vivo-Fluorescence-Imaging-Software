@echo off
rem Deploys a release build: locates windeployqt and the VC runtime dynamically
rem instead of hard-coding Qt 5.14.2 / v141 paths.
rem Usage: deploy_release_msvc2017.bat RELEASE_EXE
setlocal EnableExtensions

if "%~1"=="" goto usage

set "EXE=%~f1"
if not exist "%EXE%" (
    echo [deploy] Executable not found: %EXE%
    exit /b 1
)
set "TARGET_DIR=%~dp1"

rem ---- 1) locate windeployqt ----
set "WINDEPLOYQT="
rem This project links against Qt 5, so the chosen Qt must provide Qt5Core.dll.
rem QTDIR is often set globally to a Qt 6 installation, hence the validation.
if defined QTDIR if exist "%QTDIR%\bin\windeployqt.exe" if exist "%QTDIR%\bin\Qt5Core.dll" set "WINDEPLOYQT=%QTDIR%\bin\windeployqt.exe"
if not defined WINDEPLOYQT (
    for /d %%q in ("D:\Qt\*") do (
        for /d %%k in ("%%~q\msvc*_64") do (
            if not defined WINDEPLOYQT if exist "%%~k\bin\windeployqt.exe" if exist "%%~k\bin\Qt5Core.dll" set "WINDEPLOYQT=%%~k\bin\windeployqt.exe"
        )
    )
)
if not defined WINDEPLOYQT (
    for /d %%q in ("C:\Qt\*") do (
        for /d %%k in ("%%~q\msvc*_64") do (
            if not defined WINDEPLOYQT if exist "%%~k\bin\windeployqt.exe" if exist "%%~k\bin\Qt5Core.dll" set "WINDEPLOYQT=%%~k\bin\windeployqt.exe"
        )
    )
)
if not defined WINDEPLOYQT for %%i in (windeployqt.exe) do if not defined WINDEPLOYQT if exist "%%~dpiQt5Core.dll" set "WINDEPLOYQT=%%~$PATH:i"
if not defined WINDEPLOYQT (
    echo [deploy] No Qt 5 windeployqt.exe found. Set QTDIR to a Qt 5 kit, e.g. D:\Qt\5.15.2\msvc2019_64
    exit /b 1
)

echo [deploy] windeployqt: %WINDEPLOYQT%
rem Put the matching Qt first in PATH: an unrelated Qt (e.g. Anaconda's Qt5 in
rem PATH) would otherwise be picked up while resolving dependencies.
for %%i in ("%WINDEPLOYQT%") do set "QT_BIN=%%~dpi"
set "PATH=%QT_BIN%;%PATH%"
"%WINDEPLOYQT%" --release --compiler-runtime --no-translations "%EXE%"
if errorlevel 1 exit /b %ERRORLEVEL%

rem ---- 2) copy the VC runtime as a fallback ----
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSROOT="
if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        if not defined VSROOT set "VSROOT=%%i"
    )
)
if defined VSROOT (
    for /d %%v in ("%VSROOT%\VC\Redist\MSVC\14.*") do (
        for /d %%c in ("%%~v\x64\Microsoft.VC*.CRT") do (
            if exist "%%~c\vcruntime140.dll" (
                echo [deploy] VC runtime: %%~c
                copy /y "%%~c\*.dll" "%TARGET_DIR%" >nul
            )
        )
    )
) else (
    echo [deploy] Visual Studio not found; skipping VC runtime copy.
)

if exist "%TARGET_DIR%vc_redist.x64.exe" del /q "%TARGET_DIR%vc_redist.x64.exe"

echo [deploy] Done: %TARGET_DIR%
exit /b 0

:usage
echo Usage: deploy_release_msvc2017.bat RELEASE_EXE
echo.
echo   Copy the exe, opencv_world*.dll and opencv_videoio_ffmpeg*_64.dll into a
echo   clean directory first, then run this script on the exe.
exit /b 2
