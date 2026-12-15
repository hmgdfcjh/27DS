param(
    [switch]$SkipBuild,
    [switch]$SkipFlash,
    [string]$AdapterSerial = "8f79d186",
    [string]$ComPort = "COM4",
    [int]$ReadFrames = 8
)

$ErrorActionPreference = "Stop"
$ProjDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$BuildDir = Join-Path $ProjDir "build"
$ElfPath = Join-Path $BuildDir "MCU27_BUCK_DualDC.elf"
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
    $ocdArgs = @("-s", $OpenOcdScripts, "-f", "interface/cmsis-dap.cfg")
    if ($AdapterSerial) {
        $ocdArgs += @("-c", "adapter serial $AdapterSerial")
    }
    $ocdArgs += @(
        "-c", "transport select swd",
        "-c", "adapter speed 2000",
        "-f", "target/stm32g4x.cfg",
        "-c", "init; reset halt; program $ElfFwd verify; reset run; shutdown"
    )
    & openocd @ocdArgs
    if ($LASTEXITCODE -ne 0) { throw "OpenOCD flash/verify failed" }
}

if ($ReadFrames -gt 0) {
    Write-Host "=== [3/3] Verify $ReadFrames BUCKCL5 Frames on $ComPort (115200 8N1, Read-Only) ===" -ForegroundColor Cyan
    $port = New-Object System.IO.Ports.SerialPort $ComPort, 115200, None, 8, One
    $port.ReadTimeout = 1000
    $port.RtsEnable = $false
    $port.DtrEnable = $false
    $port.Open()
    $count = 0
    try {
        $deadline = (Get-Date).AddSeconds(6)
        while ($count -lt $ReadFrames -and (Get-Date) -lt $deadline) {
            try {
                $line = $port.ReadLine().Trim()
                if ($line.StartsWith("BUCKCL5,")) {
                    $count++
                    Write-Host "[$count/$ReadFrames] $line"
                }
            } catch [System.TimeoutException] {
            }
        }
    } finally {
        $port.Close()
    }
    if ($count -lt $ReadFrames) {
        Write-Warning "Only captured $count/$ReadFrames BUCKCL5 frames on $ComPort."
    }
}
