# The maker of the start floppy or partition

What was run for design record 0017, section 10.7 (its step 7; roadmap task 15.5, questions 753 to 758), and what was read. Host readings only. **Not read yet in a guest:** the readings in QEMU that the step names are listed below and have not been run; nothing here is ticked.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dlane13`: `src/dostools/rdcumkb.c`, `rdcumkbs.c`, `rdcumkbs.h`, `scripts/bin2h.py`, `src/installer/rdcusetu.c`, `rdcuedit.c`, `tests/dostool/mkbtest.c`, `mkbalter.py`, `tests/installer/insttest.c`, `tests/boot/mkbrun.py`, the two builds |
| WINUSB 1.4-pre | `src/dos/wubootin.asm`, SHA-256 `16d20144c102c5db795561cc8e3df91ca3363afd0bcfe96b7a138e34d3952991` (record 0017, section 13), read for what `WUBOOT.COM` does; none of its lines carried |
| `RDCUBS.BIN` | 512 bytes from NASM 3.01 under Linux, from `src/boot/rdcubs.asm` as on this branch: the sector `RDCUMKB.EXE` carries |
| `RDCUMKB.EXE` | 31,518 bytes, SHA-256 `4d66fb5340a780adb4d0504189c7583ea4eab8c49b824f6b565cca717eaf0ab4`, from the whole build on the second build host at `c6d36af` (31,582 bytes at `d29cf44`, below); `MKBTEST.EXE` 47,636 bytes; `RDCUBOOT.BIN` in `out\dos` the same bytes as in `out\dos\test` (SHA-256 `f077f18637b95692e38cb1dfacae5a425aafadc2ca26549481cbf4d7f69dd8fa`) |

## The checks

| Check | Read |
|---|---|
| `tests/dostool/mkbtest.c`, gcc 32-bit with `-std=c89 -pedantic -Wall -Wextra -Werror` under Linux | 156 checks, 0 failed with its stand-in sector; 249 checks, 0 failed with `RDCUBS.BIN` as built |
| The same with Open Watcom's `wcl386 -wx -we` on the first build host | 249 checks, 0 failed with `RDCUBS.BIN` as built |
| `tests/dostool/mkbalter.py`, gcc under Linux | 56 altered copies of `src/dostools/rdcumkbs.c`, each failing at least one check; the file as it is, 0 failed |
| `tests/installer/insttest.c`, `wcl386` on the first build host, with its fixtures and a run folder | 480 checks, 0 failed, the two new names taken and `RDCUBOOT.SAV` refused among them |
| `rdcumkb.c`, `rdcumkbs.c` and `rdcusetu.c` (with and without `-DUNINST`) compiled with `wcc -ml -bt=dos -ox -s -wx -we` on the first build host | No warning; `RDCUMKB.EXE` linked; the code of the INT 25h and 26h calls read in `wdis`'s listing: the flags INT 25h and 26h leave on the stack taken off after each call |
| `tests/boot/mkbrun.py`'s disks, made on the first build host | The 1.44 MB floppies of DOS 4's and DOS 3.0's BPB, the primary and the logical FAT16 drive of the second disk each mounted by pyfatfs and a file written; the rig's own merge gave the bytes of `rdcumkbs.c`'s `mkb_merge` for the two floppies and the primary partition (gcc under Linux) |
| The whole build, `scripts/build.ps1 -Target src` on the second build host at `c6d36af` (core `790192d`, class `1372957`) | Exit 0. Among its steps: the text, settings and lists checks; `insttest` 480 checks, 0 failures; `mkbtest` over `RDCUBS.BIN` as built 237 checks, 0 failures; `mkbalter.py` 54 altered copies, 0 not failed as they must; `MKBTEST.EXE` and `RDCUMKB.EXE` linked |
| The whole build again at `d29cf44`, after the independent review's fixes (the undo's check of the saved sector through `23h`, the root directory count a multiple of 16), the same host and pins | Exit 0; the text check 592 files; `insttest` 480 checks, 0 failures; `mkbtest` 249 checks, 0 failures; `mkbalter.py` 56 altered copies, 0 not failed as they must; `RDCUMKB.EXE` 31,582 bytes, SHA-256 `35f797e76ee97fa35b6bcdea15258f8f47f0ecd5714f6f1f1895ed38b9e62430`; `MKBTEST.EXE` 49,116 bytes |

`mkbtest.c`'s cases are listed in record 0017, section 10.7. One finding came from the altered copies while the test was written: the copy that takes a BPB with less than one cluster of data passed, since every case of that kind first failed the count's own check; a case of three sectors of data and four a cluster now fails it.

## Not read yet in a guest

The readings, each with `tests/boot/mkbrun.py` (not trialled), the build's `out\dos` as `--tools`, QEMU 11.1 with SeaBIOS, `-machine pc`, 32 MB, no USB, the first hard disk a qcow2 overlay of the DOS's base image; the floppy and the second disk are made by the rig:

| Reading | Arguments | What it is to show |
|---|---|---|
| A floppy, MS-DOS 6.22 | `--case floppy --system msdos622 --base <its base>` | `MKBTEST.EXE` in 16 bits; the floppy made, its sector 0 the merge of the old one with `RDCUBS.BIN`, `RDCUBOOT.SAV` the old sector, the two files the package's; a second run; the answer no; `C:` and a drive that is none refused; the computer started from the floppy shows the loader's banner; `/U` gives every byte of sector 0 back and deletes the three files |
| A floppy of DOS 3.0's BPB, MS-DOS 6.22 | The same with `--bpb dos30` | The same, with `1Eh` to `23h` made 0 (B20) and the banner shown from it |
| A partition, MS-DOS 6.22 | `--case part --system msdos622 --base <its base>` | The second disk's primary FAT16 drive made and undone, the MBR unchanged, the logical drive and `C:` refused |
| The installer's offer, MS-DOS 6.22 | `--case install --system msdos622 --base <its base>` | The installer's question answered yes for `D:`, the maker's question yes, `D:` made; the uninstaller's list naming `D:` as made by `RDCUMKB.EXE` and kept |
| The same four on FreeDOS 1.4 | `--system fd14 --base <its base>` | The same |

A pass needs the result lines and exit codes, and the selected boot sectors and package files compared on the host as the rig says.
