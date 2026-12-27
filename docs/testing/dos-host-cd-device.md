# The CD device for MSCDEX: the CD link, the MSCDEX half and RDCUCD.SYS

Design record 0011, section 15, steps 3 to 6 (roadmap task 3.6): the CD link (`src/common/rdcucdl.c`), WINUSB's MSCDEX half arrived (`src/common/rdcucdx.c`, R1 to R7), `RDCU_FN_CDREQ` served by it, and `RDCUCD.SYS` from `wincd.asm` (`src/cdrom/rdcucd.asm`). The build-host checks are of the build; the guest readings are **emulator readings, in QEMU, each single**; none was taken on a real machine.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/cdlink` from `dev` at `3e42866`: the code at `a7e1fd7`, read in QEMU; then question 211's correction (IOCTL input 11's checks), read on the host model and in the build only. `scripts\build.ps1 -Target all` with `WINUSB_SRC` set, no warning, no name unresolved: `RDCUDOS.SYS` 30,352 bytes, `a05320c7588543770d1ab49d29252b8fb1979b64ba8cbeaa700520865205660b` (the same bytes as before: `rdcudos.asm` is not changed); `RDCUCORE.BIN` 175,020 bytes, `b3fe44b74e99a4452cb085e9485b575fc3eeefb3add93895ce36b057ad26261a` (175,004 at `a7e1fd7`, the build the readings read); the test build's 175,120; `RDCUCD.SYS` 966 bytes, `fc1c6059ff2a06c0812628b5f221babcf992cc71d0555a5466d35abb50ac16dc`, its resident part 191 bytes (`resident_end` at `0BFh`, NASM's listing); `RDCUMOUS.DRV`, `RDCUWHL.EXE`, `RDCUINS.EXE` and `RDCUUNI.EXE` the same bytes as before |
| rdc-usb-core | `1fbca9085b74d03bff78d8cff3590734262b19fe` (`src/dos/core.commit`), a detached work tree at that commit, compiled unmodified |
| rdc-usb-class-drivers | `a5592e746c0df2c2f4a9fc32241936e695b29d18` (`src/dos/class.commit`), a detached work tree at that commit, compiled unmodified; its fake MMC drive `tests/host/rdcucdtf.c` read from it for the model |
| The checks | `pitmodel` 900,819 checks, `rtcmodel` 1,480,645, `irqmodel` 167, `keymodel` 146, `apimodel` 77, `cdmodel` 124 (new), `blkmodel` 52, `ejmodel` 15, `ar32` 102,236, `ar16` 9,136, `insttest` 212, each 0 failures; `check-api.py` 66 names, 0 differences; the import check 2 binaries, 0 failures; `python scripts/arrival/dosranges.py check` 0 failures (12 sources, 472 ranges, 473 edits; `rdcucdx.c` and `rdcucd.asm` 0 differences), its self-test 0 failures; `arrival.py check` 73 files, 0 differences; every changed file ASCII with CRLF |
| The Linux build | Not run: the kit read here holds Open Watcom 2's Windows binaries only. `scripts/build.sh` was changed in step with `build.ps1` and not run |

## The host model

`tests/dos-host/cdmodel.c`, run by the build: 124 checks, 0 failures: the packet function's answers row by row (GOOD, a check condition with the sense, one whose sense the storage core could not take, a transport failure, a selection timeout, a short read, the slot gone); IOCTL input with no drive (answered at once, no command sent), a data CD, the tray open, a DVD and an audio CD; IOCTL output, the lock refused, eject and close tray failing with NOT READY, ILLEGAL REQUEST (the drive's lock, `05h`/`53h`/`02h`), MEDIUM ERROR, at the transport and with a unit attention, each its code (question 212) and the front end's state unchanged, the core's own changes kept at the unit attention; READ LONG cooked and raw in pieces of 32 and 27 sectors into the caller's buffer, Red Book addressing, past the medium, a unit attention once and twice, a short read; PLAY, STOP and RESUME AUDIO, the busy bit, a disc replaced while paused and one removed while playing; IOCTL input 10 and 11 on a disc of 40 tracks, track 35 found; a track outside 1 to 99 refused with no command, and a transport failure after a refused track not read as "sector not found" (question 211); a command answering after its `ms` delivered, logged and counted, and three failures in a row at the transport taken as no medium; units by identity, a drive returning to its unit, one whose history another drive took, eight drives in eight slots; a drive plugged in while its unit is empty and a READ LONG tried again after it. A version with R4 and R7 taken out of the half and the deadline's count out of the link failed 13 of the 122 checks the model then had.

The CD link reports the slot's byte count after completion, including a
lower bound when a completed command fails. The model gives a split cooked
READ one completed part before the slot disappears, returns selection timeout
(0Ah), or returns CHECK CONDITION without sense. A second request to the absent
slot reports zero without dispatch. An event wait timeout can leave the request in flight. It
reports zero even when the slot has a nonzero transfer count.
MSCDEX READ LONG reports the error and counts only fully completed chunks.
The extended model ran 135 checks with zero failures on Windows and Linux
under WSL. On both hosts, each of the five altered copies in
`tests/dos-host/cdalter.py` failed only its named assertion. Three dropped a
completed count, one returned a stale count on a refusal before dispatch, and
one returned the in-flight count on an event wait timeout.

## The guests

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`; MS-DOS 6.22 with its `MSCDEX.EXE` 2.23 and FreeDOS 1.4 with its `SHSUCDX.COM`, the base images of `docs/testing/winusb-1.2-baseline.md`, each run on a qcow2 overlay deleted after the reading. `tests/dos-host/cdrun.py` (new) with `CDT.COM` (`tests/dos-host/cdtest.asm`, new: one request through INT 2Fh `1510h`, its status word and control block printed): `CONFIG.SYS` with `RDCUDOS.SYS` and then `RDCUCD.SYS`, `LASTDRIVE=Z`; `AUTOEXEC.BAT` with `MSCDEX.EXE /D:RDCUCD01` or `SHSUCDX.COM /D:RDCUCD01`. The CD an ISO 9660 image written by the script (`README.TXT` and an 8 MB `BIG.BIN`), as `usb-storage` with `media=cdrom` or as `scsi-cd` behind `usb-bot`; commands typed on the PS/2 keyboard.

## The CD at boot: listed, copied and compared

| System | Controller | CD | Memory | 8 MB copied: seconds, KB/s |
|---|---|---|---|---|
| MS-DOS 6.22 | UHCI | `usb-storage` | raw | 17.5, 468 |
| MS-DOS 6.22 | UHCI | `usb-bot` + `scsi-cd` | raw | 17.2, 476 |
| MS-DOS 6.22 | EHCI | `usb-storage` | raw | 8.8, 931 |
| MS-DOS 6.22 | EHCI | `usb-bot` + `scsi-cd` | raw | 9.1, 900 |
| MS-DOS 6.22 | xHCI | `usb-storage` | raw | 7.3, 1,122 |
| MS-DOS 6.22 | xHCI | `usb-bot` + `scsi-cd` | raw | 7.6, 1,078 |
| FreeDOS 1.4 | UHCI | `usb-storage` | raw | 16.0, 512 |
| FreeDOS 1.4 | UHCI | `usb-bot` + `scsi-cd` | raw | 16.3, 503 |
| FreeDOS 1.4 | EHCI | `usb-storage` | raw | 7.6, 1,078 |
| FreeDOS 1.4 | EHCI | `usb-bot` + `scsi-cd` | raw | 7.3, 1,122 |
| FreeDOS 1.4 | xHCI | `usb-storage` | raw | 6.4, 1,280 |
| FreeDOS 1.4 | xHCI | `usb-bot` + `scsi-cd` | raw | 6.4, 1,280 |
| MS-DOS 6.22 | UHCI | `usb-storage` | under EMM386 (VCPI) | 17.3, 474 |
| MS-DOS 6.22 | EHCI | `usb-bot` + `scsi-cd` | loaded high (`DEVICEHIGH`, `LH`) | 7.6, 1,078 |
| FreeDOS 1.4 | UHCI | `usb-storage` | loaded high | 15.7, 522 |

On each of the 15 runs, all 25 checks passed: `RDCUCD.SYS`'s lines at loading `RDCUCD: 1 USB CD/DVD drive(s) now` and `RDCUCD: device RDCUCD01, 1 unit(s) for USB drives, plugged in now or later` (drafts); the CD extension gave it `D:` (MSCDEX `Drive D: = Driver RDCUCD01 unit 0`, SHSUCDX `D:   RDCUCD01   0`); `DIR D:` listed both files, `README.TXT` typed; `BIG.BIN` copied to `C:` and `FC /B` found no differences; the copy read on the host after QEMU stopped was equal to its source. The seconds are from the command typed to the prompt back, a single reading each (record 0011, open point 2). `MEM /C` on MS-DOS 6.22: `RDCUCD` 208 bytes, `RDCUDOS` 15,984 as before. The driver's log: `cd: slot 0 is unit 0: QEMU QEMU CD-ROM, ...`; no late command on these runs.

`RDCUDOS.SYS`'s first drive was `D:`, two units asked (its default); MSCDEX and SHSUCDX took `D:`, the first reserved unit's hidden letter, as question 180 describes and as the baseline read for WINUSB.

**`CDT.COM`'s requests**, the same status words on all 15 runs: IOCTL input 6, 8, 9, 10, 11 of track 1, 15 and 1 `0100h`; IOCTL input 11 of track 2 (the disc has one track) `8108h`, sector not found; IOCTL input 12 (Q-channel) `8102h`; PLAY AUDIO `8108h`; STOP AUDIO `0100h`; RESUME AUDIO `810Ch` (not paused). The device status `00000204h` (raw, Red Book; unlocked bit clear only when locked, below); the volume 4,121 sectors; disc info tracks 1 to 1, lead-out 00:56.71; track 1 at 00:02.00, control `41h` (a data track). QEMU's `scsi-cd` answered the Q-channel's READ SUB-CHANNEL and PLAY AUDIO MSF with errors, and the link counted 4 or 5 failed commands on each run; STOP AUDIO's answer is `0100h` whatever the drive answers (WINUSB's line). The audio requests cannot be read in QEMU; they are read on the host model only.

## The medium changed through QMP

MS-DOS 6.22 on UHCI with `usb-storage`, and FreeDOS 1.4 on xHCI with `usb-bot` + `scsi-cd`: `DIR D:` of the first disc; QMP's `eject` (forced) and IOCTL input 6 with the tray open (`00000A06h`: no disc; the door bit clear, QEMU's NOT READY carrying ASC `3Ah` without the tray's qualifier); `blockdev-change-medium` with the second image; `DIR D:` listed the second disc's file, which was typed. Every check passed on both.

## Plugged in after loading, unplugged during a copy, Retry

| Read | MS-DOS 6.22, EHCI, `usb-storage` | FreeDOS 1.4, UHCI, `usb-storage` |
|---|---|---|
| At loading, no CD | `0 USB CD/DVD drive(s)`, 1 unit | The same |
| `DIR D:` with no drive | DOS's critical error (`CDR101: Not ready reading drive D`), Fail | DOS's critical error (`drive not ready`), Fail |
| The drive plugged in (`device_add`) | The link's line, unit 0; `DIR D:` listed | The same |
| Unplugged 3 s into the copy of `BIG.BIN` | The drive ended; the READ(10) under way answered after 24,009 ms, past its 20,000: delivered as answered, logged and counted (`past their deadline 1 (longest 24009 ms, operation 28)`); DOS's critical error, Fail | The drive ended; FreeDOS's `COPY` ended with `Unable to read from file 'd:\big.bin'`, no critical error |
| Plugged in again | Unit 0 again; `DIR D:` listed | The same |
| Unplugged, `DIR D:`, the drive plugged in at the critical error's prompt, Retry | The prompt came; after the plug and Retry the directory was listed (question 183) | No prompt: SHSUCDX listed the directory from its own cache with no drive there; Retry not read |

The `hotplug` scenario of `tests/dos-host/cdrun.py` checks each system's own behaviour in these rows: on MS-DOS the critical error at the copy and at `DIR` with no drive and the listing after Retry; on FreeDOS `COPY`'s `Unable to read` with no critical error, the cached listing with no prompt, and, after the last plug, `DIR` and a file typed (`TYPE D:\README.TXT`) read from the drive itself. The checks both systems share (no drive at loading, `DIR` with no drive at boot, the link's unit 0, the drive ended at the unplug, the same unit after each plug, the listings) are the same. Read again on the build of `RDCUDOS.SYS`, `RDCUCORE.BIN` and `RDCUCD.SYS` from the pinned core and class commits, UHCI with `usb-storage`, each on a qcow2 overlay deleted after: MS-DOS 6.22, 14 of 14 checks passed; FreeDOS 1.4, 16 of 16 checks passed.

A third reading, FreeDOS 1.4 on UHCI with `usb-bot` + `scsi-cd`, plugged in nothing: QEMU's `usb-bot` added by `device_add` with its `scsi-cd` presented no device to the controller (no attach in the log); that combination is not read.

## A stick and a CD together

`/R:2`, the CD at boot, a 32 MB stick plugged in after loading: MS-DOS 6.22 on xHCI and FreeDOS 1.4 on EHCI, `usb-storage` each. The CD `D:`, the stick `E:` (the second reserved unit); `DIR` of each; `README.TXT` copied from the CD to the stick and compared by `FC /B`, no differences. Every check passed on both.

## The tray locked

MS-DOS 6.22 on UHCI and FreeDOS 1.4 on xHCI, `usb-bot` + `scsi-cd`, through `CDT.COM`: IOCTL output 1, lock: `0100h`; IOCTL input 6: `00000204h`, the unlocked bit clear; IOCTL output 0, eject: `8102h`, not ready, refused by the half as locked (WINUSB's line, kept), nothing sent; QMP's `eject` without force refused by QEMU (`Device 'cd_d' is locked and force was not specified`), and `DIR D:` still listed; IOCTL output 1, unlock: `0100h`; eject: `0100h`, the tray open, IOCTL input 6 `00000A06h`; QMP's `blockdev-close-tray`; IOCTL input 9: changed (`FFh`); `DIR D:` listed. Every check passed on both. A drive refusing an eject the half takes as unlocked (R7's path) cannot be made here, the tray being locked only through the half; it is read on the host model.

## Read again on the branch's last commits

After the changes to `scripts/arrival/dosranges.py` and the renumbering of question 212 (no source of an output changed), `scripts\build.ps1 -Target all`: every check as above, `cdmodel` 124 checks, 0 failures; the outputs the same bytes (`RDCUCORE.BIN` 175,020, `b3fe44b7...`; `RDCUCD.SYS` 966, `fc1c6059...`); `dosranges.py check` 0 failures, its self-test 0 failures; `arrival.py check` 0 differences. Then one CD at boot each, of this build: MS-DOS 6.22 on UHCI with `usb-storage`, 25 of 25 checks, 8 MB in 16.0 s (512 KB/s); FreeDOS 1.4 on xHCI with `usb-bot` + `scsi-cd`, 25 of 25 checks, 5.8 s (1,412 KB/s); `CDT.COM`'s status words as above on both.

## What was not read

The audio requests in QEMU (above); Windows 3.1 in standard and 386 enhanced mode (record 0011, section 11); OHCI; `usb-bot` plugged in after loading; FreeDOS's critical error at a CD unplugged during a copy and its Retry (SHSUCDX's answers above); a ninth drive (record 0011, open point 7); a machine. Question 211's correction was not read in QEMU: a track the disc lacks answered `8108h` before and after it.
