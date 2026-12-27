# rdc-usb-core's contract 0.3 and rdc-usb-class-drivers' renamed cores, read in QEMU

Design record 0002, section 4.19: `src/dos/core.commit` on rdc-usb-core's `18a3075` (contract 0.3; its records 0018 section 8, 0021, 0022, 0023 and 0025), `src/dos/class.commit` on rdc-usb-class-drivers' `2e9fe9e` (the `rdcu` prefix on the class cores' files), both builds compiling the new names and the core's new `src/common/usbsched.c`, and `APM_RESTORE_BME` 0: the PCI command register written back with bus mastering off at the fresh start, the core's start turning it on after its halt and reset. **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-pin4` at `c7c78c0` (on `dev` at `f4cab24`), by `scripts\build.ps1 -Target all` and by `python3 scripts/build-linux.py --target all` in WSL, the two builds' outputs byte-identical, no warning, no unresolved name at the link: `RDCUDOS.SYS` 29,440 bytes, `05ae16959e024b6111498f8281ec185c567a8d9faa3b0ab299f296920c7be9f1`; `RDCUCORE.BIN` 149,412 bytes, `fab0afa3fb27f86522816f41789841bc8ea74c82496b8d7fe52ffa542752b557`; the test build's `RDCUCORE.BIN` 149,464 bytes, `21e3ab5dfd88586825fcbd638413a18afcbd87c0f6865ba42d34b86112dfe943`; the contract's version `00000003` at `+44` of both images; `RDCUMOUS.DRV` 2,534 bytes and `RDCUWHL.EXE` 7,618, as before. Before the pins moved (`dev` at `f4cab24`): `RDCUCORE.BIN` 138,492 bytes |
| rdc-usb-core, rdc-usb-class-drivers | Commits `18a307584e86feb108110165d55b63cde943c61d` and `2e9fe9e9e467d26e0479902a6f7d4734255b6e27`, plain clones at those commits, compiled unmodified |
| The checks | `pitmodel` 14,300 checks, `irqmodel` 167, `keymodel` 146, the arithmetic helpers' `ar32` 102,236 and `ar16` 9,136, each 0 failures, in both builds; `python scripts/arrival/dosranges.py check` 0 failures (366 ranges, 218 edits); `python scripts/arrival/arrival.py check`: 73 files, 0 differences, the exact comparison 0 differences; the import check's self-tests 0 cases not as expected, the import checks of `out\win` (2 binaries) and of `out\winusb` (5 binaries) 0 failures |
| The test scripts | `tests/dos-host/hostrun.py --part 5`, `apmrun.py --fake`, `readrun.py --scenario handover` and `readrun.py --scenario win3`, each on a qcow2 overlay over the base image, deleted with the sticks when the reading was written down |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32` (`-m 16` for Windows 3.0 in standard mode); `qemu-xhci` with system management mode off (`hostrun.py`, `smm_rule`). MS-DOS 6.22 with HIMEM alone (`--mem raw`), `DEVICE=`; for the hand-over and the mouse, MS-DOS 6.22 with Windows 3.1, or 3.0, in `C:\WINDOWS`, the base images of `docs/testing/winusb-1.2-baseline.md`.

## The sticks, on the four controllers

`hostrun.py --part 5`, scenario `main`, as in `docs/testing/dos-host-contract-0.2.md`.

| Controller | Image | What the core logged at the start | 8 MB copies in s, the BIOS's stick: read, write; the plugged stick: read, write | Checks |
|---|---|---|---|---|
| `piix3-usb-uhci` | as built | as before | 11.8, 11.8; 11.8, 11.8 | 52 of 52 |
| `pci-ohci` | the test build | as before | 2.7, 8.5; 2.7, 8.8 | 52 of 52 |
| `usb-ehci` | as built | `ehci: running as found (status 0000c00c), halted`, at each of the two starts | 2.7, 3.0; 2.7, 3.0 | 52 of 52 |
| `qemu-xhci` | as built | `xhci: running as found (command 00000001, status 00000008), halted`, `220 ms for the firmware before the reset`, at each start | 1.8, 1.8; 1.8, 1.8 | 52 of 52 |

The times are the script's, as it waits for each copy's prompt, the eight readings run side by side; they are not a measure of speed. No line of the core's that a controller failed, was removed or fenced, that memory was kept, or that a periodic endpoint found no bandwidth, in any of them.

## Suspend under APM, with the fake BIOS

`apmrun.py --fake`, as in `docs/testing/dos-host-contract-0.2.md`: the installation check, suspend, standby, two suspends at once, one device, a suspend with the controller's loss, a suspend with a resume event at once, a resume event later with no stop of the driver's; the stick read and written and the keyboard typed after each, the files compared on the host.

| Controller | The command register at each start | After the start | Checks |
|---|---|---|---|
| `piix3-usb-uhci` | `PCI register 04 read 00000107, written back 00000103 last, now 00000103`; after the controller's loss `read 00000000, written back 00000103 last` | `UHCI 00:03.0 after the restart: ... PCI command 0107`: bus mastering turned on by the core's start; the keyboard enumerated again and the stick read and written after each of the seven starts; `the stop asked during the start: made once the start has ended` once (`APMCALL D`) | 92 of 92 |
| `qemu-xhci` | the same, `xHCI at 00:03.0` | `xHCI 00:03.0 after the restart: ... PCI command 0107`, `command 00000001, status 00000000`; each start 222 ms (the core's 220 ms for the firmware) | 92 of 92 |

Seven stops and starts in each, `UsbShutdown 0` at every stop, no controller left off or fenced, the heap and DMA pages in use the same at every start (UHCI 87,568 bytes and 15 pages, 86,656 and 15 before the pins moved; xHCI 84,976 and 20, as before). At the pin before, the same build with `APM_RESTORE_BME` 0 left every device failing its device descriptor after the first suspend (`docs/testing/dos-host-contract-0.2.md`); here the devices come back after every start.

## Windows 3.1 started and left

`readrun.py --scenario handover`, as in `docs/testing/dos-host-handover.md`.

| Controller | At `1605h` | At `1606h` | Checks |
|---|---|---|---|
| `piix3-usb-uhci` | `stop 1: the controllers stopped in 14 ms (UsbShutdown 0)`, `the USB controllers handed over`; UHCI after the stop: command `0000`, PCI command `0107` | `PCI register 04 read 00000107, written back 00000103 last`; `the USB controllers started afresh`; UHCI after the restart: command `00c1`, PCI command `0107`; `start 1: 1 controller(s) started again in 40 ms`; the keyboard and the stick after it | 22 of 22 |
| `qemu-xhci` | xHCI after the stop: command `00000000`, status `00000009` (halted); `stop 1 ... in 5 ms (UsbShutdown 0)` | `written back 00000103 last`; xHCI after the restart: command `00000001`, status `00000000`, PCI command `0107`; `start 1 ... in 232 ms` | 22 of 22 |

## The Windows 3.x mouse driver

`readrun.py --scenario win3`, as in `docs/testing/dos-host-win3-mouse.md`, `RDCUMOUS.DRV` and the wheel helper, a `usb-kbd` and a `usb-mouse` from boot.

| Windows, mode | Controller | Multiplex id | Pointer to the corner, onto the menu (pixels) | Click: the File menu (pixels) | Two notches down, two up (pixels) | Cursor keys from the DOS driver (Down, Up) | PS/2 mouse moved (pixels) | Typed in Notepad (pixels) | Windows left | Checks |
|---|---|---|---|---|---|---|---|---|---|---|
| 3.1, standard (`WIN /S`) | `piix3-usb-uhci` | `C0h` | 142, 211 | 7,275 | 1,357, 0 | 0, 0 | 0 | 1,977 | not read: Windows 3.1's standard mode is not left by keys, a limit of the reading (`docs/testing/dos-host-win3-mouse.md`, "Leaving Windows 3.1's standard mode by keys") | 17 of 18 |
| 3.0, standard (`WIN /S`), 16 MB | `piix3-usb-uhci` | `C0h` | 143, 212 | 7,552 | 1,443, 0 | 0, 0 | 0 | 1,977 | yes; the USB keyboard typing after it | 23 of 23 |

So the pointer, the click, the wheel through the helper and the USB keyboard in Windows read as at the pin before.

## What was not read

A periodic endpoint refused for bandwidth (`USB_ERR_NOBW`): the devices here open at most two interrupt pipes on a controller (a keyboard and a mouse), far within the budget; the refusal is rdc-usb-core's host tests' (its record 0022). Clear TT Buffer (record 0023): no full or low speed device behind a high speed hub here. A removed controller, a fatal controller error and a controller that does not halt, as at the pin before. FreeDOS 1.4, V86 mode, loading high, `-cpu 486` with the PIT clock, Windows 95, and EHCI and OHCI under APM and the hand-over, not read for this change. No machine.
