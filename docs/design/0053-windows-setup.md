# 0053: SETUP.EXE, the Windows 3.x front end of Setup

**Status: Proposed. What it does was decided by the maintainers (section 1). File names, switch names and every text are DRAFT. Nothing here has been read in a guest.**

## 1. What was decided, and what this record adds

The maintainers decided that the first DOS release has a Windows program in front of the DOS Setup, for Windows 3.0, 3.1 and 3.11:

1. The user starts `SETUP.EXE` in Windows. A normal window opens.
2. Check boxes and buttons give the choices: the folder, the Windows installations, the mouse, sound and communications drivers, and what the two DOS programs offer. The window shows the installed version and folder, and offers Update and Remove.
3. A summary says what will change. Then the user chooses Install.
4. Setup does the whole work in its own window: the copying with a progress bar, every change of the startup files and of Windows, the program group, and a last page with "Restart now" and "Restart later". No DOS program runs in between. This replaces the earlier point, that Windows closes and `RDCUINS.EXE` or `RDCUUNI.EXE` makes the changes (section 11; built for a new installation only).
5. For an update and a removal, until section 11 builds them: Windows 3.0 has no `ExitWindowsExec`, so the choices are saved and one short command is shown. On Windows 95, 98 and Me the same command is shown, to be run in MS-DOS mode (on Me, from a start disk).
6. There is one installer engine, `rdcuedit.c` and `rdcusetu.c`, linked into the DOS programs and into `SETUP.EXE`, never two copies.
7. The DOS Setup stays complete without Windows. Before it changes anything it says in a few lines what it will do and asks to go on, but not with `/Y`.

Windows 1.x and 2.x get no such program. This record adds how the choices travel, what happens on a failure, and the tests.

## 2. The files

| File | What it is |
|---|---|
| `SETUP.EXE`, at the root of the download | The Windows program, 16-bit, one image for 3.0 in real, standard and 386 enhanced mode, 3.1 and 3.11 |
| `src/installer/rdcuchs.c`, `.h` | The file of choices: written and read by one module with no DOS or Windows call, linked into `SETUP.EXE`, `RDCUINS.EXE` and the host test |
| `src/installer/rdcuwset.c`, `.h`, `.rc` | The window |
| `src/installer/rdcuscan.c`, `.h` | The search for Windows installations and for what is installed, moved from `rdcusetu.c`, for all three programs |
| `src/installer/rdcustub.asm` | The part of `SETUP.EXE` that runs when it is started at the DOS prompt |

`SETUP.EXE` is in the root, since it is the one file to start. It is not copied to the installation folder, and `RDCUDIST.TXT` does not name it: the file of choices carries its version instead (section 3).

The root also answers the other ways to start it:

- **At the DOS prompt** the stub starts `DOS\RDCUINS.EXE` beside it with the same arguments and returns its exit code. If that fails, it prints one line that names `DOS\RDCUINS.EXE`.
- **In Windows 1.x and 2.x** the image is marked for Windows 3.0. Whether those systems then say something useful is to be read in a guest. The guide says to run `RDCUINS` from DOS in either case.
- **In Windows NT** it says that the driver is not for that system and ends.

## 3. How the choices reach the DOS Setup

**Install and update: a file.** DOS takes a command line of 126 characters, and `/W:` names one Windows only. A list of installations does not fit it safely, and on Windows 3.0 the user has to type the command. So the choices go into `RDCUSET.INI` at the root of the drive DOS started from, where the journal of Setup is too, and the command is `RDCUINS /CHOICES`. Nothing else may stand on that line.

```text
RDCUSET 1 0.1.0.0
Source=D:\RDC\DOS
Folder=C:\RDCUSB
Installed=none
Found=C:\RDCUSB
Return=Windows
Std=1
Comm=0
Wapi=0
Dos=0
Windows=030A- C:\WINDOWS
END 1 89ABCDEF
```

The lines come in this order, each once, but for `Windows=`, which comes 0 to 16 times. `Windows=` gives the version, one letter for the kind (`M` Multimedia Extensions, `W` for Workgroups, `S` Second Edition, `-` none of these) and the folder. `Found` is the folder of the installation there was when `SETUP.EXE` looked, or the default folder where there was none. `Installed` is `none`, `unknown` (an installation from before versions were recorded) or a version. The last line has the count of installations and the CRC-32 of every byte before it. Lines end in CRLF.

`RDCUINS /CHOICES` refuses, with nothing changed and exit code 1, where:

- the file is missing, longer than its limit, or not exactly in this form, or its CRC-32 differs (damaged);
- its version is not this Setup's, or `Source` is not the folder this Setup runs from (another download);
- the version installed or the folder it is in is not the one the user saw, or a named Windows is not there or is of another kind (stale).

**Used once.** The file is deleted after the last refusal and before the first change. If it cannot be deleted, Setup refuses. A choice therefore never runs twice. After a failure the user starts `SETUP.EXE` again. `SETUP.EXE` also deletes the file if Windows does not close.

**Remove: the switches that exist.** `RDCUUNI /Y /REBOOT`, with `/K` to keep the files or `/W:dir` for one Windows. These fit the command line and are short enough to type, so no file is needed. `/W:` is offered only where more than one installation is recorded: from the last one, `RDCUUNI` takes out the whole package, and the summary says so. A run that cleaned one of several ends with exit code 1 as before, but with `/REBOOT` it restarts the PC as a finished one does. The installed uninstaller is used where it is there, else the download's.

**Not offered in the window:** driver settings (`/SET`, `/O`). An update keeps the ones there are. The text says that `SETTINGS.TXT` lists them. The start disk is not offered either: `RDCUMKB.EXE` is run later.

## 4. What the window shows and where it reads it

`SETUP.EXE` only reads. The driver's line in `CONFIG.SYS` or `FDCONFIG.SYS` gives the folder, and `RDCUINS.INI` there gives the version and the recorded installations. The installations are found by the scan of the DOS Setup, moved to a file of its own so that both programs run the same code. A drive that is remote is not looked at.

Setup refuses to install from a remote drive, CD-ROM included: such a drive may be gone when Windows has closed.

The maintainers decided the boxes at the start. "Mouse and sound" is clear, with a hint that it is for `WIN /S` and `WIN /R` and replaces Windows' own drivers. "Load the driver in MS-DOS mode" is ticked on Windows 95 and 98, with a hint that Windows' own USB drivers take over when it starts, and is not offered on Me.

**Windows Me** gets no window of choices. Started from a start disk, DOS has that disk as its start drive, so `RDCUINS` would look for the choices there and compare them with that disk's startup files. What it sets up is the start disk itself. `SETUP.EXE` therefore shows `RDCUINS C:\RDCUSB` to run from the start disk, and saves nothing.

Where Windows 95 or 98 is installed, "Programs written for WINUSB" is not offered, since the DOS Setup writes no line for it there.

In an update the two boxes for the Windows drivers start clear too. The DOS Setup brings the drivers that are in use up to date without `/STD` and `/COMM` (record 0009). A tick would set them up in every chosen Windows, and take back a sound card's keys that the user has given back. Clearing it does not take it out, since the DOS Setup has no removal of one part. The window says so.

## 5. After Windows has closed

- **Done:** Setup prints its outcome, waits for a key and restarts the PC, as `RDCUUNI /REBOOT` does. Windows is not started again in between, since the new driver is not loaded yet.
- **Failed or refused:** Setup says why, waits for a key and ends. With `Return=Windows`, Windows 3.1 starts again by itself; else the prompt returns. Each file Setup edits is swapped in whole, so Windows finds either its old file or the complete new one, and it starts as before. Files that were finished before the failure stay, as in a run without `SETUP.EXE` (record 0009, section 4.1).
- **Windows did not close:** a program refused. Nothing has run, the file is deleted, and the window stays open with a message.
- **Windows 3.0:** the command is shown to be written down. OK closes Windows, and Cancel leaves everything as it is.

## 6. The question of the DOS Setup

Just before its first change, after every refusal, `RDCUINS` prints the folder, the boot files and the Windows installations it will change, and that the originals are kept, then asks to go on. N ends with exit code 1 and nothing changed. It names a Windows for Workgroups 3.11 only when Setup writes into it. It is not asked with `/Y`, with `/CHOICES`, or where input does not come from the console, as with the question for the Windows installations, nor where the output goes to a file, since nobody would see it. NUL counts as a file for both.

## 7. Imports

`scripts/imports/setup.exe-win16.allow` lists every import. `ExitWindowsExec` and `IsDBCSLeadByte` are not in Windows 3.0; they are looked up at run time and must not be in the list.

## 8. Tests

- Host: the file of choices written, read back, and refused for each damaged or stale case, with altered copies of the module; the choices of the window as pure functions; the import list; the stub's bytes.
- Guest, from the packaged download and by the guide alone, on Windows 3.0, 3.1 and 3.11: install, update, remove, cancel, a full disk, a failed DOS step, and Windows starting afterwards. One start each on Windows 1.x, 2.x, 95, 98, Me and at the DOS prompt.

## 9. Where the code comes from

The approach and the helpers for the own folder, `ExitWindowsExec` and `IsDBCSLeadByte` are from rdc-winhid's `src/dos/win/setup16.c` and `win16com.c`, GPL-2.0-or-later, as here. `docs/legal-provenance.md` records the commit and the lines.

## 10. Questions for the maintainers

- Task 4.17 drops `/STD`. The mouse and sound box then goes too, and `Std=` leaves the file.

## 11. The work in the window

**Status: a new installation is built. An update is built and turned off (12.8); a removal in the window is not built. Nothing in this section has been read in a guest unless it says so.**

### 11.1 One engine

`SETUP.EXE` links `rdcusetu.c`, built a third time with `RDCU_WINSETUP`, beside `rdcuedit.c`. The window writes the file of choices as before and then runs, in its own process, what `RDCUINS /CHOICES` runs (`rdcu_setup_run`). The refusals, the journal, the recovery, the order of the changes and the file of choices used once are therefore the DOS Setup's, with no second copy. What differs under Windows is in `rdcuwrun.c`:

- the engine's output is kept as lines and shown on the last page (only questions, warnings, failures and the outcome, as `/Q`);
- DOS's TRUENAME and the List of Lists take and give pointers, which Windows does not translate in standard and 386 enhanced mode, so they are called through DPMI;
- the driver's own INT 2Fh interface is not asked (a new installation has no driver loaded);
- the memory size is asked of the BIOS through DPMI (INT 15h `AX=E801h`, then `AH=88h`, then DPMI's page count, then in real mode the XMS driver's free memory), with no port touched; where none answers, the PC is taken for a small one, with that warning and sound and cameras not ticked. `HIMEM.SYS` leaves `AH=88h` answering 0, so that a PC whose BIOS lacks `E801h` can be taken for a small one though it is not: the warning is then untrue, and the boxes are the user's to tick;
- no INT 24h handler of the engine's own (`SetErrorMode` does it), no memory report, no start disk, no restart of the DOS kind.

The engine runs once in a process, since it keeps its state: after it, failed or not, the program ends. While it runs no message is taken, so that no other Windows program writes a settings file between the engine's read of it and its replacement. A DOS box of 386 enhanced mode is not stopped by that; section 11.4 says what it can still do.

Where no startup file loads the driver at the end (no XMS driver to put it after), the last page offers no restart.

The DOS side of `RDCUINS` is unchanged and stays complete without Windows.

### 11.2 Which runs are in the window

A new installation on Windows 3.0, 3.1 and 3.11: no version, driver or record there, no `RDCU*` file in the folder chosen, no file of the package (`RDCU*`) in a chosen Windows' `SYSTEM` folder, no `OEMSETUP.INF` or manuals in the folder chosen, and no journal or rollback copy of an interrupted run at the root of the boot drive, and Windows not in real mode: there the engine does not fit the memory (read on Windows 3.0: "Not enough memory", nothing changed), so the run goes to the DOS programs. An update and a removal go the way of section 12, where that is turned on and possible (12.7); any other, and a damaged record, go to the DOS programs as before. Windows 95, 98 and Me are unchanged.

### 11.3 Files Windows holds open

A new installation copies only files that are not there, into the installation folder and into Windows' `SYSTEM` folder, so nothing Windows holds is replaced. `SYSTEM.INI` and `WIN.INI` are replaced by the staged swap (record 0009, section 4.4).

An update and a removal replace nothing while Windows runs, neither what it holds open nor anything else: section 12. The rule proposed here before, with a line in `AUTOEXEC.BAT` that ran `RDCUINS /FINISH`, was not built.

### 11.4 SYSTEM.INI, WIN.INI and PROGMAN.INI

Windows keeps `WIN.INI` and the last private profile file in memory and writes them back. Before the engine runs and after it, `SETUP.EXE` flushes both (`WriteProfileString` and `WritePrivateProfileString` with three null names), so that the engine reads what Windows holds and Windows reads the engine's file; between the two no other program of Windows runs (11.1). Windows 3.0 lacks that form, which came with 3.1: there nothing is flushed or held against the file. The flush says nothing of a write that failed, so before a run that edits the running Windows each of the two files is read back after it and held against what Windows answers: every key of every section in the file, and no key more in those sections. Nothing is written into them. Where they differ, or the file cannot be opened, the run does not start. A section Windows holds and the file not at all is not seen. A DOS box of 386 enhanced mode runs on beside the run: a settings or startup file changed or deleted between the engine's read and its write stops the run and is left as it is; a change made from an older copy after the write is not seen. `PROGMAN.INI` and the group file are Program Manager's alone and are never edited from Windows: the group is made, and in a removal deleted, by asking Program Manager (`RDCUGRP.EXE`, over DDE).

The engine leaves `RDCUGRP`'s request in `WIN.INI` as the DOS run does. `SETUP.EXE` then starts `RDCUGRP.EXE` at once for the running Windows and waits, at most 45 seconds, for the request to be taken. Where it is not (another shell, Program Manager busy), and for every other Windows installation, it is made at that Windows' next start as before. No group is deleted by an installation; what a removal deletes is record 0009's section 4.11.

### 11.5 An interrupted run

The journal (`RDCUTX.LOG`), the list of staged copies and the state file are the engine's, so a run cut off at any step, in the window or in DOS, is finished or undone by the next run of either, before it changes anything. A computer cut off between the two renames of `WIN.INI` or `SYSTEM.INI` may not start Windows; `RDCUINS` run from DOS puts the file back, as today.

**Open:** a cut between two renames or a failed write late in a run of a new installation can leave the startup files half done until a Setup of DOS runs; and a DOS box can still write a settings or startup file between Setup's last look at it and its swap. Neither is closed. An update of section 12 has the first only where `CONFIG.SYS` gets a new text (12.8), and not the second.

The page of a failed run that lists what was done can leave out a change: where a file was replaced and the state file could then not be written, its lines are dropped. It can list a line that is no change (a driver left as it is), and a Windows folder's heading alone.

### 11.6 The restart

Before the last page the engine has flushed DOS's buffers and SMARTDRV's cache; what `RDCUGRP` and Program Manager write for the group comes after that, so `SETUP.EXE` flushes again after waiting for the group and before it restarts. Windows 3.1 and 3.11: "Restart now" calls `ExitWindows` with `EW_REBOOTSYSTEM`. Windows 3.0 has no such code, and no restart from a running Windows 3.0 in every mode is known to be safe: the last page asks the user to close Windows and restart the PC, with one button, Close.

### 11.7 Memory

The engine is a large model program: its code segments are Windows' to discard and load again from `SETUP.EXE`, which is not written by the run. Its arrays are in far segments (`-zt=256`), since with the DOS build's `-zt=1024` `DGROUP` did not hold them beside the stack; the build holds `DGROUP` to 64 KB (`check-dgroup.py`). To be read in a guest: a new installation on Windows 3.0 in real mode and in standard mode with 640 KB of conventional memory. It is linked with `nofarcalls`: the linker's near form of a call within a segment may reach its target by wrapping past 64 KB, as a processor does, but QEMU's emulation of 16-bit code did not always take the address back to 64 KB, and in a guest Windows 3.0 then ended Setup with an application error in the middle of the run.

### 11.8 What was read

In QEMU, single readings, with the 0.1.0.0 download and this Setup: a new installation in the window on Windows 3.1 (386 enhanced and standard mode) and Windows for Workgroups 3.11, each to its last page, with the progress bar and the group made at once. On 3.1 (enhanced) and 3.11 the files of the disk were the same as after `RDCUINS /Y` run from DOS on the same base with the same engine, but for the group, which that run leaves to the next start of Windows (`WIN.INI`, `PROGMAN.INI`, `RDCUSB.GRP`). "Restart now" restarted the computer. A download with one altered file was refused with the engine's words on the last page. Later readings, in QEMU, with the images of a `-Target src` build: a new installation on Windows 3.0 (enhanced mode) after the link took `nofarcalls`; there, a setting Control Panel had written in the same session and the lines of this Setup were both in `WIN.INI` after Windows had ended and run again; a full disk on 3.0 and 3.1 and a download without `WIN1-3` on 3.1, each with its cause on the last page. Not read: Windows 3.0 in real and standard mode, a disk cache with write-behind, a run cut off.

### 11.9 Tests owed

Guest: a new installation on Windows 3.0 (real, standard, enhanced), 3.1 and 3.11 compared with `RDCUINS`'s own on the same disk; a full disk; a run cut off. Update and removal in the window: host tests with a fault at every write and a cut at every step, then guests.

## 12. RDCUDOX.SYS: a change prepared in the window, finished at the next start

**Status: the program is built, and Setup's part of an update and of a removal with it. Setup uses it (`RDCU_UPDATE_HERE` in `rdcuwset.c` is 1; 0 sends every update and removal to DOS). File name and texts are DRAFT.**

### 12.1 What it is for

An update or a removal cannot replace files that Windows or a program holds open, and a power cut at any moment must leave a PC whose next normal start has the old or the new version whole. So the window only prepares: the new files stand beside the old ones under their staged names (record 0009, section 4.4), and one letter changes in `CONFIG.SYS` (`FDCONFIG.SYS` where FreeDOS reads that): the driver's line then names `RDCUDOX.SYS` in place of `RDCUDOS.SYS`. With a menu there is a line in more than one choice, and Setup changes each; a start with a line not changed yet, after a cut between two of them, loads the old version. At the next start DOS runs that program where it would load the driver, before any driver of this package, before Windows and before `AUTOEXEC.BAT`. It puts the files into place, gives the line its letter back and restarts the PC.

**Of `CONFIG.SYS` it writes single bytes, each in its place, and nothing else.** An earlier form wrote a new text by way of a first sector that ended in `^Z`. While that stood, the user's text was not in the file, and an editor or an installer that wrote it then lost the text for good. That form is gone: a new text is Setup's to write, in Windows, as any program writes a file (12.8).

### 12.2 The plan

`RDCUDOX.SYS` carries its orders in its own file (`rdcudox.h`, `struct fp_plan`; written by `fp_put`): for each file its number in a list of names that is part of the program, what is done with it, and the size and CRC-32 of the file there was and of the staged one; the installation folder and the folder of each Windows. For the lines of the built-in part that change (record 0058, section 8) it holds up to 16 switches: the CRC-32 of the line behind its first character, that character, whether the line comes or goes, and how many lines of the file have that text. No name is read from the disk. The folders come from the plan: who can put a program on a `DEVICE` line can run anything already. They must be a drive and plain 8.3 names.

Before anything else the program reads its own file and compares it with the plan's check of it and with the plan in memory. A damaged one changes nothing. Before any of that, code in the file's first sector sums the rest of what DOS read into memory (`d_sumend`, put in by `doximg.py`); where the sum is another, it says that the program is damaged and DOS goes on, so that no other file's sectors are run as code. Damage in that first sector itself is not caught. Setup reads the file back before it asks for the change.

### 12.3 The steps

1. **Check.** Each staged file is whole; no rollback name is taken; every file that is to be replaced or deleted is, by size and CRC-32, the one Setup read, and one that was not there is not there now. Lines of the driver that still have the old letter get the new one. Every switch of the plan finds as many lines with its text, on or off, as Setup wrote; where there are more or fewer, one was edited, added or taken out, and the change is taken back. Where anything fails, all goes back: the staged files are deleted, the letters go back, the reason is said, the program deletes itself, and the PC restarts into the version there was.
2. **Decide.** One byte behind the plan, in the program's file, flushed and read back.
3. **Swap.** Each file to its rollback name, the staged one into its place; a file that is to go, to its rollback name. Which of the three names are there says how far a file is. A rename in one folder is one sector's write (read in QEMU on MS-DOS 6.22 and FreeDOS 1.4). Then each name and size is read again, and the byte says that all are in.
4. **The way back.** Where one file cannot be put in, the byte says so and every file already in goes out again, by the same renames backwards. Then the names are read again, and all goes back as in step 1. No old file has been deleted by then. **A run that finds step 3 begun and not ended takes it back too**: what the user, an installer or a DOS box did to the files since then is not known, and the old version is whole beside them. A file under a name that has to be free, and that is not Setup's by size and CRC-32, gets a free name (`NAME.U$0` to `NAME.U$9`), which is said on the screen. One where there was no file before stays where it is. **The one exception:** where an old copy is lost, so that the old version cannot come back whole, and every new file is there whole, staged or in its place, the run goes on with the new version. Where neither is whole it changes nothing more and says so (12.4).
5. **Delete** the rollback copies, once every new file is in. A later run that finds the note of that looks for every new file first (`gone_since`): for a program or a driver that is gone, or is not the new one by size and CRC-32, the whole change is taken back, or, where the old version is not whole any more, the run stops as in 12.4. A text that went since then gets its old copy back; in a removal, whose old text names drivers that go, the whole change is taken back instead, as long as that is possible. A text with no copy left is named, and the rest is done. The rollback copy of a file whose new form is not there is never deleted. A text that is neither the old one nor the new one is taken for the user's: in a swap that is taken back it counts as the old one, edited, so that a removal once taken back stays so; behind a swap that was done it counts as the new one. What cannot be deleted stops nothing: it is named, the program's file stays, and the next Setup knows by its plan what may go. A group file is deleted only where every item in it is Setup's (`rdcugrpf.h`), read at this moment: Program Manager may have saved another item since Setup ran. Else the file and its line stay, and this is said. The line in `PROGMAN.INI` is made blank in place, since Program Manager writes that file as Windows ends. Of `PROGMAN.INI` it reads 16 KB; of a longer one it says that the group is to be deleted by hand.
6. **`CONFIG.SYS`,** after 3 seconds in which the disk is left alone (`FP_REST`), as in Setup's part (12.8); the way back does the same. After an update the plan's switches are made first: every line that goes gets `;` in the place of its first character, then every line that comes gets that character back, one byte and one flush each; a run that is cut off does the rest at the next start. Then every line that runs the program gets its letter back. After a removal every line of the driver is turned off: its first character becomes `;`, which makes a comment of it. MS-DOS 6.22 and FreeDOS 1.4 pass such lines over with no word on the screen, as the last line, in a menu, and in a block or choice that holds nothing else (read in QEMU, each beside the same text without them, with a wrong line as the control). `RDCULAP.SYS` and `RDCUCD.SYS` come first, then `LASTDRIVE=Z` where Setup had added it, the program's own lines last. Of `PLATDRV.SYS`'s lines only those that load the built-in part's module are turned off, and of `LASTDRIVE=Z` only the one Setup writes, the first, before any menu block. A `CONFIG.SYS` that has grown longer than the 16 KB the program holds is read a window of whole lines at a time, so that the change is made or taken back and no request stays. The record of the built-in part is marked done before the letter comes back. The lines are found by reading the file, so an edit the user made while the change waited stays, and does not stop it. The dead lines stay in the text until a Setup takes them out.
7. The program deletes itself and restarts the PC.

From step 2 on it takes no new cluster, so a full disk cannot stop it. It can be cut off before any write, with any part of what it had not flushed lost, and the next start that runs it finishes: with the old version where the cut fell into step 3 or 4, else with the new one. That rests on a disk that writes a sector whole or not at all and keeps what it has said is written: DOS tells a drive nothing of its own cache. In one run in QEMU with such a cache, the power off as the last page came up, the changed letter was on the disk and the files before it were not, and the start stopped at a damaged `RDCUDOX.SYS`. The pause and the sum of 12.2 are for that. It also rests on DOS changing a name in its place in the folder. A cut after `CONFIG.SYS` is right can leave the program's file, which the next Setup deletes. The file's attributes are given back before the write that takes it from this program. FreeDOS writes the attributes a file was opened with as it closes it, so there they are given back once more after it, and a cut between the two leaves a `CONFIG.SYS` that is whole and no longer read-only (read in QEMU).

**A disk error that stays** and lets neither the change nor the way back finish: files of both versions, no USB driver, and the message. DOS goes on, and so does a Windows that `AUTOEXEC.BAT` starts. The next start tries again, and so does `RDCUINS`, which has a way past it (12.9).

### 12.4 Where it cannot go on

It says why and waits for a key, at most 60 seconds, then goes on to DOS without the USB driver; the next start tries again. No step waits for anything else. A critical error of DOS fails the call, and is never taken for a file that is not there. Ctrl+C is ignored.

**Restarts.** Once `CONFIG.SYS` is right, another byte behind the plan notes that the program is about to restart the PC. A run that finds the note never restarts by itself: it asks, and with no key goes on to DOS. So a `CONFIG.SYS` that does not keep its bytes gives one restart, and then the question or, where the program's file is gone, DOS's line that it is missing. **Limit:** a disk that forgets every write at a restart (a write filter, a "restore at each start" card) forgets the note too, and the PC restarts at each start until Esc, for which the last line waits 5 seconds each time.

**A start that passes the line over** (F5, F8, a menu choice without the driver, a diskette) after a cut inside step 3 or 4: Windows may miss a file or find files of both versions until the next normal start.

**A USB start disk** that the BIOS serves is read and written through the BIOS like any other, since no USB driver of this package runs yet; the restart gives it back to the BIOS. The same held where `RDCUBOOT.BIN` serves the disk, from its start floppy (one run in QEMU of the earlier form, MS-DOS 6.22, UHCI): it serves until `RDCUDOS.SYS` takes over, which does not load in that start.

**Only MS-DOS 6.20 and 6.22 and FreeDOS 1.4** are used, since file calls that write while `CONFIG.SYS` is read are shown on MS-DOS 6.22 and FreeDOS 1.4 alone; 6.20 is taken for 6.22. Every other DOS takes the DOS Setup's way.

### 12.5 New assembly

`rdcudoxa.asm`: the driver header, a stack of its own, the handlers of INT 23h and INT 24h, the restart as Setup's own (`rdcusetu.c`, `restart_now`), INT 21h with registers from memory, a character on the screen, a key, the clock, and the CRC-32 with a table, since the check reads some 14 MB on a 386, the new files and the old ones. All else is C (`rdcudox.c`, `rdcudoxd.c`). The image is flat, its data in the file (`tests/installer/doximg.py`), since DOS gives a driver the room of its file.

### 12.6 Tests

- `tests/installer/doxtest.c`: the steps, and Setup's part before them, on a model of a disk that keeps back what is not flushed. A run cut before every write, name or attribute, with all, nothing, the last or all but the first of what was kept back then on the disk, and started again; cut a second time at every write; every call failing once, for good, and for writes alone; one call failing and then a cut; a write that puts a wrong byte on the disk; a rename that says it is done and is not, or after which the file is shorter; each reason to go back; a file changed, deleted or made by another at every cut, and `CONFIG.SYS` changed there and before every open of Setup's; each state of 12.9 to its end; the bound on restarts; damaged plans and programs. `doxalter.py`: altered copies of `rdcudox.c` and `rdcuheld.c`, each flush among them, that must fail. `rdcudoxd.c`, `rdcudoxa.asm` and `rdcuhdos.c`, the calls themselves, have no altered copies: they are read in guests alone.
- `tests/dos-host/doxrun.py`: the program itself in QEMU. The writes of a whole run are kept in order, and the PC is started from the disk as it was after each of them that changed a file, a name or a size: one whole version, old or new.

- **Read in QEMU, with the switch on** (MS-DOS 6.22, one run each): an update and a removal in the window of Windows 3.0, 3.1 and 3.11; an update with EMM386, and one on a disk too full for it, which changed nothing; the power off as the last page came up with SMARTDRV's write-behind on; and of 12.9 a made file under a name of ours, a line taken out by hand, and a damaged program, each to a whole version. The programs of 0.1.0.0 while a change waits: 12.8.

### 12.7 Where the change is made in DOS instead

Setup asks for nothing, and hands the update to the DOS Setup, where one of these holds: a DOS other than those of 12.4 (DOS's own version call, whatever `SETVER` says; FreeDOS's kernel 2043); DoubleSpace or DriveSpace loaded, or a line of `CONFIG.SYS` or `FDCONFIG.SYS` that loads a driver which makes or compresses disks (`cfg_disk_line`); the installation folder or a chosen Windows not on the start drive; another folder than the installed one; Windows in real mode; no recorded version, or a damaged record; the journal, a note or a rollback copy of an interrupted run at the root; `RDCUDOX.SYS` not in the download; `VFAT.386` in `SYSTEM.INI`, the 32-bit file access of Windows for Workgroups 3.11, since it is not read that its cache writes to the disk what Setup flushes (`VCACHE.386` alone, which every such Windows loads, caches nothing without it: from general knowledge, not read. With the setting on in QEMU, Control Panel still said "16-Bit" for the drive, so the case itself is not read either). And, found only during the run, with nothing changed: a new text of `CONFIG.SYS` where the root has no `COMMAND.COM`, or a `SHELL=` line is not shown to name a file the same as it (12.8); a line of the driver that `RDCUDOX.SYS` would not find, or a new text whose lines of the driver differ from the old ones or name a file that is not there yet, since after a way back the old driver would get them.

### 12.8 Setup's part of an update

**The engine is the same** (11.1). With `rdcu_setup_hold` its writes go another way, by one structure of calls in `rdcuedit.c` (`ed_hold`): a file that the journal would swap in is kept beside its place (`rdcuheld.c`, `held_take`); a file it would delete is noted; and every look at a file by its name finds the new one, so that a text edited twice in a run, or a driver copied from the installation folder, is right. No live file is written, renamed or deleted, nor its attributes, but for Setup's log. Names outside `RDCUDOX.SYS`'s list stop the run.

A new file waits as `NAME.$$1`, since the run may write it again, and gets its staged name `NAME.$$$` at the end. `RDCUDOX.$$$`, the note, names each with its size and CRC-32 before it is made. Each step is flushed before the next, so that two files never have one name on the disk. At the end each new file is read back; one that is byte for byte the old one leaves the plan, and where none is left nothing is asked. Then the driver's lines are found in `CONFIG.SYS` by the program's own code (`fp_line`), and their count held against the engine's; the files get their staged names; `RDCUDOX.SYS` is written from the download's copy with the plan in it, flushed and read back; the note is deleted; then the program leaves the disk alone for 5 seconds (`HL_REST`), so that a drive with a write cache of its own, which DOS cannot tell to empty it, has time to do so; and last the letters change, each flushed and read back. The byte that is there is read in the same moment, since a DOS box may have written the file, and a byte that is no letter of the driver's is left. A failure before that deletes everything the run made, each file only where it is the run's.

Once the new texts are kept beside their places, `CONFIG.SYS` is compared once more with what was read, since a DOS box may have written it in between; where it differs, nothing is asked.

**`CONFIG.SYS` with a new text** (a `LASTDRIVE` line added, say): the new text gets the letters while it waits, and coming in by Setup's own swap it is the request. A cut between that swap's two renames leaves no `CONFIG.SYS` until a Setup runs, as in any other run of Setup (record 0009). DOS starts without it with the root's `COMMAND.COM`, which runs `\AUTOEXEC.BAT`. So the window makes the update where that file is there and every `SHELL=` line, of every menu block and in FreeDOS's `SHELL` and `SHELLHIGH` forms, names on the start drive a file that is byte for byte the same (MS-DOS's usual `C:\DOS\COMMAND.COM` beside `C:\COMMAND.COM`): after such a cut the same command processor starts. Comparing the `SHELL=` lines of the two texts would not do, since at the cut neither is read. Any other line (another shell, a file that is missing or on another drive, a name in any form but a full one from the root) makes the update in DOS. `CONFIG.SYS` is the only file for which that is so here.

**`WIN.INI`** is left alone where the program group has every item already (`grp_whole`), since the running Windows writes that file too, and a change of it before the restart would take the update back. Where an item is new, `RDCUGRP` makes the group at the next start of Windows, as after the DOS Setup.

**Windows saves its settings itself.** `SYSTEM.INI` and `WIN.INI` are in the plan only where the run changes lines of them. Where they are, a save by Windows before the restart takes the change back (step 1), and the last page says that the restart should come now. The other way, to edit the lines at the next start, was left: it needs an editor of INI files in a program that has none, for a text that is then on no disk before it is written.

**The programs of version 0.1.0.0** do not know the changed line. Run from DOS after F5 while a change waits, each found staged files under names it needs, said so, and changed nothing: `RDCUINS` names each and asks to rename or delete it, `RDCUUNI` cannot write `RDCUINS.INI`. The next start then made the change (one run each in QEMU, MS-DOS 6.22 and Windows 3.1). `RDCUUNI` left its own `RDCUTX.PKG` at the root, by which the next change is made in DOS. A user who deletes the staged files as told gets the way back of step 1 at the next start.

**A removal** goes the same way. The programs, the drivers in the `SYSTEM` folders, Setup's own files and the manuals are noted for deletion; `SYSTEM.INI`, `WIN.INI` and `AUTOEXEC.BAT` without the driver's lines wait as staged files; the group's file and its line are RDCUDOX.SYS's to take out (step 5), since Program Manager writes both as Windows ends. `CONFIG.SYS` gets no new text: its lines are turned off. The window runs the DOS uninstaller's own code for it: `rdcusetu.c` is in `SETUP.EXE` twice, as Setup and, compiled with `UNINST`, as `RDCUUNI`; no second program is on the disk. The formats of its messages are in segments of their own, so that both fit beside the stack. A later installation takes the lines out that were turned off (`cfg_dead`). `CONFIG.RDU` stays where Setup had kept one, since `CONFIG.SYS` is then not the text it holds. Items of Setup's in a group that holds others go at once, by Program Manager; where the removal is then taken back, that group lacks them until Setup runs again.

`AUTOEXEC.BAT` and `AUTOEXEC.RDU` are both in the plan of most removals, and their staged and rollback names (record 0009) are one. Any other run takes one after the other; here `AUTOEXEC.RDU` has `AUTOEXER.*`, and `RDCULAP.INI` has `RDCULAPJ.*` beside `RDCULAPI.MOD`. `fp_put` refuses a plan in which two files would have one name, those of a file to be deleted counted too.

**Limits.** A switched-off line of the built-in part that the user moves to another menu section while the change waits is switched by its text where it then stands, and a run that goes on after a cut does not count the lines again. Setup's editing of a text drops what stands behind a Ctrl-Z. A single line of more than 16 KB that someone adds to `CONFIG.SYS` while a change waits cannot be read: the start says `Cannot finish: C:\CONFIG.SYS. USB does not work now.` Behind the driver's line the old driver loads from the next start on. In front of it every start says so again, and RDCUINS cannot edit such a line either: taking the line out is the way, after which the next start takes the change back and says to run Setup again (read in the model, `tests/installer/doxtest.c`, on a debug copy). A power cut between the two renames of `SYSTEM.INI` in a removal, followed by a start through a menu choice that does not load RDC USB, leaves Windows without `SYSTEM.INI` until a start that does: The order cannot be changed so that the name is never free: DOS has no rename onto a file that is there, and the old contents written anew under the name, or the new ones into the old file, can be cut off half written, which is worse than a missing file that the next run of the program puts back.
A line of the program in the menu's common part, so that every choice runs it, would be a new `CONFIG.SYS` with its own two renames for every such change and a line to take out again, and F5 would still pass it by; it was left.

### 12.9 What a Setup finds, and how each state ends

`RDCUDOX.SYS`, `RDCUINS` and `RDCUUNI` go by one rule: **a swap that was begun and not ended is taken back from the plan first, whether a line of `CONFIG.SYS` still runs the program or not, and no plan and no program is deleted while a rollback copy of it is there.** `RDCUINS` and `RDCUUNI` look before anything else (`held_left`) and ask before they change anything; `/Y` answers yes. `SETUP.EXE` changes nothing in these states: it says to restart, or to leave Windows and run `RDCUINS`.

| What is on the disk | The next start | RDCUINS | RDCUUNI | How it ends |
|---|---|---|---|---|
| Waiting: the lines run the program, nothing is swapped | makes the change | asks, makes the change, goes on | the same | new version |
| A cut in Setup before the lines changed | the old version runs | deletes what the note and the plan name, says nothing | the same | old version |
| A cut in the swap or in the way back | takes it back | asks, takes it back, goes on | the same | old version; with RDCUINS the new one |
| The same, and the line was taken out by hand (after F5) | no driver; Windows may miss a file | asks, takes it back from the plan, goes on | the same | with RDCUINS the new version |
| The same, and a file was made under a name of ours | takes it back, the file gets a free name | the same | the same | old version, the file kept |
| All new files in, and one of them gone or damaged since | an update's text: its old copy again; else the old version, or stops as where a program has no whole copy | the same | the same, or sends to RDCUINS | one whole version |
| All new files in, an old copy left | deletes it, or names it | deletes it | the same | new version |
| The same, and an old copy is gone, every new file whole | goes on with the new version | the same | the same | new version |
| A program's or a driver's file has no whole copy, or a file cannot be renamed or read (a disk error) | says so, no driver, goes on to DOS; tries again at each start | tries once, asks, then sets every name free and writes every file of the package anew | sends to RDCUINS | new version, by RDCUINS |
| `SYSTEM.INI`, `WIN.INI` or `AUTOEXEC.BAT` is there only under its staged or rollback name. No package holds these | as in the rows above; the staged form is never deleted then | gives it its own name and says so | the same, or sends to RDCUINS | the text is there: the old one, or the one Setup made of it |
| `SYSTEM.INI`, `WIN.INI` or `AUTOEXEC.BAT` has no copy at all | says so | sets the rest in order | sends to RDCUINS | the user's own copy, or Windows' Setup: nothing of Setup's deletes the last one |
| The program damaged, or gone, with its line there | says so, or DOS names the missing file; no driver | asks, then the same | sends to RDCUINS | new version, by RDCUINS |
| Ten files of the user's under the free names of one file | "Cannot finish" | names the file and says which files to delete | sends to RDCUINS | after that, as above |

Where no line names the driver any more, the folder looked at is `C:\RDCUSB`, or the one given to `RDCUINS`, or the one `RDCUUNI` was started from: a user who installed elsewhere runs `RDCUINS` with that folder.

**Setting the names free** (`held_order`): each name of the program's list, in each folder it can be in. A rollback copy whose file is not there gets its name back. A staged or waiting file that is Setup's by size and CRC-32 is deleted, but only where the file itself is there: the last copy gets the file's name (`drop_staged`, for every Setup that clears up). Where nothing was begun that is so for the texts alone, or one new program would stand among old ones. Where the plan is damaged it is so for the texts in Windows' and the driver's folders; `AUTOEXEC.BAT`'s staged form gets a free name then, since DOS would run a text of which nobody can say whose it is. Anything else gets a free name. No line of `CONFIG.SYS` is changed before the files are written: until then the line runs the program that is damaged or missing, and no half set of files is loaded. A cut in it leaves the same state, and it can be run again.
