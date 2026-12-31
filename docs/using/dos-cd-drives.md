# USB CD and DVD drives in DOS

Use `RDCUCD.SYS` with `RDCUDOS.SYS` to access a USB CD or DVD drive in DOS. MSCDEX on MS-DOS or SHSUCDX on FreeDOS assigns the drive letter.

## What loads it

To set up the drive manually, load the components in this order.

1. In `CONFIG.SYS` (or `FDCONFIG.SYS` if FreeDOS uses it), load `RDCUDOS.SYS` after the XMS driver, any V86 memory manager such as EMM386 or JEMM386, and any other block device drivers. Keep `RDCUCORE.BIN` in the same directory as `RDCUDOS.SYS`. Leave VCPI enabled in the V86 memory manager.
2. In the same file, load `RDCUCD.SYS` after `RDCUDOS.SYS`. Its device name is `RDCUCD01`.
3. In `AUTOEXEC.BAT` (or `FDAUTO.BAT` on FreeDOS), load MSCDEX or SHSUCDX with the device name `RDCUCD01`.

`CONFIG.SYS`:

```
DEVICE=C:\DOS\HIMEM.SYS
DEVICE=C:\RDCUSB\RDCUDOS.SYS
DEVICE=C:\RDCUSB\RDCUCD.SYS
LASTDRIVE=Z
```

`AUTOEXEC.BAT` on MS-DOS:

```
C:\DOS\MSCDEX.EXE /D:RDCUCD01 /L:F
```

At the end of `FDAUTO.BAT` on FreeDOS, add these two lines:

```
SHSUCDX /U
SHSUCDX /D:?FDCDX001,F /D:?RDCUCD01,F
```

FreeDOS 1.4 already loads SHSUCDX for the computer's own CD drive, so the first line unloads it and the second loads it again with both drives. The computer's CD drive gets `F:` and the USB CD drive the next letter; where only one of the two is there, it gets `F:`. A drive that is not there is passed over without a message. If the USB drive gets no letter, look for `RDCUCD01` in the list that SHSUCDX prints.

`RDCUCD.SYS` must come after `RDCUDOS.SYS`: without the driver loaded and serving, it prints a message and does not stay. When it loads it prints the number of USB CD and DVD drives found and the number of units it made.

See [what Setup writes](#what-the-installer-writes) for automatic configuration.
On FreeDOS, Setup writes the `CONFIG.SYS` lines into `FDCONFIG.SYS` where it
exists. It does not add SHSUCDX: add the two lines above yourself.

## The switch of RDCUCD.SYS

| Switch | What it does |
|---|---|
| `/N:n` | Makes `n` units, 1 to 8: one drive letter each. Without it, as many units as USB CD and DVD drives are plugged in when the computer starts, at least one |

MSCDEX and SHSUCDX give the letters when they load, and the number of units is fixed then. A drive plugged in later takes a unit that is free; give `/N:2` or more if you plug in more drives than were there at the start. A unit with no drive reports an open door and no disc. Reads return "not ready".

## The letter: /L: past the reserved letters

`RDCUDOS.SYS` reserves drive letters for USB disks (two, or `n` with its switch `/R:n`), right after the drives DOS already has (more when removable USB disks present at the start have more partitions; the driver lists the letters when it loads). A reserved letter with no disk in it is hidden, so MSCDEX and SHSUCDX would see it as free and may take it; a USB disk that comes later may then have no letter. Give the CD its letters past the reserved ones:

1. Count the drives DOS has before `RDCUDOS.SYS` loads: `A:` and `B:` for the floppy drives (always two), then each hard disk partition and each drive of a driver that the startup configuration loads earlier.
2. Add the letters `RDCUDOS.SYS` reserves: two, or the `n` of `/R:n`. It reserves more when the USB disks plugged in at the start have more partitions; it lists the letters it reserved when it loads.
3. Set the CD's first letter to the next one. Use `/L:` for MSCDEX or the letter after the comma for SHSUCDX.

For example, with `A:`, `B:` and one hard disk `C:`, the driver reserves `D:` and `E:`, and the CD takes `F:`: `MSCDEX.EXE /D:RDCUCD01 /L:F`. With `/R:4` it reserves `D:` to `G:`, and the CD takes `H:`.

`LASTDRIVE` in the active startup configuration must reach the CD's letters: `LASTDRIVE=Z` leaves room for all of them. Without it MSCDEX may say there are not enough drive letters.

Another CD drive's driver (an IDE or SATA drive) can share the line: `MSCDEX.EXE /D:MSCD001 /D:RDCUCD01 /L:F` gives the first device's drives the first letters from `F:` and the USB drives the letters after them.

## What the installer writes

When it finds `RDCUCD.SYS` in the installation directory, Setup can add the CD driver and set `LASTDRIVE` in eligible `CONFIG.SYS` configurations on MS-DOS or FreeDOS. It can also set up MSCDEX in `AUTOEXEC.BAT` if Setup detects no Windows 95, 98 or ME installation from the DOS startup disk.
On FreeDOS, `FDCONFIG.SYS` and `FDAUTO.BAT` take the place of `CONFIG.SYS`
and `AUTOEXEC.BAT` where they exist. Setup adds no CD line where a menu line
with a number already loads `RDCUCD.SYS`.

- `DEVICE=...\RDCUCD.SYS` right after the line of `RDCUDOS.SYS`, keeping the `/N:n` of an earlier line of it.
- `LASTDRIVE=Z` before the first menu block, where `CONFIG.SYS` has no `LASTDRIVE` line. A `LASTDRIVE` line that is there is kept; the installer warns where it is too low for the CD's letter.
- In `AUTOEXEC.BAT`, the installer adds `/D:RDCUCD01` to the first MSCDEX line. If none exists, it adds one before `SMARTDRV` or Windows' start. If there is no MSCDEX line and Setup cannot find `MSCDEX.EXE` in the boot drive's `DOS` directory or on the `PATH`, it warns and skips that edit.
- The installer adds `/L:` if a letter is available after the USB disk reservation, based on the drives DOS has during Setup, the driver's own letters if it is loaded, and the drives of disk drivers loaded after it. If these reach `Z:`, Setup warns and adds no `/L:`. It keeps an existing `/L:` and warns if that letter belongs to the USB disk reservation or to such a drive.

For MS-DOS mode with Windows 95 or 98 installed:

1. In MS-DOS mode, run `DOS\RDCUINS /DOS` from the download to add the DOS driver and CD device to `CONFIG.SYS`. Setup skips the MSCDEX edit in `AUTOEXEC.BAT`.
2. In `DOSSTART.BAT`, load MSCDEX with `/D:RDCUCD01`. Choose its
   `/L:` letter using the [reserved-letter instructions](#the-letter-l-past-the-reserved-letters)
   above.

Windows ME has no MS-DOS mode and does not load real-mode drivers from `CONFIG.SYS`. To use the DOS drivers on that system, boot MS-DOS 8.0 from the Windows ME startup disk and follow the manual setup steps above.

The installer counts the letters for the menu item of `CONFIG.SYS` it runs in. Where the menu items of a multi-configuration `CONFIG.SYS` load other drivers that make drive letters before `RDCUDOS.SYS`, check the `/L:` letter for each of them. The uninstaller, `RDCUUNI.EXE`, takes out what the installer wrote. For entries you added by hand, see [running the uninstaller](dos-driver-install.md#running-the-uninstaller).

## Limits

- **When Windows runs.** In Windows 3.x's real and standard modes, and in MS-DOS mode, the CD drives are served. In 386 enhanced mode of Windows 3.0, 3.1 and Windows for Workgroups 3.11 they are served too: a CD or DVD drive that had a letter from MSCDEX keeps it. Without the enhanced mode driver (`/NOVXD`, or no `/WINVXD`), and while Windows 95, 98 or ME runs, CD reads return "drive not ready".
- **SHSUCDX inside Windows.** With SHSUCDX instead of MSCDEX, a disc changed while Windows runs may still be listed as the old one. This is how SHSUCDX behaves, with an IDE CD drive too.
- **Drives and disks together.** USB CD and DVD drives and USB disks share the driver's places for storage devices, four by default: if four USB disks already occupy those slots, a CD drive must wait for a free slot. The CD device can reserve up to eight units, one per drive, within the shared storage limit.
- **The units are fixed** when MSCDEX or SHSUCDX load; see `/N:n` above.
- **The volume.** A program's change of the audio volume (audio channel control) is accepted and does nothing.
- **A drive unplugged during a read.** A read already in progress may take tens of seconds to fail because the driver waits for the storage command to finish or time out. DOS then reports a drive error.
- **The reserved letters.** Without `/L:` past the reserved letters, MSCDEX or SHSUCDX may take a reserved letter, and that USB disk letter is then lost until the computer is restarted (above).

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL DOS.TXT 3 -->
```text
USB CD and DVD drives in DOS
----------------------------

A USB CD or DVD drive is read in DOS by the CD device RDCUCD.SYS, after
the DOS driver, and MSCDEX (MS-DOS) or SHSUCDX (FreeDOS), which give the
drive its letter.

What loads it

  1. Load RDCUDOS.SYS after XMS, any V86 manager and earlier block
     drivers. Keep RDCUCORE.BIN beside it.
  2. Load RDCUCD.SYS after RDCUDOS.SYS in the same startup file.
  3. Load MSCDEX or SHSUCDX with the CD device name RDCUCD01.

CONFIG.SYS:

  DEVICE=C:\DOS\HIMEM.SYS
  DEVICE=C:\RDCUSB\RDCUDOS.SYS
  DEVICE=C:\RDCUSB\RDCUCD.SYS
  LASTDRIVE=Z

AUTOEXEC.BAT on MS-DOS:

  C:\DOS\MSCDEX.EXE /D:RDCUCD01 /L:F

At the end of FDAUTO.BAT on FreeDOS, add these two lines:

  SHSUCDX /U
  SHSUCDX /D:?FDCDX001,F /D:?RDCUCD01,F

FreeDOS 1.4 already loads SHSUCDX for the computer's own CD drive, so the
first line unloads it and the second loads it again with both drives. The
computer's CD drive gets F: and the USB CD drive the next letter; where
only one of the two is there, it gets F:. A drive that is not there is
passed over without a message. If the USB drive gets no letter, look for
RDCUCD01 in the list that SHSUCDX prints.

RDCUCD.SYS exits with a message if RDCUDOS.SYS is not serving. Setup
adds the CD device to CONFIG.SYS if RDCUCD.SYS is installed. It updates an
MSCDEX line or adds one if it finds MSCDEX.EXE.

On Windows 95, 98 or ME, Setup skips the MSCDEX edit even with /DOS.
For Windows 95 or 98 MS-DOS mode, put the MSCDEX line in DOSSTART.BAT
with /D:RDCUCD01 and /L: as described below.
Windows ME has no MS-DOS mode.

On FreeDOS, Setup writes the CONFIG.SYS lines into FDCONFIG.SYS where it
exists. It does not add SHSUCDX: add the two lines above yourself.

The switch of RDCUCD.SYS

/N:n
  Makes n units, 1 to 8: one drive letter each. Without it, as many units
  as USB CD and DVD drives are plugged in when the computer starts, at
  least one.

The letter: /L: past the reserved letters

RDCUDOS.SYS reserves drive letters for USB disks (two, or n with its
switch /R:n), right after the drives DOS already has. A reserved letter
with no disk in it is hidden, so MSCDEX and SHSUCDX would see it as free
and may take it; a USB disk that comes later may then have no letter. Give
the CD its letters past the reserved ones:

  1. Count the drives DOS has before RDCUDOS.SYS loads: A: and B: for
     the floppy drives, then the hard disk partitions and any drives
     from drivers CONFIG.SYS loads earlier.
  2. Add the reserved letters listed by RDCUDOS.SYS at load time.
  3. Set the next letter with /L: for MSCDEX, or after the comma for
     SHSUCDX.

For example, with A:, B: and one hard disk C:, the driver reserves D: and
E:, and the CD takes F: (MSCDEX.EXE /D:RDCUCD01 /L:F). With /R:4 it
reserves D: to G:, and the CD takes H:.


```
<!-- /MANUAL -->
