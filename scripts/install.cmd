@echo off
rem Double-click to install PVRBetterOverlay. Windows asks for administrator rights (Pimax's folder is protected).
rem The app folder is resolved here, before elevation, so it belongs to the signed-in user (the overlay updates itself there).
powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process powershell -Verb RunAs -ArgumentList '-NoProfile -ExecutionPolicy Bypass -File \"%~dp0install.ps1\" -AppDir \"%LOCALAPPDATA%\PVRBetterOverlay\app\" -Pause'"
