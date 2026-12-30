# The names

The list of this repository's names, kept for roadmap task 0.11. It holds the
provider wherever a file or a driver names its maker (D11); the file names,
each beginning `rdcu` within 8.3 (D6; the prefix kept, D25) and each checked
against the findings of D6 and the list of rdc-usb-windows'
`docs/names-to-avoid.md`; the INI sections, their keys and the switches as
question 1 decides; and the names inside the binaries (record 0001, section
5.2). A name is added here when it is chosen, with the decision cited and its
check recorded. Where a name is a draft the maintainers' wording pending, it
says so.

The names of `candidate/winusb` are not here: they are WINUSB's own, kept as
they arrived for comparison (record 0001). The build makes WINUSB's binaries
from them under WINUSB's names (`out/WINUSB.SYS` and the rest), but they are
not this repository's products and the installer installs none of them.

## The rule

- A file name begins `rdcu`, case aside, and is 8.3: a base of eight
  characters or fewer and an extension of three or fewer (D6; D25 keeps the
  prefix after the collision check).
- `RDCU.EXE` is not used: a third-party program of that name exists (D6).
- The provider is `Retro Driver Consortium` wherever a file or a driver names
  its maker (D11).
- A driver Windows 1 to 3 show carries the suffix ` (RDC)` in its name (D11),
  and so does every name Device Manager shows on Windows 95 (task 11.10).
- A setting name is `RdcUsb` and the setting's wording, with a controller type
  added only where the setting is specific to one (D6). In this repository a
  setting is an INI section and key or a switch. The INI sections and their
  keys are question 1 (a) and (c): each section begins `RdcUsb` and each key is
  the full setting name. The switches are WINUSB's names where WINUSB has one
  (question 1 (f)), and names of this driver's own where it has none.

The UART source names `rdcucomu.c`, `rdcucomu.h` and `rdcucomi.asm`
(design record 0016, steps 7a and 7b) meet D6 and 8.3. The recorded D6
findings and rdc-usb-windows'
`docs/names-to-avoid.md` list no collision for those names. The same
checks give no collision for the portable dispatch names `rdcucomd.c`
and `rdcucomd.h` (step 7e). The same checks give no collision for
`rdcucomm.c`, `rdcucoml.asm`, `rdcucomm.lnk` and `RDCUCOMM.DRV`
(step 7e part 2). The recorded D6 findings and rdc-usb-windows'
`docs/names-to-avoid.md` also give no collision for `rdcucmt.c` and
`RDCUCMT.EXE` (step 7f). Both meet the prefix and 8.3 rules.
The same checks give no collision for the timing probes' names
`RDCUPT17.EXE` and `RDCUTIM.EXE`, or their source names `rdcupt17.c`,
`rdcutim.c`, `rdcutim.asm` and `rdcutclk.h` (record 0016, section 14.13).

The generated DOS pin header and its host fixture, `rdcupins.h` (design
record 0002, section 4.48), meet the D6 prefix and 8.3 rules. The recorded
D6 findings name `RDCU.EXE`. The names-to-avoid list in rdc-usb-windows'
`docs/names-to-avoid.md` also records that name, with `RDCHOST.DLL`, the
four `RDCAMERA` names and `RDCPCI5.SYS` as context. None collides with
`rdcupins.h`. Its stem is distinct from `rdcucmt.c` and `RDCUCMT.EXE`.

The DOS frame sampler source `rdcufrm.c` (design record 0002, section
4.47.10) meets the D6 prefix and 8.3 rules. The recorded D6 findings and
rdc-usb-windows' `docs/names-to-avoid.md` list no collision for it.

The DOS UAS wrapper names `rdcuuasx.c`, `rdcuuasx.h` and `rdcumsux.c`
(design record 0046) meet the D6 prefix and 8.3 rules. The D6 findings
and rdc-usb-windows' `docs/names-to-avoid.md` give no collision.

The DOS tool's camera source names `rdcucamt.c` and `rdcucamt.h`
(design record 0036, section 11.7) meet D6 and 8.3. The recorded D6 findings
and rdc-usb-windows' `docs/names-to-avoid.md` give no collision.

The camera glue and planner names `rdcucamg.c`, `rdcucamg.h`, `rdcucmsg.h`,
`rdcucamp.c` and `rdcucamp.h`
(design record 0036, step C2) meet D6 and 8.3. The recorded D6 findings
and rdc-usb-windows' `docs/names-to-avoid.md` give no collision.

The camera binding names `rdcucamh.c` and `rdcucamh.h`, shared by the DOS
image and the Windows 3.x camera part (design record 0036), meet D6 and
8.3. The recorded D6 findings and rdc-usb-windows'
`docs/names-to-avoid.md` give no collision.

The enhanced mode driver's camera part `rdcuvcam.c` (design record 0010,
section 23) and its host model `vcammod.c` meet D6 and 8.3. The recorded D6
findings and rdc-usb-windows' `docs/names-to-avoid.md` give no collision.
The camera's service pass model `camsvcmod.c` (design record 0036) meets D6
and 8.3, with no collision among the recorded D6 findings or
rdc-usb-windows' `docs/names-to-avoid.md`.

The DOS serial glue names `rdcusrg.c` and `rdcusrg.h` (design record 0016,
step 2 and section 13.6) meet the D6 prefix and 8.3 rules. Neither name
collides with the recorded D6 findings or rdc-usb-windows'
`docs/names-to-avoid.md`. Each occurs once in the tracked source names.

## The provider and the suffix

| Where | What is written | Written in | Decision |
|---|---|---|---|
| The disk's description Windows Setup shows | `Retro Driver Consortium USB driver disk` | `src/installer/OEMSETUP.INF` line 9 | Question 365 |
| The mouse's description Windows Setup shows | `USB + PS/2 mouse with wheel (RDC)` | `src/installer/OEMSETUP.INF` line 13 | Question 365 |
| The description linked into `RDCUMOUS.DRV` | `RDCUMOUS USB mouse driver with wheel for Windows 3.x (RDC)` | `scripts/build.sh` line 375; `scripts/build.ps1` line 660 | Question 111 |
| The description linked into `RDCUWHL.EXE` | `RDCUWHL wheel, back / forward and autoscroll helper for Windows 3.x (RDC)` | `scripts/build.sh` line 397; `scripts/build.ps1` line 676 | Question 111 |
| The description linked into `RDCUGRP.EXE` | `RDCUGRP program group helper of the installer for Windows 3.x (RDC)` | `scripts/build.sh` line 408; `scripts/build.ps1` line 683 | D11; the wording a draft |
| The description linked into `SETUP.EXE` | `RDC USB for DOS Setup (RDC)` | `scripts/build.sh` and `scripts/build.ps1` | D11; the wording is a draft |
| The description linked into `RDCUTR16.EXE` | `RDCUTR16 USB Tree for Windows 3.x (RDC)` | `scripts/build.sh` line 512; `scripts/build.ps1` line 816 | D11; the wording a draft |
| The description linked into both enhanced-mode VxDs | `RDCU USB enhanced mode (RDC)` | `scripts/build-win386.py` | D11; the wording a draft |
| The description linked into `RDCUCOMM.DRV` | `RDCUCOMM communications driver for Windows 3.x (RDC)` | `scripts/build.sh` and `scripts/build.ps1` | D11; the wording is a draft |
| The description linked into `RDCUCMT.EXE` | `RDCUCMT communications comparison program for Windows 3.x (RDC)` | `scripts/build.sh` and `scripts/build.ps1` | The wording is a draft |
| The mouse's description kept in `SYSTEM.INI` | `USB mouse with wheel (RDC)` | `src/installer/rdcuedit.h` line 29 | Question 134 |
| The titles of the programs | `RDC <program> <version>`: `RDC USB Tree`, `RDC Camera Viewer`, `RDC USB Volume Control`, `RDC USB Wheel Helper`, `RDC COMM Test` | `src/wintools/rdcutitl.h` | The maintainers' rule; in place of question 653's `USB Tree (RDC)` |
| The Program Manager group | `RDC USB` | `src/installer/rdcuedit.h` line 24 | Question 634; the words are drafts |

`OEMSETUP.INF` is the only built file that names the provider. The Windows 95
INF files (below) name it in their `Provider=` line when they are built. The
words also stand in the holder line `Copyright (c) 2026 Retro Driver
Consortium.` in `LICENSE-docs.md`, in `README.md` and at the head of the test programs' assembly (as
`tests/dos-host/barhi.asm` line 5), which name the holder (D39), not the
provider.

## The files the build makes

| Name | What it is | Built or copied by | In the installation |
|---|---|---|---|
| `RDCUDOS.SYS` | The DOS driver | `scripts/build.sh` line 268 | The package, required |
| `RDCUCORE.BIN` | The 32-bit core image | `scripts/build.sh` line 325 | The package, required |
| `RDCUDOX.SYS` | The program that finishes at the next start what the Windows 3.x window prepared (record 0053, section 12); draft name, one letter from `RDCUDOS.SYS` on purpose. D6 and rdc-usb-windows's `docs/names-to-avoid.md` show no collision | `out/dos`, the download's `DOS` folder | Written into the installation folder by an update made in the window, with its orders in it; gone after the next start |
| `RDCUCD.SYS` | The CD device for MSCDEX | `scripts/build.sh` line 273 | The package |
| `RDCUWAPI.COM` | WINUSB's programming interface for the driver | `scripts/build.sh` line 276 | The package, where the folder holds it |
| `RDCUMOUS.DRV` | The Windows 3.x mouse driver | `scripts/build.sh` line 373 | The package, copied into Windows |
| `RDCUWHL.EXE` | The wheel helper | `scripts/build.sh` line 395 | The package |
| `SETUP.EXE` | The Windows 3.x front end of the installer (record 0053), a generic name on purpose, only at the top of the download and never installed | Both builds link it into `out/win` | The download only |
| `RDCUGRP.EXE` | The Program Manager group helper | `scripts/build.sh` line 406 | The package |
| `RDCUINS.EXE` | The installer (question 129) | `scripts/build.sh` line 428 | The package's installer |
| `RDCUUNI.EXE` | The uninstaller (question 129) | `scripts/build.sh` line 428 | The package |
| `RDCUTRDO.EXE` | The DOS tool | `scripts/build.sh` line 457 | The package |
| `RDCUBNCH.EXE` | The disk read benchmark | `scripts/build.sh` line 477 | The package |
| `RDCUSERP.EXE` | The DOS serial port and rate view (question 1175, record 0047). D6 and rdc-usb-windows's `docs/names-to-avoid.md` show no collision. `RDCUPORT.PDR` keeps its own module name. | Both builds link it into `out/dos` | Build output |
| `RDCUXFER.EXE` | The generic USB transfer tool (question 1138 and record 0045, section 7; no collision in the D6 findings or `docs/names-to-avoid.md` in rdc-usb-windows) | Both builds link it into `out/dos` | Build output |
| `RDCUTR16.EXE` | The USB Tree | `scripts/build.sh` line 510 | The package |
| `RDCUMKB.EXE` | The maker of a start floppy or partition | `scripts/build.sh` line 561 | The package |
| `RDCUBOOT.BIN` | The loader | `scripts/build.sh` line 539, copied at 567 | The package |
| `RDCUBS.BIN` | The boot sector | `scripts/build.sh` line 532 | Carried in `RDCUMKB.EXE`; not installed |
| `RDCUCOMM.DRV` | The Windows 3.x communications driver | Both builds link it into `out/win` | Installed with `RDCUINS /COMM` into Windows' `SYSTEM` folder (record 0016, step 7g) |
| `RDCUCSV.EXE` | The Windows 3.x COMM service task | Both builds link it into `out/win` and stage it beside `RDCUINS.EXE` | Installed with `RDCUINS /COMM` beside `RDCUCOMM.DRV` (record 0016, section 14.14) |
| `RDCUCMT.EXE` | The Windows 3.x communications comparison program | Both builds link it into `out/win` | Test program, step 7f |
| `RDCUENH.386` | The Windows 3.1x enhanced mode VxD | Both builds link it into `out/win` | Not installed yet |
| `RDCUW30.386` | The Windows 3.0 enhanced mode VxD, draft name (record 0010, section 19.1) | Both builds link it into `out/win` | Not installed yet |
| `RDCULAP.386` | The enhanced mode VxD for built-in devices, device id `6D42h`, DDB name `RDCULAP ` (record 0060) | `scripts/build-builtin-386.py` links it into `out/dos` | Installed by `RDCUINS`; `RDCULAP.SYS` offers it to Windows from its own folder |
| `RDCUENHB.386` | The Windows 3.1x enhanced mode VxD with the bridge for a separately installed Bluetooth stack (record 0054); module name `RDCUENH` | Copied from the build's second pair into `out/win` | Installed by `RDCUINS` |
| `RDCUW30B.386` | The same for Windows 3.0; module name `RDCUW30` | As above | Installed by `RDCUINS` |
| `RDCUBTB.386` | The VxD with device id 3D34h that such a stack calls (record 0054) | As above | Installed by `RDCUINS`; loaded only where `SYSTEM.INI` names it |
| `OEMSETUP.INF` | Windows Setup's file for `RDCUMOUS.DRV` | Both builds copy it into `out/win` | Not installed yet (task 6.5) |
| `MANUALS\INDEX.TXT` and `INSTALL`, `SWITCHES`, `DOS`, `BOOT`, `WINDOWS`, `SOUND`, `CAMERA`, `SERIAL`, `DOCKS`, `LIMITS` `.TXT` | The manuals, one file for a subject; the group's Read Me item opens `INDEX.TXT` | Listed in `scripts/rdcu-manual.py` | The package, in `MANUALS` (task 12.6) |
| `RDCULAP.SYS` | The DOS driver for built-in touch pads and touch screens (record 0058) | Both builds, `scripts/build-builtin.py` | The download's `dos` folder; Setup installs it where the part is chosen |
| `RDCULAP.BIN` | Its 32-bit core | As above | As above |
| `RDCULAPI.MOD` | Its module for I2C devices, loaded by the platform's `PLATDRV.SYS` | As above | As above |
| `RDCULAPC.EXE` | The touch screen calibration program (record 0062) | As above | As above |

`RDCULAP.INI` is the calibration file `RDCULAPC.EXE` writes beside
`RDCULAP.SYS`, and `RDCULAP.NEW` its staged copy (record 0062, section 5).

Each name in the table begins `rdcu`, case aside, and is 8.3, except
`OEMSETUP.INF`, which Windows Setup reads by that name (question 26).
The manuals are assembled from the pages into docs/using/manuals
(task 12.6).

The test build's outputs, under `out/dos/test`, are not installed:
`RDCUDOSF.SYS` (the driver with `RDCU_TEST_INITFAIL`) and the test programs
`TOOLTEST.EXE`, `BNCHTEST.EXE`, `TREETEST.EXE` and `MKBTEST.EXE`. The test
records name them.

`RDCUSBD.INI` holds the DOS driver's settings (design record 0050).
Setup keeps the first original as `RDCUSBD.RDU` and records the size and
checksum of its installed copy in `RDCUSBD.CRC`.

The download (roadmap task 12.10; design record 0048, sections 2 and 10.7)
is assembled by `scripts/rdcu-dist.py`, a script like `rdcu-package.py`
that is not shipped, as `rdc-usb-dos-<version>/` and
`rdc-usb-dos-<version>.zip`, the version `RDCU_PKG_VERSION` of
`src/installer/rdcuver.h` (record 0048, section 10.1). `rdcuver.h` meets
D6, D25 and 8.3; the recorded D6 findings and rdc-usb-windows'
`docs/names-to-avoid.md` list no collision for it. At the download's root,
beside `LICENSE`, `LICENSE-docs.md` and `SHA256.TXT`, are `readme.txt` and
`SETTINGS.TXT`, from `src/dist/readme.txt` and `src/dist/SETTINGS.TXT`
(their wording drafts), and the generated `NOTICE.TXT` and rdc-usb-core's
licence, unmodified apart from CRLF line ends, as `LICENSE-core.txt` (both
draft names, record 0048, section 2). The download's `dos/` also carries
`RDCUDIST.TXT` (draft name, record 0048, section 10.4), the list of the
release set's files with their sizes and CRC-32 that the script writes and
Setup reads, and `RDCUCSV.EXE` beside `RDCUCOMM.DRV` (section 10.7).
`RDCUDIST.TXT` meets D6, D25 and 8.3; the recorded D6 findings and
rdc-usb-windows' `docs/names-to-avoid.md`, whose media hold no name
beginning `rdcu`, list no collision for it.
Like `OEMSETUP.INF`, these root texts carry no `rdcu` prefix: they are named
as rdc-usb-windows' download names its own, and none is installed. The
host test is `tests/dist/disttest.py`.

## The names decided and not yet built

Record 0001, section 5.1, as question 27 decided it, each 8.3 and beginning
`rdcu`:

`RDCU95.VXD` (the Windows 95
VxD), `RDCUPORT.PDR` (the I/O supervisor port driver), `RDCUSND.DRV` (the
sound driver), `RDCUBEEP.DRV` (the Windows 3.0 sound driver), `RDCUCAM.EXE`
(the camera program), `RDCUMIX.EXE` (the mixer), `RDCUICON.DLL` (the Windows 95
class icons), `RDCUATST.EXE` (the sound test program), `RDCUSND.VOL` (the saved
mixer settings), and the Windows 95 INF files `RDCUUSB.INF`, `RDCUDSK.INF`,
`RDCUHID.INF`, `RDCUSND.INF`, `RDCUCAM.INF`, `RDCUSYS.INF`, `RDCUKBD.INF` and
`RDCUMOUS.INF`.

`RDCUW30F.COM` (record 0001, section 5.1) is not carried: question 3 leaves the
Windows 3.0 standard mode memory fix out.

The NVMe files of design record 0052, section 7 (questions 1119 and 1327,
answered by the maintainers), source files built into `RDCUDOS.SYS`'s image
and not shipped as files of their own: `src/nvme/rdcunvme.h`, `rdcunvh.h`,
`rdcunvc.c`, `rdcunvs.c` (the core's sequences, written new where the range
and dependency audit found rdc-nvmewin's too coupled), `rdcunvb.c`, `rdcunvg.h`
(the glue's state the block glue and the DOS host share) and `src/dos/rdcunvd.c`.

`RDCUSERP.EXE` is the DOS USB serial port and rate viewer (question 1175,
maintainers: "option (a)"; design record 0036, section 11.9).

## The files written at run time

| Name | What writes it | Decision |
|---|---|---|
| `RDCUAUD.VOL`, `RDCUAUD.TMP`, `RDCUAUD.BAK` | The DOS sound test's mixer settings, staged file and backup | Question 967 and design record 0035, section 13.7 |
| `RDCUhhhh.TMP`, `RDCUhhhh.BAK` | The DOS sound test's staged recording and backup, with four hexadecimal digits | Design record 0035, section 13.6 |
| `RDCUTREE.TXT` | The USB Tree's saved report, its default name | Question 653 |
| `RDCUBOOT.SAV` | The boot maker's kept boot sector, on the disk it changes | Question 754 |
| `RDCUINS.INI` | Setup's state file in the installation folder: `[RdcUsbSetup]` with `RdcUsbSetupVersion` and `RdcUsbSetupWindowsN`, `[RdcUsbWritten]` with the size and CRC-32 of each shared text file Setup edited, `[RdcUsbOriginals]`, `[RdcUsbGroupFiles]` and `[RdcUsbTries]`; written by Setup alone, last; not a driver setting. Draft name; D6, D25 and 8.3 met, no collision in the D6 findings or `docs/names-to-avoid.md` | Design record 0048, section 10.1 |
| `RDCUINS.LOG` | Setup's log in the installation folder: a line naming the version at the start of each run, and one line for each file copied or edited, each original kept and each Windows installation set up; the uninstaller adds its lines and removes it with the package's files (kept with `/K`). Draft name; D6, D25 and 8.3 met, no collision in the D6 findings or `docs/names-to-avoid.md` | Design record 0048, section 10.3 |
| `RDCUTX.PSG`, `RDCUTX.PS$` | The note that names Setup's staged package copies, at the boot drive's root, and the name it is written under. Draft names; D6, D25 and 8.3 met, no collision in the D6 findings or `docs/names-to-avoid.md` | Design record 0009, section 5.3 |
| `RDCUTX.SSG`, `RDCUTX.SS$` | The note that names the staged copy of Setup's state file, at the boot drive's root, and the name it is written under. Draft names; D6, D25 and 8.3 met, no collision in the D6 findings or `docs/names-to-avoid.md` | Design record 0048, section 10.1 |
| `RDCUTX.PKG`, `RDCUTX.PK$` | Uninstall's pending package directory and its staging file | Design record 0016, section 5.8 |
| `RDCUTX.FIN` | Uninstall's final executable cleanup record | Design record 0016, section 5.8 |
| `RDCUTX.KEP` | Uninstall's durable /K decision and package path | Design record 0016, section 5.8 |
| `CONFIG.RDU`, `AUTOEXEC.RDU`, `SYSTEM.RDU`, `WIN.RDU`, `PROGMAN.RDU`, `IOS.RDU` | The installer's kept originals, a file's own name with the extension `.RDU` | Question 131 |
| `C:\RDCUSB` | The directory the installer copies the package into | Question 130 |

Each file name is 8.3 and begins `rdcu` except the kept originals, whose base
names are those of the files Windows and DOS own; the directory is `RDCUSB`.

## The names inside the binaries

| Name | What it is | Where | Decision |
|---|---|---|---|
| `COMM` | The communications driver module name USER imports | `scripts/build.sh` and `scripts/build.ps1` | Design record 0016, section 5.2 |
| `RDCUSB ` | The block device header's name | `src/dos/rdcudos.asm` line 71 | Record 0001, section 5.2 (question 27) |
| `RDCUCD01` | The CD device's name for MSCDEX's `/D:` | `src/cdrom/rdcucd.asm` line 28 | Record 0001, section 5.2 (question 27) |
| `RDCI` | The core image's magic | `src/dos/rdcuent.asm` line 31 | Record 0001, section 5.2 (question 27) |
| `RDCB` | The public block's signature | `src/dos/rdcucall.inc` line 44 | Record 0001, section 5.2 (question 27) |
| `RDCUENH `, `RDCU95  ` | The VxD DDB names | `src/win386/rdcuent.asm` for both enhanced-mode links; Windows 95 pending | Record 0001, section 5.2 |
| `6D40h` | The VxD device id | `src/win386/rdcuent.asm` | Question 24 |
| `MOUSE`, `SOUND` | Module names Windows looks up | `RDCUMOUS.DRV` is built as `MOUSE` (`scripts/build.ps1` line 659); the sound driver is not built | Question 26 |
| `RDCUPORT` | Module name of the I/O supervisor port driver `RDCUPORT.PDR` | Not built | Record 0001, section 5.2 |
| `RDCUSND`, `RDCUICON` | Module names of the parts not yet built | Not built | Record 0001, section 5.2 |
| The multiplex id | Found at run time among `C0h` to `FFh`; no fixed name | `src/dos/rdcuinit.inc`, `rdcu_mx_find` (line 932); the handler in `src/dos/rdcumx.inc` line 10 | Question 24 |

One more name is written by the driver: the OEM name of the placeholder FAT
volume made for a partition DOS cannot read, `WINDRV  `, in
`src/common/rdcublk.c` (from WINUSB's `core/blk.c`, arrived unchanged). It is
not this repository's, and it is not in record 0001 section 5.2's list; it is
not a file or a setting name, and this list leaves it as it arrived. If it is
to be this repository's, `RDCUSB  ` is the name record 0001 section 5.2 gives
the same identity.

## The INI sections and their keys

| File | Section | Keys | Read or written by |
|---|---|---|---|
| `SYSTEM.INI` | `[RdcUsb]` | `RdcUsbOldMouse`, `RdcUsbOldMouseDesc` | The installer, keeping Windows' mouse driver and its description for the uninstaller (question 134) |
| `SYSTEM.INI` | `[RdcUsbComm]` | `RdcUsbOldComm` | The installer keeps the original `comm.drv` line or its absence for removal (record 0016, step 7g) |
| `WIN.INI` | `[RdcUsbWheel]` | `RdcUsbWheelLines`, `RdcUsbWheelInvert`, `RdcUsbXButtons`, `RdcUsbAutoScroll`, `RdcUsbAutoScrollSpeed`, `RdcUsbNoAutoScroll`, `RdcUsbMouseSpeed` | `RDCUWHL.EXE` reads them at its start; the installer writes the two it sets, and the USB Tree's Mouse speed dialog writes `RdcUsbMouseSpeed` (question 111) |
| `WIN.INI` | `[RdcUsbGroup]` | `RdcUsbGroupItems` | The installer writes the request, `RDCUGRP.EXE` reads it and takes the section out (record 0009, section 4.11) |

`RDCUINS /COMM` is the draft opt-in switch for the Windows 3.x communications
driver (question 430, record 0016, step 7g). It follows the install switch
form of `/STD` and `/WAPI`.

Each section begins `RdcUsb` and each key is the full setting name, as
question 1 decided (a) and (c). Record 0001 section 5.3 proposed
`[RdcUsbGroups]` with a `Links.` key for the program groups; the installer's
`[RdcUsbGroup]` with `RdcUsbGroupItems` is the name kept, under that rule
(record 0009, section 4.11).

The sections and keys Windows owns are kept, their values naming this
repository's files: `SYSTEM.INI` `[boot]` `comm.drv`, `[boot]` and `[boot.description]` `mouse.drv`
and, through `OEMSETUP.INF`'s VMD field, `[386Enh]` `mouse`; `WIN.INI`
`[windows]` `load` and `run`; `PROGMAN.INI` `[Groups]` and `[Settings]`
`Order`.

## The switches

Question 1 decided (f): the switches carry WINUSB's names where WINUSB has
one, so that a user of WINUSB finds them. `docs/using/dos-driver-switches.md`
holds the list and names the switches this driver has none of WINUSB's for:
`/NORTCCHK`, `/POOL:n`, `/MULTITT`, `/HC:list`, `/NOHC:list` and `/IRQ`.
`/XFERPOOL:n` is this driver's own name for the generic USB transfer reservation (record 0045).
`/RTC` and its forms `/RTC:A` and `/RTC:C` are this driver's too (record 0004).
`/NONVME` is this driver's own, with the setting `RdcUsbDosNoNvme` (record 0052,
section 11; question 1325); its text is a draft.
`/WIN`, `/NOVXD` and `/WINVXD:n` are the draft enhanced-mode switches
in design record 0010, sections 19.5 and 19.8.

No switch has a prefix, as question 1's answer has it.

## The programming interface

Question 1 decided (j): a new interface, with WINUSB's offered beside it. This
repository's names are the functions and errors beginning `RDCU_`, the
structures beginning `rdcu_` and the public block's signature `RDCB`, in
`src/include/rdcuapi.h` and `src/include/rdcuapi.inc`; `scripts/check-api.py`
holds the two files to one list. `RDCUWAPI.COM` answers WINUSB's interface for
programs written for WINUSB. The multiplex id is found at run time (question
24), so it has no fixed name; the VxD device id is `6D40h`.

## The checks

- `RDCUW30.386` has a seven-character base beginning `RDCU` and a
  three-character extension. It matches no name under D6, in
  rdc-usb-windows' `docs/names-to-avoid.md`, or in this repository before
  it was chosen.

- The prefix and 8.3: each of the 17 file names of "The files the build makes"
  and the 18 of "The names decided and not yet built" was measured: the
  length of its base and of its extension, and its first four letters. All are
  8.3. All begin `rdcu` except `OEMSETUP.INF`, which Windows Setup looks up by
  that name (question 26).
- The source files: of the 106 files tracked under `src/`, the 89 C, header,
  NASM and resource files each begin `rdcu` and are 8.3. The other 17 are the
  folder READMEs (14), `src/dos/core.commit` and `src/dos/class.commit` (the
  pins), and `src/installer/OEMSETUP.INF`; none is code and none is installed.
- D6's findings: one program, `RDCU.EXE`; no driver with a file name beginning
  `rdcu`; the prefix was changed from `rdc` to `rdcu` so that a name says RDC
  USB. No name here is `RDCU.EXE`, and every product name begins `rdcu`.
- rdc-usb-windows' `docs/names-to-avoid.md`: the names found are `RDCU.EXE`
  (the one name to avoid), `RDCHOST.DLL`, `RDCAMERADRIVER.DLL`,
  `RDCAMERADRIVER.INF`, `RDCAMERADRIVER.INF_LOC`, `RDCAMERAMEDIASOURCE.DLL`
  and `RDCPCI5.SYS`. No name on the media it read begins `rdcu`, so none of
  them equals a name here; and no name here equals a name it found. The media
  it lists under "Still to be read" remain to be read there.
- The provider and the suffix: every place where a built file or a driver
  names its maker is `Retro Driver Consortium` or the suffix ` (RDC)` on a
  name Windows shows; the tables above are the complete list of the places
  read.

These are readings of file names and strings on the build host; no guest was
run for them.

## How to check it again

From the root of a clone:

```
git ls-files src
git grep -n "Retro Driver Consortium"
git grep -n "(RDC)"
```

The first lists the source file names to count against 8.3 and the `rdcu`
prefix; the others list every place the provider and the suffix are written.
The names found on the media and in the driver packs are in rdc-usb-windows'
`docs/names-to-avoid.md`.

## What is not settled

- The names in the one download are task 12.4's check; the manual the group's
  Read Me item opens is not written yet (task 12.6).
- The wording of the descriptions, banners and log texts is the maintainers'.
- The names of the parts not yet built are decided (above); their module and
  DDB names are record 0001 section 5.2's.

The Phase 7 build inputs are `scripts/rdcucore.txt`, the controller source
inventory, and generated `rdcupin.inc`, which supplies both dependency
pins to the assemblies. The host test `tests/win386/rdcupkg.py` checks
the package and pin gates of record 0010, section 20.2, and
`tests/win386/locator.py` checks the generated `rdcuholoc.h` of its
section 21.6 against the assembled shell. Its name meets D6
and D25 and is absent from the list of names to avoid.
`docs/testing/rdcup7b.md` records the host build
gate readings.

The Phase 7 start caller is `src/vxd/rdcuvrun.c` (record 0010, section 22.6),
and `tests/win386/stopmod.c` with `stopalt.py` the host model of the stop
(section 22.8). The names meet D6 and D25 and are absent from the list of
names to avoid.
The Phase 7 disk source names `rdcuvfwd.c`, `rdcuvfwd.h`, `rdcuvdsk.c`,
`rdcuvdsk.h`, `rdcuvsto.c` and `rdcuplac.h` (design record 0010, sections 9 and 21) meet D6,
D25 and 8.3 and are absent from the list of names to avoid. The host model is
`tests/win386/diskmod.c` with `diskalt.py`; neither is built into a shipped file.
The Phase 7 input source names `rdcuvkbd.c`, `rdcuvkbd.h`, `rdcuvmou.c`
and `rdcuvmou.h` (design record 0010, sections 7, 8.2 and 20.8) meet D6,
D25 and 8.3. The recorded D6 findings and rdc-usb-windows'
`docs/names-to-avoid.md` list no collision for these names.
The Phase 7 input slice adds `rdcuvinp.c`, `rdcuvinp.h` and `rdcuvinb.c`
for the live input host and its service bindings, and `enhinlive.c` for its
host model (design record 0010, section 22.10). The three source names meet D6,
D25 and 8.3, and rdc-usb-windows' `docs/names-to-avoid.md` lists no
collision for them. `src/win386/rdcuvtim.c`, Windows 3.0's clock (section 22.7), meets the
same three and is absent from that list; `tests/win386/hostclk.c` is a host model's.
The Phase 7 release slice (design record 0010, section 20.9) names
`src/win386/rdcupsn.c`, the test-only probe of the poison images, which
meets D25 and 8.3 and is not shipped; rdc-usb-windows'
`docs/names-to-avoid.md` lists no collision for it, and no further D6
search was made for a file that is not shipped. Its build and test
files are `scripts/enhgate.txt`, the admission gate, and
`tests/win386/relgate.py`, `tests/win386/poisonmod.c` and
`tests/win386/poisonalt.py`, with the test records
`docs/testing/enh-second-start.md` and `docs/testing/enh-xhci-legs.md`;
none of them is shipped.
