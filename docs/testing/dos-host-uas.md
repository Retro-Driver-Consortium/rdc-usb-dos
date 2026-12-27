# DOS host tests of streamless UAS

Design record [0046](../design/0046-uas.md), task 3.1. The inputs were
rdc-usb-dos at `aec78aa8` before the integration, rdc-usb-core at
`9c407d0c776d7a483cfdfa2f4e32b4aed5f8dd01` and rdc-usb-function-drivers
at `b0a6d00466df83201af2cb9d6764ef8acffdcc10`. The host compiler was
Open Watcom 2.

## Contract and storage model

The first run against the unchanged DOS binding had 81 checks and 16
failures. It did not select the high-speed UAS path or the separate
BOT alternate. The expanded fixture had 131 checks and 54 failures
against the same unchanged source, and passed all 131 checks with
the binding, with the normal and 0.9 API host builds.

The selection and interface-order cases ran against the original
streamless binding with 250 checks and 38 failures. They reproduced
the refusal of BOT after an initial EHCI STALL or xHCI IO status and
the dependence on which storage interface appeared first. The Status
IU cases then ran against the fixed selection code with the original
DOS sense path. That run had 262 checks and six failures, all for
descriptor-format DATA PROTECT or UNIT ATTENTION. With the shared
SCSI decoder, both API variants of the contract link model passed all
262 checks. The standalone contract model passed 516 checks with
the normal API and 629 with the 0.9 API. The DOS read/write model
passed 114 checks and rejected all nine of its altered copies.

The reset and ownership fixture ran 347 checks against `a05f3b45`
and found 21 failures. Old DOS mappings could write the replacement
medium, and kept READ and INQUIRY transfers stranded engine heap.
With both fixes, the contract link model passed all 347 checks in
each API variant. The standalone contract model passed 516 and 629
checks in the normal and 0.9 API variants, respectively.

The logical-unit reset, shared-status keep and probe evidence cases
ran 383 checks against the prior binding at `40b6369e`. They found
17 failures. Both API variants passed all 383 checks with the fixes.
The standalone contract model passed 516 checks with the normal API
and 629 with the 0.9 API.

The fixture offers complete configurations to the production DOS
class binding and supplies asynchronous completions on the chosen
endpoints. It checks high-speed UAS on EHCI and xHCI, BOT at full
speed, both interim SuperSpeed cases, invalid descriptor and pipe
usage, and a refusal at each UAS pipe open. It records every select in
the modeled core. An explicit select settles the initial refusal when
it succeeds. A failed alternate rollback leaves no slot. The model
checks both interface orders, restoration of UAS on the second
interface and return of the pool on unplug. With constrained heap the
native BOT alternate still binds. The storage
slot sees protocol 62h, reads and writes a sector through Ready IUs,
flushes and reads 64 KB through the modeled park path. A timed-out
command issues ABORT TASK and a later read succeeds. Unplug during
an outstanding write leaves the detach owed to the worker, which
removes the slot and releases the class allocations. The write is
issued once. The existing block and INT 13h models exercise the
mapping above this slot interface. Fixed and descriptor Status IUs
give the DOS path the same write-protect result and medium-loss
handling.

The recovery model validates task management functions and their
referenced tags. It withholds both responses or returns a failed
ABORT TASK response followed by a failed or missing LOGICAL UNIT
RESET response. An unanswered ABORT TASK quarantines the only
management tag, so this engine goes to port reset without sending
a LOGICAL UNIT RESET IU in that case. EHCI and xHCI reset a stalled
read with an outstanding data transfer. The reset drains the data
transfer without copying its DMA buffer to DOS. The device swaps
between two sector stores without sending UNIT ATTENTION. The old
mapping gets 06h/28h without reaching the new medium. Service
advances the slot generation, and the next read reaches the new
medium. A failed ABORT TASK followed by a successful LOGICAL UNIT
RESET swaps the medium on LUN 5 without a port reset or UNIT ATTENTION,
on both EHCI and xHCI. The old mapping rejects its next write, service
publishes the new generation, and the other removable LUN retains its
generation. Direct port reset, fixed media and failed restore are
also covered.

Heap exhaustion after the first UAS pipe opens and DMA fragmentation
after two opens both pass admission, force a real allocation
failure, and unwind to BOT. Detach restores the pool to the fixture
baseline. A kept READ and a kept attach INQUIRY release engine heap
while retaining 16 DMA pages each. Four repeated READ cases keep
the same amount on each cycle. A kept shared Status IU on either
controller also retires the slot before unplug and keeps one DMA page.
A deliberate late core callback after retirement, and before unplug
in the shared-status case, leaves the reused heap pattern and pool
counts intact. The orphaned transfer has the same late callback check.

The allocator measured 34,080 bytes of class heap and 35 DMA pages
resident per streamless device. A 64 KB command took the class heap
to 99,808 bytes, including allocator rounding, with the same DMA
page count. Two 16-page runs serve the data endpoints and three
one-page allocations serve the command and status endpoints. The
class model ran at the 3,840 and 7,104 KB pool bounds. Its fabricated
controller handles do not measure controller queue heads, rings,
staging or DMA use under mixed devices.

`uasalter.py` makes altered copies for omitted UAS preference,
omitted BOT alternate selection, omitted UAS work during a wait,
blocking a settling select after STALL, retrying after failed rollback,
configuration-order storage selection, omitted port and LUN reset
generation invalidation, omitted shared-status keep tracking, and
omitted engine heap retirement. All ten copies failed their intended
checks.

`uasrig.py` passes 14 cases for topology, QMP, multi-LUN I/O and
the verdict. The three replayed regression cases against the prior
rig had eight failing assertions. The positive matrix requires a
complete descriptor inventory and the negotiated speed, transport
and alternate at the hot-plug port. Successful I/O by BOT in a
high-speed UAS leg fails the verdict. The SuperSpeed refusal
requires a completed unbound probe for a UAS-only device. The
two in-flight unplug copies choose the LUN 0 marker when slot and
letter order are reversed.

The native BOT fixture at `c404d7b8` reproduced both unsafe advances
to a second storage interface, after an ambiguous xHCI select and
after a kept INQUIRY. The selection watch and the kept check prevent
both advances. A clean select refusal still permits the next storage
interface. Both API variants pass 391 contract link checks, and all
13 UAS altered copies fail their intended checks. The class-glue
model links with the storage hook in its mock, passes 181 checks,
and detects all 32 altered copies.

The boot rig passes 282 checks. The original verdict accepted a
normal DOS boot over BOT or without a valid drive 80h sector probe.
The UAS verdict now requires the loader's target-port descriptor and
high-speed UAS binding in each start, a separate DOS driver binding
after a successful hand-over, and a direct INT 13h read that matches
all 512 bytes of the boot image's sector zero. The BIOS-only, UAS-only,
and combined probes assemble. These checks ran without a guest.

The native BOT case for a kept GET MAX LUN published a disk on the
second interface before the adapter latched control-transfer retention.
It now leaves the device unbound and retains the control DMA after
absence. Both API variants pass 394 contract link checks. All 14 UAS
altered copies fail their intended checks. The standalone contract
models pass 516 and 629 checks with API 0.8 and 0.9 respectively.

The storage rig passes 17 host cases. Replaying the restart cases
against the previous rig produced six failures. The rig now checks the
target's speed, protocol and advertised alternate again after a warm
restart. It finds the DOS letter by the PLUG.TXT marker, including when
the BIOS assigns no disk number. The original BOT fixture still
requires the driver to serve BIOS disk 82h. The loader rig checks
direct INT 13h reads from UAS-only media.

## Images and pool limits

File sizes and resident spans are from the DOS core headers and
link maps. The span includes BSS and stack.

| Image | Before file (bytes) | Before span (bytes) | After file (bytes) | After span (bytes) |
|---|---:|---:|---:|---:|
| Release | 913,008 | 1,036,496 | 942,176 | 1,065,664 |
| Test | 913,728 | 1,037,216 | 942,912 | 1,066,400 |
| Release with the 0.9 API | | | 955,232 | 1,092,336 |
| Test with the 0.9 API | | | 955,952 | 1,093,072 |

The normal images take 1,060 KB with the paging tables rounded to
pages. The 0.9 images take 1,084 KB. Both 3,840 and 7,104 KB of
core pool fit all four images in the 8 MB window. The 0.9 images
leave 4 KB of the window at the maximum core pool, so the optional
128 to 256 KB generic transfer reservation is unavailable there,
as in record 0045's fallback. At the default pool the maximum
generic reservation fits the window. The 13,492-byte loader and
the DOS core fit the data area of a standard 1.44 MB FAT12 start
floppy together with the saved sector and the optional configuration.
The loader interpreter passes 123 checks and the shell API model
passes 182 checks.

## Host regression checks for bridged discovery

The contract-link fixture reattaches two-LUN UAS disks through the DOS
disk watch and block layer. It checks the identity with a USB serial
and revision, preserves the LUN bits, and checks that changing the
product or serial leaves drive 80h away and does not match the old
disk's reserved letter. Reattaching the original disk reclaims both
mappings. On EHCI and xHCI, the fixture holds the unit INQUIRY data
and withholds the task-management response. The probe ends without a
port reset, closes its four pipes before selecting BOT, reads a sector
through BOT, and releases heap and DMA on detach.

The direct Watcom host links pass 427 checks with each API setting.
The same tests against the former driver units fail 11 checks.
The standalone contract models pass 516 and 629 checks, and
`uasalter.py` rejects all 16 altered copies. The storage rig passes
17 cases. The boot rig passes 284 checks, including both refusals
of `--case core --uas-model`, which the former CLI accepted.

## Native Bulk-Only descriptor regression

The contract-link model presents a high-speed EHCI drive with only a
Bulk-Only alternate. The well-formed control binds. Before the fix, the
three variants fail to bind and log their protocol: a total length one
byte larger than the bytes returned, a stray trailing byte, and two
trailing zero bytes. With native attach restored on its own, the
length-mismatch case binds but still fails its BOT protocol log check.

With both fixes, all four cases bind at alternate zero without an
explicit select, log protocol 50h and detach. The direct Watcom links
pass 439 checks with each API setting. All 18 altered copies are caught,
including the two that restore the native attach refusal and the
incorrect binding log. The standalone contract models pass 516 and
629 checks. The storage rig passes 17 cases and the boot rig passes
284 checks. These are host readings.

## Readings owed

On MS-DOS 6.22 and FreeDOS 1.4 use the part 5 storage rig in
`tests/dos-host/hostrun.py`. Read high-speed UAS on EHCI and qemu-xhci,
dual-alternate BOT on UHCI and OHCI at full speed, dual-alternate
BOT at SuperSpeed, and refusal of a SuperSpeed UAS-only device.
Include descriptors and negotiated speed, two LUNs, I/O and flush,
safe removal and replug, outstanding I/O and the BIOS/loader INT 13h
mapping as in record 0046. Use `tests/boot/bootrun.py` with the USB SCSI
bridge for the loader and hand-over readings. Read controller plus
class allocation peaks, alignment, contiguous runs, rollback, two
xHCIs, mixed devices, /NOMSC and the loader. The streamed SuperSpeed
case is owed after the common core stream service. No guest was run
in this reading.

## Sparse UAS LUN identity

The contract-link fixture first attaches physical LUNs 0 and 5, then
reattaches the same USB device with LUN 5 alone. A read reaches LUN 5,
drive 80h stays away, and LUN 5 keeps its slot identity and DOS letter.
Physical LUN F5h has a different key from LUN 5.

With the new fixture and the storage glue at `cdda9283`, the API 0.8
contract link ran 450 checks with seven failures. Both API settings
pass all 450 checks with the fix. The altered copies restore the dense
index in the key, report the dense index for the letter match, or omit
the upper physical LUN bits. All 21 altered copies were caught. The
standalone contract models pass 516 and 629 checks, respectively, and
the storage rig passes 17 cases. These are host readings.

## Short INQUIRY after UAS discovery

The contract-link fixture presents a high-speed EHCI device whose
REPORT LUNS and engine INQUIRY succeed. The DOS unit probe receives
four bytes and GOOD status from its INQUIRY. The four UAS pipes close
before BOT opens, both for a BOT alternate on the same interface and
for BOT on a separate interface. The fixture reads and compares a
sector and checks that detach releases the slot, pipes, heap and DMA.
A removable unit without a medium still binds UAS and detaches cleanly.

The contract links run 460 checks per API setting. Each has six
failures with the former wrapper and passes all 460 with the fix.
All 23 altered copies are caught, including the copies that accept
an empty storage instance or require media for a standing unit.
The standalone contract models pass 516 and 629 checks and the
storage rig passes 17 cases. These are host readings.

## Empty native probe and default BOT alternate

The native fixture accepts the first BOT interface's alternate but
returns peripheral qualifier 3 to its INQUIRY. The second BOT
interface must read a sector through its own bulk endpoint and
release its slot, pipes, heap and DMA at detach. A native BOT
removable unit without a medium still binds. The EHCI fixture refuses
the UAS select for interface 32 before changing its alternate. BOT
must read at alternate zero with no second select.

Before the fixes the contract link failed three checks for the empty
native probe and the default BOT binding and select count. Both API
settings now pass all 467 checks. All 25 altered copies fail their
intended checks. The standalone contract models pass 516 and 629
checks and the class-glue model passes 181.

The storage rig compares the full target raw sector before safe
removal and after replug. Its verdict requires a successful cache
flush, proof that the target's slot was stopped, a fresh transport
probe and new read evidence. The storage rig passes 19 cases. The
same cases run with the former verdict report 13 failing assertions.
These are host readings.

## Uncertain writes, descriptor ranking and rig checks

On EHCI and xHCI, the fixed-disk fixture accepts WRITE(10) data and
withholds the final Status IU. It answers ABORT TASK on EHCI and drives
recovery through port reset on xHCI. The block write fails with exactly
one WRITE IU, the generation holds, and an independent read returns
the accepted data. Removing the uncertainty result or restoring the
block retry makes the model fail. The data model also compares every
byte against an independent pattern and reads a separately seeded
high LBA. SuperSpeed fixtures use 1,024-byte bulk packets and endpoint
companions.

The long configuration model advertises 34 storage interfaces in
about 60 KB. An earlier interface has usable BOT and wrong UAS pipe
usage. The later valid UAS interface binds, the descriptor loop
checks the allowance in batches, and departure from a parked probe
ends the walk before a select. Removing the pipe-usage check or the
budget check makes the model fail. This measures checkpoint behavior
using the model's forced budget expiration. The longest uninterrupted
turn on a 386 with the PIT clock remains to be measured. The pinned
engine scans a compact view of at most 62 bytes (record 0046,
section 8). Controller alternate selection and endpoint validation
still walk the original configuration.

The Open Watcom contract links pass 551 checks at each API setting.
All 34 altered copies are caught. The storage rig passes 32 cases,
the boot rig passes 288 checks, and the FNCALL rig passes 15 cases.
All 73 altered boot copies are caught. These are host readings.
The storage disconnect trace and boot hotplug sequences await guest
readings.

## Final host readings at core 4e47f1d4 and function-drivers 1c21f9df

Both API variants of the Open Watcom contract link pass 591 checks.
The pipe models pass 69 and 70 checks, and the contract models pass
658 and 771. The block, read/write, eject and PIT models pass 887,
114, 56 and 900,819 checks respectively. The class glue passes 181
checks and catches all 32 altered copies. The UAS link catches all
48 altered copies, and the read/write model catches all nine.

The storage rig passes 35 cases, the boot rig passes 288 checks and
catches all 73 altered copies, and the FNCALL rig passes 15 cases.

The UAS binding reserves its 64 KiB CPU buffer at attach. Full-size
commands reuse the allocation. The model reports 99,744 resident heap
bytes, up to 100,160 peak heap bytes and 35 DMA pages per streamless
binding in the class-only fixture. The original per-command allocator
fails the reuse check. A separate direction-specific fixture admits
data-out, receives DATA PROTECT while the transfer is pending and
reports write protection with one WRITE IU. Restoring the old sense
ordering, retry or result folding each fails that fixture.

These are host readings. Guest I/O, elapsed 386/PIT timing and
controller-inclusive pool fit remain owed.

## Host integrity check of the boot legs

Legs 6 and 9 of record 0046 end with `fsck.fat -n` on the first
partition of the run's overlay. With `--host-fsck-deferred` the check
reads `DEFERRED` and the leg is INCOMPLETE, with exit 3; it is not a
pass. The run records the SHA-256 of its overlay, of the base image
and of the extracted partition. `tests/boot/fsckover.py` later checks
the saved overlay against that run's `result.json`. It refuses an
overlay whose base image hash, or extracted partition hash, is not the
run's, and writes the verdict and the hashes into the result. The
free-count hint is accepted on FreeDOS 1.4 only. A failed overlay
conversion is a fault, not an unavailable checker.

The boot rig passes 344 checks and catches all 91 altered copies,
including those that let a deferred check pass, accept the hint on
MS-DOS 6.22, report a failed conversion as unavailable, or skip the
base image or partition hash. The storage rig's topology test passes
44 cases. These are host readings.

Legs 6 and 9 ran at 4ef88e95 with the check deferred. Their run
folders stayed on the remote host, so each `result.json` was rebuilt
from the queue log: the verdict line, the base image hash and the
reason the check did not run. Those runs predate the overlay and
partition hashes, so the saved overlays are tied to them by the base
image hash only. `fsckover.py` checked the four saved overlays:

| Leg | Case | fsck.fat exit | Output beyond the summary | Verdict |
|---|---|---:|---|---|
| 6, MS-DOS 6.22 | serve | 0 | none; 140 files | PASS |
| 6, MS-DOS 6.22 | hand-over | 0 | none; 149 files | PASS |
| 9, FreeDOS 1.4 | serve | 1 | the free-count hint only | PASS |
| 9, FreeDOS 1.4 | hand-over | 1 | the free-count hint only | PASS |

Each is a single emulator reading.

## S3 emulator reading limits

After the final replug, the unplug rig checks the directory entry
for PLUG.TXT and compares the read of S64K.BIN. The two-LUN case also
compares the copies on each LUN and checks their bytes on the host.
These checks leave S8M.BIN and the rest of the volume unchecked after
the interrupted write. No CHKDSK or host fsck runs on those images.

Each unplug pass is a single emulator reading and depends on timing.
In another FreeDOS attempt, the 120-sector write completed GOOD before
detach and the pending-I/O check failed.

The initial-boot rig pairs slots in registration order with partitions
in disk-index order. It checks distinct slots, disks and letters,
identifies each LUN by its root marker, and compares bytes against each
LUN's backing image. Leg 2 omits the BIOS BOT stick, so that reading
covers the two UAS LUNs at start.
