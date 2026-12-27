# DOS, Windows 1 to 3 and Windows 95 guests

Scripts that set up MS-DOS 6.22, FreeDOS 1.4, Windows 1.04, 2.03, 3.0, 3.1, Windows for Workgroups 3.11 and Windows 95 guests in QEMU, headless, and read what a USB driver does in them: first WINUSB 1.2 as `scripts/build.ps1` builds it from `candidate/winusb`, the baseline later work is compared with. What was read with them is in [`docs/testing/winusb-1.2-baseline.md`](../../docs/testing/winusb-1.2-baseline.md) and, for Windows 95, [`docs/testing/winusb-1.2-baseline-win95.md`](../../docs/testing/winusb-1.2-baseline-win95.md).

Everything takes its paths as arguments: the install media, the built driver and the work folder are the user's own and are never named here. Python 3 runs every script, with `pyfatfs` for the FAT images and `pycdlib` for the CD image (`pip install pyfatfs pycdlib`); QEMU (`qemu-system-i386`) must be on `PATH`. The two DOS test programs are assembled with NASM, the Windows one built with Open Watcom 2 (below). Put the work folder outside any synchronised folder: the disk images are written constantly. Media are copied into the work folder first and only the copies are used; nothing from them is run on the host.

## Files

| File | What it does |
|---|---|
| `dosvm.py` | The QEMU command line (machine, controller and USB devices per run), starting QEMU detached with QMP on a local TCP port, and the QMP client: keys, typing, screendumps, VGA text memory, floppy changes, mouse events. `Screen` follows text memory and keeps every line that appeared. From the command line: `newdisk`, `shot`, `text`, `keys`, `type`, `floppy`, `hmp`, `quit`. |
| `fatimg.py` | FAT images without mounting: the test sticks (`stick`: an MBR, one FAT16 or FAT32 partition at sector 63 with CHS values in a 16-head, 63-sector geometry, a disk signature per stick, and the known files `NAME.TXT` and `NAME.BIN`), and `put`, `get`, `ls` on a guest's disk while QEMU is stopped. |
| `textsetup.py` | Drives a text-mode Setup by reading VGA text memory: MS-DOS 6.22 from its three floppies (`--answers msdos622`). |
| `winsetup.py` | Windows 3.1, 3.11 or Windows for Workgroups 3.11 on a copy of the MS-DOS disk, by Setup's batch mode: the files of every floppy in `C:\WINSRC`, `SETUP /H:` with the SHH file given. |
| `guestrun.py` | Runs DOS commands once from `AUTOEXEC.BAT` on a copy of a disk, sends keys after a delay, keeps the screen; used to run `INSTUSB` and to start Windows once after it. |
| `baseline.py` | One run: copies the guest's disk, writes `CONFIG.SYS`, `AUTOEXEC.BAT` and the test batch files into it, makes the sticks, starts QEMU with a controller and devices, follows the screen and answers the guest's markers (plugging and unplugging through QMP, mouse and key events, Ctrl+Alt+Del), then reads the guest's results back. Its docstring lists the kinds of run (`S`, `L`, `H`, `T`, `C`) and the memory variants. |
| `matrix.py` | Runs `baseline.py` over a plan file, several guests at a time, each on its own QMP port; a run whose `result.json` exists is skipped. |
| `summarize.py` | One line per run from the files a run left: what the banner said, the controllers and IRQs from WININFO, the memory figures from `MEM /C`, each stick check, hot plug, the restart, the mouse and keyboard checks, the Windows checks. |
| `diagwrite.py` | A write to one stick step by step at the prompt (a line, then files of growing size, each compared), with WINUSB's log on COM1. |
| `guest/mousetst.asm` | `MOUSETST.COM`: reads INT 33h (reset, then position and buttons each time they change, the motion counters) for a number of seconds. `nasm -f bin -o MOUSETST.COM mousetst.asm` |
| `guest/delay.asm` | `DELAY.COM`: waits a number of seconds on the BIOS tick count. `nasm -f bin -o DELAY.COM delay.asm` |
| `guest/winexit.c` | `WINEXIT.EXE`: a Windows 3.x program, started from `WIN.INI`'s `run=`, that ends the Windows session after 90 seconds. Built with Open Watcom 2 as its head comment says. |
| `guest/w31.shh`, `guest/wfw.shh` | The batch Setup answers for Windows 3.1 and Windows for Workgroups 3.11: VGA, PS/2 mouse, no network, `C:\WINDOWS`, `CONFIG.SYS` and `AUTOEXEC.BAT` changed by Setup, back to DOS at the end. |
| `win95setup.py` | Windows 95 Setup on an empty disk: a 500 MB disk with one FAT16 partition and the CD's `WIN95` folder in `C:\WIN95`, made bootable from a copy of a Windows 95 boot floppy (`SYS C:`), then Setup run from `C:` with a batch file on that floppy copy. The product key is read at run time from the user's key file (`--keys`, `--image`) and goes only into the floppy copy, which is ejected and deleted at Setup's first restart. `--resume` starts the disk again, `--scrub` finishes it (deletes the copy of the batch file Setup keeps, `C:\WINDOWS\MSBATCH.INF`, zeroes every free cluster and the slack of every file, writes `Logo=0` and the Welcome box's setting file). Its docstring has the details. |
| `win95key.py` | Types the key into the Certificate of Authenticity boxes of the OSR2 and OSR 2.5 Setup, which the batch file's `ProductID` does not fill, through QMP, without printing it. `--whole` types the whole number as one group, dashes and OEM included, uppercase letters as shift and the letter, for the first release's single box. |
| `maskshot.py` | A screendump with the first release's Product Identification box blacked out: the raw dump is masked in memory and deleted, only the masked PNG kept. Holds no key. |
| `keyscan.py` | Counts, without printing the number, how many files of a FAT disk image or of host folders hold the key-file row's number; prints counts and file names only. Holds no key. |
| `win95boot.py` | Starts an installed Windows 95 once and shuts it down by keys (or leaves it running for driving by hand with `dosvm.py --port N+1`), answering the startup menu and a "Press a key to continue" on the way. |
| `win95run.py` | One run on a Windows 95 guest: the kinds `S`, `L`, `H` and `N` of its docstring; `C:\RT\CHK.BAT` started from `WIN.INI`'s `run=` writes markers to COM1, which QEMU writes to a file the script follows; Enter for Windows' new-device wizards; Windows asked to shut down, then a second boot. `--collect` reads back a run that was stopped by hand. |
| `win95sum.py` | One line per Windows 95 run: the markers, the USB controllers and WINUSB's devnodes from the registry exports with Config Manager's problem codes, each stick, the hot plug, the shut down and the second boot, the keyboard and the mouse. |

Test programs here are test code, not drivers of this project.

## Setting up the guests

1. MS-DOS 6.22: copy its three floppies into the work folder, make a 256 MB disk (`dosvm.py newdisk DISK 256`), start QEMU on it from floppy 1 (`dosvm.qemu_command(..., floppy=..., boot="a")` and `dosvm.start`) and run `textsetup.py --answers msdos622 --floppies D1,D2,D3`. Setup partitions, formats and copies; the script stops at "Remove disks from all floppy drives". Answer the last screen with Enter.
2. FreeDOS 1.4: boot its live CD on an empty 1 GB disk (`--cdrom`, `boot="d"`), choose "Install to harddisk", and answer the installer's screens with `dosvm.py keys`, reading each with `text` or `shot`. Its yes-or-no boxes start on "No": select "Yes" with Up before Enter. The installer partitions the whole disk (FAT32), restarts, formats; choose "Plain DOS system".
3. Windows 3.1 and Windows for Workgroups 3.11: extract every floppy's files into one folder (7-Zip reads the images), then `winsetup.py --dos MSDOS-DISK --out DISK --src FOLDER --shh guest/w31.shh` (or `guest/wfw.shh`).
4. Windows 3.0: as 3, but its Setup has no batch mode; run `SETUP` from `C:\WINSRC` and answer it by hand (Enter on the text screens, the three procedures cleared, "make all modifications", Return to DOS). Setup puts its own `HIMEM.SYS` 2.60 and `SMARTDRV.SYS` in `CONFIG.SYS`; with them Windows 3.0 stopped at its logo in every mode on this machine, with or without WINUSB, and with MS-DOS 6.22's `HIMEM.SYS` it started (the record). `baseline.py` writes its own `CONFIG.SYS` in any case.
5. Windows 2.03 and 1.04: run `A:SETUP` from their first floppy on a copy of the MS-DOS disk and put in each floppy Setup asks for by name (`dosvm.py floppy`); the answers given are in the record.
6. WINUSB on each Windows: arrange the built files into `DOS` and `WIN3X` as `candidate/winusb/bin-layout.txt` sorts them, then `guestrun.py --putdir PKG\DOS=/WUSB/DOS --putdir PKG\WIN3X=/WUSB/WIN3X --cmd C:\WUSB\DOS\INSTUSB --keys "1 ret"`, as WINUSB's `MANUAL.md`, "3. Installation", says to install it. For Windows 3.x, start Windows once after (`guestrun.py --cmd WIN --keys "alt-f x alt-f x ret" --keys-after 90`), so that INSTUSB's `WINGRP.EXE` makes its Program Manager group before the runs.
7. Windows 95 (OSR2 and OSR 2.5): extract the CD's `WIN95` folder into a folder of its own, take `SYS.COM` from the boot floppy's `EBD.CAB` (7-Zip reads both), then `win95setup.py --src FOLDER --bootimg Boot.img --sys SYS.COM --mbr ANY-FDISK-DISK --keys KEYS.CSV --image NAME --work DIR --port N`. Answer the licence with Alt+Y (`dosvm.py --port N+1 keys alt-y`); when the Certificate of Authenticity box says the number is not valid, press Enter (Re-enter), then `win95key.py --port N+1 --keys KEYS.CSV --image NAME` and Enter. At the first restart Windows stops with "While initializing device IOS: Windows protection error": stop QEMU and go on with `--resume --extra "-icount shift=2"`; cancel the Add Printer wizard (Escape); OSR 2.5 then asks for Internet Explorer 4's channel region (Enter twice) and restarts. Shut Windows down, then `--scrub`, and `guestrun.py --hold --cmd "C:\WINDOWS\REGEDIT C:\RT\TIPS.REG"` (the Welcome box off). Setup leaves the machine with the "Plug and Play BIOS" and no PCI bus, so no PCI device, USB controllers included, is ever enumerated: start Windows (`win95boot.py --no-off`), Start, Run `control sysdm.cpl,Add New Hardware`, Next, No, Next, System devices, PCI bus, Finish, then Next and Finish for each device it finds, restart, shut down. The first release (4.00.950) is installed the same way, with differences: its Product Identification page has one box for the whole number (`win95key.py --whole --enter`, with `maskshot.py` instead of a plain screendump while it is typed; `touch WORK/noshots` stops `win95setup.py`'s own screendumps for that time); `--stop-at-reset` pauses the machine at the guest's first restart; under `--resume` the floppy is not ejected again; each device gets a four-choice "New Hardware Found" box ("Windows default driver" or "Do not install a driver") in place of the wizard; the Welcome box is kept away only by the `TIPS.REG` import. `keyscan.py` checks that no file of the finished image holds the number. Under `bash` give `MSYS_NO_PATHCONV=1`, or a guest path written `/RT/...` after `=` is turned into a host path.
8. The OSR 2.1 USB supplement: put `USBSUPP.EXE` into `C:\RT`, set `WIN.INI`'s `run=` to it (`win95run.set_run`), start Windows, answer Yes, the licence (Alt+Y) and OK; it restarts; take `run=` out again. Windows later installs its USB controller drivers from its setup source (`C:\WIN95`), where the supplement's `.SYS` files are not: copy the ones it added to `WINDOWS\SYSTEM` (`UHCD.SYS`, `OPENHCI.SYS`, `USBD.SYS`, `USBHUB.SYS`, `USBCAMD.SYS`, `IMAGECLS.SYS`) into `C:\WIN95`, or the install of a PIIX4 UHCI or an OHCI stops at "The file 'uhcd.sys' on Windows 95 CD-ROM could not be found".
9. WINUSB on Windows 95: arrange the built files into `DOS`, `WIN3X` and `WIN9X` as `bin-layout.txt` sorts them, the INF files from `candidate/winusb/inf` into `WIN9X` (INSTUSB refuses a package without `WIN3X\WINUSB.386`), then `guestrun.py --hold --putdir ... --cmd C:\WUSB\DOS\INSTUSB --keys "1 ret"`, and start Windows once (`win95boot.py`) so that `WINGRP.EXE` makes the Start menu group.

## Running

Build WINUSB with `scripts/build.ps1` (`docs/build-and-test.md`), assemble and build the three test programs into one folder, then for example

```
python baseline.py --base WORK\base\dos622\disk.img --system msdos622 --controller uhci --kind S --winusb OUT\winusb --bin BIN --work WORK\runs\one --port 4700
python matrix.py --plan PLAN.txt --runs WORK\runs --jobs 8 --port0 4700 --common "--winusb OUT\winusb --bin BIN"
python summarize.py WORK\runs --json summary.json
```

A run on a Windows disk names where INSTUSB put `WINUSB.SYS` with `--winusb-path` (`C:\WINDOWS` for 3.x, `C:\WINDRV` for 1.x and 2.x) and the Windows mode with `--win`. Every QEMU a script starts is stopped by its own PID; none is left running when a script ends normally or by an exception.

Windows 95:

```
python win95run.py --base WORK\base\osr2u\disk.img --controller uhci --kind L --winusb OUT\winusb --bin BIN --work WORK\runs\one --port 7720
python matrix.py --runner win95run.py --plan PLAN.txt --runs WORK\runs --jobs 8 --port0 7720 --common "--bin BIN"
python win95sum.py WORK\runs --json summary.json
```

Each Windows 95 run uses two QMP ports, N and N+1 (`matrix.py` spaces them by two). The machine runs with `-icount shift=2`, which makes it slow: a run takes 15 to 60 minutes. Stopping `matrix.py` stops the runs it started.
