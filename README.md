# rdc-usb-dos

rdc-usb-dos is a set of USB drivers, with an installer and tools, for UHCI and OHCI (USB 1.x), EHCI (USB 2.0) and xHCI (USB 3.x) controllers, and for USB devices on Thunderbolt and USB4 docks.

RDC USB DOS is at the alpha stage. This is a community project with AI assistance, so expect bugs, and back up your data first.

<table>
<tr>
<td width="100%" valign="top"><img src="docs/using/images/usb-tree-wfw311.png" alt="Photo of a monitor: RDC USB Tree in Windows for Workgroups 3.11 lists an EHCI, four UHCI and an xHCI controller, with a USB mouse, a USB stick and a hub, and the details of the stick." width="100%"><br>RDC USB Tree in Windows for Workgroups 3.11 on a real PC: a USB 3 stick at 5 Gbit/s on an xHCI controller, with drive letters D: and E:, and a USB mouse.</td>
</tr>
</table>

It runs on:

* MS-DOS 5.0 to 8.0, including the MS-DOS mode of Windows 95 and 98
* FreeDOS
* Windows 1.0x and 2.x, except Windows/386 2.x
* Windows 3.0, 3.1 and 3.11, and Windows for Workgroups 3.11, in every mode they start in

Supported:

- Keyboards, mice (with wheel), tablets and touch screens
- Sticks, hard disks and USB card readers, as DOS drive letters
- UAS (USB Attached SCSI) drives, at USB 2.0 speed
- CD and DVD drives, with MSCDEX or SHSUCDX
- Serial adapters: CDC ACM, FTDI, PL2303, CP210x and CH34x
- USB sound and MIDI devices
- Cameras
- Hubs
- USB devices on Thunderbolt and USB4 docks (experimental)

It can also start DOS from a USB disk that the BIOS cannot start.

Not every device works in every Windows mode: see [What works on which system](#what-works-on-which-system).

For Windows 95 and later and Windows NT, use [rdc-usb-windows](https://github.com/Retro-Driver-Consortium/rdc-usb-windows).

**Contents:** [Motivation](#motivation) - [Screenshots](#screenshots) - [What works on which system](#what-works-on-which-system) - [Installation](#installation) - [Switches](#switches) - [Programs and tools](#programs-and-tools) - [Programming interface](#programming-interface) - [Reporting a bug](#reporting-a-bug) - [Known limitations](#known-limitations) - [Planned](#planned) - [Architecture](#architecture) - [Building](#building) - [Repository layout](#repository-layout) - [Documentation](#documentation) - [AI usage](#ai-usage) - [Credits](#credits) - [Licence](#licence)

## Motivation

The project started from [WINUSB](https://github.com/ages2001/WINUSB/) and takes elements from [xHCI98](https://github.com/yeokm1/xhci98/).

## Screenshots

<table>
<tr>
<td width="50%" valign="top"><img src="docs/using/images/setup-parts.png" alt="RDC USB for DOS Setup, list of optional parts." width="100%"><br>Setup: choose the optional parts.</td>
<td width="50%" valign="top"><img src="docs/using/images/setup-complete.png" alt="Setup is complete: the files copied and the lines written to CONFIG.SYS and AUTOEXEC.BAT." width="100%"><br>Setup shows what it changed.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/using/images/driver-start.png" alt="DOS start messages of the driver: the USB devices found and the stick as drive E:." width="100%"><br>The driver at DOS start: the USB stick gets a drive letter.</td>
<td width="50%" valign="top"><img src="docs/using/images/usb-tool.png" alt="Output of RDCUTRDO in DOS: one controller, a USB disk as drive E: and a USB mouse." width="100%"><br>RDCUTRDO lists controllers, disks, drive letters and devices.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/using/images/win31-file-manager.png" alt="File Manager on Windows 3.1 showing the folders and files of the USB stick E:." width="100%"><br>Windows 3.1 in 386 enhanced mode: a USB stick in File Manager.</td>
<td width="50%" valign="top"><img src="docs/using/images/win31-usb-tree.png" alt="RDC USB Tree on Windows 3.1: the controller, the stick and the mouse, with the disk details." width="100%"><br>The USB Tree in Windows 3.1.</td>
</tr>
</table>

## What works on which system

<!-- matrix -->

| Feature | DOS | Windows 1 and 2 | 3.0 real | 3.0 standard | 3.1 standard | 3.0 enhanced | 3.1 and 3.11 enhanced |
|---|---|---|---|---|---|---|---|
| Keyboards | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Mice | Yes | Part <sup>1</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> |
| Mouse wheel | Yes | Part <sup>2</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> |
| Tablets | Yes | Part <sup>4</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> | Yes <sup>3</sup> |
| Disks and sticks | Yes | Yes | Yes | Yes | Yes | Yes <sup>5</sup> | Yes <sup>5</sup> |
| UAS drives | Yes <sup>6</sup> | Yes <sup>6</sup> | Yes <sup>6</sup> | Yes <sup>6</sup> | Yes <sup>6</sup> | No <sup>5</sup> | No <sup>5</sup> |
| CD and DVD drives | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> | Yes <sup>7</sup> |
| Starting from a USB disk | Yes | Yes | Yes | Yes | Yes | No <sup>8</sup> | No <sup>8</sup> |
| Safe removal | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Serial ports | Yes | Part <sup>4</sup> | Yes <sup>9</sup> | Part <sup>4</sup> | Yes <sup>9</sup> | Part <sup>4</sup> | Part <sup>4</sup> |
| Sound | Yes <sup>10</sup> | Part <sup>4</sup> | Part <sup>11</sup> | Part <sup>11</sup> | Yes <sup>11</sup> | Part <sup>16</sup> | Yes <sup>16</sup> |
| MIDI | Yes | Part <sup>4</sup> | Part <sup>11</sup> | Part <sup>11</sup> | Yes <sup>11</sup> | Part <sup>16</sup> | Yes <sup>16</sup> |
| Cameras | Yes | Part <sup>4</sup> | Yes | Yes | Yes | Yes | Yes |
| Thunderbolt and USB4 docks | Yes <sup>12</sup> | Yes <sup>12</sup> | Yes <sup>12</sup> | Yes <sup>12</sup> | Yes <sup>12</sup> | No | No |
| Your own USB transfers | Yes | Part <sup>4</sup> | Yes | Yes | Yes | No | No |
| WINUSB programs' interface | Part <sup>15</sup> | Part <sup>4</sup> | Part <sup>15</sup> | Part <sup>15</sup> | Part <sup>15</sup> | Part <sup>13</sup> | Part <sup>13</sup> |
| USB Tree | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| WINAUDIO/AUDIOWIN sound on a USB device | Yes | Part <sup>4</sup> | Part <sup>4</sup> | No <sup>14</sup> | Yes | No | No |

1. Windows 2.03's pointer follows a USB mouse; Windows 1.04 shows none with only a USB mouse.
2. The wheel types cursor keys.
3. With RDCUMOUS.DRV and, for the wheel, RDCUWHL.EXE. Setup can set both up.
4. For DOS programs only.
5. Over Bulk-Only. A drive that has only UAS is not served in this mode.
6. At high speed, on EHCI and xHCI controllers.
7. Load RDCUCD.SYS and MSCDEX or SHSUCDX in DOS, before Windows starts.
8. Windows is not started in this mode from a USB disk the driver serves.
9. With the communications driver (Setup's /COMM).
10. For programs written for this driver. Sound Blaster programs need WINAUDIO/AUDIOWIN.
11. Wave and MIDI: standard mode, Windows 3.1 or 3.0 with the Multimedia Extensions (/STD). Else 3.0 has beeps, synthesizer voices and, in real mode, system sounds.
12. The USB devices on the dock only.
13. The driver's status, the USB tree, disks and safe removal.
14. WINAUDIO/AUDIOWIN cannot run Windows 3.0 in standard mode.
15. Through RDCUWAPI.COM, without WINUSB's transfer and raw write calls.
16. With the Sound and MIDI part chosen in Setup. Windows 3.0 needs the Multimedia Extensions.

Serial ports, sound, MIDI, cameras, Thunderbolt and USB4, your own transfers and Bluetooth are parts you choose in Setup.

<!-- /matrix -->

## Installation

### Downloads

The release ZIP is `rdc-usb-dos-<version>.zip`.

### Requirements

You need a 386 or later with PCI, 8 MB of memory or more (the PC should have 16 MB for USB in Windows 3.x 386 enhanced mode), and an XMS driver such as HIMEM.SYS.

### Install with Setup

In Windows 3.0, 3.1 or 3.11, run `SETUP.EXE` in the top folder of the download ([Installing from Windows 3.x](docs/using/dos-driver-install.md#installing-from-windows-3x)). In DOS:

1. Extract the whole archive with its folders. Exit Windows to DOS and remove any other DOS USB driver.
2. From the top folder of the download, run `DOS\RDCUINS.EXE`. In Windows 3.0, 3.1 or 3.11 you can run `SETUP.EXE` instead.

   ```
   RDCUINS [directory] [/W:windir] [/ALL] [/NOWIN] [/STD] [/DOS] [/WAPI] [/COMM] [/SHOW] [/CHOICES] [/Y] [/Q] [/PLAIN] [/PARTS:list] [/SET:Name=value] [/O switches...] [/?]
   ```

3. Follow the Setup prompts. Setup copies the files to `\RDCUSB` on the drive the computer started from, or to `directory`, writes the driver's line in eligible configurations of `CONFIG.SYS` (on FreeDOS, `FDCONFIG.SYS` where it is used) that load an XMS driver, and sets up the applicable Windows installations, 386 enhanced mode included. If Setup detects Windows 95, 98 or ME from the DOS startup disk, it writes the driver's line only with `/DOS`. Windows ME does not load it. `/STD` also sets up the sound drivers for real and standard mode. For a Windows you also start in 386 enhanced mode, leave it off and choose the Sound and MIDI part.
4. For USB CD or DVD drives in the MS-DOS mode of Windows 95 or 98, load MSCDEX in `DOSSTART.BAT` with `/D:RDCUCD01` and use `/L:` to select a drive letter past those reserved for USB disks. See [USB CD and DVD drives in DOS](docs/using/dos-cd-drives.md).
5. Restart into a DOS configuration that loads the driver. On Windows ME, boot from a DOS startup disk configured to load it.

Details, and what the installer changes and keeps: [docs/using/dos-driver-install.md](docs/using/dos-driver-install.md). USB CD and DVD drives: [docs/using/dos-cd-drives.md](docs/using/dos-cd-drives.md). Starting DOS from a USB disk: [docs/using/dos-usb-boot.md](docs/using/dos-usb-boot.md). The Windows 3.x mouse driver by hand: [docs/using/win3-mouse.md](docs/using/win3-mouse.md).

### Installing by hand

1. Copy `RDCUDOS.SYS` and `RDCUCORE.BIN` to the same directory, such as `C:\RDCUSB`.
2. Add the driver's line in `CONFIG.SYS` (or `FDCONFIG.SYS` if FreeDOS uses it) after the XMS driver, memory manager and other block device drivers. If the memory manager starts DOS in virtual 8086 mode, leave VCPI enabled.

   ```
   DEVICE=C:\RDCUSB\RDCUDOS.SYS
   ```

3. For Windows in 386 enhanced mode, do the steps in [Installing by hand for 386 enhanced mode](docs/using/dos-driver-install.md#installing-by-hand-for-386-enhanced-mode).
4. Restart the computer to load the driver.

### Uninstalling

To remove a Setup installation:

1. Exit Windows. Undo any `LASTDRIVE` change you made by hand solely for the USB CD drive. Remove hand-added MSCDEX or SHSUCDX lines for `RDCUCD01` from the startup batch file where you added them (`AUTOEXEC.BAT`, `FDAUTO.BAT` or `DOSSTART.BAT`). If a command also serves other CD drives, remove only the `RDCUCD01` device option and leave the other devices in place.
   Remove any `RDCUWAPI.COM` command you added by hand to `FDAUTO.BAT` or `DOSSTART.BAT`.
2. Run `RDCUUNI.EXE` from DOS.
3. Review the changes and confirm removal at the prompt. Use `RDCUMKB d: /U` separately to undo a USB boot setup on drive `d:`.
4. Restart the computer to unload the driver.

## Switches

The driver reads its switches from its `DEVICE=` line in `CONFIG.SYS`, or in `FDCONFIG.SYS` if FreeDOS uses it. Most can also be set in `RDCUSBD.INI`; a switch on the line overrides the file.

The most useful switches:

| Switch | What it does |
|---|---|
| **Devices** | |
| `/R:n` | Reserves `n` drive letters for USB disks, 1 to 16. Default: 2, or more if the removable USB disks present at startup have more partitions, as far as letters up to Z are free |
| `/SPEED:n` | Pointer speed of USB mice in percent, 25 to 400. Default: 100 |
| `/COM:n` | COM number from which the USB serial ports are numbered, 1 to 8. Default: 1. Numbers of COM1 to COM4 that the BIOS already uses are skipped. The driver serves up to two of them through INT 14h (BIOS and FOSSIL functions) |
| `/NOHID`, `/NOMSC`, `/NOSER`, `/NOSND`, `/NOCAM` | Leaves alone: keyboards, mice and tablets; disks and sticks; serial adapters; sound and MIDI; cameras |
| `/NOKBC` | Sends no keys or mouse data to the keyboard controller. USB keyboards then do not type in DOS |
| `/MULTITT` | On EHCI controllers, uses a hub's translator for each port, where it has them |
| **Controllers** | |
| `/NOUHCI`, `/NOOHCI`, `/NOEHCI`, `/NOXHCI` | Leaves every controller of that type to the BIOS |
| `/HC:list`, `/NOHC:list` | Serves only the listed controllers, or all but the listed ones, by PCI location, for example `/HC:00:14.0`. An EHCI controller and its companions are chosen together: name the EHCI controller |
| `/NOROUTE` | Leaves the port routing of Intel xHCI controllers as found |
| **Interrupts and polling** | |
| `/IRQ` | Uses the controllers' interrupts alongside polling. This is the default |
| `/POLL` | Uses polling only |
| `/RTC`, `/NORTC` | `/RTC` offers extra polls from the clock chip when DOS allows them; `/NORTC` alone does not use the chip's interrupt. With `/NORTC`, keys can be lost on FreeDOS while FDAPM is loaded |
| `/NORTCCHK` | As `/NORTC`; on a 386 or 486 it also turns off the check for a program that speeds up the timer |
| **Thunderbolt and USB4 (experimental)** | |
| `/NOTB` | Leaves Thunderbolt and USB4 host interfaces alone |
| `/NOTBPCIE`, `/NOTBUSB` | The driver's own connection manager makes no PCI Express tunnels, or no USB 3 tunnels |
| `/PCIHP` | Watches hot-plug PCI Express ports even without a Thunderbolt or USB4 host |
| **Memory** | |
| `/POOL:n` | Memory for controllers and devices in KB, 1536 to 6720. Default: 3840. Without sound and cameras it is 1536, or 2560 with one xHCI controller; with two or more, or `/PCIHP`, it stays 3840 |
| `/XFERPOOL:n` | Memory for programs' own USB transfers in KB, 128 to 256. Default: 128. Where memory is short, the driver may do without it |
| **Messages and log** | |
| `/Q`, `/V` | Prints only errors while loading, or prints more details |
| `/D` | Adds debug lines to the log |
| `/S`, `/COM1` | Also writes the log on the screen, or sends it to the first serial port |

Every switch, with its range and effect: [The switches of the DOS driver](docs/using/dos-driver-switches.md). The settings file: [RDCUSBD.INI](docs/using/dos-settings-file.md). The sound settings file: [RDCUSND.VOL](docs/using/dos-sound.md).

## Programs and tools

| Program | What it is | Document |
|---|---|---|
| `RDCUTRDO.EXE` | The DOS tool: the driver's state, the USB tree, descriptors, controllers, disks, drive letters, the log; stops a USB storage device for removal | [dos-tool.md](docs/using/dos-tool.md) |
| `RDCUBNCH.EXE` | The disk read benchmark | [dos-benchmark.md](docs/using/dos-benchmark.md) |
| `RDCUSERP.EXE` | Lists USB serial ports and shows or changes their configured rates | [dos-serial-view.md](docs/using/dos-serial-view.md) |
| `RDCUWAPI.COM` | Lets programs written for WINUSB's programming interface work with this driver | [winusb-interface.md](docs/using/winusb-interface.md) |
| `RDCUDOS.SYS` generic programming interface (interface 0.13) | Control, bulk and interrupt transfers, queued reads, halt recovery and bulk throughput measurements for eligible unclaimed USB devices | [Generic USB transfers](docs/using/dos-usb-transfers.md) |
| `RDCUXFER.EXE` | Sends generic USB transfers from DOS. Requires interface 0.9 or later in major 0 | [dos-usb-transfers.md](docs/using/dos-usb-transfers.md) |
| `RDCUMKB.EXE` | Makes a floppy or partition start DOS from a USB disk | [dos-usb-boot.md](docs/using/dos-usb-boot.md) |
| `RDCUMOUS.DRV`, `RDCUWHL.EXE` | The Windows 3.x mouse driver and its wheel helper | [win3-mouse.md](docs/using/win3-mouse.md) |
| `RDCUCOMM.DRV` | The opt-in Windows 3.x communications driver | [win3-comm.md](docs/using/win3-comm.md) |
| `RDCUTR16.EXE` | The USB Tree for Windows 3.x | [usb-tree.md](docs/using/usb-tree.md) |
| `RDCUTR12.EXE` | The USB Tree for Windows 1.0x and 2.x | [usb-tree.md](docs/using/usb-tree.md) |
| `RDCUTRFS.EXE` | The USB Tree for DOS, full screen | [usb-tree.md](docs/using/usb-tree.md) |

## Programming interface

Your own program or driver can use the DOS driver: ask it about the USB devices, or talk to a device no class driver serves. Start with [the developer guide](docs/using/developer-guide.md). The headers are `src/include/rdcuapi.h` (C) and `src/include/rdcuapi.inc` (NASM).

## Reporting a bug

Give your DOS and Windows versions, the controller or device and what you did.

- For a driver problem, make it happen again, then run `RDCUTRDO /L > LOG.TXT` in the installation folder and attach `LOG.TXT`. Read it before you share it.
- For an install problem, attach `RDCUINS.LOG` from the installation folder.

More: [the driver's log](docs/using/dos-driver-switches.md#the-drivers-log) and [the USB Tree's report](docs/using/usb-tree.md#the-report). Known problems: [Known limits](docs/using/dos-driver-limits.md) and [Issues](docs/issues/README.md).

## Known limitations

- Support for Thunderbolt and USB4 docks is experimental.
- Removing a stick while DOS is writing to it, or before the driver stops it, can lose data still held by DOS or a disk cache.
- If you change USB sticks while Windows runs, drive letters can be different afterwards. Close all files before you change a stick, and check with DIR before you copy.
- 386 enhanced mode: do not use `FORMAT`, `DISKCOPY` or similar programs on USB drives.
- 386 enhanced mode: USB may not work after a suspend until you leave Windows or restart the computer.
- 386 enhanced mode: Windows cannot be started from a USB disk that the driver serves.
- Some USB 2.0 cameras may give no picture, most often in Windows 3.x 386 enhanced mode.
- [docs/using/dos-driver-limits.md](docs/using/dos-driver-limits.md) lists what the DOS driver does not do and what to do instead. For example, load the driver with `DEVICE=` if loading it high leaves it without a safe conventional-memory buffer and the BIOS disk reads fail.
- In 386 enhanced mode `RDCUMOUS.DRV` moves the pointer only with the enhanced mode driver loaded (`/WINVXD`), which Setup arranges.

[docs/using/release-notes.md](docs/using/release-notes.md) lists what this release contains.

## Planned

For the next release:

- NVMe drives in Thunderbolt and USB4 docks
- Thunderbolt and USB4 docks in Windows 3.x 386 enhanced mode
- UAS drives at USB 3 speed

Later:

- Built-in laptop touch pads and touch screens, and I2C keyboards
- USB floppy drives and printers

## Architecture

![rdc-usb-dos architecture](docs/architecture.svg)

The diagram shows how the drivers, Setup and the tools fit together on each system, and what comes from rdc-usb-function-drivers and rdc-usb-core. It is simplified: the conditions and exceptions are in [Known limits](docs/using/dos-driver-limits.md). The design decisions and the source layout: [Architecture](docs/architecture.md).

## Building

C and assembly for DOS and Windows 3.x, built with Open Watcom 2 (pinned to one build), NASM and Python 3; no C runtime goes into a driver. Toolchains go in the git-ignored `tools/` (`tools/README.md` lists each file's version and SHA-256). The cores of rdc-usb-core and rdc-usb-function-drivers are compiled from sibling checkouts (`..\rdc-usb-core`, `..\rdc-usb-function-drivers`, or `RDCU_CORE`, `RDCU_CLASS`).

```
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Target src
python3 scripts/build-linux.py --target src
```

The first builds on Windows, the second on Linux with the same targets, host tests and checks. The moved adapter and glue suites run only through `scripts/build.ps1`, with Open Watcom. Every build runs the text, settings, switches and import checks and the host tests, and stops on any failure; `-Target candidate` builds the unadapted WINUSB candidate. The build guide gives the [fresh local clone procedure](docs/build-and-test.md#setting-up-a-build-host). [scripts/README.md](scripts/README.md) describes each script.

## Repository layout

| Path | Contents |
|---|---|
| `src/include` | Interfaces shared by the drivers, the front ends and the tools |
| `src/common` | The part of the one body of code shared by every host |
| `src/adapt` | The adapter of the class-driver contract over rdc-usb-core, the class binding and the storage and HID glues |
| `src/dos` | The DOS driver (RDCUDOS.SYS, RDCUCORE.BIN) |
| `src/cdrom` | The CD device for MSCDEX (RDCUCD.SYS) |
| `src/boot` | The loader that starts DOS from a USB disk |
| `src/mouse` | The Windows 3.x mouse driver |
| `src/sound` | The Windows sound drivers (the Windows 3.0 sound driver is here) |
| `src/comm` | The Windows 3.x communications driver |
| `src/dostools` | DOS programs: the tool, the benchmark, the start disk maker, WINUSB's interface, the sound test program, the camera frame files |
| `src/wintools` | Windows programs: the USB Tree, the wheel helper, the mixer, the camera decoder and the COMM comparison program |
| `src/installer` | The installer and uninstaller, the program group helper, and the installation files |
| `src/vxd` | Shared VxD code |
| `src/win386` | The Windows 3.x 386 enhanced mode driver and companions |
| `tests/` | Host tests, guest scripts and rigs |
| `scripts/` | Build, check and packaging scripts |
| `candidate/` | WINUSB's files as they arrived, unadapted |
| `releases/` | What each published release contained |
| `docs/` | User documents, architecture, issues, build and test, test records, provenance |
| `external/`, `tools/` | Local reference mirrors and toolchains (git-ignored except a README) |
| `AGENTS.md` | Maintainer and AI agent guide |

## Documentation

Everything is under [docs/](docs/README.md).

- **Users.** [Using the drivers](docs/using/README.md), [Release notes](docs/using/release-notes.md)
- **Contributors.** [AGENTS.md](AGENTS.md) (the rules for working here), [Architecture](docs/architecture.md), [The names](docs/names.md), [Issues](docs/issues/README.md), [Build and test](docs/build-and-test.md)
- **Test records.** [Test records](docs/testing/README.md)
- **Source history.** [Legal and provenance](docs/legal-provenance.md)

## AI usage

This project is developed with substantial help from AI coding agents. Its developers direct the work and approve what goes in. [AGENTS.md](AGENTS.md)

## Credits

- **Yeo Kheng Meng**, co-developer. [@yeokm1](https://github.com/yeokm1)
- **Atakan Gesmeli**, co-developer. [@ages2001](https://github.com/ages2001)

## Licence

Copyright (c) 2026 Retro Driver Consortium.

The drivers and this repository's own tools are under the GNU General Public License version 2 or (at your option) any later version, SPDX `GPL-2.0-or-later`; the licence's text is in [LICENSE](LICENSE). The programming interface's two headers, `src/include/rdcuapi.h` and `src/include/rdcuapi.inc`, and the example programs in `docs/using/examples`, are under the Mozilla Public License 2.0, SPDX `MPL-2.0`, in [LICENSE-MPL](LICENSE-MPL), so that other programs may include and copy them. The range plan helper adapted from rdc-usb-core carries MPL-2.0 ([provenance](docs/legal-provenance.md#range-plan-helper-from-rdc-usb-core)).

The documentation of this repository is under the Creative Commons Attribution 4.0 International License, SPDX `CC-BY-4.0`, as [LICENSE-docs.md](LICENSE-docs.md) says.

rdc-usb-core, whose controller cores the drivers here are built on, is under the Mozilla Public License 2.0 (its `LICENSE`).

The code started from WINUSB, whose arrivals are recorded with their source and what changed in [docs/legal-provenance.md](docs/legal-provenance.md). Third-party documents and binaries are never tracked here.
