@echo off

set "DEST=C:\Users\color\AppData\Local\Programs\Huabang-ImageViewer"

if not exist "%DEST%" mkdir "%DEST%"

echo Copying "%~dp0x64\Release\huabang-imageviewer.exe"...
copy /Y "%~dp0x64\Release\huabang-imageviewer.exe" "%DEST%\"

echo Copying "%~dp0x64\Release\HuabangThumbnailProvider.dll"...
copy /Y "%~dp0x64\Release\HuabangThumbnailProvider.dll" "%DEST%\"

pause