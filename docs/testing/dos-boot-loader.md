# The loader as far as its memory

What was run for design record 0017, section 10.2 (its step 2; roadmap task 15.2, questions 723 to 728), and what was read. The host readings, and the two loader readings in QEMU of the section "Read in a guest" (emulator readings, each single); the other readings that the step names are listed under "Not read yet in a guest". Nothing here is ticked.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dlane10`: `src/boot/rdcuboot.asm`, `scripts/arrival/boot-ranges.json`, `scripts/bootcrc.py`, `src/dos/rdculd.inc` (`RDCU_LD_HDR_ONLY`), `tests/boot/ldrtest.py`, `tests/boot/rm386.py`, `tests/boot/bootrun.py` |
| WINUSB 1.4-pre | `src/dos/wuboot.asm`, SHA-256 `1607262f6a4dd2c62afa17e43e7aab3c7ec2c0e06186f96459724875ab2ac6b3` (record 0017, section 13) |
| `RDCUBOOT.BIN` | 5,028 bytes, its CRC-32 `C24734F5` written by `scripts/bootcrc.py`, SHA-256 `f077f18637b95692e38cb1dfacae5a425aafadc2ca26549481cbf4d7f69dd8fa`, from NASM 3.01 under Linux, and the same bytes from NASM 3.02 on the second build host at `b0924f5`, where `ldrtest.py run` gave 49 checks, 0 failed; its resident part 1,568 bytes, so 2 KB; the first sector's check ends at byte 144 (NASM's listing) |
| `RDCUDOS.SYS` | The same bytes with and without the change to `rdculd.inc` (NASM 3.01, both assembled from `src/dos/rdcudos.asm` with one `RDCU_CONTRACT`): the change adds an `%ifndef` and an `%endif` around `rdcu_rd_check` and comments |

## The checks

| Check | Read |
|---|---|
| `scripts/arrival/dosranges.py --map scripts/arrival/boot-ranges.json --source-dir <the snapshot> check` | 3 files, 45 ranges, 44 edits; `src/boot/rdcubs.asm`, `src/boot/rdcuboot.asm` and `src/boot/rdcubfat.inc` 0 differences; 0 failures |
| `tests/boot/ldrtest.py run` (Python 3.14 and NASM 3.01 under Linux) | 49 checks, 0 failed; at most 182,491 instructions in a case |
| `tests/boot/ldrtest.py alter` (the same) | 28 altered copies, each failing at least one check (from 1 to 43 of them); the file as it is, 0 failed |
| `tests/boot/boottest.py run` and `alter`, after the change to `rm386.py` (the same) | 104 checks, 0 failed; 23 altered copies, each failing |
| The whole build | Not run on this branch: the batch's build runs it (both builds now assemble `RDCUBOOT.BIN`, write its CRC-32 and run `ldrtest.py` and its altered copies) |

`ldrtest.py`'s cases are listed in record 0017, section 10.2. One finding came from the test itself while the loader was written: the check of itself, put before WINUSB's copy of the BPB, left `AX` other than 0, which that copy takes as the segment to read from, so that every BPB was refused; the line that makes `AX` 0 again is in the file, and its loss fails the cases that start.

## Read in a guest

QEMU 11.1 with SeaBIOS 1.17.0, `-machine pc`, 32 MB, `tests/boot/bootrun.py --case loader` as `wt/ldfd14` has it, `RDCUBS.BIN` and `RDCUBOOT.BIN` assembled from `src/boot` by NASM 3.02 (`RDCUBOOT.BIN` 5,028 bytes, its written CRC-32 `C24734F5`, SHA-256 `f077f18637b95692e38cb1dfacae5a425aafadc2ca26549481cbf4d7f69dd8fa`, the bytes of the table above), the core a stand-in with the header of `ldrtest.py` (233,264 bytes). Each an emulator reading, single.

| Reading | Floppy | Read |
|---|---|---|
| MS-DOS 6.22, HIMEM.SYS, with the loader | MS-DOS 6.22's Disk1.img, SHA-256 `b88030401122d234ea6aafba3cfed7de2b7b1782700a67be5498edca6f9fec5d`; `QBASIC.EXE` deleted for room; the copy 1,474,560 bytes after the files were written | Passed: `extended memory kept: 1920 KB at 30720 KB`, MS-DOS at its prompt, MEM /C's report written (XMS 30,408,704 bytes in all) |
| FreeDOS 1.4, HIMEMX, with the loader | FreeDOS 1.4's `FD14BOOT.img`, SHA-256 `ab6882e068ec2a47cf2f60bf0260d247310f2a4ed0050bcf749c54e80a08dd9e`; `freedos/bin/zip.exe`, `grep.exe` and `command.com` deleted for room; the copy 1,474,560 bytes after the files were written | Passed: the loader's banner, `extended memory kept: 1920 KB at 30720 KB`, `starting the first hard disk`, FreeDOS's kernel 2043 and its prompt, MEM /C's report written (XMS 29,696K in all) |

An earlier FreeDOS 1.4 reading of the same loader bytes (the same file CRC-32, `2144DF1C`, in both readings' `result.json`) failed in the rig, not in the loader: `bootrun.py` counted the room on the floppy over every entry of the FAT's sectors (3,071 entries as pyfatfs reads them on this floppy) where the volume has clusters 2 to 2,848 only, and pyfatfs gives out the entries past cluster 2,848 as well. With 68,096 bytes really free, the rig took the room to be enough once `COMMAND.COM` was deleted, wrote `RDCUCORE.BIN` past the volume, and the copy grew from 1,474,560 to 1,556,784 bytes; started from it, the boot sector showed `No RDCUBOOT.BIN`, although the root directory held the entry. That QEMU took the grown file for a floppy of another geometry than its BPB's is inferred, not read. The rig now counts clusters 2 to the BPB's last cluster alone, deletes the floppy's files in its folders too, largest first, and refuses a copy with no room left or one whose length changed while the files were written. MS-DOS 6.22's floppy had the room, and its reading passed before and after the change.

## Not read yet in a guest

The readings, each with `tests/boot/bootrun.py`, `RDCUBS.BIN` and `RDCUBOOT.BIN` of the build, QEMU 11.1 with SeaBIOS, `-machine pc`, 32 MB, the hard disk a qcow2 overlay of the DOS's base image:

| Reading | Arguments | What it is to show |
|---|---|---|
| MS-DOS 6.22 without the loader | `--case measure --system msdos622 --next <its base>` | What MEM reports without it: the difference is the block and what lies above it |
| FreeDOS 1.4 without the loader | The same with `--system fd14` | The same for HIMEMX, which reads E820h |
| A 720 KB floppy | `--case loader --make720 --system msdos622` | The loader read from a 720 KB floppy, two sectors a cluster |

With `--core-file` the build's `RDCUCORE.BIN`; without it a stand-in with a header the loader accepts. A pass needs the line, the prompt and MEM's report; how much MEM must show less is read against the measure in the record of the reading.
