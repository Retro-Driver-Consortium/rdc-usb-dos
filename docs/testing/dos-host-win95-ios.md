# Windows 95's "Performance Warning" naming RDCUDOS, and `IOS.INI`'s `[SafeList]`, read in QEMU

Readings for design record 0009, section 4.2 (question 655): what Windows 95's I/O supervisor makes of the DOS driver loaded from `CONFIG.SYS`, and what a line `RDCUDOS.SYS` in `IOS.INI`'s `[SafeList]` changes. **Every reading here is an emulator reading, in QEMU, each configuration read once (single), on Windows 95 OSR2 only.** No machine was read, and Windows 98 and ME were not read. The installer's own `IOS.INI` edit is host-tested only: **it is not read yet in a guest** (the readings put the line there from the host, as the installer would write it).

## What was built and run

| Item | As read |
|---|---|
| The driver | `wt/w95perf` at `b6d0d77` (on `dev` at `bd3176f`), by `scripts\build.ps1 -Target src`, exit 0: `RDCUDOS.SYS` 33,456 bytes, `225b5f9301599cccc9858c8226b16b67029224ab6e2c30f16a8578b79fa3fb4b`; `RDCUCORE.BIN` 232,560 bytes, `adaf76c4320bb079006eb48ae7e06939506d670fafe84982950f4235264240af`; rdc-usb-core at `7b54ca02d135c7948bfaebc1867ae0c9457986a1` and rdc-usb-class-drivers at `a049a7f3b3d92fc0c969ee62ad112ef460218515` (`src/dos/core.commit`, `class.commit`). The branch's later commits change the rig, the installer and the documents, not the driver |
| The rig | `tests/dos-host/readrun.py`, scenario `w95ios`: the drv leg at `af79d8d`, the others as noted below. The base's `CONFIG.SYS` (`DEVICE=C:\WINDOWS\HIMEM.SYS`, `FILES=40`) with `DEVICE=C:\RDCU\RDCUDOS.SYS` added (none with `--no-driver`); with `--ios-safe RDCUDOS.SYS` the line `RDCUDOS.SYS` put first in `C:\WINDOWS\IOS.INI`'s `[SafeList]`; `piix3-usb-uhci` with a 32 MB stick from the start (none with `--no-boot-stick`) and no USB keyboard; `WIN.INI`'s `run=` a batch file that sends a marker to COM1 from the desktop; screendumps; `IOS.LOG`, `IOS.INI`'s `[SafeList]` and `CONFIG.SYS` read from the disk after QEMU stopped |
| The guest | Windows 95 OSR2 (the base of `docs/testing/dos-host-dos-modes.md`, SHA-256 `61da28e6123dafedb79430a635afa5fd291c366306f51c5e0552beb2aea74d50`), on a qcow2 overlay; QEMU 11.1.0, TCG, `-machine pc,usb=off -cpu pentium -m 32`, `-icount shift=2 -rtc base=localtime` |
| Where | The drv leg on the second build machine; the nodrv, safe and nostick legs on the first (the second's guest slots were full), the same base image and QEMU release |

Windows 95 OSR2 has no driver for the UHCI controller and shows its "Update Device Driver Wizard" for "PCI Universal Serial Bus" before the desktop runs `WIN.INI`'s `run=`. In the first drv run (rig at `b6d0d77`) nothing answered it and no marker came in 1,200 seconds; `af79d8d` cancels such a box by Esc on the PS/2 keyboard once two screendumps 45 seconds apart are the same picture. That first run's `IOS.LOG`, which Windows writes at its start, is the same text as the second's.

## The readings

| Leg | `CONFIG.SYS` | `[SafeList]` | Checks | At the desktop | `IOS.LOG` |
|---|---|---|---|---|---|
| drv | the driver's line | as the base | 4 of 4 (the driver loaded, `1605h` handed over, the marker in 96.7 s after one wizard cancelled, no exception) | "Performance Warning": "A new MS-DOS driver named 'RDCUDOS ' may decrease your system's performance. Would you like to see more information about this problem?", Yes and No | `Unsafe driver RDCUDOS  controlling unit 04` and `05`, `Monolithic driver RDCUDOS  controlling unit 04` and `05`; `Unit number 00` to `05 going through real mode drivers.`; `Error issuing int 25h: unit 03`, `04`, `05, error 0000BABE` |
| nodrv (`--no-driver`; rig at `af79d8d`) | as the base | as the base | 2 of 2 (the marker in 235.2 s after one wizard cancelled, no exception) | no box; the taskbar | `Unit number 00`, `01` and `03 going through real mode drivers.`; no `Unsafe` line |
| safe (`--ios-safe RDCUDOS.SYS`; rig at `daaa8fa`) | the driver's line | `RDCUDOS.SYS` first | 4 of 4 (the marker in 96.6 s after one wizard cancelled) | no box; the taskbar | `Unit number 00`, `01`, `03`, `04` and `05 going through real mode drivers.`; the same three `int 25h` lines; no `Unsafe` or `Monolithic` line |
| nostick (`--no-boot-stick`; rig at `daaa8fa`) | the driver's line | as the base | 4 of 4 (the marker in 98.6 s after one wizard cancelled) | the same "Performance Warning" | `Unit number 00`, `01` and `02 going through real mode drivers.`; `io.sys` "controlling 03 unit(s)"; no `Unsafe` or `Monolithic` line and no `int 25h` line |

In each leg with the driver, `IOS.LOG` lists `rdcudos.sys` as a "Block Driver controlling 02 unit(s)" with an "INT 13 Hook" at offset `0DC5` of its segment (`02960DC5`, without the stick `02920DC5`), "Config.sys line number" 3 and a "Hardware interrupt hook map" `00001003`, beside `io.sys` controlling 4 units (3 without the stick, whose BIOS disk `81h` is then missing). The hard disk is unit 02 by the order in which the units are numbered (`C:`, inferred; the log names no letter): it goes through real-mode drivers in the drv and nostick legs, and in neither nodrv nor safe. With the stick, units 04 and 05 are the driver's own, which have no disk while Windows runs (the controllers are handed over at `1605h`). The same hook offset with and without the stick suggests that what the supervisor reads is the driver's counting hook of INT 13h, which the driver installs in every case and after its BIOS disk service (`src/dos/rdcudos.asm`, the hooks of `int13s` and of `int13` in its initialisation; inferred from the offset, not traced). Without the stick the supervisor wrote no "Unsafe" line, yet showed the same warning and kept `C:` in real mode.

The safe leg's `[SafeList]` after the run still began with `RDCUDOS.SYS`. The rig's write of `IOS.INI` in place first stopped in the host's FAT library ("FREE_CLUSTER mark found in FAT cluster chain") before QEMU started; `daaa8fa` writes the file anew, the old one removed first.

Not read: the Enter sent after the first desktop screendump did not reach the warning (the box stood in both later screendumps), so its Yes and the Performance page of System Properties were not read; the batch file's copy of `IOS.LOG` (`C:\RDCU\IOSLOG.TXT`) came out empty in every leg, and `IOS.LOG` was read from the disk after QEMU stopped instead.

## Not read yet

- The installer itself (`RDCUINS /DOS`) run in the guest, then Windows started, and `RDCUUNI` after it: the edits are host-tested only (`tests/installer`, 431 checks, 0 failures, three `IOS.INI` fixture cases, two with no room, four names of the journal).
- The safe list line with no stick at boot (`--no-boot-stick --ios-safe RDCUDOS.SYS`): whether the line also takes the warning away where the supervisor wrote no "Unsafe" line.
- Windows 95 with the USB supplement, OSR 2.5, Windows 98 and ME.
