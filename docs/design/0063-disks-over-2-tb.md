# 0063 - Disks over 2 TB, and partitions past the end of the disk

Status: written; the names on screen are DRAFT. It replaces what design record
0002, section 4.25, says of a start beyond 2^32 sectors, of a partition past
block FFFFFFFFh and of READ(16) and WRITE(16).

## 1. Why

1. A partition table can name blocks the disk does not have: a table left from
   another disk (an image written to a smaller one), or one written while the
   disk stood behind an adapter with another block size. On a disk of fewer
   than 2^32 blocks the driver gave such a partition a drive letter and an
   empty volume. A FORMAT from that letter, or a volume that ends past the
   disk, fails only where the disk refuses the write.
2. On a disk of 2^32 blocks or more only the partitions below block FFFFFFFFh
   got a letter; the others had none, and nothing on the screen said so. The
   DOS host took the storage core's LastLba, which is FFFFFFFFh for every such
   disk, and sent READ(10) and WRITE(10) alone.

## 2. What the driver does

### 2.1 Every partition is held against the disk's end

rdcublk.c, scan_parts. The first and the last block of an entry (MBR, logical
drive or GPT, in the disk's own blocks) are compared with the disk's count.

- It starts at or past the end: no letter.
- It starts on the disk and ends past it: a letter only where it holds a FAT
  volume whose own count of sectors, from its boot sector, ends on the disk.
  The unit is then cut at the disk's last block, so that no request passes it.
  Disks prepared behind another adapter, whose table is a little long and
  whose volume is whole, keep the letter they had. Anything else, another file
  system or no volume yet included: no letter.
- An extended partition's table past the end: its drives are not known; one
  line for all of them.

Bytes that are no table (a boot program without one) and a protective entry
are passed over with nothing said.

Each one left out is a line in the log with its first sector, and is counted
(blkdev.past). At the start the driver says on the screen, for each disk:

    RDCUDOS: the disk <name>: <n> partition(s) past its end get no drive letter

For a disk plugged in later there is the log alone: the screen is then the
program's.

### 2.2 The whole disk is reached

- The disk's count is the storage core's full last block (LastLbaHigh and
  LastLbaLow, from READ CAPACITY(16)). A disk that refuses that command counts
  2^32 blocks, and section 2.1 leaves out what lies past them. A count of more
  than 512 TB is held to 512 TB, what the units' 40-bit starts reach.
- rdcurw.c sends READ(16) or WRITE(16) for a command whose last block is past
  FFFFFFFFh, and READ(10) or WRITE(10) for every other, so nothing changes for
  a disk below 2 TB. No command is sent for a block past the disk's last. A
  write whose outcome is not known is not sent again, in both forms, by the
  same lines (MscExecuteWrite; its engine's rules do not read the command).
- The hold across a suspend compares the full count and reads the first sector
  of a unit wherever it starts.
- A disk of more than 2^32 blocks whose whole count the BIOS gives is still not put to a BIOS disk
  to serve it (rdcubm.c, match_all), also where the BIOS gives no count. It
  takes part in the match, also where the BIOS's count stops at 32 bits, so that
  no smaller disk with the same first sectors is taken for it (not in RDCUBOOT,
  where a match takes a BIOS disk out of its numbers; and its INT 13h tells of
  2^32 - 1 blocks at most, which is what it reads). Where the BIOS's count does stop
  there, as RDCUBOOT's does, and this disk alone matches, its number is served up
  to that block, so that DOS goes on from a larger disk it was started from; in enhanced mode too, where such a disk is known by its identity, first sector and place alone, as a drive letter's disk is, the cut count saying nothing of its size. After Windows
  such a number is not given back, as before (record 0051). On FreeDOS, whose own
  drives are not known, a partition of a served disk that starts below 2^32 blocks
  is taken as FreeDOS's, also where it ends past them. Its
  partitions get this driver's letters, and the drives DOS had of it through
  the BIOS answer "not ready". INT 13h therefore carries no 64-bit address.

### 2.3 Track calls

DOS's track calls (INT 21h 440Dh, 41h and 61h) name a cylinder of 16 bits,
counted from the disk's start by the volume's hidden sectors. With 255 heads
and 63 sectors that ends at 512 GB; a program's cylinder past it is cut to 16
bits and names another track. Where a volume starts at a sector no cylinder
reaches (with the 255 heads or 63 sectors the driver takes where the boot
sector gives none), the parameters DOS gets give 0 hidden sectors, so that the program
counts from the volume's own start, as the driver then does. The volume's boot
sector is not changed by the driver.

A volume that starts in reach and ends out of it keeps its hidden sectors,
since a start from the disk needs them. There a track before the volume's
first sector, which the driver otherwise takes as counted from the volume, is
not found: it is a cylinder cut to 16 bits. A cut cylinder that names a track
inside the volume cannot be told from one that was meant: the call has 16 bits
for it, with every driver.

A track whose sector number passes 32 bits is not found, on every disk (it was
an NVMe disk's rule alone).

### 2.4 The marks of lost data

A mark (record 0002, section 4.55) names a disk by its identity and last
block. In the hand-over to the enhanced mode driver (rdcuho.h, RDHO_MARK) the
last block's bits 32 to 39 go into bits 16 to 23 of the block size's word,
which are 0 for every disk of fewer blocks: the structure and its version stay.
Without them the mark of a disk past 2 TB would name no disk after Windows, and
the removal that should tell the loss would not.

### 2.5 The enhanced mode driver

It builds the same rdcublk.c, rdcubm.c and rdcurw.c, and the hand-over's units
already carry a start of 64 bits. It gives the same letters.

## 3. Which partitions DOS can use

| Volume | DOS | What the user sees |
|---|---|---|
| FAT12, FAT16, up to 2 GB | Every one served (5.0 and later, FreeDOS) | A drive letter |
| FAT32, below 2 TB (its count of sectors has 32 bits) | MS-DOS 7.10 (Windows 95 OSR2, 98), 8.0 and FreeDOS | A drive letter |
| FAT32 | MS-DOS 5.0 to 6.22 and 7.0 | A letter with an empty, write-protected volume labelled `FAT32` |
| FAT with sectors of 1,024 to 4,096 bytes in its boot sector (what Windows makes on a disk whose blocks are 4,096 bytes for the computer too) | None: DOS is given 512-byte sectors | The same, labelled `UNKNOWN` |
| NTFS, exFAT and the others of record 0002, section 4.37 | None | The same, labelled with the file system's name |
| Not on the disk (section 2.1) | None | No letter; a line at the start, or in the log |

Where the partition may lie: with an MBR its start and its size are 32-bit
counts of the disk's blocks, so on 512-byte blocks a primary partition starts
below 2 TB and may end past it; a logical drive's start is a sum of two such
counts and may lie past 2 TB too (the sums are taken in 64 bits). With a GPT it may lie anywhere up to 512 TB. A partition of 2^32
blocks or more is no longer passed over: it gets the letter or the placeholder
that a smaller one of its kind gets.

A disk of 4,096-byte blocks that DOS formatted through this driver has a FAT
volume of 512-byte sectors and is DOS's.

## 4. How it is tested

- tests/dos-host/blkmodel.c: a 3 TB disk of 512-byte blocks with a GPT, a
  volume below 2^32, one across it and two past it, written at their ends, at
  2^32 and in the middle, each write's blocks counted and read back from the
  disk at the place the test computes; the same tables on MS-DOS 6.22; an MBR's
  primary and logical drive across 2^32; partitions of 3 TB; the cases of
  section 2.1 on 512- and 4,096-byte blocks, one block to each side of the end;
  and 600 disks at random, with the test's own 64-bit arithmetic as the
  measure of which partition is a unit and where each write lands.
- tests/dos-host/rwmodel.c: the command and the address sent on each side of
  2^32, the last block, one past it, a write whose outcome is not known.
- tests/dos-host/holdmodel.c, bmmodel.c: the hold, the marks, no BIOS disk.
- Altered copies of the source for each rule (fsalter.py, rwalter.py,
  bmalter.py): each must fail.

Not read in a guest yet. To read: a sparse 3 TB disk in QEMU on UHCI, EHCI and
xHCI, GPT with FAT32 below, across and past 2 TB, on MS-DOS 7.1 and FreeDOS
1.4, files written, the disk's image checked from the host; the same on MS-DOS
6.22 for the placeholders; Windows 3.1 in 386 enhanced mode with a file written
past 2 TB; a disk with a stale table at the start and plugged in later.

## 5. Limits

- A USB adapter that gives its true size and then takes only the low 32 bits
  of an address cannot be told from a good one.
- The DOS tool and the USB Tree still show a partition's start only up to 32
  bits of blocks ("beyond 2 TB").
- MS-DOS's own programs have limits of their own on large volumes.
