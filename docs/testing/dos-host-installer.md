# The installer and the uninstaller, read in QEMU

Design record 0009 (roadmap tasks 4.2, 4.3 and 4.4): `RDCUINS.EXE` and `RDCUUNI.EXE` run on MS-DOS 6.22 with Windows 3.1. **An emulator reading, in QEMU, read once (single).** No machine was read, and no other DOS of the test plan.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-inst` at `2066424`, with the build flags of `src/installer/README.md` changed to WINUSB's (`-ox -s`, a stack of 12,288 bytes; the default stack overflowed in the search for Windows, the first try's screen showing `Stack Overflow!`), built by hand with Open Watcom 2, no warning: `RDCUINS.EXE` 40,974 bytes, `d09bf923d29ae3bbe415d415c9be5e74348e69d3d580ad7d427848566e4c7cdc`; `RDCUUNI.EXE` 36,690 bytes, `27258e11a8b0ca47cfe4e6610429beaa90ef5aeb755671e53bdd78be1dd68b90`. The driver by `scripts\build.ps1 -Target src`: `RDCUDOS.SYS` 29,440 bytes, `05ae1695...` and `RDCUCORE.BIN` 149,412 bytes, `fab0afa3...`, as `dev`; `RDCUMOUS.DRV` 2,534 and `RDCUWHL.EXE` 7,618 bytes |
| rdc-usb-core, rdc-usb-class-drivers | `18a307584e86feb108110165d55b63cde943c61d` (a worktree at that commit, compiled unmodified), and `626ea8247bfbfc252bc3560c077f0026aca107df`, whose `src/storage` and `src/hid` are those of `src/dos/class.commit` |
| The host test | `tests/installer/insttest.c`, built with `wcl386 -bt=nt`: 112 checks, 0 failures |
| The guest | MS-DOS 6.22 with Windows 3.1 in `C:\WINDOWS`, the baseline's guest disk, SHA-256 `fbd528a8c7d89f527bb859485d2034537adf94c2aae84db0cc5256a7b907a869`, only read: its `CONFIG.SYS` loads `SETVER.EXE` and `HIMEM.SYS`, its `AUTOEXEC.BAT` starts no Windows, its `SYSTEM.INI` has `[boot]` with trailing spaces |
| The emulator | QEMU 11.1.0, `-machine pc,usb=off -cpu pentium -m 32`, a `piix3-usb-uhci` with no device |
| The test script | `tests/dos-host/instrun.py`, on a qcow2 overlay over the guest's disk, deleted when the reading was written down |

## What was read

| Step | Observed |
|---|---|
| The first start | The prompt; nothing of the driver on port `E9h` |
| `C:\PKG\RDCUINS /ALL /STD` | The list `C:\WINDOWS  Windows 3.1`; 6 files copied into `C:\RDCUSB`; `DEVICE=C:\RDCUSB\RDCUDOS.SYS` after `HIMEM.SYS` (`CONFIG.SYS` then `SETVER.EXE`, `HIMEM.SYS`, the driver, `DOS=HIGH`, `FILES=30`, `STACKS=9,256`); `CONFIG.RDU` kept; `RDCUMOUS.DRV` copied into `C:\WINDOWS\SYSTEM`; `SYSTEM.INI` with `mouse.drv=rdcumous.drv`, its description `USB mouse with wheel (RDC)`, and `[RdcUsb]` `RdcUsbOldMouse=mouse.drv`, `RdcUsbOldMouseDesc=Microsoft, or IBM PS/2`; `WIN.INI` with `load=C:\RDCUSB\RDCUWHL.EXE` and `[RdcUsbWheel]` `RdcUsbWheelLines=3`, `RdcUsbWheelInvert=0`; `SYSTEM.RDU`, `WIN.RDU` kept; `RDCUSB is installed.` |
| The same run again | `CONFIG.SYS`, `SYSTEM.INI` and `WIN.INI` byte for byte as the first run wrote them |
| Ctrl+Alt+Del | The driver loaded from the installer's line: its banner and `UHCI at 00:03.0 (8086:7020), I/O c000, 2 ports, polled` on port `E9h`; `MEM /C` lists `RDCUDOS` with 15,136 bytes |
| `C:\RDCUSB\RDCUUNI` | The driver's line taken out and `C:\CONFIG.SYS put back from C:\CONFIG.RDU`; `[boot] mouse.drv=mouse.drv` and `SYSTEM.INI` put back from `SYSTEM.RDU`; `WIN.INI` put back from `WIN.RDU`; `RDCUMOUS.DRV` deleted from `SYSTEM`; 6 files deleted and `C:\RDCUSB` removed |
| Ctrl+Alt+Del | No loading of the driver on port `E9h` |
| Read back from the disk | `CONFIG.SYS`, `AUTOEXEC.BAT`, `SYSTEM.INI` (its trailing spaces included) and `WIN.INI` byte for byte as the base image's; no `.RDU` copy left; no `C:\RDCUSB`; no `RDCUMOUS.DRV` in `SYSTEM` |

26 checks, 0 failures. Not read: Windows 3.1 started over the installation (the mouse driver and the helper as installed are those `docs/testing/dos-host-win3-mouse.md` read set up by hand); a machine with Windows 3.1 started in 386 enhanced mode (no `/STD`), Windows 1 and 2, a multi-configuration `CONFIG.SYS` and MS-DOS 7 in a guest (the host test covers their editing); FreeDOS; a machine.

## Read again after the code review's fixes

Record 0009, section 9, and the answers to questions 133 and 137. **An emulator reading, in QEMU, read once (single),** on the same guest, emulator and driver as above.

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-inst` at `b24ba81`, built by hand as above, no warning: `RDCUINS.EXE` 44,204 bytes, `fd48fcd59e0086dbe6c024ac24124ddc3914ee410b0a19b1104d34b23bacad9b`; `RDCUUNI.EXE` 39,734 bytes, `c2d1f1aa2b8216b5cd9d4146d06fc6e4806d1812c61d07b29fdb3d6baf9ef7d7` |
| The host test | 147 checks, 0 failures |
| The test script | `tests/dos-host/instrun.py`, with a first run of `RDCUINS /ALL` (no `/STD`) before the two runs with `/ALL /STD` |

| Step | Observed |
|---|---|
| `C:\PKG\RDCUINS /ALL` | 6 files copied; the driver's line written after `HIMEM.SYS`, `CONFIG.RDU` kept; for `C:\WINDOWS (Windows 3.1)`: `386 enhanced mode: Windows' own mouse driver kept`; `SYSTEM.INI` byte for byte as before |
| `C:\PKG\RDCUINS /ALL /STD`, twice | Each time 6 files copied over the installed ones (staged and swapped in) and `C:\CONFIG.SYS is as it was`; the mouse driver and the helper set up at the first of the two as above; after the second, `CONFIG.SYS`, `SYSTEM.INI` and `WIN.INI` byte for byte as the first wrote them |
| Ctrl+Alt+Del | The driver loaded from the installer's line (its banner and the UHCI on port `E9h`); `MEM /C` lists `RDCUDOS` with 15,136 bytes |
| `C:\RDCUSB\RDCUUNI` | `CONFIG.SYS`, `SYSTEM.INI` and `WIN.INI` put back from their `.RDU` copies; `RDCUMOUS.DRV` deleted; 6 files deleted, `C:\RDCUSB` removed |
| Ctrl+Alt+Del | No loading of the driver |
| Read back from the disk | `CONFIG.SYS`, `AUTOEXEC.BAT`, `SYSTEM.INI` and `WIN.INI` byte for byte as the base image's; no `.RDU` copy, no `C:\RDCUSB`, no `RDCUMOUS.DRV` |

29 checks, 0 failures. A full disk and a failed rename were not made in the guest; the host test makes them by injection.

## Read again after the code check's fixes

Record 0009, sections 4.2, 4.4 and 5, after the code check's six findings. **An emulator reading, in QEMU, read once (single),** on the same guest, emulator and driver as above.

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-inst` at `2a5a2dc`, built by hand as above, no warning: `RDCUINS.EXE` 46,738 bytes, `9e17d5e72415c87235edb920b1a203e872d88d005e3b2aa82c05f3cdff508698`; `RDCUUNI.EXE` 42,252 bytes, `9f0e44b55f1119004f677e551038325816565232387b9e932ca7ab3f0a8b950b` |
| The host test | 172 checks, 0 failures |
| The test script | `tests/dos-host/instrun.py`, which now leaves `CONFIG.SYS` under its rollback name `CONFIG.RD$` before the first start, with a journal `C:\RDCUTX.LOG` naming it, as a power loss between its two renames would |

| Step | Observed |
|---|---|
| The first start | MS-DOS 6.22 started without `CONFIG.SYS` and reached its prompt; `AUTOEXEC.BAT`'s `SMARTDRV.EXE /X` printed "SMARTDrive cannot be loaded because the XMS driver, HIMEM.SYS is not loaded"; nothing of the driver on port `E9h` |
| `C:\PKG\RDCUINS /ALL` | First `Recovering the files of an interrupted run (C:\RDCUTX.LOG)` and `C:\CONFIG.SYS put back from C:\CONFIG.RD$`; then as before: 6 files copied, the driver's line after `HIMEM.SYS`, Windows' own mouse driver kept, `SYSTEM.INI` byte for byte as before |
| `C:\PKG\RDCUINS /ALL /STD`, twice; Ctrl+Alt+Del; `C:\RDCUSB\RDCUUNI`; Ctrl+Alt+Del | As in the reading before: the second run writing nothing new, the driver loaded (`MEM /C`: `RDCUDOS` 15,136 bytes), every file put back, the driver not loaded after |
| Read back from the disk | `CONFIG.SYS`, `AUTOEXEC.BAT`, `SYSTEM.INI` and `WIN.INI` byte for byte as the base image's; no `RDCUTX.LOG`, no `.$$$`, `.RD$` or `.RU$` file beside them; no `.RDU` copy, no `C:\RDCUSB`, no `RDCUMOUS.DRV` |

32 checks, 0 failures.

## Read again after the check of the journal

Record 0009, section 4.4, as changed by the check of its journal. **An emulator reading, in QEMU, read once (single),** on the same guest, emulator and driver as above.

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-inst` at `17ccfd8`, built by hand as above, no warning: `RDCUINS.EXE` 55,902 bytes, `dade6a070eb89788eb51328d960d73fc4f61d03d117d616771b0305ffd0168fc`; `RDCUUNI.EXE` 52,164 bytes, `54befb16c1a98a14a8344ca01d50e385a3ba8e4e3dcc4f541bfc79c77ac8561d` |
| The host test | 198 checks, 0 failures |
| The test script | `tests/dos-host/instrun.py`, the interrupted run's journal now in the installer's form: the header, `C:\CONFIG.SYS` with the size and CRC-32 of the replacement and of the original, the trailer with the count and the CRC-32 |

The first start as before (no `CONFIG.SYS`; `SMARTDRV.EXE` refusing for want of `HIMEM.SYS`); `C:\PKG\RDCUINS /ALL` first `Recovering the files of an interrupted run (C:\RDCUTX.LOG)` and `C:\CONFIG.SYS put back from C:\CONFIG.RD$`, the rollback copy matching the journal's original; then every step as in the reading before, the files read back byte for byte as the base image's, no journal, staged or rollback file left. 32 checks, 0 failures.

## Read again after the journal check's fixes

Record 0009, section 4.4, after the journal check's findings. **An emulator reading, in QEMU, read once (single),** on the same guest, emulator and driver as above.

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-inst` with the fix below, built by hand as above, no warning: `RDCUINS.EXE` 60,934 bytes, `e65548d20baad65bf0b951b25c71e65310b92eacefe6a4fdb7295787040b226a`; `RDCUUNI.EXE` 56,416 bytes, `b7439cd6b7311d4c0d497f54b4a08fb6ecba72ca5e33a31a310d9059c6758484` |
| The host test | 212 checks, 0 failures |
| The test script | `tests/dos-host/instrun.py`, the interrupted run as before |

A first reading of `ab7986d` failed: after the recovery, `Cannot copy C:\PKG\RDCUDOS.SYS to C:\RDCUSB\RDCUDOS.$$$`, every staged file refused. The handle `_dos_creatnew` gives is DOS's own, which the C library's `fdopen` does not take; the file it made is now closed and opened again without `O_CREAT` (record 0009, section 4.4). Read again with that: the interrupted run's `CONFIG.SYS` put back first, then every step as before, the files read back byte for byte as the base image's, no journal, staged or rollback file left. 32 checks, 0 failures.

## The CD device's lines

Record 0009, section 4.10 (task 4.2; question 180 (b); questions 280 to 282). **An emulator reading, in QEMU, read once (single),** on the same guest and emulator as above, with a USB CD on the UHCI.

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-cdinst` at `7eec753`, built by `scripts\build.ps1 -Target all`, every model and check run, no warning, the installer's programs the bytes that were read: `RDCUINS.EXE` 66,438 bytes, `34e1f26af83a76acd75b8f23e896d52eee1bd04081f5af83ca18082187360671`; `RDCUUNI.EXE` 60,386 bytes, `19dce198310fda47d643ff07274bf7e9651e5d7f72147e48f7bf05422835406e` |
| The driver and the CD device | Branch `wt/cdlink` at `6473f16`, not merged into `dev`, built by `scripts\build.ps1 -Target src` with its host models' runs left out (only their programs were not run; every output is as that build makes it): `RDCUDOS.SYS` 30,352 bytes, `a05320c7...`; `RDCUCORE.BIN` 175,020 bytes, `b3fe44b7...`; `RDCUCD.SYS` 966 bytes, `fc1c6059...`, the bytes `docs/testing/dos-host-cd-device.md` on that branch records; rdc-usb-core at `1fbca90` and rdc-usb-class-drivers at `a5592e7`, detached work trees at the pins |
| The host test | `tests/installer/insttest.c`, run by that build: 287 checks, 0 failures |
| The test script | `tests/dos-host/instrun.py --cd --letter F`: `RDCUCD.SYS` in the package and an ISO 9660 image holding `README.TXT` as QEMU's `usb-storage` with `media=cdrom` |

| Step | Observed |
|---|---|
| `C:\PKG\RDCUINS /ALL` (after the interrupted run's `CONFIG.SYS` was put back) | `DEVICE=C:\RDCUSB\RDCUCD.SYS` right after `DEVICE=C:\RDCUSB\RDCUDOS.SYS`; `LASTDRIVE=Z` at the end (the guest's `CONFIG.SYS` has no block and no `LASTDRIVE`); in `AUTOEXEC.BAT`, which has no MSCDEX line, `C:\DOS\MSCDEX.EXE /D:RDCUCD01 /L:F` before its first line, `C:\DOS\SMARTDRV.EXE /X`: the guest has `A:`, `B:` and `C:`, the driver not loaded, so three block devices and the default two reserved units, `D:` and `E:` |
| `C:\PKG\RDCUINS /ALL /STD`, twice | `CONFIG.SYS` and `AUTOEXEC.BAT` as the first run wrote them, and after the second byte for byte as after the first |
| Ctrl+Alt+Del | `RDCUCD (draft) - USB CD/DVD drives of RDCUDOS for MSCDEX`, `RDCUCD: 1 USB CD/DVD drive(s) now`, `RDCUCD: device RDCUCD01, 1 unit(s) for USB drives, plugged in now or later`; MSCDEX 2.23 `Drive F: = Driver RDCUCD01 unit 0`; `DIR F:\` listed `README.TXT`; `DIR D:` answered `Invalid drive specification`, the first reserved unit's letter still hidden and not taken; `MEM /C`: `RDCUDOS` 15,984 bytes, `RDCUCD` 208 |
| `C:\PKG\RDCUINS /ALL /STD`, the driver loaded | The letter read from the driver's `RDCU_FN_INFO`: `AUTOEXEC.BAT` byte for byte as the first run wrote it |
| `C:\RDCUSB\RDCUUNI` | `removing: DEVICE=C:\RDCUSB\RDCUCD.SYS`, `removing: LASTDRIVE=Z`, `CONFIG.SYS put back from C:\CONFIG.RDU`; `removing the MSCDEX line`, `AUTOEXEC.BAT put back from C:\AUTOEXEC.RDU`; `SYSTEM.INI` and `WIN.INI` put back as before |
| Read back from the disk | `CONFIG.SYS`, `AUTOEXEC.BAT`, `SYSTEM.INI` and `WIN.INI` byte for byte as the base image's; no `.RDU` copy (`AUTOEXEC.RDU` included), no journal, staged or rollback file, no `C:\RDCUSB` |

48 checks, 0 failures. Not read: an MSCDEX line already in `AUTOEXEC.BAT`, an `/L:` there, a `LASTDRIVE` line there, a multi-configuration `CONFIG.SYS` and `/O /R:n` in the guest (the host test makes each); FreeDOS, whose files the installer does not write; MS-DOS 7 with Windows 95, 98 or ME; a machine.

**The same reading again, on the merged driver (an emulator reading, single).** The reading above was made before the CD link was merged into `dev`, with the driver and the CD device built from `wt/cdlink`; it stands as it was. It was made again on this branch after `dev` had been merged into it, with the installer's two fixes (a `PATH` component too long for the path buffer skipped by `path_join`, and the batch `@` before MSCDEX's line or before `LH` passed by `cmd_word`) and with `tests/dos-host/instrun.py` waiting up to 30 seconds after the restart for MSCDEX's `Drive F:` line before it reads the screen (an earlier reading of this branch failed the check "MSCDEX gave the CD drive F:" only because the script read the screen when AUTOEXEC.BAT's line had echoed a prompt and MSCDEX had not yet answered; `DIR F:` listed `README.TXT` in that run too).

| Item | As read |
|---|---|
| Build | This branch, `scripts\build.ps1 -Target src`, every model and check run with 0 failures; `tests/installer/insttest.c`: 306 checks, 0 failures. rdc-usb-core at `1fbca90`, rdc-usb-class-drivers at `74358da`, detached work trees at the pins |
| Files read | `RDCUDOS.SYS` 30,560 bytes, `3baf20ff...`; `RDCUCORE.BIN` 188,256 bytes, `acab9d23...`; `RDCUCD.SYS` 966 bytes, `fc1c6059...`; `RDCUINS.EXE` 66,572 bytes, `7ecb8075f1be6fef869f93610b0b5bfa5fb6d3e3ef2584668afcca992bb3eab5`; `RDCUUNI.EXE` 60,470 bytes, `ce452404b156064671c18db870bb8060698d714c6e756a00c337cea14e40a8fa` |
| Guest and script | As above: MS-DOS 6.22 with Windows 3.1, only read, an overlay; `tests/dos-host/instrun.py --cd --letter F` |
| Result | The same steps as the table above, 48 checks, 0 failures |

FreeDOS 1.4 is not read: the installer writes none of its files, and `instrun.py` takes the MS-DOS 6.22 and Windows 3.1 guest only.

## The uninstaller's folder, question and undo

Record 0009, sections 5.1 to 5.5 (task 4.7; record 0013, T2 and T3; questions 450 to 454, 440 to 444 when this was read). **Emulator readings, in QEMU, single,** on the guests named; no machine was read.

| Item | As read |
|---|---|
| The code before | Branch `wt/uninst` at `735474c`, the programs built by hand (`src/installer/README.md`): `RDCUUNI.EXE` 60,524 bytes, `ffbbfdc3...` |
| The code | The same branch at `76f045f`, built by `scripts\build.ps1 -Target src` (rdc-usb-core at `0877504`, rdc-usb-class-drivers at `427c03e`), every host test, check and model run with 0 failures: `RDCUINS.EXE` 67,298 bytes, `0d32e471994c927bc34fc521457aec1915afc8dd7c538057fdb4953143ff9754`; `RDCUUNI.EXE` 62,926 bytes, `e6904dc61d960e41748b8b7094bbec2b2770216a73a33f03a499f8cdd38a9e00`; `RDCUDOS.SYS` `edb08045...`, `RDCUCORE.BIN` `948325c9...` and `RDCUCD.SYS` `fc1c6059...` of the same build |
| The host test | `tests/installer/insttest.c`, run by that build: 349 checks, 0 failures (310 before). 26 faults planted one at a time in `rdcuedit.c`'s four new functions and `cfg_del` are each refused by it |
| The guests | MS-DOS 6.22 with Windows 3.1 in `C:\WINDOWS` (256 MB, FAT16, clusters of 4,096 bytes), and FreeDOS 1.4 (1 GB, FAT32, the same clusters) with its `FDCONFIG.SYS` taken out and a `CONFIG.SYS` written, only read, overlays deleted afterwards; `pc`, 32 MB, a `piix3-usb-uhci` with no device |
| The test scripts | `tests/dos-host/unirun.py` with `leave.asm`, whose head comments say each step; `tests/dos-host/instrun.py --cd --letter F`, its uninstall now with `/Y` |

**Before (T2).** Nothing installed, `C:\SRC\RDCUUNI` started from the copied package: `7 files deleted`, `C:\SRC` empty, on MS-DOS 6.22 and on FreeDOS 1.4.

| Step | MS-DOS 6.22 with Windows 3.1 | FreeDOS 1.4 |
|---|---|---|
| Nothing installed, from `C:\SRC` | `The files in C:\SRC are kept.`, `Nothing to remove.`, exit 0, its files there | The same |
| Installed; the question with `< NUL`; `MAYBE` and `N` from a file | `Nothing changed.`, exit 1, every file and folder as installed; `MAYBE` asked again | The same |
| `/Y /K` | No question; `CONFIG.SYS`, `AUTOEXEC.BAT`, `SYSTEM.INI` and `WIN.INI` as before the installation; `C:\RDCUSB` kept | The same |
| `CONFIG.SYS` read-only, the disk filled to n free clusters, `/Y` | n = 0 to 3: the first to the fourth staged file not written; n = 4: the journal not written; each time `Nothing changed.`, exit 1, every file as installed, `C:\RDCUSB` and `RDCUMOUS.DRV` there, no staged, rollback or journal file. n = 5: uninstalled, byte for byte; `CONFIG.SYS` still read-only | n = 0: `CONFIG.SYS` not staged; n = 1: the journal; n = 2: uninstalled; the same otherwise |
| The line taken out of `CONFIG.SYS` by hand, then from `C:\RDCUSB` | The other files put back, `C:\RDCUSB` kept and said; then from `C:\SRC`, `C:\RDCUSB`'s files deleted, `C:\SRC`'s kept | The same |
| The same with an `FDCONFIG.SYS` of `12?DEVICE=C:\RDCUSB\RDCUDOS.SYS` | From `C:\SRC`, `C:\RDCUSB` kept; with that file gone, deleted | The same |
| `DEVICE=\MYUSB\RDCUDOS.SYS /Q` written by hand, no `CONFIG.RDU` | With 0, 1 and 2 free clusters nothing changed, and the `CONFIG.RDU` made by the run taken out again; then `C:\MYUSB` deleted, `C:\SRC` kept | The same |
| `CONFIG.SYS` loads from `C:\SRC`, `y` from a file | `C:\SRC`'s files deleted | The same |
| At the keyboard: `C:\RDCUSB\RDCUUNI`, `Y` | The list and `Continue (Y/N)?` on one screen of 25 lines; uninstalled | The same |
| Read back after a restart | The four files byte for byte as the base image's; no copy, journal or folder left | `CONFIG.SYS` and `AUTOEXEC.BAT` the same |
| Checks | 39, 0 failures (read twice, the second time with `leave.asm` as it stands) | 34, 0 failures |

Three uninstallers with a fault planted in `rdcusetu.c` (the copies made are not taken out again, on MS-DOS 6.22; the staged files are not either, on FreeDOS; the end of the input taken as yes, on MS-DOS 6.22) each failed the reading that should refuse them: 1, 1 and 4 checks. A first FreeDOS reading was stopped, since filling its 1 GB of FAT32 took minutes a step, and a second failed 2 checks, since INT 21h `AH=36h` gives scaled figures there and `LEAVE 0` left room: the script now marks all but 2,000 free clusters bad, and `leave.asm` asks `AX=7303h` first. `instrun.py --cd --letter F` on MS-DOS 6.22 with Windows 3.1, on the same build: 48 checks, 0 failures.

Not read: a rename that fails in the guest and a power loss between the swaps (the host test makes each on the same code); several Windows; `/W:` and `/REBOOT`; a diskette; MS-DOS 7; a machine.

**Again, after an independent review's findings** (record 0009, sections 5.1, 5.3 and 5.5 as they stand; questions 450 and 453). **Emulator readings, in QEMU, single,** on the same guests.

| Item | As read |
|---|---|
| The code | Branch `wt/uninst` at `2c8ab1a`, `dev` merged in at `7aa6c8e`, built by `scripts\build.ps1 -Target src` (rdc-usb-core at `86e0fd7`, rdc-usb-class-drivers at `427c03e`), every host test, check and model run with 0 failures: `RDCUINS.EXE` 72,090 bytes, `37b44cf37ef01fe37983b65c8d5cae42674a4489da4b210c4e1db3a0acc84798`; `RDCUUNI.EXE` 68,044 bytes, `65a4c7bb41d8bf4c8ba9465f67faa9155af154885c6a96b894038ccae9ae7d16`; `RDCUDOS.SYS` `b7683b4f...`, `RDCUCORE.BIN` `1a181ac9...` |
| The host test | 398 checks, 0 failures. Over 34 files, 25 of them changed, a power loss at each of some 200 steps, and over four files at each step of a run and each of the next one's; its first run with 34 files and steps failing found a kept original's journal that could not be deleted leaving a staged file the next run refused, fixed in that commit. Of 28 faults planted one at a time in the new code 27 are refused; the other, the journal's own rename failing in DOS and not being seen, is not made by the test. Two more, in lines the fix changed, were refused before it. |
| `unirun.py`, the steps above and the new ones | MS-DOS 6.22 with Windows 3.1: 47 checks, 0 failures. FreeDOS 1.4: 42 checks, 0 failures. The full disk now takes one cluster more, the note's: uninstalled with 6 free clusters and with 3. Started from `E:` substituted for `C:\SRC` (`SUBST`, FreeDOS's `SWSUBST`): `The files in C:\SRC are kept.`; a line naming `E:\RDCUDOS.SYS`: nothing deleted, `The files in E:\ are kept.`; a line of `\\SERVER\SHARE\RDCUDOS.SYS` with `C:\SERVER\SHARE` and `C:\RDCUSB` there: neither touched; `fakeasn.asm` answering as ASSIGN: `C:\RDCUSB` kept, and deleted once it did not. A first FreeDOS reading failed one check, since FreeDOS has no `SUBST` and the script called it |
| `unirun.py --cuts` | QEMU stopped 0 to 0.39 s after `Y`, a step of 0.03 s, the guest started again and `RDCUUNI /Y` run. MS-DOS, 14 cuts, 31 checks, 0 failures: 7 of them fell in the run, after the note, with one, three and four staged files, in the swaps and at the rollback copies' deletion, with the journal; every file afterwards byte for byte as before the installation, nothing left. FreeDOS, 12 cuts, 27 checks, 0 failures: 9 in the run, the same phases for its one file. An earlier build's 8 and 6 cuts, 0.15 s apart, 19 and 15 checks, 0 failures, one of them with the journal still under `RDCUTX.$$$` |
| `instrun.py --cd --letter F` | 48 checks, 0 failures |

Not read: JOIN, a network, MS-DOS's own ASSIGN (a stand-in was), a cut in the middle of a disk write, and what is named above.

**Again, with no note where nothing is staged, and a file under the note's or the journal's writing name deleted only where it is whole.** Emulator readings, single, the same guests and scripts; branch `wt/uninst` at `c8975ab`, built as above with every host test and check, 0 failures: `RDCUUNI.EXE` 68,384 bytes, `0a46f432e2f1b42a2e45ccbda826b78b46af040dc75a21f50cf3617485bca615`; `RDCUINS.EXE` 72,430 bytes, `3bc6b052f13ef9e88942c25677d140bc2673e912c31ea2aa3b8ecf8961587f7a`. The host test: 405 checks, 0 failures, run again with one more case added since in the same check; of 10 faults planted in these lines 9 are refused, the tenth (a trailer with no header before it, whose count then cannot match) changing nothing. MS-DOS 6.22 with Windows 3.1: 47 checks, and 9 cuts, 21 checks; FreeDOS 1.4: 42 checks, and 9 cuts, 21 checks; 0 failures, the first of the MS-DOS cuts after the note, one with the journal still under `RDCUTX.$$$`, whole and deleted, nothing left after any.

## Windows 3.x started over the installation, two installations, and FreeDOS 1.4

Design record 0009 with design record 0006, section 11 (roadmap tasks 4.2, 4.3 and 6.2). **Emulator readings, in QEMU 11.1.0; the first three rows each report a single run, and the FreeDOS no-Windows row was read twice with the same result; no machine was read.** `tests/dos-host/instrun.py` now takes `--start-windows` (Windows started at the prompt after the restart, `--winflag` its switch, a `usb-mouse` present from boot, the USB mouse and then QEMU's PS/2 mouse moved, Windows left by Alt+F4 and Enter; a screen still in text mode after the wait, QEMU's 720 by 400, fails "Windows started: the screen left text mode" and skips the pointer and leaving checks), `--hc xhci`, `--system fd14` with `--windows-from` (a Windows copied into FreeDOS's disk), `--ram`, and `--second-from` with `--second-dir` (a second Windows copied in). The guests are the baseline's disks (`docs/testing/winusb-1.2-baseline.md`), each on a qcow2 overlay over the base, whose SHA-256 was equal on both machines used; `-machine pc,usb=off -cpu pentium -m 32` (`pc,usb=off,smm=off` on the xHCI row, as the harness sets it with an xHCI and a USB mouse from boot).

Builds. The first three rows below were read on a build of this branch made before the controller interrupt stage 4 was merged in (not hashed). The last row was read after that merge, on `RDCUDOS.SYS` 32,224 bytes (`6206fff96ccd0580f42db82c8285c19e11b11e6470af744de8d7cc7347e2abfa`), `RDCUCORE.BIN` 228,192 bytes (`8096da487bc9be3c3995b20e3322508c97d6b29b728789fe551d6acdc40c9fc4`), `RDCUINS.EXE` 72,430 bytes (`3bc6b052f13ef9e88942c25677d140bc2673e912c31ea2aa3b8ecf8961587f7a`), `RDCUUNI.EXE` 68,384 bytes (`0a46f432e2f1b42a2e45ccbda826b78b46af040dc75a21f50cf3617485bca615`) and `RDCUMOUS.DRV` 2,598 bytes (`f50ddebc0264c69b6095d55b688b584cde47b4c088fb06028e2d5b28e2b7ea9d`), by `scripts\build.ps1 -Target src` with rdc-usb-core and rdc-usb-class-drivers at the pins of `src/dos/core.commit` and `src/dos/class.commit`.

| Leg | DOS, Windows | Controller | Machine | Result |
|---|---|---|---|---|
| Installer, Windows 3.1 started over it | MS-DOS 6.22, 3.1 standard mode (`WIN /S`) | `piix3-usb-uhci` | second machine | 38 of 38 |
| The same | MS-DOS 6.22, 3.1 standard mode | `qemu-xhci` | second machine | 38 of 38 |
| Two installations (`C:\WINDOWS` 3.1 and `C:\WIN30` 3.0) | MS-DOS 6.22 | `piix3-usb-uhci` | second machine | 36 of 36 |
| FreeDOS 1.4 with Windows 3.0 copied in, no Windows started | FreeDOS 1.4 | `piix3-usb-uhci` | this machine | 24 of 32; the 8 not passed are from the uninstall step on, below |

What the first two rows read: the installer's run, the second run leaving the three files as the first wrote them, the restart, the driver loaded from the installer's line (`MEM /C`: `RDCUDOS` 17,232 bytes), Windows 3.1 started, the USB mouse moving the pointer (the picture changed), Windows left with the prompt back (85.8 s from start to prompt, in each), the uninstaller, and then `CONFIG.SYS`, `AUTOEXEC.BAT`, `SYSTEM.INI` and `WIN.INI` byte for byte as the base's, no `.RDU` copy, no `C:\RDCUSB`, no `RDCUMOUS.DRV` in `SYSTEM`. A first run of the UHCI row passed 37 of 38: its check expected QEMU's PS/2 mouse to move the pointer, but with a USB mouse present at boot SeaBIOS serves no PS/2 mouse (`docs/testing/dos-host-win3-mouse.md` has it so), and the picture did not change. The check now expects the picture to stay, and the run was made again for the row above. In the third row, after the uninstall, `C:\WIN30`'s `SYSTEM.INI` and `WIN.INI` were byte for byte as the base's, as were `C:\WINDOWS`'s files, `CONFIG.SYS` and `AUTOEXEC.BAT`.

FreeDOS 1.4. With no `CONFIG.SYS` at the first start FreeDOS's command interpreter asks for the date and the time; the rig now answers them (a first run of this row stopped there, 25 of 38 not passed, and is not counted). The installer then ran, once without `/STD` and twice with it, and the driver loaded after the restart. The uninstall step did not run: after `MEM /C` the line `c:\rdcusb\rdcuuni /y` was typed and the screen kept `c:\rdcusb\r` and no more, for the whole wait of 120 s. The same happened in a run on this machine with an attempted Windows 3.0 start before it, and in a run on the second machine the screen read `c:\rdcusb\ri /y`. The run without Windows was made twice with the same result, and in it the driver's log shows no exception and no full queue. The cause, a fault of the rig, and the readings made after it was changed are in the next section. The attempted Windows 3.0 start on FreeDOS received `R:/` instead of `/R` (the shell that started the rig made a path of the switch) and returned an error saying Windows could not run in 386 enhanced mode. No Windows session is established by this run; its checks are not counted. The rigs now refuse a DOS switch that has become a host path (`hostrun.py`'s `dos_switches`).

Not read: Windows 3.1 in 386 enhanced mode started over the installation; OHCI and EHCI with a started Windows; a machine. The uninstaller on FreeDOS 1.4 is read in the next section.

## The FreeDOS uninstall step: keys typed while MEM ran, and the legs read again

**Emulator readings, in QEMU 11.1.0, each run once (single); no machine was read.** The build of the section above (`RDCUDOS.SYS` `6206fff96ccd0580f42db82c8285c19e11b11e6470af744de8d7cc7347e2abfa`, `RDCUINS.EXE` `3bc6b052f13ef9e88942c25677d140bc2673e912c31ea2aa3b8ecf8961587f7a`, `RDCUUNI.EXE` `0a46f432e2f1b42a2e45ccbda826b78b46af040dc75a21f50cf3617485bca615`), the same guests on qcow2 overlays, overlays deleted afterwards. The driver is unchanged; only `tests/dos-host/instrun.py` changed.

**The cause.** The rig's `MEM /C > C:\PKG\MEM.TXT` step waited for `C:\>`, which its own typed line already shows, so the step ended at its first look at the screen. The rig then typed `CLS`, Enter and `C:\RDCUSB\RDCUUNI /Y` while FreeDOS's `MEM` still ran: in the run that stopped, the screen taken after those keys were typed still showed the `MEM` line with no prompt after it, and the next one showed `c:\rdcusb\r`. That the keys after them were lost in the BIOS's buffer is inferred from the cut line and the buffer's size, not observed: it keeps 15 keys typed ahead, and `CLS` and Enter are 4, `C:\RDCUSB\R` the next 11. The unchanged-driver runs below support the rig race as the cause of this stall. That `MEM` returns on MS-DOS 6.22 before the next keys are typed, and that the second machine's `c:\rdcusb\ri /y` is the same loss with room made in the buffer while keys were still typed, are inferred, not read.

**The change.** `instrun.py` types a command only to a waiting prompt: before `CLS` and again before the command's text it waits up to 60 s for the screen's last line that is not empty to be the prompt alone, and with none it types nothing and fails the step and a check "a prompt before typing"; the `MEM /C` step now ends when the prompt is back. The runs below were made on a first form of the change, which listed a miss outside the checks and typed on; none of them had a miss, so they took the same path as the present form. The present form's `idle`, `ready` and `cmd` were also checked on the host with screens fed in (11 checks, 0 failed; a scratch script, not tracked).

| Leg | DOS, Windows | Controller | Machine | Result |
|---|---|---|---|---|
| Installer, uninstaller, no Windows started | FreeDOS 1.4, Windows 3.0 copied in | `piix3-usb-uhci` | second machine | 32 of 32 |
| The same, Windows 3.0 started in real mode over the installation (`WIN /R`) | FreeDOS 1.4, Windows 3.0 copied in | `piix3-usb-uhci` | this machine | 36 of 36 |
| Installer, Windows 3.1 started over it, uninstaller (the matching MS-DOS leg) | MS-DOS 6.22, 3.1 standard mode (`WIN /S`) | `piix3-usb-uhci` | this machine | 39 of 39 |

What they read. In each the uninstaller ran (`RDCUUNI /Y`: `6 files deleted`, `C:\RDCUSB removed`, `RDCUSB is uninstalled.`), and after the restart no driver loaded, `CONFIG.SYS`, `SYSTEM.INI` and `WIN.INI` were byte for byte as the base's, no `.RDU` copy, no `C:\RDCUSB`, no `RDCUMOUS.DRV` in `SYSTEM`. On FreeDOS `MEM /C` showed `RDCUDOS` 17,136 bytes, on MS-DOS 17,232. In the second and third rows Windows started (the screendump 640 by 480, the new check "Windows started: the screen left text mode"), the USB mouse moved the pointer, and Windows was left with the prompt back, 85.8 s from start to prompt in each. On FreeDOS QEMU's PS/2 mouse left the picture as it was (observed, not asserted: FreeDOS loads CTMOUSE). The third row has one check more than the rows of the section above, the new start check. The wait for FreeDOS's `MEM` shows in the first row's screens: two taken after the `MEM` line was typed have no prompt after it, the third has.

Not read: OHCI and EHCI; Windows 3.1 in 386 enhanced mode; a machine.

## The installer in the builds

Design record 0009, section 6 (roadmap task 4.2; questions 910 to 912). **Host-only**; no guest was read for it. Both builds build the installer and the uninstaller and run the host test: `scripts\build.ps1 -Target src` and `scripts\build.sh` compile `tests\installer\insttest.c` with `src\installer\rdcuedit.c` for the build host (`wcl386 -bt=nt` on Windows, `-bt=linux` on Linux), run it on `tests\installer\fixtures` (any failed check stops the build), then build `RDCUINS.EXE` and `RDCUUNI.EXE` from `src\installer` into `out\dos`, in the large model with a stack of 12,288 bytes, as `docs\build-and-test.md` and `scripts\README.md` say; the two scripts' installer sections are in step.

| Item | As read |
|---|---|
| The host test | `tests/installer/insttest.c`, compiled and run with the build's compile line on this branch: 480 checks, 0 failures |

The guest readings above stand as they are: nothing of the installer's behaviour changed, and task 4.2 is ticked on those readings (D63).

## The Windows installations' decision, on the build host

Design record 0009, sections 4.7 and 4.8 (task 4.3; the decision built but untested on the host). **Host-only**; no guest was read for it. The guest readings above stand as they are: what the installer writes for each kind of Windows is unchanged, and only the reading of the directories was moved.

| Item | As read |
|---|---|
| The code | `src/installer/rdcuwins.c` and `rdcuwins.h`: WINUSB 1.2's `win_probe`, `win_name`, `win_add`'s list and `win_choose`'s answer, the kind decided from a directory's files and the version of its `SYSTEM\USER.EXE` (or its `WIN100.BIN` / `WIN200.BIN`), the name of each kind, a directory kept once in any case and the answer's numbers; `rdcusetu.c` keeps the file reads, the drive and `PATH` scan and the console. The range map's rows and edits are as `scripts/arrival/dos-ranges.json` and the lane's fragment hold them |
| The host test | `tests/installer/winstest.c` on `tests/installer/fixtures/wins`, twelve folders of Windows directories: 110 checks, 0 failures. Built for the build host by WSL gcc with `-m32 -std=c89 -pedantic -Wall -Wextra -Werror`, and again with `-m64`, the same 110 checks and 0 failures each. Its cases: every kind, the version thresholds (3.0, 3.10 to 3.ff, 4.00, 4.09, 4.10 with build 2221 and 2222, 4.59, 4.5a, and 3.01, 3.09 and 5.00 as no kind), the Multimedia Extensions and Workgroups files, which files each branch reads, the name of every kind, a list full at 16, a directory in another case, and the answers ("1", "1,3", "A", "0", blanks, commas, semicolons, a number past the list, other characters) |
| The altered copies | `tests/installer/winsalter.py`'s sixteen, each copy built with the same gcc flags and the test run on it, each failing it: a version threshold moved (the 3.0 version, 3.1's lower bound, 95's upper bound, the 98 SE build), the MMSYSTEM or IFSMGR test dropped, `WIN.INI` not required, `WIN386.EXE` read before `WIN200.BIN`, a duplicate directory kept, a duplicate reported added, a directory's case not ignored, the 98 SE name, a number one past the list taken, a list cut short, `A` taken as the first only, a comma not passed over. `winsalter.py` itself was not run here, its compile command being the build's compiler |
| The builds | Both compile `rdcuwins.c` into `RDCUINS.EXE` and `RDCUUNI.EXE` and run `winstest` and `winsalter` on the fixtures, as `scripts/build.ps1` and `scripts/build.sh` now do; the Open Watcom lines were not read here, no PowerShell check being run from this lane |

The fixture folders keep a program file's name with `.TXT` added (`WIN.COM.TXT`, `SYSTEM\USER.EXE.TXT`), since a file of the tree has none of the extensions `.gitignore` refuses; `winstest.c` asks for those names. The version of `SYSTEM\USER.EXE` is given by the test; the reading of it stays in `rdcusetu.c` and is not part of the host test.

## Mixed Windows installations, removal and the Program Manager items

Design record 0009, sections 4.7, 4.8, 4.11 and 5 (roadmap tasks 4.3, 4.4,
5.4 and 6.5). **Emulator readings in QEMU (D56), single per case and job.**
The box queue ran `tests/dos-host/instrun.py` over qcow2 overlays with
`piix3-usb-uhci`. The two i4c jobs are separate runs of the same FreeDOS case.
The build revisions and SHA-256 values below are from the stage manifests.

| Stage | rdc-usb-dos build revision | `RDCUINS.EXE` SHA-256 | `RDCUUNI.EXE` SHA-256 |
|---|---|---|---|
| `stage-final8-r5` | `c4b41e5f8ec994274fc346c6fc70283a18090da4` | `5f3f79ed29e315b2073c2e5a43f664c7b145f982ccb6b60519cfa3592770a23e` | `db946c4b605105a591d02c54646731727a088403952080bd04357cb2f87522bb` |
| `stage-i4b`, `stage-i4c` | `bedf7bb029a20b7167c780242dadb5617dc12964` | `95a84078f99e3249621db1bdc2231a933375f4f33cbd7c9ea40e90df2f7a80cd` | `f852f7780309a78cde6841b87434c86fb103be25271a0f32f835f5a988a063fd` |

All three manifests name rdc-usb-core `1c173c31e7c5fee3aa92710a62c7cb8628fa65b7`
and rdc-usb-function-drivers `b0a6d00466df83201af2cb9d6764ef8acffdcc10`. The
i4b and i4c manifests name staging worktree revisions `3e316d1b` and
`ede3fb27` respectively. The build logs record 767 checks in `insttest` and
110 in `winstest` for the batch build, and 772 and 111 for the i4b and i4c
build. All passed.

| Batch job | DOS | Reading and checks passed, in log order |
|---|---|---|
| `q-dosnext-f8-inst-msdos622-r5` | MS-DOS 6.22 | `mixed` 91, `scan` 169 (subset 61, none 56, explicit 52), `old1` 27, `old2` 27, `undo-edits` 55, `w30r` 86, `w30s` 86, `w31s` 86 |
| `q-dosnext-f8-inst-fd14-r5` | FreeDOS 1.4 | `mixed` 89, `scan` 169 (subset 61, none 56, explicit 52), `old1` 27, `old2` 27, `undo-edits` 53, `w30r` 83, `w30-config` 56, `w31-config` 56 |

The follow-up jobs read the installer after the Windows 3.0 group helper
and Notepad fixes. Every row in the two job tables has zero failed checks.
The scan total counts the three cases together.

| Follow-up job | DOS | Reading | Checks passed |
|---|---|---|---|
| `q-dosnext6-i4b-msdos622-undo-edits` | MS-DOS 6.22 | `undo-edits` | 55 of 55 |
| `q-dosnext6-i4b-msdos622-w31-config` | MS-DOS 6.22 | `w31-config` | 58 of 58 |
| `q-dosnext6-i4b-msdos622-w30r` | MS-DOS 6.22 | `w30r` | 86 of 86 |
| `q-dosnext6-i4b-msdos622-w30s` | MS-DOS 6.22 | `w30s` | 86 of 86 |
| `q-dosnext6-i4b-msdos622-w31s` | MS-DOS 6.22 | `w31s` | 86 of 86 |
| `q-dosnext6-i4b-fd14-undo-edits` | FreeDOS 1.4 | `undo-edits` | 53 of 53 |
| `q-dosnext6-i4b-fd14-w30-config` | FreeDOS 1.4 | `w30-config` | 56 of 56 |
| `q-dosnext6-i4b-fd14-w31-config` | FreeDOS 1.4 | `w31-config` | 56 of 56 |
| `q-dosnext6-i4c-fd14-w30r` | FreeDOS 1.4 | `w30r` | 83 of 83 |
| `q-dosnext6-i4c-fd14-w30r-r2` | FreeDOS 1.4 | `w30r` | 83 of 83 |

The earlier `q-dosnext-f6-inst-*-r2` jobs failed every reading with an
undefined `a` in the rig's cleanup, and their Windows click cases also
reported caption-detection failures. The first i4 jobs lacked the staged
`irqbase` module and stopped before a guest started, leaving the installer
unread. The i4b FreeDOS `w30r` run failed one of 43 checks when the rig could
not position the USB pointer in the Notepad client area. Commit `ede3fb27`
made the rig wait for the client cursor, and both i4c runs passed with the
same installer binaries.

What the readings check. The rig starts with a journal naming
`CONFIG.SYS` left under its rollback name. It checks that setup puts it
back, writes one DOS driver line and copies the package byte for byte.
After restart it checks the load in the debug log and `MEM /C`, and after
uninstall and another restart it checks the driver is gone. It compares
`CONFIG.SYS` and `AUTOEXEC.BAT` with their originals and checks for removal
of the installed directory and installer residue.

| Reading | What else it checks |
|---|---|
| `mixed` | The numbered menu lists Windows 1.04, 2.03, 3.0, 3.1 and Windows for Workgroups 3.11 once each, with their paths and kind labels. Answering `A` without `/STD` leaves all five Windows trees unchanged. Two runs with `/ALL /STD` edit only the expected files in the 3.0 and 3.1 trees. The rig compares the mouse driver path and bytes, wheel helper and settings, original INI backups and the two runs' output. It compares the whole trees after uninstall, including restoration of the 3.1 `WIN.INI` that began without `load=` or `run=`. |
| `scan` | Each case starts fresh with a generated fixed FAT16 disk whose marker identifies it as `D:`. The numbered cases check discovery at that disk's root, at the second-level Windows 3.0 path and at the deeper Windows 3.1 path supplied twice in `PATH` with different case. The subset selects the root and second-level paths by number. Answer `0` selects DOS setup alone. Explicit `/W:` lists and selects only the deep path without the numbered prompt. The rig checks the selected edits, the untouched trees and restoration after uninstall, including the tree on `D:`. |
| `old1`, `old2` | Each starts with just one Windows tree, 1.04 or 2.03. The installer recognizes and offers it. The DOS driver loads after setup and is absent after removal and restart. The Windows tree's directories and file bytes match the original after both setup and removal. |
| `undo-edits` | The rig adds a user entry to a `WIN.INI` that initially lacked `load=` and `run=`. Removal takes out the setup edits, preserves the user entry and keeps the original bytes in `WIN.RDU`, as question 132 specifies for a changed file. |
| `w30r`, `w30s`, `w31s` | Windows 3.0 starts with `WIN /R` or `WIN /S`, and Windows 3.1 with `WIN /S`, over the installed mouse and wheel hooks. The rig checks the mouse mailbox, pointer movement, the group request and its removal from `WIN.INI`, and the `RDC USB` group file with the two items and their commands in order. A USB double click on Read Me opens the staged manual in Notepad and USB wheel input scrolls its text. After starting Windows again, a USB double click on Uninstall reaches the Windows 3.0 dialog and DOS prompt for `RDCUUNI /Y`, or the Windows 3.1 handoff to `RDCUUNI /REBOOT` and its restart prompt. After removal the rig checks the restored startup and Windows INI files, the deleted group file and the original `PROGMAN.INI` `[Groups]` and `Order`. |
| `w30-config`, `w31-config` | From DOS, checks the mouse and wheel setup, the staged manual's bytes, the two-item request and helper in `WIN.INI`, and their removal. The i4b `w31-config` cases also start without `load=` or `run=` and check that removal restores their absence. These cases start no Windows session. |

This matrix ran the Windows 3.0 and 3.1 standard-mode legs `w30s` and `w31s`
on MS-DOS 6.22. Two single QEMU readings of the same legs on FreeDOS 1.4
with `HIMEMX.EXE` (jobs `q-dosnext16-fdw-fd14-w30s-r1` and `q-dosnext16-fdw-fd14-w31s-r1`, 37 checks each, the one failing check "windows started: Windows mouse mailbox active") ended with Windows 3.0 at `WIN /S` answering "Cannot run Windows in standard mode; check to ensure you have installed HIMEM.SYS and that you have enough extended memory for it to load, or run in real mode." and Windows 3.1 answering "Cannot start Windows in standard mode." on the text screen, the installer's setup and the driver's own log (an XMS driver version 3.00 found and a block of 4,864 KB locked) as on MS-DOS. [dos-host-win3-setup.md](dos-host-win3-setup.md) records the same refusals from both Windows versions on FreeDOS with no USB driver loaded and `HIMEMX.EXE` loaded.

For FreeDOS 1.4 standard-mode starts, the rig now writes
`DEVICE=C:\WINDOWS\HIMEM.SYS` to `CONFIG.SYS`. The Windows 3.1 base
has that file under `C:\WINDOWS`. The Windows 3.0 base loads its copy from
`C:\HIMEM.SYS`, so the rig copies it into `C:\WINDOWS` on the overlay.
The real-mode and config-only readings still use `HIMEMX.EXE`. In a single
QEMU emulator reading on FreeDOS 1.4 (job `q-dosnext26-instfd-fdstd-fd14-r3`),
the rig loaded Windows' own `HIMEM.SYS`. The `w30s` and `w31s` legs each
ran 83 checks with zero failed, including startup and the uninstall
handoff. The refusals with `HIMEMX.EXE` account for the earlier startup
failures.

The earlier `w30s` run (`r2`) stopped at "Windows left: the prompt back".
The `r3` rerun passed that check. The rig now saves a picture of the screen
on that failure (commit `3681c7d7`).

Windows 3.0 in real mode (`w30r`) is read on FreeDOS above. Windows 3.1
in 386 enhanced mode and a Windows for Workgroups
session were not started, and Windows 1.04 and 2.03 were inspected on disk
without starting them. The group checks compare `PROGMAN.INI`'s group
entries and order because Program Manager also writes window state. Whole
file equality is an observation only, and the rig does not compare the
whole Windows tree after running Windows. The new cases use UHCI and
cover no physical machine. The CD and `/WAPI` options are outside this
matrix. Notepad shows the staged manual, whose text is still task 12.6's.

## Task 4.5 Setup refusal, host reading

WSL gcc, 32-bit, ran the installer host suite for record 0009, section
4.3.1. \`insttest\` passed 959 checks with 0 failures. The 21 refusal cases
checked exit code 5, a single message naming the part and file, and
byte-identical inputs with no recovery, staging or package copy. They
covered every listed DOS driver, menu and INCLUDE cases, a rollback
copy, and every listed WINUSB Windows entry. Two controls exercised
normal recovery and CONFIG.SYS editing with no selected conflict.
instalter.py rejected all 82 altered copies at their expected checks.
A later WSL gcc run on x86-64 passed 1,025 checks with 0 failures.
It covered DEVICEHIGH options, FreeDOS command prefixes, both boot files,
direct CHAIN targets, oversized lines and read errors. The host build
called Setup's main() with DOS services supplied by the harness. It
verified exit code 5, byte-identical inputs and no recovery or installation
call with /ALL and with redirected input. The controls exercised both
interactive selection and successful continuation. All 93 altered copies
failed at their expected assertions, including copies that moved recovery
before the check, replaced exit code 5 and prompted with /ALL or redirected
input. The simulated DOS handoff also passed and rejected its altered copy.
Guest readings, QEMU emulator readings, single, on the staged build of this record (`tests/dos-host/instrun.py --refuse`, WINUSB 1.2's own `WINUSB.SYS` and `WINUCORE.BIN` from rdc-usb-core's external mirror):
MS-DOS 6.22 and FreeDOS 1.4, each with a `DEVICE=C:\WINUSB\WINUSB.SYS` line (`cfg`), the same with `/NOXHCI` attached (`cfgsw`), and a Windows 3.1 whose `SYSTEM.INI` names `WINMOUSE.DRV` with no WINUSB line (`part`): 20 of 20 checks in each of the six runs.
In each, plain Setup, `/ALL` and `/ALL < NUL` ended with exit code 5 and the message naming the driver and the file; CONFIG.SYS, AUTOEXEC.BAT, SYSTEM.INI, WIN.INI and PROGMAN.INI were byte for byte the start copies, with no `C:\RDCUSB`, no journal and no `.RDU` file.
Not read: other known drivers than WINUSB in a guest (host-tested), a machine.

The follow-up WSL GCC host run passed 1,060 checks with 0 failures.
The added cases checked exit code 1, the exact diagnostic and the absence
of recovery for unreadable boot files, missing or unreadable CHAIN
targets, a target path too long to open, and read errors after partial
input. The refusal cases checked forward-slash paths, attached switches
and trailing quotes, and compared the complete conflict diagnostics.
All 101 altered copies failed at their expected assertions. The simulated
DOS handoff passed and rejected its altered copy.
The guest readings above used the earlier Setup wording.

The CHAIN and path follow-up passed 1,106 WSL GCC host checks with 0
failures. A missing CHAIN target allowed recovery or a refusal for a
conflict later in the boot file. An open error, a partial read error and a
simulated empty A: drive each stopped Setup before recovery and named the
target. The DOS stand-ins observed a silent Fail for the empty drive and
restoration of INT 24h on success, conflict and read failure. The cases
also checked root-relative slash paths, dotted directories, a bare quoted
driver name and a truncated CHAIN target in the read-error message.
All 110 altered copies failed at their expected assertions. The simulated
DOS handoff passed and rejected its altered copy.

## Task 4.5 Setup CHAIN targets on FreeDOS

WSL GCC ran 1,135 installer host checks with zero failures. The DOS
stand-in invoked INT 24h before returning ENOENT for the open of a CHAIN
target on an empty drive. Setup answered Fail, reported the target, and
stopped before recovery. The tests also covered a genuine missing target,
unreadable and overlong targets on oversized CHAIN lines, and a critical
error during Windows discovery. The tests observed restoration of INT 24h
on help, discovery failure and conflict, and before recovery on a clean
run. Design record 0009, section 4.3.1, describes the DOS INT 23h
termination path. All 112 altered copies failed at their expected
assertions, and the simulated DOS handoff rejected its altered copy.

Eight single local readings on QEMU 11.1.0 (commit `e470268ff4`) passed
142 checks. They used the Watcom DOS executables built from the Setup
changes in section 4.3.1 over `d6f46947`. The six WINUSB refusal cells
above passed 20 checks each with the rebuilt Setup.
Two FreeDOS 1.4 cells used the clean Windows 3.1 tree and a direct CHAIN
line in FDCONFIG.SYS:

| Case | Observed result | Checks |
|---|---|---|
| `chain-a` | Setup searched a PATH with empty A: and reported `Cannot read A:\NOPE.SYS. Setup stopped.` without a critical-error prompt. It exited 1. All 1,540 files on C: were byte-identical and the directory list matched. | 12 of 12 |
| `chain-c` | `C:\NOPE.SYS` was absent. Setup exited 0, installed the staged package, and added the driver to CONFIG.SYS. FDCONFIG.SYS kept its CHAIN line. | 10 of 10 |

### Oversized CHAIN lines and a configured target

WSL GCC ran 1,147 installer host checks with zero failures. The tests
covered an oversized quoted CHAIN target with no closing quote, a closing
quote followed by an invalid character, and the same invalid suffix
across a chunk boundary. A closing quote in a later chunk still allowed
Setup to report an overlong path. All 113 altered copies failed at
their expected assertions. The simulated DOS handoff also rejected
its altered copy.

Nine single local readings on QEMU 11.1.0 (commit `e470268ff4`) passed
154 checks with the Watcom DOS installer rebuilt from this change over
`11a6a109`. The six WINUSB refusal cells above passed 20 checks each.
The `chain-a` and `chain-c` cells passed 12 and 10 checks, respectively,
with the results above. The new FreeDOS 1.4 `chain-w` cell passed 12
checks. FDCONFIG.SYS directed Setup to `C:\WCHAIN.SYS`, which held
`DEVICE=C:\WINUSB\WINUSB.SYS`. Setup named the target and driver in its
refusal and exited 5. All 1,541 files on C: were byte-identical, the
directory list matched, and there was no critical-error prompt.

A separate local FreeDOS 1.4 scratch case passed 12 checks with the same
staged Setup. It added the CHAIN line after boot and put about 2 MiB of
comments before the WINUSB directive in the target. The control reached
the directive and refused. With DOS break checks enabled, the probe sent
Ctrl+Pause through QMP in two runs, after the Windows list appeared and
QEMU recorded at least 64 KiB of further disk reads with Setup's INT 24h
handler installed. Both runs returned to DOS with ^C before the refusal
message. The INT 23h and INT 24h vectors read through QMP matched their
values before Setup in both runs. DOS restores both vectors from the PSP
at termination.
