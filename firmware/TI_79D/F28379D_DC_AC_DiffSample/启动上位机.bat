@echo off
chcp 65001 >nul
cd /d "%~dp0"

set "PYW="
for %%P in (
    "%LOCALAPPDATA%\Programs\Python\Python312\pythonw.exe"
    "%LOCALAPPDATA%\Programs\Python\Python311\pythonw.exe"
    "%LOCALAPPDATA%\Programs\Python\Python310\pythonw.exe"
) do (
    if not defined PYW if exist %%P set "PYW=%%~P"
)
if not defined PYW (
    where pythonw.exe >nul 2>&1 && set "PYW=pythonw.exe"
)

if defined PYW (
    start "" "%PYW%" "%~dp0F28379D_OLED_Monitor.pyw"
) else (
    start "" python "%~dp0F28379D_OLED_Monitor.pyw"
)
