# The Windows 3.x mouse driver and the wheel helper, read in QEMU

Design record 0006 (roadmap tasks 6.2 and 6.3, begun ahead of Phase 4 by question 106): `RDCUMOUS.DRV`, the mouse driver of Windows 3.0 in real mode and Windows 3.x in standard mode, which reads `RDCUDOS.SYS`'s mailbox through the DOS driver's interface on INT 2Fh, and `RDCUWHL.EXE`, its wheel helper. **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-mouse` on `dev` at `b585d43`, by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 28,752 bytes, `1ebe15865b7bec0506e62c56397df5e15ad7741dcc78aae363107b49a873b540`; `RDCUCORE.BIN` 138,476 bytes, `756ab723f707b4c18185121e5682ac489bca2d88ffa7edad1411bebb5f5715b0` (the same as before the branch); `RDCUMOUS.DRV` 2,318 bytes, `f29f8304c96429ac084e57cd47d6eca336a1727eb023c1d08771fa9bd11a305e`; `RDCUWHL.EXE` 7,496 bytes, `874abcb15603bdee05c423024ed625145d5e27d7e12c62f300474f0307dfe68a`. The Linux build (`scripts/build-linux.py --target all` in WSL 2, NASM 3.02's Linux build, Open Watcom 2's `binl64`) made the same 19 outputs byte for byte |
| rdc-usb-core, rdc-usb-class-drivers | Commits `7b095e2e6f60668afac98f9cccf264a1a8f14c53` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, plain clones at those commits, compiled unmodified |
| The checks | `pitmodel` 14,300 checks, `irqmodel` 167, `keymodel` 146, the arithmetic helpers' 102,236 and 9,136, each 0 failures; the import check's self-tests 0 cases not as expected, `RDCUMOUS.DRV` 4 imports and `RDCUWHL.EXE` 42 within their lists, the candidate's 5 binaries within theirs; `python scripts/arrival/dosranges.py check` 0 failures (9 source files, 366 ranges, 206 edits); `python scripts/arrival/arrival.py check` 73 files, 0 differences, its self-tests 0 failures |
| The test script | `tests/dos-host/readrun.py --scenario win3`, on a qcow2 overlay over the base image, deleted when the reading was written down |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32` (`-m 16` for Windows 3.0 in standard mode, below); `qemu-xhci` with system management mode off (`hostrun.py`, `smm_rule`). The base images: MS-DOS 6.22 with Windows 3.1, and with Windows 3.0, in `C:\WINDOWS`, those of `docs/testing/winusb-1.2-baseline.md`, no file of Windows changed but `SYSTEM.INI` and `WIN.INI`. `CONFIG.SYS`: MS-DOS 6.22's `HIMEM.SYS`, `DOS=HIGH`, `SETVER.EXE`, `DEVICE=C:\RDCU\RDCUDOS.SYS`. `SYSTEM.INI` `[boot]` `mouse.drv=rdcumous.drv`; `WIN.INI` `[windows]` `load=rdcuwhl.exe` (empty with `--no-helper`), `run=notepad.exe c:\rdcu\lines.txt` (200 numbered lines), `MouseSpeed=0`, and `[RdcUsbWheel]` `RdcUsbWheelLines=3`. A `usb-kbd` and a `usb-mouse` on the controller from boot; QEMU's PS/2 mouse as the measure of what is not driven.

## What each reading does

Windows typed at the prompt on the PS/2 keyboard (`--wincmd`), 60 s left; then, each step followed by a screendump compared with the one before by the count of pixels that differ (Notepad's caret blinks: fewer than 48 count as the same picture, the caret being at most 2 by 16; the pointer alone changes about 140 to 210): Notepad maximized by Alt+Space and X on the USB keyboard; the USB mouse moved 8 times by -60, -60 (the pointer into the screen's corner), then 8 times by 2, 3 (onto Notepad's File menu), its left button clicked (the menu opens), Escape twice; the pointer moved into the text; two notches of the wheel down, then two up, with QEMU's trace of the keyboard controller counting the Up and Down keys written as from the keyboard meanwhile; QEMU's PS/2 mouse moved; a line typed on the USB keyboard into Notepad; Windows left and the prompt awaited; a line typed on the USB keyboard after it.

## The readings

| Windows, mode | Controller | Multiplex id | Pointer to the corner, onto the menu (pixels) | Click: the File menu (pixels) | Two notches down: the text scrolled (pixels) | Two notches up: back (pixels) | Cursor keys from the DOS driver (Down, Up) | PS/2 mouse moved (pixels) | Typed in Notepad (pixels) | Windows left | Checks |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 3.1, standard (`WIN /S`) | `piix3-usb-uhci` | `C0h` | 142, 211 | 7,275 | 1,357: six lines, `LINE 007` at the top | 0 | 0, 0 | 0 | 1,977 | not read (below) | 15 of 16 |
| 3.1, standard | `qemu-xhci` | `C0h` | 142, 211 | 7,275 | 1,357 | 0 | 0, 0 | 0 | 1,977 | not read | 15 of 16 |
| 3.1, standard, `--no-helper` | `piix3-usb-uhci` | `C0h` | 142, 211 | 7,275 | 60: the caret moved six lines, the text not scrolled | - | 6, 6 | 0 | 1,977 | not read | 13 of 14 |
| 3.0, standard (`WIN /S`), 16 MB | `piix3-usb-uhci` | `C0h` | 143, 212 | 7,540 | 1,413 | 30 (the caret) | 0, 0 | 0 | 1,977 | yes; the USB keyboard typing after it | 18 of 18 |
| 3.0, standard, 16 MB | `qemu-xhci` | `C0h` | 143, 212 | 7,540 | 1,413 | 30 | 0, 0 | 0 | 1,977 | yes | 18 of 18 |
| 3.0, real (`WIN /R`) | `piix3-usb-uhci` | `C0h` | 173, 212 | 7,552 | 1,413 | 30 | 0, 0 | 0 | 1,977 | yes | 18 of 18 |
| 3.0, real | `qemu-xhci` | `C0h` | 173, 182 | 7,540 | 1,413 | 30 | 0, 0 | 0 | 1,977 | yes | 18 of 18 |

The pictures were read by eye as well: the File menu open under the pointer after the click; after two notches down Notepad's first visible line `RDCU WHEEL LINE 007` (three lines a notch), after two up `LINE 001` again; without the helper the text in place and the caret six lines down. The DOS driver's log shows the shell's mouse flags `1000` (`CBF_MBOX`, set by the mouse driver's function `03h`) while Windows ran and `0000` after it, and one loading of the driver in each reading (no restart).

So: the USB mouse moves Windows' pointer and its left button clicks, through the mailbox, in Windows 3.1's standard mode and Windows 3.0's standard and real mode, on UHCI and xHCI; the wheel scrolls the window under the pointer through the helper, three lines a notch, and while the helper runs the DOS driver writes no cursor key for a notch (design record 0006, change M5); without the helper a notch is three Down or Up keys, as in DOS; the PS/2 mouse is not driven (D4).

## What else was read

- **Windows 3.0 in standard mode with 32 MB** restarts the machine at its start: read with this driver, with Windows' own `MOUSE.DRV` and `RDCUDOS.SYS`, and with Windows' own `MOUSE.DRV` and no USB driver at all, each the same (the guest's `BOOTS.TXT` two boots, the driver's log two loadings where it was loaded). With 16 MB it starts in each. This is Windows 3.0's limit above 16 MB that roadmap question 3 left WINUSB's fix for out, and task 6.1's; not this driver's.
- **Leaving Windows 3.1's standard mode by keys** was not read: Program Manager did not open its box to end the session for Alt+F4 or for Alt+F and X, on the USB keyboard or on the PS/2 keyboard, and the Enter after them started File Manager; the same with Windows' own `MOUSE.DRV` and no wheel helper (`--stock-mouse`), so not this driver's. In Notepad the same keys did other than asked (its File menu's Exit not taken). The DOS driver's log shows each key's press and release as sent. Not diagnosed; a reading for task 6.1. Leaving by the USB mouse (`--exit mouse`: Notepad's File and Exit clicked, Program Manager's control-menu box double-clicked) was tried once and did not end the session either, the clicks landing on a different item; so "Windows left" is not read for Windows 3.1.
- **Not read:** autoscroll, the tilt, a machine. Read since, in `dos-host-win3-setup.md`: the back and forward buttons, a tablet, OHCI and EHCI, the driver installed through Windows Setup, and Windows 3.1 in standard mode left.

## After the maintainers' answers: the PS/2 mouse through the BIOS, and two fixes

Design record 0006, section 3, changes M6 to M8 (roadmap questions 108 and 112 answered; two faults an independent review found, each verified before it was fixed). **Emulator readings, in QEMU, each configuration read once (single).**

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-mouse` after `28ff104`, by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 29,168 bytes, `5ee667a12bd5e8a4363488b4fd6f4cc60b4ec8556df0d5eac2837f422c721640`; `RDCUCORE.BIN` 138,492 bytes, `fbbc4af8b5077ebf06f0a314791014f811b567f2058326638ffae93f2e0bc968`; `RDCUMOUS.DRV` 2,574 bytes, `937bed1968da1f0bea7b189ad93b151376906734a759d42cee5cad69771581a5`; `RDCUWHL.EXE` 7,536 bytes, `a5a41f386117457e45eabbfd2c980f1eec8c24a29baad21f73e04d64b589f63a`. The Linux build made the same 19 outputs byte for byte |
| The build before, the measure | The branch at `28ff104` (the build of the readings above): `RDCUDOS.SYS` `1ebe1586...`, `RDCUMOUS.DRV` `f29f8304...`, `RDCUWHL.EXE` `874abcb1...` |
| The checks | As above, each 0 failures: the model tests, the arithmetic helpers, the import check (`RDCUMOUS.DRV` 4 imports, `RDCUWHL.EXE` 42), `dosranges.py check` (9 source files, 366 ranges, 214 edits) and its self-test, `arrival.py check` and its self-tests |
| The test script | `readrun.py --scenario win3` as above, and: `MREAD R` (a DOS program's INT 33h reset) before Windows and `MREAD` after it with the USB mouse moved 80 counts; `--late-mouse`, the USB mouse plugged in at the prompt so that SeaBIOS serves QEMU's PS/2 mouse; `--stale`, `WHLSTALE.EXE` (`tests/dos-host/whlstale.c`, built by the script with Open Watcom 2, 1,448 bytes, `215e09dee90e32b5...`) loaded after the helper, which registers a window with the mouse driver and destroys it unregistered |

QEMU 11.1.0, the guests and the files as above. QEMU's PS/2 mouse moved 8 times by 15, 8 after the wheel's steps; Notepad's pointer there is the text cursor, an I-beam, so its move changes about 54 pixels.

| Windows, mode | Controller | Variant | USB mouse: corner, menu, click (pixels) | Wheel with the helper: down, back (pixels) | Cursor keys (Down, Up) | PS/2 mouse moved (pixels) | INT 33h after Windows: counts of 80 made | Checks |
|---|---|---|---|---|---|---|---|---|
| 3.1, standard | `piix3-usb-uhci` | `--late-mouse` | 172, 181, 7,275 | 1,357, 0 | 0, 0 | 54: the I-beam 120 right, 60 down | not read (Windows 3.1 not left) | 19 of 20 |
| 3.1, standard | `qemu-xhci` | `--late-mouse` | 172, 181, 7,275 | 1,327, 30 | 0, 0 | 54 | not read | 19 of 20 |
| 3.1, standard | `piix3-usb-uhci` | `--late-mouse --no-helper` | 172, 181, 7,275 | (30: the caret) | 6, 6 | 54 | not read | 17 of 18 |
| 3.1, standard | `piix3-usb-uhci` | `--late-mouse --stale` | 172, 181, 7,275 | (60: the caret) | 3, 6 | 84 | not read | 17 of 18 |
| 3.0, standard, 16 MB | `piix3-usb-uhci` | `--late-mouse` | 143, 212, 7,540 | 1,413, 30 | 0, 0 | 54 | 80 | 25 of 25 |
| 3.0, standard, 16 MB | `qemu-xhci` | `--late-mouse` | 143, 212, 7,540 | 1,413, 30 | 0, 0 | 54 | 80 | 25 of 25 |
| 3.0, standard, 16 MB | `piix3-usb-uhci` | `--late-mouse --stale` | 143, 212, 7,540 | (30: the caret) | 3, 6 | 84 | 80 | 23 of 23 |
| 3.0, real | `piix3-usb-uhci` | `--late-mouse` | 173, 182, 7,540 | 1,443, 0 | 0, 0 | 54 | 80 | 25 of 25 |
| 3.0, real | `qemu-xhci` | `--late-mouse` | 173, 182, 7,540 | 1,443, 0 | 0, 0 | 54 | 80 | 25 of 25 |
| 3.0, real | `piix3-usb-uhci` | the USB mouse from boot | 173, 182, 7,540 | 1,443, 0 | 0, 0 | 0: SeaBIOS serves the USB mouse it found, no PS/2 mouse | 80 | 23 of 23 |
| 3.0, real, the build before | `piix3-usb-uhci` | `--late-mouse` | 173, 182, 7,552 | 1,443, 0 | 0, 0 | 0 | 0 | 23 of 25 |
| 3.0, standard, 16 MB, the build before | `piix3-usb-uhci` | `--late-mouse --stale` | 143, 212, 7,540 | (30) | 0, 0 | 0 | 0 | 20 of 23 |

Read by eye as well: the I-beam where the PS/2 mouse took it, 120 pixels right and 60 down, as far as the USB mouse takes it for the same counts. With `--stale` the text did not scroll, and the trace has the second notch's three Down keys (the first notch, which found the window gone, lost) and the two notches up as six Up keys. Each reading one loading of the driver, the multiplex id `C0h`.

So: a PS/2 mouse moves Windows' pointer beside the USB mouse wherever the BIOS serves it, through the DOS driver and the mailbox (M7), with no USB motion twice (the USB mouse's counts the same as before); after Windows a DOS program that had reset the INT 33h provider reads the USB mouse again, where the build before read nothing (M6); a helper that ended without unregistering costs one notch and gives the cursor keys back, where with the build before every notch was lost (M8). Not read: a PS/2 mouse's buttons in Windows, a PS/2 touchpad, `RDCUWHL /U` while Windows runs, a helper ended by Windows' Task List.

The first form of the stale check, `IsWindow` alone, was read once on the same build otherwise: on Windows 3.1 it held, on Windows 3.0 in standard mode the notches were lost as with the build before, most likely because the stale handle had been taken by a window of a program started after it (Notepad's), which `IsWindow` takes for a window (not traced further); the check of the window's task was added for that.

## After an independent review: the PS/2 mouse given back step by step, the helper's answer

Design record 0006, section 3, change M9, and M8 in its second form (the helper answers each post; no USER call at the timer's interrupt but `PostMessage`). Each finding was verified in the code before it was fixed; where QEMU can show it, it was read with the build before (`deb6dbf`) as the measure. **Emulator readings, in QEMU, each configuration read once (single).**

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-mouse` after `deb6dbf`, by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 29,440 bytes, `8b3f32ecaa16513483cec82744a3f5f4f3d7fe0951d59108155075e646aa4187`; `RDCUCORE.BIN` 138,492 bytes, `cc64fed5881db7caccb0236b907b747bfac8604e8a06e97561c12d1a1da77954`; `RDCUMOUS.DRV` 2,534 bytes, `b43dd80473b537e781ae2ba34d1aa46740c9aa1a350bfb36972583297ede3844`; `RDCUWHL.EXE` 7,618 bytes, `e332b2dc9f053df5ad062241c01b94c4f87b212b1deb32c5e4c5237c2c60fdea`. The Linux build made the same 19 outputs byte for byte |
| The build before, the measure | `deb6dbf`: `RDCUDOS.SYS` `5ee667a1...`, `RDCUMOUS.DRV` `937bed19...` |
| The checks | Each 0 failures: the model tests, the arithmetic helpers, the import check (`RDCUMOUS.DRV` 4 imports, `RDCUWHL.EXE` 42), `dosranges.py check` (9 source files, 366 ranges, 218 edits) and its self-test, `arrival.py check` and its self-tests |
| The test programs | CuteMouse 2.1 beta 4 (`CTMOUSE.EXE`, the file of the earlier mouse readings); `FAILBIOS.SYS` with mode bit 2 (the next BIOS enable fails, once) and `C2T.COM` with `M n`, `Q`, `I` and `W`, assembled by the script; `WHLSTALE.EXE` as above |

Every reading with the USB mouse plugged in at the prompt (`--late-mouse`) but where it says otherwise; MS-DOS 6.22, QEMU 11.1.0, the guests and files as above.

| Reading | Windows, controller | This build | The build before |
|---|---|---|---|
| `--interface`: `C2T W` in DOS | 3.0 real, UHCI | `id=C0 a=0001 b=0000 c=0001 d=0000`: an end with no start refused, the start done, a start within the mode refused, the end done; then all of the earlier checks, 28 of 28 | (not read: the refusal is new) |
| `--ctmouse`: the device's status (`C206h` BH 0: AH,CF BL CL DL) before and after Windows | 3.0 real, UHCI | `00,0 20 03 64` both: enabled, resolution 3, 100 a second | before `00,0 20 03 64`, after `00,0 20 02 64`: the resolution `C205h` reset |
| the same | 3.0 standard, 16 MB, UHCI | `00,0 20 03 64` both | - |
| `--ctmouse`: the PICs' masks (`C2T I`) before and after | 3.0 real and standard, UHCI | `21=B8 A1=8E` both | the same (both bits clear before Windows) |
| `--ctmouse`: the PS/2 mouse moved after Windows, CuteMouse's counters | 3.0 real and standard, UHCI | 200 | 200 |
| `--ctmouse --failbios "" --fail-enable`: the BIOS's enable failing once as the taking makes it | 3.0 real, UHCI | the taking rolled back (the PS/2 mouse does not move Windows' pointer, as expected for this reading); after Windows the status `00,0 20 03 64` as before, and the PS/2 mouse reaches CuteMouse (200); 45 of 46 | the status `00,0 00 02 64` after Windows, disabled; CuteMouse got nothing (0); 43 of 46 |
| `--hold-ps2`: the PS/2 mouse's left button held from the box that ends Windows on, released after; the INT 33h provider's buttons read before the USB mouse reports again | 3.0 real, UHCI | 0; 28 of 28 | 1, the left button pressed; 27 of 28 |
| `--stale` | 3.0 real, UHCI; 3.1 standard, UHCI | no scroll; the cursor keys back after the helper's silence (3 Down, 6 Up) | (read above: every notch lost) |
| the plain readings | 3.0 standard (16 MB) and real, UHCI and xHCI; 3.1 standard, UHCI and xHCI, and without the helper | as above: the pointer, the click, the wheel's scroll and its six lines back, no cursor key from the DOS driver while the helper runs (6 and 6 without it), the PS/2 mouse moving the pointer, the USB keyboard typing, INT 33h after Windows 80 counts on 3.0; 25 of 25 each on 3.0, 19 of 20 on 3.1 (Windows not left, as above) | - |

Not read, and why: a mouse driver loaded as a device driver before `RDCUDOS.SYS` (the BIOS's handler not known; none at hand); the keyboard controller's hold (QEMU's controller answers the BIOS at once, so no byte of the queue can come between a command and its answer there; the readings show the keyboard and both mice working with the hold in place); a giving back that keeps failing and is retried (FAILBIOS fails one call only); a system kept from running the helper for more than two seconds.

## How the readings were made

```
python tests/dos-host/readrun.py --scenario win3 --base W31-DISK --system msdos622 --driver out/dos --run RUN --hc uhci --wincmd "C:\WINDOWS\WIN /S" --win-wait 60 [--no-helper] [--exit mouse]
python tests/dos-host/readrun.py --scenario win3 --base W30-DISK --system msdos622 --driver out/dos --run RUN --hc xhci --wincmd "C:\WINDOWS\WIN /S" --win-wait 60 --ram 16
python tests/dos-host/readrun.py --scenario win3 --base W30-DISK --system msdos622 --driver out/dos --run RUN --wincmd "C:\WINDOWS\WIN /S" --win-wait 60 --stock-mouse [--no-driver]
python tests/dos-host/readrun.py --scenario win3 --base W30-DISK --system msdos622 --driver out/dos --run RUN --wincmd "C:\WINDOWS\WIN /S" --win-wait 60 --ram 16 --late-mouse [--stale]
python tests/dos-host/readrun.py --scenario win3 --base W30-DISK --system msdos622 --driver out/dos --run RUN --wincmd "C:\WINDOWS\WIN /R" --win-wait 60 --late-mouse [--interface] [--ctmouse CTMOUSE.EXE [--failbios "" --fail-enable]] [--hold-ps2]
```

`--driver` is the build's `out/dos`; the mouse driver and the helper are taken from `out/win` beside it (`--windrv`). Several readings ran at once, each on its own QMP port.

## Read again on the build after the controller interrupt stage 4

Emulator readings, in QEMU 11.1.0, each run once (single), on this machine; no machine was read. `readrun.py --scenario win3 --hc uhci --wincmd "C:\WINDOWS\WIN /S" --win-wait 60 --switches /IRQ` intended, on a qcow2 overlay over the baseline's MS-DOS 6.22 with Windows 3.1, `-machine pc,usb=off -cpu pentium -m 32`, the build of `docs/testing/dos-host-installer.md`'s section "Windows 3.x started over the installation, two installations, and FreeDOS 1.4" (`RDCUDOS.SYS` `6206fff96ccd0580f42db82c8285c19e11b11e6470af744de8d7cc7347e2abfa`), `RDCUMOUS.DRV` and `RDCUWHL.EXE` of that build.

**`/IRQ` was not given.** The intended `/IRQ` argument was converted to a host path before reaching the rig, and `CONFIG.SYS` contains that path instead of the switch. Both logs report `irq: /IRQ not given: no line is hooked, every controller is polled`. These are polled readings; they do not test `/IRQ`; the rigs now refuse such a path (`hostrun.py`'s `dos_switches`). So these runs read Windows 3.1's mouse and wheel on the build after stage 4, polled; they are no reading of an interrupt delivered to Windows.

| Run | Result |
|---|---|
| As above | 18 of 19 checks: the driver's banner and its XMS block above 16 MB (1,896 KB at `01000000h`), the multiplex id `C0h`, Windows started, the USB mouse moving the pointer to the corner and onto the menu, the click opening the menu, two notches down scrolling the text and two up scrolling it back through the helper with no cursor key made of a notch by the DOS driver, text typed on the USB keyboard changing the picture, no restart, no exception; **not passed: "Windows left: the prompt back"** |
| The same with `--exit mouse` | the same one check not passed |

That check was not passed on this guest before this build either: the section above, "Leaving Windows 3.1's standard mode by keys", has it, and the attempt to leave by the USB mouse. Nothing here changes that finding.
