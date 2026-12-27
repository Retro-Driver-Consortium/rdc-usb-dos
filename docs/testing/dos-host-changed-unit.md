# A stick unplugged while a file is written to it, and a stick plugged in after it, read in QEMU

Design record 0002, section 4.11 (the roadmap's question 82, part 2, D51; roadmap task 3.2): a write to a unit whose disk went or came is refused once and then dropped, until DOS has built the unit's BPB anew, and the media check answers "changed" once for a disk that is there, then "don't know". This record reads the critical errors DOS raises, whether the stick plugged back is usable, and whether anything is written to another stick plugged into the same port. **Every reading here is an emulator reading, in QEMU, each configuration read once.**

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-dec`, the changes of the roadmap's questions 82 to 84 together, by `scripts\build.ps1 -Target src`, no warning; the ranges check 0 failures, the arrival check 0 differences, the self-tests 0 failures. The build read: `RDCUDOS.SYS` 23,584 bytes, `c8f8df87f52ba5393250ef798b3925005e662ec22d5bccee18f7cb062fe27e79`; `RDCUCORE.BIN` 121,824 bytes, `8e010bd24aac858159f525350b6b1c7678eabdd543ddcc138e1287b356a08fc1`. This change is in `src/common/rdcublk.c` and `rdcublk.h` |
| A first build, the section without C4 | `RDCUCORE.BIN` 121,744 bytes, `0bdaa8fe2588f97eb0a4b2d6ceb9c144cd5e934d4fa425350d28b8e5dfe7c370` (the same `RDCUDOS.SYS`): the changed mark kept until the build BPB call, the media check answering "changed" until then, the refusal's mark cleared at every change. Read where it failed, below |
| The build before, the measure | `dev` at `02e0cea`: `RDCUDOS.SYS` 22,752 bytes, `2642869247b26339169272892c7bc2d5da03ff9c176a02b31ae980356a19eb21`; `RDCUCORE.BIN` 121,328 bytes, `db4630850d507f9018370be734594d7d2d4bdd526db2df5fbcdf47d5b8676942` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test scripts | `tests/dos-host/readrun.py --scenario unplugw` (new): `--unplug-after` seconds from the copy being typed to the unplug, `--variant same` or `other`, `--copy-mb` the file's size, `--gone-commands` the commands typed while no stick is in the port, `--replug-at-error` the stick plugged in at the write's first critical error, before it is answered; and `tests/dos-host/hostrun.py --part 5` |

QEMU 11.1.0, its SeaBIOS, on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`; no stick at boot, DOS started from the IDE disk; the commands typed on the PS/2 keyboard. Two stick images are made alike: one FAT16 partition each, the same first sector, different volumes (`FIRST.TXT` on one, `OTHER.TXT` on the other); both are given to QEMU with the same serial number, so that the driver's identity of them is the same: the two sticks the driver cannot tell apart. The first is plugged in and gets `D:`; `COPY C:\RDCU\FBIG.BIN D:\WBIG.BIN` is typed (8 MB on UHCI, 24 MB on EHCI and xHCI) and the stick is unplugged during it. Then `DIR C:\RDCU\RDCUDOS.SYS` is typed four times with no stick in the port (once, in the rows marked "at once"; none with `--replug-at-error`); then a stick is plugged into the same port, the first again or the other, and `DIR D:` is typed. Every critical error is counted and answered `F`. With the same stick, 64 KB is then read and compared, and 64 KB written, compared in the guest and read back on the host; with the other, its file is read, and after QEMU has ended its image is compared with what it was, byte for byte.

## MS-DOS 6.22

| Controller | Unplug after | Then plugged in | Build | Critical errors: the write; each command with no stick; `DIR` of the stick plugged in | Writes refused, dropped | The other stick's image | Checks |
|---|---|---|---|---|---|---|---|
| `piix3-usb-uhci` | 1.5 s | the other, at once | before | 2; 2; 1 | - | **sectors 65, 66, 128 and 129 written** | 14 of 15 |
| `qemu-xhci` | 1.5 s | the other, at once | before | 2; 2; 1 | - | **sectors 65 to 69 and 159 to 163 written** | 14 of 15 |
| `piix3-usb-uhci` | 1.5 s | the other | before | 2; 2, 2, 2, 0; 0 | - | as it went in | 16 of 17: the errors go on to the third command |
| `piix3-usb-uhci` | 1.5 s | the same | before | 2; 2, 0, 0, 0; 0 | - | - | 21 of 21 |
| `piix3-usb-uhci` | 1.5 s | the other, at the write's error | before | 2; -; 0 | - | **sectors 64, 65, 127 and 128 written** | 14 of 15 |
| `piix3-usb-uhci` | 1.5 s | the same, at the write's error | before | 2; -; 0 | - | - | 19 of 19 |
| `piix3-usb-uhci` | 1.5 s | the other, at once | this | 2; 1; 0 | 1, 1 | as it went in | 15 of 15 |
| `usb-ehci` | 1.5 s | the other, at once | this | 2; 1; 0 | 1, 3 | as it went in | 15 of 15 |
| `qemu-xhci` | 1.5 s | the other, at once | this | 2; 0; 0 | 1, 18 | as it went in | 15 of 15 |
| `piix3-usb-uhci` | 1.5 s | the other | this | 2; 1, 0, 0, 0; 0 | 1, 1 | as it went in | 17 of 17 |
| `piix3-usb-uhci` | 1.5 s | the same | this | 2; 1, 0, 0, 0; 0 | 1, 1 | - | 21 of 21 |
| `piix3-usb-uhci` | 0.2 s | the same | this | 2; 1, 0, 0, 0; 0 | 1, 1 | - | 21 of 21 |
| `usb-ehci` | 0.2 s | the same | this | 2; 1, 0, 0, 0; 0 | 1, 1 | - | 21 of 21 |
| `qemu-xhci` | 0.2 s | the same | this | 2; 0, 0, 0, 0; 0 | 1, 4 | - | 21 of 21 |
| `piix3-usb-uhci` | 1.5 s | the other, at the write's error | this | 2; -; 0 | 1, 4 | as it went in | 15 of 15 |
| `usb-ehci` | 1.5 s | the other, at the write's error | this | 2; -; 1 | 1, 3 | as it went in | 15 of 15 |
| `qemu-xhci` | 1.5 s | the other, at the write's error | this | 3; -; 0 | 1, 4 | as it went in | 15 of 15 |
| `piix3-usb-uhci` | 1.5 s | the same, at the write's error | this | 3; -; 0 | 1, 2 | - | 19 of 19 |
| `usb-ehci` | 1.5 s | the same, at the write's error | this | 2; -; 0 | 1, 7 | - | 19 of 19 |
| `qemu-xhci` | 1.5 s | the same, at the write's error | this | 2; -; 0 | 1, 9 | - | 19 of 19 |

The critical errors of the write are DOS's "Write fault" or "Not ready" for the write the unplug cut, and where the stick came back before DOS had given up its buffers, "Invalid disk change" asking for the volume DOS wants: DOS's own after a media check answered "changed", or the driver's refusal. With the build before, DOS then wrote its buffers again at every command, "Not ready writing drive D" twice a command; with this build the first is refused (one critical error) and the rest are dropped.

**The other stick, with the build before.** With the other stick plugged in at once, `DIR D:` met DOS's "Invalid disk change" with "Please insert volume RDCUOTHER": the label the driver hands DOS is the unit's current one, the stick just plugged in, not the one DOS wants. After `F` DOS asked the driver again, was told "not changed", listed `OTHER.TXT` with the free space of the first stick, and wrote its buffers: the first stick's FAT sectors and root directory sectors were on the other stick's image when QEMU ended. With the other stick plugged in at the write's error, the same sectors reached it with no `DIR` between. WINUSB's rule refuses writes only until the media check, which DOS makes first.

**With this build** the same steps leave the other stick's image byte for byte as it went in, on all three controllers; `DIR D:` lists `OTHER.TXT` and `TYPE D:\OTHER.TXT` reads it. With the same stick plugged in again, `DIR D:` lists it, 64 KB is read from it and compared, and 64 KB is written to it, compared in the guest and read back on the host.

## The first build, without C4

The first build of the section (the media check answering "changed" until DOS built the BPB, the refusal's mark cleared at every change) passed the rows of the tables above where the stick came back after DOS had given up its buffers, and failed where it came back before:

| Reading | The first build | This build |
|---|---|---|
| `hostrun.py --part 5 --scenario unplug`, MS-DOS 6.22, `usb-ehci`: a stick unplugged during a read and during a write, then plugged in again and read | 18 of 22: after the plug MS-DOS asked "Please insert volume RDCUPLUG" at `DIR D:` and at every later command, and the copy from the stick failed | 22 of 22 |
| The same, `piix3-usb-uhci` | 19 of 22, the same (a reading of the first build with log lines added, the image's code otherwise the same) | 22 of 22 |
| `--replug-at-error`, the same stick, `piix3-usb-uhci` | not read; on a second build with the refusal's mark kept through the change, the media check as in the first, with log lines: 16 of 19, the same | 19 of 19 |
| `--replug-at-error`, the other stick, `piix3-usb-uhci` | not read; on that second build: 13 of 15, the same, the other stick's image as it went in | 15 of 15 |

The log lines showed why: after the plug the driver refused one write (its mark was cleared by the change) and answered every media check "changed"; MS-DOS, holding its buffers, then asked for the old volume at each access without sending the driver another write or a build BPB call. The second build, the refusal's mark kept, still failed `hostrun.py` on EHCI (19 of 22) and both `--replug-at-error` readings: one refusal is enough for MS-DOS to ask for the old volume, and "changed" at every media check keeps it asking. The "don't know" of C4 lets MS-DOS write its buffers, which are dropped, and build the BPB at its next access. The build before passes the two `hostrun.py` readings (21 of 22 on EHCI, the read's unplug coming after the copy had ended; 22 of 22 on UHCI), at the cost the tables show for the other stick.

## FreeDOS 1.4

| Controller | Unplug after | Then plugged in | Build | Critical errors: the write; each command with no stick; `DIR` of the stick plugged in | Writes refused, dropped | The other stick's image | Checks |
|---|---|---|---|---|---|---|---|
| `piix3-usb-uhci` | 1.5 s | the other, at once | before | 1; 0; 0 | - | as it went in | 15 of 15 |
| `piix3-usb-uhci` | 0.0 s | the other | before | 1; 0, 0, 0, 0; 0 | - | as it went in | 17 of 17 |
| `piix3-usb-uhci`, `usb-ehci`, `qemu-xhci` | 1.5 s | the other, at once | this | 1; 0; 0 | 0, 0 | as it went in | 15 of 15 each |
| `piix3-usb-uhci` | 1.5 s | the other | this | 1; 0, 0, 0, 0; 0 | 0, 0 | as it went in | 17 of 17 |
| `piix3-usb-uhci` | 1.5 s | the same | this | 1; 0, 0, 0, 0; 0 | 0, 0 | - | 21 of 21 |
| `piix3-usb-uhci`, `usb-ehci`, `qemu-xhci` | 0.2 s | the same | this | 1; 0, 0, 0, 0; 0 | 0, 0 | - | 21 of 21 each |
| `piix3-usb-uhci` | 1.5 s | the same, at the write's error | this | 2; -; 0 | 1, 33 | - | 19 of 19 |

FreeDOS raised one critical error where the stick stayed out ("read fault" or "drive not ready" where the unplug met a read of the FAT), printed `Run chkdsk: Bad FAT I/O` several times without asking, and came back to its prompt; it sent the driver no write for the stick afterwards, with either build. Where the stick came back at the error, FreeDOS wrote its buffers: the first refused, 33 dropped, and the stick was then read and written. **The endless critical errors of `docs/testing/dos-host-merge-reread.md` (an early unplug, FreeDOS 1.4) were not met again,** with the build before either: that record was read before empty letters were hidden (design record 0002, section 4.9), and FreeDOS has since found the letter invalid while the stick is out.

## The earlier storage readings, made again on this build

| Reading | Configuration | Checks |
|---|---|---|
| `hostrun.py --part 5`: sticks read, written and compared, a stick the BIOS numbered served by INT 13h, a restart | MS-DOS 6.22 `piix3-usb-uhci`; FreeDOS 1.4 `qemu-xhci` | 52 of 52; 52 of 52 |
| `--part 5 --scenario unplug` | MS-DOS 6.22 `piix3-usb-uhci`; MS-DOS 6.22 `usb-ehci`; FreeDOS 1.4 `piix3-usb-uhci`, the unplug 0.6 s after the command | 22 of 22 each |
| `--part 5 --scenario format`: `FORMAT` of a stick plugged in after loading | MS-DOS 6.22 `piix3-usb-uhci` | 14 of 14 |
| `--part 5 --scenario twin`: two sticks with the same first sector | MS-DOS 6.22 `piix3-usb-uhci` | 26 of 26 |
| `readrun.py --scenario empty`: the reserved letters with no disk | MS-DOS 6.22 `piix3-usb-uhci` | 17 of 17 |

## What the readings show

- **Under MS-DOS 6.22 a stick plugged into the port of one that was pulled out during a write is no longer written with the first stick's sectors,** whether it comes after the error was answered or at the error. With WINUSB's rule as it arrived it was, on UHCI and on xHCI.
- **The critical errors end:** at most one after those of the write itself, where the build before raised two at each of the next commands (three commands in one reading).
- **The stick plugged back is usable,** read and written, on UHCI, EHCI and xHCI, under both systems, also when it comes back before DOS has given up its buffers, which the first build of the section did not survive.
- **FreeDOS 1.4 no longer loops,** with this build or the one before.

## What was not read

- A machine and a real stick; a stick whose own write cache holds data when it is pulled.
- An unplug at more than two delays a controller; `nec-usb-xhci`; OHCI; MS-DOS 7.x; a memory manager.
- A program that writes sectors by INT 26h to a unit between a change and DOS's next build of its BPB (record 0002, section 4.11, "What it costs the user").
- MS-DOS answered `R` (Retry) or `A` (Abort) in place of `F`.
- WINUSB 1.2 itself with two such sticks.

## Evidence kept

Each run's screens, port `E9h` log, QEMU command line and `result.json` were kept outside the repository with the guests.

## Letters after a change, inside Windows 3.x, and SMARTDRV's writes

Design record 0002, section 4.9.2 (the letters as USBWIN gives them, SmartDrive's blocks dropped). The readings are of `tests/dos-host/enhancedrun.py`. `disk-bios` is in this line's copy; `letters-swap`, `letters-equal` and `smart-atload` are not: they are in the rows' script of the commits named under the results, which is not part of this line. They are: `letters-swap` (a stick exchanged for another inside Windows, with a read cache that holds the first), `letters-equal` (two sticks of one identity plugged back in the other order; they may exchange letters, each letter must show a stick that is in) and `smart-atload` (a stick that is in as SMARTDRV loads with its defaults: SMARTDRV's table, a repeated read, a copy, and the exchange in DOS and back inside Windows). `disk-bios` keeps covering a BIOS disk that was away. The waiting-letters readings `letters-two`, `letters-later`, `letters-full` and `letters-taken` went away with the waiting-letters rule.

In the default configurations read, SMARTDRV listed no write cache for D:, and the copy observed had reached the stick by the batch file's `PAUSE`. Read with MS-DOS 6.22, SMARTDRV 5.01 and its defaults on Windows 3.1 and Windows for Workgroups 3.11:

- A stick that is in as SMARTDRV loads is listed `D: yes no no`: read cache yes, write cache no. The repeated read took no USB read. The copy was on the stick while the batch file that made it still stood at its `PAUSE`. After the exchange in DOS the table said the same, and D: showed the other stick there and the first one again after the exchange back inside Windows.
- A stick plugged in after SMARTDRV loaded is not in its table at all. With `SMARTDRV D` given for it, it is listed with read cache only; `letters-swap` then showed the other stick's file after the exchange, with D: the one letter given.

Readings that hold a write, to exchange the stick under it, are therefore not made. With SMARTDRV's `/N`, which is not its default, and write caching asked for the late plugged stick (`D+`), the table listed D: with both caches and still no write was held when the rows' script looked: the copy's writes had reached the stick by then. Why is not known. That a driver refuses the held write of an exchanged stick stays covered by the host models.

Results (UHCI, images of commit 08a041d8, one run each, emulator; the rows' script at 7298e591 for `letters-equal` and `disk-bios`, 64740e03 for `letters-swap`, 3426c0a3 for `smart-atload`): `letters-swap`, `letters-equal`, `disk-bios` and `smart-atload` passed on Windows 3.1 and Windows for Workgroups 3.11. They are no reading of a release kit.
