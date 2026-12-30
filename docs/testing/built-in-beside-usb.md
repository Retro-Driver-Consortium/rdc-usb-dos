# The built-in DOS driver beside the USB driver: emulator readings

Emulator readings of design record 0058, slices S1, S2 and S5, single runs
unless a count is given. No real PC was read.

- Builds: `RDCULAP.SYS`, `RDCULAP.BIN`, `RDCULAPI.MOD` and `RDCUDOS.SYS` at
  commit e74dee39b, `RDCUMOUS.DRV` of the same source. `RDCUCORE.BIN` is an
  earlier build of an image source that has not changed since.
- Machine: QEMU `pc` under TCG with a modelled Synaptics PS/2 pad, a UHCI
  controller and, where named, a USB mouse or keyboard plugged in after the
  drivers have started. `tests/builtin-dos/guest/run.py` drives it; `MKTST.COM`
  counts the mouse driver's events and shows the keys typed.
- A row passes where the pad's pointer moves, the keys arrive as typed and, in
  Windows, the pointer moves with the pad and with the USB mouse, and the File
  menu opens and closes by the keyboard. In 386 enhanced mode the USB mouse is
  not judged: `RDCUENH.386` is not in this rig.

## Windows 3.1 in standard mode over MOUSE.COM 7.04

An earlier build failed one start of seven: the Task List opened, a double
click nobody made. Later starts:

- 20 starts at 41213748f with waits of 17 to 23 seconds, every third with
  Windows started at once: 20 pass.
- 20 starts the same way at e74dee39b: 20 pass.
- 20 starts the same way at 7a4656ad9: 20 pass.

The likely cause, not proven for that one start, is the watch of the keyboard
controller: it threw a pad's byte away when timer ticks came one after another
while IRQ 12 was still waiting. The emulator was frozen for 250 ms after every
fifth frame of the pad, with a trace in both loaders and three starts each:

| Loader | Times the watch acted, each start | Late interrupts left alone |
|---|---|---|
| without the correction (ddc6b9dd1) | 3, 3, 3 | - |
| with it (d6f2802f9) | 0, 0, 0 | 178, 195, 183 |

The double click itself did not appear in any of these six. One of the three
starts with the correction lost its USB mouse: the UHCI core took the freeze
for a stopped frame counter and declared the controller failed. The pad worked.

## An image larger than 64 KB

`RDCULAP.BIN` of c96a3418f with 65,536 bytes put before its C code, so that all
of that code runs above the former budget: MS-DOS 6.22 without a memory manager
and with `EMM386`, pass, one run each.

## The rows

MS-DOS 6.22, MS-DOS 7.1 and FreeDOS 1.4 where three results are given in that
order. "Both" is the pad and a USB mouse in turn, a button held on one while
the other moves, and a Shift release in between.

| Row | Result |
|---|---|
| Both, INT 33h of `RDCUDOS.SYS`, low | pass, pass, pass |
| Both, `CTMOUSE.EXE` on top | pass, pass, pass |
| Both drivers with `DEVICEHIGH` | pass, pass, does not start (below) |
| A USB keyboard | pass, pass, pass |
| Ctrl+Alt+Del and a second start | pass, pass, pass |
| `RDCUDOS.SYS` first: the built-in driver refuses, the pad stays a plain mouse | pass, pass, pass |
| A program that keeps the pad's bytes, then gives the vector back | pass, pass, pass |
| The same: both high, the built-in driver alone, with MOUSE.COM 8.20 (6.22) | pass, pass, pass |
| MOUSE.COM 7.04, MOUSE.COM 8.20, Logitech's 6.02, each low and high (6.22) | pass, all six |
| A USB mouse there at power-on: INT 33h, `CTMOUSE.EXE` with a pad, with a mouse (6.22) | pass, pass, pass |
| The built-in driver alone, gestures; a plain PS/2 mouse beside the USB driver (6.22) | pass, pass |
| Windows 3.1 standard mode, `RDCUMOUS.DRV`; Windows' own driver | pass, pass |
| Windows 3.1 enhanced mode, the same two | pass, pass |
| Windows 3.1 standard and enhanced mode over MOUSE.COM 8.20 and Logitech's 6.02 | pass, all four |
| Windows started at once, both modes, over the three drivers and `CTMOUSE.EXE` | pass, all eight |
| `RDCUMOUS.DRV` without the USB driver: 3.1 standard, 3.0 standard, 3.0 real mode | pass, pass, pass |
| Windows 3.0 standard mode with 16 MB, `RDCUMOUS.DRV`; over MOUSE.COM 7.04 | pass, pass |
| Windows 3.0 enhanced mode; Windows for Workgroups 3.11 | pass, pass |

- FreeDOS 1.4 with `JEMM386` and `RDCUDOS.SYS` in `DEVICEHIGH`: JEMM386 stops
  with exception 06 as the driver starts. The released 0.1.0.0 does the same
  without the built-in driver; the built-in driver alone, high, passes.
- Windows 3.0 in standard mode with 32 MB did not come up in two rows; whether
  it does without these drivers was not read. Windows for Workgroups 3.11 has
  no standard mode.

## Repeated at 7a4656ad9

All files of one full build, with the disk work of record 0002 and the touch
screens of record 0062 in them. One run each, all pass:

- both, low on the three systems, high on MS-DOS 6.22 and 7.1; over
  `CTMOUSE.EXE`, MOUSE.COM 7.04 and 8.20 and Logitech's 6.02 (6.22);
- Windows 3.1 in both modes and Windows 3.0 in standard mode with
  `RDCUMOUS.DRV`; Windows 3.0 in standard mode over MOUSE.COM 7.04 and in
  enhanced mode with Windows' own driver, as Windows for Workgroups 3.11;
- 14 rows of touch screens on I2C and on a serial port, in DOS and in Windows
  3.0 and 3.1;
- a UAS disk on xHCI at SuperSpeed (MS-DOS 6.22): the main row and the change
  of disks.

`RDCULAP.SYS` high on FreeDOS 1.4, of 20b0a5318: in two upper memory blocks
smaller than its file it says so and DOS goes on, one start each; with
`JEMM386`'s page frame, and low, it loads.

## Not read

- A real PC, a 386, a PC without a time stamp counter.
- `RDCULAPI.MOD` with `PLATDRV.SYS` at this commit; see
  [built-in-i2c-readings.md](built-in-i2c-readings.md).
- The watch's stand-down, a controller that fails, a restart within an
  interrupt: the host tests alone.
