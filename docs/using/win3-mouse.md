# The Windows 3.x mouse driver and the wheel helper

`RDCUMOUS.DRV` is a mouse driver for Windows 3.0 in real mode and Windows 3.0 and 3.1 in standard mode, and it serves 386 enhanced mode too (below). For real and standard mode, and for a USB mouse in any mode, the active DOS startup configuration must load `RDCUDOS.SYS`.

- In real and standard mode `RDCUMOUS.DRV` moves the Windows pointer with a USB mouse or with a PS/2 mouse
  or touchpad that `RDCUDOS.SYS` reads through the BIOS.
- The DOS driver reads PS/2 movement and three buttons. It does not read a PS/2
  wheel. If the BIOS uses its pointing-device calls for its own USB mouse, it
  does not pass through the PS/2 mouse.
- `RDCUWHL.EXE` scrolls the window under the pointer when you turn the wheel. Click the wheel and move the mouse to autoscroll.
- On Windows 3.0, the fourth and fifth buttons do nothing and `RdcUsbXButtons` has no effect.

In 386 enhanced mode (plain `WIN` on a 386 with enough memory, or `WIN /3`) `RDCUMOUS.DRV` moves the pointer of a USB mouse, through the enhanced mode driver, which `/WINVXD` on the DOS driver's line loads, and of a PS/2 mouse, through the BIOS (movement and buttons, no wheel). Setup arranges both, but keeps your mouse driver where a serial or bus mouse may be there or another maker's driver is named ([386 enhanced mode](dos-driver-install.md#386-enhanced-mode)). Windows uses one mouse driver for all its modes. Without the enhanced mode driver it moves only a PS/2 mouse: for a USB mouse keep the enhanced mode driver loaded.

## Setting it up

1. Run Setup. It selects the mouse driver for 386 enhanced mode by itself, unless it keeps yours (above). For real or standard mode only, run `RDCUINS /STD` from the download's `DOS` folder.

2. [Check the DOS startup configuration](dos-driver-install.md#running-the-installer)
   and make any required edits before restarting into a configuration that
   loads `RDCUDOS.SYS`. Setup adds the driver only where an XMS driver is loaded:
   to `CONFIG.SYS`, or on FreeDOS to `FDCONFIG.SYS` where that file exists.
3. Start Windows with `WIN /S` (standard mode) or, on Windows 3.0, `WIN /R` (real mode).

For either manual setup method below, follow step 2 above and restart DOS
into a configuration that loads `RDCUDOS.SYS` before starting Windows.

To set up the driver and helper by hand:

1. Copy `RDCUMOUS.DRV` and `RDCUWHL.EXE` into `C:\WINDOWS\SYSTEM`.
2. In `SYSTEM.INI`, section `[boot]`, set `mouse.drv=rdcumous.drv`.
3. In `WIN.INI`, section `[windows]`, add `rdcuwhl.exe` to `load=`.

4. Start Windows with `WIN /S` (standard mode) or, on Windows 3.0, `WIN /R` (real mode).

You can also use Windows Setup to select the driver:

1. Run `SETUP` in the Windows folder from the DOS prompt.
2. Select the mouse line and choose the last entry in the list, for a disk provided by a hardware manufacturer.

3. Enter the download's `DOS` folder, which holds `OEMSETUP.INF` and `RDCUMOUS.DRV`. Select `USB + PS/2 mouse with wheel (RDC)`. If Windows 3.0 Setup asks for the folder again while copying, enter it again.
4. Copy `RDCUWHL.EXE` into `C:\WINDOWS\SYSTEM` and add `rdcuwhl.exe` to `load=` in the `[windows]` section of `WIN.INI`.
5. Start Windows in real or standard mode as above.

In real and standard mode the wheel also scrolls without the helper, where a program follows the Up and Down keys: `RDCUDOS.SYS` types three of them for each notch by default. In 386 enhanced mode the wheel needs the helper. While the helper runs, it does the scrolling instead. `RDCUWHL /U` ends a running helper.

## The helper's switch

| Switch | What it does |
|---|---|
| `/U` | A second start of `RDCUWHL` with `/U` ends the helper that is running, instead of starting another |

Without a switch the helper starts, reads its settings and runs.

## The helper's settings

In `WIN.INI`, section `[RdcUsbWheel]`, read when the helper starts:

| Key | Default | What it does |
|---|---|---|
| `RdcUsbWheelLines` | 3 | Lines scrolled for each notch of the wheel, 1 to 20 |
| `RdcUsbWheelInvert` | 0 | 1 turns the wheel's direction round |
| `RdcUsbXButtons` | 1 | 1: the fourth and fifth buttons type Alt+Left and Alt+Right (back and forward). Windows 3.1 only: on Windows 3.0 the two buttons do nothing |
| `RdcUsbAutoScroll` | 1 | 1: a click of the wheel over a window with a scroll bar starts autoscroll; the next click or any key ends it |
| `RdcUsbAutoScrollSpeed` | 100 | Autoscroll's speed in percent, 10 to 1000 |
| `RdcUsbNoAutoScroll` | `Internet Explorer_Server,_WwG,EXCEL7,MozillaWindowClass,OperaWindowClass` | Window classes, separated by commas, where a click of the wheel does not start autoscroll. Programs get no middle click from this driver |

The pointer's speed is set by the DOS driver's switch `/SPEED:n` (`dos-driver-switches.md`). The helper also sends the speed that the USB Tree saved (`RDCUTR16.EXE`, its Mouse speed dialog; `usb-tree.md`) to the driver when it starts. That replaces the speed set by `/SPEED:n`.

The helper reads one more key for the saved speed:

| Key | Default | What it does |
|---|---|---|
| `RdcUsbMouseSpeed` | 0 | The pointer speed in percent, 25 to 400, that the helper sends to the driver when it starts; 0, a value outside 25 to 400, or no key sends nothing, and a driver whose interface is older than 0.4 is left alone. Written by the USB Tree's Mouse speed dialog |

## The camera program's folder

`RDCUCAM.EXE` reads one setting of its own from `WIN.INI` (`cameras.md`), section `[RdcUsbCam]`:

| Key | Default | What it does |
|---|---|---|
| `RdcUsbCamFolder` | `C:\` | The folder for photo and video files. The program's Folder... dialog saves this setting |

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL WINDOWS.TXT 1 -->
```text
The Windows 3.x mouse driver and the wheel helper
-------------------------------------------------

RDCUMOUS.DRV serves a USB mouse through RDCUDOS.SYS in Windows 3.0 real
mode and Windows 3.0 or 3.1 standard mode. Load RDCUDOS.SYS from the
active DOS startup file. In these modes RDCUDOS.SYS reads PS/2 mice and
touchpads through the BIOS for motion and three buttons. PS/2 wheels are
unavailable. RDCUWHL.EXE handles the USB wheel. In 386 enhanced mode
RDCUMOUS.DRV moves a USB mouse through the enhanced mode driver (/WINVXD),
which Setup arranges, and a PS/2 mouse through the BIOS, without its wheel.

Setting it up by hand

  1. Copy RDCUMOUS.DRV and RDCUWHL.EXE into C:\WINDOWS\SYSTEM.
  2. In SYSTEM.INI, section [boot], set mouse.drv=rdcumous.drv.
  3. In WIN.INI, section [windows], add rdcuwhl.exe to load=.
  4. Start Windows with WIN /S (standard mode) or, on Windows 3.0, WIN /R
     (real mode).

The helper's settings

In WIN.INI, section [RdcUsbWheel], read when the helper starts:

  RdcUsbWheelLines
      3. Lines scrolled for each notch of the wheel, 1 to 20.

  RdcUsbWheelInvert
      0. 1 turns the wheel's direction round.

  RdcUsbXButtons
      1. 1: the fourth and fifth buttons type Alt+Left and Alt+Right (back
      and forward). Windows 3.1 only: on Windows 3.0 the two buttons do
      nothing.

  RdcUsbAutoScroll
      1. 1: a click of the wheel over a window with a scroll bar starts
      autoscroll; the next click or any key ends it.

  RdcUsbAutoScrollSpeed
      100. Autoscroll's speed in percent, 10 to 1000.

  RdcUsbNoAutoScroll
      Internet Explorer_Server,_WwG,EXCEL7,MozillaWindowClass,
      OperaWindowClass. Window classes, separated by commas, where a
      click of the wheel does not start autoscroll. Programs get no middle
      click from this driver.

The DOS driver's /SPEED:n sets the pointer speed at load time. The
wheel helper applies a saved RdcUsbMouseSpeed when it starts.


```
<!-- /MANUAL -->
