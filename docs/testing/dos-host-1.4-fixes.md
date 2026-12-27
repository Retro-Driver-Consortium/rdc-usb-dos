# Port 92h's bit 0, INT 13h's flags and the processor test

Design record 0013's D1, D2 and D3 as its sections 3.1 to 3.3 have them (question 390). The build-host checks are of the build; the guest readings are **emulator readings, each single**, in QEMU and 86Box; none was taken on a real machine.

## What was built

| Item | As read |
|---|---|
| The fixed build | Commit `1c45fff`, `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 31,056 bytes, `3fd8f1a685610652a4e4e6abf3e8d7381d321085dd22d71a4fd2e1db29537280`; `RDCUCORE.BIN` 205,784 bytes, `1a181ac940536d1a5622a361875ab4427d7c58e61df4a92ed36201da12b2beee`, its source not changed |
| The build before, the measure | `dev` at `027b0ad`, its `rdcudos.asm` assembled by the build's NASM line: `RDCUDOS.SYS` 30,944 bytes, `b7683b4ff6a7aa54f2693185ff7f153417f7902ac99e04bb6f6b28cd9572e42e`, with the same `RDCUCORE.BIN` |
| The size | The file 112 bytes longer, the resident part 40; in `MEM /C` with the driver loaded low 16,256 bytes after 16,224 on MS-DOS 6.22 and 16,160 after 16,128 on FreeDOS 1.4 |
| rdc-usb-core, rdc-usb-class-drivers | `86e0fd7e8b15f0a006f8fc1913b2141853daa9ff` and `427c03e71f57afc5d51a094e2e22e9dd9fffec97`, as pinned, compiled unmodified |
| The checks | `shellvec.py` 19,808 checks, 0 failures, 28 altered copies, each refused; every other host test of the build as before; `dosranges.py check` 0 failures; the text check and the settings check passed |
| The Linux build | Not run; `scripts/build.sh` was changed in step |

## Port 92h (D1)

On the build host only: `shellvec.py` runs the driver's own `a20_enable` and `a20_restore` with port `92h` reading bit 0 set and clear, A20 turned on by it or not, and the XMS driver's way: every byte written has bit 0 clear, bits 2 to 7 as read, and A20 is as found at the end. The lines as they were, put back one at a time, fail. No emulator or machine whose port reads bit 0 set was read.

## INT 13h (D2)

`tests/dos-host/i13run.py`, QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, `piix3-usb-uhci` with a keyboard and a stick the BIOS numbers; the base images of `docs/testing/winusb-1.2-baseline.md` under qcow2 overlays, deleted when the readings were written down. `I13FLAG.COM`, 1,043 checks; by the XMS driver alone, under EMM386 or JEMM386 (`NOEMS`), and loaded high under it.

| System | Build | XMS alone | EMM386 or JEMM386 | Loaded high |
|---|---|---|---|---|
| MS-DOS 6.22 | Before | 132 failures: IF lost in all 67 calls made with it set, gained in the 64 made with it clear over the handler that returns by `retf 2` with it set, TF lost | The same 132 | Not read |
| MS-DOS 6.22 | Fixed | 0 failures | 0 failures | 0 failures |
| FreeDOS 1.4 | Before | The same 132 | The same 132 | Not read |
| FreeDOS 1.4 | Fixed | 0 failures | 0 failures | 0 failures |

Without the driver (XMS alone): MS-DOS 6.22 loses IF itself in the three BIOS calls, FreeDOS 1.4 in none; the 64 IF gained are the test's own handler's on both. The first run of the fixed build on MS-DOS with the XMS driver alone was not started: the test program did not assemble; it was corrected and the run made again.

The main storage run of `hostrun.py --part 5` with the fixed build (a stick the BIOS numbered, served by INT 13h, a stick plugged in, the copies on both compared, `CHKDSK`, a warm restart):

| System | Controller | Memory | Checks |
|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | XMS alone | 52 of 52 |
| MS-DOS 6.22 | `qemu-xhci` | EMM386 | 52 of 52 |
| FreeDOS 1.4 | `qemu-xhci` | XMS alone | 52 of 52 |
| FreeDOS 1.4 | `piix3-usb-uhci` | JEMM386 | 52 of 52 |

## The processor (D3)

`tests/dos-host/cpu86run.py`, 86Box 6.0 (build 9001) with a 360 KB floppy of MS-DOS 6.22: the `ibmxt86` machine with an 8088 at 4.77 MHz, the `ibmat` machine with a 286 at 8 MHz. FLAGS as `VDUMP.COM` read them: bits 12 to 15 `F` on the 8088 and `0` on the 286, written 0 and written 1 alike.

| Processor | Before | Fixed |
|---|---|---|
| 8088 | No line of the driver's on the screen; DOS came to the end of `AUTOEXEC.BAT` (by the 8088's reading of the two bytes of `pushad` as another instruction) | `RDCUDOS: 386 or later required`; DOS came to the end of `AUTOEXEC.BAT` |
| 286 | DOS did not come to `AUTOEXEC.BAT`'s end in 102 s | `RDCUDOS: 386 or later required`; DOS came to the end of `AUTOEXEC.BAT` (42 s) |

Not run: a real 8086 or 286; FreeDOS on them (its processor refusal is the same code; `shellvec.py` runs it on both models); an 80186 and a NEC V20 or V30.
