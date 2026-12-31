@echo off
rem Baut den Kasse-Simulator: die unveraenderte Firmware der Kasse
rem (src\kasse\main.cpp) mit Ersatz fuer Arduino/WebServer/WiFi (test\sim\arduino).
rem Aufruf aus PowerShell oder cmd, egal aus welchem Ordner:
rem     .\test\sim\build-sim.bat
rem Ergebnis: .pio\kasse-sim\kasse-sim.exe  (Start: kasse-sim.exe [port], Standard 8080)
setlocal enabledelayedexpansion

set "ROOT=%~dp0..\.."
set "OUT=%ROOT%\.pio\kasse-sim"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"

where cl >nul 2>nul && goto build
if not exist "%VSWHERE%" goto novs
set "VCVARS="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -all -sort -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
    if not defined VCVARS if exist "%%i\VC\Auxiliary\Build\vcvarsall.bat" set "VCVARS=%%i\VC\Auxiliary\Build\vcvarsall.bat"
)
if not defined VCVARS goto novs
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
call "!VCVARS!" x64 >nul
where cl >nul 2>nul || goto novs

:build
if not exist "%OUT%" mkdir "%OUT%"
pushd "%ROOT%"
cl /nologo /std:c++17 /utf-8 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /Itest\sim\arduino /Iinclude /Ilib\ParkCore\src ^
   src\kasse\main.cpp test\sim\SimServer.cpp lib\ParkCore\src\*.cpp /Fo"%OUT%\\" /Fe"%OUT%\kasse-sim.exe"
set "RESULT=%errorlevel%"
popd
if not "%RESULT%"=="0" (
    echo Build fehlgeschlagen.
    exit /b 1
)
echo Kasse-Simulator: %OUT%\kasse-sim.exe
exit /b 0

:novs
echo Kein C++-Compiler gefunden. Bitte "Visual Studio Build Tools" mit der
echo Arbeitsauslastung "Desktopentwicklung mit C++" installieren.
exit /b 1
