# The class pin at a5592e7 and the programming interface's first step

Design record 0011, section 15, steps 1 and 2: rdc-usb-class-drivers pinned at `a5592e7`, `src/cdrom` added to the pin check, its CD core linked and called by nothing; and design record 0007's first step (its section 11): the installation check's public block, the call through the shell's request slot, `RDCU_FN_INFO` (interface 0.2, with the CD drive count of record 0011's question 177) and `RDCU_FN_CDREQ`. The build-host checks are of the build; the guest readings are **emulator readings, in QEMU, each single**; none was taken on a real machine.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/fncd`: the pin at `e6fa2d1`, the interface at `d03bb6c` (both on `dev` at `cec8f82`), `dev` merged at `8efbc5c`, and the changes below to the mouse driver's discovery, the shell's far copies and the public block's state on the two commits after `8efbc5c`, by `scripts\build.ps1 -Target all` with `WINUSB_SRC` set, no warning, no name unresolved at the link: `RDCUDOS.SYS` 30,352 bytes, `a05320c7588543770d1ab49d29252b8fb1979b64ba8cbeaa700520865205660b`; `RDCUCORE.BIN` 168,708 bytes, `9535703f7b2be85ed4330787630eb7ab01293cfba0f452caa290d99d51b86506`; the test build's `RDCUCORE.BIN` 168,760 bytes; `RDCUMOUS.DRV` 2,598 bytes, `f50ddebc0264c69b6095d55b688b584cde47b4c088fb06028e2d5b28e2b7ea9d`; `RDCUWHL.EXE`, `RDCUINS.EXE` and `RDCUUNI.EXE` the same bytes as before the change |
| rdc-usb-core | `1fbca9085b74d03bff78d8cff3590734262b19fe` (`src/dos/core.commit`, unchanged), a detached work tree at that commit, compiled unmodified |
| rdc-usb-class-drivers | `a5592e746c0df2c2f4a9fc32241936e695b29d18` (`src/dos/class.commit`), a detached work tree at that commit, compiled unmodified |
| The checks | `pitmodel` 900,819 checks, `rtcmodel` 1,480,645, `irqmodel` 167, `keymodel` 146, `apimodel` 74 (new), the arithmetic helpers' `ar32` 102,236 and `ar16` 9,136, `insttest` 212, each 0 failures; `scripts/check-api.py --self-test` passed and `check-api.py` 66 names, 0 differences (new); the import check's self-tests 0 cases not as expected, the import check 2 and 12 binaries, 0 failures; no C runtime library in any map; `python scripts/arrival/dosranges.py check` 0 failures (421 ranges, 397 edits, `rdcudos.asm`, `rdcumx.inc` and `rdcumous.asm` 0 differences), its self-test 0 failures; `python scripts/arrival/arrival.py check` 73 files, 0 differences, the exact comparison 0 differences, its self-tests 0 failures; every tracked file ASCII with CRLF |
| The Linux build | Not run: the kit read here holds Open Watcom 2's Windows binaries only. `scripts/build.sh` was changed in step with `build.ps1` and not run |
| The test scripts | `tests/dos-host/fnrun.py` (new) with `FNINFO.COM` (`tests/dos-host/fninfo.asm`, 2,448 bytes, `751ff67c100ecea5e8e2485a3b34f1b129d6a9fae2a80a4e75120820d230dfd5`), `fnrun.py --aside` on FreeDOS 1.4, and `readrun.py --scenario win3` over this driver and over the driver built at `cec8f82` (with rdc-usb-class-drivers at `172b494`, its pin then: `RDCUDOS.SYS` 29,696 bytes, `71e7bebafb9d3e01...`), each on a qcow2 overlay over the base image, deleted with the stick when the reading was written down |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32` (`-m 16` for Windows 3.0 in standard mode). MS-DOS 6.22 and FreeDOS 1.4 with the XMS driver alone (`--mem raw`), `DEVICE=`; for the mouse driver, MS-DOS 6.22 with Windows 3.0 in `C:\WINDOWS`; the base images of `docs/testing/winusb-1.2-baseline.md`.

After `dev` at `e6924f0` (design record 0012) was merged into the branch, and again after the changes below, `scripts\build.ps1 -Target all`: every check as above, 0 failures; `dosranges.py check` 0 failures (421 ranges, 397 edits), `arrival.py check` 0 differences. The changes, after the first reading: `RDCUMOUS.DRV` checks the public block's signature, major version and mouse layout before following its offset, and takes the answer of a driver from before the public block as it is (`mb_locate`); the shell gives every far address it copies to or from the same linear address with the most room after its offset, so that no copy wraps at a segment's end (`fnorm`): an offset below 16 below 1 MB, and in the HMA, where the segment would carry past `FFFFh`, the segment `FFFFh` with the linear address less `FFFF0h` as the offset; and it brings the public block's state up to date after the gate has been asked. `RDCUCORE.BIN` and the other outputs did not change. The readings below are of the build with them.

## Step 1: the pin

| Read | Result |
|---|---|
| The build with rdc-usb-class-drivers at `a5592e7` and `class.commit` still at `172b494` | Stopped by the pin check: "rdc-usb-class-drivers is at a5592e7..., whose files under src/storage, src/hid differ from those of 172b494..." |
| `git diff --numstat 172b494 a5592e7 -- src/storage src/hid src/include` in rdc-usb-class-drivers | `src/storage/rdcumsco.c` alone, 6 lines added and 1 taken away: in `ExecuteOnSlot`, a refusal of START STOP UNIT or PREVENT ALLOW MEDIUM REMOVAL with ILLEGAL REQUEST is no longer answered as success on a slot of type 5 (a CD drive); a disk's is, as before |
| `rdcumsco.c` at each commit compiled with the image's options and disassembled (`wdis`), labels and offsets set aside | Only `ExecuteOnSlot` differs, 2,472 bytes from 2,445; every other function of the file the same length and the same instructions |
| The build with the new pin, before the CD core was linked, against the build at `172b494` | `RDCUDOS.SYS`, `RDCUMOUS.DRV`, `RDCUWHL.EXE`, `RDCUINS.EXE`, `RDCUUNI.EXE` the same bytes; `RDCUCORE.BIN` 162,652 bytes, from 162,620, the 27 bytes of `ExecuteOnSlot` and their alignment |
| The CD core linked (`rdcucdco.c`, `rdcucdmc.c`, unmodified) | No name unresolved; code 2,224 and 2,676 bytes, no data; `RDCUCORE.BIN` 167,548 bytes, 4,896 more; nothing calls it |

A DOS disk slot never reaches the changed answer: the host takes a disk only of a slot of type 0 (`rdcu_stor_watch`), and the storage core gives a CD logical unit the type 5. The disk readings (`hostrun.py --part 5`), which record 0011, section 9, names for the change, were not made again here; the outputs show the change only in `ExecuteOnSlot`.

## Step 2: the interface, on MS-DOS 6.22

`fnrun.py --system msdos622 --mem raw`: `piix3-usb-uhci` with a `usb-kbd` on port 1 and a `usb-storage` stick of 32 MB (FAT16) on port 2, which SeaBIOS numbers at boot. At the prompt `C:\RDCU\FNINFO > C:\RDCU\FNINFO.TXT`, then `C:\RDCU\FNINFO` on the screen; the file read back from the overlay after QEMU had stopped. The two runs answered the same but for the time since the start.

| What `FNINFO` read | Answer |
|---|---|
| The scan from `C0h` | Taken at `C0h`: `AL` `FFh`, `BX` `'RD'`, `CX` `'CU'`, `DX` `0002h` |
| The public block at `ES:DI` | `RDCB`, version `0002h`, size 20, id `C0h`, state 0, the mouse block at `+0F2Ah`, its layout `0001h`, segment `02A3h` (the driver's), reserved 0 |
| `RDCU_FN_INFO`, 108 bytes | `AX` 0, status 0, `retlen` 108: version `0002h`, state 0, first drive `E:`, contract `00000003h` (0.3), switches 0 and 0; core commit `1FBCA9085B74D03BFF78D8CFF3590734262B19FE`, class commit `A5592E746C0DF2C2F4A9FC32241936E695B29D18`; build `RDCUDOS (draft)`; controllers running 1, left 0; devices 2; disks 1; units 2; keyboards 1, pointers 0, CD drives 0; heap free 162,080 bytes |
| `RDCU_FN_INFO`, 4 bytes | `AX` 0, `retlen` 4; the buffer `02 00 00 04` and then the program's own `EE EE`: nothing written past the fourth byte |
| `RDCU_FN_INFO`, 0 bytes | `AX` 4 (`RDCU_E_SMALL`), `retlen` 0 |
| Code `0010h` (`RDCU_FN_USBTREE`, not built) | `AX` 1 (`RDCU_E_BADFN`), `retlen` 0 |
| `RDCU_FN_CDREQ`, a 26-byte IOCTL input header for unit 0 | `AX` 0, `retlen` 0, the header's status `8102h` (error, done, drive not ready) |
| The public block's state, read again after `RDCU_FN_INFO` | 0 |
| `RDCU_FN_INFO` again, its request block at `(DS+100h):FFF0` and its buffer at `(DS+110h):FFF8`, each crossing its segment's end | `AX` 0, status 0, `retlen` 108 (read back at the same linear addresses); its bytes those of the call before but the time; the 512 bytes at `DS:1000` to `DS:11FF`, where a copy that wraps would have written, as the pattern written before |
| `RDCU_FN_INFO` again, its request block and buffer in the HMA (free space from INT 2Fh `4A01h`, DOS=HIGH), given as `FD2E:FFF0` and `FD30:FFF8`, segments whose offsets carry past `FFFFh` | `AX` 0, status 0, `retlen` 108 (read back at `FFFF:xxxx`), its bytes those of the call before but the time |
| `AL` `02h` | `AX` `FFFFh` |

`fnrun.py`'s checks: every line as the interface's rules give it, 0 failures. The driver's log named the id (`shell: the interface on INT 2Fh: multiplex id C0h`). `MEM /C` at the boot: `RDCUDOS` 15,984 bytes; its resident part is 628 bytes larger than before the step (`resident_end` at `3DF3h`, from `3B7Fh`, by NASM's listing of `rdcudos.asm` at the two commits).

## Step 2: serving, standing aside and serving again, on FreeDOS 1.4

`fnrun.py --system fd14 --mem raw --aside`: the same machine, the USB keyboard given a display of its own so that the commands reach the PS/2 keyboard. `FNINFO` redirected to a file at the prompt, then after `JEMM386 LOAD NOEMS` (a VCPI server the driver was not loaded under; its log: `shell: V86 mode under a VCPI server the driver was not loaded under: the driver stands aside, serving nothing`), then after `JEMM386 UNLOAD`.

| What `FNINFO` read | Serving | Standing aside | Serving again |
|---|---|---|---|
| The public block's state (scan, and after the call) | 0, 0 | 2, 2 | 0, 0 |
| `RDCU_FN_INFO`, 108 bytes | `AX` 0, `retlen` 108, state 0, the counts as on MS-DOS 6.22 (1 controller, 2 devices, 1 disk, 2 units, 1 keyboard) | `AX` 0, `retlen` 108, state 2, the same counts and commits, from the copy the image kept (its time 11,108 ms, the last pass before) | `AX` 0, `retlen` 108, state 0, time 25,351 ms |
| `RDCU_FN_INFO` across a segment's end | `AX` 0, `retlen` 108, the same bytes, nothing written at the wrap | The same (the shell's copy of the kept answer) | The same |
| `RDCU_FN_INFO` in the HMA (`FC84:FFF0`) | `AX` 0, `retlen` 108, the same bytes | The same (the kept answer copied into the HMA) | The same |
| `RDCU_FN_INFO`, 4 bytes | `02 00 00 04`, nothing after | `02 00 02 04`, nothing after: the state byte the shell's | `02 00 00 04` |
| `RDCU_FN_INFO`, 0 bytes | `RDCU_E_SMALL` | `RDCU_E_SMALL` | `RDCU_E_SMALL` |
| Code `0010h` | `RDCU_E_BADFN` | `RDCU_E_AWAY` (7), `retlen` 0 | `RDCU_E_BADFN` |
| `RDCU_FN_CDREQ` | `AX` 0, header `8102h` | `RDCU_E_AWAY`, the header untouched (`0000h`) | `AX` 0, header `8102h` |
| `AL` `02h` | `FFFFh` | `FFFFh` | `FFFFh` |

`fnrun.py`'s checks: 0 failures for the three. The public block already showed state 2 at the installation check while standing aside: the timer's polls ask the gate within a tick of JEMM386's loading, before any call, so this reading cannot show the call's own ordering (the state brought up to date after the gate is asked), only that the state reported is the gate's.

## The Windows 3.x mouse driver, after its change

`readrun.py --scenario win3 --hc uhci --wincmd "C:\WINDOWS\WIN /S" --win-wait 60 --ram 16`, Windows 3.0 in standard mode, as in `docs/testing/dos-host-win3-mouse.md`, a `usb-kbd` and a `usb-mouse` from boot: `RDCUMOUS.DRV` (`mb_locate`) follows the public block's offset after checking its signature, major version and mouse layout, or takes an older driver's answer as it is: read over this driver, and over the driver built at `cec8f82` (`--driver` its build, `--windrv` this one's), which answers `DX` `0001h` with `ES:DI` at the mouse block.

| The DOS driver | Multiplex id | Pointer to the corner, onto the menu (pixels) | Click: the File menu (pixels) | Two notches down, two up (pixels) | Cursor keys from the DOS driver (Down, Up) | PS/2 mouse moved (pixels) | Typed in Notepad (pixels) | Windows left | INT 33h after Windows | Checks |
|---|---|---|---|---|---|---|---|---|---|---|
| This driver | `C0h` | 143, 212 | 7,552 | 1,443, 0 | 0, 0 | 0 | 1,977 | yes; the USB keyboard typing after it | the motion counted, 80 | 23 of 23 |
| The driver at `cec8f82`, before the public block (`DX` `0001h`, `ES:DI` the mouse block) | `C0h` | 143, 212 | 7,552 | 1,443, 0 | 0, 0 | 0 | 1,977 | yes; the USB keyboard typing after it | the motion counted, 80 | 23 of 23 |

The shell's mouse flags in the log while Windows ran: `3000h` (`CBF_MBOX` and `CBF_WINMBOX`), the mailbox mode the mouse driver sets once it has found the block. Over both drivers every count of pixels is the same, and the pointer's moves, the click and the typing are those `docs/testing/dos-host-contract-0.3.md` read (its notches 1,443 and 0 as well). The first reading of this step, before `mb_locate`, read 173, 182, 1,413 and 30.

## What was not read

Of record 0007, section 8: the busy refusal (a call from an interrupt handler during a call); the answers while Windows 3.1 in 386 enhanced mode has the controllers (the same paths as standing aside, read above); the call's own ordering of the state against the gate (above); VCPI from the start, loaded high; other controllers; a Windows program's call in real and standard mode; `RDCU_FN_INFO` with no controller started (state 3). The disk readings after the pin's move. The Linux build. No machine.

## Task 1.18 slice 1: the native request address and the 0.8 refusal

The DOS target's Open Watcom and NASM build produced `RDCUDOS.SYS` and
`RDCUCORE.BIN` with the pins in `src/dos/core.commit` and `src/dos/class.commit`
and with `RDCU_API_V09` off. Each guest had a single QEMU 11.1.0 emulator
reading using `tests/dos-host/fnrun.py --mem raw` and its default UHCI
controller. The rig read FNINFO's answers back from each guest's overlay.

| Guest | `00A0h` in conventional RAM | Request at `FFF0:000F` | New checks |
|---|---|---|---|
| MS-DOS 6.22 | AX and status `0001h` (BADFN), retlen 0 | AX `0009h` (BADARG), returned to DOS | 2 of 2 passed |
| FreeDOS 1.4 | AX and status `0001h` (BADFN), retlen 0 | AX `0009h` (BADARG), returned to DOS | 2 of 2 passed |

The existing FNINFO checks passed in both guests. The installation answer
and the public block gave version 0.8. INFO returned 108 bytes with status
OK both across the original segment boundary and in the HMA.

With 32-bit GCC under WSL, the API model passed 328 checks with the flag
off and 434 with it on. The enabled model caught all 24 altered copies.
The contract model passed 449 checks. The WINUSB compatibility program's
host test passed 362 checks and refused all 40 altered copies.

## Task 1.18 slice 1: upper-memory requests and reserved functions

Single QEMU 11.1.0 readings on UHCI with the rebuilt release driver and
interface 0.8. The VCPI cells used EMM386 NOEMS on MS-DOS and JEMM386 NOEMS
on FreeDOS, with DOS=HIGH,UMB. FNINFO allocated two paragraphs from the
DOS upper arena and kept its payload in conventional memory.

| Guest | DOS driver mode | Conventional codes and FFE1 | HMA codes | INFO at FFE0 | UMB checks | DEVICEHIGH checks |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 | Raw | 17 of 17 | 16 of 16 | Passed | No UMB available | |
| FreeDOS 1.4 | Raw | 17 of 17 | 16 of 16 | Allocation unavailable | No UMB available | |
| MS-DOS 6.22 | VCPI | 17 of 17 | 16 of 16 | Passed | 19 of 19, segment CE59h | 2 of 2 |
| FreeDOS 1.4 | VCPI | 17 of 17 | 16 of 16 | Allocation unavailable | 19 of 19, segment CD09h | |

All 16 codes from 00A0h through 00AFh returned BADFN in AX and status with
zero retlen in conventional memory, the HMA and both allocated UMBs.
FFFF:FFE1 returned BADARG in every cell. MS-DOS allocated the top of the
HMA and INFO at FFFF:FFE0 returned 108 bytes in both cells. The assembled
shell entry model also checked both addresses with both flag settings.
INFO still returned 108 bytes across the original segment boundary and
in the HMA. In both UMBs, INFO returned 108 bytes and CDREQ completed
with drive-not-ready header status 8102h.

On MS-DOS 6.22, MEM /C reported all 240 resident bytes of RDCUCD.SYS in
upper memory after DEVICEHIGH. MSCDEX registered RDCUCD01 unit 0 as E:.
The rig had no USB optical drive attached.

A separate single FreeDOS 1.4 raw-mode reading with --aside passed 17 of
17 conventional and FFE1 checks and 16 of 16 HMA code checks before,
during and after the gate closed. The four legacy FNCALL probes returned
AWAY while it was closed. The first reading of the expanded probe
overwrote part of FNINFO's redirected output on FreeDOS. FNINFO now
restores the HMA bytes it borrowed before writing output.

Open Watcom on Windows and Linux passed 335 API model checks with
RDCU_API_V09 off and 441 with it on. The models detected all 3 shipped
dispatch alterations and all 24 enabled dispatch alterations on each
host. The assembled shell entry model passed 25 checks on each host,
including the 0.9 overlap test at INIT's resident end. The compatibility
program's host test passed 362 checks and detected all 40 altered
copies. The public header compiled standalone in 16- and 32-bit Open
Watcom C with only the project include path. The API check matched all
462 names. The types, text and lists checks passed.

### Repeated FNINFO calls and the production shell default

Five single QEMU 11.1.0 readings on UHCI passed on the same release
driver. The assembled production shell matched the shell used in the
guest readings byte for byte.

| Guest and mode | FNINFO outputs checked | INFO at FFFF:FFE0 | BADARG at FFFF:FFE1 |
|---|---|---|---|
| MS-DOS 6.22 raw | 2 | 2 passed | 2 passed |
| MS-DOS 6.22 VCPI with DEVICEHIGH | 2 | 2 passed | 2 passed |
| FreeDOS 1.4 raw | 2 | Allocation unavailable in both | 2 passed |
| FreeDOS 1.4 VCPI | 2 | Allocation unavailable in both | 2 passed |
| FreeDOS 1.4 raw with --aside | 3 | Allocation probe disabled | 3 passed |

Each output passed the 16 conventional and 16 HMA BADFN checks. The
second FNINFO call in each MS-DOS cell reused the first call's allocation.
Both VCPI cells passed the UMB checks twice. DEVICEHIGH placement and
MSCDEX registration both passed, and all four FNCALL probes returned
AWAY in the aside cell.

The Windows host passed 44 shell API checks. These include 16 BADFN
checks from the production assembly and two build script checks. The
altered shell with the 0.9 default enabled failed all 16 production
BADFN checks.

## Task 1.18 slice 2: generic USB ownership

The 0.9 API model checks IDENT, OPEN, CLOSE and ticket-zero POLL alongside the argument, buffer and reserved-code checks. The remaining transfer calls check arguments before looking up a handle. Nonzero tickets on live handles answer BADARG and leave the lease deadline alone. Transfer starts answer UNSUPPORTED for a live owner. The default API model checks BADFN for the full native block. Altered copies exercise both settings.

The ownership model uses a fake millisecond clock, tree presentations and drain hook. It checks IDENT size queries and fields, lease bounds and renewal across clock wrap, exclusive ownership, the four-open limit, stale and exhausted generations, handle nonreuse and exhaustion, and withdrawal on close, expiry, refunction, absence and stop. The model holds a drain open to check BUSY reason 2 and verifies that an unplugged presentation does not own a replugged one. Both builds run the model and its altered copies.

The DOS contract model checks publication after binding, refusal for a claimed composite or an unproved attachment, storage refusal on another alternate and after registered slots are removed, hub and incomplete configuration refusals, controller ownership, and generation and handle validation through absence and refunction. It exercises the real IDENT dispatcher with an output range in the public block, the saved caller pointer, and shell code, and checks BADARG with the destination untouched. It also checks lease capacity after loss of a controller whose work stays parked, revocation at the recovery stop, and legacy eject and replug after native generation exhaustion.

The assembled shell model checks the production request slot's offsets and the bounds INIT publishes with and without the IRQ part. It exercises CLOSE, CANCEL and POLL with both caller IF values, checking that interrupts stay disabled on the direct path and on refusal, and that IRET restores the caller's IF. A V86 transition closes the gate. The model checks that a refused stop leaves it closed and that the old handle is revoked before the first admitted call in real mode or under the original VCPI vector. A guest reading of 0.9 ownership and calls from TSRs is still owed.

## Task 1.18 slice 3: generic USB single transfers

The 0.9 flag was enabled for the new calls. The focused Open Watcom image
builds used rdc-usb-core `9c407d0c` (contract 0.41) and the class checkout
`b0a6d004`. The image checks passed for the release and test variants with
the flag in both states. With the flag enabled the image and tables occupy
1,052 KB of the 8,192 KB window, leaving 36 KB at `/POOL:7104`. INIT falls
back to the base XMS block at that setting. The default `/POOL:3840` leaves
room for the whole draft `/XFERPOOL` range.

- The shell model assembled the production shell. It routed large POLL
  to the work stack only with the worker idle, and read a refusal when
  the worker parked before admission or the DOS gate closed. It kept
  interrupts off for the bounded path and restored the caller's IF.
  The XMS-only A20 fixture read one-shot foreground POLL, CANCEL and
  CLOSE, plus refusals when DOS, APM, the caller's IF or a PIC ISR
  precluded the fallback. The INIT model checked both compatibility bits
  with zero, 32 and 64 pool pages. It read the reservation
  switch's default, rounding, clamping, mixed case, ignored malformed
  values and last valid value. It also read the enlarged XMS request,
  fallback when the window was full, XMS allocation and lock refusal,
  and rejection of an enlarged physical range reaching past 4 GB.
- The API and contract models read argument validation, both versions'
  dispatch and D4h exclusions, and the host path to EP0 with an exact
  setup packet and a bounce buffer. The generic layer claimed a copied
  kept notice by its context.
- The transfer model read BUSY reasons 1 through 6, reservation
  exhaustion and fragmentation, legacy bulk admission across owners and
  controllers, endpoint and standard-control validation, short and zero
  reads, zero-length OUT, SMALL retry, and the 512-byte copy bound.
  It read software cancellation, core refusal and retry, wrapped and
  default deadlines, timely completion and late retirement, STALL and
  recovery, and collection, close or expiry after unplug. Replug used a
  separate presentation. Kept DMA remained charged after collection.
  The model also covered cancellation, lease and deadline rechecks
  across core waits, port reset handle lifetime, owner reuse after an
  unretired controller transfer, quota release on open failure, the
  qualifier prerequisite and its other-speed configuration count, and
  IO for a kept transfer after an uncollected timeout. All 97 altered
  copies were rejected.
- Single MS-DOS 6.22 QEMU readings used a Pentium, 32 MB of RAM, and
  UHCI. The image logged 128 KB received with the default in real mode,
  196 KB under VCPI with `/XFERPOOL:196`, and 0 KB in real mode with
  `/POOL:7104`. The VCPI log also showed VCPI entry and TSC calibration.
- The remaining slice 3 guest readings and the READQ delivery-order and
  BENCH depth and totals readings are owed. The 0.8 gate remains the
  production default.


## Task 1.18 slice 4: queued reads, bulk benchmark and interrupt admission

The focused builds used rdc-usb-core `9c407d0c` (contract 0.41) and the
class checkout `b0a6d004`.

- The fake core read FIFO collection across out-of-order notices, short
  and zero reads, SMALL and retry, and refill at one active transfer and
  several. The model also read a refusal before acceptance, cancellation
  and deadline races, halt and recovery, and unplug with ready and pending
  reads. Collection, close and expiry each released the detached owner.
- The fake core read the interrupt limit across owners, including while
  a pipe drained, and the separate capacity of another controller. The
  DOS contract model returned `RDCU_E_NOBW` from `RdcuPipeOpen` and
  collected BUSY reason 6 through the production adapter.
- The benchmark model read full slot reservation and rollback, zero-filled
  OUT blocks, actual IN byte totals, reported peak depths of one, two,
  three and eight, explicit and default deadlines, and terminal failure
  with other transfers still draining. It read the result through a
  bounded POLL, including SMALL and retry, and checked that kept DMA was
  retained across close.
- The transfer model rejected 139 altered copies on Windows and Linux.
  The DOS tool fixture passed 332,127 checks on each host and rejected
  47 altered C copies and four DOS source alterations on each.

The Windows and Linux focused image builds give the following sizes.
The two builds link the enabled core adapter in different positions, as
shown in the linker maps. The sizes below describe those builds. The
flag-off comparison against the pre-transfer build and the subsequent
flag-off comparison against bf3841b2 are recorded separately below.
The margin includes the image, BSS, stack and paging tables at the
configured maximum `/POOL:7104`.

| Interface 0.9 flag | DOS shell, bytes | Release core, bytes | Test core, bytes | Window margin, KB |
|---|---:|---:|---:|---:|
| Off | 51,840 | 913,008 | 913,728 | 56 |
| On | 52,800 | 925,200 | 925,936 | 32 |

The enabled image and paging tables occupy 1,056 KB. At `/POOL:7104`,
32 KB remains, below the 128 KB minimum transfer reservation. At the
default `/POOL:3840`, the whole 128 to 256 KB reservation range fits.

Slice 4 was read on the build hosts. The guest readings in design
record 0045, section 7.2, are owed.

## Task 1.18 follow-up to slice 4

The focused Open Watcom build used the core and class pins named under
src/dos. With RDCU_API_V09 off the shell returned BADFN for all sixteen
native codes. With it on the assembled DOS shell returned AWAY for all ten
defined native calls while the Windows hand-over gate was closed. A chained
VCPI server that answered DE00h continued to serve legacy requests while
the generic gate was closed. The recovery check ran the owed stop on the
original host before admitting a generic request. The Windows front-end
source check also rejected a dispatcher reference and a populated VxD DDB
API entry on altered inputs. These are host readings.

| Gate | Flag off | Flag on |
|---|---:|---:|
| apimodel | 335 checks | 558 checks |
| apialter | 3 copies rejected | 24 copies rejected |
| ctmodel | 515 checks | 628 checks |
| ctalter | 239 copies rejected | 266 copies rejected |
| ctlink | 53 checks | 53 checks |
| ctpipes | 60 checks | 61 checks |
| ctpalter | 5 copies rejected | 5 copies rejected |

The transfer model read callback-before-keep, retention across slot reuse,
the owner change during a copy yield, and an older READQ completing after a
later STALL. It read the benchmark's mapped bandwidth refusal. All 157
altered copies were rejected. The contract model checked the separate EMB pin,
work and parked state, host and core bandwidth refusals, the page-list size
bound and the order of the /WIN timer dispatch. The pipe model used the real
adapter to report a declined HID attachment as unproved. The tool fixture
passed 332,194 checks and rejected 49 altered C copies and four DOS source
copies under both Open Watcom and GCC. The ordinary DOS tool fixture passed
259 Open Watcom checks and 253 GCC checks. The assembled shell model passed
180 checks, including untouched request blocks for UMB and HMA buffers,
and the 0 KB reservation at /POOL:7104. The IRQ shell model passed 31
scenarios. The INIT model, API, text, lists, types, switches and settings
checks passed.

With the flag on, the contract model also checked interrupt admission at low
speed, full speed and SuperSpeed. The altered copies tested the three budgets
and the SuperSpeed burst size and advertised bytes per interval separately.

### Flag-off comparison

The focused flag-off builds at 55bcca35, bf3841b2 and the follow-up used the
same toolchain and pins. The pre-transfer build at 55bcca35 produced a
51,808-byte shell and 912,880-byte release and 913,616-byte test cores.
The following are the changes measured against that build.

- The shell's rdcu_api moves STI from before the busy guard to the legacy
  or BADFN path after the function word is classified. rdcu_params calls
  the new api_bounds routine, which fills api_shell_lo and api_shell_hi.
  Those doublewords and the routine are present in the flag-off shell.
  The package ID and relocated offsets change.
- The core's rdcu_hcc_dev_add skips zero when rdcu_hcc_presents wraps.
  RdcuSvcDevPresent calls the binding with taken and uncertain outputs,
  which the flag-off host does not use. The cls_bind table points at
  RdcuClCbPresentReport. CbOffer records a declined attachment, the report
  returns the counts, and RdcuClCbPresent becomes its compatibility wrapper.
- rdcu_hcc_xfer_stop and rdcu_api_xfer_tick are flag-off return-only entries.
  The compiler shares those returns with the preceding stop_one and hc_cfg
  tails respectively. The no-op stop calls in rdcu_hcc_stop_all and
  rdcu_hcc_fence compile away. The flag-off serve and RdcuSvcXferKept paths
  retain their original signatures and call order.

Against bf3841b2, the current flag-off shell's 32 changed bytes are the
hand-over package ID. The core object disassemblies have the same function
instructions and relocation targets. Open Watcom reordered private BSS
variables and wrote their changed addresses into 322 bytes of the release
core and 314 bytes of the test core. Both flag-off core sizes are the same
as at bf3841b2. The linked operand differences cover the same functions in
the release and test cores.

- rdcuapid.c has address changes in rdcu_api_init, rdcu_api_info, serve,
  rdcu_api_take, rdcu_api_serve, rdcu_api_keep and rdcu_api_figures.
- rdcuusbc.c has address changes in canary, rdcu_on_work_stack,
  rdcu_budget_spent, run_end, rdcu_park, yield, rdcu_usb_dev_said, k4_drain,
  poll_path, apm_finish_mask_back, irq_pass, k4_poll, rdcu_inline_poll,
  log_figures, hand_write, say_started, hpq_put, rdcu_hp_gone,
  rdcu_hp_answer, rdcu_hp_drop, rdcu_hp_dropped, hp_add_one, hp_stop_one,
  hp_serve, hp_busy, apm_stop, apm_back_late, apm_start, rdcu_work_body,
  work_fresh, work_run, hide_plan, rdcu_usb_init, apm_fence, apm_boot_masks,
  apm_call, win_timer, rdcu_usb_timer, rdcu_usb_info and rdcu_usb_shutdown.

### Focused images

| RDCU_API_V09 | RDCUDOS.SYS, bytes | Release RDCUCORE.BIN, bytes | Test RDCUCORE.BIN, bytes | Margin at /POOL:7104, KB |
|---|---:|---:|---:|---:|
| 0 | 51,840 | 913,008 | 913,728 | 56 |
| 1 | 52,896 | 926,048 | 926,784 | 32 |

The enabled image, BSS, stack and paging tables leave 7,136 KB of the
8,192 KB window for the controller pool and any transfer reservation.
The 32 KB left at /POOL:7104 is below the 128 KB minimum transfer
reservation. INIT uses the base allocation and reports a 0 KB transfer
reservation. The 16-bit RDCUXFER.EXE linked at 24,442 bytes.
