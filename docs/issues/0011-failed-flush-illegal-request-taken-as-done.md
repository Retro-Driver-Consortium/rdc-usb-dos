# 0011 - A failed flush whose sense is ILLEGAL REQUEST is taken as done

**State:** fixed in rdc-usb-class-drivers (its record 0004, section 13), carried by the class pin `7aa690d` (design record 0002, section 4.36), and read in QEMU on MS-DOS 6.22 and FreeDOS 1.4, on UHCI, OHCI, EHCI and xHCI: the case below is answered as a failure (`docs/testing/dos-host-pins-96f64d3.md`, emulator readings, single). Closed on those emulator readings (D63).

## What was observed

Found by the DOS tool's readings (record 0012, section 11, reading 3): a QEMU `usb-bot` with two `scsi-hd`, the second unit's SYNCHRONIZE CACHE failed by QEMU's blkdebug in the second pass of a removal. On the bus, read with the device's `pcap` property: the command ended with CHECK CONDITION; REQUEST SENSE to logical unit 1 answered ILLEGAL REQUEST, `25h` (LOGICAL UNIT NOT SUPPORTED), where QEMU had built ABORTED COMMAND `00h`/`06h` for the command. The driver logged "slot 2: removed safely", and the tool said that the device can be removed safely.

## The cause

Two, together. QEMU 11.1.0 answers REQUEST SENSE on any unit but 0 by its target, not by the unit, with that sense (read on the bus, and only there). And `UsbScsiSync` (`rdcumsco.c` at `427c03e`, 2584-2588) takes any ILLEGAL REQUEST as a device that does not know the command, whatever the additional sense code. SPC-4 gives `20h` (INVALID COMMAND OPERATION CODE) and `24h` (INVALID FIELD IN CDB) for that; `READ CAPACITY(16)`'s refusal is already read so there (record 0009, change S6).

## On what

QEMU 11.1.0, MS-DOS 6.22 and FreeDOS 1.4, UHCI; the traced readings on MS-DOS 6.22. No machine was read: whether a device answers so is not known. The unit 0 of the same device, and a `usb-storage` stick, gave the sense and the removal was refused as it must be.

## What would close it

In rdc-usb-class-drivers, a failed flush taken as done only for `20h` and `24h` (and NOT READY `3Ah`, as now), every other ILLEGAL REQUEST a failure; then `src/dos/class.commit` moved to the commit that carries it, and the reading again on unit 1.
