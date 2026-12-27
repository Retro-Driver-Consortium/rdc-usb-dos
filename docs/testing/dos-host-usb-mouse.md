# The DOS host's USB mouse, read in QEMU

What RDCUDOS.SYS and RDCUCORE.BIN of design record 0003, section 6, do with a USB mouse on MS-DOS 6.22 and FreeDOS 1.4: rdc-usb-class-drivers' HID core attaches QEMU's `usb-mouse`, and its motion and buttons reach a DOS program through INT 33h, either from the driver's own provider (WINUSB's) or, with a DOS mouse driver loaded, as PS/2 packets through the keyboard controller. Every reading here is an emulator reading, each configuration read once; nothing was read on a machine. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-hid` at `8b2c4a4` (record 0003's section 6 at `234e4c2`, before the code): `RDCUDOS.SYS` 21,776 bytes, SHA-256 `7186c810f8ea85519f3a087ac6072bdcc84146c427d1ec4f05ffaae0a2dbb8a5`, its resident part 9,195 bytes (8,395 before the mouse); `RDCUCORE.BIN` 119,088 bytes, `db44b5f0785e2245fade4239456e85b8c709a60830f6985f7b7574b5be2bf19a` (117,668 before); the test build's image, used on OHCI, 119,124 bytes, `9875f3522788c71b173382d552c3442d40327e72cc6f6cd0e18ba4232166d20c` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `3daf9d1ba44433c23dd98f124872a3025c5aeb5d` and `3aaa20805f0b243dbcd5dec085913f00b4aa4e64`, compiled unmodified from the sibling checkouts; the HID core's two files with `-j` (plain `char` signed; below) |
| Build and checks | `scripts\build.ps1 -Target src`: no warning. `scripts/arrival/dosranges.py check`: 6 source files, 266 ranges, 105 edits, 0 failures; `scripts/arrival/arrival.py check`: 73 files, 0 differences |

## The emulator, the guests and the reader

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`, two runs at a time beside other QEMU processes on a busy host. The guests are the baseline's installed disks, each copied before use, with the XMS driver alone ("raw"). On each controller (`piix3-usb-uhci`, `pci-ohci`, `usb-ehci` alone, `qemu-xhci`) a `usb-kbd` on one root port and a `usb-mouse` on the next; QEMU's trace of the keyboard controller's ports was kept in every run.

`MREAD.COM` is assembled by the script from `tests/dos-host/m33read.asm`: `MREAD R` calls INT 33h function `00h` and prints AX and BX; every call prints the buttons and position of function `03h` and the motion counters of function `0Bh`. Every command is typed on the USB keyboard through QMP, and the image's count of key events is checked for each as in the keyboard's readings. The DOS mouse driver is CuteMouse 2.1 beta 4 (`CTMOUSE.EXE` of the FreeDOS 1.4 guest, a third-party program, copied into the run's guest and not kept here), which uses the BIOS's pointing device calls.

## What each run did

`tests/dos-host/hostrun.py --part 7`: the log (banner, the HID core's lines for the keyboard and the pointer); with `--ctmouse`, CuteMouse loaded; `MREAD R` (the reset's answer, the first position); QMP motion of 8 steps of +5, +3 and `MREAD`; 8 steps of -5, -3 and `MREAD`; the left button held and `MREAD`, the right button held and `MREAD`, both let go and `MREAD`; one notch of the wheel away from the user, and the trace searched for the Up key's code (`E0 48`) written with command `D2h`; the pointer unplugged and a new one plugged in at its port, `MREAD`, motion, `MREAD`; the image's figures (pointer events, the shell's flags: `0800h` the BIOS's pointing device enabled, `1000h` the provider reset) and the trace's count of bytes written with command `D3h`.

## The readings

| System | Controller | Pointer | Who answers INT 33h | Checks passed | Position: first, after right and down, after left and up | Counters after each motion | Buttons: left held, right held, let go | Up strokes for a wheel notch | The shell's mouse flags | Bytes to the auxiliary port |
|---|---|---|---|---|---|---|---|---|---|---|
| FreeDOS 1.4 | `piix3-usb-uhci` | `usb-mouse` | the driver's provider | 37 of 37 | 320,100; 360,124; 320,100 | 40,24; -40,-24 | 1, 2, 0 | 3 | 1000 | 0 |
| FreeDOS 1.4 | `piix3-usb-uhci` | `usb-mouse` | CuteMouse, the mouse plugged in after the prompt | 40 of 40 | 320,96; 368,112; 320,96 | 50,24; -50,-24 | 1, 2, 0 | 3 | 0800 | 87 |
| MS-DOS 6.22 | `pci-ohci` | `usb-mouse` | the driver's provider | 37 of 37 | 320,100; 360,124; 320,100 | 40,24; -40,-24 | 1, 2, 0 | 3 | 1000 | 0 |
| MS-DOS 6.22 | `piix3-usb-uhci` | `usb-mouse` | CuteMouse, the mouse plugged in after the prompt | 40 of 40 | 320,96; 368,112; 320,96 | 50,24; -50,-24 | 1, 2, 0 | 3 | 0800 | 87 |
| FreeDOS 1.4 | `qemu-xhci` | `usb-mouse` | the driver's provider | 37 of 37 | 320,100; 360,124; 320,100 | 40,24; -40,-24 | 1, 2, 0 | 3 | 1000 | 0 |
| MS-DOS 6.22 | `usb-ehci` | `usb-mouse` | CuteMouse, the mouse plugged in after the prompt | 40 of 40 | 320,96; 368,112; 320,96 | 50,24; -50,-24 | 1, 2, 0 | 3 | 0800 | 87 |

6 readings, 231 of 231 checks passed. Positions and counters are decimal. In each: the reset answered FFFFh with two buttons; motion of 8 steps of +5, +3 moved the position right and down and the counters by the same sign, 8 steps of -5, -3 moved it back; the left button gave 1, the right 2, both let go 0; a notch of the wheel gave three Up key strokes through the keyboard's queue; a pointer plugged in after an unplug was attached and moved the position; and every command was typed on the USB keyboard, with the image's count of key events equal to the keys sent. The driver's provider counts one position step a count (40 and 24 for the 40 and 24 sent); CuteMouse scales them itself (48 and 16, its counters 50 and 24).

## What was found

- **Plain `char`.** In the first readings the provider's position went right and down for motion left and up: the counters gave 2,008 and 2,024 for eight steps of -5 and -3 (each -5 read as 251). Open Watcom's plain `char` is unsigned and the HID core reads motion through it; the build now compiles the core's two files with `-j` (record 0003, section 6, question K8), and every reading above is of that build.
- **A USB mouse SeaBIOS found at boot.** With the mouse present at boot and CuteMouse loaded, the shell's flags showed the BIOS's pointing device enabled, the packets were written with `D3h` and each byte read once, and CuteMouse's position never moved: one reading, FreeDOS 1.4 on UHCI, of the build before `-j`, 33 of 40 checks, its run files not kept. SeaBIOS's log has "USB mouse initialized": it serves its pointing device calls from its own USB driver, which the take-over ends, and gives nothing from the auxiliary port to the DOS driver. With the mouse plugged in after the prompt (SeaBIOS found none), CuteMouse got the packets, in every such row. Record 0003, section 6, question K9.

## After the HID core's change

rdc-usb-class-drivers' commit `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba` makes the HID core independent of plain `char`'s signedness (question K8, the roadmap's question 69). With `src/dos/class.commit` on that commit and `-j` taken out of the build of the core's two files (rdc-usb-core still at `3daf9d1ba44433c23dd98f124872a3025c5aeb5d`), `scripts\build.ps1 -Target src` gave no warning and the same three files, byte for byte, as the build above: `RDCUDOS.SYS` `7186c810...`, `RDCUCORE.BIN` `db44b5f0...`, the test build's image `9875f352...`.

Read once on that build, an emulator reading, the same QEMU and guest as above: FreeDOS 1.4, `piix3-usb-uhci`, `usb-mouse`, the driver's provider, `hostrun.py --part 7`: 37 of 37 checks. Position 320,100 first, 360,124 after motion right and down, 320,100 after motion left and up; counters 40,24 and then -40,-24; buttons 1, 2, 0; three Up strokes for a wheel notch; flags 1000; no byte to the auxiliary port. Motion left and up is negative without `-j`. No other configuration was read again for this.

## What was not read

- QEMU's `usb-tablet` (WINUSB's path for an absolute pointer, which arrived): its reading was queued and not made, the host being too slow. Each controller was read with one system and one of the two paths only: the provider on UHCI (FreeDOS), OHCI (MS-DOS) and xHCI (FreeDOS); CuteMouse on UHCI (both systems) and EHCI (MS-DOS); the other combinations were not read. The tablet was read since, on a later build: `docs/testing/dos-host-hid-reread.md`.
- The reading with the mouse present at boot and CuteMouse, again with the final build. Read since, on both systems: the same record.
- A machine; a BIOS other than SeaBIOS, and what such a BIOS does with a DOS mouse driver after the take-over.
- A DOS mouse driver other than CuteMouse; a driver that reads the PS/2 mouse's port itself.
- The wheel through INT 33h function `11h`, the fourth and fifth button, the horizontal wheel, the event handler of function `0Ch`.
- A mouse behind a hub, two mice, a mouse on a companion controller; EMM386 and JEMM386; loaded high; Windows 1 to 3.
- Fast or long motion (the mailbox's limits, the queue under a stream of packets), and the provider's loss between its read and its clearing of the mailbox.
- xHCI with EMM386 on MS-DOS 6.22 (left out, as in the keyboard's readings).

## Where the run files are

Each run's screens, port `E9h` log, QEMU command line, keyboard controller trace, SeaBIOS log and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/hostrun.py --part 7`.
