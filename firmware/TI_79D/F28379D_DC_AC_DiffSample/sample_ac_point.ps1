param(
    [Parameter(Mandatory=$true)][double]$MeterV,
    [int]$Windows = 8,
    [string]$DspPort = 'COM18',
    [string]$CsvPath = (Join-Path $PSScriptRoot 'ac_calibration_points.csv')
)
$ErrorActionPreference = 'Stop'
$dsp = New-Object System.IO.Ports.SerialPort $DspPort,115200,None,8,one
$dsp.ReadTimeout = 1500
try {
    $dsp.Open(); Start-Sleep -Milliseconds 180
    $dsp.DiscardInBuffer(); $dsp.Write('A'); Start-Sleep -Milliseconds 150
    if ($dsp.ReadExisting() -match 'AUTO=ON') { $dsp.Write('A'); Start-Sleep -Milliseconds 150; $null = $dsp.ReadExisting() }

    $vAc = @(); $vPos = @(); $vMean = @(); $vMin = @(); $vMax = @(); $fArr = @()
    for ($k=0; $k -lt $Windows; $k++) {
        Start-Sleep -Milliseconds 115
        $dsp.DiscardInBuffer(); $dsp.Write('R'); Start-Sleep -Milliseconds 90
        $line = $dsp.ReadExisting().Trim()
        $m = [regex]::Match($line, 'ACVrmsAC_mV=([-\d.]+),ACVrmsPOS_mV=([-\d.]+),ACVmean_mV=([-\d.]+),ACVmin_mV=([-\d.]+),ACVmax_mV=([-\d.]+),ACIrms_mV=([-\d.]+),F=([-\d.]+)')
        if ($m.Success) {
            $vAc   += [double]$m.Groups[1].Value
            $vPos  += [double]$m.Groups[2].Value
            $vMean += [double]$m.Groups[3].Value
            $vMin  += [double]$m.Groups[4].Value
            $vMax  += [double]$m.Groups[5].Value
            $fArr  += [double]$m.Groups[7].Value
        }
    }
    if ($vPos.Count -eq 0) { throw "No SNAP received" }
    $row = [pscustomobject]@{
        Meter_Vrms    = $MeterV
        ACVrmsPOS_mV  = [math]::Round(($vPos  | Measure-Object -Average).Average, 4)
        ACVrmsAC_mV   = [math]::Round(($vAc   | Measure-Object -Average).Average, 4)
        ACVmean_mV    = [math]::Round(($vMean | Measure-Object -Average).Average, 3)
        ACVmin_mV     = [math]::Round(($vMin  | Measure-Object -Average).Average, 2)
        ACVmax_mV     = [math]::Round(($vMax  | Measure-Object -Average).Average, 2)
        Freq_Hz       = [math]::Round(($fArr  | Measure-Object -Average).Average, 2)
        Pos_x141_V    = [math]::Round((($vPos | Measure-Object -Average).Average) * 0.141, 4)
    }
    $row | Export-Csv -Path $CsvPath -Append -NoTypeInformation -Encoding UTF8
    $row | Format-Table -AutoSize
} finally {
    if ($dsp.IsOpen) { try { $dsp.Write('A') } catch {}; $dsp.Close() }
}
