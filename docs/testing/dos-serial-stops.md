# DOS USB serial ports at the stops in QEMU

What was read for design record 0016, section 13.9 (step 5):

- The serial port across an APM suspend made by the test program.
- The serial port across Windows 3.1's start and exit (the stop at `1605h`
  and the start at `1606h`).
- Step 4's serial legs again.
- The regression legs of the hand-over, the restart, the APM suspend, the
  interface and the DOS tool.

All of these are emulator readings. QEMU's `usb-serial` (an FT232, `0403:6001`)
was the device, on MS-DOS 6.22 and FreeDOS 1.4. Each leg's result is a single
reading. The four APM and restart legs were run twice; their second run is the
reading (see below).

## What was read

| Item | As read |
|---|---|
| Driver files | Built by `scripts/build.ps1 -Target src` from `57be01e662c973c2131a58df9737df4318ae51c9` (the build ended with exit 0) |
| `RDCUDOS.SYS` | SHA-256 `f6de560d17aa0f89b9c441b555de868c27edce3ae87e723c89610347f22bdf26` |
| `RDCUCORE.BIN` | SHA-256 `5ca7a7950eb0cce89469481a3ce6160f0153b10a14820f3db1acca443cefcbbf` |
| `RDCUTRDO.EXE` | SHA-256 `160284bafd1d899f7622d26458a9eda3ce769ddac9c186d6720e6e6b5c8ab7eb` |
| `RDCUXFER.EXE` | SHA-256 `ba7421ad94aa58e28c27d37cdbaf43d9205c5d612576ca7bebf757cb96023956` |
| rdc-usb-core | `9c407d0c776d7a483cfdfa2f4e32b4aed5f8dd01` |
| rdc-usb-function-drivers | `1c21f9dfda9ca5b8ddeea3ac2cc36dd0858a5864` |
| Rigs | the rigs of `57be01e6`; for the second run of the four APM and restart legs, the test tree of `7f6888ac` (this branch's merge with the reading rigs' key capture: `apmrun.py`, `rstrun.py` and the `hostrun.py` they import) |
| Emulator | QEMU on a build box, one guest a leg |
| Hashes | the build log lists the first three files' SHA-256 values above (its manifest leaves `RDCUXFER.EXE` out); every leg's log lists all four as the hashes of the staged package, which a leg may not load in full (`RDCUXFER.EXE` is staged only for an API 0.9 `/NOSER` leg) |

## The stop legs

| Leg | System, controller | Checks passed |
|---|---|---|
| ser-ms-uhci-apm | `serrun.py --apm`, MS-DOS 6.22, UHCI | 9 of 9 |
| ser-fd-xhci-apm | `serrun.py --apm`, FreeDOS 1.4, xHCI | 9 of 9 |
| hand-w31-uhci-ser | `readrun.py --scenario handover --serial`, MS-DOS 6.22 with Windows 3.1, UHCI | 32 of 32 |

**The APM legs.** These checks were read:

- `SERTEST S` sent its first line and read the rig's answer.
- It made the suspend itself (INT 15h `5307h`).
- The log showed the controller stopped and started afresh, and the FTDI line
  again on COM2.
- After that, the second line and its own answer passed.
- The rig's socket received both test lines in order.
- QEMU stopped cleanly.

**The hand-over leg.** These checks were read:

- Before Windows: the FTDI line on COM2, `SERTEST B 1`'s round trip and a file
  written on the stick.
- The controllers handed over at `1605h`, then the prompt back after Windows
  left.
- The start asked at `1606h`, and the controllers started afresh.
- After Windows: the USB keyboard and the stick found again (the same letter),
  the FTDI line again on COM2, and the second round trip.
- The file written before Windows compared after it.
- Both serial lines crossed the socket in order.
- No exception was raised, and the queue never filled.

## Step 4's serial legs, again

| Leg | System, controller | Switches | Checks passed |
|---|---|---|---|
| ser-ms-uhci | MS-DOS 6.22, UHCI | none | 11 of 11 |
| ser-fd-xhci | FreeDOS 1.4, xHCI | none | 11 of 11 |
| ser-ms-xhci-noser | MS-DOS 6.22, xHCI | `/NOSER` | 10 of 10; the `RDCUXFER /LIST` check not run (an API 0.8 image) |
| ser-fd-uhci-com3 | FreeDOS 1.4, UHCI | `/COM:3` | 9 of 9 |

## The regression legs

| Leg | Rig, systems and controllers | Result |
|---|---|---|
| p6-ms-uhci, p6-fd-xhci | `hostrun.py --part 6`, MS-DOS 6.22 over UHCI, FreeDOS 1.4 over xHCI | 37 of 37 each |
| p7-ms-uhci, p7-fd-xhci | `hostrun.py --part 7`, the same | 42 of 42 each |
| tool-ms-uhci, tool-fd-xhci | `toolrun.py`, the same | no failure |
| apm-ms-uhci, apm-fd-xhci | `apmrun.py --fake`, the same | 121 of 121; 136 of 136 (second run) |
| rst-ms-uhci, rst-fd-xhci | `rstrun.py`, the same | 67 of 67 each (second run) |

The first run of the four APM and restart legs used the rigs of `57be01e6`.
Every check it ran passed, but the run was unsuccessful: the checks named
"typed on the USB keyboard" could not run. The rig reported them as not run
(27 and 31 of the APM legs' checks, 11 of each restart leg's). Those rigs did
not yet read typed keys from the USB capture as `hostrun.py` does.

The second run used the test tree of `7f6888ac`, whose rigs do, with the same
staged driver files (the same SHA-256 values logged), and every check passed.

## Not read

Not read in this step:

- A late or refused suspend, including a partial stop followed by a start.
- A start given up or owed: Windows refused at `1605h`, or a start the gate
  refused.
- A port on a controller left stuck at a stop (question 1181). That case is
  held by the host models only.
- PL2303, CP210x and CH34x devices.
- A port on Windows 3.x itself.
