param(
    [string]$PsuPort = 'COM11',
    [string]$McuPort = 'COM9',
    [string]$OutputCsv = (Join-Path $PSScriptRoot 'dc_calibration_0_60.csv'),
    [int[]]$Setpoints = (0..60),
    [int]$SettleMs = 220
)

$ErrorActionPreference = 'Stop'
$culture = [System.Globalization.CultureInfo]::InvariantCulture
$rows = [System.Collections.Generic.List[object]]::new()
$psu = [System.IO.Ports.SerialPort]::new(
    $PsuPort, 9600, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One
)
$mcu = [System.IO.Ports.SerialPort]::new(
    $McuPort, 115200, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One
)

foreach ($port in @($psu, $mcu)) {
    $port.Handshake = [System.IO.Ports.Handshake]::None
    $port.ReadTimeout = 800
    $port.WriteTimeout = 800
}

function Send-PsuCommand([string]$Command, [int]$DelayMs = 80) {
    $psu.Write($Command)
    Start-Sleep -Milliseconds $DelayMs
}

function Read-PsuText([string]$Command, [int]$TimeoutMs = 600) {
    $psu.DiscardInBuffer()
    $psu.Write($Command)
    $timer = [System.Diagnostics.Stopwatch]::StartNew()
    $idleMs = 0
    $text = ''
    while ($timer.ElapsedMilliseconds -lt $TimeoutMs) {
        Start-Sleep -Milliseconds 20
        $chunk = $psu.ReadExisting()
        if ($chunk.Length -gt 0) {
            $text += $chunk
            $idleMs = 0
        }
        elseif ($text.Length -gt 0) {
            $idleMs += 20
            if ($idleMs -ge 60) {
                break
            }
        }
    }
    if ($text.Length -eq 0) {
        throw "No response from $PsuPort for command $Command"
    }
    return $text.Trim()
}

function Read-PsuNumber([string]$Command) {
    $text = Read-PsuText $Command
    return [double]::Parse($text, $culture)
}

function Read-PsuStatus {
    $psu.DiscardInBuffer()
    $psu.Write('STATUS?')
    $timer = [System.Diagnostics.Stopwatch]::StartNew()
    while (($psu.BytesToRead -lt 1) -and ($timer.ElapsedMilliseconds -lt 600)) {
        Start-Sleep -Milliseconds 20
    }
    if ($psu.BytesToRead -lt 1) {
        throw "No STATUS? response from $PsuPort"
    }
    $status = $psu.ReadByte()
    while ($psu.BytesToRead -gt 0) {
        [void]$psu.ReadByte()
    }
    return $status
}

function Send-McuCommand([string]$Command, [int]$DelayMs = 180) {
    $mcu.DiscardInBuffer()
    $mcu.Write("$Command`r`n")
    Start-Sleep -Milliseconds $DelayMs
    return $mcu.ReadExisting()
}

function Read-McuAdcSamples([int]$MinimumSamples = 7) {
    $mcu.DiscardInBuffer()
    $text = ''
    for ($i = 0; $i -lt 9; $i++) {
        $mcu.Write("adc`r`n")
        Start-Sleep -Milliseconds 25
    }
    Start-Sleep -Milliseconds 220
    $text += $mcu.ReadExisting()

    $attempt = 0
    $rawMatches = [regex]::Matches($text, 'CH2 raw=(\d+)')
    $voltageMatches = [regex]::Matches($text, 'calculated:.*? v3=(-?\d+(?:\.\d+)?)')
    while ((($rawMatches.Count -lt $MinimumSamples) -or
            ($voltageMatches.Count -lt $MinimumSamples)) -and ($attempt -lt 4)) {
        $mcu.Write("adc`r`n")
        Start-Sleep -Milliseconds 120
        $text += $mcu.ReadExisting()
        $rawMatches = [regex]::Matches($text, 'CH2 raw=(\d+)')
        $voltageMatches = [regex]::Matches($text, 'calculated:.*? v3=(-?\d+(?:\.\d+)?)')
        $attempt++
    }
    if (($rawMatches.Count -lt $MinimumSamples) -or
        ($voltageMatches.Count -lt $MinimumSamples)) {
        throw "Only $($rawMatches.Count) PA2 raw and $($voltageMatches.Count) calculated samples were received from $McuPort"
    }

    $rawValues = foreach ($match in $rawMatches) {
        [double]$match.Groups[1].Value
    }
    $voltageValues = foreach ($match in $voltageMatches) {
        [double]::Parse($match.Groups[1].Value, $culture)
    }
    return [pscustomobject]@{
        Raw = [double[]]$rawValues
        Voltage = [double[]]$voltageValues
    }
}

function Get-SampleStats([double[]]$Values) {
    $sorted = @($Values | Sort-Object)
    $mean = ($Values | Measure-Object -Average).Average
    $sumSquares = 0.0
    foreach ($value in $Values) {
        $sumSquares += ($value - $mean) * ($value - $mean)
    }
    $middle = [int][math]::Floor($sorted.Count / 2)
    if (($sorted.Count % 2) -eq 0) {
        $median = ($sorted[$middle - 1] + $sorted[$middle]) / 2.0
    }
    else {
        $median = $sorted[$middle]
    }
    return [pscustomobject]@{
        Count = $Values.Count
        Mean = [double]$mean
        Median = [double]$median
        StdDev = [math]::Sqrt($sumSquares / $Values.Count)
        Minimum = [double]$sorted[0]
        Maximum = [double]$sorted[-1]
    }
}

$failure = $null
$zeroRaw = $null
try {
    $psu.Open()
    $mcu.Open()

    # Always establish a known-safe state before enabling the output.
    Send-PsuCommand 'OUT0' 120
    Send-PsuCommand 'VSET1:0.00'
    Send-PsuCommand 'ISET1:2.000'
    Send-PsuCommand 'OCP1'
    Send-PsuCommand 'OVP1' 120

    $identity = Read-PsuText '*IDN?'
    $currentSetting = Read-PsuNumber 'ISET1?'
    $offStatus = Read-PsuStatus
    if (($offStatus -band 0x40) -ne 0) {
        throw ('Supply output is unexpectedly ON before calibration (STATUS=0x{0:X2})' -f $offStatus)
    }
    if (($offStatus -band 0x20) -eq 0) {
        throw ('Supply protection is not enabled (STATUS=0x{0:X2})' -f $offStatus)
    }
    if ([math]::Abs($currentSetting - 2.0) -gt 0.001) {
        throw "Unexpected current setting: $currentSetting A"
    }

    $stopReply = Send-McuCommand 'stop'
    if ($stopReply -notmatch 'output stopped') {
        throw "MCU did not confirm stopped output: $stopReply"
    }
    $statusReply = Send-McuCommand 'status' 250
    if (($statusReply -notmatch 'output=STOP') -or ($statusReply -notmatch 'pwm=OFF')) {
        throw "MCU is not in a safe stopped state: $statusReply"
    }

    Write-Host "PSU: $identity"
    Write-Host ('Preflight STATUS=0x{0:X2}, MCU output STOP/PWM OFF' -f $offStatus)

    # Enable only after the voltage setpoint has been forced to zero.
    Send-PsuCommand 'OUT1' 250
    $onStatus = Read-PsuStatus
    if (($onStatus -band 0x40) -eq 0) {
        throw ('Supply did not enter output-on state at 0 V (STATUS=0x{0:X2})' -f $onStatus)
    }

    foreach ($setpoint in $Setpoints) {
        if (($setpoint -lt 0) -or ($setpoint -gt 60)) {
            throw "Setpoint $setpoint is outside the validated 0..60 V range"
        }
        $command = 'VSET1:{0:F2}' -f $setpoint
        Send-PsuCommand $command $SettleMs
        $actualVoltage = Read-PsuNumber 'VOUT1?'
        $actualCurrent = Read-PsuNumber 'IOUT1?'
        $status = Read-PsuStatus

        if (($status -band 0x40) -eq 0) {
            throw ('Supply output tripped at {0} V (STATUS=0x{1:X2})' -f $setpoint, $status)
        }
        if (($status -band 0x20) -eq 0) {
            throw ('Protection disabled at {0} V (STATUS=0x{1:X2})' -f $setpoint, $status)
        }
        if ($actualCurrent -gt 0.200) {
            throw ('Unexpected load current {0:F3} A at {1} V' -f $actualCurrent, $setpoint)
        }
        if ([math]::Abs($actualVoltage - $setpoint) -gt 0.35) {
            throw ('Supply voltage mismatch at setpoint {0} V: measured {1:F3} V' -f $setpoint, $actualVoltage)
        }

        $adcBatch = Read-McuAdcSamples
        $stats = Get-SampleStats $adcBatch.Raw
        $voltageStats = Get-SampleStats $adcBatch.Voltage
        if (($setpoint -eq 0) -and ($null -eq $zeroRaw)) {
            $zeroRaw = $stats.Median
        }
        if (($setpoint -ge 3) -and (($stats.Median - $zeroRaw) -lt 20)) {
            throw ('PA2 does not follow the supply: zero raw={0:F1}, raw at {1} V={2:F1}' -f $zeroRaw, $setpoint, $stats.Median)
        }
        if ($stats.Maximum -ge 4070) {
            throw ('PA2 is near ADC saturation at {0} V: raw max={1:F0}' -f $setpoint, $stats.Maximum)
        }

        $pinVoltage = $stats.Median * 3.3 / 4095.0
        $oldFormulaVoltage = ($pinVoltage - 0.010) * 2.0 / 1.17 * 13.7
        $rows.Add([pscustomobject]@{
            set_voltage_v = $setpoint
            actual_voltage_v = [math]::Round($actualVoltage, 4)
            actual_current_a = [math]::Round($actualCurrent, 4)
            psu_status_hex = ('0x{0:X2}' -f $status)
            adc_sample_count = $stats.Count
            adc_raw_mean = [math]::Round($stats.Mean, 4)
            adc_raw_median = [math]::Round($stats.Median, 4)
            adc_raw_stddev = [math]::Round($stats.StdDev, 4)
            adc_raw_min = [math]::Round($stats.Minimum, 1)
            adc_raw_max = [math]::Round($stats.Maximum, 1)
            adc_pin_voltage_v = [math]::Round($pinVoltage, 6)
            old_formula_voltage_v = [math]::Round($oldFormulaVoltage, 4)
            firmware_voltage_mean_v = [math]::Round($voltageStats.Mean, 4)
            firmware_voltage_median_v = [math]::Round($voltageStats.Median, 4)
            firmware_voltage_stddev_v = [math]::Round($voltageStats.StdDev, 4)
            firmware_error_v = [math]::Round($voltageStats.Median - $actualVoltage, 4)
        })

        if (($setpoint % 5) -eq 0) {
            Write-Host ('CAL {0,2} V: actual={1,5:F2} V current={2:F3} A raw={3,7:F2}' -f
                $setpoint, $actualVoltage, $actualCurrent, $stats.Median)
        }
    }
}
catch {
    $failure = $_
}
finally {
    if ($psu.IsOpen) {
        try {
            $psu.Write('OUT0')
            Start-Sleep -Milliseconds 180
        }
        catch {
            Write-Warning "Failed to send OUT0 during cleanup: $($_.Exception.Message)"
        }
        $psu.Close()
    }
    if ($mcu.IsOpen) {
        $mcu.Close()
    }
    if ($rows.Count -gt 0) {
        $rows | Export-Csv -LiteralPath $OutputCsv -NoTypeInformation -Encoding UTF8
        Write-Host "Saved $($rows.Count) calibration points to $OutputCsv"
    }
}

if ($null -ne $failure) {
    throw $failure
}

Write-Host 'CALIBRATION_COMPLETE_OUTPUT_OFF'
