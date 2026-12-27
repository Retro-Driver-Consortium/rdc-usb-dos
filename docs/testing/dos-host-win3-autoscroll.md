# The wheel helper's autoscroll on Windows 3.0 and 3.1, read in QEMU

Design record 0014 (roadmap task 6.3). **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/wu14dos`, record 0014's change on `dev` at `55342ab`, by `scripts\build.ps1 -Target src`: `RDCUWHL.EXE` 7,690 bytes, `2172797e8dd363b891c7ef98f79a5f2124c6997f0ff3c4fb4fc69d7ca00e8ce0`; `RDCUMOUS.DRV` `f50ddebc0264c69b6095d55b688b584cde47b4c088fb06028e2d5b28e2b7ea9d`, `RDCUDOS.SYS` `edb080451d26e2488c7b00e647657697efce4d457e6b9f14d22521dfe87d5c37` and `RDCUCORE.BIN` `19bf0af6083550bfcecac8fbb0fc0a28549bfcf20d002002af12218e4210226e`, the same bytes as the build before |
| The build before | `dev` at `55342ab`: `RDCUWHL.EXE` `e332b2dc9f053df5ad062241c01b94c4f87b212b1deb32c5e4c5237c2c60fdea` |
| rdc-usb-core, rdc-usb-class-drivers | `0877504bd0da92e5b809ec03bdca66a0d69dbb95`, `427c03e71f57afc5d51a094e2e22e9dd9fffec97` |
| The host test | `wvertest`: 9 checks, 0 failures, by gcc and by Open Watcom 2's `wcl386`; with the limit altered to 3.9, one failure |

QEMU 11.1.0 with its SeaBIOS, TCG, `-cpu pentium`, 32 MB, and 16 MB for Windows 3.0 in standard mode; the base images of `docs/testing/winusb-1.2-baseline.md`, MS-DOS 6.22 with Windows 3.0 and with Windows 3.1; FreeDOS 1.4's image copied, with Windows 3.0's `C:\WINDOWS` copied into it. A USB keyboard and a USB mouse from boot.

## The readings

`whlrun.py`: the scenario `win3` of `readrun.py`, then the wheel clicked over Notepad's text and the left button clicked, four times; a fifth time with the mouse moved 64 counts down between (the text must scroll, at least 1,000 pixels) and the left button clicked (the picture the same five seconds later); then the scenario's own way out of Windows.

| DOS | Windows, mode | Controller | Helper | Text scrolled (pixels) | Windows left | Checks |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 | 3.0, real | `piix3-usb-uhci` | this | yes, 5,023 | yes | 26 of 26 |
| MS-DOS 6.22 | 3.0, real | `piix3-usb-uhci` | before | no, 429 | no: the keys changed nothing | 19 of 21 |
| MS-DOS 6.22 | 3.0, standard | `piix3-usb-uhci` | this | yes, 5,149 | yes | 25 of 25 |
| MS-DOS 6.22 | 3.0, standard | `piix3-usb-uhci` | before | no, 429 | no | 18 of 20 |
| MS-DOS 6.22 | 3.0, standard | `qemu-xhci` | this | yes, 5,015 | yes | 25 of 25 |
| MS-DOS 6.22 | 3.1, standard | `piix3-usb-uhci` | this | yes, 4,859 | not read (Windows 3.1's standard mode is not left by keys on these guests, with or without this driver: `docs/testing/dos-host-win3-mouse.md`) | 20 of 21 |
| FreeDOS 1.4 | 3.0, real | `piix3-usb-uhci` | this | yes, 5,025 | yes | 26 of 26 |
| FreeDOS 1.4 | 3.0, real | `piix3-usb-uhci` | before | no, 429 | no | 19 of 21 |

With the helper before, the pictures after the rounds read by eye show Notepad standing still with the autoscroll cursor on it, in the window the keys that leave Windows did not close; no box of Windows' own. With one round in place of five the helper before passed every check on MS-DOS in both modes of Windows 3.0: the fault needs more than one.

So: autoscroll works on Windows 3.0 in real and standard mode, and on Windows 3.1 in standard mode, and Windows 3.0 goes on after it. Not read: 386 enhanced mode (`RDCUMOUS.DRV` moves nothing there), a machine, Windows 3.0 in standard mode on FreeDOS (it does not start there, with no USB driver as well).

## How the readings were made

```
python tests/dos-host/whlrun.py --scenario win3 --base W30-DISK --system msdos622 --driver out/dos --run RUN --hc uhci --win-wait 70 --wincmd "C:\WINDOWS\WIN /R"
python tests/dos-host/whlrun.py --scenario win3 --base FREEDOS-DISK-WITH-WINDOWS --system fd14 --driver out/dos --run RUN --hc uhci --win-wait 70 --wincmd "C:\WINDOWS\WIN /R"
```

`--ram 16 --wincmd "C:\WINDOWS\WIN /S"` for standard mode of Windows 3.0; `--windrv` the folder of the helper before.
