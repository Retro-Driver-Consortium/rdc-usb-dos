# The enhanced mode legs on xHCI and UHCI (task 7.11-R)

Task 7.11 (done; `docs/testing/dos-w3-xhci.md`) and its reading, task 7.11-R;
issue 0020; design record 0010, section 20.9. This record is a skeleton: no
reading has been made. It states what the reading will settle and how it will be
read, and records nothing as tested.

## What the reading settles

- That with the rig's default on the emulator's xHCI, the USB keyboard attached after the
  emulator's firmware has finished, the Windows 3.0 leg (`W3`, 16 MB) and the
  Windows 3.1 leg (`W1`, 32 MB) of the guest batch's `enh` kind reach Program
  Manager, the driver's log holds the `1605h` stop and the `1606h` restart, and
  DOS serves USB again after Windows' exit, at the final build of the branch that
  carries task 7.11.
- That on UHCI with the keyboard at boot, as before, both legs pass as they did at
  the core 0.43 pin.
- That `--leg W3 --hc xhci --bios-kbd` still shows the stop of issue 0020. It is
  read as the expected stop, not as a pass, and keeps the cause outside the
  driver.
- That the no-driver control with the keyboard attached after boot reaches
  Program Manager, so that the order of the keyboard's attachment, not the
  driver, is what differs.
- Not settled here: a real machine. A reading on a bench machine, a USB keyboard
  present at power-on and Windows 3.0 in enhanced mode with `RDCUDOS.SYS`, is
  owed under the same task. Nor live controller service in Windows, which stays
  closed under question 1127, or the cause of the stop in the emulator.

## How it will be read

- Images: the normal kit of the final build of the branch that carries task 7.11;
  the record names the build, the emulator's version and the rig's system
  management mode setting (`docs/testing/dos-w3-xhci.md` gives its meanings).
  The expected stop is read with the diagnostic pair of the same commit
  (`--transfer-test`), whose shell writes a line at each broadcast before it does
  anything: only there does a missing `1606h` line say that none came.
- Legs, MS-DOS 6.22: `--leg W3 --hc xhci` and `--leg W1 --hc xhci` (the rig's
  default attaches the keyboard after boot); `--leg W3 --hc uhci` and
  `--leg W1 --hc uhci` (the keyboard at boot).
- The comparison of the order alone, each with `--smm off`, since the rig's
  `--smm auto` takes that mode out only where the keyboard is there at boot:
  `--leg W3 --hc xhci --bios-kbd --smm off` (the expected stop),
  `--leg W3 --hc xhci --smm off` (the same with the keyboard after boot) and
  `--leg W3 --hc xhci --no-driver --smm off` (the control, the keyboard after
  boot). The result's `machine` entry has the setting and where the keyboard
  was attached.
- Each leg is to show Program Manager's witness, the offer in the state Running
  and a clean release, the driver's `1605h` and `1606h` lines and the USB
  keyboard and stick in DOS afterwards. The control has no driver lines.
- The expected stop passes as that stop: the DOS prompt back by itself, Program
  Manager's witness empty and no `1606h` line of the driver, each a check of its
  own. A start that reaches Program Manager fails it.

## Readings

None yet.
