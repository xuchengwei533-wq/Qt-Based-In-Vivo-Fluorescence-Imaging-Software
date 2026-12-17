@echo off
rem Used as the Make step inside Qt Creator: strips -j arguments (nmake has no
rem parallel option) and locates nmake / vcvars dynamically instead of
rem hard-coding a VS version and absolute paths.
setlocal EnableExtensions

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VCVARS="
if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        if not defined VCVARS if exist "%%i\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat"
    )
)

where nmake >nul 2>&1
if errorlevel 1 (
    if defined VCVARS call "%VCVARS%" >nul 2>&1
)

where nmake >nul 2>&1
if errorlevel 1 (
    echo [nmake_no_j] nmake.exe not found. Install the C++ workload of Visual Studio Build Tools.
    exit /b 9009
)

set "NMAKE_ARGS="
:parse_args
if "%~1"=="" goto run_nmake
set "ARG=%~1"
if /I "%ARG:~0,2%"=="-j" goto skip_arg
if /I "%ARG:~0,2%"=="/j" goto skip_arg
set NMAKE_ARGS=%NMAKE_ARGS% "%~1"
:skip_arg
shift
goto parse_args

:run_nmake
nmake %NMAKE_ARGS%
exit /b %ERRORLEVEL%
