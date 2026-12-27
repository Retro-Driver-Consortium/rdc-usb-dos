# The loader's boot sector and FAT reader

What was run for design record 0017, section 10.1 (its step 1; roadmap task 15.2, questions 673 to 681), and what was read. Build-host readings only. **Not read yet in a guest:** the readings in QEMU that the step names are listed below and have not been run; nothing here is ticked. The FAT reader's checks of the chain against the volume, added later (record 0017, B21 and B22), and the counts of `boottest.py` since then, are in `dos-boot-fat-bounds.md`.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dlane6`: `src/boot/rdcubs.asm`, `src/boot/rdcubfat.inc`, `scripts/arrival/boot-ranges.json`, `tests/boot` |
| WINUSB 1.4-pre | The snapshot record 0013 names: `src/dos/wubootbs.asm` `278e439ee585f341b11ece168ab2a1fe20d254ac5ef87783b8ff0eff27ed6350`, `src/dos/wuboot.asm` `1607262f6a4dd2c62afa17e43e7aab3c7ec2c0e06186f96459724875ab2ac6b3`, `src/dos/wubootin.asm` `16d20144c102c5db795561cc8e3df91ca3363afd0bcfe96b7a138e34d3952991` |
| `RDCUBS.BIN` | 512 bytes, SHA-256 `57cb123c0bbd1f110c98fa379284d9bd53c34a06c0fb1a106bec3d965ad522dd`, the same from NASM 3.02 on both build hosts and NASM 3.01 under Linux; its code ends 2 bytes before the signature (NASM's listing) |

## The checks

| Check | Read |
|---|---|
| `scripts/arrival/dosranges.py --map scripts/arrival/boot-ranges.json --source-dir <the snapshot> check` | 3 files, 16 ranges, 14 edits; `src/boot/rdcubs.asm` and `src/boot/rdcubfat.inc` 0 differences; 0 failures |
| `dosranges.py --self-test` | 0 failures, the four cases of a snapshot's map among them (a file read and its CR LF made LF; another SHA-256, a file not found and no copy named, each refused) |
| `dosranges.py check` (the first map, `dos-ranges.json`) | 0 failures, unchanged |
| `tests/boot/boottest.py run` (Python 3, on the first build host; under Linux, Python 3 and NASM 3.01) | 104 checks, 0 failed, on each |
| `tests/boot/boottest.py alter` | 23 altered copies, each failing at least one check (from 1 to 22 of them); the copies as they are, 0 failed. Among them B14 undone (6 checks fail) and B14 keeping the count but not the sector's number (3 fail: the three reads of `RDCUCORE.BIN` past sector 255, one of them, by EDD, read wrong with no error) |
| The build, `scripts\build.ps1 -Target src`, on the second build host, at `3de4279` (this branch before the review's fixes to `rdcubfat.inc`, `boottest.py`, `btpay.asm` and `rm386.py`), core and class at their pins | Passed (`build exit 0`, 1,952 s): every model test at 0 failures, insttest 406, tooltest 213 and bnchtest 68 checks, 0 failures; the text, settings and lists checks; `boottest.py` 104 checks, 0 failed, and its altered copies of then (22), each failing; `RDCUBS.BIN` as above; `RDCUDOS.SYS` 33,456 bytes `a2901720a2c92d5dec4ba034ee04f4268c50107c3e3ff5df2fed406970cbc939`, `RDCUCORE.BIN` 233,264 bytes `330a22ceb6f15ffab4303710a4b7d3e99d72420f87cee9f3da65869066feac7e` |
| The build's new block alone (`RDCUBS.BIN`, the harness, `boottest.py run` and `alter`), on the second build host at `bfdaf4f` | `RDCUBS.BIN` as above; 104 checks, 0 failed; 23 altered copies, each failing |

`boottest.py`'s cases are listed in record 0017, section 10.1. One finding came from the test itself: WINUSB 1.4-pre's `bios_read` loses the count of a read it tries again (B14). Without B14, the cases "a read that fails once" fail, on the floppy (the reader stops at the root directory, "no such file") and on FAT16 by CHS and by EDD; six checks fail in all. Each of these cases also fails a read once past sector 255, so that a try again that kept the count but not the sector's number, as a first form of B14 did, fails too.

## Not read yet in a guest

The readings, each with `tests/boot/bootrun.py` and `RDCUBS.BIN` above, `tests/boot/btpay.asm` as `RDCUBOOT.BIN` (it writes its lines to COM1); QEMU 11.1 with SeaBIOS, `-machine pc`, 32 MB:

| Reading | Medium | What it is to show |
|---|---|---|
| A floppy MS-DOS 6.22's tools made | A copy of MS-DOS 6.22's `Disk1.img` (SHA-256 `b88030401122d234ea6aafba3cfed7de2b7b1782700a67be5498edca6f9fec5d`) | The sector loads `RDCUBOOT.BIN` whole (its length and CRC-32), the reader accepts the BPB, counts FAT12 and reads `RDCUCORE.BIN` whole under a BIOS's floppy, a name on no disk not found |
| A floppy FreeDOS 1.4's tools made | A copy of FreeDOS 1.4's `FD14BOOT.img` (`ab6882e068ec2a47cf2f60bf0260d247310f2a4ed0050bcf749c54e80a08dd9e`) | The same |
| A 720 KB floppy | A copy of MS-DOS 5.0's 720 KB disk 1 (`e3b9b38aaafb98c6eba9bdade4d36eeb2ae43a0cfa72588e1c0728a001a90f72`), and one made by `boottest.py`'s builder | The same, two sectors a cluster |
| A FAT16 partition | A copy of the MS-DOS 6.22 guest's disk (the partition MS-DOS 6.22's `FORMAT` made, 8 sectors a cluster, 63 hidden), started by its own MBR | The sector and the reader by EDD packets, a 330 KB file in parts of 64 KB |
| B5 | The MS-DOS 6.22 floppy without `RDCUBOOT.BIN`, then the MS-DOS 6.22 guest's disk; the same with FreeDOS 1.4's floppy and disk | The line on the screen, nothing until a key, then the BIOS's next device: SeaBIOS starting from the hard disk |

FreeDOS 1.4's guest disk is FAT32, which record 0017, section 9, leaves out: the sector does not check for it (it takes every BPB as FAT12 or FAT16), `bootrun.py` refuses such a disk, and the maker is to refuse it (step 7); so no FAT16 partition made by FreeDOS is read.
