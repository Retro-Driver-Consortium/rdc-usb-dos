# The class cores' folders after rdc-usb-class-drivers' layout split, built and read in QEMU

Design record 0002, section 4.31 (roadmap question 297, decided under the maintainers' standing instruction, review pending): `src/dos/class.commit` on rdc-usb-class-drivers' `427c03e` (its record 0011, task 0.11), the folder list, the include and source paths and the comments of the build on `src/basic/storage`, `src/basic/hid` and `src/basic/cdrom`. **The guest readings are emulator readings, in QEMU, each configuration read once (single).** No machine was read.

## What was built

Open Watcom 2 and NASM, `scripts\build.ps1 -Target src`, with rdc-usb-core at `48c434c357cb2637e116fb0787f859b837ecbf47` (the pin of `src/dos/core.commit`), each checkout a clone at the commit named.

| Build | This repository | rdc-usb-class-drivers | `RDCUCORE.BIN` | Test build's `RDCUCORE.BIN` |
|---|---|---|---|---|
| Before | `dev` | `74358da`, the folders `src/storage`, `src/hid`, `src/cdrom` | 190,572 bytes, `6b527aad88b184fe225bcd1c78eea25076e31e853bba8cd75d9b411f9066d0d4` | 190,672 bytes, `0c56742265f014e7786f6b33dc251955e67acd0e5a38fd854e94d48336b5ebcf` |
| The paths alone | this branch's scripts and sources, its pin file set to the commit below | A clone at `74358da` with one commit on it that moved the three folders into `src/basic` and changed nothing else (`9db7f59`) | 190,572 bytes, `1f269caf469bcaee37e9284fe458bbbfc2a191877b504f8a592070b51f6d9e44` | 190,672 bytes, `015fd19cc1bb73650d38fcb092965e0e54516e06db9e2850587c8ef9007b61a5` |
| After | this branch | `427c03e` | 191,628 bytes, `0bba356d89e8c3c52a6b2decad0e663421f8a12479cbc98d7033498861dd7772` | 191,728 bytes, `668b34a1770488fac144f10a33fc3b5e9c682817d317705f4467737a9ebd199b` |

**The paths alone against before.** Every output file of the build is the same bytes in both (`sha256sum` over `out`): `RDCUDOS.SYS` (`46089e17...`), `RDCUCD.SYS`, `RDCUMOUS.DRV`, `RDCUWHL.EXE`, `RDCUINS.EXE`, `RDCUUNI.EXE`, `RDCUINFO.EXE`, `core.commit.built`; the two `RDCUCORE.BIN` differ in 20 bytes each, at the same offsets (the image's record of the class commit, 189,932 to 189,951 in the release build), and `build.log` and the test programs name the checkout. Every line of the build's results (each model test's checks, the arithmetic helpers, the import check's self-test, `insttest` 310 checks and `tooltest` 213 checks) is the same in both, 0 failures.

**After.** The same results, 0 failures. `RDCUCORE.BIN` grew by 1,056 bytes: `src/basic/hid` and `src/basic/cdrom` are those of `74358da` byte for byte, and the storage core is the one after its change S6, which is the difference between `74358da` and `427c03e`. `RDCUDOS.SYS` and every other output are the same bytes as before.

The checks beside the build, on this branch: the text check and the settings check (in the build); `python scripts/arrival/dosranges.py check` 0 failures (17 files, 507 ranges, 585 edits), with `--map scripts/arrival/tree-ranges.json` 0 failures, `--self-test` 0 failures; `python scripts/arrival/arrival.py check`: 73 files, 0 differences, the exact comparison 0 differences.

The Linux build (`scripts/build.sh`, `scripts/build-linux.py`) had its paths changed in step and was not run.

## The guest readings of the changed image

QEMU 11.1.0, TCG, `-machine pc,usb=off -cpu pentium -m 32`, MS-DOS 6.22 and FreeDOS 1.4 on the base images of `docs/testing/winusb-1.2-baseline.md`, the XMS driver alone (`--mem raw`), `DEVICE=`; `tests/dos-host/hostrun.py`, each run on a qcow2 overlay over its base, the overlays deleted after the reading was written down. On `pci-ohci` the test build (`RdcUsbOhciOutPackets` 32, as `docs/testing/dos-host-core-48c434c.md` has it) for `--part 5`.

| Reading | System | `piix3-usb-uhci` | `pci-ohci` | `usb-ehci` | `qemu-xhci` |
|---|---|---|---|---|---|
| `--part 4 --bios-disk` | MS-DOS 6.22 | 32 of 32 | 32 of 32 | 29 of 29 | 40 of 40 |
| the same | FreeDOS 1.4 | 32 of 32 | 32 of 32 | 29 of 29 | 40 of 40 |
| `--part 5` | MS-DOS 6.22 | 52 of 52 | 52 of 52 | 52 of 52 | 52 of 52 |
| the same | FreeDOS 1.4 | 52 of 52 | 52 of 52 | 52 of 52 | 52 of 52 |

The counts are those of `docs/testing/dos-host-core-48c434c.md` for the image before. `--part 5` on `pci-ohci` with the release build was also run once on each system and failed its large-write checks (21 of 30), which is the failure that record gives as the reason for the test build there; it is not a result of this change.

## What was not read

`--part 5 --scenario unplug`, `--part 6`, the disk caches (`cacherun.py`), the CD device, the Windows 3.x and 95 hosts, and ICH9's EHCI with its companions: the image gained two things from the storage core: its change S6, whose mass-storage path the reading above covers on every controller and both systems, and the internal request 4, a snapshot of the slots (rdc-usb-class-drivers `339b0ac`; question 297), which this host never asks: no file of `src/dos` or `src/common` sets `SCSI_REQ`'s `Internal`, so the request is built in and not reached. The rest was not repeated. No machine.
