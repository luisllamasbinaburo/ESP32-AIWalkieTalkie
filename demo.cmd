@echo off
rem Double-click to start the PC bridge in demo mode: no API key, answers with two tones
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\start.ps1" -Demo
if errorlevel 1 pause
