# Guest round G1 on MS-DOS 6.22: the mouse's side buttons and horizontal wheel, the pool and soak, the replug and the tool, read in QEMU

Task 2.3 and task 1.14 (the interrupts-off worst case and the clock's drift), part of task 3.2. **Every reading here is an emulator reading, in QEMU, each configuration read once.** **No roadmap task is ticked by it:** the round was cut short (see "What was not read"), and no reading shows the side or extra button or the horizontal wheel reaching a DOS program.

## What was built

| Item | As read |
|---|---|
| The driver | `RDCUDOS.SYS` 31,248 bytes, SHA-256 `48aeda6e41d78d427023dac120af76503b1fb2812e1149b7ecb0f729e9eb328a`; `RDCUCORE.BIN` 218,992 bytes, `10eee650ca830f4e7fae6f377b8c7ff19ce1695b39419999e768ffb3b0fdee51`, built from rdc-usb-core `7b54ca0` and rdc-usb-class-drivers `a049a7f`, from this repository's sources as they stood at `315e9a7`; the driver changes merged into `dev` since were not read in this round. The OHCI runs used the test build of the same sources: the same `RDCUDOS.SYS`, with a `RDCUCORE.BIN` of 219,536 bytes, SHA-256 `27b1e7169f133b378ae16e09d959d0533cb7dc9c99033c72f5b06c9fe4faa947` |
| The test programs | `RDCUINFO.EXE` as the whole build makes it; `TOOLTEST.EXE` built by the driver-only script, its SHA-256 `f291d25a...` not equal to the whole build's `5f97c317...` (the cause was not found) |
| The test scripts | `tests/dos-host/readrun.py` (the `wheel`, `both` and `stor` scenarios), `poolrun.py` with `--com1` and `--ps2keys`, `replugrun.py --order copy`, `toolrun.py --mode main` |

QEMU 11.1.0, its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, MS-DOS 6.22 from a copy-on-write overlay of the base disk; `smm=off` added on xHCI. The `wheel` and `both` scenarios typed their commands through the USB keyboard; the pool, ports and replug scenarios used PS/2 for them. The EHCI runs used `usb-ehci`, except the pool run, which used ICH9's EHCI with its UHCI companions. The runs were made on a second build host, two at a time.

## What was read

Each cell is one run; "all" means every check the script makes was true.

| Scenario | `piix3-usb-uhci` | `pci-ohci` | EHCI | `qemu-xhci` |
|---|---|---|---|---|
| `wheel` (55 checks) | all | all | all | all |
| `wheel` with CuteMouse loaded (33 checks) | all | all | all | all |
| `both`, a mouse and a tablet (58 checks) | all | all | all | all |
| `stor` with `/R:4`, the ports variant (15 checks) | all | all | all | not read |
| `toolrun` | 20 exit codes as expected, no failures | not read | 19 exit codes as expected, no failures | 20 exit codes as expected, no failures |
| `replugrun --order copy` | no failures | no failures | no failures | not read |
| `poolrun --copies --soak 300` | passed, 17 checks | passed, 12 checks | passed, 17 checks | not read |

The observed values of `wheel`, `wheel` with CuteMouse and `both` are the same on all four controllers; those of `stor` are the same on the three it was read on.

The pool and soak runs, with the log on QEMU's first serial port (a file on the host, so its speed says nothing about 115200 bit/s) and PS/2 keys typed during each long case:

| | UHCI | OHCI | EHCI |
|---|---|---|---|
| Soak seconds, rounds | 324.1, 12 | 305.0, 48 | 309.8, 18 |
| DOS's clock lost against the host's over the soak | 0.18 s | 0.04 s | 0.05 s |
| Serial log | 971 lines, 154,691 bytes | 1,809 lines, 295,743 bytes | 1,389 lines, 222,409 bytes |
| PS/2 keys sent, echoed by DOS | 128 of 128 | 179 of 179 | 186 of 186 |
| Pools that ran out | none | none | none |
| Longest poll after the soak (`poll_us` of the driver's figures) | 207,676 us | 89,013 us | 2,283 us |

## What the readings show

- **The wheel as a DOS program sees it, without CuteMouse:** two notches up count 2 in BH of function `03h`, a notch down -1, and no cursor key is made once the wheel call (function `11h`, AX `574Dh`, CX 1) has been made; after a reset a notch is three Up strokes again. Same on every controller read. With CuteMouse loaded, function `11h` answers AX `574Dh` and CX 0 (no wheel) and a notch up stays three Up strokes.
- **Not seen:** the side and extra buttons read BL 0 held and let go on QEMU's HID mouse and on its tablet (`both`). On the mouse (`wheel`), a horizontal wheel notch left or right gave BH 0 and no Up or Down stroke; the tablet's horizontal wheel was not read. Whether QEMU's mouse report carries them was not read from its descriptor in this round. Task 2.3's part for five buttons and a horizontal wheel therefore stays open.
- **Time:** the longest poll after the soak is 207,676 us on UHCI, above the 54.9 ms of a BIOS tick; whether that is the host's time under TCG was not analysed here.
- **Drift:** in no soak did DOS's clock lose more than 0.18 s against the host's over about five minutes. That is a figure for task 1.14's drift, on three controllers, one run each, with MS-DOS only.

## What was not read

- FreeDOS 1.4: none of its 28 runs was made.
- MS-DOS 6.22 on `qemu-xhci`: the `stor` ports variant, the replug and the pool run (the pool run was started and its guest ended without a result); on OHCI: the `toolrun` run (it failed before the guest started, from the test script not finding its helper under the folder it was given).
- A machine, a real mouse with side buttons, a real program that uses the wheel call.
