# The DOS driver's switches from WINUSB's parser, read in QEMU

What `RDCUDOS.SYS` does with the switches that arrived with WINUSB's own lines for them (roadmap tasks 2.6, 2.7 and 3.7): the pointer speed, `/SPEED:n` (design record 0003, section 6.2); the switches that leave USB keyboards and mice, or the keyboard controller's path, alone, `/NOHID` and `/NOKBC` (its section 6.3); and the one that leaves storage alone, `/NOMSC` (record 0002, section 4.8). Each part was read on the build of the commit that brought its switch. **Every reading here is an emulator reading, in QEMU, each configuration read once;** none was taken on a machine. No roadmap task is ticked by it. The switches' names are WINUSB's and are drafts.

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`, three runs at a time on a loaded host; the baseline's installed disks of MS-DOS 6.22 and FreeDOS 1.4, each copied before use, the XMS driver alone. The script is `tests/dos-host/readrun.py`; each keyboard and pointer is addressed by itself, as `dos-host-ps2-beside-usb.md` describes. rdc-usb-core and rdc-usb-class-drivers at `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified. CuteMouse is 2.1 beta 4, as in that record, with the USB mouse plugged in after the prompt.

## The pointer speed, `/SPEED:n`

| Item | As read |
|---|---|
| This repository | The commit that brings the switch, on `dev` after `2127e6e` (section 6.2 of the record): `RDCUDOS.SYS` 22,064 bytes, SHA-256 `cbd85bfa9dd438342671574b5af39f974f96968ef742d5c120e91b65b2c6cf4f` (21,872 before; its resident part 9,295 bytes, unchanged: the switches are read by code that goes after loading); `RDCUCORE.BIN` 120,124 bytes, `20dfa7c389a9f0c6c2d022f94732be13767f12cd144a6b51236cdf523eae67d5` (119,904 before) |
| Build and checks | `scripts\build.ps1 -Target src`: no warning. `scripts/arrival/dosranges.py check`: 0 failures (7 source files, 273 ranges, 114 edits); `scripts/arrival/arrival.py check`: 73 files, 0 differences; the self-tests 0 failures |

`readrun.py --scenario speed`: a `usb-kbd` and a `usb-mouse`; `MREAD R`, then the mouse moved by 8 reports of 5 and 3 and read, then by 8 of -5 and -3 and read; the left button held; a notch of the wheel. With the driver's own INT 33h provider the motion counters of function `0Bh` are the driver's own arithmetic and must be exactly what WINUSB's rule makes of the 16 reports (each report times the percentage, divided by 100, the remainders carried); the script works that out for the percentage and compares.

| System | Controller | The switch | The image's line | Checks passed | Counters after the motion right and down; after left and up | Expected |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | none | none | 17 of 17 | 40, 24; -40, -24 | the motion itself |
| MS-DOS 6.22 | `piix3-usb-uhci` | `/SPEED:50` | `pointer speed 50 percent` | 17 of 17 | 20, 12; -20, -12 | the same |
| MS-DOS 6.22 | `piix3-usb-uhci` | `/SPEED:200` | `pointer speed 200 percent` | 17 of 17 | 80, 48; -80, -48 | the same |
| MS-DOS 6.22 | `piix3-usb-uhci` | `/SPEED:400` | `pointer speed 400 percent` | 17 of 17 | 160, 96; -160, -96 | the same |
| MS-DOS 6.22 | `piix3-usb-uhci` | `/speed:150` | `pointer speed 150 percent` | 17 of 17 | 60, 36; -60, -36 | the same |
| MS-DOS 6.22 | `piix3-usb-uhci` | `/SPEED:25` | `pointer speed 24 percent` | 17 of 17 | 9, 5; -9, -5 | the same |
| MS-DOS 6.22 | `piix3-usb-uhci` | `/SPEED:10` | `pointer speed 24 percent` | 17 of 17 | 9, 5; -9, -5 | the same |
| MS-DOS 6.22 | `piix3-usb-uhci` | `/SPEED:999` | `pointer speed 400 percent` | 17 of 17 | 160, 96; -160, -96 | the same |
| FreeDOS 1.4 | `piix3-usb-uhci` | none | none | 17 of 17 | 40, 24; -40, -24 | the same |
| FreeDOS 1.4 | `qemu-xhci` | `/SPEED:50` | `pointer speed 50 percent` | 17 of 17 | 20, 12; -20, -12 | the same |
| FreeDOS 1.4 | `qemu-xhci` | `/SPEED:200` | `pointer speed 200 percent` | 17 of 17 | 80, 48; -80, -48 | the same |

With CuteMouse, whose counters are its own (it makes 50 of a motion of 40 without the switch):

| System | Controller | The switch | Checks passed | Counters after the motion right and down; after left and up |
|---|---|---|---|---|
| MS-DOS 6.22 | `qemu-xhci` | none | 19 of 19 | 50, 24; -50, -24 |
| MS-DOS 6.22 | `qemu-xhci` | `/SPEED:50` | 19 of 19 | 20, 12; -20, -12 |
| MS-DOS 6.22 | `qemu-xhci` | `/SPEED:200` | 19 of 19 | 200, 72; -200, -72 |
| FreeDOS 1.4 | `piix3-usb-uhci` | `/SPEED:200` | 19 of 19 | 200, 72; -200, -72 |

15 readings, 263 of 263 checks passed.

- **The switch scales the motion as WINUSB's rule has it,** on both paths: with the provider the counters were exactly the scaled motion at every percentage, forwards and back; with CuteMouse the packets carried less at 50 and more at 200 (CuteMouse then applies its own rule to what it gets).
- **The ends.** A value below 25 or above 400 is held to the nearest end, and a small letter is taken as a capital. The least speed is 24 percent, not 25: WINUSB keeps the percentage as its half in a byte, so an odd percentage is one less (12 times 2). Kept as WINUSB has it.
- **The buttons and the wheel are not scaled:** the left button was read, and a notch was three Up strokes, at every speed.
- **Without the switch nothing changed:** no line, the motion itself.

## The switches that leave input alone, `/NOHID` and `/NOKBC`

| Item | As read |
|---|---|
| This repository | The commit that brings the two switches, on `dev` after `c9629a6` (section 6.3 of the record): `RDCUDOS.SYS` 22,144 bytes, SHA-256 `01baf02230270d426ba8ce12b951a7ff41014da661dca33f95ba77afdae60b4e` (22,064 before; its resident part 9,295 bytes, unchanged); `RDCUCORE.BIN` 120,328 bytes, `20a5c28f7bcb5ff4ba158fa90bbd39ca3e70b1f27e6f49fc5995a26de8c93091` (120,124 before) |
| Build and checks | `scripts\build.ps1 -Target src`: no warning. `scripts/arrival/dosranges.py check`: 0 failures (7 source files, 285 ranges, 119 edits); `scripts/arrival/arrival.py check`: 73 files, 0 differences; the self-tests 0 failures |

**`/NOHID`** (`readrun.py --scenario nohid`): a `usb-kbd` and a `usb-mouse` present at boot (on `piix3-usb-uhci` the mouse behind a `usb-hub`); a line typed on the USB keyboard and looked for on the screen and in the image's count of key events; a line typed on the PS/2 keyboard; `MREAD R`, the USB mouse moved, `MREAD`; then a stick plugged in and `DIR` of its letter.

| System | Controller | The switch | Checks passed | Keyboards and mice bound | A line on the USB keyboard | The PS/2 keyboard | INT 33h reset; after the USB mouse moved | A stick plugged in |
|---|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | `/NOHID` | 14 of 14 | none | not seen, no key event counted | types | AX `FFFFh`, BX 2; 320,100 unchanged | `D:`, its file listed |
| MS-DOS 6.22 | `qemu-xhci` | `/NOHID` | 14 of 14 | none | the same | types | the same | the same |
| FreeDOS 1.4 | `piix3-usb-uhci` | `/NOHID` | 14 of 14 | none | the same | types | the same | the same |
| FreeDOS 1.4 | `qemu-xhci` | `/nohid` | 14 of 14 | none | the same | types | the same | the same |

- **With `/NOHID` no USB keyboard or mouse is bound,** and the image says so once (`dos: hid: /NOHID: USB keyboards and mice are not driven`). The devices are still enumerated and listed in the boot summary; the hub in front of the mouse is served as ever.
- **The USB keyboard is then nobody's.** The driver has taken its controller from SeaBIOS, which served it until then: a line typed on it does not reach DOS. The PS/2 keyboard types. This is the switch as WINUSB has it (question K12, the roadmap's question 76).
- **Storage is not the switch's:** a stick plugged in got its letter and was read.
- **The provider still answers "mouse installed"** and never moves: the hooks are installed whatever the switches say, as in WINUSB.

**`/NOKBC`** (`readrun.py --scenario nokbc`): the same two devices; the same lines; then Caps Lock pressed twice on the PS/2 keyboard, the USB keyboard's output reports read from QEMU's packet capture; QEMU's trace of the keyboard controller searched for bytes written with `D2h` and `D3h`. With `--ctmouse`, CuteMouse loaded and the PS/2 mouse moved.

| System | Controller | Checks passed | Keyboard and mouse bound | A line on the USB keyboard | Bytes written with `D2h`, `D3h` | The PS/2 keyboard | INT 33h with the provider | The USB keyboard's lights (num 1, caps 2, scroll 4) | The PS/2 mouse with CuteMouse |
|---|---|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `qemu-xhci` | 14 of 14 | both | not seen; its 30 key events counted by the image | 0, 0 | types | reset `FFFFh`; the USB mouse moved and its button held: 320,100, no button | 0, 2, 0 | - |
| FreeDOS 1.4 | `piix3-usb-uhci` | 14 of 14 | both | the same | 0, 0 | types | the same | 0, 2, 0 | - |
| MS-DOS 6.22 | `piix3-usb-uhci`, the USB mouse at boot | 17 of 18 | both | the same | 0, 0 | types | the same | 0, 2, 0 | does not move |
| FreeDOS 1.4 | `qemu-xhci`, the USB mouse at boot | 17 of 18 | both | the same | 0, 0 | types | the same | 0, 2, 0 | does not move |
| MS-DOS 6.22 | `piix3-usb-uhci`, the USB mouse plugged in at the prompt | 18 of 18 | both | the same | 0, 0 | types | the same | 0, 2, 0 | moves: 320,96 to 368,112 |
| FreeDOS 1.4 | `qemu-xhci`, the USB mouse plugged in at the prompt | 18 of 18 | both | the same | 0, 0 | types | the same | 0, 2, 0 | moves: 320,96 to 368,112 |

- **With `/NOKBC` the devices are bound and polled, and nothing is written to the keyboard controller:** the image counted every key event and the mouse's reports (11 pointer events), and the trace has no byte written with `D2h` or `D3h` after the prompt. The USB keyboard types nothing and the USB mouse moves nothing, on either path: the mailbox of the driver's INT 33h provider is not filled either, since WINUSB's test is at the head of `plat_mouse`.
- **The lock keys' lights still follow:** Caps Lock pressed on the PS/2 keyboard set and cleared the USB keyboard's light (output reports 0, 2, 0); that path reads the BIOS's state and writes to the device, not to the controller.
- **The PS/2 keyboard types.** A PS/2 mouse moved CuteMouse's pointer with the switch set, where SeaBIOS had found no USB mouse at boot (the last two rows).
- **The one failed check of two readings is the BIOS's, not the switch's:** with the USB mouse present at boot SeaBIOS serves the pointing device from its own USB mouse, now dead, and throws away the PS/2 mouse's bytes, so the PS/2 mouse gave CuteMouse nothing (the roadmap's question 70; `dos-host-windows-1-2.md` has the same in Windows 2.03).

After the change the earlier readings were made again on this build, without a switch: two USB keyboards (`kbd2`, MS-DOS 6.22, UHCI), the wheel call (`wheel`, FreeDOS 1.4, xHCI), a PS/2 keyboard and mouse beside USB ones with CuteMouse (`ps2`, MS-DOS 6.22, xHCI), the pointer speed at 200 percent, and a switch the driver does not know, `/NOSUCH`, which is passed over: 42 of 42, 30 of 30, 47 of 47 and 17 of 17, as before the change; with `/NOSUCH` the driver loaded, logged nothing about a switch, and the motion counters were the motion itself (16 of the script's 17 checks: the one that failed expects a line of the log for any switch given, which is the script's expectation, not the driver's).

## The switch that leaves storage alone, `/NOMSC`

| Item | As read |
|---|---|
| This repository | The commit that brings the switch, on `dev` after `8fae06b` (section 4.8 of record 0002): `RDCUDOS.SYS` 22,160 bytes, SHA-256 `1d44c7fee1cd2d9029c52790364e0df0e91d4af2ae2250a34a067bdcde0acf46` (22,144 before; its resident part 9,295 bytes, unchanged); `RDCUCORE.BIN` 120,408 bytes, `08d6a9cbc634a05998c62853bf0d728460ea641e306beb60bd3dbd42d64829c4` (120,328 before) |
| Build and checks | `scripts\build.ps1 -Target src`: no warning. `scripts/arrival/dosranges.py check`: 0 failures (7 source files, 286 ranges, 119 edits); `scripts/arrival/arrival.py check`: 73 files, 0 differences; the self-tests 0 failures |

`readrun.py --scenario nomsc`: a `usb-kbd`; a stick present at boot, which SeaBIOS numbers `81h` and DOS calls `D:`; a second stick plugged in at the prompt. The log read for the switch's line, for a BIOS disk taken over and for a letter given; a line typed on the USB keyboard; then `DIR D:` and `DIR E:`, each critical error answered Fail and counted; `MEM`.

| System | Controller | Checks passed | Storage core registered; BIOS disk taken over | The stick plugged in | The driver's units | `DIR D:` | `DIR` of a reserved unit | The USB keyboard |
|---|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 13 of 13 | no; none | enumerated, no letter | `E:` and `F:`, empty | the BIOS's letter: `General failure reading drive D` | `E:`: `Not ready reading drive E` (read in a second reading of the same configuration, the first having typed into DOS's prompts for `D:`) | types, every key event logged |
| MS-DOS 6.22 | `qemu-xhci` | 13 of 13 | no; none | the same | the same | the same | the same | the same |
| FreeDOS 1.4 | `piix3-usb-uhci` | 13 of 13 | no; none | the same | the same | `Error reading from drive D: DOS area: sector not found` | `E:`: `Error reading from drive E: DOS area: drive not ready` | the same |
| FreeDOS 1.4 | `qemu-xhci` | 13 of 13 | no; none | the same | the same | the same | the same | the same |
| MS-DOS 6.22 | `usb-ehci`, no stick at boot | 13 of 13 | no; none | the same | `D:` and `E:`, empty | a reserved unit: `Not ready reading drive D` | `E:`: `Not ready reading drive E` | the same |

- **With `/NOMSC` no USB disk is served:** the image says so once (`dos: storage: /NOMSC: USB storage is not driven`), a stick is enumerated and listed and bound by nobody, and no letter is given. The keyboard is served as ever.
- **The reserved units are still there, empty,** and answer DOS as a drive with nothing in it ("not ready"): the block layer is set up without the storage core, so that DOS's requests to the units it was given are answered.
- **A stick the BIOS numbered at boot loses its letter's use:** DOS's `D:`, which the BIOS served, fails once the driver has the controller (`General failure` on MS-DOS, `sector not found` on FreeDOS), since with the switch nothing takes the BIOS's disk over. As WINUSB's lines have it; the limit is in `docs/using/dos-driver-switches.md`, and what the switch should do there is the roadmap's question 77.

After the change the earlier readings were made again on this build: `/NOHID` (MS-DOS 6.22, UHCI) and `/NOKBC` (FreeDOS 1.4, xHCI), and without a switch two USB keyboards (FreeDOS 1.4, xHCI), a mouse and a tablet together (MS-DOS 6.22, UHCI), and DOS started from a USB disk (MS-DOS 6.22 on xHCI, FreeDOS 1.4 on EHCI): 14 of 14, 14 of 14, 42 of 42, 42 of 42, 22 of 22 and 22 of 22, as before the change.

## What was not read

- A machine; a real mouse, a touchpad or a tablet with the switch (a tablet's motion made relative for a DOS mouse driver passes through the same lines; its position given to the provider is not scaled).
- The speed set while the driver runs, which in WINUSB is its programming interface's (task 1.9); a value with no digit, or more than three digits.
- OHCI and EHCI; `nec-usb-xhci`; a VCPI server and the driver loaded high.
- With `/NOHID`: a tablet; a keyboard or mouse plugged in after loading; a hub's own devices (a hub is the core's and is served).
- With `/NOKBC`: a machine without a keyboard controller, or with one that a BIOS's keyboard emulation holds, which is what WINUSB's manual names the switch for; a tablet.
- With `/NOMSC`: a CD or DVD drive, a UAS device, a card reader; the switch together with `/NOHID`; MS-DOS 7.x.

## The files

Each run's screens, port `E9h` log, QEMU command line, keyboard controller trace, SeaBIOS log and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/readrun.py`.
