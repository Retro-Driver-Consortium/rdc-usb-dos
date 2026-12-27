# 0013 - A logical drive of a BIOS USB disk has two letters on MS-DOS 6.22

**State:** fixed, read in QEMU (design record 0015, section 4; roadmap question 408; `docs/testing/dos-host-bios-replug.md`, emulator readings, single). No machine was read.

## What was observed

A USB disk the BIOS numbered, with a primary partition and an extended one of two logical drives, on MS-DOS 6.22: DOS had `D:`, `E:` and `F:` of it, and the driver gave the two logical drives letters of its own as well, `G:` and `H:` (`disk0 part 1 -> G:`). Two letters of one volume, each with its own buffers of one FAT. FreeDOS 1.4, where every FAT partition is taken as DOS's, is not affected.

## The cause

The driver leaves out the partitions DOS has by their first sector in DOS's drive data tables (INT 2Fh `0803h`, the BPB's hidden sectors at `17h`; `read_bds`, `bios_mounted`). MS-DOS 6.22 gives there, for a logical drive, its first sector counted from its own partition table: 63 for each, as read. No partition of the disk but the first starts at 63.

## The fix

When a disk is matched to a BIOS disk, each drive MS-DOS has of it is put to a volume of its own in the disk's partition tables, by its sector of the disk or, failing that, by its sector of the logical drive's table, and the entry is put right (`dos_drives`, `src/dos/rdcubm.c`; record 0015, section 4). Where MS-DOS's list is not whole or not every drive finds its volume, every FAT partition of a BIOS disk is taken as DOS's, as on FreeDOS, so that no volume has two letters.

## Limits

Where all is not known, a partition DOS has no letter of gets none. Not read: MS-DOS 7.x and 8.0, and more than 16 drives.

## In WINUSB

WINUSB 1.2 has the lines (`winstor.asm`, `read_bds`; `blk.c`, `bios_mounted`), and WINUSB 1.4-pre has them unchanged in this (the same functions; SHA-256s in record 0013, section 8): not solved there. Its Windows 95 part compares BPBs instead (`platvxd.c`).
