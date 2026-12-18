param(
    [switch]$SkipBuild,
    [switch]$SkipFlash,
    [ValidateNotNullOrEmpty()]
    [string]$AdapterSerial = "0673FF525554675087242453",
    [string]$ComPort,
    [int]$ReadFrames = 8
)

$ErrorActionPreference = "Stop"
$ProjDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$BuildDir = Join-Path $ProjDir "build"
$BinFile = "MCU27_Demo.bin"

if (-not $SkipBuild) {
    Write-Host "=== [1/3] Configure & Build (CMake + Ninja + arm-none-eabi-gcc) ===" -ForegroundColor Cyan
    cmake -S $ProjDir -B $BuildDir -G Ninja
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
    cmake --build $BuildDir
    if ($LASTEXITCODE -ne 0) { throw "Build failed" }
}

if (-not $SkipFlash) {
    Write-Host "=== [2/3] Check MCU-27-02, flash & verify via ST-Link ===" -ForegroundColor Cyan
    $swd = @("-c", "port=SWD", "sn=$AdapterSerial", "freq=1800")
    $probe = & STM32_Programmer_CLI @swd mode=HOTPLUG -r32 0x1FFF7590 12 -r32 0x48000C10 4 -r32 0x40016B94 4
    if ($LASTEXITCODE -ne 0) { throw "ST-Link connection failed" }
    $probe | Write-Host
    if (-not ($probe -match '0x1FFF7590\s*:\s*00470031\s+55465008\s+2030334D')) {
        throw "Expected MCU-27-02 UID. Flash cancelled."
    }
    # Require PD7 (PWM1_DIS) high and HRTIM1 outputs disabled before reset.
    $pd = $probe -match '0x48000C10\s*:'
    if (-not $pd -or $pd[0] -notmatch ':\s*([0-9a-f]{8})' -or
        ([Convert]::ToUInt32($Matches[1], 16) -band 0x80) -eq 0 -or
        -not ($probe -match '0x40016B94\s*:\s*00000000')) {
        throw "Cannot confirm PWM is disabled. Flash cancelled."
    }
    Push-Location -LiteralPath $BuildDir
    try {
        if (-not (Test-Path -LiteralPath $BinFile -PathType Leaf)) { throw "Missing $BinFile" }
        & STM32_Programmer_CLI @swd reset=SWrst -d $BinFile 0x08000000 -v -rst
        if ($LASTEXITCODE -ne 0) { throw "ST-Link flash/verify failed" }
    } finally {
        Pop-Location
    }
}

if ($ComPort -and $ReadFrames -gt 0) {
    Write-Host "=== [3/3] Verify $ReadFrames BUCKCL6 Frames on $ComPort (115200 8N1, Read-Only) ===" -ForegroundColor Cyan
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
                if ($line.StartsWith("BUCKCL6,")) {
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
        Write-Warning "Only captured $count/$ReadFrames BUCKCL6 frames on $ComPort."
    }
}
