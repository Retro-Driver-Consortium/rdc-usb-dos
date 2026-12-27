# Build the Phase 7 hand-over fixture and its DOS broadcast simulator.
param(
    [string]$Repo = (Join-Path $PSScriptRoot '..\..'),
    [Parameter(Mandatory = $true)][string]$CoreDir,
    [Parameter(Mandatory = $true)][string]$ClassDir,
    [string]$Watcom = '',
    [Parameter(Mandatory = $true)][string]$Nasm,
    [string]$Python = $(if ($env:PYTHON) { $env:PYTHON } else { 'python' }),
    [Parameter(Mandatory = $true)][string]$OutDir,
    [switch]$Media,
    [switch]$WinOnly,
    [switch]$SkipNativeModel
)

$ErrorActionPreference = 'Stop'
$Repo = (Resolve-Path -LiteralPath $Repo).Path
$CoreDir = (Resolve-Path -LiteralPath $CoreDir).Path
$ClassDir = (Resolve-Path -LiteralPath $ClassDir).Path
if (-not $Watcom) { if (-not $env:WATCOM) { $kitDir = Join-Path $Repo 'tools\watcom'; if (Test-Path -LiteralPath (Join-Path $kitDir 'binnt64\wcc386.exe')) { $env:WATCOM = $kitDir } }; $Watcom = $env:WATCOM }
if (-not $Watcom) { throw 'Set WATCOM or pass -Watcom, or put Open Watcom 2 in tools\watcom.' }
$Watcom = (Resolve-Path -LiteralPath $Watcom).Path
$Nasm = (Resolve-Path -LiteralPath $Nasm).Path
$Py = (Get-Command $Python -CommandType Application | Select-Object -First 1).Source
$DS = Join-Path $Repo 'src\dos'
$TD = Join-Path $Repo 'tests\dos-host'

function Run($exe) {
    & $exe @args
    if ($LASTEXITCODE -ne 0) { throw "$exe exited $LASTEXITCODE" }
}

function Lnk($path, $lines) {
    [IO.File]::WriteAllLines($path, $lines, [Text.Encoding]::ASCII)
}

$expected = (Get-Content -LiteralPath "$DS\core.commit" | Select-String '^[0-9a-f]{40}$').Line
$cexpected = (Get-Content -LiteralPath "$DS\class.commit" | Select-String '^[0-9a-f]{40}$').Line
if ((Run git --no-optional-locks -C $CoreDir rev-parse HEAD) -ne $expected -or
    (Run git --no-optional-locks -C $ClassDir rev-parse HEAD) -ne $cexpected) {
    throw 'Dependency pin mismatch'
}
$ctr = Get-Content -LiteralPath "$CoreDir\src\include\rdcuhost.h" -Raw
$major = [regex]::Match($ctr, '#define\s+RDCU_CONTRACT_MAJOR\s+(\d+)UL')
$minor = [regex]::Match($ctr, '#define\s+RDCU_CONTRACT_MINOR\s+(\d+)UL')
if (-not ($major.Success -and $minor.Success)) { throw 'Missing core contract version' }
$contract = ([int]$major.Groups[1].Value -shl 16) -bor [int]$minor.Groups[1].Value
$ContractDef = '-DRDCU_CONTRACT=0x{0:X8}' -f $contract
$settingsCount = [regex]::Match($ctr, '(?m)^#define\s+RDCU_SET_COUNT\s+(\d+)UL\b')
if (-not $settingsCount.Success) { throw 'No numeric RDCU_SET_COUNT in rdcuhost.h.' }
$OfferCountDef = "-DRDHO_CORE_SETTING_COUNT=$($settingsCount.Groups[1].Value)"
$TestDefine = '-DRDCU_TEST_HO19'
# Keep the API 0.8 shell layout used by the recorded HO19 hand-over runs.
$ApiDef = @('-DRDCU_API_V09=0')
$ShellDefines = @($TestDefine) + $ApiDef
$SimDefines = @($TestDefine)
$Variant = 'RDCU_TEST_HO19'
$WinDefines = @()
if ($WinOnly) {
    if ($Media) { throw 'Select either the media or the /WIN simulator' }
    $WinDefines += '-DRDCU_TEST_HO21'
    $SimDefines += $WinDefines
    $ShellDefines += $WinDefines
    $Variant += ' RDCU_TEST_HO21'
}
if ($Media) {
    $ShellDefines += '-DRDCU_TEST_HO20', '-DRDCU_WIN_TRACE'
    $SimDefines += '-DRDCU_TEST_HO20'
    $Variant += ' RDCU_TEST_HO20'
}

# Reuse the DOS core's compile commands and object order. Fail if the compile
# section or either of the command fragments that needs the fixture changes.
$build = Get-Content -LiteralPath "$Repo\scripts\build.ps1" -Raw
$section = [regex]::Match($build, '(?ms)^    \$CF = .*?(?=^    # the image, and the test build''s beside it)')
if (-not $section.Success) { throw 'DOS core compile section not found in scripts/build.ps1' }
$body = $section.Value
foreach ($fragment in @(
    'foreach ($f in ''rdcuos'', ''rdcuusb'', ''rdcusvc'', ''rdcuhcc'', ''rdcutpl'') { Run wcc386 @CF @CTD',
    'Run wcc386 @CF @CTD $CoreInc $HidInc $ClassInc $CommonInc $ApiInc $CdInc "-I$DO" "-fo=$DO\rdcuapid.obj"'
)) {
    if ([regex]::Matches($body, [regex]::Escape($fragment)).Count -ne 1) {
        throw "DOS core compile command changed in scripts/build.ps1: $fragment"
    }
    $body = $body.Replace($fragment, $fragment.Replace('@CTD', '@CTD $TestDefine @WinDefines'))
}

$DOut = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)
$DO = Join-Path $DOut 'obj'
$temp = Join-Path $DO 'tmp'
New-Item -ItemType Directory -Force $DOut, $DO, $temp | Out-Null
$oldEnv = @{}
foreach ($name in 'WATCOM', 'PATH', 'INCLUDE', 'TEMP', 'TMP', 'RDCU_API_V09') {
    $oldEnv[$name] = [Environment]::GetEnvironmentVariable($name)
}
Push-Location -LiteralPath $DO
try {
    $env:WATCOM = $Watcom
    $env:PATH = "$Watcom\binnt64;$Watcom\binnt;$env:PATH"
    $env:INCLUDE = "$Watcom\h;$Watcom\h\nt"
    $env:TEMP = $temp
    $env:TMP = $temp
    $env:RDCU_API_V09 = '0'

    $hex = { param($commit) (0..19 | ForEach-Object { '0x' + $commit.Substring($_ * 2, 2) }) -join ', ' }
    Lnk "$DO\rdcupins.h" @("#define RDCU_CORE_COMMIT $(& $hex $expected)", "#define RDCU_CLASS_COMMIT $(& $hex $cexpected)")
    Run $Py -I -B "$Repo\scripts\rdcu-package.py" --out $DO
    # Distinguish the guest-test shell from the normal package and its VxDs.
    $package = Get-Content -LiteralPath "$DO\rdcupkg.inc" -Raw
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        $ho = ($sha.ComputeHash([Text.Encoding]::ASCII.GetBytes("$Variant $package")) |
            ForEach-Object { '0x{0:x2}' -f $_ }) -join ', '
    } finally {
        $sha.Dispose()
    }
    Lnk "$DO\rdcupkg.inc" @($package.TrimEnd(), "%undef RDCU_PACKAGE_BYTES", "%define RDCU_PACKAGE_BYTES $ho")
    Run $Nasm -f bin "-I$DS/" "-I$Repo/src/include/" "-I$DO/" $ContractDef $OfferCountDef @ShellDefines -o "$DOut/RDCUDOS.SYS" "$DS/rdcudos.asm"
    Run $Nasm -f bin "-I$Repo/src/include/" $ContractDef $OfferCountDef @SimDefines -o "$DOut/WINSIM.COM" "$TD/winsim.asm"

    # The HO19 rig used the ACPI-only core build for the mixed-controller fixture.
    $OscSm = $false
    . ([scriptblock]::Create($body))
    Lnk "$DO\core.lnk" (@('format raw bin', "name '$DOut\RDCUCORE.BIN'", 'option offset=0x80004000',
        'option nodefaultlibs, quiet, map=core.map', 'disable 1023',
        'order clname CODE segment _HDR clname DATA clname BSS segment _BSSHEAD clname STACK clname ZZEND') +
        @($objs | ForEach-Object { "file $($_).obj" }))
    Run wlink '@core.lnk'
    $image = "$DOut\RDCUCORE.BIN"
    $b = [IO.File]::ReadAllBytes($image)
    $pad = [BitConverter]::ToUInt32($b, 8) - 0x80004000L - $b.Length
    if ($pad -lt 0 -or $pad -ge 16 -or [BitConverter]::ToUInt32($b, 44) -ne $contract) {
        throw 'Bad image header'
    }
    [IO.File]::WriteAllBytes($image, [byte[]]($b + (New-Object byte[] $pad)))
    $end = [BitConverter]::ToUInt32($b, 12) - 0x80004000L
    $tables = [Math]::Ceiling(($end + 0x4000) / 4096) * 4096
    $poolMax = @(Select-String -LiteralPath "$DS/rdcuikey.inc" -Pattern '^RDCU_INI_DOSPOOLKB_MAX\s+equ\s+(\d+)')
    if ($poolMax.Count -ne 1) { throw 'No DOS pool bound in rdcuikey.inc' }
    $poolMaxKB = [int]$poolMax[0].Matches[0].Groups[1].Value
    if ($tables + $poolMaxKB * 1024 -gt 0x800000) { throw 'Core window overflow' }
    $shellSize = (Get-Item -LiteralPath "$DOut\RDCUDOS.SYS").Length
    if ($shellSize -ge 0x10000) { throw 'Shell segment overflow' }
    Write-Output "HO19 shell: $shellSize bytes, core: $($b.Length + $pad) bytes, $end mapped, max pool fits"

    $RoomDefine = if ($Media) { '--test-ho20' } elseif ($WinOnly) { '--test-ho21' } else { '--test-ho19' }
    Run $Py -I -B "$TD\initroom.py" --nasm $Nasm --src $DS --include "$Repo\src\include" --obj $DO --contract ('0x{0:X8}' -f $contract) --api-version 0 --settings-count ($settingsCount.Groups[1].Value) $RoomDefine
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$DS" "-fo=$DO\" "-fe=$DO\iniimage.exe" "$TD\iniimage.c" "$DS\rdcuini3.c"
    Run wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_TEST_BUILD "-I$DS" "-fo=$DO\" "-fe=$DO\iniimage-test.exe" "$TD\iniimage.c" "$DS\rdcuini3.c"
    Run $Py -I -B "$TD\initmodel.py" --nasm $Nasm --work "$DO\initmodel" --contract ('0x{0:X8}' -f $contract) --host-header "$CoreDir\src\include\rdcuhost.h" --ini-parsers "$DO\iniimage.exe" "$DO\iniimage-test.exe"
    $CtCl = @("-I$ClassDir\src\basic\storage", "-I$ClassDir\src\basic\hid", "-I$ClassDir\src\basic\cdrom",
        "-I$ClassDir\src\include", "-I$ClassDir\src\common", "-I$Repo\src\adapt")
    Run wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_ON_CONTRACT "-I$TD" "-I$DS" "-I$CoreDir\src\include" "-I$CoreDir\src\common" "-I$Repo\src\common" "-I$Repo\src\include" @CtCl "-fo=$DO\" "-fe=$DO\ctmodel.exe" "$TD\ctmodel.c" "$CoreDir\src\common\rdcupsw.c"
    if (!$SkipNativeModel) { Run "$DO\ctmodel.exe" }
} finally {
    Pop-Location
    foreach ($name in $oldEnv.Keys) {
        [Environment]::SetEnvironmentVariable($name, $oldEnv[$name])
    }
}
