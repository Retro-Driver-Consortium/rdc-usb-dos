# DOS USB serial bridges in QEMU

What was read for design record 0016, section 13.8 (step 4): QEMU's
`usb-serial` (an FT232, `0403:6001`) through the bridge row and INT 14h, on
MS-DOS 6.22 and FreeDOS 1.4, with step 2b's regression legs. These are
emulator readings, each leg read once (single readings).

## What was read

| Item | As read |
|---|---|
| Driver files | Built by `scripts/build.ps1 -Target src` from `cc0655165e35259f9dea23090f06743b9dbbdf5b` (the build ended with exit 0); the later commits of the branch change no driver file |
| `RDCUDOS.SYS` | SHA-256 `f0160034d69995f0d22ea2fd94799ea45a0b5692d4f73ebbc9fb5c010b78cc15` |
| `RDCUCORE.BIN` | SHA-256 `6016d32d9005f2f62d79ae7c8d15e347d0237ceabb3f889d5242999044fa2424`, API 0.8 |
| `RDCUTRDO.EXE` | SHA-256 `160284bafd1d899f7622d26458a9eda3ce769ddac9c186d6720e6e6b5c8ab7eb` |
| rdc-usb-core | `9c407d0c776d7a483cfdfa2f4e32b4aed5f8dd01` |
| rdc-usb-function-drivers | `1c21f9dfda9ca5b8ddeea3ac2cc36dd0858a5864` |
| Rigs | `tests/dos-host/serrun.py` and `sertest.asm` at `803d5a2c` for the serial legs; `hostrun.py` and `toolrun.py` at `88e7de57` for the others |
| Emulator | QEMU on the second build box, one guest a leg |

## The serial legs

| Leg | System, controller | Switches | Checks passed |
|---|---|---|---|
| ser-ms-uhci | MS-DOS 6.22, UHCI | none | 11 of 11 |
| ser-fd-xhci | FreeDOS 1.4, xHCI | none | 11 of 11 |
| ser-ms-xhci-noser | MS-DOS 6.22, xHCI | `/NOSER` | 10 of 10; the `RDCUXFER /LIST` check not run (an API 0.8 image) |
| ser-fd-uhci-com3 | FreeDOS 1.4, UHCI | `/COM:3` | 9 of 9 |

Read in each leg without `/NOSER`: the loading line (`as COM2 COM3`, or
`as COM3 COM4` with `/COM:3`), the log's line
`dos: serial: FTDI 0403:6001 port 0 (COM2)` (`COM3` with `/COM:3`), and a
line each way through INT 14h in BIOS mode, equal on both sides; without
`/COM:3`, also a line each way in FOSSIL mode, and `SERTEST B 0`'s line in
the file of QEMU's own COM1 (a call for a port not the driver's goes on to
the handler found). With `/NOSER`: no loading line and no serial line in the
log, INT 14h's vector in segment F000h, COM2 refused by the BIOS, nothing on
the device's socket. Every command was read typed on the USB keyboard from
its capture (the typed command line that starts the legs' batch file;
the commands inside the batch are run by DOS), and QEMU stopped cleanly.

The table is the second run. A first run of the four legs with the rig at
`88e7de57` failed "socket exchange completed" in all four legs and "COM1
sends through the BIOS handler" in ser-ms-uhci and ser-fd-xhci; every
other check passed. The COM1 report had been redirected to `COM1.TXT`,
which DOS opens as the COM1 device (QEMU's COM1 file held the report after
the test line). For the socket, the accepted connection kept the
listener's 30 s time-out, and QEMU's close at quit can arrive on Windows as
a reset; which of the two ended each first-run exchange was not recorded.
`803d5a2c` changed both, and the second run passed.

## The regression legs

| Leg | System, controller | Result |
|---|---|---|
| p6-ms-uhci, p6-fd-xhci | `hostrun.py --part 6`, MS-DOS 6.22 over UHCI, FreeDOS 1.4 over xHCI | 37 of 37 each |
| p7-ms-uhci, p7-fd-xhci | `hostrun.py --part 7`, the same | 42 of 42 each |
| tool-ms-uhci, tool-fd-xhci | `toolrun.py`, the same | no failure, 13 events each |

Not read: PL2303, CP210x and CH34x devices (QEMU has no model of them; their
host vectors and binding tests are the build's), a port on Windows 3.x, and
the longest interval with interrupts off (task 1.14).
