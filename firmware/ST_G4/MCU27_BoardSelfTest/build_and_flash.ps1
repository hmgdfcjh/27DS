param(
    [switch]$SkipBuild,
    [switch]$SkipFlash,
    [string]$ComPort = "COM4",
    [int]$ReadSeconds = 5
)

$ErrorActionPreference = "Stop"
$ProjDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$BuildDir = Join-Path $ProjDir "build"
$ElfPath = Join-Path $BuildDir "MCU27_BoardSelfTest.elf"
$OpenOcdScripts = "C:\Users\hmg\AppData\Local\stm32cube\bundles\openocd-gdbserver\0.12.1+st.2\scripts"

if (-not $SkipBuild) {
    Write-Host "=== [1/3] Configure & Build (CMake + Ninja + arm-none-eabi-gcc) ===" -ForegroundColor Cyan
    cmake -S $ProjDir -B $BuildDir -G Ninja
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
    cmake --build $BuildDir
    if ($LASTEXITCODE -ne 0) { throw "Build failed" }
}

if (-not $SkipFlash) {
    Write-Host "=== [2/3] Flash & Verify via Wireless CMSIS-DAP ===" -ForegroundColor Cyan
    $ElfFwd = $ElfPath -replace '\\', '/'
    openocd -s $OpenOcdScripts `
        -f interface/cmsis-dap.cfg `
        -c "transport select swd" `
        -c "adapter speed 2000" `
        -f target/stm32g4x.cfg `
        -c "program $ElfFwd verify reset exit"
    if ($LASTEXITCODE -ne 0) { throw "OpenOCD flash/verify failed" }
}

if ($ReadSeconds -gt 0) {
    Write-Host "=== [3/3] Listen on $ComPort (115200 8N1) for ${ReadSeconds}s ===" -ForegroundColor Cyan
    $port = New-Object System.IO.Ports.SerialPort $ComPort, 115200, None, 8, One
    $port.ReadTimeout = 500
    $port.Open()
    try {
        $deadline = (Get-Date).AddSeconds($ReadSeconds)
        while ((Get-Date) -lt $deadline) {
            try {
                $line = $port.ReadLine()
                Write-Host $line
            } catch [System.TimeoutException] {
            }
        }
    } finally {
        $port.Close()
    }
}
