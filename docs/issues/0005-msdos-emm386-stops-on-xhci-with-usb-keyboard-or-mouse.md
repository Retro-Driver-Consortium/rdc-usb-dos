# 0005 - On xHCI with a USB keyboard or mouse at boot, MS-DOS 6.22 with EMM386 stops after HIMEM's line

**State:** closed as not the driver's (the roadmap's question 88). The stop is inside the emulator's firmware, with the driver's line in `CONFIG.SYS` and without it (`docs/testing/dos-host-merge-reread.md`, "The stop after HIMEM under EMM386 with an xHCI"). Seen in QEMU with SeaBIOS only. Nothing was changed in the driver. `docs/using/dos-driver-limits.md` has a line for people who run the driver in QEMU, and the guest tests start QEMU with `-machine smm=off` for an xHCI with a USB keyboard or mouse at boot (`docs/testing/test-plan.md`, "Emulators"; `tests/dos-host/hostrun.py`, `smm_rule`). Not read on a machine with an xHCI.

This issue was written when it was closed: until then the stop was carried in the test records alone (`docs/testing/dos-host-xhci-interim.md`, `docs/testing/dos-host-merge-reread.md`, `docs/testing/dos-host-usb-boot.md`, and `docs/testing/winusb-1.2-baseline.md`, finding 8).

## What was observed

MS-DOS 6.22 with `HIMEM.SYS` and `EMM386.EXE NOEMS`, a USB keyboard or a USB mouse on an xHCI from boot. Some boots stop after `HIMEM is testing extended memory...done.`: no line of EMM386 follows, the driver's banner is never printed and its log is empty. On `qemu-xhci` and on `nec-usb-xhci`.

Counted (`docs/testing/dos-host-merge-reread.md`), first boots, the same disk and devices:

| The machine | Boots | Stopped after HIMEM's line |
|---|---|---|
| The driver's line in `CONFIG.SYS` | 12 | 3 |
| No driver | 12 | 3 |
| No driver, a second series | 20 | 4 |
| No driver, the keyboard and the mouse left out, USB sticks kept | 12 | 0 |

WINUSB 1.2 on the same machine stopped the same way, and so did the machine with no USB driver at all (`docs/testing/winusb-1.2-baseline.md`, finding 8). With the driver loaded high from a USB disk the machine stopped at the same line in four readings of four, and with one of MS-DOS's own drivers loaded high in the driver's place as well (`docs/testing/dos-host-usb-boot.md`).

## On what

QEMU 11.1.0 with its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), emulating the processor itself (no hardware virtualisation); emulator readings. The builds are named in the records above.

## Where it comes from

Read in QEMU's monitor at the stopped boots (`docs/testing/dos-host-merge-reread.md`): the processor is in system management mode in every sample, at SeaBIOS's entry for running its 32-bit code from 16-bit code through that mode. SeaBIOS polls a USB keyboard or mouse it found on an xHCI at every timer tick; its xHCI code is 32-bit, and once EMM386 has put DOS into virtual 8086 mode it reaches that code through system management mode. In about one boot in four here the processor does not come back from there. The driver has not been called at that point: the stop is before its INIT.

Issue 0004, Windows 2.03 stopping while it starts on the same kind of machine, is the same path of the firmware met at another moment, and was traced further (`docs/testing/dos-host-win2-xhci-trace.md`): with `-machine smm=off` the machine has no system management mode and neither stop was seen.

## What was done

Nothing in the driver. As the maintainers decided (the roadmap's question 88): closed as the emulator firmware's, with a line in the user documents, and the guest tests use `-machine smm=off` for these configurations.
