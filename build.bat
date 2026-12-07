@echo off
rem One-click Windows build: put ddragonu.zip (MAME 'ddragonu' set) in the roms folder, then double-click this file.
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1"
if errorlevel 1 (
    echo.
    echo Build failed - see the message above.
) else (
    echo.
    echo Done. Double-click DoubleDragon4K.exe to play.
)
echo.
pause
