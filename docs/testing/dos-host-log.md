# The driver's log and its screen at loading: `/Q`, `/V`, `/D`, `/S` and `/COM1`, read in QEMU

Design record 0002, section 4.10 (roadmap task 1.8; the roadmap's question 79): WINUSB's five switches for the log, arrived by the range map, and three levels of what the driver prints while it loads. **Every reading here is an emulator reading, in QEMU, each configuration read once.** No roadmap task is ticked by it. The switches' names are WINUSB's, drafts; every line the driver prints is a draft.

## What was built

| Item | As read |
|---|---|
| This repository | The commit that brings the switches, on `dev` after `22ae84a`: `RDCUDOS.SYS` 22,752 bytes, SHA-256 `2642869247b26339169272892c7bc2d5da03ff9c176a02b31ae980356a19eb21` (22,576 before, 176 more, all in the part DOS discards after INIT), its resident part 9,707 bytes, unchanged; `RDCUCORE.BIN` 121,328 bytes, `db4630850d507f9018370be734594d7d2d4bdd526db2df5fbcdf47d5b8676942` (120,520 before, 808 more); by `scripts\build.ps1 -Target src`, no warning. The ranges check 0 failures (306 ranges, 138 edits), the arrival check 0 differences, the self-tests 0 failures |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test script | `tests/dos-host/readrun.py --scenario log` (new), one switch a run by `--switches`; `--no-xms` leaves the XMS driver out of `CONFIG.SYS`; `--unplug-read` unplugs the stick while a 6 MB file is read from it |

QEMU 11.1.0, its SeaBIOS, on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`; a `usb-kbd` present at boot, a `usb-storage` stick plugged in at the prompt; port `E9h` kept in a file (`-debugcon`), and an `isa-serial` device at COM1 kept in another. The screen is the text screen at the first prompt.

## The screen at loading

| Switch | MS-DOS 6.22, `piix3-usb-uhci` | FreeDOS 1.4, `qemu-xhci` |
|---|---|---|
| none | Four of the driver's lines: the banner; `RDCUDOS: UHCI at 00:04.0 (8086:7020), I/O c000, 2 ports, polled`; the keyboard's `RDCUDOS: USB device ...` line; `RDCUDOS: drives D: E:`. None of the first milestone's proof | the same four, with `xHCI at 00:04.0 (1b36:000d)` |
| `/V` | Twelve lines: the banner, then the proof (the XMS driver's version, the block, the counter, the switch used, the self-test passed, the XMS driver's view, the stacks and the calls' times, the segment and the resident size, 9707 bytes), then the controller, the device and the drives | the same twelve |
| `/Q` | None of the driver's lines | none |
| `/Q`, no XMS driver in `CONFIG.SYS` | One line: `RDCUDOS: XMS driver (HIMEM.SYS) not loaded`; no banner; DOS goes on | - |
| none, no XMS driver | The banner and the error | - |
| Checks | 16 of 16; 13 of 13; 13 of 13; 5 of 5; 4 of 4 | 14 of 14; 13 of 13; 13 of 13 |

In every one of these the log on port `E9h` holds the banner and all of the proof's lines (the shell's copy of what it prints): 61 to 66 lines in the runs that loaded, whatever the screen showed.

## The log

| Switch | Read on | As read | Checks |
|---|---|---|---|
| none | MS-DOS 6.22 `piix3-usb-uhci`; FreeDOS 1.4 `qemu-xhci` | `dos: setting RdcUsbDebugLevel = 2 (the core's default)`; the image's lines on port `E9h`, nothing on the serial port, none on the screen. The stick unplugged during the read (MS-DOS): DOS's critical error, and none of the storage core's debug lines in the log | 16 of 16; 14 of 14 |
| `/D` | MS-DOS 6.22 and FreeDOS 1.4, `piix3-usb-uhci`; FreeDOS 1.4 `qemu-xhci` (no unplug) | `dos: log: /D: the cores' debug lines are logged`; `dos: setting RdcUsbDebugLevel = 3 (this host's)`. The stick unplugged during the read: DOS's critical error, and `msc 1: reset recovery` three times in the log, a line of the storage core's debug level | 17 of 17; 17 of 17; 15 of 15 |
| `/COM1` | MS-DOS 6.22 `piix3-usb-uhci`; FreeDOS 1.4 `qemu-xhci` | The image's log in the serial port's file, 46 and 50 lines, among them `dos: log: /COM1: the log is on COM1, 115200 bits a second, 8N1`; on port `E9h` only the shell's 16 lines; the screen as with no switch; a line typed on the USB keyboard arrives | 11 of 11; 11 of 11 |
| `/S` | MS-DOS 6.22 `piix3-usb-uhci`; FreeDOS 1.4 `qemu-xhci` | `dos: log: /S: the log is on the text screen as well`; at the first prompt the screen holds the image's log lines (the driver's own lines have scrolled off); a line typed in this reading showed between the log's lines for its keys (`usbnt: dos: hid: key 28 down`); the current image makes one INFO-level attempt per load to write the DRAFT line `dos: hid: a key event arrived from a keyboard`; the log on port `E9h` as with no switch | 9 of 9; 9 of 9 |
| `/V /D /S` | MS-DOS 6.22 `qemu-xhci` | All three: level 3, the log on the screen | 10 of 10 |

## The earlier readings, with no switch, on this build

They read the log, which is as it was; the screen at loading is shorter.

| Reading | Configuration | Checks |
|---|---|---|
| `hostrun.py --part 6`, the USB keyboard | MS-DOS 6.22, `piix3-usb-uhci` | 36 of 36 |
| `--part 7`, the mouse with the driver's provider | FreeDOS 1.4, `qemu-xhci` | 37 of 37 |
| `--part 5`, storage, the main scenario | MS-DOS 6.22 with a VCPI server, `usb-ehci` | 52 of 52 |
| `readrun.py --scenario empty`, `/R:3` | FreeDOS 1.4, `qemu-xhci` | 17 of 17 |
| `--scenario above4g`: the line about the controller left alone is on the screen with no switch, with `no USB controller started` and `not installed` | MS-DOS 6.22, `qemu-xhci` | 12 of 12 |

## What the readings show

- **Three levels on the screen:** errors only with `/Q`; the banner, the controllers and devices found and the drives without a switch; the first milestone's proof as well with `/V`. An error shows with `/Q`.
- **The log is whole whatever the screen shows:** every line the shell prints is copied to port `E9h` before the screen's test.
- **`/D` reaches rdc-usb-core's level,** and the lines of that level come where something fails: the storage core's `reset recovery` for the commands cut by an unplug is in the log with `/D` and not without. The cores have eight lines at that level between them (rdc-usb-core's EHCI and interim xHCI cores one each, the storage core five, the HID core one), each for something that failed or was refused; the host's own lines are all of one level (question 79).
- **`/COM1` moves the image's log to the serial port;** the shell's own lines stay on port `E9h`, as the record has it.
- **`/S` writes the log on the screen as it happens,** between whatever DOS prints.

## What was not read

- A machine: a real serial port and its cable, a machine without one (the wait of each byte), a monochrome screen (mode 7), a screen of more than 25 rows.
- `/Q` with a controller above 4 GB, whose line `/Q` hides (the record's limit): the scenario for such a controller writes its own `CONFIG.SYS`.
- `/S` under Windows or in a graphics mode; the log's lines over a full-screen program.
- The switches loaded high and under a VCPI server; `/COM1` with `/S`.
- WINUSB 1.2 itself with the same switches.

## The files

Each run's screens, port `E9h` log, serial port file, QEMU command line and `result.json` were kept outside the repository with the guests.
