# test-ctadapt.ps1 - the host test of the adapter of the class-driver
# contract's lower edge over rdc-usb-core's host contract, and of the seam
# host's twin (src\adapt\rdcuclad.c and rdcuclch.c; design record 0008,
# section 18), built with RDCU_ON_CONTRACT and run with the project's
# compilers on the build host (Windows), as console programs with each
# compiler's own C library (a host test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-ctadapt.ps1
#       [-Compiler msvc6,ow] [-CoreDir <rdc-usb-core>] [-ClassDir <rdc-usb-function-drivers>] [-Out <dir>] [-Rebuild] [-NoMutants]
#       [-TimeoutSec <seconds>]
#
# The test:
#   rdcuclcd  tests\adapt\rdcuclcd.c with src\adapt\rdcuclad.c and
#             rdcuclch.c, linked with rdc-usb-core's fake host of the host
#             contract (tests\host\fakehost.c) and its src\common contract
#             build: the front rdcufront.c, the device layer rdcudev.c and
#             the shared layer, as rdc-usb-core's test_ctdev.c links them,
#             with its isochronous slice's usbiso.c and rdcuiso.c (record
#             0008, section 21).
# rdc-usb-core is read in place from its checkout (-CoreDir, else the
# environment variable RDCU_CORE, else ..\rdc-usb-core beside this
# repository); nothing is written there. It must carry contract 0.16 or
# later (rdcuhost.h, RDCU_CONTRACT_MINOR) with its record 0063's step 2
# (src\common\usbiso.c), the device layer's select and reset and the
# isochronous slice; an older one fails the run, named. rdc-usb-core's
# dev carries it, src\dos\core.commit names that commit, and this script
# is a step of build.ps1 (record 0008, question 810).
#
# From rdc-usb-function-drivers at b721f7e6 (its records 0008 and 0016;
# record 0051 and this host's record 0040). The adapter and glues are
# this repository's src\adapt; class headers, helpers and slot layer
# come from -ClassDir, else RDCU_CLASS, else tools\rdc-usb-function-drivers
# when present, else ..\rdc-usb-function-drivers. -CoreDir follows the
# same lookup with RDCU_CORE and rdc-usb-core.
#
# Then the deliberately broken copies: each is rdcuclad.c or rdcuclch.c with
# one rule broken (the first occurrence of each fragment replaced), written
# under -Out, and built with the same test in its place; each must build and
# the test must fail (exit not 0; a fault, or a run still going after
# -TimeoutSec seconds, 120 by default, ended and counted as failing). Each
# program's run is bounded so. A fragment that is not found fails the
# run, so that a broken copy never silently tests nothing. -NoMutants skips
# them.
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
# DOSJ overrides -AlterJobs. The default is one worker (altpar.ps1).
. (Join-Path $PSScriptRoot "altpar.ps1")
$AltJobs = Get-AlterJobs $AlterJobs -Default 1
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
. (Join-Path $PSScriptRoot "testcache.ps1")
if ($ClassDir -eq '') { $ClassDir = if ($env:RDCU_CLASS) { $env:RDCU_CLASS } elseif (Test-Path -LiteralPath (Join-Path $Repo 'tools\rdc-usb-function-drivers\src\basic\storage\rdcumsco.c')) { Join-Path $Repo 'tools\rdc-usb-function-drivers' } else { Join-Path $Repo '..\rdc-usb-function-drivers' } }
$ClassDir = (Resolve-Path -LiteralPath $ClassDir).Path
if ($CoreDir -eq '') { $CoreDir = if ($env:RDCU_CORE) { $env:RDCU_CORE } elseif (Test-Path -LiteralPath (Join-Path $Repo 'tools\rdc-usb-core\src\include\rdcuhost.h')) { Join-Path $Repo 'tools\rdc-usb-core' } else { Join-Path $Repo '..\rdc-usb-core' } }
$hostH = Join-Path $CoreDir "src\include\rdcuhost.h"
if (-not (Test-Path -LiteralPath $hostH) -or -not (Test-Path -LiteralPath (Join-Path $CoreDir "src\common\rdcudev.c"))) {
    Write-Host "test-ctadapt.ps1: no rdc-usb-core with src\include\rdcuhost.h and src\common\rdcudev.c at $CoreDir"
    exit 1
}
$CoreDir = (Resolve-Path -LiteralPath $CoreDir).Path
$minor = -1
foreach ($line in [System.IO.File]::ReadAllLines($hostH)) {
    if ($line -match '^#define\s+RDCU_CONTRACT_MINOR\s+(\d+)UL') { $minor = [int]$Matches[1]; break }
}
if ($minor -lt 16 -or -not (Test-Path -LiteralPath (Join-Path $CoreDir "src\common\usbiso.c"))) {
    Write-Host "test-ctadapt.ps1: rdc-usb-core at $CoreDir has contract minor $minor; 16 or later with its record 0063's step 2 (src\common\usbiso.c) is needed (the isochronous slice)"
    exit 1
}
if ($Out -eq "") { $Out = Join-Path $Root "out\ctadapt-test" }
# A full path: the altered copies run in working folders of their own (altpar.ps1).
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)

$NL = "`r`n"
# Each broken copy: a name, its file, the rule it breaks, and its edits
# (fragment, replacement).
$Mutants = @(
    @{ Name = "hold-whole-device"; File = "rdcuclad.c"; Rule = "one hold also blocks the peer function";
       Edits = @(@("    ULONG               Ep0Busy;", "    ULONG               Ep0Busy;$NL    BOOLEAN             HoldBulkIn;"),
                 @("    dev->HoldBulkIn = hold;", "    dev->U->HoldBulkIn = hold;"),
                 @("p->Dev->HoldBulkIn)", "p->Dev->U->HoldBulkIn)")) },
    @{ Name = "hold-stuck"; File = "rdcuclad.c"; Rule = "bulk IN still refused after release";
       Edits = @(, @("    dev->HoldBulkIn = hold;", "    if (hold) dev->HoldBulkIn = TRUE;")) },
    @{ Name = "hold-both-directions"; File = "rdcuclad.c"; Rule = "bulk OUT also refused";
       Edits = @(, @("p->Type == AD_EP_BULK && p->In && p->Dev->HoldBulkIn", "p->Type == AD_EP_BULK && p->Dev->HoldBulkIn")) },
    @{ Name = "short-ok"; File = "rdcuclad.c"; Rule = "a short IN reported whole";
       Edits = @(, @("(x->Flags & RDCUCL_XF_SHORT_OK) == 0) {", "0) {")) },
    @{ Name = "zlp-never"; File = "rdcuclad.c"; Rule = "no trailing zero-length packet";
       Edits = @(, @("s->Zlp = (UCHAR)((x->Flags & RDCUCL_XF_ZERO_PACKET)", "s->Zlp = (UCHAR)(0 && (x->Flags & RDCUCL_XF_ZERO_PACKET)")) },
    @{ Name = "part-whole"; File = "rdcuclad.c"; Rule = "a part above the core's largest transfer";
       Edits = @(, @("            if (seg > p->SegMax) {", "            if (0) {")) },
    @{ Name = "iso-limit-unsaid"; File = "rdcuclad.c"; Rule = "a function with an isochronous endpoint told the adapter's largest transfer";
       Edits = @(, @("dev->U->MaxTransfer < *value && AdHasIso(dev)", "0")) },
    @{ Name = "iso-limit-every-function"; File = "rdcuclad.c"; Rule = "a function with none told the core's";
       Edits = @(, @(" && AdHasIso(dev)) {", ") {")) },
    @{ Name = "iso-limit-other-interface"; File = "rdcuclad.c"; Rule = "another function's isochronous endpoint counted";
       Edits = @(, @("== AD_EP_ISO && AdInSet(dev, iface)", "== AD_EP_ISO")) },
    @{ Name = "part-actual-unclamped"; File = "rdcuclad.c"; Rule = "a failed part's byte count above its length taken";
       Edits = @(, @("    if (got > s->Seg) {", "    if (st == RDCU_OK && got > s->Seg) {")) },
    @{ Name = "my-err-continues"; File = "rdcuclad.c"; Rule = "a failed full part starts the next part";
       Edits = @(, @("more = (BOOLEAN)(st == RDCU_OK && s->Seg != 0 && got == s->Seg &&", "more = (BOOLEAN)(s->Seg != 0 && got == s->Seg &&")) },
    @{ Name = "copy-out"; File = "rdcuclad.c"; Rule = "OUT data not copied into the bounce buffer";
       Edits = @(, @("        AdCopy(s->Bounce, (const UCHAR *)x->Buffer + s->Done, seg);", "        ;")) },
    @{ Name = "copy-in-offset"; File = "rdcuclad.c"; Rule = "each IN part copied to the buffer's start";
       Edits = @(, @("AdCopy((UCHAR *)x->Buffer + s->Done, s->Bounce, got);", "AdCopy((UCHAR *)x->Buffer, s->Bounce, got);")) },
    @{ Name = "owner-many"; File = "rdcuclad.c"; Rule = "every submit given to the core at once";
       Edits = @(, @("    own = (BOOLEAN)(p->Type == AD_EP_ISO || (route->Owner == NULL && route->QHead == NULL));", "    own = TRUE;")) },
    @{ Name = "owner-jumps-queue"; File = "rdcuclad.c"; Rule = "a submit made while older transfers queue is given to the core at once";
       Edits = @(, @("    own = (BOOLEAN)(p->Type == AD_EP_ISO || (route->Owner == NULL && route->QHead == NULL));", "    own = (BOOLEAN)(p->Type == AD_EP_ISO || (route->Owner == NULL));")) },
    @{ Name = "drain-open"; File = "rdcuclad.c"; Rule = "a drain that leaves the pipe taking transfers";
       Edits = @(, @("    if (before == AD_OPEN) {$NL        p->State = AD_DRAINING;$NL    }$NL    AdUnlock(p->Host, t);$NL    r = AdCancelRoutes(p);", "    AdUnlock(p->Host, t);$NL    r = AdCancelRoutes(p);")) },
    @{ Name = "cancel-noask"; File = "rdcuclad.c"; Rule = "RdcuClXferCancel asks the core nothing";
       Edits = @(, @("        ask = (BOOLEAN)s->InCore;", "        ask = FALSE;")) },
    @{ Name = "promote-cxl"; File = "rdcuclad.c"; Rule = "a queued transfer marked by a cancel given to the core";
       Edits = @(, @("    if (p->State != AD_OPEN || p->Held || n->Cxl) {", "    if (p->State != AD_OPEN || p->Held) {")) },
    @{ Name = "settle-none"; File = "rdcuclad.c"; Rule = "a transfer the core holds after a drain never completed";
       Edits = @(, @("        if (s->Word != AD_OWNER || !s->InCore) {$NL            AdUnlock(p->Host, t);$NL            continue;", "        if (1) {$NL            AdUnlock(p->Host, t);$NL            continue;")) },
    @{ Name = "kept-twice"; File = "rdcuclad.c"; Rule = "the core's notice completes a transfer a drain claimed";
       Edits = @(, @("    if (s->Word != AD_OWNER || !s->InCore) {$NL        /* a drain claimed it first */", "    if (s->Word == AD_FREE) {$NL        /* a drain claimed it first */")) },
    @{ Name = "held-takes"; File = "rdcuclad.c"; Rule = "a pipe with a kept transfer takes more";
       Edits = @(, @("    if (p->State != AD_OPEN || p->Held ||$NL", "    if (p->State != AD_OPEN ||$NL")) },
    @{ Name = "begin-order"; File = "rdcuclad.c"; Rule = "the asker's Begin not last";
       Edits = @(, @("        if (f != asker) {$NL            AdEntryBegin(f);", "        if (f == asker) {$NL            AdEntryBegin(f);")) },
    @{ Name = "restore-on"; File = "rdcuclad.c"; Rule = "the restores after a failed one run";
       Edits = @(, @("            if (s != RDCUCL_OK) {$NL                return (RDCU_STATUS)s;", "            if (0) {$NL                return (RDCU_STATUS)s;")) },
    @{ Name = "restore-async"; File = "rdcuclad.c"; Rule = "a client's control transfer asked inside Restore";
       Edits = @(, @("    if (phase == AD_PH_RESTORE) {$NL        return AdCtlSync", "    if (0) {$NL        return AdCtlSync")) },
    @{ Name = "gate-begin"; File = "rdcuclad.c"; Rule = "the function's own close refused in its Begin";
       Edits = @(, @("    if (ph == AD_PH_BEGIN && kind == AD_G_QUIESCE && dev->InEntry) {", "    if (0) {")) },
    @{ Name = "gate-any"; File = "rdcuclad.c"; Rule = "every operation let through the reset's gate";
       Edits = @(, @("    ok = (BOOLEAN)(ph == AD_PH_NONE || ph == AD_PH_END);", "    ok = TRUE;")) },
    @{ Name = "map-fail"; File = "rdcuclad.c"; Rule = "a status other than success mapped to a failure";
       Edits = @(, @("    if (s <= 0 && s >= RDCUCL_E_KEPT) {", "    if (s == 0) {")) },
    @{ Name = "ctl-nocancel"; File = "rdcuclad.c"; Rule = "the timed-out control transfer left to the core";
       Edits = @(, @("        if (RdcuXferCancel(ep0) == RDCU_E_CANCELLED) {", "        if (0) {")) },
    @{ Name = "ctl-out"; File = "rdcuclad.c"; Rule = "the control transfer's OUT data not copied";
       Edits = @(, @("        AdCopy(k->Bounce, (const UCHAR *)buffer, wlength);", "        ;")) },
    @{ Name = "iso-asap"; File = "rdcuclad.c"; Rule = "a stated start frame given as the first the core can";
       Edits = @(, @("(x->Flags & RDCUCL_XF_ISO_ASAP) ? RDCU_ISO_ASAP : RDCU_ISO_AT_FRAME", "RDCU_ISO_ASAP")) },
    @{ Name = "unbind-refused"; File = "rdcuclad.c"; Rule = "a peer's unbind refused inside the absence of a reset";
       Edits = @(, @("    refuse = (BOOLEAN)(u->Phase != AD_PH_NONE && u->Absent == AD_ABS_NONE);", "    refuse = (BOOLEAN)(u->Phase != AD_PH_NONE);")) },
    @{ Name = "select-kill"; File = "rdcuclad.c"; Rule = "the select's closed pipes still taking transfers";
       Edits = @(, @("    AdKill(dev, interface_number, (BOOLEAN)(r == RDCU_E_CANCELLED));", "    ;")) },
    @{ Name = "set-shared"; File = "rdcuclad.c"; Rule = "a prebound companion cannot be claimed by a second function";
       Edits = @(, @("                    ULONG overlap = o->Mask[i] & mask[i];", "                    ULONG overlap = 0;")) },
    @{ Name = "dead-close-core"; File = "rdcuclad.c"; Rule = "a dead pipe's close asked of the core";
       Edits = @(, @("    dead = (BOOLEAN)(before == AD_DEAD);", "    dead = FALSE;")) },
    @{ Name = "iso-packets-unbounded"; File = "rdcuclad.c"; Rule = "an isochronous pipe's packet count unbounded";
       Edits = @(, @("(caps->MaxPackets == 0 || caps->MaxPackets > RDCUCL_AC_PACKETS_MAX)", "(caps->MaxPackets == 0)")) },
    # the isochronous slice (record 0008, section 21)
    @{ Name = "iso-refused-sync"; File = "rdcuclad.c"; Rule = "a start frame the core refuses answered by the submit";
       Edits = @(, @("    if (r == RDCU_E_FRAME && p->Type == AD_EP_ISO) {", "    if (0) {")) },
    @{ Name = "iso-deferred-none"; File = "rdcuclad.c"; Rule = "a refused start frame never completed outside a drain";
       Edits = @(, @("        if (s != NULL && (LONG)(s->RSeq - upto) <= 0) {", "        if (0) {")) },
    @{ Name = "iso-deferred-live"; File = "rdcuclad.c"; Rule = "the deferred entry taking refusals made by its own completions";
       Edits = @(, @("    upto = AdRefusedSeq;", "    upto = AdRefusedSeq + 1000;")) },
    @{ Name = "iso-drain-refused"; File = "rdcuclad.c"; Rule = "a drain that leaves a refused start frame for later";
       Edits = @(, @("    AdEndRefused(p);$NL    for (i = 0; i < p->SlotCount; i++) {", "    for (i = 0; i < p->SlotCount; i++) {")) },
    @{ Name = "iso-late-bad-frame"; File = "rdcuclad.c"; Rule = "a late packet answered as a refused start frame";
       Edits = @(, @("s->Iso[i].Status == RDCU_E_FRAME ? RDCUCL_E_IO :", "s->Iso[i].Status == RDCU_E_FRAME ? RDCUCL_E_BAD_FRAME :")) },
    @{ Name = "iso-failed-packets"; File = "rdcuclad.c"; Rule = "the packets of a transfer that did not run left as they were";
       Edits = @(, @("    if (p->Type != AD_EP_ISO || status == RDCUCL_OK || x->Packets == NULL) {", "    if (1) {")) },
    @{ Name = "iso-start-unwritten"; File = "rdcuclad.c"; Rule = "StartFrame not given back";
       Edits = @(, @("            x->StartFrame = c->StartFrame;", "            ;")) },
    @{ Name = "iso-start-noaxis"; File = "rdcuclad.c"; Rule = "a core's own count given back as StartFrame";
       Edits = @(, @("        if (p->Axis) {$NL            /* packet 0's frame", "        if (1) {$NL            /* packet 0's frame")) },
    @{ Name = "iso-max-packets"; File = "rdcuclad.c"; Rule = "more packets than the core's MaxPackets opened";
       Edits = @(, @("            if (info.MaxPackets != 0 && caps->MaxPackets > info.MaxPackets) {", "            if (0) {")) },
    @{ Name = "pipe-limit-packets"; File = "rdcuclad.c"; Rule = "a pipe refused for its packets not counted";
       Edits = @(, @("                AdPipeLimits++;$NL                r = RDCU_E_PARAM;", "                r = RDCU_E_PARAM;")) },
    @{ Name = "pipe-limit-bytes"; File = "rdcuclad.c"; Rule = "a pipe refused for its bytes not counted";
       Edits = @(, @("        AdPipeLimits++;$NL        return RDCUCL_E_PARAM;", "        return RDCUCL_E_PARAM;")) },
    @{ Name = "frame-ungated"; File = "rdcuclad.c"; Rule = "the bus frame read inside a reset's steps 1 and 2";
       Edits = @(, @("    s = AdGate(dev, AD_G_OTHER, NULL);$NL    if (s != RDCUCL_OK) {$NL        return s;$NL    }$NL    AdTake();", "    AdTake();")) },
    @{ Name = "frame-no-ctl"; File = "rdcuclad.c"; Rule = "the controller the host gave not read";
       Edits = @(, @("        if (AdCtls[i].Host == dev->U->Host) {", "        if (0) {")) },
    @{ Name = "frame-no-pipe"; File = "rdcuclad.c"; Rule = "the open pipe's frame not read";
       Edits = @(, @("        if (p->Type == AD_EP_ISO && p->Axis && p->State != AD_DEAD) {", "        if (0) {")) },
    @{ Name = "ch-tick-unwoken"; File = "rdcuclch.c"; Rule = "the work sequence not woken at the time of a Work";
       Edits = @(, @("        if (h->Inst != NULL && !h->Quiesced && !h->InWork && !h->Detaching && ChWorkDue(h)) {$NL            RdcuSvcWakeWork(h->RHost);", "        if (h->Inst != NULL && !h->Quiesced && !h->InWork && !h->Detaching && ChWorkDue(h)) {$NL            ;")) },
    @{ Name = "ch-wait-detach"; File = "rdcuclch.c"; Rule = "a wait not ended by the detach";
       Edits = @(, @("    return (BOOLEAN)(host->Detaching || RdcuSvcWaitCancelled", "    return (BOOLEAN)(RdcuSvcWaitCancelled")) },
    @{ Name = "ch-deferred-detaching"; File = "rdcuclch.c"; Rule = "a Deferred entered once the detach has begun";
       Edits = @(@("h->TimerPending && !h->Detaching && !h->InDeferred &&", "h->TimerPending && !h->InDeferred &&"), @("    if (!host->Detaching &&$NL        (!host->TimerPending", "    if ((!host->TimerPending")) },
    @{ Name = "ch-attach-unlinked"; File = "rdcuclch.c"; Rule = "an instance attaching not found by an absence inside Attach";
       Edits = @(@("    h->Entered++;$NL    ChLink(h);", "    h->Entered++;"), @("    h->Inst = inst;$NL", "    h->Inst = inst;$NL    ChLink(h);$NL")) },
    @{ Name = "ch-owed-now"; File = "rdcuclch.c"; Rule = "an instance detached inside its own entry";
       Edits = @(, @("        if (h->Entered != 0 || !ChDetachOne(h)) {$NL            /* an entry of it", "        if (!ChDetachOne(h)) {$NL            /* an entry of it")) },
    @{ Name = "ch-ticket-zero"; File = "rdcuclch.c"; Rule = "an owed detach with no ticket";
       Edits = @(, @("    RdcuClAcAbsentEnd(rdev);", "    RdcuClAcAbsentEnd(rdev);$NL    ticket = 0;")) },
    @{ Name = "ch-owed-never"; File = "rdcuclch.c"; Rule = "an owed detach never made";
       Edits = @(@("        if (h->Owed && h->Entered == 0 && h->Inst != NULL) {", "        if (0) {"), @("        if (h->Owed) {$NL            /* its device left", "        if (0) {$NL            /* its device left")) },
    @{ Name = "ch-timer-early"; File = "rdcuclch.c"; Rule = "a Deferred before its time";
       Edits = @(, @("                (LONG)(RdcuSvcClockMs() - h->TimerDue) >= 0) {", "                1) {")) },
    @{ Name = "ch-tick-again"; File = "rdcuclch.c"; Rule = "a timer not consumed by its run";
       Edits = @(, @("                h->TimerPending = FALSE;$NL                h->InDeferred = TRUE;", "                h->InDeferred = TRUE;")) },
    @{ Name = "ch-work-again"; File = "rdcuclch.c"; Rule = "Work run at every service";
       Edits = @(, @("(!h->WorkWanted && !ChWorkDue(h))) {", "0) {")) },
    @{ Name = "ch-work-early"; File = "rdcuclch.c"; Rule = "Work before its time";
       Edits = @(, @("    return (BOOLEAN)(h->WorkTimed && (LONG)(RdcuSvcClockMs() - h->WorkDue) >= 0);", "    return (BOOLEAN)(h->WorkTimed);")) },
    @{ Name = "ch-config-bounds"; File = "rdcuclch.c"; Rule = "a stored setting outside its bounds taken";
       Edits = @(, @("    if (v < s->Min || v > s->Max) {", "    if (0) {")) },
    @{ Name = "ch-event-keep"; File = "rdcuclch.c"; Rule = "a synchronization event not consumed";
       Edits = @(, @("        if (set != 0 && e->Kind == RDCUCL_EVENT_SYNCHRONIZATION) {", "        if (0) {")) },
    @{ Name = "ch-reset-none"; File = "rdcuclch.c"; Rule = "the reset entries not given to the adapter";
       Edits = @(, @("        s = RdcuClAcSetReset(h->Dev, &ChResetOps, h);", "        s = RDCUCL_OK;")) },
    @{ Name = "ch-tick-refused"; File = "rdcuclch.c"; Rule = "the tick leaves the refused start frames";
       Edits = @(, @("    RdcuClAcDeferred();$NL    for (h = ChNextTick", "    for (h = ChNextTick")) },
    # a detach beside a reset (record 0008, section 22; question 1030)
    @{ Name = "ad-detach-inside-reset"; File = "rdcuclad.c"; Rule = "a detach let through inside a reset of its device";
       Edits = @(, @("    if (dev->U->Phase != AD_PH_NONE && dev->U->Absent == AD_ABS_NONE) {$NL        s = RDCUCL_E_BUSY;", "    if (0) {$NL        s = RDCUCL_E_BUSY;")) },
    @{ Name = "ad-detach-absent-busy"; File = "rdcuclad.c"; Rule = "a detach inside an absence held by its reset";
       Edits = @(, @("    if (dev->U->Phase != AD_PH_NONE && dev->U->Absent == AD_ABS_NONE) {$NL        s = RDCUCL_E_BUSY;", "    if (dev->U->Phase != AD_PH_NONE) {$NL        s = RDCUCL_E_BUSY;")) },
    @{ Name = "ad-leaving-reset"; File = "rdcuclad.c"; Rule = "a reset admitted while a function of the device is leaving";
       Edits = @(, @("    } else if (u->Phase != AD_PH_NONE || AdLeaving(u)) {", "    } else if (u->Phase != AD_PH_NONE) {")) },
    @{ Name = "ad-leaving-begin"; File = "rdcuclad.c"; Rule = "a leaving function's Begin entered by a reset the host made";
       Edits = @(, @("f->ResetOps->Begin != NULL && f->Joined) {", "f->ResetOps->Begin != NULL) {")) },
    @{ Name = "ad-leaving-end"; File = "rdcuclad.c"; Rule = "a leaving function's End entered by a reset the host made";
       Edits = @(, @("f->ResetOps->End != NULL && f->Joined) {", "f->ResetOps->End != NULL) {")) },
    @{ Name = "ad-leaving-restore"; File = "rdcuclad.c"; Rule = "a leaving function's Restore entered by a reset the host made";
       Edits = @(, @("f->ResetOps->Restore != NULL && f->Joined) {", "f->ResetOps->Restore != NULL) {")) },
    @{ Name = "ad-joined-leaving"; File = "rdcuclad.c"; Rule = "a leaving function taken into a reset the host made";
       Edits = @(, @("        f->Joined = (ULONG)(f->Leaving == 0);", "        f->Joined = 1;")) },
    @{ Name = "ad-joined-none"; File = "rdcuclad.c"; Rule = "no function taken into a reset the core asks";
       Edits = @(, @("        u->Finished = 0;$NL        AdJoin(u);$NL    }$NL    AdGive();", "        u->Finished = 0;$NL    }$NL    AdGive();")) },
    @{ Name = "ch-detach-beside"; File = "rdcuclch.c"; Rule = "a class's detach made inside a reset of its device";
       Edits = @(, @("    if (RdcuClAcDetachBegin(h->Dev) == RDCUCL_E_BUSY) {$NL        h->Owed = TRUE;", "    if (0) {$NL        h->Owed = TRUE;")) },
    @{ Name = "ch-detach-beside-lost"; File = "rdcuclch.c"; Rule = "a detach the reset held never made";
       Edits = @(, @("    if (RdcuClAcDetachBegin(h->Dev) == RDCUCL_E_BUSY) {$NL        h->Owed = TRUE;", "    if (RdcuClAcDetachBegin(h->Dev) == RDCUCL_E_BUSY) {$NL        h->Owed = FALSE;")) },
    @{ Name = "ad-mark-ok-only"; File = "rdcuclad.c"; Rule = "a function marked only when no reset runs";
       Edits = @(, @("    dev->Leaving = 1;$NL    if (dev->U->Phase != AD_PH_NONE && dev->U->Absent == AD_ABS_NONE) {$NL        s = RDCUCL_E_BUSY;$NL    }", "    if (dev->U->Phase != AD_PH_NONE && dev->U->Absent == AD_ABS_NONE) {$NL        s = RDCUCL_E_BUSY;$NL    } else {$NL        dev->Leaving = 1;$NL    }")) },
    @{ Name = "ch-entered-unmarked"; File = "rdcuclch.c"; Rule = "a class's detach owed inside an entry of the instance, its function not marked";
       Edits = @(, @("            (void)RdcuClAcDetachBegin(h->Dev);$NL            h->Owed = TRUE;", "            h->Owed = TRUE;")) },
    @{ Name = "ch-wake-none"; File = "rdcuclch.c"; Rule = "the work sequence not woken";
       Edits = @(, @("    host->WorkWanted = TRUE;$NL    RdcuSvcWakeWork(host->RHost);", "    host->WorkWanted = TRUE;")) },
    # no reset above a drain or a submit of its device (record 0002, section 4.51)
    @{ Name = "ad-reset-beneath"; File = "rdcuclad.c"; Rule = "a reset admitted above a drain or a submit of its device"; Expect = "no reset above a drain or a submit of the device: no step of a reset asked above a drain or a submit of its device";
       Edits = @(, @("    } else if (u->Beneath != 0) {", "    } else if (0) {")) },
    @{ Name = "ad-beneath-pipe-reset"; File = "rdcuclad.c"; Rule = "a pipe reset's drain not counted"; Expect = "no reset above a drain or a submit of the device: no step of a reset asked above a drain or a submit of its device";
       Edits = @(, @("    u = AdBeneath(p->Dev);$NL    s = AdPipeReset(p);$NL    AdBeneathEnd(u);", "    u = p->Dev->U;$NL    s = AdPipeReset(p);$NL    (void)u;")) },
    @{ Name = "ad-beneath-submit"; File = "rdcuclad.c"; Rule = "a submit not counted"; Expect = "no reset above a drain or a submit of the device: no step of a reset asked above a drain or a submit of its device";
       Edits = @(, @("    u = AdBeneath(x->Pipe->Dev);$NL    st = AdSubmit(x);$NL    AdBeneathEnd(u);", "    u = x->Pipe->Dev->U;$NL    st = AdSubmit(x);$NL    (void)u;")) },
    @{ Name = "ad-beneath-kept"; File = "rdcuclad.c"; Rule = "the count not given back at a drain's end"; Expect = "no reset above a drain or a submit of the device: a reset asked after them runs";
       Edits = @(, @("    r = AdDrain(p);$NL    AdBeneathEnd(u);", "    r = AdDrain(p);")) },
    @{ Name = "ad-beneath-select-claims"; File = "rdcuclad.c"; Rule = "the select's claims run after its count is given back"; Expect = "no reset from the select's claims: no step of a reset asked above a drain or a submit of its device";
       Edits = @(@("    r = RdcuDevSelectAlt(dev->U->Dev, interface_number, alternate);$NL", "    r = RdcuDevSelectAlt(dev->U->Dev, interface_number, alternate);$NL    AdBeneathEnd(u);$NL"),
                 @("    AdKill(dev, interface_number, (BOOLEAN)(r == RDCU_E_CANCELLED));$NL    AdBeneathEnd(u);", "    AdKill(dev, interface_number, (BOOLEAN)(r == RDCU_E_CANCELLED));")) }
)

function Build-Test {
    # Builds test $Name from $Srcs with the include path $Inc and
    # RDCU_ON_CONTRACT defined. Returns the exe path, or "" when the build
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
            $stamp = Get-TestStamp "cl.exe" $srcs $inc "-nologo -W3 -DRDCU_ON_CONTRACT $($i -join ' ') -Fe$exe -Fo$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { & cl.exe -nologo -W3 -DRDCU_ON_CONTRACT @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
        } else {
            $i = @($inc | ForEach-Object { "-i=$_" })
            $stamp = Get-TestStamp "wcl386.exe" $srcs $inc "-zq -w3 -bt=nt -dRDCU_ON_CONTRACT $($i -join ' ') -fe=$exe -fo=$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { & wcl386.exe -zq -w3 -bt=nt -dRDCU_ON_CONTRACT @i "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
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

# The test with the adapter and the twin found in the folder given (a
# broken copy's, or src\adapt).
function Build-Contract {
    param([string]$C, [string]$Dir, [string]$AdaptDir)
    $cs = "$CoreDir\src\common"
    # usblogw.c (the export's pure helpers the control path calls), usbiso.c and rdcuiso.c (the
    # isochronous part of the device layer) are in rdc-usb-core's contract build from 0.16.
    $logw = @(); foreach ($n in @("usblogw.c", "usbiso.c", "rdcuiso.c")) { if (Test-Path -LiteralPath "$cs\$n") { $logw += "$cs\$n" } }
    return Build-Test $C $Dir "rdcuclcd" (@("$Root\tests\adapt\rdcuclcd.c", "$AdaptDir\rdcuclad.c", "$AdaptDir\rdcuclch.c",
        "$CoreDir\tests\host\fakehost.c",
        "$cs\rdcufront.c", "$cs\rdcudev.c", "$cs\rdcuctl.c", "$cs\rdcukept.c", "$cs\usbxfer.c", "$cs\usbenum.c",
        "$cs\usbhub.c", "$cs\usbclass.c", "$cs\usbutil.c", "$cs\dmapool.c", "$cs\usbsched.c") + $logw) `
        @("$Root\src\adapt", "$ClassDir\src\include", "$CoreDir\src\include", "$CoreDir\src\common", "$CoreDir\tests\host")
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
        $exe = Build-Contract $c $dir "$Root\src\adapt"
        if ($exe -eq "") {
            Write-Host "$c rdcuclcd: BUILD FAILED"
            $OwnPlace.Dispose()
            $bad = $true
            continue
        }
        try { $r = Run-One $exe; $rc = $r.Code } finally { Exit-TestLock $exe; $OwnPlace.Dispose() }
        $r.Text | ForEach-Object { Write-Host "   $_" }
        Write-Host ("{0} rdcuclcd: exit {1}, {2} build warnings" -f $c, $rc, $script:Warn.Count)
        $script:Warn | ForEach-Object { Write-Host "   $_" }
        if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        if ($NoMutants) { continue }
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $MutantTimer = [System.Diagnostics.Stopwatch]::StartNew()
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -AltParTimeout ([Math]::Max(900, $TimeoutSec + 240)) -WorkDir (Join-Path $dir "altpar") -Body {
            param($mu)
            $text = [System.IO.File]::ReadAllText((Join-Path $Root "src\adapt\$($mu.File)"))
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
            foreach ($f in @("rdcuclad.c", "rdcuclch.c")) {
                if ($f -ne $mu.File) { Copy-Item -LiteralPath (Join-Path $Root "src\adapt\$f") -Destination (Join-Path $mdir $f) -Force }
            }
            [System.IO.File]::WriteAllText((Join-Path $mdir $mu.File), $text, (New-Object System.Text.ASCIIEncoding))
            $mexe = Build-Contract $c $mdir $mdir
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return "build failed"
            }
            # a broken copy may fault or loop: its run is bounded, and its
            # runtime's report on standard error does not stop this script
            try { $mr = Run-One $mexe; $mrc = $mr.Code } finally { Exit-TestLock $mexe }
            $summary = (@($mr.Text) | Where-Object { $_ -match "^rdcuclcd:|^TIMEOUT" } | Select-Object -Last 1)
            if ($mrc -eq 0) {
                Write-Host ("{0} mutant {1} ({2}): NOT CAUGHT" -f $c, $mu.Name, $mu.Rule)
                return "not caught"
            }
            # a copy that names its check is caught only by that check's failure
            if ($mu.ContainsKey("Expect") -and -not @(@($mr.Text) | Where-Object { $_ -like "FAIL $($mu.Expect) (line *" }).Count) {
                Write-Host ("{0} mutant {1}: failed, but not its check '{2}': {3}" -f $c, $mu.Name, $mu.Expect, $summary)
                return "not caught"
            }
            Write-Host ("{0} mutant {1}: caught, exit {2}, {3}" -f $c, $mu.Name, $mrc, $summary)
            return "caught"
        }
        if ($env:DOSJ_TIMING -eq "1") {
            $workers = [Math]::Min([Math]::Min($AltJobs, $Mutants.Count), 63)
            Write-Host ("ctadapt: {0} copies, {1} workers, {2:F2} seconds" -f $Mutants.Count, $workers, $MutantTimer.Elapsed.TotalSeconds)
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
