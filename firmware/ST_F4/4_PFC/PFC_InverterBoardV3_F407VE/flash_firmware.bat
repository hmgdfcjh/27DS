@echo off
setlocal EnableExtensions
title STM32F407 PFC Firmware Flash - STM32CubeProgrammer
cd /d "%~dp0"

set "PROBE_ID=066AFF495178784967154106"
set "HEX_FILE=%~dp0MDK-ARM\single_invert\single_invert.hex"
set "PROGRAMMER=C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe"

echo.
echo [1/4] Checking STM32CubeProgrammer and firmware...
if not exist "%PROGRAMMER%" (
    echo ERROR: STM32CubeProgrammer CLI was not found:
    echo %PROGRAMMER%
    goto :failed
)
if not exist "%HEX_FILE%" (
    echo ERROR: Firmware HEX was not found:
    echo %HEX_FILE%
    goto :failed
)

echo [2/4] Checking ST-LINK %PROBE_ID%...
"%PROGRAMMER%" -l st-link | findstr /C:"%PROBE_ID%" >nul
if errorlevel 1 (
    echo ERROR: The specified ST-LINK is not connected.
    goto :failed
)

echo [3/4] Programming and verifying firmware...
"%PROGRAMMER%" ^
    -c port=SWD sn=%PROBE_ID% freq=100 mode=UR reset=HWrst ^
    -w "%HEX_FILE%" -v
if errorlevel 1 (
    echo ERROR: Flash programming or verification failed.
    goto :failed
)

echo [4/4] Resetting MCU...
"%PROGRAMMER%" ^
    -c port=SWD sn=%PROBE_ID% freq=100 mode=UR reset=HWrst ^
    -rst
if errorlevel 1 (
    echo ERROR: MCU reset failed.
    goto :failed
)

echo.
echo SUCCESS: Firmware programmed and verified with STM32CubeProgrammer.
echo.
pause
exit /b 0

:failed
echo.
echo FAILED: Please check the message above.
echo.
pause
exit /b 1
