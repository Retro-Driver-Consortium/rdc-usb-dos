# rdc-usb-core's multiple transaction translators and `/MULTITT`, built and read in QEMU

Design record 0002, section 4.33 (roadmap questions 330 to 332, decided under the maintainers' standing instruction, review pending; question 333 the rule of `AGENTS.md` applied): `src/dos/core.commit` on rdc-usb-core's `0877504` (its record 0046 the only change to the folders this host builds; contract 0.4 still), `src/dos/class.commit` on rdc-usb-class-drivers' `427c03e` as before; the core's setting `RdcUsbHubMultiTt` answered 1 by the driver's own switch `/MULTITT` and left at the core's 0 without it. **The guest readings are emulator readings, in QEMU, each configuration read once (single).** No machine was read, and no hub with a TT per port on a bus.

## What was built

Open Watcom 2 and NASM, `scripts\build.ps1 -Target src`, with rdc-usb-class-drivers at `427c03e71f57afc5d51a094e2e22e9dd9fffec97`, each checkout a clone at the commit named, compiled unmodified; no compiler warning and no unresolved name at the link in either build.

| Build | This repository | rdc-usb-core | `RDCUCORE.BIN` | Test build's `RDCUCORE.BIN` |
|---|---|---|---|---|
| Before | `dev` at `0ee7537` | `c14f4faaf78e38863a3d98da35ef04cd7e84c828` | 197,036 bytes, `9c662b0c0d16ea86150db7140d0010e770ef1e36e1a238ef0297607e4b405ab0` | 197,120 bytes, `2c9d8f4b7d1c22abad53bd055addac4845f85c5b3eda172d524c0ac69424c12f` |
| After | this branch | `0877504bd0da92e5b809ec03bdca66a0d69dbb95` | 197,672 bytes, `27111acde716fa1b21cc0911f80e7ebb17db39e2b9d4f20b385aeb3458c9c6fc` | 197,756 bytes, `c004b402df88858c493e93b08594f5cfc93b1ac4c584d795bed5d0b829c011c5` |

**After against before.** `RDCUCORE.BIN` grew by 636 bytes, the test build's by 636: the core's hub class (the selection of the multiple-TT setting and its fallbacks, the descriptor walk), the EHCI core's per-port TT, and the host's one line of `OsGetConfig`. `RDCUDOS.SYS` grew by 32 bytes, 30,672 to 30,704 (`210700a9cfb22f450e6f8441ec2d15f70ca37ccef06074191c67f6355c2a5161`; the contract's version unchanged, `00000004`): the comparison of `/MULTITT`. `RDCUINFO.EXE` grew by 60 bytes, 49,440 to 49,500 (`85085b2054dc6978a59619fae7989b0366bbc6aef9d5f9263f38615c80a75bef`), and `TOOLTEST.EXE` by 60, 148,752 to 148,812: the status line naming `/MULTITT`. Every other output is the same bytes before and after: `RDCUCD.SYS` 966, `RDCUMOUS.DRV` 2,598, `RDCUWHL.EXE` 7,618, `RDCUINS.EXE` 66,624 and `RDCUUNI.EXE` 60,524 bytes.

**The checks, both builds:** the text check (426 files at the build, 427 with this record, 28 self-test cases); the settings check, 18 switches before and 19 after (`/MULTITT`), 6 settings, 145 self-test cases each; `check-api` (215 names, 0 differences) and its self-test; `pitmodel` 900,819 checks, `rtcmodel` 1,480,645, `irqmodel` 252, `keymodel` 146, `poolmodel` 1,415,194 (514 sizes), `apimodel` 202, `cdmodel` 124, `blkmodel` 56, `ejmodel` 31, `ar32` 102,236, `ar16` 9,136, `insttest` 310, `tooltest` 213 (its expected status text now naming both of the driver's own switches), each 0 failures; the import check's self-tests as expected and `RDCUMOUS.DRV` and `RDCUWHL.EXE` within their lists. Beside the build, on this branch: `python scripts/arrival/dosranges.py check` 0 failures (17 files, 507 ranges, 587 edits: the two insertions of `/MULTITT` into `rdcudos.asm`), with `--map scripts/arrival/tree-ranges.json` 0 failures, `--self-test` 0 failures; `python scripts/arrival/arrival.py check`: 73 files, 0 differences, the exact comparison 0 differences.

The Linux build (`scripts/build.sh`, `scripts/build-linux.py`) was not run: no script changed.

## The guest readings of the changed image

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, one guest at a time. MS-DOS 6.22 and FreeDOS 1.4 on the base images of `docs/testing/winusb-1.2-baseline.md`, the XMS driver alone (`--mem raw`), `DEVICE=` with no switch; `tests/dos-host/hostrun.py`, each run on a qcow2 overlay over its base, the overlays and the sticks deleted after the reading was written down. On `pci-ohci` the test build (`RdcUsbOhciOutPackets` 32) for `--part 5`, the release build for `--part 4`.

| Reading | System | `piix3-usb-uhci` | `pci-ohci` | `usb-ehci` | `qemu-xhci` |
|---|---|---|---|---|---|
| `--part 4 --bios-disk`: a keyboard, a hub with a mouse (on `usb-ehci` alone the devices on root ports), a stick SeaBIOS numbered; `DIR` of it after the take-over, a copy compared by `FC /B`, the mouse and keyboard unplugged and plugged again, the warm restart by Ctrl+Alt+Del with every device found again | MS-DOS 6.22 | 32 of 32 | 32 of 32 | 29 of 29 | 40 of 40 |
| the same | FreeDOS 1.4 | 32 of 32 | 32 of 32 | 29 of 29 | 40 of 40 |
| `--part 5`: a stick at boot (D:) and one plugged in after loading, files of 1 KB, 64 KB and 8 MB copied to and from both and compared in the guest and on the host, `CHKDSK`, a warm restart with both in | MS-DOS 6.22 | 52 of 52 | 52 of 52 | 52 of 52 | 52 of 52 |
| the same | FreeDOS 1.4 | 52 of 52 | 52 of 52 | 52 of 52 | 52 of 52 |

No run breached a wait or wrote the work stack's bottom. The counts are those of `docs/testing/dos-host-core-c14f4fa.md` for the image before. The heap and DMA pages after the boot wait of `--part 4` were the same on both systems and the same as the image before's: UHCI 108,816 bytes and 41 pages, OHCI 94,704 and 24, EHCI 105,280 and 27, xHCI 151,136 and 70. None of these readings has a high-speed hub (QEMU's own hub is full speed, and `usb-ehci` alone takes none), so the core never asks `RdcUsbHubMultiTt` in them and no TT is made per port.

## Behind a high-speed hub with a TT per port

A local build of QEMU with a model of a high-speed hub, with one TT or a TT per port, and a check of each split queue head the EHCI controller is given (its hub address, port, speed, C bit and masks), counted as QOM properties of the controller and the hub; it is not part of this repository and none of it is carried here: QEMU 11.1.2, built from commit `b041600` with uncommitted changes (its version string marks the tree dirty), the executable's SHA-256 `5005013e9a144599bbabfeecc3a391965fbb5c8f7ae610831b99e57f0c5c176c`, run with the SeaBIOS of the QEMU 11.1.0 above. TCG, `-machine pc,usb=off -cpu pentium -m 32`; `usb-ehci` with the split check on, the model hub on its port 1 as a hub with a TT per port, behind it a full-speed keyboard on port 1, a low-speed mouse on port 2 and a low-speed keyboard on port 3. The release build, `--mem raw`, the base images above under a qcow2 overlay each, deleted afterwards, by a script outside the repository built on `hostrun.py`'s helpers: the prompt waited for, `ECHO TTKEYS>C:\RDCU\TT.TXT` typed through QEMU's keyboard (the driver's figures count the key events at its USB keyboards), a mouse movement sent, and the counters read.

| Run | System | `RDCUDOS.SYS` line | The driver's log | The model | Typed line | Split checks, bad |
|---|---|---|---|---|---|---|
| 1 | MS-DOS 6.22 | no switch | `dos: setting RdcUsbHubMultiTt = 0 (the core's default)`; `device 0: hub with 8 ports` | no `SET_INTERFACE` | in `TT.TXT`; 29 key events down and 29 up at the USB keyboards, 1 pointer event | 6,882, 0 |
| 2 | MS-DOS 6.22 | `/MULTITT` | `dos: setting RdcUsbHubMultiTt = 1 (this host's)`; `device 0: hub with 8 ports, a TT per port` | `SET_INTERFACE` alternate setting 0 to 1, the hub in its multiple-TT mode | the same | 6,882, 0 |
| 3 | FreeDOS 1.4 | no switch | as run 1 | as run 1 | the same | 6,876, 0 |
| 4 | FreeDOS 1.4 | `/MULTITT` | as run 2 | as run 2 | the same | 6,881, 0 |
| 5 | MS-DOS 6.22 | `/MULTITT`, the model hub stalling alternate setting 1 | `dos: setting RdcUsbHubMultiTt = 1 (this host's)`; `device 0: hub with 8 ports`; `device 0: multiple TTs refused; single TT` | the stall made | the same | 6,888, 0 |

In every run the three devices behind the hub enumerated (`behind a transaction translator`), their interrupt pipes opened, the typed line reached DOS through the USB keyboards and the mouse's movement was counted; the model counted no badly formed split queue head, no TT's NAK or error, no TT overcommitted and no bad Clear TT Buffer request, and no hub request was made of the TT. With the switch, the heap after the boot wait was 105,632 bytes in place of 104,288 without it (1,344 bytes more; which allocations make the difference was not traced). Not read: the start-splits' microframes and masks per TT (this script reads the model's counters, not its schedule), Clear TT Buffer (no transfer failed), a TT's contention, isochronous splits, hot plug and removal behind the hub, the switch on the interim xHCI core, and a USB 1.1 stick behind the hub (the model's `usb-storage` takes no full-speed setting).

## What was not read

`--part 5 --scenario unplug`, `--part 6`, the disk caches (`cacherun.py`), ICH9's EHCI with its companions, `nec-usb-xhci`, VCPI and loaded high, the APM stop, the Windows hand-over and the mouse paths were not repeated for this change. The DOS tool's status line with `/MULTITT` given was read on the host test alone (`TOOLTEST.EXE`'s expected text), not in a guest. No machine.
