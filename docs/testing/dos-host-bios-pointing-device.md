# The BIOS's pointing device calls answered by the driver, read in QEMU

Design record 0003, section 6.6 (the roadmap's question 83, D52, which answers question 70; roadmap tasks 2.3 and 5.2): the driver keeps the handler a DOS mouse driver gives the BIOS by INT 15h `C207h` and has it called itself, by an INT 74h it makes for each packet, so that a USB mouse that was present at boot reaches a DOS mouse driver and Windows 2.03's own pointer. **Every reading here is an emulator reading, in QEMU, each configuration read once.** Roadmap tasks 2.3 and 5.2 are not ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-dec`, the changes of the roadmap's questions 82 to 84 together, by `scripts\build.ps1 -Target src`, no warning; the ranges check 0 failures, the arrival check 0 differences, the self-tests 0 failures. Two builds were read, with the same `RDCUDOS.SYS`, 23,584 bytes, `c8f8df87f52ba5393250ef798b3925005e662ec22d5bccee18f7cb062fe27e79`: the first with `RDCUCORE.BIN` 121,744 bytes, `0bdaa8fe2588f97eb0a4b2d6ceb9c144cd5e934d4fa425350d28b8e5dfe7c370`; the second, with record 0002 section 4.11 as committed (only `src/common/rdcublk.c` differs), `RDCUCORE.BIN` 121,824 bytes, `8e010bd24aac858159f525350b6b1c7678eabdd543ddcc138e1287b356a08fc1`. Each row says which. The resident part of `RDCUDOS.SYS` 10,231 bytes (9,707 before, 524 more). Every row below is of the first unless it says the second |
| The build before, the measure | `dev` at `02e0cea`: `RDCUDOS.SYS` 22,752 bytes, `2642869247b26339169272892c7bc2d5da03ff9c176a02b31ae980356a19eb21`; `RDCUCORE.BIN` 121,328 bytes, `db4630850d507f9018370be734594d7d2d4bdd526db2df5fbcdf47d5b8676942` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The DOS mouse drivers | CuteMouse 2.1 beta 4 (`CTMOUSE.EXE`, the file of the earlier mouse readings); Microsoft's `MOUSE.COM` 8.20, 56,408 bytes, SHA-256 `2dbab5f0334fa0db045d440b195a045e5bf1f261e3989fd7f26fdf8523d2ea43`, expanded on the build host from `MOUSE.CO_` of the Windows 3.1 guest's copy of its Setup disks. Third-party programs, copied into the guest for the reading and not tracked |
| The test scripts | `tests/dos-host/hostrun.py --part 7 --ctmouse FILE` (`--late`: the mouse plugged in at the prompt), whose check with a DOS mouse driver is now that the packets go to the handler and no byte to the auxiliary port; `tests/dos-host/readrun.py --scenario c2log` (new: `MLOG.COM` loaded before the mouse driver), `--scenario win`, `--scenario ps2 --ctmouse`, and the scenarios of the regressions |

QEMU 11.1.0, its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium`, 32 MB (16 MB for Windows 2.03); a `usb-kbd` and a `usb-mouse` on the controller, from boot unless said; on `qemu-xhci` with them at boot QEMU is started with `smm=off`, by the scripts (`docs/testing/test-plan.md`). The motion is sent through QMP, eight reports of 5 right and 3 down, then back; `MREAD.COM` reads INT 33h in the guest.

## A DOS mouse driver, the USB mouse present at boot

The case of question 70. Each run: the mouse driver loaded at the prompt, a reset, motion right and down and back by the position and the counters of INT 33h, the left and the right button, a notch of the wheel, the mouse unplugged, plugged in again and moved, the keyboard throughout.

| System | Controller | Mouse driver | This build | The build before |
|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | CuteMouse | 40 of 40 | 32 of 40: no motion and no button (the limit of question 70) |
| MS-DOS 6.22 | `piix3-usb-uhci`, `EMM386` (VCPI) | CuteMouse | 40 of 40 | - |
| MS-DOS 6.22 | `pci-ohci` | CuteMouse | 40 of 40 | - |
| MS-DOS 6.22 | `qemu-xhci` | CuteMouse | 40 of 40; the second build: 40 of 40 | - |
| FreeDOS 1.4 | `piix3-usb-uhci` | CuteMouse | 40 of 40 | - |
| FreeDOS 1.4 | `qemu-xhci` | CuteMouse | 40 of 40 | - |
| MS-DOS 6.22 | `piix3-usb-uhci` | `MOUSE.COM` 8.20 | 40 of 40; the second build: 40 of 40 | 32 of 40: no motion and no button |
| MS-DOS 6.22 | `qemu-xhci` | `MOUSE.COM` 8.20 | 40 of 40 | - |

In every run of this build 29 pointer events were counted by the image and 29 packets queued for the handler; QEMU's trace of the keyboard controller holds no byte written as from the auxiliary device (`D3h`), where the build before wrote 87 that reached nobody.

## The mouse plugged in after the prompt

Before this change such a mouse reached a DOS mouse driver through the auxiliary port and the BIOS; it now goes the same way as one present at boot.

| System | Controller | Mouse driver | This build |
|---|---|---|---|
| MS-DOS 6.22 | `qemu-xhci` | CuteMouse | 40 of 40 |
| MS-DOS 6.22 | `piix3-usb-uhci` | `MOUSE.COM` 8.20 | 40 of 40 |
| MS-DOS 6.22 | `piix3-usb-uhci` | `MOUSE.COM` 8.20, the calls logged (`c2log`) | the second build: 13 of 13; 13 of 13 on the build before, through the BIOS: the measure of what that driver does with a working BIOS path |

## What the two mouse drivers ask of the BIOS

Logged by `MLOG.COM` (`--scenario c2log`), the mouse present at boot. `MOUSE.COM` 8.20, at loading and again at every reset of INT 33h: `C205h` with BH 3 (packages of three bytes), `C201h`, `C203h` with BH 3, `C207h` with its handler, `C206h` with BH 1, `C202h` with BH 0, `C204h`, `C202h` with BH 3, `C200h` with BH 1; SeaBIOS answers each without an error, as it does for CuteMouse's calls, so none of the driver's own answers was exercised.

| Run | The position and counters before and after the motion | Checks |
|---|---|---|
| MS-DOS 6.22, `piix3-usb-uhci`, `MOUSE.COM` 8.20 | (320, 96) to (360, 112), counters 40 and 24 | 12 of 12 |
| FreeDOS 1.4, `qemu-xhci`, CuteMouse | (320, 96) to (368, 112), counters 50 and 24 | 12 of 12 |
| MS-DOS 6.22, `qemu-xhci`, `MOUSE.COM` 8.20, the second build | as the first row | 12 of 12 |

**Why the handler is called inside an INT 74h.** The first build of this section called the handler by a far call after the poll, as WINUSB calls it for its touchpad. CuteMouse took motion and buttons from it (40 of 40 on five configurations). `MOUSE.COM` 8.20 took the buttons and no motion (35 of 40 on three configurations, the five failed checks all the motion's), and Windows 2.03's pointer no longer followed a USB mouse, present at boot or plugged in later, where the build before had moved it for a mouse plugged in later. Read in `MOUSE.COM`'s code as it ran (its segment saved from the guest): the handler it gives the BIOS stores the packet's motion and sets a flag; its own hook of INT 74h, entered first, passes the interrupt on and, when that returns, adds the stored motion to the position and the counters. With the handler called inside an INT 74h made by the driver, both Microsoft drivers take the motion, as the tables here have it.

## Windows 2.03's own pointer

`readrun.py --scenario win`: Windows 2.03 as its Setup installed it, started above the driver; the screen compared before and after the mouse moved.

| Machine | The pointer after the USB mouse moved | After the PS/2 mouse moved | Checks |
|---|---|---|---|
| `piix3-usb-uhci`, the USB mouse at boot, this build | **moved** | not moved | 13 of 13; the second build: 13 of 13 |
| `pci-ohci`, at boot, this build | **moved** | not moved | 13 of 13 |
| `qemu-xhci`, at boot, `smm=off`, this build | **moved** | not moved | 13 of 13 |
| `piix3-usb-uhci`, the USB mouse plugged in at the prompt, this build | moved | moved | 14 of 14 |
| `piix3-usb-uhci`, at boot, the build before | not moved | not moved | 13 of 13 (the scenario keeps the pictures and does not check them) |

With a USB mouse at boot SeaBIOS serves no PS/2 mouse, with either build: its pointing device is then its own USB driver's. The keyboard, the sticks, the wheel as cursor keys and leaving Windows are as `docs/testing/dos-host-windows-1-2.md` has them.

## A PS/2 mouse beside, and the earlier readings made again

| Reading | Configuration | Checks |
|---|---|---|
| `readrun.py --scenario ps2 --ctmouse`: the PS/2 mouse moves CuteMouse's pointer before a USB mouse is plugged in, each in turn after, and again after it is unplugged; the USB mouse's motion writes no byte as from the auxiliary device | MS-DOS 6.22 `piix3-usb-uhci`; FreeDOS 1.4 `qemu-xhci` | 47 of 47; 47 of 47 |
| `--scenario ps2`, the driver's INT 33h provider | MS-DOS 6.22 `piix3-usb-uhci` | 32 of 32 |
| `hostrun.py --part 7`, the provider, no DOS mouse driver | MS-DOS 6.22 `piix3-usb-uhci`; FreeDOS 1.4 `qemu-xhci` | 37 of 37; 37 of 37 |
| `--part 7 --usb tablet --ctmouse --late`: a tablet with CuteMouse | MS-DOS 6.22 `piix3-usb-uhci` | 40 of 40 (8 packets to the handler) |
| `readrun.py --scenario wheel` | MS-DOS 6.22 `piix3-usb-uhci` | 39 of 39 |
| `--scenario speed --ctmouse`, `/SPEED:200` | MS-DOS 6.22 `piix3-usb-uhci` | 19 of 19 |
| `hostrun.py --part 6`, the keyboard, the second build | MS-DOS 6.22 `piix3-usb-uhci`; FreeDOS 1.4 `qemu-xhci`, three runs | 36 of 36; 36 of 36 each |

On the first build `--part 6` on FreeDOS 1.4 `qemu-xhci` once gave 10 of 32: rdc-usb-core's interim xHCI core logged "command 9 timed out" and "enable slot failed", and the keyboard was never enumerated, the symptom `docs/testing/dos-host-xhci-interim.md` gives for the race with SeaBIOS's own polling of the controller, with `smm=off`. It is not this change's (the controller's core is rdc-usb-core's); the three runs on the second build passed, and about ten other xHCI runs with a USB keyboard at boot in this round passed. One run in about thirteen, a single count.

## What the readings show

- **A USB mouse present at boot now reaches a DOS mouse driver,** CuteMouse and Microsoft's, on UHCI, OHCI and xHCI, under MS-DOS 6.22 and FreeDOS 1.4, and Windows 2.03's own pointer follows it; question 70's limit is gone in these readings.
- **No mouse byte goes through the keyboard controller any more** where a mouse driver has given the BIOS its handler; a PS/2 mouse beside goes on reaching the same driver through the BIOS.
- **The handler has to be called inside an INT 74h** for Microsoft's drivers; a far call outside one gives them the buttons only.

## What was not read

- A machine, and a BIOS other than SeaBIOS; a BIOS that fails the calls, where the driver's own answers apply: SeaBIOS failed none.
- A mouse driver loaded from `CONFIG.SYS` above the driver's line, which the driver cannot know.
- A PS/2 mouse and a USB mouse moved at the same moment; another program's hook of INT 74h above the mouse driver's.
- Windows 1.04, which draws no pointer on this guest; Windows 3.x; `nec-usb-xhci`; EHCI, which takes a mouse only behind a hub.
- Five buttons and the horizontal wheel.

## Evidence kept

Each run's screens, port `E9h` log, keyboard controller trace, QEMU command line and `result.json` were kept outside the repository with the guests.
