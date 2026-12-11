@echo off
setlocal
if exist "%~dp0.venv\Scripts\pythonw.exe" (
    start "" "%~dp0.venv\Scripts\pythonw.exe" "%~dp0DM40A_Control.pyw"
    exit /b
)
where pyw.exe >nul 2>&1
if not errorlevel 1 (
    start "" pyw.exe -3 "%~dp0DM40A_Control.pyw"
    exit /b
)
start "" pythonw.exe "%~dp0DM40A_Control.pyw"
exit /b
