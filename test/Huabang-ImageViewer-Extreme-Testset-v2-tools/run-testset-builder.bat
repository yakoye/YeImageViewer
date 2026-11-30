@echo off
setlocal
cd /d "%~dp0"

echo Huabang ImageViewer Extreme Testset v2
echo.
echo This will download standard/public test images and generate extreme PNG fixtures.
echo Output: Huabang-ImageViewer-Extreme-Testset-v2-data
echo.

powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Build-Huabang-ImageViewer-Testset.ps1"

echo.
echo Finished.
pause
