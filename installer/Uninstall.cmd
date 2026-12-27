@echo off
setlocal
title Volume Plus
if not exist "%~dp0installer\install.ps1" (
    echo Unpack the whole zip first, then start this again.
    pause
    exit /b 1
)
set "PSModulePath="
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0installer\install.ps1" -Uninstall %*
set "RESULT=%ERRORLEVEL%"
echo.
pause
exit /b %RESULT%
