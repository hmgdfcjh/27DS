<#
.SYNOPSIS
  同步读取 RIGOL DM3068 (192.168.66.84:5555) 六位半交流真有效值 + LAUNCHXL-F28379D (COM18) 16-bit 差分采样
#>
param(
    [string]$DmHost = '192.168.66.84',
    [int]$DmPort = 5555,
    [string]$DspPort = 'COM18',
    [int]$Windows = 8,
    [switch]$ResetCsv,
    [string]$CsvPath = (Join-Path $PSScriptRoot 'ac_cal_dm3068.csv')
)

$ErrorActionPreference = 'Stop'
if ($ResetCsv -and (Test-Path $CsvPath)) { Remove-Item $CsvPath -Force }

function Query-DM3068([System.IO.StreamWriter]$w, [System.IO.StreamReader]$r, [string]$cmd) {
    $w.WriteLine($cmd)
    $w.Flush()
    return $r.ReadLine().Trim()
}

$tcp = New-Object System.Net.Sockets.TcpClient
$tcp.ReceiveTimeout = 5000; $tcp.SendTimeout = 3000
$dsp = New-Object System.IO.Ports.SerialPort $DspPort,115200,None,8,one
$dsp.ReadTimeout = 1500

try {
    $tcp.Connect($DmHost, $DmPort)
    $stream = $tcp.GetStream()
    $sw = New-Object System.IO.StreamWriter($stream)
    $sr = New-Object System.IO.StreamReader($stream)

    $dsp.Open(); Start-Sleep -Milliseconds 180
    $dsp.DiscardInBuffer(); $dsp.Write('A'); Start-Sleep -Milliseconds 150
    if ($dsp.ReadExisting() -match 'AUTO=ON') { $dsp.Write('A'); Start-Sleep -Milliseconds 150; $null = $dsp.ReadExisting() }

    # 读取 DM3068 前测一次
    $dm1 = [double](Query-DM3068 $sw $sr ':MEAS:VOLT:AC?')

    $vAc = @(); $vPos = @(); $vMean = @(); $vMin = @(); $vMax = @(); $fArr = @(); $vCal = @()
    for ($k=0; $k -lt $Windows; $k++) {
        Start-Sleep -Milliseconds 115
        $dsp.DiscardInBuffer(); $dsp.Write('R'); Start-Sleep -Milliseconds 90
        $line = $dsp.ReadExisting().Trim()
        $m = [regex]::Match($line, 'ACV=([-\d.]+),ACI=([-\d.]+),ACVrmsAC_mV=([-\d.]+),ACVrmsPOS_mV=([-\d.]+),ACVmean_mV=([-\d.]+),ACVmin_mV=([-\d.]+),ACVmax_mV=([-\d.]+),ACIrms_mV=([-\d.]+),F=([-\d.]+)')
        if ($m.Success) {
            $vCal  += [double]$m.Groups[1].Value
            $vAc   += [double]$m.Groups[3].Value
            $vPos  += [double]$m.Groups[4].Value
            $vMean += [double]$m.Groups[5].Value
            $vMin  += [double]$m.Groups[6].Value
            $vMax  += [double]$m.Groups[7].Value
            $fArr  += [double]$m.Groups[9].Value
        }
    }
    if ($vPos.Count -eq 0) { throw "No SNAP received from F28379D" }

    # 读取 DM3068 后测一次, 前后两次取均值抵消市电微小波动
    $dm2 = [double](Query-DM3068 $sw $sr ':MEAS:VOLT:AC?')
    $dmAvg = 0.5 * ($dm1 + $dm2)
    $dmDrift = [math]::Abs($dm2 - $dm1)

    $row = [pscustomobject]@{
        DM3068_Vrms   = [math]::Round($dmAvg, 5)
        DM_Drift_V    = [math]::Round($dmDrift, 5)
        ACVrmsPOS_mV  = [math]::Round(($vPos  | Measure-Object -Average).Average, 4)
        ACVrmsAC_mV   = [math]::Round(($vAc   | Measure-Object -Average).Average, 4)
        ACVmean_mV    = [math]::Round(($vMean | Measure-Object -Average).Average, 3)
        ACVmin_mV     = [math]::Round(($vMin  | Measure-Object -Average).Average, 2)
        ACVmax_mV     = [math]::Round(($vMax  | Measure-Object -Average).Average, 2)
        Freq_Hz       = [math]::Round(($fArr  | Measure-Object -Average).Average, 2)
        Cur_F28379D_V = [math]::Round(($vCal  | Measure-Object -Average).Average, 3)
    }
    $row | Export-Csv -Path $CsvPath -Append -NoTypeInformation -Encoding UTF8
    $cnt = (Import-Csv $CsvPath).Count
    Write-Output "=== Recorded Point #$cnt (DM3068 before=$([math]::Round($dm1,4))V, after=$([math]::Round($dm2,4))V) ==="
    $row | Format-Table -AutoSize
}
finally {
    if ($dsp.IsOpen) { try { $dsp.Write('A') } catch {}; $dsp.Close() }
    if ($tcp.Connected) { $tcp.Close() }
}
