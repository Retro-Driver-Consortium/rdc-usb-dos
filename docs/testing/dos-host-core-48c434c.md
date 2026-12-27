# rdc-usb-core's controller entries, removed controllers kept and the stop's drain, read in QEMU

Design record 0002, section 4.30 (roadmap question 296, decided under the maintainers' standing instruction, review pending): `src/dos/core.commit` on rdc-usb-core's `48c434c` (its records 0036, 0038, 0040, 0041 and 0044; contract 0.4), `src/dos/class.commit` on rdc-usb-class-drivers' `74358da` as before, and `rdcukept.c` left out of both builds. No line of the host's source changed. **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/corepin6` at `10e416c` (on `dev` at `3e2e631`), by `scripts\build.ps1 -Target src`, no compiler warning, no unresolved name at the link: `RDCUDOS.SYS` 30,672 bytes, `46089e178179e77e8084627290fbff75a292337f30ced8976e9b227a47711671`, its bytes those of the build before but two, the contract's version in its check at loading; `RDCUCORE.BIN` 190,572 bytes, `6b527aad88b184fe225bcd1c78eea25076e31e853bba8cd75d9b411f9066d0d4`; the test build's `RDCUCORE.BIN` 190,672 bytes, `0c56742265f014e7786f6b33dc251955e67acd0e5a38fd854e94d48336b5ebcf`; the contract's version `00000004` at `+44` of both images; no C runtime module in either image's map; `RDCUCD.SYS` 966, `RDCUMOUS.DRV` 2,598, `RDCUWHL.EXE` 7,618, `RDCUINS.EXE` 66,624, `RDCUUNI.EXE` 60,524 and `RDCUINFO.EXE` 49,440 bytes, each the same bytes as before |
| The build before, the measure | `dev` at `3e2e631` on rdc-usb-core's `1fbca90`, built the same way: `RDCUDOS.SYS` 30,672 bytes, `d4ee2e6626b9a65f7e6612f9e51a70d671b25e7546a8c2b8c32174ebd4ab88f0`; `RDCUCORE.BIN` 188,256 bytes, `acab9d233aeca74984d8d8a7139c127e7a4baa506e8584a33254b4443a720a62`; the test build's 188,356, `eb1e92cd4985b8e7c7d9eaae6890f1333c0fc203ba21664669666f638e40e34e` |
| Without the change to the build | The pin moved alone, `rdcukept.c` compiled: `wcc386` stops on it (`rdcukept.h`: `RDCU_XFER`, `RDCU_HOST`, `RDCU_U32` and `RDCU_BOOL` not declared), its `#include "rdcuhost.h"` taking `src/dos/rdcuhost.h` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `48c434c357cb2637e116fb0787f859b837ecbf47` (and `1fbca9085b74d03bff78d8cff3590734262b19fe` for the measure) and `74358da0778dcae5aa3ddf4a4a07e0c441f3f0a3`, clones at those commits, compiled unmodified |
| The checks | The text check (423 files) and the settings check (18 switches and 6 settings), each with its self-test; `pitmodel` 900,819 checks, `rtcmodel` 1,480,645, `irqmodel` 252, `keymodel` 146, `poolmodel` 1,415,194 (514 sizes), `apimodel` 202, `cdmodel` 124, `blkmodel` 56, `ejmodel` 31, `ar32` 102,236, `ar16` 9,136, `insttest` 310, `tooltest` 213, each 0 failures and each the same count as the build before; `python scripts/arrival/dosranges.py check` 0 failures (17 files, 507 ranges, 585 edits), with `--map scripts/arrival/tree-ranges.json` 0 failures, its self-test 0 failures; `python scripts/arrival/arrival.py check`: 73 files, 0 differences, the exact comparison 0 differences; the import check's self-tests 0 cases not as expected, `RDCUMOUS.DRV` and `RDCUWHL.EXE` within their lists |
| The test scripts | `tests/dos-host/hostrun.py --part 4 --bios-disk`, `--part 5`, `--part 5 --scenario unplug --unplug-after 0.6` and `--part 6`; `tests/dos-host/cacherun.py` with `--cache none`, `smartdrv` and `lbacache`; each run on a qcow2 overlay over its base image, deleted with the sticks when the reading was written down |

The Linux build was not run for this change.

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), TCG, `-machine pc,usb=off -cpu pentium -m 32`, up to five runs at a time on a loaded host. MS-DOS 6.22 and FreeDOS 1.4, the base images of `docs/testing/winusb-1.2-baseline.md`, the XMS driver alone (`--mem raw`), `DEVICE=`. On `pci-ohci` the test build (`RdcUsbOhciOutPackets` 32, which QEMU's OHCI needs for large writes).

## The checks of each run

| Reading | System | `piix3-usb-uhci` | `pci-ohci` | `usb-ehci` | `qemu-xhci` |
|---|---|---|---|---|---|
| `--part 4 --bios-disk`: a keyboard, a hub with a mouse (on `usb-ehci` alone the devices on root ports), a stick SeaBIOS numbered; `DIR` of it after the take-over, a copy compared by `FC /B`, the mouse and keyboard unplugged and plugged again, the warm restart by Ctrl+Alt+Del with every device found again | MS-DOS 6.22 | 32 of 32 | 32 of 32 | 29 of 29 | 40 of 40 |
| the same | FreeDOS 1.4 | 32 of 32 | 32 of 32 | 29 of 29 | 40 of 40 |
| `--part 5`: a stick at boot (D:) and one plugged in after loading, files of 1 KB, 64 KB and 8 MB copied to and from both and compared in the guest and on the host, `CHKDSK`, a warm restart with both in | MS-DOS 6.22 | 52 of 52 | 52 of 52 | 52 of 52 | 52 of 52 |
| the same | FreeDOS 1.4 | 52 of 52 | 52 of 52 | 52 of 52 | 52 of 52 |
| `--part 5 --scenario unplug`, 0.6 s: a stick unplugged during a read and during a write, the critical error answered F, plugged again, `DIR` and a 64 KB file read and compared | MS-DOS 6.22 | 22 of 22 | 22 of 22 | 22 of 22 | 21 of 22 (below) |
| the same | FreeDOS 1.4 | 22 of 22 | 22 of 22 | 22 of 22 | 21 of 22 (below) |
| `--part 6`: the USB keyboard typed at (a line, `COPY CON`, `EDIT`, a held key's repeats, the lock keys' lights, Ctrl+Break, unplugged and plugged again), Ctrl+Alt+Del from it and a line typed after the restart | MS-DOS 6.22 | 36 of 36 | 36 of 36 | 36 of 36 | 36 of 36 |
| the same | FreeDOS 1.4 | 36 of 36 | 36 of 36 | 36 of 36 | 36 of 36 |

No run breached a wait or wrote the work stack's bottom. The heap and DMA pages at the boot wait of `--part 4` were the same on both systems: UHCI 108,816 bytes and 41 pages, OHCI 94,704 and 24, EHCI 105,264 and 27, xHCI 151,136 and 70.

The 8 MB file read and written, from the boot stick and from the plugged stick (`--part 5`, seconds):

| System | `piix3-usb-uhci` | `pci-ohci` | `usb-ehci` | `qemu-xhci` |
|---|---|---|---|---|
| MS-DOS 6.22 | 11.2, 11.5; 11.2, 11.5 | 2.4, 8.5; 2.1, 8.5 | 2.4, 2.7; 2.7, 2.7 | 1.8, 1.8; 1.8, 1.8 |
| FreeDOS 1.4 | 15.1, 15.7; 12.7, 13.0 | 5.7, 11.8; 3.6, 10.3 | 6.3, 6.7; 3.9, 4.5 | 3.0, 3.6; 3.3, 3.3 |

**The unplug on `qemu-xhci`.** The one check not passed on both systems is the read's critical error: the copy of the 8 MB file from the stick had ended (`1 file(s) copied` on MS-DOS 6.22, the copy's line and the prompt on FreeDOS 1.4) before the unplug at 0.6 s, so DOS read nothing more from the gone stick; QEMU's xHCI moves the file in under the delay (1.8 s for 8 MB as measured above, with DOS's buffers). On MS-DOS 6.22 the same at 0.2 s, 21 of 22, the copy ended first again; and the build before at 0.6 s, the measure, 21 of 22, the same check, the same cause. The write's unplug, its critical errors and the stick plugged again passed on both systems, as on the other controllers. This is the timing failure `docs/testing/dos-host-core-1fbca90.md` and `docs/testing/dos-host-input-defects.md` read on `usb-ehci` at 2.5 s, not a fault of the pin.

## Empty letters and the disk caches

`cacherun.py` (record 0002, sections 4.9 and 4.9.1): `CDSTEST.COM`, the second stick's letter flags `0000` before the plug, `4000` after it and `0000` after its removal through QMP, `DIR` of it, a 65,536-byte file copied and found with the same bytes on the host, and, on MS-DOS 6.22, `Invalid drive specification` after the removal.

| System | Cache | Result |
|---|---|---|
| MS-DOS 6.22 | none | 0 failures |
| MS-DOS 6.22 | `SMARTDRV.EXE` by `AUTOEXEC.BAT` | 0 failures |
| FreeDOS 1.4 | none | 0 failures |
| FreeDOS 1.4 | `LBACACHE.COM` by `FDAUTO.BAT` | 0 failures |

## What was not read

None of the core's new paths that QEMU cannot reach: a controller removed from the bus or reading all ones (record 0044), a stop that waits for callbacks on another processor (record 0041, question 203), a transfer a core retains (record 0036), and the controller entries, which this host does not call. An EHCI with its companions split by `/NOUHCI` or `/NOOHCI` (record 0040's mode, record 0002, section 4.27), which the scripts do not configure on QEMU's ICH9 functions. ICH9's EHCI with its companions, `nec-usb-xhci`, VCPI and loaded high, the APM stop, the Windows hand-over, the mouse with the INT 33h provider and the Windows 3.x mouse driver, not read for this change. No machine.
