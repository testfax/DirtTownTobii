@echo off
setlocal
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0InstallOpenTrackProfile.ps1" %*
set "DTT_PROFILE_RESULT=%ERRORLEVEL%"
echo.
pause
exit /b %DTT_PROFILE_RESULT%
