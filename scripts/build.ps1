# build.ps1 - the first build of the unadapted WINUSB candidate (candidate/winusb).
#
# It builds the targets of WINUSB's own build script (candidate/winusb/build.sh, the WINUSB
# package) with the commands and options that script gives, on a copy of the candidate made in
# obj\winusb\src, into out\winusb. Nothing in candidate/winusb is written to. No file of WINUSB's
# is run but the arrived build helpers (fixvxd.py, mkcur.py), from that copy.
#
# Not built, as this repository's decisions leave them out: WINUSBW.SYS and USBD.SYS (the WDM
# bridge of Windows 98 and ME, D20), WIN4G.VXD (PCI relocation, D4), WINMOU12.DRV (the mouse
# driver patched into Windows 1 and 2, D14).
#
# The targets fall in three groups:
#   1. from the candidate alone: WINUSB.SYS, WIN30FIX.COM, WINUCD.SYS, WINUSB.PDR,
#      WINMOUSE.DRV, WINSOUND.DRV, WINBEEP.DRV, WINWHEEL.EXE (its cursors drawn by the arrived
#      mkcur.py), WININFO.EXE, DSKBENCH.EXE, AUDTEST.EXE, INSTUSB.EXE, UNINUSB.EXE;
#   2. with WINUSB's icons, which did not arrive (binary; roadmap question 16): USBTREE.EXE,
#      WINCAM.EXE, WINMIX.EXE, WINGRP.EXE, WINDRVCI.DLL;
#   3. with the files record 0001 sends to rdc-usb-core and rdc-usb-function-drivers or leaves out,
#      which did not arrive here: WINUCORE.BIN, WINUSB.386, WINUSB.VXD.
# Groups 2 and 3 are built only when WINUSB_SRC names a clone of WINUSB: the missing files are
# read from it with git at the commit of the arrival (git archive), into obj\winusb\ref, and
# copied into the build's copy beside the candidate's files; the candidate's own files are never
# replaced. With WINUSB_SRC set, each output is also compared with the release binary tracked
# in that clone's bin folder at the same commit: its size, and, but for the VxDs, whether its
# bytes are the same (git hash-object against the release blob).
#
# -AlterJobs N: how many programs and altered copies run at once, over all steps (default 4; DOSJ
# takes precedence). The steps nothing waits for run beside this script (Later, below).
# -KeepGoing: a failed test does not stop the build at once, so that one build reports every test
# that fails; the build fails all the same.
# -Reuse: tests that passed in a build before are not run again where nothing they can read has
# changed. Such a build leaves no out\dos\build.ok, and no download can be made from it.
# -Full: everything is built and run, whatever RDCU_TEST_CACHE says; a release's build takes it.
# The seconds of each step are in obj\steps.txt, or in the file RDCU_STEP_TIMES names.
# See docs/testing/build-checks.md and design record 0044.
#
# Environment:
#   WATCOM      Open Watcom 2's installed tree, as WINUSB's build.sh has it (default: tools\watcom of
#               this repository, linked or unpacked there; one of the two is required)
#   NASM        nasm.exe (default: tools\nasm\nasm.exe of this repository)
#   PYTHON      Python 3 (default: python on PATH)
#   WINUSB_SRC  a clone of https://github.com/ages2001/WINUSB holding the arrival's commit
#               (optional; groups 2 and 3)
#   RDCU_CORE   rdc-usb-core's checkout for -Target src, when -CoreDir is not given
#               (default: tools\rdc-usb-core of this repository, else ..\rdc-usb-core beside it)
#   RDCU_CLASS  rdc-usb-function-drivers' checkout for -Target src, when -ClassDir is not given
#               (default: tools\rdc-usb-function-drivers of this repository, else
#               ..\rdc-usb-function-drivers beside it)
# A variable that is set wins; scripts\check-kits.py holds every script to the fallback in tools\.
#
# Both targets first run the text check (scripts\check-text.py; roadmap task 0.4, design record
# 0005, section 11), before any folder is deleted or copied and any tool is run: every tracked
# file, and every file git would add, ASCII with CRLF line endings; a failure stops the build.
# They then run the settings check (scripts\check-settings.py; task 0.5, section 12): every switch
# and setting a driver reads written by the installer and documented in docs\using; a failure
# stops the build the same way. The switches check (scripts\check-switches.py; task 12.1) follows
# it: the switches of the installer, the tools, the CD device and the loader, taken from their
# source, each documented in its program's section of docs\using; a failure stops the build too.
# Both targets then run the host tests of the arithmetic helpers (tests\arith; design record
# 0005, section 4), and link this repository's helpers (src\common\rdcuar32.asm,
# src\sound\rdcuar16.asm) where the C library's were linked, each driver's and core image's map
# then read for a C runtime library (roadmap task 0.14); the candidate's VxDs and 16-bit Windows
# modules are held to their import lists by scripts\check-imports.py after its self-tests (task
# 0.13). scripts/build.sh is the same build on Linux (task 0.12), kept in step with this one.
#
# Usage, from anywhere:  powershell -ExecutionPolicy Bypass -File scripts\build.ps1 [-Target T]
# Every tool's output is written to out\winusb\build.log; the script stops at the first
# failure. The summary lists each target with its size.
#
# -Target candidate   (the default) the build of candidate/winusb above
# -Target src         this repository's own code under src/: the DOS host's fourth milestone
#                     (design record 0002, sections 4.1 to 4.5): RDCUDOS.SYS by NASM from
#                     src\dos\rdcudos.asm, and RDCUCORE.BIN, the 32-bit image, by Open Watcom 2
#                     and NASM from src\dos\rdcuent.asm, rdcuswt.asm and the units of src\dos and
#                     src\common the image lists below, on rdc-usb-core's host contract (record
#                     0002, sections 4.47 to 4.47.5; RDCU_ON_CONTRACT, no unit of the core's interim
#                     seam), from rdc-usb-core's src\common\*.c, src\uhci\hcuhci.c, src\ohci\hcohci.c,
#                     src\ehci\hcehci.c, src\xhci\*.c (design record 0037) and the
#                     src\usb4 units of design record 0034, unmodified, read from its checkout
#                     (-CoreDir, else RDCU_CORE, else ..\rdc-usb-core) at the commit
#                     src\dos\core.commit names, and from rdc-usb-function-drivers' src\basic\storage
#                     (its unit core rdcumsco.c, card watch rdcumscw.c, slot layer rdcumssl.c
#                     and services rdcumssv.c), src\basic\hid, and src\common\rdcuclut.c,
#                     rdcuclsx.c and rdcuscmd.c (the helpers under the class-driver contract of its
#                     src\include: record 0002, sections 4.44 and 4.47.3)
#                     and src\basic\cdrom (its CD core, with the CD link and the MSCDEX half, src\common\rdcucdl.c and
#                     rdcucdx.c: record 0011, sections 3 and 4), unmodified, read from
#                     its checkout (-ClassDir, else RDCU_CLASS, else ..\rdc-usb-function-drivers) at
#                     the commit src\dos\class.commit names: for each checkout,
#                     the adapter, twin, class binding and glues are built from this repository's
#                     src\adapt (record 0040); the two moved suites run here with Open Watcom.
#                     The build verifies the dependency input trees against the named Git
#                     objects, allowing checkout line endings. A second image, the
#                     test build's, goes to out\dos\test beside the test RDCUDOS.SYS (and
#                     RDCUDOSF.SYS, the driver assembled with RDCU_TEST_INITFAIL, whose INIT fails
#                     after RDCUBOOT's stop: design record 0017, section 10.5.1): its only
#                     difference is the test setting RdcUsbOhciOutPackets 32 (rdcuos.c,
#                     RDCU_TEST_BUILD), which QEMU's OHCI needs for large writes. Compiled with the
#                     options and linked as WINUSB links its core image (format raw bin at
#                     80004000h), but with no library, so that an unresolved name stops the
#                     link (roadmap task 0.14); the objects in obj\dos, the outputs,
#                     the core's commit and their build.log in out\dos. Before the image, the PIT
#                     clock's model test (tests\dos-host\pitmodel.c with rdcupit.c, record 0002,
#                     section 4.4) is built for the build host and run, and so are the real-time
#                     clock's cross-check's (tests\dos-host\rtcmodel.c with rdcupit.c and rdcurtc.c,
#                     record 0002, section 4.22), the counter path's (tests\dos-host\tscmodel.c
#                     with rdcuplat.c, record 0002, section 4.43, and its altered copies by
#                     tscalter.py), the interrupt
#                     line table's (tests\dos-host\irqmodel.c, record 0004, and its altered
#                     copies by irqalter.py) and the key
#                     translation's (tests\dos-host\keymodel.c with src\common\rdcukey.c, record
#                     0003, sections 3.1 and 3.2), the communications driver's queues'
#                     (tests\dos-host\comqmodel.c with src\comm\rdcucomq.c, record 0016,
#                     section 5.4, and its altered copies by comqalter.py), the UARTs'
#                     (tests\dos-host\comumodel.c with src\comm\rdcucomu.c, record 0016,
#                     step 7a, and its altered copies by comualter.py), the UART interrupt
#                     entry (tests\arith\comisrtest.py, step 7b), the portable dispatch
#                     (tests\dos-host\comdmodel.c and comdalter.py, step 7e), the printer BIOS
#                     (tests\dos-host\complmodel.c and complalter.py, step 7c), the pool's
#                     (tests\dos-host\poolmodel.c with rdcuos.c, record 0002, section 2,
#                     and its altered copies by bigalter.py, record 0036, section 11.6),
#                     the table of the controllers left
#                     (tests\dos-host\hidemodel.c with rdcuos.c, record 0008, section 10), the
#                     interface's dispatch's
#                     (tests\dos-host\apimodel.c with src\common\rdcuapi.c, record 0007), the log's
#                     (tests\dos-host\lgxmodel.c with src\dos\rdculgx.c and the core's usblogx.c and
#                     usblogw.c, record 0007, section 16) and the
#                     CD link's and the MSCDEX half's (tests\dos-host\cdmodel.c with
#                     src\common\rdcucdl.c and rdcucdx.c, the CD core and rdc-usb-function-drivers'
#                     fake drive tests\host\rdcucdtf.c, record 0011, section 11), then the CD
#                     link's altered copies (tests\dos-host\cdalter.py); a
#                     failure stops the build; scripts\check-api.py holds src\include\rdcuapi.h
#                     and rdcuapi.inc to one list. RDCUCD.SYS, the CD device for MSCDEX, by
#                     NASM from src\cdrom\rdcucd.asm (record 0011, section 5). RDCUWAPI.COM, WINUSB's
#                     interface on INT 2Fh D4h for this driver, by NASM from src\dostools\rdcuwapi.asm
#                     after its host test (tests\dos-host\wapitest.py, record 0007, section 14). The two
#                     enhanced-mode VxDs and their dispatch model (record 0010, section 19.6.1)
#                     are built by scripts\build-win386.py into out\win. After the Windows
#                     programs it runs the installer's host tests (tests\installer\insttest.c with
#                     src\installer\rdcuedit.c, and tests\installer\winstest.c with
#                     src\installer\rdcuwins.c, record 0009) and builds RDCUINS.EXE and RDCUUNI.EXE
#                     from src\installer into out\dos; then the DOS tool's host test
#                     (tests\dostool\tooltest.c with src\dostools\rdcufmt.c, rdcufs.c, rdcudesc.c, rdculxf.c and
#                     rdcucall.c, record 0012) on tests\dostool\expected, its 16-bit build TOOLTEST.EXE into
#                     out\dos\test, and RDCUTRDO.EXE from src\dostools into out\dos, held to 64 KB on disk
#                     and 128 KB of conventional memory;
#                     then the disk read benchmark's host test (tests\dostool\bnchtest.c with
#                     src\dostools\rdcubrun.c, record 0020), its 16-bit build BNCHTEST.EXE into
#                     out\dos\test, and RDCUBNCH.EXE from src\dostools into out\dos;
#                     then the sound test program's host test (tests\dostool\audtest.c with
#                     src\dostools\rdcuawav.c and rdcuacfg.c, task 8.7) and its altered copies,
#                     its 16-bit build AUDTEST.EXE into out\dos\test;
#                     then the camera tool's frame files' host test (tests\dostool\camftest.c
#                     with src\dostools\rdcucamf.c, roadmap Phase 9) and its altered copies by
#                     camfalter.py, and the camera program's baseline JPEG decoder's host test
#                     (tests\wintools\jpegtest.c with src\wintools\rdcujpeg.c), each failure
#                     stopping the build;
#                     then the wheel helper's saved speed (tests\wintools\whltest.c on a model
#                     of the driver, and its altered copies by whlalter.py, record 0024,
#                     section 3.1); the USB Tree's host test (tests\wintools\treetest.c with
#                     src\wintools\rdcutrls.c and the DOS tool's formatting, record 0024), its
#                     16-bit build TREETEST.EXE into out\dos\test, and RDCUTR16.EXE from
#                     src\wintools into out\win, held to 96 KB, its imports checked; and
#                     RDCUBEEP.DRV, the Windows 3.0 sound driver of real and standard mode
#                     (design record 0035, section 6, step S6), from WINUSB 1.4-pre's
#                     src/win/winbeep.c by scripts\arrival\sound-ranges.json, after its pure
#                     parts' host test and their altered copies; and RDCUSND.DRV, the wave,
#                     MIDI and aux driver of standard mode (step S5), from WINUSB 1.4-pre's
#                     src/win/winsound.c by the same map, after its pure parts' host test and
#                     their altered copies; then the
#                     loader's boot sector, RDCUBS.BIN into out\dos\test by NASM from
#                     src\boot\rdcubs.asm, and its FAT reader src\boot\rdcubfat.inc in the
#                     harness tests\boot\fattest.asm, both run by tests\boot\boottest.py on
#                     its 386 interpreter and then in its altered copies (record 0017, section
#                     10.1); then the loader, RDCUBOOT.BIN into out\dos\test by NASM from
#                     src\boot\rdcuboot.asm, its CRC-32 written by scripts\bootcrc.py, run by
#                     tests\boot\ldrtest.py over the memory maps it gives and then in its
#                     altered copies (record 0017, section 10.2); since record 0017's step 3
#                     (section 10.3) with the core contract's version and NASM's map of its
#                     symbols in obj\boot, by which ldrtest.py answers its calls of the image;
#                     then the maker's host test (tests\dostool\mkbtest.c with
#                     src\dostools\rdcumkbs.c, record 0017, section 10.7) and its altered
#                     copies, its 16-bit build MKBTEST.EXE into out\dos\test, and RDCUMKB.EXE
#                     from src\dostools into out\dos, carrying RDCUBS.BIN as a C array
# -Target all         both
# -Target size        a quick check, no result of which is a build: only what compiles and links the
#                     two images of src, then the check that each fits the core window with the
#                     largest pool; no host test runs and nothing after the images is built

param([ValidateSet('candidate', 'src', 'all', 'size')][string]$Target = 'candidate',
    [string]$CoreDir = '', [string]$ClassDir = '', [int]$AlterJobs = 0, [switch]$KeepGoing,
    [switch]$Reuse, [switch]$Full)

$ErrorActionPreference = 'Stop'
if ($Full) {
    if ($Reuse) { throw '-Full runs everything: not with -Reuse' }
    $env:RDCU_TEST_CACHE = '0'
    $env:RDCU_REBUILD = '1'
}
$Repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$Commit = '931b07fed072d1234be0c9c70c0760d43a746722'
$Cand = Join-Path $Repo 'candidate\winusb'
$Obj = Join-Path $Repo 'obj\winusb'
$S = Join-Path $Obj 'src'
$Out = Join-Path $Repo 'out\winusb'
$Log = Join-Path $Out 'build.log'

# Kits: WATCOM wins when set; else the tree linked into tools\watcom.
if (-not $env:WATCOM) { $kitDir = Join-Path $Repo 'tools\watcom'; if (Test-Path -LiteralPath (Join-Path $kitDir 'binnt64\wcc386.exe')) { $env:WATCOM = $kitDir } }
if (-not $env:WATCOM -or -not (Test-Path (Join-Path $env:WATCOM 'binnt64\wcc386.exe'))) {
    throw 'Set WATCOM to the Open Watcom 2 tree, or put it in tools\watcom (binnt64\wcc386.exe not found).'
}
$W = $env:WATCOM
$Nasm = if ($env:NASM) { $env:NASM } else { Join-Path $Repo 'tools\nasm\nasm.exe' }
if (-not (Test-Path $Nasm)) { throw "NASM not found at $Nasm; set NASM or put nasm.exe in tools\nasm." }
$Py = if ($env:PYTHON) { $env:PYTHON } else { 'python' }
. (Join-Path $PSScriptRoot "altpar.ps1")
$AlterJobs = Get-AlterJobs $AlterJobs
$AltJ = @('--jobs', "$AlterJobs")
$env:PATH = "$W\binnt64;$W\binnt;$env:PATH"
$env:INCLUDE = "$W\h"

function Say($t) { Write-Host $t; LogLines $t }

# The log is written in the order of this script, whatever order the steps end in: the lines
# after a step that is still running (Later) wait in $LogWaits until it has ended.
$script:LogWaits = New-Object System.Collections.Generic.List[object]
function LogLines($lines) {
    if ($null -eq $lines) { return }
    if ($script:LogWaits.Count -gt 0) { $script:LogWaits.Add(@{ Lines = $lines }) }
    else { Add-Content -Encoding ASCII $Log $lines }
}

# Whether this target runs the step. -Target size: the compilers, the assembler, the linker and
# this repository's scripts alone
function StepRuns($exe, $a) {
    $Target -ne 'size' -or $exe -eq 'wcc386' -or $exe -eq 'wlink' -or $exe -eq $Nasm -or
        ($exe -eq $Py -and ($a -join ' ') -like "*$Repo\scripts\*")
}

# The seconds, exit code and end of each step, a line a step as they end, in obj\steps.txt (or the
# file RDCU_STEP_TIMES names), so that what a build's time goes to can be read.
$script:StepFile = $env:RDCU_STEP_TIMES
function StepTime($seconds, $rc, $exe, $a) {
    if ($script:StepFile) {
        Add-Content -Encoding ASCII $script:StepFile ('{0}|{1}|{2:HH:mm:ss}|{3}' -f
            ([double]$seconds).ToString('0.00', [Globalization.CultureInfo]::InvariantCulture), $rc, [DateTime]::Now, ("$exe " + ($a -join ' ')))
    }
}

function Run($exe) {
    $a = @($args | ForEach-Object { $_ })
    if (-not (StepRuns $exe $a)) { return }
    Take-Later
    LogLines ("> $exe " + ($a -join ' '))
    $since = [Diagnostics.Stopwatch]::StartNew()
    $ErrorActionPreference = 'Continue'
    $o = & $exe @a 2>&1 | ForEach-Object { "$_" }
    $rc = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    StepTime $since.Elapsed.TotalSeconds $rc $exe $a
    if ($o) { LogLines $o; $o | ForEach-Object { Write-Host "  $_" } }
    if ($rc -ne 0) { throw "$exe failed ($rc); see $Log" }
}

# RunTest: as Run, for a test or check that makes nothing a later step reads: with -KeepGoing the
# build goes on after one that failed, as after a step of Later, and fails at the next WaitLater.
function RunTest($exe) {
    $a = @($args | ForEach-Object { $_ })
    try { Run $exe @a } catch {
        if (-not $KeepGoing) { throw }
        Write-Host "FAILED: $_"
        $script:LaterFailed += "$_"
    }
}

# Later: as Run, for a step nothing after it waits for (a host test, its altered copies, a check).
# scripts\later.py runs it beside this script, up to -AlterJobs programs and copies at once, with
# the INCLUDE set here at the call. A step that takes --jobs shares those places among its copies.
# Every file the step reads must be complete at the call and stay as it is until WaitLater, and
# its work folder must be its own.
#   LaterFirst  of the steps waiting, these are started first: those that failed most often, and
#               the longest
#   LaterMakes  as LaterFirst, for a step that makes a file a LaterThen step reads, or whose work
#               folder one uses again
#   LaterThen   as LaterFirst, but started only when the last LaterMakes step has passed
# A step that failed stops the build at the next step of this script, or, with -KeepGoing, at the
# next WaitLater, so that one build reports every one of them. WaitLater waits for them all.
$script:LaterProc = $null
$script:LaterDir = Join-Path ([IO.Path]::GetTempPath()) ("rdcu-dosbuild-$PID-" + [Guid]::NewGuid().ToString('N').Substring(0, 8))
$script:LaterCount = 0
$script:LaterOpen = New-Object System.Collections.Generic.List[object]
$script:LaterFailed = @()
$script:LaterReused = 0
$script:MadeFailed = $false

function LaterSend($o) {
    $b = [Text.Encoding]::UTF8.GetBytes((ConvertTo-Json -Compress -Depth 4 $o) + "`n")
    $script:LaterProc.StandardInput.BaseStream.Write($b, 0, $b.Length)
    $script:LaterProc.StandardInput.BaseStream.Flush()
}

# This script holds one place while it compiles, and gives it up while it only waits. With one
# place alone there is nothing beside it: every step runs in its turn, as Run runs it.
$script:LaterPlace = $null
function HoldPlace {
    if ($null -ne $script:LaterPlace) { return }
    $env:RDCU_COPY_PLACES = "$AlterJobs;$($script:LaterDir)\places"
    try {
        New-Item -ItemType Directory -Force "$($script:LaterDir)\places" | Out-Null
        while ($null -eq ($script:LaterPlace = Open-AltParPlace)) { Start-Sleep -Milliseconds 20 }
    } finally { Remove-Item Env:RDCU_COPY_PLACES }
}
function FreePlace { if ($null -ne $script:LaterPlace) { $script:LaterPlace.Dispose(); $script:LaterPlace = $null } }

function LaterStart {
    New-Item -ItemType Directory -Force $script:LaterDir | Out-Null
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = (Get-Command -CommandType Application $Py | Select-Object -First 1).Path
    $psi.Arguments = "-I -B `"$Repo\scripts\later.py`" --folder `"$($script:LaterDir)`" --jobs $AlterJobs"
    $psi.WorkingDirectory = (Get-Location).ProviderPath
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardInput = $true
    HoldPlace
    $script:LaterProc = [System.Diagnostics.Process]::Start($psi)
}

function LaterStep([int]$weight, [int[]]$after, $exe, $a, [switch]$Fresh) {
    if (-not (StepRuns $exe $a)) { return }
    if ($AlterJobs -eq 1 -and -not $Reuse) {
        if ($after.Count -gt 0 -and $script:MadeFailed) {
            $script:LaterFailed += "not run, a step it needs failed: $exe $($a -join ' ')"
            return
        }
        $before = $script:LaterFailed.Count
        RunTest $exe @a
        if ($Fresh) { $script:MadeFailed = $script:LaterFailed.Count -gt $before }
        return
    }
    Take-Later
    if ($null -eq $script:LaterProc) { LaterStart }
    $script:LaterCount++
    $step = @{ Id = $script:LaterCount; Exe = $exe; Args = $a; Lines = $null; Rc = $null }
    LaterSend @{ id = $step.Id; argv = @("$exe") + @($a | ForEach-Object { "$_" }); include = "$env:INCLUDE"
        own = ($a -contains '--jobs' -or $a -contains '-AlterJobs'); weight = $weight; after = @($after); fresh = [bool]$Fresh }
    $script:LaterOpen.Add($step)
    $script:LogWaits.Add($step)
}
function Later($exe) { LaterStep 0 @() $exe @($args | ForEach-Object { $_ }) }
function LaterFirst($exe) { LaterStep 1 @() $exe @($args | ForEach-Object { $_ }) }
function LaterMakes($exe) { LaterStep 1 @() $exe @($args | ForEach-Object { $_ }) -Fresh; $script:LaterMade = $script:LaterCount }
function LaterThen($exe) { LaterStep 1 @($script:LaterMade) $exe @($args | ForEach-Object { $_ }) }

# -Reuse: a step that passed in a build before, with every file it can read the same, is not run
# again (scripts\later.py has the rule). For iteration only: the build leaves no build.ok.
function LaterReuse {
    $trees = @($CoreDir, $ClassDir)
    foreach ($t in @(@('RDCU_WINHID', 'rdc-winhid'), @('RDCU_PLATFORM', 'rdc-platform-drivers'))) {
        $d = [Environment]::GetEnvironmentVariable($t[0])
        if (-not $d) { $d = Join-Path $Repo "tools\$($t[1])" }
        if (-not (Test-Path -LiteralPath $d)) { $d = Join-Path $Repo "..\$($t[1])" }
        if (-not (Test-Path -LiteralPath $d)) { throw "no $($t[1]) checkout for -Reuse" }
        $trees += (Resolve-Path $d).Path
    }
    LaterSend @{ reuse = @{ folder = (Join-Path $Repo 'obj\later'); trees = $trees; tools = @($W, $Nasm) } }
}

# One of the checks before the build: run by $Py for every target, its lines kept for TextLog. It
# fails also when it writes to its error stream; $warns: only then, or when it could not be started.
function LaterCheck([string]$name, [bool]$warns, $a) {
    if ($null -eq $script:LaterProc) { LaterStart }
    $script:LaterCount++
    $step = @{ Id = $script:LaterCount; Exe = $Py; Args = $a; Lines = $null; Rc = $null; Name = $name; Warns = $warns }
    LaterSend @{ id = $step.Id; argv = @("$Py") + $a; own = $false; weight = 0; after = @(); strict = $true }
    $script:LaterOpen.Add($step)
    return $step
}

# The steps that have ended since the last look: their lines printed, and logged in their place.
function Take-Later([switch]$Quiet) {
    if ($null -eq $script:LaterProc) { return }
    foreach ($step in $script:LaterOpen.ToArray()) {
        $rcFile = Join-Path $script:LaterDir "$($step.Id).rc"
        if (-not [IO.File]::Exists($rcFile)) { continue }
        # another program (a virus scanner) can hold a new file for a moment: read at the next look
        try {
            $code, $seconds = ([IO.File]::ReadAllText($rcFile)).Trim() -split ' '
            $o = @([IO.File]::ReadAllLines((Join-Path $script:LaterDir "$($step.Id).out")))
        } catch [IO.IOException] {
            $step.Held = 1 + [int]$step.Held
            if ($step.Held -gt 100) { throw }
            Start-Sleep -Milliseconds 100
            continue
        }
        $step.Rc = [int]$code
        if ($o.Count -gt 0 -and $o[0] -like 'reused: *') { $script:LaterReused++ }
        $step.Lines = @("> $($step.Exe) " + ($step.Args -join ' ')) + $o
        [void]$script:LaterOpen.Remove($step)
        StepTime $seconds $step.Rc $step.Exe $step.Args
        $o | ForEach-Object { Write-Host "  $_" }
        if ($step.Rc -ne 0 -and $step.Name) {
            if (-not $step.Warns -or $step.Rc -in 124, 125) { $script:LaterFailed += "$($step.Name) failed ($($step.Rc)); nothing was built" }
        } elseif ($step.Rc -ne 0) {
            $script:LaterFailed += "$($step.Exe) failed ($($step.Rc)): $($step.Args -join ' '); see $Log"
            Write-Host "FAILED ($($step.Rc)): $($step.Exe) $($step.Args -join ' ')"
        }
    }
    while ($script:LogWaits.Count -gt 0 -and $null -ne $script:LogWaits[0].Lines) {
        Add-Content -Encoding ASCII $Log $script:LogWaits[0].Lines
        $script:LogWaits.RemoveAt(0)
    }
    if ($script:LaterOpen.Count -gt 0 -and $script:LaterProc.HasExited) {
        throw "scripts\later.py ended ($($script:LaterProc.ExitCode)) with $($script:LaterOpen.Count) steps open"
    }
    if (-not $Quiet -and -not $KeepGoing) { LaterVerdict }
}

function LaterVerdict {
    if ($script:LaterFailed.Count -eq 0) { return }
    $f = $script:LaterFailed
    $script:LaterFailed = @()
    if ($f.Count -gt 1) { $f += "$($f.Count) steps failed" }
    throw ($f -join "`n")
}

function WaitLater {
    FreePlace
    while ($script:LaterOpen.Count -gt 0) { Take-Later; if ($script:LaterOpen.Count -gt 0) { Start-Sleep -Milliseconds 100 } }
    LaterVerdict
    if ($null -ne $script:LaterProc) { HoldPlace }
}

# Every way out: the steps still running stopped with all they started, the lines that waited for
# them written to the log, the folder of their output deleted.
function LaterEnd {
    FreePlace
    if ($null -eq $script:LaterProc) { return }
    if ($script:LaterOpen.Count -eq 0) { try { LaterSend @{ end = $true } } catch { } }
    try { $script:LaterProc.StandardInput.Close() } catch { }
    if (-not $script:LaterProc.WaitForExit(60000)) { $script:LaterProc.Kill(); $script:LaterProc.WaitForExit() }
    foreach ($w in $script:LogWaits.ToArray()) {
        if ($null -eq $w.Lines) { $w.Lines = "> $($w.Exe) $($w.Args -join ' ')", 'stopped before its end' }
        if (Test-Path -LiteralPath (Split-Path $Log)) { Add-Content -Encoding ASCII $Log $w.Lines }
    }
    $script:LogWaits.Clear()
    $script:LaterOpen.Clear()
    $script:LaterProc = $null
    Remove-Item -Recurse -Force -LiteralPath $script:LaterDir -ErrorAction SilentlyContinue
}
trap {
    if ($script:LaterProc) {
        Write-Host "FAILED: $_"
        # with -KeepGoing the steps already given are let end, so that they are reported too
        FreePlace
        if ($KeepGoing) { try { while ($script:LaterOpen.Count -gt 0) { Take-Later -Quiet; Start-Sleep -Milliseconds 100 } } catch { } }
        $script:LaterFailed | ForEach-Object { Write-Host "also failed: $_" }
        LaterEnd
    }
    break
}

function Lnk($path, $lines) { $lines | Set-Content -Encoding ASCII $path }

# Run for the compile and link of a host test program (wcl386). With RDCU_TEST_CACHE=1 the program
# (and its map) is kept in obj\testcache, which no step deletes, with a stamp of its inputs
# (scripts\testcache.ps1), and is copied into place, not built, when the stamp is the same; without
# it, or with RDCU_REBUILD=1, the program is built as always. The cache is for iteration only:
# a result that is recorded comes from a build without it. The cache's cases
# (scripts\test-testcache.ps1) run before its first use in a build. See docs\build-and-test.md.
. (Join-Path $PSScriptRoot 'testcache.ps1')
$script:CacheCasesRun = $false
function RunTestCc($exe) {
    $a = @($args | ForEach-Object { $_ })
    if ($Target -eq 'size') { return }
    if ($env:RDCU_TEST_CACHE -ne '1') { Run $exe @a; return }
    if (-not $script:CacheCasesRun) {
        Run (Get-Process -Id $PID).Path -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'test-testcache.ps1')
        $script:CacheCasesRun = $true
    }
    $fe = ($a | Where-Object { $_ -like '-fe=*' } | Select-Object -First 1).Substring(4)
    $fm = @($a | Where-Object { $_ -like '-fm=*' } | ForEach-Object { $_.Substring(4) })
    $inc = @($a | Where-Object { $_ -like '-I*' } | ForEach-Object { $_.Substring(2) })
    $srcs = @($a | Where-Object { $_ -notlike '-*' })
    $cache = Join-Path $Repo 'obj\testcache'
    New-Item -ItemType Directory -Force $cache | Out-Null
    $c = Join-Path $cache (Split-Path -Leaf $fe)
    $cm = if ($fm.Count -gt 0) { "$c.map" } else { '' }
    $stamp = Get-TestStamp $exe $srcs $inc (($a | Where-Object { $_ -like '-*' }) -join ' ') -ToolDirs @("$W\binnt64", "$W\binnt")
    # The cached program's lock, taken by the reuse check, is held until the program checked
    # is copied into this build's own out\, where it is run, or until the program built is
    # cached and stamped, and let go on every path, a throw included.
    try {
        if (Test-TestReuse $c $stamp $cm -Hold) {
            Copy-Item -LiteralPath $c -Destination $fe -Force
            if ($cm -ne '') { Copy-Item -LiteralPath $cm -Destination $fm[0] -Force }
            LogLines ("> $exe " + (Split-Path -Leaf $fe) + ': reused (inputs unchanged)')
            return
        }
        $since = [DateTime]::UtcNow
        Run $exe @a
        # Run throws on a failed build; an image older than the build, which it could not
        # replace, is a failed build too, and is neither cached nor stamped.
        if (-not (Test-TestBuilt $fe $since 0)) { throw "$exe did not write $fe; see $Log" }
        Copy-Item -LiteralPath $fe -Destination $c -Force
        if ($cm -ne '') { Copy-Item -LiteralPath $fm[0] -Destination $cm -Force }
        Set-TestStamp $c $stamp $since 0 $cm -Hold
    } finally {
        Exit-TestLock $c
    }
}

# The checks before the build, once a build, before any folder is deleted or copied and any
# compiler is run. They do not depend on each other and run side by side; one that fails, or cannot
# be started, stops the build with the outputs of the build before left as they were. Their lines
# go into each target's log once that log is begun (TextLog).
#   text      every file git tracks or would add (roadmap task 0.4; design record 0005, section 11)
#   settings  every switch and setting a driver reads written by the installer and documented in
#             docs\using (roadmap task 0.5; design record 0005, section 12)
#   DOS INI   the generated DOS INI files and the pinned core and class settings
#   switches  those of the installer and uninstaller, the Uninstall item's program, the wheel
#             helper, the DOS tools, the CD device and the loader's RDCUBOOT.CFG, taken from their
#             source, each documented in its program's section of docs\using, and each section held
#             to the switches of its program (roadmap task 12.1)
#   lists     the roadmap's sentence of ticked tasks agrees with its ticked lines; the status lint
#             after it only warns
#   titles    every program's title is "RDC <program> <version>"
#   kits      every script that reads a kit or a checkout from the environment also looks in tools\
#             when the variable is not set
#   key log   scripts\check-keylog.py, with its self-test before the source scan
#   kbc       the keyboard controller commands of src, in every target
#   hand-over the hand-over offer's structure held to its version (design record 0010, section 19)
#   then the manual held to its assembly, the page check and the matrix (design record 0048,
#   section 10.7), and the timer entry's request and result numbers with every copy of them
# The download's test and the manual's test (design record 0048, section 10.7) take the longest and
# judge nothing the images are made from: but for -Target size, which has no steps beside it, they
# are begun with the build and run beside it (TextLog).
$ClassArg = @(if ($ClassDir -and $Target -ne 'candidate') { '--class-dir', $ClassDir })
$FirstChecks = @(
    @{ Name = 'the text check'; Args = @('scripts\check-text.py') }
    @{ Name = 'the settings check'; Args = @('scripts\check-settings.py') + $ClassArg }
    if ($Target -ne 'candidate') {
        @{ Name = 'the DOS INI drift check'
            Args = @('scripts\check-ini-template.py', '--shipping-only') + $ClassArg + @(if ($CoreDir) { '--core', $CoreDir }) }
    }
    @{ Name = 'the switches check'; Args = @('scripts\check-switches.py') }
    @{ Name = 'the lists check'; Args = @('scripts\check-lists.py', '--check') }
    @{ Name = 'the status lint'; Args = @('scripts\check-lists.py', '--lint'); Warns = $true }
    @{ Name = 'the titles check'; Args = @('scripts\check-titles.py') }
    @{ Name = 'the kit check'; Args = @('scripts\check-kits.py') }
    @{ Name = 'the key log check'; Args = @('scripts\check-keylog.py') + $(if ($Target -eq 'candidate') { @('--src-only') } else { $ClassArg }) }
    @{ Name = 'the kbc check'; Args = @('scripts\check-kbc.py') }
    @{ Name = 'the hand-over layout check'; Args = @('scripts\check-handover.py') }
    if ($Target -eq 'size') {
        @{ Name = 'the download''s test'; Args = @('tests\dist\disttest.py') }
        @{ Name = 'the manual''s test'; Args = @('tests\using\usingtest.py') }
    }
    @{ Name = 'the manual''s check'; Args = @('scripts\rdcu-manual.py', '--check') }
    @{ Name = 'the page check'; Args = @('scripts\check-using.py') }
    @{ Name = 'the matrix check'; Args = @('scripts\rdcu-matrix.py', '--check') }
    @{ Name = 'the timer request check'; Args = @('scripts\check-timer-requests.py') }
)
foreach ($c in $FirstChecks) {
    if (-not (Test-Path -LiteralPath "$Repo\$($c.Args[0])")) { throw "$($c.Name) ($($c.Args[0])) is not in this tree; nothing was built" }
    $c.Step = LaterCheck $c.Name ([bool]$c.Warns) (@('-I', '-B', "$Repo\$($c.Args[0])") + @($c.Args | Select-Object -Skip 1))
}
WaitLater

$script:LongDone = $Target -eq 'size'
function TextLog {
    foreach ($c in $FirstChecks) { Add-Content -Encoding ASCII $Log $c.Step.Lines }
    if ($script:LongDone) { return }
    $script:LongDone = $true
    Later $Py -I -B "$Repo\scripts\later.py" --self-test
    Later $Py -I -B "$Repo\tests\dist\disttest.py"
    Later $Py -I -B "$Repo\tests\using\usingtest.py"
}

# The host tests of this repository's arithmetic helpers (design record 0005, section 4), run
# once a build, before any image that links them: src\common\rdcuar32.asm and the image's own
# 64-bit arithmetic (src\dos\rdcuq64.c, rdcuqdiv.c) in tests\arith\ar32test.c, built for the
# build host with the vectors tests\arith\arvec.py writes, its map read to show that the
# helpers it called are rdcuar32.asm's and none of the C library's; and src\sound\rdcuar16.asm
# on arvec.py's 8086 interpreter. A failure stops the build.
$script:ArithDone = $false
function ArithTests {
    if ($script:ArithDone -or $Target -eq 'size') { return }
    $AO = Join-Path $Repo 'obj\arith'
    $TA = Join-Path $Repo 'tests\arith'
    if (Test-Path $AO) { Remove-Item -Recurse -Force $AO }
    New-Item -ItemType Directory -Force $AO | Out-Null
    Run $Py -B "$TA\arvec.py" header "$AO\ar32vec.h"
    Run $Nasm -f obj -o "$AO\rdcuar32.obj" "$Repo\src\common\rdcuar32.asm"
    Run $Nasm -f obj -o "$AO\ar32reg.obj" "$TA\ar32reg.asm"
    $saved = $env:INCLUDE
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\dos" "-I$AO" "-fo=$AO\" "-fe=$AO\ar32test.exe" "-fm=$AO\ar32test.map" "$TA\ar32test.c" "$AO\rdcuar32.obj" "$AO\ar32reg.obj"
    $env:INCLUDE = $saved
    NoRuntimeHelpers "$AO\ar32test.map"
    if (-not (Select-String -Quiet -SimpleMatch 'rdcuar32.obj' "$AO\ar32test.map")) { throw "$AO\ar32test.map names no rdcuar32.obj" }
    RunTest "$AO\ar32test.exe"
    Run $Nasm -f bin -DRDCU_AR_FLAT -o "$AO\rdcuar16.bin" "$Repo\src\sound\rdcuar16.asm"
    RunTest $Py -B "$TA\arvec.py" test16 "$AO\rdcuar16.bin"
    $script:ArithDone = $true
}

# No module of a C runtime library in a map (roadmap task 0.14): $all also refuses a library
# named at all, for a driver or core image; without it only the library's arithmetic helpers
# (the modules i8m, i8d, i8s, i4m and i4d) are refused, for the host test, which links the library otherwise.
# The map is named literally (a name with [ or ] is not a pattern that matches no file) and must
# be a file; a map that cannot be read stops the build (design record 0005, section 3.3)
function NoRuntimeHelpers($map, [switch]$all) {
    if ($Target -eq 'size' -and -not (Test-Path -LiteralPath $map)) { return }
    $pat = if ($all) { 'clib[0-9a-z]*\.lib' } else { 'clib[0-9a-z]*\.lib\((i8[mds]|i4[md])\)' }
    if (-not $map -or -not (Test-Path -LiteralPath $map -PathType Leaf)) {
        throw "$map is not a readable map; the C runtime check cannot read it"
    }
    $hit = @(Select-String -ErrorAction Stop -Pattern $pat -LiteralPath $map)
    if ($hit.Count -gt 0) { throw "$map links a C runtime library module: $($hit[0].Line.Trim())" }
    LogLines "no C runtime library module in $map"
}

# ---- the target src: src/dos, the DOS host's third milestone
if ($Target -ne 'candidate') {
    $DS = Join-Path $Repo 'src\dos'
    $PoolBound = Select-String -Path "$DS\rdcuikey.inc" -Pattern '^RDCU_INI_DOSPOOLKB_MAX\s+equ\s+(\d+)'
    if (-not $PoolBound) { throw 'No DOS pool bound in src/dos/rdcuikey.inc.' }
    $PoolMaxKb = $PoolBound.Matches[0].Groups[1].Value
    $PoolDef = "-DRDCU_POOL_MAX_KB=$PoolMaxKb"
    $TestPoolMost = 6592        # the test image's own most (docs/testing/build-checks.md)
    $DO = Join-Path $Repo 'obj\dos'
    $DOut = Join-Path $Repo 'out\dos'
    # -Target size: folders of its own, so that a build made before is left as it is
    if ($Target -eq 'size') { $DO = Join-Path $Repo 'obj\dossize'; $DOut = Join-Path $Repo 'out\dossize' }
    foreach ($d in $DO, $DOut) { if (Test-Path $d) { Remove-Item -Recurse -Force $d } }
    New-Item -ItemType Directory -Force $DO, $DOut | Out-Null
    $Log = Join-Path $DOut 'build.log'
    "build of src/dos" | Set-Content -Encoding ASCII $Log
    if (-not $script:StepFile) {
        $script:StepFile = Join-Path $Repo 'obj\steps.txt'
        if (Test-Path $script:StepFile) { Remove-Item $script:StepFile }
    }
    TextLog
    # rdc-usb-core: its checkout, and the commit src\dos\core.commit names
    if ($CoreDir -eq '') { $CoreDir = if ($env:RDCU_CORE) { $env:RDCU_CORE } elseif (Test-Path -LiteralPath (Join-Path $Repo 'tools\rdc-usb-core\src\include\rdcuhost.h')) { Join-Path $Repo 'tools\rdc-usb-core' } else { Join-Path $Repo '..\rdc-usb-core' } }
    if (-not (Test-Path (Join-Path $CoreDir 'src\include\rdcuhost.h'))) {
        throw "No rdc-usb-core at $CoreDir (src\include\rdcuhost.h; -CoreDir or RDCU_CORE)."
    }
    $CoreDir = (Resolve-Path $CoreDir).Path
    $expected = & $Py -I -B "$Repo\scripts\rdcu-package.py" --verify core --tree "$CoreDir"
    if ($LASTEXITCODE -ne 0) { throw 'Core pin verification failed.' }
    $expected | Set-Content -Encoding ASCII (Join-Path $DOut 'core.commit.built')
    Run $Py -I -B "$Repo\scripts\gen-ini-template.py" --core "$CoreDir" --test
    # the ASM4242's SMBIOS route (design record 0034, section 11.5; question 965): built where the
    # core holds its SMBIOS half, src\usb4\cm_oscs.c (its task 5.7; the pin holds it from lane D0b,
    # section 11.7), else left out
    $OscSm = Test-Path -LiteralPath (Join-Path $CoreDir 'src\usb4\cm_oscs.c')
    Say "the ASM4242's SMBIOS route $(if ($OscSm) { 'built: the core holds src\usb4\cm_oscs.c' } else { 'left out: the core holds no src\usb4\cm_oscs.c' })"
    # rdc-usb-function-drivers: its checkout, and the commit src\dos\class.commit names (record 0002, section 4.5)
    if ($ClassDir -eq '') { $ClassDir = if ($env:RDCU_CLASS) { $env:RDCU_CLASS } elseif (Test-Path -LiteralPath (Join-Path $Repo 'tools\rdc-usb-function-drivers\src\basic\storage\rdcumsco.c')) { Join-Path $Repo 'tools\rdc-usb-function-drivers' } else { Join-Path $Repo '..\rdc-usb-function-drivers' } }
    if (-not (Test-Path (Join-Path $ClassDir 'src\basic\storage\rdcumsco.c'))) {
        throw "No rdc-usb-function-drivers at $ClassDir (src\basic\storage\rdcumsco.c; -ClassDir or RDCU_CLASS)."
    }
    $ClassDir = (Resolve-Path $ClassDir).Path
    $cexpected = & $Py -I -B "$Repo\scripts\rdcu-package.py" --verify class --tree "$ClassDir"
    if ($LASTEXITCODE -ne 0) { throw 'Class pin verification failed.' }
    $cexpected | Set-Content -Encoding ASCII (Join-Path $DOut 'class.commit.built')
    if ($Reuse -and $Target -ne 'size') { LaterReuse }
    RunTest $Py -I -B "$Repo\scripts\check-types.py" --class "$ClassDir" --core "$CoreDir"
    Later powershell -NoProfile -ExecutionPolicy Bypass -File "$Repo\scripts\test-ctadapt.ps1" -Compiler ow -CoreDir "$CoreDir" -ClassDir "$ClassDir" -AlterJobs $AlterJobs -Rebuild
    Later powershell -NoProfile -ExecutionPolicy Bypass -File "$Repo\scripts\test-ctglue.ps1" -Compiler ow -CoreDir "$CoreDir" -ClassDir "$ClassDir" -AlterJobs $AlterJobs -Rebuild
    # the PIT clock's model test on the build host (record 0002, section 4.4)
    $TD = Join-Path $Repo 'tests\dos-host'
    $savedInclude = $env:INCLUDE
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_PIT_MODEL "-I$TD" "-fo=$DO\" "-fe=$DO\pitmodel.exe" "$TD\pitmodel.c" "$DS\rdcupit.c"
    $env:INCLUDE = $savedInclude
    Later "$DO\pitmodel.exe"
    # the real-time clock's cross-check's model test on the build host (record 0002, section 4.22)
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_PIT_MODEL -DRDCU_RTC_MODEL "-I$TD" "-fo=$DO\" "-fe=$DO\rtcmodel.exe" "$TD\rtcmodel.c" "$DS\rdcupit.c" "$DS\rdcurtc.c"
    $env:INCLUDE = $savedInclude
    Later "$DO\rtcmodel.exe"
    # the counter path's model test on the build host, rdcuplat.c's calibration, clock and wait (record 0002, section 4.43), and its altered copies
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$DS" "-fo=$DO\" "-fe=$DO\tscmodel.exe" "$TD\tscmodel.c"
    Later "$DO\tscmodel.exe"
    # the altered copies built optimised (-ox): each runs the model up to its first failure,
    # some nearly to its end, and unoptimised such a copy takes as long as the model's own run
    LaterFirst $Py -B "$TD\tscalter.py" @AltJ --src "$DS\rdcuplat.c" --work "$DO\tscalter" -- wcl386 -q -bt=nt -l=nt -w0 -ox "-I{inc}" "-I$DS" "-fo={inc}\" "-fe={exe}" "$TD\tscmodel.c"
    $env:INCLUDE = $savedInclude
    # the interrupt line table's model test on the build host (design record 0004, stage 1)
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_IRQ_MODEL "-I$TD" "-I$DS" "-fo=$DO\" "-fe=$DO\irqmodel.exe" "$TD\irqmodel.c" "$DS\rdcuirq.c"
    Later "$DO\irqmodel.exe"
    # and its altered C and shell copies (record 0004, sections 14.7 and 15.1)
    Later $Py -B "$TD\irqalter.py" @AltJ --src "$DS\rdcuirq.c" --nasm $Nasm --work "$DO\irqalter" -- wcl386 -q -bt=nt -l=nt -w0 -DRDCU_IRQ_MODEL "-I$TD" "-I$DS" "-fo={dir}\" "-fe={exe}" "$TD\irqmodel.c" "{src}"
    $env:INCLUDE = $savedInclude
    # the Thunderbolt and USB4 host interfaces and the hot plug's ports found in the scan (design
    # record 0034, sections 2 and 5, lane D1): rdcutbd.c with rdc-usb-core's src\usb4\tbt_hw.c,
    # whose TbtHwMatch it asks, the core's folders before src\dos; and its altered copies, each of
    # which tbdmodel.c must fail
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$CoreDir\src\include" "-I$CoreDir\src\usb4" "-I$DS" "-fo=$DO\" "-fe=$DO\tbdmodel.exe" "$TD\tbdmodel.c" "$DS\rdcutbd.c" "$CoreDir\src\usb4\tbt_hw.c"
    Later "$DO\tbdmodel.exe"
    Later $Py -B "$TD\tbdalter.py" @AltJ --src "$DS\rdcutbd.c" --work "$DO\tbdalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$CoreDir\src\include" "-I$CoreDir\src\usb4" "-I$DS" "-fo={dir}\" "-fe={exe}" "$TD\tbdmodel.c" "{src}" "$CoreDir\src\usb4\tbt_hw.c"
    $env:INCLUDE = $savedInclude
    # the services of rdc-usb-core's host contract for the handles of its rdcutbt.h, and their
    # work contexts (design record 0034, sections 3.1 and 3.2, lane D2): svcmodel.c over a model
    # of rdcuplt.h, with the image's own switch (rdcuswt.asm); svcfab.c, the core's adapter and
    # its tier A over them on the core's fake fabric (tests\xhci98\u4_fakefab.c); and
    # svcalter.py's altered copies of rdcutsv.c and rdcuctx.c, each of which svcmodel.c must
    # fail. The core's folders on the include path and not src\dos (question 873)
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run $Nasm -f obj -o "$DO\swthost.obj" "$DS\rdcuswt.asm"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$CoreDir\src\include" "-fo=$DO\" "-fe=$DO\svcmodel.exe" "$TD\svcmodel.c" "$DS\rdcutsv.c" "$DS\rdcuctx.c" "$DO\swthost.obj"
    Later "$DO\svcmodel.exe"
    # and on the contract (question 919): rdcutsv.c's own names behind tsvfwd.c, a model of the
    # host's one service set, which defines every one of the twenty, so that the link is the check
    New-Item -ItemType Directory -Force "$DO\svccon" | Out-Null
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_ON_CONTRACT "-I$CoreDir\src\include" "-fo=$DO\svccon\" "-fe=$DO\svccon\svcmodel.exe" "$TD\svcmodel.c" "$TD\tsvfwd.c" "$DS\rdcutsv.c" "$DS\rdcuctx.c" "$DO\swthost.obj"
    Later "$DO\svccon\svcmodel.exe"
    Later $Py -B "$TD\svcalter.py" @AltJ --src $DS --work "$DO\svcalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$CoreDir\src\include" "-fo={dir}\" "-fe={exe}" "$TD\svcmodel.c" "{tsv}" "{ctx}" "$DO\swthost.obj"
    $fab = @('rdcutbt', 'tbt_u4cm', 'tbt_xdp', 'tbt_hw', 'tbt_icm', 'tbt_ring', 'cm_live', 'cm_vals', 'rdcutbv', 'cm_status' | ForEach-Object { "$CoreDir\src\usb4\$_.c" })
    New-Item -ItemType Directory -Force "$DO\svcfab" | Out-Null
    RunTestCc wcl386 -q -bt=nt -l=nt -w0 "-I$CoreDir\src\include" "-I$CoreDir\src\usb4" "-I$CoreDir\tests\xhci98" "-fo=$DO\svcfab\" "-fe=$DO\svcfab.exe" "$TD\svcfab.c" "$DS\rdcutsv.c" "$DS\rdcuctx.c" "$DO\swthost.obj" @fab "$CoreDir\tests\xhci98\u4_fakefab.c"
    Later "$DO\svcfab.exe"
    # rdcuplt.h on the DOS host (design record 0034, sections 3.1 and 3.2): tplmodel.c fakes
    # every host call rdcutpl.c makes and holds the wrappers' answers and bounds
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$DS" "-I$CoreDir\src\include" "-fo=$DO\" "-fe=$DO\tplmodel.exe" "$TD\tplmodel.c" "$DS\rdcutpl.c"
    Later "$DO\tplmodel.exe"
    Later $Py -B "$TD\logmodel.py" --dos "$DS" --work "$DO\logmodel" -- wcl386 -q -bt=nt -l=nt -wx -we "-I$DS" "-I$CoreDir\src\include" "-fo={dir}\" "-fe={exe}" "$TD\logmodel.c" "{src}"
    # the connection managers on DOS (design record 0034, section 11.3, lane D3): tbmodel.c,
    # rdcutb.c with rdcutbd.c, rdcutsv.c and rdcuctx.c over the core's adapter, tier A and hot
    # plug on its fake fabric and its firmware model; and tbalter.py's altered copies of
    # rdcutb.c, each of which tbmodel.c must fail, linked with the objects of the first build
    $tbu = @('rdcutbt', 'rdcupcihp', 'tbt_pcihp', 'tbt_brnum', 'tbt_topo', 'tbt_u4cm', 'tbt_xdp', 'tbt_hw', 'tbt_icm', 'tbt_ring', 'cm_live', 'cm_vals', 'rdcutbv', 'cm_status')
    $tbs = @($tbu | ForEach-Object { "$CoreDir\src\usb4\$_.c" })
    New-Item -ItemType Directory -Force "$DO\tbmodel" | Out-Null
    # Run, not RunTestCc: tbalter.py links its copies with this build's objects, which a cached
    # executable would not leave
    # (rdcuhp.c, the hot plug's side, linked with them: lane D4; src\common\rdcutbn.c, the view's
    # converter: lane D6)
    Run wcl386 -q -bt=nt -l=nt -w0 "-I$CoreDir\src\include" "-I$CoreDir\src\usb4" "-I$CoreDir\tests\xhci98" "-I$Repo\src\include" "-I$Repo\src\common" "-fo=$DO\tbmodel\" "-fe=$DO\tbmodel.exe" "$TD\tbmodel.c" "$DS\rdcutb.c" "$DS\rdcutbo.c" "$DS\rdcutbd.c" "$DS\rdcutsv.c" "$DS\rdcuhp.c" "$DS\rdcuctx.c" "$Repo\src\common\rdcutbn.c" "$DO\swthost.obj" @tbs "$CoreDir\tests\xhci98\u4_fakefab.c"
    Later "$DO\tbmodel.exe"
    $tbo = @('tbmodel', 'rdcutbo', 'rdcutbd', 'rdcutsv', 'rdcuhp', 'rdcuctx', 'rdcutbn', 'u4_fakefab' | ForEach-Object { "$DO\tbmodel\$_.obj" }) + @($tbu | ForEach-Object { "$DO\tbmodel\$_.obj" })
    Later $Py -B "$TD\tbalter.py" @AltJ --src $DS --work "$DO\tbalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$CoreDir\src\include" "-I$CoreDir\src\usb4" "-I$Repo\src\common" "-fo={dir}\" "-fe={exe}" "{tb}" @tbo "$DO\swthost.obj"
    # the Thunderbolt and USB4 view's converter (design record 0034, sections 7.1 and 11.6, lane
    # D6): tbnmodel.c, src\common\rdcutbn.c over views built in memory, with rdc-usb-core's
    # rdcutbt.h (its view from contract 0.17; before it, the host node alone); and tbnalter.py's
    # altered copies of rdcutbn.c, each of which tbnmodel.c must fail (those of the view only
    # where the core has it)
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$CoreDir\src\include" "-I$Repo\src\include" "-I$Repo\src\common" "-fo=$DO\" "-fe=$DO\tbnmodel.exe" "$TD\tbnmodel.c" "$Repo\src\common\rdcutbn.c"
    Later "$DO\tbnmodel.exe"
    Later $Py -B "$TD\tbnalter.py" @AltJ --src "$Repo\src\common\rdcutbn.c" --work "$DO\tbnalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$CoreDir\src\include" "-I$Repo\src\include" "-I$Repo\src\common" "-fo={dir}\" "-fe={exe}" "$TD\tbnmodel.c" "{src}"
    # the second options word's switches to the two settings tables (design record 0034,
    # section 6, lane D5): rdcutbo.c, pure; and its altered copies, each of which
    # tbomodel.c must fail
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$DS" "-fo=$DO\" "-fe=$DO\tbomodel.exe" "$TD\tbomodel.c" "$DS\rdcutbo.c"
    Later "$DO\tbomodel.exe"
    Later $Py -B "$TD\tboalter.py" @AltJ --src "$DS\rdcutbo.c" --work "$DO\tboalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$DS" "-fo={dir}\" "-fe={exe}" "$TD\tbomodel.c" "{src}"
    # whether the BIOS uses a USB controller, read at INIT under /WIN (design record 0010, section
    # 19.8): rdcubusb.c over the model's own configuration space and registers, and its altered copies
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_BUSB_MODEL "-I$DS" "-fo=$DO\" "-fe=$DO\busbmodel.exe" "$TD\busbmodel.c" "$DS\rdcubusb.c"
    Later "$DO\busbmodel.exe"
    Later $Py -B "$TD\busbalter.py" @AltJ --src "$DS\rdcubusb.c" --work "$DO\busbalter" -- wcl386 -q -bt=nt -l=nt -w0 -DRDCU_BUSB_MODEL "-I$DS" "-fo={dir}\" "-fe={exe}" "$TD\busbmodel.c" "{src}"
    # PCI Express hot plug on DOS (design record 0034, section 11.4, lane D4): hpmodel.c, rdcuhp.c
    # with rdcutsv.c and rdcuctx.c over the core's hot plug and the configuration space its own
    # host test models (tests\host\test_pcihp.c, its model alone); and hpalter.py's altered
    # copies of rdcuhp.c, each of which hpmodel.c must fail, linked with the objects of the first
    # build
    $hpu = @('rdcupcihp', 'tbt_pcihp', 'tbt_brnum', 'tbt_topo')
    $hps = @($hpu | ForEach-Object { "$CoreDir\src\usb4\$_.c" })
    New-Item -ItemType Directory -Force "$DO\hpmodel" | Out-Null
    Run wcl386 -q -bt=nt -l=nt -w0 "-I$CoreDir\src\include" "-I$CoreDir\src\usb4" "-I$CoreDir\tests\xhci98" "-I$CoreDir\tests\host" "-fo=$DO\hpmodel\" "-fe=$DO\hpmodel.exe" "$TD\hpmodel.c" "$DS\rdcuhp.c" "$DS\rdcutsv.c" "$DS\rdcuctx.c" "$DO\swthost.obj" @hps
    Later "$DO\hpmodel.exe"
    $hpo = @('hpmodel', 'rdcutsv', 'rdcuctx' | ForEach-Object { "$DO\hpmodel\$_.obj" }) + @($hpu | ForEach-Object { "$DO\hpmodel\$_.obj" })
    LaterFirst $Py -B "$TD\hpalter.py" @AltJ --src $DS --work "$DO\hpalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$CoreDir\src\include" "-I$CoreDir\src\usb4" "-fo={dir}\" "-fe={exe}" "{hp}" @hpo "$DO\swthost.obj"
    # the NVMe disks (design record 0052, section 15): the command core on the controller model
    # (tests\nvme\nvtest.c, nvmodel.c over src\nvme\rdcunvc.c and rdcunvs.c) and nvalter.py's
    # altered copies of the core; then the DOS host and the block glue (nvdtest.c over
    # rdcunvd.c, rdcunvb.c, the core, rdcuctx.c and the model) and nvdalter.py's altered copies
    # of rdcunvd.c and rdcunvb.c, linked with the objects of the first build
    $NvT = "$Repo\tests\nvme"
    New-Item -ItemType Directory -Force "$DO\nvtest", "$DO\nvdtest" | Out-Null
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$DS" "-I$Repo\src\nvme" "-I$NvT" "-fo=$DO\nvtest\" "-fe=$DO\nvtest.exe" "$NvT\nvtest.c" "$NvT\nvmodel.c" "$Repo\src\nvme\rdcunvc.c" "$Repo\src\nvme\rdcunvs.c"
    Later "$DO\nvtest.exe"
    LaterFirst $Py -B "$NvT\nvalter.py" @AltJ --src "$Repo\src\nvme" --work "$DO\nvalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$DS" "-I$Repo\src\nvme" "-I$NvT" "-fo={dir}\" "-fe={exe}" "$NvT\nvtest.c" "$NvT\nvmodel.c" "{s}" "{c}"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$DS" "-I$Repo\src\nvme" "-I$Repo\src\common" "-I$NvT" "-fo=$DO\nvdtest\" "-fe=$DO\nvdtest.exe" "$NvT\nvdtest.c" "$NvT\nvmodel.c" "$DS\rdcunvd.c" "$Repo\src\nvme\rdcunvb.c" "$Repo\src\nvme\rdcunvc.c" "$Repo\src\nvme\rdcunvs.c" "$DS\rdcuctx.c" "$DO\swthost.obj"
    Later "$DO\nvdtest.exe"
    $nvdo = @('nvdtest', 'nvmodel', 'rdcunvc', 'rdcunvs', 'rdcuctx' | ForEach-Object { "$DO\nvdtest\$_.obj" })
    LaterFirst $Py -B "$NvT\nvdalter.py" @AltJ --src $Repo --work "$DO\nvdalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$DS" "-I$Repo\src\nvme" "-I$Repo\src\common" "-I$NvT" "-fo={dir}\" "-fe={exe}" "{d}" "{b}" @nvdo "$DO\swthost.obj"
    # the ASM4242's platform handover on DOS (design record 0034, section 11.5, lane D7):
    # oscmodel.c, rdcuosc.c over rdc-usb-core's ACPI half (cm_osc.c, cm_oscc.c) and, where the
    # core holds it, its SMBIOS half (cm_oscs.c, RDCU_OSCS), in the core's qemu flavour, with the
    # emulator's three SSDTs written by oscemu.py from the core's own host test into the object
    # folder; and oscalter.py's altered copies of rdcuosc.c, each of which oscmodel.c must fail,
    # linked with the core's objects of the first build
    $oscu = @('cm_osc', 'cm_oscc') + @(if ($OscSm) { 'cm_oscs' })
    $oscd = @('-DXHCI_FLAVOUR_QEMU', '-DRDCU_OSC_MODEL') + @(if ($OscSm) { '-DRDCU_OSCS' })
    New-Item -ItemType Directory -Force "$DO\oscmodel" | Out-Null
    Run $Py -B "$TD\oscemu.py" --core $CoreDir --out "$DO\oscmodel\oscemu.h"
    Run wcl386 -q -bt=nt -l=nt -w0 @oscd "-I$CoreDir\src\include" "-I$CoreDir\src\usb4" "-I$DO\oscmodel" "-fo=$DO\oscmodel\" "-fe=$DO\oscmodel.exe" "$TD\oscmodel.c" "$DS\rdcuosc.c" @($oscu | ForEach-Object { "$CoreDir\src\usb4\$_.c" })
    Later "$DO\oscmodel.exe"
    $osco = @($oscu | ForEach-Object { "$DO\oscmodel\$_.obj" })
    Later $Py -B "$TD\oscalter.py" @AltJ --src $DS --work "$DO\oscalter" @(if ($OscSm) { '--smbios' }) -- wcl386 -q -bt=nt -l=nt -w0 @oscd "-I$CoreDir\src\include" "-I$CoreDir\src\usb4" "-I$DO\oscmodel" "-fo={dir}\" "-fe={exe}" "$TD\oscmodel.c" "{osc}" @osco
    $env:INCLUDE = $savedInclude
    # the key translation's model test on the build host (design record 0003, sections 3.1 and 3.2)
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$DS" "-fo=$DO\" "-fe=$DO\keymodel.exe" "$TD\keymodel.c" "$Repo\src\common\rdcukey.c"
    $env:INCLUDE = $savedInclude
    Later "$DO\keymodel.exe"
    # the pointer speed's model test on the build host (design record 0003, section 6.2): the
    # percentage's scaling and the remainders it keeps, one for each axis
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$DS" "-fo=$DO\" "-fe=$DO\spdmodel.exe" "$TD\spdmodel.c" "$Repo\src\common\rdcuspd.c"
    $env:INCLUDE = $savedInclude
    Later "$DO\spdmodel.exe"
    # the keyboard controller's queue's drain (record 0003, section 6.10), and its altered copies
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$DS" "-fo=$DO\" "-fe=$DO\kqmodel.exe" "$TD\kqmodel.c"
    Later "$DO\kqmodel.exe"
    Later $Py -B "$TD\kqalter.py" @AltJ --src "$DS\rdcukq.c" --work "$DO\kqalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I{inc}" "-I$Repo\src\common" "-I$DS" "-fo={inc}\" "-fe={exe}" "$TD\kqmodel.c"
    # the HID core's DOS side (design record 0003): the key events' pacing and ring, the lock
    # state's order, the typematic setting and the pointer events' buttons, the core's and the
    # class's calls faked
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_ON_CONTRACT "-I$Repo\src\common" "-I$DS" "-I$CoreDir\src\include" "-I$ClassDir\src\include" "-I$ClassDir\src\basic\hid" "-I$Repo\src\adapt" "-I$ClassDir\src\common" "-fo=$DO\" "-fe=$DO\hidhostmodel.exe" "$TD\hidhostmodel.c" "$DS\rdcuhid.c"
    Later "$DO\hidhostmodel.exe"
    Later $Py -B "$TD\hidhostalter.py" @AltJ --src "$DS\rdcuhid.c" --work "$DO\hidhostalter" -- wcl386 -q -bt=nt -l=nt -w0 -DRDCU_ON_CONTRACT "-I$Repo\src\common" "-I$DS" "-I$CoreDir\src\include" "-I$ClassDir\src\include" "-I$ClassDir\src\basic\hid" "-I$Repo\src\adapt" "-I$ClassDir\src\common" "-fo={dir}\" "-fe={exe}" "$TD\hidhostmodel.c" "{src}"
    Later $Py -B "$TD\keylogtest.py"
    RunTest $Py -B "$TD\serrun.py" --self-test --work "$DO"
    Later $Py -B "$TD\nodevrun.py" --self-test
    Later $Py -B "$TD\toolrun.py" --self-test
    Later $Py -B "$TD\fnrun.py" --self-test --nasm $Nasm
    Later $Py -B "$TD\keylogalter.py" @AltJ --work "$DO\keylogalter"
    $env:INCLUDE = $savedInclude
    # the communications driver's queues, flow control, events and notifications (record 0016,
    # section 5.4), and their altered copies
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\comm" "-fo=$DO\" "-fe=$DO\comqmodel.exe" "$TD\comqmodel.c"
    $env:INCLUDE = $savedInclude
    Later "$DO\comqmodel.exe"
    Later $Py -B "$TD\comqalter.py" @AltJ --src "$Repo\src\comm\rdcucomq.c" --work "$DO\comqalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I{inc}" "-I$Repo\src\comm" "-fo={inc}\" "-fe={exe}" "$TD\comqmodel.c"
    # the UART register model (record 0016, step 7a) and its altered copies
    $env:INCLUDE = "$W\h;$W\h\nt"
    try {
        RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\comm" "-fo=$DO\" "-fe=$DO\comumodel.exe" "$TD\comumodel.c"
        Later "$DO\comumodel.exe"
        Later $Py -B "$TD\comualter.py" @AltJ --src "$Repo\src\comm\rdcucomu.c" --work "$DO\comualter" -- wcl386 -q -bt=nt -l=nt -w0 "-I{inc}" "-I$Repo\src\comm" "-fo={inc}\" "-fe={exe}" "$TD\comumodel.c"
    } finally {
        $env:INCLUDE = $savedInclude
    }
    # the fixed UART interrupt entry and vector helpers (record 0016, step 7b)
    Later $Py -B "$Repo\tests\arith\comisrtest.py" --nasm $Nasm --work "$DO\comisr"
    # the portable communications dispatch (record 0016, step 7e)
    $env:INCLUDE = "$W\h;$W\h\nt"
    try {
        RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\comm" "-fo=$DO\" "-fe=$DO\comdmodel.exe" "$TD\comdmodel.c"
        Later "$DO\comdmodel.exe"
        Later $Py -B "$TD\comdalter.py" @AltJ --src "$Repo\src\comm\rdcucomd.c" --work "$DO\comdalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I{inc}" "-I$Repo\src\comm" "-fo={inc}\" "-fe={exe}" "$TD\comdmodel.c"
        RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\comm" "-fo=$DO\" "-fe=$DO\complmodel.exe" "$TD\complmodel.c"
        Later "$DO\complmodel.exe"
        Later $Py -B "$TD\complalter.py" @AltJ --src "$Repo\src\comm\rdcucomd.c" --work "$DO\complalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I{inc}" "-I$Repo\src\comm" "-fo={inc}\" "-fe={exe}" "$TD\complmodel.c"
    } finally {
        $env:INCLUDE = $savedInclude
    }
    # the pool's model test on the build host, rdcuos.c at every size /POOL:n gives (record 0002, section 2; task 1.15), with rdcuirq.c for its rdcu_hc_leave (section 4.27)
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_ON_CONTRACT "-I$DS" "-I$CoreDir\src\include" "-fo=$DO\" "-fe=$DO\poolmodel.exe" $PoolDef "$TD\poolmodel.c" "$DS\rdcuos.c" "$DS\rdcuirq.c"
    $env:INCLUDE = $savedInclude
    Later "$DO\poolmodel.exe"
    $env:INCLUDE = "$W\h;$W\h\nt"
    Later $Py -B "$TD\bigalter.py" @AltJ --src "$DS\rdcuos.c" --work "$DO\bigalter" -- wcl386 -q -bt=nt -l=nt -w0 -DRDCU_ON_CONTRACT $PoolDef "-I$DS" "-I$CoreDir\src\include" "-fo={dir}\" "-fe={exe}" "$TD\poolmodel.c" "{src}" "$DS\rdcuirq.c"
    # Serial glue on the real core and class adapter, with a fake USB lower edge.
    $env:INCLUDE = Join-Path $W "h"
    Run $Nasm -f obj -o "$DO\sermodel-swt.obj" "$DS\rdcuswt.asm"
    $Ser = "$ClassDir\src\class\serial"
    $SerCore = @('rdcusrac', 'rdcusrch', 'rdcusrpt', 'rdcusrcl' | ForEach-Object { "$Ser\$_.c" })
    # The pinned bridges and their vectors (record 0016, section 13.8).
    $SerModules = @('ftdi/rdcusrft', 'ftdi/rdcusrfb', 'pl2303/rdcusrpl', 'cp210x/rdcusrcp', 'ch34x/rdcusrcx' | ForEach-Object { "$ClassDir\src\manufacturer\serial\$_.c" })
    # The pinned class's serial test model names every family module; the image builds keep the five above.
    $SerTestModules = $SerModules + @('ark3116/rdcusrar', 'belkin_sa/rdcusrbs', 'f81232/rdcusrfn', 'mct_u232/rdcusrmt', 'moschip/rdcusrmc', 'oti6858/rdcusrot', 'xr_serial/rdcusrxr' | ForEach-Object { "$ClassDir\src\manufacturer\serial\$_.c" })
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -w3 -wcd=201 "-I$Ser" "-fo=$DO\" "-fe=$DO\rdcusrtv.exe" "$ClassDir\tests\host\rdcusrtv.c" "$ClassDir\tests\host\rdcusrtm.c" "$Ser\rdcusrac.c" "$Ser\rdcusrch.c" @SerTestModules
    Later "$DO\rdcusrtv.exe"
    $env:INCLUDE = Join-Path $W "h"
    $SerAdapt = @('rdcuclad', 'rdcuclch', 'rdcuclcb' | ForEach-Object { "$Repo\src\adapt\$_.c" })
    Later $Py -B "$TD\seralter.py" --nasm "$Nasm" --asm "$DS\rdcui14.inc" --glue "$Repo\src\common\rdcusrg.c" --work "$DO\sermodel" -- wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_ON_CONTRACT -DRDCU_SER_MODEL -DRDCU_API_V09=1 "-I$Repo\src\include" -DRDCU_CL_BIGMEM "-I{dir}" "-I$DS" "-I$Repo\src\common" "-I$Repo\src\adapt" "-I$CoreDir\src\include" "-I$ClassDir\src\include" "-I$ClassDir\src\common" "-I$Ser" "-fo={dir}\" "-fe={exe}" "$TD\sermodel.c" "$TD\apimodel.c" "$Repo\src\common\rdcuapi.c" "$Repo\src\common\rdcuxfer.c" "{glue}" "$DS\rdcuos.c" @SerCore @SerModules @SerAdapt "$ClassDir\src\common\rdcuclut.c" "$DO\sermodel-swt.obj"
    $env:INCLUDE = $savedInclude
    # the split the driver makes of its pool held to the host model of the allocations with
    # the pinned cores' own sizes (design record 0037, step 3; question 999): the default, the
    # loader's pool and /POOL:n's least and most, each with rdcuos.c's share
    $env:INCLUDE = "$W\h;$W\h\nt"
    LaterFirst $Py -B "$TD\poolsplit.py" --repo $Repo --core $CoreDir --class $ClassDir --wcl wcl386 --host nt --work "$DO\poolsplit"
    # the table of the controllers left to another driver or to the BIOS (design record 0008,
    # section 10): rdcuos.c's parse, plan and answer, with rdcuirq.c as for the pool's
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_ON_CONTRACT "-I$DS" "-I$CoreDir\src\include" "-fo=$DO\" "-fe=$DO\hidemodel.exe" "$TD\hidemodel.c" "$DS\rdcuos.c" "$DS\rdcuirq.c"
    $env:INCLUDE = $savedInclude
    Later "$DO\hidemodel.exe"
    # and its altered copies of rdcuos.c, each of which hidemodel.c must fail
    # (record 0008, section 10; record 0002, section 4.12's option (b))
    $env:INCLUDE = "$W\h;$W\h\nt"
    Later $Py -B "$TD\hidealter.py" @AltJ --src "$DS\rdcuos.c" --work "$DO\hidealter" -- wcl386 -q -bt=nt -l=nt -w0 -DRDCU_ON_CONTRACT "-I$DS" "-I$CoreDir\src\include" "-fo={dir}\" "-fe={exe}" "$TD\hidemodel.c" "{src}" "$DS\rdcuirq.c"
    # The test image's frame clock check (design record 0002, section 4.47.10).
    Run wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_TEST_BUILD "-I$DS" "-I$CoreDir\src\include" "-fo=$DO\" "-fe=$DO\framemodel.exe" "$TD\framemodel.c"
    Later "$DO\framemodel.exe"
    Later $Py -B "$TD\framealter.py" @AltJ --src "$DS\rdcufrm.c" --work "$DO\framealter" -- wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_TEST_BUILD "-I{dir}" "-I$DS" "-I$CoreDir\src\include" "-fo={dir}\" "-fe={exe}" "$TD\framemodel.c"
    # the host on rdc-usb-core's contract (record 0002, section 4.47): its services and its
    # controllers against a model of the core's entries, the altered copies of them, each of which
    # ctmodel.c must fail, and its units linked with the core's contract build, which makes and
    # frees a controller of each class
    # (the class side's headers too, which rdcuapid.c's contract form includes: section 4.47.3)
    $ClBigMem = '-DRDCU_CL_BIGMEM'
    $CtCl = @('-DRDCUMS_TAKE_LOST', "-I$ClassDir\src\basic\storage", "-I$ClassDir\src\basic\uas", "-I$ClassDir\src\basic\hid", "-I$ClassDir\src\basic\cdrom", "-I$ClassDir\src\include", "-I$ClassDir\src\common", "-I$Repo\src\adapt")
    $AudioInc = @("-I$ClassDir\src\class\audio", "-I$ClassDir\src\class\midi")
    $AudioUnits = @(Get-ChildItem "$ClassDir\src\class\audio\*.c", "$ClassDir\src\class\midi\*.c" | Where-Object Name -NotIn @("rdcuauwg.c", "rdcumdwg.c") | Sort-Object Name)
    $CtSerialDir = "$ClassDir\src\class\serial"
    $CtLinkSerial = @("-I$CtSerialDir", "$Repo\src\common\rdcusrg.c") + $SerCore + $SerModules
    $CtSerial = $CtLinkSerial + @("$Repo\src\adapt\rdcuclad.c",
        "$Repo\src\adapt\rdcuclch.c", "$ClassDir\src\common\rdcuclut.c")
    $coreUnits = @(Get-Content "$Repo/scripts/rdcucore.txt" | Where-Object { $_ -notmatch '^\s*(#|$)' } |
        ForEach-Object {
            $units = @(Get-ChildItem (Join-Path $CoreDir $_) -File | Sort-Object Name)
            if (!$units.Count) { throw "No core sources match $_" }
            $units
        })
    $ctCore = @($coreUnits | ForEach-Object { $_.FullName })
    # and the core's src\usb4 units of the Thunderbolt handles, with rdcutsv.c in ctlink.c: one set
    # of services for both (design record 0034, section 11.2; question 919)
    $ctCore += @('rdcutbt', 'rdcupcihp', 'tbt_pcihp', 'tbt_brnum', 'tbt_topo', 'tbt_u4cm', 'tbt_xdp', 'tbt_hw', 'tbt_icm', 'tbt_ring', 'cm_live', 'cm_vals', 'rdcutbv', 'cm_status' | ForEach-Object { "$CoreDir\src\usb4\$_.c" })
    # and rdc-usb-function-drivers' units the image on the contract links, with rdcuclb.c in ctlink.c
    # (section 4.47.3)
    $ctCore += @('adapt\rdcuclad', 'adapt\rdcuclch', 'adapt\rdcuclcb', 'common\rdcuclut', 'common\rdcuclsx', 'common\rdcuscmd',
        'basic\hid\rdcuhdco', 'basic\hid\rdcuhdrp', 'basic\hid\rdcuhdtp', 'basic\hid\rdcuhdsg', 'adapt\rdcumsux',
        'basic\storage\rdcumscw', 'basic\storage\rdcumssl', 'basic\storage\rdcumssg', 'basic\storage\rdcumssv',
        'adapt\rdcuuasx', 'basic\uas\rdcuasiu', 'basic\uas\rdcuasdc', 'basic\uas\rdcuasmu', 'basic\uas\rdcuasrp', 'basic\cdrom\rdcuomc' | ForEach-Object {
            if ($_ -like 'adapt\*' -or $_ -match 'rdcu(hdsg|mssg)$') { "$Repo\src\adapt\$(Split-Path -Leaf $_).c" }
            else { "$ClassDir\src\$_.c" }
        })
    # the class side's pipe operations on rdc-usb-core's xHCI device layer (design record 0037,
    # gap P): the real adapter (rdcuclad.c) and this host's binding and services, the core's
    # configuration's functions faked, and the altered copies of the reset's upcalls, each of which
    # ctpipes.c must fail
    $env:INCLUDE = "$W\h;$W\h\nt"
    $CtPipes = @("$TD\ctpipes.c", "$CoreDir\src\common\rdcufront.c", "$CoreDir\src\common\rdcupsw.c",
        "$CoreDir\src\xhci\xhci_pipe.c", "$Repo\src\adapt\rdcuclad.c", "$Repo\src\adapt\rdcuclcb.c", "$Repo\src\adapt\rdcuclch.c", "$ClassDir\src\common\rdcuclut.c")
    $CtApiIncludes = @("-I$Repo\src\common", "-I$Repo\src\include")
    $CtApiSources = @("$Repo\src\common\rdcuxfer.c", "$DS\rdcuxfd.c")
    $CtApi = $CtApiIncludes + $CtApiSources
    Run $Py -B "$TD\inilayout.py" "$Nasm" "$DS" "$DO\inilayout.bin"
    foreach ($ApiVersion in 0, 1) {
        $env:INCLUDE = "$W\h;$W\h\nt"
        $CtWork = "$DO\ct-v$ApiVersion"
        New-Item -ItemType Directory -Force "$CtWork\ctlink", "$CtWork\ctpipes" | Out-Null
        $CtModel = $CtSerial
        if ($ApiVersion) {
            $CtModel += @('rdcuhdco', 'rdcuhdrp', 'rdcuhdtp' | ForEach-Object { "$ClassDir\src\basic\hid\$_.c" })
        }
        RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_ON_CONTRACT "-I$TD" "-I$DS" "-I$CoreDir\src\include" "-I$CoreDir\src\common" "-I$Repo\src\common" "-I$Repo\src\include" @CtCl "-fo=$CtWork\" "-fe=$CtWork\ctmodel.exe" "-DRDCU_API_V09=$ApiVersion" "$TD\ctmodel.c" "$DS\rdcuxfd.c" "$CoreDir\src\common\rdcupsw.c" "$Repo\src\common\rdcuapi.c" "$Repo\src\common\rdcuxfer.c" @CtModel
        if ($ApiVersion) {
            New-Item -ItemType Directory -Force "$DO\ct-test" | Out-Null
            RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_ON_CONTRACT -DRDCU_TEST_BUILD "-I$TD" "-I$DS" "-I$CoreDir\src\include" "-I$CoreDir\src\common" "-I$Repo\src\common" "-I$Repo\src\include" @CtCl "-fo=$DO\ct-test\" "-fe=$DO\ct-test\ctmodel.exe" "-DRDCU_API_V09=$ApiVersion" "$TD\ctmodel.c" "$DS\rdcuxfd.c" "$CoreDir\src\common\rdcupsw.c" "$Repo\src\common\rdcuapi.c" "$Repo\src\common\rdcuxfer.c" @CtModel "$DS\rdcufrm.c"
        }
        Later "$CtWork\ctmodel.exe"
        LaterFirst $Py -B "$TD\ctalter.py" @AltJ --api-version "$ApiVersion" --dos "$DS" --work "$CtWork\ctalter" -- wcl386 -q -bt=nt -l=nt -w0 -DRDCU_ON_CONTRACT "-I{dir}" "-I$TD" "-I$DS" "-I$CoreDir\src\include" "-I$CoreDir\src\common" "-I$Repo\src\common" "-I$Repo\src\include" @CtCl "-fo={dir}\" "-fe={exe}" "-DRDCU_API_V09=$ApiVersion" "$TD\ctmodel.c" "$DS\rdcuxfd.c" "$CoreDir\src\common\rdcupsw.c" "$Repo\src\common\rdcuapi.c" "$Repo\src\common\rdcuxfer.c" @CtModel
        $env:INCLUDE = "$W\h;$W\h\nt"
        # The altered copies relink against API 0 objects, which the cache does not keep.
        $CtLinkCc = if ($ApiVersion -eq 0) { 'Run' } else { 'RunTestCc' }
        $CtLinkFlags = @('-q', '-bt=nt', '-l=nt', '-w0', '-DRDCU_ON_CONTRACT', $PoolDef, $ClBigMem, "-DRDCU_API_V09=$ApiVersion", "-I$TD", "-I$DS", "-I$CoreDir\src\include", "-I$CoreDir\src\usb4", "-I$CoreDir\src\xhci", "-I$CoreDir\src\common") + $CtCl + $CtApiIncludes
        & $CtLinkCc wcl386 @CtLinkFlags @CtApiSources "-fo=$CtWork\ctlink\" "-fe=$CtWork\ctlink.exe" "$TD\ctlink.c" @ctCore @CtLinkSerial @AudioInc @($AudioUnits.FullName)
        RunTestCc wcl386 -q -bt=nt -l=nt -w0 -DRDCU_ON_CONTRACT $PoolDef $ClBigMem "-DRDCU_API_V09=$ApiVersion" "-I$TD" "-I$DS" "-I$CoreDir\src\include" "-I$CoreDir\src\xhci" "-I$CoreDir\src\common" @CtCl @CtApi "-fo=$CtWork\ctpipes\" "-fe=$CtWork\ctpipes.exe" @CtPipes
        $env:INCLUDE = $savedInclude
        Say "DOS contract link and pipe checks with RDCU_API_V09=$ApiVersion"
        Later "$CtWork\ctlink.exe"
        if ($ApiVersion -eq 0) {
            $env:INCLUDE = "$W\h;$W\h\nt"
            Later $Py -B "$TD\uasalter.py" --core "$CoreDir" --adapt "$Repo\src\adapt" --objects "$CtWork\ctlink" --work "$CtWork\uasalter" -- wcl386 @CtLinkFlags @AudioInc
            $env:INCLUDE = $savedInclude
        }
        Later "$CtWork\ctpipes.exe"
        Later $Py -B "$TD\ctpalter.py" @AltJ --dos "$DS" --work "$CtWork\ctpalter" -- wcl386 -q -bt=nt -l=nt -w0 -DRDCU_ON_CONTRACT $PoolDef $ClBigMem "-DRDCU_API_V09=$ApiVersion" "-I{dir}" "-I$TD" "-I$DS" "-I$CoreDir\src\include" "-I$CoreDir\src\xhci" "-I$CoreDir\src\common" @CtCl @CtApi "-fo={dir}\" "-fe={exe}" @CtPipes
    }
    # the interface's dispatch's model test on the build host (design record 0007, sections 3.3
    # to 3.5; design record 0011, section 15, step 2)
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -DRDCU_API_V09=1 -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$Repo\src\include" "-fo=$DO\" "-fe=$DO\apimodel.exe" "$TD\apimodel.c" "$Repo\src\common\rdcuapi.c" "$Repo\src\common\rdcuxfer.c"
    RunTestCc wcl386 -q -DRDCU_API_V09=0 -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$Repo\src\include" "-fo=$DO\" "-fe=$DO\api08.exe" "$TD\apimodel.c" "$Repo\src\common\rdcuapi.c" "$Repo\src\common\rdcuxfer.c"
    $env:INCLUDE = $savedInclude
    RunTestCc wcl386 -q -DRDCU_DOS_AUDIO -DRDCU_API_V09=1 -bt=nt -l=nt -wx -we @AudioInc "-I$Repo\src\common" "-I$Repo\src\include" "-fo=$DO\" "-fe=$DO\audapi.exe" "$TD\apimodel.c" "$Repo\src\common\rdcuapi.c" "$Repo\src\common\rdcuxfer.c"
    Later "$DO\audapi.exe"
    Later $Py -B "$TD\apialter.py" @AltJ --audio --src "$Repo\src\common\rdcuapi.c" --work "$DO\audalter" -- wcl386 -q -DRDCU_DOS_AUDIO -DRDCU_API_V09=1 -bt=nt -l=nt -w0 @AudioInc "-I$Repo\src\common" "-I$Repo\src\include" "-fo={dir}\" "-fe={exe}" "$TD\apimodel.c" "{src}" "$Repo\src\common\rdcuxfer.c"
    $audInclude = $env:INCLUDE
    $env:INCLUDE = "$W\h;$W\h\nt"
    Later $Py -B "$TD\audwalter.py" --worker "$DS\rdcuusbc.c" --api "$DS\rdcuapid.c" --class "$ClassDir" --work "$DO\audworker"
    Later $Py -B "$TD\audring.py" --class "$ClassDir" --work "$DO\audring"
    Later $Py -B "$TD\vsndmodel.py" --class "$ClassDir" --work "$DO\vsndmodel"
    Later $Py -B "$TD\prbmodel.py" --work "$DO\prbmodel"
    Later $Py -B "$TD\audbridge.py" --class "$ClassDir" --work "$DO\audbridge"
    Later $Py -B "$TD\audclass.py" "$Repo" --class "$ClassDir" --core "$CoreDir" --work "$DO\audclass"
    $env:INCLUDE = $audInclude
    Later "$DO\apimodel.exe"
    Later "$DO\api08.exe"
    # The camera glue's model and its altered copies run on every build.
    $CamVideo = "$ClassDir\src\class\video"
    $CamInc = @($PoolDef, "-I$Repo\src\common", "-I$Repo\src\include", "-I$CamVideo", "-I$ClassDir\src\include", "-I$Repo\src\adapt", "-I$CoreDir\src\include")
    $CamModel = @("$TD\apimodel.c", "$TD\camgmod.c", "$Repo\src\common\rdcuapi.c", "$Repo\src\common\rdcuxfer.c", "$Repo\src\common\rdcucamp.c")
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_API_V09=1 -DRDCU_CAM_GLUE @CamInc "-fo=$DO\" "-fe=$DO\camgmod.exe" @CamModel "$Repo\src\common\rdcucamg.c"
    Later "$DO\camgmod.exe"
    Later $Py -B "$TD\camgaltr.py" @AltJ --src "$Repo\src\common\rdcucamg.c" --work "$DO\camgaltr" -- wcl386 -q -bt=nt -l=nt -w0 -DRDCU_API_V09=1 -DRDCU_CAM_GLUE @CamInc "-fo={inc}\" "-fe={exe}" @CamModel "{src}"
    # the service pass on the real class binding (record 0036)
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_ON_CONTRACT -DRDCU_CAM_GLUE @CamInc "-I$ClassDir\src\common" "-fo=$DO\" "-fe=$DO\camsvcmod.exe" "$TD\camsvcmod.c" "$Repo\src\adapt\rdcuclch.c" "$ClassDir\src\common\rdcuclut.c" "$Repo\src\common\rdcucamg.c" "$Repo\src\common\rdcucamp.c"
    Later "$DO\camsvcmod.exe"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we @CamInc "-fo=$DO\" "-fe=$DO\camprmod.exe" "$TD\camprmod.c" "$Repo\src\common\rdcucamp.c"
    Later "$DO\camprmod.exe"
    Later $Py -B "$TD\camprltr.py" @AltJ --src "$Repo\src\common\rdcucamp.c" --work "$DO\camprltr" -- wcl386 -q -bt=nt -l=nt -w0 @CamInc "-fo={inc}\" "-fe={exe}" "$TD\camprmod.c" "{src}"
    Later $Py -B "$TD\apialter.py" @AltJ --src "$Repo\src\common\rdcuapi.c" --work "$DO\apialter" -- wcl386 -q -DRDCU_API_V09=1 -bt=nt -l=nt -w0 "-I$Repo\src\common" "-I$Repo\src\include" "-fo={dir}\" "-fe={exe}" "$TD\apimodel.c" "{src}" "$Repo\src\common\rdcuxfer.c"
    Later $Py -B "$TD\apialter.py" @AltJ --flag-off --src "$Repo\src\common\rdcuapi.c" --work "$DO\api08alter" -- wcl386 -q -DRDCU_API_V09=0 -bt=nt -l=nt -w0 "-I$Repo\src\common" "-I$Repo\src\include" "-fo={dir}\" "-fe={exe}" "$TD\apimodel.c" "{src}" "$Repo\src\common\rdcuxfer.c"
    # Generic ownership, FIFO reads and benchmark on one-active and queued cores (record 0045).
    RunTestCc wcl386 -q -DRDCU_XFER_MODEL -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$Repo\src\include" "-fo=$DO\" "-fe=$DO\xfermodel.exe" "$TD\xfermodel.c" "$Repo\src\common\rdcuxfer.c"
    Later "$DO\xfermodel.exe"
    Later $Py -B "$TD\xferalter.py" @AltJ --min-copies 120 --src "$Repo\src\common\rdcuxfer.c" --work "$DO\xferalter" -- wcl386 -q -DRDCU_XFER_MODEL -bt=nt -l=nt -w0 "-I$Repo\src\common" "-I$Repo\src\include" "-fo={dir}\" "-fe={exe}" "$TD\xfermodel.c" "{src}"
    # Interrupt reads through the pinned UHCI core, the DOS layer and the adapter.
    $UhciDir = "$DO\uhcixfer"
    New-Item -ItemType Directory -Force $UhciDir | Out-Null
    $UhciFlags = @('-q', '-bt=nt', '-l=nt', '-wx', '-we', '-DRDCU_ON_CONTRACT', '-DRDCU_API_V09=1',
        "-I$CoreDir\src\include", "-I$CoreDir\src\common", "-I$CoreDir\src\uhci", "-I$CoreDir\tests\host",
        "-I$Repo\src\common", "-I$Repo\src\include", "-I$DS", "-I$Repo\src\adapt", "-I$ClassDir\src\include")
    $UhciSources = @("$TD\uhcixfer.c", "$Repo\src\common\rdcuxfer.c", "$Repo\src\adapt\rdcuclad.c",
        "$Repo\src\adapt\rdcuclch.c", "$CoreDir\tests\host\fakehost.c")
    $UhciSources += @('rdcufront', 'rdcudev', 'rdcuctl', 'rdcukept', 'usbxfer', 'usbenum', 'usbhub',
        'usbclass', 'usbutil', 'dmapool', 'usbsched', 'usblogw', 'usbiso', 'rdcuiso') |
        ForEach-Object { "$CoreDir\src\common\$_.c" }
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 @UhciFlags "-fo=$UhciDir\" "-fe=$UhciDir\uhcixfer.exe" @UhciSources "$DS\rdcuxfd.c"
    Later "$UhciDir\uhcixfer.exe"
    Later $Py -B "$TD\xferalter.py" @AltJ --uhci --src "$DS\rdcuxfd.c" --work "$UhciDir\alter" -- wcl386 @UhciFlags '-fo={dir}\' '-fe={exe}' @UhciSources '{src}'
    $env:INCLUDE = $savedInclude
    # the log on rdc-usb-core's text ring and export (record 0007, section 16) on the build
    # host: src\dos\rdculgx.c with the core's usblogx.c and usblogw.c in their seam form
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$CoreDir\src\include" "-I$CoreDir\src\common" "-I$DS" "-fo=$DO\" "-fe=$DO\lgxmodel.exe" "$TD\lgxmodel.c" "$DS\rdculgx.c" "$CoreDir\src\common\usblogx.c" "$CoreDir\src\common\usblogw.c"
    $env:INCLUDE = $savedInclude
    Later "$DO\lgxmodel.exe"
    # the mixer settings file's parser (record 0035, section 5) on the build host, and its
    # altered copies, each of which the model must fail
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$Repo\src\include" "-fo=$DO\" "-fe=$DO\inimodel.exe" "$TD\inimodel.c" "$Repo\src\common\rdcuini.c"
    $env:INCLUDE = $savedInclude
    Later "$DO\inimodel.exe"
    $env:INCLUDE = "$W\h;$W\h\nt"
    Later $Py -B "$TD\inialter.py" @AltJ --src "$Repo\src\common\rdcuini.c" --work "$DO\inialter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$Repo\src\common" "-I$Repo\src\include" "-I{inc}" "-fo={inc}\" "-fe={exe}" "$TD\inimodel.c" "{src}"
    $env:INCLUDE = $savedInclude
    # the CD link's and the MSCDEX half's model test on the build host (design record 0011,
    # section 11): with the CD core and rdc-usb-function-drivers' fake MMC drive, from its checkout
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_ON_CONTRACT "-I$Repo\src\common" "-I$DS" "-I$ClassDir\src\basic\cdrom" "-I$ClassDir\src\basic\storage" "-I$ClassDir\src\include" "-I$ClassDir\src\common" "-I$Repo\src\adapt" "-I$ClassDir\tests\host" "-I$CoreDir\src\include" "-fo=$DO\" "-fe=$DO\cdmodel.exe" "$TD\cdmodel.c" "$Repo\src\common\rdcucdx.c" "$Repo\src\common\rdcucdl.c" "$ClassDir\src\basic\cdrom\rdcucdco.c" "$ClassDir\src\basic\cdrom\rdcucdmc.c" "$ClassDir\tests\host\rdcucdtf.c"
    $env:INCLUDE = $savedInclude
    Later "$DO\cdmodel.exe"
    $env:INCLUDE = "$W\h;$W\h\nt"
    Later $Py -B "$TD\cdalter.py" @AltJ --src "$Repo\src\common\rdcucdl.c" --work "$DO\cdalter" -- wcl386 -q -bt=nt -l=nt -w0 -DRDCU_ON_CONTRACT "-I$Repo\src\common" "-I$DS" "-I$ClassDir\src\basic\cdrom" "-I$ClassDir\src\basic\storage" "-I$ClassDir\src\include" "-I$ClassDir\src\common" "-I$Repo\src\adapt" "-I$ClassDir\tests\host" "-I$CoreDir\src\include" "-fe={exe}" "$TD\cdmodel.c" "$Repo\src\common\rdcucdx.c" "{src}" "$ClassDir\src\basic\cdrom\rdcucdco.c" "$ClassDir\src\basic\cdrom\rdcucdmc.c" "$ClassDir\tests\host\rdcucdtf.c"
    $env:INCLUDE = $savedInclude
    # the block layer's model test on the build host (record 0002, section 4.25): blocks of 512
    # and 4,096 bytes, MBR and GPT, volumes above 2 GB and beyond 2 TB
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$DS" "-fo=$DO\" "-fe=$DO\blkmodel.exe" "$TD\blkmodel.c" "$Repo\src\common\rdcublk.c"
    $env:INCLUDE = $savedInclude
    Later "$DO\blkmodel.exe"
    Later $Py -B "$TD\fsalter.py" @AltJ --src "$Repo\src\common\rdcublk.c" --work "$DO\fsalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$Repo\src\common" "-I$DS" "-fo={inc}\" "-fe={exe}" "$TD\blkmodel.c" "{inc}\rdcublk.c"
    # a storage device stopped for its removal, its two passes (record 0002, section 4.25)
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_ON_CONTRACT "-I$DS" "-I$ClassDir\src\basic\storage" "-I$ClassDir\src\include" "-I$ClassDir\src\common" "-I$Repo\src\adapt" "-I$CoreDir\src\include" "-fo=$DO\" "-fe=$DO\ejmodel.exe" "$TD\ejmodel.c"
    $env:INCLUDE = $savedInclude
    Later "$DO\ejmodel.exe"
    $env:INCLUDE = "$W\h;$W\h\nt"
    # the host test of the checks of RDCUCORE.BIN's header and length (record 0002, section 4.38)
    Run $Nasm -f obj "-I$DS\" -o "$DO\loadmdl.obj" "$TD\loadmdl.asm"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-fo=$DO\" "-fe=$DO\loadmodel.exe" "$TD\loadmodel.c" "$DO\loadmdl.obj"
    Later "$DO\loadmodel.exe"
    # the take-over's match of a disk to a BIOS disk, and of one with no boot signature
    # (record 0002, sections 4.5 and 4.34); then altered copies of rdcubm.c, each of which it must fail
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$DS" "-I$Repo\src\include" "-fo=$DO\" "-fe=$DO\bmmodel.exe" "$TD\bmmodel.c"
    Later "$DO\bmmodel.exe"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$DS" "-fo=$DO\" "-fe=$DO\bsmodel.exe" "$TD\bsmodel.c"
    Later "$DO\bsmodel.exe"
    Later $Py -B "$TD\bsalter.py" @AltJ --src "$DS\rdcubscr.c" --work "$DO\bsalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I{dir}" "-I$DS" "-fo={dir}\" "-fe={exe}" "$TD\bsmodel.c"
    Later $Py -B "$TD\bmalter.py" @AltJ --src "$DS\rdcubm.c" --work "$DO\bmalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$Repo\src\common" "-I{inc}" "-I$DS" "-I$Repo\src\include" "-fo={inc}\" "-fe={exe}" "$TD\bmmodel.c"
    # the USB Tree in enhanced mode (record 0010, section 24): the list of devices stopped for
    # their removal, the walk of DOS's file tables and the VxD's device ids; then altered copies
    # of each, each of which its model must fail
    foreach ($m in @(@{n="stoplist"; d="$Repo\src\common"; f="rdcustop.c"; i=@("-I$CoreDir\src\include", "-I$Repo\src\include")},
                     @{n="sft"; d="$Repo\src\vxd"; f="rdcuvsft.c"; i=@()},
                     @{n="id"; d="$Repo\src\vxd"; f="rdcuvids.c"; i=@()})) {
        $inc = @($m.i)
        RunTestCc wcl386 -q -bt=nt -l=nt -wx -we @inc "-I$($m.d)" "-fo=$DO\" "-fe=$DO\$($m.n)model.exe" "$TD\$($m.n)model.c"
        Later "$DO\$($m.n)model.exe"
        Later $Py -B "$TD\treealter.py" @AltJ --model $m.n --src "$($m.d)\$($m.f)" --work "$DO\$($m.n)alter" -- wcl386 -q -bt=nt -l=nt -w0 @inc "-I{inc}" "-I$($m.d)" "-fo={inc}\" "-fe={exe}" "$TD\$($m.n)model.c"
    }
    # safe removal of a device of two storage interfaces (record 0010, section 24.4), over the
    # VxD's own units; then altered copies, each of which the model must fail
    $VapiArgs = @("-DRDCU_POLL_CLASSES", "-DRDCU_API_VXD", "-DRDCU_WIN386_INPUT", "-DRDCU_VMM_TARGET=0x030A",
        "-I$Repo\src\include", "-I$Repo\src\vxd", "-I$Repo\src\win386", "-I$Repo\src\dos", "-I$Repo\src\common", "-I$Repo\src\adapt",
        "-I$CoreDir\src\include", "-I$CoreDir\hostlib\vxd", "-I$ClassDir\src\include", "-I$ClassDir\src\common",
        "-I$ClassDir\src\basic\hid", "-I$ClassDir\src\basic\storage", "-I$ClassDir\src\basic\cdrom")
    RunTestCc wcl386 -q -bt=nt -l=nt @VapiArgs "-fo=$DO\" "-fe=$DO\vapimodel.exe" "$TD\vapimodel.c"
    Later "$DO\vapimodel.exe"
    foreach ($m in @(@{n="vapiej"; f="$DS\rdcuej.c"}, @{n="vapiids"; f="$Repo\src\vxd\rdcuvids.c"}, @{n="vapi"; f="$Repo\src\vxd\rdcuvapi.c"})) {
        Later $Py -B "$TD\treealter.py" @AltJ --model $m.n --src $m.f --work "$DO\$($m.n)alter" -- wcl386 -q -bt=nt -l=nt -w0 "-I{inc}" @VapiArgs "-fo={inc}\" "-fe={exe}" "$TD\vapimodel.c"
    }
    # INIT's proof lines worded by the image (record 0002, section 4.50), and its altered copies
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$DS" "-fo=$DO\" "-fe=$DO\rptmodel.exe" "$TD\rptmodel.c"
    Later "$DO\rptmodel.exe"
    Later $Py -B "$TD\rptalter.py" @AltJ --src "$DS\rdcurpt.c" --work "$DO\rptalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$Repo\src\common" "-I{inc}" "-I$DS" "-fo={inc}\" "-fe={exe}" "$TD\rptmodel.c"
    # a departure a served disk's own command meets, through its reads and writes, its INT 13h
    # transfers and the block layer (record 0015); then altered copies of rdcurw.c and rdcubm.c
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$ClassDir\src\common" "-I$DS" "-fo=$DO\" "-fe=$DO\rwmodel.exe" "$TD\rwmodel.c" "$Repo\src\common\rdcublk.c" "$ClassDir\src\common\rdcuscmd.c"
    Later "$DO\rwmodel.exe"
    Later $Py -B "$TD\rwalter.py" @AltJ --src "$DS" --work "$DO\rwalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$Repo\src\common" "-I$ClassDir\src\common" "-I{inc}" "-I$DS" "-fo={inc}\" "-fe={exe}" "$TD\rwmodel.c" "$Repo\src\common\rdcublk.c" "$ClassDir\src\common\rdcuscmd.c"
    # the disks held across an APM suspend, with the slots' watch (record 0002, section 4.42)
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\common" "-I$DS" "-fo=$DO\" "-fe=$DO\holdmodel.exe" "$TD\holdmodel.c"
    Later "$DO\holdmodel.exe"
    $env:INCLUDE = $savedInclude
    # the core contract's version (design record 0002, section 4.14): from the core's
    # src/include/rdcuhost.h, into the image's header and the shell's check at loading
    $hostH = Get-Content (Join-Path $CoreDir 'src\include\rdcuhost.h')
    $cmaj = @($hostH | Select-String '^#define\s+RDCU_CONTRACT_MAJOR\s+(\d+)UL')
    $cmin = @($hostH | Select-String '^#define\s+RDCU_CONTRACT_MINOR\s+(\d+)UL')
    if ($cmaj.Count -ne 1 -or $cmin.Count -ne 1) { throw "No RDCU_CONTRACT_MAJOR and MINOR in $CoreDir\src\include\rdcuhost.h." }
    $Contract = ([uint32]$cmaj[0].Matches[0].Groups[1].Value -shl 16) -bor [uint32]$cmin[0].Matches[0].Groups[1].Value
    $ContractHex = '0x{0:X8}' -f $Contract
    $ContractDef = "-DRDCU_CONTRACT=$ContractHex"
    $settingsCount = Select-String -LiteralPath "$CoreDir\src\include\rdcuhost.h" -Pattern '^#define\s+RDCU_SET_COUNT\s+(\d+)UL\s*$'
    if (@($settingsCount).Count -ne 1) { throw 'Expected one numeric RDCU_SET_COUNT in rdcuhost.h.' }
    $OfferCount = $settingsCount.Matches[0].Groups[1].Value
    $OfferCountDef = "-DRDHO_CORE_SETTING_COUNT=$OfferCount"
    # The shipped build uses interface 0.13. Set RDCU_API_V09=0 for a 0.8 comparison image.
    $ApiVersion = if ($env:RDCU_API_V09) { $env:RDCU_API_V09 } else { '1' }
    if ($ApiVersion -notmatch '\A[01]\z') { throw 'RDCU_API_V09 must be 0 or 1.' }
    $ApiDef = @("-DRDCU_API_V09=$ApiVersion")
    Say "the core contract's version $($cmaj[0].Matches[0].Groups[1].Value).$($cmin[0].Matches[0].Groups[1].Value) ($ContractDef), from rdc-usb-core's src\include\rdcuhost.h"
    ArithTests
    # the interface's two headers, src\include\rdcuapi.h and rdcuapi.inc, held to one list
    # (design record 0007, section 3.6)
    Later $Py -B "$Repo\scripts\check-api.py" --self-test
    Later $Py -B "$Repo\scripts\check-api.py"
    # the programmer's guide held to the header, and its examples compiled in every combination it names
    Later $Py -B "$Repo\scripts\check-devguide.py" --self-test
    Later $Py -B "$Repo\scripts\check-devguide.py" --nasm "$Nasm" --work "$DO\devguide"
    # the link block of the hand-over to the Windows 9x boot VxD: its C text, its mirror and the
    # function drivers' text held to one layout (design record 0051, section 6.1)
    $BhlCc = @('wcl386', '-q', '-bt=nt', '-l=nt', '-wx', '-we', '-I{inc}', '-I{fd}', '{def}', '-fo={dir}\', '-fe={exe}', '{src}')
    Later $Py -B "$Repo\scripts\check-bhl.py" --self-test --nasm $Nasm --class "$ClassDir" --work "$DO\bhlself" -- @BhlCc
    Later $Py -B "$Repo\scripts\check-bhl.py" --nasm $Nasm --class "$ClassDir" --work "$DO\bhl" -- @BhlCc
    Later $Py -B "$Repo\scripts\check-ptr.py" --self-test
    Later $Py -B "$Repo\scripts\check-ptr.py"
    # the commits the image is built from, for RDCU_FN_INFO (design record 0007, section 3.4)
    $hexb = { param($c) (0..19 | ForEach-Object { '0x' + $c.Substring($_ * 2, 2) }) -join ', ' }
    Lnk "$DO\rdcupins.h" @('/* written by scripts\build.ps1 -Target src: the commits src\dos\core.commit and class.commit name */',
        "#define RDCU_CORE_COMMIT $(& $hexb $expected)", "#define RDCU_CLASS_COMMIT $(& $hexb $cexpected)",
        "#define RDCU_CAM_POOL_MAX $PoolMaxKb")
    Later $Py -I -B "$TD\pkgmodel.py" --script "$Repo\scripts\rdcu-package.py" --work "$DO\pkgmodel"
    Run $Py -I -B "$Repo\scripts\rdcu-package.py" --out "$DO"
    Run $Nasm -f bin "-I$DS\" "-I$Repo\src\include\" "-I$DO\" $ContractDef $OfferCountDef @ApiDef --before "[map symbols $DO\rdcudos.map]" -o "$DOut\RDCUDOS.SYS" "$DS\rdcudos.asm"
    # the symbol map, for Setup's memory figure (design record 0048, section 10.6), leaves the
    # image as it is: the shell assembled without it is the same bytes
    Run $Nasm -f bin "-I$DS\" "-I$Repo\src\include\" "-I$DO\" $ContractDef $OfferCountDef @ApiDef -o "$DO\rdcudos-nomap.sys" "$DS\rdcudos.asm"
    if ([Convert]::ToBase64String([IO.File]::ReadAllBytes("$DO\rdcudos-nomap.sys")) -ne
        [Convert]::ToBase64String([IO.File]::ReadAllBytes("$DOut\RDCUDOS.SYS"))) {
        throw 'the symbol map changed RDCUDOS.SYS'
    }
    # the room left in the shell's segment, for whoever adds to it (record 0002, section 4.54)
    Run $Py -I -B "$Repo\scripts\shell-room.py" "$DO\rdcudos.map"
    # the link to the Windows 9x boot VxD (design record 0051, section 6) assembled into the 0.8
    # shell, WINBOOT on, not shipped: the 0.13 shell has no room for its setting yet (rdcudos.asm)
    Run $Nasm -f bin "-I$DS\" "-I$Repo\src\include\" "-I$DO\" $ContractDef $OfferCountDef -DRDCU_API_V09=0 -DRDCU_WINBOOT_ON=1 -o "$DO\rdcudosb.sys" "$DS\rdcudos.asm"
    # the shell's resident offsets the enhanced mode VxD finds its startup declaration by
    # (design record 0010, section 21.6), checked against the built shell below
    Run $Py -I -B "$Repo\scripts\rdcu-package.py" --locator "$DO" --nasm "$Nasm" --contract $ContractHex --settings-count $OfferCount
    # its A20, INT 13h return and processor test, the driver's own lines run on an interpreter
    # (design record 0013, sections 3.1 to 3.3)
    Later $Py -B "$Repo\tests\dos-host\shellvec.py" @AltJ --nasm $Nasm --work "$DO\shellvec"
    # the handlers' pointers put back at INT 19h (design record 0019)
    Later $Py -B "$TD\rstunhook.py" --nasm $Nasm --work "$DO\rstunhook"
    Later $Py -B "$TD\shellapi.py" --nasm $Nasm --work "$DO\shellapi" --obj $DO --contract ('0x{0:X8}' -f $Contract) --api-version $ApiVersion --built "$DOut\RDCUDOS.SYS" --settings-count $OfferCount
    # the CD device's requests, to the image and to the VxD (design record 0010, section 21.1)
    Later $Py -B "$TD\cdstub.py" @AltJ --nasm $Nasm --work "$DO\cdstub" --obj $DO --contract ('0x{0:X8}' -f $Contract) --settings-count $OfferCount
    Later $Py -B "$TD\mousrdr.py" --nasm $Nasm --work "$DO\mousrdr"
    Later $Py -B "$TD\kbcmodel.py" --nasm $Nasm --work "$DO\kbcmodel"
    Later $Py -B "$Repo\tests\dos-host\initroom.py" --nasm $Nasm --src $DS --include "$Repo\src\include" --obj $DO --contract ('0x{0:X8}' -f $Contract) --api-version $ApiVersion --settings-count $OfferCount
    # the driver in an upper memory block smaller than its file (record 0002, section 4.56)
    Later $Py -B "$TD\initfits.py" --nasm $Nasm --src $DS --include "$Repo\src\include" --obj $DO --contract ('0x{0:X8}' -f $Contract) --api-version $ApiVersion --settings-count $OfferCount
    Later $Py -B "$TD\stagroom.py" --nasm $Nasm --work "$DO\stagroom" --obj $DO --contract ('0x{0:X8}' -f $Contract) --settings-count $OfferCount
    Later $Py -B "$TD\earlyroom.py" --nasm $Nasm --src $DS --include "$Repo\src\include" --obj $DO --contract ('0x{0:X8}' -f $Contract) --api-version $ApiVersion --settings-count $OfferCount
    Later $Py -B "$TD\pinread.py"
    Later $Py -B "$TD\irqshmodel.py" --nasm $Nasm --work "$DO\irqshmodel"
    # the faster poll taken and released by itself (design record 0004, section 18.4)
    Later $Py -B "$TD\rtcauto.py" --nasm $Nasm --work "$DO\rtcauto"
    Later $Py -B "$TD\pend16.py" --nasm $Nasm --work "$DO\pend16"
    # INT 14h of the USB serial ports, not yet in the driver, on the 8086 machine of
    # tests\arith\i86.py over a fake request loop, with its altered copies (design record 0016,
    # section 8, step 3)
    Later $Py -B "$Repo\tests\arith\ser14test.py" --nasm $Nasm --work "$DO\ser14"
    # RDCUDOS.SYS's INIT half of the hand-over from RDCUBOOT.BIN (ldr_ask, ldr_stop, ldr_check,
    # ldr_drvstop, ldr_bootmore, ldr_back and rdcu_fail), the driver's own lines run on the 386
    # interpreter, with its altered copies (design record 0017, section 10.5, step 5)
    # The INIT model also runs the streamed RDCUSBD.INI parser and its altered copies.
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$DS" "-fo=$DO\" "-fe=$DO\iniimage.exe" "$TD\iniimage.c" "$DS\rdcuini3.c"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_TEST_BUILD "-I$DS" "-fo=$DO\" "-fe=$DO\iniimage-test.exe" "$TD\iniimage.c" "$DS\rdcuini3.c"
    LaterMakes $Py -B "$Repo\tests\win386\vxdalter.py" @AltJ --snapshot-model --wcl wcl386 --host nt --nasm $Nasm --work "$DO\ini-vxd" --core "$CoreDir\src\include" --package $DO
    LaterThen $Py -B "$Repo\tests\dos-host\initmodel.py" @AltJ --nasm $Nasm --work "$DO\initmodel" --contract ('0x{0:X8}' -f $Contract) --host-header "$CoreDir\src\include\rdcuhost.h" --ini-parsers "$DO\iniimage.exe" "$DO\iniimage-test.exe" --ini-models "$DO\ct-v1\ctmodel.exe" "$DO\ct-test\ctmodel.exe" "$DO\ini-vxd\vxdmodel.exe"
    Later $Py -B "$TD\biosread.py" @AltJ --nasm $Nasm --work "$DO\biosread"
    Later $Py -B "$TD\boundrig.py" self-test
    # RDCUDOS.SYS's check of the disk DOS started from (rdcu_bootdisk and bd_bootusb), the driver's
    # own lines run on the 386 interpreter, with its altered copies (design record 0002, section
    # 4.12's option (b); record 0008, section 10.10)
    Later $Py -B "$Repo\tests\dos-host\bootdmodel.py" @AltJ --nasm $Nasm --work "$DO\bootdmodel"
    # the shell's request for INIT's proof lines and their print (record 0002, section 4.50)
    Later $Py -B "$Repo\tests\dos-host\rptext.py" @AltJ --nasm $Nasm --work "$DO\rptext"
    # the service of the BIOS's USB boot disk: the hold, the ORIG13 entry, the CHS checks and
    # INIT's half (design record 0051, section 4)
    Later $Py -B "$Repo\tests\dos-host\bhmodel.py" @AltJ --nasm $Nasm --work "$DO\bhmodel"
    # the DOS side of the link to the Windows 9x boot VxD (design record 0051, section 6): its rules
    # (src\dos\rdcuwbl.c) on the build host, with their altered copies, and the shell's part
    # (rdcuwbsh.inc and the boot gate of rdcuwin.inc) on the 386 interpreter, with its own
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$DS" "-I$Repo\src\include" "-I$ClassDir\src\include" "-fo=$DO\" "-fe=$DO\wbmodel.exe" "$TD\wbmodel.c"
    Later "$DO\wbmodel.exe"
    Later $Py -B "$TD\wbalter.py" @AltJ --src "$DS\rdcuwbl.c" --work "$DO\wbalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I{dir}" "-I$Repo\src\include" "-I$ClassDir\src\include" "-fo={dir}\" "-fe={exe}" "$TD\wbmodel.c"
    Later $Py -B "$TD\wbshmodel.py" @AltJ --nasm $Nasm --work "$DO\wbshmodel"
    Later $Py -B "$TD\backmodel.py" --nasm $Nasm --work "$DO\backmodel"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$DS" "-fo=$DO\" "-fe=$DO\backmodel.exe" "$TD\backmodel.c"
    Later "$DO\backmodel.exe"
    # the take-back after Windows 3.x from the USB disk (record 0051, section 5.5), not yet linked
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$DS" "-fo=$DO\" "-fe=$DO\wbvmodel.exe" "$TD\wbvmodel.c"
    Later "$DO\wbvmodel.exe"
    Later $Py -B "$TD\wbvalter.py" @AltJ --src "$DS\rdcuwbv.c" --work "$DO\wbvalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I{dir}" "-fo={dir}\" "-fe={exe}" "$TD\wbvmodel.c"
    # the CD device for MSCDEX (design record 0011, section 5)
    Run $Nasm -f bin "-I$Repo\src\include\" -o "$DOut\RDCUCD.SYS" "$Repo\src\cdrom\rdcucd.asm"
    # WINUSB's programming interface on INT 2Fh D4h for this driver (design record 0007, section
    # 14): the program's own bytes run on an interpreter with models of DOS and the driver, and
    # altered copies of its source, each of which must fail; then the program
    Later $Py -B "$Repo\tests\dos-host\wapitest.py" --nasm $Nasm --work "$DO\wapitest"
    Run $Nasm -f bin "-I$Repo\src\include\" -o "$DOut\RDCUWAPI.COM" "$Repo\src\dostools\rdcuwapi.asm"
    # WINUSB's options for its core image (its build.sh), stack checking off (-s), and each
    # function in a segment of its own (-zm), so that the link leaves out what nothing calls
    # (design record 0002, section 4.52)
    $CF = '-q', '-bt=windows', '-mf', '-s', '-zl', '-zm', '-ox', '-wx', '-we', '-zp4', '-ei', "-I$DS"
    $CoreInc = "-I$CoreDir\src\include"
    # rdc-usb-function-drivers' class-driver contract, its adapter's contract form and the seam host's
    # twin and its helpers, which the storage and HID cores and their glues include (record 0002,
    # sections 4.44 and 4.47.3)
    $ClUp = @("-I$ClassDir\src\include", "-I$ClassDir\src\common", "-I$Repo\src\adapt") + $AudioInc
    $ClassInc = @("-I$ClassDir\src\basic\storage", "-I$ClassDir\src\basic\uas") + $ClUp
    $HidInc = @("-I$ClassDir\src\basic\hid") + $ClUp
    $SerialDir = "$ClassDir\src\class\serial"
    $CdInc = "-I$ClassDir\src\basic\cdrom"
    $CommonInc = "-I$Repo\src\common"
    $ApiInc = "-I$Repo\src\include"
    # the base's side of the sound and camera parts, with each part left out and loaded (design
    # record 0055, section 6), and its altered copies
    $savedInclude = $env:INCLUDE
    $env:INCLUDE = "$W\h;$W\h\nt"
    $PartInc = @("-I$DS", "-I$Repo\src\common", "-I$Repo\src\include", "-I$Repo\src\adapt", "-I$CoreDir\src\include", "-I$ClassDir\src\include", "-I$ClassDir\src\common", "-I$ClassDir\src\class\video") + $AudioInc
    $PartCc = @('-q', '-bt=nt', '-l=nt', '-wx', '-we', '-wcd=202', '-DRDCU_ON_CONTRACT', '-DRDCU_DOS_AUDIO', '-DRDCU_CL_BIGMEM', '-DRDCU_API_V09=1', '-DRDCU_CAM_GLUE') + $PartInc
    New-Item -ItemType Directory -Force "$DO\partmodel" | Out-Null
    RunTestCc wcl386 @PartCc "-fo=$DO\partmodel\" "-fe=$DO\partmodel\partmodel.exe" "$TD\partmodel.c" "$DS\rdcusndbb.c" "$DS\rdcucambb.c"
    Later "$DO\partmodel\partmodel.exe"
    Later $Py -B "$TD\partalter.py" --src "$DS" --work "$DO\partmodel\alt" -- wcl386 @PartCc "-fo={dir}\" "-fe={exe}" "$TD\partmodel.c" "{src1}" "{src2}"
    $env:INCLUDE = $savedInclude
    # The image, on rdc-usb-core's host contract (record 0002, sections 4.47 to 4.47.5; rdc-usb-core
    # record 0056, step 10): this host's units; rdc-usb-core's contract build, src\common (every
    # unit) and the UHCI, OHCI, EHCI and interim xHCI cores; rdc-usb-function-drivers' contract forms
    # (the adapter, the twin, the class binding, the HID and storage glues, the slot layer's
    # services) with the storage, HID and CD cores and the class helpers; and the units of design
    # record 0034, the Thunderbolt and USB4 connection managers, PCI Express hot plug and the
    # ASM4242's handover, with the core's src\usb4 units they reach (sections 3.1, 11.3 and 11.5;
    # questions 873, 878, 928, 964 and 965). Each compiled with RDCU_ON_CONTRACT and the image's
    # options, those of design record 0034 less src\dos. No unit of rdc-usb-core's interim seam is
    # built (section 4.47.5). The test build beside it in out\dos\test: rdcuos.c, rdcusvc.c and
    # rdcustor.c with the test settings (section 4.5), the DOS host's frame check (section 4.47.10),
    # and the core's ASM4242 units in their qemu flavour,
    # so that the emulator's firmware build and board profile are known there and nowhere else
    $CTD = @('-DRDCU_ON_CONTRACT', '-DRDCU_DOS_AUDIO', '-DRDCUMS_TAKE_LOST', $ClBigMem) + $ApiDef
    $VideoDir = "$ClassDir\src\class\video"
    $CamFlags = @('-DRDCU_CAM_GLUE', "-I$VideoDir", "-I$ClassDir\src\include")
    $CFC = @($CF | Where-Object { $_ -ne "-I$DS" })
    # the Thunderbolt and USB4 units (the connection manager and its view), and the settings
    # file's reader and the clock's cross-check, for size (-os): none takes a controller's
    # interrupt or moves a transfer's data, and the image must leave its core window room for the
    # largest pool.  The connection manager's work at the timer and the cross-check from INT 08h
    # are not hot paths
    $CFT = $CFC + '-os'
    $objs = @('rdcuent', 'rdcuswt')
    Run $Nasm -f obj "-I$DO\" $ContractDef -o "$DO\rdcuent.obj" "$DS\rdcuent.asm"
    Run $Nasm -f obj -o "$DO\rdcuswt.obj" "$DS\rdcuswt.asm"
    foreach ($f in 'rdcuini3', 'rdcurtc') { Run wcc386 @CF @CTD -os "-fo=$DO\$f.obj" "$DS\$f.c"; $objs += $f }
    foreach ($f in 'rdcuplat', 'rdcutest', 'rdcupit', 'rdcuirq', 'rdcuctx', 'rdcubusb') { Run wcc386 @CF @CTD "-fo=$DO\$f.obj" "$DS\$f.c"; $objs += $f }
    foreach ($f in 'rdcuos', 'rdcuusb', 'rdcusvc', 'rdcuhcc', 'rdcutpl') { Run wcc386 @CF @CTD @CamFlags $CoreInc "-I$CoreDir\src\common" $CommonInc $ApiInc $ClUp "-fo=$DO\$f.obj" "$DS\$f.c"; $objs += $f }
    foreach ($f in 'rdcuos', 'rdcusvc', 'rdcuini3') { Run wcc386 @CF @CTD $CoreInc $CommonInc $ApiInc -DRDCU_TEST_BUILD "-fo=$DO\${f}t.obj" "$DS\$f.c" }
    foreach ($f in 'rdcuusb', 'rdcuhcc', 'rdcufrm') { Run wcc386 @CF @CTD @CamFlags $CoreInc "-I$CoreDir\src\common" $CommonInc $ApiInc $ClUp -DRDCU_TEST_BUILD "-fo=$DO\${f}t.obj" "$DS\$f.c" }
    Run wcc386 @CF @CTD $CoreInc $ClUp "-fi=$DS\rdcusndbd.h" "-fo=$DO\rdcuclb.obj" "$DS\rdcuclb.c"; $objs += 'rdcuclb'
    Run wcc386 @CF @CTD $CoreInc $ClassInc $CommonInc "-fo=$DO\rdcustor.obj" "$DS\rdcustor.c"; $objs += 'rdcustor'
    Run wcc386 @CF @CTD $CoreInc $ClassInc $CommonInc -DRDCU_TEST_BUILD "-fo=$DO\rdcustot.obj" "$DS\rdcustor.c"
    Run wcc386 @CF @CTD $CoreInc $HidInc $CommonInc "-fo=$DO\rdcuhid.obj" "$DS\rdcuhid.c"; $objs += 'rdcuhid'
    foreach ($f in 'rdcublk', 'rdcukey', 'rdcuspd', 'rdcuapi', 'rdcuxfer', 'rdcuini') { Run wcc386 @CF @CTD @CamFlags $CommonInc $ApiInc @AudioInc "-fo=$DO\$f.obj" "$Repo\src\common\$f.c"; $objs += $f }
    foreach ($f in 'rdcucamg', 'rdcucamp', 'rdcucamh') { Run wcc386 @CF @CTD @CamFlags $CommonInc $ApiInc $CoreInc "-I$Repo\src\adapt" "-I$ClassDir\src\common" "-fi=$DS\rdcucambrn.h" "-fo=$DO\$f.obj" "$Repo\src\common\$f.c"; $objs += $f }
    Run wcc386 @CF @CTD $CommonInc "-fo=$DO\rdcukq.obj" "$DS\rdcukq.c"; $objs += 'rdcukq'
    Run wcc386 @CF @CTD $CommonInc $CdInc $CoreInc "-fo=$DO\rdcucdx.obj" "$Repo\src\common\rdcucdx.c"; $objs += 'rdcucdx'
    Run wcc386 @CF @CTD $CommonInc $CdInc $ClassInc $CoreInc "-fo=$DO\rdcucdl.obj" "$Repo\src\common\rdcucdl.c"; $objs += 'rdcucdl'
    Run wcc386 @CF @CTD @CamFlags "-I$ClassDir\src\common" "-fi=$DS\rdcucambrn.h" "-fo=$DO\rdcuvdco.obj" "$VideoDir\rdcuvdco.c"; $objs += 'rdcuvdco'
    # the sound and camera parts' tables and the base's side of them (design record 0055, section 6)
    Run wcc386 @CF @CTD @CamFlags $CommonInc $ApiInc $CoreInc "-I$Repo\src\adapt" "-I$ClassDir\src\common" "-fo=$DO\rdcucambb.obj" "$DS\rdcucambb.c"; $objs += 'rdcucambb'
    Run wcc386 @CF @CTD @CamFlags $CommonInc $ApiInc $CoreInc "-I$Repo\src\adapt" "-I$ClassDir\src\common" "-fi=$DS\rdcucambrn.h" "-fo=$DO\rdcucambp.obj" "$DS\rdcucambp.c"; $objs += 'rdcucambp'
    Run wcc386 @CF @CTD @CamFlags $CoreInc $HidInc $ClassInc $CommonInc $ApiInc $CdInc "-I$DO" @AudioInc "-fo=$DO\rdcuapid.obj" "$DS\rdcuapid.c"; $objs += 'rdcuapid'
    # design record 0007, section 16: the log on rdc-usb-core's text ring and export, with the
    # core's src\common for usblogx.h
    Run wcc386 @CF @CTD $CoreInc "-I$CoreDir\src\common" "-fo=$DO\rdculgx.obj" "$DS\rdculgx.c"; $objs += 'rdculgx'
    # the NVMe disks behind a tunnel (design record 0052, section 7): the command core, the block
    # glue and the DOS host, inside RDCUDOS.SYS's image
    # the NVMe part (record 0055, section 6): its own units take rdcunvbrn.h's names for the
    # entries the base calls; rdcunvbb.c is the base's side
    foreach ($f in 'rdcunvc', 'rdcunvs') { Run wcc386 @CF @CTD "-I$Repo\src\nvme" $CommonInc "-fo=$DO\$f.obj" "$Repo\src\nvme\$f.c"; $objs += $f }
    Run wcc386 @CF @CTD "-I$Repo\src\nvme" $CommonInc "-fi=$DS\rdcunvbrn.h" "-fo=$DO\rdcunvb.obj" "$Repo\src\nvme\rdcunvb.c"; $objs += 'rdcunvb'
    foreach ($u in 'rdcunvd', 'rdcunvbp') { Run wcc386 @CF @CTD "-I$Repo\src\nvme" $CommonInc "-fi=$DS\rdcunvbrn.h" "-fo=$DO\$u.obj" "$DS\$u.c"; $objs += $u }
    Run wcc386 @CF @CTD "-I$Repo\src\nvme" $CommonInc "-fo=$DO\rdcunvbb.obj" "$DS\rdcunvbb.c"; $objs += 'rdcunvbb'
    # design record 0034's units: rdcutsv.c, the services of its handles (its own names alone,
    # section 11.2; question 919); rdcutb.c, the connection managers; rdcutbd.c, the scan; rdcuhp.c,
    # the hot plug; and the core's src\usb4 units they reach, its view's rdcutbv.c and cm_status.c
    # among them (contract 0.17; lane D0b, section 11.7)
    # design record 0055, section 6: the units of the Thunderbolt and USB4 part, linked between
    # its two boundaries; its own units take rdcutbrn.h's names for the entries the base calls
    # and those of the serial part, after it: rdcusrg.c takes rdcusrbrn.h's names
    # and of the sound and MIDI part and the camera part, between the two
    $SndUnits = @($AudioUnits | ForEach-Object { $_.BaseName }) + @('rdcusndbp')
    $CamUnits = @('rdcucamg', 'rdcucamp', 'rdcucamh', 'rdcuvdco', 'rdcucambp')
    $SerUnits = @('rdcusrg', 'rdcusrac', 'rdcusrch', 'rdcusrpt', 'rdcusrcl', 'rdcusrft', 'rdcusrfb', 'rdcusrpl', 'rdcusrcp', 'rdcusrcx', 'rdcusrbp')
    $NvUnits = @('rdcunvc', 'rdcunvs', 'rdcunvb', 'rdcunvd', 'rdcunvbp')
    $TbUnits = @('rdcutsv', 'rdcutb', 'rdcutbo', 'rdcutbd', 'rdcuhp', 'rdcutbp', 'rdcutbt', 'rdcupcihp', 'tbt_pcihp', 'tbt_brnum',
        'tbt_topo', 'tbt_u4cm', 'tbt_xdp', 'tbt_hw', 'tbt_icm', 'tbt_ring', 'cm_live', 'cm_vals', 'rdcutbv', 'cm_status', 'rdcutbn',
        'rdcuosc', 'cm_osc', 'cm_oscc', 'cm_oscs')
    foreach ($u in @('rdcutsv', 'rdcutb', 'rdcutbo', 'rdcutbd', 'rdcuhp', 'rdcutbp')) {
        Run wcc386 @CFT @CTD $CoreInc "-I$CoreDir\src\usb4" $CommonInc "-fi=$DS\rdcutbrn.h" "-fo=$DO\$u.obj" "$DS\$u.c"
        $objs += $u
    }
    Run wcc386 @CFT @CTD $CoreInc "-I$CoreDir\src\usb4" $CommonInc "-fo=$DO\rdcutbb.obj" "$DS\rdcutbb.c"
    $objs += 'rdcutbb'
    foreach ($n in 1, 2, 3, 4, 5, 6) { Run $Nasm -f obj "-DRDCU_BOUND=$n" -o "$DO\rdcupb$n.obj" "$DS\rdcupart.asm" }
    foreach ($u in @('rdcutbt', 'rdcupcihp', 'tbt_pcihp', 'tbt_brnum', 'tbt_topo', 'tbt_u4cm', 'tbt_xdp', 'tbt_hw', 'tbt_icm', 'tbt_ring', 'cm_live', 'cm_vals', 'rdcutbv', 'cm_status')) {
        Run wcc386 @CFT @CTD $CoreInc "-I$CoreDir\src\usb4" "-fo=$DO\$u.obj" "$CoreDir\src\usb4\$u.c"
        $objs += $u
    }
    # the view's converter for RDCU_FN_TBTREE (design record 0034, section 7.1, lane D6), with the
    # interface's src\include
    Run wcc386 @CFT @CTD $CoreInc $ApiInc "-fo=$DO\rdcutbn.obj" "$Repo\src\common\rdcutbn.c"
    $objs += 'rdcutbn'
    # the ASM4242's platform handover (design record 0034, section 11.5, lane D7): rdcuosc.c with
    # the core's ACPI half and, where the core holds it, its SMBIOS half (question 965), each core
    # unit also in its qemu flavour for the test image (question 964)
    $oscDef = @(if ($OscSm) { '-DRDCU_OSCS' })
    Run wcc386 @CFT @CTD $CoreInc "-I$CoreDir\src\usb4" @oscDef "-fo=$DO\rdcuosc.obj" "$DS\rdcuosc.c"
    $objs += 'rdcuosc'
    $oscTest = @{}
    foreach ($u in @('cm_osc', 'cm_oscc') + @(if ($OscSm) { 'cm_oscs' })) {
        Run wcc386 @CFT @CTD $CoreInc "-I$CoreDir\src\usb4" "-fo=$DO\$u.obj" "$CoreDir\src\usb4\$u.c"
        Run wcc386 @CFT @CTD $CoreInc "-I$CoreDir\src\usb4" -DXHCI_FLAVOUR_QEMU "-fo=$DO\${u}q.obj" "$CoreDir\src\usb4\$u.c"
        $objs += $u
        $oscTest[$u] = "${u}q"
    }
    # rdc-usb-function-drivers' contract units and their DOS glues and wrappers
    foreach ($f in 'storage\rdcumsux', 'storage\rdcumscw', 'storage\rdcumssl', 'storage\rdcumssg', 'storage\rdcumssv', 'hid\rdcuhdco',
            'hid\rdcuhdrp', 'hid\rdcuhdtp', 'hid\rdcuhdsg', 'cdrom\rdcucdco', 'cdrom\rdcucdmc',
            'uas\rdcuuasx', 'uas\rdcuasiu', 'uas\rdcuasdc', 'uas\rdcuasmu', 'uas\rdcuasrp', 'cdrom\rdcuomc') {
        $n = Split-Path -Leaf $f
        $source = if ($n -in 'rdcumssg', 'rdcuhdsg', 'rdcuuasx', 'rdcumsux') { "$Repo\src\adapt\$n.c" } else { "$ClassDir\src\basic\$f.c" }
        Run wcc386 @CF @CTD $ClassInc $HidInc $CdInc $CoreInc "-fo=$DO\$n.obj" $source; $objs += $n
    }
    foreach ($f in 'adapt\rdcuclad', 'adapt\rdcuclch', 'adapt\rdcuclcb', 'common\rdcuclut', 'common\rdcuclsx', 'common\rdcuscmd') {
        $n = Split-Path -Leaf $f
        $source = if ($f -like 'adapt\*') { "$Repo\src\$f.c" } else { "$ClassDir\src\$f.c" }
        Run wcc386 @CF @CTD $CoreInc $ClUp "-fo=$DO\$n.obj" $source; $objs += $n
    }
    # the image's class memory twin takes pages for a large block (record 0036, section 11.6);
    # the host models set the option themselves, so this object is read
    # (not $s: PowerShell names ignore case, and $S is the candidate's source folder)
    foreach ($sym in 'rdcu_big_alloc', 'rdcu_big_free') {
        if (-not (Select-String -LiteralPath "$DO\rdcuclch.obj" -SimpleMatch $sym -Quiet)) { throw "rdcuclch.obj does not call $sym; was it built without $ClBigMem?" }
    }
    # The sound and MIDI engine is part of the contract image (record 0035, S2a).
    Run $Nasm -f obj -o "$DO\rdcuar32.obj" "$Repo\src\common\rdcuar32.asm"
    $objs += 'rdcuar32'
    foreach ($u in $AudioUnits) {
        $n = $u.BaseName
        Run wcc386 @CFC @CTD '-wcd=202' $CoreInc $ClUp "-fi=$DS\rdcusndbrn.h" "-fo=$DO\$n.obj" $u.FullName
        $objs += $n
    }
    Run wcc386 @CFC @CTD '-wcd=202' $CoreInc $ClUp @AudioInc "-fo=$DO\rdcusndbb.obj" "$DS\rdcusndbb.c"; $objs += 'rdcusndbb'
    Run wcc386 @CFC @CTD '-wcd=202' $CoreInc $ClUp @AudioInc "-fi=$DS\rdcusndbrn.h" "-fo=$DO\rdcusndbp.obj" "$DS\rdcusndbp.c"; $objs += 'rdcusndbp'
    # The serial core is built for the contract image only (record 0016, step 2).
    Run wcc386 @CF @CTD $CoreInc $ClUp "-I$SerialDir" $CommonInc $ApiInc "-fi=$DS\rdcusrbrn.h" "-fo=$DO\rdcusrg.obj" "$Repo\src\common\rdcusrg.c"; $objs += 'rdcusrg'
    Run wcc386 @CF @CTD $CoreInc $ClUp "-I$SerialDir" $CommonInc $ApiInc "-fo=$DO\rdcusrbb.obj" "$DS\rdcusrbb.c"; $objs += 'rdcusrbb'
    Run wcc386 @CF @CTD $CoreInc $ClUp "-I$SerialDir" $CommonInc $ApiInc "-fi=$DS\rdcusrbrn.h" "-fo=$DO\rdcusrbp.obj" "$DS\rdcusrbp.c"; $objs += 'rdcusrbp'
    foreach ($f in 'rdcusrac', 'rdcusrch', 'rdcusrpt', 'rdcusrcl') {
        Run wcc386 @CF @CTD $CoreInc $ClUp "-I$SerialDir" "-fo=$DO\$f.obj" "$SerialDir\$f.c"; $objs += $f
    }
    # The pinned bridge modules (record 0016, section 13.8).
    foreach ($unit in 'ftdi/rdcusrft', 'ftdi/rdcusrfb', 'pl2303/rdcusrpl', 'cp210x/rdcusrcp', 'ch34x/rdcusrcx') {
        $f = Split-Path $unit -Leaf
        Run wcc386 @CF @CTD $CoreInc $ClUp "-I$SerialDir" "-fo=$DO\$f.obj" "$ClassDir\src\manufacturer\serial\$unit.c"; $objs += $f
    }
    foreach ($u in $coreUnits) {
        $n = $u.BaseName
        # W202 covers unused static helpers in xhci_list.h.
        $extra = if ($u.Directory.Name -eq 'xhci') {
            @('-wcd=202', "-I$CoreDir/src/xhci", "-I$CoreDir/src/common")
        } else { @() }
        Run wcc386 @CF @CTD $CoreInc @extra "-fo=$DO\$n.obj" $u.FullName
        $objs += $n
    }
    Run wcc386 @CF @CTD $CoreInc $CommonInc $ApiInc "-fo=$DO\rdcuxfd.obj" "$DS\rdcuxfd.c"; $objs += 'rdcuxfd'
    # the image, and the test build's beside it in out\dos\test
    New-Item -ItemType Directory -Force (Join-Path $DOut 'test') | Out-Null
    foreach ($v in @(@('', 'rdcuos', 'rdcusvc', 'rdcustor', 'core'), @('\test', 'rdcuost', 'rdcusvct', 'rdcustot', 'coret'))) {
        $l = @('format raw bin', "name $DOut$($v[0])\RDCUCORE.BIN", 'option offset=0x80004000',
            "option nodefaultlibs, eliminate, quiet, verbose, map=$DO\$($v[4]).map", 'disable 1023',
            # the header, which only the shell and the loader read, and all it names
            'reference _rdcucore_header', 'reference _rdcu_part_list',
            'order clname CODE segment _HDR clname DATA clname BSS segment _BSSHEAD clname STACK clname ZZEND')
        $part = @()
        $serPart = @()
        $sndPart = @()
        $camPart = @()
        $nvPart = @()
        foreach ($f in $objs) {
            $o = if ($f -eq 'rdcuos') { $v[1] } elseif ($f -eq 'rdcusvc') { $v[2] } elseif ($f -eq 'rdcustor') { $v[3] } elseif ($v[0] -ne '' -and $oscTest.ContainsKey($f)) { $oscTest[$f] } else { $f }
            if ($v[0] -ne '' -and $f -in @('rdcuusb', 'rdcuhcc', 'rdcuini3')) { $o = "${f}t" }
            if ($f -in $TbUnits) { $part += "file $DO\$o.obj" } elseif ($f -in $SndUnits) { $sndPart += "file $DO\$o.obj" } elseif ($f -in $CamUnits) { $camPart += "file $DO\$o.obj" } elseif ($f -in $SerUnits) { $serPart += "file $DO\$o.obj" } elseif ($f -in $NvUnits) { $nvPart += "file $DO\$o.obj" } else { $l += "file $DO\$o.obj" }
        }
        if ($v[0] -ne '') { $l += "file $DO\rdcufrmt.obj" }
        # the parts last, between their boundaries (record 0055, section 6.1)
        $l += @("file $DO\rdcupb1.obj") + $part + @("file $DO\rdcupb2.obj") + $sndPart + @("file $DO\rdcupb3.obj") + $camPart + @("file $DO\rdcupb4.obj") + $serPart + @("file $DO\rdcupb5.obj") + $nvPart + @("file $DO\rdcupb6.obj")
        Lnk "$DO\$($v[4]).lnk" $l
        Run wlink "@$DO\$($v[4]).lnk"
        NoRuntimeHelpers "$DO\$($v[4]).map" -all
        # the parts a load can leave out, held on the link (design record 0055, section 6.4)
        RunTest $Py -I -B "$Repo\scripts\check-parts.py" --lnk "$DO\$($v[4]).lnk" --map "$DO\$($v[4]).map" --image "$DOut$($v[0])\RDCUCORE.BIN"
        # every class row the image registers has its place in the table (rdcuclcb.h)
        RunTest $Py -I -B "$Repo\scripts\check-class-rows.py" --wdis "$W\binnt64\wdis.exe" --image "$DOut$($v[0])\RDCUCORE.BIN" --lnk "$DO\$($v[4]).lnk"
    }
    # each image's header carries the version the shell checks (record 0002, section 4.14)
    foreach ($t in "$DOut\RDCUCORE.BIN", "$DOut\test\RDCUCORE.BIN") {
        $hv = [BitConverter]::ToUInt32([IO.File]::ReadAllBytes($t), 44)
        if ($hv -ne $Contract) { throw ("{0}: the header's +44 is {1:X8}, not the contract's version {2:X8}" -f $t, $hv, $Contract) }
    }
    Say ('the images'' headers carry the contract''s version {0:X8} at +44' -f $Contract)
    # each image made as long as its header says (+8, less the link base), which the shell checks
    # (record 0002, section 4.38): the linker ends the file before the 16-byte alignment of the BSS
    foreach ($t in "$DOut\RDCUCORE.BIN", "$DOut\test\RDCUCORE.BIN") {
        $b = [IO.File]::ReadAllBytes($t)
        $pad = [BitConverter]::ToUInt32($b, 8) - 2147500032 - $b.Length     # 80004000h
        if ($pad -lt 0 -or $pad -ge 16) { throw "${t}: $($b.Length) bytes, $pad fewer than its header gives" }
        [IO.File]::WriteAllBytes($t, [byte[]]($b + (New-Object byte[] $pad)))
        if ((Get-Item $t).Length -ne $b.Length + $pad) { throw "${t}: not padded to its header's length" }
        Say "$t padded by $pad byte(s) to its header's length"
    }
    # The removal hook and frame clock check are in the test image alone (questions 370 and 1143).
    # (the loop variable is not $s: PowerShell names ignore case, so $s would overwrite $S, the
    # candidate's source folder, which the candidate part below reads)
    # The shipping parser recognizes the test-only key for its diagnostic.
    foreach ($str in 'made after the hold', 'no command sent', 'dos: frame clock: ') {
        $has = @("$DOut\RDCUCORE.BIN", "$DOut\test\RDCUCORE.BIN" |
            ForEach-Object { [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($_)).Contains($str) })
        if ($has[0] -or -not $has[1]) { throw "'$str': in the release image $($has[0]), in the test image $($has[1])" }
    }
    Say 'the removal and frame clock diagnostics are in the test image alone'
    # The image's size (design record 0034, sections 3.1 and 11.3; questions 878 and 928): each
    # image held with the paging tables and the default pool, and with the most /POOL:n takes
    # (rdcuinit.inc's RDCU_POOL_MAX), to the core window, 8 MB in two page tables since design
    # record 0042, section 3.3, as rdcu_hdr_check holds the image at loading (record 0002, section
    # 4.14); the window and the default pool read from the sources that set them
    $cw = @(Select-String -Path "$DS\rdcuinit.inc" -Pattern '^CORE_WINDOW\s+equ\s+([0-9A-F]+)h')
    if ($cw.Count -ne 1) { throw 'No CORE_WINDOW in src\dos\rdcuinit.inc.' }
    $window = [Convert]::ToInt32($cw[0].Matches[0].Groups[1].Value, 16)
    $cp = @(Select-String -Path "$DS\rdcudos.asm" -Pattern '^CORE_POOL\s+equ\s+(\d+) \* 1024')
    if ($cp.Count -ne 1) { throw 'No CORE_POOL in src\dos\rdcudos.asm.' }
    $poolDefault = [int]$cp[0].Matches[0].Groups[1].Value * 1024
    $pm = @(Select-String -Path "$DS\rdcuikey.inc" -Pattern '^RDCU_INI_DOSPOOLKB_MAX\s+equ\s+(\d+)')
    if ($pm.Count -ne 1) { throw 'No DOS pool bound in src\dos\rdcuikey.inc.' }
    $poolMost = [int]$pm[0].Matches[0].Groups[1].Value * 1024
    foreach ($t in "$DOut\RDCUCORE.BIN", "$DOut\test\RDCUCORE.BIN") {
        # the test image, which nobody receives, has its own most (rdcuinit.inc, RDCU_TEST_POOL_MOST)
        $mostName = if ($t -eq "$DOut\RDCUCORE.BIN") { 'RDCU_POOL_MAX' } else { 'RDCU_TEST_POOL_MOST' }
        $most = if ($t -eq "$DOut\RDCUCORE.BIN") { $poolMost } else { $TestPoolMost * 1024 }
        $end = [BitConverter]::ToUInt32([IO.File]::ReadAllBytes($t), 12) - 2147500032
        $tables = [Math]::Ceiling(($end + 0x4000) / 4096) * 4096
        Say ("{0}: {1} bytes, {2} with its BSS and stack; with the paging tables {3} KB, the largest pool the window leaves {4} KB; the default pool {5}, {8} {6} KB {7}" -f
            $t, (Get-Item $t).Length, $end, ($tables / 1024), (($window - $tables) / 1024),
            $(if ($tables + $poolDefault -le $window) { 'fits' } else { 'does not fit' }), ($most / 1024),
            $(if ($tables + $most -le $window) { 'fits' } else { 'does not fit' }), $mostName)
        if ($tables + $poolDefault -gt $window) { throw "${t}: with the default pool it does not fit the core window" }
        if ($tables + $most -gt $window) { throw "${t}: with $mostName it does not fit the core window" }
    }
    if ($Target -eq 'size') { WaitLater; Say 'size check only: both images fit'; LaterEnd; exit 0 }
    Run $Nasm -f bin "-I$DS\" "-I$Repo\src\include\" "-I$DO\" $ContractDef $OfferCountDef @ApiDef -DRDCU_TEST_BUILD "-DRDCU_TEST_POOL_MOST=$TestPoolMost" -o "$DOut\test\RDCUDOS.SYS" "$DS\rdcudos.asm"
    # the hand-over's undo read in a guest (design record 0017, section 10.5): a driver whose INIT
    # fails after RDCUBOOT's stop, assembled with RDCU_TEST_INITFAIL into out\dos\test alone; the
    # release driver holds nothing of it
    Run $Nasm -f bin "-I$DS\" "-I$Repo\src\include\" "-I$DO\" $ContractDef $OfferCountDef @ApiDef -DRDCU_TEST_BUILD "-DRDCU_TEST_POOL_MOST=$TestPoolMost" -DRDCU_TEST_INITFAIL -o "$DOut\test\RDCUDOSF.SYS" "$DS\rdcudos.asm"
    $has = @("$DOut\RDCUDOS.SYS", "$DOut\test\RDCUDOSF.SYS" |
        ForEach-Object { [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($_)).Contains('INIT made to fail') })
    if ($has[0] -or -not $has[1]) { throw "'INIT made to fail': in the release driver $($has[0]), in the test driver $($has[1])" }
    Say 'the release driver holds nothing of RDCU_TEST_INITFAIL; test\RDCUDOSF.SYS does'
    # the Windows 3.x mouse driver of real and standard mode and the wheel helper (design
    # record 0006), into out\win: linked as the candidate's WINMOUSE.DRV and WINWHEEL.EXE are,
    # under this repository's names and entries; the helper's cursors drawn by
    # scripts\mkcur.py into obj\win (roadmap question 112); each held to its import list,
    # after the import check's self-tests
    $WO = Join-Path $Repo 'obj\win'
    $WOut = Join-Path $Repo 'out\win'
    foreach ($d in $WO, $WOut) { if (Test-Path $d) { Remove-Item -Recurse -Force $d } }
    New-Item -ItemType Directory -Force $WO, $WOut | Out-Null
    # the DOS driver for built-in devices (design record 0058): its device code from rdc-winhid at
    # src\dos\winhid.commit (RDCU_WINHID) and the platform that commit names (RDCU_PLATFORM)
    Run $Py -I -B "$Repo\scripts\build-builtin.py" --watcom "$W" --nasm "$Nasm" --obj "$WO\builtin" --out "$DOut"
    Run $Py -I -B "$Repo\scripts\build-builtin-386.py" --watcom "$W" --nasm "$Nasm" --obj "$WO\builtin386" --out "$DOut"
    # that driver and RDCUDOS.SYS together, on the interpreter, and altered copies of either
    LaterMakes $Py -I -B "$Repo\tests\builtin-dos\together.py" --nasm "$Nasm" --core "$CoreDir" --gen "$DO" --work "$WO\together"
    LaterThen $Py -I -B "$Repo\tests\builtin-dos\together.py" --nasm "$Nasm" --core "$CoreDir" --gen "$DO" --work "$WO\together" --alter
    LaterMakes $Py -I -B "$Repo\tests\builtin-dos\keys.py" --nasm "$Nasm" --core "$CoreDir" --gen "$DO" --work "$WO\keys"
    LaterThen $Py -I -B "$Repo\tests\builtin-dos\keys.py" --nasm "$Nasm" --core "$CoreDir" --gen "$DO" --work "$WO\keys" --alter
    Run $Py -I -B "$Repo\scripts\rdcu-package.py" --dos "$DOut" --contract $ContractHex --package "$DO" --settings-count $OfferCount
    Later $Py -I -B "$Repo\tests\win386\locator.py" --contract $ContractHex --nasm "$Nasm" --work "$WO\locator" --settings-count $OfferCount
    Later $Py -I -B "$Repo\tests\win386\rdcupkg.py" --work "$WO\package-check" --core "$CoreDir" --classes "$ClassDir"
    # The serial part's layout is interface 0.9's: not in a 0.8 comparison image.
    $SerPart = if ($env:RDCU_API_V09 -eq '0') { @() } else { @('--part', 'serial') }
    LaterFirst $Py -I -B "$Repo\scripts\build-win386.py" @AltJ --core-dir "$CoreDir" --class-dir "$ClassDir" --watcom "$W" --nasm "$Nasm" --obj "$WO\win386" --out "$WOut" --package-dir "$DO" --part sound --part camera @SerPart
    # the second pair of enhanced mode images, with the bridge for a separately installed Bluetooth
    # stack, and its VxD (record 0054): beside the plain pair under names of their own
    LaterFirst $Py -I -B "$Repo\scripts\build-win386.py" @AltJ --bt --core-dir "$CoreDir" --class-dir "$ClassDir" --watcom "$W" --nasm "$Nasm" --obj "$WO\win386bt" --out "$WO\bt" --package-dir "$DO" --part sound --part camera @SerPart
    Run $Nasm -f obj "-I$Repo\src\include\" -o "$WO\rdcumous.obj" "$Repo\src\mouse\rdcumous.asm"
    Lnk "$WO\rdcumous.lnk" @(
        'format windows dll', "name $WOut\RDCUMOUS.DRV", 'option modname=MOUSE',
        "option description 'RDCUMOUS USB mouse driver with wheel for Windows 3.x (RDC)'",
        "option quiet, map=$WO\rdcumous.map", 'segment _TEXT preload fixed', 'segment _DATA preload fixed',
        "file $WO\rdcumous.obj",
        'export Inquire.1, Enable.2, Disable.3, MouseGetIntVect.4, WEP, RDCUSBSETWHEELWINDOW=SetWheelWindow',
        'export RDCUSBSETWHEELOPTIONS=SetWheelOptions, RDCUSBAUTOSCROLL=AutoScroll, RDCUSBMIDDLEBUTTON=MiddleButton, RDCUSBWHEELACK=WheelAck',
        'import GetVersion KERNEL.3', 'import GetModuleHandle KERNEL.47',
        'import GetProcAddress KERNEL.50', 'import GetWinFlags KERNEL.132')
    Run wlink "@$WO\rdcumous.lnk"
    NoRuntimeHelpers "$WO\rdcumous.map" -all
    Copy-Item "$Repo\src\wintools\rdcuwhl.rc" "$WO\rdcuwhl.rc"
    Run $Py -B -I "$Repo\scripts\mkcur.py" $WO
    # the programs' icons, drawn here as the cursors are
    Run $Py -B -I "$Repo\scripts\mkico.py" "$WO\icons"
    # linked into each Windows program that uses the far heap: it stays in place in real mode
    Run wcc -q -ml -zw -bt=windows -ox -s -wx -we "-I$W\h\win" "-fo=$WO\rdcurmh.obj" "$Repo\src\wintools\rdcurmh.c"
    Run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W\h\win" "-I$Repo\src\include" "-fo=$WO\rdcuwhl.obj" "$Repo\src\wintools\rdcuwhl.c"
    Push-Location $WO
    try { Run wrc -q -r -bt=windows "-I$W\h\win" "-I$WO\icons" 'rdcuwhl.rc' "-fo=$WO\rdcuwhl.res" } finally { Pop-Location }
    Lnk "$WO\rdcuwhl.lnk" @(
        'system windows', "name $WOut\RDCUWHL.EXE", "option quiet, heapsize=1024, stack=8192, map=$WO\rdcuwhl.map",
        "option description 'RDCUWHL wheel, back / forward and autoscroll helper for Windows 3.x (RDC)'",
        "option resource=$WO\rdcuwhl.res", "file $WO\rdcuwhl.obj")
    Run wlink "@$WO\rdcuwhl.lnk"
    # the installer's part in Windows, the program group helper (design record 0009, section 4.11)
    Run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W\h\win" "-I$Repo\src\installer" "-fo=$WO\rdcugrp.obj" "$Repo\src\installer\rdcugrp.c"
    Run wrc -q -r -bt=windows "-I$W\h\win" "-I$WO\icons" "-fo=$WO\rdcugrp.res" "$Repo\src\installer\rdcugrp.rc"
    Lnk "$WO\rdcugrp.lnk" @(
        'system windows', "name $WOut\RDCUGRP.EXE", "option quiet, heapsize=1024, stack=8192, map=$WO\rdcugrp.map",
        "option description 'RDCUGRP program group helper of the installer for Windows 3.x (RDC)'",
        "option resource=$WO\rdcugrp.res", "file $WO\rdcugrp.obj")
    Run wlink "@$WO\rdcugrp.lnk"
    # SETUP.EXE, the Windows front end of the installer (design record 0053): its DOS part first,
    # a program of its own held to its host test, then the window with the installer's own modules
    # and the file of choices
    Run $Nasm -w+all -f bin -o "$WO\rdcustub.exe" "$Repo\src\installer\rdcustub.asm"
    RunTest $Py -B "$Repo\tests\installer\stubtest.py" "$WO\rdcustub.exe"
    # the enhanced mode admission gate as the installer's programs are compiled with it
    $GateD = @(& $Py -I -B "$Repo\scripts\rdcu-package.py" --gate-defines)
    if ($LASTEXITCODE -ne 0) { throw 'the enhanced mode gate could not be read' }
    # -zt=256, and 128 for the engine: its data would not fit DGROUP beside its stack with more
    foreach ($f in 'rdcuwset', 'rdcuchs', 'rdcuwins') {
        Run wcc -q -ml -zw -bt=windows -zt=256 -zm -ox -s -wx -we "-I$W\h\win" "-I$Repo\src\installer" @GateD "-fo=$WO\s_$f.obj" "$Repo\src\installer\$f.c"
    }
    # the DOS Setup's engine, run by the window (design record 0053, section 11), what it needs
    # under Windows, and the update that RDCUDOX.SYS puts in at the next start (section 12)
    foreach ($f in 'rdcusetu', 'rdcuwrun', 'rdcuscan', 'rdcupkg', 'rdcuedit', 'rdcuheld', 'rdcuhdos', 'rdcudox', 'rdcudoxp') {
        Run wcc -q -ml -zw -bt=windows -zt=128 -zm -ox -s -wx -we "-I$W\h\win" "-I$Repo\src\installer" @GateD -DRDCU_WINSETUP "-fo=$WO\s_$f.obj" "$Repo\src\installer\$f.c"
    }
    # the engine once more as RDCUUNI, for the removal in the window
    Run wcc -q -ml -zw -bt=windows -zt=32 -zm -ox -s -wx -we "-I$W\h\win" "-I$Repo\src\installer" @GateD -DRDCU_WINSETUP -DUNINST "-fo=$WO\s_rdcuunin.obj" "$Repo\src\installer\rdcusetu.c"
    Run wrc -q -r -bt=windows "-I$W\h\win" "-I$Repo\src\installer" "-I$WO\icons" "-fo=$WO\rdcuwset.res" "$Repo\src\installer\rdcuwset.rc"
    Lnk "$WO\setup.lnk" @(
        'system windows', "name $WOut\SETUP.EXE",
        "option quiet, eliminate, nofarcalls, heapsize=4096, stack=16384, map=$WO\setup.map, modname=RDCUSETW",
        "option description 'RDC USB for DOS Setup (RDC)'",
        "option stub=$WO\rdcustub.exe", "option resource=$WO\rdcuwset.res",
        "file $WO\s_rdcuwset.obj", "file $WO\s_rdcuchs.obj", "file $WO\s_rdcuscan.obj",
        "file $WO\s_rdcuwins.obj", "file $WO\s_rdcupkg.obj", "file $WO\s_rdcuedit.obj", "file $WO\s_rdcusetu.obj",
        "file $WO\s_rdcuwrun.obj", "file $WO\s_rdcuheld.obj", "file $WO\s_rdcuhdos.obj",
        "file $WO\s_rdcudox.obj", "file $WO\s_rdcudoxp.obj", "file $WO\s_rdcuunin.obj", "file $WO\rdcurmh.obj")
    Run wlink "@$WO\setup.lnk"
    RunTest $Py -I -B "$Repo\scripts\check-dgroup.py" "$WO\setup.map"
    # the Windows 3.0 sound driver of real and standard mode (design record 0035, section 6,
    # step S6), from WINUSB 1.4-pre's src/win/winbeep.c by scripts\arrival\sound-ranges.json:
    # its pure parts' host test first, built for the build host and run, then their altered
    # copies, each of which must fail; then the driver by WINUSB's flags for WINBEEP.DRV, with
    # the library entry src\sound\rdcusndl.asm and src\sound\rdcuar16.asm's arithmetic helpers
    # in place of the C library's (roadmap question 15)
    $TS = Join-Path $Repo 'tests\sound'
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\sound" "-fo=$WO\" "-fe=$WO\beepmodel.exe" "$TS\beepmodel.c" "$Repo\src\sound\rdcubep.c"
    Later "$WO\beepmodel.exe"
    Later $Py -B "$TS\bepalter.py" @AltJ --src "$Repo\src\sound\rdcubep.c" --work "$WO\bepalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$Repo\src\sound" "-fo={inc}\" "-fe={exe}" "$TS\beepmodel.c" "{src}"
    $env:INCLUDE = "$W\h"
    Run $Nasm -f obj -o "$WO\rdcuar16.obj" "$Repo\src\sound\rdcuar16.asm"
    Run $Nasm -f obj "-I$Repo\src\include\" -o "$WO\rdcusndl.obj" "$Repo\src\sound\rdcusndl.asm"
    Run wcc -q -ml -zu -s -bt=windows -ox -wx -zl "-I$W\h\win" "-I$Repo\src\include" "-I$Repo\src\sound" "-fo=$WO\rdcubeep.obj" "$Repo\src\sound\rdcubeep.c"
    Run wcc -q -ml -zu -s -bt=windows -ox -wx -zl "-I$W\h\win" "-I$Repo\src\include" "-I$Repo\src\sound" "-fo=$WO\rdcubep.obj" "$Repo\src\sound\rdcubep.c"
    Lnk "$WO\rdcubeep.lnk" @(
        'format windows dll', "name $WOut\RDCUBEEP.DRV", 'option modname=SOUND',
        "option description 'RDCUBEEP sound driver for Windows 3.0 (RDC)'",
        "option quiet, map=$WO\rdcubeep.map", 'segment type CODE preload fixed', 'segment type DATA preload fixed',
        "file $WO\rdcusndl.obj, $WO\rdcubeep.obj, $WO\rdcubep.obj, $WO\rdcuar16.obj",
        "library $W\lib286\win\windows.lib",
        'import CREATESYSTEMTIMER SYSTEM.2, KILLSYSTEMTIMER SYSTEM.3, GETSYSTEMMSECCOUNT SYSTEM.6',
        'export OPENSOUND.1, CLOSESOUND.2, SETVOICEQUEUESIZE.3, SETVOICENOTE.4, SETVOICEACCENT.5',
        'export SETVOICEENVELOPE.6, SETSOUNDNOISE.7, SETVOICESOUND.8, STARTSOUND.9, STOPSOUND.10',
        'export WAITSOUNDSTATE.11, SYNCALLVOICES.12, COUNTVOICENOTES.13, GETTHRESHOLDEVENT.14',
        'export GETTHRESHOLDSTATUS.15, SETVOICETHRESHOLD.16, DOBEEP.17, MYOPENSOUND.18, WEP.19',
        'export ENABLE.20, DISABLE.21')
    Run wlink "@$WO\rdcubeep.lnk"
    NoRuntimeHelpers "$WO\rdcubeep.map" -all
    # the Windows 3.1 and Windows 3.0 with the Multimedia Extensions sound driver of
    # standard mode (design record 0035, section 6, step S5), from WINUSB 1.4-pre's
    # src\win\winsound.c by the same range map: its pure parts' host test first, built
    # for the build host and run, then their altered copies, each of which must fail;
    # then the driver by WINUSB's flags for WINSOUND.DRV, module RDCUSND, with the
    # library entry and src\sound\rdcuar16.asm's arithmetic helpers in place of the C
    # library's (roadmap question 15)
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$Repo\src\sound" "-fo=$WO\" "-fe=$WO\sndmodel.exe" "$TS\sndmodel.c" "$Repo\src\sound\rdcusndd.c"
    Later "$WO\sndmodel.exe"
    Later $Py -B "$TS\inialter.py" --work "$WO\inialter"
    Later $Py -B "$TS\sndalter.py" @AltJ --src "$Repo\src\sound\rdcusndd.c" --work "$WO\sndalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$Repo\src\sound" "-fo={inc}\" "-fe={exe}" "$TS\sndmodel.c" "{src}"
    Later $Py -B "$Repo\tests\dos-host\irqkeep.py" --root "$Repo"
    $env:INCLUDE = "$W\h"
    Run wcc -q -ml -zu -s -bt=windows -ox -wx -zl "-I$W\h\win" "-I$Repo\src\include" "-I$Repo\src\sound" "-fo=$WO\rdcusnd.obj" "$Repo\src\sound\rdcusnd.c"
    Run wcc -q -ml -zu -s -bt=windows -ox -wx -zl "-I$W\h\win" "-I$Repo\src\include" "-I$Repo\src\sound" "-fo=$WO\rdcusndd.obj" "$Repo\src\sound\rdcusndd.c"
    Run wcc -q -ml -zu -s -bt=windows -ox -wx -zl "-I$W\h\win" "-I$Repo\src\include" "-I$Repo\src\sound" "-fo=$WO\rdcusini.obj" "$Repo\src\sound\rdcusini.c"
    Lnk "$WO\rdcusnd.lnk" @(
        'format windows dll', "name $WOut\RDCUSND.DRV", 'option modname=RDCUSND',
        "option description 'RDCUSND wave, MIDI and aux driver for Windows 3.x (RDC)'",
        "option quiet, map=$WO\rdcusnd.map", 'segment type CODE preload fixed', 'segment type DATA preload fixed',
        "file $WO\rdcusndl.obj, $WO\rdcusnd.obj, $WO\rdcusndd.obj, $WO\rdcusini.obj, $WO\rdcuar16.obj",
        "library $W\lib286\win\windows.lib, $W\lib286\win\mmsystem.lib",
        'import GETSYSTEMMSECCOUNT SYSTEM.6',
        'export WEP, DRIVERPROC.1, WODMESSAGE.2, WIDMESSAGE.3, MODMESSAGE.4, MIDMESSAGE.5, AUXMESSAGE.6, TIMERPROC')
    Run wlink "@$WO\rdcusnd.lnk"
    NoRuntimeHelpers "$WO\rdcusnd.map" -all
    # The Windows 3.x communications driver (design record 0016, step 7e).
    foreach ($part in 'rdcucomm', 'rdcucomd', 'rdcucomq', 'rdcucomu') {
        Run wcc -q -ml -zu -s -bt=windows -ox -wx -we -zl "-I$W\h\win" "-I$Repo\src\comm" "-fo=$WO\$part.obj" "$Repo\src\comm\$part.c"
    }
    foreach ($part in 'rdcucoml', 'rdcucomi') {
        Run $Nasm -f obj "-I$Repo\src\include\" -o "$WO\$part.obj" "$Repo\src\comm\$part.asm"
    }
    Lnk "$WO\rdcucomm.lnk" @(
        'format windows dll', "name $WOut\RDCUCOMM.DRV", 'option modname=COMM',
        "option description 'RDCUCOMM communications driver for Windows 3.x (RDC)'",
        "option quiet, map=$WO\rdcucomm.map", 'segment type CODE preload fixed', 'segment type DATA preload fixed',
        "file $WO\rdcucoml.obj, $WO\rdcucomi.obj, $WO\rdcucomm.obj, $WO\rdcucomd.obj, $WO\rdcucomq.obj, $WO\rdcucomu.obj, $WO\rdcuar16.obj",
        "library $W\lib286\win\windows.lib",
        "@$Repo\src\comm\rdcucomm.lnk")
    Run wlink "@$WO\rdcucomm.lnk"
    NoRuntimeHelpers "$WO\rdcucomm.map" -all
    Run wcc -q -ml -zw -bt=windows -ox -s -wx -we "-I$W\h\win" "-fo=$WO\rdcucsv.obj" "$Repo\src\comm\rdcucsv.c"
    Run wrc -q -r -bt=windows "-I$W\h\win" "-I$WO\icons" "-fo=$WO\rdcucsv.res" "$Repo\src\comm\rdcucsv.rc"
    Lnk "$WO\rdcucsv.lnk" @(
        'system windows', "name $WOut\RDCUCSV.EXE", "option description 'RDCUCSV'", "option quiet, heapsize=1024, stack=8192, map=$WO\rdcucsv.map",
        'segment type CODE preload moveable', 'segment class CODE preload fixed',
        "option resource=$WO\rdcucsv.res", "file $WO\rdcucsv.obj")
    Run wlink "@$WO\rdcucsv.lnk"
    RunTest $Py -B "$TD\commexp.py" "$WOut\RDCUCOMM.DRV" --map "$WO\rdcucomm.map" --helper "$WOut\RDCUCSV.EXE" --helper-map "$WO\rdcucsv.map"
    # Design record 0016, step 7f. The probe runs in the guest, the comparer here.
    Run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W\h\win" "-fo=$WO\rdcucmt.obj" "$Repo\src\wintools\rdcucmt.c"
    Lnk "$WO\rdcucmt.lnk" @(
        'system windows', "name $WOut\RDCUCMT.EXE", "option quiet, heapsize=1024, stack=8192, map=$WO\rdcucmt.map",
        "option description 'RDCUCMT communications comparison program for Windows 3.x (RDC)'",
        "file $WO\rdcucmt.obj")
    Run wlink "@$WO\rdcucmt.lnk"

    Run wcc -q -ml -5 -zw -bt=windows -ox -s -wx -we "-I$W\h\win" "-I$Repo\src\include" "-fo=$WO\rdcutim.obj" "$Repo\src\wintools\rdcutim.c"
    Run $Nasm -f obj -o "$WO\rdcutima.obj" "$Repo\src\wintools\rdcutim.asm"
    Lnk "$WO\rdcutim.lnk" @(
        'system windows', "name $WOut\RDCUTIM.EXE", "option quiet, heapsize=1024, stack=8192, map=$WO\rdcutim.map",
        'segment type CODE preload fixed', 'segment type DATA preload fixed',
        'import CREATESYSTEMTIMER SYSTEM.2, KILLSYSTEMTIMER SYSTEM.3', "file $WO\rdcutim.obj", "file $WO\rdcutima.obj")
    Run wlink "@$WO\rdcutim.lnk"
    Run wcc -q -ms -bt=dos -ox -s -wx -we "-I$Repo\src\include" "-fo=$WO\rdcupt17.obj" "$Repo\src\dostools\rdcupt17.c"
    Lnk "$WO\rdcupt17.lnk" @('system dos', "name $DOut\RDCUPT17.EXE", "option quiet, stack=4096, map=$WO\rdcupt17.map", "file $WO\rdcupt17.obj")
    Run wlink "@$WO\rdcupt17.lnk"
    Later $Py -B "$TD\timsum.py" --self-test
    Later $Py -B "$TD\commcmp.py" --self-test
    $WinBins = @("$WOut\RDCUMOUS.DRV", "$WOut\RDCUWHL.EXE", "$WOut\RDCUGRP.EXE", "$WOut\SETUP.EXE", "$WOut\RDCUBEEP.DRV", "$WOut\RDCUSND.DRV", "$WOut\RDCUCOMM.DRV", "$WOut\RDCUCSV.EXE", "$WOut\RDCUCMT.EXE", "$WOut\RDCUTIM.EXE")
    Later $Py -B "$Repo\scripts\check-imports.py" --self-test --work "$WO\importtest" @WinBins
    RunTest $Py -B "$Repo\scripts\check-imports.py" @WinBins
    # Windows Setup's file for the mouse driver (design record 0006, section 11), as it is
    Copy-Item "$Repo\src\installer\OEMSETUP.INF" "$WOut\OEMSETUP.INF"
    # the installer and the uninstaller (design record 0009), 16-bit DOS programs in the large
    # model into out\dos: rdcuedit.c's host test first, built for the build host and run on
    # tests\installer\fixtures (a failure stops the build); then WINUSB's flags for its
    # installer (-ox -s) and a stack of 12,288 bytes. DOS programs, not LE or NE images, so
    # the import check does not read them
    $IO = Join-Path $Repo 'obj\installer'
    $SI = Join-Path $Repo 'src\installer'
    $TI = Join-Path $Repo 'tests\installer'
    if (Test-Path $IO) { Remove-Item -Recurse -Force $IO }
    New-Item -ItemType Directory -Force $IO, "$IO\run" | Out-Null
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$SI" "-fo=$IO\" "-fe=$IO\guardtest.exe" "$TI\guardtest.c" "$SI\rdcuedit.c" "$SI\rdcupkg.c" "$SI\rdcuwins.c" "$SI\rdcuchs.c"
    New-Item -ItemType Directory -Force "$IO\guard" | Out-Null
    Push-Location "$IO\guard"
    try { RunTest "$IO\guardtest.exe" } finally { Pop-Location }
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$SI" "-fo=$IO\" "-fe=$IO\insttest.exe" "$TI\insttest.c" "$SI\rdcuedit.c" "$SI\rdcupkg.c" "$SI\rdcuwins.c" "$SI\rdcuchs.c"
    $env:INCLUDE = "$W\h"
    $InstMap = @()
    if ($env:DOSJ_ALTER_FULL -ne '1') { $InstMap = @('--map', "$IO\checks.map") }
    LaterMakes "$IO\insttest.exe" "$TI\fixtures" "$IO\run" @InstMap
    LaterThen $Py -B "$Repo\tests\dos-host\initmodel.py" @AltJ --nasm $Nasm --work "$DO\initmodel-setup" --contract ('0x{0:X8}' -f $Contract) --host-header "$CoreDir\src\include\rdcuhost.h" --ini-parsers "$DO\iniimage.exe" "$DO\iniimage-test.exe" --setup-fixtures "$IO\run"
    $env:INCLUDE = "$W\h;$W\h\nt"
    LaterThen $Py -B "$TI\instalter.py" @AltJ --src "$SI\rdcuedit.c" --fixtures "$TI\fixtures" --work "$IO\alter" @InstMap -- wcl386 -q -bt=nt -l=nt -w0 "-I$SI" "-fe={exe}" "$TI\insttest.c" "{src}" "$SI\rdcupkg.c" "$SI\rdcuwins.c" "$SI\rdcuchs.c"
    # the release set, the selector, the other packages and the memory figure as Setup reads
    # them (design record 0048, sections 10.4 to 10.6): rdcupkg.c's host test, then its
    # altered copies
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$SI" "-fo=$IO\" "-fe=$IO\pkgtest.exe" "$TI\pkgtest.c" "$SI\rdcupkg.c"
    New-Item -ItemType Directory -Force "$IO\pkgrun" | Out-Null
    RunTest "$IO\pkgtest.exe" "$IO\pkgrun"
    Later $Py -B "$TI\pkgalter.py" @AltJ --src "$SI\rdcupkg.c" --fixtures "$IO\pkgrun" --work "$IO\pkgalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SI" "-fe={exe}" "$TI\pkgtest.c" "{src}"
    # the Windows installations' decision (design record 0009, sections 4.7 and 4.8): its host
    # test on the fixture folders first, then its altered copies
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$SI" "-fo=$IO\" "-fe=$IO\winstest.exe" "$TI\winstest.c" "$SI\rdcuwins.c"
    $env:INCLUDE = "$W\h"
    RunTest "$IO\winstest.exe" "$TI\fixtures"
    $env:INCLUDE = "$W\h;$W\h\nt"
    Later $Py -B "$TI\winsalter.py" @AltJ --src "$SI\rdcuwins.c" --fixtures "$TI\fixtures" --work "$IO\winalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SI" "-fe={exe}" "$TI\winstest.c" "{src}"
    $env:INCLUDE = "$W\h"
    # the file of choices between SETUP.EXE and Setup (design record 0053, section 3)
    $env:INCLUDE = "$W\h;$W\h\nt"
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$SI" "-fo=$IO\" "-fe=$IO\chstest.exe" "$TI\chstest.c" "$SI\rdcuchs.c" "$SI\rdcupkg.c"
    Later "$IO\chstest.exe"
    Later $Py -B "$TI\chsalter.py" @AltJ --src "$SI\rdcuchs.c" --work "$IO\chsalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SI" "-fe={exe}" "$TI\chstest.c" "{src}" "$SI\rdcupkg.c"
    # RDCUDOX.SYS, which finishes at the next start what the Windows 3.x window prepared (design
    # record 0053, section 12): its steps and Setup's part before them on a model of a disk, cut
    # and failed at every write, and their altered copies; then the program, a flat 16-bit image
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$SI" "-fo=$IO\" "-fe=$IO\doxtest.exe" "$TI\doxtest.c" "$SI\rdcudox.c" "$SI\rdcuheld.c" "$SI\rdcudoxp.c" "$SI\rdcuedit.c" "$SI\rdcupkg.c" "$SI\rdcuwins.c"
    Later "$IO\doxtest.exe"
    Later $Py -B "$TI\doxalter.py" @AltJ --src "$SI\rdcudox.c" --held "$SI\rdcuheld.c" --work "$IO\doxalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SI" "-fe={exe}" "$TI\doxtest.c" "{src}" "{held}" "$SI\rdcudoxp.c" "$SI\rdcuedit.c" "$SI\rdcupkg.c" "$SI\rdcuwins.c"
    $env:INCLUDE = "$W\h"
    foreach ($f in 'rdcudox', 'rdcudoxd') { Run wcc -q -bt=dos -ms -3 -zl -zls -s -os -wx -we "-I$SI" "-fo=$IO\x_$f.obj" "$SI\$f.c" }
    Run $Nasm -w+all -w-reloc-abs-word -w-reloc-rel-word -f obj -o "$IO\rdcudoxa.obj" "$SI\rdcudoxa.asm"
    @('format raw bin', "name $IO\RDCUDOX.SYS", "option quiet, map=$IO\rdcudox.map, nodefaultlibs",
        'disable 1014, 1023', "file $IO\rdcudoxa.obj", "file $IO\x_rdcudox.obj",
        "file $IO\x_rdcudoxd.obj") | Set-Content -Encoding ascii "$IO\rdcudox.lnk"
    Run wlink "@$IO\rdcudox.lnk"
    RunTest $Py -B "$TI\doximg.py" "$IO\RDCUDOX.SYS" "$IO\rdcudox.map" "$SI\rdcudox.h"
    Copy-Item "$IO\RDCUDOX.SYS" "$DOut\RDCUDOX.SYS"
    $env:INCLUDE = "$W\h;$W\h\nt"
    # what Setup asks a PC about its built-in pad: the ACPI walk and INT 15h C2h (record 0058)
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$SI" "-fo=$IO\" "-fe=$IO\lapftest.exe" "$TI\lapftest.c"
    Later "$IO\lapftest.exe"
    Later $Py -B "$TI\lapfalter.py" --src "$SI\rdculapf.h" --work "$IO\lapfalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I{inc}" "-I$SI" "-fe={exe}" "$TI\lapftest.c"
    # the full screens' restart question and exit text (design record 0056)
    RunTestCc wcl386 -q -bt=nt -l=nt -wx -we "-I$SI" "-fo=$IO\" "-fe=$IO\scrtest.exe" "$TI\scrtest.c" "$SI\rdcscr.c"
    Later "$IO\scrtest.exe"
    $env:INCLUDE = "$W\h"
    # -zt=256: arrays of 256 bytes or more go to far segments, which keeps DGROUP under 64 KB
    $GateD = @(& $Py -I -B "$Repo\scripts\rdcu-package.py" --gate-defines)
    if ($LASTEXITCODE -ne 0) { throw 'the enhanced mode gate could not be read' }
    # -zm and the linker's eliminate: a segment a function, and those nobody calls left out; with
    # -os this keeps the memory the full screens need (design record 0056)
    $IC = @('-q', '-ml', '-bt=dos', '-zt=256', '-ox', '-os', '-zm', '-s', '-wx', '-we', "-I$SI", '-DRDC_SCREENS') + $GateD
    # -zm above also lets this module pass what one 64 KB code segment holds
    Run wcc @IC "-fo=$IO\rdcuedit.obj" "$SI\rdcuedit.c"
    Run wcc @IC "-fo=$IO\rdcuwins.obj" "$SI\rdcuwins.c"
    Run wcc @IC "-fo=$IO\rdcupkg.obj" "$SI\rdcupkg.c"
    Run wcc @IC "-fo=$IO\rdcuchs.obj" "$SI\rdcuchs.c"
    Run wcc @IC "-fo=$IO\rdcuscan.obj" "$SI\rdcuscan.c"
    foreach ($f in 'rdcuheld', 'rdcuhdos', 'rdcudox', 'rdcudoxp') { Run wcc @IC "-fo=$IO\$f.obj" "$SI\$f.c" }
    # the resident sizes Setup prints (design record 0048, section 10.6), from the release
    # shell's symbol map into the installer's obj folder
    Run $Py -B "$Repo\scripts\gen-memfig.py" --self-test
    Run $Py -B "$Repo\scripts\gen-memfig.py" "$DO\rdcudos.map" "$IO\rdcumem.h"
    Run wcc @IC "-I$IO" "-fo=$IO\rdcuins.obj" "$SI\rdcusetu.c"
    Run wcc @IC "-I$IO" -DUNINST "-fo=$IO\rdcuuni.obj" "$SI\rdcusetu.c"
    Run wcc @IC "-fo=$IO\rdcscr.obj" "$SI\rdcscr.c"
    Run wcc @IC "-fo=$IO\rdcscrd.obj" "$SI\rdcscrd.c"
    Copy-Item "$Repo\src\dos\rdcusbd.ini" "$DOut\RDCUSBD.INI"
    foreach ($p in @(@('rdcuins', 'RDCUINS.EXE'), @('rdcuuni', 'RDCUUNI.EXE'))) {
        # the screens' DOS side: the installer alone
        $Scrd = if ($p[0] -eq 'rdcuins') { "file $IO\rdcscrd.obj" }
        Lnk "$IO\$($p[0]).lnk" (@('system dos', "name $DOut\$($p[1])", "option quiet, eliminate, packcode=57344, stack=12288, map=$IO\$($p[0]).map",
            "file $IO\$($p[0]).obj", "file $IO\rdcuedit.obj", "file $IO\rdcuwins.obj", "file $IO\rdcupkg.obj",
            "file $IO\rdcuscan.obj", "file $IO\rdcuchs.obj", "file $IO\rdcscr.obj", "file $IO\rdcuheld.obj",
            "file $IO\rdcuhdos.obj", "file $IO\rdcudox.obj", "file $IO\rdcudoxp.obj") + @($Scrd | Where-Object { $_ }))
        Run wlink "@$IO\$($p[0]).lnk"
        RunTest $Py -I -B "$Repo\scripts\check-dgroup.py" "$IO\$($p[0]).map"
        RunTest $Py -I -B "$Repo\scripts\check-codeseg.py" "$IO\$($p[0]).map"
    }
    RunTest $Py -I -B "$Repo\scripts\check-codeseg.py" --self-test
    RunTest $Py -I -B "$Repo\scripts\check-setupmem.py" --self-test
    RunTest $Py -I -B "$Repo\scripts\check-setupmem.py" "$DOut\RDCUINS.EXE" "$IO\rdcuins.map" "$SI\rdcscrd.c"
    # /COMM takes both files from the directory beside RDCUINS.EXE.
    Copy-Item -LiteralPath "$WOut\RDCUCOMM.DRV", "$WOut\RDCUCSV.EXE" -Destination $DOut
    # the DOS tool (design record 0012, section 12): its formatting's host test first, built for
    # the build host and run on tests\dostool\expected (a failure stops the build); the same test
    # as a 16-bit DOS program for the guest, its large arrays in far segments (-zt); then
    # RDCUTRDO.EXE by WINUSB's flags for its tools (-ox -s) with a stack of 8,192 bytes, held to
    # the budgets of section 3 (64 KB on disk and 128 KB of conventional memory).
    # A DOS program, so the import check does not read it.
    $TO = Join-Path $Repo 'obj\dostool'
    $SD = Join-Path $Repo 'src\dostools'
    $TD2 = Join-Path $Repo 'tests\dostool'
    $SInc = Join-Path $Repo 'src\include'
    if (Test-Path $TO) { Remove-Item -Recurse -Force $TO }
    New-Item -ItemType Directory -Force $TO, "$TO\run", "$TO\t16" | Out-Null
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SInc" "-I$SD" "-I$TD2" "-fo=$TO\" "-fe=$TO\tooltest.exe" "$TD2\tooltest.c" `
        "$TD2\trvec.c" "$SD\rdcufmt.c" "$SD\rdcufs.c" "$SD\rdcudesc.c" "$SD\rdcucall.c" "$SD\rdculxf.c"
    $env:INCLUDE = "$W\h"
    RunTest "$TO\tooltest.exe" "$TD2\expected" "$TO\run"
    $TC = '-q', '-ml', '-bt=dos', '-zt=1024', '-wx', '-we', "-I$SInc", "-I$SD", "-I$TD2"
    $tobjs = @()
    foreach ($f in @("$TD2\tooltest.c", "$TD2\trvec.c", "$SD\rdcufmt.c", "$SD\rdcufs.c", "$SD\rdcudesc.c", "$SD\rdcucall.c", "$SD\rdculxf.c")) {
        $b = [IO.Path]::GetFileNameWithoutExtension($f)
        Run wcc @TC "-fo=$TO\t16\$b.obj" $f
        $tobjs += "file $TO\t16\$b.obj"
    }
    Lnk "$TO\tooltest.lnk" (@('system dos', "name $DOut\test\TOOLTEST.EXE", "option quiet, stack=16384, map=$TO\tooltest.map") + $tobjs)
    Run wlink "@$TO\tooltest.lnk"
    $DC = '-q', '-ml', '-bt=dos', '-ox', '-os', '-s', '-wx', '-we', "-I$SInc", "-I$SD"
    $dobjs = @()
    foreach ($b in 'rdcuinfo', 'rdcufmt', 'rdcufs', 'rdcudesc', 'rdcucall', 'rdculxf', 'rdcucamt', 'rdcucamf') {
        $CameraFrame = @()
        if ($b -eq 'rdcucamf') { $CameraFrame += '-dCF_NO_STDIO' }
        Run wcc @DC @CameraFrame "-fo=$TO\$b.obj" "$SD\$b.c"
        $dobjs += "file $TO\$b.obj"
    }
    Lnk "$TO\rdcuinfo.lnk" (@('system dos', "name $DOut\RDCUTRDO.EXE", "option quiet, stack=8192, map=$TO\rdcuinfo.map") + $dobjs)
    Run wlink "@$TO\rdcuinfo.lnk"
    RunTest $Py -I -B "$Repo\scripts\check-dos-tool.py" --self-test
    RunTest $Py -I -B "$Repo\scripts\check-dos-tool.py" --test-allocation "$SD\rdcuinfo.c" "$TO\rdcuinfo.lnk"
    RunTest $Py -I -B "$Repo\scripts\check-dos-tool.py" "$DOut\RDCUTRDO.EXE" "$TO\rdcuinfo.map"
    # the disk read benchmark (design record 0020, section 7): its run's host test first, built
    # for the build host and run (a failure stops the build); the same test as a 16-bit DOS
    # program for the guest; then RDCUBNCH.EXE by the tool's flags with a stack of 8,192 bytes
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SD" "-fo=$TO\" "-fe=$TO\bnchtest.exe" "$TD2\bnchtest.c" "$SD\rdcubrun.c"
    $env:INCLUDE = "$W\h"
    Later "$TO\bnchtest.exe"
    # the DOS camera tool's frame files (roadmap Phase 9, task 9.3): the host test over its
    # vectors first, then its altered copies of src\dostools\rdcucamf.c, each of which must
    # fail (a failure stops the build)
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SD" "-fo=$TO\" "-fe=$TO\camftest.exe" "$TD2\camftest.c" "$SD\rdcucamf.c"
    Later "$TO\camftest.exe"
    Later $Py -B "$TD2\camfalter.py" @AltJ --src "$SD\rdcucamf.c" --work "$TO\alter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SD" "-fo={inc}\" "-fe={exe}" "$TD2\camftest.c" "{src}"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SInc" "-I$SD" "-fo=$TO\" "-fe=$TO\camttest.exe" "$TD2\camttest.c" "$SD\rdcucamt.c" "$SD\rdcucamf.c"
    RunTest "$TO\camttest.exe" "$TO\camtest.jpg"
    Later $Py -B "$TD2\camtalter.py" @AltJ --src "$SD\rdcucamt.c" --work "$TO\camalter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SInc" "-I$SD" "-fo={inc}\" "-fe={exe}" "$TD2\camttest.c" "{src}" "$SD\rdcucamf.c"
    Later $Py -I -B "$TD2\infotest.py" --src "$SD\rdcuinfo.c" --driver "$Repo\src\common\rdcuapi.c" --work "$TO\infotest" -- wcl386 -q -bt=nt -l=nt -wx -we "-I$SInc" "-I$SD" "-fo={inc}\" "-fe={exe}" "{src}" "$SD\rdcudesc.c" "$SD\rdcufmt.c" "$SD\rdcucamt.c" "$SD\rdcucamf.c"
    $env:INCLUDE = "$W\h"
    $bobjs = @()
    foreach ($f in @("$TD2\bnchtest.c", "$SD\rdcubrun.c")) {
        $b = [IO.Path]::GetFileNameWithoutExtension($f)
        Run wcc -q -ml -bt=dos -wx -we "-I$SD" "-fo=$TO\t16\$b.obj" $f
        $bobjs += "file $TO\t16\$b.obj"
    }
    Lnk "$TO\bnchtest.lnk" (@('system dos', "name $DOut\test\BNCHTEST.EXE", "option quiet, stack=8192, map=$TO\bnchtest.map") + $bobjs)
    Run wlink "@$TO\bnchtest.lnk"
    $bobjs = @()
    foreach ($b in 'rdcubnch', 'rdcubrun', 'rdcucall') {
        Run wcc @DC "-fo=$TO\$b.obj" "$SD\$b.c"
        $bobjs += "file $TO\$b.obj"
    }
    Lnk "$TO\rdcubnch.lnk" (@('system dos', "name $DOut\RDCUBNCH.EXE", "option quiet, stack=8192, map=$TO\rdcubnch.map") + $bobjs)
    Run wlink "@$TO\rdcubnch.lnk"

    # RDCUXFER.EXE (record 0045, section 7): host test, altered copies and DOS tool.
    $XF = Join-Path $TO 'xfertool'
    New-Item -ItemType Directory -Force $XF | Out-Null
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SInc" "-I$SD" "-fo=$XF\" "-fe=$XF\xfertest.exe" "$TD2\xfertest.c" "$SD\rdcuxfr.c"
    Later "$XF\xfertest.exe"
    Later $Py -B "$TD2\xfalter.py" @AltJ --src "$SD\rdcuxfr.c" --work "$XF\alter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SInc" "-I$SD" "-fo={inc}\" "-fe={exe}" "$TD2\xfertest.c" "{src}"
    $env:INCLUDE = "$W\h"
    $xobjs = @()
    foreach ($b in 'rdcuxfer', 'rdcuxfr', 'rdcucall') {
        Run wcc @DC "-fo=$XF\$b.obj" "$SD\$b.c"
        $xobjs += "file $XF\$b.obj"
    }
    Lnk "$XF\rdcuxfer.lnk" (@('system dos', "name $DOut\RDCUXFER.EXE", "option quiet, stack=8192, map=$XF\rdcuxfer.map") + $xobjs)
    Run wlink "@$XF\rdcuxfer.lnk"

    # RDCUSERP.EXE (record 0047): host model, altered copies and DOS budgets.
    $SP = Join-Path $TO 'serptool'
    New-Item -ItemType Directory -Force $SP | Out-Null
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we -DRDCU_SERP_MODEL "-I$SInc" "-I$SD" "-fo=$SP\" "-fe=$SP\serptest.exe" "$TD2\serptest.c" "$SD\rdcuserp.c" "$SD\rdcucall.c"
    RunTest "$SP\serptest.exe" "$SP\stdout.txt" "$SP\stderr.txt"
    Later $Py -B "$TD2\serpalter.py" @AltJ --src "$SD\rdcuserp.c" --work "$SP\alter" -- wcl386 -q -bt=nt -l=nt -w0 -DRDCU_SERP_MODEL "-I$SInc" "-I$SD" "-fo={dir}\" "-fe={exe}" "$TD2\serptest.c" "{src}" "$SD\rdcucall.c"
    $env:INCLUDE = "$W\h"
    foreach ($b in 'rdcuserp', 'rdcucall') {
        Run wcc -q -ms -bt=dos -ox -os -s -wx -we "-I$SInc" "-I$SD" "-fo=$SP\$b.obj" "$SD\$b.c"
    }
    Lnk "$SP\rdcuserp.lnk" @('system dos', "name $DOut\RDCUSERP.EXE", "option quiet, stack=4096, map=$SP\rdcuserp.map", "file $SP\rdcuserp.obj", "file $SP\rdcucall.obj")
    Run wlink "@$SP\rdcuserp.lnk"
    RunTest $Py -I -B "$Repo\scripts\check-serp-size.py" "$DOut\RDCUSERP.EXE" "$SP\rdcuserp.map"

    # the sound test program's parts that do not depend on the interface (roadmap task 8.7;
    # questions 858 to 860): the WAV reader and writer, the test tone and the mixer settings
    # file; their host test first, built for the build host and run (a failure stops the
    # build), then over altered copies of each of the two modules, each of which must fail;
    # the same test as a 16-bit DOS program, AUDTEST.EXE, for the guest
    $AU = Join-Path $TO 'aud'
    New-Item -ItemType Directory -Force $AU, "$AU\t16" | Out-Null
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SD" "-I$TD2" "-fo=$AU\" "-fe=$AU\audtest.exe" "$TD2\audtest.c" "$SD\rdcuawav.c" "$SD\rdcuacfg.c"
    RunTest "$AU\audtest.exe" $AU
    Later $Py -B "$TD2\audalter.py" @AltJ --src "$SD\rdcuawav.c" --work "$AU\alterw" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SD" "-fo={inc}\" "-fe={exe}" "$TD2\audtest.c" "{src}" "$SD\rdcuacfg.c"
    Later $Py -B "$TD2\audalter.py" @AltJ --src "$SD\rdcuacfg.c" --work "$AU\alterc" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SD" "-fo={inc}\" "-fe={exe}" "$TD2\audtest.c" "$SD\rdcuawav.c" "{src}"
    $env:INCLUDE = "$W\h"
    $aobjs = @()
    foreach ($f in @("$TD2\audtest.c", "$SD\rdcuawav.c", "$SD\rdcuacfg.c")) {
        $b = [IO.Path]::GetFileNameWithoutExtension($f)
        Run wcc -q -ml -bt=dos -wx -we "-I$SD" "-I$TD2" "-fo=$AU\t16\$b.obj" $f
        $aobjs += "file $AU\t16\$b.obj"
    }
    Lnk "$AU\audtest.lnk" (@('system dos', "name $DOut\test\AUDTEST.EXE", "option quiet, stack=8192, map=$AU\audtest.map") + $aobjs)
    Run wlink "@$AU\audtest.lnk"

    # RDCUATST.EXE (record 0035, step S4b): host test, altered copies and DOS program.
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SInc" "-I$SD" "-fo=$AU\" "-fe=$AU\atsttest.exe" "$TD2\atsttest.c" "$SD\rdcuatc.c" "$SD\rdcucall.c" "$SD\rdcuawav.c"
    Later $Py -B "$TD2\atstalter.py" --run "$AU\atsttest.exe" --work "$AU"
    Later $Py -B "$TD2\atstalter.py" @AltJ --src "$SD\rdcuatc.c" --work "$AU\altert" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SInc" "-I{inc}" "-I$SD" "-fo={inc}\" "-fe={exe}" "$TD2\atsttest.c" "{src}" "$SD\rdcucall.c" "$SD\rdcuawav.c"
    $env:INCLUDE = "$W\h"
    $atobjs = @()
    foreach ($b in 'rdcuatst', 'rdcuatc', 'rdcuawav', 'rdcuacfg', 'rdcucall') {
        Run wcc @DC "-fo=$AU\$b.obj" "$SD\$b.c"
        $atobjs += "file $AU\$b.obj"
    }
    Lnk "$AU\rdcuatst.lnk" (@('system dos', "name $DOut\RDCUATST.EXE", "option quiet, stack=8192, map=$AU\rdcuatst.map") + $atobjs)
    Run wlink "@$AU\rdcuatst.lnk"
    # the USB Tree for Windows 3.x (design record 0024, section 8): its list's host test first,
    # built for the build host and run (a failure stops the build); the same test as a 16-bit
    # DOS program for the guest; then RDCUTR16.EXE in the large model with the DOS tool's
    # formatting, partitions and decoders, held to the budget of section 2 (96 KB), and its
    # imports checked against scripts\imports\rdcutr16.exe-win16.allow
    $SW = Join-Path $Repo 'src\wintools'
    $TW = Join-Path $Repo 'tests\wintools'
    $TWO = Join-Path $WO 'tree'
    New-Item -ItemType Directory -Force $TWO, "$TO\tw16" | Out-Null
    $TrSrc = @("$SW\rdcutrls.c", "$SD\rdcufmt.c", "$SD\rdcufs.c", "$SD\rdcudesc.c")
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SInc" "-I$SD" "-I$SW" "-fo=$TO\" "-fe=$TO\treetest.exe" "$TW\treetest.c" @TrSrc
    $env:INCLUDE = "$W\h"
    RunTest "$TO\treetest.exe" $TO
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SInc" "-I$SD" "-I$SW" "-fo=$TO\" "-fe=$TO\tvtest.exe" "$TW\tvtest.c" "$SW\rdcutrvw.c" @TrSrc
    RunTest "$TO\tvtest.exe" $TO
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SD" "-fo=$TO\" "-fe=$TO\tuitest.exe" "$Repo\tests\dostool\tuitest.c" "$SD\rdcutrui.c"
    Later "$TO\tuitest.exe"
    $env:INCLUDE = "$W\h"
    # the camera program's baseline JPEG decoder (roadmap Phase 9, task 9.2): the host test
    # over the baseline frames of tests\wintools\jpegvec.inc (a failure stops the build)
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SW" "-I$TW" "-fo=$TO\" "-fe=$TO\jpegtest.exe" "$TW\jpegtest.c" "$SW\rdcujpeg.c"
    Later "$TO\jpegtest.exe"
    # the wheel helper's saved pointer speed (design record 0024, question 803): the host test
    # of src\wintools\rdcuwspd.h on a model of the driver's INT 2Fh, which also reads the one
    # line of rdcuwhl.c that makes the program call it, built for the build host and run, then
    # its altered copies of both, each of which must fail (a failure stops the build)
    $WH = Join-Path $TO 'whl'
    New-Item -ItemType Directory -Force $WH | Out-Null
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SInc" "-I$SW" "-fo=$WH\" "-fe=$WH\whltest.exe" "$TW\whltest.c"
    RunTest "$WH\whltest.exe" "$SW\rdcuwhl.c"
    Later $Py -B "$TW\whlalter.py" @AltJ --header "$SW\rdcuwspd.h" --source "$SW\rdcuwhl.c" --work "$WH\alter" -- wcl386 -q -bt=nt -l=nt -w0 "-I{hdr}" "-I$SInc" "-I$SW" "-fo={hdr}\" "-fe={exe}" "$TW\whltest.c"
    $env:INCLUDE = "$W\h"
    $tobjs = @()
    foreach ($f in @("$TW\treetest.c") + $TrSrc) {
        $b = [IO.Path]::GetFileNameWithoutExtension($f)
        Run wcc -q -ml -bt=dos -zt=1024 -wx -we "-I$SInc" "-I$SD" "-I$SW" "-fo=$TO\tw16\$b.obj" $f
        $tobjs += "file $TO\tw16\$b.obj"
    }
    Lnk "$TO\treetest.lnk" (@('system dos', "name $DOut\test\TREETEST.EXE", "option quiet, stack=16384, map=$TO\treetest.map") + $tobjs)
    Run wlink "@$TO\treetest.lnk"
    $tobjs = @()
    foreach ($f in @("$SW\rdcutree.c", "$SW\rdcutrvw.c") + $TrSrc) {
        $b = [IO.Path]::GetFileNameWithoutExtension($f)
        Run wcc -q -ml -zw -bt=windows -ox -s -wx -we "-I$W\h\win" "-I$SInc" "-I$SD" "-I$SW" "-fo=$TWO\$b.obj" $f
        $tobjs += "file $TWO\$b.obj"
    }
    Run wrc -q -r -bt=windows "-I$W\h\win" "$SW\rdcutree.rc" "-fo=$TWO\rdcutree.res"
    Run wrc -q -r -bt=windows "-I$W\h\win" "-I$WO\icons" -dTREE_ICON "$SW\rdcutree.rc" "-fo=$TWO\rdcutr16.res"
    Lnk "$TWO\rdcutree.lnk" (@('system windows', "name $WOut\RDCUTR16.EXE",
        "option quiet, heapsize=4096, stack=12288, map=$TWO\rdcutree.map",
        "option description 'RDCUTR16 USB Tree for Windows 3.x (RDC)'", "option resource=$TWO\rdcutr16.res", "file $WO\rdcurmh.obj") + $tobjs)
    Run wlink "@$TWO\rdcutree.lnk"
    $treeSize = (Get-Item "$WOut\RDCUTR16.EXE").Length
    if ($treeSize -gt 98304) { throw "RDCUTR16.EXE is $treeSize bytes, past the budget of 98,304 (design record 0024, section 2)." }
    RunTest $Py -B "$Repo\scripts\check-imports.py" "$WOut\RDCUTR16.EXE"
    # The Windows 1/2 and DOS Trees share the views and text layout (record 0043).
    $Neo = "$Repo\scripts\neoldwin.py"
    RunTest $Py -B $Neo --self-test
    $UiSrc = @("$SD\rdcutrui.c", "$SD\rdcucall.c")
    foreach ($f in @("$SW\rdcutr12.c") + $UiSrc) {
        $b = [IO.Path]::GetFileNameWithoutExtension($f)
        Run wcc -q -ml -zw -bt=windows -ox -s -wx -we "-I$W\h\win" "-I$SInc" "-I$SD" "-I$SW" "-fo=$TWO\$b.obj" $f
    }
    # Keep the object order of the Windows 1/2 guest build: it determines the NE layout.
    $tobjs = @('rdcutr12', 'rdcutrvw', 'rdcutrls', 'rdcutrui', 'rdcufmt', 'rdcufs', 'rdcudesc', 'rdcucall' |
        ForEach-Object { "file $TWO\$_.obj" })
    Lnk "$TWO\rdcutr12.lnk" (@('system windows', "name $WOut\RDCUTR12.EXE",
        "option quiet, heapsize=4096, stack=12288, map=$TWO\rdcutr12.map",
        "option description 'RDCUTR12 USB Tree for Windows 1.0x and 2.x (RDC)'", "option resource=$TWO\rdcutree.res") + $tobjs + "file $WO\rdcurmh.obj")
    Run wlink "@$TWO\rdcutr12.lnk"
    Run $Py -B $Neo "$WOut\RDCUTR12.EXE" --expver 0x0201
    RunTest $Py -B $Neo "$WOut\RDCUTR12.EXE" --show --expver 0x0201
    $tree12Size = (Get-Item "$WOut\RDCUTR12.EXE").Length
    if ($tree12Size -gt 98304) { throw "RDCUTR12.EXE is $tree12Size bytes, past the budget of 98,304 (design record 0043, section 3.2)." }
    RunTest $Py -B "$Repo\scripts\check-imports.py" "$WOut\RDCUTR12.EXE"

    $tobjs = @()
    foreach ($f in @("$SD\rdcutrfs.c", "$SW\rdcutrvw.c") + $UiSrc + $TrSrc) {
        $b = [IO.Path]::GetFileNameWithoutExtension($f)
        Run wcc -q -ml -bt=dos -ox -s -wx -we "-I$SInc" "-I$SD" "-I$SW" "-fo=$TO\tw16\$b.obj" $f
        $tobjs += "file $TO\tw16\$b.obj"
    }
    Lnk "$TO\rdcutrfs.lnk" (@('system dos', "name $DOut\RDCUTRFS.EXE",
        "option quiet, stack=12288, map=$TO\rdcutrfs.map") + $tobjs)
    Run wlink "@$TO\rdcutrfs.lnk"
    $treeFsSize = (Get-Item "$DOut\RDCUTRFS.EXE").Length
    if ($treeFsSize -gt 102400) { throw "RDCUTRFS.EXE is $treeFsSize bytes, past the budget of 102,400 (design record 0043, section 5.1)." }
    # the mixer program (design record 0035, section 6; its step S7): its settings file's and
    # its controls' host test first, built for the build host and run (a failure stops the
    # build), then the altered copies of src\dostools\rdcusvol.c and src\wintools\rdcumixc.c,
    # each of which must fail; the same test as a 16-bit DOS program, MIXTEST.EXE, for the
    # guest; then RDCUMIX.EXE from src\wintools into out\win, held to its import list
    $MX = Join-Path $WO 'mix'
    New-Item -ItemType Directory -Force $MX, "$TO\mx16" | Out-Null
    $MxSrc = @("$SW\rdcumixc.c", "$SD\rdcusvol.c", "$Repo\src\common\rdcuini.c")
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SInc" "-I$Repo\src\common" "-I$SD" "-I$SW" "-fo=$MX\" "-fe=$MX\mixtest.exe" "$TW\mixtest.c" @MxSrc
    $env:INCLUDE = "$W\h"
    Later "$MX\mixtest.exe"
    Later $Py -B "$TW\mixalter.py" @AltJ --cfg "$SD\rdcusvol.c" --mixc "$SW\rdcumixc.c" --work "$MX\alter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SInc" "-I$Repo\src\common" "-I$SD" "-I$SW" "-fo={inc}\" "-fe={exe}" "$TW\mixtest.c" "{cfg}" "{mixc}" "$Repo\src\common\rdcuini.c"
    $mxobjs = @()
    foreach ($f in @("$TW\mixtest.c") + $MxSrc) {
        $b = [IO.Path]::GetFileNameWithoutExtension($f)
        Run wcc -q -ml -bt=dos -zt=1024 -wx -we "-I$SInc" "-I$Repo\src\common" "-I$SD" "-I$SW" "-fo=$TO\mx16\$b.obj" $f
        $mxobjs += "file $TO\mx16\$b.obj"
    }
    Lnk "$TO\mixtest.lnk" (@('system dos', "name $DOut\test\MIXTEST.EXE", "option quiet, stack=16384, map=$TO\mixtest.map") + $mxobjs)
    Run wlink "@$TO\mixtest.lnk"
    # WINUSB's own flags for its programs (-ox -s), warnings not fatal as its build has them
    $mxobjs = @()
    foreach ($f in @("$SW\rdcumix.c", "$Repo\src\sound\rdcusini.c") + $MxSrc) {
        $b = [IO.Path]::GetFileNameWithoutExtension($f)
        Run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W\h\win" "-I$SInc" "-I$Repo\src\common" "-I$SD" "-I$SW" "-fo=$MX\$b.obj" "-I$Repo\src\sound" $f
        $mxobjs += "file $MX\$b.obj"
    }
    Run wrc -q -r -bt=windows "-I$W\h\win" "-I$WO\icons" "$SW\rdcumix.rc" "-fo=$MX\rdcumix.res"
    Lnk "$MX\rdcumix.lnk" (@('system windows', "name $WOut\RDCUMIX.EXE",
        "option quiet, heapsize=4096, stack=8192, map=$MX\rdcumix.map",
        "option description 'RDCUMIX USB sound mixer for Windows 3.x (RDC)'", "option resource=$MX\rdcumix.res") + $mxobjs + "file $WO\rdcurmh.obj")
    Run wlink "@$MX\rdcumix.lnk"
    RunTest $Py -B "$Repo\scripts\check-imports.py" "$WOut\RDCUMIX.EXE"
    # the camera program (design record 0036, section 6; its step C5): its pure parts' host
    # test first, built for the build host and run (a failure stops the build), then the
    # altered copies of src\wintools\rdcucamc.c, each of which must fail; then RDCUCAM.EXE
    # from src\wintools into out\win, held to its import list
    $CM = Join-Path $WO 'cam'
    New-Item -ItemType Directory -Force $CM | Out-Null
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SInc" "-I$SW" "-fo=$CM\" "-fe=$CM\camtest.exe" "$TW\camtest.c" "$SW\rdcucamc.c"
    $env:INCLUDE = "$W\h"
    Later "$CM\camtest.exe"
    Later $Py -B "$TW\camalter.py" @AltJ --camc "$SW\rdcucamc.c" --work "$CM\alter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SInc" "-I$SW" "-fo={inc}\" "-fe={exe}" "$TW\camtest.c" "{camc}"
    $camobjs = @()
    foreach ($f in @("$SW\rdcucam.c", "$SW\rdcucamc.c", "$SW\rdcujpeg.c")) {
        $b = [IO.Path]::GetFileNameWithoutExtension($f)
        Run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W\h\win" "-I$SInc" "-I$SW" "-fo=$CM\$b.obj" $f
        $camobjs += "file $CM\$b.obj"
    }
    Run wrc -q -r -bt=windows "-I$W\h\win" "-I$WO\icons" "$SW\rdcucam.rc" "-fo=$CM\rdcucam.res"
    Lnk "$CM\rdcucam.lnk" (@('system windows', "name $WOut\RDCUCAM.EXE",
        "option quiet, heapsize=4096, stack=8192, map=$CM\rdcucam.map",
        "option description 'RDCUCAM USB camera for Windows 3.x (RDC)'", "option resource=$CM\rdcucam.res") + $camobjs + "file $WO\rdcurmh.obj")
    Run wlink "@$CM\rdcucam.lnk"
    RunTest $Py -B "$Repo\scripts\check-imports.py" "$WOut\RDCUCAM.EXE"
    # the loader's boot sector and FAT reader (design record 0017, section 10.1): the sector by
    # NASM into out\dos\test (RDCUMKB.EXE carries it: below), the
    # reader in its harness; boottest.py runs both on its 386 interpreter over the file systems
    # it makes, then each of its altered copies of src\boot\rdcubs.asm and rdcubfat.inc, each
    # of which must fail; a failure stops the build
    $BO = Join-Path $Repo 'obj\boot'
    $TB = Join-Path $Repo 'tests\boot'
    if (Test-Path $BO) { Remove-Item -Recurse -Force $BO }
    New-Item -ItemType Directory -Force $BO | Out-Null
    Run $Nasm -f bin -o "$DOut\test\RDCUBS.BIN" "$Repo\src\boot\rdcubs.asm"
    Run $Nasm -f bin "-I$Repo\src\boot\" -o "$BO\FATTEST.BIN" "$TB\fattest.asm"
    Later $Py -B "$TB\boottest.py" run "$DOut\test\RDCUBS.BIN" "$BO\FATTEST.BIN"
    Later $Py -B "$TB\boottest.py" alter @AltJ --nasm $Nasm --repo $Repo --work "$BO\alter"
    # the loader (record 0017, section 10.2): RDCUBOOT.BIN by NASM into out\dos\test (copied
    # into out\dos below, for the maker), its CRC-32 written by bootcrc.py;
    # ldrtest.py runs it from the sector above and alone over the memory maps it gives, then
    # each of its altered copies of src\boot\rdcuboot.asm, each of which must fail; step 3
    # (section 10.3): the contract's version given, NASM's map of the symbols for ldrtest.py
    Run $Nasm -f bin "-I$Repo\src\boot\" "-I$Repo\src\dos\" $ContractDef --before "[map symbols $BO\RDCUBOOT.MAP]" -o "$DOut\test\RDCUBOOT.BIN" "$Repo\src\boot\rdcuboot.asm"
    Run $Py -B "$Repo\scripts\bootcrc.py" "$DOut\test\RDCUBOOT.BIN"
    Later $Py -B "$TB\ldrtest.py" run "$DOut\test\RDCUBS.BIN" "$DOut\test\RDCUBOOT.BIN" --map "$BO\RDCUBOOT.MAP" --contract $ContractHex --image-entry "$DOut\RDCUCORE.BIN" --image-entry "$DOut\test\RDCUCORE.BIN"
    # A boot rebuild removes $BO while a separate loader suite may still be running.
    $LA = Join-Path $Repo 'obj\boot-alter\loader'
    RunTest $Py -B "$TB\ldrworktest.py" "$BO" "$LA"
    Later $Py -B "$TB\ldrtest.py" alter @AltJ --nasm $Nasm --repo $Repo --work "$LA" --contract $ContractHex
    $env:INCLUDE = $savedInclude
    # the maker of the start floppy or partition (record 0017, section 10.7): the host test of
    # its sector and order of writes, built for the build host and run over a stand-in sector and
    # over RDCUBS.BIN as built, then its altered copies of src\dostools\rdcumkbs.c, each of which
    # must fail (a failure stops the build); the same test as a 16-bit DOS program, MKBTEST.EXE,
    # for the guest; RDCUBS.BIN as a C array (scripts\bin2h.py) for RDCUMKB.EXE, which carries
    # it; RDCUBOOT.BIN copied from out\dos\test into out\dos, a file the maker copies
    $MO = Join-Path $BO 'mkb'
    New-Item -ItemType Directory -Force $MO, "$MO\t16" | Out-Null
    $env:INCLUDE = "$W\h;$W\h\nt"
    Run wcl386 -q -bt=nt -l=nt -wx -we "-I$SD" "-fo=$MO\" "-fe=$MO\mkbtest.exe" "$TD2\mkbtest.c" "$SD\rdcumkbs.c"
    RunTest "$MO\mkbtest.exe" "$DOut\test\RDCUBS.BIN"
    Later $Py -B "$TD2\mkbalter.py" @AltJ --src "$SD\rdcumkbs.c" --work "$MO\alter" -- wcl386 -q -bt=nt -l=nt -w0 "-I$SD" "-fo={inc}\" "-fe={exe}" "$TD2\mkbtest.c" "{src}"
    $env:INCLUDE = "$W\h"
    $mobjs = @()
    foreach ($f in @("$TD2\mkbtest.c", "$SD\rdcumkbs.c")) {
        $b = [IO.Path]::GetFileNameWithoutExtension($f)
        Run wcc -q -ml -bt=dos -wx -we "-I$SD" "-fo=$MO\t16\$b.obj" $f
        $mobjs += "file $MO\t16\$b.obj"
    }
    Lnk "$MO\mkbtest.lnk" (@('system dos', "name $DOut\test\MKBTEST.EXE", "option quiet, stack=8192, map=$MO\mkbtest.map") + $mobjs)
    Run wlink "@$MO\mkbtest.lnk"
    Run $Py -B "$Repo\scripts\bin2h.py" "$DOut\test\RDCUBS.BIN" rdcu_bootsec 512 "$MO\rdcubsec.h"
    $mobjs = @()
    foreach ($b in 'rdcumkb', 'rdcumkbs', 'rdcucall') {
        Run wcc @DC "-I$MO" "-fo=$MO\$b.obj" "$SD\$b.c"
        $mobjs += "file $MO\$b.obj"
    }
    Lnk "$MO\rdcumkb.lnk" (@('system dos', "name $DOut\RDCUMKB.EXE", "option quiet, stack=8192, map=$MO\rdcumkb.map") + $mobjs)
    Run wlink "@$MO\rdcumkb.lnk"
    Copy-Item -Force "$DOut\test\RDCUBOOT.BIN" "$DOut\RDCUBOOT.BIN"
    $env:INCLUDE = $savedInclude
    # every step given to Later has passed from here on: what follows reads whole folders
    WaitLater
    Copy-Item "$WO\bt\RDCUENH.386" "$WOut\RDCUENHB.386"
    Copy-Item "$WO\bt\RDCUW30.386" "$WOut\RDCUW30B.386"
    Copy-Item "$WO\bt\RDCUBTB.386" "$WOut\RDCUBTB.386"
    # no program here links the far heap without keeping it in place in real mode
    RunTest $Py -I -B "$Repo\scripts\check-realheap.py" --self-test
    RunTest $Py -I -B "$Repo\scripts\check-realheap.py" --images $WOut $WO
    LaterVerdict        # with -KeepGoing too: nothing past here follows a failed step
    # the enhanced-mode admission gate (design record 0010, section 20.9): the gate against the
    # roadmap, the out folder as built against the gate (paired identities and markers, no diagnostic
    # hook in a normal image, Setup and the settings file naming no closed image), then the
    # folder's altered copies, each of which must fail
    Run $Py -I -B "$Repo\scripts\rdcu-package.py" --gate
    if ($env:RDCU_SETUP_GATE) {
        Say 'trial gate: the release check, which refuses such a build, is not run'
    } else {
        Run $Py -I -B "$Repo\scripts\rdcu-package.py" --release (Join-Path $Repo 'out') --maps "$WO\win386"
        Run $Py -I -B "$Repo\tests\win386\relgate.py" --out (Join-Path $Repo 'out') --work "$WO\relgate" --maps "$WO\win386"
    }
    # The Windows 3.x drivers relocate themselves (design record 0056): the loader's tables
    # shrink under its limits. Last, since the checks above read the linked fixup records.
    # the pair with the bridge (record 0054) too, each by its own link's map
    foreach ($v in @(@('RDCUW30.386', 'rdcuw30', 39740, 'win386'), @('RDCUENH.386', 'rdcuenh', 47932, 'win386'),
            @('RDCUW30B.386', 'rdcuw30', 39740, 'win386bt'), @('RDCUENHB.386', 'rdcuenh', 47932, 'win386bt'))) {
        Run $Py -I -B "$Repo\scripts\selfreloc.py" --self-test --keep "$WO\$($v[3])\linked" --nasm "$Nasm" --map "$WO\$($v[3])\$($v[1]).map" --limit $v[2] "$WOut\$($v[0])"
    }
    # The release check again, on the files as they ship: each bound to its checked link.
    if (-not $env:RDCU_SETUP_GATE) {
        Run $Py -I -B "$Repo\scripts\rdcu-package.py" --release (Join-Path $Repo 'out') --maps "$WO\win386" --shipped
    }
    Say ''
    Say 'target               bytes  SHA-256'
    foreach ($t in 'RDCUDOS.SYS', 'RDCUCORE.BIN', 'test\RDCUCORE.BIN', 'RDCUCD.SYS', 'RDCUWAPI.COM', '..\win\RDCUENH.386', '..\win\RDCUW30.386', '..\win\RDCUENHB.386', '..\win\RDCUW30B.386', '..\win\RDCUBTB.386', '..\win\RDCUMOUS.DRV', '..\win\RDCUWHL.EXE', '..\win\RDCUGRP.EXE', '..\win\SETUP.EXE', '..\win\RDCUBEEP.DRV', '..\win\RDCUSND.DRV', 'RDCUINS.EXE', 'RDCUUNI.EXE', 'RDCUDOX.SYS', 'RDCUSBD.INI', 'RDCUTRDO.EXE', 'test\TOOLTEST.EXE', 'RDCUBNCH.EXE', 'RDCUXFER.EXE', 'RDCUSERP.EXE', 'RDCUATST.EXE', 'test\BNCHTEST.EXE', '..\win\RDCUTR16.EXE', '..\win\RDCUTR12.EXE', 'RDCUTRFS.EXE', 'test\TREETEST.EXE', '..\win\RDCUMIX.EXE', 'test\MIXTEST.EXE', '..\win\RDCUCAM.EXE', 'test\RDCUBS.BIN', 'test\RDCUBOOT.BIN', 'RDCUBOOT.BIN', 'RDCUMKB.EXE', 'test\MKBTEST.EXE', 'test\RDCUDOSF.SYS', '..\win\RDCUCOMM.DRV', '..\win\RDCUCSV.EXE', '..\win\RDCUCMT.EXE', '..\win\RDCUTIM.EXE', 'RDCUPT17.EXE', '..\win\OEMSETUP.INF', 'test\AUDTEST.EXE') {
        $f = Join-Path $DOut $t
        Say ('{0,-19} {1,6}  {2}' -f $t, (Get-Item $f).Length, (Get-FileHash -Algorithm SHA256 $f).Hash.ToLower())
    }
    Say "rdc-usb-core built at $expected; rdc-usb-function-drivers at $cexpected"
    # the mark of a finished build, which scripts\rdcu-dist.py asks for (out\dos is new each run)
    $Ver = [regex]::Match((Get-Content -Raw "$Repo\src\installer\rdcuver.h"), 'RDCU_PKG_VERSION\s+"([0-9.]+)"').Groups[1].Value
    if ($script:LaterReused) { Say "$($script:LaterReused) steps reused from a build before (-Reuse): no mark of a finished build, so no download can be made from it" }
    else { $Ver | Set-Content -Encoding ASCII (Join-Path $DOut 'build.ok') }
    if ($Target -eq 'src') { LaterEnd; exit 0 }
    $Log = Join-Path $Out 'build.log'
}

foreach ($d in $Obj, $Out) { if (Test-Path $d) { Remove-Item -Recurse -Force $d } }
New-Item -ItemType Directory -Force $S, $Out | Out-Null
Copy-Item -Recurse (Join-Path $Cand '*') $S -Exclude 'README.md', 'ARRIVAL.tsv'
"build of candidate/winusb" | Set-Content -Encoding ASCII $Log
TextLog
ArithTests

# ---- the files that did not arrive, from WINUSB_SRC at the commit
$Full = [bool]$env:WINUSB_SRC
if ($Full) {
    $Ref = Join-Path $Obj 'ref'
    New-Item -ItemType Directory -Force $Ref | Out-Null
    $have = (& git -C $env:WINUSB_SRC rev-parse "$Commit^{commit}" 2>$null)
    if ($have -ne $Commit) { throw "WINUSB_SRC does not hold commit $Commit" }
    & git -C $env:WINUSB_SRC archive --format=zip -o "$Obj\ref.zip" $Commit -- src/core src/inc src/vxd src/win
    if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
    Expand-Archive -Path "$Obj\ref.zip" -DestinationPath $Ref
    $added = 0
    Get-ChildItem -Recurse -File (Join-Path $Ref 'src') | ForEach-Object {
        $rel = $_.FullName.Substring((Join-Path $Ref 'src').Length + 1)
        $dst = Join-Path $S $rel
        if (-not (Test-Path $dst)) {
            New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null
            Copy-Item $_.FullName $dst; $added++
            Add-Content -Encoding ASCII $Log "from WINUSB_SRC: $rel"
        }
    }
    Say "WINUSB_SRC: $added files that did not arrive copied into the build's copy"
}

$o = Join-Path $Obj 'o'
foreach ($d in 'dos', 'vxd', 'pdr', 'win', 'tools') { New-Item -ItemType Directory -Force "$o\$d" | Out-Null }
$Built = @()

# ---- group 1: from the candidate alone
# DOS driver, Windows 3.0 memory fix, CD device (build.sh build_pkg, the last lines)
Run $Nasm -f bin "-I$S\dos\" -DPKG_USB -o "$Out\WINUSB.SYS" "$S\dos\winstor.asm"
Run $Nasm -f bin "-I$S\dos\" -o "$Out\WIN30FIX.COM" "$S\dos\win30fix.asm"
Run $Nasm -f bin -DPKG_USB -o "$Out\WINUCD.SYS" "$S\dos\wincd.asm"
$Built += 'WINUSB.SYS', 'WIN30FIX.COM', 'WINUCD.SYS'

# Port driver (build_pdr)
$VF = '-q', '-bt=windows', '-mf', '-s', '-zl', '-ox', '-wx', '-we', '-zp4', '-ei', '-nt=_LTEXT', '-nc=CODE'
Run wcc386 @VF "-fo=$o\pdr\winpdr.obj" "$S\pdr\winpdr.c"
Run $Nasm -f obj "-I$S\inc\" -o "$o\pdr\pdrent.obj" "$S\pdr\pdrent.asm"
Lnk "$o\pdr\pdr.lnk" @(
    'format windows vxd dynamic', "name $Out\WINUSB.PDR",
    "option nodefaultlibs, quiet, offset=0, map=$o\pdr\pdr.map", 'option modname=WINUSBPD',
    "option description 'WINUSB port driver for the Windows 95 I/O Supervisor'",
    'segment _LTEXT preload nondiscardable', 'segment _LDATA preload nondiscardable',
    'export WINPDR_DDB.1', "file $o\pdr\pdrent.obj, $o\pdr\winpdr.obj")
Run wlink "@$o\pdr\pdr.lnk"
Run $Py "$S\buildtools\fixvxd.py" "$Out\WINUSB.PDR"
$Built += 'WINUSB.PDR'

# Windows mouse driver
Run $Nasm -f obj -o "$o\win\winmouse.obj" "$S\win\winmouse.asm"
Lnk "$o\win\winmouse.lnk" @(
    'format windows dll', "name $Out\WINMOUSE.DRV", 'option modname=MOUSE',
    "option description 'WINMOUSE USB and PS/2 mouse driver with wheel for Windows 3.x and 95/98/ME'",
    "option quiet, map=$o\win\winmouse.map", 'segment _TEXT preload fixed', 'segment _DATA preload fixed',
    "file $o\win\winmouse.obj",
    'export Inquire.1, Enable.2, Disable.3, MouseGetIntVect.4, WEP, SETWHEELWINDOW=SetWheelWindow',
    'export SETWHEELOPTIONS=SetWheelOptions, AUTOSCROLL=AutoScroll, MIDDLEBUTTON=MiddleButton',
    'import GetVersion KERNEL.3', 'import GetModuleHandle KERNEL.47',
    'import GetProcAddress KERNEL.50', 'import GetWinFlags KERNEL.132')
Run wlink "@$o\win\winmouse.lnk"
$Built += 'WINMOUSE.DRV'

# Sound drivers
$SF = '-q', '-ml', '-zu', '-s', '-bt=windows', '-ox', '-wx', '-zl', "-I$W\h\win", "-I$S\inc"
# this repository's 32-bit arithmetic helpers in place of clibl.lib's (roadmap task 0.14;
# design record 0005, section 3)
Run $Nasm -f obj -o "$o\win\rdcuar16.obj" "$Repo\src\sound\rdcuar16.asm"
Run wcc @SF "-fo=$o\win\winsound.obj" "$S\win\winsound.c"
Run $Nasm -f obj -o "$o\win\winsndlb.obj" "$S\win\winsndlb.asm"
Lnk "$o\win\winsound.lnk" @(
    'format windows dll', "name $Out\WINSOUND.DRV", 'option modname=WINSOUND',
    "option description 'wave,midi,aux,mixer:WINSOUND HD Audio, AC97, Intel DSP and USB Audio'",
    "option quiet, map=$o\win\winsound.map", 'segment type CODE preload fixed', 'segment type DATA preload fixed',
    "file $o\win\winsndlb.obj, $o\win\winsound.obj, $o\win\rdcuar16.obj",
    "library $W\lib286\win\windows.lib, $W\lib286\win\mmsystem.lib",
    'export WEP, DRIVERPROC.1, WODMESSAGE.2, WIDMESSAGE.3, MODMESSAGE.4, MIDMESSAGE.5, AUXMESSAGE.6, MXDMESSAGE.7, TIMERPROC')
Run wlink "@$o\win\winsound.lnk"
NoRuntimeHelpers "$o\win\winsound.map" -all
Run wcc @SF "-fo=$o\win\winbeep.obj" "$S\win\winbeep.c"
Lnk "$o\win\winbeep.lnk" @(
    'format windows dll', "name $Out\WINBEEP.DRV", 'option modname=SOUND',
    "option description 'WINBEEP sound driver for Windows 3.0'",
    "option quiet, map=$o\win\winbeep.map", 'segment type CODE preload fixed', 'segment type DATA preload fixed',
    "file $o\win\winsndlb.obj, $o\win\winbeep.obj, $o\win\rdcuar16.obj",
    "library $W\lib286\win\windows.lib",
    'import CREATESYSTEMTIMER SYSTEM.2, KILLSYSTEMTIMER SYSTEM.3, GETSYSTEMMSECCOUNT SYSTEM.6',
    'export OPENSOUND.1, CLOSESOUND.2, SETVOICEQUEUESIZE.3, SETVOICENOTE.4, SETVOICEACCENT.5',
    'export SETVOICEENVELOPE.6, SETSOUNDNOISE.7, SETVOICESOUND.8, STARTSOUND.9, STOPSOUND.10',
    'export WAITSOUNDSTATE.11, SYNCALLVOICES.12, COUNTVOICENOTES.13, GETTHRESHOLDEVENT.14',
    'export GETTHRESHOLDSTATUS.15, SETVOICETHRESHOLD.16, DOBEEP.17, MYOPENSOUND.18, WEP.19',
    'export ENABLE.20, DISABLE.21')
Run wlink "@$o\win\winbeep.lnk"
NoRuntimeHelpers "$o\win\winbeep.map" -all
$Built += 'WINSOUND.DRV', 'WINBEEP.DRV'

# The wheel helper: its cursors drawn by the arrived mkcur.py into the build's copy, where
# WINUSB tracks them as binary files
$WF = '-q', '-ml', '-zw', '-bt=windows', '-ox', '-s', '-wx', "-I$W\h\win", "-I$S\inc", "-I$S\tools"
foreach ($c in 'asall', 'asup', 'asdown', 'asleft', 'asright') {
    if (Test-Path "$S\win\$c.cur") { Remove-Item "$S\win\$c.cur" }
}
Run $Py "$S\tools\mkcur.py" "$S\win"
Run wcc @WF "-fo=$o\win\winwheel.obj" "$S\win\winwheel.c"
function Rcomp($rc, $res, $inc) {
    Push-Location "$S\win"
    try { if ($inc) { Run wrc -q -r -bt=windows "-I$W\h\win" $rc "-fo=$res" } else { Run wrc -q -r -bt=windows $rc "-fo=$res" } }
    finally { Pop-Location }
}
Rcomp 'winwheel.rc' "$o\win\winwheel.res" $true
Lnk "$o\win\winwheel.lnk" @(
    'system windows', "name $Out\WINWHEEL.EXE", 'option quiet, heapsize=1024, stack=8192',
    "option description 'WINWHEEL mouse wheel, back / forward and autoscroll helper for Windows 3.x and 95/98/ME'",
    "option resource=$o\win\winwheel.res", "file $o\win\winwheel.obj")
Run wlink "@$o\win\winwheel.lnk"
$Built += 'WINWHEEL.EXE'

# DOS programs and the installer
$DF = '-q', '-ml', '-bt=dos', '-ox', '-s', '-wx', "-I$S\inc", "-I$S\tools"
foreach ($f in 'wininfo', 'winfmt', 'winfs', 'dskbench', 'audtest') {
    Run wcc @DF "-fo=$o\tools\$f.obj" "$S\tools\$f.c"
}
Run wlink system dos name "$Out\WININFO.EXE" file "$o\tools\wininfo.obj,$o\tools\winfmt.obj,$o\tools\winfs.obj" option "quiet,stack=8192"
Run wlink system dos name "$Out\DSKBENCH.EXE" file "$o\tools\dskbench.obj" option "quiet,stack=4096"
Run wlink system dos name "$Out\AUDTEST.EXE" file "$o\tools\audtest.obj" option "quiet,stack=8192"
Run wcc @DF -DWIN_USB "-fo=$o\tools\instusb.obj" "$S\tools\winsetup.c"
Run wcc @DF -DWIN_USB -DUNINST "-fo=$o\tools\uninusb.obj" "$S\tools\winsetup.c"
Run wlink system dos name "$Out\INSTUSB.EXE" file "$o\tools\instusb.obj" option "quiet,stack=12288"
Run wlink system dos name "$Out\UNINUSB.EXE" file "$o\tools\uninusb.obj" option "quiet,stack=12288"
$Built += 'WININFO.EXE', 'DSKBENCH.EXE', 'AUDTEST.EXE', 'INSTUSB.EXE', 'UNINUSB.EXE'

if ($Full) {
    # ---- group 2: the programs whose resources are WINUSB's icons
    Run wcc @WF "-fo=$o\win\usbtree.obj" "$S\win\usbtree.c"
    Rcomp 'usbtree.rc' "$o\win\usbtree.res" $true
    Run wcc @WF "-fo=$o\win\winfmtw.obj" "$S\tools\winfmt.c"
    Run wcc @WF "-fo=$o\win\winfsw.obj" "$S\tools\winfs.c"
    Lnk "$o\win\usbtree.lnk" @(
        'system windows', "name $Out\USBTREE.EXE", 'option quiet, heapsize=4096, stack=12288',
        "option description 'USBTREE USB device viewer for Windows 3.0 and 3.1'",
        "option resource=$o\win\usbtree.res", "file $o\win\usbtree.obj, $o\win\winfmtw.obj, $o\win\winfsw.obj")
    Run wlink "@$o\win\usbtree.lnk"
    Run wcc @WF -3 "-fo=$o\win\wincam.obj" "$S\win\wincam.c"
    Run wcc @WF -3 "-fo=$o\win\camjpeg.obj" "$S\win\camjpeg.c"
    Rcomp 'wincam.rc' "$o\win\wincam.res" $true
    Lnk "$o\win\wincam.lnk" @(
        'system windows', "name $Out\WINCAM.EXE", 'option quiet, heapsize=4096, stack=12288',
        "option description 'WINCAM USB camera viewer for Windows 3.0 and 3.1'",
        "option resource=$o\win\wincam.res", "option map=$o\win\wincam.map", "file $o\win\wincam.obj, $o\win\camjpeg.obj")
    Run wlink "@$o\win\wincam.lnk"
    Run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W\h\win" "-I$S\inc" "-fo=$o\win\winmix.obj" "$S\win\winmix.c"
    Rcomp 'winmix.rc' "$o\win\winmix.res" $false
    Lnk "$o\win\winmix.lnk" @(
        'system windows', "name $Out\WINMIX.EXE", 'option quiet, heapsize=1024, stack=8192',
        "option description 'WINMIX volume control for WINAUDIO and WINUSB sound devices'",
        "file $o\win\winmix.obj", "option resource=$o\win\winmix.res")
    Run wlink "@$o\win\winmix.lnk"
    Run wcc -q -ml -zw -bt=windows -ox -s -wx "-I$W\h\win" "-fo=$o\win\wingrp.obj" "$S\win\wingrp.c"
    Rcomp 'wingrp.rc' "$o\win\wingrp.res" $false
    Lnk "$o\win\wingrp.lnk" @(
        'system windows', "name $Out\WINGRP.EXE", "file $o\win\wingrp.obj",
        "option quiet, heapsize=1024, stack=4096, resource=$o\win\wingrp.res, description 'WINGRP Program Manager groups for WINDRV'")
    Run wlink "@$o\win\wingrp.lnk"
    Run $Nasm -f obj -o "$o\win\windrvci.obj" "$S\win\windrvci.asm"
    Rcomp 'windrvci.rc' "$o\win\windrvci.res" $true
    Lnk "$o\win\windrvci.lnk" @(
        'format windows dll', "name $Out\WINDRVCI.DLL", 'option modname=WINDRVCI',
        "option description 'WINDRV device class icons for Windows 95'",
        "option quiet, map=$o\win\windrvci.map", "option resource=$o\win\windrvci.res",
        'segment type CODE preload moveable discardable', "file $o\win\windrvci.obj",
        'export WEP.1, ENUMPROPPAGES.2, CLASSINSTALL.3')
    Run wlink "@$o\win\windrvci.lnk"
    $Built += 'USBTREE.EXE', 'WINCAM.EXE', 'WINMIX.EXE', 'WINGRP.EXE', 'WINDRVCI.DLL'

    # ---- group 3: the core image and the VxDs (build_pkg usb)
    $files = 'winlib pci acpi blk corent usb usbwdm uhci ohci ehci xhci hub hid ptp ps2tp kbc smbtp i2c dwi2c gpio msc uaudio uvc aeng synth nvme nhi tbt icm pcihp cdrom'.Split(' ')
    $pnpf = 'pnp', 'pnpusb', 'pnpblk', 'ps2', 'dsvxd'
    $CF = '-q', '-bt=windows', '-mf', '-s', '-zl', '-ox', '-wx', '-we', '-zp4', '-ei', "-I$S\core", "-I$S\inc", '-DWIN_USB'
    foreach ($f in $files) { Run wcc386 @CF "-fo=$o\dos\$f.obj" "$S\core\$f.c" }
    # this repository's 64-bit arithmetic helpers in place of clib3r.lib's (roadmap task 0.14;
    # design record 0005, section 3), for the core image and both VxDs
    Run $Nasm -f obj -o "$o\dos\rdcuar32.obj" "$Repo\src\common\rdcuar32.asm"
    Run wcc386 @CF "-fo=$o\dos\platdos.obj" "$S\dos\platdos.c"
    Run $Nasm -f obj -o "$o\dos\dosent.obj" "$S\dos\dosent.asm"
    $l = @('format raw bin', "name $Out\WINUCORE.BIN", 'option offset=0x80004000',
        "option nodefaultlibs, quiet, map=$o\dos\core.map", 'disable 1023',
        'order clname CODE segment _HDR clname DATA clname BSS segment _BSSHEAD clname STACK clname ZZEND',
        "file $o\dos\dosent.obj")
    foreach ($f in $files + 'platdos' + 'rdcuar32') { $l += "file $o\dos\$f.obj" }
    Lnk "$o\dos\core.lnk" $l
    Run wlink "@$o\dos\core.lnk"
    NoRuntimeHelpers "$o\dos\core.map" -all
    foreach ($f in $files) { Run wcc386 @CF -nt=_LTEXT -nc=CODE "-fo=$o\vxd\$f.obj" "$S\core\$f.c" }
    Run wcc386 @CF -nt=_LTEXT -nc=CODE "-fo=$o\vxd\platvxd.obj" "$S\vxd\platvxd.c"
    foreach ($f in $pnpf) { Run wcc386 @CF -nt=_LTEXT -nc=CODE "-I$S\vxd" "-fo=$o\vxd\$f.obj" "$S\vxd\$f.c" }
    Run $Nasm -f obj "-I$S\inc\" -DPKG_USB -o "$o\vxd\vxdent.obj" "$S\vxd\vxdent.asm"
    Run $Nasm -f obj "-I$S\inc\" -DPKG_USB -DWIN9X -o "$o\vxd\vxdent9x.obj" "$S\vxd\vxdent.asm"
    foreach ($v in @(@('WINUSB.386', 'vxdent', '', 'vxd386'), @('WINUSB.VXD', 'vxdent9x', 'dynamic', 'vxd9x'))) {
        $l = @("format windows vxd $($v[2])".Trim(), "name $Out\$($v[0])",
            "option nodefaultlibs, quiet, offset=0, map=$o\vxd\$($v[3]).map",
            "option description 'WINUSB USB, Thunderbolt and touchpad driver for Windows 3.x and 95/98/ME'",
            'segment _LTEXT preload nondiscardable', 'segment _LDATA preload nondiscardable',
            'export WINCORE_DDB.1', "file $o\vxd\$($v[1]).obj")
        foreach ($f in $files + 'platvxd' + $pnpf) { $l += "file $o\vxd\$f.obj" }
        $l += "file $o\dos\rdcuar32.obj"
        Lnk "$o\vxd\$($v[3]).lnk" $l
        Run wlink "@$o\vxd\$($v[3]).lnk"
        NoRuntimeHelpers "$o\vxd\$($v[3]).map" -all
        Run $Py "$S\buildtools\fixvxd.py" "$Out\$($v[0])"
    }
    $Built += 'WINUCORE.BIN', 'WINUSB.386', 'WINUSB.VXD'
}

# ---- the import check (roadmap task 0.13): every VxD and 16-bit Windows module built, each
# against its list in scripts\imports, after the check's self-tests on copies of the same
# binaries (a call or an import planted, a list missing or malformed); a failure stops the build
$WinMods = 'WINUSB.PDR', 'WINMOUSE.DRV', 'WINSOUND.DRV', 'WINBEEP.DRV', 'WINWHEEL.EXE', 'USBTREE.EXE',
    'WINCAM.EXE', 'WINMIX.EXE', 'WINGRP.EXE', 'WINDRVCI.DLL', 'WINUSB.386', 'WINUSB.VXD'
$ImpBins = @($WinMods | Where-Object { $Built -contains $_ } | ForEach-Object { Join-Path $Out $_ })
Run $Py -B "$Repo\scripts\check-imports.py" --self-test --work "$Obj\importtest" @ImpBins
Run $Py -B "$Repo\scripts\check-imports.py" @ImpBins

# ---- summary, and the comparison with WINUSB's release binaries; the targets that link this
# repository's arithmetic helpers in place of the C library's (roadmap task 0.14) differ from
# the release by those helpers, and are marked
$OwnHelpers = 'WINSOUND.DRV', 'WINBEEP.DRV', 'WINUCORE.BIN', 'WINUSB.386', 'WINUSB.VXD'
Say ''
Say 'target          bytes   release bytes  same bytes'
$rel = @{}
if ($Full) {
    & git -C $env:WINUSB_SRC ls-tree -r -l $Commit bin | ForEach-Object {
        $p = $_ -split '\s+', 5
        $rel[(Split-Path -Leaf $p[4])] = @($p[2], [long]$p[3])
    }
}
foreach ($t in $Built) {
    $f = Join-Path $Out $t
    $n = (Get-Item $f).Length
    $line = '{0,-14} {1,7}' -f $t, $n
    if ($rel.ContainsKey($t)) {
        $line += '   {0,12}' -f $rel[$t][1]
        if ($t -match '\.(386|VXD|PDR)$') { $line += '  (not compared)' }
        else {
            $h = (& git hash-object --no-filters $f)
            $line += $(if ($h -eq $rel[$t][0]) { '  yes' } else { '  no' })
        }
        if ($OwnHelpers -contains $t) { $line += '  (own arithmetic helpers)' }
    }
    Say $line
}
WaitLater
Say ("{0} targets built into out\winusb" -f $Built.Count)
LaterEnd
