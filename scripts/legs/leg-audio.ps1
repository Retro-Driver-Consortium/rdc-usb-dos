# Run the DOS audio legs from the package: qemu\, qemu-midi\, drv\, third\, rig\.
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('A1', 'A2', 'A3', 'C0', 'C1', 'C2', 'C3', 'C9')]
    [string]$Kind,
    [Parameter(Mandatory = $true)]
    [ValidateSet('msdos622', 'fd14')]
    [string]$System,
    [Parameter(Mandatory = $true)]
    [ValidateSet('uhci', 'ohci', 'ehci', 'xhci')]
    [string]$Hc,
    [Parameter(Mandatory = $true)]
    [ValidatePattern('\A[A-Za-z0-9_-](?:[A-Za-z0-9_.-]*[A-Za-z0-9_-])?\z')]
    [string]$Tag,
    [ValidateSet('uac')]
    [string]$Model,
    [string]$Accel,
    [switch]$Nov86,
    [switch]$QemuBios,
    [string]$LostTick,
    [string]$QemuExe = 'qemu\qemu-system-i386.exe',
    [string]$Icount,
    [int]$Timeout = 120,
    [string]$Cpu = 'pentium'
)

$ErrorActionPreference = 'Stop'
if ($Model -and ($Kind -ne 'A1' -or $Hc -ne 'ehci')) {
    throw '-Model uac requires -Kind A1 -Hc ehci.'
}
$here = $PSScriptRoot
if ($env:RDCU_BASES) {
    # a run on the computer the scripts are in, chosen by RDCU_BASES, the folder holding
    # dos622\disk.img and fd14\disk.img. Also needed: RDCU_PYLIB (the Python packages) and
    # RDCU_RUNS, RDCU_LOGS and RDCU_TMP (the folders written)
    $py = (Get-Command python.exe -CommandType Application).Source
    $pylib = $env:RDCU_PYLIB
    $bases = @{
        msdos622 = Join-Path $env:RDCU_BASES 'dos622\disk.img'
        fd14 = Join-Path $env:RDCU_BASES 'fd14\disk.img'
    }
    $runs = $env:RDCU_RUNS
    $logs = $env:RDCU_LOGS
    $tempRoot = $env:RDCU_TMP
} else {
    $root = [regex]::Match($here, '(?i)^.*?\\remote-usage(?=\\|$)')
    if (-not $root.Success) { throw 'Place the package under remote-usage.' }
    $R = $root.Value
    $py = "$R\tools\python\python.exe"
    $pylib = "$R\tools\pylib"
    $bases = @{ msdos622 = "$R\bases\dos622.img"; fd14 = "$R\bases\fd14.img" }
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
$rig = "$here\rig\tests\dos-host\audrun.py"
$common = @($rig, '--kind', $Kind, '--system', $System, '--hc', $Hc,
    '--base', $bases[$System], '--driver', "$here\drv", '--third', "$here\third",
    '--qemu', "$here\$QemuExe", '--cpu', $Cpu, '--mem', 'raw')
if ($Nov86) { $common += @('--nov86') }
if ($QemuBios) { $common += @('--bios-dir', "$here\qemu-midi\pc-bios") }
if ($LostTick) { $common += @('--lost-tick', $LostTick) }
if ($Accel) { $common += @('--accel', $Accel) }
$common += @('--timeout', "$Timeout")
if ($Icount) { $common += @('--icount', $Icount) }
if ($Kind -eq 'A3' -or $Model) {
    $common += @('--qemu-midi', "$here\qemu-midi\qemu-system-x86_64.exe")
}
if ($Model) { $common += @('--model', $Model) }
$clock = [Diagnostics.Stopwatch]::StartNew()
"start $Kind $System $Hc" | Tee-Object -FilePath $log | Out-Host

function Invoke-Leg($name, $qmp, [string[]]$extra) {
    $folder = Join-Path $run $name
    $arguments = $common + @('--run', $folder, '--port', "$qmp") + $extra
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
    $rc = Invoke-Leg $Kind $port @()
    if ($Kind -eq 'C1') {
        $explicit = Invoke-Leg 'C1-usbsb' ($port + 3) @('--usbsb')
        if ($rc -eq 0) { $rc = $explicit }
    }
} finally {
    "end $Kind exit $rc seconds $([int]$clock.Elapsed.TotalSeconds)" |
        Tee-Object -Append -FilePath $log | Out-Host
}
exit $rc
