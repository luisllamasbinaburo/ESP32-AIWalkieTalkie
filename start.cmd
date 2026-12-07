@echo off
rem Double-click to start the PC bridge with config\local.ps1
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\start.ps1" %*
if errorlevel 1 pause
