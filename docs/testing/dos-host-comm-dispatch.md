# The communications driver's portable dispatch

Host readings for design record 0016, sections 5.2 to 5.6 and 13.3,
step 7e part 1 (roadmap task 14.9). The model builds the portable
dispatch with the real queue and UART sources. It provides BIOS and
INI answers, register-model UARTs, a modeled PIC and vector table, a
BIOS clock and a notification callback. The PIC model delivers OUT2 edges
through the installed slots, including delivery with no UART IIR source.

## UART probe and vector installation

With OUT2 set and IER clear on an initially unmasked line, clearing
OUT2 latches an IRQ. The model observes the PIC mask and delivery target
when IF is restored. At the first restoration after the probe, the
line is still masked and the edge is pending. At the first restoration
after vector installation, the line is unmasked and the idle edge
reaches the installed vector. IRQ 4 has a prior handler and IRQ 10
has an absent one. The slave case also checks restoration of the
unmasked bit after vector rejection and restoration of the bit and
absent vector on close.

The masking fix closes the absent-handler case on a successful open.
The installed entry handles a latched edge and sends its specific EOI
when the saved vector segment is zero. On an originally unmasked line
with a prior handler, the entry chains with the PIC in-service bits
intact, as it does for any delivery on that line. The interrupt-entry
model checks chaining after a masked probe install on master IRQ 4
and slave IRQ 10, including a second port on IRQ 4, and checks EOI
ownership with an absent vector. A prior handler that does not
acknowledge every interrupt it receives remains subject to the open
maintainers' question of whether to trust or refuse the prior handler
(design record 0016, section 13.3.1). The altered dispatch copies that
restore the PIC mask before vector installation or release it after
the first IF restore following installation fail the corresponding
window assertions.

| Check | Result |
|---|---|
| Dispatch with WSL GCC | 637 checks, 0 failures. All 149 altered copies compiled and failed a model assertion. |
| UART with WSL GCC | 229 checks, 0 failures. All 66 altered copies compiled and failed a model assertion. |
| Interrupt entry with WSL NASM 3.01 and Python | 6,529 checks, 0 failures. All 56 altered copies were refused. |
| Earlier Win16 driver build with Open Watcom 2 and NASM | The communications-driver commands from `scripts/build.sh` verified 21 export addresses and fixed, preloaded segments, refused one redirected ordinal, found nine imports within the list, and found no C runtime library in the map. |

## Dispatch coverage

| Surface | What the model exercises |
|---|---|
| Open and configuration | Initialization errors, assigned USB and LPT IDs, queue replacement, DCB validation before hook install, DCB readback on open and closed UARTs, discovery, FIFO policy, and host acceptance and refusal of an unmasked IRQ on the master and slave PICs. Refusal on an unmasked line happens before any OUT2 edge. On masked IRQ 10, the probe precedes the host decision. Acceptance is checked once. The line remains masked through vector installation and takes its saved mask bit back on refusal. With OUT2 set, an enabled IER blocks the open before probing and vector installation. With IER disabled, the open proceeds and the probe restores the original MCR after dropping OUT2 while the PIC line is masked. |
| Data, status and events | Byte enqueue outcome with an older error pending, block counts, second-UART IRQ delivery between chunks, and a same-UART parity error latched during a block read, status, immediate output, both flushes, extended functions, break, pending events across mask changes, the live MSR at byte 35, deferred notifications and lost-transmit-interrupt recovery. A busy enqueue and a last-byte read preserve queued causes across trigger rearming. A task call combines old and new causes into one message, including when the same cause is raised again during the call. A second task call sees no duplicate, and a rearmed receive trigger delivers one new message. Same-port IRQs raise transmit and receive causes between block chunks. Each block call preserves its cause through trigger rearming in the next chunk and posts it once. |
| IRQs, close and modes | IRQ 3 and 4 sharing, OUT2 delivery before vector handoff with and without peer work, close-time RX discard with XON/XOFF, TX FIFO and shifter drain at suspend, a shared TX drain and IRQ handoff deadline, hardware and modem time-outs, a finite CTS time-out with frozen SYSTEM time, clock wrap and BIOS midnight rollover, a backward BIOS tick correction during an active CTS hold, DOSX path selection, and rollback removal retried on a failed retake or repeated suspend. Host refusal on reactivation keeps the UART suspended and restores DOS IER. A suspend retry drains and detaches a live UART while reacquisition of the detached UART remains blocked. Close renews the IRQ deadline when the final queued byte and the shifter drain in the same interrupt window, and waits for an OUT2 edge delivered in the second window. A rejected handoff preserves unread RX and its pending receive cause. Rollback raises OUT2 with DTR and RTS still low and IER still disabled. The saved software throttle survives SetCommState clearing fInX and changing both flow characters. When CTS holds the close-generated XON, CTS recovery sends nothing until the read reaches XonLim. When close sends XON, rollback sends the original XOFF again, and a read to XonLim sends the original XON. When CTS holds the original XOFF in the queue before close, CTS recovery after the rejected close sends the original XOFF even after the DCB changes its character. A successful retry drains the owed XON through the shifter before dropping OUT2, then discards unread RX and its pending cause. |
| Altered copies | Each alteration matches one source span in dispatch, the queue or the UART. The fresh executable must exit with assertion failure. Deferring the host check until after probing or reading the master PIC mask for IRQ 10 must fail the corresponding no-edge assertion. Skipping the host check on reactivation must fail the reactivation refusal assertion. The close rollback copies leave an unsent XON queued, lose a still-queued XOFF, resend XOFF from the changed DCB, restore OUT2 with the drain's MCR, or restore OUT2 with stale DTR. Each must fail its corresponding assertion. The stale-DCB and first-shared-close copies, and the rollback retry, partial suspend, block read error, deadline, notification, early RX flush, BIOS rollover, receive-flow release and restoration, and lost clock rebase copies must fail their corresponding assertions. |

## Windows 3.0 COMM parity checks

The dispatch model checks Windows 3.0 open and live DCB changes, an idle
standard-mode retake, a retake with receive-queue overflow pending, and a
UART line-status overrun after retake. On an open 3.0 UART, escapes 8
through 11 return the current error word without clearing it. The model
checks both a zero and a pending error word and each Windows 3.1
query result.

After closing a UART, the model checks that CEVT returns the same
resident event address with the event word at close and the last modem
status read. It uses 30h and B0h modem statuses and checks that SETQUE
preserves the event word and modem status until reopen. If a byte is
queued while the transmit register is busy and CEVTGET clears the word
before TRMCOM, the close drain leaves TXEMPTY (0004h) in the resident
event block. On a closed UART, CEVTGET returns zero. Escapes return
zero on a closed UART except for Windows 3.1
functions 8 through 11, which still return 82h, 3 and IRQ:base (for both
10 and 11). On Windows 3.1 the model checks these queries, escapes 0
through 7, 12 and -1, both flushes, set-break, clear-break, CEVT, null
STACOM, and the first and second CTX results on ID 1 and alias 101h.
Flushes, break and status-only reads return zero. The immediate
slot stays occupied across flushes while closed. The model checks that
expired IDs do no port I/O and that reopening clears the immediate
slot and event word and reads the modem status again. Wide IDs select
the port by their low byte on the tested entry points, including after
reopen. Invalid byte IDs and negative Win16 IDs such as FF00h and
8000h still fail where applicable. LPT and USB-mapped IDs stay on
their own paths after a UART close. The altered copies that set the
closed flag before the TRMCOM snapshot and bypass the Windows 3.1
clear-break shortcut each fail the corresponding assertion.

| Check | Result |
|---|---|
| Open Watcom 2 on Windows | 633 dispatch checks, 0 failures. All 147 altered copies compiled and failed a model assertion. |
| Queue and UART regressions with WSL GCC | 461 queue checks and 229 UART checks, 0 failures. All 104 queue and 66 UART altered copies compiled and failed a model assertion. |
| ISR and INT 14h regressions with NASM 3.02 and Python on Windows | 6,407 ISR checks and 16,702 INT 14h checks, 0 failures. All 55 ISR and 11 INT 14h altered copies were refused. |
| Comparer self-test | 93 capture checks, 138 DCB mutations, and exact-row allowance checks for register residue, both INICOM differences and the conditional TRMCOM. Changed results on the same calls still fail. |
| Win16 driver rebuild | 21 export addresses and fixed, preloaded segments verified, one redirected ordinal refused, nine imports within the list, and no C runtime library in the map. |
| Text check | 929 ASCII/CRLF files and 31 self-test cases. |

The saved r13 Windows 3.0 standard-mode COM1 captures compare stock
COMM.DRV with the RDC driver from before these fixes. Replaying
STOCK.TXT against RDC.TXT reports 157 allowed and 92 unexpected
differences out of 249, plus four unmeasured cases. The replay uses
84 allowances for missing optional exports and their follow-on calls,
70 for register residue, two for initialization without SETQUE and
one for repeated INICOM. The 92 unexpected rows comprise 35 earlier
parity differences (28 baud, two stop-bit, one reactivation and four
open-port escape rows), 28 D3 rows for the expired COM1 ID and 29 D4
rows for its ID 256 alias. Once the 35 earlier parity differences are
accounted for by the fixes, only the D3 and D4 stale-ID differences
remain in the saved capture. Those rows still show the pre-fix RDC
behavior.

The allow-list has 171 exact pairs. Of these, 158 cover missing optional
exports and their follow-on calls (84) and register residue on the
open-port and invalid-ID paths (74). The four new open-port escape
pairs cover functions 8 through 11 when the corrected RDC driver
returns zero and stock leaves 03F8h in DX. The saved RDC driver returns
the Windows 3.1 query values on those rows. The other 13 pairs cover
the three initialization differences and ten closed-port escape
residue pairs. The latter cover functions 2 through 6 for both the
expired COM1 ID and its ID 256 alias when RDC returns zero and stock
returns AX zero with DX of 5 or 4.

The rebuilt driver and the rig's peer byte comparison await a new
guest reading. The rig self-check verifies removal of four successful
RDC notification writes spelling TTTT at the receive prompt's peer
offset. It rejects a changed common byte, TTXT at the mark, a failed
RDC delivery write, and different delivery writes from stock. Each
of the three altered comparisons for the delivery bytes and captures
fails the self-check. The Windows 3.0 standard-mode comparison dry
run passed input validation.

## Earlier checks

| Check | Result |
|---|---|
| Open Watcom 2 Linux host build before the closed-port query and event changes | 556 dispatch checks, 461 queue checks and 229 UART checks, 0 failures. All 135 dispatch, 104 queue and 66 UART altered copies compiled and failed a model assertion. |
| WSL GCC with `-m32 -std=c89 -pedantic -Wall -Wextra -Werror` | 436 dispatch checks, 0 failures. All 122 altered copies compiled and failed an assertion. |
| Open Watcom 2 `wcl386 -bt=linux -l=linux -wx -we` | 436 dispatch checks, 0 failures. All 122 altered copies compiled and failed an assertion with the build script's altered-copy flags. |
| Open Watcom 2 `wcl386 -bt=nt -l=nt -wx -we` | The cross-built NT executable ran on the Windows host with 436 checks and 0 failures. |
| Open Watcom 2 `wcc -bt=windows -zu -s -zl -ox -wx -we` with `-ms` and `-ml` | Both models compile dispatch, queue and UART objects. The dispatch listings have no C runtime calls or stack addresses passed to callbacks or queue helpers. |
| Queue and UART models and their altered copies (WSL GCC) | 456 queue checks and 208 UART checks passed. All 100 queue and 63 UART altered copies compiled and failed an assertion. |
| ISR regression | 6,407 checks passed and all 55 altered copies were refused. |
| Text and shared-list checks | 929 ASCII/CRLF files, 32 standalone text self-test cases, 79 ticked tasks with agreeing summaries, and 0 list lint findings. |

The CTS hold test passes BIOS counts 1001, 1000, 1001 and 1002
through the same clock update as the Windows driver. The correction
adds zero milliseconds, then the two forward ticks add 55 ms each.

From the repository root in WSL, with `work` set to an existing
writable directory:

```sh
gcc -m32 -std=c89 -pedantic -Wall -Wextra -Werror -Isrc/comm \
    tests/dos-host/comdmodel.c -o "$work/comdmodel"
"$work/comdmodel"
python3 -B tests/dos-host/comdalter.py --src src/comm/rdcucomd.c \
    --work "$work/alter" -- gcc -m32 -std=c89 -pedantic -Wall -Wextra \
    -Werror '-I{inc}' "-I$PWD/src/comm" "$PWD/tests/dos-host/comdmodel.c" \
    -o '{exe}'
```

The `wdis -e` listing of the large model shows the INI keys in
resident data, and the setting output, DCB, COMSTAT, receive-byte and
receive-flow snapshot addresses based on the resident dispatch record. BP-relative LEA
instructions only restore SP. The task-side code therefore does not
assume SS equals DS.

The Windows entry, library link and import list are part 2. The model
does not exercise DOSX or USER, and no guest was run for this step.

## S3a discovery and open

The current dispatch model has 2,629 passing checks and rejects
161 altered copies under the Linux Open Watcom 2 host recipe. The
PORTS row-bound alteration trips the protected page in the parser
and fails the isolated count assertion. With valid USER queues the
model compares UART open for a validated empty list against USB
precedence for an assigned empty slot and after AX-only BUSY.
The [Windows glue record](comm-windows-glue.md#usb-staging-discovery-s3a)
holds the transport fixtures and the linked Win16 checks.

## S3b USB dispatch

The dispatch fixture passed 4,383 checks. All 169 altered copies
compiled and failed an assertion. The S3b alterations each failed
their named check for a missing release, premature open, absent
deadline, missing root PSP, count wrap, AX-only BUSY, held exclusion
or incorrect DCB mapping. The
[Windows glue record](comm-windows-glue.md#usb-open-and-release-s3b)
gives the direct and simulated call readings and link sizes.

## S3c USB transfer and status

| Host fixture | Checks | Failures | Altered copies rejected |
|---|---:|---:|---:|
| Dispatch | 8400 | 0 | 220 |
| Queues | 462 | 0 | 105 |
| Printer | 11291 | 0 | 26 |
| UART | 229 | 0 | 66 |

The added altered copies failed their named assertions for replaying
an accepted prefix, changing counts before the DOS call consumed the
bytes, losing an unaccepted immediate byte, dropping attributed RX
status, latching a cleared line error again, accepting counts from a
foreign serial or wrong generation, omitting either movement bound,
keeping the session live after an ambiguous reply, zeroing or not
latching the initialization channel baseline, abandoning or
resubmitting an accepted purge, hiding an accepted purge behind a
settings failure, filtering USB line parity through the DCB, keeping
a zero parity substitute under fNull, accepting the other purge
channel in either direction, and leaving USER TX queued after ABSENT.
A queue altered copy wraps the TX index at word width. The queue and UART fixtures
and their altered copies also passed their expected checks. The
[Windows glue record](comm-windows-glue.md#usb-transfer-and-status-s3c)
gives the staging and link readings.


## S3d task turns

The real- and standard-mode host cases schedule a fake SYSTEM clock
and a separate helper queue. They inject the callback before exclusion,
with the staging reservation held and the lock released, during XFER,
and after release. Each injection leaves the exchange to task context.
Delayed wakes coalesce. A failed wake is retried on the next callback.
A failed application post retains the event or threshold causes for
that registration. Receive delivery rearms after draining the queue.
The transmit threshold includes bytes held in the resident ring and in
flight. The Windows 3.0 case checks the event word with no notification
window.

Two open ports share the endpoint and receive one bounded turn each,
starting at the next port in the rotation. The second port continues
after first-opener exit. Replacing a queue removes its bit from the
delayed wake. A cleanup-only turn attempts release with no USER queue
pointers, and a blocked release waits for another tick. The transient
module reference spans a service call and defers unload until return.
Reused module and window handles with a fresh serial reject a stale
wake in both the helper and driver and reject a stale stop in the
helper.

| Host fixture | Checks passed | Altered copies refused |
|---|---:|---:|
| COMM dispatch | 9,427 | 230 |
| Queues | 462 | 105 |
| Printer | 11,291 | 26 |
| UART | 229 | 66 |

The helper's actual Windows scheduling and the idle-stream release
gate are guest readings.

## Close admission and printer startup

The USB close clock reached the call-reserve window with a USER byte
still queued. No further transfer or status call started before
RELEASE. A helper loss after the broker answered CHECK forced a fresh
claim. Two LPT opens interleaved when the first yielded after the claim.
Both opened on one registration. The registration also stayed live
across the last USB close during a printer open.

A mixed task run gave each eligible USB port a turn in rotating order.
It drained the ready printer's queue in one batch and left the busy
printer's bytes queued. The helper yielded after four messages before
the fifth wake drained both USB queues and the second printer. A
nested stale wake left the enclosing module reference alive.

The host dispatch run passed 17,068 checks. All 278 altered copies
failed their required checks. The close-reserve, live-probe and
early printer-reservation alterations each failed their named case.

The USB close fixtures start before the 32-bit millisecond counter
wraps. With output still queued after the first transfer, close uses
the remaining time for RELEASE. A refused RELEASE retries just before
the reserve boundary and stops at the boundary. The exchange script
checks the call counts and RELEASE order on both sides of that limit.

With three ready printers and one open USB port, the first wake and
its two continuations each took 110 ms on the model clock and serviced
USB. Each wake drained one printer's two bytes. Restarting the budget
for each printer failed the shared time limit assertion.

A second fixture set CtsTimeout to 50 ms on all three ready printers.
The USB phase and LPT1's write each advanced the clock by one BIOS
tick. All three printers wrote on the same wake with CE_PTO clear.
An altered copy that started each readiness timeout at the shared
printer phase reported CE_PTO on the later printers. Starting the
shared budget before USB service deferred their writes.

The dispatch model passed 18,169 checks. All 282 altered copies failed
their required assertions.
