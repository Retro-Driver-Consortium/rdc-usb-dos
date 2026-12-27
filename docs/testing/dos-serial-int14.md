# INT 14h for the USB serial ports, on the build host

Build-host readings for design record 0016, sections 12 and 14.4. This record contains no guest readings.

## What was run

| Item | As read |
|---|---|
| This repository | Branch `wt/ser3`: `src/dos/rdcui14.inc`, `tests/arith/ser14test.py`, `tests/arith/i86.py` (its `Machine`) |
| WINUSB 1.4-pre | Read for the comparison only (record 0016, section 12.5): `src/dos/winstor.asm` `277f5414891a80828c2f5430ae0524eff49812cc96e7d9c799bc9e37f302cf9b`, `src/core/userial.c` `84fb25209e521af43dbf9c7acc53062b77df329f33b1dbf00149b8ee7b05656b` |
| The include's size | 3,614 bytes from NASM's listing of the test's assembly: the area 1,680, the handler and its data 1,934 |

## The checks

| Check | Read |
|---|---|
| `tests/arith/ser14test.py` (Python 3.14, NASM 3.02, on the first build host) | `i86.py`'s two self-tests 0 failures; 15,203 checks, 0 failures; 11 altered copies, each refused |
| The same under Linux (Python 3.14, NASM 3.01) | The same counts, 0 failures, 11 refused |
| `tests/arith/arvec.py test16` on `i86.py`'s `CPU`, unchanged by this step | 9,136 checks, 0 failures |

The altered copies and the checks each failed:

| Copy | Checks failed |
|---|---|
| S2: a FOSSIL receive's wait not ended by the device's going | 12 |
| S3: the session's lines not counted at its open | 28 |
| S4: the information's line always 9,600 8N1 | 2 |
| S5: the two directions of XON and XOFF one bit | 2 |
| S6: `04h` empties no ring | 3 |
| O1: the transmit count written before its byte | 1,250 |
| O2: the receive count written before its byte is read | 617 |
| O3: a setting counted before it is written | 4 |
| O4: the block's write count written in two halves | 49 |
| O5: the block's write count published before its bytes, and written again after them | 30 |
| O6: the transmit count moved past the ring and put back before the byte | 1,250 |

The cases are listed in record 0016, section 12.6. The cases of 256 events between two calls were run once, outside the test, with the fake image's channels moved on at every event: 4 of their checks fail, so that they show the rule of section 12.1. Of rdc-usb-class-drivers' record 0013, section 8, compatibility list, the image's own part of a removal (the session closed once, DTR dropped by that close) is the worker's and is not run here; the handler's part, the waiting call ended, is.

## Ownership, S2b

The ownership fixture first read BADFN with zero result length for
a fresh take. The image fixture found that the worker did not
acknowledge the reset. Both fixtures passed after the handler and image
changes.

The numbered fixture covered every owned reply with both DOS mode
bits, caller registers and flags, and writes. It covered a portless
scan that skips the owned slot and serves a second FOSSIL slot, and
chaining for a BIOS-claimed or unmatched numbered call. The ordinary
vectors passed in both API profiles.

The exchange fixture covered a take over an open DOS session, a
competing take, stale and late releases, read-only status, lease hold
and renew, token wrap and skip, and independent purge coalescing. It
supplied the ready marker to exercise conditional re-take and used a
generation change to exercise the ABSENT reply. The assembled multiplex
entry also returned the expected take, hold and release replies.

The image fixture read RX refusal before the reset snapshot, application
of both purge counts, and close with the release counts applied. The five
ownership alterations were caught by the checks for numbered dispatch, an
extra settings writer, stale release, lease clear and the flow baseline.

S2b stopped at the ownership boundary. No guest job or full build was
run for S2b.
The linked two- and four-port sizes are in
`dos-serial-decoder-measure.md`.

## Transfer, S2c

The first transfer checks received BADFN before the handler was
implemented. The assembled entry then accepted a TX prefix once
across FFFFh, resumed from the unsent suffix and returned RX data
with a status byte at both edges of the staging span. The receive
callback on the pinned core exposes data and aggregate line state
separately. The returned status for these bytes was zero, meaning
unknown attribution. Tests with known byte or span attribution
remain open.

The exchange checks covered settings count wrap, an identical DCB,
one outstanding settings publication, separate manual staging,
saved DCB replay with the new token, both purge acceptance
channels, acknowledgement against the last returned channels,
and the initial boundary. The request checks covered a refused
or untaken request, unsafe DOS, a turn spent on an owed start,
a nested numbered reply, a request left TAKEN and a replacement
before publication. Publication probes tested interrupt exclusion
at the settings, purge, ring, result and request writes. The
image checks covered applied reset counts, stale completions,
coalescing 256 COMM overrun and CTS events, and echoed wakes for
ports that received a serial pass. The shell also preserved a new
publication for a port whose older wake was echoed in the same turn.

The transfer alterations were caught by the checks for stale
admission, publishing the TX count before the bytes, replaying
an accepted prefix, consuming RX on replacement, and accepting
an acknowledgement from the wrong channel value. The image
alterations that echoed a wake before a pass or echoed every
port were both caught.

## Transfer guards

The build-host checks drove stop and attachment change together during
a transfer's optional turn. The old token returned AWAY. Replacement
and removal without a stop returned ABSENT. All three left the data
positions, controls and event acknowledgements untouched. The numbered
send, receive and peek checks qualified the attachment at the end of a
pass. Send still reported the byte committed before a later departure,
and no reply acknowledged the later attachment's events.

A parked settings turn received an RX callback after purge publication
and before it captured the purge. The callback refused the data. The
ring-only exchange withheld RX until the applied count caught up and
could still accept TX. Returning pairs reduced the cached USER free
space before the next pass calculated receive pressure. Independent
line notices still use the existing event bank. The associated RX status path is covered below. Its class producer
is still owed in section 14.10.

STATUS recorded the channels returned and left the accepted mirror
unchanged. The next TRANSFER accepted those channels even with a newer
occurrence pending. Replay on an ordinary or already replayed token
returned BADARG before any optional turn or guarded publication. Deferred
replay retained its authorization. TAKE and conditional re-take refused
unused TX or RX operands with zero length and unchanged payload.

With and without /IRQ, an idle turn with only InDOS set could hand the
serial wake to the timer. A critical-error idle turn preserved the
wake and TAKEN request. An assigned and present slot lacking a binding
did not echo its wake beside a serviced slot, and a full control queue
kept the deferred modem wake.

The full INT 2Fh exchanges preserved caller registers and FLAGS and
published RXRD and TXWR after their bytes, then result bytes, length
and status in order. An interrupt queued during publication ran after
IRET. The committed backing bytes survived the later attachment change,
and reentry then saw the ended token. The early TX-count alteration
advanced the count just once, before its bytes. The settings vector
checked the newest staged DCB at the resident port.

The linked sizes and the contiguous masked-window readings are in
`dos-serial-decoder-measure.md`.


## Ownership lifecycle

The resident fixture enters the serial exchange, numbered INT 14h,
INT 08h and chained INT 2Fh 1605h and 1606h. A refused stop and a
fence without detach preserve the live token. When a stop detaches
the port and returns an intermediate reply, RELEASE, IRQ0 and both
broadcasts observe the edge. A timeout followed by a confirmed
restart allows a conditional re-take if the Windows session is
still current. Physical removal takes precedence over planned Gone.

The attachment fixture detaches both devices at stop and reattaches
them in reverse order. It checks ready publication, a changed
serial, a replacement at the stopped path, a nonserial replacement
and a matching device without a usable interface. A fenced
controller has no discovery deadline. An enumerating controller
keeps the stopped identity until the deadline. An unconfirmed
identity is discarded at that deadline or at a failed restart.

The broadcasts end held and unheld owners in both mode paths and
invalidate stopped tokens before readiness, after readiness and
during conditional TAKE. They preserve a deferred closed baseline
and the ordinary purge publications. The chain fixture checks the
preceding handler's general-register outputs, the caller's mode
and restored interrupt flags, including a local start refusal.
A serviced TRANSFER rejected on return has the full terminal
BUSY result with no worker-ran bit. Numbered entry during a pass
contests a second owned slot and leaves an unowned slot unavailable.
Nested numbered entry during ordinary dispatch leaves loss pending.

The three arena results distinguish an owned root, a freed,
reused or coalesced root, and an inconclusive chain. The extent
checks reject both wrapping links and a nonwrapping oversized
terminal block. Read probes cover links to video, an EMS frame
and ROM. An inconclusive primary scan leaves both the hold and
contest timestamp intact without reading the parent PSP. The
resumable cases change the arena head, current PSP and block
count, and check duplicate IRQ0 admission. Alternating busy and
safe ticks retain the cursor and first pass without reading headers
during busy ticks. The contest expires on tick 92 from proof even
when DOS is busy on that tick. The terminal cases change a root behind
the cursor in each direction. Altered copies fail the named checks
for cursor retention, the two-pass hash and count comparison, the
terminal dead and live root rechecks, and the refusal to keep
partial evidence without a qualified current PSP. The expiry cases
check ticks 91 and 92 from the conclusion, including wrap. INIT cases
exercise a qualified current PSP location, a mismatch, carry
set and an offset that would wrap. The current PSP location
on supported DOS guests remains to be read.

The linked size and timing measurements are in
`dos-serial-decoder-measure.md`.


## Associated RX status, S2e

The pinned class parses an FTDI packet with two in-band status bytes
and a three-byte data span. At the DOS boundary the associated event
precedes delivery with the occurrence identifier and offset. With one
free slot the first byte wraps RXWR. A zero admission holds offset one
and the next retry delivers the suffix at that offset with the same
identifier and no repeated event. The publication check observes data
and status at RXWR, including a span with a filtered XOFF and plain
payload reusing a slot that held attributed data. An independent
overrun remains a separate event.

The pinned class drops a pending suffix on purge. An ownership reset
with the port open and an ordinary close each clear nonzero status
while a suffix is queued. Reopen delivers none of the closed session's
suffix. Altered copies isolate occurrence and offset, status
publication, the class purge, and each clear. Resident TRANSFER reads
attributed pairs across ring wrap and from the last of four ports.

Both INIT port counts preserve valid staging when the status range
alone crosses A0000 or live INIT code. The copied arena tail survives
zeroing, which precedes publication of both addresses. INIT and
resident entry cases refuse a pointer MAILBOX frame in the arena walk
tail with staging alone and with the sideband. The legacy request and
cached INFO paths refuse the same intersection. The image refuses
legacy payloads intersecting either reservation and accepts adjacent
spans. The HMA cases admit a copy ending at the real-mode address
limit and refuse one byte more. Altered copies for both layouts fail
their named caller bounds checks. A discarded serial area has no
effect on legacy callers.
The pinned base header and a header declaring both callbacks compile. Partial and
incompatible declarations stop the build. With a declared extension
the open uses the base size when the segment is zero and the complete
size when allocated. The class implementation of associated delivery
and its private layout still need to be checked when the pin changes.
Linked sizes are in `dos-serial-decoder-measure.md`.
