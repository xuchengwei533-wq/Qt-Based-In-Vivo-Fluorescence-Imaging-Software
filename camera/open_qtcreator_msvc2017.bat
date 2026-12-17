@echo off
rem Opens the project in Qt Creator. Qt Creator and the .pro are located
rem dynamically; no hard-coded Qt 5.14.2 path.
rem Set QTCREATOR=<full path to qtcreator.exe> to override the search.
setlocal EnableExtensions

set "QTC="
if defined QTCREATOR if exist "%QTCREATOR%" set "QTC=%QTCREATOR%"
if not defined QTC if exist "D:\Qt\Tools\QtCreator\bin\qtcreator.exe" set "QTC=D:\Qt\Tools\QtCreator\bin\qtcreator.exe"
if not defined QTC if exist "C:\Qt\Tools\QtCreator\bin\qtcreator.exe" set "QTC=C:\Qt\Tools\QtCreator\bin\qtcreator.exe"
if not defined QTC if exist "%ProgramFiles%\Qt\Tools\QtCreator\bin\qtcreator.exe" set "QTC=%ProgramFiles%\Qt\Tools\QtCreator\bin\qtcreator.exe"
if not defined QTC if exist "%ProgramFiles(x86)%\Qt\Tools\QtCreator\bin\qtcreator.exe" set "QTC=%ProgramFiles(x86)%\Qt\Tools\QtCreator\bin\qtcreator.exe"

if not defined QTC (
    echo [open_qtcreator] qtcreator.exe not found.
    echo   Set the QTCREATOR environment variable to its full path and retry.
    exit /b 1
)

echo [open_qtcreator] %QTC%
start "" "%QTC%" "%~dp0InGaAs_Cam\InGaAs_Cam.pro"
exit /b 0
