# Windows 1.04 and Windows 2.03 above the DOS driver, a first reading in QEMU

What works and what does not when Windows 1.04 and Windows 2.03 are started above `RDCUDOS.SYS` (roadmap Phase 5, tasks 5.1 to 5.3): a USB keyboard in Windows, USB sticks in the MS-DOS Executive, the wheel as cursor keys, and the mouse, which by D14 is offered through the DOS mouse interface only, with no file of Windows changed. A first reading: nothing in the driver was changed for it, and no file of Windows. **Every reading here is an emulator reading, in QEMU, each configuration read once,** the pictures read by eye; none was taken on a machine. No roadmap task is ticked by it. Two findings are entered as issues 0003 and 0004 (the roadmap's questions 74 and 75).

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `003d405`: `RDCUDOS.SYS` 21,872 bytes, SHA-256 `1c9fd8d2b5008c99a48a12eac2e2abe65e101152e427f494a772a183c4bad54f`; `RDCUCORE.BIN` 119,376 bytes, `56d82f8e790c83d640bba007d5894617d378fe168b7e8bf8d0f38de80d9bca53`; on OHCI the test build's `RDCUCORE.BIN`, `9d79be62612b963dc13914f85b2051559bbb54efe814e20d7ee0918d7b4ff8d2`; by `scripts\build.ps1 -Target src` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test script | `tests/dos-host/readrun.py --scenario win`, with `tests/dos-host/m33read.asm` (`MREAD.COM`, whose new `F` adds its lines to a file) |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 16 -vga std`, three runs at a time on a loaded host.

## The guests

The baseline's installed disks (`winusb-1.2-baseline.md`, "The guests"), each copied before use: MS-DOS 6.22 with Windows 1.04, and with Windows 2.03, in `C:\WINDOWS`, each as its own Setup left it (EGA, "Microsoft Mouse (Bus or Serial)", no printer), with nothing of WINUSB and nothing of this repository installed into Windows. The script writes `CONFIG.SYS` (`HIMEM.SYS`, `DOS=HIGH`, `FILES=40`, `BUFFERS=20`, `LASTDRIVE=Z`, `SETVER.EXE`, then `DEVICE=C:\RDCU\RDCUDOS.SYS`) and `AUTOEXEC.BAT`, and puts the driver's two files and the test programs into `C:\RDCU`. No file under `C:\WINDOWS` is written.

The machine: a `usb-kbd`, a `usb-mouse` and a `usb-storage` stick present at boot, which SeaBIOS numbers `81h` and DOS calls `D:`, and a second stick plugged in at the prompt, which the driver gives `E:`; a reserved unit, `F:`, stays empty. On `piix3-usb-uhci` (two root ports) the mouse and the sticks are behind a `usb-hub`; on `qemu-xhci` each is on a root port, the first stick at SuperSpeed. The machine's PS/2 keyboard and PS/2 mouse are there as always. Every key of a reading with the driver is typed on the USB keyboard, addressed by itself (`dos-host-ps2-beside-usb.md` says how).

## What each run did

At the prompt: `DIR D:`, then `CD \WINDOWS` and `WIN`. In Windows, a screendump after each step: the USB mouse moved, then the PS/2 mouse; Alt+F (the File menu); a notch of the USB mouse's wheel towards the user; Ctrl+D, Ctrl+E and Ctrl+C (the drives); the Run box, `NOTEPAD.EXE D:\STICK1.TXT` typed into it, Enter. In Windows 2.03 then: a line typed into Notepad, Save As `D:\WSAVE.TXT`, Notepad closed. Then the keys that end the session (2.03: File, Exit; 1.04: Special, End Session) and Enter at the box that asks; at the DOS prompt `ECHO` and `DIR D:` on the USB keyboard. In Windows 2.03 then `WIN` again, the USB mouse moved, and `C:\RDCU\MREAD.COM RF` from the Run box: a DOS program that resets INT 33h, reads the position and the motion counters, and adds its lines to a file, read from the disk after QEMU has closed it, as is the file Notepad saved to the stick.

The measures, the same steps on the PS/2 keyboard: the same disk on the bare machine (no USB controller, no driver), and, for xHCI, the machine with its USB devices and without the driver.

## Windows 2.03

| Step | `piix3-usb-uhci`, the mouse at boot | `piix3-usb-uhci`, the mouse plugged in at the prompt | `pci-ohci`, the mouse plugged in at the prompt | `qemu-xhci` | The bare machine, no driver |
|---|---|---|---|---|---|
| Windows started | yes | yes | yes | **no** with a USB keyboard and mouse at boot: the screen stays one colour and the machine stops (also on `nec-usb-xhci`); yes with the mouse plugged in at the prompt, and with sticks only | yes |
| The drives in the MS-DOS Executive | `A C D E F` | the same | the same | the same, where it started | `A C` |
| Alt+F on the USB keyboard | the File menu | the same | the same | the same | the same, on the PS/2 keyboard |
| A notch of the wheel towards the user | three Down strokes: the selection three files down | the same | the same | the same (the mouse plugged in at the prompt) | - |
| Ctrl+D, Ctrl+E | the first stick's files (`S64K.BIN`, `STICK1.TXT`), the second's (`STICK2.TXT`) | the same | the same | the same | - |
| The Run box | the line typed, colon and backslash too | the same | the same | the same | the same |
| Notepad with `D:\STICK1.TXT` | the stick's text shown | the same | the same | the same | Notepad started |
| A line typed, Save As `D:\WSAVE.TXT` | on the stick, read on the host: the line typed and the stick's text | the same | the same | the same | - |
| The pointer when the USB mouse moves | does not move | does not move | does not move | does not move | - |
| The pointer when the PS/2 mouse moves | does not move | moves | moves | moves (the mouse plugged in at the prompt; sticks only) | moves |
| The driver's mouse flags while Windows runs | `1800` | `1800` | `1800` | `1800` | - |
| File, Exit, Enter | the DOS prompt; `ECHO` and `DIR D:` on the USB keyboard | the same | the same | the same | the DOS prompt |
| `WIN` again, `MREAD.COM RF` from the Run box | reset AX `FFFFh`, BX 2; position 560,199; counters 240 and 128, the USB mouse's two motions | the same | the same | sticks only: reset `FFFFh`, 320,100, no motion; with the keyboard, the program did not run in the second session | reset AX `0000h`: no mouse |
| After the DOS program | a black text screen; Windows did not come back | the same | the same | the same | the same |

## Windows 1.04

| Step | `piix3-usb-uhci` | `qemu-xhci` | The bare machine, no driver |
|---|---|---|---|
| Windows started | yes | **no:** a black screen, with the driver and, as the measure, on the same machine without it | yes |
| The drives in the MS-DOS Executive | `A C D E F` | - | `A C` |
| Alt+F on the USB keyboard | the File menu | - | the same, on the PS/2 keyboard |
| A notch of the wheel towards the user | three Down strokes: the selection three files down | - | - |
| Ctrl+D, Ctrl+E | the first stick's files, the second's | - | - |
| Ctrl+F, the reserved unit (read by hand) | `System Error`, `Cannot read from drive F:`, Retry and Cancel | - | - |
| The Run box (File, R, Enter) | the line typed | - | the same |
| Notepad | **did not start**, from the Run box or by Enter on `NOTEPAD.EXE` | - | did not start either, with `DOS=HIGH` and without |
| The pointer | none is drawn | - | none is drawn |
| The driver's mouse flags while Windows runs | `0000` | - | - |
| Special, End Session, Enter | the DOS prompt; `ECHO` and `DIR D:` on the USB keyboard | - | - |

## What the readings show

- **A USB keyboard types in Windows 1.04 and Windows 2.03** (task 5.1): menus by Alt and a letter, cursor keys, Ctrl with a letter, Escape, Enter, and text with a colon and a backslash in the Run box and in Notepad; every key reached Windows through the keyboard controller as in DOS, with nothing of Windows changed. Read on UHCI in both, on OHCI and xHCI in 2.03.
- **USB sticks are drives in the MS-DOS Executive** (task 5.1), the one the BIOS numbered (served through INT 13h, DOS's `D:`) and the one plugged in at the prompt (the driver's unit, `E:`). In Windows 2.03 a file was opened from a stick in Notepad and saved back to it, and the host read the saved file from the stick's image. In Windows 1.04 the sticks' files were listed; no file was opened, for the next reason.
- **Windows 1.04 on this guest starts no program,** with the driver or on the bare machine without it, with `DOS=HIGH` or without: Enter on `NOTEPAD.EXE` and the Run box both do nothing. Not attributable to the driver; so the exit criterion's "a file opens from a USB stick" is read for 2.03 only.
- **The reserved unit shows as a drive.** The driver's empty unit, `F:`, has its icon in the MS-DOS Executive, and selecting it gives `Cannot read from drive F:` (read by hand in 1.04). The baseline's WINUSB showed the same drive bar. Hiding empty units is task 3.2, not begun.
- **The wheel is cursor keys in Windows** (task 5.3): a notch moved the selection three files, three Down strokes in the trace, in both.
- **Windows 2.03's pointer does not follow a USB mouse; the PS/2 mouse moves it** (task 5.2; issue 0003, question 74). Windows 2.03's mouse driver, as Setup installed it, does two things when Windows starts, which the driver's flags show (`1800`): it resets INT 33h, and it enables the BIOS's pointing device (INT 15h `C2h`), from which it then takes the PS/2 mouse's motion. The reset is what stops the USB mouse: from the first reset of its INT 33h provider the driver puts a USB mouse's motion into the provider's mailbox and writes no packet to the keyboard controller (WINUSB's lines: the mailbox comes first, `ps2_flush`), and Windows does not read the provider's position. No byte was written with `D3h` in any reading. Windows 1.04 makes neither call (flags `0000`) and draws no pointer on this guest at all.
- **With a USB mouse present at boot, the PS/2 mouse does not move Windows 2.03's pointer either** (the first column): SeaBIOS, having found a USB mouse, serves the pointing device from it and throws away what the keyboard controller's auxiliary port gives (the roadmap's question 70, read before with a DOS mouse driver). That is the BIOS's; it means a machine like this one has no pointer in Windows 2.03 at all while a USB mouse is plugged in at boot.
- **The DOS mouse interface is there for a DOS program started from Windows 2.03** (task 5.2, D14): the program got the driver's provider, and its position and counters carried the USB mouse's motion made while Windows ran.
- **Windows 2.03 does not come back from a DOS program on this guest,** with the driver or on the bare machine: not attributable to the driver. `COMMAND.COM` from the Run box gave `Not enough memory to run` in both as well.
- **On xHCI, Windows 2.03 stops while it starts when a USB mouse was present at boot** (issue 0004, question 75): the screen stays one colour and the driver's timer calls stop, on `qemu-xhci` and `nec-usb-xhci`. With the mouse plugged in at the prompt, or with sticks only, Windows starts and everything above was read; on the same machine without the driver, mouse at boot, Windows starts too. So it needs the driver, an xHCI, and a mouse SeaBIOS found there. The cause was not traced. Windows 2.03 enables the BIOS's pointing device as it starts, and SeaBIOS serves that from its own driver for a USB mouse on a controller this driver has since taken; but a DOS mouse driver that makes the same call on the same machine goes on (issue 0004 has that reading), so that call alone is not it. On UHCI and OHCI the same start goes on. Windows 1.04 does not start on xHCI with a USB keyboard and mouse with the driver or without it, which the baseline found for WINUSB and for no driver as well (`winusb-1.2-baseline.md`, finding 7). Traced since (`dos-host-win2-xhci-trace.md`): it does not need the driver or the mouse; it is QEMU's entry to SeaBIOS's system management code at the first timer tick after the graphics memory was cleared, and "so it needs the driver, an xHCI, and a mouse" above was how the ticks fell in these runs.
- **Leaving Windows works,** in both, from the USB keyboard, and the keyboard and the sticks go on in DOS.

## What was not read

- A machine; Windows 1.01 to 1.03, Windows 2.1x and Windows/286; a Windows set up for another mouse, another display or a network.
- A program started in Windows 1.04, and with it a file opened from a stick there: no program started on this guest, with the driver or without it.
- The return from a DOS program to Windows 2.03, which did not happen on this guest with the driver or without it; so one DOS program was read in each session, and a DOS program that keeps running under Windows and follows the mouse was not.
- Which INT 33h calls Windows 2.03's mouse driver makes beyond the reset; a mouse's buttons in Windows.
- A stick unplugged or plugged in while Windows runs; a copy between drives in the MS-DOS Executive; large files; the reserved unit hidden (task 3.2).
- EHCI and `nec-usb-xhci`; a VCPI server under Windows 1 and 2.

## The files

Each run's screendumps, port `E9h` log, QEMU command line, keyboard controller trace, SeaBIOS log and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/readrun.py`.

## Read again on the build after the controller interrupt stage 4, Windows 1.04 on a 486 with 8 MB and Windows 2.03

Emulator readings, in QEMU 11.1.0, each run once (single), on the second machine; no machine was read. `readrun.py --scenario win` on a qcow2 overlay over the baseline's disks, MS-DOS 6.22, `piix3-usb-uhci`, the build of `docs/testing/dos-host-installer.md`'s section "Windows 3.x started over the installation, two installations, and FreeDOS 1.4" (`RDCUDOS.SYS` `6206fff96ccd0580f42db82c8285c19e11b11e6470af744de8d7cc7347e2abfa`). The measure is the first reading above. The runs were named `read-w104-alt` and `read-w203-ctl`; each one's `result.json` and QEMU command line were kept outside the repository.

| Windows | Machine | Result |
|---|---|---|
| 1.04, `-cpu 486 -m 8` (the first reading used `-cpu pentium -m 16`) | 486, 8 MB | 13 of 13 checks; the letter `E` for the stick plugged in at the prompt; the keyboard controller's byte count 64 before the wheel, 76 after a notch down and 160 at the end, the cursor keys 0 and 3 after the notch; no exception, the queue never full; the DOS prompt on the text screen after the keys that end the session |
| 2.03, `--win 2`, `-cpu pentium -m 32` (the first reading used `-m 16`) | Pentium, 32 MB | 13 of 13 checks; the same letter and the same counts of cursor keys; Notepad's file read back from the stick as `usb keys in windows 123 RDCU STICK FILE: READ IN WINDOWS FROM A USB STICK`; the DOS program started from Windows wrote `M33 RESET AX=FFFF BX=0002` and `M33 B=0000 X=0230 Y=00C7 MX=00F0 MY=0080` |

In the Windows 1.04 run the entries of the result for the DOS program's file and for Notepad's saved file are empty, where the first reading found that no program started on this guest. The pictures' comparisons in each run's result were not read by eye here, so no claim is made from them. Not read: Windows 1.04 or 2.03 on OHCI or xHCI on this build.
