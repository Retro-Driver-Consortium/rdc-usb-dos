# Issue 0006: the INT 13h call Windows 98 SE leaves in the driver's counting stub, and the count put back at `1606h`, read in QEMU

Readings for issue 0006 and design record 0002, section 4.24 (taken for the work, question 174): which INT 13h call leaves the driver's count of BIOS disk calls (`in13`) at 1 in the MS-DOS mode Windows 98 SE restarts into, and the MS-DOS mode served with the count put back to 0 at `1606h` (section 4.24's option (a), built on its branch). **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | First, branch `wt/i0006` at `3e42b44` (on `dev` at `fd06eec`), by `scripts\build.ps1 -Target src`, no warning, with the reset at `1606h` and the stub's decrement as before (`dec`): `RDCUDOS.SYS` 29,600 bytes, `7b4acde349a4d2ae3688eb7236851ab89c575ea76bda204615d92c0d3fb1e1a0`; `RDCUCORE.BIN` 159,264 bytes, `110e96b63eee42cea85cde4e8bbdfb7716f41e48dc1390ac4f4cb637bb648daa`. `in13` at offset `0E45h` (NASM's listing) |
| The trace build | `RDCUDOS.SYS` assembled by hand as the build assembles it, with `-DRDCU_TRACE13` added (section 4.24: each entry and exit of the stub `int13` written to port `E9h`); `in13` at `0F35h`. The traced readings below used it on `fd06eec`'s parent on `wt/dos-reads` (`baeadc9`, without section 4.24's change; its `RDCUCORE.BIN` 149,412 bytes, `fab0afa3fb27f86522816f41789841bc8ea74c82496b8d7fe52ffa542752b557`, rdc-usb-class-drivers at `2e9fe9e`) |
| The build as taken | Then `wt/i0006` at `3f75cbc` (`dev` at `36e9394` merged in), by `scripts\build.ps1 -Target all`, no warning: the reset at `1606h` and the stub's decrement held at 0 (record 0002, section 4.24): `RDCUDOS.SYS` 29,616 bytes, `ff93bf98a3f02c92d17557670f3ecff704478b4e3bdf3d7da7750db276295c7d`; `RDCUCORE.BIN` 159,424 bytes, `13e0d38dbcff6c88cc0e616bbfa4dcb2bf406bb183f10f2af5d7c0f45a2413db`; `in13` at `0E4Ch`. rdc-usb-core at `1fbca9085b74d03bff78d8cff3590734262b19fe`; `scripts/arrival/dosranges.py check` 0 failures |
| rdc-usb-core, rdc-usb-class-drivers | For the first build `18a307584e86feb108110165d55b63cde943c61d` and `172b494a0560e408447dfb80b38b1a24ec9e41f6` (`src/dos/core.commit`, `class.commit`), checkouts at those commits, compiled unmodified |
| The checks | `pitmodel` 900,819 checks, `irqmodel` 167, `keymodel` 146, the arithmetic helpers' 102,236 and 9,136, `insttest` 212, each 0 failures; the import check's self-tests 0 cases not as expected, every binary within its list |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium`. The base images are those of `docs/testing/dos-host-dos-modes.md` (Windows 98 SE, its CD, Windows 95 OSR2 with `-icount shift=2 -rtc base=localtime`) and of `docs/testing/dos-host-handover.md` (MS-DOS 6.22 with Windows 3.1), each run on a qcow2 overlay. The scenarios are `tests/dos-host/readrun.py`'s `dosmode` and `handover`, as those records describe them.

## The trace: which call does not come back

Each line is one entry (`T13+`: the count before it, AX, DX, the caller's CS:IP, the caller's stack pointer before its call) or exit (`T13-`: the count after it, AX, the flags returned).

**Windows 98 SE, `piix3-usb-uhci`.** 26,718 entries, 26,716 exits. Before Windows every call returns (callers in IO.SYS's `FFFFh`, DBLBUFF's `0655h`, the real-mode loader of Windows' `881Fh`). The two entries that never return are one call, once at each start of Windows, made while Windows runs:

```
T13+ n=00 ax=0301 dx=0000 at=FCB2:2FF7 ss=13BC:0240
T13+ n=01 ax=4200 dx=0080 at=0655:04F9 ss=0F91:02BA    <- the next call: the count already 1
T13- n=01 ax=0000 fl=3046
...
T13+ n=01 ax=0301 dx=0000 at=FCB2:2FF7 ss=13BC:0240    <- after EXIT, Windows' second start
T13+ n=02 ax=4200 dx=0080 at=0655:04F9 ss=0F91:02BA
```

INT 13h function `03h`, one sector written, BIOS drive `00h` (the first diskette drive; the machine has QEMU's diskette controller with no diskette), from `FCB2:2FF7`, a segment of Windows' own. No `T13-` follows it. In MS-DOS mode `VECS.COM` read `in13` 1 (`PEEK=01`), the start asked at `1606h` was not made, and it was made at the next `1605h` (`started again in 346387 ms`), as issue 0006 records; 18 of 30 checks, the 12 not passed those of issue 0006.

**Windows 95 OSR2, `piix3-usb-uhci`.** 4,425 entries, 4,425 exits. No call for drive `00h` with function `03h`; Windows 95's calls from its own segments (`FD4Dh`, `FD85h`, `FD9Ah`) are all for drive `80h`, and all return. `in13` 0 before Windows and in MS-DOS mode, the start made at `1606h` (`started again in 6 ms`). 19 of 30 checks: the 11 not passed are the commands typed through QMP that lost keys on this release, as in `docs/testing/dos-host-dos-modes.md`.

## With the count put back at `1606h`

The table's readings are of the first build (`3e42b44`); the build as taken is read in the next section.

| Windows | Controller | The line at `1606h` | `in13` in MS-DOS mode | The start after Windows | In MS-DOS mode | `EXIT` | Checks |
|---|---|---|---|---|---|---|---|
| 98 SE | `piix3-usb-uhci` | `shell: Windows ended: 1 BIOS disk call(s) entered while it ran had not returned through the driver; the count put back to 0` | `00` | `start 1: 1 controller(s) started again in 115 ms` | the USB keyboard found again and its line typed, the stick `D:` again, `DIR`, a file written, the file written before Windows compared; on the host `AFTER.BIN` on the stick is `RDCUDOS.SYS` | Windows started again, `stop 2` in 14 ms and the hand-over | 30 of 30 |
| 98 SE | `qemu-xhci` | the same | `00` | `started again in 329 ms` | the same | the same (`stop 2` in 3 ms) | 30 of 30 |
| 95 OSR2 | `piix3-usb-uhci` | none (the count 0) | `00` | `started again in 6 ms` | the USB keyboard found again and its key events in the log, the stick `D:` again; the commands typed through QMP garbled on the screen (below) | not made: a key of the USB keyboard left down by the input, so `EXIT` arrived as `REXIT` | 16 of 30 (`--key-scale 3`) |
| 95 OSR2, again | `piix3-usb-uhci` | none (the count 0) | `00` | `started again in 6 ms` | the USB keyboard found again (113 key events logged after the start), the stick `D:` again; the commands typed garbled on the screen | Windows started again, `stop 2` in 14 ms and the hand-over | 15 of 30 (keys at their default length) |
| 3.1, 386 enhanced (`handover`) | `piix3-usb-uhci` | none (the count 0) | not read | `started again in 28 ms` | the USB keyboard typed at, the stick's files written, read and compared | - | 22 of 22 |

On Windows 95 OSR2, with `-icount shift=2`, the commands typed through QMP lost and repeated keys as `docs/testing/dos-host-dos-modes.md` records for this release (16 of 30 there too): in the first run the USB keyboard's `R` was logged down with no release after it, its repeat filled the line, and `EXIT` came out as `REXIT`. In the second, with the keys at their default length, the line before Windows lost keys as well and `EXIT` arrived. The checks not passed (14 and 15) are those typed commands' and what follows from them; section 4.24's code did not act (no line at `1606h`, the count 0), and the start, the devices found again and the stick's letter are as in the traced run before the change.

## The build as taken (`3f75cbc`)

Read again, once each, since the build changed (the decrement held at 0, the core pin of `dev`):

| Windows | Controller | The line at `1606h` | `in13` in MS-DOS mode | The start after Windows | `EXIT` | Checks |
|---|---|---|---|---|---|---|
| 98 SE (`dosmode`) | `piix3-usb-uhci` | `shell: Windows ended: 1 BIOS disk call(s) entered while it ran had not returned through the driver; the count put back to 0` | `00` | `started again in 273 ms`; the keyboard, the stick, `DIR`, the copies and the comparison as before | `stop 2` in 14 ms and the hand-over | 30 of 30 |
| 3.1, 386 enhanced (`handover`) | `piix3-usb-uhci` | none (the count 0) | not read | `started again in 32 ms`; the keyboard and the stick as before | - | 22 of 22 |

Windows 98 SE on xHCI and Windows 95 OSR2 were not read again on this build.

So, for issue 0006: the count is left at 1 by one INT 13h call that Windows 98 SE makes into the real-mode chain while it runs and never lets return through the driver's stub; with the count put back to 0 at `1606h`, the MS-DOS mode Windows 98 SE restarts into is served on UHCI and xHCI, and Windows 95 OSR2's MS-DOS mode and Windows 3.1's start and end are as before.

## What was not read

- What Windows 98 SE does with the call below the stub (the trace stops at the stub), and why it makes it.
- Windows 98 SE with the trace on xHCI; Windows 98 first edition; `BootGUI=1`; MS-DOS mode started from a PIF's own `CONFIG.SYS`; a machine with a diskette in its drive or with no diskette controller.
- A machine.

## How the readings were made

```
nasm -f bin -Isrc/dos/ -DRDCU_CONTRACT=0x00000003 -DRDCU_TRACE13 -o TRACE/RDCUDOS.SYS -l TRACE/rdcudos.lst src/dos/rdcudos.asm
python tests/dos-host/readrun.py --scenario dosmode --system win98 --base W98SE.IMG --driver TRACE|out/dos --run RUN --hc uhci|xhci --ram 64 --cdrom W98SE.ISO --win-wait 60 --peek 0F35|0E45|0E4C
python tests/dos-host/readrun.py --scenario dosmode --system win95 --base OSR2.IMG --driver TRACE|out/dos --run RUN --hc uhci --ram 32 --win-wait 60 --peek 0F35|0E45|0E4C --key-scale 3 --qemu-arg=-icount --qemu-arg=shift=2 --qemu-arg=-rtc --qemu-arg=base=localtime
python tests/dos-host/readrun.py --scenario handover --system msdos622 --base W31-DISK --driver out/dos --run RUN --hc uhci
```

`TRACE` holds the trace build's `RDCUDOS.SYS` beside the same build's `RDCUCORE.BIN`. At most four guests ran at once, each on its own QMP port.
