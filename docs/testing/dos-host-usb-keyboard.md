# The DOS host's USB keyboard, read in QEMU

What RDCUDOS.SYS and RDCUCORE.BIN of design record 0003 do with a USB keyboard on MS-DOS 6.22 and FreeDOS 1.4: rdc-usb-class-drivers' HID core, built into the image, attaches QEMU's `usb-kbd` on QEMU's UHCI, OHCI, EHCI and xHCI, and the keys typed on it reach DOS through the keyboard controller as WINUSB sends them. Every reading here is an emulator reading, each configuration read once unless it says otherwise; nothing was read on a machine. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-hid` at `c03796a` (record 0003 at `bba0f9c`, the code at `c4e4632`, the pacing of key events at `c03796a`): `RDCUDOS.SYS` 20,944 bytes, SHA-256 `6594348ffc215accd5faf808b43caf306382bd0a5d7167c2f39f2a5124fdab32`, its resident part 8,395 bytes (8,185 at the branch's parent `de19f83`); `RDCUCORE.BIN` 117,668 bytes, `1aec7d8bdd78a08b1cd562fac417f8f9e3eb3bfd48210811c4804de6dcaca64a` (104,372 at the parent); the test build's image (`RdcUsbOhciOutPackets`, used on OHCI as in the fourth milestone) 117,720 bytes, `207cb4f01590ecb2ac464fc61c99c2aae6396f41a8f80324d375ecfcb1c42fb9` |
| The build before the pacing | `c4e4632`: `RDCUCORE.BIN` 117,176 bytes, `d7e943f94a7520691a26809b76eef4b2d3dc2d1d2bc7261489d6259e5e576268`; the readings of "Before the key events were paced", below |
| rdc-usb-core | Commit `3daf9d1ba44433c23dd98f124872a3025c5aeb5d` (`src/dos/core.commit`), compiled unmodified from the sibling checkout |
| rdc-usb-class-drivers | Commit `3aaa20805f0b243dbcd5dec085913f00b4aa4e64` (`src/dos/class.commit`): its `src/storage/usbmsc.c` and its `src/hid/usbhid.c` and `hidparse.c`, compiled unmodified from the sibling checkout |
| Build | `scripts\build.ps1 -Target src` with Open Watcom 2 (D32) and NASM, WINUSB's options for its core image: no warning; no library linked. The PIT clock's model test: 14,300 checks, 0 failures |
| Checks | `scripts/arrival/dosranges.py check`: 6 source files, 257 ranges, 91 edits, 0 failures (its self-test 0 failures); `scripts/arrival/arrival.py check`: 73 files, 0 differences |

## The emulator and the guests

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`. The runs went two at a time, beside other QEMU processes on the same host, which was busy throughout; a run's figures include whatever its host thread lost, and none is a machine's figure. The guests are the installed disks of the baseline reading (`docs/testing/winusb-1.2-baseline.md`), each copied before use, with the third milestone's start files ("raw": the XMS driver alone; "VCPI": EMM386 or JEMM386; "high": the same with `DEVICEHIGH=`).

The keyboard is QEMU's `usb-kbd`, a boot keyboard, with QEMU's packet capture of it (its `pcap` property). It is not bound to a display, so QEMU sends the keys of QMP's `send-key` to it once the guest has set it up; the machine's PS/2 keyboard is present and receives none of them while the USB keyboard is plugged in. The controllers: `piix3-usb-uhci`; `pci-ohci`; `usb-ehci` alone, where the keyboard is on a root port at high speed (QEMU's `usb-hub` is a full-speed device, which EHCI alone does not take); ICH9's EHCI with its three UHCI companions, where QEMU's keyboard, a device that runs at high speed, stayed on the EHCI itself (no keyboard was read on a companion); `qemu-xhci` with 6 USB 2.0 and 4 USB 3.0 ports. "hub" is the keyboard behind a `usb-hub` on a root port.

## What each run did

`tests/dos-host/hostrun.py --part 6`. After the guest's prompt, with every key sent by QMP and each line checked both on the text screen and by the image's own count of key events in its log (port `E9h`), which a key that reached DOS through the PS/2 keyboard does not add to:

1. the log: the driver's banner, the self-test passed, the HID core's line that it attached a keyboard, no exception;
2. `ECHO USB:KBD.OK-1` and `DIR C:\RDCU\RDCUDOS.SYS` typed at the prompt (shifted characters among them), shown and answered, 38 and 50 key events logged for the 38 and 50 sent;
3. `COPY CON C:\RDCU\K.TXT`, a line, Ctrl+Z, Enter (DOS inside a function, where only the INT 16h hook polls): the prompt back, 82 key events of 82, and the file, read from the disk image after QEMU had closed it, holding the line;
4. `EDIT C:\RDCU\E.TXT` (MS-DOS's EDIT, FreeDOS's Edit: programs that read the keyboard BIOS): four letters typed and shown, Alt+F, X, N: the prompt back;
5. the key R held 2,000 ms at the prompt: its repeats counted on the screen and in the log, one release logged; Ctrl+C;
6. Caps Lock, Num Lock, Scroll Lock, each pressed once, 2.5 s apart; `ECHO capsq` typed in small letters and shown in capitals; the three keys again. Each change of the BIOS's lock state given to the core is a line of the log; after QEMU had closed the packet capture, the keyboard's output reports (SET_REPORT, one byte) were read from it and compared with those lines in order;
7. `PAUSE`, then Ctrl+Pause: `^C` and the prompt, usage `48h` in the log;
8. the keyboard unplugged (`device_del`): the device gone in the log; a line typed then, which QEMU sends to the PS/2 keyboard: shown and answered, no key event logged; a keyboard plugged in at the same port (`device_add`): attached by the HID core; a line typed, every key event logged;
9. Ctrl+Alt+Del sent to the USB keyboard: the driver's banner a second time, the prompt, a line typed, every key event logged;
10. the image's figures: the keyboard controller's queue never full, the ring of waiting key events never full.

36 checks a run.

## The readings

| System | Start files | Controller | The keyboard, as the image found it | Checks passed | R held 2 s: on the screen, presses logged | Output reports in the capture | Key events that waited, most at once | The driver in `MEM /C` | The shell's timer calls: longest, of 5 ms or longer |
|---|---|---|---|---|---|---|---|---|---|
| FreeDOS 1.4 | raw | `piix3-usb-uhci` | UHCI port 1, full speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 | 10, 3 | 8,416 | 4,173 us, 0 |
| MS-DOS 6.22 | raw | `piix3-usb-uhci` | UHCI port 1, full speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 | 5, 1 | 8,512 | 7,826 us, 2 |
| FreeDOS 1.4 | raw | `pci-ohci` | OHCI port 1, full speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 | 10, 3 | 8,416 | 13,867 us, 4 |
| MS-DOS 6.22 (traced) | raw | `pci-ohci` | OHCI port 1, full speed | 35 of 35 | 47, 47 | 0 2 3 7 5 4 0 | not in the log (the line cut) | 8,512 | 7,568 us, 2 |
| MS-DOS 6.22 (traced) | raw | `pci-ohci` | OHCI port 1, full speed | 35 of 35 | 47, 47 | 0 2 3 7 5 4 0 | not in the log (the line cut) | 8,512 | 9,590 us, 3 |
| FreeDOS 1.4 | raw | `usb-ehci` | EHCI port 1, high speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 | 11, 3 | 8,416 | 8,751 us, 2 |
| MS-DOS 6.22 | raw | `usb-ehci` | EHCI port 1, high speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 | 8, 2 | 8,512 | 5,577 us, 1 |
| MS-DOS 6.22 | high | ICH9 | EHCI port 1, high speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 | 10, 2 | 8,544 (upper) | 11,869 us, 5 |
| MS-DOS 6.22 | VCPI | `piix3-usb-uhci`, hub | UHCI port 1.1, full speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 | 9, 2 | 8,512 | 10,430 us, 5 |
| FreeDOS 1.4 | raw | `qemu-xhci` | xHCI port 6, high speed | 36 of 36 | 47, 47 | 0 2 3 7 5 4 0 | 3, 2 | 8,416 | 9,288 us, 2 |
| MS-DOS 6.22 (traced) | raw | `qemu-xhci` | xHCI port 6, high speed | 35 of 35 | 47, 47 | 0 2 3 7 5 4 0 | not in the log (the line cut) | 8,512 | 7,254 us, 1 |
| MS-DOS 6.22 (traced) | raw | `qemu-xhci` | xHCI port 6, high speed | 35 of 35 | 47, 47 | 0 2 3 7 5 4 0 | not in the log (the line cut) | 8,512 | 4,021 us, 0 |

12 readings, 428 of 428 checks passed. The four rows marked "traced" are the readings made with QEMU's trace of the keyboard controller, of the image before its figures line was split in two (35 checks a run, without the ring's check; "Before the key events were paced", below); every other row is one reading of the build at `c03796a`.

In every reading of the table:

- the image logged exactly the key events sent for each line typed on the USB keyboard (38, 50, 82, 22, 30 and 28 of them), and none for the line typed while it was unplugged;
- the key held 2,000 ms gave 47 presses on the screen and 47 in the log, with one release: the first press and 46 repeats in the 1,500 ms after the HID core's 500 ms delay, about 30 a second, the core's default, at the prompt, where DOS's own wait for a key polls the driver;
- the keyboard's output reports in the capture were 0, 2, 3, 7, 5, 4, 0: the lock state at its attach (SeaBIOS leaves Num Lock off), then Caps Lock, Num Lock and Scroll Lock set one after the other and cleared one after the other (num 1, caps 2, scroll 4), equal in order to the lock states the image logged as given to the core; the keyboard plugged in again got the state 0 at its attach, and again after the restart;
- Ctrl+Pause at `PAUSE` gave `^C` and the prompt;
- Ctrl+Alt+Del sent to the USB keyboard restarted the guest, and the driver loaded and served the keyboard again.

## Before the key events were paced

At `c4e4632` every key event was handed to the BIOS as it came, as WINUSB does. Eleven readings on MS-DOS 6.22 and three on FreeDOS 1.4 were made of that build (35 checks a run; raw; UHCI, OHCI and xHCI, the keyboard on a root port):

- FreeDOS 1.4, UHCI, OHCI, xHCI: 35 of 35 each.
- MS-DOS 6.22: seven readings 35 of 35 (UHCI once, OHCI twice, xHCI four times). In four (OHCI three times, xHCI once; the xHCI one was stopped before its end) EDIT opened its File menu at Alt+F and then took none of the keys sent in the next seconds (X, N, Enter, the held R, Ctrl+C); the status line showed the help of the menu's first entry throughout. Much later a letter was taken again (O, from the `ECHO` line of step 6, opened the Open box), so the steps after it failed too: 30 of 35.
- In all of them the image logged every key event. Two of the four, both on OHCI, were made with QEMU's trace of the keyboard controller's ports (`--trace-kbc`): each byte was written once with command `D2h` and read once from port 60h by the BIOS, in order, the codes of Alt, F, their releases, X, N and Enter among them. So no byte was lost on the way to the BIOS; SeaBIOS's log shows no message about the keyboard.
- With the trace's times (four readings): in the three that passed, the code of F was written 54 or 55 ms after the code of Alt, one poll later; in the one that failed, 1 ms after it, both read in one call of the image. FreeDOS's Edit took the same keys in its three readings; whether Alt and F came 1 ms apart in any of them was not read.
- After the change (record 0003, section 3, change 8; the image as at `c03796a` but for its figures still in one log line, 117,632 bytes, `f77d9c80b9182b15d690f0b95db4f6b1082662dd7ecfb10daccac63670faae74`), MS-DOS 6.22 on OHCI and on xHCI were read twice each with the trace: 35 of 35 each, the code of F 55 and 54 ms after the code of Alt in the two looked at; and the readings of the table above, four of them on MS-DOS 6.22, EDIT left in each.

This is a correlation in these readings and not an explanation: why EDIT stops taking keys was not found, and that the pacing cures it is supported only by the readings after it not showing it.

## What else was seen

- **The PS/2 keyboard beside it.** While the USB keyboard was unplugged, the line typed reached DOS through the machine's PS/2 keyboard and the image logged no key event, in every reading: the keyboard controller's own keyboard is left working beside the driver (roadmap task 2.8), on QEMU's controller.
- **Speed and place.** QEMU's keyboard ran at high speed on `usb-ehci`, on ICH9's EHCI and on a USB 2.0 port of `qemu-xhci` (root port 6), at full speed on UHCI and OHCI and behind the hub on UHCI (port 1.1). No reading had a keyboard behind a hub on xHCI or on a companion controller.
- **The pacing.** 3 to 11 key events a run waited for the 8 ms gap, at most 3 at once; the ring of 64 was never full, and the keyboard controller's queue never full.
- **The repeat where only the timer tick polls.** In the readings before the pacing where EDIT had stopped taking keys, the R held 2 s was polled by the timer tick alone: 27 presses logged, the first and 26 repeats in 1,500 ms, about 17 a second, the tick coming 18.2 times a second (record 0003, section 2, "How often a key is seen").
- **The driver's size as DOS gives it** (`MEM /C`): 8,416 bytes on FreeDOS 1.4, 8,512 on MS-DOS 6.22, 8,544 loaded high on MS-DOS 6.22.
- **The banner** still names the fourth milestone; it is a draft line, held by the range map, and was left.
- **The earlier parts read again with this build,** once each: `--part 5 --hc ehci --scenario main` on FreeDOS 1.4, raw (the fourth milestone's sticks, copies and restart): 52 of 52 checks. `--part 4 --hc uhci` on MS-DOS 6.22, VCPI (a keyboard bound away from QMP's keys, a hub with a mouse behind it, a stick): 24 of 31; the seven that did not pass are the banner's and the six of the warm restart that find the second boot by it, since part 4 still looks for the third milestone's banner, which the fourth milestone changed before this branch; its screens and log show the second boot, the HID core attaching the keyboard three times (at boot, after the script's unplug and plug, after the restart) and the mouse ("mouse, 5 buttons, wheel"), 1 keyboard and 1 pointer in the figures, no key event and no pointer event (the script moves no mouse).

## What was not read

- A machine: every reading is QEMU's. A real keyboard controller's answer to command `D2h`, a machine with no keyboard controller, a BIOS that emulates a PS/2 keyboard from a USB one in SMM and its hand-over, the BIOS's wait for a PS/2 keyboard that is not there at each lock key.
- A keyboard in report protocol only, a keyboard with a report id on its output report, a composite keyboard with consumer keys: QEMU's keyboard is a boot keyboard.
- Two USB keyboards at once (the modifier count across keyboards, the lights on both).
- Print Screen, Pause without Ctrl, the keys of the Japanese and other layouts in the table, the right-hand modifiers.
- A key held across the take-over from the BIOS; a key held while the keyboard is unplugged, beyond the core's own release of it (rdc-usb-class-drivers' harness read that).
- The 8 ms gap at other values, and typing faster than a program polled only by the timer tick lets through.
- FreeDOS 1.4 with JEMM386 (VCPI, loaded high) and the keyboard behind a hub on xHCI: the readings meant for them were not made, the host being too slow to finish them; MS-DOS 6.22 was read with EMM386 on UHCI behind a hub and loaded high on ICH9. Read since, on a later build: `docs/testing/dos-host-hid-reread.md`.
- Windows 1 to 3 on the driver; another DOS USB driver beside it; MS-DOS 7.x.
- A USB mouse: the HID core attaches it and the host drops its events (record 0003, section 6); the reading of part 4 under "What else was seen" had one plugged in behind a hub.
- xHCI with EMM386 on MS-DOS 6.22: left out, for the stop after HIMEM's line that `docs/testing/dos-host-xhci-interim.md` records and that is being looked at elsewhere.

## Where the run files are

Each run's screens, screendumps, port `E9h` log, QEMU command line, packet captures, traces and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/hostrun.py --part 6`.
