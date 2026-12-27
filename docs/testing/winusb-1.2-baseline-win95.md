# WINUSB 1.2, unadapted, on Windows 95: the baseline

What WINUSB 1.2, built from this repository's unadapted copy (`candidate/winusb`), does on Windows 95 OSR2, on OSR2 with the OSR 2.1 USB supplement, and on OSR 2.5, with each of QEMU's USB host controllers: the Windows 95 part of the baseline that [`winusb-1.2-baseline.md`](winusb-1.2-baseline.md) read on DOS and Windows 1 to 3, by the same method, for later work to be compared with. **Every reading here is an emulator reading, in QEMU**, on the machine described below; none was taken on a real machine. Each run was read **once** (a single reading) unless a count is given with it. Nothing was patched: where WINUSB failed, the failure is recorded with what it showed.

The scripts that installed the guests and took the readings are in `tests/guests/` ([its README](../../tests/guests/README.md)); every run's QEMU command line, the screendumps, the guest's own output files and its registry exports were kept outside the repository with the guests.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `dev` at `54c691d`, built by `scripts/build.ps1` |
| WINUSB | 1.2, https://github.com/ages2001/WINUSB, commit `931b07fed072d1234be0c9c70c0760d43a746722`, as for the DOS baseline: `candidate/winusb` and, through `WINUSB_SRC`, a clone at that commit for the files that did not arrive |
| Build | `scripts/build.ps1` with `WATCOM` (the pinned Open Watcom 2, D32), `NASM` (NASM 3.02) and `WINUSB_SRC`: all 21 targets, with no warning, the same comparison with WINUSB's release binaries as the DOS baseline records; every target that record names has the same SHA-256 here |

The files used on the guests, by SHA-256. The INF files are `candidate/winusb/inf` as they stand (each the same text as WINUSB's release copy in its `bin/WIN9X`, line endings aside).

| File | Used for | SHA-256 |
|---|---|---|
| `INSTUSB.EXE` | WINUSB's installer, run once on each Windows 95 | `e7a0ed444e9cfed33858488d7ca6628a0e5ba12377a6a48fbedd5e823b8c1616` |
| `WINUSB.VXD` | The Windows 95 Plug and Play VxD | `f767d21cba4bc6d00587269f67d1f04422d241fa3343fdfc00f141c668374d7a` |
| `WINUSB.PDR` | The I/O supervisor port driver | `5ae301a1b221d6b3bf60b099791211253638e617f4c897436264b5997a0dd930` |
| `WINDRVCI.DLL` | The class installer | `a7ac022c3fe2ecd37c1a38ff21736dde08859c420eb553a211067136bccf0525` |
| `WINMOUSE.DRV` | The mouse driver INSTUSB sets in `SYSTEM.INI` | `3d9c0ff55322dc88ff928e5d7d475170d1fdf6bd103a23a92e53c265cd59200d` |
| `WINSOUND.DRV`, `WINWHEEL.EXE`, `USBTREE.EXE`, `WINCAM.EXE`, `WINMIX.EXE`, `WINGRP.EXE` | Installed by INSTUSB, not read further | `c1069a39d4c2d9f104d664201eb577d6bdd09e45046b0edde68bf90a78e7b412`, `0a74fef2ebc9bb9f9a7eb20813720131d78d0a3ce600dca83c0ce050a7ed069b`, `f1046a08b85100325885e3b91df13008d894272c6f1619d52d2ce86552fe55c7`, `2bdfaed8a5a84f39fa83ac311a039dbfe17929e5b89f20ebb29c1ab14637d693`, `258f5789f03d908c40cdc11427430da7cc693508cb596b214e4bbee7ab6fe98d`, `96970c48366dfd7b231f355463c3a105811d1c2a3e240cf865be583ccfeaed36` |
| `WININFO.EXE` | Run in each MS-DOS session of the runs | `d1f50ba93b434e610b3d5229887bbeec66cc0ac85b258e2dc84a39d0fe8184a7` |
| `WINUSB.INF`, `WINUSBD.INF`, `WINUSBH.INF`, `WINKBD.INF`, `WINMOU.INF` | The INF files Windows matched in these runs | `aa6c826277003c06544993652f6217eef0b6c2a65e43edff24075aad95647e1c`, `4d45c511af1ff106107a920cc313e476e28601e49de551c52c8d4e2bdab4dadd`, `7ff4f0116f910ea96cc7314cce257756a3ee326de28b8bd05f669f5b981179ed`, `a1931fd28a65fb109c169bc9d1dc72143cd7a766176c17d1274e44db59c831e2`, `7024fd15e673bff469155d8e9381c19fba6cbb307ede93186ab1accf68654f8e` |

INSTUSB was given the `DOS`, `WIN3X` and `WIN9X` folders as `candidate/winusb/bin-layout.txt` sorts the built files, with the eight INF files in `WIN9X`; without the `WIN3X` folder it stopped at once with "C:\WUSB\DOS\WINUSB.386 not found. Run INSTUSB.EXE from the package directory." `WIN4G.VXD`, `USBD.SYS` and `WINUSBW.SYS` are not built here (D4, D20), and WINUSB's release documents were not given.

`DELAY.COM` (`6f92c58a49b5dae494a26f9034223a8e25cb49af4ac92d55afab9b2ac5105337`), the DOS baseline's, assembled again from `tests/guests/guest/delay.asm` with NASM 3.02, is the only test program the runs used. The scripts ran on Python 3.14.4 with pyfatfs 1.1.0 and pycdlib 1.22.0; 7-Zip 26.01 read the CD and floppy images.

## The emulator and the machine

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4) with its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), the machine of the DOS baseline with three changes:

```
qemu-system-i386 -machine pc,usb=off -cpu pentium -vga std -rtc base=localtime -net none
  -display none -m 32 -drive file=DISK,format=raw,if=ide,index=0 -boot c
  -drive if=floppy,index=0 -drive file=CD.ISO,media=cdrom,if=ide,index=2,readonly=on
  -serial file:COM1.TXT -qmp tcp:127.0.0.1:PORT,... -qmp tcp:127.0.0.1:PORT+1,...
  -no-shutdown -icount shift=2
```

- **`-icount shift=2`.** At full speed under TCG every Windows 95 tried stopped at its first start after Setup's file copy with "While initializing device IOS: Windows protection error. You need to restart your computer." (OSR2 and OSR 2.5, once each; then OSR2 with WINUSB installed with `-icount shift=0`, once). With `shift=2` the guest's clock counts 4 ns per instruction, about a 250 MHz processor, and every start went past it. The price is speed: on this host, shared with other guests, the guest's clock ran, in one run that was timed, at about a quarter of real time while Windows was busy, and a run took 15 to 75 minutes.
- **`-no-shutdown`**, so that QEMU stays when Windows turns the machine off through APM ("off" in the tables: QEMU's status became "shutdown").
- **A CD in the IDE CD-ROM drive** (`D:` in Windows; the default machine has the drive, empty), so that the check batch's look at `D:` finds a medium instead of "Not ready reading drive D, Abort, Retry, Fail?", which an empty drive gave in a trial run.

The controllers, devices and port numbers are those of the DOS baseline's machine table, unchanged.

## The guests

Installed from the maintainers' media, each copied before use (only the copy used), by `tests/guests/win95setup.py`: a 500 MB raw disk (1015 cylinders, 16 heads, 63 sectors: QEMU takes a disk's geometry from where its partition ends, so the partition ends on a cylinder), one FAT16 partition at sector 63, the CD's `WIN95` folder in `C:\WIN95`, made bootable from a copy of the OSR2 boot floppy (`SYS C:`), then Setup from `C:` by batch file (Express, typical components, no network, no printer, no startup disk, `C:\WINDOWS`). Setup cannot be run from the floppy itself: it stopped with "Error SU-0013: Setup could not create files on your startup drive" (single reading). No USB controller was in the machine while installing.

| Guest | Media (file, SHA-256) | What Windows reports | Notes |
|---|---|---|---|
| Windows 95 first release | `win9x/win95-rtm-oem.iso`, `4cf4dc217b52338482d4a50997ac107abe63156bfe00bc65998124d265bcbace` | installed, version 4.00.950 (`VER`: "Windows 95. [Version 4.00.950]") | Its Setup asks for "your 20-digit Product Identification Number, which is located on your Certificate of Authenticity": one box for the whole number, in the form `xxxxx-OEM-xxxxxxx-xxxxx` (groups of 5, OEM, 7, 5), typed with its dashes and OEM by `win95key.py --whole` (uppercase letters sent as shift and the letter). For each device it finds it shows a four-choice "New Hardware Found" box, not OSR2's Update Device Driver Wizard: "Windows default driver" for the host CPU bridge and the ISA bridge, "Do not install a driver" for the PIIX4 power management function and for a UHCI controller (which this release has no driver for: "PCI Card", class Unknown, problem 28, no USB branch in `Enum`, one emulator reading, once). Its Welcome box was not kept away by its own check box; importing `TIPS.REG` with the real-mode `REGEDIT` did. WINUSB 1.2 has NOT yet been read on it |
| Windows 95 OSR2 | `win9x/win95-osr2-4.00.1111.iso`, `b4f39760e99b1f53d8de40bc1485463b91684a17265d89366fc5227cc1d99900`; the set's `Boot.img`, `134df44178444675237cf51fb1b7f7f60af1fc5f4170e8ceff5bd11d6965d6c9`, for the boot and its `SYS.COM` (`290e58fd1673f20d96bd708c7949cca7ac9147c84e2354ce208c9b8e676803b1`, from its `EBD.CAB`) | VER: "Windows 95. [Version 4.00.1111]"; registry `VersionNumber` 4.00.1111, `SubVersionNumber` " B" | FAT16 |
| OSR2 with the USB supplement | the OSR2 guest, then `win9x/win95-osr2.1-usbsupp.exe`, `5da31d0b26a0fb73cacaaa14a3cef0e828b3110b1c67f7a447081c0237370e8d`, run in Windows ("Install Microsoft USB Supplement to your system?" Yes, its licence Yes, "Microsoft USB Support Installed! Setup will now restart your system", OK) | VER as OSR2; `VersionNumber` 4.03.1214, `SubVersionNumber` " B" | It put `UHCD.SYS`, `OPENHCI.SYS`, `USBD.SYS`, `USBHUB.SYS`, `USBCAMD.SYS`, `IMAGECLS.SYS` into `WINDOWS\SYSTEM` and `USB.INF` into `WINDOWS\INF`; those six files were then copied into `C:\WIN95` too; see "What Device Manager shows for the controller before WINUSB" on its files |
| Windows 95 OSR 2.5 | `win9x/win95-osr2.5-4.03.1216-en.iso`, `493212b2a3cd391269e55a8fde5ee0a35e29ddece4b5910ec49df69ab62f5e26`, booted from the OSR2 floppy as above | VER: "Windows 95. [Version 4.00.1111]"; `VersionNumber` 4.00.1111, `SubVersionNumber` " C" | FAT16; Setup also installed Internet Explorer 4 and its Active Desktop (it asked for the channel region; United States) |

The versions were read from `VER` in an MS-DOS session and from the `SYSTEM.DAT` registry file read on the host. System Properties was not opened or screendumped: its General page shows the product id.

**What Setup asked by hand.** The OSR2 and OSR 2.5 Setups showed their licence (answered Yes) and then their Certificate of Authenticity page: the batch file's `ProductID` did not fill its three boxes ("Number entered: -OEM--"), so the key was typed into them by `win95key.py`. After the first restart both showed the Add Printer wizard, cancelled by hand. The key was read at run time from the user's key file and never printed or written anywhere but the temporary copy of the boot floppy (deleted at Setup's first restart, its deletion checked); Setup itself keeps a copy of the batch file as `C:\WINDOWS\MSBATCH.INF`, which was deleted, and every free cluster and the slack of every file zeroed (`win95setup.py --scrub`). Windows keeps the product id in its registry (`SYSTEM.DAT`, `SYSTEM.DA0`, `SYSTEM.1ST`) and in `WINDOWS\SYSTEM\USER.EXE`; those stay in the images, as in any installed Windows 95.

**The PCI bus.** On this machine both Setups installed the "Plug and Play BIOS" and no PCI bus, so Windows enumerated no PCI device at all: no USB controller ever appeared in Device Manager, with or without WINUSB (a trial run with the UHCI controller: `HKEY_LOCAL_MACHINE\Enum` had no `PCI` branch). The PCI bus was added by hand on each base guest: Add New Hardware, no detection, System devices, "PCI bus", Finish; Windows then found the i440FX host bridge, the PIIX3 ISA bridge and IDE controller, the standard VGA and, with no driver, the PIIX4 power management function ("PCI Bridge"), and asked for a restart. Every guest below has the PCI bus added so. Importing a `PCI bus` devnode into the registry instead did not work: Windows left it without a driver.

**Other set-up.** `Logo=0` in `MSDOS.SYS` (the text before Windows stays readable to the scripts), the Welcome box turned off, `AUTOEXEC.BAT` empty but for `@ECHO OFF`.

## WINUSB installed

On a copy of each guest, `INSTUSB` from `C:\WUSB\DOS` before Windows started (from `AUTOEXEC.BAT`), "Set up which of them?" answered 1, as WINUSB's `MANUAL.md`, "3b. Windows 95 / 98 / ME", says. On all three it printed the same: "Installing to C:\WINDRV", "29 files copied", "Windows 95/98/ME: WINUSB.SYS not added to CONFIG.SYS", "17 files -> C:\WINDOWS\SYSTEM, SYSTEM\IOSUBSYS and INF", `winusb.sys` added to `IOS.INI`'s `[SafeList]`, `mouse.drv=winmouse.drv`, `load=C:\WINDRV\WINWHEEL.EXE`, `wave=`, `midi=` and `mixer=winsound.drv`, `[386Enh] device=win4g.vxd` and `device=winusb.vxd` (`mouse=*vmd` in place of `*vmouse, msmouse.vxd`, which it kept in its `[WINUSB]` section), the Device Manager instructions, "4 shortcut(s) on the desktop", the Start menu group "created at the next start of Windows", and "WINUSB is installed. Restart the computer to load it."

At the next start, and at every start after, Windows stopped before its desktop with "Cannot find a device file that may be needed to run Windows or a Windows application. ... win4g.vxd. Press a key to continue": INSTUSB names `WIN4G.VXD` in `SYSTEM.INI` whether or not the package holds it, and it is not built here (D4). A key let Windows go on; the scripts answered it with Enter (the first key was sometimes not taken, so they repeat it every two seconds while the text shows). Every run with WINUSB went through this. Then `WINGRP.EXE` made the WINUSB group (on OSR2 a window "Winusb" with USB Devices, Camera, Volume Control, Disk Info; on OSR 2.5 an Explorer window of the group's folder that showed "0 object(s)") and the desktop shortcuts.

The guests with WINUSB were installed with no USB controller in the machine, so each run's controller is new to Windows, the case the manual describes: "A controller Windows has never seen before is offered the WINDRV driver at boot by itself."

## How each check was read

`win95run.py` copies the installed disk for each run, puts the check batch `C:\RT\CHK.BAT` and its helpers into it and adds `C:\RT\CHK.BAT` to `WIN.INI`'s `run=`, so that it runs in an MS-DOS session once Windows is up. Windows is in graphics mode, so the batch reports by markers written to COM1 (`ECHO @@NAME>COM1`), which QEMU writes to a file the script follows; the script plugs and unplugs devices, types and moves the mouse through QMP at the markers, and reads the guest's output files and the sticks after QEMU stops. The kinds of run:

- **Sticks plugged in after Windows started (L).** The sticks and hub of the DOS baseline's S run (a 40 MB FAT16 stick on root port 1; a hub on root port 2 with a 40 MB FAT16 stick on its port 1 and a 300 MB FAT32 stick on its port 3; on the bare EHCI the three sticks on root ports 1 to 3), plugged in by `device_add` when the batch starts, so that SeaBIOS never sees them. The batch waits for each stick's letter (up to 240 seconds of guest time each), then for each stick as the DOS baseline: the letter holding its `.TXT`, its listing, its `.BIN` copied off and compared with `FC /B`, 300 KiB written onto it and compared with `FC /B`, a line written with `ECHO` and typed back; the host then compares the copied file and the stick image's new files byte for byte. Then a 20 MB stick is plugged in (`HOTPLUG.TXT`; on the hub's port 2 on UHCI, OHCI and EHCI+UHCI, root port 3 on xHCI, root port 4 on the bare EHCI), the batch waits up to 240 seconds for a letter holding it, lists it and types the file, the stick is removed (`device_del`), and 15 seconds later the batch looks for the file again.
- **Sticks present from power on (S).** The same sticks on the machine's command line, so that SeaBIOS offers them as BIOS disks.
- **Keyboard and mouse (H).** `usb-kbd` on root port 1 and `usb-mouse` on root port 2, plugged in once Windows has started: WINUSB's manual says that in QEMU MS-DOS sessions refuse to run while SeaBIOS uses a USB keyboard or mouse it saw at boot. After 150 seconds `COPY CON C:\RT\OUT\KBD.TXT`, and the host types `USB KEYS 123 abc`, Enter, Ctrl+Z, Enter: QEMU sends keys to the keyboard added last, the USB keyboard, so a key that arrives came through a USB driver. Then the mouse is moved ten times by (20, 10) and the screendumps before and after are compared (the pointer counts as moved when they differ).
- **Controller alone (N).** No device; what Device Manager shows for the controller, and a shut down and a second start.

In every kind the batch then exports `HKEY_LOCAL_MACHINE\Enum` and `HKEY_DYN_DATA\Config Manager` with `REGEDIT /E`: the devnodes Device Manager shows, with their class, description and driver, and Config Manager's problem code and status for each (problem 0 is Device Manager's "This device is working properly"; problem 28 is "The drivers for this device are not installed"). Then it asks Windows to shut down (`RUNDLL USER.EXE,ExitWindows`); Windows asks first to end the MS-DOS session that asked ("You must quit this program before you quit Windows"), which the script answers with Enter; Windows then turns the machine off. In L and N runs the machine is then reset and started once more (with the sticks of an L run now present from power on): the second start's batch looks for the first stick and exports the registry again, and Windows is shut down again. H runs end at the first shut down.

**Windows 95's new-device wizards.** For every device new to it, OSR2 and OSR 2.5 showed the "Update Device Driver Wizard" ("This wizard will complete the installation of: ...", Next; "Windows found the following updated driver for this device: ... Location of Driver: Inf", Finish), or "Windows was unable to locate a driver for this device" (Finish), and "New Hardware Found" boxes. The script answered them with Enter every 10 seconds all through S, L and N runs until Windows was asked to shut down, and in H runs for 200 seconds after the keyboard and mouse were plugged in. Enter typed into the batch's MS-DOS session showed there as "Syntax error" lines. In the first S, L and N runs the Enter went on after the request to shut down, and Windows did not turn the machine off within 120 seconds, its MS-DOS session window standing as "Closing - CHK" full of those lines: a harness effect, not a reading of WINUSB, and those cells say "not read"; the later runs stopped the Enter there and waited 300 seconds.

`WININFO` in the MS-DOS sessions of Windows 95 printed "Neither WINDISK.SYS nor WINUSB.SYS is loaded." in every run: it reads WINUSB's DOS driver, which INSTUSB does not install on Windows 95; it says nothing of the VxD.

## Results

76 runs make up what follows, each configuration read once except where a count is given; the trial and repeat runs are named where they are used. "ok" in a stick cell means: the letter found, the stick listed, the known file copied off and equal to its source (`FC /B` in the guest, and the host's byte comparison), 300 KiB written and equal (`FC /B` in the guest, and the stick image read by the host after the run), the written line typed back. "-": not run (a bare EHCI takes no full-speed device; some checks were read on a subset of controllers only).

### What Device Manager shows for the controller before WINUSB (controls, N)

The controller alone, on the guests without WINUSB, from the registry exports (Config Manager's problem code as Device Manager reports it). Each run also shut Windows down and started it a second time, read once each: on OSR2 and OSR2 with the supplement the machine turned off every time and the second start went through; OSR 2.5 is below the table.

| Guest | UHCI PIIX3 | UHCI PIIX4 | OHCI | EHCI | EHCI+UHCI | xHCI qemu | xHCI NEC |
|---|---|---|---|---|---|---|---|
| OSR2 | "PCI Universal Serial Bus", Other devices, problem 28 | the same | the same | the same | the same, four times | the same | the same |
| OSR2 + USB supplement | "Intel 82371SB PCI to USB Universal Host Controller", Universal Serial Bus controllers, working | "Standard Universal PCI to USB Host Controller", working | "Standard OpenHCD USB Host Controller", working | "PCI Universal Serial Bus", problem 28 | the three companions "Standard Universal PCI to USB Host Controller", working; the EHCI "PCI Universal Serial Bus", problem 28 | "PCI Universal Serial Bus", problem 28 | the same |
| OSR 2.5 | "PCI Universal Serial Bus", Other devices, problem 28 | the same | the same | the same | the same, four times | the same | the same |

Before that, at the controller's first start, Windows showed its Update Device Driver Wizard for it: on OSR2 and OSR 2.5 "Windows was unable to locate a driver for this device" (Finish leaves it in Other devices); with the supplement, for the controllers its `USB.INF` covers, "Windows found the following updated driver" and copied the files. With the supplement, the PIIX4 UHCI and the OHCI first stopped at "The file 'uhcd.sys' on Windows 95 CD-ROM could not be found. ... Copy files from: C:\WIN95" (one run each, until the run's timeout): the supplement had put its drivers in `WINDOWS\SYSTEM` but not in Windows' setup source. With the supplement's six `.SYS` files copied into `C:\WIN95` (the supplement guests as recorded above) both installed; those are the cells above. In the first runs on OSR 2.5 the shut down was not read (the harness effect described above); a second reading with the later harness, UHCI and EHCI+UHCI: Windows closed its taskbar and stood there, the machine not turned off 300 seconds after, in both; the second start went through in both. OSR 2.5 with WINUSB and the controller alone (UHCI PIIX3) turned the machine off.

### WINUSB on Windows 95 OSR2

| Check | UHCI PIIX3 | UHCI PIIX4 | OHCI | EHCI | EHCI+UHCI | xHCI qemu | xHCI NEC |
|---|---|---|---|---|---|---|---|
| Controller (Device Manager, Universal Serial Bus controllers) | "WINUSB USB 1.1 UHCI Universal Host Controller", working | the same | "WINUSB USB 1.1 OHCI Open Host Controller", working | "WINUSB USB 2.0 EHCI Enhanced Host Controller", working | the three companions "WINUSB USB 1.1 UHCI ...", the EHCI "WINUSB USB 2.0 EHCI ...", all working | "WINUSB USB 3.x xHCI eXtensible Host Controller", working | the same |
| Controller alone (N): shut down; restart | off; started, working | off; started | off; started | off; started | off; started | off; started | off; started |
| FAT16 stick on a root port, plugged in after start (L) | E: ok | E: ok | E: read ok, write FAIL (OHCI) | E: ok | E: ok | E: ok | E: ok |
| FAT16 stick behind the hub (L) | no letter in the wait | F: ok | not reached | F: ok | no letter in the wait | F: ok | F: ok |
| FAT32 stick behind the hub (L) | no letter in the wait | G: ok | not reached | G: ok | no letter in the wait | G: ok | G: ok |
| Stick hot plugged and removed (L) | H: listed, file typed; gone after removal | the same | not reached | the same | the same | the same | the same |
| Shut down with the sticks plugged in (L) | off | off | not reached | not read | not read | off (a second run, without the restart) | not read |
| Restart, the sticks now present from power on (L) | STOPPED | STOPPED | not reached | STOPPED | STOPPED | STOPPED | STOPPED |
| Sticks present from power on (S) | STOPPED | STOPPED | STOPPED | STOPPED | STOPPED | STOPPED | STOPPED |
| USB keyboard (COPY CON) (H) | keys typed | keys typed | keys typed | - | keys typed | keys typed | keys typed |
| USB mouse (H) | pointer moved | pointer moved | pointer moved | - | pointer moved | pointer moved | pointer moved |
| Shut down after the keyboard and mouse (H) | off | not off in 120 s | off | - | off | off | not off in 120 s |

"no letter in the wait": the two sticks behind the hub got no letter within the batch's waits (240 seconds of guest time each); the registry export taken after the hot plug, later in the same run, shows both installed as disks ("WINUSB USB Mass Storage Disk (Bulk-Only Transport)", class DiskDrive). Windows' install of each new disk, under `-icount`, took longer than the wait in these runs; their reading and writing was not read. "not read" in the shut down row: the harness effect described under "How each check was read". "not off in 120 s" in the H row: the window "Closing - CHK" still stood 120 seconds after Windows was asked (the first harness waited no longer); OSR2 with WINUSB turned the machine off on every controller in the N runs.

What WINUSB showed in Device Manager besides the controllers (the registry exports): each stick as "WINUSB USB Mass Storage Disk (Bulk-Only Transport)" (`WINUSB\VID_46F4&PID_0001\...`, compatible ids `WINUSB\BOT`, `WINUSB\STORAGE`, class DiskDrive) and a disk devnode "WINUSB QEMU QEMU HARDDI" under `ESDI`; the hub as "WINUSB USB 1.1 Full-Speed Hub" (class USB); the keyboard and mouse as "WINUSB USB HID Keyboard" and "WINUSB USB HID Mouse", class HID (WINUSB's `MANUAL.md` says keyboards go under "Keyboard" and mice under "Mouse"), or, where Windows' wizard for the mouse had not been answered, "QEMU QEMU USB Mouse" with no class; and the machine's PS/2 mouse turned into "WINUSB PS/2 Mouse (IntelliMouse Explorer, 5 buttons)", as the manual says. Each new device brought its Update Device Driver Wizard ("This wizard will complete the installation of: WINUSB USB 1.1 UHCI Universal Host Controller", and so on), answered Next and Finish; Windows found each in `C:\WINDOWS\INF`.

### WINUSB on OSR2 with the USB supplement, and on OSR 2.5

| Check | UHCI PIIX3 | OHCI | EHCI+UHCI | xHCI qemu |
|---|---|---|---|---|
| OSR2 + supplement: the controller's driver | Windows' own: "Intel 82371SB PCI to USB Universal Host Controller", working (N and L) | WINUSB's: "WINUSB USB 1.1 OHCI Open Host Controller", working (N, L, H) | WINUSB's, all four | WINUSB's |
| ... controller alone (N): shut down; restart | off; started | off; started | - | - |
| ... FAT16 stick on a root port (L) | no letter | machine stopped (finding 2) | E: ok | E: ok |
| ... FAT16 / FAT32 stick behind the hub (L) | no letter / no letter | not reached | no letter in the wait / the same | F: ok / no letter in the wait |
| ... stick hot plugged and removed (L) | no letter | not reached | H: listed; gone after removal | the same |
| ... restart, the sticks now present from power on (L) | STOPPED | not reached | STOPPED | STOPPED |
| ... USB keyboard / mouse (H) | no key arrived | keys typed / pointer moved | - | - |
| OSR 2.5: the controller's driver | WINUSB's (N, L, H) | WINUSB's | WINUSB's, all four | WINUSB's |
| ... controller alone (N): shut down; restart | off; started | - | - | - |
| ... FAT16 stick on a root port (L) | E: ok | machine stopped (finding 2) | E: ok | E: ok |
| ... FAT16 / FAT32 stick behind the hub (L) | no letter in the wait | not reached | no letter in the wait | no letter in the wait |
| ... stick hot plugged and removed (L) | H: listed; gone after removal | not reached | the same | the same |
| ... restart, the sticks now present from power on (L) | STOPPED | not reached | STOPPED | STOPPED |
| ... USB keyboard / mouse (H) | keys typed / pointer moved | - | - | - |

**Beside the USB supplement.** With the supplement installed, a UHCI PIIX3 controller new to Windows got Windows' own driver, not WINUSB's, although `WINUSB.INF` was in `WINDOWS\INF` (`USB.INF` names that controller by its vendor and device id; `WINUSB.INF` by its class code only, as its comment says Windows 95 needs). WINUSB then served nothing on it: no stick got a letter, and the USB keyboard showed as "Unknown Device" in an Update Device Driver Wizard that the keys could not answer (they went to that keyboard), so no key arrived. On OHCI, EHCI with its companions, and xHCI the controller got WINUSB's driver, and WINUSB worked there as on OSR2 alone. The supplement's own driver (the control, OSR2 + supplement without WINUSB, UHCI PIIX3 and OHCI) gave no key either: the keyboard showed as "Unknown Device" in the same wizard. How the manual's static start ("controllers that have Windows' own UHCI / OHCI / EHCI driver are left to it") behaves was not read further.

### Failures and other findings

Each with what was seen. "Not attributable to WINUSB" means that the control without WINUSB failed the same way.

1. **USB sticks present from power on: Windows does not start.** With WINUSB installed and the sticks on the machine from power on (every S run, and the second start of every L run, on all seven controllers and all three guests), Windows stopped after the "win4g.vxd ... Press a key to continue" text, the key taken, and never reached its desktop in 1200 to 1500 seconds. The processor stood in BIOS code run in virtual 8086 mode, `CS` `F000`, at `EIP` `8913` (a `CLI` of SeaBIOS) on three reads two seconds apart (UHCI PIIX3, S and the L restart; EHCI+UHCI; the xHCI models at `8913` and nearby `ECAC3`, `6C15`), in `registers.txt` of the runs. The controls without WINUSB, OSR2 with the same sticks from power on (UHCI PIIX3 and xHCI qemu), started Windows; there the sticks were the BIOS's disks, Windows gave the first one the letter `E:` through its real-mode path, and reading it gave "General failure reading drive E, Abort, Retry, Fail?" in the MS-DOS session. So the stop is WINUSB's; the BIOS's own access to these sticks in Windows failed without it too. The control with the supplement and no WINUSB (UHCI PIIX3) did not reach the batch within 1200 seconds either, but there Windows was still in its Update Device Driver Wizard ("Please wait while Windows searches for an updated driver", the floppy drive) at the end: not a reading of the same stop.
2. **OHCI: a write stops the machine.** Every L run on OHCI (OSR2, OSR2 + supplement, OSR 2.5): on OSR2 the first stick got `E:` and its file was copied off equal, the 300 KiB write returned and `FC /B` in the guest compared it equal (from Windows' cache), but the stick image read by the host afterwards held no `WRITE.BIN`; on all three the hot plug's "New Hardware Found" box stood still, the taskbar clock did not move over several minutes of screendumps, and, in the two runs whose registers were read, the processor was in ring 0 at the same few addresses on three reads. The OSR2 run ended at its timeout, the two others were stopped by hand and read back. Recorded as QEMU 11.1's OHCI emulation limit, which stops on OUT transfers of more than 33 packets: an emulator limit, not chased (the DOS baseline's finding 1 is the same write failure). Reading, the keyboard and the mouse worked on OHCI.
3. **`WIN4G.VXD` missing at every start.** See "WINUSB installed": INSTUSB adds `device=win4g.vxd` to `SYSTEM.INI` although the package does not hold the file (not built here, D4), and Windows waits for a key at every start.
4. **The hot plugged stick.** On every controller but OHCI the stick plugged in while Windows ran got the letter `H:` within the wait (on UHCI and EHCI+UHCI behind the hub's port 2, on xHCI on root port 3, on the bare EHCI on root port 4), was listed and its file typed; 15 seconds after `device_del` the file was no longer found on `H:`.
5. **The USB keyboard and mouse reach Windows through WINUSB** on every controller read (the bare EHCI takes neither): `COPY CON` in the MS-DOS session got `USB KEYS 123 abc`, and the pointer moved, even where Windows had not yet installed a driver for the devnode WINUSB made (the mouse as "QEMU QEMU USB Mouse" with no class). Without WINUSB (OSR2, UHCI PIIX3) no key arrived (the control); with the supplement and no WINUSB neither (above).
6. **Windows 95 on QEMU** (not WINUSB): Setup installs no PCI bus on this machine; the first start after Setup stops with the IOS protection error unless the guest's clock is slowed (`-icount`); Setup cannot run from a floppy boot (SU-0013); the batch file's `ProductID` does not fill the OSR2 and OSR 2.5 certificate boxes; the supplement's drivers are not in Windows' setup source. Each is described under "The guests" and above.

### INSTUSB on Windows 95

As under "WINUSB installed". It installed into `C:\WINDRV` (its default, not the Windows directory), left `CONFIG.SYS` alone ("WINUSB.SYS not added to CONFIG.SYS (Windows has the Plug and Play driver; /DOS adds it for DOS mode)"), and its Device Manager instructions ("select the controller ... Have Disk, and give C:\WINDOWS\INF. A controller Windows has not seen yet gets the WINDRV driver offered at the next start") were not needed in these runs, since every controller was new to Windows: Windows offered WINUSB's driver itself, but for the UHCI PIIX3 beside the supplement (above). `UNINUSB` was not run.

## What was not read, and why

- **WINUSB 1.2 on Windows 95 first release (4.00.950).** The guest is installed (above) but WINUSB 1.2 has NOT yet been read on it: no run of this record was made there.
- **The OSR2 floppy set** (`win95-osr2-4.00.1111-floppies`, 22 disks): not used, but its boot floppy; the CD of the same release was installed.
- **Real hardware**: none. Every reading is an emulator reading, at `-icount shift=2`.
- **Repeat readings**: each run once, but the control runs named above. The trial runs that settled the method (an L, an S and an H run on OSR2 with WINUSB and UHCI PIIX3, a control S run) are among the readings where they are cited.
- **The second and third sticks** where the cells say "no letter in the wait", and every check after the OHCI write: not read (above).
- **Shut down after the sticks** on EHCI, EHCI+UHCI and NEC xHCI, and in the first OSR 2.5 control runs: not read (the harness effect); the shut down of WINUSB with no device on every controller was read.
- **Sticks present from power on beside the supplement** on any controller but UHCI PIIX3, and **OSR 2.5 with WINUSB on UHCI PIIX4, EHCI and NEC xHCI**, **the supplement with WINUSB on UHCI PIIX4, EHCI and NEC xHCI**, and the keyboard and mouse beside the supplement on EHCI+UHCI and xHCI: not run, for time.
- **The supplement's own driver with a USB stick, a hub, or after its keyboard's wizard is answered**: not read; the wizard could not be answered by the USB keyboard, and the machine's PS/2 keyboard does not get QEMU's keys while a USB keyboard is plugged in.
- **The tablet, the CD and sound, cameras, `WINMOUSE.DRV`'s wheel, `WINSOUND.DRV`, `USBTREE`, `WINCAM`, `WINMIX`, WINUSB's DirectSound driver, `WINUSB.PDR` beyond the disks' letters, the WDM bridge (Windows 98 and ME only), booting from a USB stick, `MS-DOS mode` (`INSTUSB /DOS`), suspend, Device Manager's Disable and Remove, `UNINUSB`**: not read.
- **WINUSB's log** (`/D` in the controller's `Options`, to port E9h and COM1): not read; COM1 carried the batch's markers.
- **The guest's own view of Device Manager**: read from the registry exports, not from Device Manager's window (System Properties shows the product id on its first page, which was not opened).
- **QEMU's own device logs**: not read.

## Where the readings are kept

Outside the repository, with the guests: for each run its QEMU command line, the screendumps every 20 seconds and at each marker, COM1's markers, the guest's `C:\RT\OUT` (the registry exports, `VER`, the stick checks), the stick images and, where named above, the processor's registers, by the run names used here (`u-` OSR2 with WINUSB, `n-` OSR2, `s-` OSR2 with the supplement, `su-` the supplement with WINUSB, `c5-` OSR 2.5, `c5u-` OSR 2.5 with WINUSB; then the kind, `L`, `S`, `H` or `N`, and the controller). `win95sum.py` reads them back into the tables' cells. The installed guests are kept read-only, with a note of the media and set-up of each and no key.
