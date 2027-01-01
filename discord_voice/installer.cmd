@echo off
rem Double-clique ici, Discord ferme. Pour remettre comme avant : installer.cmd -Retirer
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0installer.ps1" %*
set code=%errorlevel%
echo.
pause
exit /b %code%
