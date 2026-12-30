# 0049 - Pointer sources for rdc-winhid

Design record for task 2.14. Questions 1240 to 1249 and the DOS side
of 1254 are decided. Questions 1250 to 1253, 1255 to 1257 and the
rdc-winhid side of 1254 wait on rdc-winhid and rdc-usb-windows.
Questions 1258 to 1260 record the relay, producer and real/standard
reader decisions. All user-visible wording is DRAFT.

## 1. What it rests on

D4 and D8 keep hardware ownership and device logic with their respective
drivers. D13 and D14 keep the DOS hand-over and Windows 1.x/2.x policy.
D20 limits this repository's Windows 9x driver to Windows 95. D43 applies
to the new assembly in section 8. See records 0003, sections 6.4 to 6.8, 0006, 0007, 0010, sections 4 and 8, 0038, sections 4 and
8 to 10, 0047, section 1, and 0048, section 4 (questions 1212 to 1216).
The request is rdc-winhid task 3.2, record 0007, sections 5 and 14, and
record 0001, section 7.7, conditions 3 and 5 and decision 18, read at
rdc-winhid commit `2c0e542e`. rdc-winhid keeps all non-USB device
decoding, bus and pad policy. It supplies normalized pointer reports.
Task 2.13's USB touchpad migration remains a separate change.

## 2. The calls

Use the installation check of record 0007, section 11. With `AH` the
candidate multiplex ID, `AL=00h` and `BX=CX=0`, look for `AL=FFh`,
`BX='RD'`, `CX='CU'`, version in `DX` and public block at `ES:DI`.
Validate the 20-byte header, `RDCB` signature, ID and version agreement.
For pointer calls require `DH=0` and `DL>=0Bh`. In DOS and Windows
real mode call INT 2Fh directly. In standard mode use DPMI `0300h`,
with the request and its buffer allocated in conventional memory.

For each pointer request use INT 2Fh with AH the discovered ID,
AL=01h, CX=5054h (pointer request marker), and ES:BX the original
real-mode address of the 32-byte rdcu_apireq. FLAGS and registers
other than AX are preserved. AX is status, also returned in status
when copied back. Carry has no status meaning. Initialize status,
retlen and rsv to zero. An unmatched multiplex ID chains. On 0.11
the marker selects strict validation before fetching even fn.
Unmarked 0090h-0092h and the 0.8 comparison profile answer BADFN
for valid legacy blocks without accessing the payload. Older providers
must be screened by discovery before a pointer call.

The shell validates the original ES:BX and full 32-byte extent before
reading it. buf is packed segment in bits 31:16 and offset in bits
15:0. Calculate first = (segment << 4) + offset in 32 bits as
plat_rm does. Never interpret buf as a selector or linear address.
Exclusive end may equal the BIOS ceiling, A0000h or original offset
10000h, but must not exceed any of them. Reject starts below 0500h,
overflow, overlap with the resident shell or image, and any linear
alias between request and payload. On a bad request address return
BADARG in AX alone. Read the BIOS conventional-memory limit from
0040:0013. An upper-memory or protected-mode caller uses separate
conventional-memory bounce objects and passes their real segments,
including when DPMI returns a distinct protected-mode selector.
The real-mode shell owns these calls. Use a dedicated resident
32-byte request copy, four-byte caller far pointer and 16-byte payload
buffer, separate from the legacy api_blk and api_ptr in rdcucall.inc.
Keep IF clear from INT entry through copy-back and return with the
caller's FLAGS. The call validates and copies without entering the
image. Producer calls are legal in foreground, in the producer's
INT 08h hook after the predecessor chain returns, and in its IRQ 12
handler after EOI. If busy or irq_onstk is set, return BUSY in AX
alone before accessing caller memory. These checks exclude an active
poll or shell worker step. The legacy api_busy may remain set between
worker steps and does not exclude a pointer call. The producer keeps
the latest state and resubmits at its next tick on BUSY.

After slot exclusion check request span, profile and fn, then the
resident gate, fixed fields, payload span and length, ID, token and
operation data. A closed gate returns AWAY (NOCORE if the image never
started). Ordinary failures copy back status and zero retlen and
preserve other fields and payload. A failed operation makes no source
change. Elapsed expiry is a separate transition. The shell does no
DOS, XMS, BIOS service, mode switch or producer callback in these calls.

| Code | Function | Inputs in request | Success |
|---|---|---|---|
| `0090h` | `RDCU_FN_PTR_REGISTER` | `arg0` source ID, `arg1=1` mailbox protocol, `arg2` known flags, `buf` points to a 16-byte name field and `buflen=16` | `arg0` returns the same ID, `arg1` the accepted version, `arg2` a nonzero session token, `retlen=0` |
| `0091h` | `RDCU_FN_PTR_WITHDRAW` | `arg0` ID, `arg1` token, `arg2=0`, `buf=0`, `buflen=0` | `retlen=0`; delivery and the token end before return |
| `0092h` | `RDCU_FN_PTR_MAILBOX` | `arg0` ID, `arg1` token, `arg2` operation, `buf` call-scoped mailbox address and `buflen` as specified below | Submit, renew or read one packet as specified below |

Names are 1 to 15 printable ASCII bytes, followed by NUL and zero
padding. Bit 0 asserts committed AUX ownership. Validate it against the
shell state in section 5. Bit 1 requests the initial BIOS route
claim, requires bit 0 and reserves relay serial 1 (section 5.3).
Bit 2 declares reports disjoint from the 8042 AUX stream and must
cover every device in the producer aggregate. All other bits are
zero. A flag alone cannot grant hardware ownership. ID 0 means no
source, 1 is the local USB aggregate, 2 is reserved for rdc-winhid
(one aggregate for its PS/2, SMBus, I2C HID and touch paths), 3 denotes
the local BIOS PS/2 fallback, and 4 through 255 are unassigned. Register
accepts only 2, with name `RDCHID`; a guest fixture may impersonate that
producer on an isolated boot. This is an interface between cooperating
resident drivers, with no authentication claim. A live token is scoped
to the provider and its current start. A token is not unique across boots or
provider reinstalls. Rediscover after any observed restart, APM
transition, provider loss or Windows hand-over and discard saved tokens. The driver increments the token
on each new registration, skips zero and refuses another allocation on
exhaustion until restart. Data registration is deliberately non-idempotent. An occupied ID
returns BUSY. After a lost successful reply the caller waits for the
36-tick lease to expire (about two seconds); it cannot
recover another caller's token by repeating the name. A repeat withdrawal
of the most recently retired token is OK while the slot is empty.
A stale token can never withdraw a subsequent registration.

| AX/status | Meaning here |
|---|---|
| `RDCU_E_OK` (0) | Completed |
| `RDCU_E_BADFN` (1) | Function absent on this minor or comparison build |
| `RDCU_E_NODEV` (2) | No live registration for this ID, except repeat withdrawal |
| `RDCU_E_SMALL` (4) | Valid operation with a buffer shorter than required |
| `RDCU_E_BUSY` (5) | Shell request or poll on stack, occupied source slot, or ownership transition; retry at the next producer tick |
| `RDCU_E_NOCORE` (6) | Image did not start |
| `RDCU_E_AWAY` (7) | DOS gate closed, driver standing aside, or pointer calls attempted from a DOS VM during Windows ownership |
| `RDCU_E_DENIED` (8) | Token mismatch on a live slot, closed or unmatched serial, local or unassigned ID, or AUX ownership refused |
| `RDCU_E_BADARG` (9) | Invalid span, fields, flags, oversized buffer, operation or malformed fixed report fields |
| `RDCU_E_UNSUPPORTED` (14) | Unrecognized mailbox protocol version |

The registration retains no address. Op 0 copies exactly 16 bytes
to the shell report ring. Op 1 renews with null buf and zero length.
Both return retlen=0. The low byte of arg2 is the operation. The
upper 24 bits are zero for ops 0 and 1 and hold a nonzero relay
serial for ops 2 to 5. Op 2 reads one four-byte packet (status,
X, Y, zero) for the named serial. With retlen=4 it consumes that
packet after successful copy. With retlen=0 it leaves the buffer
unchanged. Ops 3 (close), 4 (start) and 5 (acknowledge disable)
require null buf, zero length and return retlen=0. Ops 2 to 5
require committed AUX ownership. Successful operations on a live
slot renew its source lease.

Nonzero reserved fields, invalid flag bits and unknown operations
are BADARG before length or token checks. Unknown REGISTER protocol
is UNSUPPORTED. A zero buffer and zero length for a data operation
is SMALL. Null with nonzero length, nonnull with zero length, and
unsafe nonempty spans are BADARG. A valid short span is SMALL and an
oversized span is BADARG, including op 2 lengths above four. No-data
operations require both fields zero. After those checks an invalid
source ID is DENIED, a released, empty or expired slot NODEV
(except repeat withdrawal on an empty slot), and a mismatched live
token DENIED. For ops 2 to 5 apply the serial rules in section 5.3
after these checks. Copy fixed input once under exclusion and validate the name
or report fields before altering the ring. Op 0 checks ID, flags,
button bits, wheel range and relative/absolute field consistency.
Sequence acceptance is at poll. Copy-back remains in the same
exclusion interval.

The next free consecutive block after the serial family starts at
`0090h`. At rdc-usb-dos commit `1255ef3e`, both `rdcuapi.h` and
`rdcuapi.inc` give `0080h` and `0081h` to serial, with `0082h`
reserved. The API check forbids functions in `0082h-008Fh`; generic
transfers use `00A0h-00A9h` with `00AAh-00AFh` reserved. The
Phase 7 heads wt/dosd-p7, wt/p7-input, wt/p7-poll and
wt/p7-storage respectively at `da7cc33d`, `1e4807ab`,
`20ae9549` and `6e2f05dd` leave `0090h-0092h` unused and advertise
at most 0.9. The storage snapshots `5c51acac` and `4f281c94`
are historical. Reserve all three numbers in both includes and extend check-api to
check their assignment and exclusion. Use minor 0.11 on the enabled DOS API profile, retaining
its 0.10 serial behavior and the separate 0.8 comparison profile.
Expose the same minor in installation check, public block and INFO.
A Windows transport advertises its source protocol separately as in section 9. Keep layout `0001h` and the existing `AL=03h` function.

## 3. Mailbox report and arbitration

The version 1 source mailbox record is packed little-endian. Positions
are positive right and down, wheel positive away from the user. Send
the full current button state on every report.

| Offset | Bytes | Source field | Existing layout 0001h destination |
|---|---:|---|---|
| 0, 2 | 2 each | signed relative X and Y, zero in absolute reports | signed `mb_dx` at +4 and `mb_dy` at +6 |
| 4, 6 | 2 each | unsigned X and Y, 0 to 65535 in absolute reports, zero otherwise | `mb_absx` at +12 and `mb_absy` at +14 |
| 8 | 1 | signed wheel delta, -127 to 127 | signed `mb_dz` at +8 |
| 9 | 1 | left, right, middle, back, forward at bits 0 to 4 | `mb_btn` at +9 after aggregation |
| 10 | 1 | source ID, must match the call | private to the input path |
| 11 | 1 | bit 0 absolute valid, bit 1 producer overrun, other bits zero | absolute-valid bit 0 of `mb_flags` at +11; overrun is private |
| 12 | 4 | unsigned report sequence | kept per source; distinct from `mb_seq` at +10 |

The producer writes only the caller record and its sequence. Start
at 1 and advance modulo 2^32 once per report produced. A retry
uses the same sequence and bytes. The shell keeps four 16-byte
records in a resident ring. When full, drop the oldest, set the
ring overrun bit and accept the new snapshot. Refresh the lease
on successful staging. The image takes at most four records at
its next poll through ps2_flush. An invalid sequence at poll is
discarded and counted in private diagnostics. Op 0 success reports
staging only.

At poll, sequence 0 is the virtual predecessor until the first
report is accepted. The first sequence can be 1 or any forward gap
through 7FFFFFFFh. An exact duplicate of the last accepted report
has no effect. Changed bytes at the same sequence and backward or
half-range jumps are invalid. A forward gap, producer overrun or
ring overrun clears the source's absolute-to-relative baseline
and drops lost deltas. Keep the ring gap pending until the next
accepted report. Apply that report once, with its full held mask
and absolute position if present. Count overruns. Lost clicks
cannot be reconstructed.

Append a private versioned block in rdcures.inc for the shell ring,
tokens, deadlines, route and relay state, and authoritative USB,
winhid and BIOS held masks. Pass its checked linear address to the
matched image at INIT. Layout 0001h keeps its existing size and
offsets. Tag scratch and staged poll work by token and route
generation. Discard stale work before publication, including
after a worker resumes. A reader change clears unread motion and marks existing staged
reports for held-state processing only.
Check ordering and gaps at poll as usual before applying those
held snapshots. Fresh reports follow the new route.

The image's rdcukq.c, the shell's BIOS callback and the shell's
retirement step each commit under saved FLAGS with IF clear. The image
rechecks token, route and applicable wheel mode at that point, even if
it staged work earlier with interrupts enabled. Under VCPI this requires
exclusion of the shell's virtual IRQ callbacks too. OR the three held
masks, latch aggregate 0-to-1 edges, write the held mask, then advance
mb_seq. This replaces the USB-only c2_btn inference in the BIOS writer
and the image's private prior-mask latch. Only a serving BIOS capture
contributes its mask. Starting capture retires a slot that may duplicate AUX and denies
such registration until capture ends. A slot with REGISTER bit 2
remains live. Verify disjointness as part of question 1256. USB keeps its speed
scaling and winhid supplies normalized motion.

Source retirement clears its authoritative mask and invalidates its
scratch and relay. Preserve aggregate motion, absolute position and
latched presses already committed to the same reader. On a reader
change discard all unread mailbox deltas and latches and reset motion
baselines. Keep the surviving held masks and each reader's position.
Retire DOS local held and previous buttons, mickeys, wheel, press and
release counters and their last-event coordinates. Retain DOS ranges,
position and the saved reset/wheel policy. Upon re-admission seed the
DOS current and previous masks from the initial held sample and clear
all counts. Never call a later, unknown INT 33h TSR to send a release.
If it leaves, require top-of-chain proof and a fresh successful reset.

For Windows, seed last_buttons from the initial held sample before
arming Timer08. Suppress initial held buttons and their first release
as events until each has gone up. A later press is a new event. On
Disable send up only for buttons actually delivered down to the live
Windows consumer. Clear local latches, wheel, autoscroll and swallow
state. A fenced reader has no access to the mailbox.

The newest absolute sample supersedes unread relative displacement.
Zero both relative words at that publication, including on the BIOS
writer path. Until consumption, later relative counts adjust the
pending absolute sample by 64 position units per count, clipped to
16 bits. After consumption they accumulate as relative counts.
On a source's relative/absolute format change, route switch, gap
or retirement, clear its absolute-to-relative baseline and packet
remainders. A relative-only sink takes deltas on the 1024-step
scale from successive absolute reports from that source. The first
one establishes the baseline and still supplies full held buttons.

Use the existing AL=03h transition in section 5.2 for Windows ownership.
Under saved FLAGS and IF clear, both readers check their route and
snapshot all pending fields before clearing relative and wheel deltas,
latches and absolute-valid together. Do local arithmetic and callbacks
outside the snapshot. INT 33h while fenced or Windows-owned reports
no DOS mouse on reset and neutral motion, buttons and counts on reads,
and performs no shared reset, wheel write or callback. Timer08 tests
pending fields and held-state changes even if mb_seq matches. Saturation
and one latched press per button per read remain layout limits.

Route USB and winhid wheel notches once at poll in ps2_flush,
reading mq_wheelctl bit 0 once per publication. USB report entry
points stage their notches for that step. Choose the serving
wheel reader, the existing whole make/break group conversion,
or discard. With no software wheel reader the peer's three-button
BIOS relay carries no wheel. Apply the current key policy once
or discard. /NOKBC prevents generated keys. Account for all
current bit writers: wheel_sync, INT 33h reset and function 11h,
and mode-end restore in rdcumx.inc. Policy changes apply to new
publications. Keep unread mb_dz and m33_wheel, queued key groups
and consumed or posted helper events. INT 33h reset and function 11h
preserve the unread wheel count (record 0003, section 6.5).
Keep the key-release reserve of record 0003, section 6.8.

## 4. Lifetime and DOS VM boundaries

The source lease starts at REGISTER and lasts 36 elapsed BIOS ticks
from registration or the latest successful live MAILBOX call.
The producer schedules renewal at least every nine ticks while idle.
Use physical boot DOS's BIOS data area tick at 0040:006C, with
midnight wrap at 1800B0h. After the old INT 08h BIOS chain returns
and before polls_on, /WIN and DOS-safe exits, the resident shell checks
an armed lease and relay deadline under saved FLAGS with IF clear.
Do the same at request admission after checking the request span.
On source lease expiry retire the token, clear the winhid mask,
publish the OR of surviving masks without new press latches, and retire the
relay as in section 5.3. Both readers snapshot under the same exclusion.
This step uses only resident bytes and works with NOCORE, a refused
VCPI switch or a closed gate. A stopped BIOS clock does not age the
lease. Run the same retirement before suspend, restart or enhanced/9x
hand-over. Resume requires rediscovery and fresh registration.

Producer expiry and reader lifetime are independent. APM stop retires
the source and relay and pauses publication. APM resume restores
publication to the same reader owner. A refused 1605h retires the
source and relay and publication resumes to the same owner when the
gate is open. The producer rediscovers and registers again. Preserve
CBF_WINMBOX, mx_kflags and mx_kwheel throughout APM stop and resume
and a refused 1605h. An accepted 1605h is an enhanced-mode hand-over
and cannot occur while real or standard Windows owns the reader. If
that combination is ever seen, preserve those flags and saved words
and fence publication while the DOS gate is closed. INIT RELEASE
returns BUSY while Windows owns the reader, with ownership and its
saved state intact. Retry after AL=03h release. The real/standard
reader's normal Disable follows section 5.2. After an abnormal exit
reopen DOS only after verified return to boot DOS and proof of teardown. The shell cannot extend a Windows
module's lifetime. Failed BIOS capture restore follows record 0006 M9,
with capture fenced and restore retried at a safe foreground point.

No live unload is added to RDCUDOS.SYS. The peer stops production,
withdraws, completes its local relay cleanup and obtains AUX release
acknowledgement before removal. If reachable ownership, callback
detachment or safe vector restoration cannot be proved, refuse
removal and keep any required resident pass-through. Provider loss
stops submission and triggers peer-side relay cleanup. An already
completed copy retains no caller memory. Force removal from behind
the active chain is outside this contract.

Enhanced mode and 9x admit no desktop producers through the DOS
gate. The Windows transport owns its registrations and clock.
Under record 0010 and the Phase 7 input branch, bind a Windows
producer to a VxD client and its VMM VM identity. System-wide input
belongs to the System VM. On client exit, VM destruction or unload,
quiesce delivery and callbacks, retire held state, and drain or
cancel outstanding delivery before freeing that VM's state. A DOS
box exit cannot revoke a System VM producer. DOS tokens stay scoped
to DOS.

## 5. IRQ 12, BIOS and chain order

### 5.1 AUX hand-over (question 1250)

**The exchange below and in section 9.1 is not used.** `RDCUDOS.SYS` asks the one
driver that shares the port, `RDCULAP.SYS`, by one far call at its INIT, that driver
loaded first (record 0058, section 6). What holds from this section is who has what:
DOS INT 33h, the other driver IRQ 12, 8042 AUX and INT 15h C2h. In the route table of
section 5.3, "INIT COMMIT" is that call's answer 1, and the two rows of INIT RELEASE
are not reached.

Standalone keeps the compatibility routes. Combined roles are DOS
INT 33h and winhid IRQ 12, 8042 AUX and INT 15h C2h. The INIT claim
outlives the data lease. Both load orders use section 9.1.

Admit only quiescent boot hand-over. The old side must prove that no
live standalone consumer still owns C207h/8042 delivery or INT 33h,
that it has no enabled BIOS sink or installed callback to transfer,
and that no AUX command, partial packet, in-service IRQ 12 or callback
remains. An unknown inherited BIOS handler or byte in flight is a
refusal. Use tracked enable/handler and packet progress, status and
chain evidence from the owning driver. Never read port 60h to settle
an unknown byte. Require both old AUX queues empty at PREPARE. If a live old sink has seen left-down, leave it, its handler
and all its queued state under the old owner. Decline the conflicting
second driver's input service for this boot. Do not synthesize an up
through an unknown BIOS or TSR or silently move its registration.
An owner that has already detached a known sink must have settled its
buttons in that sink's normal path before claiming quiescence.

QUERY is read-only. PREPARE either makes a complete reservation
(Prepared, cookie, old route frozen) or returns BUSY with the old
state unchanged, including after a partially completed check. No
retry loop or deferred preparation after BUSY. Old role and queues
are retained for ABORT. Retire old AUX queues in the old owner
before offering the exchange. Preserve keyboard entries in order.
The final commit only changes bounded state.

With DOS first, DOS fences both simulated C2 and physical D3h at
every drain, INT 15h C2h tracking/serving, BIOS capture and the image
packetizer. Winhid stages disabled IRQ 12 and C2h hooks. With winhid
first, winhid stages its INT 33h hook as fenced or removes it if
topmost, and DOS stages disabled INT 33h and AUX pass-through.
Only explicitly known vectors or agreed direct pass-through links
may be left in a contested chain. A later foreign vector blocks
the transition. D2h keyboard service continues. The second side
owns the final mask interval and local activation as in section 9.1.
The new AUX owner begins with no inherited BIOS registration. A new
C207h/C200h enable gets a fresh zero-motion sample of its current
native state plus the initial USB state from section 5.3. The DOS
reader starts from its own current aggregate as in section 3.
Acknowledged release also requires quiescence and a verified chain.

### 5.2 Choose the front end before publishing

The release of the Windows mouse driver's mode is a reader change that does not
fence the built-in reader: one admitted by a reset before the mode is admitted
after it (design record 0006, M6), its unread motion, latches and counts
dropped and its buttons seeded from what is held. Fencing it there left every
DOS program that had reset before Windows with no pointer until it reset again,
since a program does not reset when Windows returns to it. One not admitted
before the mode stays not admitted. A button first seen in a report staged
across the change is held state (section 3): one that had not reached the
mailbox when the reader was seeded was pressed as the mode ended, and the DOS
reader counts it as a press, as it would after a reset made at that moment.

Registration is independent of reader presence. With CBF_MBOX or
CBF_WINMBOX set, publish to the eligible mailbox reader. Otherwise
drop unread motion as for USB and keep current held state. At timer
and admission check the live INT 33h vector. An unknown later TSR
fences the built-in reader and retires its local state. Its arrival
does not invalidate the source token. Require a fresh built-in reset
after DOS reader fencing.

Keep AL=03h with BL=0Ch on acquire (mailbox plus capture request)
and BL=0 on release. Preserve the existing no-nesting rule and
AX=0 success or AX=1 refusal. Real mode calls INT 2Fh directly.
Standard mode uses the DPMI 0300h register image already used for
discovery, with the discovered AH, AL=03h and BL as above. Check
DPMI carry and returned AX. Under committed winhid AUX ownership
skip BIOS PS/2 capture. Otherwise keep record 0006 M6-M9 and
section 3's disjointness rule. Follow the existing BIOS restore
recovery on failure.

CBF_WINMBOX gives RDCUMOUS the mailbox ahead of the peer BIOS
route, as it precedes standalone packets today. Acquire retires
the BIOS relay immediately without waiting for C200h disable
or op 5. Op 2 returns AWAY while Windows owns it and the relay
ring receives no packets. A peer that still has an enabled sink
uses a fresh op 4 after release, starting with zero motion and
current held state.

Enable maps the mailbox and checks AL=03h before installing
and arming Timer08. Set a local granted byte only after a successful
acquire (AX=0 and clear DPMI carry when applicable). Save the
predecessor before installing the hook. Under CLI seed last_buttons from current mb_btn and
arm, with initial edge suppression as in section 3. A tick
before arm only chains. Wheel writes and reads require arm.
Timer08 keeps its in_timer guard through delivery. Snapshot
under CLI and deliver after restoring interrupt state. As in
the current unhook08/resetvec, Disable restores the saved
INT 08h vector unconditionally when hooked. This limits the
reader to configurations without an intervening later hook
at Disable. With FLAGS saved, CLI and disarm first, then
unhook before releasing AL=03h or freeing the mapping. Disable
and failed-hook unwind send BL=0 only when granted is set, then
clear it. The .nombox path and a refused acquire send no release.
Send final ups only for delivered downs and clear local state.
Foreground Disable follows completion of any timer callback.

### 5.3 USB-only BIOS relay

Use the shell's eight-entry C2 packet ring (seven usable) in
combined mode, with c2_run and D3h AUX output fenced. At poll,
ps2_flush publishes USB-only packets to this ring instead of
the standalone packet destination. The op 0 report ring is
separate and winhid reports never enter the relay. Preserve
the existing pending-packet retry on poll when the ring fills.
A serial change discards stale motion and resets the tablet
relative baseline and packet remainders.

A claim belongs only to one serial and has a nine-tick deadline
on the boot BIOS clock. REGISTER with bit 1 claims serial 1 and
starts that deadline. Op 4 activates the claimed serial, or
claims and activates a fresh strictly increasing 24-bit serial
(starting at 1) on the live token. No wrap. A successful start
queues a zero-motion sample of the current USB held state
before motion. Winhid combines the button states as in section 5.3.1.
Op 2 renews the relay deadline even on a successful empty read.
Only a checked live start or read reply refreshes the peer deadline.
A lost op 2 reply makes delivery uncertain. Invalidate that outstanding
read and retire the serial locally. Close it with op 3 when reachable
or wait for DOS expiry before offering a higher serial.
An op 4 reply lost before any read can be recovered by retrying
the same serial against the same handler. This does not enqueue
or replay the first sample. If recovery fails, peer retires
locally and either closes the serial or waits for its deadline.
DOS then permits a larger serial. If op 4 never arrived, the
initial claim still times out and DOS software can reset again.

The following table governs reader selection. Ineligible events
leave the route unchanged and return the applicable section 2
status. Fencing gates take precedence over route selection.

| Current route | Event and change | Resulting reader |
|---|---|---|
| Standalone | INIT COMMIT grants winhid AUX ownership after quiescence (section 9.1). Enter Combined-software. | Built-in INT 33h after reset, when eligible |
| Standalone | REGISTER without route bit accepts a source. With route bit deny for lack of committed AUX. Ops 2 to 5 are denied. | Existing mailbox and BIOS paths, per record 0003 |
| Combined-software | REGISTER without route bit leaves the route. With route bit enter Combined-BIOS-claimed for serial 1, with no relay packets yet. | Software if eligible without bit 1. With bit 1 the peer BIOS sink has native input and built-in INT 33h is neutral |
| Combined-BIOS-claimed or Combined-software | Op 4 starts the claimed or fresh serial when the peer has a verified enabled sink and local cleanup has finished. Enter Relay-live(serial). A different serial cannot replace a current claim. Verify independent cleanup service before requesting a claim. | Peer BIOS sink, built-in INT 33h neutral |
| Relay-live(serial) | Op 4 retry for the same serial before any read acknowledges without replay and renews the relay deadline. Op 2 dequeues for that serial and renews its deadline. | Current reader |
| Combined-BIOS-claimed or Relay-live(serial) | Op 3 closes its serial and retires the claim. Relay deadline expiry does the same. Enter Combined-software. | Built-in INT 33h after fresh reset, if eligible |
| Combined-BIOS-claimed | Op 2 for the claimed serial returns AWAY until activated. | Peer BIOS native input only |
| Combined-software | Op 2 for a closed or unmatched serial returns DENIED after the section 2 admission checks. Op 5 acknowledges disable for the last closed serial on the live token. A same-serial repeat is OK. A stale op 3 or 5 cannot affect a new claim. A repeat op 3 for the last closed serial is OK. Op 4 can claim again with a higher serial, including after op 5. | Software until a new claim |
| Any route with a source | WITHDRAW or lease expiry invalidates the token and discards staged reports. Reset the relay queue by index and clear any BIOS claim. Stay Windows-reader-owned or Standalone if there already, otherwise return to Combined-software unless fenced. | Current eligible Windows or standalone reader, or built-in INT 33h after reset if returning from BIOS |
| Standalone or any combined route | AL=03h acquire retires any BIOS claim and enters Windows-reader-owned. While owned, op 2 returns AWAY and op 4 returns BUSY. Ops 3 and 5 may only acknowledge the last closed serial with the live token. | Windows mailbox only |
| Windows-reader-owned | REGISTER without route bit accepts an otherwise eligible source. With route bit return BUSY. | Windows mailbox only |
| Windows-reader-owned | AL=03h release restores saved flags and ends capture. Return to the underlying Standalone or Combined-software route. A still-enabled peer sink needs a fresh op 4 with a new serial. | Standalone saved route, or eligible DOS software and then the new relay if requested |
| Any route | INT 33h reset enables or reseeds the built-in reader only on its eligible route. No shared reset or wheel change while BIOS-claimed, relay-live, Windows-owned or fenced. | Existing route, neutral built-in INT 33h when fenced |
| Any route | APM stop retires source and relay and closes the DOS gate. Pause publication and preserve CBF_WINMBOX, mx_kflags and mx_kwheel. APM resume opens publication to the same reader owner, with fresh registration. | None while stopped, then the same owner |
| Any route | Refused 1605h retires source and relay, preserves CBF_WINMBOX, mx_kflags and mx_kwheel, and resumes publication to the same owner once the gate is open. | Same owner after refusal, with fresh registration |
| Any route | Accepted 1605h retires source and relay and closes the DOS gate. No real/standard reader can own the mailbox on this path. Preserve its ownership flags and saved words if encountered. Verified return reopens publication with fresh registration. | None while handed over, except that in Windows' 386 enhanced mode, while this package's driver runs there, that driver fills the mailbox and built-in INT 33h answers a DOS session after reset (record 0010, section 8.3) |
| Windows-reader-owned | INIT RELEASE returns BUSY. Keep CBF_WINMBOX, mx_kflags and mx_kwheel. Retry after AL=03h release. | Windows mailbox only |
| Any combined route outside Windows-reader-owned | INIT RELEASE freezes the route, retires source and relay and enters Released pending RELEASE_ACK. AUX remains with winhid. | None through the contested routes |
| Released | INIT RELEASE_ACK for pending INIT release verifies quiescence, gives AUX back and returns to Standalone. Repeat ACK for the last released cookie changes nothing. Ops 2 to 5 follow section 2 while Released. | Standalone after verified release and open gate |

At serial close, either expiry, withdrawal, reader acquire, APM stop,
1605h or accepted INIT RELEASE, reset the relay queue by index and
clear the claim. For ops 2 to 5 apply section 2 in order: a closed DOS gate gives
AWAY, a released or empty slot gives NODEV, and a mismatched live
token gives DENIED. After admission apply the route table, including
AWAY for op 2 while Windows owns the reader and DENIED for op 2 on
a closed serial in Combined-software. Winhid alone delivers
local cleanup through section 5.3.1. DOS can reopen without waiting
for that delivery. AUX ownership changes only through INIT.

#### 5.3.1 Winhid's INT 74h hook

Deliver every relay packet and the peer-local zero-motion cleanup
sample through a software INT 74h issued at the live vector.
Windows 2.03 and Microsoft's DOS mouse driver apply the motion in their outer hook after
the BIOS-style handler returns (record 0003, section 6.6).
A direct call from the producer's timer bypasses that step.

Before issuing INT 74h save FLAGS, clear IF, check the handler
generation, callback-busy and slave PIC in-service bit for IRQ
12. If safe, save and mask IRQ 12 alone, claim delivery and
set winhid's synthetic flag and staged merged packet. Run
INT 74h. At winhid's hook test and consume its synthetic flag
before any controller port read or EOI. On a match call the
current C207h handler with the four BIOS words (status, X, Y, 0),
saving registers and enabling interrupts as DOS c2_irq does.
Return up the interrupted chain with no port 60h read, no
BIOS IRQ handler call and no EOI. DOS int74 accepts only its
own c2_sim flag for c2_irq. With DOS simulation fenced in
combined mode it passes this interrupt unchanged down its
predecessor chain without C2 dispatch. In combined mode make
its INT 74h link pass-through, leaving AUX service to winhid
and keyboard draining to the normal keyboard and poll paths.
Require the verified chain to reach winhid before any BIOS port
read or EOI. Verified is seen by the walk of the chain, or proved by
a byte of the pad that came through it (record 0058, section 6).

On return clear any unconsumed synthetic flag and the busy
claim under CLI, restore only IRQ 12's saved mask bit, and
restore FLAGS. This follows c2_run and record 0003 section
6.8. An ordinary IRQ 12 still takes winhid's native path.
Defer on busy or in-service IRQ 12 to a safe peer timer
tick or foreground. The IRQ 12 producer context may submit
after EOI, but relay delivery must still pass the callback
and in-service guards.

Keep usb_held for the live serial, initialized to zero and updated
from the button bits of each accepted relay packet. Track native_held
from native input. Every packet delivered to the C207h client,
including native IRQ 12 packets, uses native_held | usb_held for the
button bits of its status byte and keeps that path's motion and other
status bits. C206h reports the same OR in its own encoding (record
0003, section 6.8): left at bit 2, right at bit 0 and no middle
button. Serialize updates and clearing of usb_held with delivery
under the same IRQ 12 masking and IF exclusion.

Retain an independent resident peer timer and the snapshot of token,
serial and C207h handler generation for one outstanding read. Reject
stale replies before updating usb_held or delivering motion. On
close, disable, missed read, deadline, provider loss, withdrawal,
reader takeover, APM stop, 1605h, INIT RELEASE or handler replacement,
clear usb_held for the retired serial. C206h then reports native
buttons alone. If the old handler is still enabled, the peer alone
delivers a zero-motion sample with current native buttons through
that generation before orderly detachment. If it has gone, update
C206h without calling it. Keep native held state throughout, and
finish local cleanup before re-claiming. If the peer cannot guarantee
the timer, verified chain, handler lifetime and IRQ exclusion, decline
the relay. DOS has no callback into the peer.

/NOHID disables USB HID binding and leaves the external producer
eligible. /NOKBC keeps USB pointer and keyboard suppression and
admits software-only external reports under the same sink rules.
The driver does not stay resident where it would otherwise decline
to load. This change adds no switch.

## 6. Modes, presence and Setup

| Mode | Existing behavior on this line | Proposed DOS slice | Windows-side dependency |
|---|---|---|---|
| DOS | RDCUDOS INT 33h and BIOS-compatible packet paths | Register winhid with the resident provider and share its pointer | None |
| Windows 1.x | Windows 1.04 had no pointer in the recorded configuration | A desktop using a BIOS sink gets standalone USB motion only via BIOS packets (0003, sections 6.4 and 6.6), or via the peer relay in combined mode. DOS clients use an eligible INT 33h reader. | Peer DOS AUX and relay agreement for combined mode |
| Windows 2.x | The recorded Windows 2.03 desktop takes BIOS packets after initial INT 33h setup calls | Standalone desktop USB motion goes only through BIOS packets (0003, sections 6.4 and 6.6). Combined desktop USB motion comes through the live peer software INT 74h relay. D14 keeps Windows files unchanged and governs the supported DOS interface. | Peer DOS AUX and relay agreement |
| Windows 3.x real/standard | Configured RDCUMOUS.DRV reads the DOS mailbox with BIOS fallback and the existing wheel helper. Until Phase 7 Setup installs it only with /STD (question 133), subject to the binding checks below. | Same mailbox and front end, with winhid reports added when the route is eligible | Peer DOS AUX agreement where it replaces BIOS capture |
| Windows 3.x enhanced | DOS hands off; Windows' own mouse driver on this line, RDCUMOUS inactive there | DOS presence and gate only | Phase 7 System VM callback to RDCUMOUS plus its VM delivery rules; winhid is a source |
| Windows 95/98/Me | DOS hand-over on entry where resident; no Windows consumer from this repository on this line | Presence probe only inside Windows; DOS contract in supported DOS starts | Interim winhid RDCMOU.DRV where its Setup permits; Windows 95 monolithic consumer belongs to Phase 11; 98/Me need an agreed consumer from the Windows stack for those systems |

The Windows 1.04 and 2.03 rows describe the configurations read in
record 0003, section 6.4. The DOS sink requires a DOS-mode load;
/WIN skips the DOS mouse hooks.

DOS can supply the by-copy interface, built-in INT 33h delivery
and the real/standard RDCUMOUS mailbox in this slice. Mixed native
and USB BIOS delivery and replacing BIOS capture need winhid's DOS
side of section 9. Enhanced delivery requires task 7.3, Windows 95
requires task 11.5, and 98/Me require the Windows-side peer. This
slice promises no desktop delivery or presence route on those
systems.

For a Windows-side presence request, the boot-DOS registers remain
those of section 2 for AL=00h and the legacy AL=01h INFO call
without the pointer marker. INFO can answer while the gate is
closed. Use a verified System VM real-mode route on each of
95, 98 SE and Me (question 1252). The test must witness an INT 2Fh
call reaching a boot-loaded sentinel in the active boot chain,
including where RDCUDOS is absent, with different or absent sentinel
in a separate DOS VM. Capture the System VM identity, the returned
header signature, version, ID and bounded conventional address,
and the INFO state when reachable. Exercise boots with DOS resident,
standing aside or handed over, and without it, then a masked route
and an isolated DOS box. DPMI 0300h is proven here for standard
mode. Its invocation from a Windows helper, or VxD lookup by
1684h, alone supplies no evidence of reaching boot DOS.

Proposed diagnostic result values are 0 indeterminate, 1 absent
and 2 resident. Return absent only on a proved, unmasked boot
chain with no RDCU reply. Return resident for a validated
installation reply even if INFO cannot be read. When readable,
report the INFO state and advertised minor separately. An older
resident minor has no pointer support. An unavailable, unverified,
masked or malformed reply yields "Presence could not be determined"
(DRAFT). Me's normal Windows boot does not load RDCUDOS from
CONFIG.SYS. DOS 8.0 started separately is a different boot.

Winhid's request calls for its RDCMOU.DRV until the Phase 7 replacement
on 9x. Apply its interim rule, but use this repository's actual phase
boundary: Phase 7 delivers the enhanced Windows 3.x front end, and
0038 places Windows 95's replacement in Phase 11. D20 places
Windows 98 and Me under rdc-usb-windows. Agree the 98 SE reference
consumer before claiming that reading; a Phase 7 .386 is not a 98 SE
driver. Until an applicable replacement exists, RDCMOU.DRV serves
where winhid Setup permits under its record 0007, section 5, including
its VxD-only result for foreign bindings. No installer automatically
takes over RDCMOU.DRV at that boundary.

Here, Setup checks the selected installation's live `[boot] mouse.drv`
and relevant binding, using a case-insensitive basename after trimming
blanks and a matching pair of quotes. Capture the full original value
and description. An initial install may use the documented in-box
default where the target phase allows, or a slot explicitly released
by the preceding owner. An existing RDC name alone does not prove
ownership: upgrades require this installer's saved record and matching
live binding and file identity. If foreign or uncertain, leave the
mouse driver and related binding alone; report that alone (wording
DRAFT). Uninstall restores only a binding still matching our own
record and a still valid predecessor. Apply the same ownership rule
to the future Phase 11 INF/devnode step. Keep the Windows 95 stack
exclusion in record 0038. There is no 98/Me mouse Setup change here.

## 7. Readings owed

### 7.1 Host cases before implementation

Add permanent negative dispatch rows to apimodel using the current
API 0.10 and 0.8 commands in scripts/build.ps1 and scripts/build.sh
(Watcom 32-bit, tests/dos-host/apimodel.c with src/common/rdcuapi.c
and src/common/rdcuxfer.c). Use rdcu_apireq, rdcu_api_memory and
rdcu_api_call_at with a conventional address classifier and
non-overlapping synthetic spans. For literal functions 0090h, 0091h
and 0092h, require BADFN, zero retlen and untouched payload and
mailbox. The image dispatch never implements these shell functions.

Add the red-then-green rows to the actual marked INT 2Fh shell-entry
fixture in DOS or the instruction-level harness:

1. Send fn=0x0090, arg0=2, arg1=1, arg2=0 and a NUL-padded
   16-byte RDCHID field. The baseline returns BADFN. Require OK
   and a nonzero token after implementation.
2. On fresh setup send fn=0x0092, arg0=2, arg1=the returned
   token (literal 1 only if baseline registration fails),
   arg2=0 and buflen=16. Supply the bytes
   03 00 FE FF 00 00 00 00 00 01 02 00 01 00 00 00.
   The baseline returns BADFN independently. After implementation
   require successful staging and then a production poll yielding
   dx=3, dy=-2, held left and its press latch in the layout 0001h
   mailbox.

The baseline compiles without 0.11 headers. Reuse the kqmodel.c
rdcukq.c binding for host publisher tests and exercise the real
shell admission and lease/route transitions in the instruction-level
fixture. Verify the wire constants once declared.

Exercise all exact sizes and reserved fields, stale token ordering,
exact end at and overflow past 10000h and the BIOS limit, linear
alias through different segments, resident overlap, invalid request
and payload addresses and BADFN on the comparison profile.
Exercise registration before reset, unread reports, a later INT 33h
TSR without token loss, disjoint and possibly duplicate sources
across BIOS capture, duplicate/retry, first forward gap, absolute-to-relative
rebasing, /NOKBC and wheel selection, abandoned lease with worker
gated, midnight and restart, and USB/native overlapping held
buttons across retirements. With a real 256-publication alias of
mb_seq, prove Timer08 sees pending motion and a short press with
release even when held state ends unchanged. Use another
256-publication run with a final held-state release and no motion
or latch, and verify that release and no replay on the next tick.
Test packet saturation, initial full USB state, op 2 destructive
read, and an empty relay queue and cleared claim after closure.
Overfill the shell ring while polling is stalled. Assert loss of
the oldest delta, bounded size, overrun diagnostics, baseline reset
and held-state repair. Walk every section 5.3 event including
registration with and without route bit, lost op 4 without retry
and same-serial retry, ops 2 to 5 including stale calls and re-claim
after op 5, withdrawal, both deadlines, AL=03h acquire/release,
INT 33h reset, 1605h, APM and INIT RELEASE/RELEASE_ACK. Assert the
reader, token, AUX owner, queue indices and claim after each event.

### 7.2 Entry and mode readings

In the DOS fixture or instruction-level harness invoke the actual
marked INT 2Fh entry in raw and VCPI. Assert preserved FLAGS and
registers, strict span before fetch, guard bytes, copy-back and
closed gate. Run foreground, post-chain INT 08h and post-EOI
IRQ 12 calls. Force busy and irq_onstk independently and check
BUSY without access to caller memory, then retry the latest
state at the next tick. Interrupt a legacy request between worker
steps with a post-EOI IRQ 12 pointer call and, in a separate case,
a post-chain INT 08h pointer call. Check that each pointer reply
and the legacy reply arrive intact. A raw boot using XMS for normal A20 and
VCPI with a refused normal poll must still stage while the DOS
gate is open. Assert no image entry and no delivery before poll.
Advance the real INT 08h chain through expiry with no image poll.
Overlap USB and winhid left and hold a winhid-only button. Verify
the latter releases, USB left survives and reopening does not
resurrect the expired source.

Check wheel changes at all four writers before and after poll,
including helper timeout. Assert a new notch is routed once by
the policy at poll and a committed key group drains once.
Check INT 33h counts and initial edge suppression at hand-over.
Leave an unread INT 33h wheel count across reset and function 11h
and verify that the next wheel read returns it.

For both INIT orders read a successful quiescent exchange and a
refused exchange with the old sink already holding left. Verify
that the old owner receives its eventual release and the new path
never starts on refusal. Inject partial PREPARE failure and lost
COMMIT reply, assert mask ownership and prove that no transient
ISR serves the contested port. On successful fresh enable assert
the first zero-motion packet has current held buttons. Lose a
relay read just before peer expiry with no more USB reports and
test a fresh serial while DOS would still accept the old one.
Check old replies and motion are discarded, and the new first
sample has current USB state. Replace a C207h handler while
native buttons are held and callback-busy or IRQ 12 is in service.
Assert cleanup defers and preserves native held state in C206h
and C207h; no callback reaches a detached handler. With a live relay,
move the native pad while USB left is held, then move the USB pointer
while pad left is held. Overlap left holds and release in both orders.
Verify C206h and every C207h packet keep left down until both release,
with motion from the packet's own path.

Task 2.14-R owes one reading each on MS-DOS 6.22 and FreeDOS 1.4
with a fake source: establish and reset the active INT 33h owner,
register, move, click and wheel, overlap a USB mouse, withdraw
while held, and verify USB alone. It also owes abandonment,
both load orders with winhid, Windows 2.03 BIOS relay and Windows
3.x real/standard with configured RDCUMOUS. On 2.03 trace INT 33h
reset and CBF_MBOX, C207h and C200h, and selection through software
INT 74h. With no native IRQ 12 during the run, inject relative USB
motion away from the screen
edge and assert nonzero desktop displacement. Trace relay data and
peer-local cleanup through the live vector and assert masking,
no port 60h read or EOI for synthetic calls, and return to the
outer hook. Test neutral INT 33h in combined mode while BIOS
is live and compare standalone record 0003 mailbox delivery.

In real and standard mode read refusal, a tick before arm, a
nested tick during delivery, and disarm before unhook. Trace
DPMI registers and results. Assert that Disable after .nombox or
a refused acquire sends no release, and a failed hook after a
successful acquire releases its grant once. Cover the unconditional
vector restore limit with an instruction-level later-hook case.
In Windows 3.1 standard mode start with a live relay and an enabled
C207h sink through a DOS mouse driver. Acquire without peer
acknowledgement. Assert op 2 AWAY, no relay refill, motion from
both sources through the Windows reader, initial held suppression,
no duplicate delivery and no premature wheel writes. Release
with the sink still enabled. Reopen under a new serial and verify
a zero-motion sample of current held state before fresh motion.
With the standard-mode reader armed, suspend and resume through APM.
Check publication pauses and resumes to that reader without reacquire
and the producer registers afresh. Check CBF_WINMBOX, mx_kflags and
mx_kwheel across APM and a refused 1605h. Attempt INIT RELEASE with
committed winhid AUX while the reader is armed. Require BUSY with
reader ownership and saved words intact, then retry after AL=03h release.
Check fresh DOS counts in the software-only leg. Task 7.3-R owns
enhanced pointer and DOS-box retirement evidence. Task 11.5-R owns
the Windows 95 pointer and binding reading for this work.
The mixed input, withdrawal, single binding and clean exit on
98 SE remain owed under question 1253. Name the reference build
and integration task before that reading. Ask winhid to record named
follow-on readings to its task 3.2 for the 98 SE and Me presence
probe, with the Windows 95 counterpart in 11.5-R. The existing
completed 3.2 readings do not cover this proof (question 1257). Record each reading separately as emulator or
machine evidence (D56, D63).

## 8. Implementation slices and new assembly (D43)

| Slice | Files and changes |
|---|---|
| DOS interface | src/include/rdcuapi.h, src/include/rdcuapi.inc and scripts/check-api.py: codes, minor, flags and range checks. src/dos/rdcucall.inc: strict real-mode request validation, resident slot and fixed copies. |
| DOS pointer body | src/dos/rdcures.inc: report ring, leases, masks and route state. src/dos/rdcukq.c: poll publication, sequence checks, merge, wheel choice and shared C2 packet ring. src/dos/rdcuusbc.c and src/dos/rdcutest.h: poll/stop integration and test declarations. |
| DOS hand-over and readers | src/dos/rdcuinit.inc: discovery and INIT. src/dos/rdcudos.asm, src/dos/rdcuc2.inc and src/dos/rdcuwin.inc: INT 15h, INT 33h, timer retirement, packet gates and Windows/APM stop. src/dos/rdcumx.inc: WINMBOX precedence and capture. src/mouse/rdcumous.asm: AL=03h result, held-state seeding, arm, disarm and snapshot. |
| DOS tests and checks | Keep image dispatch cases negative in tests/dos-host/apimodel.c. Extend tests/dos-host/kqmodel.c for publication and wire the marked shell-entry fixture and its red-then-green cases into both builds. |
| Setup | `src/installer/rdcuedit.c`, `src/installer/rdcusetu.c` and `src/installer/rdcuedit.h`: ownership tests, original-value and binding checks and guarded restore; add cases to `tests/installer/insttest.c`. The 9x binding step waits for Phase 11. |
| Later phases | Phase 7: `src/win386/rdcuent.asm` for entry and VM lifetimes, `src/vxd/rdcuvxd.c` for source dispatch and delivery, and `src/mouse/rdcumous.asm` for the System VM callback already described by 0010. Phase 11: corresponding entry, delivery and Setup work under `src/win95`, `src/vxd` and `src/installer`; record 0038's implementation must assign the concrete new file names before code. On 98/Me, the peer repository owns Windows-side code. |

New NASM covers shell admission and fixed copies, INIT, leases,
route and IRQ gates and reader arm, disarm and snapshot. Keep
motion, sequence and wheel policy in the C poll body. Later
VxD entry assembly belongs to its phase's D43 coverage.

Use fixed storage: a dedicated 52-byte pointer call area (32-byte
request, four-byte far pointer and 16-byte payload), the existing
C2 packet ring and four 16-byte report records.
Sizing targets, revised against the linked results of slices 1
to 3 (`docs/testing/dos-pointer-sources-budget.md`): the resident
shell grows by at most 2,816 bytes for those slices (2.5 KiB of
code and 256 data bytes); the INIT hand-over (question 1250) has
a further 768 bytes of its own when it is coded, so that the shell
total stays at or below 3,584 bytes; the image grows by at most
4 KiB of code, accepting the existing pool ceiling and the
one-page step of the window. Measure linked code,
data, BSS, stack high-water and page-rounded window in both
builds and API profiles, and reader mappings separately. Budget
64 incremental stack bytes in the shell, 128 in the image
and 24 in Timer08, and the interrupts-off stretches below,
unchanged. Measure actual nested use on the producer
interrupt stacks and through the INT 74h chain. Use record
0047's baseline and the selected build's actual margin. Keep
the existing pool ceiling. The guest fixture stays outside the package.

Under D34 one marked request handles at most a 32-byte
request in each direction, a payload of up to 16 bytes, one
ring entry and one resident expiry check. Reset queues by
index. Poll handles at most four staged reports per step.
Keep BIOS operations, waits and callbacks outside admission.
Measure worst IF-clear spans and stack use for validation,
copy-back, expiry, INIT commit, poll publication and reader
snapshot on the minimum supported 386 or a calibrated
cycle-accounting harness, including busy and overrun cases.

## 9. Request to rdc-winhid

### 9.1 DOS offer and what winhid must return

Not used, as section 5.1 says: record 0058, section 6, has the call in its place. The
pointer calls of sections 2 to 4 stand.

DOS offers the AL=00h discovery, marked AL=01h calls and
per-call buffer of sections 2 to 4, ID 2, and optional USB-only
packet reads. Winhid supplies normalized reports, renews from a
section 2 calling context, validates the minor and rediscovers
after a stop.
DOS offers no callback or retained producer pointer. For an
older RDCUDOS or unproved chain, keep independent operation
only where it cannot contend for the same IRQ, ports or mouse
binding. Otherwise decline combined service.

Agree the following INIT ABI or return a register-by-register
equivalent under question 1250. Use each driver's discovered
multiplex ID in AH, with proposed AL=04h, BX=5054h, SI=1
(protocol), CX=0 query / 1 PREPARE / 2 COMMIT / 3 ABORT /
4 RELEASE / 5 RELEASE_ACK. DX=0 on capability QUERY or PREPARE;
use a nonzero transaction cookie for status QUERY and the other
operations. Status QUERY returns OK with the cookie only for
Committed, BUSY for Prepared and DENIED for an unknown cookie. DI low byte 03h requests DOS INT 33h and
winhid AUX/C2h. The high byte carries the caller's multiplex ID
so the responder can check the peer's published AL=00h reply
through the live chain. No pointer, image entry or DOS service. Preserve
FLAGS, ES, BP and registers other than AX, BX, CX, DX, SI and DI.
On success return AX=0, BX=5054h, SI=1, DI=0003h and the
nonzero cookie in DX for a prepared or committed transaction
(zero for capability only), with DI high byte zero. Echo CX. Refusals use the section 2
AX statuses, with no ownership change. A capability reply
requires both parties' signature-checked discovery and a verified current
role/chain. Winhid must assign its AL=00h signature, version
and exact returned registers, reserved operation and skew gate
and publish them before DOS enables this route. DOS uses its
existing AL=00h reply.

The second driver publishes a staged resident AL=00h signature
and AL=04h service before any contested hook; all ordinary services
refuse or chain while staged. Save the old multiplex vector, use
ordinary INIT vector installation and verify it is top and answers
through the live chain. Both sides verify the staged identity. Keep the responder and its public block
in the portion retained on successful INIT. The ordinary hook
sequence promotes this publication itself without stacking a
second INT 2Fh entry.
The first is Standalone until successful PREPARE, then Prepared and
frozen. The second becomes Staged, with only disabled/pass-through
contested hooks and resident predecessors. Finish all failure-prone
checks and establish the BIOS registration conditions in section 5.1
before the final call. A refused/partial PREPARE has no reservation;
the second removes only its own verified top hooks, including the
staged multiplex publication, and declines combined service. No
retry of PREPARE. If preparation succeeded but staging fails, undo
second-side staging, ABORT by cookie, and then remove staged discovery.
If a link is buried, fence it and retain its code and data.

In the final interval the second driver saves FLAGS and the slave
PIC IRQ 12 mask bit, clears IF, masks IRQ 12, verifies the live vectors
and enters COMMIT. The responder checks IF exclusion and the mask,
cookie and staged chain and moves Prepared to Committed once.
The responder preserves the mask and return FLAGS. The second
keeps both exclusions through reply validation and commits its own
role before restoring IRQ 12's bit to the agreed state and restoring
FLAGS. Only then may the second service its new role. Neither side
calls a BIOS service or installs a vector in this interval. A bad
or missing reply permits a fixed same-cookie confirmation that
acknowledges only an already committed role or reports Prepared;
use QUERY with that cookie for confirmation. No repeated
hardware changes. If still uncertain, fence the second side,
keep IRQ 12 masked, retain both reachable sides until reboot. Never ABORT a possibly committed cookie
or reopen the old path based on an absent reply. Count the call
and confirmation against the bounded final interval. INIT is
idempotent through QUERY by cookie. Data registration is
deliberately non-idempotent (section 2). This refines the
registration paragraph of record 0048 section 4 (line 591)
without changing its decision.

For release, either side may send RELEASE to freeze route changes
and retire the source and relay as in section 5.3. While RDCUMOUS
owns the reader, RELEASE returns BUSY and the peer retries after
AL=03h release. On acceptance the peer completes its local
cleanup, quiesces input and detaches or leaves verified pass-through
hooks. Winhid then calls DOS RELEASE_ACK with the committed
cookie (DOS records that cookie locally when it loads second).
DOS verifies the chain, acknowledges with AX=0 and only then
reopens its standalone path. A repeat acknowledgement of the
last released cookie is idempotent. Winhid retains any
reachable handler until safe removal is proved. If rollback or
release cannot be proved, keep the contested path fenced and
the reachable code resident. Winhid must confirm the quiescence checks and busy refusal on
its own side, safe vector detachment and the mask contract. It
must also agree serial restart, BIOS claim retirement and
real/standard ownership ordering in section 5. For the live INT 74h
hook keep usb_held per live serial from the last accepted relay packet.
Use native_held | usb_held for status buttons in every native and
relay packet and convert the same OR for C206h (section 5.3.1).
Keep motion per path. Update and clear usb_held under the delivery
IRQ 12 and IF exclusion. At every serial retirement clear usb_held
and use the independent peer timer for the sole zero-motion cleanup
delivery through the live vector to the still-enabled handler
generation. Preserve native buttons and fence stale replies.

### 9.2 Windows producer offer

Agree this offer before Phase 7 producer code and then move it
to record 0010, task 7.3. DOS task 2.14 can proceed independently.
For question 1251, propose a protected-mode by-copy producer
entry in each Windows provider. Discover the RDC VxD with
INT 2Fh AX=1684h, BX=6D40h and check the returned ES:DI before
calling its protected-mode API with AX=5054h for capabilities.
Proposed success is AX=0, BX=5054h, DX=0001h and ES:DI the
dedicated producer entry, CX bit 0 Ready. A missing signature,
version or Ready bit leaves the existing front end selected.
For the 98/Me provider agree its ID and discovery with
rdc-usb-windows. Scope each entry to the provider lifetime.
Use AX=0090h/0091h/0092h and ES:BX a protected-mode selector
and offset to a writable 48-byte envelope (32-byte request
then 16 inline payload bytes, buf=0). Keep the same exact
buflen and payload rules except that the inline payload replaces
the DOS far address. Here REGISTER flags are zero.
Require AX and fn to agree. The Windows provider validates
VM/client, selector, limit, access and ownership before any
copy, copies at most the fixed envelope, and returns status
in AX and status with FLAGS and other registers preserved.
Use Windows tokens and inline addresses. Win16 MAILBOX accepts
only ops 0 and 1. Return BADARG for ops 2 to 5, DENIED for IDs
other than 2 and AWAY when provider or VM generation is gone.
Check lifetime at the live entry before touching the envelope.
There is no callback into winhid. These are proposed numbers and register widths
for a Win16 caller. Winhid must agree that caller or specify
the equivalent VxD service with its own registers, availability
and version checks. Keep the existing Phase 7 mouse callback
registration (function 1, CX:DX) in the opposite direction.
It is a delivery path after the provider accepts the new report.

Load the Windows provider and establish its single live mouse
consumer before selecting it for winhid. On refusal keep the
interim RDCMOU.DRV where permitted and preserve foreign
bindings. On teardown stop submissions, withdraw, deliver
release to the old consumer and quiesce client/VM callbacks
before freeing state or restoring a verified binding. Winhid
must give the runnable System VM boot-chain probe for question
1252, the returned presence values in section 6 and per-system
proof. Return the actual real-mode entry mechanism, execution
context, vector-chain identity and sentinel results separately for
95, 98 SE and Me. For question 1253 ask rdc-usb-windows and winhid
to name the 98 SE consumer binary, build commit, retail guest
edition/build and implementation and reading tasks. Agree the
substitution before counting that milestone. Until then the
original 98 SE exit remains owed.

For question 1256 the provider assigns each native device path
exactly one owner for the life of a source registration. The
enhanced-mode BIOS path in 0010 section 8.4 and the Windows 95
replacement's PS/2 path in 0038 section 8 keep their existing
devices. Winhid holds those devices out of reports at its native
input gate, before its aggregate, and offers only disjoint devices
whose ownership it can prove. Require a provider/peer agreement
on which producer paths are enabled on each target. If the same
pad can report either PS/2 compatibility motion or extra native
reports and the peer cannot prove disjoint paths, leave that pad
entirely with the existing owner. A later exclusive transfer must
first stop the old producer, quiesce callbacks, retire its held
mask and reset motion baselines before admitting the new one.
A Ready signature alone grants no native device ownership. For
98 SE and Me require the identified provider's equivalent route
and suppression evidence. Read one device on each route and
concurrent mixed input with exactly one delivery per report.

Scope the proposed Windows registration to one checked System VM
client and the current provider start. Renew through op 0 or 1
at least every 500 ms. Use a provider-maintained monotonic elapsed
clock based on its Windows host timer, expire at 2000 ms and
schedule retirement on the provider's own event path even when
the client has stopped. No BIOS tick or DOS token. Serialize expiry,
explicit withdrawal, client/provider loss and callback retirement
under the provider's event exclusion. Clear only that source's
held mask, invalidate its token and undelivered source deltas, and
publish the surviving aggregate, including release edges, to the
still-live owner. On provider stop fence admission and retire all
provider contributions while the old delivery endpoint remains
live; await any delivery still in flight before freeing state.
On consumer loss cancel its pending callbacks, clear its local
delivery state and rebase the next consumer on fresh admission.
A provider that disappears without orderly retirement grants no
right to call its saved entry; the consumer must fence that binding
and clear its local held state on provider-loss notification.
Require a proved loss notification or keep the integration disabled.

Only the System VM registers the producer. The provider selects
one delivery target using the existing VM owner route in record
0010 or 0038. Deliver in a DOS box only via that provider's
existing VM mouse delivery when it owns focus and has an eligible
consumer. No DOS-box source slot or second desktop delivery.
Retire delivery state on focus or VM loss before routing a fresh
initial state to the next owner. Preserve the System VM registration
when a DOS box closes. Verify a focused DOS box, its destruction,
a client that stops renewing while held, and provider teardown
with delivery in flight.

For question 1257 ask winhid to own the proposed task 3.2 follow-on
reading `3.2-R` (number subject to its roadmap), covering the
boot-DOS presence replies on 98 SE and Me. Task 11.5-R owns the
95 counterpart with winhid's probe. Request the named 98 SE
replacement integration and mixed-input reading under question
1253 separately. None of these readings is inherited from the
existing task 3.2 guest evidence.

## 10. Questions 1240 to 1260

Questions 1240 to 1249 and the DOS side of 1254 are decided. Questions
1250 to 1253, 1255 to 1257 and the rdc-winhid side of 1254 are open,
waiting on rdc-winhid (and rdc-usb-windows for 1253). Questions 1258
to 1260 record the decisions applied here.

- **1240. Call allocation.** (a) Pointer register, withdraw and
  mailbox at 0090h-0092h in 0.11. (b) Add separate AL functions.
  Recommended (a), preserving the request path and the 0.8 profile. The compatibility profile keeps the new functions
  absent. Decided under the maintainers' standing instruction, with independent review: (a).
- **1241. Transport and IDs.** (a) One by-copy version 1 mailbox
  with ID 2 reserved for winhid and a provider token. (b) Persistent
  source ring or callback. Recommended (a) for safe buffer lifetime. Decided under the maintainers' standing instruction, with independent review: (a).
- **1242. Overrun and abandonment.** (a) Full button snapshots,
  sequence checks and a 36-tick lease. (b) Require explicit
  withdrawal and replay queued transitions. Recommended (a), so
  loss and source death have a bounded effect. Decided under the maintainers' standing instruction, with independent review: (a).
- **1243. Arbitration and switches.** (a) Combine motion and OR
  per-source held buttons, with software-only winhid under /NOKBC
  and USB-only scope for /NOHID. (b) Pick one active source.
  Recommended (a), so both devices can be used together. Decided under the maintainers' standing instruction, with independent review: (a).
- **1244. Aux ownership and load order.** (a) Handoff in either
  order, with an explicit release and USB-only return packets.
  (b) Require one order and omit USB BIOS delivery with winhid.
  Recommended (a), preserving Windows 2.03 and question 1213. Decided under the maintainers' standing instruction, with independent review: (a).
- **1245. Windows presence.** (a) Probe the real-mode System VM
  signature and INFO, with an indeterminate outcome if unavailable.
  (b) Infer it from a file or a Windows VxD. Recommended (a). Decided under the maintainers' standing instruction, with independent review: (a).
- **1246. Windows split and 98 SE reading.** (a) Keep the DOS
  slice separate, Phase 7 for 3.x, Phase 11 for 95, and agree the
  98 SE consumer with rdc-usb-windows and winhid. (b) Request
  extending Phase 7 to 9x, which requires reopening D20 and the
  phase split. Recommended (a), with the 98 SE reading owed. Decided under the maintainers' standing instruction, with independent review: (a).
- **1247. mouse.drv ownership.** (a) Interim RDCMOU where allowed,
  preserve a foreign binding and require release or proved
  ownership for later Setup. (b) Replace the configured third-party
  driver automatically. Recommended (a). Decided under the maintainers' standing instruction, with independent review: (a).
- **1248. DOS VM lifetime.** (a) Refuse submissions through the DOS
  gate during Windows ownership and retire per-VM delivery state on
  VM exit. (b) Share DOS tokens and source slots across VMs.
  Recommended (a), keeping the System VM source independent. Decided under the maintainers' standing instruction, with independent review: (a).
- **1249. Budget and proof.** (a) Fixed storage, host cases first,
  then the recorded mode-specific readings. (b) Allocate shared rings
  and rely on guests for the first proof. Recommended (a), with the
  ceilings and readings in sections 7 and 8. Decided under the maintainers' standing instruction, with independent review: (a).

- **1250. Which INIT ownership exchange does winhid provide?**
  (a) The bidirectional query, prepare, commit, abort and acknowledged
  release of sections 5 and 9, with post-INIT data registration.
  (b) One enforced boot order with standalone ownership and no
  BIOS relay in combined mode. Recommended (a), to support either
  order under question 1213 with an explicit safe rollback. Open: waiting on rdc-winhid.
- **1251. Which Windows producer transport does winhid use?**
  (a) The versioned protected-mode by-copy entry in section 9.
  (b) An equivalent versioned, by-copy inter-VxD service, with its
  own register ABI and lifetime checks. Recommended (a) if winhid
  can call from Win16. Agree per provider before integration. Open: waiting on rdc-winhid.
- **1252. How does winhid establish boot-DOS presence on 95/98/Me?**
  (a) A peer System VM helper with a verified real-mode boot-chain
  call and the three section 6 results. (b) A DPMI Win16 helper
  where it independently passes the same boot-chain evidence,
  indeterminate elsewhere. Recommended (a), with results recorded
  separately for each system. A VxD lookup alone proves neither. Open: waiting on rdc-winhid.
- **1253. May the 98 SE reading use the rdc-usb-windows replacement
  mouse consumer in place of the requested Phase 7 driver?**
  (a) Agree that consumer as the reference, with a named binary,
  build and rdc-usb-windows integration task and winhid task 3.2
  as the joint milestone. (b) Leave the requested reading open
  until the request is changed. Recommended (a), subject to an
  agreed consumer and passing the 98 SE reading. RDCMOU.DRV
  remains the interim front end where permitted. Open: waiting on rdc-winhid and rdc-usb-windows.

- **1254. Which DOS reader serves while a combined BIOS sink is live?**
  (a) Give the peer BIOS route precedence over built-in INT 33h,
  with neutral INT 33h
  until detach and reset, and accept combined INIT hand-over only
  from a quiescent standalone owner. (b) Define explicit separate
  clients and a protocol to transfer a live standalone sink and
  preserve concurrent DOS reads. Recommended (a), since DOS cannot
  prove the identity or retirement of an arbitrary BIOS or INT 33h
  client. RDCUMOUS takes precedence under question 1260. Confirm
  the Windows 2.03 DOS-client limit and both
  quiescent boot orders with the maintainers and winhid. DOS side decided under the maintainers' standing instruction, with independent review: (a). Open: confirmation by rdc-winhid of the Windows 2.03 DOS-client limit and both quiescent boot orders.
- **1255. How does winhid restart and retire its BIOS relay?**
  (a) Agree the serial, start/close and disable acknowledgement in
  sections 2 and 5.3, with independent timer cleanup serialized
  against native IRQ 12. (b) Keep the software-only combined route
  pending an equivalent (superseded by 1258(b)). The remaining
  agreement covers peer cleanup mechanics and proof, including loss
  and handler replacement readings. Recommended (a). Open: waiting on rdc-winhid.
- **1256. Who owns native Windows motion and bounds source lifetime?**
  (a) Keep existing native PS/2 paths, admit disjoint winhid
  devices and use the provider clock and guarded teardown in
  section 9.2. (b) Require a proved exclusive native-path hand-over
  and a guaranteed client teardown service before admitting each
  source. Recommended (a), with per-provider arbitration and proof
  of provider-loss notification. Open: waiting on rdc-winhid.
- **1257. Where are the remaining boot-DOS presence readings owned?**
  (a) Add the winhid 3.2 follow-on reading for 98 SE and Me with
  per-system routes and use 11.5-R for 95. (b) Assign an equivalent
  named peer milestone and keep these readings open until it exists.
  Recommended (a), pending winhid confirmation of the task number
  and evidence. Keep the 98 SE substitution under question 1253. Open: waiting on rdc-winhid.


- **1258. Does release 1 carry the combined USB-to-BIOS relay?**
  (a) Software readers only in combined mode. (b) Keep MAILBOX ops
  2 to 5 and send every packet through live INT 74h (section 5.3).
  Decided by the maintainers: (b), with serial-scoped claims and
  Windows reader precedence. This answers the Windows 2.03
  delivery part of question 1212(a).
- **1259. Where do DOS producer calls run?** (a) Resident shell
  validation and a by-copy ring for publication at the next poll.
  (b) Synchronous image entry. Decided under the maintainers'
  standing instruction, with independent review: (a), with the
  section 2 interrupt contexts, lease independent of readers and
  wheel selection at ps2_flush.
- **1260. Which real/standard reader interface serves?** (a) Existing
  AL=03h with held-state seeding, arm/disarm ordering and BIOS
  relay precedence given to Windows. (b) A new reader handshake.
  Decided under the maintainers' standing instruction, with independent
  review: (a), with AUX-disjoint registration
  during BIOS capture and section 5.2's vector restore limit.
