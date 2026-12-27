# 0003 - Windows 2.03's pointer does not follow a USB mouse; Windows 1.04 shows no pointer

**State:** open. For Windows 2.03 a change is built and read (design record 0003, section 6.4; `docs/testing/dos-host-packets-beside-mailbox.md`), adopted for the work and open to the maintainers: the pointer follows a USB mouse plugged in after the BIOS's own search, and, since the driver answers the BIOS's pointing device calls (design record 0003, section 6.6; roadmap task 5.2), a USB mouse present at boot too. Windows 1.04 is as it was. What D14 (the mouse on Windows 1 and 2 through the INT 33h calls only, no file of Windows changed) gives a user of Windows itself is the question (the roadmap's question 74).

## What was observed

Windows 2.03 and Windows 1.04, each as its Setup installed it on MS-DOS 6.22 with "Microsoft Mouse (Bus or Serial)" chosen, no file of Windows changed, started above `RDCUDOS.SYS` with a USB keyboard, a USB mouse and two USB sticks.

- **Windows 2.03:** the pointer is drawn and does not move when the USB mouse moves, whether the mouse was present at boot or plugged in at the prompt. The machine's PS/2 mouse moves it (where SeaBIOS found no USB mouse at boot), with the driver loaded and on the bare machine without it.
- **Windows 1.04:** no pointer is drawn, with the driver or on the bare machine without it.
- **The DOS mouse interface is there under Windows 2.03:** a DOS program started from Windows 2.03 (`MREAD.COM`, writing into a file) got the driver's INT 33h provider: reset answered `FFFFh` with two buttons, and the position and the counters carried the motion the USB mouse had made while Windows ran (240 and 128 counts for the two motions made). So D14's INT 33h calls reach a DOS program started from Windows; Windows' own pointer is another matter.
- The keyboard, the sticks and the wheel as cursor keys worked in both (`docs/testing/dos-host-windows-1-2.md`).

## On what

`RDCUDOS.SYS` and `RDCUCORE.BIN` of `dev` at `003d405`, in QEMU 11.1.0 with its SeaBIOS, QEMU's `piix3-usb-uhci`, `pci-ohci` and `qemu-xhci`, the baseline's Windows guests; emulator readings, each read once, the pictures read by eye.

## Where it comes from

First read from the driver's own flags while Windows ran, then from the calls themselves, logged by a resident test program (`docs/testing/dos-host-win2-xhci-trace.md`):

- **Windows 2.03's mouse driver quiets and resets INT 33h, then takes the mouse from the BIOS's pointing device.** Its calls as Windows starts, nine in all and none after: INT 33h `14h` and `00h`; then INT 15h `C205h`, `C201h`, `C203h`, `C207h` (a handler of its own), `C200h` (enable), `C206h`, `C202h`. It never asks INT 33h for a position and sets no INT 33h event handler.
- **The reset turns the packets off.** From the first reset of its INT 33h provider the driver puts a USB mouse's motion into the provider's mailbox and writes nothing to the keyboard controller: in `ps2_flush` the mailbox's branch comes before the packets' (WINUSB's lines, `platdos.c` 533-551, as they arrived). So the BIOS's pointing device, which Windows did enable, never gets the USB mouse's packets (no byte was written with `D3h`).
- **The same order catches a DOS mouse driver** loaded after any program has reset the provider: read with CuteMouse on the build before the change, which then gets no motion and no button.
- In WINUSB the mailbox's flag is also cleared and set by its own Windows mouse driver through its programming interface (`winstor.asm` 936-948); on Windows 1 and 2 that driver is linked into Windows' own files, the part D14 leaves out.
- **Windows 1.04** makes neither call (the flags stay `0000`): its mouse driver as installed looks for a bus or a serial mouse only.

## What was done

Option (b), as an experiment that held (design record 0003, section 6.4): while the BIOS's pointing device is enabled the packets are written as well as the mailbox filled. Read (`docs/testing/dos-host-packets-beside-mailbox.md`, emulator readings, each once): Windows 2.03's pointer follows a USB mouse plugged in at the prompt, on UHCI, OHCI and xHCI, exactly as it follows the PS/2 mouse (the same picture for the same motion), and a click of the left button opens a menu; a DOS program started from Windows 2.03 still reads the motion from INT 33h, counted once; a DOS mouse driver loaded after a program's reset of the provider gets the mouse; the earlier mouse readings in DOS are as they were. A USB mouse present at boot was not helped by this change (question 70, the BIOS's); the driver's answers to the BIOS's pointing device calls (design record 0003, section 6.6) came after it and help that case too. Windows 1.04 draws no pointer as before.

## What could be done

For the maintainers; (b) is adopted for the work and can be taken out again.

- (a) As it was: on Windows 1 and 2 a USB mouse serves DOS programs through INT 33h, and Windows' own pointer needs a mouse Windows drives itself. Written in the user documents.
- (b) While the BIOS's pointing device is enabled (`CBF_AUXBIOS`), the packets are written as well as the mailbox filled: two departures from WINUSB after arrival. As built. Recommended.
- (c) The provider calls the event handler a client set with function `0Ch` (WINUSB's provider stores it and never calls it): no help here, since Windows 2.03's mouse driver sets none.
- (d) Windows 1.04: nothing short of a Windows mouse driver, which D14 rules out.
