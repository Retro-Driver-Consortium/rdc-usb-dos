# What the audio and MIDI cores would add to the core image

The measurement for the memory budget of design record 0002, section 2, and for
Phase 8 (roadmap tasks 8.2, 8.4 and 8.9; questions 861 to 863): rdc-usb-class-drivers'
`src/class/audio` and `src/class/midi` compiled with the options of the DOS core
image, linked with no library, and their code, data and BSS read from the linker's
map, together with the symbols the objects leave undefined. **A build-host reading
(single); host-only, not visible in a guest** (a guest can show no image's size),
and no machine was read.

## What was read

| Item | As read |
|---|---|
| rdc-usb-class-drivers | `9651a5525e0bd504ddd09854208b19aea97a6f16`, its dev head; `src/class/audio` has 22 C modules (the engine, the synthesizer, the glue, the USB Audio 1.0 and 2.0 parsers and models, the feedback and rate modules, the volume and capture modules, the off modules) and `src/class/midi` has three (the codec, the descriptor model and the engine). The image's pin `src/dos/class.commit` names `13729576a1a00c6cc065c24cb8e02be3abc7ab91`, at which this measurement was not made |
| rdc-usb-core | `8c92c76005e5ec57241e127b1769b4e959345712`, read for `src/include/rdcutypes.h` only, which the MIDI core's headers take |
| The compiler | the pinned Open Watcom 2 (D32), `wcc386` and `wlink`; the core image's own options, record 0005, section 3.1 (`-q -bt=windows -mf -s -zl -ox -zp4 -ei`), with the build's `-wx -we` added, so that any warning stops a module |
| The link | `format raw bin`, `option offset=0x80004000`, `option nodefaultlibs`, the image's own `order` line; no library is named, so no C runtime module is linked |
| The test | `tests/dos-host/audsize.py`, this measurement's own checks: 25 modules compiled, 0 failures; its reader refused the three malformed links it was given; with `--alters`, 4 of 4 altered copies refused |

The class checkout's commit is printed by the test and its files are the ones
compiled; the numbers below hold for that commit and are held to it.

## The segments

From the map of the link of both folders, and of the audio folder alone:

| Folder | Modules | Code | Data | BSS |
|---|---|---|---|---|
| `src/class/audio` | 22 | 70,735 | 17,304 | 18,806 |
| `src/class/midi` | 3 | 11,946 | 129 | 0 |
| Both | 25 | 82,681 | 17,433 | 18,806 |

The map's own segment table of the both link: `_TEXT` (class `CODE`) 82,681,
`CONST` 29, `CONST2` 17,392 and `_DATA` 12 (class `DATA`), and `_BSS` (class
`BSS`) 18,806; the addition is **118,920 bytes** of code, data and BSS. The MIDI
folder's share is the difference of the two links and includes the 138 bytes the
link places between the folders' code. No module declares a
stack (`Warning! W1014: stack segment not found`): the image's own stack is
unchanged, so the addition is code, data and BSS alone.

## The symbols the objects leave undefined

**The audio core leaves no host service undefined.** Its modules are pure, and
the engine is given its host's table (`struct aehost`, with the clock, the ring,
the cache flush, four tuning numbers and the no-synth flag) in `aeng_init` (rdc-usb-class-drivers'
design record 0017, section 10; `rdcuauet.h`), so nothing of a host is named at
link time.

**The MIDI engine leaves 22 of the class contract's services undefined**, and
each is already defined in the class adapter the DOS image builds:

| Where | Services |
|---|---|
| `src/adapt/rdcuclsh.c` | `RdcuClMemAlloc`, `RdcuClMemFree`, `RdcuClLock`, `RdcuClUnlock`, `RdcuClClockMs`, `RdcuClStall`, `RdcuClSleep`, `RdcuClEventInit`, `RdcuClEventSet`, `RdcuClEventReset`, `RdcuClEventWait`, `RdcuClWakeWork`, `RdcuClTimerAt` |
| `src/adapt/rdcuclac.c` | `RdcuClVersion`, `RdcuClDevInfo`, `RdcuClDevControl`, `RdcuClPipeOpen`, `RdcuClXferSubmit`, `RdcuClPipeClose`, `RdcuClPipeCancel`, `RdcuClPipeReset`, `RdcuClIfSelect` |

**The compiler's 64-bit calls are the eight helpers `src/common/rdcuar32.asm`
defines** (record 0005, section 3.2): `__U8M` and `__I8M` (one routine), `__U8D`,
`__I8D`, `__U8RS`, `__I8RS`, `__U8LS` and `__I8LS`. The objects call all eight,
from four modules: `rdcuauct.c` (`__I8D`, `__I8LS`), `rdcuauen.c` and
`rdcuausy.c` (six each: `__U8M`, `__U8D`, `__U8LS`, `__U8RS`, `__I8M`,
`__I8RS`) and `rdcuauvo.c` (`__I8M`, `__I8RS`). No other helper is called, so
Phase 8 needs no arithmetic helper the image does not already link.

## The budget

Design record 0002, section 2's window: at the largest pool, `/POOL:3584`, the 4 MB
window holds the 16 KB of paging tables, the pool of 3,584 KB and the image with
its BSS and stack, so the image has 507,904 bytes. The addition of 118,920 bytes
leaves 388,984 bytes of that for the image's own code, data and BSS, and one 4 MB
page table (question 33's decision) still holds.

A test record's figure for the image with BSS and stack is 273,408 bytes
(`docs/testing/dos-host-pool.md`, build D, `dev` merged at `863665d`); with the
addition that is 392,328 bytes and 115,576 bytes remain of the 507,904. The image
on this branch was not built (no whole build was run), so this last figure is
that record's and is not a reading of this branch's image.

## The altered copies

`audsize.py --alters` runs four altered measurements through the same checks, each
of which must fail; each did:

| Altered copy | Refused |
|---|---|
| a source copy calling a host service the image does not have | `RdcuHostUnknown_` is a new undefined service |
| a source copy converting a 64-bit value to `double` | `__U8FD7` is not one of the image's helpers |
| a source copy adding a 64-byte array | data 17,497 bytes, not the recorded 17,433 |
| the objects with `rdcuauvq.c` left out | 21 audio modules, not the recorded 22 |

Before the measurement, the test's reader is given three links that are not
measurements, and each must be refused: a failed link whose map has only its
header, a failed link that leaves an earlier link's complete map at its path
(the map is removed before every link), and a link with an error other than an
undefined reference. Each was refused (3 of 3).

## Not read in this isolated measurement

This section covers only the isolated measurement above. The image with the audio
and MIDI cores built into it was not built for it; the sections from S2a on read
the linked images. The class checkout at that image's pin, `13729576`. A guest: nothing of this is visible in
one. The engine's runtime behaviour with its host table, which is rdc-usb-class-drivers'
task 7.10's and its own host tests'. A real machine.

## S2a contract images

Single build reading. The core sources match
`4e47f1d4a81e9598a5a4fa51260c653f34571be5` and the class source folders
match `2c41d19a3ff40f8660ccae5641ac093228f36aa4`. Both images use
contract 0.42. The map links no C runtime library.

| Image | File bytes after padding | Bytes with BSS and stack | KB with paging tables | KB left in the window |
|---|---:|---:|---:|---:|
| Release | 1,200,512 | 1,358,064 | 1,344 | 6,848 |
| Test | 1,202,592 | 1,360,608 | 1,348 | 6,844 |

The mapped size comes from the image header at +12 less the link base
`80004000h`. Add 16 KB for the tables, round up to a 4 KB page, and
subtract from the 8 MB window. The test image gives the lower bound.
The next lower multiple of 64 KB is **6,784 KB**, down from 6,976 KB.

The same link inputs with the DOS sources at
`c2fa9f15bd730c2966feca97cc790186d32a9d72` give padded files of
1,059,456 bytes (release) and 1,061,536 bytes (test), with mapped sizes
of 1,198,144 and 1,200,672 bytes respectively. S2a adds 141,056 bytes to each file. Mapped growth is
159,920 bytes for the release image and 159,936 bytes for the test image.

The isolated contribution of the 28 audio and four MIDI modules is
157,593 bytes: 120,047 of code, 18,689 of data and 18,857 of BSS. That
reading excludes the DOS dispatch and host code, the arithmetic helpers
and image-level alignment. The WDM front ends are outside both readings.

## S2b and S2c contract images

Single build reading, contract 0.42, with core sources from
`4e47f1d4a81e9598a5a4fa51260c653f34571be5` and class sources from
`2c41d19a3ff40f8660ccae5641ac093228f36aa4`. Both maps have no C runtime
library module.

| Image | File bytes after padding | Bytes with BSS and stack | KB with paging tables | KB left in the window |
|---|---:|---:|---:|---:|
| Release | 1,204,432 | 1,365,200 | 1,352 | 6,840 |
| Test | 1,206,512 | 1,367,728 | 1,352 | 6,840 |

The image header and the window are read as for S2a. Both images leave
56 KB at the existing 6,784 KB maximum pool.

The bridge allocation, including both 65,536-byte rings, is 132,700 bytes
per retained audio function. The class allocator tries the heap first
under questions 1033 and 1170 of record 0036. With its header and alignment,
a split heap block consumes 132,720 bytes. The page fallback consumes
33 contiguous pages (135,168 bytes) and one large-block table entry.
Eight retained functions would consume 264 pages (1,056 KB) and eight
entries if every bridge used that fallback. These costs remain charged
while a function is gone. The bridge costs exclude the live class
instance and later stream allocations.

The DOS arena and binding fixtures exercised bad arenas, invalidated
streams, hand-over, interface claims, allocation refusal, device return,
saved settings and port identity. The pool model exercised the
allocator's heap-first and page-fallback paths. The list model read all
64 bytes of a removed device's entry. Guest playback, recording,
unplugging, and the two hand-over paths are still owed.

## S2e contract images

Single build reading, contract 0.42, with core sources from
`4e47f1d4a81e9598a5a4fa51260c653f34571be5` and class sources from
`2c41d19a3ff40f8660ccae5641ac093228f36aa4`. Both maps have no C runtime
library module.

| Image | File bytes after padding | Bytes with BSS and stack | KB with paging tables | KB left in the window |
|---|---:|---:|---:|---:|
| Release | 1,205,728 | 1,369,088 | 1,356 | 6,836 |
| Test | 1,207,808 | 1,371,616 | 1,356 | 6,836 |

The image header and window are read as for S2a. Both images leave 52 KB
at the 6,784 KB maximum pool. Both mapped images grew by 3,888 bytes.

A MIDI bridge is 10,496 bytes per function, including eight 1,024-byte
queues. A split allocation takes 10,512 bytes from the pool's heap with
its header. It is below the page fallback threshold. Eight retained
functions would take 84,096 heap bytes. These charges are inside the
pool and stay while a function is gone. The MIDI class instance and
its transport allocations are separate.

The host readings covered MIDI port enumeration, shared input,
queue refusal, short and oversized messages, partial drains,
removal with queued bytes and return to the same device numbers.
USB MIDI playback, capture and removal in a guest are owed.

## Contract images at the sound fix pin

Single build reading, contract 0.42, with core sources from
`4e47f1d4a81e9598a5a4fa51260c653f34571be5` and class sources from
`1d461d3730df18abde0644423ded06cdbe8e2880`, which carries the sound bridge
consumer and the removal fixes of rdc-usb-function-drivers' record 0105.

| Image | File bytes after padding | Bytes with BSS and stack | KB with paging tables | KB left in the window |
|---|---:|---:|---:|---:|
| Release | 1,208,416 | 1,371,968 | 1,356 | 6,836 |
| Test | 1,210,496 | 1,374,512 | 1,360 | 6,832 |

The image header and window are read as for S2a. At the 6,784 KB maximum
pool the release image leaves 52 KB and the test image 48 KB. The 4 KB
the test image lost since S2e came from S2d: the S2d sources at the earlier
class pin `2c41d19a3ff40f8660ccae5641ac093228f36aa4` already give a test image
of 1,372,496 mapped bytes, 6,832 KB left. The new pin and the ring checks add
2,016 mapped bytes inside the same page.

`audsize.py` reads the isolated audio and MIDI modules at this pin as 159,397
bytes: 121,667 of code, 18,693 of data and 19,037 of BSS, 28 audio and four
MIDI modules.

## Contract images with the ring in upper memory

Single build reading at the same core and class commits, with the DOS
host's changes that keep the wrap guard, admit isochronous streams against
the kept maxima and take a ring in upper memory. Both maps have no C
runtime library module. Each image linked once.

| Image | File bytes after padding | Bytes with BSS and stack | KB with paging tables | KB left in the window |
|---|---:|---:|---:|---:|
| Release | 1,208,704 | 1,372,256 | 1,360 | 6,832 |
| Test | 1,210,768 | 1,374,784 | 1,360 | 6,832 |

The image header and window are read as for S2a. Both images leave 48 KB
at the 6,784 KB maximum pool.

This reading and the copied-helper reading below used the sound branch's
pre-integration interface 0.12. Record 0035 assigns the integrated sound calls
interface 0.13.

The shell's read of the UMB link and the EMS page frame (record 0035,
section 3) moves the resident end of the interface 0.12 shell from
`7B6Eh` to `7C7Ah`: 268 bytes, 2,876 bytes past the interface 0.10
baseline. That is 60 bytes past the 2,816-byte target record 0049,
section 8, sets for the pointer slices and 708 bytes under its 3,584-byte
total.

## S2f resident placement

Build-host reading of the shipped interface profile. The shell was
assembled as it stood at the interface 0.10 baseline (`2cf9d75b`), at
the pointer sizing revision (`37665464`), and at the S2f design
(`aabbf93e`). The fourth assembly added only 2,304 zero bytes before
`resident_end` in a scratch copy. Each assembly exited 0.

| Shell | File bytes | Resident end offset | Growth from interface 0.10 |
|---|---:|---:|---:|
| Interface 0.10 baseline | 57,312 | 713Eh | 0 |
| Pointer sizing revision | 59,936 | 7B6Eh | 2,608 |
| S2f before changes | 59,936 | 7B6Eh | 2,608 |
| S2f with storage only | 62,240 | 846Eh | 4,912 |

The resident end is the address INIT returns to DOS. The earlier
pointer size record used the INIT buffer offset for this calculation.
The resident end leaves 208 bytes under the 2,816-byte cap in record
0049, section 8. The block alone would exceed that cap by 2,096 bytes
and the combined 3,584-byte cap by 1,328 bytes, before a hook or probe
is counted.

The image's resident data lives in a locked XMS block (record 0002,
sections 2 and 4.1). Its protected-mode mapping cannot supply an
`ES:DI` pointer to conventional or upper memory that the producer can
dereference in place. Adding the block to its 4,096-byte growth budget
therefore cannot satisfy the real-mode layout.

Both baseline images linked once with the core and class commits above,
with exit 0. The release image is 1,208,416 file bytes and 1,371,968
bytes with BSS and stack. The test image is 1,210,496 file bytes and
1,374,512 bytes with BSS and stack. There is no S2f driver or fixture
reading.

### S2f as built

Build-host reading. The block is no longer in the shell: INIT makes it
as 144 paragraphs of its own, with the sound helpers' paragraphs (the
UMB link's read and the later-USBWIN probe), and INIT's last step copies
the helpers there (record 0035, section 14.7, "As built"). The shell
keeps the hook's branch, a far entry for each helper and their data.
The interface 0.12 shell's resident end is `7BF2h`: 2,740 bytes past the
interface 0.10 baseline, 76 bytes under the 2,816-byte target of record
0049, section 8, and 844 bytes under its 3,584-byte total, so the
768-byte INIT hand-over reserve holds. The block's 2,304 bytes and the
helpers' paragraphs come on top, in an upper memory block where the XMS
driver gives one.

Single build reading of the images with the S2f sources, core
`4e47f1d4a81e9598a5a4fa51260c653f34571be5` and class
`1d461d3730df18abde0644423ded06cdbe8e2880`, contract 0.42, each linked
once with no C runtime library module:

| Image | File bytes after padding | Bytes with BSS and stack | KB with paging tables | KB left in the window |
|---|---:|---:|---:|---:|
| Release | 1,209,440 | 1,372,992 | 1,360 | 6,832 |
| Test | 1,211,520 | 1,375,536 | 1,360 | 6,832 |

Both images leave 48 KB at the 6,784 KB maximum pool.

## Contract images and sound modules at the merged pin

Single Open Watcom 2 host reading with class sources from
`d729143d40d0e2d4bdd9d5700847bc4fc02f3de4` and core headers from
`0b0a0fefec868ff55628358713537f5be487e31e`. The 28 audio and four MIDI
modules linked in isolation use 160,052 bytes, with 122,194 of code, 18,693
of data and 19,165 of BSS. The link leaves the same 27 host services
and eight integer helpers as the sound fix pin. The size reader
refused all three malformed link fixtures.

The contract 0.43 images were separately linked from those pins with
the shipping interface profile. The reserved space includes the image,
BSS, stack and the paging tables, rounded up to a page.

| Image | File bytes after padding | Bytes with BSS and stack | KB with paging tables | KB left at a 6,784 KB pool |
|---|---:|---:|---:|---:|
| Release | 1,232,320 | 1,396,224 | 1,380 | 28 |
| Test | 1,234,400 | 1,398,752 | 1,384 | 24 |

## Contract images at the core 0.2.2.0 pin

The images at contract 0.46, with core headers and units from
`a4db21a3eb516440c84829f0772ff85132e8b7e9` and the same class sources,
the shipping interface profile, linked once with Open Watcom 2:

| Image | File bytes after padding | Bytes with BSS and stack | KB with paging tables | KB left in the window |
|---|---:|---:|---:|---:|
| Release | 1,270,368 | 1,441,584 | 1,424 | 6,768 |
| Test | 1,272,336 | 1,444,000 | 1,428 | 6,764 |

6,784 KB no longer fits the 8 MB window beside either image. The next lower
multiple of 64 KB is 6,720 KB, which leaves 48 KB and 44 KB, and is the new
most of `/POOL:n`. `/XFERPOOL:n` still falls back to 0 KB there.

## Contract images at contract 0.47

The images at contract 0.47 (rdc-usb-core record 0121), with core headers
and units from `1703a4110457973cce7dae7ecc31ec81e2c1af5c` and the same class
sources, the shipping interface profile, linked once with Open Watcom 2, at
rdc-usb-dos `899a7cb1` (the full build; the switch fallback of
`rdcu_ini_xhci_rules` in):

| Image | File bytes after padding | Bytes with BSS and stack | KB with paging tables | KB left in the window |
|---|---:|---:|---:|---:|
| Release | 1,275,520 | 1,446,800 | 1,432 | 6,760 |
| Test | 1,277,472 | 1,449,200 | 1,432 | 6,760 |

Built from the 0.2.2.0 branch head before it (`a4db21a3`) on the same
build host, the images were 1,270,832 and 1,272,784 bytes, 1,428 KB each
with the paging tables. At `/POOL:6720` both images now leave 40 KB, 4 KB
less than before: the build adds a fixed 16 KB for the paging structures to
the image's bytes with BSS and stack and rounds the sum up to the next 4 KB,
so the larger release image takes 1,432 KB in place of 1,428 KB. Earlier at this pin, before the fallback, the release image was
1,273,712 bytes and still left 44 KB.

## Sound modules and contract images at the function-driver 0.2.1.0 pin

Single Open Watcom 2 host reading with class sources from
`fe22b2bc6de239b234f93141bdf70fa9913afc4a` and core headers from
`a4db21a3eb516440c84829f0772ff85132e8b7e9`: the 28 audio and four MIDI
modules use the same 160,052 bytes, with 122,194 of code, 18,693 of data
and 19,165 of BSS, and leave the same 27 host services and eight integer
helpers; `tests/dos-host/audsize.py` holds them at this pin. Its four
altered measurements and three malformed links were refused. A targeted
link of the images at this pin, not the full build:

| Image | File bytes after padding | Bytes with BSS and stack | KB with paging tables | KB left in the window |
|---|---:|---:|---:|---:|
| Release | 1,274,048 | 1,445,264 | 1,428 | 6,764 |
| Test | 1,276,000 | 1,447,664 | 1,432 | 6,760 |

## Contract images without what nothing calls

With the cameras, USB in Windows 3.1 and the start from USB in the image,
and the functions nothing calls left out by the link: the figures are in
[design record 0002, section 4.52](../design/0002-dos-driver.md).

## The pool with the deep queues

What the driver's own figure lines gave on an emulated PC with one
controller, its USB sound device attached and no stream open, each a single
guest reading at the default pool of 3,840 KB. The heap includes the sound
bridge's block of 132,700 bytes.

| Controller | Heap in use at most (bytes) | DMA pages |
|---|---:|---:|
| UHCI | 321,568 | 9 |
| OHCI | 317,440 | 4 |
| EHCI with its UHCI companions | 491,712 | 17 |
| xHCI | 713,536 | 43 |

They were read with earlier pins, before the 64 KB event segment.
`tests/dos-host/poolsplit.py` starts from these figures where it says what
runs together on one PC, and [the pin record](dos-pin.md) has its results.
Readings at this pin are owed.
