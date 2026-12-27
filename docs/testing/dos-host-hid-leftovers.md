# The keyboard's and the mouse's readings left over, read in QEMU

What the records of the USB keyboard and the USB mouse left unread (roadmap tasks 2.2, 2.3 and 2.4): two USB keyboards at once, Print Screen, Pause without Ctrl, the wheel call of INT 33h, and a USB mouse and a tablet together. No code was changed for it. **Every reading here is an emulator reading, in QEMU, each configuration read once;** none was taken on a machine. No roadmap task is ticked by it. One finding is entered as an issue (`docs/issues/0001-int33-wheel-call-kept-after-reset.md`) and as the roadmap's question 72.

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `003d405`: `RDCUDOS.SYS` 21,872 bytes, SHA-256 `1c9fd8d2b5008c99a48a12eac2e2abe65e101152e427f494a772a183c4bad54f`; `RDCUCORE.BIN` 119,376 bytes, `56d82f8e790c83d640bba007d5894617d378fe168b7e8bf8d0f38de80d9bca53`, by `scripts\build.ps1 -Target src` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test script | `tests/dos-host/readrun.py`, scenarios `kbd2`, `wheel` and `both`; `tests/dos-host/kbtest.asm` (`KBT.COM`), added with this record; `tests/dos-host/m33read.asm` (`MREAD.COM`) with its new `W` |

QEMU 11.1.0 and its SeaBIOS, the machine and the guests as `dos-host-ps2-beside-usb.md` has them: `-machine pc,usb=off -cpu pentium -m 32`, MS-DOS 6.22 and FreeDOS 1.4 with the XMS driver alone, three runs at a time on a loaded host. Each keyboard is addressed by itself, through a display of its own, and each pointer through the monitor's `mouse_set`, as that record describes. CuteMouse is 2.1 beta 4, as there.

## Two USB keyboards at once (task 2.2)

Two `usb-kbd` on the controller's first two ports and the machine's PS/2 keyboard, three keyboards each addressed by itself. In each run: a line on each keyboard; one line typed a letter in turn on the two USB keyboards; Shift held on the first while letters are typed on the second; Caps Lock pressed on the first and a line typed on the second, pressed again on the second and a line typed on the first; Num Lock pressed on the second then on the first, Scroll Lock on the first then on the second; a key held on the first for 2.5 s, another typed on the second after 1.5 s; Print Screen and Pause (below).

| System | Controller | Checks passed | Key events logged of those typed: first, second, PS/2, and three more lines | The line typed in turns | Shift on one, letters on the other | The lights' reports, each keyboard (num 1, caps 2, scroll 4) | A key held on the first, a key typed on the second |
|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 42 of 42 | 26 of 26, 26 of 26, 0 of 26, 20 of 20, 20 of 20, 30 of 30 | whole, every event logged | capitals | 0, 2, 0, 1, 0, 4, 0 on both | 32 repeats, then the other key |
| MS-DOS 6.22 | `pci-ohci` | 42 of 42 | the same | the same | capitals | the same | the same |
| MS-DOS 6.22 | `usb-ehci` (both at high speed) | 42 of 42 | the same | the same | capitals | the same | the same |
| MS-DOS 6.22 | `qemu-xhci` | 42 of 42 | the same | the same | capitals | the same | the same |
| FreeDOS 1.4 | `piix3-usb-uhci` | 42 of 42 | the same | the same | capitals | the same | the same |
| FreeDOS 1.4 | `qemu-xhci` | 42 of 42 | the same | the same | capitals | the same | the same |

6 readings, 252 of 252 checks passed.

- **Two USB keyboards are one keyboard to DOS.** A line typed a letter in turn on the two arrived whole; Shift held on one made capitals of letters typed on the other (the body counts a modifier across keyboards, `rdcukey.c`).
- **The lock keys and the lights are shared.** Caps Lock pressed on one keyboard changed what the other typed, and each change of the BIOS's lock state reached both keyboards as the same output report, in the same order: the seven states the image gave the core (the first, then Caps, Num and Scroll Lock each set and cleared, the two presses of each on different keyboards) were the seven reports of each keyboard.
- **A key held on one keyboard repeats while the other types:** the held key's repeats were on the prompt's line (32 in the 1.5 s before the other key), then the key typed on the other keyboard, and no repeat after it though the first key was held a second longer: a held key's repeats stop at the next key, as a PC keyboard's do.

## Print Screen (task 2.2)

`KBT P 5` takes INT 05h for five seconds and counts its calls; the key is pressed once meanwhile. The PS/2 keyboard is the measure.

| Key | Keyboard | INT 05h calls | Bytes written as from the keyboard (`D2h`) |
|---|---|---|---|
| Print Screen | the PS/2 keyboard | 1 | its own |
| Print Screen | the first USB keyboard | 1 | `E0 2A E0 37`, at the release `E0 B7 E0 AA` |
| Print Screen | the second USB keyboard | 1 | the same |
| Shift+Print Screen | the PS/2 keyboard | 1 | its own |
| Shift+Print Screen | the first USB keyboard | 1 | `2A`, `E0 2A E0 37`, `E0 B7 E0 AA`, `AA` |

The same in all six readings. A USB keyboard's Print Screen calls the BIOS's print screen interrupt once, as the PS/2 keyboard's does. With Shift held the driver still sends the plain sequence with its `E0 2A` (WINUSB's `emit`, kept), where an enhanced keyboard with Shift held sends `E0 37` alone; the BIOS called INT 05h once either way. What INT 05h then prints was not read (the reader takes the vector); Ctrl+Print Screen and Alt+Print Screen were not read (question 64 has Alt+Print Screen).

## Pause without Ctrl (task 2.2)

`KBT B 9` and `KBT D 9` print a growing number a line for nine seconds, through the video BIOS and through DOS; Pause is pressed after two seconds and a key a little later.

| Keyboard | Output | Bytes written as from the keyboard | The output stopped | The program went on and ended |
|---|---|---|---|---|
| the PS/2 keyboard (the measure) | through the video BIOS; through DOS | its own | no; no | yes |
| the first USB keyboard | through the video BIOS; through DOS | `E1 1D 45 E1 9D C5`, nothing at the release | no; no | yes |
| the second USB keyboard | through the video BIOS; through DOS | the same | no; no | yes |

The same in all six readings. **SeaBIOS does not stop at Pause:** the PS/2 keyboard's own Pause key did not stop the output either, so what a BIOS's wait at Pause does with a USB keyboard's next key (which has to arrive through the driver's poll while the BIOS waits inside its keyboard interrupt) could not be read here. What was read is that the USB keyboards send Pause's sequence, whole and once, with nothing at the release, as record 0003 has it, and that nothing was disturbed. The wait itself is for a machine.

## The wheel call of INT 33h (task 2.3)

A `usb-kbd` and a `usb-mouse`. `MREAD W` calls function `11h` (the wheel call of CuteMouse's interface) and prints AX and CX; `MREAD` prints function `03h`'s BX, whose high byte is the wheel's count for a client that made the call.

**With the driver's own provider** (MS-DOS 6.22 on `piix3-usb-uhci`, FreeDOS 1.4 on `qemu-xhci`; 30 of 30 checks each):

| Step | Read |
|---|---|
| Before the call, a notch away from the user | three Up strokes through the keyboard controller; BH of function `03h` 0 |
| Function `11h` | AX `574Dh`, CX `0001h` (a wheel) |
| Two notches away from the user | BH 2; read again, 0 |
| A notch towards the user | BH -1 (`FFh`) |
| Cursor keys made of the three notches | none |
| Function `00h` (reset), then a notch | **no cursor key** |
| The middle button held | bit 2 of BL, though the reset answers two buttons |

- **The provider has the wheel call, and it works:** the answer WINUSB's lines give, the count in BH with its sign, cleared by the reading, and no cursor keys while a client reads the wheel itself.
- **A reset does not give the wheel back to the cursor keys.** After one program has made the wheel call, the wheel makes no cursor keys for any later program until the machine restarts: function `00h` leaves the provider's wheel mode and the image's wheel word as they are (`rdcudos.asm`, `.reset` and `.wheel`, WINUSB's lines 1327-1341 and 1405-1413 as they arrived). A program that does not know the wheel then gets nothing from it. Entered as issue 0001 and question 72.

**With CuteMouse** (the mouse plugged in after the prompt; MS-DOS 6.22 on `qemu-xhci`, FreeDOS 1.4 on `piix3-usb-uhci`): 17 of 17 checks each. CuteMouse has the call and answers it AX `574Dh`, CX `0000h`: no wheel. It found a PS/2 mouse without one, since the packets the driver writes for a DOS mouse driver are of three bytes (the four-byte packet with the wheel is only for a client that sets `CBF_WHEEL4`, which in WINUSB is its Windows mouse driver; record 0003, section 6). So with a DOS mouse driver the wheel stays the cursor keys': a notch was three Up strokes before the call and after it, and BH stayed 0. The middle button held was not seen through CuteMouse (BL 0), which reports two buttons for this mouse; the packets carry it (bit 2 of their first byte, `ps2_flush`).

## A USB mouse and a tablet together (tasks 2.3 and 2.4)

A `usb-kbd`, a `usb-mouse` and QEMU's `usb-tablet` on one controller (on `piix3-usb-uhci`, which has two root ports, the two pointers behind a `usb-hub`). The mouse is moved by 8 events of 5 and 3; the tablet is put at positions of QEMU's 0 to 32,767.

**With the driver's own provider** (limits 0 to 639 and 0 to 199 after the reset):

| System | Controller | Checks passed | Position: after the reset; the mouse moved; the tablet at 8,000; the mouse moved; the tablet at 24,000 | Buttons: the mouse's left held, let go, the tablet's right held, let go | The mouse's left held while the tablet moves to 12,000; then let go | A wheel notch on the mouse; on the tablet |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci`, behind a hub | 42 of 42 | 320,100; 360,124; 156,49; 196,73; 468,146 | 1, 0, 2, 0 | 1 at 234,73; 0 | three Up strokes; three Up strokes |
| FreeDOS 1.4 | `qemu-xhci` | 42 of 42 | the same | 1, 0, 2, 0 | the same | the same |

- **The two move one pointer.** The tablet's position becomes the pointer's (8,000 of 32,767 is 156 of 639 and 49 of 199; 24,000 is 468 and 146), and the mouse then moves it from there by its own motion (40 and 24), until the tablet reports again.
- **The buttons of both are one set.** Each pointer's button was read while held and gone when let go, and the mouse's button stayed down while the tablet moved the pointer: a drag begun on one can be moved by the other.
- **The wheel of each makes cursor keys.**

**With CuteMouse** (both pointers plugged in after the prompt):

| System | Controller | Checks passed | Position: after the reset; the tablet moved a little; the mouse moved; the tablet at 8,000; the mouse moved; the tablet at 24,000 | Buttons, as above | A wheel notch on the mouse; on the tablet |
|---|---|---|---|---|---|
| MS-DOS 6.22 | `qemu-xhci` | 43 of 43 | 320,96; 352,112; 400,128; 0,0; 48,8; 632,192 | 1, 0, 2, 0; 1 then 0 | three Up strokes; three Up strokes |
| FreeDOS 1.4 | `piix3-usb-uhci`, behind a hub | 43 of 43 | the same | the same | the same |

Both pointers move CuteMouse's pointer, each in its own direction, the tablet's motion as relative motion (so a long move of the tablet runs the pointer to the screen's edge, where the two then differ, as record 0003, section 6.1, says of a relative path). The buttons and the wheels as with the provider.

## What was not read

- A machine; a BIOS other than SeaBIOS, and with it the BIOS's wait at Pause, the reading this record could not make.
- Three or more USB keyboards; two USB keyboards behind a hub; keyboards of different kinds (QEMU's is a boot keyboard); MS-DOS 6.22 with EMM386 and FreeDOS with JEMM386; OHCI and EHCI on FreeDOS; `nec-usb-xhci`.
- What the BIOS's INT 05h prints; Ctrl+Print Screen, Alt+Print Screen.
- The wheel call with a program that keeps running and reads the wheel while it scrolls (the reader is run once for each reading); the horizontal wheel; the fourth and fifth buttons (QEMU's `usb-mouse` has three buttons and a wheel); function `0Ch`'s handler, which the provider stores and never calls.
- A mouse and a tablet moved at the same moment; two mice; a mouse with a touch screen or a digitizer.

## The files

Each run's screens, port `E9h` log, QEMU command line, keyboard controller trace, packet captures, SeaBIOS log and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/readrun.py`.
