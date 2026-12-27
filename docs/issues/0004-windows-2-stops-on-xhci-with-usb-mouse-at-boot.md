# 0004 - On xHCI, Windows 2.03 stops while it starts when a USB mouse was present at boot

**State:** closed as not the driver's (the roadmap's question 88, which answers question 75). The cause is traced and is the emulator firmware's (`docs/testing/dos-host-win2-xhci-trace.md`); seen in QEMU with SeaBIOS only. Nothing was changed in the driver. `docs/using/dos-driver-limits.md` has a line for people who run the driver in QEMU, and the guest tests start QEMU with `-machine smm=off` for an xHCI with a USB keyboard or mouse at boot (`docs/testing/test-plan.md`, "Emulators"; `tests/dos-host/hostrun.py`, `smm_rule`). Not read on a machine with an xHCI.

## What was observed

MS-DOS 6.22 with Windows 2.03 as Setup installed it, `RDCUDOS.SYS` loaded, a USB keyboard and a USB mouse on an xHCI from boot. `WIN` clears the screen to one colour and the machine stops: no key is taken, and the driver's timer entry is no longer called (its count in the log stops). On `qemu-xhci` and on `nec-usb-xhci`.

The same disk, the same controller, as first read:

| The machine | Windows 2.03 |
|---|---|
| The driver, a USB keyboard and a USB mouse at boot | stops while starting |
| The driver, a USB keyboard at boot, the USB mouse plugged in at the prompt | starts; the keyboard, the sticks and the rest as on UHCI |
| The driver, USB sticks only | starts |
| No driver, a USB keyboard and a USB mouse at boot (SeaBIOS serves them) | starts |

On `piix3-usb-uhci` and `pci-ohci` Windows 2.03 starts with the driver and a USB mouse present at boot.

Windows 1.04 on xHCI with a USB keyboard and mouse does not start with the driver or without it (`docs/testing/winusb-1.2-baseline.md`, finding 7, found the same for WINUSB and for no driver); it fits the cause below and was not read again.

## On what

`RDCUDOS.SYS` and `RDCUCORE.BIN` of `dev` at `003d405`, in QEMU 11.1.0 with its SeaBIOS; emulator readings, each read once (`docs/testing/dos-host-windows-1-2.md`). Read since with a DOS mouse driver in Windows' place: MS-DOS 6.22, `qemu-xhci`, the USB keyboard and mouse present at boot, CuteMouse loaded at the prompt (`tests/dos-host/hostrun.py --part 7`, the build of `b0c2fe2`): the machine goes on, 33 of 40 checks, the seven that failed being the mouse's motion and buttons, dead as the roadmap's question 70 has it. Traced on the build of `e2dfe2a`, the same QEMU.

## Where it comes from

Traced (`docs/testing/dos-host-win2-xhci-trace.md`), in QEMU's monitor, its log of interrupts and of the code it translates, and its trace of device writes:

- **SeaBIOS goes on polling the USB keyboard and mouse it found on an xHCI at boot,** at every timer tick, after the driver has taken the controller and with no driver at all. Its xHCI code is 32-bit, and from 16-bit code it reaches it through system management mode: a write of `B5h` to port `B2h`, in and out, twice a device, every tick. (Its UHCI, OHCI and EHCI polling is 16-bit code and enters no such mode.)
- **Windows 2.03 sets graphics mode `10h` as it starts,** and the video BIOS clears the video memory from `A0000h` to `AFFFFh`. SeaBIOS's system management handler starts at `A8000h`, the same address, seen only in that mode.
- **At the first tick after the clear QEMU runs the video memory there, not the handler.** The processor is then in system management mode for good, at `CS=a000`, running the cleared screen's zeros round the segment, with the timer interrupt in service: the machine as observed. QEMU's own view of the handler's memory is right (its monitor shows the handler at `A8000h` in that mode); what it translated and ran after the entry was the video memory, which it had just written. This is QEMU emulating the processor itself (no hardware virtualisation), version 11.1.0.
- **It needs neither the driver nor Windows nor a mouse.** With the trace on (which makes the clear slower) the same machine stops with no driver loaded, and with the driver and the mouse plugged in at the prompt. Without a trace, a test program that sets mode `10h` and mode `03h` a hundred times stops the machine after one pair with no driver and after five with it; on UHCI, with USB sticks only, and with QEMU started with `-machine smm=off`, all hundred are made and Windows 2.03 starts, with the driver and a USB keyboard and mouse at boot on xHCI.
- **Why the first readings split as they did** (stopped with the driver and the mouse at boot, started without the driver or with the mouse plugged in later) was not established; it is a matter of whether a tick has come due when the clear ends.

What was supposed before is not it: the call that enables the BIOS's pointing device (INT 15h `C2h`), and everything Windows 2.03's mouse driver does, come after the mode is set; the machine has stopped by then. That driver's calls were read all the same and are in the test record and in issue 0003.

## What could be done

As put to the maintainers, who chose (a) with the line of (b) (the roadmap's question 88). Nothing was changed in the driver.

- (a) Closed as the emulator's: readings of Windows 1 and 2 on QEMU's xHCI with a USB keyboard or mouse at boot are made with `-machine smm=off`, said in the test plan. Recommended.
- (b) (a), and a line in the user documents for people who run the driver in QEMU.
- (c) Kept open until the same start is read on a machine with an xHCI, whose BIOS and processor are not these.

The earlier option (b), the driver answering INT 15h `C2h` itself, is question 70's and stays there: it would not have helped here, since SeaBIOS polls from its timer handler whatever the pointing device's calls do.
