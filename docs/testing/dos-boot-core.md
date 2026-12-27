# The loader starting the image

What was run for design record 0017, section 10.3 (its step 3; roadmap tasks 15.2 and 15.3, questions 747 to 752), and what was read. Host readings and the build only. **Not read yet in a guest:** the readings in QEMU that the step names are listed below and have not been run; nothing here is ticked.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dlane12`: `src/boot/rdcuboot.asm`, `scripts/arrival/boot-ranges.json`, `src/dos/rdcuent.asm`, `src/dos/rdcutest.h`, `src/dos/rdcutest.c`, `src/dos/rdcustor.c`, `src/dos/rdcubm.c`, `src/dos/rdculd.inc` (the entries past the modes' word), `scripts/arrival/dos-ranges.json` (the header's edit), `tests/boot/ldrtest.py`, `tests/dos-host/loadmodel.c`, `tests/boot/rm386.py`, `tests/boot/bootrun.py`, `tests/dos-host/bmmodel.c`, `tests/dos-host/bmalter.py`, `scripts/build.ps1`, `scripts/build.sh` |
| WINUSB 1.4-pre | `src/dos/wuboot.asm`, SHA-256 `1607262f6a4dd2c62afa17e43e7aab3c7ec2c0e06186f96459724875ab2ac6b3` (record 0017, section 13) |
| `RDCUBOOT.BIN` | 9,316 bytes from NASM 3.01 under Linux and from NASM 3.02 on the second build host, each with the core contract's version 0.10 (`0x0000000A`), CRC-32 `EFB2ED77`; its resident part 3,280 bytes (NASM's map: `res_start` 1790h, `res_end` 2460h), so 4 KB; the first sector's check ends at byte 144 (`init_entry.whole` 90h) |
| The build, `scripts\build.ps1 -Target src`, on the second build host, at `0d4fd6c`, core at `790192d` and class at `1372957` (the pins) | Passed (`exit 0`): the text, settings and lists checks; every model test at 0 failures, `loadmodel` 266 checks, `bmmodel` 145 checks and `bmalter` 65 altered copies, each failing, `rwmodel` 114 checks and `rwalter` 9; insttest 477, tooltest 229 and bnchtest 68 checks, 0 failures, treetest 124 checks, 0 failed; the images' headers carry the contract's version `0000000A` at +44; `boottest.py` 104 checks, 0 failed, and 23 altered copies, each failing; `ldrtest.py run` 76 checks, 0 failed, at most 414,317 instructions in a case, and `ldrtest.py alter` 59 altered copies, each failing; `test\RDCUBOOT.BIN` 9,316 bytes `cabd9a02dd59ef294bd1f856bff1b77d1cc2ee07f47037400aa233863d29c36a`, `RDCUDOS.SYS` 35,216 bytes `97f0a2ef8b19447a58c70e18537c1454ab31a2446025e3837e3edbe88c3356c7`, `RDCUCORE.BIN` 249,248 bytes `afc1dacfb24519abe58dda6e844df6802c4510bdd71b0ccbdd4af69b96e45931`. An earlier build at `9d70ef2`, before the midnight count, the page tables' check and the entries' floor, passed the same way with `ldrtest.py` at 70 checks and 57 altered copies |

## The checks

| Check | Read |
|---|---|
| `scripts/arrival/dosranges.py --map scripts/arrival/boot-ranges.json --source-dir <the snapshot> check` | 3 files, 59 ranges, 65 edits; `src/boot/rdcubs.asm`, `src/boot/rdcuboot.asm` and `src/boot/rdcubfat.inc` 0 differences; 0 failures |
| `scripts/arrival/dosranges.py check` (the DOS map, its edit of `rdcuent.asm`), against rdc-usb-core's `ranges.py` and its WINUSB clone | Source part 20 files, 535 ranges, 854 edits, 0 failures; `src/dos/rdcuent.asm` 0 differences; 0 failures in all |
| `tests/boot/ldrtest.py run` (Python 3 and NASM 3.01 under Linux, contract 0.10) | 76 checks, 0 failed; at most 414,317 instructions in a case. The cases across midnight run against the loader as it was before the count (`5c3f24f`): those two fail, each at the interpreter's step limit |
| `tests/boot/ldrtest.py alter` | 59 altered copies, each failing, in the build above (copy 58 without the step at midnight, 59 without `pt_bad`); under Linux at `9d70ef2`'s loader, 57, each failing |
| `tests/dos-host/bmmodel.c` (gcc, 32-bit, under Linux) | 145 checks, 0 failed, its section 11 the choice of the disk in mode 2 |
| `tests/dos-host/bmalter.py` (the same) | 65 altered copies of `rdcubm.c`, each failing, the last nine of them for mode 2 |

`ldrtest.py`'s cases and what they hold are listed in record 0017, section 10.3. The image's own part in mode 2 beyond `boot_pick` (its wait, the summary's lines, the control block of its own) is held by the build only; no model runs it.

## Not read yet in a guest

The readings, each with `tests/boot/bootrun.py --case core` (not trialled), `RDCUBS.BIN`, `RDCUBOOT.BIN` and `RDCUCORE.BIN` of the build (the test build's for OHCI), QEMU 11.1 with SeaBIOS, `-machine pc`, 32 MB; the floppy MS-DOS 6.22's Disk1 or FreeDOS 1.4's `FD14BOOT.img`, copied; the stick and the next hard disk qcow2 overlays of the DOS's base:

| Reading | Arguments | What it is to show |
|---|---|---|
| Each controller, each DOS | `--hc uhci`, `ohci`, `ehci`, `xhci`; `--system msdos622` and `fd14` | The stick plugged after the loader's banner found by the image and named drive `80h`, the controllers stopped, the memory kept, DOS started from the hard disk |
| The stick present from power on | `--plug boot`, EHCI with MS-DOS 6.22, xHCI with FreeDOS 1.4 | The take-over from SeaBIOS, which has the controller first |
| No time stamp counter | `--cpu 486`, UHCI, both DOSes | The PIT clock on the loader's count of IRQ0s (question 421) |
| `RDCUBOOT.CFG` | `--cfg "/DISK:1 /WAIT:5"`, EHCI, MS-DOS 6.22 | The switches read and given to the image |
| The driver unchanged (a smoke) | `tests/dos-host/hostrun.py --mem raw --part 5 --fc8m --hc ehci`, both DOSes | `RDCUDOS.SYS` with the changed image: two sticks copied to and from, compared |

A pass needs the image's line of the disk, the line of its stop, the memory kept, the prompt and MEM's report.
