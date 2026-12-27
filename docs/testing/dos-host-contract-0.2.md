# rdc-usb-core's contract 0.2, and the stop and fresh start corrected, read in QEMU

Design record 0002, section 4.18: `src/dos/core.commit` on rdc-usb-core's `7b095e2` (contract 0.2; its records 0016 to 0020 and 0024, and record 0019's fence and kept rings for the interim xHCI core), `OsPciBusMasterOff` defined by this host, a failed or removed controller not started again by the fresh start, and four faults of sections 4.15 and 4.16 corrected: a stop asked during a start, the APM caller's flags, the order in which the PCI registers are written back, and the XMS driver kept out of an APM call's A20; and, in the section's second version, a start given up once the fence has answered a stop, a suspend refused when the stop could not be made, and the maintainers' answer on bus mastering at the start (its own part below). **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-pin3` at `249a198`, with `dev` at `f8cb151` merged in (merged again at `70dfb14`, which changed the build's checks only: the three images built again the same bytes, the checks as below), by `scripts\build.ps1 -Target src`, no warning, no unresolved name at the link (which takes no library): `RDCUDOS.SYS` 28,224 bytes, `14228a1461871516300c1bcf262beb70aa74793150f0cee4197b3b890aadc7b6`; `RDCUCORE.BIN` 138,272 bytes, `06b02c7aca466dd8f84b91a033654c8c806e461736d0c3922874efe7730a6001`; the test build's `RDCUCORE.BIN` 138,324 bytes, `b9cea3ed55bf9b63801ff72dfa3b8955ca043e74fbf1406ff4953e906e30b138`; the contract's version `00000002` at `+44` of both images. Before the pin moved (`dev` at `0288e5b`): `RDCUCORE.BIN` 129,780 bytes |
| rdc-usb-core, rdc-usb-class-drivers | Commits `7b095e2e6f60668afac98f9cccf264a1a8f14c53` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from checkouts at those commits |
| The checks | `pitmodel` 14,300 checks, `irqmodel` 167, `keymodel` 146, the arithmetic helpers' `ar32` 102,236 and `ar16` 9,136, each 0 failures; `python scripts/arrival/dosranges.py check` 0 failures (310 ranges, 169 edits); `python scripts/arrival/arrival.py check`: 73 files, 0 differences, the exact comparison 0 differences; `scripts\build.ps1 -Target all`: the import check's self-tests 0 cases not as expected, the import check 5 binaries, 0 failures |
| The test scripts | `tests/dos-host/hostrun.py --part 5`, `apmrun.py --fake` (with `APMCALL.COM` printing IF after each call and making two suspends at once, `APMCALL D`, and its new checks) and `readrun.py --scenario handover`, each on a qcow2 overlay over the base image, deleted with the sticks when the reading was written down |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`; `qemu-xhci` with system management mode off (`hostrun.py`, `smm_rule`). MS-DOS 6.22 with HIMEM alone (`--mem raw`), `DEVICE=`; for the hand-over, MS-DOS 6.22 with Windows 3.1 in `C:\WINDOWS`, the base images of `docs/testing/winusb-1.2-baseline.md`.

## The sticks, on the four controllers

`hostrun.py --part 5`, scenario `main`: a stick SeaBIOS numbered at boot and one plugged in after loading, files of 1 KB, 64 KB and 8 MB copied to and from each and compared by `FC /B` and on the host, `CHKDSK`, a warm restart with both in.

| Controller | Image | What the core logged at the start | 8 MB copies in s, the BIOS's stick: read, write; the plugged stick: read, write | Checks |
|---|---|---|---|---|
| `piix3-usb-uhci` | as built | as before | 10.9, 11.2; 10.9, 11.2 | 52 of 52 |
| `pci-ohci` | the test build (`RdcUsbOhciOutPackets` 32) | as before | 2.1, 7.9; 2.1, 7.9 | 52 of 52 |
| `usb-ehci` | as built | `ehci: running as found (status 0000c00c), halted`, at each of the two starts: the EHCI start's halt before its reset (the core's record 0016, section 9), seen | 2.4, 2.4; 2.4, 2.7 | 52 of 52 |
| `qemu-xhci` | as built | `xhci: running as found (command 00000001, status 00000008), halted`, `220 ms for the firmware before the reset`, at each start | 1.5, 1.5; 0.9, 1.2 | 52 of 52 |

No line of the core's that a controller failed, was removed, was fenced, or that memory was kept, in any of them; the shut down entry is not reached on a load that succeeds.

## Suspend under APM, with the fake BIOS

`apmrun.py --fake`: the installation check, suspend, standby, two suspends at once (new), one device, a suspend with the controller's loss (`APMFAKE.SYS`: each UHCI reset and every USB controller's PCI command register zero), a suspend with a resume event at once, a resume event later with no stop of the driver's; the stick read and written and the keyboard typed after each, the files compared on the host.

| Controller | IF on return | Two suspends at once | After the loss | Checks |
|---|---|---|---|---|
| `piix3-usb-uhci` | 1 after each call (`S`, `B`, `D`, `Z`, `R`, `L`), each made with interrupts enabled | `dos: apm: the stop asked during the start: made once the start has ended`, logged between `start asked` and `start 3: 1 controller(s) started again in 4 ms`; then `stop 4` and `start 4`, the second stop after the first start; the keyboard enumerated again in between; the stick read and written after it | `PCI register 04 read 00000000, written back 00000107 last, now 00000107`, after the controller's loss, no base address register differing | 92 of 92 |
| `qemu-xhci` | 1 after each call | the same line, the start taking 222 ms (the core's 220 ms for the firmware); then the second stop and start | the same, `xHCI at 00:03.0` | 92 of 92 |

Seven stops and starts in each, the heap and DMA pages in use the same at every start (UHCI 86,656 bytes and 15 pages, xHCI 84,976 and 20). No controller left off or fenced, `UsbShutdown 0` at every stop.

What the two suspends at once show: the second `5307h` came while the start after the first was being made (the worker parked inside the controller's start), and it was answered stopped only after that start had ended and the second stop was made; before section 4.18 it would have been answered stopped at once, with the controller running. The IF checks show the BIOS's IRET giving the caller its own flag; that the earlier build returned IF clear was read in the code (`APMFAKE.SYS` returns by IRET with the frame the hook pushed), not run here.

## Windows 3.1 started and left

`readrun.py --scenario handover`, as in `docs/testing/dos-host-handover.md`: a `usb-kbd` from boot, a stick plugged in at the prompt, a file written to it on the USB keyboard, `WIN /3` typed on the PS/2 keyboard, Program Manager on the screen, left by Alt+F4 and Enter; then on the USB keyboard a line, `DIR` of the stick, a file written, the file before compared by `FC /B`, the file after compared on the host.

| Controller | At `1605h` | At `1606h` | Checks |
|---|---|---|---|
| `piix3-usb-uhci` | `stop 1: the controllers stopped in 15 ms (UsbShutdown 0)`, `the USB controllers handed over` | `the start asked`, `the USB controllers started afresh`, `start 1: 1 controller(s) started again in 39 ms` | 22 of 22 |
| `qemu-xhci` | xHCI after the stop: command `00000000`, status `00000009` (halted); `stop 1 ... in 4 ms (UsbShutdown 0)` | xHCI after the restart: command `00000001`, status `00000000`; `start 1 ... in 228 ms` | 22 of 22 |

## Faults 5 and 6, and bus mastering at the start (section 4.18, its second version)

Built at `9609ce6` (on the merge of `dev` at `70dfb14`) by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 28,336 bytes, `dff64a14b597ece838961f2a70538b0cd0cf7e24cd9ee3bca848ec38d9aa9891`; `RDCUCORE.BIN` 138,476 bytes, `756ab723f707b4c18185121e5682ac489bca2d88ffa7edad1411bebb5f5715b0`; the test build's 138,528 bytes; `dosranges.py check` 0 failures. Two reading's builds, never made by the script: the shell assembled again with `-DRDCU_TEST_APMLATE` (`RDCUDOS.SYS` 28,336 bytes, `4805cb0cfe6a88f76f1d81727c5c47168ca35f8024ba8b454a8fb450e08eb389`, with the build's `RDCUCORE.BIN`); and the image with `APM_RESTORE_BME` 0 (`RDCUCORE.BIN` 138,476 bytes, `3adbcd2d2d7b6dce7464e3ed5b7f003cd313d5889e108280600681cbf997bc2d`).

| Reading | Build | What was read | Checks |
|---|---|---|---|
| `apmrun.py --fake`, `piix3-usb-uhci` | as built | as above: IF=1 after every call; the stop asked during the start once (`APMCALL D`); after the loss `PCI register 04 read 00000000, written back 00000107 last` | 92 of 92 |
| `apmrun.py --fake`, `qemu-xhci` | as built | the same | 92 of 92 |
| `readrun.py --scenario handover`, Windows 3.1, `piix3-usb-uhci` | as built | `stop 1 ... in 14 ms (UsbShutdown 0)` at `1605h`; `start 1: 1 controller(s) started again in 36 ms` at `1606h`; the keyboard and the stick after it | 22 of 22 |
| `hostrun.py --part 5`, `usb-ehci` | as built | the sticks as above | 52 of 52 |
| `apmrun.py --late`, `piix3-usb-uhci` | `RDCU_TEST_APMLATE` | `APMCALL S` answered `CF=1 AX=6007 IF=1`; `shell: APM: the stop not answered within 91 ticks`, then `shell: APM: the stop not proven: the suspend refused, AH=60h`; no `back from the BIOS`; the stick read and written after it, the files equal on the host | 28 of 28 |
| `apmrun.py --fake`, `piix3-usb-uhci` | `APM_RESTORE_BME` 0 | after the first suspend `PCI register 04 read 00000107, written back 00000103 last`, the start made, then every device `cannot read device descriptor (-3)` and gone, from both ports, again and again; the stick's `DIR` after it failed. The run was stopped there (its QEMU ended by its process id) | not counted |

So at this pin, with the core turning bus mastering on in its discovery only, the command register written back with it off leaves a controller started with no bus mastering: `APM_RESTORE_BME` stays 1 until the pin moves past rdc-usb-core's change. Fault 5 (a start given up after the fence) needs a start that lasts past the 3,000 ms bound, which QEMU's controllers do not make: read in the code only.

## What was not read

A removed controller, a fatal controller error, and a controller that does not halt, none of which QEMU makes: the fence (`OsPciBusMasterOff`) is called by the core only for a removed EHCI or interim xHCI, and its side is rdc-usb-core's host tests and harness (its records 0018 and 0019); the service itself is the clearing section 4.13 reads (`docs/testing/dos-host-c2-review.md`). A failed or removed controller passed over by the fresh start. Fault 4's refusal: QEMU's port `92h` turns A20 on, so the XMS driver is never asked. A stop's 3,000 ms bound passed during a start. FreeDOS 1.4, V86 mode, loading high, `-cpu 486` with the PIT clock, Windows 95, and EHCI and OHCI under APM and the hand-over, not read for this change. No machine.
