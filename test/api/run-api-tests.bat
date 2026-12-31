@echo off
rem Black-Box-Tests der Kasse ueber HTTP (pytest + requests).
rem Aufruf aus PowerShell oder cmd, egal aus welchem Ordner:
rem     .\test\api\run-api-tests.bat                 gegen den Kasse-Simulator
rem     set KASSE_URL=http://192.168.42.1 ^& .\test\api\run-api-tests.bat   gegen den echten Pico 1
rem Weitere Argumente gehen an pytest, z. B.  -k st17
setlocal

set "ROOT=%~dp0..\.."
set "VENV=%ROOT%\.pio\api-venv"

if not defined KASSE_URL (
    call "%ROOT%\test\sim\build-sim.bat" >nul || exit /b 1
)
if not exist "%VENV%\Scripts\python.exe" (
    python -m venv "%VENV%" || exit /b 1
    "%VENV%\Scripts\python.exe" -m pip install -q -r "%~dp0requirements.txt" || exit /b 1
)
pushd "%~dp0"
"%VENV%\Scripts\python.exe" -m pytest %*
set "RESULT=%errorlevel%"
popd
exit /b %RESULT%
