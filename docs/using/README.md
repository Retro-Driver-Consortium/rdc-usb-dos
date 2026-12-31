# Using the drivers

Documents for users: installation, switches and settings, release notes and known limitations.

- [The switches of the DOS driver](dos-driver-switches.md): what each switch on the driver's line in the active DOS boot configuration does.
- [The settings file of the DOS driver](dos-settings-file.md): `RDCUSBD.INI` beside `RDCUDOS.SYS`, its keys, how Setup writes it and how the switches on the driver's line override it.
- [Known limits of the DOS driver](dos-driver-limits.md): what the DOS driver does not do, the hardware and functions it does not carry at all, and what to do instead.
- [Built-in touch pads, touch screens and keyboards](dos-builtin-devices.md): `RDCULAP.SYS`, its switches, the calibration program `RDCULAPC.EXE` and the limits.
- [USB CD and DVD drives in DOS](dos-cd-drives.md): the DOS startup entries, how to assign CD drive letters past the reserved ones, and the limits.
- [Thunderbolt and USB4 docks in DOS](thunderbolt.md): supported dock devices, firmware settings, switches and limitations.
- [Installing and removing the DOS driver](dos-driver-install.md): `RDCUINS.EXE` and `RDCUUNI.EXE`, their switches, the Uninstall item, and what the installer changes and keeps.
- [The Windows 3.x mouse driver and the wheel helper](win3-mouse.md): setting them up by hand, what they do not do, and the helper's settings in `WIN.INI`.
- [The Windows 3.x communications driver](win3-comm.md): opt-in setup, the mode limits and removal.
- [The mouse in Windows 1 and 2](win12-mouse.md): the DOS mouse interface (INT 33h for DOS programs, and the pointing-device packets the DOS driver delivers to Windows 2.03's mouse driver), no file of Windows changed, and why the user picks a mouse in Windows Setup.
- [The sound settings file](dos-sound.md): `RDCUSND.VOL`, how `RDCUDOS.SYS` reads it and the device sections and keys the sound programs write.
- [Sound in DOS and in Windows 3.x](sound.md): the sound test and mixer programs, `RDCUSND.VOL`, Windows sound drivers and Setup. For DOS and Windows 3.x.
- [USB cameras in DOS and in Windows 3.x](cameras.md): the DOS tool's `/C` view, the Windows camera program and its switches, and the memory pool. For DOS and Windows 3.x.
- [The DOS tool](dos-tool.md): what `RDCUTRDO.EXE` shows, its switches and exit codes, and how it stops a USB storage device for removal, with examples of its output.
- [The disk read benchmark](dos-benchmark.md): what `RDCUBNCH.EXE` reads and measures, its switches and exit codes.
- [WINUSB's programs on this driver](winusb-interface.md): `RDCUWAPI.COM`, which lets programs written for WINUSB's programming interface work with the DOS driver: loading it, its exit codes and its limits.
- [The USB Tree](usb-tree.md): `RDCUTR16.EXE` for Windows 3.x, `RDCUTR12.EXE` for Windows 1.0x and 2.x, and `RDCUTRFS.EXE` for DOS. The guide covers the views, controls, safe removal and reports. It also covers mouse speed in the Windows editions, including the `WIN.INI` setting for Windows 3.x.
- [USB boot quick start](dos-usb-boot.md): the maker `RDCUMKB.EXE`, and the switches and settings of the loader's `RDCUBOOT.CFG`.
- [USB serial ports and rates](dos-serial-view.md): `RDCUSERP.EXE` lists the USB serial ports assigned by the DOS driver. Use it to view or change a port's configured rate.
- [Generic USB transfers](dos-usb-transfers.md): `RDCUXFER.EXE`, which sends a program's own control, bulk and interrupt transfers to a USB device no class driver serves; with [a programmer example](dos-usb-transfer-example.md) of the driver's interface 0.9.
- [Release notes](release-notes.md): supported systems, included files and limitations.
- [Release notes for 0.1.1.0](release-notes-0.1.1.0.md): the previous release.
- [Release notes for 0.1.0.0](release-notes-0.1.0.0.md).
- [USB boot requirements and reference](dos-boot.md): the maker `RDCUMKB.EXE` with its `/Y` and `/U`, the start floppy and partition forms, the loader's `RDCUBOOT.CFG`, and the limits.

## For program and driver authors

- [Writing a program or driver for the DOS driver](developer-guide.md): the interface of `RDCUDOS.SYS`, which header to take and a first program in C and in assembler.
- [Using the header in your project](integration.md): the licence of the headers, compilers and settings, versions, memory and calling rules.
- [Reference of the programming interface](api.md): every function, its arguments, results and status codes.

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL INDEX.TXT 1 -->
```text
RDC USB: the manuals of the DOS driver
======================================

Open a file with EDIT or Notepad. Setup copies the files to the MANUALS
folder under the driver's folder, for example C:\RDCUSB\MANUALS.

  INSTALL.TXT   What works on which system; installing and removing
  SWITCHES.TXT  The switches of the DOS driver and its log
  DOS.TXT       Disks, keyboards, mice, CD drives and the DOS programs
  BOOT.TXT      Starting DOS from a USB disk
  WINDOWS.TXT   The Windows 3.x mouse driver and the USB Tree
  SOUND.TXT     USB sound and MIDI
  CAMERA.TXT    USB cameras
  SERIAL.TXT    USB serial ports
  DOCKS.TXT     Thunderbolt and USB4 docks
  LIMITS.TXT    What the driver does not do; reporting a problem

SETTINGS.TXT in the download's top folder lists every switch and setting.
To write your own program or driver, see the DEV folder of the download.
```
<!-- /MANUAL -->

<!-- MANUAL LIMITS.TXT 2 -->
```text
Reporting a problem
-------------------

  1. If needed, use /COM1, /S or /D to send the log to a serial port,
     show it on the screen or add detail (see SWITCHES.TXT, "The driver's
     log").
  2. Save the log with RDCUTRDO /L > LOG.TXT or page it with
     RDCUTRDO /L | MORE. Other views show controllers, disks, drive
     letters and input devices (see DOS.TXT, "The DOS tool, RDCUTRDO.EXE").
```
<!-- /MANUAL -->
