@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\diagnose_startup.ps1" %*
set "diagnosticExit=%errorlevel%"
pause
exit /b %diagnosticExit%
