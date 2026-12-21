@echo off
rem Double-click to install PVRBetterOverlay. Windows asks for administrator rights (Pimax's folder is protected).
rem The app and data folders are resolved here, before elevation, so they belong to the signed-in user (the overlay updates
rem itself there, and its settings say whether the repair task may run).
powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process powershell -Verb RunAs -ArgumentList '-NoProfile -ExecutionPolicy Bypass -File \"%~dp0install.ps1\" -AppDir \"%LOCALAPPDATA%\PVRBetterOverlay\app\" -DataDir \"%LOCALAPPDATA%\PVRBetterOverlay\" -Pause'"
