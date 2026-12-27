# A controller whose registers are above 4 GB, read in QEMU

What `RDCUDOS.SYS` does with a USB controller whose register window lies above 4 GB (roadmap task 1.6; design record 0002, section 4.7): it leaves the controller alone and says so, in the log and on the screen at loading, and serves its other controllers. **Every reading here is an emulator reading, in QEMU, each configuration read once;** none was taken on a machine, and no firmware placed the controller there: test code did. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | The commit that adds this record, on `dev` at `e572d4a` (section 4.7 of the record), whose one change of code is in `src/dos/rdcuusb.c`: `RDCUDOS.SYS` 21,872 bytes, SHA-256 `1c9fd8d2b5008c99a48a12eac2e2abe65e101152e427f494a772a183c4bad54f`, unchanged; `RDCUCORE.BIN` 119,904 bytes, `0ec52080fd112c334cd14bf78ee458a80958da812e6c9a0ff4af1d407ebfcbb1` (119,376 before, 528 more) |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| Build and checks | `scripts\build.ps1 -Target src`: no warning. `scripts/arrival/dosranges.py check`: 0 failures (the map is not changed: `rdcuusb.c` is written new); `scripts/arrival/arrival.py check`: 73 files, 0 differences |
| The test script | `tests/dos-host/readrun.py --scenario above4g`, with `tests/dos-host/barhi.asm` (`BARHI.SYS`), added with this record |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`, three runs at a time on a loaded host; the baseline's installed disks of MS-DOS 6.22 and FreeDOS 1.4, each copied before use, the XMS driver alone.

## How the controller was put above 4 GB

QEMU's `qemu-xhci` and `nec-usb-xhci` have a 64-bit register BAR; its other controllers have 32-bit BARs and cannot be read this way. SeaBIOS places the BAR below 4 GB. `BARHI.SYS`, a device driver of some sixty instructions loaded from `CONFIG.SYS` before `RDCUDOS.SYS`, finds every xHCI function on bus 0 with a 64-bit memory BAR, turns memory decoding off in its command register, writes 1 to the BAR's upper half and turns decoding on again, and prints a line. The next driver then finds the controller as a firmware that places devices above 4 GB leaves it. No device is on the xHCI, so SeaBIOS has nothing of its own running on it.

## What each run did

The prompt after boot; `BARHI.SYS`'s line on the screen; in the log this driver's line with the controller's type, its place and its registers' address, and rdc-usb-core's own line that it skipped the controller; on the screen the boot summary's line; no line that an xHCI was started. Where a `piix3-usb-uhci` with a USB keyboard is in the machine too: that controller started, and a line typed on the USB keyboard, every key event logged. Where the xHCI is the only controller: the summary's `no USB controller started`. Then `DIR` and `MEM` typed on the PS/2 keyboard. The measure is the same machine without `BARHI.SYS`: the xHCI started and nothing said about 4 GB.

## What was read

| System | Machine | Checks passed | The log's line | The screen's line | The rest |
|---|---|---|---|---|---|
| MS-DOS 6.22 | `qemu-xhci`, alone, moved | 12 of 12 | `dos: xHCI 00:04.0: its registers are at 00000001febf0000, above 4 GB: not served (a controller is not moved: PCI relocation is left out)` | `RDCUDOS: xHCI at 00:04.0: registers above 4 GB (00000001febf0000), not served` | the core's `00:04.0: register BAR above 4 GB, controller skipped`; `RDCUDOS: no USB controller started` and `RDCUDOS: not installed`; `DIR` and `MEM` at the prompt |
| MS-DOS 6.22 | `nec-usb-xhci`, alone, moved | 12 of 12 | the same | the same | the same |
| FreeDOS 1.4 | `qemu-xhci`, alone, moved | 12 of 12 | the same | the same | the same |
| MS-DOS 6.22 | `qemu-xhci`, moved, beside a `piix3-usb-uhci` with a USB keyboard | 14 of 14 | the same | the same | `RDCUDOS: UHCI at 00:05.0 (8086:7020), I/O c000, 2 ports, polled`; a line typed on the USB keyboard, every key event logged |
| FreeDOS 1.4 | `nec-usb-xhci`, moved, beside a `piix3-usb-uhci` with a USB keyboard | 14 of 14 | the same | the same | the same |
| MS-DOS 6.22 | `qemu-xhci`, alone, its BAR left alone (the measure) | 8 of 8 | none | `RDCUDOS: xHCI at 00:04.0 (1b36:000d), memory febf0000, 10 ports, polled` | started as ever |

6 readings, 72 of 72 checks passed.

- **The controller above 4 GB is named and left alone.** The log and the screen give its type, its place and its registers' address, 64 bits of it; the core's own line follows; no xHCI is started and nothing of the controller is touched. Nothing else is printed for it and DOS goes on.
- **The other controller is served as ever:** the UHCI beside it started, and its USB keyboard typed.
- **With no other controller** the summary ends `RDCUDOS: no USB controller started` and `RDCUDOS: not installed`: the driver does not stay in memory, as on a machine with no USB controller at all.
- **Without `BARHI.SYS`** the same controller, at `febf0000`, was started, and no line said anything about 4 GB.

## What was not read

- A machine whose firmware places a controller above 4 GB, and what that firmware's own USB support does with the controller left alone; a controller above 4 GB with devices on it; an EHCI or an OHCI above 4 GB (QEMU's have 32-bit BARs; the line is written for them by the same code); a host interface of Thunderbolt or USB4 (Phase 10).
- A BAR whose upper half is not zero only because it was never programmed (a firmware that leaves a 64-bit BAR unassigned): the driver would name it the same way.
- VCPI and loaded high; a `-cpu` with more than 32 address bits.

## The files

Each run's screens, port `E9h` log, QEMU command line and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/readrun.py`.
