# The built-in part installed and removed by hand

The files `scripts/build-builtin.py` writes for the download, with `RDCUDOS.SYS` and `RDCUCORE.BIN` of the build that read the touch screens, in QEMU under TCG on MS-DOS 6.22. Single runs; no real PC. The download itself was not assembled: the files were taken from the build's output.

| Row | What was done | Read |
|---|---|---|
| I2C touch screen, install | The files copied to `C:\RDCUSB`; `HIMEM.SYS`, then the lines `PLATDRV.SYS /NOPS2 /NOTP /NOKBC /NOSMB /NORELOC /M:RDCULAPI`, `RDCULAP.SYS`, `RDCUDOS.SYS` | INT 33h's position followed a finger at two corners and the middle |
| The same, removal | The three lines and the folder taken out | DOS started to its prompt with no line of the drivers; a typed command arrived |
| Synaptics PS/2 pad | `RDCULAP.SYS`, then `RDCUDOS.SYS` (by `tests/builtin-dos/guest/run.py`, pointer none) | 100 pointer events, keys as typed |
| Windows 3.1, 386 enhanced mode | All the files and the three lines, `WIN /3` | Program Manager came up |
| The same without `PLAT.386` | Likewise | Windows stopped at "Cannot find a device file" naming `PLAT.386` |

With a `RDCUDOS.SYS` of a build made before the built-in drivers were merged, the same files gave no pointer through INT 33h and no message.
