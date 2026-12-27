# WINUSB's programs on this driver, RDCUWAPI.COM

`RDCUWAPI.COM` lets DOS and Windows 3.x programs written for WINUSB's programming interface (such as WINUSB's `WININFO.EXE` and `USBTREE.EXE`) work with this repository's DOS driver, `RDCUDOS.SYS`. It is optional: this repository's own programs (`RDCUTRDO.EXE`, `RDCUBNCH.EXE`, the CD device and the Windows 3.x mouse driver) do not need it.

The compatibility interface excludes generic USB transfers.

## Loading it

1. Load `RDCUDOS.SYS` first.
2. Run `RDCUWAPI` from the DOS prompt or add it to `AUTOEXEC.BAT`.
   To have the installer add the line, run `RDCUINS /WAPI`. `SETUP.EXE` does
   not offer it; an update keeps a line that is there.

3. Setup skips the `AUTOEXEC.BAT` edit if it detects Windows 95, 98 or ME.
   On MS-DOS 7.x or 8.0, it checks whether the startup disk's `MSDOS.SYS`
   points to a Windows folder containing `SYSTEM\VMM32.VXD`.
   On Windows 95 or 98, load it by hand in MS-DOS mode. On Windows ME,
   boot from a DOS startup disk configured to load `RDCUDOS.SYS`, then
   run `RDCUWAPI` from the DOS prompt. On FreeDOS, Setup writes the line into
   `FDAUTO.BAT` where that file exists.

If the package contains `RDCUWAPI.COM`, the installer copies it into the
installation folder even without `/WAPI`. With `/WAPI` it adds a line
such as `C:\RDCUSB\RDCUWAPI.COM` after the opening `ECHO`, `REM` and
blank lines of `AUTOEXEC.BAT`, before programs such as Windows start.

If a line already loads it, the installer updates the path and keeps
the rest of the line, including `LH` and its switches. It does this even
on a later run without `/WAPI`, provided the installation folder contains
`RDCUWAPI.COM` and Setup detects no Windows 95, 98 or ME installation.
The uninstaller removes the lines from `AUTOEXEC.BAT` and `FDAUTO.BAT`. Remove
any line you added by hand to `DOSSTART.BAT`. By default the uninstaller
also deletes `RDCUWAPI.COM`.
Use `RDCUUNI /K` to keep the installed package files.

The program takes no switches and stays resident, using about 4.3 KB.
To unload it:

1. Remove its line from your startup batch file.

2. Restart DOS.

It does not load, and says why, where:

| Exit code | Why |
|---|---|
| 1 | WINUSB is loaded, or another program answers WINUSB's interface (INT 2Fh `D4h`). If WINUSB is loaded, its programs reach WINUSB itself. The RDC USB installer refuses to install over WINUSB |
| 2 | `RDCUDOS.SYS` is not loaded, or does not answer (a program has put back INT 2Fh, or its interface's version is not the one this program reads) |
| 3 | It is loaded already |

## What a WINUSB program then sees

A program written for WINUSB finds "WINUSB" and the USB devices, disks and drive letters of this driver. The DOS driver answers most calls. `RDCUWAPI.COM` gives its status in WINUSB's format with the DOS driver's build string. While Windows owns the controllers and no part of this driver serves them there, or the DOS driver stands aside, the status call uses saved information and device calls report that the core is unavailable. A WINUSB program can still display `WINUSB.SYS` as the driver name.

`RDCUTRDO.EXE` names this program ("RDCUWAPI.COM answers WINUSB's programming interface.") where it is loaded, and WINUSB where WINUSB is.

## Limits

- WINUSB's own Windows 3.x mouse driver, `WINMOUSE.DRV`, does not work through it: use this repository's `RDCUMOUS.DRV` (`win3-mouse.md`).
- WINUSB's Windows 3.x VxD is not answered: in 386 enhanced mode a WINUSB program reaches the DOS driver, which answers there only what the programmer reference lists under "In Windows 3.x 386 enhanced mode".
- Camera and sound calls are passed to the DOS driver. `RDCU_FN_AUD_VOLS` can read and set saved mixer records and return the path to `RDCUSND.VOL` (`dos-sound.md`).
- INT 2Fh `D4h` returns `RDCU_E_BADFN` for both generic transfer ranges
  (`0070h` through `007Fh` and `00A0h` through `00AFh`), even when the native
  DOS interface supports those transfers.
- The interface does not support WINUSB raw writes or populate the controller IRQ entries in WINUSB's control block. Thunderbolt and USB4 topology requests are passed to the DOS driver as function `0013h`, which reports no device if the driver serves no host interface.
