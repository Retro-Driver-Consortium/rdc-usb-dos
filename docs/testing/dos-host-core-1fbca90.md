# rdc-usb-core's base types, OHCI cancel and EHCI qTDs, read in QEMU

Design record 0002, section 4.23: `src/dos/core.commit` on rdc-usb-core's `1fbca90` (its records 0026 to 0030: `rdcutypes.h` included by the interim seam, `rdcustream.h`, RDCUQUAL, the OHCI cancel of record 0029, `QhAlloc`'s partial failure, the xHCI candidate's direct calls), `src/dos/class.commit` on rdc-usb-class-drivers' `172b494` as before. No line of the host changed. **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/corepin5` at `7069b89` (on `dev` at `fc18b09`), by `scripts\build.ps1 -Target src`, no warning, no unresolved name at the link: `RDCUDOS.SYS` 29,440 bytes, `05ae16959e024b6111498f8281ec185c567a8d9faa3b0ab299f296920c7be9f1`, byte for byte as at the pin before; `RDCUCORE.BIN` 159,424 bytes, `13e0d38dbcff6c88cc0e616bbfa4dcb2bf406bb183f10f2af5d7c0f45a2413db`; the test build's `RDCUCORE.BIN` 159,476 bytes, `f4e467a562081adefe5d0a685c1addbb7fd661eda0e72bb0cdd4c5ce99b4c295`; the contract's version `00000003` at `+44` of both images; no C runtime module in either image's map; `RDCUMOUS.DRV` 2,534 bytes, `RDCUWHL.EXE` 7,618, `RDCUINS.EXE` 60,934 and `RDCUUNI.EXE` 56,416, as before |
| The build before, the measure | `dev` at `fc18b09` on rdc-usb-core's `18a3075`, built the same way: `RDCUDOS.SYS` the same bytes; `RDCUCORE.BIN` 159,264 bytes, `110e96b63eee42cea85cde4e8bbdfb7716f41e48dc1390ac4f4cb637bb648daa`; the test build's 159,300, `af2d270619499567965209e4e5b5909d6d2765e85bdd22bc43d403cad6d60954` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `1fbca9085b74d03bff78d8cff3590734262b19fe` (and `18a307584e86feb108110165d55b63cde943c61d` for the measure) and `172b494a0560e408447dfb80b38b1a24ec9e41f6`, worktrees at those commits, compiled unmodified |
| The checks | `pitmodel` 900,819 checks, `irqmodel` 167, `keymodel` 146, the arithmetic helpers' `ar32` 102,236 and `ar16` 9,136, the installer's `insttest` 212, each 0 failures; `python scripts/arrival/dosranges.py check` 0 failures (420 ranges, 385 edits) and its self-test 0 failures; `python scripts/arrival/arrival.py check`: 73 files, 0 differences, the exact comparison 0 differences; the import check's self-tests 0 cases not as expected, the import check of `out\win` (2 binaries) 0 failures |
| The test scripts | `tests/dos-host/hostrun.py --part 4`, `--part 5` and `--part 7`, each on a qcow2 overlay over the base image, deleted with the sticks when the reading was written down |

The Linux build was not run for this change.

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), TCG, `-machine pc,usb=off -cpu pentium -m 32`, up to seven runs at a time. MS-DOS 6.22 with HIMEM alone (`--mem raw`), `DEVICE=`, the base image of `docs/testing/winusb-1.2-baseline.md`.

## A keyboard, a hub with a mouse, and a stick

`hostrun.py --part 4 --bios-disk`: a `usb-kbd` on root port 1, a `usb-hub` on root port 2 with a `usb-mouse` on its port 1 and a `usb-storage` stick on its port 2, the stick with a FAT partition holding a file, which SeaBIOS numbers and DOS gives D:. On `usb-ehci` alone (`--part 4`, no `--bios-disk`), which QEMU gives no full-speed port, the hub is left out and the keyboard, the mouse and a blank stick are on root ports 1 to 3 at high speed.

| What | `piix3-usb-uhci` | `pci-ohci` | `usb-ehci` |
|---|---|---|---|
| Enumeration | Keyboard at 1, hub at 2, mouse at 2.1 (`mouse, 5 buttons, wheel`), stick at 2.2 | The same, on OHCI's 3 ports | Keyboard at 1, mouse at 2, stick at 3 (`mass storage, subclass 06 protocol 50`) |
| The stick after the take-over | `DIR D:`: the volume `RDCUSTIC` and its file `RDCUSTCK.TXT`, 46 bytes | The same | Not asked (blank stick) |
| DOS | `DIR`, a copy of `RDCUCORE.BIN` compared by `FC /B` (no differences), `MEM` | The same | The same |
| Unplugged and plugged | The mouse behind the hub and the keyboard at its root port, each seen gone and enumerated again; `DIR` after it | The same | The mouse and the keyboard at their root ports, the same |
| The warm restart | Found again, every device enumerated again, `DIR` and `MEM` | The same | The same |
| The heap at the boot wait | 106,928 of 262,144 bytes, DMA pages 41 of 192 | 92,816, DMA pages 24 | 103,376, DMA pages 27 |
| Waits | No breach, the work stack's bottom intact | The same | The same |
| Checks | 32 of 32 | 32 of 32 | 28 of 28 |

## The mouse, with the keyboard typing

`hostrun.py --part 7 --hc uhci`: a `usb-kbd` on the first port and a `usb-mouse` on the second, every command typed on the USB keyboard, the driver's own INT 33h provider read by `MREAD.COM` (`tests/dos-host/m33read.asm`).

| What | As read |
|---|---|
| The reset | `AX=FFFF BX=0002`; position 320, 100 |
| Motion right and down, then left and up | 360, 124 (`MX` 40, `MY` 24), then 320, 100 (-40, -24), as at the pins before |
| The buttons | Left held 1, right held 2, let go 0; a click between two calls one press and one release |
| The wheel | One notch: three Up key strokes in QEMU's trace of the keyboard controller |
| Unplugged and plugged | Motion right and down seen after the plug (40, 24) |
| The provider | The shell's mouse flags `1000`; no byte to the auxiliary port in the trace |
| The image's figures | Key events 202 down and 202 up, every typed key logged; pointer events 31 |
| Checks | 42 of 42 |

## The sticks

`hostrun.py --part 5` (scenario `main`): a stick at boot that SeaBIOS numbers and DOS gives D:, a stick plugged in after loading (E:), files of 1 KB, 64 KB and 8 MB copied to and from both and compared by `FC /B`, `CHKDSK`, a warm restart with both in. On `pci-ohci` the test build (`RdcUsbOhciOutPackets` 32, which QEMU's OHCI needs for large writes).

| What | `pci-ohci`, the test build | `usb-ehci` |
|---|---|---|
| The copies compared in the guest | Every one the same | Every one the same |
| The copies compared on the host | 12 of 12 the same (the sticks' and C:'s files read back from the images) | 12 of 12 |
| The 8 MB file, read and written | Boot stick 2.1 s and 7.9 s; plugged stick 2.1 s and 8.5 s | 2.4 s and 2.7 s; 2.7 s and 3.0 s |
| The image's figures | INT 13h transfers 135, errors 0; the heap 96,240 bytes, DMA pages 39 | INT 13h transfers 135, errors 0; the heap 106,016, DMA pages 44 |
| Checks | 52 of 52 | 52 of 52 |

## A stick unplugged during a read and a write, on OHCI

`hostrun.py --part 5 --scenario unplug --hc ohci`, the test build: a stick plugged in after loading, unplugged a set time after a copy from it is typed and again after a copy to it, DOS's critical error answered F, plugged in again, `DIR` and a 64 KB file read and compared. The drops of record 0029's changed `EdTakeBack` are reached here: the stick's transfers fail when it is unplugged (`SRB status 04` in the log), and the ED's queue is taken back after each. The build before was read the same way at the same delays.

| `--unplug-after` | This pin | The build before |
|---|---|---|
| 2.5 s (the default) | 21 of 22: the copy from the stick had ended before the unplug, so no critical error came at the read; the write's 2, the plug's 2 | 21 of 22, the same: the read ended first, the write's 2, the plug's 2 |
| 0.6 s | 22 of 22: the read's critical error 1, the write's 2; after the plug `DIR` and the 64 KB file the same | 22 of 22, the same counts |
| 0.3 s | 22 of 22: the read's 1, the write's 2, the plug's 1 | Not read |

At 0.6 s both builds' figures at the end are the same: the heap 89,728 of 262,144 bytes (peak 89,728), DMA pages 20 of 192, 32 handed back in 2 calls and 2 reused, disks registered 3 and unregistered 2, SCSI errors 6. So the DMA pages the unplugs left were given back as before, with the take-back walking the queue. The same check at 2.5 s on `usb-ehci` failed the same way before (`docs/testing/dos-host-input-defects.md`): QEMU reads the stick faster than the delay.

## What was not read

The defect record 0029 fixes: a transfer cancelled part-way through a TD of several packets on a device still attached, and the next transfer's toggle after it. No reading here was arranged to cancel a transfer part-way on a device still attached (the storage core cancels in its reset recovery after a failed command and in the drain of its queue, and QEMU's stick fails no command while attached); rdc-usb-core reads it by its register model (its `tests/host/test_sched_ohci.c`, case `Cancel`). `QhAlloc`'s partial failure, which needs an exhausted DMA pool: read the same way there (`test_sched_ehci.c`). xHCI, ICH9's EHCI with companions, FreeDOS 1.4, APM, the Windows hand-over and the Windows 3.x mouse driver, not read for this change: the interim xHCI core, the UHCI core and `src/common` are the same as at the pin before. No machine.
