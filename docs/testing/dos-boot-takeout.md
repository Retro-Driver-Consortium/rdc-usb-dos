# The BIOS's own USB disks taken out of the loader's numbers

What was run for design record 0017, sections 6 and 10.4.1 (the rest of roadmap task 15.3; questions 422 and 797 to 801), and what was read. Host readings only; the whole build was not run on this branch (the DOS batch that takes it runs it). **Not read yet in a guest:** the readings below are listed for the release round and have not been run; task 15.3 is not ticked.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/takeout`, from `wt/hand154` (record 0017, steps 4 and 5): `src/boot/rdcuboot.asm`, `scripts/arrival/boot-ranges.json`, `src/dos/rdcubm.c`, `src/dos/rdcustor.c`, `src/dos/rdcuusb.c`, `src/dos/rdcutest.h`, `src/dos/rdcuinit.inc` (the hand-over's block, 12 bytes more), `tests/boot/ldrtest.py`, `tests/dos-host/bmmodel.c`, `tests/dos-host/bmalter.py`, `tests/dos-host/hidemodel.c` |
| WINUSB 1.4-pre | `src/dos/wuboot.asm`, SHA-256 `1607262f6a4dd2c62afa17e43e7aab3c7ec2c0e06186f96459724875ab2ac6b3` (record 0017, section 13), read again: its `int13` moves every hard disk the BIOS counted (`.moved`, lines 1990 to 2023; `nbioshd` from `40:75h`, lines 235 to 237), and the file reads no BIOS disk's sectors and asks no device path. No take-out there: not solved |
| `RDCUBOOT.BIN` | 12,484 bytes from NASM 3.01 under Linux with the core contract's version 0.10 (`0x0000000A`); its resident part 5,472 bytes (NASM's map: `res_start` 1B60h, `res_end` 30C0h), so 6 KB |
| `RDCUDOS.SYS` | Assembled by NASM 3.01 under Linux with the same version: 36,320 bytes (36,304 before, `dos-boot-handover.md`). Not run |
| The image's C files | `rdcuusb.c` and `rdcustor.c` checked by gcc's `-fsyntax-only` under Linux against the core's and the class repository's headers: no error, and no warning on the lines changed. Open Watcom has not built them on this branch: `scripts\build.ps1` finds Open Watcom only through the `WATCOM` environment variable, and this lane runs no whole build |

## The checks

| Check | Read |
|---|---|
| `scripts/arrival/dosranges.py --map scripts/arrival/boot-ranges.json --source-dir <the snapshot> check` | 3 files, 59 ranges, 76 edits (75 before: WINUSB's line 237 replaced); `src/boot/rdcubs.asm`, `src/boot/rdcuboot.asm` and `src/boot/rdcubfat.inc` 0 differences; 0 failures |
| `scripts/arrival/dosranges.py check` (the DOS map) | 20 files, 535 ranges, 857 edits; 0 failures (no file of it changed) |
| `tests/dos-host/bmmodel.c` (gcc, 32-bit, under Linux) | 182 checks, 0 failed (157 before); its new section 13 holds `boot_takeout` and its lines (record 0017, section 10.4.1, "Host tests") |
| `tests/dos-host/bmalter.py` (the same) | 86 altered copies of `rdcubm.c`, each failing; 16 new for the take-out, and the four whose text `count_shared`'s table changed, edited |
| `tests/dos-host/hidemodel.c` (the same, the port reads stubbed) | 561 checks, 0 failures; its check of the block's layout now holds `nbios` at +88 and `bios` at +92 |
| `tests/boot/ldrtest.py run` (Python 3 and NASM 3.01 under Linux, contract 0.10) | 102 checks, 0 failed (89 before); at most 615,819 instructions in a case. Every case that runs the image checks what the loader read of the BIOS's hard disks and handed over, and every case that starts checks the numbers |
| `tests/boot/ldrtest.py alter` | 103 altered copies of `rdcuboot.asm`, each failing, each run to its first failing case (85 before); 18 of them new for section 10.4.1, and six of step 4's that named the numbers (40:75h, the number one lower, `08h`'s count, the last number moved) edited to the new text. One new copy (a sector read not said) first named text the file does not hold; its text was corrected and that copy run again alone, failing as it must; the other 102 in one run under Linux |

One fault was found by the host test while the code was written and fixed before the counts above: the loader first read `40:75h` as `[es:475h]` with `ES` 40h, which reads 875h; every case then read no disk.

## The rig

`tests/boot/bootrun.py` gained the options the seven readings need: `--bios stock-floppy-first` (the stock SeaBIOS with the floppy first and the sticks present from power on, so that the BIOS numbers them itself), `--ide N` (each IDE disk a FAT16 volume with a mark file and a mark sector at LBA 2), `--cfg` (`RDCUBOOT.CFG` on the start floppy) and `--stick2 HC` (a second stick on a controller of another type, left to the BIOS with `/NOXHCI`). `tests/boot/bti13.asm`, assembled by the rig into `BTI13.COM` and run from the USB disk's `AUTOEXEC.BAT`, reads each kept disk's mark sector and writes a mark of its own at LBA 1, and asks INT 13h `08h` of `80h` through `84h`, so that the first number with no disk is probed in the largest reading (two IDE disks and the second stick): the host finds both marks on the images after the run. `disk_verdict` judges the image's take-out lines, `08h`'s count and the number after those kept, each kept disk's numbers and marks, and the second stick's file; every start's own INT 13h probe is required and judged, so a reading that restarts the machine checks the probe after the restart as well, and `--stick2`'s `/NOXHCI` is read from `--cfg` as the loader reads it (its first 4,096 bytes, whole switches outside `;` comments), not as a substring. `tests/boot/rigtest.py` holds it: 225 checks, 0 failed, and its 60 altered copies of `bootrun.py` each failed. The seven legs are pointed at this machine, whose WSL has `fsck.fat`, for the release round; the two smoke legs (MS-DOS 6.22 and FreeDOS 1.4) were not run: the whole build that carries the take-out was made on the second machine, no copy of its `out\dos` is here, and a local package build is the batch's.

## Not read yet in a guest

On MS-DOS 6.22 and FreeDOS 1.4, with stock SeaBIOS starting the floppy first and the stick present (record 0017, section 10, way iii), so that the BIOS numbers the stick itself: the stick the BIOS's own `80h` beside one IDE disk, the loader's line for it, DOS started from the stick and the IDE disk read and written as `81h`, its mark found on its own image (EHCI, and xHCI on MS-DOS 6.22); two IDE disks beside the stick, as `81h` and `82h`, each read and written, `83h` no disk; `/NOXHCI` with a second stick on xHCI left to the BIOS, kept and read through its number; and the two together, the three kept disks `81h` to `83h` and `84h` no disk. `tests/boot/bootrun.py` has the options now ("The rig", above); the jobs are listed for the release round and are not run.
