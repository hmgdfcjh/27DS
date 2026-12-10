$ErrorActionPreference = 'Stop'
$ProjDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$DSLite  = 'C:\ti\ccs2110\ccs\ccs_base\DebugServer\bin\DSLite.exe'
$Ccxml   = Join-Path $ProjDir 'targetConfigs\TMS320F28379D.ccxml'
$Out     = Join-Path $ProjDir 'CPU1_LAUNCHXL_FLASH\F28379D_DC_AC_DiffSample.out'

if (-not (Test-Path $Out)) {
    Write-Error "Not found: $Out (Please Build CPU1_LAUNCHXL_FLASH first!)"
    exit 1
}

Write-Host "Flashing $Out to LAUNCHXL-F28379D via onboard XDS100v2..."
& $DSLite flash -c $Ccxml -e -f -v -u $Out
