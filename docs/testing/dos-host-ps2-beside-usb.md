# A PS/2 keyboard and mouse beside USB ones, read in QEMU

What the PS/2 keyboard and the PS/2 mouse of the machine's keyboard controller do while `RDCUDOS.SYS` serves a USB keyboard and a USB mouse through the same controller (roadmap task 2.8; D4: the PS/2 pair is left working, not driven). No code was changed for it. **Every reading here is an emulator reading, in QEMU, each configuration read once;** none was taken on a machine. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `003d405`: `RDCUDOS.SYS` 21,872 bytes, SHA-256 `1c9fd8d2b5008c99a48a12eac2e2abe65e101152e427f494a772a183c4bad54f`; `RDCUCORE.BIN` 119,376 bytes, `56d82f8e790c83d640bba007d5894617d378fe168b7e8bf8d0f38de80d9bca53`, by `scripts\build.ps1 -Target src` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test script | `tests/dos-host/readrun.py --scenario ps2`, added with this record, with `tests/dos-host/m33read.asm` (`MREAD.COM`) |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`, three runs at a time beside other QEMUs on a loaded host; the baseline's installed disks of MS-DOS 6.22 and FreeDOS 1.4, each copied before use, the XMS driver alone. The machine's keyboard controller carries QEMU's PS/2 keyboard and PS/2 mouse; a `usb-kbd` is on the controller's first port from boot, and a `usb-mouse` is plugged into the next port after the prompt (a USB mouse SeaBIOS finds at boot keeps a DOS mouse driver from getting anything, the roadmap's question 70). CuteMouse is 2.1 beta 4 (`CTMOUSE.EXE`, SHA-256 `822cf550c9e19a22785722d2306aa08ede10ff20bfe931d5a81a15f77c5f363e`, a third-party program, copied into the run's guest and not kept here).

## How each keyboard and each mouse was addressed

QEMU gives every key event to one keyboard. The script gives the USB keyboard a display of its own (a `secondary-vga`, the keyboard's `display` property): QMP's `input-send-event` with that display's name reaches the USB keyboard alone, and an event with no display reaches the PS/2 keyboard. So each key of the reading is sent to one keyboard, by name. For every line typed in this reading the script counted the image's `dos: hid: key` lines: one per event from the USB keyboard and none from the PS/2 keyboard. The current image replaces those lines with `dos: hid: a key event arrived from a keyboard` once per image load.

Relative motion and buttons go to the pointer QEMU's monitor has selected (`mouse_set`): the script selects `QEMU PS/2 Mouse` or `QEMU HID Mouse` before each motion and checks the selection. QEMU's trace of the keyboard controller's ports (`pckbd_kbd_write_command`, `pckbd_kbd_write_data`) shows each byte the driver writes with command `D3h` (as from the auxiliary device): a USB mouse's packets are there, a PS/2 mouse's own bytes are not.

## What each run did

1. A line typed on the PS/2 keyboard, a line on the USB keyboard, a path on each again.
2. Shift held on the PS/2 keyboard while four small letters are typed on the USB keyboard, and the other way round: capitals expected, since both keyboards' keys reach the BIOS's one keyboard state.
3. Caps Lock pressed on the PS/2 keyboard, a line typed on the USB keyboard (capitals expected); Caps Lock pressed on the USB keyboard, a line typed on the PS/2 keyboard (small letters expected). The USB keyboard's light read from its output reports in QEMU's packet capture; the PS/2 keyboard's from the trace (the keyboard's command `EDh` and its data byte).
4. With `--ctmouse`: CuteMouse loaded, `MREAD R`, the PS/2 mouse moved right and down (8 events of 5 and 3) and read; the USB mouse plugged in, selected, moved and read; the PS/2 mouse selected again, moved back and read; the PS/2 mouse's left button and the USB mouse's right button held and read. Without it: the same motions with the driver's own INT 33h provider answering.
5. Both USB devices unplugged; a line typed on the PS/2 keyboard and, with CuteMouse, the PS/2 mouse moved once more.

## With a DOS mouse driver (CuteMouse)

| System | Controller | Checks passed | Lines typed: key events logged of those typed, PS/2 keyboard; USB keyboard | Position (INT 33h `03h`): first; PS/2 mouse right and down; USB mouse right and down; PS/2 mouse left and up | Buttons: PS/2 left held, USB right held, let go | `D3h` bytes while the PS/2 mouse moved; while the USB mouse moved |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 47 of 47 | 0 of 30, 0 of 50, 0 of 20, 0 of 30; 30 of 30, 52 of 52, 20 of 20 | 320,96; 368,112; 416,120; 368,112 | 1, 2, 0 | none; some |
| MS-DOS 6.22 | `pci-ohci` | 47 of 47 | the same | the same | 1, 2, 0 | none; some |
| MS-DOS 6.22 | `usb-ehci` (the keyboard and the mouse at high speed) | 47 of 47 | the same | the same | 1, 2, 0 | none; some |
| MS-DOS 6.22 | `qemu-xhci` | 47 of 47 | the same | the same | 1, 2, 0 | none; some |
| FreeDOS 1.4 | `piix3-usb-uhci` | 47 of 47 | the same | the same | 1, 2, 0 | none; some |
| FreeDOS 1.4 | `qemu-xhci` | 47 of 47 | the same | the same | 1, 2, 0 | none; some |

6 readings, 282 of 282 checks passed. In each:

- **Both keyboards type, in turn and together.** Every line typed on the PS/2 keyboard reached DOS with no key event of a USB keyboard logged; every line typed on the USB keyboard reached DOS with each of its key events logged. Shift held on one keyboard made capitals of letters typed on the other, both ways. Caps Lock pressed on the PS/2 keyboard made capitals of a line typed on the USB keyboard, and pressed again on the USB keyboard gave small letters from the PS/2 keyboard.
- **The USB keyboard's Caps Lock light followed both keyboards' Caps Lock keys:** its output reports were 0, 2, 0 (num 1, caps 2, scroll 4), the 2 after the PS/2 keyboard's key.
- **The PS/2 mouse moves the DOS mouse driver's pointer with the driver loaded,** before a USB mouse is plugged in, with one plugged in, and after it is unplugged; its bytes are its own (no `D3h` write while it moved). The USB mouse moved the same pointer by the same amount, its packets written with `D3h`. Each mouse's button was read while held.
- **After both USB devices were unplugged** the PS/2 keyboard typed and the PS/2 mouse moved.

## With the driver's own INT 33h provider (no DOS mouse driver)

| System | Controller | Checks passed | INT 33h reset before any USB mouse | The PS/2 mouse moved: position | The USB mouse plugged in and moved: position | The PS/2 mouse moved again |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 32 of 32 | AX `FFFFh`, BX 2 | 320,100, unchanged | 360,124 | 360,124, unchanged |
| FreeDOS 1.4 | `qemu-xhci` | 32 of 32 | AX `FFFFh`, BX 2 | 320,100, unchanged | 360,124 | 360,124, unchanged |

The keyboards' checks are the ones above and passed alike. The mice:

- **The driver's provider does not read a PS/2 mouse.** It keeps a position from USB pointers only, so a PS/2 mouse moves nothing in a program that reads INT 33h from it. This is as D4 has it (a PS/2 mouse is not driven here): a PS/2 mouse in DOS needs a DOS mouse driver, as without this driver, and that driver then gets the USB mouse's packets as well (above).
- **The provider answers a reset with "mouse installed" when no USB mouse is plugged in** (AX `FFFFh`, two buttons), as WINUSB's lines have it: the provider is there from loading, whatever is plugged in. A program that asks only whether a mouse is installed is told yes on a machine with no mouse at all. Kept; noted for the maintainers with the provider's other open points (record 0003, section 6).

## The PS/2 keyboard's lights

In none of the eight readings did the BIOS write the PS/2 keyboard's lights: no command `EDh` reached the keyboard, neither after its own Caps Lock key nor after the USB keyboard's. The measure without the driver (`--no-driver`, MS-DOS 6.22, `piix3-usb-uhci`, the same `usb-kbd` present at boot, Caps Lock pressed twice on the PS/2 keyboard and a line typed between: capitals) showed the same: no `EDh`. So on SeaBIOS, with a USB keyboard found at boot, the PS/2 keyboard's lights are not updated, with the driver or without it; the lock state itself is kept and both keyboards type by it. Whether a machine's BIOS lights a PS/2 keyboard beside a USB one is not read.

## What was not read

- A machine; a BIOS other than SeaBIOS; a notebook's PS/2 keyboard beside a BIOS with keyboard emulation in SMM (QEMU models none), which is where WINUSB's manual names trouble (`MANUAL.md` 963-966).
- A PS/2 mouse with a wheel or more than two buttons; a PS/2 mouse and a USB mouse moved at the same moment (each event of the reading went to one of them); a DOS mouse driver other than CuteMouse.
- MS-DOS 6.22 with EMM386 and FreeDOS with JEMM386; OHCI and EHCI on FreeDOS; `nec-usb-xhci`; the driver's provider on OHCI and EHCI.
- The PS/2 keyboard's own typematic and its Pause and Print Screen keys while the driver is loaded, beyond what `dos-host-hid-leftovers.md` reads of them as the measure for the USB keyboards.

## The files

Each run's screens, port `E9h` log, QEMU command line, keyboard controller trace, packet capture, SeaBIOS log and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/readrun.py`.
