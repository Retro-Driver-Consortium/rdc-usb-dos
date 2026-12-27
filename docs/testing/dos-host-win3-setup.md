# The Windows 3.x mouse driver installed through Windows Setup, read in QEMU

Design record 0006, section 11 (roadmap task 6.2): `OEMSETUP.INF`, with which Windows' own Setup installs `RDCUMOUS.DRV`, and the parts of the driver not read before, the fourth and fifth buttons and a tablet. **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-p6` on `dev` at `55342ab`, by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 30,816 bytes, `edb080451d26e2488c7b00e647657697efce4d457e6b9f14d22521dfe87d5c37`; `RDCUCORE.BIN` 199,076 bytes, `19bf0af6083550bfcecac8fbb0fc0a28549bfcf20d002002af12218e4210226e`; `RDCUMOUS.DRV` 2,598 bytes, `f50ddebc0264c69b6095d55b688b584cde47b4c088fb06028e2d5b28e2b7ea9d`; `RDCUWHL.EXE` 7,618 bytes, `e332b2dc9f053df5ad062241c01b94c4f87b212b1deb32c5e4c5237c2c60fdea`; `OEMSETUP.INF` 507 bytes, `27a17a7e31c94cd19b7775950f28042be5b9173bed210b4b337dbfdf62a15c1c`. No source of a driver differs from `dev` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `0877504bd0da92e5b809ec03bdca66a0d69dbb95` and `427c03e71f57afc5d51a094e2e22e9dd9fffec97`, the pins |
| The checks | The build's own, each 0 failures (the model tests, the arithmetic helpers, the import checks, `insttest` 310 checks, `tooltest` 213); the text check; `python scripts/arrival/dosranges.py check` 0 failures. The Linux build was not run (no Linux Open Watcom at hand); its one new line copies `OEMSETUP.INF`, and `bash -n` takes the script |
| The test script and program | `tests/dos-host/readrun.py --scenario win3in`, on a qcow2 overlay over the base image, deleted when the reading was written down; `W3LOG.EXE` (`tests/dos-host/w3log.c`), 2,154 bytes, `9bde0319af7f09398debaeb5690782f82edbad28d56d191620c6e22e3fe12194` |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32` (`-m 16` for Windows 3.0 in standard mode: above 16 MB it restarts the machine with or without a USB driver, roadmap question 3). The base images are those of `docs/testing/winusb-1.2-baseline.md`. MS-DOS 6.22: its `HIMEM.SYS`, `DOS=HIGH`, `SETVER.EXE` and the driver. FreeDOS 1.4: its `HIMEMX.EXE`, `DOS=HIGH` and the driver, `C:\WINDOWS` copied into the run's disk from the MS-DOS base image. `WIN.INI`: `load=rdcuwhl.exe`, `run=` the program, `MouseSpeed=0`; `SYSTEM.INI` as Windows had it, Setup writing it. A USB keyboard and a USB mouse from boot, the tablet plugged in while Windows runs; every key from the USB keyboard.

## What each reading does

`SETUP` in `C:\WINDOWS` at the prompt: up to the mouse's line, Enter, down to the list's end (`Other (Requires disk provided by a hardware manufacturer)` on 3.1), Enter, the folder `C:\RDCU\OEM` typed over `A:\`, Enter, the one mouse listed, Enter, and Enter on the line that accepts the changes. Then Windows, and in it, each step making one line of the program's file: the USB mouse taken to the corner and its left button; moved 160 and 80 counts and its right button; the fourth and fifth buttons; the tablet plugged in and its left button at five places (of its range `7FFFh` by `7FFFh`: the middle across and a quarter down; the top left, bottom right and top right corners; a quarter across and three quarters down); the mouse moved 40 right and 24 up and its left button; X typed; S, which starts Windows' own Setup over the program for its picture, closed by Alt+F4; Q, which ends Windows. Then a line at the prompt on the USB keyboard. `SYSTEM.INI` and the driver in `SYSTEM` are read back from the disk.

## The readings

| DOS | Windows, mode | Controller | Setup | Mouse: corner, then right button | Fourth, fifth button | Tablet, five places | Mouse from the tablet's place | Windows left, the USB keyboard after it | Checks |
|---|---|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | 3.1, standard | `piix3-usb-uhci`, `pci-ohci`, `usb-ehci`, `qemu-xhci`, each | yes | 0,0; 160,80 | Alt+Left; Alt+Right | 320,120; 0,0; 639,479; 639,0; 160,360 | 200,336 | yes | 29 of 29, each |
| MS-DOS 6.22 | 3.0, real | `piix3-usb-uhci`, `qemu-xhci`, each | yes | 0,0; 160,80 | nothing (issue 0010) | the same | 200,336 | yes | 28 of 28, each |
| MS-DOS 6.22 | 3.0, standard, 16 MB | `piix3-usb-uhci`, `qemu-xhci`, each | yes | 0,0; 160,80 | nothing | the same | 200,336 | yes | 28 of 28, each |
| FreeDOS 1.4 | 3.0, real | `piix3-usb-uhci`, `qemu-xhci`, each | yes | 0,0; 160,80 | nothing | the same | 200,336 | yes | 28 of 28, each |
| MS-DOS 6.22 | 3.1, standard, `SYSTEM.INI` set by the script, the tablet from boot (`--tablet-first`) | `piix3-usb-uhci` | - | 0,0; 160,80 | Alt+Left; Alt+Right | the same | 200,336 | yes | 22 of 22 |

The screen is 640 by 480. A reading's checks on Windows 3.0 hold the two buttons to make no key, as issue 0010 has it; before that check was written the same steps were read on Windows 3.0 in real mode on MS-DOS and on FreeDOS, with the same lines, and counted as failures there. "The middle across" is 320 of 640.

- **Setup.** Its list names `USB + PS/2 mouse with wheel (RDC)`, as its line for the mouse does afterwards; in Windows, Windows Setup's window shows the same on 3.1 (UHCI) and 3.0 (read by eye on one real mode, one standard mode and one FreeDOS reading). `SYSTEM.INI` then has `[boot] mouse.drv=rdcumous.drv`, `[boot.description] mouse.drv=USB + PS/2 mouse with wheel (RDC)` and `[386Enh] mouse=*vmd`, and `SYSTEM` the build's `RDCUMOUS.DRV` byte for byte. Windows 3.0's Setup asks a second time for the disk, "Please insert the: Retro Driver Consortium USB driver disk", offering `C:\WINDOWS`; the folder typed again, the copy goes on.
- **Windows 3.1 in standard mode left**, which the earlier readings did not read (`dos-host-win3-mouse.md`): by the program's `ExitWindows` the prompt came back on each controller, and the USB keyboard typed at it.
- **Standard mode on FreeDOS 1.4** was not reached: with no USB driver loaded (`--no-driver`), Windows 3.1 answers "Cannot start Windows in standard mode. Make sure you have installed HIMEM.SYS and that you have enough extended memory for it." and Windows 3.0 (16 MB) "Cannot run Windows in standard mode; check to ensure you have installed HIMEM.SYS and that you have enough extended memory for it to load, or run in real mode."; with the driver Windows 3.1's answer is the same. `HIMEMX.EXE` was loaded. Not this driver's, and not traced further.

## Not read

Autoscroll, the tilt, a PS/2 mouse beside these (read in `dos-host-win3-mouse.md`), Windows for Workgroups 3.11, a composite device, Setup started in Windows to change the mouse, Windows 3.1 started over the DOS installer's installation, a machine.

## How the readings were made

```
python tests/dos-host/readrun.py --scenario win3in --base W31-DISK --system msdos622 --driver out/dos --run RUN --hc uhci --setup --wincmd "C:\WINDOWS\WIN /S" --win-wait 75
python tests/dos-host/readrun.py --scenario win3in --base W30-DISK --system msdos622 --driver out/dos --run RUN --hc xhci --setup --wincmd "C:\WINDOWS\WIN /R" --win-wait 75
python tests/dos-host/readrun.py --scenario win3in --base W30-DISK --system msdos622 --driver out/dos --run RUN --setup --ram 16 --wincmd "C:\WINDOWS\WIN /S" --win-wait 75
python tests/dos-host/readrun.py --scenario win3in --base FD14-DISK --windows-from W30-DISK --system fd14 --driver out/dos --run RUN --setup --wincmd "C:\WINDOWS\WIN /R" --win-wait 75
python tests/dos-host/readrun.py --scenario win3in --base W31-DISK --system msdos622 --driver out/dos --run RUN --tablet-first --wincmd "C:\WINDOWS\WIN /S" --win-wait 75
python tests/dos-host/readrun.py --scenario win3in --base FD14-DISK --windows-from W31-DISK --system fd14 --driver out/dos --run RUN --no-driver --wincmd "C:\WINDOWS\WIN /S" --win-wait 75
```

Open Watcom 2 is taken from the environment (`WATCOM`) or `--watcom`, for `W3LOG.EXE`.
