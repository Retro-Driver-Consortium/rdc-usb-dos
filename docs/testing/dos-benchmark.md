# The disk read benchmark, read in QEMU

Design record 0020 (roadmap task 4.6; questions 580 to 588): `RDCUBNCH.EXE` reads a DOS drive, a disk of the driver raw through `RDCU_FN_RAWREAD`, or a new file it writes, reads back and deletes, and gives the time and the rate. Emulator readings, each configuration read once (single readings); no machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/a5`. The driver: `RDCUDOS.SYS` and `RDCUCORE.BIN` of the build of `d746532` (its driver sources match `dev` at `d779c23`; these readings used that earlier driver build) by `scripts/build.ps1 -Target src` with the build lines that record 0020, section 7, names applied (they are now in the scripts), every model test of that target passed, `insttest` 406 checks, `tooltest` 213, `bnchtest` 68, each with 0 failures: `RDCUDOS.SYS` 32,224 bytes, SHA-256 `6206fff96ccd0580f42db82c8285c19e11b11e6470af744de8d7cc7347e2abfa`; `RDCUCORE.BIN` 223,920 bytes, `db4849875ba054ad97ccb1cf5f85ce6d5a7a06c710bd6801cc5d0ccf8ab1deb0`, and the test build's 224,432 bytes, `0b65b386596e9da695d89de785afc5211ce3de7345bd96b077d0ff01b31d1274` (OHCI). The benchmark: `src/dostools` and `tests/dostool` as committed with this record, built by that change's commands by hand (`wcc -q -ml -bt=dos -ox -s -wx -we` and `wlink system dos`, stack 8,192; `BNCHTEST.EXE` without `-ox -s`), no warning: `RDCUBNCH.EXE` 22,664 bytes, SHA-256 `bdbc6a8e7c8d5ae54203918dd5e624710922a7358dd8db254a523f4d90220367`; `BNCHTEST.EXE` 24,724 bytes, `8437ff3b614a86c68903910deb9fcf40424353bcc58a27fac944c91f8933fcce`. A first round of readings, of the program as built at `d746532`, passed as well; its figures are not those below |
| rdc-usb-core, rdc-usb-class-drivers | The pins of `src/dos/core.commit` and `class.commit`, `7b54ca02d135c7948bfaebc1867ae0c9457986a1` and `a049a7f3b3d92fc0c969ee62ad112ef460218515` |
| The host test | `tests/dostool/bnchtest.c` with `src/dostools/rdcubrun.c`: 68 checks, 0 failures by Open Watcom's `wcl386` (Windows) and by gcc (`-std=c89 -pedantic -Wall -Wextra`, Linux); `BNCHTEST.EXE`, its 16-bit build, in every guest below: 68 checks, 0 failures |
| The checks | `scripts/arrival/dosranges.py check` (0 failures; `src/dostools/rdcubnch.c` compared, 0 differences), `scripts/arrival/arrival.py check` (0 differences), `scripts/check-text.py`, `check-settings.py`, `check-lists.py --check` and `--lint`, `check-api.py` (0 differences) |
| The test script | `tests/dos-host/bnchrun.py`, as committed with this record, each run on a qcow2 overlay over its base image |

QEMU 11.1.0 (commit `e470268ff4`) with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, toolrun.py's layout for each controller (a 32 MB FAT16 stick the BIOS numbers, `D:`; a second stick plugged in at the prompt). The base images of `docs/testing/winusb-1.2-baseline.md`, MS-DOS 6.22 (SHA-256 `1fb2d50e11c7915ff1f8423a4a6888b894bc0007d92e7b87c56560f4b8231e87`) and FreeDOS 1.4 (`4aabb08c0fa67b80e8735541464d987c9ff55fea4babe1d20d4c1a278786c2ec`), HIMEM or HIMEMX alone, no disk cache. The OHCI runs load the test build's image, as `toolrun.py` has it.

## What was read

Every run below passed every check of `bnchrun.py`: `BNCHTEST.EXE`; each run's banner, its lines and its exit code (`D:`; `D: /S:99999999`, a first sector past the drive, `read error at sector 99999999`, exit 3, on both systems: INT 25h failed and so did INT 21h `7305h`, which MS-DOS 6.22 does not have; `/U:0` with and without `/N`, with `/B:127`, `/M:64` stopped at the stick's end, `The disk ends at sector 64260.`, with 32,130 KB counted, exit 0; `/S:64260` refused, exit 3; `/U:9`, `No disk 9`, exit 3; the file test, 4,096 KB written and read back, exit 0; the stick's own `RDCUSTCK.TXT` refused, exit 3; `C:`; `/W` and no argument, the usage, exit 1); the second stick read through its letter and raw (`/U:1`); and on the stick's image after the run, `RDCUSTCK.TXT` as it was and no `BENCH.TMP` (the file test deleted its file).

On FreeDOS 1.4 its own `C:` (FAT32: the base image's partition type `0Ch`) and the second stick (64 MB, FAT32) were read by INT 21h `7305h` (`Reading ... by INT 21h 7305h`): the program says so only where its first read by INT 25h returned an error, so INT 25h was refused there and the fallback of record 0020, B6, was taken. On MS-DOS 6.22 every drive was read by INT 25h.

The rates, KB/s, as the program gave them (QEMU's emulated devices: the figures compare the controllers and paths of one emulator on one host, not hardware):

| System | Controller | `D:` 8 MB | `/U:0` 16 MB | `/N` 16 MB | `/B:127` 8 MB | to the end, 31 MB | file write / read, 4 MB | `C:` (IDE) 8 MB | second stick, letter | second stick, raw |
|---|---|---|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | UHCI | 824 | 819 | 819 | 857 | 818 | 810 / 819 | 7457 | 828 | 824 |
| MS-DOS 6.22 | OHCI | 7457 | 6937 | 7102 | 13558 | 6963 | 1242 / 7457 | 8285 | 7457 | 6484 |
| MS-DOS 6.22 | EHCI | 7102 | 6779 | 6779 | 12428 | 6428 | 5326 / 7457 | 8773 | 7457 | 6484 |
| MS-DOS 6.22 | xHCI | 49715 | 27117 | 29829 | 74573 | 30788 | 37286 / 74573 | 5965 | 74573 | 37286 |
| FreeDOS 1.4 | UHCI | 745 | 821 | 824 | 862 | 823 | 671 / 717 | 7102 | 828 | 824 |
| FreeDOS 1.4 | OHCI | 3728 | 7275 | 7457 | 14914 | 7404 | 943 / 3242 | 7457 | 7457 | 7457 |
| FreeDOS 1.4 | EHCI | 3637 | 7275 | 7275 | 13558 | 7133 | 2259 / 2982 | 8773 | 6779 | 7102 |
| FreeDOS 1.4 | xHCI | 29829 | 42613 | 49715 | 149147 | 44998 | 7457 / 12428 | 6214 | 74573 | 74573 |

A run that took under a second carries the program's note and its figure is rough, resting on a few ticks of 55 ms: 0 such result lines in a run on UHCI, 2 to 5 on OHCI and EHCI, 8 and 9 on xHCI.

## What the figures show

- **The block's size, on OHCI, EHCI and xHCI**: 127 sectors a read gave about twice the rate of 64 (OHCI 6937 and 13558 KB/s on MS-DOS 6.22, EHCI 6779 and 12428, xHCI 27117 and 74573, the xHCI pair rough), while on UHCI the two were close (819 and 857). The time a read takes is then mostly a fixed cost per request, not the bytes moved. Inferred from these single readings; where that cost lies (the driver's polling of the request, the core's transfer set-up, the interface's call, QEMU's devices) was not read. A question for rdc-usb-core's and this repository's performance work, not changed here.
- **`/N`**: these single readings show no consistent throughput benefit from it; the benchmark does not isolate the copy's cost.
- **UHCI** gave about 0.8 MB/s on every USB path, the stick being a full-speed device there (inferred: the bus's share in QEMU, not measured apart).
- **FreeDOS 1.4's `D:`**, the BIOS's disk through DOS and the driver's INT 13h service, read at about half the raw rate on OHCI and EHCI (3728 against 7275 KB/s on OHCI), where MS-DOS 6.22's `D:` was at the raw rate or above. Not read further: FreeDOS's kernel may ask INT 13h for fewer sectors a call.

## Logs

The runs' folders were deleted after the readings; their `result.json` (the screens, every file's lines, the exit codes, the rates and the driver's log lines naming an error, a failure or a timeout) and each run's console log were kept outside the repository with this branch's scratch.
