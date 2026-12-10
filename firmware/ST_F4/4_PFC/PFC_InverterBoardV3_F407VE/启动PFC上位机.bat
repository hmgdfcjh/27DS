@echo off
setlocal
chcp 65001 >nul
cd /d "%~dp0"

set "GUI_SCRIPT=%~dp0PFC_GUI.pyw"
set "REQUIREMENTS=%~dp0Tools\PFC_Monitor\requirements.txt"

if not exist "%GUI_SCRIPT%" (
    echo [错误] 找不到GUI程序：
    echo %GUI_SCRIPT%
    pause
    exit /b 1
)

where py >nul 2>nul
if not errorlevel 1 (
    py -3 -c "import serial, tkinter" >nul 2>nul
    if errorlevel 1 (
        echo 正在安装GUI所需的Python依赖...
        py -3 -m pip install -r "%REQUIREMENTS%"
        if errorlevel 1 (
            echo [错误] Python依赖安装失败。
            pause
            exit /b 1
        )
    )
    start "" pyw -3 "%GUI_SCRIPT%"
    exit /b 0
)

where python >nul 2>nul
if errorlevel 1 (
    echo [错误] 未检测到Python 3，请先安装Python 3并勾选Add Python to PATH。
    pause
    exit /b 1
)

python -c "import serial, tkinter" >nul 2>nul
if errorlevel 1 (
    echo 正在安装GUI所需的Python依赖...
    python -m pip install -r "%REQUIREMENTS%"
    if errorlevel 1 (
        echo [错误] Python依赖安装失败。
        pause
        exit /b 1
    )
)

where pythonw >nul 2>nul
if not errorlevel 1 (
    start "" pythonw "%GUI_SCRIPT%"
) else (
    start "" python "%GUI_SCRIPT%"
)

exit /b 0
