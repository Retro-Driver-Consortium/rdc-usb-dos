# 0012 - A BIOS USB disk changed while it was out: DOS's old FAT written over the new one

**State:** fixed, read in QEMU (design record 0015; roadmap question 407, the maintainers' answer). Found by design record 0013's D12; read in QEMU with the build before and after (`docs/testing/dos-host-bios-replug.md`, emulator readings, single). No machine was read.

## What was observed

A stick the BIOS numbered, unplugged at the DOS prompt, given new files by another computer, plugged in again: DOS lists the old directory and, at the next file written, writes its old root directory and FAT over the new ones and the file's data over the new files'. No error. MS-DOS 6.22 and FreeDOS 1.4, UHCI, OHCI, EHCI and xHCI, with `SMARTDRV`, with `LBACACHE` and with neither. A stick made anew, and another stick of the same model and serial number with another size, the same.

## The cause

`rdcu_bios_match` (`src/dos/rdcubm.c`) served a BIOS disk again from any disk with the identity of the one that had served it. DOS takes the disk for a fixed one and asks nothing.

## The fix

A disk that has been away, however short a time, is not the BIOS disk any more: it gets letters of the driver's, and the old letter answers "not ready" until a restart (record 0015, section 2). Two forms before it, which compared the disk's tables when it came back, were built and removed: an independent review found what they missed.

## In WINUSB

WINUSB 1.2 serves a disk again by its first sector and does nothing about DOS's buffers. WINUSB 1.4-pre marks DOS's DPBs "not accessed" (`blk.c`, `match_bios`; `winstor.asm`, `bds_rebuild`; SHA-256s in record 0013, section 8): partly solved, for buffers with nothing unwritten and on MS-DOS only (record 0015, section 3).
