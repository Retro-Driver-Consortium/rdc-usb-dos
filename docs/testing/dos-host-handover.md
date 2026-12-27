# The controllers handed over to Windows, and the V86-without-VCPI guard, read in QEMU

Design record 0002, sections 4.16 and 4.17 (roadmap task 3.8, D13; questions 7, 8, 36, 92 and 94): at INT 2Fh `1605h` in 386 enhanced mode the driver stops its controllers through the core and gives up its units' letters, and at `1606h` starts them afresh; before every call into the image a gate stands aside in V86 mode with no VCPI server the driver can use, logs it once and answers requests "not ready". **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-handover` at `33c6210` (on `dev` at `ee5a82c`), by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 26,848 bytes, `277af8bb03190dd4d272315d235db4637ae115b270eea0e42b905053d19f4038`; `RDCUCORE.BIN` 129,244 bytes, `968889ddc0a32344990ef8556f50b79d056d2597abfa2dfbaf2ba14eef06b8d0` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `89881157a776eccbed19fb650da6a9d0164028a3` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified |
| The checks | `pitmodel` 14,300 checks, 0 failures; `irqmodel` 167 checks, 0 failures; `python scripts/arrival/dosranges.py check` 0 failures (310 ranges, 167 edits; `src/dos/rdcuwin.inc` written new); `python scripts/arrival/arrival.py check`: 73 files, 0 differences, the exact comparison 0 differences |
| The test script | `tests/dos-host/readrun.py --scenario handover`, `win95` and `v86guard`, each on a qcow2 overlay over the base image, deleted with the sticks when the reading was written down |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`; `qemu-xhci` with system management mode off (`hostrun.py`, `smm_rule`). The base images: MS-DOS 6.22 with Windows 3.1 in `C:\WINDOWS` and FreeDOS 1.4, those of `docs/testing/winusb-1.2-baseline.md`; Windows 95 OSR2 (4.00.1111), the `osr2` image of `docs/testing/winusb-1.2-baseline-win95.md`, with `-icount shift=2 -rtc base=localtime`.

## Windows 3.1 in 386 enhanced mode, started and left from MS-DOS 6.22

`handover`: HIMEM alone (`--mem raw`), `DEVICE=`; a `usb-kbd` on the controller from boot, a 32 MB FAT16 stick plugged in at the prompt; a file written to the stick on the USB keyboard; `C:\WINDOWS\WIN /3` typed on the PS/2 keyboard, 90 s left, a screendump, Alt+F4 and Enter on the PS/2 keyboard; then on the USB keyboard a line, `DIR` of the stick, a file written to it, the file written before compared by `FC /B`; the file written after compared again on the host.

| Controller | At `1605h` (the log) | Windows | At `1606h` (the log) | After Windows | Checks |
|---|---|---|---|---|---|
| `piix3-usb-uhci` | the stop asked; UHCI after the hand-over: legacy support `8f00`, command `0000`, status `0020` (halted), PCI command `0107`; `handed over (67 calls, 0 BIOS ticks)` | Program Manager on the screen (screendump); left by Alt+F4, the prompt back | `the start asked`; `the USB controllers started afresh`; `1 controller(s) started afresh`; UHCI command `00c1`, status `0000` | the keyboard found again, the stick again as `D:`; the line, `DIR`, the copy and `FC /B` (no differences) as typed, every key event from the USB keyboard in the log; `AFTER.BIN` equal on the host | 22 of 22 |
| `qemu-xhci` | the stop asked; xHCI after the hand-over: command `00000000`, status `00000009` (halted), PCI command `0107`; `handed over (5 calls, 0 BIOS ticks)` | the same | the same; xHCI command `00000001`, status `00000000` | the same | 22 of 22 |

No line of the core's that a halt was not seen, no controller fenced, no exception. The stop took well under one BIOS tick in both.

## Windows 95 OSR2 started over its MS-DOS 7.1

`win95`: the base's `CONFIG.SYS` (`DEVICE=C:\WINDOWS\HIMEM.SYS`, `FILES=40`) with `DEVICE=C:\RDCU\RDCUDOS.SYS` added; `piix3-usb-uhci` with a `usb-kbd` and a 32 MB stick from the start. The driver loaded and found both devices (its screen lines in the log); at Windows' start: `the stop asked`, UHCI after the hand-over: legacy support `8f00`, command `0000`, status `0020` (halted), ports `0085 0085`, PCI command `0107`; `handed over (1249 calls, 0 BIOS ticks)`. Four screendumps 60 s apart: Windows' desktop with its "Update Device Driver Wizard" for "PCI Universal Serial Bus", the halted controller found by Windows' own Plug and Play and offered a driver (this release has none installed; the wizard was not answered). No `1606h` while Windows ran, no exception. 4 of 4 checks. Windows was not left to MS-DOS mode, so the start after it was not read on Windows 95.

## The guard: V86 mode without a VCPI server the driver can use

`v86guard`, FreeDOS 1.4, `piix3-usb-uhci`: a `usb-kbd`; a 32 MB stick from boot, which SeaBIOS numbers `81h` and DOS calls `D:`, served by the driver's INT 13h service, holding a 256 KB file; a second stick plugged in at the prompt, the driver's `E:`. Each round: a line typed on the USB keyboard, `DIR E:`, `COPY D:\BIG.BIN NUL`; while the driver stands aside the commands are typed on the PS/2 keyboard.

| `--guard` | Loaded | The state made by, and ended by | The log | While standing aside | After | Checks |
|---|---|---|---|---|---|---|
| `load` | HIMEMX alone, real mode | `JEMM386 LOAD NOEMS` at the prompt; `JEMM386 UNLOAD` | `shell: V86 mode under a VCPI server the driver was not loaded under: the driver stands aside, serving nothing`, once; `shell: real mode, or the VCPI server, again: the driver serves again (166392 calls refused)` | no key event from the USB keyboard, nothing on the screen; `DIR E:` "drive not ready", answered F; `COPY D:\BIG.BIN NUL` "general failure" (the INT 13h service's `AAh`), answered F; the prompt answering the PS/2 keyboard throughout | all three as before | 19 of 21 |
| `novcpi` | HIMEMX and JEMM386 `NOEMS`, V86 mode, the VCPI switch | `JEMM386 NOVCPI` at the prompt; `JEMM386 VCPI` | `shell: V86 mode and no VCPI server answers: the driver stands aside, serving nothing`, once; `shell: real mode, or the VCPI server, again: the driver serves again (217213 calls refused)` | the same | the same | 21 of 21 |

The two checks not passed in `load` were the script's: it looked for the line typed on the USB keyboard in capitals, which FreeDOS shows as typed (in small letters); the log has every key event (48 before, 45 after) and the screendumps show the lines. The check was made case-blind before `novcpi` was read. The refused calls are counted from the polls of INT 08h, INT 28h and INT 16h while the state lasted.

## The build after dev was merged in: one stop for APM and Windows, and the refusal

After `dev` at `20cef79` was merged (record 0002, section 4.15's APM hook), the hand-over runs section 4.15's stop and fresh start, this branch's own removed, and Windows' start is refused where DOS started from a USB disk the driver serves (roadmap question 104). Built by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 28,176 bytes, `8aafde4a030beb4e95e8b1b26c9e7323a085bb4cfad47e870ceaa4c4ae04112d`; `RDCUCORE.BIN` 129,780 bytes, `9f361638c4bf035c9031aaede8876ff95a4b6a0f7666b33a70983a0d3bd102fe`; `pitmodel` 14,300 checks, `irqmodel` 167, `keymodel` 146, each 0 failures; `dosranges.py check` 0 failures (168 edits); `arrival.py check` 0 differences.

| Reading | What was read | Checks |
|---|---|---|
| `handover`, Windows 3.1 `WIN /3` from MS-DOS 6.22, `piix3-usb-uhci` | At `1605h`: `dos: apm: the stop asked`, UHCI after the stop command `0000`, status `0020` (halted), `stop 1: the controllers stopped in 15 ms`, `shell: APM: the controllers stopped; calls 46, ticks 1`, then the shell's `Windows starts ... handed over`. At `1606h`: `dos: apm: the start asked`, `shell: Windows ended: the USB controllers started afresh`, UHCI after the restart command `00c1`, `start 1: 1 controller(s) started again in 42 ms`. The USB keyboard, the stick's letter, the copies and `FC /B` after Windows as before | 21 of 22 at the first reading: the script still looked for the first version's line of the start, though the start is in the log; with the pattern made section 4.15's, read again: 22 of 22 |
| `winrefuse`, the Windows 3.1 disk as the only disk, a `usb-storage` on `piix3-usb-uhci` from which SeaBIOS starts MS-DOS 6.22 | BIOS disk `80h` served by the driver; `WIN /3` typed on the PS/2 keyboard: `RDCUDOS: Windows is not started: it would start from the USB disk this driver serves, which it hands over to Windows` on the screen and the prompt back; in the log `shell: Windows not started (CX set): DOS started from BIOS disk 80h, which this driver serves` and no stop; `DIR C:\RDCU` and a 64 KB file copied to NUL afterwards | 10 of 10 |
| `tests/dos-host/apmrun.py --fake`, MS-DOS 6.22, HIMEM alone, `piix3-usb-uhci` | Section 4.15's reading on the merged build: the installation check, suspend, standby, one device, a suspend with the controller's loss (`APMFAKE.SYS`), a suspend with a resume event, a resume event without a stop, the stick read and written and the keyboard typed after each | 73 of 73 |

## What was not read

- Windows/386 2.x: no image of it is held (D15 does not carry it); the guard's two states were made with JEMM386 instead.
- Windows 95 left to MS-DOS mode (`1606h` under Windows 95), Windows 98 SE and ME, Windows for Workgroups 3.11 and Windows 3.0; OHCI and EHCI; the RTC's part with `/RTC` at the hand-over; MS-DOS 6.22 with EMM386 at Windows' start (the VCPI switch at `1605h`).
- A controller whose halt is not seen at the hand-over, and the 3,000 ms bound: QEMU makes neither.
- With rdc-usb-windows's drivers installed (question 8): they are not installed in these images.
