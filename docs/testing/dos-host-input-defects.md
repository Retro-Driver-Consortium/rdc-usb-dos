# Five defects of the keyboard's and the mouse's paths, fixed, read in QEMU

Design record 0003, section 6.7: five defects a code review found in the keyboard's and the mouse's paths (a reading of `dev` at `a28dba4`), each checked against the code, all five holding, and each fixed. This record reads what the emulator can show of each, and the earlier readings again on the fixed build. **Every reading here is an emulator reading, in QEMU, each configuration read once.**

## What was built

| Item | As read |
|---|---|
| The fixed build | Branch `wt/dos-dec` with section 6.7's changes, by `scripts\build.ps1 -Target src`, no warning; the ranges check 0 failures, the arrival check 0 differences, the self-tests 0 failures. `RDCUDOS.SYS` 23,776 bytes, `a63918ecf23e80f660a54403367ed50023d753513181262c16a7406f1a56c4a6`, resident 10,419 bytes; `RDCUCORE.BIN` 121,872 bytes, `bc56ad330ec99a238d4db693d41045a05e9755ba5ed6851f1c5a1d13c1d6e7b2` |
| The build before the fixes | The same branch without them: `RDCUDOS.SYS` 23,584 bytes, `c8f8df87f52ba5393250ef798b3925005e662ec22d5bccee18f7cb062fe27e79`; `RDCUCORE.BIN` 121,824 bytes, `8e010bd24aac858159f525350b6b1c7678eabdd543ddcc138e1287b356a08fc1` |
| The build before the pointing device calls | `dev` at `02e0cea` (before record 0003, section 6.6): `RDCUDOS.SYS` 22,752 bytes, `2642869247b26339169272892c7bc2d5da03ff9c176a02b31ae980356a19eb21`; `RDCUCORE.BIN` 121,328 bytes, `db4630850d507f9018370be734594d7d2d4bdd526db2df5fbcdf47d5b8676942` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test scripts | `tests/dos-host/hostrun.py --part 7` with a new check: `MREAD P` (`m33read.asm`: INT 33h functions 05h and 06h for the left button) typed, the left button pressed and released 0.4 s apart with no INT 33h call between, `MREAD P` again; `--cpu 486`; and the scenarios of the earlier records |

QEMU 11.1.0, its SeaBIOS, on a Windows build host, TCG, `-machine pc,usb=off`, `-cpu pentium` unless said, 32 MB; a `usb-kbd` and a `usb-mouse` (or `usb-tablet`) from boot, the keys typed on the USB keyboard.

## What each defect shows

| Defect (record 0003, section 6.7) | Reading | Build | Result |
|---|---|---|---|
| 5, the click between two INT 33h calls | `--part 7`, MS-DOS 6.22, `piix3-usb-uhci`, the driver's provider | before the fixes | **press 0, release 0**: the click not counted (41 of 42, that check failed) |
| | the same | fixed | press 1, release 1 (42 of 42) |
| | the same, FreeDOS 1.4, `qemu-xhci` | fixed | press 1, release 1 (42 of 42) |
| | the same with a `usb-tablet` | fixed | press 1, release 1 (62 of 62) |
| 1, the drain's clock without a time stamp counter | `--part 7 --cpu 486`, MS-DOS 6.22, `piix3-usb-uhci`, the mouse at boot, CuteMouse | before the pointing device calls | **24 of 45**: the keyboard stopped after the mouse moved; the queue held up to 274 bytes and refused 147 key events ("queue full"); no exception logged |
| | the same | before the fixes | 45 of 45 |
| | the same | fixed | 45 of 45; the queue held 11 bytes at most, none refused |
| | the same, the driver's provider, no DOS mouse driver | fixed | 42 of 42 |
| 2, the drain with interrupts enabled; 3, a release refused in a full queue; 4, a release kept for want of room | not provoked: each needs an interrupt, a full queue or a full packet queue at a given instant | - | the regressions below |

**Defect 1, as read.** With the build before the pointing device calls, the mouse's bytes went through the keyboard controller to a pointing device SeaBIOS never enabled (record 0003, section 6.6), and the controller's output buffer held an auxiliary byte nobody read. The drain is to read it away after 300 ms by WINUSB's `plat_ms`, which reads the time stamp counter; on `-cpu 486` it never did, and the keyboard's bytes queued behind it until the queue refused key events. In this emulator `RDTSC` raised no exception on the 486 model (none was logged), so the stop the review describes, the image's exception path halting the machine, was not seen; what was seen is that the drain's wait never ended. With the builds of section 6.6 the same configuration sends no mouse byte through the controller and the path is not reached; the fixed build's clock was not exercised by a byte waiting there in these readings. Defect 3 was met in the same reading: 147 key events refused for a full queue, with the build before the fixes' reserve.

## The earlier readings, made again on the fixed build

| Reading | Configuration | Checks |
|---|---|---|
| `hostrun.py --part 6`, the keyboard | MS-DOS 6.22 `piix3-usb-uhci`; FreeDOS 1.4 `qemu-xhci` | 36 of 36; 36 of 36 |
| `--part 7 --usb tablet --ctmouse --late` | MS-DOS 6.22 `piix3-usb-uhci` | 45 of 45 |
| `--part 7 --ctmouse`, Microsoft's `MOUSE.COM` 8.20, the mouse at boot | MS-DOS 6.22 `piix3-usb-uhci` | 45 of 45 |
| `--part 5`, sticks read, written and compared, a BIOS disk served | MS-DOS 6.22 `piix3-usb-uhci` | 52 of 52 |
| `--part 5 --scenario unplug` | MS-DOS 6.22 `usb-ehci` | 21 of 22: the read's unplug came after the copy had ended, as with the build before the section 4.11 change (21 of 22 on the same machine) |
| `readrun.py --scenario unplugw --variant other --gone-commands 1` | MS-DOS 6.22 `piix3-usb-uhci` | 15 of 15 |
| `--scenario brk`, Ctrl+Pause | MS-DOS 6.22 `piix3-usb-uhci` | 9 of 9 |
| `--scenario win`, Windows 2.03's pointer with the mouse at boot | `piix3-usb-uhci` | 13 of 13 |
| `--scenario ps2 --ctmouse`, a PS/2 mouse beside | MS-DOS 6.22 `piix3-usb-uhci` | 47 of 47 |
| `--scenario wheel` | MS-DOS 6.22 `piix3-usb-uhci` | 39 of 39 |

## What the readings show

- **A click between two INT 33h calls is now counted** by functions 05h and 06h, with a mouse and with a tablet; the build before the fixes counted neither the press nor the release.
- **On a 486 the keyboard and the mouse work on the fixed build;** with the build before the pointing device calls a mouse byte nobody read stopped the keyboard there.
- **Nothing of the earlier readings changed.**

## What was not read

- Defects 2, 3 and 4 provoked: an interrupt inside the drain, a full queue with the fixed build, a packet kept for want of room and sent by the timer.
- A real 386 or 486, where `RDTSC` is an invalid opcode.
- A DOS mouse driver loaded before the driver (whose packets still go through the keyboard controller), with the fixed build on a 486.

## Evidence kept

Each run's screens, port `E9h` log, QEMU command line and `result.json` were kept outside the repository with the guests.
