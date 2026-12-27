# Guest round G1, the rest: FreeDOS 1.4 and the remaining MS-DOS 6.22 jobs, read in QEMU

Continues `dos-host-g1-msdos.md` (task 2.3, task 1.14, part of task 3.2): the jobs that record lists as not read. **Every reading here is an emulator reading, in QEMU, each configuration read once.** **No roadmap task is ticked by it:** no reading shows the side or extra button or the horizontal wheel reaching a DOS program, the interrupts-off worst case was not measured by the cases of record 0002, section 12, and the OHCI jobs that write were read on the test build only after they failed on the release build (below).

## What was built and where it ran

The driver, the test programs and the scripts are those of `dos-host-g1-msdos.md` (`RDCUDOS.SYS` 31,248 bytes, SHA-256 `48aeda6e41d78d427023dac120af76503b1fb2812e1149b7ecb0f729e9eb328a`; `RDCUCORE.BIN` 218,992 bytes, `10eee650ca830f4e7fae6f377b8c7ff19ce1695b39419999e768ffb3b0fdee51`, the release build; its sources as they stood at `315e9a7`). QEMU 11.1.0, TCG, `-machine pc,usb=off -cpu pentium -m 32` (`smm=off` added on xHCI), from a copy-on-write overlay of the base disk, two runs at a time. **These runs were made on the build host itself, not on the second build host that `dos-host-g1-msdos.md` used;** the base disks are copies of the same images. FreeDOS 1.4 is the system of the 28 `fd14` jobs.

## What was read

Each cell is one run; "all" means every check the script makes was true.

| Scenario | UHCI | OHCI | EHCI | xHCI |
|---|---|---|---|---|
| FreeDOS 1.4 `wheel` (55 checks) | all | all | all | all |
| FreeDOS 1.4 `wheel` with CuteMouse (33 checks) | all | all | all | all |
| FreeDOS 1.4 `both` (58 checks) | all | all | all | all |
| FreeDOS 1.4 `stor` with `/R:4`, the ports variant (15 checks) | all | all | all | all |
| FreeDOS 1.4 `toolrun` | 20 exit codes as expected, no failures | 20 exit codes as expected, no failures (test build) | 19 exit codes as expected, no failures | 20 exit codes as expected, no failures |
| FreeDOS 1.4 `replugrun --order copy` | no failures | no failures (test build) | no failures | no failures |
| FreeDOS 1.4 `poolrun --copies --soak 300` | passed, 17 checks | passed, 12 checks (test build) | passed, 17 checks | passed, 17 checks |
| MS-DOS 6.22 `toolrun` | | 20 exit codes as expected, no failures (test build) | | |
| MS-DOS 6.22 `stor` ports, `replugrun`, `poolrun` | read on the second build host | | | all (15 checks), no failures, passed (17 checks) |

The observed values of `wheel`, `wheel` with CuteMouse, `both` and `stor` are the same on both systems and all four controllers (8 runs each, MS-DOS 6.22's from the first record and these).

The pool and soak runs on FreeDOS 1.4 and on MS-DOS 6.22's xHCI, with the log on QEMU's first serial port and PS/2 keys typed during each long case:

| | FreeDOS UHCI | FreeDOS EHCI | FreeDOS xHCI | MS-DOS xHCI |
|---|---|---|---|---|
| Soak seconds, rounds | 377.3, 4 | 310.2, 5 | 307.3, 35 | 305.6, 55 |
| DOS's clock lost over the soak | -0.01 s | 0.04 s | -0.03 s | 0.00 s |
| PS/2 keys sent, echoed by DOS | 71 of 71 | 74 of 74 | 250 of 250 | 135 of 135 |
| Longest poll after the soak (`poll_us`) | 12,904 us | 4,320 us | 2,503 us | 3,827 us |

A minus sign means DOS's clock gained on the host's by that much.

## The OHCI jobs on the release build

On the release build, QEMU's OHCI stops the controller on a write (`usbnt: ohci: unrecoverable error; controller failed`, then `write ... SRB status 04` and `0a` and `the disk is lost` in the log), as `dos-host-pool.md` and `dos-host-card-reader.md` record; the OHCI jobs of the first record therefore used the test build (a `RDCUCORE.BIN` of 219,536 bytes, SHA-256 `27b1e7169f133b378ae16e09d959d0533cb7dc9c99033c72f5b06c9fe4faa947`, with `RdcUsbOhciOutPackets` set, rdc-usb-core record 0009). The jobs that only read passed on the release build here, as above. Three jobs that write did not, on this one reading each:

- `toolrun` on MS-DOS 6.22 and on FreeDOS 1.4: the copy to the second stick stopped with a write fault (MS-DOS: `Write fault error writing drive E`; FreeDOS: `Error writing to drive E: DOS area: write fault`), 8 failures each, and the controller failure is in the log.
- `poolrun` on FreeDOS 1.4: 10 of 12 checks, the failed ones the PS/2 keys of one copy to the stick (none echoed) and the stick's `W1M.BIN` not equal on the host; the controller failed during the copy, before the soak; the script then reported 67 rounds ended with the disk already lost.
- `replugrun` on FreeDOS 1.4: no failure was listed, but the log holds the same controller failure and the screens the critical errors of a lost disk; it is not counted as read.

**The OHCI jobs on the test build.** All eight OHCI jobs of this record were read again with the test build, the one the first record used for OHCI: the same `RDCUDOS.SYS`, `RDCUCORE.BIN` 219,536 bytes, SHA-256 `27b1e7169f133b378ae16e09d959d0533cb7dc9c99033c72f5b06c9fe4faa947`; they were run on the build host. Every one passed: MS-DOS 6.22 `toolrun` (20 exit codes as expected, no failures); FreeDOS 1.4 `toolrun` (20, no failures), `wheel` 55 of 55, `wheel` with CuteMouse 33 of 33, `both` 58 of 58, ports 15 of 15, `replugrun` (no failures; the host's files all the same), and `poolrun` (12 of 12, passed: soak 304.4 s, 13 rounds, DOS's clock lost 0.04 s, PS/2 keys 143 of 143, longest poll after the soak 90,650 us). No controller failure is in the logs of these eight. The release build's runs of the writing jobs, above, are failures and are kept as such.

## What the readings show

- **The wheel and the buttons:** FreeDOS 1.4 gives the same answers as MS-DOS 6.22 on every controller read: the notch counts, the three Up strokes after a reset, CuteMouse's answer, and BL 0 for the side and extra buttons and BH 0 for the horizontal wheel on QEMU's mouse. Task 2.3's five-button and horizontal-wheel part is therefore still not shown.
- **Time:** across the four soaks tabulated here, DOS's clock lost or gained at most 0.04 s over 305.6 to 377.3 s; including the first record, the most was 0.18 s, on MS-DOS. One run each; no ticked task rests on it.
- **Poll:** the longest poll after the soak is 90,650 us on FreeDOS OHCI (12,904 us on UHCI, the longest of the release-build runs); no case of record 0002, section 12 was run here.

## What was not read

- A machine; a real mouse with side buttons; a real program that uses the wheel call.
