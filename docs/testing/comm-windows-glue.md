# RDCUCOMM.DRV Windows glue

Step 7e part 2 of [design record 0016](../design/0016-usb-serial-ports.md)
builds the Windows 3.x communications driver over the portable dispatch.
The initial Windows and WSL driver build steps used Open Watcom 2 and
NASM. The notification, close handoff, receive-flow release and clock changes
were rebuilt and checked in WSL.
The COMM driver was rebuilt on Windows and in WSL after the profile
setting change. The full Windows build passed its initial checks,
then stopped because the available rdc-usb-function-drivers checkout
at `254e12b4` differs in the required paths from the pinned `b0a6d004`.
The complete repository builds and a Windows guest run are still owed.

## What was built and checked

- The driver build steps compiled `rdcucomm.c`, `rdcucomd.c`, `rdcucomq.c` and
  `rdcucomu.c` with the 16-bit Windows large model, `-zu -s -zl` and
  warnings as errors. Both assembled `rdcucoml.asm`, `rdcucomi.asm` and
  the repository's `rdcuar16.asm` helpers as OMF and linked
  `RDCUCOMM.DRV` as a Windows NE library with module name `COMM`.
  The link maps show no C runtime library and place `_COMIRQ`, the
  interrupt-time C code and DGROUP in the two preloaded, fixed segments.
- `python -B tests/dos-host/commexp.py RDCUCOMM.DRV --map rdcucomm.map`
  verified the segment and offset of all 21 exports against the linker
  symbols and checked both segment flags. An in-memory
  copy redirecting ordinal 1 (INICOM) to SETCOM's offset was rejected
  on the rebuilt image.
  The Windows 3.1 DDK's `CCOM.ASM` and retail Windows 3.1
  `COMM.DRV` give the Pascal argument order. The linked wrappers use
  the DCB's byte ID for `inicom` and `setcom` and byte IDs in word stack
  slots for the other port calls. `cevt` returns the far address of the
  event word. `cevtGet` returns the whole word before clearing selected
  bits. The modem status byte remains at offset 35.
- `python -B scripts/check-imports.py RDCUCOMM.DRV` found nine distinct
  imports on the rebuilt image, all allowed. The combined probe and
  driver import self-test passed all 20 cases on Windows. Only KERNEL
  and SYSTEM are static dependencies.
  `EnableNotification` resolves `PostMessage` from USER on demand.
  The driver uses SYSTEM timer ordinals 2 and 3, both exported by
  retail Windows 3.0 and 3.1 `SYSTEM.DRV`. The ordinal 3 entries at 1:049C and 1:0381 respectively
  return zero after clearing a matching timer slot.
- The settings check read 12 explicit `[386Enh]` overrides and passed
  168 self-test cases. The glue keeps the hexadecimal base parser and
  both integer profile lookups. The installer preserves these existing
  machine settings. They are documented in [win3-comm.md](../using/win3-comm.md).
- In WSL, the dispatch model passed 419 checks with 32-bit GCC in C89
  mode and 419 with Open Watcom. Each compiler rejected all 118 altered
  copies used by the dispatch model. The queue model passed 456 checks
  and rejected 100 altered copies. The UART model passed 197 checks
  and rejected 56 altered copies. The IRQ model passed 6,189 checks
  and rejected 51 altered copies.
- WEP sets the stopping flag and always cancels a registered SYSTEM
  timer. The dispatch model leaves a shared hook installed after normal
  close times out on the PIC, then verifies that unload restores the
  vector and PIC mask without draining the transmitter. It also checks
  notification suppression, preservation of a detached DOS UART and
  restoration of a quiet retake's DOS IER. The assembly model exercises
  bulk restoration with a shared IRQ, slave IRQs and a direct user of
  IRQ 2. It verifies that a subsequent install can reuse both shared
  records.
- With SYSTEM time frozen, the dispatch model verifies the finite
  1,000 ms DCB CTS time-out at close, the 30-second close no-progress
  deadline, and the suspend drain and IRQ handoff deadlines. The glue
  reads BIOS ticks under exclusion for modem timestamps and deadlines.
  The model checks the conversion to milliseconds across midnight and
  feeds BIOS counts 1001, 1000, 1001 and 1002 through the driver's
  clock update during an active CTS hold. The correction adds no
  time, and each forward tick adds 55 ms. A rejected close preserves
  unread RX and its notification. With fInX cleared and the flow
  characters changed, rollback withdraws a close-generated XON held by
  CTS, or resends the original XOFF if close sent XON. A read to XonLim
  releases the saved throttle with the original XON. When RTS is
  throttled, the OUT2 restore write keeps it low and IER is still off.
  The successful retry transmits the owed XON before dropping OUT2.
  Ordinal 5 returns the combined parity and TXFULL bits when the queue fills with parity
  already latched. A successful enqueue still returns zero.

## Timer stack and notification delivery

The NASM listing shows 20 bytes on SYSTEM's stack before the switch to
a fixed 512-byte DGROUP stack, excluding SYSTEM's 4-byte far return
address. A nested timer entry uses the register save and returns before
the stack switch. Counting saves, locals and nested call frames gives a
conservative 160-byte budget on the private stack for the driver path,
including the saved SS:SP and timer C entry frame. The deepest branch
runs from the timer dispatch through the UART retry ISR and its transmit
path into the queue helpers. The rebuilt WSL listing shows the BIOS
clock read and conversion complete before the timer calls the UART
tick. Guest stack use under interrupt load remains to be read.

Each turn visits at most four UARTs. A retry runs at most 64 IIR
iterations per UART with bounded FIFO work. The timer and UART IRQ
leave notification causes queued. A task-side call preserves pending
causes before it can rearm their triggers. It collects again between
block chunks so the next chunk can rearm the trigger. The dispatch
combines the causes and posts one message after restoring its flags.
A client which waits solely for WM_COMMNOTIFY may wait until a later
call for that port. IBMINT.ASM's notify_owner uses the DDK's bimodal
callback. Choosing how to restore idle notification delivery is open
for main.

## Windows readings owed

No guest was started and no driver was loaded. Read the BIOS selector
and tick, PS/2 adjustment, SYSTEM timer cadence and WEP cleanup, and
task-side notification delivery in Windows. Check standard-mode IRQ
delivery through DOSX, including a shared line with a serial mouse and
a request claimed only by RDC. Check the PIC in-service bit after that
request and after close, suspend and reactivate. The Windows 3.1 DDK
MOUSE sample's serial_enable clears a matching BIOS entry. The glue
checks that withdrawal when it has the original entry and the UART
dispatch checks OUT2/IER when the entry was already absent at load.

Enhanced-mode UART opens return IE_HARDWARE before UART or PIC access.
The DDK's VCD acquire path in IBMSETUP.ASM expects COMDEB and a VCD
interrupt callback. Read the open failure in a guest, including a COM
port owned by a DOS box. Main is to decide whether the refusal stays or
a compatible VCD acquire/release implementation is added. Windows for
Workgroups 3.11 retains its own communications driver at installation
under section 5.5.

Step 7c still owes the printer backend and 7d the USB ring backend.
The [step 7f test program](comm-test-program.md) is built. Its readings
against retail COMM.DRV, including the controlled peer and normal
Windows shutdown and restart, are owed. The [step 7g test record](comm-installer.md)
holds the installer and uninstall host readings. The guest matrix
and throughput readings remain in section 5.7.

## USB staging discovery (S3a)

The host model exercised direct and simulated INT 2Fh installation
and staging replies. It checked the API 0.12 minimum, the RDCB
signature, version and state, and the header span. A stopped answer
with a published staging segment issued no PORTS request and made no
staging access or staging descriptor allocation. With usable USER
queues, a validated empty list let COM1 open through the UART. An
assigned empty USB COM1 selected the USB stub and issued no UART I/O
or vector install. AX-only BUSY left that assignment in force and
allowed the UART on a number never seen as USB. A new list or
installation replaced the assignment. Enhanced mode opened the UART
through INICOM with no USB calls.

The fake transport checked every input register word, including
both reserved words, after dirtying unused words in a prior reply.
It also supplied high-byte-only request failure and AX-only refusals.
The model checked nested-open exclusion and staging selector
allocation, reconfiguration and cleanup. The PORTS row-bound
alteration failed both the isolated count assertion and the guarded
parser assertion. The latter placed the fifth row on a protected page
after four valid rows and detected the read. The focused NT host
build gave the same 2,629 passing checks. Its row-bound alteration
reported both failures, as on the WSL host.

| WSL Open Watcom 2 Linux suite | Checks | Failures | Altered copies rejected |
|---|---:|---:|---:|
| comd | 2629 | 0 | 161 |
| comq | 461 | 0 | 104 |
| compl | 11296 | 0 | 26 |
| comu | 229 | 0 | 66 |

The linked Windows NE kept two fixed, preloaded segments, 21 exports
and nine allowed imports. The link map had no C runtime library module.
The linked-byte check and Watcom disassembly confirmed ES:DI pointing
to fixed DGROUP for DPMI 0300h, vector 2Fh, zero stack words, carry
handling and segment restoration. They confirmed the input and output
frame offsets and real-mode FLAGS restoration for direct INT 2Fh.
Segment table lengths and minimum allocations, in bytes:

| Segment | Length at db5f03af | Length with these changes | Minimum at db5f03af | Minimum with these changes |
|---|---:|---:|---:|---:|
| Code | 26786 | 27226 (+440) | 26786 | 27226 (+440) |
| DGROUP | 2206 | 2206 | 3868 | 3870 (+2) |

Both segments are within the 64 KiB limit. Guest readings of discovery,
Windows interrupt reflection, descriptor lifetime and task stack
headroom are still owed.

## USB open and release (S3b)

Host fixtures exercised direct and simulated calls with queue exclusion
released. The timer ran with a USB port open in both modes, including
during an unlocked transfer holding the staging reservation. Transport
and descriptor calls, staging bytes and the register frame stayed
untouched. Excluded task entry issued no USB interrupt.

Invalid USER queues, an invalid DCB and a missing root PSP each prevented
take. The first take carried the root PSP. Four independent fixtures
kept one of the applied settings count, two applied purge counts and
initial gate indication outstanding. Matching replies on either side
of two seconds exercised BIOS midnight and the 32-bit millisecond
wrap. The midnight fixture also returned from a single 546-tick call
with a matching reply and observed release of the expired open.

The fixtures supplied AWAY, ABSENT, validated BUSY, AX-only BUSY, a
wrong token, a short reply and the initialization failure bit. A short
TAKE with an attested token refused initialization and released that
token. A contradictory status, insufficient identity length and an
AX-only fresh answer supplied no token for cleanup. The conditional
case tried ring-only release with the request's ended token after
both contradictory status and a mismatched generation, and accepted
a validated mismatch. Terminal cleanup released the selector.
Unanswered close and open cleanup dropped USER pointers and held the
token for a later release attempt.

The DCB fields were checked on the wire for indexed and literal baud,
data size, parity and parity checking, stop code, all seven flow bits,
XON and XOFF characters, and both limits. The caller settings count
wrapped from 65535 to zero. The conditional take carried the ended
token and root PSP. Saved replay sent the DCB and modem levels with
the replay bit set and without break. Open refused either watermark
above USER capacity after take and released its token. SETCOM checked
both limits against replaced USER queues and sent equal-to-capacity
limits unchanged. The image bounded effective flow thresholds for a
shrunk queue. The simulated device sent XOFF with the reduced room
and XON after the queue drained. The serial image passed 1,849 checks
with serial enabled and four with it disabled. Four altered images
failed their respective throttle and release checks for the smaller
queue.

Staging replies for SETCOM, the manual escapes and break carried the
previous applied count. Later replies applied the published count
without repeating settings or manual inputs and preserved the wanted
break bit. Retried set and clear each waited after a timeout and after
an AX-only acknowledgement refusal. TX and RX flush waited for their respective
applied purge counts.

| Host fixture | Checks | Failures | Altered copies rejected |
|---|---:|---:|---:|
| Dispatch | 6033 | 0 | 200 |
| Queues | 461 | 0 | 104 |
| Printer | 11291 | 0 | 26 |
| UART | 229 | 0 | 66 |

The linked driver has 21 COMM exports and nine allowed imports. The
fixed, preloaded CODE and DGROUP segments contain both INT 2Fh paths
and the direct and simulated INT 21h root PSP paths. Segment table
lengths and minimum allocations, in bytes:

| Segment | S3a length | S3b length | S3a minimum | S3b minimum |
|---|---:|---:|---:|---:|
| CODE | 27226 | 33566 (+6340) | 27226 | 33566 (+6340) |
| DGROUP | 2206 | 2238 (+32) | 3870 | 5048 (+1178) |

The Windows guest readings for the root PSP, interrupt reflection,
actual USER open and close, and task stack headroom remain owed.

## USB transfer and status (S3c)

The foreground exchange ran through the direct and simulated call
paths. Its staging address and subspan pointers used the published
real-mode segment in both modes. The fixture inspected USER counts
during the unlocked DOS call. Zero TX acceptance retained an older
immediate byte. Partial acceptance consumed it before ordinary data
and left the unaccepted suffix for the next call. Ordinary writes
reported only acceptance from their own offer. Backpressure and
AX-only BUSY left existing USER data in place.

RX reserved physical USER room for complete data/status pairs. The
fixture returned an unassociated parity bit, an associated parity
bit and a filtered null in the same transfer. Only the associated
byte used PeChar. Independent line and modem channels were readable
with full USER RX, and the next transfer sent the channel counters.
A repeated STATUS did not latch a cleared event again. The count
fixture combined the three distinct DOS TX counts across a word wrap.
Submitted data and a halted transmitter both deferred TXEMPTY.
An idle bridge with zero output reported the transition once.

Each flush refused the other channel's acceptance, discarded its
own USER data on acceptance and awaited the published count on that
channel. AX-only BUSY before and after acceptance did not resubmit
the purge, and application at the shorter deadline failed. A purge
reply that also carried a settings failure still discarded USER data
and waited for its own applied count. Initialization seeded the
acknowledgements from the TAKE baseline and latched an event that
wrapped from FFh to 00h before echoing it. USB parity latched from
its channel with fParity clear, and a zero PeChar was filtered under
fNull. A reply with a foreign serial, wrong generation, RX above the
reservation, TX above the offer or a malformed shape committed
neither queue and ended the session, whether or not the DOS side had
committed the offered bytes, so no later call replayed them. A
validated mismatch, AWAY or ABSENT
discarded USER TX and retained USER RX. The ended handle reported
CE_MODE and refused writes. STATUS reported zero output after loss
of the attachment.

The linked driver has 21 COMM exports and nine allowed imports.
Both segments are preloaded and fixed. Segment lengths and minimum
allocations are in bytes.

| Segment | S3b length | S3c length | S3b minimum | S3c minimum |
|---|---:|---:|---:|---:|
| CODE | 33566 | 36482 | 33566 | 36482 |
| DGROUP | 2238 | 2238 | 5048 | 5216 |

The dispatch, queues, printer and UART readings are in the
[dispatch record](dos-host-comm-dispatch.md#s3c-usb-transfer-and-status).
Guest readings of byte equality, throughput, interrupt reflection
and task stack headroom remain owed.


## S3d task service and notification

The host links produced the driver and the separate service executable.
The driver export table and map agree on 22 ordinals. Ordinal 101 loads
driver DGROUP, reads an eight-byte Win16 Pascal argument frame and drops
that frame at its far return. Both helper window procedures match their
map addresses and drop ten bytes at each reachable far return. Redirected
exports and changed return sizes were rejected. The real-mode and DPMI
INT 2Fh and root PSP sequences passed. The driver and helper have nine
and seven allowed imports respectively.

| Module and segment | File bytes | Minimum allocation | NE placement |
|---|---:|---:|---|
| RDCUCOMM.DRV CODE | 41,454 | 41,454 | Fixed, preloaded |
| RDCUCOMM.DRV DGROUP | 2,332 | 5,464 | Fixed, preloaded |
| RDCUCSV.EXE CODE | 2,344 | 2,344 | Fixed, preloaded |
| RDCUCSV.EXE DGROUP | 454 | 512 | Moveable, preloaded |

The helper reserves an 8,192-byte task stack and a 1,024-byte local heap.
The driver's DGROUP contains the existing 512-byte SYSTEM stack and
1,024-byte UART IRQ stack. Foreground exchanges run on the caller's
stack. Service exchanges run on the helper's stack, with transfer
payload and DPMI frame in their established storage.

The host cases exercised two ports sharing a broker claim, acquisition
failure, delayed and failed wake and stop posts, endpoint destruction,
message-loop exit, a reused window handle, failed restart with CE_MODE,
and both unload reasons. Per-port replies preserved the data independently
of the checked turn order. A continuously ready queue yielded after each
four-message burst. Notification cases cleared failed receive, transmit
and event deliveries on rearm and replacement, and crossed the 16-bit
boundary in the resident transmit subtotal.

The real- and standard-mode SYSTEM timer requests a 20 ms period.
Guest readings remain owed for simultaneous openers, first-opener exit,
last-reference WEP, actual timer cadence, task stack headroom with
nested interrupts, idle notification, and foreground task progress
during sustained bidirectional service. For guest staging, place
RDCUCSV.EXE beside RDCUCOMM.DRV.


## S3e ownership and queue lifetime

Scripted direct and DPMI calls accepted a hold after BUSY and
rolled back an acknowledged hold when a second port exhausted
its turns. A hold that committed before a lost or short reply
was released by token. Releasing the last token freed the staging
mapping before the failed handle was closed. A refused renewal disarmed the port and
could succeed on the next task turn. When both renewal phases
exhausted their turns, the failed handle reported CE_MODE and
kept readable USER input while dropping unsent output. An
unanswered cleanup release left the token and its held state
available to close or WEP. A wake delivered during suspension
made no transfer.

The two ports used separate tokens, generations and USER queues.
An AWAY reply dropped USER transmit data and kept the old token
for status. A present reply without readiness did not authorize
a re-take. With readiness, the re-take used the ended token and
the saved framing, flow settings and modem levels, with break
clear and no TX span. AX-only BUSY and an AWAY race in a second
conditional TAKE left the first replay live and retried the
second slot on the next wake. A competing owner rolled the first
replay back. Release of the ended token left the intervening
owner intact. A late applied acknowledgement and ABSENT both
left their handles failed until close.

SETQUE refused sizes below the saved receive watermarks and
adopted valid USER sizes and buffers without a DOS call or
changes to either staging span. A wake for the old queues could
not use the replacement buffers. A failed transmit post was
retired and its independent event was delivered on the next tick.

Close offered the queued USER byte and waited for STATUS to
report the ring empty and the bridge idle before ring-only
release. A DCB CTS hold timeout and the two-second ceiling with
core output pending both released the token and returned the
close timeout. Refused release retained the token after the USER
queues were retired. Cleanup stopped after three refused calls,
at the last call admission boundary, and after expiry across
millisecond wrap, including with the helper absent. An old wake
did not spend a cleanup turn. WEP visited both held ports,
renewed the token whose release was refused and freed the mapping
after its last use, with no USER call at system exit.

| Module and segment | File bytes | Minimum allocation | NE placement |
|---|---:|---:|---|
| RDCUCOMM.DRV CODE | 44,918 | 44,918 | Fixed, preloaded |
| RDCUCOMM.DRV DGROUP | 2,332 | 5,536 | Fixed, preloaded |
| RDCUCSV.EXE CODE | 2,344 | 2,344 | Fixed, preloaded |
| RDCUCSV.EXE DGROUP | 454 | 512 | Moveable, preloaded |

The COMM dispatch fixture passed 16,424 checks. The queue, printer
and UART fixtures passed 462, 11,350 and 229 checks respectively.
Their altered copies were rejected in all 269, 105, 26 and 66 cases
respectively.

The DOS comparison passed 17,367 INT 14h checks and 133 request
loop scenarios, including the contested 91- and 92-tick boundary and
both Windows session broadcasts. It rejected 20 altered INT 14h
copies, 14 request loop copies and 43 ownership copies. The image
passed 1,849 checks with serial enabled and four checks with serial
disabled. All 115 altered image copies were rejected.

The driver retained its 22 exports and nine imports. The service
executable retained its seven imports. Guest readings remain owed
for stock switch callers, real-mode handoff, timing on actual
switches, bounded call completion during USB close, and the USER
close result with a refused release.

## S3f shared printer task turn

Two USB serial ports and two printer ports shared one helper claim
and one pending numbered wake. The SYSTEM callback posted the
first wake without polling either printer. USB progress kept the
helper loop ready for five mixed wakes. The fixture checked USB
port order and BIOS polls and writes on each wake, with one
printer busy on the first wake. The helper yielded after the
fourth wake with USB and printer output still queued. The fifth
wake drained the queues. A separate ready queue containing only
WM_NULL messages also exercised the yield bound.

During INT 17h a nested stale wake took and released its own
module reference. The enclosing dispatch retained its reference
until it returned. Closing both USB ports kept the helper while
a printer was open. An opening printer also kept the helper through
the last USB close during its BIOS status call. The last live
printer close retired the claim.

A lost endpoint with pending printer output latched CE_MODE.
After a failed replacement claim, the open printer refused block,
byte and immediate output. A successful claim on the reused HWND
served a new open. An old wake and STOP left that claim live.
The first printer stayed failed and reported unsent output at close.

The dispatch fixture passed 16,892 checks and rejected all 275 altered
copies. The queue and UART fixtures passed 462 and 229 checks
and rejected all 105 and 66 altered copies respectively.

| Module and segment | File bytes | Minimum allocation | NE placement |
|---|---:|---:|---|
| RDCUCOMM.DRV CODE | 45,412 | 45,412 | Fixed, preloaded |
| RDCUCOMM.DRV DGROUP | 2,332 | 5,536 | Fixed, preloaded |
| RDCUCSV.EXE CODE | 2,336 | 2,336 | Fixed, preloaded |
| RDCUCSV.EXE DGROUP | 454 | 496 | Moveable, preloaded |

The helper's DGROUP has an additional 1,024-byte heap and
8,192-byte stack. Both binaries fit the Win16 segment limits.
The driver retained 22 exports and nine imports. The helper
retained seven imports. See the
[printer host readings](comm-printer-ports.md#common-task-service-s3f)
for the call and notification cases. The integrated guest matrix
remains open.

## Bounded printer service

USB kept its rotating service through a mixed run. One ready LPT port
drained its queue in the first message. A busy LPT port retained its
queue across the yield after the fourth message and drained on the
fifth. An LPT opener held the helper registration without reserving the
shared BIOS frame during the claim. A second LPT open completed while
the first yielded.

| Module and segment | File bytes | Minimum allocation |
|---|---:|---:|
| RDCUCOMM.DRV CODE | 45,964 | 45,964 |
| RDCUCOMM.DRV DGROUP | 2,332 | 5,538 |
| RDCUCSV.EXE CODE | 2,336 | 2,336 |
| RDCUCSV.EXE DGROUP | 454 | 496 |

Both code segments and the driver's DGROUP remain fixed and preloaded.
The helper's moveable, preloaded DGROUP has an additional 1,024-byte
heap and 8,192-byte stack. The driver retained 22 exports and nine
imports, and the helper retained seven imports. The Win16 timing and
throughput readings remain part of the guest matrix.

## Queue, reopen and switch corrections

The first Windows 3.x guest captures showed LPT1 refused with IE_MEMORY,
a COM open with one byte of receive capacity refused with IE_DEFAULT
followed by IE_HARDWARE on the next open, and an empty receive count
after real-mode reopen. The real-mode DOS-box capture showed INT 14h
returning 205Ah for the write of 5Ah, with that byte reaching the peer.
This established that the earlier build did not hold the port through
that switch. The capture did not identify the suspend entry outcome.

Before the changes, the new host fixtures reported 13 dispatch and
18 printer assertion failures. With the changes, the dispatch model
passed 19,116 checks, the printer model passed 18,923, the queue
model passed 462, and the UART model passed 229. All 290 dispatch,
45 printer, 105 queue and 66 UART altered copies failed as expected.

The fixtures cover distinct LPT transmit rings, an omitted or empty
SETQUE, an explicit transmit-only queue, task-side drain and reopening.
They cover refusing watermarks before TAKE, guarding them after TAKE,
busy release within the bound and immediate reopen. The mode fixtures
withhold USB discovery and opens on Windows 3.0 standard mode while the
UART stays available. The Windows 3.0 real-mode fixtures discover and
open USB, hold the token across a DOS box and renew it on return. They
check RX after close, STOP, reclaim and wake, then pull additional RX
through stacom alone. The switch fixtures keep the lease exchange
at task level with interrupts enabled and verify that CLI entry restores
the original IF on success and on a refused hold. They also check the
refusal and rollback trace. The assembled DOS serial model passed
17,367 dispatch checks and 2,635 vector checks for each of two ABI
profiles. Its ownership cases check held INT 14h answers and the
resident rings.

The linked driver had 47,416 bytes of fixed CODE and 2,502 bytes of
initial DGROUP with a 6,490-byte minimum allocation. Export addresses,
the task entry frame, fixed preload flags, USB bridges and imports
passed their checks. No guest run was made for the corrections.

## Open during helper shutdown

The dispatch fixture sent a claim to an ending broker and let the
helper destroy its windows on the first yield. OpenComm then succeeded
with one replacement launch and a new registration. A failed relaunch
returned IE_HARDWARE without taking a USB token or leaving a start
pending. With a broker that stayed in shutdown, the fixture reached
the 2,000 ms limit with an advancing clock and the 4,096-yield limit
with a stopped clock. The fixture failed before the fix and with an
altered copy that launched the helper only before the retry loop.

The linked driver had 47,406 bytes of fixed CODE and 2,502 bytes of
initial DGROUP with a 6,490-byte minimum allocation. Export addresses,
the task entry frame, segment flags, USB bridges, helper callbacks and
imports passed their checks. No guest run was made for this change.

## Failed opens and task transitions

With a stationary BIOS clock and AX-only BUSY replies, both failed
open cleanup and SETQUE stopped after four ring-only RELEASE attempts.
The staging frame was released and only the retired token remained.
A later SETQUE settled that token before installing the queues. With
a clock advance past the deadline, cleanup stopped after the first
BUSY reply. The pre-TAKE watermark case left no token or USER
pointers. A separate case kept the queues installed by a SETQUE
during helper startup and used them on the next open.

The helper granted WM_QUERYENDSESSION, received a false WM_ENDSESSION
and served a wake for the existing USB open. A true WM_ENDSESSION and
the last-task timer each tore down the registration. When shutdown
arrived between CLAIM and SERIAL, the opening driver yielded,
discovered the replacement broker and registered before taking the
port.

The real- and standard-mode fixtures entered suspend with IF clear
and called reactivate from the HOLD transport callback. The nested
entry refused with IF still enabled in the callback and the lease
still pending. The outer call returned with IF clear and the hold
confirmed. A subsequent reactivate renewed the lease and restored
IF clear again. The refusal and rollback fixtures also passed.

The dispatch model passed 19,804 checks, and all 298 altered copies
failed their required assertions. The queue and UART models passed
462 and 229 checks, with 105 and 66 altered copies failing their
required assertions.

The keylog self-test reported added COM1, text-screen and 0E9h writes
inside the trace routine. It also reported the trace writes after
relaxing the allowed reason-code range.

| Binary | CODE bytes, file / minimum | DGROUP bytes, file / minimum |
|---|---:|---:|
| RDCUCOMM.DRV | 47,732 / 47,732 | 2,502 / 6,514 |
| RDCUCSV.EXE | 2,656 / 2,656 | 486 / 544 |
| RDCUCMT.EXE | 22,956 / 22,956 | 7,614 / 7,728 |

The driver exports, task entry frame, segment flags, USB bridges,
helper callback addresses and imports passed their checks. The
helper and probe each reserve an 8,192-byte stack and a 1,024-byte
heap separately from the minimum DGROUP allocation in the table.
No guest was run for these changes.

## Early USB refusal and helper timer failure

The host model installed caller-owned RX and TX queues through SETQUE,
then suspended the driver during helper startup. The open refused
before TAKE and cleared both borrowed pointers. The replacement-queue
case still kept and used the buffers installed during startup.

If SetTimer fails, the helper continues to dispatch service messages
and relies on a true WM_ENDSESSION for shutdown. The host model forced
timer creation to fail, dispatched a USB wake, then delivered a true
WM_ENDSESSION. The helper served the wake, released both windows and
skipped timer cancellation. Each new fixture failed with its original
behavior restored in an altered copy. These were host model readings.

## USB COM1 open after an empty switch

In the single Windows 3.1 standard-mode emulator run
`dosser-comm-m-rdc-cmp-31sm`, RDC.TXT shows USB COM1 opening and
closing with 256/256 and 65535/1 queues. The 1/65535 open returned
IE_DEFAULT. The switch trace reported S 1, s 1, R 1, r 1 with no port
open. The subsequent 16/16 open returned IE_HARDWARE. The trace
records switch completion. That build did not report the open refusal
stage.

The Windows 3.1 standard-mode and Windows 3.0 real-mode dispatch
fixtures passed this queue and switch sequence on the driver code
from 55686970. The real-mode fixture enabled the USB handoff. Both
fixtures observed no lease exchange during the empty switch. Each
then held the open COM1 token on suspend, renewed that token on
reactivate, opened COM2 and closed both ports. An altered copy that
left suspension set after successful reactivation reproduced the
16/16 open refusal in the fixtures. That altered state was injected
and the emulator reading did not show it. The guest cause remains
undetermined.

The open diagnostics from INICOM, SETQUE and the USB open path use the
same bounded 0E9h writer. Each line is `RDCUCOMM switch o <code>`. The
writer accepts fixed codes A through Z and a through z. The trace carries
no port number, queue size or serial data.

| Code | Stage or outcome |
|---|---|
| A | USB open target absent or enhanced-mode USB open refused |
| B | Driver suspended at open admission |
| C | USER replaced the queues while helper startup could yield |
| D | SETQUE found the frame or port busy |
| E | Windows root PSP unavailable |
| G | Helper did not start or could not be reacquired for an open port |
| H | TAKE transport refused or response malformed |
| I | TAKE returned a completed error |
| J | TAKE did not return a valid new token and generation |
| K | TAKE reported unexpected data movement |
| L | TAKE did not report both initial purge gates |
| M | Settings exchange refused with AX-only BUSY |
| N | Settings exchange failed or did not match the token |
| O | The settings reply arrived at or after the open deadline |
| P | The open deadline expired before another settings exchange |
| Q | Windows 3.0 standard mode has no DPMI 0300h transport |
| R | INICOM could not complete a pending RELEASE |
| T | PC UART open returned IE_HARDWARE without a USB refresh |
| U | SETQUE found no USB port record |
| V | SETQUE could not complete a pending RELEASE |
| W | USB open has absent or invalid USER queue spans |
| X | USB open rejected the DCB or receive watermarks |
| Y | USB SETQUE rejected absent or invalid USER queue spans |
| Z | USB SETQUE would leave an open port below its receive watermarks |
| a | USB refresh refused because IF was clear or the PORTS call was refused |
| b | USB refresh unavailable, including an occupied frame at INICOM entry |
| c | RDCB installation was present and out of its SERVING state |
| d | PORTS returned BUSY |
| e | PORTS returned AWAY |
| f | PORTS returned NODEV |
| g | PORTS returned an invalid status or data |
| h | PORTS returned an empty list |
| i | PORTS had no row for the requested COM ID |
| j | USB open frame reservation found IF clear |
| k | USB open frame reservation found the frame busy |
| l | USB open frame reservation found no stage mapping |
| m | USB refresh established a new stage mapping |
| n | A helper broker returned zero to CLAIM during startup |
| o | INICOM returned IE_BADID |

The dispatch model checks the codes against their open stages, including
late or malformed replies, and verifies that a dropped mapping is
recreated and that a retired helper can return zero to CLAIM. The linked
RDCUCOMM.DRV has 48,570 bytes of CODE and 2,422 bytes of initial DGROUP
with a 6,430-byte minimum allocation. RDCUCSV.EXE has 2,652 bytes of CODE and
486 bytes of initial DGROUP with a 544-byte minimum allocation.

In single comparison runs on Windows 3.1 standard mode and Windows 3.0
real mode, the 16/16 target open returned IE_HARDWARE and the trace
ended with o m, o n, o N for that open. The real-mode run also reported
o N on the 256/256 open. The stock Windows 3.1 comparison opened with
16/16. Its initial DCB reported 9600 baud, seven data bits, even parity,
one stop bit and both receive watermarks at 10. The probe's own
baseline DCB is installed only after the target open succeeds.

The dispatch model with that initial DCB and 16/16 queues opened after
an empty suspend and reactivate in both transport modes before the
trace change. It passed 16 as capacity and free space and 10 as both
watermarks. The guest refusal remains undetermined.

The next build follows o N with `RDCUCOMM switch N <code>`.

| Code | Settings refusal |
|---|---|
| 00 | Exchange rejected despite AX indicating success |
| 01-0E | Exchange failed with the indicated RDCU interface status in AX |
| 0F | Interrupt call failed or AX was outside the interface status range |
| 10 | Successful exchange failed the owner or movement checks |
| 20 | Matching reply reported SETTINGS_FAILED for the applied settings publication of this open, in the reply that staged it or on a later poll, including the latched refusal of a hard class open. Followed by D with the settings sent. |

The line `RDCUCOMM switch D <baud/100> <bits><parity><stop> <flow> <modem>`
uses up to five decimal digits for the baud field and two hexadecimal
digits each for the flow and modem flags. The DOS image can also log
`dos: serial: settings refused: step ...` with the result and the
snapshot it was applying. That log is limited to one refusal per second.

The dispatch model checks BADARG with zero reply length, failed
interrupt delivery, a short reply with AX success, a wrong token,
and SETTINGS_FAILED. The settings line is checked on both the staging
reply and a later poll. The DOS serial model checks that a rejected
line setting logs its snapshot and that a repeat refusal within one
second adds no line. Each failed open releases the acquired token.
An altered copy that discards the interface status fails the trace
check. The linked RDCUCOMM.DRV is 52,800 bytes, with 48,726 bytes of
CODE, 2,438 bytes of initial DGROUP and a 6,446-byte minimum DGROUP
allocation. RDCUCSV.EXE is 3,696 bytes, with 2,652 bytes of CODE,
486 bytes of initial DGROUP and a 544-byte minimum DGROUP allocation.
This build awaits a guest reading.

## USB reopen after an owned close (S3)

In single emulator readings on Windows 3.1 standard mode and
Windows 3.0 real mode, the 16/16 OpenComm returned -10 and the trace
showed o N followed by N 20. Both opens followed the close of the
65535/1 session. The 16-byte queues and the initial DCB also opened in
both host models. Static inspection found that the class can still
return BUSY after the DOS close acknowledgement while cancels retire.
The image classified that BUSY as a settings failure, the shell could
carry the gate across TAKE, and COMM could end the open before its own
settings were applied.

The image model held a CDC IN cancellation across the close
acknowledgement. Its first owned reopen got BUSY with clear owner gates.
The retry applied the new snapshot and released the initial gate.
The shell model seeded SETTINGS_FAILED before TAKE and checked that
the first settings reply masked it while the reset was pending.
In both COMM transport modes, the dispatch model ignored a stale
failure before staging and another while the staged count was still
unapplied. The open completed on the matching acknowledgement,
and close released the token. The models also checked that a failure
for the applied settings is reported on either a staging reply or
a later poll.

Each new case failed against the original code. Altered copies restored
the busy classification, the pending reset's gate leak, and the two
premature refusal paths. Each failed its corresponding check.
Before and after the mask change, the current profile's shell had
2,320 bytes free at two ports and 512 bytes at four ports through
the INIT storage boundary. The correction has no guest reading.

## Windows 3.0 real-mode DOS box handoff

The single diagnostic emulator run `dosser-comm-d30rm-switch-1` used
a driver with USB enabled in Windows 3.0 real mode. WINOLDAP called
SuspendOpenCommPorts and ReactivateOpenCommPorts. The 0E9h trace in e9.log was
`S 0`, `s 1`, `R 0`, `r 1`. DBOX.TXT includes held INT 14h answers of
8008h before and after the DOS wait. The peer received only the two
Windows writes, and SWITCH.TXT records the Windows program reading
both replies exactly, before and after the DOS box. The diagnostic run reported
25 of 27 harness checks. The subsequent rerun reported 27 of 27.
These readings cover the accepted hold and renewal. A guest reading
of WINOLDAP after a refused hold is still owed.

## Stock answers on USB and LPT ports

The rig's stock and RDC pairs for Windows 3.0 COM1 (RDC on a USB
serial adapter) and for LPT1 on Windows 3.0 and 3.1 showed RDC answers
that differ from COMM.DRV. Two stock runs of each mode gave the same
rows, apart from the uninitialized LPT DCB of Windows 3.1 standard
mode. The dispatch now gives the stock answers where the device allows
them:

- A COM1 to COM4 or LPT1 to LPT3 record that is not open, closed or
  never opened and on either backend, answers as GetDEB lets the
  stock entries answer: the event block and, from CEVTGET, its word
  with the requested bits cleared, the error word for the
  escapes, flush and break, the immediate slot (0, then 4000h),
  STACOM from the record and 1 from EnableNotification. COM5 to COM9
  stay invalid. An escape on an unknown ID answers 8000h in AX on
  both versions. Retail Windows 3.1 also leaves 0BFFh in DX there,
  which is not copied.
- Windows 3.0 has no escape above RESETDEV and an LPT port none above
  it on either version: functions 8 to 11 return the error word.
- An LPT port gives no event word (a null CEVT, AX zero from CEVTGET),
  keeps no event mask, posts no WM_COMMNOTIFY (no CN_TRANSMIT, no
  CN_EVENT, as the stock driver has no printer events), answers break
  with the error word, reads both STACOM queues empty
  and sends a CTX byte behind the queued bytes. A CTX byte answers
  4000h when the printer reports an error in the foreground turn
  before the call returns, as `$SNDIMM` maps DoLPT's error, though
  the byte stays queued.
- A USB port checks the DCB by the Windows version's rules (2 to 19200
  and no CBR index on Windows 3.0) and no longer checks XonLim or
  XoffLim against the USER queue at open, SETCOM or SETQUE. The
  settings failure gate is honoured only after the control's own
  snapshot completes, so a valid setting after a refused one applies.
- USB output the device does not take is queued in USER's buffer, a
  refused immediate byte waits in the slot, a second immediate byte
  answers 4000h before any transfer while the slot is occupied, as
  `$SNDIMM` tests the slot on entry, and nothing is offered
  while an XOFF holds the output. cbOutQue leaves out the immediate
  byte, a TX flush keeps it, and SETXON clears a received XOFF's hold
  with the manual one and offers what the hold kept.
  Without input flow control every byte the device holds is taken and
  the excess over the USER queue latches CE_RXOVER.

| Host fixture | Checks | Failures | Altered copies rejected |
|---|---:|---:|---:|
| Dispatch | 24585 | 0 | 332 |
| Printer | 19419 | 0 | 57 |
| Queues | 462 | 0 | not changed |

The fixtures pin each answer above. Earlier assertions that pinned the
replaced RDC answers were changed: the 1/1 and 1/65535 USB opens, the
watermark refusals at open, SETCOM and SETQUE, the escapes 8 to 11 of
a Windows 3.0 port and of an LPT port, an invalid Windows 3.1 escape,
the closed status with a COMSTAT, notification on a closed port, a
refused immediate byte, the TX flush of the immediate byte, the USB
write and sndcom answers for bytes the device does not take, and the
LPT queue counts and immediate order. One printer alteration was
dropped: no entry can now place an LPT byte in the immediate slot.

The rebuilt driver keeps 22 export addresses, the fixed preloaded
segments, nine imports and no C runtime module. Segment table lengths
and minimum allocations, in bytes:

| Segment | Before | After | Minimum before | Minimum after |
|---|---:|---:|---:|---:|
| CODE | 49278 | 49682 (+404) | 49278 | 49682 (+404) |
| DGROUP | 2452 | 2452 | 6470 | 6470 |

RDCUCSV.EXE is unchanged. A guest reading of the stock comparison
with the rebuilt driver is owed.

### Entry checks the stock driver makes first

- CTX on a USB port tests the immediate slot before any transfer:
  while a byte waits there a second one answers 4000h with nothing
  offered, even where the transfer would have freed the slot.
- CEVTGET on a COM port that is not open reads the event word CEVT
  gave there and clears the requested bits, on a UART and a USB
  record alike, as `$EVTGET` reads the DEB's word with no open check.
- CTX on an LPT port answers 4000h when the foreground printer turn
  latches an error before the call returns. An error latched by an
  earlier call does not refuse a byte that prints. A close whose
  printer reports an error at every poll still waits between polls.

The host runs, Open Watcom 2 `wcl386 -bt=nt` on the Windows host:

| Host fixture | Checks | Failures | Altered copies rejected |
|---|---:|---:|---:|
| Dispatch | 24589 | 0 | 337 |
| Printer | 19949 | 0 | 62 |

The changed assertions are the closed-port CEVTGET reads, which
pinned zero, and the USB immediate sequence, whose busy byte no
longer starts a transfer. The held-output fixture now checks that no
transfer offers the held immediate byte, since the busy CTX no longer
reaches one. `rdcucomd.c` compiles with the driver's large-model flags
and warnings as errors. No guest was run for these changes.
