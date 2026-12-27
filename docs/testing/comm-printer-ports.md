# The communications driver's printer ports

Host readings for design record 0016, sections 5.2 to 5.4 and step 7c
of section 14.6 (roadmap tasks 14.9 and 14.9-R), with Open Watcom 2
and NASM on the Windows build host. The first tables record the
original single-byte service. The bounded-batch readings follow below.

| Item | Host observation |
|---|---|
| Before the backend | The first printer fixture revision compiled with exit 0 against the unchanged refusal row. It ran 22 checks and exited 1 with 14 assertion failures. LPT queue registration and opens failed, including the expected missing-queues answer. |
| Before the fixes | The first fix-round printer fixture built with exit 0 against the original step 7c backend and ran 9,914 checks with 26 failures, exit 1. It saw BIOS calls with IF clear, stale writes and opens after suspend or shutdown, writes after all three tested expiry limits, and no retry after the failed post. The unchanged enhanced-mode guard passed with valid seeded queues. Removing the guard makes both public refusal assertions fail. |
| BIOS status | The fake checks AH, AL and DX on the live dispatch paths for IDs 80h to 82h. It supplies ready, busy, unselected, paper out, I/O error and timeout separately and in combination, plus acknowledge and the unused status bits. It distinguishes a failed DPMI transport at open from a BIOS status describing an offline printer. RESETDEV calls AH=01h once. Functions 8 to 11 return the error word without a BIOS call, as the stock `$EXTCOM` serves only RESETDEV on an LPT port. |
| Transmit and close | Foreground enqueue and each scheduled task turn issue up to one write per port, after a status poll. A busy or faulted poll retains the prefix. A timed-out write drops the attempted byte, reports CE_PTO and makes the drain report an unsent byte. A write reporting only I/O error retains the byte. Close checks finite and two-second limits at both ends of the modeled BIOS tick phase, a sub-tick budget, late polls and an admitted write returning late. The simulated elapsed time advances on IRQ windows or in BIOS callbacks. Reads only sample the clock. IF-clear close releases both queues and reports unsent data. Flush, immediate-byte flush and reopen check queue disposition. |
| Context | The fake lock checks the BIOS seam is entered unlocked. A BIOS callback attempting same-port flush or close sees the reservation. Suspend retires the reservation across reactivation, and shutdown also clears the queue instance. The open, status and write callbacks exercise both transitions. If suspend interrupts an admitted write, the pinned instance drops the attempted byte and reports CE_PTO. A window registered for an LPT port gets no WM_COMMNOTIFY, as with the stock driver. The simulated SYSTEM callback reaches no BIOS call. The task-side model calls the printer turn separately. It verifies isolated queues across LPT1 to LPT3 and preserves the USB refusal and enhanced-mode LPT refusal. The separate dispatch and UART models cover other port behavior. |
| Altered copies | All 20 printer copies failed their named assertions. The extra-write copies reach a second ready poll and the second write for the same port before the dedicated count assertion fails. The UART queue alteration balances exclusion and delivers a receive IRQ just before replacement, so the byte lands in the old queue and the queue-specific assertion fails. |
| Win16 build | The existing COMM steps compiled and linked RDCUCOMM.DRV and RDCUCMT.EXE. The driver has nine imports within its list, the comparison program has 44, and the driver map has no C runtime library module. The COMM export check verified 21 addresses and the fixed, preloaded segments. |

## Commands and results

Host models were built from the repository root's sources, with object
files and executables in a scratch directory. In the table, `MODEL` is
one of the four names listed and `COMM` stands for `src/comm`.

| Command | Exit and reading |
|---|---|
| `wcl386 -q -bt=nt -l=nt -wx -we -ICOMM -fe=MODEL.exe tests/dos-host/MODEL.c` | 0 each for comqmodel, comumodel, comdmodel and complmodel. The pre-backend complmodel also compiled with exit 0. |
| `comqmodel.exe`, `comumodel.exe`, `comdmodel.exe`, `complmodel.exe` | 0 each, with 461, 229, 638 and 9,645 checks respectively. |
| `complred.exe` and `complmodel-red.exe` | 1 each, with 14 pre-backend failures and 26 failures before the review fixes. |
| `python -B tests/dos-host/SUITE.py --jobs N --src COMM/SOURCE.c --work WORK -- wcl386 -q -bt=nt -l=nt -w0 -I{inc} -ICOMM -fo={inc}/ -fe={exe} tests/dos-host/MODEL.c` | 0 each for comqalter, comualter, comdalter and complalter, with 104, 66, 149 and 20 altered copies respectively. The source names are rdcucomq, rdcucomu and rdcucomd (for both dispatch and printer). |
| `python -B tests/arith/comisrtest.py --nasm NASM --work WORK` | 0, with 6,529 checks and 56 altered copies refused. |
| `python -B tests/dos-host/commcmp.py --self-test` | 0, with 93 capture checks and 138 DCB mutations. |
| `wcc`, `nasm -f obj`, `wlink` with the existing COMM build options | 0 each for rdcucomm, rdcucomd, rdcucomq, rdcucomu, rdcucmt, the existing rdcucoml, rdcucomi and rdcuar16 objects, and both links. |
| `python -B tests/dos-host/commexp.py RDCUCOMM.DRV --map rdcucomm.map` | 0. |
| `python -B scripts/check-imports.py --self-test --work WORK RDCUCOMM.DRV` and `python -B scripts/check-imports.py RDCUCOMM.DRV RDCUCMT.EXE` | 0 each. |
| `rg -i 'clib[0-9a-z]*\.lib' rdcucomm.map` | 1, no match. |
| `python -I -B scripts/check-text.py`, `git diff --check`, `bash.exe --noprofile --norc -n scripts/build.sh`, PowerShell `Parser.ParseFile` on `scripts/build.ps1` | 0 each. |
| `python -I -B scripts/check-lists.py --check`, then `--lint` | 0 and 0 at the final reviewed revision. The checker found 84 ticked tasks with consistent summaries and lint found no findings. |
| `python -I -B scripts/arrival/arrival.py self-test --core CORE` and `check --core CORE` | 0 each. The check found zero differences in the candidates and 106 provenance rows. Two original WINUSB 1.2 source hashes require a separate checkout and were not read. |
| `python -I -B scripts/arrival/dosranges.py --self-test --core CORE` and `check --core CORE --map scripts/arrival/tree-ranges.json --source-repo WINDOWS` | 0 each. No differences in the three USB Tree destinations. |
| `python -I -B scripts/arrival/dosranges.py check --core CORE --map scripts/arrival/MAP-ranges.json --source-dir CANDIDATE` | 1 each for sound, mix and camprog. The archived candidate lacks winbeep.c, winmix.c and wincam.c. These checks need the complete WINUSB 1.4-pre snapshot. |
| `python -I -B printer-suite-check.py` | 0. The scratch check confirmed the printer test and altered copies appear in both builds, the test list and the suite coverage list, in build-run-alter order. |

## Close admission at the host handoff

- Before the deadline fix, the printer model built with exit 0 and ran
  9,867 checks with eight failures, exit 1. In each mode the fixture
  advanced wall time by 130 ms on the queue unlock of a turn with a
  100 ms close budget. The status case started a late AH=02h. The write
  case started a late AH=00h, consumed the byte and reported a successful
  close. A separate fixture admits a write in time and lets it return late.
- The revised model ran 9,977 checks, exit 0. Both unlock fixtures
  refused the corresponding BIOS entry and close preserved CE_PTO.
  The model refused all 24 altered copies. The single busy-poll
  alteration attempted a scripted write for the same port and byte.
  It failed both the zero-write count and queue-preservation assertions.
  The open, reset, foreground output and close IF-clear alterations
  each failed their own assertion. The close alteration detected
  entry to the drain loop even with the per-turn BIOS guard in place.
- The reservation fixtures compiled with exit 0 against the backend
  before the masked reservation check. The printer model ran 10,300
  checks and exited 1 with eight failures. Standard-mode suspend and
  reactivation on the queue unlock allowed a retired status poll and
  a retired write. The foreground write consumed the queued byte and
  latched CE_PTO. A write also entered BIOS during close with a 220 ms
  budget and time still available. The corrected model skips those
  entries. The foreground fixtures check that the prefix survives and
  a fresh reservation sends it. The separate admitted-write callback
  still checks retirement after BIOS entry.
- With an ordinary Q queued against busy, a ready poll lets the
  immediate I go first, followed by Q on the next turn. The fixture
  checks the BIOS arguments and both queue transitions. Before the
  reservation fix, the isolated immediate-byte fixture passed with
  the original selection (exit 0) and failed when only byte selection
  preferred ordinary data (exit 1, one BIOS argument failure).
  The final printer model passed 11,296 checks, and all 25 altered
  copies failed the required assertions.
- The Win16 COMM driver and comparison program rebuilt with exit 0.
  The export, segment and import checks passed. Disassembly showed
  STI immediately followed by INT 17h in real mode and INT 31h in
  standard mode. The standard-mode observation reaches the DPMI
  invocation. Time inside DPMI before the real-mode handler runs
  belongs to the outstanding guest timing readings.
- The list self-test failed with exit 1 before the checker recognized
  14.4-F, and the restored roadmap reproduced the duplicate 14.4
  report with the old parser. The updated list check, lint and
  61-case self-test each exited 0.

## Design points and readings owed

- Section 14.6 leaves the DCB field and zero-timeout meaning unspecified.
  The host implementation takes `CtsTimeout` in milliseconds as the
  close transmit budget, with both zero and FFFFh subject to the
  two-second cap. The phase of the BIOS tick is unknown, so admission
  reserves one tick of the budget. A budget below 55 ms allows no
  close-time BIOS attempt. With IF clear, open and reset return
  immediately, output may queue without a BIOS attempt, and close
  discards remaining data and reports it. The stock driver's answers
  are owed.
- Printer open accepts a valid but faulted BIOS status and latches its
  errors so the caller can inspect status and recover. Dispatch
  distinguishes a transport failure and refuses that open. A failed
  non-timeout write retains the byte. Close uses the existing drain
  failure result and preserves CE_PTO for STACOM. These answers are owed
  in the stock comparison.
- The section describes extending the dispatch model. A separate
  printer model keeps the BIOS script and clock alongside the existing
  dispatch, queue and UART suites.
- Step 7c merges with step 7d. The task-side service helper of
  section 14.5 runs the printer turn. The Win16 SYSTEM callback posts
  the wake and handles notification delivery.
- The [timing probes](comm-timing-probes.md) measured direct and
  reflected calls. The integrated driver's real- and standard-mode
  readings are owed for busy, timeout, a chained hook and an admitted
  call returning after the drain deadline. Stock answers and parallel
  byte comparisons, Print Manager and LPT1.DOS, and redirector behavior
  are also owed.
- The stock and RDC captures of the LPT1 comparison on the emulated
  printer agree but for the allowed differences in Windows 3.0 real and
  standard mode and 3.1 standard mode
  ([the guest matrix](comm-test-program.md#the-guest-matrix-with-a-usb-serial-port)).
  Those runs did not exercise a busy or stopped printer, so none of the
  readings above that need one is made.

## Common task service S3f

In both call modes a delayed wake skips a port queued after the
snapshot. In the original common-entry reading, a status and write
pair ran for each selected port at most once. A replacement during an earlier port's BIOS callback
retires the later port's bit before it reserves the replacement
queue. The next wake services the replacement.

The chain returns a write timeout. STACOM reports CE_PTO and the
attempted byte leaves the queue. RESETDEV invokes AH=01h and the
next wake sends the next byte. In real and standard mode, a suspend
and reactivation between a ready poll and BIOS write admission
preserves the queued byte for the next turn. An admitted write
retired by the same cycle consumes the attempted byte once,
reports CE_PTO and makes close report unsent output.
A close can drain during a pending wake and invalidate that wake
without a second write. With a 100 ms close budget, advancing time
on the status-to-write unlock refuses BIOS entry. The separate
late-return case admits the first write and refuses the next.
The SYSTEM callback reaches no BIOS entry in either mode. These
fixtures also retried failed WM_COMMNOTIFY event and transmit posts
for a printer. Printer notifications were later removed (see
[No printer notifications](#no-printer-notifications)). The common
entry has
a second ready poll and write reply available, and the fixture
counts BIOS polls and AH=00h writes separately.

The step 7c fixtures still run against the same BIOS admission seam.
The first common-entry fixtures ran 13,316 checks and reported 12
failures before integration, including stale port selection and
early notification delivery. The integrated printer fixture passed
14,427 checks. Each of 30 altered copies failed its required checks.

## Bounded printer batches

The task-side fixtures drain a ready queue with one readiness poll and
consecutive AH=00h calls. Separate cases stop on busy, timeout and I/O
error. A busy status after a successful handshake stops further writes
for the turn. A write timeout drops the ambiguous byte and reports
CE_PTO. The next write after RESETDEV sends the following byte. Close
reports the lost output. The I/O error leaves the refused byte queued.

A 260-byte queue stops after 256 attempts. In both modes a second
fixture crosses BIOS midnight during the first write and advances one
more tick during the second. The third byte waits for a wake already
queued when the task returns. The one- and three-tick limits both fail
the assertion for the first turn.

A 50 ms DCB admits a ready poll and write in the same tick. A BIOS
timeout reports CE_PTO. A ready poll returning after one tick with a
50 ms timeout refuses the write, latches CE_PTO and leaves the byte
queued. With ready printers at 50, 100 and 109 ms, the first write
crosses a tick boundary. At the shared turn limit, CE_PTO stays clear,
a continuation wake is queued, and its turn writes the next byte.
Another 50 ms case crosses one tick during each of two successful
writes, exercising the readiness clock restart after the first byte.

WriteComm adds a printer to an already-posted USB wake without posting
another message. Output queued during a running turn requests a
continuation without waiting for SYSTEM. A clock jump on unlock denies
a second write at the shared deadline after progress, and the
continuation takes its byte without reporting CE_PTO. The close cases
cover expiry on unlock, late return and retirement without duplicate
output. The mixed-port dispatch reaches its yield after four messages
with USB and LPT output queued, then services both after yielding.

With three ready printers set to 50 ms, USB service crossed one BIOS
tick and LPT1's accepted write crossed another. All three printed on
the same wake with CE_PTO clear. Each printer starts its readiness
timeout at its own ready poll. The shared two-tick budget starts
after USB service, at the start of the printer phase.

The printer host run passed 18,509 checks. All 42 altered copies
failed their named checks, including the old timeout branch for
productive short batches, the one-byte turn, the stop conditions,
omitted admission deadline and missing task wakes.

## Refused opens and transmit queue boundaries

The printer model installed a caller transmit buffer with no receive
buffer, then separately refused the open at helper startup and on
the BIOS status call. Each refusal detached the caller buffer. A
reopen without SETQUE took the resident transmit ring. A SETQUE
during helper startup survived the refused open, and a second open
on a live port left its queue attached.

An explicit transmit queue ending at offset FFFFh was accepted.
Increasing its size by one byte was refused and left the accepted
queue intact. The host run passed 19,165 checks. All 48 altered
copies failed their named assertions, including copies that kept a
failed attempt's queue, detached the replacement, or accepted a
queue crossing the segment boundary.

## No printer notifications

The stock driver has no printer events, so RDC's LPT ports post no
WM_COMMNOTIFY either. A window registered with EnableCommNotification
(which still answers 1) gets no CN_TRANSMIT as the printer queue
drains below the transmit trigger and no CN_EVENT on a printer
error, on the task service's timer and on the printer turn without
it. SetCommEventMask keeps no mask for an LPT port and
GetCommEventMask answers 0. The printer still prints and latches
CE_PTO. The printer host run passed 18,927 checks. All 57 altered
copies failed their named assertions, including a copy that posts
from the timer for LPT ports, one that posts from the printer turn
and one that keeps the printer's event mask.
