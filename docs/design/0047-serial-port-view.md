# 0047: the serial port view RDCUSERP.EXE (roadmap task 14.8, DOS part)

**Status:** Code built and host-tested. The two FT232 emulator readings
were repeated on the rebased build. Section 6 records a single serving-guest
FNINFO emulator reading on the default interface 0.10 pair. The remaining
readings are owed under task 14.8-R2. See [the test record](../testing/dos-serial-view.md).
Questions 1190 to 1195 are in section 7.

**Roadmap task:** 14.8, DOS part.

**Rests on:** [record 0016](0016-usb-serial-ports.md) (the DOS serial
handler, image worker and step 6b), [record 0007](0007-programming-interface.md)
(the programming interface), and [record 0045](0045-generic-usb-transfers.md)
(the generic transfer calls). This record rests on branch
`wt/dos-r2-xfer` merging first with interface 0.9 as the default.

Draft for the DOS part of step 6b. Question 1175 puts the view in its own
program because `RDCUTRDO.EXE` has reached its 64 KB file budget. The
maintainers chose the name `RDCUSERP.EXE` (maintainers: "RDCUSERP.EXE
(Recommended)"). The program lists the USB serial
ports assigned by the DOS driver and changes a port's rate for the current run.
All new user-visible wording below is DRAFT.

## 1. The interface

Add `RDCU_FN_SER_PORTS` at `0080h` and `RDCU_FN_SER_RATE` at `0081h`.
Reserve `0082h` for `RDCU_FN_SER_KICK` in task 14.10. The 0.10 shell
validates the request address and answers `RDCU_E_BADFN` with zero
`retlen` before the host gate, including when Windows has the controllers
or a V86 stop is owed. The DOS command needs only the first two calls.
The camera range ends at `0064h`, `0070h` to `0076h` stay free
and generic USB transfers start at `00A0h`. Neither header assigns
`0080h` to `0082h` today.

Publish interface 0.10 (decimal minor 10, version word `000Ah`) only
on top of 0.9. A minor includes the earlier calls and statuses under
record 0007, section 3.5. The default `RDCU_API_V09=1` build keeps
generic transfers and their 0.9 statuses, including `RDCU_E_BADARG`
(9). The `RDCU_API_V09=0` comparison image and matched shell stay
at 0.8 and answer `0080h` to `0082h` with `RDCU_E_BADFN` while
serving requests. Old calls keep their layouts and
statuses. The installation answer's DX, the existing public block
version word and `INFO.version` agree. The public block stays 20 bytes
and gains no serial pointer. Build the shell and image together using
their existing package identity check.

Put the dispatch in `rdcuapi.c` and the serial operations in
`rdcusrg.c`. Use the existing request slot and gate, with the usual AX
status (including a busy answer in AX alone). Validate the PORTS output
span before the image writes to it. Reuse the shell's bounded-memory
checks for a real-mode output span, including wrap and overlap with the
caller request or resident driver, without enabling the generic USB
range. Rate and list calls perform bounded work and make no synchronous
USB transfer or nested INT 14h call.

PORTS and RATE from an enhanced-mode DOS box answer `RDCU_E_AWAY`
(7) under the closed-gate rule of record 0007, section 3.3, until
Phase 7 defines their service. At the WINUSB-compatible INT 2Fh
`D4h` entry, extend `generic_badfn` in `rdcuwapi.asm` to refuse
`0080h` to `0082h` with `RDCU_E_BADFN` and zero `retlen`.
These functions exist only at the RDC multiplex entry.

**PORTS.** All three arguments are zero. Return one row per assigned
slot, in ascending slot order, including empty slots. An assigned slot
has a nonzero COM number. With serial disabled, no area or no assigned
COM numbers, return OK and zero bytes. With rows to return, a missing
or short output buffer returns `RDCU_E_SMALL`, with zero `retlen`
and no payload written (question 221). On success `retlen` is the
number of bytes copied. There are at most two rows (64 bytes). A bad
argument or invalid buffer address gives `RDCU_E_BADARG`. Other failures
leave the payload alone and return zero length when a request answer
can be written.

**RATE.** `arg0` is the zero-based slot index from PORTS, `arg1` the
unsigned dword bits per second (zero asks), `arg2`, `buf` and
`buflen` are zero. Reject a slot index outside 0 and 1 or nonzero unused
fields with `RDCU_E_BADARG`. An unassigned slot returns `RDCU_E_NODEV`.
A query on an assigned empty slot returns its configured target. A
nonzero set on an empty, lost or closing slot returns `RDCU_E_NODEV`.
A live slot accepts 110, 150, 300, 600, 1200, 2400, 4800, 9600, 19200,
38400, 57600 or 115200. Other values return `RDCU_E_BADARG` with the old rate
intact. This first rate table covers the BIOS and FOSSIL range and the
two higher rates without promising arbitrary bridge divisors. A
successful set or query returns the configured target in `retlen` with
no payload. A set acknowledges that the image recorded the request. Neither a set
nor a query claims the USB control transfer completed or the exact
physical line rate was measured.

## 2. The 32-byte port record

Use a packed little-endian `struct rdcu_serport`. A word is two bytes
and a dword is four. Export matching C and NASM sizes, offsets, state
bits and kind codes, with C size and offset assertions. Clear each row
before filling it.

| Bytes | Field | Value |
|---|---|---|
| 0 | index | Zero-based resident slot, the RATE argument |
| 1 | com | COM number from the resident block (1 to 9) |
| 2 | state | Bit 0 device present, bit 1 handler session open, bit 2 FOSSIL mode. Bits 3 to 7 zero |
| 3 | kind | 0 none or unknown, 1 CDC ACM, 2 FTDI, 3 PL2303, 4 CP210x, 5 CH34x |
| 4-5 | id | USB tree device id, or 0 without a current tree entry |
| 6-7 | vid | USB vendor id, 0 when absent |
| 8-9 | pid | USB product id, 0 when absent |
| 10-11 | reserved | Zero |
| 12-15 | rate | Configured target in bits per second, as RATE asks |
| 16-17 | segment | Real-mode segment of the serial area |
| 18-19 | offset | Port block offset in that segment, (area linear address AND 15) + 16 + 64 times index |
| 20-31 | name | At most 11 ASCII bytes followed by NUL, with remaining bytes zero |

Read the COM number and the open and FOSSIL bits from the handler's
block. `/COM:n` takes 1 to 8. At INIT, `ser_setup` skips BIOS-claimed
numbers among COM1 through COM4, and the second slot can reach COM9
when the first is COM8. Open describes the resident session, which may outlive a
device. Read presence and live VID/PID from the image's port table
and block. Use the kind selected by binding. If it is needed in the
table, store it at the image's existing arrival point and read it only
for a present device. Use the existing tree table's device-to-slot
mapping in `rdcuapid.c` (slot plus one, matching the live device and
host). A serial instance can exist outside that table. Its tree id is
then zero, with the other live fields filled. An absent row has kind,
id, VID, PID and name zero even when the slot remembers its device.
The name comes from a fixed kind table (DRAFT `CDC ACM`, `FTDI`,
`PL2303`, `CP210x`, `CH34x`, or `USB serial` for an unknown live kind).

Normalize the area linear address installed at INIT to a real-mode
segment (address shifted right by four) and a low nibble. The existing
area is four-byte aligned. Add its low nibble to each block offset so
the segment and offset recover the actual block address. Validate the
layout in the host test. The DOS tool uses only the copied row and
never dereferences this address. Build the rows in the serialized image
entry using a bounded snapshot of the handler's line and flags. Take
that snapshot with interrupts masked briefly if the handler can enter
there. Copy to the caller after restoring the interrupt state. Neither
call writes existing shared fields or changes which side owns them.

## 3. A rate override and its lifetime

Use the reserved word at offset 30 of `rdcu_ser_block` for the
handler's line generation and the reserved word at offset 46 for the
image's acknowledgement. Both start at zero. Every writer that
sets the line (`SP_BAUD` through `SP_STOP`) publishes the generation
after writing the line and before advancing `SP_SEQ`. This covers INT
14h `00h`, task 14.6's `COMM.DRV` USB path (record 0016, section
5.3) and the Phase 7 VxD/VCOMM path. This extends question 1035's
`00h` rule to each line writer. Serialize publications so the active
owner is the sole writer at any instant. Advance the word
modulo 65536 if the old value equals the image's acknowledgement.
Otherwise keep the pending generation and still publish the new line
and `SP_SEQ`. The rule applies even to a same-line set. Even 65536
sets with no image pass cannot bring a pending value back to the
acknowledgement. A chained BIOS call changes neither word. The
existing block, ring and area sizes stay 64, 512/256 and 1680 bytes
respectively.

On an accepted RATE set, the image takes the current generation,
records it with its own nonzero override for the slot, acknowledges
that generation and marks the settings due. Store the override
and saved generation in image-private per-slot fields, as question
1035 specifies. This gives the image sole ownership and leaves the
shared block's `reserved2` bytes 56 to 63 available. Serialize that
commit against every line writer so a line set is ordered entirely
before or after it. A query or PORTS snapshot uses the override only
while its saved generation still equals the line generation. The worker clears an invalidated
override before acknowledging the new generation, including when the
slot is absent or closed. It uses the same bounded snapshot and
publication rule for invalidation and acknowledgement. No DOS program
writes the area and the image never writes `SP_BAUD`, `SP_SEQ` or
the handler's generation.

Request the existing worker wake. A pending rate or line-generation
change must cause a fresh settings snapshot even when `SP_SEQ` equals
`SP_DONESEQ`. Use the override only for `BaudRate` in that snapshot.
Keep the handler's data bits, stop bits, parity, modem, flow, break and
purge fields. A set on a live but unopened slot does not open it or
raise its modem lines. The pinned serial core takes no settings at
open and tries bulk IN immediately on CDC ACM. Before opening, the
DOS image tells the class adapter to refuse bulk IN submissions for
that serial function. Control and notification transfers can run.
After the class worker has run the initial settings and there is
no newer settings snapshot due, the image releases the receive
and transmit gates and kicks both paths. The pinned core retries
the reads on its next deferred entry. No early read is submitted
and no received bytes are discarded by this gate. The serial core
handles a failed control request as it does for later line changes.
A refused open clears both gates on the same pass. Closing an open
session releases the receive hold after the serial core stops pumping.
On removal, unbind destroys the function and the next bind starts
clear. The owed close clears the local gates without touching the
departed binding. A stuck controller keeps its binding, so the DOS
image releases both gates after quiescing class work and deferred
entries. An in-place reset keeps the receive hold through pipe
recreation until the initial settings pass can finish.
A set on an open slot is taken by the next eligible pass through the
existing staged settings path. If a pass was already staged or parked,
keep the newer work due and take it before releasing the transmit gate.
Check that an older completion cannot clear a newer request. Keep the
worker's existing rules for resuming a full control queue and for
removal, stop and restart. An accepted override survives `04h`, DTR,
RTS, break, flow and purge changes and removal and reattachment to the
same resident slot, as question 1035 specifies. It belongs to the
slot, even if a different device later takes it. Keep the override
across stop and restart of the resident image, including APM suspend
and resume
and Windows hand-over and return. On restart apply the preserved
target at the next eligible settings pass. A new DOS driver load
starts with no override. The next set by any line writer cancels it.
Report the configured target even while a control request is queued
or the slot is empty.

INT 14h `03h` still reports line and modem status in AX while the
line runs at the override. FOSSIL `1Bh` still reports the handler's
line, encoding `SP_BAUD` through `s14_code` in its last byte
(record 0016, section 12). PORTS and RATE report the configured target.

## 4. The DOS program and its answers

Build a transient Open Watcom 16-bit DOS EXE. Use the installation
scan and far-pointer conventions of `rdcubnch.c`, with
`rdcucall.c` for request setup and bounded BUSY retries. Verify the
installation signature and size and require major zero and minor at
least 10 before making a serial call. Reserve a 32-byte request and a
64-byte reply in the tool's data segment, with a reply span below 1 MB
and within one segment. Use the small memory model, a stack of at most
4 KiB and no separately allocated transfer buffer. Budget at most
32 KiB for the EXE and 64 KiB of conventional memory after startup
returns DOS's excess allocation (PSP, program, data and stack included).
Check the file and link map in both builds and measure the retained
memory as for question 1176. Nothing stays resident.

With no arguments, call PORTS once and list the assigned slots.
`/RATE port bps` selects the displayed COM number (a decimal 1 to 9
or `COM1` to `COM9`), looks it up in a fresh PORTS reply and passes
that row's slot index to RATE. `bps` is an unsigned decimal value
parsed without truncation or overflow. Zero queries and a positive
value sets. Switches and the COM prefix ignore ASCII case. Require the
exact argument count and reject signs, numeric suffixes, unknown
switches and rates outside the set table. Help (`/?`) and argument
errors don't need a driver. Never issue RATE on a row rejected by the
decoder. Validate the full PORTS length, record count and alignment,
slot and COM ranges and uniqueness before printing any row or choosing
a slot. Bound the name read to the field and replace nonprintable bytes
with a question mark.

DRAFT stdout, with CRLF line endings in DOS.

```text
Usage: RDCUSERP
       RDCUSERP /RATE port bps
       RDCUSERP /?
Use 0 bps to show the configured rate.
A program that calls INT 14h function 00h (most terminal programs)
cancels the rate override.

Port  State              Mode    Rate (bps)  VID:PID    Device
COM2  present, open      BIOS         9600  0403:6001  FTDI
COM3  empty, closed      BIOS         9600  ----:----  -
COM2 configured rate: 115200 bps (takes effect when the port is next updated).
COM2 configured rate: 115200 bps.
No USB serial ports assigned.
```

The row has two state words (present or empty, open or closed), BIOS or
FOSSIL mode, decimal configured rate, uppercase four-digit hex VID and
PID, and the short name. The last three example lines are separate
answers to a set, a query and a zero-row list. DRAFT diagnostics go to
stderr. Exit codes follow the benchmark's four groups.

| Exit | Condition | DRAFT diagnostic |
|---|---|---|
| 0 | Help, successful list (including empty), set or query | None |
| 1 | Invalid arguments, driver absent, unsupported major or minor below 10 | Usage, `RDCUDOS.SYS is not loaded.` or `RDCUSERP requires interface 0.10 or later in major 0.` |
| 2 | AWAY or BUSY after the bounded retries, or the core is unavailable | `The DOS USB driver is away.`, `The DOS USB driver is busy.` or `The DOS USB core is unavailable.` |
| 3 | Missing COM, no attached device for a set, SMALL, malformed answer or other call failure | `COMn is not an assigned USB port.`, `No USB serial device on COMn.`, `Invalid port list from the DOS USB driver.` or `Serial function failed (status N).` |

The tool reserves the maximum reply size (two 32-byte rows).
Treat SMALL as exit 3 with the serial function failure diagnostic.
Stop before displaying rows or issuing RATE.

## 5. Build, size and integration

1. Add the program under `src/dostools`, with DOS-specific calling
   code and parser/formatting code usable by the host test. Link it
   with `rdcucall.c` to `out/dos/RDCUSERP.EXE` in `scripts/build.ps1`
   and `scripts/build.sh` next to the benchmark. Add the test targets,
   map and size checks, and the new EXE to the output summaries.
2. Update `check-api.py` to check default 0.10 and comparison 0.8 and fix the
   serial numbers, record size, offsets, states and kinds against this
   section. Check duplicate and reserved function values, including
   the unused kick and preserved generic range. On the transfer
   branch, update `serrun.py`'s public-block signature detection for
   minors 8 and 9 and its `check_xfer` minor check, `fnrun.py`'s
   `--api-minor 8|9` choices and expectations, `shellapi.py`'s
   flag-dependent fixtures and `fninfo.asm`'s probes. Use `>=` for
   feature thresholds where later minors are expected. Check exact
   version words for pinned builds and verify the installation and
   INFO answers agree with the public block. Check generic transfer
   availability in both builds.
3. Measure the release and test `RDCUCORE.BIN`, in both generic USB
   layouts, on disk and with BSS and stack. Compare their page-rounded
   resident spans plus 16 KiB of paging tables against the 8 MiB
   window with the default pool and with `RDCU_POOL_MAX`. Measure the
   shell's retained size as well, with and without serial. Before the DOS UAS slice S3, the
   maximum was 7,040 KiB. Use question 1028's 64 KiB rounding rule on
   the largest measured footprint. If the maximum changes, update
   `src/dos/rdcuinit.inc` and the tests, build checks and documented
   limits listed in record 0016, section 13.8. There is no extra pool allocation
   for the tool or the calls. Record the measured figures and check
   the bounded settings pass against D34.
4. Package the EXE alongside `RDCUBNCH.EXE` in the DOS distribution
   and its file lists. `scripts/rdcu-package.py` generates the
   shell/image hand-over identity and already hashes the new source
   types and both build scripts. Keep the flag in that identity and
   verify the generated shell and image ids match. There is no
   explicit EXE list in that script.
5. Add the EXE to `pkgfiles` in `src/installer/rdcusetu.c` and
   `tx_name_ok` in `src/installer/rdcuedit.c`, with the benchmark's
   file handling. Exercise install, repair, uninstall and interrupted
   transaction recovery with the extra entry and check transaction
   capacities. Keep the Windows program group as it is.
6. Document the invocation, configured rate, exit codes and scope in
   `docs/using/` and index it with the DOS tools. Update the name list
   with the approved filename and record the D6 collision check (the
   existing Windows `RDCUPORT.PDR` is a different full filename).
   Record the new tool and tests as written new in the source lists
   and the applicable `scripts/arrival` range map, reusing
   `rdcucall.c` in place. No WINUSB ranges or rename entries are
   needed for the new code. Extend `check-switches.py` for the tool's
   `/RATE` and `/?`. There is no new driver setting. Run
   `check-text.py`, `check-settings.py`, `check-switches.py` and
   `check-lists.py --check` with the shared docs and roadmap updates.

The assembled shell retains 23110, 26900, 28982 bytes with serial disabled, with
serial enabled, and with serial and IRQ enabled, respectively, in the
0.10 layout. The 0.8 comparison retains 22414, 26192, 28274 bytes
for the same cases. These are the INIT offsets before DOS paragraph
rounding. The image measurements require the linked release and test
images in both layouts. The PORTS path visits at most two ports, checks
at most 64 tree entries per live port, and copies at most 64 output
bytes. RATE checks at most 12 rates and puts the settings work on the
existing worker.

### Linked sizes and settings pass

The full `scripts/build.ps1 -Target src` build with `DOSJ=16` exited 0
with 90 host-check pass lines. The branch was rebased onto dev with
the DOS UAS slice S3 merged. The build used rdc-usb-core at
`4e47f1d4a81e9598a5a4fa51260c653f34571be5` and
rdc-usb-function-drivers at `29197a025e7df57632920facd8128fc084bcadb1`.
These linked images use API 0.10. The build measured the resident span
including BSS and stack, rounded it up to a 4 KiB page and added 16 KiB
for paging tables in the 8,192 KiB window.

| RDCUCORE.BIN | On disk (bytes) | Resident span (bytes) | With paging (KiB) | Largest pool that fits (KiB) | Margin at 6,976 KiB (KiB) |
|---|---:|---:|---:|---:|---:|
| Release | 1,050,880 | 1,189,488 | 1,180 | 7,012 | 36 |
| Test | 1,052,944 | 1,192,000 | 1,184 | 7,008 | 32 |

The default pool of 3,840 KiB and `RDCU_POOL_MAX` of 6,976 KiB fit in
both images. Under question 1028, rounding the smaller available pool
of 7,008 KiB down to a multiple of 64 KiB gives 6,976 KiB.

In the earlier API 0.10 build, the linked 57,312-byte `RDCUDOS.SYS` reports INIT end offsets of
23,114 bytes with `/NOSER`, 26,904 bytes with serial, and 28,986 bytes
with serial and `/IRQ`. These are 23,120, 26,912 and 28,992 bytes after
paragraph rounding. Each linked offset is four bytes above the
corresponding earlier API 0.10 assembled offset above.

| Build output | Bytes | SHA-256 |
|---|---:|---|
| `RDCUDOS.SYS` | 57,312 | `268902f3b3e96c7d3fcb3b4d28ec7f0ba91dfc3fefa3c3c60f2f9cd43644bd2d` |
| Release `RDCUCORE.BIN` | 1,050,880 | `9a8b8a7d2cc4099449b0298a82dbd06261bd1eba37762dbb62f7d7d139fd352b` |
| Test `RDCUCORE.BIN` | 1,052,944 | `83921341f027ae9e99fab0b83f9bba0057c4ea3e25029da462c160dbcde63e5d` |
| `RDCUSERP.EXE` | 13,566 | `a9ef83decbe767155e67d55d69cb22cf83738ad10ecf279333b0a2ed63a9a9d2` |

The settings pass satisfies D34 by the staged work in section 3.
RATE checks at most 12 rates and wakes the existing worker without a
synchronous USB transfer. In `rdcusrg.c`, `ser_service` visits at most
two ports for settings, with at most one snapshot per port in
`ser_pass`. Each snapshot has one line-setting stage and up to three
control stages for modem, break and flow, followed by bounded purge
bookkeeping. A full control queue returns at the refused stage and
resumes there on a later pass. The existing worker can park across
USB waits and resume on a later call with interrupts restored between
calls. These are code bounds. No elapsed time was measured.

## 6. Tests

- Add a host model in `tests/dos-host` using the real dispatcher and
  serial worker with fake ports and a stub core, following
  `apimodel`, `ctmodel` and `sermodel`. Assert each wire byte,
  including reserved fields and a full name. Cover no area, disabled
  serial, zero/one/two rows, an empty reserved slot, a device outside
  the tree table, an oversized caller buffer with a guard tail,
  exactly enough room, null, one byte short and invalid output spans.
  Check bad arguments, gate failures (including PORTS and RATE from
  an enhanced-mode DOS box), and SMALL with zero retlen and an
  untouched buffer. Run `ser_setup` with `/COM:8` and check COM8
  and COM9. With the default start and BIOS COM1 through COM4 all
  claimed, check COM5 and COM6 and that the BIOS table is intact.
  Check the returned port rows in both cases.
- Check RATE's query and set, both upper rates, rejection without a
  change, wake with identical sequence numbers, unopened and closed
  behavior, `04h`, DTR and flow changes, detach and attach and a
  queued or parked settings pass. Assert the line coding passed to
  the class core, gating before transmit, and that handler fields
  have no new writer. Read `00h` in the interpreter under D43:
  including the same line twice, at wrap, repeated initialization
  before acknowledgement and a set racing a pending initialization.
  Exercise the same publication rule from another line writer. Check
  override retention across stop and restart, APM suspend and resume,
  and Windows hand-over and return. Check `03h` status and the
  `SP_BAUD` encoding in `1Bh` while USB line coding uses the
  override. Test that `D4h` refuses the three codes with zero retlen
  and no forwarding.
  Include altered copies that allow partial writes, truncate the slot
  argument, use `SP_SEQ` for cancellation, advance through a pending
  wrap, omit the worker wake or drop a newer change after a parked pass.
  Each altered copy must fail a named assertion.
- Check bulk IN hold isolation between functions of one device and
  check that bulk OUT, interrupt and control transfers still complete.
  Retry the refused IN after release. In the real-core serial model,
  check failed opens, close before release, removal and rebind, reset,
  a stuck controller and an initial line request that times out. In the
  host controller model, open the CDC function presented after APM
  resume and Windows return and check the first line request and bulk
  IN at the controller boundary.
- Run a host tool formatting and parser test in both builds, as for
  the benchmark. Use fake installation and call answers to check
  exact DRAFT output and exit codes, invalid numeric input, COM-to-slot
  mapping through COM9 in both forms, malformed length, unterminated names, absent/old driver,
  BUSY, SMALL and the one set or query actually sent.
- Run two FT232 guest legs from `tests/dos-host/serrun.py`,
  MS-DOS 6.22 on xHCI and FreeDOS 1.4 on UHCI, each with the rig's
  `usb-serial` device and a fresh overlay. Use the
  rig's UART reservation and FTDI log marker to identify the assigned
  COM. Stage `RDCUSERP.EXE` beside the matched driver pair on the
  overlay. Capture the initial list, set that COM to 115200, read
  INT 14h `AH=03h` with `DX=COM-1`, then list again to verify the
  override survived. Read FOSSIL `1Bh` and check that its last byte
  still encodes the prior handler line. Extend the guest probe with
  status and information operations if needed (new test assembly,
  D43). Call `00h` after those observations and check that it
  cancels the override. Capture AX and check the attached port's CTS
  and transmitter-ready bits with its queue empty, using the rig's
  modem state and a bounded wait. Verify each command's exit code,
  FTDI VID/PID, port number and the configured rate. The host model
  checks the requested USB line coding. If the rig's QEMU exposes a
  USB serial baud trace event, find it with `-trace help`, enable it
  with `-trace enable=EVENT,file=FILE` using the event name and a
  per-leg log, and check the decoded FT232 baud against 115200,
  allowing for bridge divisor rounding. Record the event and observed
  rate or the trace's unavailability. Record each single emulator
  reading in `docs/testing/` and track any reading still owed as the
  roadmap prescribes.
- Extend FNINFO (`fninfo.asm`) and `fnrun.py` in the serving guest
  to check that `0080h` returns the whole port list and `0081h`
  queries the selected slot's target. Check `0082h` and every code
  from `0083h` to `008Fh` answer `RDCU_E_BADFN`. Run the probes
  on the 0.8 comparison pair and expect `RDCU_E_BADFN` throughout
  `0080h` to `008Fh`. On the default build, also check that the
  `D4h` entry answers BADFN for `0080h` to `0082h`.

The single serving-guest FNINFO reading on the default 0.10 pair used
MS-DOS 6.22 on QEMU with UHCI and `--mem vcpi` and exited 0
(`dosr2a-view-fn-ms-vcpi-r3`). INFO reported version word `000Ah`.
Native PORTS and RATE succeeded, with `retlen=64` and `retlen=9600`
respectively. Native `0082h` through `008Fh` and `D4h` calls `0080h`
through `0082h` each returned `AX=0001 status=0001 retlen=0` (BADFN).
The [test record](../testing/dos-serial-view.md#serving-guest-fninfo)
gives the replies. The API 0.8 comparison run and FreeDOS FNINFO
readings are owed under task 14.8-R2. A build with `RDCU_API_V09=0`
has yet to be made.

### New assembly (D43)

The resident INT 14h handler publishes the coalesced line generation after
writing parity and before counting the settings change. The native INT 2Fh
entry uses the bounded caller-request check for the serial range and keeps
its calls on the ordinary worker path. The D4h entry refuses the serial range
before forwarding. FNINFO probes PORTS, RATE and the reserved serial
numbers, taking the RATE slot from the first returned row. Where RDCUWAPI
is loaded, the probe also checks its D4h refusals. The image enters with interrupts masked, including when
it takes a settings snapshot or publishes a RATE override.

The SERTEST guest probe opens a FOSSIL session and initializes its line,
reads INT 14h function 03h for CTS and transmitter status, copies the
19-byte function 1Bh reply and displays its line byte, and sets a new
line with function 00h to exercise cancellation.

## 7. Questions 1190 to 1195

Decided for the draft under the maintainers' standing instruction
(the words as at question 480) by each recommended option, with an
independent review to agree before code is written. User-visible
wording stays DRAFT.

- **1190. The interface slice.** (a) PORTS and RATE at 0.10 on top of
  0.9, with KICK reserved and the comparison layout kept at 0.8.
  (b) Ship all three calls now. Recommended (a) because the rate
  settings path can apply the override without a communications kick.
- **1191. Rows and port selection.** (a) List assigned slots including
  empty ones, use the 32-byte whole reply, and select a visible COM
  number at the command line. (b) List attached devices only and
  select by slot index. Recommended (a) because an application uses
  the assigned COM number and a slot can retain a session without a
  device.
- **1192. Cancellation.** (a) Use the handler's generation with the
  image's acknowledgement and coalesce unacknowledged line sets.
  (b) Increment unconditionally and compare a wrapping counter.
  Recommended (a) because a parked image must still detect an
  line set after any number of calls.
- **1193. Rate and acknowledgement.** (a) Accept the listed rates and
  answer with the configured target for the worker's next eligible
  pass. (b) Accept any dword and wait for a USB completion in RATE.
  Recommended (a) because the worker already owns line programming
  and the set need not wait in the API request.
- **1194. Tool form and budgets.** (a) A transient DOS EXE with a
  fixed 64-byte reply, line output and the help/list/rate forms above.
  (b) A resident helper with a display and its own call machinery.
  Recommended (a) because the existing request path and a two-row
  reply fit the tool's 32 KiB file and 64 KiB runtime budgets.
- **1195. The readings.** (a) Both builds' host, altered-copy and
  size checks, with FT232 guest legs on MS-DOS 6.22 over xHCI and
  FreeDOS 1.4 over UHCI. (b) Repeat the view on every controller and
  DOS combination of the serial rig. Recommended (a) because both DOS
  systems exercise the API and INT 14h paths with the same fixture.
