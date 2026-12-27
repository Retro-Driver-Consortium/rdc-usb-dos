# The loader under a V86 memory manager, by VCPI

What was run for design record 0017, sections 7 and 10.6 (roadmap task 15.6; questions 929 to 935), and what was read. Host readings only; the whole build was not run on this branch (the DOS batch that takes it runs it). **Not read yet in a guest:** the readings below are listed for the release round and have not been run; task 15.6 is not ticked.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/vcpi`: `src/boot/rdcuboot.asm`, `scripts/arrival/boot-ranges.json`, `tests/boot/rm386.py`, `tests/boot/ldrtest.py` |
| WINUSB 1.4-pre | `src/dos/wuboot.asm`, SHA-256 `1607262f6a4dd2c62afa17e43e7aab3c7ec2c0e06186f96459724875ab2ac6b3` (record 0017, section 13), read again: `callcore` refuses a call when SMSW shows PE set (lines 1735 to 1737), `i13xfer` then serves sector 0 alone from memory (lines 2206 to 2208), and the file calls no function of INT 67h. No VCPI path there: not solved |
| `RDCUDOS.SYS`'s own switch | `src/dos/rdcudos.asm` read for the lines followed: `callcore`'s `.vcpi`, `vcpi_ret`, `pm32`'s way back through the server, `setup_pm`'s page table 0 from `DE01h` with the HMA's sixteen entries. Not changed |
| `RDCUBOOT.BIN` | 13,348 bytes from NASM 3.01 under Linux and from NASM 3.02 on the first build host, the core contract's version 0.10 (`0x0000000A`), `RDCU_CONTRACT_MINOR` of rdc-usb-core at `790192dad907ea673b186dd42e206aaa7c5bce3b`, the pin of the branch the readings were taken on; its resident part 6,272 bytes (NASM's map: `res_start` 1BA0h, `res_end` 3420h), so 7 KB (6 before); the page of question 929 above it |

The pin has moved since: to `d3a3a823` (contract 0.15, `0x0000000F`) and now to `e83c301f` (contract 0.18, `0x00000012`). A loader built in this tree carries the version of the pin the tree builds with, and a core image of another version is refused by it; the host readings above are of the loader built with 0.10, and a guest leg run on a later build names the version of the pin that build was made at.

## The checks

| Check | Read |
|---|---|
| `scripts/arrival/dosranges.py --map scripts/arrival/boot-ranges.json --source-dir <the snapshot> check` | 3 files, 59 ranges, 88 edits (76 before); `src/boot/rdcubs.asm`, `src/boot/rdcuboot.asm` and `src/boot/rdcubfat.inc` 0 differences; 0 failures |
| `scripts/arrival/dosranges.py check` (the DOS map) | 20 files, 535 ranges, 865 edits; 0 failures (no file of it changed) |
| `tests/boot/ldrtest.py run` (Python 3 and NASM 3.01 under Linux; and Python 3 and NASM 3.02 on the first build host) | 117 checks, 0 failed (102 before), in each; at most 691,799 instructions in a case. The 15 new cases are record 0017, section 10.6, "Host tests" |
| `tests/boot/ldrtest.py alter` (under Linux) | 141 altered copies of `rdcuboot.asm`, each failing, each run to its first failing case, in one run (103 before); 38 of them new for this step (each of the dispatch, the page's place, the switch's structure, the GDT's size and descriptors, the TSS, the server's calls and their refusals, the HMA's entries, the page directory's entry, the move, the table taken again at a transfer and the table of real mode put back, undone or changed). One fault of the test itself was found by its first full run: a copy whose GDTR points elsewhere made the fake server write past the interpreter's first megabyte; it now writes through the test's memory above 1 MB |
| `scripts/check-text.py`, `scripts/check-lists.py` | OK |

## Not read yet in a guest

On MS-DOS 6.22 with HIMEM.SYS and EMM386.EXE, and on FreeDOS 1.4 with JEMMEX (or HIMEMX and JEMM386), each started from the start floppy with the USB disk on EHCI, the memory manager and then `RDCUDOS.SYS` in the USB disk's `CONFIG.SYS`: DOS reaches the end of its `AUTOEXEC.BAT` with the memory manager loaded, the loader having served drive `80h` in V86 mode until the driver took it over, the files and the host's check of the disk as `tests/boot/bootrun.py --case handover` has them; and the same without `RDCUDOS.SYS`, the loader serving DOS in V86 mode for the whole run. `tests/boot/bootrun.py --case handover --v86 emm386` (MS-DOS 6.22: `HIMEM.SYS`, then `EMM386.EXE RAM`, VCPI not turned off, then `DOS=HIGH,UMB`) and `--v86 jemm` (FreeDOS 1.4: `JEMMEX.EXE` alone) put the memory manager in the USB disk's `CONFIG.SYS` before `RDCUDOS.SYS`; the files are looked for on the USB disk before QEMU starts, and the reading passes as `--case handover` does when the driver's report also says `V86 mode, VCPI version` and no line of the raw switch is shown. The same without `RDCUDOS.SYS` is not a case of the rig.

## The rig's own test (light process)

`tests/boot/rigtest.py run` reads CONFIG.SYS of both options (the manager's lines and their order, the rest as the plain legs have it, the driver last) and a passing reading of each, with six faults each of which fails its check, the refusals of the option outside its case; `rigtest.py alter` 54 altered copies of `bootrun.py`, each caught (12 of them new, for the options' lines and checks). No guest reading of the option is made here: the two legs are in the guest jobs list.
