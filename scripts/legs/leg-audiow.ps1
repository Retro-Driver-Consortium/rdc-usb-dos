# Run the Windows audio legs from the package: qemu\, drv\, rig\.
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('B1', 'B2', 'B3', 'B4')]
    [string]$Kind,
    [Parameter(Mandatory = $true)]
    [ValidateSet('w30', 'w31')]
    [string]$System,
    [ValidateSet('stock', 'u')]
    [string]$Variant = 'stock',
    [Parameter(Mandatory = $true)]
    [ValidatePattern('\A[A-Za-z0-9_-](?:[A-Za-z0-9_.-]*[A-Za-z0-9_-])?\z')]
    [string]$Tag
)

$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
if ($Kind -eq 'B3' -and $System -ne 'w30') { throw 'B3 requires Windows 3.0.' }
$baseName = if ($Variant -eq 'u') { "${System}u" } else { $System }
if ($env:RDCU_BASES) {
    # as leg-audio.ps1; RDCU_BASES holds w30, w31, w30u or w31u, each with its disk.img.
    # Also needed: RDCU_PYLIB, RDCU_RUNS, RDCU_LOGS and RDCU_TMP
    $py = (Get-Command python.exe -CommandType Application).Source
    $pylib = $env:RDCU_PYLIB
    $base = Join-Path $env:RDCU_BASES "$baseName\disk.img"
    $runs = $env:RDCU_RUNS
    $logs = $env:RDCU_LOGS
    $tempRoot = $env:RDCU_TMP
} else {
    $root = [regex]::Match($here, '(?i)^.*?\\remote-usage(?=\\|$)')
    if (-not $root.Success) { throw 'Place the package under remote-usage.' }
    $R = $root.Value
    $py = "$R\tools\python\python.exe"
    $pylib = "$R\tools\pylib"
    $base = "$R\bases\$baseName.img"
    $runs = "$R\vm\dossnd\run"
    $logs = "$R\scratch\dossnd\logs"
    $tempRoot = "$R\scratch\dossnd\tmp"
}
# Prefix the tag so that DOS device names cannot become Windows paths.
$run = Join-Path $runs "leg-$Tag"
$log = Join-Path $logs "leg-$Tag.log"
$tmp = Join-Path $tempRoot "leg-$Tag"
New-Item -ItemType Directory -Force -Path $runs, $logs, $tempRoot | Out-Null
if ((Test-Path -LiteralPath $run) -or (Test-Path -LiteralPath $log) -or (Test-Path -LiteralPath $tmp)) {
    throw 'Use a fresh run tag.'
}
New-Item -ItemType Directory -Path $run, $tmp | Out-Null
$env:TEMP = $tmp
$env:TMP = $tmp
$env:PYTHONDONTWRITEBYTECODE = '1'
$env:PYTHONPATH = $pylib
$port = if ($env:GUESTQ_PORTBASE) { [int]$env:GUESTQ_PORTBASE } else { 4465 }
$rig = "$here\rig\tests\dos-host\audwrun.py"
$common = @($rig, '--kind', $Kind, '--system', $System, '--base', $base,
    '--driver', "$here\drv", '--qemu', "$here\qemu\qemu-system-i386.exe")
$clock = [Diagnostics.Stopwatch]::StartNew()
"start $Kind $System $Variant" | Tee-Object -FilePath $log | Out-Host

function Invoke-Leg($name, $qmp) {
    $folder = Join-Path $run $name
    $arguments = $common + @('--run', $folder, '--port', "$qmp")
    $ErrorActionPreference = 'Continue'
    & $py -B @arguments 2>&1 | Tee-Object -Append -FilePath $log | Out-Host
    $code = $LASTEXITCODE
    "$name exit $code" | Tee-Object -Append -FilePath $log | Out-Host
    if (Test-Path -LiteralPath "$folder\result.json") {
        Get-Content -LiteralPath "$folder\result.json" -Raw |
            Tee-Object -Append -FilePath $log | Out-Host
    }
    return $code
}

$rc = 1
try {
    $rc = Invoke-Leg $Kind $port
} finally {
    "end $Kind exit $rc seconds $([int]$clock.Elapsed.TotalSeconds)" |
        Tee-Object -Append -FilePath $log | Out-Host
}
exit $rc
