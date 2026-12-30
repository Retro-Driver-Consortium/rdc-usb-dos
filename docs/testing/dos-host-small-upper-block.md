# The driver in an upper memory block smaller than its file

Design record [0002, section 4.56](../design/0002-dos-driver.md#456-an-upper-memory-block-smaller-than-the-drivers-file-freedoss-devicehigh). Emulator readings, each single: QEMU `pc` under TCG with SeaBIOS, 32 MB, `piix3-usb-uhci` with a USB keyboard. The shell of this change (64,352 bytes) and the shell before it, with the same `RDCUCORE.BIN`, an earlier build. No real PC was read.

FreeDOS 1.4 (kernel 2043, HimemX 3.38, Jemm386 and JemmEx 5.85), `DOS=HIGH,UMB`, `DEVICEHIGH=` unless the row says otherwise. "Says so" is the driver's line, after which DOS reaches its prompt and `MEM /C` lists the memory.

| Memory manager | First block | Before | With this change |
|---|---|---|---|
| `JEMM386`, page frame at `D800h` | 44 KB | exception 06 | says so |
| `JEMMEX`, page frame at `D800h` | 44 KB | exception 06 | says so |
| `JEMM386`, `NANSI.SYS` high before and after the driver | 44 KB | exception 06 | says so; both copies of `NANSI.SYS` are high |
| `JEMM386 NOEMS X=D800-DFFF`, two blocks | 44 KB | exception 06 | says so; the second block is lost to DOS for that start |
| The same with `NANSI.SYS` high before and after | 44 KB | exception 06 | says so; both copies are high |
| `JEMM386 NOEMS X=D000-EFFF` | 12 KB | exception 06 | says so |
| `JEMM386 NOEMS X=D000-DFFF`, two blocks | 32 KB at `E000h` | the BIOS stops | the BIOS stops: FreeDOS has written over the memory it uses after the block |
| `JEMM386 NOEMS X=CE00-EFFF` | 4 KB | the PC restarts again and again | the same: the block does not hold INIT's first question |
| `JEMM386 NOEMS`, `JEMMEX NOEMS` | 108 KB | loads high | loads high |
| `JEMM386` with a page frame, `DEVICE=` | - | loads low | loads low |
| `HIMEMX` alone (no upper memory) | - | loads low | loads low |

An earlier build of this change, which said its line and left FreeDOS's chain as it was, stopped on two blocks with "PANIC: MCB chain corrupted".

MS-DOS 6.22 with `EMM386 NOEMS`: loads high before and after, 45,264 bytes resident both times. MS-DOS 6.22 and 7.1 with `EMM386 RAM`, whose largest block is smaller than the file: DOS loads the driver low, before and after.

Windows 3.1 in 386 enhanced mode with the driver low, on MS-DOS 6.22: it starts and ends, and the driver goes on after it (Windows closes the driver's block route and opens it again).

## Host

`tests/dos-host/initfits.py`: 28 cases, and 24 altered copies refused; what lies after the block reads as zeros or as FFh and keeps no write. The shell before this change fails it.

## Not read

A real PC; other DOS versions and memory managers; DEVLOAD, whose end address was read from its source and is a case of the host test; the driver high beside the built-in driver.
