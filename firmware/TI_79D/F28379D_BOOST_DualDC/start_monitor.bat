@echo off
where py >nul 2>&1
if errorlevel 1 (
    python "%~dp0monitor.pyw"
) else (
    py -3 "%~dp0monitor.pyw"
)
if errorlevel 1 pause
