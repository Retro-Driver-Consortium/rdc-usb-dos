# rdc-usb-class-drivers' HID core at WINUSB's parity, read in QEMU

Design record 0002, section 4.21: `src/dos/class.commit` on rdc-usb-class-drivers' `172b494` (its HID core at WINUSB's parity, its record 0005, sections 10 to 10.8: the touchpad file `src/hid/rdcuhdtp.c`, the parser's refusals, the pen's eraser, the boot mouse's wheel byte, relative values read as signed, Print Screen not repeated), `rdcuhdtp` in both builds' list of the HID core's files, `src/dos/core.commit` on rdc-usb-core's `18a3075` as before. **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read, and no touchpad: QEMU offers none.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/clspin` at `5408828` (on `dev` at `88688c1`), by `scripts\build.ps1 -Target src`, no warning, no unresolved name at the link: `RDCUDOS.SYS` 29,440 bytes, `05ae16959e024b6111498f8281ec185c567a8d9faa3b0ab299f296920c7be9f1`, byte for byte as at the pin before (`docs/testing/dos-host-contract-0.3.md`); `RDCUCORE.BIN` 158,928 bytes, `a646ba211449b03db166369b83ef00cf13d20b5971d1acb41037fafeb47d2071` (149,412 at the pin before); the test build's `RDCUCORE.BIN` 158,980 bytes, `67f4270492675d51f691f9df27f90b08ea5533f7ab258aaa0afe37fac01c180f`; the contract's version `00000003` at `+44` of both images; no C runtime module in the image's map; `RDCUMOUS.DRV` 2,534 bytes and `RDCUWHL.EXE` 7,618, as before |
| rdc-usb-core, rdc-usb-class-drivers | Commits `18a307584e86feb108110165d55b63cde943c61d` and `172b494a0560e408447dfb80b38b1a24ec9e41f6`, plain checkouts at those commits, compiled unmodified |
| The checks | `pitmodel` 14,300 checks, `irqmodel` 167, `keymodel` 146, the arithmetic helpers' `ar32` 102,236 and `ar16` 9,136, each 0 failures; `python scripts/arrival/dosranges.py check` 0 failures (366 ranges, 218 edits) and its self-test 0 failures; `python scripts/arrival/arrival.py check`: 73 files, 0 differences, the exact comparison 0 differences; the import check's self-tests 0 cases not as expected, the import check of `out\win` (2 binaries) 0 failures |
| The test scripts | `tests/dos-host/hostrun.py --part 4 --bios-disk` and `--part 7`, each on a qcow2 overlay over the base image, deleted with the stick when the reading was written down |

The Linux build was not run for this change.

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, `piix3-usb-uhci`. MS-DOS 6.22 with HIMEM alone (`--mem raw`), `DEVICE=`, the base image of `docs/testing/winusb-1.2-baseline.md`.

## A keyboard, a hub with a mouse, and a stick

`hostrun.py --part 4 --hc uhci --bios-disk`: a `usb-kbd` on root port 1, a `usb-hub` on root port 2 with a `usb-mouse` on its port 1 and a `usb-storage` stick on its port 2, the stick with a FAT partition holding a file, which SeaBIOS numbers and DOS gives D:.

| What | As read |
|---|---|
| Enumeration | The keyboard at 1 (`usbnt: device 0: keyboard`), the hub at 2, the mouse at 2.1 (`usbnt: device 2: mouse, 5 buttons, wheel`), the stick at 2.2; the figures line `hid: 1 keyboard(s), 1 pointer(s)` |
| The stick | `DIR D:` after the take-over: the volume `RDCUSTIC` and its file `RDCUSTCK.TXT`, 46 bytes; the image's figures: INT 13h transfers 65, errors 0 |
| DOS | `DIR`, a copy of `RDCUCORE.BIN` on C: compared by `FC /B` (no differences), `MEM` |
| Unplugged and plugged | The mouse behind the hub and the keyboard at its root port each unplugged through QMP, seen gone, plugged again and enumerated again; `DIR` after it |
| The warm restart | The banner, UHCI found again, the keyboard, the hub, the mouse and the stick enumerated again, `DIR` and `MEM` |
| The core | The heap at the boot wait 106,928 of 262,144 bytes, DMA pages 41 of 192; no breach of the waits, the work stack's bottom intact |
| Checks | 32 of 32 |

The keys of this part go to the PS/2 keyboard (the USB keyboard bound to a second display, the script's default); the USB keyboard's typing is read by part 7.

## The mouse, with the keyboard typing

`hostrun.py --part 7 --hc uhci`: a `usb-kbd` on the first port and a `usb-mouse` on the second, every command typed on the USB keyboard, the driver's own INT 33h provider read by `MREAD.COM` (`tests/dos-host/m33read.asm`).

| What | As read |
|---|---|
| The reset | `M33 RESET AX=FFFF BX=0002`; position 0140h, 0064h |
| Motion right and down | `X=0168 Y=007C MX=0028 MY=0018` |
| Motion left and up | `X=0140 Y=0064 MX=FFD8 MY=FFE8`: -40, -24, as at the pins before |
| The buttons | Left held `B=0001`, right held `B=0002`, let go `B=0000`; a click between two calls one press and one release (functions `05h` and `06h`) |
| The wheel | One notch: three Up key strokes through the keyboard controller |
| Unplugged and plugged | The pointer gone in the log, attached again by the HID core, motion right and down seen after it (`MX=0028 MY=0018`) |
| The provider | The shell's mouse flags `1000` (reset by the reader); no byte to the auxiliary port (`D3h`) in QEMU's trace of the keyboard controller |
| The image's figures | Key events 202 down and 202 up, pointer events 31, bytes queued for the keyboard controller 416, most held 11, queue full 0 |
| Checks | 42 of 42, no exception |

So the keyboard, the mouse and the stick read as at the pin before, with the HID core's parity changes built in.

## What was not read

A touchpad, on any path: QEMU has no USB touchpad; the two ways of reading one are design record 0003, section 6.9, "How it is read", and the gestures' own tests are rdc-usb-class-drivers' (its `tests/host/rdcuhdtg.c`). A boot mouse's fourth byte as the wheel, a pen's eraser, a descriptor the parser refuses, and Print Screen held: QEMU's devices give none of them. OHCI, EHCI and xHCI, FreeDOS 1.4, APM, the Windows hand-over and the Windows 3.x mouse driver, not read for this change. No machine.
