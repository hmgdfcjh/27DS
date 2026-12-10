@echo off
setlocal
cd /d "%~dp0"

where pyw >nul 2>nul
if %errorlevel%==0 (
    start "" pyw -3 "%~dp0DHO804_Screenshot.py"
    exit /b 0
)

where pythonw >nul 2>nul
if %errorlevel%==0 (
    start "" pythonw "%~dp0DHO804_Screenshot.py"
    exit /b 0
)

where py >nul 2>nul
if %errorlevel%==0 (
    py -3 "%~dp0DHO804_Screenshot.py"
    exit /b %errorlevel%
)

where python >nul 2>nul
if %errorlevel%==0 (
    python "%~dp0DHO804_Screenshot.py"
    exit /b %errorlevel%
)

echo Python 3 was not found.
echo Please install Python 3.10 or newer, then try again.
pause
exit /b 1
