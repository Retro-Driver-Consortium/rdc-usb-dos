# The DOS host's tablet, and WINUSB 1.2's beside it, read in QEMU

What RDCUDOS.SYS and RDCUCORE.BIN do with QEMU's `usb-tablet` after design record 0003, section 6.1 (roadmap task 2.4, question 71): its position as the position of the driver's own INT 33h provider, its motion as relative motion for a DOS mouse driver with motion down as down, its wheel as cursor keys; and, read first, what WINUSB 1.2 itself does with the same tablet, since the two behaviours the earlier reading found (`dos-host-hid-reread.md`) were said to be WINUSB's lines and WINUSB had not been read. **Every reading here is an emulator reading, in QEMU, each configuration read once** unless a count says otherwise; none was taken on a machine. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `e47053a` (record 0003's section 6.1 at `9bfa195`, before the code): `RDCUDOS.SYS` 21,872 bytes, SHA-256 `1c9fd8d2b5008c99a48a12eac2e2abe65e101152e427f494a772a183c4bad54f`, its resident part 9,295 bytes (9,195 before); `RDCUCORE.BIN` 119,376 bytes, `56d82f8e790c83d640bba007d5894617d378fe168b7e8bf8d0f38de80d9bca53` (119,344 before) |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| Build and checks | `scripts\build.ps1 -Target src`: no warning. `scripts/arrival/dosranges.py check`: 0 failures (108 edits, three of them section 6.1's); `scripts/arrival/arrival.py check`: 73 files, 0 differences; both self-tests 0 failures |
| WINUSB 1.2 | `candidate/winusb` built by `scripts\build.ps1` with `WINUSB_SRC` naming a clone at `931b07fed072d1234be0c9c70c0760d43a746722`, all 21 targets, as the baseline's (`winusb-1.2-baseline.md`): `WINUSB.SYS` 21,776 bytes, SHA-256 `36fa0dfeaf31adc934c3c49af98c84fc199029fd2f0c396104be73b8e8557933`, the baseline's; `WINUCORE.BIN` 226,702 bytes, `bfaedef39d6d707d8ba0f64cf12d8d44e701887b87a9088f6b465fd4d77b170a` (the baseline's build of the same sources has another hash; the difference was not looked into) |
| The test script | `tests/dos-host/hostrun.py --part 7`: the readings of WINUSB at `9bfa195` with the working copy's changes that `e47053a` then brought (the first three with the tablet moved by 200 and 120 steps, as the earlier record's); this driver's readings with CuteMouse and the mouse's two at `e47053a`; this driver's readings with its provider, and one more of the mouse, with the limits' reading that the commit of this record adds (`MREAD L`) |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`, three runs at a time beside other QEMUs on a loaded host; the baseline's installed disks of MS-DOS 6.22 and FreeDOS 1.4, each copied before use, the XMS driver alone ("raw"). A `usb-kbd` on one root port and the pointer on the next (`piix3-usb-uhci` ports 1 and 2; `qemu-xhci` with `p2=6,p3=4`, QEMU ports 2 and 3); QEMU's trace of the keyboard controller's ports kept. CuteMouse is 2.1 beta 4 (`CTMOUSE.EXE`, SHA-256 `822cf550c9e19a22785722d2306aa08ede10ff20bfe931d5a81a15f77c5f363e`, a third-party program, copied into the run's guest and not kept here); with it the pointer is plugged in after the prompt (`--late`), for the limit of question 70.

## What each run did

As the mouse's record describes part 7 (`dos-host-usb-mouse.md`): `MREAD R` (INT 33h reset, then position, buttons and counters), the pointer moved right and down and read, moved back and read, the left and the right button held and read, a notch of the wheel away from the user with the trace searched for the Up key's code written with command `D2h`, the pointer unplugged, plugged again and moved; every command typed on the USB keyboard. For a tablet the script sends absolute positions through QMP (`input-send-event`, QEMU's 0 to 32,767 on each axis): from 16,000 on both axes to 18,000 and 17,200 and back, 2,000 and 1,200 steps (200 and 120 in the earlier record and in the first three readings of WINUSB below). With a tablet and the provider it also checks the position against the tablet's own scaled to 0 to 639 and 0 to 199 (to one step), the counters against the change of position, puts the tablet at its top left and bottom right corners, then has `MREAD L` set the limits 100 to 299 and 50 to 149 (functions `07h` and `08h`) and reads the middle (16,384 on both axes) and both corners again, and resets.

With `--winusb` the script loads WINUSB's `WINUSB.SYS` and `WINUCORE.BIN` in place of this repository's driver and reads only what `MREAD` prints and the trace (WINUSB writes no log to port `E9h`): the motion both ways, the left button, the wheel notch; a pointer plugged in after the prompt is waited for 10 s.

## WINUSB 1.2 itself

MS-DOS 6.22, `piix3-usb-uhci`. Positions and counters are decimal; the counters are function `0Bh`'s since the reading before.

| Pointer | Who answers INT 33h | The tablet moved by | Checks passed | Position: first, after right and down, after left and up | Counters after each motion | Left button held | Up strokes for a wheel notch | Bytes to the auxiliary port |
|---|---|---|---|---|---|---|---|---|
| `usb-tablet` | WINUSB's provider | 200, 120 | 7 of 12 | 320,100; 320,100; 320,100 | 0,0; 0,0 | 1 | 0 | 0 |
| `usb-tablet` | CuteMouse, plugged in after the prompt | 200, 120 | 9 of 13 | 320,96; 328,96; 320,96 | 9,-3; -9,3 | 1 | 3 | 15 |
| `usb-mouse` | CuteMouse, plugged in after the prompt | - | 13 of 13 | 320,96; 368,112; 320,96 | 50,24; -50,-24 | 1 | 3 | 57 |
| `usb-tablet` | WINUSB's provider | 2,000, 1,200 | 7 of 12 | 320,100; 320,100; 320,100 | 0,0; 0,0 | 1 | 0 | 0 |
| `usb-tablet` | CuteMouse, plugged in after the prompt | 2,000, 1,200 | 9 of 13 | 320,96; 504,40; 320,96 | 186,-111; -186,111 | 1 | 3 | 15 |
| `usb-mouse` | CuteMouse, plugged in after the prompt | - | 13 of 13 | 320,96; 368,112; 320,96 | 50,24; -50,-24 | 1 | 3 | 57 |
| `usb-mouse` | WINUSB's provider | - | 12 of 12 | 320,100; 360,124; 320,100 | 40,24; -40,-24 | 1 | 3 | 0 |

- **With WINUSB's own INT 33h provider a tablet moves nothing and its wheel does nothing;** its buttons arrive. The five failed checks of each reading are the four of motion and the wheel's. The baseline had read the motion on every controller with its own reader (`winusb-1.2-baseline.md`, finding 6).
- **With a DOS mouse driver WINUSB sends a tablet's motion down as motion up.** Moved right and down, the tablet took CuteMouse's position right and up (504,40 from 320,96), the vertical counter negative; moved back, left and down. The four failed checks of each reading are the motion's. In the same reading a `usb-mouse` moved right and down as right and down on both paths.

So both are the parent's behaviour as it runs, not only as its lines read, and nothing that arrived here changed either (record 0003, section 6.1, has the source).

## This driver, after section 6.1

| System | Controller | Who answers INT 33h | Checks passed | Position: first, after right and down, after left and up | Counters after each motion | The tablet's corners, limits 0 to 639 and 0 to 199 | Limits 100 to 299 and 50 to 149: the middle, the corners | Buttons: left held, right held, let go | Up strokes for a wheel notch | Pointer events, absolute; the shell's mouse flags | Bytes to the auxiliary port |
|---|---|---|---|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | the driver's provider | 57 of 57 | 320,100; 351,104; 312,97 | 31,4; -39,-7 | 0,0 and 639,199 | 200,100; 100,50 and 299,149 | 1, 2, 0 | 3 | 16, 16; 1000 | 0 |
| FreeDOS 1.4 | `piix3-usb-uhci` | the driver's provider | 57 of 57 | 320,100; 351,104; 312,97 | 31,4; -39,-7 | 0,0 and 639,199 | 200,100; 100,50 and 299,149 | 1, 2, 0 | 3 | 16, 16; 1000 | 0 |
| MS-DOS 6.22 | `qemu-xhci` | the driver's provider | 57 of 57 | 320,100; 351,104; 312,97 | 31,4; -39,-7 | 0,0 and 639,199 | 200,100; 100,50 and 299,149 | 1, 2, 0 | 3 | 16, 16; 1000 | 0 |
| FreeDOS 1.4 | `qemu-xhci` | the driver's provider | 57 of 57 | 320,100; 351,104; 312,97 | 31,4; -39,-7 | 0,0 and 639,199 | 200,100; 100,50 and 299,149 | 1, 2, 0 | 3 | 16, 16; 1000 | 0 |
| MS-DOS 6.22 | `piix3-usb-uhci` | CuteMouse, the tablet plugged in after the prompt | 40 of 40 | 320,96; 504,152; 320,96 | 186,111; -186,-111 | - | - | 1, 2, 0 | 3 | 10, 10; 0800 | 24 |
| FreeDOS 1.4 | `piix3-usb-uhci` | CuteMouse, the tablet plugged in after the prompt | 40 of 40 | 320,96; 504,152; 320,96 | 186,111; -186,-111 | - | - | 1, 2, 0 | 3 | 10, 10; 0800 | 24 |
| MS-DOS 6.22 | `qemu-xhci` | CuteMouse, the tablet plugged in after the prompt | 40 of 40 | 320,96; 504,152; 320,96 | 186,111; -186,-111 | - | - | 1, 2, 0 | 3 | 10, 10; 0800 | 24 |
| FreeDOS 1.4 | `qemu-xhci` | CuteMouse, the tablet plugged in after the prompt | 40 of 40 | 320,96; 504,152; 320,96 | 186,111; -186,-111 | - | - | 1, 2, 0 | 3 | 10, 10; 0800 | 24 |

8 readings, 388 of 388 checks passed. The four with the provider were read once before with the script of `e47053a`, without the limits' reading: 46 of 46 each, the same positions, counters and corners.

What the readings show:

- **The provider's position is the tablet's.** After the reset the position is the middle, 320,100, until the tablet reports; the tablet at 18,000 and 17,200 of 32,767 gave 351,104 (18,000 x 639 / 32,767 is 351.02, 17,200 x 199 / 32,767 is 104.46), at 16,000 on both 312,97 (312.0 and 97.17); its corners gave 0,0 and 639,199. With the limits a client set, 100 to 299 and 50 to 149, the middle and the corners were within them as the mapping gives them. The counters of function `0Bh` were the change of position each time (31,4 from the reset's middle, then -39,-7).
- **With CuteMouse both axes follow.** The tablet's 2,000 and 1,200 steps are 62 and 37 of the 1,024 the packets' path makes across; CuteMouse counted 186 and 111, three times as many, by its own speed rule (it made 50 of a mouse's 40 as well; not looked into), and moved its position right and down by 184 and 56, and back. On WINUSB the same motion gave 186 and -111.
- **The wheel:** three Up strokes for a notch on both paths; with the provider it gave none before (and gives none on WINUSB).
- **The buttons, the unplug and the plug** as before; after the plug the tablet's motion was seen again on both paths.
- No byte went to the auxiliary port with the provider; with CuteMouse 24 bytes, eight packets of three.

## A mouse on each path, read again

Section 6.1's lines are in the provider's path of every pointer (`m33_pull`) and beside the mouse's in `plat_mouse_abs`, so a `usb-mouse` was read on each path on the same build:

| System | Controller | Who answers INT 33h | Checks passed | Position: first, after right and down, after left and up | Counters after each motion | Buttons: left held, right held, let go | Up strokes for a wheel notch | Pointer events, absolute; the shell's mouse flags | Bytes to the auxiliary port |
|---|---|---|---|---|---|---|---|---|---|
| FreeDOS 1.4 | `qemu-xhci` | the driver's provider | 37 of 37 | 320,100; 360,124; 320,100 | 40,24; -40,-24 | 1, 2, 0 | 3 | 29, 0; 1000 | 0 |
| MS-DOS 6.22 | `piix3-usb-uhci` | CuteMouse, the mouse plugged in after the prompt | 40 of 40 | 320,96; 368,112; 320,96 | 50,24; -50,-24 | 1, 2, 0 | 3 | 29, 0; 0800 | 87 |
| MS-DOS 6.22 | `piix3-usb-uhci` | the driver's provider | 37 of 37 | 320,100; 360,124; 320,100 | 40,24; -40,-24 | 1, 2, 0 | 3 | 29, 0; 1000 | 0 |

The figures are those of the mouse's record (`dos-host-usb-mouse.md`) and of WINUSB's rows above.

## What was not read

- A machine; a BIOS other than SeaBIOS; a real tablet, a touch screen or a digitizer (QEMU's `usb-tablet` is the only absolute pointer read, a pointer with 5 buttons and a wheel in the HID core's words).
- A tablet on OHCI or EHCI; with a memory manager; behind a hub; present at boot with a DOS mouse driver (the limit of question 70, read with a mouse).
- A DOS mouse driver other than CuteMouse; a program that draws a pointer from the provider's position; a client that reads the wheel itself (function `11h`) with a tablet.
- A mouse and a tablet attached together; function `04h` (set position) followed by a tablet's report; limits with the maximum below the minimum; a tablet at an edge with a DOS mouse driver, where the driver's pointer and the tablet drift apart (section 6.1, "Limits").
- WINUSB 1.2 with a tablet on FreeDOS, on xHCI, or with its Windows mouse driver, the one reader of the position it has.
- A second reading of any row of this driver's tables.

## Where the run files are

Each run's screens, port `E9h` log, QEMU command line, keyboard controller trace, SeaBIOS log and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/hostrun.py`.
