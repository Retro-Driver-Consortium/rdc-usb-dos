# test-ctglue.ps1 - the host test of the glues' contract forms (design
# record 0008, section 19): the class binding src\adapt\rdcuclcb.c, the HID
# glue src\adapt\rdcuhdsg.c and the storage glue src\adapt\rdcumssg.c
# with the slot layer rdcumssl.c and its services rdcumssv.c,
# built with RDCU_ON_CONTRACT over the seam host's twin and the adapter's
# contract form, and run with the project's compilers on the build host
# (Windows), as console programs with each compiler's own C library (a host
# test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-ctglue.ps1
#       [-Compiler msvc6,ow] [-CoreDir <rdc-usb-core>] [-ClassDir <rdc-usb-function-drivers>] [-Out <dir>] [-Rebuild] [-NoMutants]
#       [-TimeoutSec <seconds>]
#
# The test:
#   rdcuclgd  tests\adapt\rdcuclgd.c (the cases and the probe cores, with no
#             header of the interim seam) and tests\adapt\rdcuclgm.c (the
#             model controllers) with the units above, src\adapt\rdcuclch.c
#             and rdcuclad.c and src\common\rdcuclut.c, linked with rdc-usb-core's
#             fake host of the host contract (tests\host\fakehost.c) and its
#             src\common contract build, as scripts\test-ctadapt.ps1 links it.
# rdc-usb-core is read in place from its checkout (-CoreDir, else the
# environment variable RDCU_CORE, else ..\rdc-usb-core beside this
# repository); nothing is written there. It must carry contract 0.16 or
# later with its record 0063's step 2 (src\common\usbiso.c), which the
# adapter's isochronous slice calls; an older one fails the run, named.
# src\dos\core.commit names the core commit; this script is a step of
# build.ps1 (record 0008, question 810).
#
# From rdc-usb-function-drivers at b721f7e6 (its records 0008 and 0016;
# record 0051 and this host's record 0040). The adapter and glues are
# this repository's src\adapt; class headers, helpers and slot layer
# come from -ClassDir, else RDCU_CLASS, else tools\rdc-usb-function-drivers
# when present, else ..\rdc-usb-function-drivers. -CoreDir follows the
# same lookup with RDCU_CORE and rdc-usb-core.
#
# Then the deliberately broken copies: each is one of the units above with
# one rule broken (the first occurrence of each fragment replaced), written
# under -Out, and built with the same test in its place; each must build and
# the test must fail (exit not 0; a fault, or a run still going after
# -TimeoutSec seconds, 120 by default, ended and counted as failing). A
# fragment that is not found fails the run, so that a broken copy never
# silently tests nothing. -NoMutants skips them.
#
# Exit 0 when the test built with no warning and passed, and every broken
# copy was caught, every way asked for; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "ow")]
    [string[]]$Compiler = @("msvc6", "ow"),
    [string]$CoreDir = "",
    [string]$ClassDir = "",
    [switch]$Rebuild,
    [string]$Out = "",
    [switch]$NoMutants,
    [int]$TimeoutSec = 120,
    [int]$AlterJobs = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
$Repo = $Root
# The altered copies run on -AlterJobs workers (altpar.ps1): DOSJ overrides the argument, with four workers by default; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$AltJobs = Get-AlterJobs $AlterJobs
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
. (Join-Path $PSScriptRoot "testcache.ps1")
if ($ClassDir -eq '') { $ClassDir = if ($env:RDCU_CLASS) { $env:RDCU_CLASS } elseif (Test-Path -LiteralPath (Join-Path $Repo 'tools\rdc-usb-function-drivers\src\basic\storage\rdcumsco.c')) { Join-Path $Repo 'tools\rdc-usb-function-drivers' } else { Join-Path $Repo '..\rdc-usb-function-drivers' } }
$ClassDir = (Resolve-Path -LiteralPath $ClassDir).Path
if ($CoreDir -eq '') { $CoreDir = if ($env:RDCU_CORE) { $env:RDCU_CORE } elseif (Test-Path -LiteralPath (Join-Path $Repo 'tools\rdc-usb-core\src\include\rdcuhost.h')) { Join-Path $Repo 'tools\rdc-usb-core' } else { Join-Path $Repo '..\rdc-usb-core' } }
$hostH = Join-Path $CoreDir "src\include\rdcuhost.h"
if (-not (Test-Path -LiteralPath $hostH) -or -not (Test-Path -LiteralPath (Join-Path $CoreDir "src\common\rdcudev.c"))) {
    Write-Host "test-ctglue.ps1: no rdc-usb-core with src\include\rdcuhost.h and src\common\rdcudev.c at $CoreDir"
    exit 1
}
$CoreDir = (Resolve-Path -LiteralPath $CoreDir).Path
$minor = -1
foreach ($line in [System.IO.File]::ReadAllLines($hostH)) {
    if ($line -match '^#define\s+RDCU_CONTRACT_MINOR\s+(\d+)UL') { $minor = [int]$Matches[1]; break }
}
if ($minor -lt 16 -or -not (Test-Path -LiteralPath (Join-Path $CoreDir "src\common\usbiso.c"))) {
    Write-Host "test-ctglue.ps1: rdc-usb-core at $CoreDir has contract minor $minor; 16 or later with its record 0063's step 2 (src\common\usbiso.c) is needed (the adapter's isochronous slice)"
    exit 1
}
if ($Out -eq "") { $Out = Join-Path $Root "out\ctglue-test" }
# A full path: the altered copies run in working folders of their own (altpar.ps1).
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)

$NL = "`r`n"
# The units a broken copy may replace, by their file name.
$Units = @{
    "rdcuclcb.c" = "src\adapt\rdcuclcb.c";
    "rdcuclch.c" = "src\adapt\rdcuclch.c";
    "rdcuhdsg.c" = "src\adapt\rdcuhdsg.c";
    "rdcumssg.c" = "src\adapt\rdcumssg.c";
    "rdcumssl.c" = "src\basic\storage\rdcumssl.c";
    "rdcumssv.c" = "src\basic\storage\rdcumssv.c"
}
# Each broken copy: a name, its file, the rule it breaks, and its edits
# (fragment, replacement).
$Mutants = @(
    @{ Name = "cb-full-unsaid"; File = "rdcuclcb.c"; Rule = "a row past the most refused without a line";
       Edits = @(, @("        (void)RdcuSvcLogLine(`"rdcucl: the class was not registered`");$NL", "")) },
    @{ Name = "hd-per-dev"; File = "rdcuhdsg.c"; Rule = "a device's fifth HID interface bound";
       Edits = @(, @("    if (slot == SG_MAX || ondev >= SG_PER_DEV) {", "    if (slot == SG_MAX) {")) },
    @{ Name = "hd-global"; File = "rdcuhdsg.c"; Rule = "an instance past the table bound";
       Edits = @(, @("    if (slot == SG_MAX || ondev >= SG_PER_DEV) {", "    if (ondev >= SG_PER_DEV) {")) },
    @{ Name = "hd-leds-new"; File = "rdcuhdsg.c"; Rule = "a new instance not given the lock state";
       Edits = @(, @("that a call made meanwhile reaches it */$NL    RdcuHidSetLeds(inst, LedWanted);$NL    RdcuHidSetTypematic(inst, TypeDelay, TypeRate);$NL    HidDevs[slot] = inst;$NL    SgHosts[slot] = host;$NL    SgFn[slot]", "that a call made meanwhile reaches it */$NL    RdcuHidSetTypematic(inst, TypeDelay, TypeRate);$NL    HidDevs[slot] = inst;$NL    SgHosts[slot] = host;$NL    SgFn[slot]")) },
    @{ Name = "hd-typematic-store"; File = "rdcuhdsg.c"; Rule = "the typematic setting not stored";
       Edits = @(, @("    SgTake();$NL    if (DelayMs >= 100 && DelayMs <= 2000) {", "    SgTake();$NL    if (0) {")) },
    @{ Name = "hd-fn"; File = "rdcuhdsg.c"; Rule = "a keyboard's function bit a mouse's";
       Edits = @(, @("    SgFn[slot] = (in.Kind == RDCUHID_KEYBOARD) ? HIDSG_F_KEYBOARD :", "    SgFn[slot] = (in.Kind == RDCUHID_KEYBOARD) ? HIDSG_F_MOUSE :")) },
    @{ Name = "hd-pad"; File = "rdcuhdsg.c"; Rule = "no limit of touchpads";
       Edits = @(, @("    SgGive();$NL    return (BOOLEAN)(n < SG_PADS);", "    SgGive();$NL    return (BOOLEAN)(n < SG_MAX);")) },
    @{ Name = "hd-repeat-keep"; File = "rdcuhdsg.c"; Rule = "a keyboard that left still repeating";
       Edits = @(, @("            if (SgHosts[i] != NULL && SgRepeats == SgHosts[i]) {", "            if (0) {")) },
    @{ Name = "hd-row-noleave"; File = "rdcuhdsg.c"; Rule = "the table not let go at the absence";
       Edits = @(, @("RDCUCL_CB_ANY, HidAttach, HidLeaving, NULL,", "RDCUCL_CB_ANY, HidAttach, NULL, NULL,")) },
    @{ Name = "hd-reserve-leak"; File = "rdcuhdsg.c"; Rule = "a refused attach's place kept";
       Edits = @(, @("        if (SgDevs[slot] == Dev && HidDevs[slot] == NULL) {$NL            SgDevs[slot] = NULL;", "        if (0) {$NL            SgDevs[slot] = NULL;")) },
    @{ Name = "hd-detach-noleave"; File = "rdcuhdsg.c"; Rule = "a host's detach not letting go of the table";
       Edits = @(, @("    HidLeaving(Dev);$NL    RdcuClChDetach(&RdcuHidClass, Dev);", "    RdcuClChDetach(&RdcuHidClass, Dev);")) },
    @{ Name = "hd-reset-none"; File = "rdcuhdsg.c"; Rule = "the device reset not asked";
       Edits = @(, @("            return RdcuClChReset(h, RDCUCL_RESET_PORT);", "            return RDCUCL_OK;")) },
    @{ Name = "ms-busy"; File = "rdcumssg.c"; Rule = "a second storage instance on a device";
       Edits = @(, @("    if (MscBound(Dev)) {", "    if (0) {")) },
    @{ Name = "ms-left"; File = "rdcumssg.c"; Rule = "the slots an absence let go not told";
       Edits = @(, @("    (void)Dev;$NL    RdcuMsSlDetachEnd();", "    (void)Dev;")) },
    @{ Name = "ms-service-end"; File = "rdcumssg.c"; Rule = "the slots a detach owed let go not told";
       Edits = @(, @("    RdcuClChService(&MscClass);$NL    RdcuMsSlDetachEnd();", "    RdcuClChService(&MscClass);")) },
    @{ Name = "ms-attach-end"; File = "rdcumssg.c"; Rule = "the arrivals not finished after the attach";
       Edits = @(, @("       outside every entry of the instance (rdcumsun.h) */$NL    RdcuMsSlAttachEnd();$NL    return s;", "       outside every entry of the instance (rdcumsun.h) */$NL    return s;")) },
    @{ Name = "ms-reset-none"; File = "rdcumssg.c"; Rule = "the device reset not asked";
       Edits = @(, @("            return RdcuClChReset(h, RDCUCL_RESET_PORT);", "            return RDCUCL_OK;")) },
    @{ Name = "ms-config"; File = "rdcumssg.c"; Rule = "the slot layer's setting not read through the twin";
       Edits = @(, @("    return RdcuClChSetting(Name, Default);", "    return Default;")) },
    @{ Name = "cb-alt"; File = "rdcuclcb.c"; Rule = "an alternate setting other than 0 offered";
       Edits = @(, @("d[0] >= 9 && d[3] == 0 &&", "d[0] >= 9 &&")) },
    @{ Name = "cb-gone"; File = "rdcuclcb.c"; Rule = "the walk going on after the device left";
       Edits = @(@("        if (CbGone) {$NL            break;$NL        }", ""), @("for (i = 0; i < CbCount && !CbGone; i++)", "for (i = 0; i < CbCount; i++)")) },
    @{ Name = "cb-leaving-none"; File = "rdcuclcb.c"; Rule = "the rows not told before the absence detaches";
       Edits = @(, @("        if (CbRows[i]->Leaving != NULL) {", "        if (0) {")) },
    @{ Name = "cb-left-none"; File = "rdcuclcb.c"; Rule = "the rows not told after the absence";
       Edits = @(, @("        if (CbRows[i]->Left != NULL) {", "        if (0) {")) },
    @{ Name = "cb-subclass"; File = "rdcuclcb.c"; Rule = "a row of every subclass matching none";
       Edits = @(, @("(r->SubClass != RDCUCL_CB_ANY && r->SubClass != (ULONG)d[6])", "(r->SubClass != (ULONG)d[6])")) },
    @{ Name = "cb-service"; File = "rdcuclcb.c"; Rule = "the rows' services not run";
       Edits = @(, @("        if (CbRows[i]->Service != NULL) {", "        if (0) {")) },
    @{ Name = "cb-tick"; File = "rdcuclcb.c"; Rule = "the rows' ticks not run";
       Edits = @(, @("        if (CbRows[i]->Tick != NULL) {", "        if (0) {")) },
    @{ Name = "hd-tick"; File = "rdcuhdsg.c"; Rule = "the HID class not ticked";
       Edits = @(, @("    RdcuClChTick(&RdcuHidClass);", "    ;")) },
    @{ Name = "ms-tick"; File = "rdcumssg.c"; Rule = "the storage class not ticked";
       Edits = @(, @("    RdcuClChTick(&MscClass);", "    ;")) },
    @{ Name = "cb-absent-done"; File = "rdcuclcb.c"; Rule = "a ticket answered done while owed";
       Edits = @(, @("    return RdcuClChAbsentDone((ULONG)ticket) ? RDCU_TRUE : RDCU_FALSE;", "    return RDCU_TRUE;")) },
    @{ Name = "cb-register-twice"; File = "rdcuclcb.c"; Rule = "a row registered twice";
       Edits = @(, @("        if (CbRows[i] == row) {", "        if (0) {")) },
    @{ Name = "ch-setting"; File = "rdcuclch.c"; Rule = "a setting not read through the host's function";
       Edits = @(, @("    return ChConfig != NULL ? ChConfig(name, dflt) : dflt;", "    return dflt;")) },
    @{ Name = "sv-copy"; File = "rdcumssv.c"; Rule = "UsbMemCpy copying nothing";
       Edits = @(, @("    RdcuClUtCopy(Dst, Src, Len);", "    ;")) },
    @{ Name = "sv-be16"; File = "rdcumssv.c"; Rule = "PUTBE16 little-endian";
       Edits = @(, @("    RdcuClUtPutBe16(P, V);", "    RdcuClUtPut16(P, V);")) },
    @{ Name = "ms-freeze-type"; File = "rdcumssl.c"; Rule = "the freeze not fixing a held slot's type";
       Edits = @(, @("                Slots[i].TypeFixed = 1;", "                ;")) }
)

function Build-Test {
    # Builds test $Name from $Srcs with the include path $Inc and
    # RDCU_ON_CONTRACT and RDCUMS_TAKE_LOST (as the images) defined. Returns the exe path, or "" when the build
    # failed; $script:Warn gets the warnings.
    param([string]$C, [string]$Dir, [string]$Name, [string[]]$Srcs, [string[]]$Inc)
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "$Name.exe"
    $log = Join-Path $Dir "$Name.build.log"
    $srcs = $Srcs
    $inc = $Inc
    $old = $ErrorActionPreference
    $since = [DateTime]::UtcNow
    $built = 0
    # The image's lock, taken by the reuse check, is kept for the caller, which
    # lets it go (Exit-TestLock) once the test program has run; it is let go
    # here on a failed build and on anything that throws.
    $ok = $false
    try {
        $ErrorActionPreference = "Continue"
        if ($C -eq "msvc6") {
            $i = @($inc | ForEach-Object { "-I$_" })
            $stamp = Get-TestStamp "cl.exe" $srcs $inc "-nologo -W3 -DRDCU_ON_CONTRACT -DRDCUMS_TAKE_LOST $($i -join ' ') -Fe$exe -Fo$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { & cl.exe -nologo -W3 -DRDCU_ON_CONTRACT -DRDCUMS_TAKE_LOST @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
        } else {
            $i = @($inc | ForEach-Object { "-i=$_" })
            $stamp = Get-TestStamp "wcl386.exe" $srcs $inc "-zq -w3 -bt=nt -dRDCU_ON_CONTRACT -dRDCUMS_TAKE_LOST $($i -join ' ') -fe=$exe -fo=$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { & wcl386.exe -zq -w3 -bt=nt -dRDCU_ON_CONTRACT -dRDCUMS_TAKE_LOST @i "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
        }
        $ErrorActionPreference = $old
        $script:Warn = @(Get-Content -LiteralPath $log | Where-Object { $_ -match "warning|Warning!" })
        if (-not $reuse) { Set-TestStamp $exe $stamp $since $built $log -Hold }
        if (-not $reuse -and -not (Test-TestBuilt $exe $since $built)) {
            Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
            return ""
        }
        $ok = $true
        return $exe
    } finally {
        $ErrorActionPreference = $old
        if (-not $ok) { Exit-TestLock $exe }
    }
}

function Run-One {
    # The program run with a bound of $TimeoutSec seconds, its output to a
    # file read after it ends; one still running then is ended and answers
    # -1 (the existing model rule catches a broken copy that loops).
    param([string]$Exe)
    $runOut = "$Exe.run.log"
    $runErr = "$Exe.run.err"
    $p = Start-AltParProgram $Exe $runOut $runErr
    if ($p.WaitForExit($TimeoutSec * 1000)) {
        $code = $p.ExitCode
    } else {
        try { $p.Kill() } catch { if (-not $p.HasExited) { throw } }
        if (-not $p.WaitForExit(30000)) { throw "$Exe still running after $TimeoutSec s and not ended by Kill" }
        $code = -1
    }
    Complete-AltParProgram $p
    $text = @(Get-Content -LiteralPath $runOut) + @(Get-Content -LiteralPath $runErr)
    if ($code -eq -1) { $text += "TIMEOUT after $TimeoutSec s" }
    return @{ Code = $code; Text = $text }
}

# The test with the units of $Units taken from $Dir where a broken copy of
# one is there, else from the repository.
function Build-Glue {
    param([string]$C, [string]$Dir, [string]$CopyDir)
    $cs = "$CoreDir\src\common"
    $u = @{}
    foreach ($k in $Units.Keys) {
        $copy = if ($CopyDir -ne "") { Join-Path $CopyDir $k } else { "" }
        if ($copy -ne "" -and (Test-Path -LiteralPath $copy)) { $u[$k] = $copy } else { $u[$k] = Join-Path $(if ($Units[$k] -like "src\adapt\*") { $Root } else { $ClassDir }) $Units[$k] }
    }
    # usblogw.c (the export's pure helpers the control path calls), usbiso.c and rdcuiso.c (the
    # isochronous part of the device layer) are in rdc-usb-core's contract build from 0.16.
    $logw = @(); foreach ($n in @("usblogw.c", "usbiso.c", "rdcuiso.c")) { if (Test-Path -LiteralPath "$cs\$n") { $logw += "$cs\$n" } }
    $uas = @("$Root\src\adapt\rdcuuasx.c") +
        @('rdcuasiu', 'rdcuasdc', 'rdcuasmu', 'rdcuasrp' | ForEach-Object { "$ClassDir\src\basic\uas\$_.c" })
    return Build-Test $C $Dir "rdcuclgd" (@("$Root\tests\adapt\rdcuclgd.c", "$Root\tests\adapt\rdcuclgm.c",
        $u["rdcuclcb.c"], $u["rdcuclch.c"], "$Root\src\adapt\rdcuclad.c",
        $u["rdcuhdsg.c"], $u["rdcumssg.c"], $u["rdcumssl.c"],
        $u["rdcumssv.c"], "$ClassDir\src\common\rdcuclut.c", "$ClassDir\src\common\rdcuscmd.c", "$ClassDir\src\common\rdcuclsx.c", "$CoreDir\tests\host\fakehost.c",
        "$cs\rdcufront.c", "$cs\rdcudev.c", "$cs\rdcuctl.c", "$cs\rdcukept.c", "$cs\usbxfer.c", "$cs\usbenum.c",
        "$cs\usbhub.c", "$cs\usbclass.c", "$cs\usbutil.c", "$cs\dmapool.c", "$cs\usbsched.c") + $logw + $uas + @("$ClassDir\src\basic\cdrom\rdcuomc.c")) `
        @("$ClassDir\src\include", "$ClassDir\src\common", "$Root\src\adapt", "$ClassDir\src\basic\hid", "$ClassDir\src\basic\storage", "$ClassDir\src\basic\uas", "$ClassDir\src\basic\cdrom",
          "$Root\tests\adapt", "$ClassDir\tests\host", "$CoreDir\src\include", "$CoreDir\src\common", "$CoreDir\tests\host")
}

$bad = $false
foreach ($c in $Compiler) {
    $dir = Join-Path $Out $c
    $oldPath = $env:PATH
    $oldInc = $env:INCLUDE
    $oldLib = $env:LIB
    try {
        if ($c -eq "msvc6") {
            if (-not $env:RDCU_MSVC6) { Write-Host "$c`: RDCU_MSVC6 not set"; $bad = $true; continue }
            $m = $env:RDCU_MSVC6
            $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$oldPath"
            $env:INCLUDE = "$m\VC98\INCLUDE"
            $env:LIB = "$m\VC98\LIB"
            $kitDirs = @("$m\VC98\BIN", "$m\Common\MSDev98\Bin")
        } else {
            if (-not $env:WATCOM) { Write-Host "$c`: WATCOM not set"; $bad = $true; continue }
            $bin = Join-Path $env:WATCOM "binnt64"
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
            $env:PATH = "$bin;$oldPath"
            $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
            $env:LIB = ""
            $kitDirs = @($bin)
        }
        $OwnPlace = Wait-AltParPlace
        $exe = Build-Glue $c $dir ""
        if ($exe -eq "") {
            Write-Host "$c rdcuclgd: BUILD FAILED"
            $OwnPlace.Dispose()
            $bad = $true
            continue
        }
        try { $r = Run-One $exe; $rc = $r.Code } finally { Exit-TestLock $exe; $OwnPlace.Dispose() }
        $r.Text | ForEach-Object { Write-Host "   $_" }
        Write-Host ("{0} rdcuclgd: exit {1}, {2} build warnings" -f $c, $rc, $script:Warn.Count)
        $script:Warn | ForEach-Object { Write-Host "   $_" }
        if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        if ($NoMutants) { continue }
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $MutantTimer = [System.Diagnostics.Stopwatch]::StartNew()
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -AltParTimeout ([Math]::Max(900, $TimeoutSec + 240)) -WorkDir (Join-Path $dir "altpar") -Body {
            param($mu)
            $text = [System.IO.File]::ReadAllText((Join-Path $(if ($Units[$mu.File] -like "src\adapt\*") { $Root } else { $ClassDir }) $Units[$mu.File]))
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in {2}" -f $c, $mu.Name, $mu.File)
                return "not applied"
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $mdir $mu.File), $text, (New-Object System.Text.ASCIIEncoding))
            $mexe = Build-Glue $c $mdir $mdir
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return "build failed"
            }
            # a broken copy may fault or loop: its run is bounded, and its
            # runtime's report on standard error does not stop this script
            try { $mr = Run-One $mexe; $mrc = $mr.Code } finally { Exit-TestLock $mexe }
            $summary = (@($mr.Text) | Where-Object { $_ -match "^rdcuclgd:|^TIMEOUT" } | Select-Object -Last 1)
            if ($mrc -eq 0) {
                Write-Host ("{0} mutant {1} ({2}): NOT CAUGHT" -f $c, $mu.Name, $mu.Rule)
                return "not caught"
            }
            Write-Host ("{0} mutant {1}: caught, exit {2}, {3}" -f $c, $mu.Name, $mrc, $summary)
            return "caught"
        }
        if ($env:DOSJ_TIMING -eq "1") {
            $workers = [Math]::Min([Math]::Min($AltJobs, $Mutants.Count), 63)
            Write-Host ("ctglue: {0} copies, {1} workers, {2:F2} seconds" -f $Mutants.Count, $workers, $MutantTimer.Elapsed.TotalSeconds)
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host ("{0} mutants: {1} of {2} caught" -f $c, $caught, $Mutants.Count)
    } finally {
        $env:PATH = $oldPath
        $env:INCLUDE = $oldInc
        $env:LIB = $oldLib
    }
}
if ($bad) { exit 1 }
exit 0
