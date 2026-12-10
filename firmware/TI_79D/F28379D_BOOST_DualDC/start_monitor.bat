@echo off
where pyw.exe >nul 2>&1
if not errorlevel 1 (
    start "" pyw.exe -3 "%~dp0monitor.pyw"
    exit /b
)
start "" pythonw.exe "%~dp0monitor.pyw"
exit /b
