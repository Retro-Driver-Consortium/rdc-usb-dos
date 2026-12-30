# The built-in driver's touch screens: emulator readings

Single runs of `tests/builtin-i2c/guest/touch.py` (design record 0062, section 10). No real PC and no real touch screen was read.

- Builds: `RDCULAP.SYS`, `RDCULAP.BIN`, `RDCULAPI.MOD` and `RDCULAPC.EXE` at commit `a0a67f11a`, the platform files at the pin in `src/dos/platform.commit`, `RDCUDOS.SYS` and `RDCUMOUS.DRV` of the 0.1.1.0 branch, loaded after.
- Machine: QEMU `pc` under TCG, 32 MB (16 MB for Windows 3.0). I2C: a modelled DesignWare controller with one HID over I2C touch screen named by an ACPI table. Serial: a 16550A at COM2 fed from the host with reports of ELO's SmartSet kind.

| Row | I2C, MS-DOS 6.22 | I2C, FreeDOS 1.4 | Serial, MS-DOS 6.22 | Serial, FreeDOS 1.4 |
|---|---|---|---|---|
| the pointer at the corners and the middle | ok | ok | ok | ok |
| a tap, two taps | ok | ok | ok | ok |
| a finger held still | right click | right click | left button | left button |
| a drag | ok | ok | ok | ok |
| 30 keys typed while the finger moves | each once | each once | each once | each once |
| with a USB tablet, by turns and together | ok | ok | ok | ok |
| `RDCULAPC.EXE` on a mirrored panel, then the corners | ok | ok | ok | ok |
| the same after Ctrl+Alt+Del | ok | ok | ok | ok |
| Esc in the middle: the old fit stays | ok | ok | ok | ok |
| left alone: it ends after a minute | ok | ok | ok | ok |
| `/RESET` | ok | ok | ok | ok |
| 20 seconds of silence, then a touch | - | - | ok | ok |
| 12 seconds of noise: the port is given up, every key arrives | - | - | ok | ok |

Both also loaded high with `EMM386` on MS-DOS 6.22 (the I2C one as a pen screen), and a serial one with `/NOKBC`: ok. A screen of the model's plain kind: tap, hold, drag and keys ok. A program's INT 19h with the serial driver alone: the next start takes the port again.

| Windows | I2C | Serial |
|---|---|---|
| 3.1, standard mode: the arrow where the finger is, a menu opened by a tap, the corners after Windows; again with a calibration | ok | ok |
| 3.0, standard mode: the arrow, the corners after Windows | ok | ok |
| 3.1, 386 enhanced mode: entered and left, the corners after it | nothing works after it (record 0062, section 12); ok with the platform's correction | ok |

In 386 enhanced mode neither screen does anything, as designed.

What the readings found and the host tests had not: a serial tap whose press came with the motion, or a tick after it, opened no menu in Windows 3.1 (two ticks after it does), and a serial screen's fit was applied at half its scale. Both are put right, and the host tests have them now.

FreeDOS 1.4 with JEMM386, both drivers and `--high` does not start, with the images before this slice too; without `RDCUDOS.SYS` it does. Not looked into here.

Not read: a real screen, a controller other than ELO's on the line, a rate other than 9600, Windows for Workgroups, Windows 1 and 2, two I2C screens at once, a power cut during a save.
