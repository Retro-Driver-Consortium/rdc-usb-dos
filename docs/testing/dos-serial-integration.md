# DOS serial integration on the build host

What was run for design record 0016, section 13.6 (steps 1 and 2), and
what was read. These are build-host readings.

## What was run

| Item | As read |
|---|---|
| rdc-usb-dos | Working tree based on `f83ad3a44cb64f8606c3c7eb4fcc938160e6340f`, with the changes described in [section 13.6](../design/0016-usb-serial-ports.md#136-steps-1-and-2-as-built) |
| rdc-usb-core | `9c407d0c776d7a483cfdfa2f4e32b4aed5f8dd01`, contract 0.41 |
| rdc-usb-function-drivers | `b0a6d00466df83201af2cb9d6764ef8acffdcc10` |
| Build host | Windows, Open Watcom 2, NASM 3.02 and Python 3.14.4 |
| Commands | Targeted DOS host and image commands from `scripts/build.ps1`, with `DOSJ_TIMEOUT_SCALE=3` for altered copies |

## The checks

| Suite | Passed | Altered copies rejected |
|---|---:|---:|
| `sermodel`, enabled and disabled | 718 / 1 | 22 of 22 |
| `ctmodel`, API 0.8 / 0.9 | 528 / 641 | 242 of 242 / 269 of 269 |
| `ctlink`, API 0.8 / 0.9 | 53 / 53 | |
| `ctpipes`, API 0.8 / 0.9 | 60 / 61 | 5 of 5 for each |
| `test-ctadapt.ps1`, Open Watcom | 417 | 66 of 66 |
| `ser14test.py`, 8086 interpreter | 16,755 | 12 of 12 |
| `shellvec.py` | 20,379 | 60 of 60 |
| `shellapi.py` | 182 | |
| `initroom.py` | 3,580 bytes of room, 4 KiB buffer check passed | |
| `pinread.py` | 15 | |
| `irqshmodel.py` | 31 scenarios | |
| `initmodel.py` | 241 checks, 21 startup option cases, 24 image parameter checks, enhanced-mode INIT and broadcasts | 103 of 103 |
| `bootdmodel.py` | 320 | 20 of 20 |
| `check-settings.py --self-test` | 213 | |
| `check-text.py` | 970 files and 31 self-test cases | |

The enabled serial model made 306 ring copies and 43 parks. The settings
check on the tree found 34 switches, 20 settings and nine sound settings
documented and written or listed.

The serial model filled the core control queue and recorded a completed
shell request with the purge still owed. It advanced the write count
across FFFFh as it added a byte, then read that byte alone on bulk OUT.
The altered copy that purges through the current write count failed
that check. The INT 14h interpreter also submitted a purge and a
subsequent byte with the fake worker deferred. Publishing the boundary
after the purge count failed 27 interpreter checks.

The combined ACM function opened its own bulk pair beside storage in
both descriptor orders. The copy exposing the foreign bulk pair to the
parser failed the combined ACM check. In the split case, the Union named
CDC Data and Call Management named storage. A scratch copy of the pinned
parser that prefers Call Management failed the Union-priority check.
The timer model observed immediate worker entry on `RDCU_TA_SER`.
Removing the wake failed one check on each API version.

## Linked images

The release and test `RDCUCORE.BIN` were compiled and linked on their
own with the build script's image options and padded to the file
length in the headers. Both maps passed the C runtime check.

| Contract image | File bytes | Resident bytes |
|---|---:|---:|
| Release | 936,656 | 1,060,960 |
| Test | 937,408 | 1,061,728 |

The resident length is the header dword at offset 12 minus the link
base at offset 4. It includes BSS and stack. Each resident length
rounds up to 1,064,960 bytes. With 16,384 bytes of paging tables the
8 MiB core window leaves 7,136 KiB for the pool. The configured maximum
of 7,104 KiB fits with 32 KiB to spare in both images.

## Initial controls, request ownership and composite CDC

The targeted serial model and INT 14h interpreter commands from
`scripts/build.ps1` ran with the same core and function-driver pins
and `DOSJ_TIMEOUT_SCALE=3`. The model queued the first byte before
open and ticked deferred work while line coding and modem control
were pending. Bulk OUT carried the byte after the controls completed.
A request taken during a park stayed pending through the old pass;
the next pass answered it. The same held when the timer refused a
request and the shell reused its slot during the park.

The combined ACM used its own bulk pair and the split ACM kept its
Union's pair in either descriptor order. The model read asserted CTS
without a modem delta before the first notification. The INT 14h
interpreter returned the same bits from the image's modem byte and
event counts. The settings check rejected both a documented receive
size of 2,048 bytes and a changed host transfer count.

| Suite | Passed | Altered copies rejected |
|---|---:|---:|
| `sermodel`, enabled and disabled | 739 / 1 | 27 of 27 |
| `ser14test.py`, 8086 interpreter | 16,766 | 12 of 12 |
| `check-settings.py` | 215 self-test cases | |
| `check-text.py` | 970 files and 31 self-test cases | |

Both freshly linked images passed the C runtime and header checks.
The release image was 937,072 file bytes and 1,061,376 resident
bytes. The test image was 937,808 file bytes and 1,062,128 resident
bytes. Each left 32 KiB in the core window with the maximum pool.

## Purge completion and CDC Data alternates

The targeted commands in the build script ran on Windows, with
`DOSJ_TIMEOUT_SCALE=3`. The working tree was based on
`c51e369f1cec288dfc00f79403626d5535edac14`, with the same core and
function-driver commits as above. The DOS image's serial unit compiled
with the image flags for both contract API selections.

With a full control queue and transmit ring, the serial request stayed
pending. The model's nonblocking write accepted a byte immediately
after completion. A byte accepted during a deferred purge survived
the purge, and the worker refused a purge for an absent port. The
altered copy completing the request early left the full ring in place
for the nonblocking write.

Call Management named a nonadjacent CDC Data interface. An ACM with
its own bulk pair bound to that pair, and a split ACM with the same
nonadjacent target was refused. A separate split fixture selected CDC
Data alternate 1 before either bulk pipe opened. Both opens received
the original endpoint descriptor addresses. Omitting the translation
failed the alternate 1 case.

The settings self-test rejected a host answer of 1,024 bytes made
conditional on the debug switch, with the manifest and documentation
held fixed.

| Suite | Passed | Altered copies rejected |
|---|---:|---:|
| `sermodel`, enabled and disabled | 754 / 1 | 30 of 30 |
| `ser14test.py`, 8086 interpreter | 16,766 | 12 of 12 |
| `check-settings.py` | 216 self-test cases | |
| `check-text.py` | 970 files and 31 self-test cases | |

## CDC Union reservations and timer refusal

The working tree was based on `3a9ce6a244359187f1f99fa7012fd5c96dd437e9`
with the same core and function-driver commits.

The serial model ran a combined ACM on interface 1 beside a CDC control
interface of subclass 06h whose Union names interface 2. In both descriptor
orders the ACM opened its own endpoints. Limiting reservations to ACM
controls made this case fail.

NASM assembled the INT 14h path with the resident request loop and timer
entry for both contract API selections. The interpreter closed the gate
before the first timer call, after the image took the request, and on the
same tick that completed the request. A call made while the old pass still
held the slot preserved every byte of the old request. When the gate
reopened, the old pass retired before the new request was published.
Waiting INT 14h calls 01h and 02h in BIOS and FOSSIL modes returned with
AH bit 7 as soon as the gate refused a timer call after the image took
the request. The image kept the slot and the request bytes. Altered
copies that kept waiting failed. The interpreter also checked the
legacy request kinds' loop and return flags.

The settings self-test rejected a fixed serial answer moved under
`#if 0` or inside the debug-switch branch. The tree check found 34 switches,
20 settings and nine sound settings.

| Suite | Passed | Altered copies rejected |
|---|---:|---:|
| `sermodel`, enabled and disabled | 758 / 1 | 31 of 31 |
| `ser14test.py`, 8086 interpreter | 16,766 | 12 of 12 |
| `ser14test.py`, 386 request loop | 25 scenarios | 5 of 5 |
| `shellapi.py` | 182 checks | |
| `initroom.py` | 3,540 bytes of room, 4 KiB buffer check passed | |
| `check-settings.py` | 218 self-test cases | |
| `check-text.py` | 970 files and 31 self-test cases | |

The enabled serial model made 301 ring copies and 49 parks. The normal
and forced INIT-failure shells assembled for both API selections. The
serial image unit compiled with the image flags for both selections.

## Changes on an open port and BIOS wait deadlines

The working tree was based on `3c9ce6f435b22d09b8b1d0ddb845b570e4273bf1`,
with the same core and function-driver commits and `DOSJ_TIMEOUT_SCALE=3`.

The serial model parked on line coding and modem control for a port
already open with bytes queued. A deferred tick during each transfer
left the bytes queued. All bytes went out after both changes. The
combined ACM kept its own bulk pair when another CDC function's Union
named the adjacent Data interface as its second subordinate, and when
the same Union put that interface in the master position and moved
the control interface to the list. Both cases ran in both descriptor
orders. With a break active and output held by an incoming XOFF, the
change from FOSSIL 05h ended the break and kept the hold. BIOS 00h
released the queued byte. The enabled model made 302 ring copies and
60 parks.

The 386 interpreter ran the serial handler with the resident request
loop and timer for both API selections. With the slot still taken at
the deadline, BIOS 01h and 02h both returned with AH bit 7 and the
request bytes intact. The next call retired the old pass before
publishing its own. FOSSIL calls kept waiting for the same late
completion. A BIOS pass completing on the deadline supplied room or
a byte to the waiting call. A BIOS 00h pass could also finish after
the deadline. The 8086 interpreter checked the flow byte published
by 05h while ending a break and by the following BIOS 00h.

The settings check rejected a test-only arm shadowing a fixed serial
answer and rejected removal of both answers and their list entries
while the class pin still listed the serial core. The tree check
found 34 switches, 20 settings and nine sound settings.

| Suite | Passed | Altered copies rejected |
|---|---:|---:|
| `sermodel`, enabled and disabled | 786 / 1 | 34 of 34 |
| `ser14test.py`, 8086 interpreter | 16,826 | 14 of 14 |
| `ser14test.py`, 386 request loop | 39 scenarios | 7 of 7 |
| `shellvec.py` | 20,379 | 60 of 60 |
| `shellapi.py` | 182 | |
| `initroom.py` | 3,530 bytes of room, 4 KiB buffer check passed | |
| `pinread.py` | 15 | |
| `irqshmodel.py` | 31 scenarios | |
| `irqalter.py` | | 105 of 105 |
| `initmodel.py` | 241 checks, 21 startup option cases, 24 image parameter checks, enhanced-mode INIT and broadcasts | 103 of 103 |
| `bootdmodel.py` | 320 | 20 of 20 |
| `check-settings.py` | 220 self-test cases | |
| `check-switches.py` | 39 self-test cases | |
| `check-text.py` | 970 files and 31 self-test cases | |
| `arrival.py check` | 73 WINUSB 1.2 files, 14 snapshot files and 104 provenance rows | |
| `arrival.py self-test` | 17 snapshot and 21 provenance cases, range-map self-test passed | |

Both shell variants and their forced INIT-failure counterparts
assembled. The shell's resident end grew by 8 bytes in both API
selections. The normal files grew by 16 bytes to 51,920 and 52,976
bytes respectively. The forced INIT-failure files measured 51,984
and 53,040 bytes respectively, as in the baseline.

The release and test images for both API selections linked, passed
the C runtime map check and fit with the default and maximum pools.
Each grew by 16 file bytes and 16 resident bytes against the same
build with the earlier serial glue.

| API | Contract image | File bytes | Resident bytes |
|---|---|---:|---:|
| 0.8 | Release | 935,232 | 1,059,536 |
| 0.8 | Test | 935,936 | 1,060,256 |
| 0.9 | Release | 948,288 | 1,086,224 |
| 0.9 | Test | 948,992 | 1,086,928 |

## Transmit completions and parked waits

The working tree was based on `1d7869b7a1808646e14d7be82d3f95484ec03eb1`
with the same core and function-driver pins. The targeted commands
from `scripts/build.ps1` used `DOSJ_TIMEOUT_SCALE=3`.

The DOS glue kept the transmit ring full through a refused submit
and a failed transfer on the pinned CDC engine. It retried the bytes after pipe reset.
The model suspended the port during the pull and read the same payload
on resume. It also let a successful completion win the cancellation
race after a transmit purge. The completion left the later byte
queued. A flow-only transfer advanced the read count by zero, and a
transfer with a flow prefix advanced it by the payload alone. A normal
completion moved the read count across FFFFh. Removal during bulk OUT
left the next session with an empty ring.

With a break active, FOSSIL 05h produced one CDC control transfer,
SEND_BREAK with value zero. A stalled SET_LINE_CODING ended and the
port sent its queued byte. The full-control-queue purge cases changed
the modem lines in the same snapshot to make the purge wait for a
slot.

The real request loop ran BIOS and FOSSIL 01h, 02h and 08h on both
API selections. An absent or replaced port ended each parked wait.
At the BIOS deadline, an unclaimed request was withdrawn and a taken
one was left intact. An older pass retiring at the deadline did not
publish a new request. With room already available, BIOS 01h accepted
the byte both when its pass finished within the time-out and when the
time-out stopped the wait. The shell reported no room and no
transmitter-empty bit for a full ring in flight. A flow-only transfer
kept the transmitter-empty bit clear until it finished. The assembled request
loop fixture shrank from 4,272 to 4,268 bytes for API 0.8 and measured
4,348 bytes for API 0.9 before and after the change.

The settings check rejected `01024` as the host receive size. The
descriptor fixtures passed with the descriptor types, CDC classes
and Union subtype named in the walk.

| Suite | Passed | Altered copies rejected |
|---|---:|---:|
| `sermodel`, enabled and disabled | 799 / 1 | 38 of 38 |
| `ser14test.py`, 8086 interpreter | 16,826 | 14 of 14 |
| `ser14test.py`, 386 request loop | 73 scenarios | 13 of 13 |
| `shellvec.py` | 20,379 | 60 of 60 |
| `shellapi.py` | 182 | |
| `initroom.py` | 3,530 bytes of room, 4 KiB buffer check passed | |
| `pinread.py` | 15 | |
| `irqshmodel.py` | 31 scenarios | |
| `irqalter.py` | | 105 of 105 |
| `initmodel.py` | 241 checks, 21 startup option cases, 24 image parameter checks, enhanced-mode INIT and broadcasts | 103 of 103 |
| `bootdmodel.py` | 320 | 20 of 20 |
| `poolsplit.py` | Default, least and most each fit | |
| `check-settings.py` | 221 self-test cases, 34 switches, 20 settings and nine sound settings | |
| `check-switches.py` | 39 self-test cases, 61 switches of 10 programs | |
| `check-text.py` | 970 files, 31 tree-check cases and 32 standalone self-test cases | |
| `arrival.py check` | 73 WINUSB 1.2 files, 14 snapshot files and 104 provenance rows | |
| `arrival.py self-test` | 17 snapshot and 21 provenance cases, range-map self-test passed | |

The enabled serial model made 322 ring copies and 43 parks.

The four images linked with the ASM4242 SMBIOS route selected by the
build script because the pinned core carries it. All four passed the
C runtime map, image header and pool checks.

| API | Contract image | File bytes | Resident bytes |
|---|---|---:|---:|
| 0.8 | Release | 937,584 | 1,061,904 |
| 0.8 | Test | 938,336 | 1,062,656 |
| 0.9 | Release | 950,640 | 1,088,576 |
| 0.9 | Test | 951,392 | 1,089,344 |

The page-rounded resident sizes are 1,064,960 and 1,089,536 bytes.
With another 16,384 bytes for the page tables and the maximum pool
of 7,104 KiB, the core window has 32 KiB and 8 KiB to spare
respectively. The normal shells were 51,920 and 52,976 file bytes.
The forced INIT-failure shells were 52,000 and 53,056 file bytes.

## Serial admission and effective receive settings

The working tree was based on `bc5c23de2b0d019b4eb11d5cbe2efc6ec41740ea`,
with the same core and function-driver commits. The targeted host
commands and the release and test image commands from
`scripts/build.ps1` ran with `DOSJ_TIMEOUT_SCALE=3`.

With no serial area, two live ports, or both absent sessions reserved
for other devices, the serial row logged the declined function and
opened no pipe. The class presentation report used by API 0.9 returned
zero claims with ownership proved. A remembered device took its own
port when it returned. Binding before the decline opened pipes, and
reporting the decline as an ordinary error left ownership unproved.
Both altered copies failed.

The settings check refused a catch-all before the serial answers and
a test-only arm that could also answer the serial names. It refused
zero transfers even with matching documentation because the pinned
core substitutes eight. It also refused 1,025 bytes with matching
documentation because the core rounds down to whole bulk packets.
The earlier checker accepted those cases.

| Suite | Passed | Altered copies rejected |
|---|---:|---:|
| `sermodel`, enabled and disabled | 807 / 1 | 40 of 40 |
| `ctlink`, API 0.8 / 0.9 | 53 / 53 | |
| `ctpipes`, API 0.8 / 0.9 | 60 / 61 | 5 of 5 for each |
| `test-ctglue.ps1`, Open Watcom | 181 | 32 of 32, including three time-outs |
| `audsize.py --alters` | 26 audio and four MIDI modules, three reader checks | 4 of 4 |
| `check-settings.py` | 226 self-test cases, 34 switches, 20 settings and nine sound settings | |
| `check-text.py` | 970 files, 31 tree-check cases and 32 standalone self-test cases | |
| `arrival.py check` | 73 WINUSB 1.2 files, 14 snapshot files and 104 provenance rows | |
| `arrival.py self-test` | 17 snapshot and 21 provenance cases, range-map self-test passed | |

The enabled serial model made 322 ring copies and 43 parks. The four
images passed the C runtime map, header and pool checks with the ASM4242
SMBIOS route.

| API | Contract image | File bytes | Resident bytes |
|---|---|---:|---:|
| 0.8 | Release | 937,696 | 1,062,016 |
| 0.8 | Test | 938,448 | 1,062,768 |
| 0.9 | Release | 950,752 | 1,088,688 |
| 0.9 | Test | 951,504 | 1,089,456 |

With the maximum pool and the page tables, API 0.8 left 32 KiB and
API 0.9 left 8 KiB in the core window.

## Transmit stop after five seconds without a pull

These checks used the working tree based on
`bc5c23de2b0d019b4eb11d5cbe2efc6ec41740ea` and the same pinned cores.

The pinned core reports zero bytes sent both for cancellation and for
a stall that wins the race with a purge. After the last reset, that
stall can leave the pipe halted with no further completion. The worker
uses the five-second interval in section 13.6 to detect both ways the
pipe can exhaust its resets and the stall that wins the purge race.

The serial model read the stopped bit at 4,999 and 5,000 ms, including
across clock wrap. It exercised an outstanding transfer for a minute,
XOFF, low CTS, parked settings, an empty ring, a purge, a resumed pull
and a new session. The INT 14h model exercised functions 01h on a full
ring and 08h with the bit already set, including with a pass already
parked, and with the bit set during or as the pass answered. A stopped
empty ring did not report all sent. In both modes, 02h still received
its byte.

| Suite | Passed | Altered copies rejected |
|---|---:|---:|
| `sermodel`, enabled and disabled | 876 / 1 checks | 42 of 42 |
| `ctmodel`, API 0.8 / 0.9 | 528 / 641 checks | 242 of 242 / 269 of 269 |
| `ctlink`, API 0.8 / 0.9 | 53 / 53 checks | |
| `ctpipes`, API 0.8 / 0.9 | 60 / 61 checks | 5 of 5 for each |
| `test-ctglue.ps1`, Open Watcom | 181 checks | 32 of 32, including three time-outs |
| `ser14test.py`, 8086 interpreter | 16,826 checks | 14 of 14 |
| `ser14test.py`, 386 request loop | 113 scenarios | 14 of 14 |
| `initmodel.py` | 241 checks, 21 startup cases, 24 image parameter checks, enhanced-mode INIT and broadcasts | 40 / 5 / 3 / 55 |
| `check-settings.py` | 226 self-test cases, 34 switches, 20 settings and nine sound settings | |
| `check-text.py` | 970 files, 31 tree-check cases and 32 standalone self-test cases | |
| `arrival.py check` | 73 WINUSB 1.2 files, 14 snapshot files and 104 provenance rows | |
| `arrival.py self-test` | 17 snapshot and 21 provenance cases, range-map self-test passed | |

The enabled serial model made 347 ring copies and 61 parks.

| API | Contract image | File bytes | Resident bytes |
|---|---|---:|---:|
| 0.8 | Release | 938,176 | 1,062,512 |
| 0.8 | Test | 938,912 | 1,063,248 |
| 0.9 | Release | 951,216 | 1,089,168 |
| 0.9 | Test | 951,968 | 1,089,936 |

All four images passed the C runtime map, header and pool checks.
With the maximum pool and the page tables, the API 0.8 images left
32 KiB in the core window. API 0.9 left 8 KiB in release and 4 KiB
in the test build.

## First attachment, timer receive wake and request layout

The working tree was based on `8ca7ffeb0e0297060837fd1426decf26b5026e7f`,
with the core and function-driver pins listed above. The targeted
commands from `scripts/build.ps1` used `DOSJ_TIMEOUT_SCALE=3`. The serial model,
settings check and text check were rerun on the working tree based on
`4d0cf7855051ffb28fc36d6e831837ab6f9aba32`.

The model probed both COM numbers before any attachment. The first
ACM took COM1. The first worker pass sent DTR and RTS with the
request slot free, and the open session delivered the first byte.
After removal, both remembered sessions still caused an unrelated
ACM to be declined. An altered copy that reserved both numbers after
the probe failed.

A full receive ring kept the timer from waking the worker. After the
reader advanced the ring's count, the timer set the wake flag with
the request slot free. The worker kicked reception and the next
deferred tick delivered the held bytes. The altered copy without the
timer wake failed. A separate worker request exercised publication
of held bytes from `UcPortWork`. The C layout assertions used the
assembly equates for the request's size and fields. Changing the
assembly status offset failed its C assertion. Replacing the request
size's numeric operand with `12 + 1` failed the layout parser.

The settings check refused a documented and answered size of 17,408
bytes, which is a whole number of bulk packets but exceeds the
adapter's 16,384-byte limit. It also refused an assignment that
replaced the fixed answer with the default after dispatch. It accepted
preincrement and compact spacing in the host cache loop.

| Suite | Passed | Altered copies rejected |
|---|---:|---:|
| `sermodel`, enabled and disabled | 886 / 1 checks | 46 of 46 |
| `ser14test.py`, 8086 interpreter | 16,826 checks | 14 of 14 |
| `ser14test.py`, 386 request loop | 113 scenarios | 14 of 14 |
| `initmodel.py` | 241 checks, 21 startup cases, 24 image parameter checks, enhanced-mode INIT and broadcasts | 40 / 5 / 3 / 55 |
| `shellapi.py` | 182 checks | |
| `initroom.py` | 3,530 bytes of room, 4 KiB buffer check passed | |
| `poolsplit.py` | Default, least and most each fit | |
| `check-settings.py` | 229 self-test cases, 34 switches, 20 settings and nine sound settings | |
| `check-switches.py` | 39 self-test cases, 61 switches of 10 programs | |
| `check-text.py` | 970 files, 31 tree-check cases and 32 standalone self-test cases | |
| `arrival.py check` | 73 WINUSB 1.2 files, 14 snapshot files and 104 provenance rows | |
| `arrival.py self-test` | 17 snapshot and 21 provenance cases, range-map self-test passed | |

The enabled serial model made 351 ring copies and 61 parks.

| API | Contract image | File bytes | Resident bytes |
|---|---|---:|---:|
| 0.8 | Release | 938,304 | 1,062,640 |
| 0.8 | Test | 939,056 | 1,063,392 |
| 0.9 | Release | 951,360 | 1,089,312 |
| 0.9 | Test | 952,112 | 1,090,080 |

All four images used the ASM4242 SMBIOS route and passed the C runtime
map, image header and pool checks. With the paging tables and maximum
pool, API 0.8 left 32 KiB in both builds. API 0.9 left 8 KiB in release
and 4 KiB in the test build. The normal shells measured 51,920 and
52,976 file bytes. The forced INIT-failure shells measured 52,000 and
53,056 file bytes.

## Not run

The full build and guest readings. Installing the handler from INIT
remains step 2b. The arrival check had no source checkout for the
two WINUSB 1.2 source hashes recorded for ranges only. Record 0041
keeps the DOS range map as provenance, so its old destination
comparison is disabled.

## Step 2b, resident DOS shell and image startup

The shell and the release and test images were assembled or linked for
API 0.8 and 0.9 against core commit
`9c407d0c776d7a483cfdfa2f4e32b4aed5f8dd01` (contract 0.41) and class
commit `1c21f9dfda9ca5b8ddeea3ac2cc36dd0858a5864`. The NASM symbols
`ser_part`, `irq_part`, `resident_end` and `initbuf` give the resident
sizes and INIT buffer room recorded in design record 0016, section 13.7.
The default shell takes the internal 4 KiB buffer path.

The INT 14h interpreter checked that calls made with `in13` set and
`req_i13` clear used the rings. It also checked ring-only calls with
`ho_pass` set and each of `ho_on`, `rst_on` and `stop_run` set in
turn, with counts of 1 and 2 for `stop_run`. The interpreter checked
live flags at the previous handler and AH=80h for a zero vector. The
386 suite ran the shell's request loop and timer. The shell model
observed a count of 2 during the nested stop and 1 in the BIOS's
suspend call and during the start. The count returned to 0 after a
returning suspend, a refused suspend with a late stop, and an unseen
resume.

The INIT interpreter checked both API layouts. It observed the image
entry selector and the parameter addresses at INIT, the resident end
pointer in the DOS request packet, the COM assignments, malformed
switches followed by recognized switches, the serial loading line and
its suppression, and vector installation and restoration. The real
DOS loader refused the old mark and closed the file. The USB boot
loader refused the old image mark and passed zero serial addresses
with the current mark. In all four images, the linked INIT entry
returned 1 for an old parameter mark and reached its first image
state write with the current mark. Removing the check let the old
mark reach the write in each image. The image startup model observed
the real serial registration callback with and without `/NOSER`.

| Host suite | Cases or checks | Altered copies rejected |
|---|---:|---:|
| INT 14h (`ser14test.py`, 8086 interpreter) | 17,392 | 20 of 20 |
| INT 14h (`ser14test.py`, 386 request loop) | 113 scenarios | 14 of 14 |
| Serial image worker (`sermodel` enabled / disabled) | 886 / 1 | 46 of 46 |
| INIT serial options, header and vectors | 32 per API layout | 11 of 11 per layout |
| INIT hand-over and stop | 315 | 45 of 45 |
| INIT startup options | 21 cases | 5 of 5 |
| INIT image parameters | 24 | 3 of 3 |
| Enhanced-mode INIT and broadcasts | Passed | 55 of 55 |
| Shell vectors (`shellvec.py`) | 20,503 | 67 of 67 |
| Shell programming interface (`shellapi.py`) | 182 | 16 of 16 production BADFN checks detected the enabled default |
| INIT buffer (`initroom.py`) | Internal 4 KiB path | |
| Pin readers (`pinread.py`) | 16 | |
| IRQ shell (`irqshmodel.py`) | 31 scenarios | |
| Controller IRQ model and alterations | 544 | 105 of 105 |
| Programming interface compatibility (`wapitest.py`) | 362 per run, four runs | 40 of 40 per run |
| DOS boot disk (`bootdmodel.py`) | 320 | 20 of 20 |
| Contract image (`ctmodel`, API 0.8 / 0.9) | 534 / 647 | 243 of 243 / 270 of 270 |
| USB boot loader (`ldrtest.py`) | 124 | 149 of 149 |
| Linked image init (`ldrtest.py --image-entry`) | 8 mark cases across four images | 4 of 4 |
| Loader test work directory (`ldrworktest.py`) | 1 overlapping-copy case | |
| HID host (`hidhostmodel`) | 43 | |
| Controller selection (`hidemodel`) | 504 | 10 of 10 |
| Boot disk selection (`bmmodel`) | 185 | 83 of 83 |
| Raw disk reads and writes (`rwmodel`) | 114 | 9 of 9 |
| Disk hold (`holdmodel`) | 60 | |
| Pool split (`poolsplit.py`) | 3 configurations | |

The text, settings, switches and key log checks passed with 31, 229,
39 and 38 self-test cases, respectively. The key log check read 264
source files. The range engine passed 88 checks. The DOS map records
twelve step 2b edits, with nine insertion anchors previously checked.
The full boot range comparison needs the pinned WINUSB 1.4-pre boot
sources, which were absent from the candidate folder.

The API 0.8 release and test images are 938,864 and 939,616 file bytes
and leave 7,136 KiB for the pool in either build. The API 0.9 pair is
951,936 and 952,688 file bytes and leaves 7,108 KiB in either build.
All four pass the default and maximum pool checks and carry the
`RDP2` mark.

All readings here are host checks. The DOS guest readings through the
step 4 bridges and the Windows and APM readings of step 5 remain due.

## Step 2b in a guest

**Emulator readings, in QEMU, single,** on MS-DOS 6.22 and FreeDOS 1.4, of
`scripts/build.ps1 -Target src` at `b18a8dc1` (exit 0; rdc-usb-core `9c407d0c`,
rdc-usb-function-drivers `1c21f9df`): `RDCUDOS.SYS` 56,112 bytes, SHA-256
`704733abda58ee9f9168703296ee223290a16590faba2d0f101f4d049d25defd`;
`RDCUCORE.BIN` 938,912 bytes,
`065379b50f6f5a72ae6b9d8555025724abebd7bc3271be001a2eb13dabd5d320`;
`RDCUTRDO.EXE` 64,546 bytes,
`160284bafd1d899f7622d26458a9eda3ce769ddac9c186d6720e6e6b5c8ab7eb`. No USB
serial device is attached in these readings: what they hold is that the
resident handler, its hook and INIT's new order leave the rest of the driver
as it was.

| Reading | Systems and controllers | Result |
|---|---|---|
| CD drive, `cdrun.py --scenario basic` | MS-DOS 6.22 xHCI; FreeDOS 1.4 OHCI | 25 of 25 each |
| Storage, `hostrun.py --part 5` | MS-DOS 6.22 EHCI; FreeDOS 1.4 xHCI with VCPI | 52 of 52 each |
| Keyboard, `--part 6`, the keys read from QEMU's capture | MS-DOS 6.22 UHCI; FreeDOS 1.4 xHCI | 37 of 37 each |
| Mouse, `--part 7` | MS-DOS 6.22 UHCI; FreeDOS 1.4 xHCI | 42 of 42 each |
| The DOS tool, `toolrun.py` | MS-DOS 6.22 UHCI; FreeDOS 1.4 xHCI | every check; the tree with no port count |
| The interface, `fnrun.py --calls` | MS-DOS 6.22 UHCI | every check |
| No such device, `nodevrun.py` | MS-DOS 6.22 UHCI; FreeDOS 1.4 xHCI | every check |
| APM, `apmrun.py --fake` | MS-DOS 6.22 UHCI; FreeDOS 1.4 xHCI | 67 of 94 and 74 of 105; every other check could not run |
| Restart, `rstrun.py` | MS-DOS 6.22 UHCI; FreeDOS 1.4 xHCI | 41 of 52 each; every other check could not run |

The checks that could not run are the APM and restart rigs' checks of typed
keys, which still ask the driver's log for key events (design record 0003,
the rigs' table): each command they type was seen answered on the screen.

The loading line `RDCUDOS: USB serial ports as COM1 COM2` was on the screen in
every reading. In the log at port `E9h` its pieces can come between lines that
the image drains, since the shell prints the number of each port in turn.

A class core's line now ends in the log: no line of the HID or storage core ran
on into the next. Not read: a USB serial device (step 4), the switches
`/NOSER` and `/COM:n`, Windows and a suspend with an open port (step 5).

For design record 0016, section 14.4, the host checks read the 0.12 and
0.8 version answers, staging discovery with the worker running and
stopped, and refusal of the unassigned serial numbers and the exchange
at D4h and in the image. The shell checks read exact status and reply
length, untouched payload, preserved registers and flags, and the
stopped and running answers to a valid staged request. Altered copies
that omit a validation check, forward the exchange at D4h, enter the
image from discovery, or serve the exchange in 0.8 each fail. No guest
was run.
