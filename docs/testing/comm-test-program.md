# Windows 3.x COMM comparison program

Design record 0016, sections 5.7 and 13.3, step 7f (task 14.9).

## Host checks

Open Watcom 2 compiled and linked `RDCUCMT.EXE` on Windows and in WSL
using the Win16 large model and the repository's Windows link recipe.
The NE header expects Windows 3.0. Both builds accepted 44 distinct
imports. The combined probe and driver import self-test passed all 20
cases on Windows. The probe's 17 KERNEL imports match names and ordinals
in the Windows 3.0 and 3.1 retail KRNL386 images. Its 27 USER imports match
the Windows 3.0, 3.1 and Windows for Workgroups 3.11 retail images read
for [comm-exports.md](comm-exports.md).

`python -B tests/dos-host/commcmp.py --self-test` passed, including
incomplete captures, failed opens, missing cleanup, driver identity and
environment mismatches, malformed rows, reordered calls, and exact
allowances. Six separate CRLF fixtures exercised the command-line
exit codes, an allowed difference and the same-driver override.
The Windows repository build passed the text, settings,
switches, roadmap and kit checks, then stopped at the class-driver pin
check. The [driver test record](comm-windows-glue.md) gives the pins.

The updated probe was rebuilt with the Windows Open Watcom 2 recipe
in `scripts/build.ps1`. Its import check accepted 44 distinct imports.
All 20 import self-test cases passed with the rebuilt probe and the
existing driver binary. The comparer self-test passed 53 capture checks
and checked all 138 DCB mutations against the ordered FIELD entries in
the C probe. It accepted a complete LPT1 fixture built from the probe's C
case tables and rejected the fixture with two build cases swapped.
It also rejected missing character and escape calls, missing DCB
payloads, missing or short read payloads, a substituted DCB mutation,
and missing transmit or reopen evidence. A close timeout with a
successful reopen and an accepted malformed INICOM followed by fresh
queues both passed the capture checks.

With the `NOBADID` word the probe was rebuilt with the same recipe:
33,888 bytes, 114 more than before, and the import check accepted the
same 45 distinct imports. The comparer self-test passed 104 capture
checks. It holds each approved allowance group exactly, by its rows and
its reason, and the stock-only `bad-id` skip and the LPT `initial` DCB
rule each with cases that pass and cases that must fail. The rig
self-test checks `CMT.ARG` for both roles, the skip in each capture and
the LPT1 bytes of a stock driver that prints on a closed handle.

`python -B scripts/check-settings.py` passed 189 self-test cases and
checked 33 switches, 20 profile settings and 9 sound settings. The
settings fixtures exercise the SYSTEM.INI file, both private profile
read APIs, and the order and sentinel condition of the two integer
probes. Installer fixtures cover preserved overrides named by literals,
adjacent literals, local constants and macros. They also cover direct
profile writes, deletions and unresolved keys in the enhanced-mode
section.
`python -B scripts/check-text.py` checked 928 files and passed 31
self-test cases. `python -B scripts/check-lists.py --check` found 79
ticked tasks with agreeing summaries. `--lint` reported zero findings.

## Collecting answers

Start Windows with its own `COMM.DRV` on a dedicated test system.
From Program Manager's File / Run, supply the executable, port name
and output path. Use a dedicated output file because the program
creates or truncates it. The path can be absolute and must contain no
spaces. RDCUCMT commits each complete answer row and requests a DOS
disk reset to flush a write-behind cache. Recovery of the last committed
row from disk after a forced hang is unverified. The comparer self-test
starts from rows in memory, and no forced-hang reading has exercised the
per-row commit and disk reset. A hang with interrupts off can still lose
rows if the cache ignores the reset.

```text
RDCUCMT COM1 STOCK.TXT
```

Given no command line, the program reads `C:\RDCU\CMT.ARG` in the same
form, for example `COM1 C:\RDCU\STOCK.TXT`. The file must contain one
line of plain ASCII. Ctrl-Z ends the line.
For unattended tests, set `shell=` in `SYSTEM.INI` to the executable
path. Windows 3.x does not pass `shell=` arguments.

Add `SAFE` after the path on the command line or in `CMT.ARG` for
both captures in Windows 3.1 standard mode. The stock driver faults
on the `no-queues` case, so it stays unmeasured there. It also faults
on INICOM with a bad id, so add `NOBADID` to the stock capture alone:
the probe records `Skipped bad-id nobadid` in its place, and the RDC
capture still measures the case. The comparer accepts the skip only in
a stock `COMM.DRV` capture of Windows 3.1 standard mode, reports it as
an unmeasured case and leaves RDC's INICOM and close rows of that case
out of the comparison. Add `NOMODEM`
to both captures when a TCP serial peer cannot drive CTS, DSR or DCD.
Each word may appear once after the path, in any order. The probe
keeps the byte prompts and measures receive and transmit delivery.
Where notifications are available, it also samples events from the
received bytes. The comparer reports the modem skips in both captures
as unmeasured. It also reports the event skips as unmeasured for
captures that reach notification delivery.

Add `PEERLOG` once after the path on the command line or in `CMT.ARG`
in real or standard mode to send each peer request to the emulator's
debug console at I/O port 0E9h. Once the modal prompt is active, the
probe writes `RDCUPEER <phase>|<instructions>` followed by LF. For the
comparison, the rig checks the phase and the full instruction, performs
the peer action and presses Enter. Every expected phase must be served.
An unknown instruction fails the check. The rig records byte injection
separately from Enter so an Enter timeout cannot replay input. For a
manual run, follow the instruction in each message box and click OK.
The answer file keeps the same rows.

Repeat with `RDCUCOMM.DRV` loaded and `RDC.TXT` as the output. Keep the
Windows version and mode, logical port, peripheral and peer setup
the same. Run the printer case separately with `LPT1` and separate
answer files. For USB, use the same logical COM number as the UART
baseline. The serial mouse and shared-port cases use the separate
configuration in section 5.7.

Use an isolated serial port, with other COMM clients closed and no
unrequested RX traffic. The probe changes the port settings, drives
break, DTR and RTS, and sends bytes. Connect a peer that can send exact
bytes at 9600 8N1 with flow control off and drive the target's CTS, DSR
and DCD independently of target data for controlled transitions. For
example, a crossover fixture can wire peer RTS to target CTS and peer
DTR to target DSR and DCD. Start with those inputs high for a capture
that measures the transitions. At each prompt, perform the named action,
wait until the peer has sent the bytes or established the lines, then
click OK. Cancel ends the capture after cleanup. Leave RX idle between
prompts. The paired captures need the same stimuli, including the
suspended-port burst.

## Cases and prerequisites

- The open and close cases cover malformed names including
  `port=<empty>`, queue sizes, duplicate opens, and closed and bad
  IDs. Each acquired port gets a close. The first result is kept. A
  transmit timeout (-2) completes the close and is recorded as such.
  After another close error the probe releases its software hold,
  flushes transmit and retries once. A serial USER close that still
  fails gets a best-effort direct driver cleanup. The probe verifies
  target closure by reopening and closing the port again. An
  unconfirmed close ends the capture.
  Exit and restart Windows before using that port again.
- On a serial port the probe calls INICOM directly through the DDK
  Pascal ABI, before USER can supply its DCB or queues. The cases
  include a bad ID, missing queues, invalid baud, byte size and framing,
  and valid and already-open initialization. Each queued INICOM case
  on a closed port installs fresh queues before the call, including
  after a driver accepts a malformed DCB and the probe closes it.
  SETQUE also runs with an RX byte queued and a TX byte held. The
  replacement uses different fixed buffers and sizes. The probe
  records queue counts, direct character results and bytes from the
  old and new buffers. It terminates this direct session before the
  USER tests.
- The DCB sweep starts from 9600 8N1, binary mode, XON 11h, XOFF 13h
  and flow limits of four, with a known byte queued. It changes one
  field per case, reads back the DCB and restores the baseline. The
  direct RECCOM answer after the sweep shows whether that byte survived.
  On an empty port the probe reads through RECCOM while USER's unget
  byte is pending, then reads through USER to locate the byte.
- The probe fills a held transmit queue through SNDCOM, attempts an
  additional enqueue and calls CTX twice. It also fills the receive
  queue from the peer and sends another burst. Explicit status samples
  show queue counts and the error word before and after clearing it.
  With the task-switch exports present, the probe queues a marker
  before suspend, has the peer send 32 bytes while suspended, then
  records status, retained data and the second error sample after
  reactivation.
- The probe records the event word and modem byte at event-block
  offset 35 after controlled low and high transitions. It never
  prints the relocated far address. The hidden window handles
  `WM_COMMNOTIFY`. Where notification is available the probe counts
  receive, transmit and event causes over two stimuli per kind,
  with receive drained and event bits cleared between stimuli. Both
  transmit rounds queue two bytes under a software hold for a threshold
  of one. The probe checks the hold and queued count before release
  and the cleared hold and empty queue afterward. It records the idle
  interval and a second sample
  after a task-side call. A count of zero is an answer. This lets
  the comparison detect successful registration without delivery and
  distinguish idle delivery from delivery deferred until a later call.
- USER call coverage includes BuildCommDCB, event masks, escapes,
  break, flush, character and block I/O sizes, and null and buffered
  status. The optional task-switch, block and notification entries are
  resolved by name. The serial cases also exercise the required
  character entries by ordinal.

## Answer format and comparison

Rows have five tab-separated ASCII fields and end in CRLF.

```text
call    arguments    return    error-word    output
```

The first row records format version 2, the reported Windows version
and mode, target port, loaded COMM filename, and the FNV-1a fingerprint
of that module's file. Decimal returns or result tokens and hex outputs
record the call results. A dash denotes an absent output or unsampled
error. `GetCommError` clears the error word, so it has its own row
at each sample point. Reads include untouched A5h bytes in their
answer where applicable.

```text
python -B tests/dos-host/commcmp.py STOCK.TXT RDC.TXT
```

The comparer requires the exact ordered cases for the target port,
export lookups and outcomes that cause follow-up calls. It checks
result and payload formats, the target open and cleanup, and the
controlled states before applying allowances. Valid result and data
differences reach the comparison. The Windows version, mode and port
must match. The inputs must identify the
stock driver followed by RDC. Use `--allow-same-driver` only to
compare two captures from the same binary as a self-check. The
comparer reports changed rows, additions and removals with file line
numbers. Exit 0 means all differences were allowed, 1 means an
unexpected difference, and 2 means invalid input.

`tests/dos-host/commcmp.allow.json` records the allowed differences.
Each agreed entry needs `baseline` and `candidate` as full rows with
tabs encoded as JSON `\t`, plus a nonempty `reason`. Use JSON `null`
on the absent side of an agreed insertion or deletion. An allowance
never supplies a missing required case or prerequisite.

An entry may also name where it applies: `versions` (Windows versions
as the capture header writes them, `3.00` or `3.10`), `modes` (`real`,
`standard` or `enhanced`) and `ports` (the target port's kind, `COM` or
`LPT`), and `devices` (what serves RDC's COM port, `uart` or `ftdi`).
Each is a nonempty list, and a key left out applies everywhere.
The comparer reads the first three from the capture header. No capture
names the device, so `--device` gives it; `commrun.py` takes it from
the run's `result.json`. A pair outside its entry's scope is reported
as an unexpected difference that names the scope. With no header no
scoped entry applies, and with no device none that names one.

Besides the Windows 3.0 entries below, the agreed entries cover, each
with its scope:

- Rates below about 183 baud and 5 or 6 data bits on a USB port: the
  FTDI adapter cannot run them, a hardware limit, and RDC answers
  IE_HARDWARE where the stock UART accepts. COM ports on an FTDI
  adapter only.
- GetCommEventMask on an LPT port: stock reads no event word and
  returns the AL its entry code left, a leftover register byte. RDC
  returns 0. LPT ports; each value only where it was read, 77h in
  Windows 3.0 real mode, 75h in 3.0 standard mode and CFh in 3.1
  standard mode.
- Escapes on the open LPT port, where stock leaves the printer port
  address in DX (Windows 3.0, LPT ports), and escapes on an invalid ID,
  where stock leaves 0BFFh in DX (Windows 3.1, any port). AX is the
  same.
- Stock bugs not copied: Windows 3.0 resets a closed LPT port at I/O
  base 0, through DMA controller ports, and returns the byte it read
  there (Windows 3.0, LPT ports). Windows 3.1 prints on a closed LPT
  handle (Windows 3.1, LPT ports). RDC does no I/O on a closed port.

The comparer also leaves one field out on an LPT target: the stock
driver does not fill an LPT DCB before the first SetCommState, so the
DCB that `GetCommState target,initial` shows differs between two stock
runs. It reports that DCB as an unmeasured case and compares the row's
return and error word.

## Rig verdicts

`tests/dos-host/commrun.py` judges each run from its own captures. A
cmp or lpt run requires the complete ordered capture. Its header must
name the base's Windows version and mode, the port and the role's COMM
module, RDC's with the FNV-1a of the kit's `RDCUCOMM.DRV`. The port must
receive exactly the A bytes that WriteComm and CommWriteString accepted
(a short WriteComm on the open port returns its count negated)
and, in order, the TransmitCommChar characters that returned 0. Those
of the open target are required. Those of the closed target and the
bad IDs may be absent, because a stock driver returns 0 there with or
without sending. A cmp run's peer receives nothing but those and the bytes the
probe sends through the driver's own entries, `T`, `V`, `!` and `?`. An
lpt run sends nothing to the serial peer and only
those bytes to LPT1.

```text
python -B tests/dos-host/commrun.py --compare STOCKRUN RDCRUN --leg lpt --mode 30rm
```

The compare step reads a stock and an RDC run folder of one leg and
mode, and judges each run alone again from its saved files, so the
capture headers must name the asked Windows, mode and port and the port
bytes must be whole. `result.json` must record that the run reached its
end and served the peer. It also gives the FNV-1a of RDC's driver
file and the device behind its COM port. It then runs commcmp.py's
checks and comparison with its allowances. For cmp the peer must have
received the same direct bytes from both drivers, apart from the `T` of
each `sndcom` that a driver accepted in the notification phases, which the
probe skips on stock Windows 3.0. All direct bytes come before the first
ordinary byte, none more often than the driver took it. For lpt the stock bytes must
hold everything the stock capture's open target accepted, and RDC's
must equal them. Bytes the stock driver printed after that are allowed
only in Windows 3.1, where they must be exactly those the stock
capture's writes on the closed handle account for, none missing: as many
A bytes as its WriteComm and CommWriteString returns there, and its
TransmitCommChar characters that returned 0, in order, nothing else.
Any other stock bytes after the open target's fail the run.
A comparison capture of a COM port must skip INICOM with a bad id
exactly when the role's `CMT.ARG` says `NOBADID`, INICOM without queues
exactly when it says `SAFE`, and the modem line cases exactly when it
says `NOMODEM`.

The dosba run requires a BIOS and a FOSSIL round trip in `BEFORE.TXT`
and in `AFTER.TXT`. The peer must see the four DOS writes around the
DRAIN probe's 769 bytes, or around nothing in Windows 3.0 standard mode.

The instl run stages `SYSTEM.INI` with the comparison as its shell and
a trailing Ctrl+Z. The host keeps that file and Windows' `COMM.DRV` as
`SYSTEM.PRE` and `COMMDRV.PRE`. The batch appends each program's exit
status to its report as an ERRORLEVEL line. It copies `SYSTEM.INI` and
`COMM.DRV` byte for byte after Setup and after uninstall, and starts
Windows with an LPT1 comparison after each. `INSTWIN.TXT` must name the
kit's `RDCUCOMM.DRV`, and `REMWIN.TXT` the unchanged `COMM.DRV`. Setup's
copy must equal `SYSTEM.PRE` once its `[RdcUsbComm]` section is removed
and the original `[boot]` `comm.drv` line is put back. Uninstall's copy
must equal `SYSTEM.PRE` byte for byte. A check whose data a run lacks
is reported as `captured:` with the missing file, so that only that
leg needs another run.

## Merge-blocking guest probes

Place `RDCUCMT.EXE` and `SERTEST.COM` in `C:\RDCU`. Set the USB serial
port to Windows COM1 with a loopback echo peer at 9600 8N1 and no flow
control. Provide an LPT1 capture for EXITOPEN and TWO. Select one probe word
after the answer filename in CMT.ARG, for example `COM1 ANSWERS.TXT TWO`.
Run TWO as the first communications probe of a fresh Windows session so
COM1 starts the helper. The probes run without prompts and use their own
files in `C:\RDCU`. The filename in the argument line is required by the
parser. SAFE, NOBADID, NOMODEM and PEERLOG apply to the interactive comparison.
Run the comparison separately to collect its version 2 answer file.
If the guest has shown neither terminal marker after 360 seconds of
polling, the rig sends Enter once to dismiss a final dialog and keeps
polling until the watchdog. With a shorter budget, it reserves the
last tenth of the remaining time for the return to DOS. The SWITCH
leg also sends one Enter for the WINOLDAP prompt at 45 seconds.

The rig starts the RDC guest without a UART and loads RDCUDOS with
`/COM:1`. The FT232 is DOS COM1, with INT 14h DX=0. The rig uses
`USB_DOS_PORT = 0` in `commrun.py` for the DOS assignment, the SWITCH
batch argument and the DOS probes and checks. The `dosba` leg runs
`SERTEST B 0` and `SERTEST F 0` at the DOS prompt before and after Windows.

For DRAIN, the rig pauses socket reads for about one second after the
first 512 bytes, then collects the rest of the stream and echoes the
reopen byte. For EXITOPEN, send a single ASCII `!` after receiving the
complete Windows COM1 write, then echo the later DOS exchange. The rig
sends this acknowledgment automatically.

Each probe uses the ordered five-field comparison row format. The
host checks each call, argument, return, error field and output in
sequence. A passing final row is `Done`, `-`, `1`, `-`, `-`. Clear earlier
result files before a run so a missing capture is visible.

| Word | Answer files and Windows row counts | Guest evidence |
|---|---|---|
| SWITCH | `SWITCH.TXT`, 13, and `DBOX.TXT` | Open COM1 and set 9600 8N1. Write and read the 13-byte `RDCU BEFORE` line with CRLF before WinExec. Wait for the DOS completion signal, then write and read the 12-byte `RDCU AFTER` line with CRLF. Both reads require exact bytes, zero comm error and an empty receive queue. Close COM1 with return 0. The peer sees only the two Windows writes. |
| EXITOPEN | `EXITOPEN.TXT`, 9, and `AFTER.TXT` | Open COM1 at 9600 8N1 and LPT1, then accept 20 bytes on each. Ask the LPT1 status straight after its write, with no turn for another task: zero comm error and an empty transmit queue, since the call itself prints. Bytes left queued at the exit need a printer that stops, which the emulated one never does, so their flush is read in `complmodel.c`. Wait up to about five seconds for the COM1 receipt byte `!`, with zero comm error and an empty receive queue. The probe then returns with both ports open. The captures contain `RDCU EXITOPEN COM1` and `RDCU EXITOPEN LPT1` with CRLF. After WIN, `SERTEST B 0` must transmit and receive `RDCU TX` plus LF with a successful BIOS reply. The peer capture includes that DOS transmit after the Windows bytes. |
| DRAIN | `DRAIN.TXT`, 14 on success | Open COM1 with 1,024 transmit slots, set 9600 8N1 and submit 768 bytes cycling ASCII A through Z. After each short or negative write, call GetCommError and require CE_TXFULL (0100h). The loop sample is zero if every write was accepted in full. Sample the queue immediately before CloseComm. The error field must be zero, the queue positive and close must return 0. An empty queue is an inconclusive failing check. After a second of yielding, reopen COM1 with 64 transmit slots, set 9600 8N1, and send exactly one `!`. Record GetCommError and the queue before the read loop. ReadComm must receive the byte with zero comm error and an empty receive queue after reading, and close must return 0. The wire must contain the 768 bytes and `!`. |
| TWO | `TWOA.TXT`, 12, and `TWOB.TXT`, 9 | A resets the rendezvous files, starts internal TWOB and waits for `TWO.RDY`. It publishes an explicit pending `TWO.AOP` marker and `TWO.GO` before making the first COM1 open. B samples the pending marker before opening LPT1. A missed or unreadable marker is an inconclusive failing check. Both tasks require successful opens and one broker window each. B records a negative return for its duplicate COM1 call while A owns COM1. Each task writes 11 bytes and closes its own port with return 0. A waits for B before closing COM1. The captures contain `RDCU TWOA` and `RDCU TWOB`, each followed by CRLF. |

The rig emits a basic 369-byte `C:\RDCU\DBOX.PIF` for full-screen
`C:\COMMAND.COM /C C:\RDCU\DBOX.BAT 0` with close on exit. The absolute
interpreter path is present in both bases. The basic display and
interrupt bytes match those sampled in retail Windows 2.03's
EDITOR.PIF and Windows 3.1's DOSPRMPT.PIF. Acceptance of this basic
PIF by WINOLDAP and an actual full-screen return in Windows 3.0 real
mode, Windows 3.0 standard mode and Windows 3.1 standard mode are
guest readings.

RDCUCMT creates the batch and clears `DBOX.DON` before WinExec.
The SWITCH probe gives the prompt and DOS batch up to 300 seconds.
It reads the completion marker again after its wait, including when
Windows resumes after being frozen for the full-screen DOS session.
The batch takes the zero-based DOS port as its first argument.
`SERTEST O 0` records BIOS functions 00h through 03h and FOSSIL
init 04h against the owned DOS COM1. It issues each request twice, with
input flags 0203h and 0202h, for ten records per probe. Each record
contains the requested AX, input flags, returned AX/BX/CX/DX, returned
flags and elapsed BIOS ticks in hexadecimal. The judge requires the exact
numbered replies of record 0016 section 14.4, including AX=8008h
for BIOS init and unchanged AX and BX for FOSSIL init. It also
checks the remaining registers, preservation of flags, and a
duration of at most one tick for each call. The batch runs the
same owned probe after `SERTEST W 120`. The wait exits nonzero without
`WAIT DONE` if the BIOS tick counter stays unchanged for 200,000
observed port 61h refresh-bit transitions, about three seconds at the
AT refresh rate. The host wall-clock watchdog bounds the run if the
guest stops seeing refresh transitions. The batch checks each command
and each nonempty report before it publishes `DBOX.DON`.

If DRAIN's reopen ReadComm still returns zero at the end of its
five-second wait, the probe calls COMM ordinal 4 (reccom) once and
records its return in a separate row before the final GetCommError
sample. The direct call is diagnostic. A passing reopen requires the
byte in the ReadComm row.

## DOS box control

In Windows 3.1 standard mode, run this control with the stock driver
and with the RDC driver to see whether starting a DOS box crashes the
emulator when no port is open. The probe opens no port and needs no
serial peer or printer capture. Use `COM1 ANSWERS.TXT DBOX` in
`CMT.ARG` or on the command line. The parser requires the port and
filename arguments. DBOX is the only probe word on the line and
cannot be combined with SAFE, NOBADID, NOMODEM or PEERLOG.

With `SERTEST.COM` and the same `C:\RDCU\DBOX.PIF` used by SWITCH
in place, RDCUCMT clears `DBOX.DON`, writes `DBOX.BAT` and launches
the PIF through WinExec. The batch runs
`C:\RDCU\SERTEST W 120 > C:\RDCU\DBWAIT.TXT`, checks the command's
exit status, and uses `SERTEST E` to check that the report is nonempty.
It writes `DBOX.DON` only after both checks pass. The probe uses the
same 300-second completion wait as SWITCH.

The answer file is `C:\RDCU\DBOX-A.TXT`. A completed launch records
`Prerequisite` for `batch-ready`, `WinExec` for `DBOX.PIF`,
`Prerequisite` for `dos-done`, and `Done` in that order, using
the same five-field row format. The `Done` return is 1 only if the
DOS box ran and signaled completion.

## Owed observations

The driver hooks required for the traces below are still absent.

- SWITCH requires an independent full-screen entry and return
  observation, and driver or resident evidence of the hold before
  entry, renewal after return, and the same token during resumed
  traffic. Record root PSP and MCB signature and owner during each
  switch, and DOS access after Windows closes COM1. Exercise the
  forced hold-refusal limit and failed suspend and reactivation,
  and a productive unowned port with exact bytes, as separate cases.
- EXITOPEN requires a fixture keeping the probe alive with both
  ports open through an explicit normal shutdown. Observe pending
  owners, WEP, broadcast and release order, printer teardown and
  DOS access under a measured deadline. Exercise refused WEP
  release, held and unheld expiry, and a subsequent Windows start
  as separate cases.
- DRAIN samples the queue immediately before close. The peer pause
  delays socket reads, and the host requires the complete wire stream.
  Driver evidence of output pending at close entry, the last drain
  progress and synchronous release before the close-return marker is
  still owed.
- TWO requires a rendezvous at the startup-owner boundary and a
  trace of B entering the driver's startup wait, registration
  identity and broker creation count. The pending marker and
  window counts are samples. The duplicate COM1 call measures
  USER-level exclusivity.

- The stock comparison on Windows 3.1 in standard mode (cmp, 31sm) is an open
  control. The stock role loads no driver of this repository. On the
  software-emulated CPU its run stops at the Windows start and the budget
  ends. On a hardware-accelerated run (the 64-bit emulator build, with the
  accelerator confirmed in the run's command line and log) Windows starts and
  ends, and STOCK.TXT stops after the peer-ready line: the probe's next case,
  INICOM with a bad id, never records. The stock 3.1 standard-mode driver
  faults there. Runs that answered that case instead stopped later, after
  SETQUE of the valid case. The stock capture now skips the case
  (`NOBADID`). A run with the skip is owed before the comparison can be
  judged. The RDC leg of the same mode passes.

## Windows 3.0 stock and RDC comparison

Single emulator readings in QEMU on MS-DOS, with a TCP serial peer and
`RDCUCMT.EXE` run with `NOMODEM`. Each capture followed a guest restart.
Windows 3.0 real mode leaves stale interrupt vectors after a stock
`COMM.DRV` session. See the [known limit](../using/win3-comm.md#known-limits).

| Windows 3.0 mode | Stock `COMM.DRV` rows | `RDCUCOMM.DRV` rows | RDC rows on a fresh start after WEP | Comparer exit | Allowed | Unexpected |
|---|---:|---:|---:|---:|---:|---:|
| Real | 867 | 949 | 949 | 0 | 171 | 0 |
| Standard | 867 | 949 | 949 | 0 | 171 | 0 |

In each mode the fresh start after WEP gave the same 949 RDC rows.
The RDC rows also matched between real and standard mode. The peer saw
the same bytes from both drivers apart from four bytes sent only by RDC
during the notification phases.

The allowed differences cover the stock driver's missing
`COMMWRITESTRING`, `READCOMMSTRING` and `ENABLENOTIFICATION` exports
and the resulting follow-up rows, register residue in the AX/DX escape
returns with the UART base left in DX, and two recorded differences
in `INICOM` (a call without `SETQUE` and a second call on an open port).
See [design record 0016](../design/0016-usb-serial-ports.md) for the
three parity classes and decisions D1 to D4.

## Step 7e UART interrupt ownership in Windows 3.0 standard mode

Three single QEMU readings used MS-DOS 6.22 and Windows 3.0 standard
mode with `RDCUCOMM.DRV` rebuilt from `64e416b5`. This build holds the
IRQ masked from the UART probe until the driver installs its vector.
The emulated 16550 had OUT2 set and IER clear before open. A TCP serial
peer exchanged bytes with the port. All checks passed in all three
runs. The DOS driver banner was absent in each log, an observation.

The PIC interrupt mask register (IMR) values are hexadecimal and listed
as master/slave. The DOS logical vectors are shown as segment:offset.
The traffic samples matched the open samples.

| Setup | IMR before | IMR open and traffic | IMR after close | DOS vector before | DOS vector open and traffic | DOS vector after close |
|---|---|---|---|---|---|---|
| COM1, IRQ 4 masked by BIOS | B8h/8Eh | A8h/8Eh | B8h/8Eh | 0051:0DBC | 094D:0169 | 0051:0DBC |
| COM1, IRQ 4 unmasked with a DOS predecessor | A8h/8Eh | A8h/8Eh | A8h/8Eh | 0051:0DBC | 094D:0169 | 0051:0DBC |
| COM3 at 3E8h, slave IRQ 10 | B8h/8Eh | B8h/8Ah | B8h/8Eh | 0051:0E16 | 094D:019F | 0051:0E16 |

Both PICs' in-service and interrupt request registers (ISR and IRR)
were zero at every held sample. In the slave run, master IRQ 2 (the
cascade) stayed unmasked, was idle at the held samples, and had its
original mask state after close. In each run the driver received
`R` from the peer, the peer received both `T` bytes from the driver,
and the DOS interrupt vector table matched before and after Windows.
The IRQ 4 predecessor counted chained edges, with counts of 1 before
open, 2 after open, 3 during traffic and 3 after close.

The following section records step 7e in Windows 3.1 standard mode.
Windows 3.1 enhanced mode remains owed. Other cases still owed are
a prior handler that does not acknowledge interrupts (the open
maintainers' question in design record 0016, section 13.3.1), a serial
mouse sharing the IRQ, and a byte arriving during open.

## Step 7e UART interrupt ownership in Windows 3.0 real mode

Three single QEMU readings used MS-DOS 6.22 and Windows 3.0 real mode
(`WIN /R`) with the same `RDCUCOMM.DRV` build from `64e416b5` as in
standard mode. The emulated 16550 had OUT2 set and IER clear before
open. A TCP serial peer exchanged bytes with the port. The DOS driver
banner was absent in each log.

The unmasked and slave runs passed every check as run. The masked run
failed one rig check because it included the before sample, taken
before the driver opened the port. IRQ 4 was already pending in that
sample (master IRR 10h, IMR B8h). The saved run passed when replayed
through the corrected judge, which checks the target IRQ for a pending
or in-service bit at open, during traffic and after close. The before
sample's pending bit is an observation. The replay counts as the single
masked reading from the original guest run.

The PIC interrupt mask register (IMR) values are hexadecimal and listed
as master/slave. The DOS logical vectors are shown as segment:offset.
The traffic samples matched the open samples.

| Setup | IMR before | IMR open and traffic | IMR after close | DOS vector before | DOS vector open and traffic | DOS vector after close |
|---|---|---|---|---|---|---|
| COM1, IRQ 4 masked by BIOS | B8h/8Eh | A8h/8Eh | B8h/8Eh | 03BB:0087 | 1929:0169 | 03BB:0087 |
| COM1, IRQ 4 unmasked with a DOS predecessor | A8h/8Eh | A8h/8Eh | A8h/8Eh | 0528:0104 | 1941:0169 | 0528:0104 |
| COM3 at 3E8h, slave IRQ 10 | B8h/8Eh | B8h/8Ah | B8h/8Eh | 03BB:00CF | 1929:019F | 03BB:00CF |

Both PICs' in-service registers (ISR) and the slave interrupt request
register (IRR) were zero at every held sample. The master IRR was zero
throughout the unmasked run and after the before sample in the masked
run. In the slave run, master IRQs 3 and 4 were pending and masked at
every sample (IRR 18h before, at open and during traffic). IRQ 0 was
also pending after close (IRR 19h). Master IRQ 2 (the cascade) stayed
unmasked and idle at every held sample.

In each run the driver received `R` from the peer, the peer received both
`T` bytes from the driver, and the DOS interrupt vector table matched
before and after Windows. The IRQ 4 predecessor counted chained edges,
with counts of 1 before open, 2 after open, 3 during traffic and 3 after
close.

The following section records step 7e in Windows 3.1 standard mode.
Windows 3.1 enhanced mode remains owed. Other cases still owed are
a prior handler that does not acknowledge interrupts (the open
maintainers' question in design record 0016, section 13.3.1), a serial
mouse sharing the IRQ, and a byte arriving during open.

## Step 7e UART interrupt ownership in Windows 3.1 standard mode

Three single QEMU readings used MS-DOS 6.22 and Windows 3.1 standard
mode with the same `RDCUCOMM.DRV` build from `64e416b5` as in the
Windows 3.0 readings. The emulated 16550 had OUT2 set and IER clear
before open. A TCP serial peer exchanged bytes with the port.
Every check passed in all three runs. The DOS driver banner was absent
in each log.

The PIC interrupt mask register (IMR) values are hexadecimal and listed
as master/slave. The DOS logical vectors are shown as segment:offset.
The traffic samples matched the open samples.

| Setup | IMR before | IMR open and traffic | IMR after close | DOS vector before | DOS vector open and traffic | DOS vector after close |
|---|---|---|---|---|---|---|
| COM1, IRQ 4 masked by BIOS | B8h/8Eh | A8h/8Eh | B8h/8Eh | 0053:0E54 | 06AF:0169 | 0053:0E54 |
| COM1, IRQ 4 unmasked with a DOS predecessor | A8h/8Eh | A8h/8Eh | A8h/8Eh | 0053:0E54 | 06AF:0169 | 0053:0E54 |
| COM3 at 3E8h, slave IRQ 10 | B8h/8Eh | B8h/8Ah | B8h/8Eh | 0053:0F86 | 06AF:019F | 0053:0F86 |

Both PICs' in-service registers (ISR) were zero at every sample. In
the masked run, IRQ 4 was already pending in the before sample
(master IRR 10h), an observation. Both interrupt request registers
(IRR) were zero at open and during traffic. The master IRR was 01h
after close (IRQ 0 pending). Both IRRs were zero throughout the
unmasked run. In the slave run, master IRR was 18h at every sample
(IRQs 3 and 4 pending and masked) and slave IRR was zero. Master IRQ 2
(the cascade) was unmasked and idle at the held samples. Close restored
the original cascade mask state.

In each run the driver received `R` from the peer, the peer received both
`T` bytes from the driver, and the DOS interrupt vector table matched
before and after Windows. The IRQ 4 predecessor counted chained edges,
with counts of 1 before open, 2 after open, 3 during traffic and 3 after
close.

The stock Windows 3.1 `COMM.DRV` cell remains owed because it stops
the guest in QEMU. See the [Windows 3.0 standard-mode reading below](#step-7e-byte-arriving-before-open-in-windows-30-standard-mode) for the
byte arriving before open. A byte arriving while open is in progress,
a Windows 3.0 standard-mode case only, remains owed.

## Step 7e byte arriving before open in Windows 3.0 standard mode

One QEMU reading used MS-DOS 6.22 and Windows 3.0 standard mode with the
same `RDCUCOMM.DRV` build as the Windows 3.0 standard-mode readings
above. The BIOS had masked COM1's IRQ 4 (master IMR B8h). The emulated
16550 had OUT2 set and IER clear. A TCP serial peer sent `E` while
IRQ 4 was masked and before the port was opened. The UART still held
the byte at the before sample (LSR 61h, IER 00h, master IMR B8h).

After `INICOM`, both the first and second `RECCOM` calls returned
`-2` (empty). The 16550A path in `rdcu_ur_open` enables the FIFO
and clears it, discarding the byte. The peer then sent `R`, and
`RECCOM` returned 52h once and then `-2`. Both `T` bytes reached
the peer. Close returned 0. The DOS vector was 0051:0DBC before open,
094D:0169 at open and during traffic, and 0051:0DBC after close.
Windows returned to the DOS prompt and every check passed.

Discarding a byte already present in the UART before open is the
accepted behaviour. This reading characterises the discard and imposes
no delivery requirement for a byte held before open. A byte arriving
while open is in progress remains unmeasured.

Two earlier attempts expected delivery of the byte. In both, the
receive sequence check failed and the rig reported no return to DOS
within its wait. The rig's failure path kept a modal dialog open.
The run that expected the discard returned to DOS normally,
demonstrating a clean Windows exit with the driver loaded.

## Windows readings owed

- Windows 3.1 standard mode, stock COMM.DRV comparison (OWED). The RDC
  driver's three Windows 3.1 standard-mode readings are recorded above.
  Only the stock comparison is owed here. In QEMU, with a UART present,
  the stock `COMM.DRV` stops the guest on the first successful `INICOM`.
  The stop occurs both with a TCP serial peer attached and with a discard
  serial backend, ruling out the peer. A further stock-only reading with
  the TCP backend and a 486 in place of the emulated Pentium also stopped
  on the first capture. Windows never ended, `STOCK.TXT` held only its
  first row, and a hang dump was saved. The stop therefore does not
  depend on the emulated CPU model either. With the UART removed, every
  `INICOM` returns `IE_HARDWARE` and the capture completes without
  measuring serial behavior. The Windows 3.1 DDK and the Windows 3.0
  results stand in for the stock Windows 3.1 comparison until a run with
  a different emulated UART or on a real machine is available. The same
  stop keeps the stock EXITOPEN control, which opens COM1 first, from
  running there; its reading is Windows 3.0's.
- Windows for Workgroups 3.11 (OWED). In QEMU, Windows starts in
  enhanced mode and the stock `COMM.DRV` returns `IE_HARDWARE` on the
  first `INICOM`. The standard-mode probe cannot be compared there.
- USB serial. The QEMU USB leg is an attach-and-log check because the USB
  serial device has no serial backend. The comparison against the UART
  baseline remains owed.
- Four unmeasured cases, `modem-low`, `modem-high`, `event-low` and
  `event-high`. A QEMU TCP serial peer cannot drive CTS, DSR or DCD.
  These readings are owed on a real or host-tty serial peer that can
  drive all three lines.

The remaining UART and printer cases against stock, and the throughput,
Terminal, printing, two-port and ownership readings, are owed under
the section 5.7 matrix. Step 7c supplies the printer backend, 7d supplies
the USB ring backend, and enhanced-mode USB depends on Phase 7.

Observe ordinal 16 (WEP) through a normal Windows shutdown and restart
for each installed driver. Save the capture, exit Windows normally
to DOS, and record whether shutdown completes and whether DOS can
use the port. Where guest tracing is available, record entry into
WEP through the loader, timer removal, and UART interrupt vector and
PIC mask restoration. Start Windows again in the same mode and record
whether a fresh run of the probe can open and use the port.
The program never calls WEP directly while Windows still owns COMM.

## Restart between drivers

In Windows 3.0 real mode a session that used Windows' own `COMM.DRV`
leaves stale interrupt vectors in the real vector table. A following
session that loads `RDCUCOMM.DRV` without a DOS restart can hang on the
first interrupt, which a trace of the driver showed as the interrupt
entering `RDCUCOMM.DRV` code before any of its own vectors were installed.
Run each capture after a restart of DOS: the answer files and the SYSTEM.INI
copies stay on the disk.

## DOS box control

The SWITCH reading on Windows 3.1 standard mode cannot be taken under the emulator builds
available: QEMU 11.1.0 and QEMU 11.1.2, both with only the TCG accelerator, end the
process with an access violation (exit status 0xC0000005, no CPU reset logged) about a minute
after a DOS box is started. The DBOX word starts the same DOS box and opens no port. It ends
the emulator the same way with this driver loaded and with Windows' own COMM.DRV and no USB
serial driver, so the cause is not in the driver. The same control passes on Windows 3.0
real mode. A build with the WHPX accelerator (QEMU 11.1.2, 64-bit, with a generic CPU model)
starts the DOS box and Windows' own WINOLDAP faults: "WINOLDAP caused a General Protection
Fault in module WINOLDAP.MOD at 0001:1DB0", again with this driver loaded and with Windows' own
COMM.DRV and no USB serial driver, and with no port open. So no emulator setting available
allows the Windows 3.1 standard-mode DOS-box reading. The SWITCH reading in 3.0 real
mode passes: the suspend and reactivate calls are made, DOS answers on the owned port are
held, and nothing reaches the wire.

## Scoped allowances and the closed-handle bytes

The comparer self-test passed 115 capture checks and 138 DCB
mutations. It requires each scoped group's entries to carry the scope
above, every other entry to have none, and each scoped pair to fail
for every version, mode, port kind or device its scope leaves out and
with no capture header. The closed-LPT TransmitCommChar entry passes on
Windows 3.1 LPT1 and LPT2 and fails on COM1 and on Windows 3.0. A
`GetCommState target,initial` row of an LPT target whose return
changes fails with the DCB as it was and with a moved DCB. The rig
self-test passes a Windows 3.1 stock capture whose closed-handle
writes account for the 75 bytes after the open target's (80h FFh and
73 A bytes) and fails one more or one fewer byte, a foreign byte, the
characters swapped or missing, a stock capture whose closed-handle
writes took nothing, and the same bytes on Windows 3.0. It fails equal
LPT1 files that both lack accepted bytes. Saved runs fail when their
captures name another Windows, mode or port than the folders' labels,
when the port bytes are short, a negated short write's included, when
RDC's driver file is not the one
`result.json` names, when an FTDI refusal comes from another device, and
when the run did not reach its end or serve the peer. They fail on a
byte the probe never writes and on direct bytes only one driver sent.

47 planted faults in `commcmp.py`, `commrun.py` and
`commcmp.allow.json` each failed a self-test: scope matching that
ignores each key, applies without a header or reports an out-of-scope
pair as allowed, scope keys or values not checked, the whole LPT
`initial` row skipped, and the closed-handle judge without its
version, length, required characters or report, with each group's
scope dropped or widened, the device ignored or fixed, the open
target's bytes unchecked, a missing closed-handle suffix accepted,
the saved runs not judged alone, their execution record ignored, a
malformed device passed on, a negated count dropped or taken past what
was asked, foreign, unequal or misplaced direct bytes or notification bytes accepted, and a peer socket
lost early taken as its end.

Rejudged offline, the saved stock and RDC runs give the same allowed
and unexpected rows as before: every saved use of a scoped entry is
within its scope, the Windows 3.1 LPT1 stock bytes after the open
target's are accounted for, and no saved `initial` row differs in its
return.

## The guest matrix with a USB serial port

Single emulator readings in QEMU with its software-emulated CPU, on
MS-DOS 6.22 with Windows 3.0 or 3.1. The DOS driver, Setup and the
Windows programs are those of one full build of this change,
`RDCUCOMM.DRV` FNV-1a 9D7137F4, and `SERTEST.COM` is assembled from
its source. The RDC guest has no UART: its COM1 is QEMU's FT232 adapter
on a UHCI controller, named to the driver as a DOS port. The stock
guest uses the emulated UART. In the legs with a printer LPT1 is the
emulated printer port; the COM1 comparisons have none. Real and
standard mode are the first release's modes. Every leg with a number
below passed all its checks.

| Leg | Role | 3.0 real | 3.0 standard | 3.1 standard |
|---|---|---:|---:|---:|
| Comparison capture, COM1 (`cmp`) | RDC | 20 | refused mode | 20 |
| Comparison capture, COM1 (`cmp`) | stock | 19 | 19 | owed |
| Comparison capture, LPT1 (`lpt`) | RDC | 16 | 16 | 16 |
| Comparison capture, LPT1 (`lpt`) | stock | 15 | 15 | 15 |
| Refusal of USB COMM (`refuse`) | RDC | - | 12 | - |
| DOS INT 14h before and after Windows (`dosba`) | RDC | 15 | 15 | 15 |
| Setup's `/COMM` (`instl`) | RDC | 39 | 39 | 39 |
| Close with output queued (`drain`) | RDC | 25 | - | 25 |
| Exit with the ports open (`exitopen`) | RDC | 23 | - | 23, three runs |
| Two tasks (`two`) | RDC | 35 | - | 35 |
| A DOS box from Windows and back (`switch`) | RDC | 27 | - | unreadable |

Windows 3.0 standard mode refuses USB COMM, so its COM1 comparison
and port probes do not apply. The full-screen switch in Windows 3.1
standard mode cannot be read under the available emulator builds
([DOS box control](#dos-box-control)).

The stock and RDC captures of one leg and mode, compared by
`commrun.py --compare`:

| Leg and mode | Comparer checks | Allowed differences | Unexpected |
|---|---:|---:|---:|
| `cmp`, 3.0 real | 44 of 44 | 179 | 0 |
| `lpt`, 3.0 real | 38 of 38 | 147 | 0 |
| `lpt`, 3.0 standard | 38 of 38 | 147 | 0 |
| `lpt`, 3.1 standard | 38 of 38 | 58 | 0 |

The stock captures of the COM1 comparison hold 867 rows in both
Windows 3.0 modes, RDC's 949 rows in 3.0 real mode and 965 in 3.1
standard mode. RDC's 3.1 standard-mode capture has no stock capture to
compare with: that comparison is owed
([owed observations](#owed-observations)). Real hardware, other
controllers and other adapters were not read.

## The guest matrix on FreeDOS

Single emulator readings on FreeDOS 1.4 with the same kit and
emulator, the `instl` row excepted (below), made with `commrun.py --freedos`: `C:\WINDOWS` is copied
from the Windows 3.0 or 3.1 base onto the FreeDOS disk, and the
driver's line stands in `FDCONFIG.SYS`.

| Leg, Windows 3.0 real mode | Role | Checks |
|---|---|---:|
| `cmp` | RDC | 20 of 20 |
| `cmp` | stock | 19 of 19 |
| `lpt` | RDC | 16 of 16 |
| `lpt` | stock | 15 of 15 |
| `dosba` | RDC | 15 of 15 |
| `drain` | RDC | 25 of 25 |
| `exitopen` | RDC | 23 of 23 |
| `two` | RDC | 35 of 35 |
| `switch` | RDC | 27 of 27 |
| `instl` | RDC | 40 of 40 |

The stock and RDC captures of `cmp` compare with 44 of 44 checks, 179
allowed differences and no unexpected one.

The `instl` row is a later single reading, with a kit in which Setup
writes its driver line into `FDCONFIG.SYS` (design record 0009, section
4.2.1). The check of the typed `SYSTEM.INI` after the removal takes the
text after the uninstaller's exit record, since FreeDOS's `DIR` writes no
heading where it finds no file. The same leg over MS-DOS 6.22 passed 40
of 40 checks with that kit.

Windows 3.1 standard mode does not start on this FreeDOS disk:
Windows says "Cannot start Windows in standard mode", with the stock
drivers and no driver of this repository loaded as with RDC's.
