@echo off
rem Double-click to install PVRBetterOverlay. Windows asks for administrator rights (Pimax's folder is protected).
powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process powershell -Verb RunAs -ArgumentList '-NoProfile -ExecutionPolicy Bypass -File \"%~dp0install.ps1\" -Pause'"
