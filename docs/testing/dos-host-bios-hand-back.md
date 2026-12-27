# The BIOS hand-back joined to the driver's stop, read in QEMU

Design record 0002, section 4.35 (roadmap tasks 1.3, 1.12 and 3.8; questions 45, 99, 103 and 350 to 357): rdc-usb-core's `UsbBiosReturnAll` (its record 0043) after the one stop that serves the APM hook and Windows' start at `1605h`, none where this host's own start follows at once, and after a start that failed at INIT. **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** QEMU has no firmware that owns a controller (below): what is read is the call at each stop, its outcome and the fresh start after it, not a firmware taking a controller back.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/hback6` at `760052c` (on `dev` at `55342ab`), by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 30,832 bytes, `a45f6e2eb61e04cd191957c68a21c4b9af85cfad12e8480403ba322fd91995d8`; `RDCUCORE.BIN` 205,632 bytes, `61822d0e5fc594adc1dba36abdd4fae513f25278254ff57bcf8867702a07f7ca`; the test build's `RDCUCORE.BIN` 205,700 bytes, `3252f0bd6273a648fa6a58a9d07eb8f6135b3dfd8a7f34ce46b167b9484efb07` (read on OHCI: QEMU's OHCI stops at a large write without the test build's `RdcUsbOhciOutPackets`, as `dos-host-fourth-milestone.md` found) |
| The forced build (section 4.13) | `src/dos/rdcuusb.c` compiled again with `-DRDCU_TEST_DMAKEPT` and the image linked again from the build's own link file with that object: `RDCUCORE.BIN` 205,736 bytes, `0483c7d1ae9c526e302d7f8237668de759e953f98a2ea82e1f7c4b4d1c4f52fd`; `RDCUDOS.SYS` the build's |
| rdc-usb-core, rdc-usb-class-drivers | Commits `86e0fd7e8b15f0a006f8fc1913b2141853daa9ff` and `427c03e71f57afc5d51a094e2e22e9dd9fffec97`, compiled unmodified |
| The checks | `pitmodel` 900,819, `rtcmodel` 1,480,645, `irqmodel` 252, `keymodel` 146, `poolmodel` 1,415,194, `apimodel` 202, `cdmodel` 124, `blkmodel` 56, `ejmodel` 31 and `bmmodel` 41 checks, `ar32` 102,236, `ar16` 9,136, `insttest` 310, `tooltest` 213, each 0 failures; 18 altered copies failing as they must; the import, text and settings checks |
| The test scripts | `tests/dos-host/apmrun.py --fake` and `readrun.py --scenario handover` and `c2fix --check dmakept --expect-kept`, each on a qcow2 overlay over the base image, deleted when the reading was written down |

QEMU 11.1.0 with its SeaBIOS, TCG, as in `dos-host-apm.md` and `dos-host-handover.md`.

## APM: suspend, standby, a resume event

`apmrun.py --fake` (`APMFAKE.SYS` beneath the driver), HIMEM or HIMEMX alone, `-cpu pentium`: a suspend, a standby, two suspends at once, one device, a suspend with the loss of the controllers, a suspend then a resume event, a resume event with no stop before it, and on FreeDOS `FDAPM SUSPEND`; after each, `DIR` of the stick, a file written and read, every command typed on the USB keyboard.

| Controller | MS-DOS 6.22 | FreeDOS 1.4 | The hand-back at each stop |
|---|---|---|---|
| `piix3-usb-uhci` | 92 of 92 | 103 of 103 | `nothing owed to the firmware` |
| `pci-ohci` (test build) | 92 of 92 | 103 of 103 | `nothing owed to the firmware` |
| `usb-ehci` | 92 of 92 | 103 of 103 | `relinquished, the firmware asked for no SMI` |
| ICH9's EHCI and three UHCI | 92 of 92 | 103 of 103 | each UHCI `nothing owed`, then the EHCI `relinquished` |
| `qemu-xhci` | 92 of 92 | 103 of 103 | `no USB Legacy Support capability` |

MS-DOS made 6 hand-backs and 7 starts in a run, FreeDOS 7 and 8, the same on every controller: one log line `the BIOS hand-back made in N ms (0)` per stop, N 0 in 58 and 1 in 7 of 65, and at the resume event with no stop before it `no BIOS hand-back: the start follows at once`. Every fresh start took its controllers again.

QEMU's EHCI carries a USB Legacy Support capability with BIOS Owned clear and nothing behind it; the core's start writes OS Owned, so it is owed at every stop. SeaBIOS sets no `LEGSUP` enable and leaves InterruptRouting clear, and QEMU's xHCI has no capability.

## Windows 3.1 in 386 enhanced mode, from MS-DOS 6.22

`readrun.py --scenario handover` (`dos-host-handover.md`): the hand-back at `1605h`, Windows started and left, the fresh start at `1606h`, the USB keyboard and the stick after it.

| Controller | At `1605h` | At `1606h` | Checks |
|---|---|---|---|
| `piix3-usb-uhci` | `nothing owed`, 0 ms; stopped in 22 ms | 1 controller in 42 ms | 22 of 22 |
| `pci-ohci` (test build) | `nothing owed`, 1 ms; stopped in 26 ms | 1 controller in 33 ms | 22 of 22 |
| `usb-ehci` | `relinquished, the firmware asked for no SMI`, 1 ms; stopped in 18 ms | 1 controller in 44 ms | 22 of 22 |
| `qemu-xhci` | `no USB Legacy Support capability`, 1 ms; stopped in 20 ms | 1 controller in 226 ms | 22 of 22 |

FreeDOS 1.4 was not read with Windows 3.1: no image of it is held with Windows.

## A start taken as failed at INIT

The forced build, `c2fix --check dmakept --expect-kept`: the hand-back after it refuses the kept controller and the fence, the XMS block and "not installed" are as before.

| System, controller | The log | Checks |
|---|---|---|
| MS-DOS 6.22, `piix3-usb-uhci` | `BIOS hand-back refused (-10): its release did not free its state`; `shut down: the BIOS hand-back made in 1 ms (-10)`; `stop not proven: bus mastering cleared (PCI command 0107, now 0103)`; the XMS block kept; `not installed` | 8 of 8 |
| FreeDOS 1.4, `piix3-usb-uhci` | the same | 8 of 8 |
| MS-DOS 6.22, `usb-ehci` | the same | 8 of 8 |

## What was not read

- A firmware taking a controller back: a machine whose BIOS serves USB through SMM (question 15).
- A hand-back with a controller left off (question 355), or its wait's bound reached: QEMU makes neither. A stop answered at its bound (question 352).
- FreeDOS with Windows; Windows 95, 98 and ME; the restarts, whose stop is not built (task 1.3).
