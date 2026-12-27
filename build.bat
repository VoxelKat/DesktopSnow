@echo off
setlocal
cd /d "%~dp0"
if not defined CI taskkill /im Snow.exe /f >nul 2>&1

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSDIR="
if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"

if defined VSDIR (
  call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
  rc /nologo /fo app.res app.rc
  if errorlevel 1 goto fail
  cl /nologo /utf-8 /std:c++17 /O2 /EHsc /MT main.cpp app.res /Fe:Snow.exe /link /SUBSYSTEM:WINDOWS
  if errorlevel 1 goto fail
  del main.obj
  cl /nologo /utf-8 /std:c++17 /O2 /EHsc /MT setup.cpp app.res /Fe:SnowSetup.exe /link /SUBSYSTEM:WINDOWS
  if errorlevel 1 goto fail
  del setup.obj app.res
  goto ok
)

where g++ >nul 2>&1
if errorlevel 1 (
  echo Compiler not found. See README.md
  goto fail
)
windres app.rc -O coff -o app.res
if errorlevel 1 goto fail
g++ -std=c++17 -O2 -municode -mwindows -static main.cpp app.res -o Snow.exe -ld2d1 -ld3d11 -ldxgi -ldcomp -lwinhttp -ldwmapi -lole32 -loleaut32 -lcomctl32 -lshlwapi -luxtheme -lgdiplus -lshell32 -lgdi32 -ladvapi32 -luuid -ldxguid -lbcrypt -lcomdlg32
if errorlevel 1 goto fail
g++ -std=c++17 -O2 -municode -mwindows -static setup.cpp app.res -o SnowSetup.exe -lwinhttp -lshell32 -lole32 -ladvapi32 -lgdiplus -ldwmapi -lgdi32 -luuid
if errorlevel 1 goto fail

:ok
echo OK: Snow.exe
if not defined CI start "" Snow.exe
exit /b 0

:fail
echo BUILD FAILED
if not defined CI pause
exit /b 1
