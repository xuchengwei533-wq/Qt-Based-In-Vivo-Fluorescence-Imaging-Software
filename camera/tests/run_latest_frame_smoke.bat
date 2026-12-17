@echo off
rem Legacy entry point. Delegates to tools\build_local.ps1
rem (auto-detects Visual Studio, Qt and OpenCV).
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\tools\build_local.ps1" ^
    -Config release ^
    -Project "%~dp0latest_frame_smoke.pro" ^
    -BuildDir "%~dp0build-latest-frame-smoke" ^
    -Run
exit /b %ERRORLEVEL%
