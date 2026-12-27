# The USB Tree: RDCUTR16.EXE for Windows 3.x, RDCUTR12.EXE for Windows 1 and 2, RDCUTRFS.EXE for DOS

Three programs show the USB tree, details, log and report:

- `RDCUTR16.EXE` for Windows 3.x
- `RDCUTR12.EXE` for Windows 1.0x and 2.x
- `RDCUTRFS.EXE` for a full-screen view in DOS

`RDCUTR16.EXE` is the counterpart of WINUSB 1.2's `USBTREE.EXE`
(WINUSB commit `931b07f`).
For line output at the DOS prompt, use [RDCUTRDO](dos-tool.md).

Use the USB Tree to inspect devices, prepare USB storage for removal,
or save a report. The Windows programs can also set the USB mouse speed.

## What it needs

1. Load `RDCUDOS.SYS` from `CONFIG.SYS`, or from `FDCONFIG.SYS` if FreeDOS uses it.
   See the [DOS driver installation instructions](dos-driver-install.md).
2. Start Windows 3.0 in real mode (`WIN /R`), or Windows 3.0 or 3.1 in
   standard mode (`WIN /S`).
3. Start `RDCUTR16.EXE` from the installation folder (the USB Tree item in
   the RDC USB group), or from the download's `DOS` folder. It uses the standard Windows application icon.

Without the driver, the program says "RDCUDOS.SYS does not answer. Load it
from CONFIG.SYS." If the interface major versions differ, it names both.

## The window

```
[Refresh] [Safe removal] [Log] [Save report...] [Mouse speed...] [x] Auto refresh
+--------------------------------+ +----------------------------------------------+
| The driver and its controllers | | The details of the entry chosen              |
| Disks and partitions           | |                                              |
| [] UHCI controller 00:01.2     | |                                              |
|  |-[] 1: USB Keyboard          | |                                              |
|  `-[] 3: USB Flash Disk (D:)   | |                                              |
+--------------------------------+ +----------------------------------------------+
```

The left pane lists:

- "The driver and its controllers", with the driver's state, PCI USB
  controllers and why any were left alone, BIOS disks the driver serves,
  and USB input devices. If the driver serves a Thunderbolt or USB4 host
  interface, this entry also shows the view from `RDCUTRDO /B` (`dos-tool.md`).
- "Disks and partitions".
- Each controller with its ports and devices. Empty root ports are hidden.
  A stopped storage device is marked "safe to remove".

The right pane shows the selected entry's details, including decoded
descriptors for a device when available. The pane holds about 30,000
characters and marks the end if the text is cut short.

| Button | What it does |
|---|---|
| Refresh | Asks the driver again and redraws the list |
| Safe removal | Stops the chosen storage device, after a question; see below |
| Log | Shows the driver's log, the part that fits |
| Save report... | Saves everything as a text file, `RDCUTREE.TXT` unless another name is given |
| Mouse speed... | Sets the driver's pointer speed for relative USB mouse motion. Available when a USB mouse is selected and the driver supports the setting |
| Auto refresh | When checked, the list is asked again every 2 seconds and redrawn when anything in it changed; on at the start |

The keyboard: Alt with a button's underlined letter (R, E, L, S, M, A) presses it; Tab moves between the list and the details; the arrow keys move in the list.

## Safe removal

1. Close every file on the device's drives. In real and standard mode the
   program cannot tell whether a program still has a file open. In 386
   enhanced mode the driver checks; see "In 386 enhanced mode" below.
2. Select the device and click **Safe removal**.
3. Confirm the prompt. The program asks DOS to write its buffers, asks
   the disk cache to commit its changes, then asks the driver to stop the device.
4. Read the result before unplugging the device.

Possible results follow.

- "Device n can now be removed safely.": unplug it.
- "Device n is not stopped: ..." with the reason: it holds the drive DOS started from, the drive DOS started from or the boot disk cannot be told, or a BIOS disk the driver serves is on it.
- "Device n went before it was stopped; data not yet on it may be lost."
- "Device n is not a storage device."
- "Device n is not stopped: DOS's disk reset (or the disk cache's commit) could not be made, ...": what DOS or the cache holds for it may not be on it; nothing was stopped.
- "Flush failed; the device may still have unwritten data." Leave it
  connected. The driver flushes all units before stopping any. If a unit
  fails to stop, earlier units may already be stopped. Use **Safe removal**
  again.

## The report

1. Click **Save report...**.
2. Enter a file name. The program uses the Windows file dialog when
   `COMMDLG.DLL` is available in standard or enhanced mode. It uses its own
   dialog otherwise.
3. Open the report in a text editor such as Notepad to see the columns aligned.

The DOS full-screen program and the built-in dialog of the Windows programs
replace an existing file of that name without asking.

The text file starts with "RDC USB report" and includes the driver and
controllers, tree, disks and partitions, controller and device details,
and the log. If a write fails, the program says "The report is incomplete"
instead of "Report saved."

## The mouse speed

1. Select a USB mouse and click **Mouse speed...**. This requires driver
   interface version 0.4 or later.
2. Move the scroll bar to change the speed immediately, from 25 to 400
   percent. **Default** sets it to 100 percent.
3. Click **OK** to keep and save the speed, or **Cancel** to restore the
   previous speed.

The speed is saved in `WIN.INI`, section `[RdcUsbWheel]`:

| Key | Written | What it holds |
|---|---|---|
| `RdcUsbMouseSpeed` | By the Mouse speed dialog, on OK | The pointer speed in percent, 25 to 400 |

When the wheel helper `RDCUWHL.EXE` starts with Windows (`win3-mouse.md`),
it sends the saved speed to the driver, overriding the startup speed from
`/SPEED:n` (`dos-driver-switches.md`). Without the helper, the current
speed holds until the driver is loaded again.

## In 386 enhanced mode

In 386 enhanced mode USB devices are served by the enhanced mode driver.
`RDCUTR16.EXE`, started as above, shows the tree, the details and the
disks, saves a report and stops a storage device for removal. It reads the
list from that driver. In a DOS window `RDCUTRFS` does the same; `RDCUTRDO`
prints the views and stops a device with `/E`.

What differs from real and standard mode:

- The enhanced mode driver keeps no log. Log shows that the request is
  refused, and Save report puts the same in its Event log section.
- The mouse speed cannot be set.
- Safe removal checks for open files itself, in every DOS window as well as
  in Windows. It refuses, and stops nothing, where one of these holds:

| The result says | What to do |
|---|---|
| "a file is open on it" | Close the file, or the program that has it, and try again |
| "it holds Windows or the swap file" | Leave it connected while Windows runs |
| "DOS is busy, so it may still be written to" | Try again |
| "whether a file is open on it cannot be told" | Leave Windows, then stop the device from DOS |
| "a BIOS disk the driver serves is on it" | Leave it connected, or turn the computer off first |
| "eight devices stopped earlier are still listed" | Restart the computer, then try again |

A device stopped in Windows stays stopped after you leave Windows, and a
device stopped before Windows starts stays stopped in Windows. Take it out
and plug it in again to use it. A disk connected through a hub port numbered
above 15 is the exception: unplug it once stopped, for it is not kept
stopped.

Where the enhanced mode driver serves no list, the program shows only "The
driver and its controllers" with the DOS driver's status and this message:

> Windows has the USB controllers in 386 enhanced mode; the tree is shown in real and standard mode.

A CD or DVD drive, and a stick that also presents itself as one, is not stopped
in 386 enhanced mode: the result says that open files cannot be told. Stop it
from DOS or standard mode, or turn the computer off.

## Windows 1 and 2: RDCUTR12.EXE

1. Load `RDCUDOS.SYS` from `CONFIG.SYS`, or from `FDCONFIG.SYS` if FreeDOS uses it.
2. On MS-DOS 5.0 or later, make sure `DEVICE=C:\DOS\SETVER.EXE` is in
   `CONFIG.SYS`. For Windows 1.0x, run the following command once at the
   DOS prompt, then restart DOS. Windows 1.0x cannot start programs without
   the older version in the table. The MS-DOS table already lists
   `WIN200.BIN` for Windows 2.x.

   ```
   SETVER WIN100.BIN 3.40
   ```

3. `RDCUTR12.EXE` is in the installation folder and the download's `DOS`
   folder. In Windows 1.0x or 2.x, start it from
   MS-DOS Executive or from the `run=` line in `WIN.INI`.

Its window has the same six buttons, the same list, details and dialogs as `RDCUTR16.EXE`'s, with these differences:

- The tree's lines are drawn with characters (`|`, `+-`, `` `- ``) in a plain list, and there is no coloured mark for each kind of entry.
- The details pane holds about 12,000 characters; a longer text ends with a mark that it was cut. The columns are lined up with spaces.
- The report's name is asked in the program's own small dialog.
- On Windows 1.0x the buttons show no underlined letters, but Alt with the same letters (R, E, L, S, M, A) presses them, as on Windows 2.x.
- On Windows 2.03 at 640 by 350, widen the window to see the full Auto refresh check box at the right edge.
- Mouse speed... sets the speed at once and keeps it until DOS starts again; it is not saved, since nothing reads a saved speed when Windows 1 or 2 starts. The driver's `/SPEED:n` switch keeps a speed from the start (`dos-driver-switches.md`).

Safe removal, the report and its name `RDCUTREE.TXT`, and the messages are those of `RDCUTR16.EXE` above.

## At the DOS prompt, full screen: RDCUTRFS.EXE

1. Load `RDCUDOS.SYS` from `CONFIG.SYS`, or from `FDCONFIG.SYS` if FreeDOS uses it.
2. In a DOS text mode with at least 40 columns, run
   `RDCUTRFS [/50] [/M]` to open the full-screen tree. If the driver is
   missing, the details pane says so.
3. Use the keys below to navigate. Press Q to exit.

| Switch | What it does |
|---|---|
| `/50` | In a supported text mode on VGA or EGA, uses 50 rows on VGA or 43 on EGA, then returns to 25 rows at exit |
| `/M` | Monochrome colours on a colour screen; a monochrome screen has them anyway |

```
 RDC USB Tree <version>                                 Auto refresh on   F1 keys
 The driver and its controllers   | the details of the entry chosen
 Disks and partitions             |
 # UHCI controller 00:01.2        |
 +- # 1: USB Keyboard             |
 `- # 2: USB Flash Disk (D:)      |
 Arrows move  Enter fold  Tab pane  R refresh  E remove  L log  S save  A auto  Q quit
```

The tree is on the left, the details of the entry chosen on the right: a controller's PCI ids, place and ports; a port's state; a device's ids, strings, speed, class, the driver that serves it, its power, its interfaces, its disks, partitions and drive letters, and its descriptors; the driver's own entry; the disks.

| Key | What it does |
|---|---|
| Up, Down, Page Up, Page Down, Home, End | Move in the tree, or scroll the details when they have the keyboard |
| Enter or Space | Folds or unfolds the branch of the entry chosen; a folded branch shows `[+]` |
| Left or `-`, Right or `+` | Folds, unfolds |
| Tab | Gives the keyboard to the tree or to the details |
| R or F5 | Asks the driver again |
| A | Turns the automatic refresh, every 2 seconds, off or on; on at the start |
| E or Delete | Safe removal of the USB storage device chosen, after the question "Prepare ... for removal?", answered Y or N |
| L | Shows the driver's log, its newest lines |
| S | Saves the report; the name is asked on the last row, `RDCUTREE.TXT` unless another is typed |
| F1 | Shows the keys |
| Q or Escape | Ends the program |

If an INT 33h mouse driver is available, including the DOS USB driver's
own mouse support, click an entry to select it. Click it again to fold or
unfold it. Click the details pane to give it keyboard focus. A mouse is
optional.

Safe removal says the same answers as `RDCUTR16.EXE` above. The program itself starts on MS-DOS 3.3 and later and on FreeDOS; the driver it shows needs MS-DOS 5.0 or later.

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL WINDOWS.TXT 2 -->
```text
The USB Tree for Windows 3.x
----------------------------

RDCUTR16.EXE, the counterpart of WINUSB's USBTREE.EXE, shows driver status,
controllers, disks, partitions, a USB device tree with details, and the
log. Driver details include the RDCUTRDO /B view where the driver serves
a Thunderbolt or USB4 host interface. The tool stops USB storage for safe
removal, saves its views as text and sets USB mouse speed.

It needs RDCUDOS.SYS loaded and Windows 3.0 real mode (WIN /R) or Windows
3.0 or 3.1 standard mode (WIN /S). In 386 enhanced mode it shows the
devices and stops a storage device for removal, checking for open files;
it keeps no log there and does not set the mouse speed.

  1. Copy RDCUTR16.EXE to a folder of your choice.
  2. Open it from File Manager or Program Manager.

The mouse speed

  1. Select a USB mouse and choose Mouse speed... (interface 0.4 or later).
  2. Move the scroll bar to set 25 to 400 percent. The speed changes as
     the bar moves. Default sets 100.
  3. Choose OK to keep and save the speed, or Cancel to put it back.

The speed is saved in WIN.INI, section [RdcUsbWheel]:

  RdcUsbMouseSpeed
      Written by the Mouse speed dialog, on OK. The pointer speed in
      percent, 25 to 400.


```
<!-- /MANUAL -->
