# Windows 3.0: repeated starts around the clock check

The Windows 3.0 image checks `Get_System_Time` before it uses it
(rdc-usb-core, `hostlib/vxd/rdcvclk.c`). Emulator readings (QEMU, MS-DOS 6.22,
UHCI, 16 MB); no machine was read.

## The fault seen

Among 14 starts of Windows 3.0 with the test-hold images, 2 stopped during the
start with a blank screen; the last lines on port `E9h` were the clock check's.
Six repeats of the two readings passed. The cause is not known.

## Repeated starts

One reading (`--reading input-ini-on`, the guest's memory kept on a failure),
40 starts:

| Clock check | Starts | Passed | Blank |
|---|---|---|---|
| as rdc-usb-core `1703a411` has it | 20 | 20 | 0 |
| bounded on an unchanged count (read with `1703a411` and that change alone) | 20 | 20 | 0 |

The blank start did not come back with either. So the 20 passes with the changed
check show that it starts, not that it removes the blank start: the unchanged
check passed 20 as well. The fault stays open.
