# Built-in touch pads, touch screens and keyboards

`RDCULAP.SYS` is a second DOS driver, for the devices built into a laptop: touch pads, pointing sticks, touch screens, keyboards on I2C that the PC itself does not type and, on serial ports, touch screens of other PCs. It is separate from the USB driver and is loaded before it.

Setup installs it as the optional part "Built-in touch pad, touch screen and keyboard". The part is ticked where Setup finds such a device, unless another maker's mouse driver is loaded. Setup copies the files and writes the lines below, and asks for the port and controller of a serial touch screen.

To install it by hand instead, copy its files from the `DOS` folder of the download to one folder, and write its lines yourself:

- `RDCULAP.SYS` and `RDCULAP.BIN`;
- `RDCULAPC.EXE`, to calibrate a touch screen;
- for Windows 3.x 386 enhanced mode, `RDCULAP.386`. It needs no line either: `RDCULAP.SYS` loads it from its own folder;
- for I2C devices, `RDCULAPI.MOD`, `PLATDRV.SYS`, `PLATCORE.BIN` and `PLAT.386`. Without `PLAT.386` beside `PLATDRV.SYS`, Windows 3.1 in 386 enhanced mode stops with "Cannot find a device file". It needs no line in `SYSTEM.INI`.

## What it serves

| Device | DOS | Windows 3.x real and standard mode | Windows 3.x 386 enhanced mode |
|---|---|---|---|
| Touch pad on the PS/2 port | Yes | Yes | Synaptics with gestures, others as a plain mouse |
| Pointing stick on the PS/2 port | Yes | Yes | As a plain mouse, served by the BIOS |
| Touch pad or pointing device on I2C (HID over I2C) | Yes | Yes | Yes |
| Touch screen or pen on I2C (HID over I2C) | Yes | Yes | As a plain pointer, without calibration |
| Serial touch screen (`/SERIAL`) | Yes | Yes | No |
| Keyboard on I2C (`/I2CKBD`) | Yes | Yes | Yes |

A plain PS/2 mouse stays with the BIOS in DOS, as before. SMBus is not used: a pad with both connections is used over PS/2.

In Windows 3.x 386 enhanced mode, gestures work on Synaptics touch pads. Other built-in PS/2 pads work there as a plain mouse.

## What you need

- For a mouse in DOS programs: `RDCUDOS.SYS`, or a DOS mouse driver on a BIOS with a PS/2 mouse interface. Programs that need a pointer drawn for them, such as MS-DOS EDIT, need a DOS mouse driver such as CTMOUSE with `RDCUDOS.SYS` too, loaded after it. `RDCULAP.SYS` alone does not give programs a mouse. For a built-in I2C touch pad or pointing stick, at least one of the two must be there: `RDCUDOS.SYS`, or a BIOS with a PS/2 mouse interface.
- An XMS driver such as `HIMEM.SYS`, and a 386 or later. A memory manager is not needed. One that runs DOS in virtual 8086 mode must offer VCPI.
- For Windows 3.x in real and standard mode, the mouse driver `RDCUMOUS.DRV`, and `RDCUWHL.EXE` for scrolling.
- For I2C devices, `PLATDRV.SYS` with `PLATCORE.BIN` and `PLAT.386`, and the module `RDCULAPI.MOD`.

## Lines in CONFIG.SYS

On FreeDOS, write them in `FDCONFIG.SYS` where that file is used: FreeDOS then does not read `CONFIG.SYS`.

The order matters: the XMS driver, the memory manager, then the lines below. The line of `RDCUDOS.SYS` comes after that of `RDCULAP.SYS`.

```
DEVICE=C:\RDCUSB\RDCULAP.SYS
DEVICE=C:\RDCUSB\RDCUDOS.SYS
```

For I2C devices, the platform driver stands above `RDCULAP.SYS`. Keep `/NORELOC`: without it the platform driver can move hardware addresses before the USB driver sees them.

```
DEVICE=C:\RDCUSB\PLATDRV.SYS /NOPS2 /NOTP /NOKBC /NOSMB /NORELOC /M:RDCULAPI
DEVICE=C:\RDCUSB\RDCULAP.SYS
DEVICE=C:\RDCUSB\RDCUDOS.SYS
```

Loaded after `RDCUDOS.SYS`, `RDCULAP.SYS` does not load and says so. A memory manager loaded after it that runs DOS in virtual 8086 mode leaves it unable to run.

`RDCULAP.BIN` and, for I2C, `RDCULAPI.MOD` stay in the folder of `RDCULAP.SYS`. These three must be from the same download: a file from another one is refused. Take `RDCUDOS.SYS` from that download too: with an earlier one there can be no pointer and no message.

Only one `PLATDRV.SYS` loads, that of the first line for it in `CONFIG.SYS`, and it takes `RDCULAPI.MOD` from its own folder. If `CONFIG.SYS` already has a line for another `PLATDRV.SYS`, replace it with the line above. If another product needs that line, do without the I2C devices. With an older `PLATDRV.SYS` and `PLAT.386`, I2C devices can stop working in DOS after Windows 3.x 386 enhanced mode, or not work at all if its line is below that of `RDCUDOS.SYS`.

## Switches of RDCULAP.SYS

| Switch | Effect |
|---|---|
| `/NOPS2`, `/NOTP` | Leaves the PS/2 port alone. The pad is then a plain mouse where the BIOS offers one |
| `/NOKBC` | Sends nothing to the keyboard controller. Only I2C devices and serial touch screens are served |
| `/NOHIDI` | Leaves I2C devices alone |
| `/I2CKBD` | Types a built-in keyboard on I2C, see below. `/I2CKBD:hhhh` is the form Setup writes |
| `/NOSTICKSCROLL` | Turns off scrolling with the middle button of a pointing stick |
| `/NOENHTP` | Leaves a Synaptics pad a plain mouse in Windows 3.x 386 enhanced mode |
| `/NOVXD` | Does not load the driver's part for Windows 3.x 386 enhanced mode |
| `/SERIAL:COMn,controller[,rate][,IRQn]` | Serves a serial touch screen, see below |
| `/Q`, `/V` | Prints only errors while loading, or prints more details |
| `/D`, `/S`, `/COM1` | Adds debug lines to the log, shows the log on the screen, or sends it to the serial port at address `3F8h` |

## Touch pads

On most Synaptics and Elantech pads and I2C touch pads:

- one finger moves the pointer, a short tap clicks, a tap with two fingers is a right click;
- tap and touch again at once to drag;
- gestures with two fingers need a pad that reports two fingers;
- two fingers moved up or down turn the wheel;
- on a pad whose whole surface is the button, it clicks left, and right with two fingers on the pad. On some pads a click in the bottom right corner is also a right click. Separate buttons click as they are.

Other pads, older Synaptics pads among them, have fewer gestures or work as a plain mouse.

In DOS a two-finger scroll works only in a program that asks the mouse driver for a wheel, and only where the mouse driver has that interface. It types no arrow keys. In Windows 3.x real and standard mode, `RDCUWHL.EXE` scrolls with it.

## Touch screens

On a built-in (I2C) touch screen:

- a short tap is a left click;
- a finger held still for 0.9 seconds and then lifted is a right click;
- a finger moved before that drags with the left button;
- two fingers: a short tap is a right click, moved together they turn the wheel;
- a pen's tip is the left button. With its barrel button held, the tip is the right one.

Zoom and gestures with three or four fingers do nothing. Some screens give only a plain pointer: a touch is the left button, and they cannot be calibrated.

A screen works without calibration. Calibrate it if touches land beside your finger. Up to four calibrations are kept, for I2C and serial screens together. A further one replaces that of a screen that is not there or, if all four are there, the first one.

On a serial touch screen a touch moves the pointer, then presses the left button a moment later, until the finger lifts (with `elo4b`, until the screen stops sending). There is no right click.

### Serial touch screens

The driver does not look for a serial screen. It serves one, and you name its port and controller:

```
DEVICE=C:\RDCUSB\RDCULAP.SYS /SERIAL:COM2,elo
```

- Controllers: `elo`, `elo4b`, `elo3b`, `elo6b`, `mtouch`, `penmount`, `penmount6000`, `penmount3000`, `egalax`.
- The port is COM1 to COM4. Give the rate only if it is not the controller's usual one: 300 to 38400, a rate that divides 115200.
- Unless you give `IRQn`, the interrupt is 4 for COM1 and COM3 and 3 for COM2 and COM4. `IRQn` takes 3, 4, 5, 9, 10 or 11.
- The BIOS must list the port, no other program may use it, its interrupt must not be in use, and it needs a 16550A chip.
- The port cannot be the one `/COM1` sends the log to. COM1 and COM3 use the same interrupt unless you give another, as COM2 and COM4 do: a port that shares the screen's interrupt must be idle.
- Once the screen has the port, no other program finds it in the BIOS's list of serial ports. A program that uses the port's address itself can still take it from the screen. `RDCUDOS.SYS` can then give the name COM2 to a USB serial adapter. `/COM:n` gives the adapters other numbers.
- A serial touch screen has to be calibrated to put the pointer under your finger. `RDCUDOS.SYS` and `RDCUMOUS.DRV` take the position touched. A DOS mouse driver on the BIOS gets only movements.
- A drag can break while DOS is busy with a disk. A screen that sends only bad data is dropped until you restart.

## Keyboards on I2C

Add `/I2CKBD` to the line of `RDCULAP.SYS` only if the built-in keyboard does not type in DOS. `RDCULAP.SYS` then types it.

- It needs the line of `PLATDRV.SYS` directly above that of `RDCULAP.SYS`.
- It does nothing with `/NOKBC` or `/NOHIDI`, or on a PC without a keyboard controller.
- If a built-in touch pad does nothing and its device has letter keys too, `/I2CKBD` makes both work.
- The Pause key does not stop a DIR listing on such a keyboard. Press Ctrl+S.
- Without `RDCULAP.386` beside `RDCULAP.SYS`, or with `/NOVXD`, Windows 3.x 386 enhanced mode does not start from such a keyboard alone. Start Windows with `WIN /S`, or press a key on another keyboard first.
- If Windows 3.x in 386 enhanced mode does not start with `/I2CKBD`, write `STACKS=9,256` in `CONFIG.SYS`, the line Windows 3.1's Setup writes. With smaller interrupt stacks, such as DOS's own 128 bytes, it can stop at a screen of odd characters.

<!-- Waits: what Setup asks about the keyboard. -->

## Calibration

`RDCULAPC.EXE` calibrates a touch screen. Run it in DOS, or in a DOS box of Windows' standard mode, with `RDCULAP.SYS` loaded. It writes the calibration into the folder of `RDCULAP.SYS`.

1. Type `RDCULAPC` and press Enter. With more than one screen, touch the one you want.
2. Touch each cross with one finger and hold it until the cross moves. Lift your finger before the next one.
3. Touch the fifth cross, in the middle. The program saves only if it lands close enough.

Esc stops it, and so does a minute without a touch. The old calibration then stays. `RDCULAPC /RESET` removes a calibration.

The calibration is kept in `RDCULAP.INI` beside `RDCULAP.SYS`. If a calibration puts every touch in a corner, run `RDCULAPC /RESET`.

## Your keyboard

`RDCULAP.SYS` is made so that the PC's own keyboard keeps working when a pad or a screen fails. If it says "the keyboard controller did not give up the pointing device", press F8 as DOS starts to leave its line out.

## Limits

- Serial touch screens do not work in Windows 3.x 386 enhanced mode. They work in DOS and in Windows' real and standard mode.
- Two-finger scrolling in DOS programs does not work while a DOS mouse driver such as CTMOUSE is loaded.
- Without `RDCUDOS.SYS`, a pad left to the BIOS (with `/NOPS2` or `/NOTP`, or one the driver does not take) can have no pointer in Windows' real and standard mode.
- A program that reads the pad's data from the keyboard controller itself, and passes none of it on, leaves the pad a plain mouse without gestures. A USB mouse does not move that program's pointer. Take the program's line out of `AUTOEXEC.BAT` or `CONFIG.SYS`.
- A pad that stops answering and does not come back after a reset is turned off until you restart.
- Without `/I2CKBD`, an I2C device that can also send letters is left alone, so it gives no pointer.
- After a suspend, an I2C keyboard or pad can stay dead until you restart, if the PC's firmware does not set its I2C controller up again. The same happens if `PLATDRV.SYS` has given the controller up.
- On a PC whose ACPI tables do not name the device, a keyboard that does not answer when the driver looks for it once at the start is not found.
- Targets for calibration are placed in the text screen's area. On a panel that shows text mode smaller than graphics, the calibration holds for the text area.

<!-- Waits for the enhanced mode part: whether an I2C device works in DOS again after Windows 3.x 386 enhanced mode. -->
<!-- Waits for a reading: what Windows 1.x and 2.x do with a built-in pad. -->

## In the text manual

The package's text manuals, the files of `MANUALS`, are assembled from these blocks (`scripts/rdcu-manual.py`); edit its text here.

<!-- MANUAL DOS.TXT 6 -->
```text
Built-in touch pads, touch screens and keyboards
-------------------------------------

RDCULAP.SYS serves touch pads and pointing sticks on the PS/2 port, touch
pads and touch screens on I2C (HID over I2C), and serial touch screens.
Setup installs it as the optional part "Built-in touch pad, touch screen
and keyboard". To install it by hand (on FreeDOS the lines below go in
FDCONFIG.SYS where it is used), copy from the DOS folder of the download these
files into one folder: RDCULAP.SYS, RDCULAP.BIN and RDCULAPC.EXE, for
Windows 3.x 386 enhanced mode RDCULAP.386, and for
I2C devices RDCULAPI.MOD, PLATDRV.SYS, PLATCORE.BIN and PLAT.386. Without
PLAT.386, Windows 3.1 in 386 enhanced mode stops with "Cannot find a device
file". RDCULAP.SYS is loaded before RDCUDOS.SYS, below the memory manager,
which must offer VCPI if it runs DOS in V86 mode:

  DEVICE=C:\RDCUSB\RDCULAP.SYS
  DEVICE=C:\RDCUSB\RDCUDOS.SYS

For I2C devices this line stands above RDCULAP.SYS:

  DEVICE=C:\RDCUSB\PLATDRV.SYS /NOPS2 /NOTP /NOKBC /NOSMB /NORELOC
    /M:RDCULAPI        (on the same line)

Only the first PLATDRV.SYS line in CONFIG.SYS counts. If there is one
already, replace it with the line above. If another product needs that
line, do without the I2C devices.

For a mouse in DOS programs: RDCUDOS.SYS, or a DOS mouse driver on a BIOS
with a PS/2 mouse interface. Programs that need a pointer drawn for them,
such as MS-DOS EDIT, need a DOS mouse driver such as CTMOUSE with
RDCUDOS.SYS too, loaded after it. For a built-in I2C touch pad or pointing
stick at least one of RDCUDOS.SYS and such a BIOS must be there.

Switches of RDCULAP.SYS:

  /NOPS2, /NOTP     Leaves the PS/2 port to the BIOS
  /NOKBC            Sends nothing to the keyboard controller
  /NOHIDI           Leaves I2C devices alone
  /I2CKBD           Types a built-in keyboard on I2C
  /NOSTICKSCROLL    No scrolling with a pointing stick's middle button
  /NOENHTP          A Synaptics pad stays a plain mouse in Windows 3.x
                    386 enhanced mode
  /NOVXD            Does not load RDCULAP.386 in Windows 3.x
  /SERIAL:COMn,controller[,rate][,IRQn]
                    A serial touch screen. Controllers: elo, elo4b,
                    elo3b, elo6b, mtouch, penmount, penmount6000,
                    penmount3000, egalax
  /Q, /V, /D, /S, /COM1   Messages and log, as for RDCUDOS.SYS

Touch pads (most Synaptics, Elantech and I2C pads): a short tap clicks, a
tap with two fingers is a right click, tap and touch again to drag, two
fingers turn the wheel (in DOS, in programs that ask the mouse driver for
one). Other pads have fewer gestures.
Two-finger scrolling in DOS programs does not work while a DOS mouse
driver such as CTMOUSE is loaded.

Touch screens on I2C: a tap is a left click, a finger held still for 0.9
seconds and lifted a right click, a moved finger drags. On a serial touch
screen a touch is the left button until the finger lifts.

Calibration: run RDCULAPC in DOS with RDCULAP.SYS loaded, and touch
the five crosses, lifting your finger between them. Esc stops.
RDCULAPC /RESET removes a calibration. A serial touch screen has to be
calibrated to put the pointer under your finger. With elo4b the button lifts
when the screen stops sending.

Keyboards on I2C: add /I2CKBD only if the built-in keyboard does not type
in DOS. It needs the PLATDRV.SYS line directly above RDCULAP.SYS. The Pause
key does not stop a DIR listing there: press Ctrl+S. Without RDCULAP.386, or
with /NOVXD, Windows 3.x 386 enhanced mode does not start from such a
keyboard alone: use WIN /S, or press a key on another keyboard first. After
a suspend, I2C devices can stay dead until a restart.
If Windows 3.x in 386 enhanced mode does not start with /I2CKBD, write
STACKS=9,256 in CONFIG.SYS, the line Windows 3.1's Setup writes. With
smaller interrupt stacks, such as DOS's own 128 bytes, it can stop at a
screen of odd characters.

In Windows 3.x 386 enhanced mode, gestures work on Synaptics touch pads.
Other built-in PS/2 pads work there as a plain mouse. A serial touch screen
does nothing there.
```
<!-- /MANUAL -->
