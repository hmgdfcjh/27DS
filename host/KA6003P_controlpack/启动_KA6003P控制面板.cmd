@echo off
rem Launch the KORAD KA6003P power-supply control panel.
rem Tries: py launcher -> pythonw on PATH -> bundled DeepSeek Harness runtime.
setlocal
set "APP=%~dp0KA6003P_Control.py"
if not exist "%APP%" goto noapp
where py >nul 2>nul
if not errorlevel 1 goto usepy
where pythonw >nul 2>nul
if not errorlevel 1 goto usecopy
set "DSH=%LOCALAPPDATA%\Programs\DeepSeek Harness\resources\runtime\primary-runtime\dependencies\python\pythonw.exe"
if exist "%DSH%" goto usedsh
goto nopython
:usepy
start "" py -3 "%APP%"
exit /b 0
:usecopy
start "" pythonw "%APP%"
exit /b 0
:usedsh
start "" "%DSH%" "%APP%"
exit /b 0
:nopython
echo [ERROR] Python 3 not found.
echo Install Python 3 and tick "Add python.exe to PATH", then try again.
pause
exit /b 1
:noapp
echo [ERROR] KA6003P_Control.py not found next to this script.
pause
exit /b 1
