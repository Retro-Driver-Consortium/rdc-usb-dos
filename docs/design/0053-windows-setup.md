# 0053: SETUP.EXE, the Windows 3.x front end of Setup

**Status: Proposed. What it does was decided by the maintainers (section 1). File names, switch names and every text are DRAFT. Nothing here has been read in a guest.**

## 1. What was decided, and what this record adds

The maintainers decided that the first DOS release has a Windows program in front of the DOS Setup, for Windows 3.0, 3.1 and 3.11:

1. The user starts `SETUP.EXE` in Windows. A normal window opens.
2. Check boxes and buttons give the choices: the folder, the Windows installations, the mouse, sound and communications drivers, and what the two DOS programs offer. The window shows the installed version and folder, and offers Update and Remove.
3. A summary says what will change. Then the user chooses Install.
4. Windows closes. `RDCUINS.EXE` or `RDCUUNI.EXE` makes all changes with those choices and asks nothing again. Then the PC restarts.
5. Windows 3.0 has no `ExitWindowsExec`: the choices are saved, and one short command is shown. On Windows 95, 98 and Me the same command is shown, to be run in MS-DOS mode (on Me, from a start disk).
6. The Windows program changes no system file, only the file of choices. There is one installer engine.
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
