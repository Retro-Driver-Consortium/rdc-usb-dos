# rdc-usb-core's EHCI suspend and resume, built and read in QEMU

Design record 0002, section 4.32 (roadmap questions 298 and 299, decided under the maintainers' standing instruction, review pending): `src/dos/core.commit` on rdc-usb-core's `c14f4fa` (its records 0042 and 0045 the only changes to the folders this host builds; contract 0.4 still), `src/dos/class.commit` on rdc-usb-class-drivers' `427c03e` as before. No line of the host's source or scripts changed. **The guest readings are emulator readings, in QEMU, each configuration read once (single).** No machine was read.

## What was built

Open Watcom 2 and NASM, `scripts\build.ps1 -Target src`, with rdc-usb-class-drivers at `427c03e71f57afc5d51a094e2e22e9dd9fffec97`, each checkout a clone at the commit named, compiled unmodified; no compiler warning and no unresolved name at the link in either build.

| Build | This repository | rdc-usb-core | `RDCUCORE.BIN` | Test build's `RDCUCORE.BIN` |
|---|---|---|---|---|
| Before | `dev` at `a22cbb2` | `48c434c357cb2637e116fb0787f859b837ecbf47` | 191,628 bytes, `0bba356d89e8c3c52a6b2decad0e663421f8a12479cbc98d7033498861dd7772` | 191,728 bytes, `668b34a1770488fac144f10a33fc3b5e9c682817d317705f4467737a9ebd199b` |
| After | this branch | `c14f4faaf78e38863a3d98da35ef04cd7e84c828` | 197,036 bytes, `9c662b0c0d16ea86150db7140d0010e770ef1e36e1a238ef0297607e4b405ab0` | 197,120 bytes, `2c9d8f4b7d1c22abad53bd055addac4845f85c5b3eda172d524c0ac69424c12f` |

**After against before.** `RDCUCORE.BIN` grew by 5,408 bytes, the test build's by 5,392. In the release build's link map `_TEXT` grew from `28e9e` to `2a08e` (4,592 bytes), `CONST` from `58b7` to `5bc7` (784) and `CONST2` from `43c` to `45c` (32); `_DATA` (`c8`) and `_BSS` (`17ba4`) are the same size. The map marks `UsbSuspendController` and `UsbResumeController` unreferenced, and lists `HubResumed`, all three new. Every other output of the build is the same bytes before and after: `RDCUDOS.SYS` 30,672 bytes, `46089e178179e77e8084627290fbff75a292337f30ced8976e9b227a47711671` (the contract's version unchanged, `00000004`), `RDCUCD.SYS` 966, `RDCUMOUS.DRV` 2,598, `RDCUWHL.EXE` 7,618, `RDCUINS.EXE` 66,624, `RDCUUNI.EXE` 60,524, `RDCUINFO.EXE` 49,440 and `TOOLTEST.EXE` 148,762 bytes.

**The checks, the same in both builds, line for line:** the text check (425 files, 28 self-test cases) and the settings check (18 switches and 6 settings, 145 self-test cases); `check-api` and its self-test; `pitmodel` 900,819 checks, `rtcmodel` 1,480,645, `irqmodel` 252, `keymodel` 146, `poolmodel` 1,415,194 (514 sizes), `apimodel` 202, `cdmodel` 124, `blkmodel` 56, `ejmodel` 31, `ar32` 102,236, `ar16` 9,136, `insttest` 310, `tooltest` 213, each 0 failures; the import check's self-tests as expected and `RDCUMOUS.DRV` and `RDCUWHL.EXE` within their lists. Beside the build, on this branch: `python scripts/arrival/dosranges.py check` 0 failures (17 files, 507 ranges, 585 edits), with `--map scripts/arrival/tree-ranges.json` 0 failures, `--self-test` 0 failures; `python scripts/arrival/arrival.py check`: 73 files, 0 differences, the exact comparison 0 differences.

The Linux build (`scripts/build.sh`, `scripts/build-linux.py`) was not run: no script changed.

## The guest readings of the changed image

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, up to four runs at a time on a loaded host. MS-DOS 6.22 and FreeDOS 1.4 on the base images of `docs/testing/winusb-1.2-baseline.md`, the XMS driver alone (`--mem raw`), `DEVICE=`; `tests/dos-host/hostrun.py`, each run on a qcow2 overlay over its base, the overlays and the sticks deleted after the reading was written down. On `pci-ohci` the test build (`RdcUsbOhciOutPackets` 32) for `--part 5`, the release build for `--part 4`.

| Reading | System | `piix3-usb-uhci` | `pci-ohci` | `usb-ehci` | `qemu-xhci` |
|---|---|---|---|---|---|
| `--part 4 --bios-disk`: a keyboard, a hub with a mouse (on `usb-ehci` alone the devices on root ports), a stick SeaBIOS numbered; `DIR` of it after the take-over, a copy compared by `FC /B`, the mouse and keyboard unplugged and plugged again, the warm restart by Ctrl+Alt+Del with every device found again | MS-DOS 6.22 | 32 of 32 | 32 of 32 | 29 of 29 | 40 of 40 |
| the same | FreeDOS 1.4 | 32 of 32 | 32 of 32 | 29 of 29 | 40 of 40 |
| `--part 5`: a stick at boot (D:) and one plugged in after loading, files of 1 KB, 64 KB and 8 MB copied to and from both and compared in the guest and on the host, `CHKDSK`, a warm restart with both in | MS-DOS 6.22 | 52 of 52 | 52 of 52 | 52 of 52 | 52 of 52 |
| the same | FreeDOS 1.4 | 52 of 52 | 52 of 52 | 52 of 52 | 52 of 52 |

No run breached a wait or wrote the work stack's bottom. The counts are those of `docs/testing/dos-host-core-48c434c.md` and `docs/testing/dos-host-class-layout.md` for the images before. The heap and DMA pages after the boot wait of `--part 4` were the same on both systems: UHCI 108,816 bytes and 41 pages, OHCI 94,704 and 24, EHCI 105,280 and 27, xHCI 151,136 and 70; the EHCI figure is 16 bytes above the image before's 105,264, the EHCI core's state per controller (`EHC`) grown by the suspend's marks, the kept SMBus revision, `RegUsers` and the suspend's time, and the others are those of the image before.

## What was not read

None of the core's new paths: this host calls neither `UsbSuspendController` nor `UsbResumeController` (question 298), so no controller is marked asleep and every guard of record 0042 on `Sleeping` and `EHC.Asleep` reads false; `EhciHandoff`'s answer to a read of all ones needs a removed PCI function, which QEMU does not model; `EhciRelease`'s refusal while `RegUsers` is raised needs a halt still in its loop, which this host never makes. `--part 5 --scenario unplug`, `--part 6`, the disk caches (`cacherun.py`), ICH9's EHCI with its companions, `nec-usb-xhci`, VCPI and loaded high, the APM stop, the Windows hand-over and the mouse paths were not repeated for this change. No machine.
