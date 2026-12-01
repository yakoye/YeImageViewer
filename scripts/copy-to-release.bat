@echo off
rem ============================================================================
rem  Huabang ImageViewer - switch this folder to the newest archived build.
rem  Lives in  C:\Users\color\Downloads\yakoye-release\Huabang-ImageViewer  on the
rem  machine where you test (192.168.7.100). The build machine writes every
rem  archived build into this same folder tree, then updates LATEST.txt.
rem
rem    double-click             -> newest build (from LATEST.txt)
rem    drag a build folder/zip  -> that build
rem    copy-to-release.bat v1.39.1\v1.39.1_d0b606d_20261129-1149
rem
rem  What it does: 1. closes Huabang ImageViewer   2. unpacks the portable zip of
rem  that build into this folder (exe, DLLs, notes)   3. starts it again.
rem  Kept as they are: huabang-imageviewer.db (settings, rotation records) and
rem  huabang-imageviewer.color-picker.ini. Written by archive-release.ps1; edits
rem  here are overwritten - change scripts\copy-to-release.bat in the repo.
rem ============================================================================
setlocal EnableExtensions

set "EXE=huabang-imageviewer.exe"
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"

set "SRC=%~1"
if not defined SRC if exist "%ROOT%\LATEST.txt" set /p SRC=<"%ROOT%\LATEST.txt"
if not defined SRC (
  echo LATEST.txt not found in %ROOT%
  echo Has a build been archived yet? You can also drag a build folder onto this file.
  pause
  exit /b 1
)

rem --- SRC can be a zip, a build folder, or a build folder relative to ROOT ---
set "ZIP="
if /i "%SRC:~-4%"==".zip" set "ZIP=%SRC%"
set "DIR=%SRC%"
if not defined ZIP if not exist "%DIR%\BUILDINFO.txt" set "DIR=%ROOT%\%SRC%"
if not defined ZIP for %%z in ("%DIR%\Huabang-ImageViewer-*-portable.zip") do set "ZIP=%%~fz"
if not defined ZIP (
  echo No portable zip found in:
  echo   %DIR%
  pause
  exit /b 1
)
if not exist "%ZIP%" (
  echo Not found: %ZIP%
  pause
  exit /b 1
)

rem --- 1. close Huabang ImageViewer (asks first, then waits up to 10 s) ---
tasklist /FI "IMAGENAME eq %EXE%" 2>nul | find /i "%EXE%" >nul
if errorlevel 1 goto unpack
echo Closing Huabang ImageViewer ...
taskkill /IM "%EXE%" >nul 2>&1
set /a WAITED=0
:wait
tasklist /FI "IMAGENAME eq %EXE%" 2>nul | find /i "%EXE%" >nul
if errorlevel 1 goto unpack
if %WAITED% geq 10 goto force
timeout /t 1 /nobreak >nul
set /a WAITED+=1
goto wait
:force
taskkill /F /IM "%EXE%" >nul 2>&1
timeout /t 1 /nobreak >nul

rem --- 2. unpack to a temp folder, then copy over (user data excluded) ---
:unpack
set "TMPDIR=%TEMP%\HuabangImageViewer-update-%RANDOM%%RANDOM%"
mkdir "%TMPDIR%" >nul 2>&1
tar -xf "%ZIP%" -C "%TMPDIR%"
if errorlevel 1 (
  echo Could not unpack %ZIP%
  rmdir /s /q "%TMPDIR%" >nul 2>&1
  pause
  exit /b 1
)
if not exist "%TMPDIR%\%EXE%" (
  echo The zip has no %EXE% at its root: %ZIP%
  rmdir /s /q "%TMPDIR%" >nul 2>&1
  pause
  exit /b 1
)

rem Explorer keeps the thumbnail DLL loaded when thumbnails are registered from
rem this folder. A loaded DLL cannot be overwritten but can be renamed, so move
rem the old one aside first; the leftover .old file is removed next time.
del /q "%ROOT%\*.dll.old*" >nul 2>&1
for %%d in ("%ROOT%\*.dll") do ren "%%~fd" "%%~nxd.old%RANDOM%" >nul 2>&1

robocopy "%TMPDIR%" "%ROOT%" /E /XF huabang-imageviewer.db *.ini /R:2 /W:1 /NFL /NDL /NJH /NJS /NP >nul
set "RC=%ERRORLEVEL%"
rmdir /s /q "%TMPDIR%" >nul 2>&1
if %RC% geq 8 (
  echo Copy failed ^(robocopy %RC%^). Old DLLs are kept as *.dll.old* in %ROOT%
  pause
  exit /b 1
)
del /q "%ROOT%\*.dll.old*" >nul 2>&1

echo Now running:
type "%ROOT%\BUILDINFO.txt"
echo   from %ZIP%

rem --- 3. start it (HUABANG_NO_START=1 skips this; used by the repo's self-test) ---
if defined HUABANG_NO_START goto done
start "" "%ROOT%\%EXE%"
timeout /t 2 >nul
:done
endlocal
