@echo off
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "%~dp0SendChat.ps1"
pause
