# Both pins moved again: rdc-usb-core `8184ce3` and rdc-usb-class-drivers `a049a7f`, read in QEMU

Design record 0002, section 4.40 (roadmap questions 520 and 521, decided under the maintainers' standing instruction, review pending): rdc-usb-core's record 0056 (steps 1 to 3: each controller its own done list, DMA pool and hubs, behind the cores' own names for their host), record 0055 (a control data stage in pieces) and contract 0.7, and rdc-usb-class-drivers' HID instances (its record 0016, step 7a). **The guest readings are emulator readings, in QEMU, each configuration read once (single).** No machine was read.

## What was built

Open Watcom 2 and NASM, `scripts\build.ps1 -Target src`, each sibling repository a clone at the commit named, compiled unmodified; the link with no library and no unresolved name. The one change to the build is the option `-wcd303` on the compiles of the core image (design record 0002, section 4.40, question 521): without it the build stops at three warnings of rdc-usb-core (`Parameter 'Hc' has been defined, but not referenced`, `dmapool.c` lines 95 and 144 and `usbenum.c` line 46), which `-we` makes errors. Every unit this host builds from the two checkouts was compiled once more without the option and alone: those three were the only warnings.

| Build | This repository | rdc-usb-core, rdc-usb-class-drivers | `RDCUCORE.BIN` | Test build's `RDCUCORE.BIN` | `RDCUDOS.SYS` |
|---|---|---|---|---|---|
| Before | `dev` at `97d22ef` | `96f64d3fe05ebcd14e28a1d77524efbb0cb77072`, `7aa690d10280caf6faa0d4a047a6e8c4454550ea` | 216,624 bytes, `5f48c170c4ff64a2926e5aa2dce05fbc5813f21b2028fec3cee593f3f93e9feb` | 217,184 bytes, `2e22774068f543b790e2fc64e79cb908f9022271d7726d56a2717226fa6c22e5` | 31,248 bytes, `a3b5b3f21f86ff3d6519d39ea39f5d79f57fcccb17c7557873b58a5979a7e347` |
| After | Branch `wt/pin7`, `dev` at `97d22ef` merged | `8184ce3cbd86155376f3ee9840fff9437e3350d0`, `a049a7f3b3d92fc0c969ee62ad112ef460218515` | 218,992 bytes, `26188e84ba1731937c7ab183b948a37fe6e633cb7eaa9e512d5d95f2e51f5838` | 219,552 bytes, `957d0bb33142bff25375ccde20825449f61a2db89ea105835e80cd5ba1545f3d` | 31,248 bytes, `48aeda6e41d78d427023dac120af76503b1fb2812e1149b7ecb0f729e9eb328a` |

`RDCUCORE.BIN` is 2,368 bytes longer (the test build's the same), `RDCUDOS.SYS` the same length with the contract's version, 6 to 7, in its check at loading. Every other output listed in the build's summary has the same size and SHA-256 in both builds (`RDCUCD.SYS` 966, `RDCUMOUS.DRV` 2,598, `RDCUWHL.EXE` 7,690, `RDCUINS.EXE` 72,430, `RDCUUNI.EXE` 68,384, `RDCUINFO.EXE` 49,574 bytes) but the test program `TOOLTEST.EXE` (148,976 bytes before, 148,968 after): the build folder's path is in its strings (read in both files), and the two folders' names differ in length; the rest of the file was not compared.

**The checks, the after build:** `pitmodel` 900,819, `rtcmodel` 1,480,645, `irqmodel` 252, `keymodel` 146, `kqmodel` 35, `poolmodel` 1,415,194 (514 sizes), `apimodel` 202, `cdmodel` 124, `blkmodel` 875, `ejmodel` 56, `loadmodel` 250, `bmmodel` 134, `rwmodel` 114, `ar32` 102,236, `ar16` 9,136, `shellvec` 19,808, `insttest` 405, `tooltest` 213 checks, each 0 failures; the altered copies each failing as they must; `check-api` 215 names, 0 differences; the text, settings, interface and import checks. Beside the build: `dosranges.py check` with both maps, 0 failures, and `arrival.py check`, 0 differences. The before build passed the same checks with the same counts. The Linux build was run by neither (no script was run on Linux; `scripts/build.sh` carries the same option as `scripts/build.ps1`, not run).

## Memory

Read by `poolrun.py`, after the boot wait, with one controller of each type, a keyboard and a mouse, on MS-DOS 6.22 and FreeDOS 1.4 (the same figures on both), each build once; the before build on `pci-ohci` with its test image, as the after.

| | `piix3-usb-uhci` | `pci-ohci` | `usb-ehci` | `qemu-xhci` |
|---|---|---|---|---|
| Heap in use before, bytes of 393,216 | 99,184 | 91,088 | 100,336 | 100,400 |
| Heap in use after | 103,696 | 95,600 | 104,848 | 104,912 |
| DMA pages in use of 288, before and after | 13, 14 | 4, 5 | 8, 8 | 13, 13 |
| Work stack used of 16,384, before and after | 4,376, 4,396 | 4,376, 4,396 | 4,376, 4,396 | 4,376, 4,396 |

The heap is 4,512 bytes more in each of the four configurations measured (one controller, a keyboard and a mouse). The source names what is bigger (read, not measured apart): `dmapool.c`'s pool of a controller is allocated with `OsAlloc` at its first block (512 page entries of 8 bytes and the free lists, about 4,136 bytes by the structure's declaration, counted by hand), and `USB_HC`, `USB_XFER` (which each HID instance holds) and the HID core's instance have members appended. How the 4,512 divides among them was not measured, and whether it grows with a second controller or a second device was not read.

## The guest readings

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, the XMS driver alone, the base images of `docs/testing/winusb-1.2-baseline.md`, each run on a qcow2 overlay, the overlays and the sticks deleted. On `pci-ohci` the test build (`RdcUsbOhciOutPackets` 32). Several runs at once, each started with the host's processor load under 75 percent.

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

The figures are those of both systems where one cell holds them, each run once. The counts of the image before are those of `dos-host-pins-96f64d3.md` (the same readings, with the same counts); the build before was read here only for the memory table. A run was not counted as passed on its exit code alone: the counts above are the checks the scripts print, read from each run's output.

**The unplug.** The one check not passed on OHCI and xHCI, on both systems, is the read's critical error: the 8 MB copy had ended before the unplug, as `dos-host-pins-96f64d3.md` found with this check on the same two controllers. Read again with a shorter delay: `pci-ohci` at 0.6 s, 22 of 22 on both systems; `qemu-xhci` at 0.3 s, 22 of 22 on FreeDOS 1.4 and 21 of 22 on MS-DOS 6.22, the same check (the copy there ended first again, as the record before has it). The image before, read at 0.3 s on xHCI by the record before, is not read here.

## A device's own failed flush at either unit (issue 0011)

`flushrun.py`: a `usb-bot` with two `scsi-hd`, a file on each; the removal's step held by the test image's hook while QEMU's blkdebug is put over one unit's image, whose next flush then fails with EIO. Images of the test build with `RDCU_TEST_SYNCFAIL` 0F02h, 0F03h and 0F04h, each made from this tree's `rdcuos.c` compiled with the define and linked as the test image is (219,552 bytes each); on every system and controller each ran once, 0 failures (24 runs).

| The flush failed | Image | What the script holds for the answer (its description) |
|---|---|---|
| Unit 0, second pass (step 3) | `87aafeb9e5e2467264eb53a8e8e7462b2362773a757e32556bc02a73db28f629` | `/E` exit 3 with the tool's two lines and nothing marked; both letters in use |
| Unit 1, first pass (step 2) | `5302543a1511fe346c96a70e822d434981ca6d2f60da3bf5e4e315f306c9bb41` | the same |
| Unit 1, second pass (step 4), issue 0011's case | `a9f65cdeee7a33bb36c2eeadf689f544797cc84ff9409dd767a296d6cf3ef949` | the same, the first unit's letter empty and the second's in use |

Beyond the script's own exit and its "0 failures" line, the guest's screens and the core's log lines were not kept by these runs, so no sense code is quoted here: the earlier record's table of them was not repeated.

**The contract's check.** The image before (`RDCUCORE.BIN` of the before build) under this build's `RDCUDOS.SYS` was refused at loading: `RDCUCORE.BIN is built for core contract 0.6; this RDCUDOS.SYS needs 0.7`, DOS going on (`hostrun.py --part 1`, MS-DOS 6.22, once; the script's own checks "self-test passed" and "XMS view" failed, as they must with no image).

## On the tree merged with a later `dev`

Everything above was built and read on this repository's `dev` at `97d22ef` with the change made. The branch was then merged with `dev` at `d4150e6` (the generic IOCTL's query answering category 48h in `src/common/rdcublk.c`, the lists check in the build, a build script's loop variable) and built again, with the same pins: `RDCUCORE.BIN` 218,992 bytes, `3621dc23c0efdbaf9168fc9e80321e50756ec5dc185123156d47b2eb0e61220b`; the test build's 219,536 bytes, `11cc813b422394e44f688b46e4fb1d1bc20e73e1128b5cda25ce3690b6cb745c`; `RDCUDOS.SYS` the same 31,248 bytes and hash as above; every other output the same size and hash as in the build above. Every check had the same count and 0 failures but `blkmodel`, 887 checks (875 before the merge). The lists check passed (21 ticked tasks).

Read again on that tree, once each, MS-DOS 6.22 and FreeDOS 1.4: `toolrun.py --mode main` on UHCI, 0 failures; `hostrun.py --part 4 --bios-disk` on UHCI, 32 of 32; `--part 5 --fc8m` on xHCI, 56 of 56; and `flushrun.py --unit 1 --step 4` (issue 0011's case) on UHCI with an image of the merged tree's test build made with `RDCU_TEST_SYNCFAIL` 0F04h (219,552 bytes, `a54932b69fb18d45ec555982990ff767f5b2d71d0cda4a736d3370ff51995af7`), 0 failures. The rest of the table above was not repeated on it: its guest readings are of the binaries before the merge.

## What was not read

A CBI device and its recovery (QEMU has none); a touch screen, pen or touchpad; two keyboards at once (the instances' typematic repeat, which the glue merges on this host: `--part 6` reads one keyboard); a seventh touchpad; a controller removed with completions still on its list (no call of this host does it); a control data stage in several pieces; `OsInterruptSync`; ICH9's EHCI with its companions, `nec-usb-xhci`, VCPI and loaded high; the disk caches; Windows 3.1 on FreeDOS; the measure of the old image with `RDCU_TEST_SYNCFAIL` 0F04h (it is in `dos-host-pins-96f64d3.md`). The Linux build. No machine.
