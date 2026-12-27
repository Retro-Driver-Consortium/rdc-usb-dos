# The loader serving the disk, and its hand-over to RDCUDOS.SYS

What was run for design record 0017, sections 10.4 and 10.5 (its steps 4 and 5; roadmap tasks 15.3 and 15.4, questions 787 to 792), and what was read. Host readings only; the whole build was not run on this branch (the DOS batch that takes it runs it). **Not read yet in a guest:** the readings in QEMU that the steps name are listed below and have not been run; nothing here is ticked.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/hand154`: `src/boot/rdcuboot.asm`, `scripts/arrival/boot-ranges.json`, `src/dos/rdcuinit.inc`, `src/dos/rdcudos.asm` (the parameters), `scripts/arrival/dos-ranges.json` (that edit), `src/dos/rdcutest.h`, `src/dos/rdcuusb.c`, `src/dos/rdcuos.c`, `src/dos/rdcustor.c`, `src/dos/rdcubm.c`, `src/dos/rdcuapid.c`, `tests/boot/ldrtest.py`, `tests/boot/rm386.py`, `tests/dos-host/bmmodel.c`, `tests/dos-host/bmalter.py`, `tests/dos-host/hidemodel.c` |
| WINUSB 1.4-pre | `src/dos/wuboot.asm`, SHA-256 `1607262f6a4dd2c62afa17e43e7aab3c7ec2c0e06186f96459724875ab2ac6b3` (record 0017, section 13): `read_mbr` and `disk_geom` arrived; `int13` read for B23, not carried |
| `RDCUBOOT.BIN` | 11,732 bytes from NASM 3.01 under Linux with the core contract's version 0.10 (`0x0000000A`); its resident part 5,392 bytes (NASM's map: `res_start` 18C0h, `res_end` 2DD0h), so 6 KB; the first sector's check ends at byte 144 (`init_entry.whole` 90h) |
| `RDCUDOS.SYS` | Assembled by NASM 3.01 under Linux with the same version: 36,304 bytes. Not run |
| The image's C files | `rdcuusb.c`, `rdcustor.c` and `rdcuapid.c` checked by gcc's `-fsyntax-only` under Linux against the core's and the class repository's headers: no error on the lines changed (`rdcuapid.c` stops on two names of a header the build writes). Open Watcom has not built them on this branch |

## The checks

| Check | Read |
|---|---|
| `scripts/arrival/dosranges.py --map scripts/arrival/boot-ranges.json --source-dir <the snapshot> check` | 3 files, 59 ranges, 75 edits; `src/boot/rdcubs.asm`, `src/boot/rdcuboot.asm` and `src/boot/rdcubfat.inc` 0 differences; 0 failures |
| `scripts/arrival/dosranges.py check` (the DOS map, its edit of `rdcudos.asm`'s parameters) | 0 failures |
| `tests/boot/ldrtest.py run` (Python 3 and NASM 3.01 under Linux, contract 0.10) | 89 checks, 0 failed; at most 590,734 instructions in a case |
| The same test over step 3's loader (`9d85da7`) | Stops at NASM's map: no symbol `i13rq` |
| `tests/boot/ldrtest.py alter` | 85 altered copies of `rdcuboot.asm`, each failing, each run to its first failing case: 82 in one run under Linux, and the three whose search text was corrected after it (the stop where no disk is served, the caller's number given back, the lost disk asked again) in a second; 28 of them for steps 4 and 5, beside the existing ones edited where the step changed their text. One copy, the sectors' high half not taken, was dropped: the resident word is 0 already and no disk of the model reaches it |
| `tests/dos-host/bmmodel.c` (gcc, 32-bit, under Linux) | 157 checks, 0 failed, its section 12 the disk of drive `80h` found again in mode 2; over `9d85da7`'s `rdcubm.c`, 1 failed (`12: mode 2: the disk of its identity back`) |
| `tests/dos-host/bmalter.py` (the same) | 70 altered copies of `rdcubm.c`, each failing, the last five of them for `boot_again` |
| `tests/dos-host/hidemodel.c` (the same, the port reads stubbed) | 561 checks, 0 failures (548 before `hand_tests`); over `9d85da7`'s `rdcuos.c` it does not link (`rdcu_hand_add`) |
| `tests/dos-host/initmodel.py` (the driver's INIT half on `tests/boot/rm386.py`) | 194 checks, 0 failed; 26 altered copies of `rdcuinit.inc`, each failing |

`ldrtest.py`'s cases and what they hold are listed in record 0017, section 10.5. The driver's half of the hand-over (`ldr_ask`, `ldr_stop`, `ldr_check`, `ldr_drvstop`, `ldr_bootmore`, `ldr_back` and `rdcu_fail` in `rdcuinit.inc`) and the keep of the XMS block after `ldr_drvstop` (`rdcu_fail`, `rdcu_emb_free`) are held by `tests/dos-host/initmodel.py` on the 386 interpreter of `tests/boot/rm386.py` (194 checks; 26 altered copies, each failing); the image's keep of the block (`rdcu_usb_shutdown`) is compiled only.

## Not read yet in a guest

The readings record 0017, section 10, steps 4 and 5, name, on MS-DOS 6.22 and FreeDOS 1.4, each controller type: DOS started from the USB disk by the loader alone, `DIR` and a copy compared on the host, two IDE disks beside it each read and written as `81h` and `82h`; the driver loaded from that disk, a 64 KB copy, `CHKDSK`, Ctrl+Alt+Del; INIT made to fail after the stop (the drive given back to the loader, and the terminal line); `-m 5` (the driver refused before the stop, the loader going on: 4 MB stops the loader itself, section 10.5.1's arithmetic). `tests/boot/bootrun.py --case serve` and `--case handover` (record 0017, section 10.5.1; `--undo` with the test build's `RDCUDOSF.SYS`, `--mem 5`) are written for them, and `tests/boot/rigtest.py` holds their verdict on the host; the jobs are listed for the release round. A controller made to look not stopped, and `-m 6` and `8`, have no case yet.
