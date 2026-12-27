# 0020 - On xHCI, Windows 3.0 enhanced mode stops while it starts when a USB keyboard was present at boot

**State:** open. Not the driver's: the same stop occurs with no DOS driver loaded, and it goes with a USB keyboard on the xHCI when the emulator's firmware starts, as issues 0004 and 0005 do. Worked round in the guest rig, which attaches the keyboard after the firmware has finished. The maintainers closed issues 0004 and 0005 under the roadmap's question 88; whether 0020 is closed the same way is for them to decide. Read on an emulator only.

## What was observed

MS-DOS 6.22 with Windows 3.0 in `C:\WINDOWS`, `WIN /3`, `RDCUDOS.SYS` with `/WINVXD:30`, on `qemu-xhci` or `nec-usb-xhci` with a USB keyboard from boot, the rig having turned system management mode off for that machine (`docs/testing/test-plan.md`, "Emulators"). The driver stops the controller at INT 2Fh `1605h`, Windows shows its logo and the DOS prompt comes back with no message, no Program Manager and no `1606h` line in the driver's log (the screen stays in the logo's graphics mode). Windows 3.1 on the same controllers, and Windows 3.0 on UHCI, OHCI and EHCI, start.

Each row is read as the table of `docs/testing/dos-w3-xhci.md` says (emulator readings; the counts are there).

| The machine | Windows 3.0 |
|---|---|
| The driver with its VxD, or with `/NOVXD`, a USB keyboard at boot, system management mode off | stops |
| No DOS driver, a USB keyboard at boot, system management mode off, also `nec-usb-xhci` and 32 MB | no Program Manager; the return to DOS not observed |
| No DOS driver, a USB keyboard at boot, the default mode (`--smm on`) | the prompt does not come back; consistent with the stop of issue 0004, not shown to be it |
| No DOS driver, no keyboard at boot, system management mode off or the default | starts |
| No DOS driver, UHCI, OHCI or EHCI, the default setting; UHCI also with system management mode off | starts |
| The driver, the keyboard attached after the firmware has finished | starts, with the VxD and with `/NOVXD` |

## Where it comes from

Not found. What the readings show:

- The DOS driver is not needed for the missing Program Manager, and the VxD is not needed for it.
- What decides it, among the readings made, is whether a USB keyboard is on the xHCI when the emulator's firmware starts. By issue 0004 that firmware goes on polling such a device at every timer tick, through system management mode where the machine has it; the mechanism of the Windows 3.0 stop with the mode off was not found.
- A DOS call trace (a temporary tracer, removed from the rig before the end of this branch; the test record names the traced configuration) of the stopping start and of the UHCI start shows the same INT 21h and INT 2Fh calls until `WIN386.EXE` asks for the free disk space of drive C (INT 21h AH=36h) after the attributes of `WIN386.SWP`. The UHCI start creates the swap file; the stopping one calls INT 2Fh AX=4310h and `1606h` and ends with INT 21h AH=4Ch and AL=FFh. The BIOS disk reads of that call stop part way through the table, about 0.11 s after Windows' keyboard controller check in two traced runs, whatever number of sectors had been read by then.
- Tracing every BIOS disk call slowed the start, and in that one reading Windows started; that reading is not counted.

## What could be done

- (a) As for issues 0004 and 0005: closed as the emulator's. Readings of Windows 3.0 enhanced mode on QEMU's xHCI attach the keyboard after boot, which the rig now does by itself (`tests/dos-host/enhancedrun.py`, roadmap task 7.11). Recommended.
- (b) (a), and a line in the user documents for people who run the driver in QEMU. Only if the maintainers decide so.
- (c) Kept open until the same start is read on a machine with an xHCI, whose firmware and processor are not these.

Nothing was changed in the driver.
