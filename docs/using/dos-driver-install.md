# Installing and removing the DOS driver

`RDCUINS.EXE` installs the DOS driver `RDCUDOS.SYS` and the programs that go with it, and sets up the Windows installations it finds. `RDCUUNI.EXE` removes the driver and its setup entries. Boot media created with `RDCUMKB.EXE` must be restored separately.

Setup copies [RDCUXFER.EXE](dos-usb-transfers.md) when the package includes it. The uninstaller removes it with the other package files unless you use `/K`.

## Installing from Windows 3.x

`SETUP.EXE`, in the top folder of the download, lets you make the choices in a window. In Windows 3.x it installs, updates and removes the driver itself. An update and a removal are finished when the computer restarts. Where Setup cannot do that, `RDCUINS.EXE` and `RDCUUNI.EXE` do the work in DOS.

1. Extract the whole download to a hard disk, in a folder with short names and no spaces.
2. In Windows 3.0, 3.1 or 3.11, start `SETUP.EXE`: in Program Manager, choose File, then Run, and enter its path.
3. Choose the folder, the Windows installations and what to set up in them, then choose Install. If the driver is installed already, the button says Update.
4. Tick the [optional parts](#choosing-the-parts) the driver loads, then choose Next. A new installation has the parts the computer can use ticked, except "Let DOS programs use other USB devices"; an update shows what the computer loads now.
5. Read the summary and choose Install or Update.
6. A new installation: Setup copies the files and changes the startup files and Windows while you watch, then makes the program group (in some cases only at the next start of that Windows). At the end, choose Restart now or Restart later. In Windows 3.0, close Windows and restart the computer yourself. Where Setup could not add the driver's line, it offers only Close. Where Windows runs in real mode, or Setup finds files left by an earlier installation or an interrupted run, a new installation is made in DOS (see step 8).
7. An update: Setup prepares the new files in the window. Choose Restart now. In Windows 3.0, close Windows and restart the computer yourself. The computer starts, puts the new files in place before Windows can start, and restarts once more by itself. Do not switch it off until then. If the power fails, start the computer again: it goes back to the earlier version or finishes the update. If it says that USB DOS was not changed, run Setup again. Until the update is finished, do not skip `CONFIG.SYS` with F5 or F8, or Windows may not start.
8. On some computers Setup makes the update in DOS and says so: with a DOS other than MS-DOS 6.20, MS-DOS 6.22 or FreeDOS 1.4, with a compressed disk, with 32-bit file access in Windows for Workgroups, with Windows in real mode, or where the driver or Windows is on another drive than the one DOS starts from. In Windows 3.1 and 3.11, Windows closes and Setup runs in DOS. In Windows 3.0, write down the command shown, choose OK, and run the command at the DOS prompt. At the end, choose Restart now or Restart later.

USB works after the restart.

Setup also sets up USB for 386 enhanced mode; you do not have to do anything more for it.

To remove the driver in Windows 3.x, 95 or 98, start `SETUP.EXE` and choose Remove. In Windows 3.x a removal is finished at the restart, as an update is, or made in DOS where an update would be. You can remove everything. If the driver is set up in more than one Windows, you can also clean one of them.

- **Windows 95 and 98:** make the choices in Windows, leaving "Load the driver in MS-DOS mode" ticked, write down the command, restart in MS-DOS mode and run it there. When Windows starts, its own USB drivers take over.
- **Windows ME:** Windows ME loads no DOS driver when it starts, so the only choice to make in Windows is the optional parts. `SETUP.EXE` then shows the `RDCUINS` command, with them in `/PARTS:`, to run after you start the PC from a start disk. `RDCUINS` then adds the driver to that disk. The disk must load an XMS driver (`HIMEM.SYS`), and DOS must be able to read the folder with the download. To remove the driver, start the PC from that disk again and run `C:\RDCUSB\RDCUUNI` (in the folder Setup installed into).
- **Windows 1.x and 2.x:** exit Windows and run `RDCUINS` from DOS.
- **At the DOS prompt:** `SETUP.EXE` starts `RDCUINS.EXE`.

"Mouse and sound" is for a PC that starts Windows with `WIN /S` or `WIN /R`. It replaces Windows' own mouse and sound drivers. The mouse for 386 enhanced mode is set up without this box. Clearing a box in an update does not remove a part that is already installed. If you update into another folder, tick "Mouse and sound" again if you use it, so that Windows starts the wheel helper from the new folder.

For an update, Setup keeps the choices in `RDCUSET.INI` at the root of the drive DOS starts from, and deletes the file before it changes anything. If the file is damaged, or the PC has changed since you made the choices, Setup changes nothing. Start `SETUP.EXE` again.

If Setup fails in DOS, it gives the reason and waits for a key. In Windows 3.1 and 3.11, Windows then starts again. Solve the problem and start `SETUP.EXE` again. The changes that Setup finished before the failure stay.

## Running the installer

1. Exit Windows to DOS. Remove WINUSB or any other DOS USB driver.
2. Change to the `DOS` folder of the download and run `RDCUINS` with the
   options below. To set up the mouse and sound files for Windows 3.0 in
   real or standard mode or Windows 3.1 in standard mode, use `/STD`. If you
   also start that installation in 386 enhanced mode, leave `/STD` off and
   choose the Sound and MIDI part. Use `/DOS` if Setup
   detects Windows 95, 98 or ME and you want Setup to add the DOS driver line.
3. If Setup asks which Windows installations to configure, enter their
   numbers, `A` for all, or `0` to install only the DOS driver.

4. Read what Setup will do and answer `Y` to go on. With `N`, Setup changes
   nothing. It does not ask with `/Y`, or when input or output is redirected.
5. On FreeDOS, Setup writes to `FDCONFIG.SYS` and `FDAUTO.BAT` where they
   exist. It does not change your menu lines: it adds one line without a
   menu number, which runs for every menu choice. A choice that loads no
   XMS driver shows `RDCUDOS: XMS driver (HIMEM.SYS) not loaded` and goes on
   without USB. If Setup says it wrote nothing, read the reason it gives,
   then add a `DEVICE=` line for the installed `RDCUDOS.SYS` yourself, after the XMS driver, any V86 memory
   manager and earlier block device drivers. Leave VCPI enabled if you use
   a V86 memory manager. To set up a CD drive, see the
   [CD drive instructions](dos-cd-drives.md).

6. To set a value during Setup, give `/SET:Name=value` before `/O`.
   Repeat `/SET` for each setting. Quote the whole argument if the value
   contains spaces. For example, run
   `RDCUINS /SET:RdcUsbUsb3Hubs=0 /O /R:3`.
   If a pair is invalid, Setup prints `Invalid setting: <Name>=<value> (<reason>)`
   and exits without making changes. If the existing file cannot be read
   as text, Setup leaves it alone and keeps the driver switches on the
   `DEVICE=` line. If Setup skips any `/SET` writes for this reason, it
   names the skipped settings and exits with code 1.
   Setup writes the values to `RDCUSBD.INI` beside `RDCUDOS.SYS`.
   See [DOS settings](dos-settings-file.md) for the names and values.
7. On an upgrade, Setup moves keyed switches from its existing
   `CONFIG.SYS` driver line into `RDCUSBD.INI` and adds template blocks for
   missing keys. Setup reports keyed switches from the existing line or
   `/O` whose settings fail validation and keeps them on the `DEVICE=`
   line. It saves the original file once as `RDCUSBD.RDU`. If writing the
   INI fails, Setup exits with an error and keeps the existing
   driver line as it was. The uninstaller restores the saved INI when the
   live file matches the checksum recorded by Setup. The uninstaller keeps
   the live file when it finds later edits.
8. After any boot-media prompt and the installation summary, restart into
   a DOS boot configuration that loads the driver. Windows ME skips
   real-mode drivers in `CONFIG.SYS`. To load the driver on that computer,
   boot DOS from a startup disk configured to load it.

If Setup finds a known DOS USB driver in a boot configuration, or an active WINUSB
component in a selected Windows installation, it names the component and
file and exits with code 5 before making changes. Setup checks both
`CONFIG.SYS` and `FDCONFIG.SYS` and follows direct `CHAIN` targets. For
WINUSB, use `UNINUSB.EXE` to remove its DOS entry and Windows components,
then run Setup again. The driver's own `/HC:` and `/NOHC:` switches still
select which controllers it serves.

On FreeDOS, where this page names `CONFIG.SYS` or `AUTOEXEC.BAT`, Setup and
the uninstaller use `FDCONFIG.SYS` and `FDAUTO.BAT` where those files exist.

```
RDCUINS [directory] [/W:windir] [/ALL] [/NOWIN] [/STD] [/DOS] [/WAPI] [/COMM] [/SHOW] [/CHOICES] [/Y] [/Q] [/PLAIN] [/PARTS:list] [/SERIAL:screen] [/I2CKBD:value] [/SET:Name=value] [/O switches...] [/?]
```

`directory` is where the files go: `\RDCUSB` on the drive the computer started from when it is not given. A switch may start with `/` or `-`, in capitals or not.

| Switch | What it does |
|---|---|
| `/W:windir` | Sets up only this Windows installation, not every one the installer finds |
| `/ALL` | Sets up every Windows installation found, without asking which ones |
| `/NOWIN` | The DOS driver only: no Windows is looked for or changed. With `/DOS`, a Windows 95, 98 or ME's `IOS.INI` still gets the safe-list entry |
| `/STD` | For real and standard mode. Sets up `RDCUMOUS.DRV` and `RDCUWHL.EXE` when both are in the package. Copies the applicable sound files to Windows' `SYSTEM` folder and updates `SYSTEM.INI`. Windows 3.1 uses `RDCUSND.DRV`. Windows 3.0 uses `RDCUBEEP.DRV` and also takes `RDCUSND.DRV` with the Multimedia Extensions. Start Windows with `WIN /S` for standard mode or `WIN /R` for real mode on Windows 3.0. Without `/STD` and without the sound and MIDI part, Setup keeps the existing sound selections; it still sets up the mouse for 386 enhanced mode, except in the cases under [386 enhanced mode](#386-enhanced-mode). See `win3-mouse.md` and `sound.md` |
| `/DOS` | On a computer with Windows 95, 98 or ME installed, adds the DOS driver line to eligible `CONFIG.SYS` configurations and adds `RDCUDOS.SYS` to the `IOS.INI` safe list. Without `/DOS`, Setup skips those edits. Windows ME itself does not load real-mode drivers from `CONFIG.SYS` |
| `/WAPI` | Adds a line to load `RDCUWAPI.COM` in `AUTOEXEC.BAT`, before its first command other than `ECHO` or `REM`, so that programs written for WINUSB find its programming interface (`winusb-interface.md`). Setup copies the program if the package contains it, with or without the switch. Setup only adds a line or updates the path on an existing line if the installation folder contains `RDCUWAPI.COM` and Setup detects no Windows 95, 98 or ME installation. Setup updates an existing line even without the switch. When you use `/WAPI` and the program is present, Setup reports if it skips the edit because it detected Windows 95, 98 or ME |
| `/COMM` | Sets up `RDCUCOMM.DRV` and `RDCUCSV.EXE` for standard mode on Windows 3.0 or 3.1, or real mode on Windows 3.0, where `comm.drv` is absent or names Windows' own driver ([communications driver](win3-comm.md)). It serves PC serial (UART) and BIOS printer (LPT) ports in real and standard mode. USB serial ports use the `RDCUCSV.EXE` helper in Windows 3.1 standard mode and Windows 3.0 real mode. The driver refuses USB serial opens in Windows 3.0 standard mode |
| `/SHOW` | Shows the installation without changing anything: this Setup's version and the one installed, the folder, the driver lines in `CONFIG.SYS` and `FDCONFIG.SYS`, the settings file, the Windows installations recorded as set up and any found set up but not recorded, the kept originals (`.RDU`), and whether an interrupted run is waiting to be finished. It does not finish one |
| `/CHOICES` | Takes the choices made in `SETUP.EXE` and asks only whether to restart. No other switch can stand beside it. At the end Setup asks whether to restart the computer ("Installing from Windows 3.x", above) |
| `/Y` | Asks no question. Every Windows installation found is set up, as with `/ALL`, and the start disk maker is not offered. If more than 16 installations are found, the list is incomplete, so Setup stops with exit code 4 and changes nothing; name one with `/W:windir` |
| `/PLAIN` | Plain text, without the full screen |
| `/Q` | Prints only questions, warnings, failures and the last line, which gives the outcome. Give it before `/O`: a `/Q` after `/O` is the driver's own switch |
| `/PARTS:list` | The optional parts the driver loads: `ALL`, `NONE`, or any of `SER` (serial ports), `SND` (sound and MIDI), `CAM` (cameras), `TB` (Thunderbolt and USB4), `XFER` (let DOS programs use other USB devices) and `BT` (Bridge to Bluetooth App), with commas between them; `LAP` (built-in touch pad, touch screen and keyboard) may stand beside them |
| `/SERIAL:screen` | A serial touch screen for the part for built-in devices: its port and controller, as in `COM2,elo`, with a rate and an IRQ where they differ, or `NONE` to drop the one set |
| `/I2CKBD:value` | The built-in I2C keyboard. `ON`: this driver types it (Setup does this itself where the K key you are asked to press does not arrive). `OFF`: it does not, for a PC on which its keys come twice. `ASK`: Setup asks for the K key again; after `OFF` or `ON`, first run `/I2CKBD:OFF` and restart, with another keyboard at hand |
| `/SET:Name=value` | Writes a setting to `RDCUSBD.INI`. Repeat before `/O` to set several values |
| `/O switches...` | Gives Setup the driver's switches (`dos-driver-switches.md`). Keyed switches that pass validation go into `RDCUSBD.INI`, and the remaining switches go on the driver line. `/WINVXD:` is not taken here: Setup exits with code 1 and changes nothing. Each boot configuration's driver line keeps its own `/WINVXD:` through every run of Setup |
| `/?` | The usage text; no change is made |

Without `/W:`, the installer looks at the root and the first two folder levels of each local fixed disk, and checks each folder listed in `PATH`. It counts a folder found twice once, and lists up to 16 installations; if it finds more, it says that the list was cut. Use `/W:windir` to select a folder directly. It tells Windows 1.0x, 2.x, Windows/386 2.x, 3.0 (with the Multimedia Extensions), 3.1, Windows for Workgroups 3.11, Windows 95, 98, 98 Second Edition and ME by the files of the installation and the version of its `SYSTEM\USER.EXE`. Setup asks which installations to configure when input comes from the console and neither `/W:` nor `/ALL` is given. With redirected input, Setup skips the prompt and leaves all discovered installations selected.

The installer writes the driver's line into each `CONFIG.SYS` configuration that loads an XMS driver, after that configuration's memory manager and its other `DEVICE` lines, and keeps a `CONFIG.SYS` menu in step; a configuration that loads none gets no line.

It stages the package's files beside their places and swaps them in together, so a full disk while they are copied or replaced leaves the package's files as they were.

Then it edits `CONFIG.SYS`, `AUTOEXEC.BAT`, `IOS.INI` and the files of each Windows installation one at a time, each through a staged copy of its own. The communications driver and its `SYSTEM.INI` edit are staged and swapped together. A failure in one of those edits (a full disk, for one) leaves that file as it was but does not take back the package files or the files edited before it, and the installer stops there. It keeps the original of each file it changes beside it with the extension `RDU` (`CONFIG.RDU`, `AUTOEXEC.RDU`, `SYSTEM.RDU`, `WIN.RDU`, `PROGMAN.RDU`, `IOS.RDU`), for the uninstaller.

### The folders Setup reads

Extract the whole archive with its folders, and run `RDCUINS` in its
`dos` folder. Setup takes the DOS files from the folder it is in, whatever
the current directory. It takes the two files for Windows in 386 enhanced
mode, `RDCUENH.386` and `RDCUW30.386`, from the `win1-3` folder beside
`dos`. It needs them when you select a Windows 3.0 or 3.1 installation, when the
installation folder already holds either file, or when a `/WINVXD:` switch
or the `RdcUsbDosWinVxd` setting names one.

Before it changes anything, Setup compares the files it needs with the list
in `RDCUDIST.TXT`. If a file or the `WIN1-3` folder is missing, or a file
differs, Setup names it and exits with code 1. Extract the whole archive
again, then run Setup again. If you installed into the extracted `DOS`
folder itself, its `RDCUSBD.INI` holds your settings and may differ.

If the folder has no `RDCUDIST.TXT`, Setup looks for the two files beside
itself. Where they are missing, it warns that Windows in 386 enhanced mode
will have no USB from this package, and goes on. If a `/WINVXD:` switch or
the `RdcUsbDosWinVxd` setting needs them, it exits with code 1 instead.

`RDCUDOS.SYS` and the two files must come from the same download. Setup
refuses a mixed set with exit code 1 and changes nothing.

### Other rdc packages

If rdc-platform-drivers or rdc-winhid is installed, Setup and `/SHOW` name
it with its version, or `version unknown` if it cannot be read. Setup
changes none of its lines or settings, and puts the `RDCUDOS.SYS` line after
its lines. If a `CONFIG.SYS` menu configuration has no place after them,
Setup writes no driver line there and says so.

### Windows ME

With `/DOS` on a computer that starts Windows ME, Setup says that Windows
ME's own start does not load the `RDCUDOS.SYS` line. The driver serves
MS-DOS 8.0 started from a start disk.

### The memory Setup reports

At the end, Setup prints how much memory the driver takes with the settings
chosen: the bytes that stay in DOS memory and the size of its XMS pool, for
each boot configuration it wrote, and the XMS that `RDCUCORE.BIN` takes.
Restart to see where DOS loads the driver and what Windows takes. `/Q`
leaves these lines out.

### Running Setup from a batch file

Use `/Y` to answer no questions and `/Q` to print less. For example, this
sets up the DOS driver alone and then checks the result:

```
RDCUINS /NOWIN /Y /Q
IF ERRORLEVEL 1 ECHO Setup did not finish
```

The exit codes are listed below. `RDCUINS /SHOW` shows what is installed
without changing it, and `RDCUINS.LOG` in the installation folder lists what
each run changed.

### Upgrading

Run the newer package's `RDCUINS` over the installed one; there is no need
to remove the old one first. Setup compares its own version with the one
recorded in the installation folder before it changes anything:

- If the installed version is older or the same, Setup installs over it.
  Your `RDCUSBD.INI` settings and the mixer settings in `RDCUSND.VOL` are
  kept.
- If the installed version is newer, Setup stops with exit code 6 and
  changes nothing. Run the newer Setup instead, or remove the newer
  version with `RDCUUNI` first. A Setup from before this check does not
  read the record and does not refuse.
- If the folder holds a driver installed before versions were recorded,
  Setup says so and upgrades it.
- If the record is damaged, Setup stops with exit code 1 and changes
  nothing. Run `RDCUINS /SHOW` to look at the installation, or `RDCUUNI` to
  remove it.

If an upgrade is cut short, for example by a power cut, run the same Setup
again to finish it. If that run stops because a file is not this program's, the
interrupted run may have left it. Rename that file and run Setup again.

Setup records at most 16 Windows installations. If a run would set up a
17th, Setup stops with exit code 1, names the recorded ones and changes
nothing. Remove the package from one of them with `RDCUUNI /W:windir`
first. `/NOWIN` records none.

### Setup's exit codes

| Exit code | Meaning |
|---|---|
| 0 | Done, warnings included, or the usage text shown |
| 1 | A bad argument, a failed step, or a damaged state file |
| 2 | Windows or a task switcher is running |
| 3 | The editor ran out of memory |
| 4 | Under `/Y`, Setup stopped at a question with no safe answer; nothing of the run changed |
| 5 | Another DOS USB driver, or an active part of WINUSB in a selected Windows, was found |
| 6 | A downgrade was refused; nothing of the run changed |

A failure of the start disk maker does not change Setup's exit code.

## Choosing the parts

Keyboards, mice, USB disks and CD drives are always loaded. Serial ports, sound and MIDI, cameras, Thunderbolt and USB4, access to other USB devices for DOS programs, the Bridge to Bluetooth App, and built-in touch pads and touch screens are optional. A new installation starts with these ticked: serial ports; sound and MIDI and cameras, on a computer with 16 MB of memory or more; Thunderbolt and USB4, where the computer has such a controller; and the Bridge to Bluetooth App. Access to other USB devices for DOS programs starts clear. Setup asks, and Enter keeps the marked ones; `/Y` takes the same; `/PARTS:` gives any other set. `/STD` takes sound and MIDI, `/COMM` serial ports and `/WAPI` the transfers. An update keeps what you have.

To change the choice later, run `RDCUINS` again, or edit `RDCUSBD.INI` (see [the settings file](dos-settings-file.md)), then restart the computer.

The Bridge to Bluetooth App does nothing by itself: it needs BTWIN, which you install separately, in Windows 3.x in 386 enhanced mode. Setup adds a `device=` line for `RDCUBTB.386` to `SYSTEM.INI`.

If Windows does not start after you install BTWIN, remove the line `device=BTWUART.386` from the `[386Enh]` section of SYSTEM.INI. A USB adapter does not need it.

## Built-in touch pads, touch screens and keyboards

The driver for them, `RDCULAP.SYS`, is an optional part. Setup writes its line above `RDCUDOS.SYS` and, for I2C devices, the line of `PLATDRV.SYS`: see [Built-in touch pads, touch screens and keyboards](dos-builtin-devices.md). Setup asks for the port of a serial touch screen; run `RDCULAPC` once in DOS to calibrate it.

The uninstaller takes out every `RDCULAP.SYS` line and every `PLATDRV.SYS` line that loads `RDCULAPI`, also one you wrote by hand. Unless you give `/K`, it deletes the driver's files in the installation folder, the calibration included. Files you copied to another folder stay.

## Running the uninstaller

1. Exit Windows to DOS. The uninstaller removes the `RDCUDOS.SYS` and
   `RDCUCD.SYS` lines without a menu number from `FDCONFIG.SYS` and
   `CONFIG.SYS`. Remove lines you gave a menu number yourself. Undo any
   `LASTDRIVE` change you made in `FDCONFIG.SYS` solely for the USB CD drive.
   If you added `RDCUCD01` to a SHSUCDX or MSCDEX command by hand, including
   in `DOSSTART.BAT`, remove its device entry and keep entries for other
   drives. Remove the whole command only if it served just `RDCUCD01`.
   If you added the two SHSUCDX lines for FreeDOS to `FDAUTO.BAT`, delete both.
   Remove any `RDCUWAPI.COM` command you added by hand to `FDAUTO.BAT`
   or `DOSSTART.BAT`.
2. Run `RDCUUNI` with the options below.
3. Review the list of changes. Confirm at the `Continue` prompt unless you
   used `/Y`.

4. Restart the computer to unload the driver. With `/REBOOT`, press a key
   when the uninstaller prompts you to restart.

```
RDCUUNI [/K] [/W:windir] [/Y] [/REBOOT] [/?]
```

| Switch | What it does |
|---|---|
| `/K` | Keeps the package's files in the installation directory. Everything else the uninstaller does still happens: it takes the driver's line out of `CONFIG.SYS` and the CD and `RDCUWAPI.COM` lines out of `AUTOEXEC.BAT`, changes `SYSTEM.INI`, `WIN.INI` and `PROGMAN.INI` back, takes the safe-list entry out of `IOS.INI` on a Windows 95, 98 or ME, and deletes the driver and program group files it wrote in Windows, putting back the original driver selections in `SYSTEM.INI` (see [sound](sound.md) and [communications driver](win3-comm.md)) |
| `/W:windir` | Cleans only this Windows installation. If no other Windows installation still has this package's changes, the DOS lines and the package's files are removed too. Otherwise they stay, `RDCUUNI` names the other installations, and it exits with code 1 |
| `/Y` | No questions: changes what it lists without asking |
| `/REBOOT` | Prompts for a key to restart the computer when removal succeeds, with or without `/Y`. The Uninstall item uses this switch when Windows can launch the uninstaller |
| `/?` | The usage text; no change is made |

| Exit code | Meaning |
|---|---|
| 0 | Done, nothing to remove, or the usage text shown |
| 1 | A bad argument, a failed step, a removal that needs another run, or the confirmation declined |
| 2 | Windows or a task switcher is running |
| 3 | The editor ran out of memory |

One run cleans up to 16 Windows installations. If more have this
package's changes, `RDCUUNI` cleans 16, keeps the DOS lines and the
package's files, names the rest and exits with code 1. Run it again until
it says that the package is uninstalled.

If a file in a Windows folder cannot be deleted, `RDCUUNI` names it and
exits with code 1. Run it again to finish.

If one of a Windows installation's files cannot be read or edited, for
example because `WIN.INI` has text after an end-of-file mark, `RDCUUNI`
names that installation, cleans the others, keeps the DOS lines and the
package's files and exits with code 1. Repair the file, then run `RDCUUNI`
again.

If you took the driver's line out of `CONFIG.SYS` yourself, run the
`RDCUUNI` that is in the installation directory, not another copy.

The uninstaller first cleans the installations that fewer earlier runs left unfinished. Among those it takes the ones that still have this package's lines before the ones with only its files left, and of each kind the ones Setup recorded first. It deletes `RDCUINS.INI` and `RDCUINS.LOG` with the package's files; with `/K` it keeps both and takes off the record each Windows installation it has cleaned.

The files of the folder it was started from are kept, unless `CONFIG.SYS` loads the driver from there. `/K` keeps the package's files only: the configuration edits and the Windows 3.x file deletions above are made either way.

Windows 1.0x and 2.x use the DOS driver for USB keyboards and drives.
See [mouse support in Windows 1 and 2](win12-mouse.md) for INT 33h and
Windows 2.03 pointer support. Installation and removal leave their
Windows files intact.

## 386 enhanced mode

Setup sets this up by itself for Windows 3.0, Windows 3.1 and Windows for
Workgroups 3.11. No switch is needed.

- It copies `RDCUENH.386` (Windows 3.1 and 3.11) or `RDCUW30.386` (Windows
  3.0) from the download's `WIN1-3` folder beside `RDCUDOS.SYS`.
- It adds `/WINVXD:31` (`/WINVXD:30` for Windows 3.0) to the driver's line.
- It selects `RDCUMOUS.DRV` and the wheel helper for the Windows mouse, except
  in the cases below, and makes the RDC USB program group.

Where `RDCUMOUS.DRV` is not yet selected, Setup keeps your Windows mouse driver, and warns, in these cases. A USB mouse
then does not work in 386 enhanced mode in that Windows.

- The DOS mouse driver reports a serial, bus, InPort or HP mouse.
- No DOS mouse driver answers, the BIOS reports no PS/2 mouse, and the
  computer has a serial port: a serial mouse may be there. If your only
  mouse is a USB mouse, run Setup with `/STD`.
- `SYSTEM.INI` names another maker's mouse driver, in `mouse.drv=` or in
  `[386Enh]` `mouse=`, or `mouse.drv=` names a folder or drive.
- A choice of your startup menu loads this Windows without the driver's
  `/WINVXD:` switch, with the other Windows version's switch, or with
  `/NOVXD`.

`/STD` selects `RDCUMOUS.DRV` anyway, where the mouse files are in the
package, except where `mouse.drv=` names a folder or drive or `[386Enh]`
`mouse=` names another maker's driver. A serial or bus mouse then stops
working in Windows. Setup cannot find a bus mouse that no DOS driver serves:
if yours stops working, put your old `mouse.drv=` line back in `SYSTEM.INI`.
Removing the driver puts your old mouse driver back. It leaves a driver you
chose later, and uses Windows' `MOUSE.DRV` if the old one cannot be used.

One `CONFIG.SYS` line serves one of the two drivers. On a computer with both
Windows 3.0 and Windows 3.1 or 3.11, Setup chooses `/WINVXD:31` and warns
that Windows 3.0 gets no USB in 386 enhanced mode. A `/WINVXD:` or `/NOVXD`
that you wrote yourself is kept.

What works there, and what does not, is in
[Windows in 386 enhanced mode](dos-driver-limits.md#windows-in-386-enhanced-mode).

## Installing by hand for 386 enhanced mode

Do this only if you did not use Setup.

1. Copy `RDCUDOS.SYS` and `RDCUCORE.BIN` from the `DOS` folder to one folder,
   such as `C:\RDCUSB`.
2. Copy `RDCUENH.386` (Windows 3.1 and 3.11) or `RDCUW30.386` (Windows 3.0)
   from the `WIN1-3` folder to the same folder.
3. In `CONFIG.SYS` (`FDCONFIG.SYS` if FreeDOS uses it), load the driver with
   `DEVICE=`, not `DEVICEHIGH=`, after `HIMEM.SYS` and any memory manager
   such as `EMM386` (with its VCPI service on), and add the switch:

   ```
   DEVICE=C:\RDCUSB\RDCUDOS.SYS /WINVXD:31
   ```

   Use `/WINVXD:30` for Windows 3.0.
4. Copy `RDCUMOUS.DRV` and `RDCUWHL.EXE` into Windows' `SYSTEM` folder. In
   `SYSTEM.INI`, section `[boot]`, set `mouse.drv=rdcumous.drv`. In
   `WIN.INI`, section `[windows]`, add `rdcuwhl.exe` to `load=`.
5. For a USB CD or DVD drive, also set up [the CD device and MSCDEX or
   SHSUCDX](dos-cd-drives.md).
6. Restart the computer and start Windows with `WIN`.

The uninstaller removes the empty `load=` and `run=` keys it leaves behind where the kept `WIN.INI` shows that Setup added them. It keeps a program group file that another Windows installation still uses. It puts the kept original back byte for byte only if Setup took that original itself, the file has not changed since Setup's last edit, the lines that remain match the original, and the drivers it would select again are still there. Otherwise it takes out only this package's lines and keeps the original.

## The Uninstall item

For supported Windows 3.x installations, Program Manager creates the RDC USB group the next time it starts. The Read Me item opens `MANUALS\INDEX.TXT` in Notepad when the package includes that file. Setup asks Program Manager for the group at up to 3 starts of Windows. If the group is still missing after that, run Setup again.

1. Save your work. Remove any startup entries you added by hand as
   described under "Running the uninstaller", then open Uninstall in
   the RDC USB group.
2. Select OK in the confirmation dialog.

3. On Windows 3.1, Windows closes and starts the DOS uninstaller with
   `/REBOOT` through `ExitWindowsExec`. On Windows 3.0, confirm the second
   prompt to close Windows, then run `RDCUUNI` from DOS.
4. Review and confirm the changes as described under "Running the uninstaller".

The group item runs the helper with the uninstaller's path. The command
below is an example of the item Setup writes.

```
RDCUGRP /U C:\RDCUSB\RDCUUNI.EXE
```

| Switch | What it does |
|---|---|
| `/U <uninstaller>` | Opens the Uninstall dialog and uses the supplied DOS uninstaller path |
| `/R` | What `SETUP.EXE` runs for its Remove on Windows 3.1. Alone: where the RDC USB group holds an item that is not Setup's, Setup's own items are taken out of it. With the uninstaller's path and switches after it: the programs are asked whether Windows may close; where the RDC USB group holds an item that is not Setup's, Setup's own items are taken out of it; Windows closes and the uninstaller runs in DOS; where Windows does not close, the items are put back |

## What the installer writes

- **The driver's line:** `DEVICE=<directory>\RDCUDOS.SYS` in `CONFIG.SYS`, with the switches that have no INI key (`dos-driver-switches.md`, `dos-driver-limits.md`).
- **The CD device:** the lines for `RDCUCD.SYS`, `LASTDRIVE` and MSCDEX, where `RDCUCD.SYS` is available. If Setup detects no Windows 95, 98 or ME installation from the DOS startup disk, it updates an existing MSCDEX line or adds one if it finds `MSCDEX.EXE` (`dos-cd-drives.md`).
- **The mouse driver and the helper,** for 386 enhanced mode and with `/STD`: `SYSTEM.INI` section `[boot]`, `mouse.drv=rdcumous.drv` and its description; `WIN.INI` section `[windows]`, `RDCUWHL.EXE` in `load=` (`win3-mouse.md`).
- **The sound drivers, with `/STD`:** `RDCUSND.DRV` and `RDCUBEEP.DRV` where the package holds them and the Windows is one that takes them, in Windows' `SYSTEM` folder; `SYSTEM.INI` sections `[drivers]` and `[boot]` name them, and section `[RdcUsb]` keeps what each replaced (`RdcUsbOldWave`, `RdcUsbOldMidi`, `RdcUsbOldAux`, `RdcUsbOldSound`), for the uninstaller (`sound.md`). These are for real and standard mode.
- **The communications driver, with `/COMM`:** `RDCUCOMM.DRV` and `RDCUCSV.EXE` in Windows' `SYSTEM` folder, the `[boot]` `comm.drv` selection and its saved original in `SYSTEM.INI` ([communications driver](win3-comm.md)).
- **The helper's settings:** in `WIN.INI`, section `[RdcUsbWheel]`, `RdcUsbWheelLines` as `3` and `RdcUsbWheelInvert` as `0` where they are not there yet (`win3-mouse.md`).
- **The program group's request:** in `WIN.INI`, section `[RdcUsbGroup]`, the item `RdcUsbGroupItems` for `RDCUGRP.EXE`, and `RDCUGRP.EXE` in section `[windows]` `run=`, so Program Manager can create the group. The group includes a Camera item when `RDCUCAM.EXE` is present and the camera part is chosen. Cameras work in real, standard and 386 enhanced mode.
- **The safe list:** `RDCUDOS.SYS` in `IOS.INI` section `[SafeList]` with `/DOS` on a Windows 95, 98 or ME, so that Windows keeps its own disk access and shows no performance warning (`dos-driver-limits.md`).
- **The old mouse driver:** in `SYSTEM.INI`, section `[RdcUsb]`, `RdcUsbOldMouse` and `RdcUsbOldMouseDesc` hold the mouse driver and its description that were there before `RDCUMOUS.DRV` was written, so that the uninstaller can put them back.

- **Setup's record:** `RDCUINS.INI` in the installation folder holds the version installed and the Windows installations set up. Only Setup and the uninstaller write it; do not edit it.
- **Setup's log:** `RDCUINS.LOG` in the installation folder gets one line for each file copied or edited, each original kept and each Windows installation set up, after a line naming the version. The uninstaller adds its own lines, unless it cleans only some of the Windows installations of a package installed before versions were recorded.
- **The mixer settings:** an installed `RDCUSND.VOL` is never replaced, since it holds your mixer settings.

If `RDCUMKB.EXE` is available, Setup offers to make a floppy or partition start from a USB disk (`dos-usb-boot.md`).

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL INSTALL.TXT 2 -->
```text
Before you install
------------------

  1. Exit Windows to DOS and remove any other DOS USB driver.
  2. Change to the DOS folder of the download, which holds RDCUINS.EXE.

```
<!-- /MANUAL -->

<!-- MANUAL INSTALL.TXT 3 -->
```text
Installing and removing
-----------------------

Installing from Windows 3.x

  1. Extract the whole download to a hard disk, in a folder with short
     names and no spaces.
  2. In Windows, start SETUP.EXE in the top folder of the download.
  3. Make your choices, then choose Install.
  4. Setup works in the window. An update or a removal is finished when the
     PC restarts: it then restarts once more by itself. Do not switch it
     off until then. If Setup says that it has to work in DOS, Windows 3.1
     closes and Setup runs there; for Windows 3.0, write down the command
     shown and run it at the DOS prompt. A new installation is made in DOS
     where Windows runs in real mode, or where files of an earlier
     installation or an interrupted run are found.
  5. At the end, choose Restart now or Restart later. In Windows 3.0 there
     is only Close: close Windows and restart the computer yourself. USB
     works after the restart.

  To remove the driver, start SETUP.EXE and choose Remove.
  Setup also sets up USB for 386 enhanced mode.
  On Windows 95 and 98, run the command shown in MS-DOS mode.
  On Windows ME, SETUP.EXE shows only the command to install with. Start
  the PC from a start disk and run it there. To remove the driver, start
  from that disk again and run C:\RDCUSB\RDCUUNI.

Installing from DOS

  1. Run RDCUINS. If Windows 95, 98 or ME is installed, use RDCUINS /DOS.
     The default directory is \RDCUSB on the boot drive.
     Setup copies RDCUXFER.EXE if it is in the package.
  2. Choose which Windows installations to set up when prompted.
     Then read what Setup will do and answer Y to go on.
  3. On FreeDOS, Setup writes to FDCONFIG.SYS and FDAUTO.BAT where they
     exist. It adds one line without a menu number, which runs for every
     menu choice. If Setup says it wrote nothing, add the RDCUDOS.SYS
     DEVICE= line yourself, after XMS, any V86 manager and earlier block
     drivers. Keep VCPI enabled.
  4. Restart into DOS. Setup skips CONFIG.SYS sections without XMS.
     For Windows ME, use a startup disk that loads RDCUDOS.SYS.

Upgrading

  1. Run the newer package's RDCUINS over the installed one. Your settings
     are kept. If the installed version is newer, Setup stops with exit
     code 6 and changes nothing.

More switches for RDCUINS. Put them before /O.

/SHOW
  Shows what is installed and changes nothing: the versions, the driver
  lines, the settings file, the Windows installations set up, the kept
  originals and whether an interrupted run is waiting to be finished.

/Y
  Asks no question. Setup sets up every Windows installation it finds and
  does not offer the start disk maker. If it finds more than 16, it stops
  with exit code 4 and changes nothing. Name one with /W:windir instead.

/Q
  Prints only questions, warnings, failures and the outcome. A /Q after
  /O is the driver's own switch.

To set up the DOS driver alone from a batch file:

     RDCUINS /NOWIN /Y /Q
     IF ERRORLEVEL 1 ECHO Setup did not finish

With /STD, Setup selects the mouse and wheel helper if both are present
and any applicable sound drivers found. Use it for Windows 3.0 real mode
or 3.0 or 3.1 standard mode. If you also start the same
installation in 386 enhanced mode, leave /STD off and choose the Sound
and MIDI part.

386 enhanced mode (Windows 3.0, 3.1, Windows for Workgroups 3.11) is set
up by itself: Setup copies RDCUENH.386 or RDCUW30.386 beside the driver,
adds /WINVXD:31 or /WINVXD:30 to the driver's line and selects the mouse
driver (an RDCUMOUS.DRV already selected is brought up to date). Otherwise it
keeps your mouse driver and warns, and a USB mouse then does not work in
enhanced mode, where a serial or bus mouse may be there, another
maker's mouse driver is named, mouse.drv= names a folder or drive, or a
startup choice loads Windows without its /WINVXD switch. If your only mouse is
USB and Setup keeps the driver for a serial port, use /STD. /STD selects
RDCUMOUS.DRV except where the line names a folder or drive or [386Enh]
mouse= names another maker's driver; a serial or bus mouse then stops
working in Windows. With Windows 3.0 and 3.1 on one computer, only 3.1 gets USB
in 386 enhanced mode. By hand: copy the .386 file from WIN1-3 beside
RDCUDOS.SYS, load it with DEVICE= (after XMS and any memory manager) and
/WINVXD:31 (or 30), copy RDCUMOUS.DRV and RDCUWHL.EXE into Windows'
SYSTEM folder, set mouse.drv=rdcumous.drv in SYSTEM.INI and add
rdcuwhl.exe to load= in WIN.INI.

RDCUINS /DOS adds the driver's CONFIG.SYS and IOS.INI lines on a machine
with Windows 95, 98 or ME. RDCUUNI removes them (see LIMITS.TXT, "Windows
started from DOS").

Removing

  1. Exit to DOS. Remove RDCUDOS.SYS and RDCUCD.SYS lines you gave a menu
     number in FDCONFIG.SYS. Undo any manual LASTDRIVE change for the CD drive.
     Remove RDCUCD01 from hand-edited SHSUCDX or MSCDEX commands, including
     in DOSSTART.BAT. Keep other devices. Delete commands left with none.
     If you added the two SHSUCDX lines for FreeDOS to FDAUTO.BAT, delete both.
     Remove any RDCUWAPI commands you added to DOSSTART.BAT.
  2. Run RDCUUNI, review and confirm.
  3. If it ends with exit code 1, read its last lines. It cleans up to 16
     Windows installations in one run and keeps the package until all are
     clean. Run RDCUUNI again to finish.
  4. Restart after removal succeeds to unload the driver.

/W:windir cleans one Windows installation only. If no other one still has
this package's changes, the DOS lines and the package's files go too. /K
keeps the package's files. /Y asks no question. RDCUUNI ends with exit code 0
when it is done or finds nothing to remove, 1 when something is left or you
answered no, 2 when Windows is running and 3 when it ran out of memory.


```
<!-- /MANUAL -->

<!-- MANUAL INSTALL.TXT 4 -->
```text
Another DOS USB driver
----------------------

  1. Remove WINUSB or any other DOS USB driver. For WINUSB, run its
     UNINUSB.EXE to remove its DOS and Windows parts.
  2. Run Setup. If it finds a known driver, it names the file and exits
     with code 5 before making changes.
  3. Use /HC: and /NOHC: to select the controllers this driver serves.

```
<!-- /MANUAL -->
