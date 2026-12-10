@echo off
chcp 936 >nul 2>nul
rem 启动 RIGOL DM3068 万用表控制面板（双击即开）
rem 启动顺序：优先 pyw -3（无黑窗），其次 py -3、pythonw，最后 DSH 自带 pythonw
setlocal
set "APP=%~dp0DM3068_Python_Control.py"
if not exist "%APP%" goto noapp
where pyw >nul 2>nul
if not errorlevel 1 goto usepyw
where py >nul 2>nul
if not errorlevel 1 goto usepy
where pythonw >nul 2>nul
if not errorlevel 1 goto usepythonw
set "DSH=%LOCALAPPDATA%\Programs\DeepSeek Harness\resources\runtime\primary-runtime\dependencies\python\pythonw.exe"
if exist "%DSH%" goto usedsh
goto nopython
:usepyw
start "" pyw -3 "%APP%"
exit /b 0
:usepy
start "" py -3 "%APP%"
exit /b 0
:usepythonw
start "" pythonw "%APP%"
exit /b 0
:usedsh
start "" "%DSH%" "%APP%"
exit /b 0
:nopython
echo [错误] 未找到 Python 3。
echo 请安装 Python 3.10 或更新版本（安装时勾选 Add python.exe to PATH），
echo 或使用 DeepSeek Harness 自带的 pythonw.exe 手动运行本目录的 .py 文件。
pause
exit /b 1
:noapp
echo [错误] 找不到 DM3068_Python_Control.py，它必须和本启动器在同一目录。
pause
exit /b 1
