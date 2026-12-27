# The packets beside the mailbox: Windows 2.03's pointer and a USB mouse, read in QEMU

Design record 0003, section 6.4 (issue 0003; the roadmap's question 74, its option (b), as an experiment): while the BIOS's pointing device is enabled, a USB mouse's motion is written as PS/2 packets as well as put into the mailbox of the driver's INT 33h provider. The experiment held and is kept, adopted for the work and open to the maintainers. **Every reading here is an emulator reading, in QEMU, each configuration read once,** the pictures read by eye and compared as files. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | The commit that brings the change, on `dev` after `7df113a`: `RDCUCORE.BIN` 120,520 bytes, SHA-256 `a49628722325e0d7ff3f34eb59b8ee37f839120aa9866d59405b2adedc5a29f1` (120,408 before, 112 more); on OHCI the test build's, 120,572 bytes, `759e7960a16e7ee3d819d6b78c9a49eacccd223bbe99ff9ea38272617c4acf2d`. `RDCUDOS.SYS` is not changed by it (22,160 bytes, its resident part 9,295); the readings were taken with the `RDCUDOS.SYS` of the commit after it, which adds two instructions to the provider's reset (section 6.5): `42c1d7476334abbd0b8a62e32a20e18d88624d7579abb308b09d4ac13caa242b`, its resident part 9,303 bytes. By `scripts\build.ps1 -Target src`, no warning; the ranges check 0 failures (286 ranges, 124 edits with this commit), the arrival check 0 differences, the self-tests 0 failures |
| The build before, for two measures | `dev` at `e2dfe2a`: `RDCUDOS.SYS` `1d44c7fee1cd2d9029c52790364e0df0e91d4af2ae2250a34a067bdcde0acf46`, `RDCUCORE.BIN` `08d6a9cbc634a05998c62853bf0d728460ea641e306beb60bd3dbd42d64829c4` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test scripts | `tests/dos-host/readrun.py --scenario win` (by hand, step by step, and with its built-in steps), `--scenario speed` with the new `--reset-first`, `--scenario wheel`, `ps2` and `both`; `tests/dos-host/hostrun.py --part 7`; `MREAD.COM` and `MLOG.COM` |
| CuteMouse | 2.1 beta 4, `CTMOUSE.EXE`, SHA-256 `822cf550c9e19a22785722d2306aa08ede10ff20bfe931d5a81a15f77c5f363e`, the DOS mouse driver of the earlier readings |

QEMU 11.1.0, its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium`, 16 MB for the Windows guests and 32 MB for the others; on `qemu-xhci` with a USB keyboard at boot the Windows guest was started with `-machine smm=off` (`dos-host-win2-xhci-trace.md` says why). The guests are those of `dos-host-windows-1-2.md`: MS-DOS 6.22 with Windows 2.03 or 1.04 as Setup left it, no file of Windows changed.

## Windows 2.03

The USB mouse plugged in at the prompt, after SeaBIOS's own search, then `WIN`. QEMU's `usb-mouse` moved by QMP, eight reports a motion.

| Step | `piix3-usb-uhci` | `qemu-xhci` | `pci-ohci` | Before the change |
|---|---|---|---|---|
| The USB mouse moved by 15, 8 eight times | **the pointer moves,** from the middle to the lower right; the picture is the file the PS/2 mouse gave for the same motion in the reading before | the same picture | the same picture (the built-in steps) | the picture unchanged |
| The bytes written as from the auxiliary device (`D3h`) | 24: eight packets of three | 24 | 24 | 0 |
| The PS/2 mouse moved by -10, -6 eight times | the pointer moves back | the same picture | - | it moved |
| The USB mouse moved to the upper left corner, then by 2, 2 eight times, the left button pressed and let go | the pointer in the corner, then on the window's control box; **the click opens the control menu** (Restore, Move, Size, Minimize, Maximize, Close); Escape closes it | the same pictures | - | - |
| The bytes written with `D3h` after that | 102: 34 reports, three bytes each | 102 | - | 0 |
| A notch of the wheel | three Down strokes; the selection three files down (the built-in steps) | the same | the same (the built-in steps) | the same |
| `MREAD.COM RF` started from the Run box (a DOS program resetting and reading INT 33h into a file) | reset `FFFFh`, two buttons; position 0, 0; counters -824 and -560: exactly the sum of the USB mouse's motions since Windows' own reset (120 - 960 + 16, and 64 - 640 + 16), each counted once | - | - | the same path, read with other motions |
| Leaving Windows; then `MREAD R`, the mouse moved by 5, 3 eight times, `MREAD` | - | the counters 40 and 24, exactly the motion; the driver's mouse flags `1000` (the mailbox only: Windows turned the pointing device off as it left) and no byte more written with `D3h` | - | the same |
| The driver's mouse flags while Windows runs | `1800` | `1800` | `1800` | `1800` |

With the built-in steps of `--scenario win` on `piix3-usb-uhci` and on `pci-ohci`, the mouse plugged in at the prompt, 14 of 14 checks each: the pointer moves with the USB mouse and with the PS/2 mouse; Alt+F, the drives, the Run box, Notepad with the stick's file, a line typed and saved to the stick (read on the host), leaving Windows, and the keyboard and the stick in DOS afterwards, all as in `dos-host-windows-1-2.md`; in the second session `MREAD.COM RF` from the Run box: reset `FFFFh`, position 560, 199, counters 240 and 128, the two motions of 120 and 64, each once.

**A USB mouse present at boot** (`piix3-usb-uhci`, the built-in steps, 13 of 13 checks): the 24 bytes are written with `D3h` and the pointer does not move, with the USB mouse or with the PS/2 mouse: SeaBIOS, having found a USB mouse, throws away what the auxiliary port gives (the roadmap's question 70). The rest as above; the DOS program's counters 240 and 128.

## Windows 1.04

`piix3-usb-uhci`, the USB mouse plugged in at the prompt, the built-in steps: as before the change. No pointer is drawn; the driver's mouse flags stay `0000` (Windows 1.04's mouse driver makes neither call) and no byte is written with `D3h`; the keyboard, the sticks, the wheel as cursor keys and leaving Windows as in `dos-host-windows-1-2.md`, 14 of 14 checks.

## A DOS mouse driver loaded after a program has reset the provider

`readrun.py --scenario speed --ctmouse ... --reset-first`: the USB mouse plugged in at the prompt, `MREAD R` (a reset of the driver's own provider, which sets the mailbox's flag for good), then CuteMouse loaded, then the mouse moved and read through CuteMouse's INT 33h.

| The build | System, controller | CuteMouse's counters after 8 reports of 5, 3 and after 8 of -5, -3 | The left button | Checks |
|---|---|---|---|---|
| Before (`e2dfe2a`) | MS-DOS 6.22, `piix3-usb-uhci` | 0, 0 and 0, 0: **no motion** | not seen | 20 of 22 |
| With the change | MS-DOS 6.22, `piix3-usb-uhci` | 50, 24 and -50, -24 | seen | 22 of 22 |
| With the change | FreeDOS 1.4, `qemu-xhci` | 50, 24 and -50, -24 | seen | 22 of 22 |

The driver's mouse flags are `1800` in all three. CuteMouse's 50 for 40 counts is its own scaling, the same as without the reset (below).

## The earlier mouse readings, made again

Nothing may move twice and nothing may stop. The counters of the driver's provider must be exactly the motion; CuteMouse's must be what they were.

| Reading | Configuration | As read | Checks |
|---|---|---|---|
| `readrun.py --scenario speed`, the provider | MS-DOS 6.22, `piix3-usb-uhci`; FreeDOS 1.4, `qemu-xhci` | 40, 24 and -40, -24 in both: the motion, once | 17 of 17; 17 of 17 |
| `--scenario speed`, CuteMouse | MS-DOS 6.22, `qemu-xhci`; FreeDOS 1.4, `piix3-usb-uhci` | 50, 24 and -50, -24 in both, as in `dos-host-switches.md` | 19 of 19; 19 of 19 |
| `hostrun.py --part 7`, the provider | MS-DOS 6.22, `piix3-usb-uhci`; FreeDOS 1.4, `qemu-xhci` | as `dos-host-usb-mouse.md` | 37 of 37; 37 of 37 |
| `--part 7`, CuteMouse, the mouse plugged in at the prompt | MS-DOS 6.22, `piix3-usb-uhci`; FreeDOS 1.4, `qemu-xhci` | as before | 40 of 40; 40 of 40 |
| `--part 7 --usb tablet`, the provider | MS-DOS 6.22, `piix3-usb-uhci` | as `dos-host-tablet.md` | 57 of 57 |
| `--part 7 --usb tablet`, CuteMouse | FreeDOS 1.4, `qemu-xhci` | as `dos-host-tablet.md` | 40 of 40 |
| `readrun.py --scenario ps2`, CuteMouse, a PS/2 mouse beside the USB mouse | MS-DOS 6.22, `piix3-usb-uhci` | as `dos-host-ps2-beside-usb.md` | 47 of 47 |
| `--scenario both`, a mouse and a tablet, the provider | MS-DOS 6.22, `piix3-usb-uhci` | as `dos-host-hid-leftovers.md` | 42 of 42 |
| `--scenario wheel`, the provider and CuteMouse | `dos-host-wheel-reset.md` | | |

## What the readings show

- **Windows 2.03's pointer follows a USB mouse** plugged in after the BIOS's own search, and its left button clicks, on UHCI, OHCI and xHCI, with no file of Windows changed: the packets reach the handler Windows' own mouse driver gave the BIOS's pointing device. The pointer goes where the PS/2 mouse takes it for the same motion.
- **No motion is counted twice.** A DOS program started from Windows 2.03 read from INT 33h exactly the sum of the motions made, while Windows had drawn the same motions from the packets; in DOS the provider's counters are exactly the motion and CuteMouse's are what they were.
- **A DOS mouse driver loaded after a program's reset of the provider gets the mouse,** where before it got nothing: a fault of the lines as they arrived that was not known until this reading.
- **What it does not reach:** a USB mouse present at boot (SeaBIOS throws the packets away: the roadmap's question 70); Windows 1.04, whose mouse driver does not ask the BIOS; a tablet's motion under Windows 2.03 (section 6.4 leaves it).

## What was not read

- A machine and its BIOS; Windows 2.1x, Windows/286 and Windows 1.01 to 1.03; a Windows set up for another mouse.
- The right button and a drag in Windows 2.03; a double click.
- A tablet under Windows 2.03; `nec-usb-xhci`; EHCI.
- A long run: whether the keyboard controller's queue ever fills while Windows takes packets (the "queue never full" check held in each run).
- WINUSB 1.2 itself in the same steps.

## The files

Each run's pictures, port `E9h` log, QEMU command line, keyboard controller trace and `result.json` were kept outside the repository with the guests.
