# The options and the flush of the programming interface, read in QEMU

Design record 0007, section 13 (interface 0.4; roadmap task 1.9; questions 595 to 597): `RDCU_FN_SETOPT` (`0040h`) sets and asks the log's level (option 4) and the pointer speed (option 5), `RDCU_FN_FLUSH` (`0041h`) writes every present disk's cache. **Every guest reading here is an emulator reading, in QEMU, each configuration read once; the driver was built on the second machine, and the eight readings were taken on the main machine because the second machine's DOS gate (fewer than 4 QEMU processes) was shut when they began (5 running).** No reading was taken on a real machine. No roadmap task is ticked by this record.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dlane1` at the merge of `dev` at `ee2e9ca` into the branch (`77a1f82`), built by `scripts\build.ps1 -Target src` on the second machine at rdc-usb-core `7b54ca0` and rdc-usb-class-drivers `a049a7f` (the pins, unchanged), exit 0: `RDCUDOS.SYS` 32,256 bytes, SHA-256 `B9A2CFCC1A2178FD34701D2D1D66E4DB925A8D812C4A08BA635B18FF1ABDC946`, the same file in `out\dos\test`; `RDCUCORE.BIN` 229,760 bytes, `280F4D7787E0DD4F087709C20B3A1168F4BFAAB17841F0F2CB454592C9A3DB24`; the test build's `RDCUCORE.BIN` 230,304 bytes, `D27712B0110D357F721A7BF02FC9C8C4A812800A6500FA06FDF9A0D37B417DDA` (build log kept as `build2.txt`) |
| The host check | `apimodel` 233 checks, 0 failures, built with gcc in WSL after the merge (`rdcuapi.c`, `rdcuapid.c`, `apimodel.c` and `src/include` are the same in the merge as in the commit before it) |
| The checks of the tree | `check-text` 525 files, `check-lists` 26 ticked tasks, `check-settings` 19 switches and 6 settings, `check-api` 224 names with 0 differences, all passing at the merge |
| The reading | `tests/dos-host/optrun.py`, QEMU 11.1.0 with SeaBIOS, TCG, `-cpu pentium -m 32`, a qcow2 overlay over each installed guest's base image (only read), `FNCALL.COM` assembled from `fncall.asm` with NASM; MS-DOS 6.22 and FreeDOS 1.4; `piix3-usb-uhci`, `pci-ohci` (the test build), `usb-ehci` and `qemu-xhci` (system management mode off) |

## What each reading does

At the prompt `OPT1.BAT` calls `FNCALL.COM` once for each of 16 rows (`OPT1.TXT`): the speed and the level asked, the speed set to 200, 4096 and 0 and read back by `RDCU_FN_INPUT`, the level set to 9 and 0, an option 7 and an option 6 with a buffer, `RDCU_FN_FLUSH` with the one stick, `RDCU_FN_INFO`. Then the level is set to 2, 4 and 1 in turn, and after each set a further stick is plugged in through QMP and the lines the log gains from the plug to the stick's letter, or for 30 s, are counted (the keys the driver echoes while the script types and its periodic figures are left out); a file of 64 KB is copied to the stick plugged at level 2; `RDCU_FN_FLUSH` is called with every stick present and the level set back to 2 (`OPT2.TXT`); QEMU is stopped and the copied file read back from the stick's image on the host.

## The answers, the same in all eight readings

The eight readings gave the same 16 answers of `OPT1.TXT` and the same five of `OPT2.TXT` (compared as read from each `result.json`):

| Call | Status | `retlen` |
|---|---|---|
| Speed asked (`FFFFFFFFh`) | 0 | 100 |
| Speed set to 200 (read back by `RDCU_FN_INPUT`: 200) | 0 | 200 |
| Speed set to 4096 | 0 | 400 |
| Speed set to 0 (`RDCU_FN_INPUT`: 24) | 0 | 24 |
| Speed set to 100 again | 0 | 100 |
| Level asked | 0 | 2 |
| Level set to 9, to 0, to 2 | 0 | 4, 1, 2 |
| Option 7; option 6 with a buffer | 1 (`RDCU_E_BADFN`) | 0 |
| `RDCU_FN_FLUSH`, one stick | 0 | 1 |
| `RDCU_FN_INFO` | 0 | 108 bytes, version `0004h` |
| Level 2, 4, 1 at the plugs | 0 | 2, 4, 1 |
| `RDCU_FN_FLUSH`, four disks | 0 | 4 (none not flushed) |

The buffer the reading filled with 0A5h bytes was not written by `0040h` or `0041h` where the row supplied a buffer (checked by `optrun.py`, for the answers of `OPT2.TXT` as well, the final flush's buffer included; AX equal to the status in each). In each reading the log held one `the device flushed its cache` line for the first flush and four for the last, `flush: 1 disk(s) flushed, 0 not` and `flush: 4 disk(s) flushed, 0 not`, and the file of 64 KB read back from stick 2's image equal to what was copied.

## The log's level at a plug

The lines the log gained from a stick's plug (the keys and the periodic figures left out), as `result.json` counts them:

| Controller | Level 2 | Level 4 | Level 1 | Line kinds seen at level 4 and not in level 2's sample |
|---|---|---|---|---|
| `piix3-usb-uhci` | 13 | 132 | 3 | 3 kinds (the SCSI transfer line and two of the controller's) |
| `pci-ohci` | 13 | 16 | 3 | 1 kind (the SCSI transfer line) |
| `usb-ehci` | 13 | 18 | 3 | 3 kinds (a port's connect and reset lines, the SCSI line) |
| `qemu-xhci` | 13 | 78 | 3 | 7 kinds |

The counts are the same on MS-DOS 6.22 and FreeDOS 1.4 in each row of the final run. (Single readings, each count of one plug; the plug's timing is QEMU's: in the third run of the eight, FreeDOS on UHCI wrote 4 lines at level 1 and MS-DOS on xHCI 79 lines and 8 kinds at level 4, the rest as here.) The fourth stick, plugged at level 1, was a disk (`slot 3: a disk`) the driver had no letter for (`no free drive letter for partition 0`; that the guests' last drive is the reason was not read); `RDCU_FN_FLUSH` counted it, so the four are the BIOS's stick and the three plugged.

## Findings of the first reading, in the script

The first run of `optrun.py` (UHCI on both guests, then OHCI) failed four of its checks each, and the driver was right in each: (1) the fourth stick got no letter, which the script took for a failure; (2) the flush's expected count was taken from the letters (3), not from the disks (4: the driver flushed 4 and logged 4); (3) and (4) level 3 wrote no more lines than level 2 at a plug and no line of another kind, because rdc-usb-core's `usbnt.h` gives the debug lines `LOG_DBG` 3 and the lines of a plug are `LOG_INFO` (2) or `LOG_TRACE` (4). The level 2 count had also included the keys the driver echoes while the script types, which the script now leaves out. The script was changed (the plug waits for a letter or for the line that none is free; the disks counted are those registered; the level read is 4; the keys and the figures are left out of the count) and all eight readings were run again from fresh overlays, all passing. After a review the script also checked each answer of `OPT2.TXT` for its function, arguments, AX and buffer, and the eight were run a third time, all passing. Its checks were made stricter again (each call's whole request, the dump's length, the guard bytes), the first try of that failing eleven checks in each reading because the script expected the dump to be the buffer alone and FNCALL dumps 16 guard bytes after it; the script was corrected and the eight were run a fourth time. In each of the three passing runs the eight readings gave the same answers (compared from `result.json`); this record's counts are those of the fourth run.

## What was not read

A real machine; a UAS device; a hub's stick refused by the flush (no case in the readings makes a disk answer a failed flush: the high word of `retlen` and `RDCU_E_IO` are held by `apimodel.c` alone); the option 5 on a machine with a USB mouse moved (the speed is read back by `RDCU_FN_INPUT` as its field, not seen on the pointer's motion); the calls while Windows has the controllers; level 3's lines (no action of the readings writes a `LOG_DBG` line that level 2 does not).

The eight `result.json` files, the guests' port E9h logs, the QEMU command lines and the runs' output are kept with the task's working files, not in the repository; the first run's output is kept there as well.
