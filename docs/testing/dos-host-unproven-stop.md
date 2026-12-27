# A controller's stop not proven: the XMS block kept, read in QEMU

Design record 0002, section 4.13 (rdc-usb-core's records 0014 and 0015, brought by `src/dos/core.commit` on its `8988115`): the shut down entry returns `UsbShutdown`'s result, and the failed load leaves the XMS block allocated and locked when that result is `USB_ERR_DMAKEPT`, freeing it otherwise as before. This record reads the failed load both ways and two normal loads with a keyboard and a stick. **Every reading here is an emulator reading, in QEMU, each configuration read once.** A controller whose halt is not seen cannot be made in QEMU (rdc-usb-core's record 0015, section 7), so the kept block is read with a build that forces the status, never one `scripts\build.ps1` makes.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/core-pin` at `6f2ffc5` (on `dev` at `4928288`), by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 25,312 bytes, `c839d2837417d96f79bfa6761db974b950c459b7dc53e9514b80db838951ffc7`; `RDCUCORE.BIN` 126,284 bytes, `ef982f554d6c5b12180aea57fa0a325dd88186398baa43342a71ed3a2ded1dd1`; the test build's `RDCUCORE.BIN` 126,320 bytes, `9204236c88beaa3e60bf21919ed7379a4792eb47fe10b021c3e62c9b27115293` (not read here) |
| The forced build | The same, with `src/dos/rdcuusb.c` compiled again with `-DRDCU_TEST_DMAKEPT` and the image linked again from the build's own link file with that object in place of the build's: `RDCUCORE.BIN` 126,284 bytes, `e729de4a3ef2e0c5f85ce7a1456c6f69e738d8c3ff68aae03716f49bba8516b4`; `RDCUDOS.SYS` the build's. `rdcu_usb_shutdown` then answers `USB_ERR_DMAKEPT` whatever `UsbShutdown` said |
| rdc-usb-core, rdc-usb-class-drivers | Commits `89881157a776eccbed19fb650da6a9d0164028a3` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The checks | `pitmodel` 14,300 checks, 0 failures; `irqmodel` 167 checks, 0 failures; `python scripts/arrival/dosranges.py check` 0 failures; `python scripts/arrival/arrival.py check`: 73 files, 0 differences, the exact comparison 0 differences |
| The test script | `tests/dos-host/irqbase.py`, on a qcow2 overlay over the base image, deleted with the stick when each run ended; `--hc none` for the failed load (QEMU with no USB controller, keyboard or stick: no controller starts, so the boot loop sees no USB and the shell runs `rdcu_fail`), which reads the shell's lines and MEM; `--samples 10` for the normal loads |

QEMU 11.1.0 with its SeaBIOS, on a Windows build host whose processors were all busy with other guests (the latencies and copy times below are the host's as much as the driver's), TCG, `-machine pc,usb=off -cpu pentium -m 32`; MS-DOS 6.22 with HIMEM alone (`--mem raw`), `DEVICE=`.

## The failed load

| Build | The driver's lines | MEM, extended memory (XMS): total, used, free | Checks |
|---|---|---|---|
| As built | the banner, `XMS block of 1264 KB locked at physical 01000000h`, `no USB controller started`, the figures at shut down, `not installed` | 31,616K, 64K, 31,552K: the block freed | 4 of 4 |
| Forced | the same, and before `not installed`: `RDCUDOS: a USB controller's stop was not proven: the driver's XMS block is kept, allocated and locked` | 31,616K, 1,328K, 30,288K: 1,264K more used, the block's size | 4 of 4 |

The checks: the prompt after boot, `RDCUDOS: not installed`, MEM's line read, no exception. Both reach the prompt; the driver is not installed in either. The kept block stays counted as used by HIMEM at the prompt; nothing in the run uses it.

## Normal loads with a keyboard and a stick

A `usb-kbd` on the controller at boot, a 64 MB FAT16 stick plugged in at the prompt; the key latency through QMP at the prompt, in `KWAIT W` (inside INT 16h) and in `KWAIT B` (a program that calls neither DOS nor the BIOS), 10 presses each; the BIOS's clock, waits and alarm (`RTCCHK.COM`); three copies of 16 MB, compared on the host afterwards; DOS's `TIME` and `DATE`.

| Controller | Machine | Found | Key latency in ms, median and largest: prompt, INT 16h, program | Copies in s: stick to NUL, stick to C:, C: to stick | Checks |
|---|---|---|---|---|---|
| `qemu-xhci` | `smm=off` | the controller running as found, halted, 220 ms before the reset; the keyboard on port 6 at high speed; the stick on port 9 at high speed, `D:` | 1.0 / 1.5, 36.5 / 55.2, 30.4 / 53.0 | 0.39, 3.81, 4.38 | 19 of 19 |
| `usb-ehci` | as found | 6 ports, no companion; the keyboard on port 1; the stick on port 2, `D:` | 1.5 / 3.5, 31.2 / 52.4, 24.9 / 50.6 | 3.98, 11.18, 7.50 | 19 of 19 |

Every key pressed was found at the keyboard controller (none lost), the shell's timer calls 18.2 a second in `KWAIT B`, both written files equal on the host. Neither log has a line of the core's that a halt was not seen or memory kept, nor the shell's line: neither load fails, so nothing is stopped.

## What was not read

A controller whose halt is not seen at the stop or at a start that timed out, which QEMU does not make: the core's side is rdc-usb-core's host test (`tests/host/test_xhci_stop.c` there, its record 0015, section 8), and this host's side is the status, read here with the forced build. FreeDOS 1.4, V86 mode and loading high, `-cpu 486` with the PIT clock, and the other controller types, not read for this change. No machine.
