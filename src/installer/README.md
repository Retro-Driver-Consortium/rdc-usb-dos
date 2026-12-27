# installer

The installer and uninstaller, run from DOS, and the installation files: `OEMSETUP.INF` for Windows Setup and the INF files of Windows 95 (roadmap Phase 4 and tasks 5.4, 6.5, 8.8, 9.4, 11.10). The folder name is proposed (`docs/architecture.md`, "The layout").

By design record 0009 (proposed; roadmap tasks 4.2, 4.3, 4.4 and 6.5), from WINUSB 1.2's `src/tools/winsetup.c` and `src/win/wingrp.c`, every line of them placed in `scripts/arrival/dos-ranges.json`:

| File | What it is |
|---|---|
| `rdcuedit.c`, `rdcuedit.h` | The editing of `CONFIG.SYS`, `AUTOEXEC.BAT`, `SYSTEM.INI` and `WIN.INI` as lines of text, with no DOS call: shared by the two programs and the host test (`tests/installer`) |
| `rdcuwins.c`, `rdcuwins.h` | The Windows installations the installer finds (design record 0009, sections 4.7 and 4.8): the kind of one from a directory's files and the version of its `SYSTEM\USER.EXE` (or its `WIN100.BIN` / `WIN200.BIN`), the name of each kind, the list with a directory kept once in any case, and the user's answer to which to set up, with no DOS call; the file reads, the drive and `PATH` scan and the console stay in `rdcusetu.c`. Shared by the two programs and `tests/installer/winstest.c` |
| `rdcuver.h` | The package version, `RDCU_PKG_VERSION` and its four numbers, the one constant Setup, the uninstaller and `scripts/rdcu-dist.py` read (design record 0048, section 10.1) |
| `rdcupkg.c`, `rdcupkg.h` | Setup's reading of the download's release set and of the other rdc packages (design record 0048, sections 10.4 and 10.5), with no DOS call: `RDCUDIST.TXT` read strictly, a file held to its entry, the identity `RDCUDOS.SYS` carries and the enhanced mode images and their module names held to it, rdc-winhid's `RDCHOWN.INI` and rdc-platform-drivers' `PLATOWN.LST`. Linked into both programs and `tests/installer/pkgtest.c` |
| `rdcusetu.c` | DOS's side: the files, the kept originals, the Windows installations found, the two `main`s, the uninstaller's list, its question and the swap of all its files together (sections 5.1 to 5.3); for the CD device's line in `AUTOEXEC.BAT` (record 0009, section 4.10) `MSCDEX.EXE` found and the driver's letters read through its interface (`src/include/rdcuapi.h`); with `/WAPI`, `RDCUWAPI.COM`'s line in `AUTOEXEC.BAT`, made in the same edit, and the uninstaller taking it out (record 0007, section 15); at the installation's end the offer of `RDCUMKB.EXE`'s start floppy or partition, and in the uninstaller's list a partition it made, named and kept (record 0017, sections 9 and 10.7); and the sound drivers' lines in `SYSTEM.INI` and the camera program's item in the group for a Windows 3.0 or 3.1 in real or standard mode, with `RDCUSND.DRV`, `RDCUBEEP.DRV`, `RDCUMIX.EXE`, `RDCUATST.EXE`, `RDCUCAM.EXE` and `RDCUSND.VOL` among the package's files (design records 0035 and 0036). Built as `RDCUINS.EXE`, the installer, and with `-DUNINST` as `RDCUUNI.EXE`, the uninstaller (the names drafts, roadmap question 129), each a 16-bit DOS program in the large model linked with `rdcuedit.c` |
| `rdcuscan.c`, `rdcuscan.h` | The search for Windows installations and for what is installed, moved from `rdcusetu.c`, shared by the two DOS programs and `SETUP.EXE` (design record 0053, section 4) |
| `rdcuchs.c`, `rdcuchs.h` | `RDCUSET.INI`, the file of choices that `SETUP.EXE` writes and `RDCUINS /CHOICES` reads, with no DOS call (design record 0053, section 3); host test `tests/installer/chstest.c` |
| `rdcuwset.c`, `rdcuwset.h`, `rdcuwset.rc` | `SETUP.EXE`, the Windows 3.0, 3.1 and 3.11 front end: it takes the choices, closes Windows and has the DOS programs do the work (design record 0053). Built into `out\win`, held to `scripts/imports/setup.exe-win16.allow` |
| `rdcustub.asm` | The part of `SETUP.EXE` that runs at the DOS prompt and starts `DOS\RDCUINS.EXE`; host test `tests/installer/stubtest.py` |
| `rdcugrp.c` | `RDCUGRP.EXE`, the installer's part that runs in Windows 3.0 and 3.1 (record 0009, section 4.11; task 6.5): started once through `WIN.INI`'s `run=`, it makes Program Manager's group `RDC USB` over DDE from the installer's request in `[RdcUsbGroup]`, then takes the request and itself out; `RDCUGRP /U` is the group's uninstall item. From WINUSB 1.2's `src/win/wingrp.c`, held to it by `scripts/arrival/dos-ranges.json`. A 16-bit Windows program built by `scripts/build.ps1` and `build.sh` into `out\win`, held to `scripts/imports/rdcugrp.exe-win16.allow` |
| `OEMSETUP.INF` | Windows Setup's file for the mouse driver, `RDCUMOUS.DRV`, on Windows 3.0 and 3.1: WINUSB's `src/inf/OEMSETUP.INF` with this repository's names (design record 0006, section 11), copied as it is into `out\win` by both builds; the installer does not yet copy it (task 6.5) |

With `/COMM`, `RDCUINS.EXE` takes `RDCUCOMM.DRV` and `RDCUCSV.EXE` from
its source folder and copies them to Windows' `SYSTEM` folder. Both builds
stage the pair beside `RDCUINS.EXE` in `out/dos`. The copies and the
`SYSTEM.INI` edit share one recovery journal with `SYSTEM.RDU` when setup
replaces the kept original (design record 0016, step 7g and section 14.14).
Setup refuses `/COMM` before recovery if either source file is missing.
A failed copy leaves both destinations as they were. Rerunning setup
recovers files staged by an interrupted installation. Setup keeps a destination file that has no ownership record.
Rerunning setup adds the helper to an older driver-only installation
when its destination is free.
The record preserves the old `comm.drv` line or its absence and records
ownership of the helper. `RDCUUNI.EXE` restores the selection and removes
both owned files once they are unreferenced, keeping the record if removal
needs a retry. Windows' own `COMM.DRV` stays in place.

Built by `scripts/build.ps1 -Target src` and `build.sh` into `out\dos`, after the host tests `tests/installer/insttest.c` and `tests/installer/winstest.c` are built and run on their fixtures, each followed by its altered copies (a failure stops the build). By hand, with Open Watcom 2 (`INCLUDE` naming its `h` folder), as WINUSB's `build.sh` builds its installer: `wcc -q -ml -bt=dos -ox -s -wx -we` of `rdcuedit.c` with `-zm` (it is past one 64 KB code segment), of `rdcuwins.c`, of `rdcusetu.c`, and of `rdcusetu.c` with `-DUNINST`, each program linked by `wlink system dos` with `rdcuedit.obj`, `rdcuwins.obj` and `option stack=12288` (the default stack overflows in the search for Windows).
