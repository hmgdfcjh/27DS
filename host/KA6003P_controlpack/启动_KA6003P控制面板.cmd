@echo off
rem Silently launch the KORAD KA6003P Precision HMI without leaving a console window.
setlocal
set "APP=%~dp0KA6003P_Control.py"
if not exist "%APP%" exit /b 1

where pyw.exe >nul 2>nul
if not errorlevel 1 (
    start "" pyw.exe -3 "%APP%" %*
    exit /b 0
)

where pythonw.exe >nul 2>nul
if not errorlevel 1 (
    start "" pythonw.exe "%APP%" %*
    exit /b 0
)

set "DSH=%LOCALAPPDATA%\Programs\DeepSeek Harness\resources\runtime\primary-runtime\dependencies\python\pythonw.exe"
if exist "%DSH%" (
    start "" "%DSH%" "%APP%" %*
    exit /b 0
)

exit /b 1
