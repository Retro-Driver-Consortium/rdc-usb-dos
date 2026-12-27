# DOS INT 14h decoder and COMM staging measurements

Design record 0016, sections 14.3 to 14.5. Build-host shell readings
with core contract 0.42 and the generated package includes. The four-port
shell differs in SER_N alone and measures the four-port storage layout.
No guest or hardware reading was made.

## Linked shell

| Bytes | API 0.8, two ports | API 0.8, four ports | API 0.12, two ports | API 0.12, four ports |
|---|---:|---:|---:|---:|
| Serial code, fixed data and alignment before the port area | 2,098 | 2,098 | 3,488 | 3,488 |
| Port area with 512-byte RX and 256-byte TX rings | 1,680 | 3,344 | 1,680 | 3,344 |
| Private ownership and channel rows | 0 | 0 | 104 | 208 |
| Serial include total (ser_area_end minus ser_part) | 3,778 | 5,442 | 5,272 | 7,040 |
| End with /NOSER and without /IRQ (ser_part) | 22,438 | 22,438 | 26,564 | 26,564 |
| Serial on, without /IRQ (ser_area_end) | 26,216 | 27,880 | 31,836 | 33,604 |
| End with /IRQ (resident_end) | 28,298 | 29,962 | 33,918 | 35,686 |
| Shell including INIT storage (initbuf) | 56,224 | 57,888 | 62,512 | 64,288 |
| Segment room above initbuf | 9,312 | 7,648 | 3,024 | 1,248 |
| Separate staging cost without /IRQ | 0 | 0 | 4,100 | 4,108 |
| Separate staging cost with /IRQ | 0 | 0 | 4,098 | 4,106 |

The listing counts the serial include from ser_part to ser_area_end.
The port area has a 16-byte header, one 64-byte block per port and
one ring pair per port. API 0.12 has a private 52-byte row per port
after the rings. INT 14h uses the caller's stack. All four
shells use the 4 KiB mbrbuf fallback because a 16 KiB chunk at
initbuf would cross offset 10000h. /NOSER changes what DOS keeps
resident. The shell image still contains the serial include.

The 4,096-byte COMM block has its own segment and is outside the
shell segment's size accounting. INIT reserves it after the
retained shell in the same conventional or UMB load allocation,
ahead of the scratch buffers. The cost includes the paragraph
padding after the retained shell: 4 and 12 bytes without /IRQ, and
2 and 10 bytes with /IRQ, at two and four ports. With serial disabled
or placement refused, the staging cost is zero. At four ports
the API 0.12 shell fits with 1,248 bytes of segment room. At two ports
it has 3,024 bytes of room.

## Stack and applicable caps

The shell's request and IRQ stacks each reserve 1,024 bytes.
The 8086-class host interpreter's vector paths reached 78 bytes
on the caller stack including the six-byte INT frame. The existing
nested case reached 72 bytes on the outer stack at the fake pass,
then 52 bytes on the nested stack. Those depths sum to 124 bytes
if the same stack is used for those paths. The shell's real wait
loop on the 386 host interpreter reached 128 bytes on the caller
stack with entry frame, BIOS tick sampling and its call to a stub
in place of callcore. Both API profiles gave the same depths.
These are stack writes observed in the two host interpreters,
with the BIOS, switch to the image and image work stubbed. The
serial path's total on a live private stack and maximum nesting
through those stubs remain unmeasured.

The caps for a new serial decoder are the DOS shell's 64 KiB
segment, the existing shell stack allocations and the 8 MiB core
window. Record 0049, section 8 assigns its incremental shell and
stack budgets to the pointer work. Those allowances are separate
from serial. The build window equation rounds the linked image
end including BSS and stack plus 16 KiB up to 4 KiB and adds the
pool. At RDCU_POOL_MAX = 6,976 KiB that leaves 1,216 KiB for the
rounded image and paging tables. These NASM readings assemble
only the shell, so they do not establish a linked image margin.

Question 1300(a) leaves the function table and vectors as the floor.
The FD linked size is owed. To decide the executable option, FD
needs to supply the compact decoder's linked code and data, the
host adapter and continuation costs, the no-runtime link result
and a stack high-water reading or bound under nested entry. Use
those measurements with a linked 16-bit DOS comparison including
the glue, both API profiles, and the chosen area and staging layout.
FD's V86 link size alone cannot show whether the DOS shell fits.

## Conformance fixtures

The two host-only files under tests/dos-host contain one JSON
object per line. In rdcui14.tbl the pair (code, mode) is the key.
Codes are hexadecimal strings, with >1B denoting the range
above the last dispatch slot. Register names are lower-case.
The table describes matched dispatch. BIOS-only numbered FOSSIL
extensions are tagged. A dos: n/a operation tag records an
unsupported operation whose DOS reply is still checked.

In rdcui14.vec the steps of each case share memory and worker
state. The baseline snapshot is COM1, present, open, 9600 8N1,
DTR and RTS high and empty rings, with mode set by the case.
The initial object can override port fields, seed rings or caller
memory, set the timeout and BIOS tick, and supply worker state.
The call object overrides the register defaults in Rig.call.
Unlisted returned registers retain their input. The delta object
gives final values for changed port fields, and abi_1_delta
gives the line-generation difference for the shipped ABI. Ring
entries are pairs of zero-based offsets and byte values. The
runner checks the whole area after applying only the fixture's
listed changes, the order of publications, worker operations
and passes, interrupts and caller writes. Caller bytes are hex,
with @name standing for the assembled offset and segment of
the 1Bh name. @name[:3] is the first three bytes of that pointer
in a short reply. Events are relative to the start of each call,
indexed by its one-based worker pass.

The two dos: n/a cases with ownership stay outside the DOS vector
coverage. The section 14.4 ownership fixture checks the resident
owned replies and the mixed portless scan. The table's entries for 10h, 14h, 16h and 17h record,
respectively, the unsupported control-character scan, watchdog,
timer registration and restart. Other FD host services and V86
ownership are outside this host reading. The existing 386
request-loop cases still cover parked requests. The new fixture
runner executes the resident INT 14h assembly with a fake worker.

On Windows and Linux, 84 DOS vectors gave 2,635 checks per API
profile with no failures. The runner rejected the corrupted AX,
the missing function and the missing mode coverage, and each of
S2 through S6 and O1 through O7. The pre-existing 17,367 8086
checks and 117 386 scenarios passed on each host. The 20 existing
8086 altered copies and 14 request-loop altered copies were
refused by their original checks on both hosts.

Section 12.6 mentions six write-order alterations. The suite now
has seven (O1 through O7). Section 14.3's status reply on both
paths of 05h refers to the BIOS get and set forms. The FOSSIL
exit leaves AX and BX as passed, even when it ends a break.
Above 1Bh, FFFFh applies after a port has been selected, and an
unmatched call still chains. Both modes' numbered extensions
appear in the table because the handler uses one dispatch table.


## Transfer, S2c

The API 0.12 shell was assembled at both configured port counts
with the same generated package includes and core contract as
the comparison shell. The four-port assembly changes SER_N
alone. Both builds keep the 512-byte RX and 256-byte TX rings.

| Bytes | Two ports | Four ports |
|---|---:|---:|
| Segment room before S2c | 3,024 | 1,248 |
| Serial retained without /IRQ | 32,268 | 34,060 |
| Serial retained with /IRQ | 34,350 | 36,142 |
| Shell through INIT storage (initbuf) | 62,944 | 64,736 |
| Linked growth including alignment | 432 | 448 |
| Segment room after S2c | 2,592 | 800 |

## Transfer guards and masked windows

The linked shells use the same includes and 512-byte RX and 256-byte
TX rings as above. Changing only SER_N selects the four-port build.

| Bytes | Two ports | Four ports |
|---|---:|---:|
| Serial retained without /IRQ | 32,372 | 34,164 |
| Serial retained with /IRQ | 34,454 | 36,246 |
| Shell through INIT storage (initbuf) | 63,056 | 64,848 |
| Linked growth since the start of S2c | 544 | 560 |
| Growth since the preceding reading | 112 | 112 |
| Segment room | 2,480 | 688 |

The four-port build uses the 560 bytes assigned to S2c and leaves the
480 bytes assigned to S2d and the 208 assigned to S2e. This reading is
for the current rings.

The build-host fixture enters via INT 2Fh with IF set, advertises
1,024 TX bytes and room for 1,024 RX pairs, and stocks the rings to
return 512 RX pairs and accept 256 TX bytes. The table follows
section 3's interrupt boundaries: start at INT or when the path clears
IF, stop when IF is restored. The ring-only call holds one interval.
The optional calls reopen IF before entry and again after the timer
returns. Maintenance-first spends the timer entry on the owed start.
The parked reply leaves the request TAKEN for a later entry. In both
cases the shell still moves the maximum at commit. The counts agree
at both port counts.

| Path | Contiguous masked interval | Steps | Two-port host elapsed, us | Four-port host elapsed, us |
|---|---|---:|---:|---:|
| Ring-only | INT to IRET | 6,503 | 12,611-38,138 | 13,012-20,344 |
| Completed | INT to worker admission | 567 | 1,230-1,670 | 1,259-1,981 |
| Completed | Timer guard and completed turn | 33 | 74-149 | 75-166 |
| Completed | Guarded commit to IRET | 6,016 | 11,048-14,830 | 12,745-18,315 |
| Maintenance-first | INT to worker admission | 567 | 1,191-1,648 | 1,245-1,889 |
| Maintenance-first | Timer guard and owed start | 48 | 102-155 | 105-197 |
| Maintenance-first | Guarded commit to IRET | 6,015 | 11,551-31,065 | 12,048-17,163 |
| Parked | INT to worker admission | 567 | 1,197-2,050 | 1,249-1,967 |
| Parked | Timer guard and park return | 33 | 74-152 | 73-123 |
| Parked | Guarded commit to IRET | 6,014 | 11,309-47,875 | 11,817-18,589 |

TRANSFER's guarded commit to IRET after the optional worker pass moves
512 RX pairs and 256 TX bytes in 6,014 to 6,016 steps with IF clear
across the completed, maintenance-first and parked paths. This is
estimated at about 1 ms on a slow 386. Its calibrated DOS timing
remains open under D34.

Elapsed ranges are from seven readings per path and port count on the
build host, with a monotonic clock sampled at the observed IF transitions.
They include interpreter and host scheduling time. The fixture executes
the linked shell's timer entry and supplies the gate and image replies.
A separate native build-host reading times the serial class fixture from
its service entry to a control park, from resume to return, and through
the next turn that applies the RX purge. Across seven readings these
intervals took 960-1,470, 870-1,200 and 1,020-1,560 host counter ticks,
respectively. Time spent parked is excluded. These readings use the
fixture's controller and scheduler. D34 timing for the complete DOS
image and mode switch in a running DOS system, with its calibrated
counter or PIT clock, remains open.


## Ownership lifecycle, S2d

The linked shell uses the same package includes and core contract
as the preceding reading. Both layouts retain the 512-byte RX
and 256-byte TX rings. The fixes fit within the shell and staging
spans while retaining the 208 bytes allocated to S2e.

| Bytes | Two ports | Four ports |
|---|---:|---:|
| Shell through INIT storage (initbuf) | 63,504 | 65,312 |
| Linked change from the first S2d shell | -16 | -16 |
| Linked growth since S2c | 448 | 464 |
| Serial retained without /IRQ | 32,676 | 34,484 |
| Serial retained with /IRQ | 34,758 | 36,566 |
| Segment room | 2,032 | 224 |
| INIT staging allocation | 4,096 | 4,096 |
| Private arena code and state in staging | 600 | 644 |

The linked four-port INT 08h fixture starts with IF set and four
contested held slots. The chained handler returns with IF clear.
Each slot can advance four MCB headers and make one additional
candidate-root read at conclusion. The fixture samples both
passes, a live or missing root, an inconclusive root recheck,
a changed block count and a changed current PSP. Its longest
masked path reconfirmed four owned roots at the end of the
second pass. The contiguous interval from INT to
IRET on the section 3 basis was 1,052 instructions, about 0.18 ms
using the preceding slow-386 instruction-rate estimate. At the
maximum instruction count, seven readings per case on the build
host ranged from 2,197 to 6,050 microseconds. Those elapsed times
include instruction interpretation and host scheduling. No image
worker pass runs in these readings. The calibrated DOS timing
for D34 remains open.


## Associated RX status, S2e

Both port counts were linked with the same package includes and
core contract used for the preceding shell. The growth includes the
reservation and copy code, publication field, resident span check
and linked alignment. The image checks legacy worker payloads.

| Bytes | Two ports | Four ports |
|---|---:|---:|
| Shell through INIT storage (initbuf) | 63,712 | 65,520 |
| Linked growth since S2d | 208 | 208 |
| Serial retained without /IRQ | 32,756 | 34,564 |
| Serial retained with /IRQ | 34,838 | 36,646 |
| Segment room | 1,824 | 16 |
| INIT staging allocation | 4,096 | 4,096 |
| Private arena code and state in staging | 594 | 638 |
| Separate RX status allocation | 1,024 | 2,048 |
| Total outside the shell when both are reserved | 5,120 | 6,144 |

The staging range starts at the next paragraph after the retained
shell, with up to 15 bytes of leading alignment. The sideband
starts at the staging end and needs no further pad. The class pin
allocates staging alone. An image with the extended callback table
uses the larger INIT reservation when that range fits. INIT sets
the caller bound from the retained reservation in both layouts.
The legacy span check adds four bytes to the retained shell at
each port count after the busy arena handoff is shortened. The
shorter INIT copy path keeps the total linked size at both counts.

A single linked host reading per path and port count before the legacy
span checks were added populated the sideband with alternating status bytes and transferred 512 RX pairs
and 256 TX bytes. Both port counts returned every pair before RXRD
and took the same number of masked instructions. The ring-only call
took 7,071 steps from INT to IRET. The guarded commits after the
completed, maintenance-first and parked turns took 6,566, 6,565
and 6,564 steps respectively. Calibrated DOS timing remains open.


## S2 CODE allocation

The contract 0000002Bh builds use the same generated package for both
readings. The four-port reading changes only the port count. RX and
TX remain 512 and 256 bytes per port.

| Bytes | Two ports | Four ports |
|---|---:|---:|
| Shell through INIT storage before relocation | 64,800 | 66,608 |
| Segment room before relocation | 736 | -1,072 |
| Shell through INIT storage after relocation | 63,168 | 64,976 |
| Segment room after relocation | 2,368 | 560 |
| Linked shell reduction | 1,632 | 1,632 |
| Resident shell without /IRQ | 31,968 | 33,776 |
| Resident shell with /IRQ | 34,050 | 35,858 |
| XFER validation and reply | 541 | 541 |
| XFER span check | 46 | 46 |
| XFER zero-field check | 11 | 11 |
| XFER commit and its transfer, take, release, status and lease paths | 1,336 | 1,336 |
| Far returns to shell callbacks | 78 | 78 |
| CODE template | 2,012 | 2,012 |
| CODE reservation including paragraph padding | 2,016 | 2,016 |

The original XFER body through the end-token helper was 1,358 bytes.
The lifecycle evidence consumer, timer, and Windows broadcast latch
were 73, 137 and 13 bytes in that shell. The owned dispatch and its
reply path were 80 bytes. The root and arena call glue used 33 bytes.
Moving XFER validation and reply along with commit reaches the margin
with a boundary confined to the staged exchange. The existing 4,096-byte
staging reservation still holds the arena walk. The additional CODE
range is contiguous with staging and precedes any RX status range.

The two- and four-port host fixtures exercised the relocated XFER
with a separate code segment. They checked exact XFER replies with
staging alone and with no reservation, legacy and pointer request
frames in the CODE range, and legacy payloads in or ending at CODE.
The placement checks covered conventional and load UMB limits, EMS
frame exclusion, the INIT scratch boundary, and the returned break
address. Altered copies that skipped the CODE copy, marked it ready
early, saved the template on the live INIT request stack, admitted CODE
into caller spans, or bypassed a placement bound were rejected.

## The departed and replaced wait replies

With the departed-wait replies of record 0016 section 14.4 (the rings'
line status without a status bank read, one shared helper for both waits)
the linked shell through `initbuf` is 63,216 bytes at two ports and
65,024 bytes at four, which leaves 2,320 and exactly 512 bytes under
65,536.
