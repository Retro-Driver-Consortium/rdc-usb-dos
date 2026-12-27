# Both pins moved: rdc-usb-core `96f64d3` and rdc-usb-class-drivers `7aa690d`, read in QEMU

Design record 0002, section 4.36 (roadmap questions 480 to 482, decided under the maintainers' standing instruction, review pending): the core's interrupt switch with the host's `OsInterruptSync`, the contract 0.6, the class core's failed flush rule, the CBI transport's recovery and the HID core's touch screens and pens. **The guest readings are emulator readings, in QEMU, each configuration read once (single).** No machine was read.

## What was built

Open Watcom 2 and NASM, `scripts\build.ps1 -Target src`, each sibling repository a clone at the commit named, compiled unmodified; no compiler warning and no unresolved name at the link.

| Build | This repository | rdc-usb-core, rdc-usb-class-drivers | `RDCUCORE.BIN` | Test build's `RDCUCORE.BIN` |
|---|---|---|---|---|
| Before | `dev` at `64f96f6` | `86e0fd7e8b15f0a006f8fc1913b2141853daa9ff`, `427c03e71f57afc5d51a094e2e22e9dd9fffec97` | 205,784 bytes, `1a181ac940536d1a5622a361875ab4427d7c58e61df4a92ed36201da12b2beee` | 206,324 bytes, `47caa0556e506a6c6510533c7535396ae0eb20d2d5254d04421bbe9a4d1d05dd` |
| After | Branch `wt/pins` at `f39195b` | `96f64d3fe05ebcd14e28a1d77524efbb0cb77072`, `7aa690d10280caf6faa0d4a047a6e8c4454550ea` | 212,592 bytes, `b39aae402a91b36fcb3b87af146f82fa77bdaf95aa4ba870d4fd82e7a8e40a79` | 213,148 bytes, `4a3f516b9b8a1467bf1002875e065bb377ad444a634e1f4474aa8209118c2eb5` |

`RDCUDOS.SYS`, the resident 16-bit driver, stays at 30,832 bytes (`a45f6e2eb61e04cd191957c68a21c4b9af85cfad12e8480403ba322fd91995d8` before, `5de58c6852ccdc2fe452877e02182d187376c3a94f4905b5a19604ebbec8b984` after: the contract's version, 5 to 6). Every other output listed for both builds is the same bytes before and after: `RDCUCD.SYS` 966, `RDCUMOUS.DRV` 2,598, `RDCUWHL.EXE` 7,690, `RDCUINS.EXE` 66,624, `RDCUUNI.EXE` 60,524 and `RDCUINFO.EXE` 49,500 bytes.

**The checks, both builds:** `pitmodel` 900,819, `rtcmodel` 1,480,645, `irqmodel` 252, `keymodel` 146, `poolmodel` 1,415,194 (514 sizes), `apimodel` 202, `cdmodel` 124, `blkmodel` 56, `ejmodel` 56 and `bmmodel` 41 checks, `ar32` 102,236, `ar16` 9,136, `insttest` 310, `tooltest` 213, each 0 failures; 18 altered copies failing as they must; the text, settings, interface and import checks. Beside the build: `dosranges.py check` with both maps and `arrival.py check`, 0 failures. The Linux build was not run: no script changed.

**The memory after the boot wait of `--part 4`,** MS-DOS 6.22 (FreeDOS 1.4 the same after): the heap, in use, grows by about 2,870 bytes with one keyboard and one mouse, mostly their event queues and second layouts; the DMA pages are the same.

| | `piix3-usb-uhci` | `pci-ohci` | `usb-ehci` | `qemu-xhci` |
|---|---|---|---|---|
| Heap before, bytes of 393,216 | 108,832 | 94,720 | 105,296 | 151,152 |
| Heap after | 111,696 | 97,600 | 108,160 | 154,016 |
| DMA pages of 288, before and after | 41 | 24 | 27 | 70 |
| Work stack used of 16,384, before and after | 4,384, 4,408 | 4,384, 4,408 | 4,352, 4,376 | 4,384, 4,408 |

Before was read with the release image on every controller; after, with the test image on `pci-ohci`.

## The guest readings

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, the XMS driver alone, the base images of `docs/testing/winusb-1.2-baseline.md`, each run on a qcow2 overlay, the overlays and the sticks deleted. On `pci-ohci` the test build (`RdcUsbOhciOutPackets` 32).

| Reading | System | `piix3-usb-uhci` | `pci-ohci` | `usb-ehci` | `qemu-xhci` |
|---|---|---|---|---|---|
| `toolrun.py --mode main`: the DOS tool's views, a stick copied to, stopped by `/E` and taken out, its file compared | MS-DOS 6.22, FreeDOS 1.4 | 0 failures | 0 failures | 0 failures | 0 failures |
| `flushrun.py`, the three cases below | MS-DOS 6.22, FreeDOS 1.4 | 0 failures | 0 failures | 0 failures | 0 failures |
| `hostrun.py --part 4 --bios-disk`: hot plug at a root port and behind a hub, a stick the BIOS numbered, a warm restart | MS-DOS 6.22, FreeDOS 1.4 | 32 of 32 | 32 of 32 | 29 of 29 | 40 of 40 |
| `--part 5 --fc8m`: sticks copied to and from, compared in the guest and on the host | MS-DOS 6.22, FreeDOS 1.4 | 56 of 56 | 56 of 56 | 56 of 56 | 56 of 56 |
| `--part 5 --scenario unplug`: 2.5 s (0.8 s on EHCI and xHCI) from the copy to the unplug | MS-DOS 6.22, FreeDOS 1.4 | 22 of 22 | 21 of 22 (below) | 22 of 22 | 21 of 22 (below) |
| `--part 6`: the USB keyboard | MS-DOS 6.22, FreeDOS 1.4 | 36 of 36 | 36 of 36 | 36 of 36 | 36 of 36 |
| `apmrun.py --fake`: suspend, standby, a resume event, the hand-back and the fresh start | MS-DOS 6.22 | 92 of 92 | 92 of 92 | 92 of 92 | 92 of 92 |
| the same | FreeDOS 1.4 | 103 of 103 | 103 of 103 | 103 of 103 | 103 of 103 |
| `readrun.py --scenario handover`: Windows 3.1 in 386 enhanced mode started and left | MS-DOS 6.22 | 22 of 22 | 22 of 22 | 22 of 22 | 22 of 22 |

The figures are those of the cell's system or of both, each run once. The hand-back's answers are those of `dos-host-bios-hand-back.md`: nothing owed (UHCI, OHCI), no capability (xHCI), relinquished (EHCI), in 0 or 1 ms. No run breached a wait or wrote the work stack's bottom.

**The unplug.** The one check not passed on OHCI and xHCI, on both systems, is the read's critical error: the 8 MB copy had ended before the unplug, as `dos-host-core-48c434c.md` found on xHCI. Read again with a shorter delay: `pci-ohci` at 0.6 s, 22 of 22 on both systems; `qemu-xhci` at 0.3 s, 22 of 22 on FreeDOS 1.4 and 21 of 22 on MS-DOS 6.22, the copy there ended first again (`1 file(s) copied`), and the build before at 0.3 s, the measure, 21 of 22, the same check.

## A device's own failed flush at either unit (issue 0011)

`flushrun.py`: a `usb-bot` with two `scsi-hd`, a file on each; the removal's step held by the test image's hook while QEMU's blkdebug is put over one unit's image, whose next flush then fails with EIO. Images of the test build with `RDCU_TEST_SYNCFAIL` 0F02h, 0F03h and 0F04h, 213,148 bytes each.

| The flush failed | Image | The core's log | The answer, on each system and controller (8 runs, 0 failures) |
|---|---|---|---|
| Unit 0, second pass (step 3) | `93ae0bae4690b7b224adbc06affaf4bf4ea0b2aab427c0c67e6415f1da690f3d` | `SYNCHRONIZE CACHE failed, sense b/6` | `/E` exit 3, "Flush failed ...", "Do not remove it ..."; no unit stopped, both letters in use |
| Unit 1, first pass (step 2) | `ba9d105d2f001fa2b5d39f140cc0d59492bf8b9b3a5066eb92a3f0e37d6da74f` | `SYNCHRONIZE CACHE failed, sense 5/2500` | The same; nothing stopped |
| Unit 1, second pass (step 4), issue 0011's case | `48ce7e16317df29ad95182937d12d1a9e12bbe40499175dcf97e57850f788e1d` | `SYNCHRONIZE CACHE failed, sense 5/2500` | The same two lines and exit 3; the first unit stopped and its letter empty, the second's in use |

In each, nothing was marked safe in `/T`, the failing unit's file was read back the same and another written; with blkdebug taken off a second `/E` answered "can be removed safely", both letters empty, the device taken out and the files on both images the same on the host.

**The measure:** the image before with `RDCU_TEST_SYNCFAIL` 0F04h (206,340 bytes, `93b6a0a008809c53f9f4b0ba4c17cbe93cc0b352e23d85a606ded320f875468a`), unit 1, second pass, MS-DOS 6.22, UHCI (`--expect-safe`): "slot 2: removed safely", exit 0, "can be removed safely": the defect, as the issue has it.

**The contract's check.** The image before under the new `RDCUDOS.SYS` was refused at loading: `RDCUCORE.BIN is built for core contract 0.5; this RDCUDOS.SYS needs 0.6`, DOS going on.

## On the tree merged with `dev`

`dev` at `daee0fa` (the DOS tool's second part and the file systems named) merged in, built with the same pins, every check 0 failures: `RDCUCORE.BIN` 214,160 bytes, `e72a63f2cac65582b3380aa8af05e3aff71c2ac1e17e49d2e114e3c90dcf86bf`; the test build's 214,716, `789c3d87fa05163d9f1fc21d9c78f389cd8628690c6d605329ab3eccc8f8827d`; `RDCUDOS.SYS` 30,944, `3aa5617a467d1cb36af015f461b3061876179600b8a6769f28c29b985ebcf96a`. Read on MS-DOS 6.22 and FreeDOS 1.4, once each: `toolrun.py --mode main` on UHCI, 0 failures; `hostrun.py --part 5 --fc8m` on xHCI, 56 of 56. On MS-DOS 6.22, UHCI: `flushrun.py --unit 1 --step 4` with the merged test image, 0 failures. The rest of the table above was not repeated on it.

## What was not read

A CBI device and its recovery (QEMU has none); a touch screen, pen or touchpad; a device gone during a flush's sense; `OsInterruptSync` (no core calls it on a host whose controllers are never live); ICH9's EHCI with its companions, `nec-usb-xhci`, VCPI and loaded high; the disk caches; Windows 3.1 on FreeDOS. No machine.
