# Sticks of 4,096-byte blocks, GPT, volumes above 2 GB, and a stick stopped for its removal, read in QEMU

Readings for roadmap tasks 3.3 and 3.4, the parts design record 0002, section 4.25 (roadmap questions 198 to 201, decided under the maintainers' standing instruction) takes: a stick of 4,096-byte blocks, a stick with a GPT, a 6 GB stick with a FAT32 volume of 5 GB and a FAT16 volume beyond 4 GB, and a stick stopped for its removal after writes, its cache flushed, its files then read from its image. **Every reading here is an emulator reading, in QEMU, each configuration read once (single);** none was taken on a machine. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/stor` at `fe878c5` (section 4.25's code and the model tests), by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 29,696 bytes, SHA-256 `71e7bebafb9d3e01f03980b9aeed7a6b45a74fffdb662126a8d91d7e187c3c98` (the same bytes as `dev` at `e6924f0`: the shell is not changed); `RDCUCORE.BIN` 163,868 bytes, `3c02cdbe89faec7479d2d0a649886456f17c5af5b3bb795a5c82923ba7dcb753`; the test build's `RDCUCORE.BIN` (`out\dos\test`, with `RdcUsbTestEject`) 163,952 bytes, `d1108d12647cb4f5317b9df8946fd547f8df7c543692606f7bceeb69d6c41a5d` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `1fbca9085b74d03bff78d8cff3590734262b19fe` and `172b494a0560e408447dfb80b38b1a24ec9e41f6` (the pins of `src/dos/core.commit` and `class.commit` on this branch), detached checkouts at those commits, compiled unmodified |
| The checks | `blkmodel` 48 checks, `ejmodel` 12, `pitmodel` 900,819, `irqmodel` 167, `keymodel` 146, the arithmetic helpers' 102,236, the installer's 212, each 0 failures; `scripts/arrival/dosranges.py check` 0 failures |
| The test script | `tests/dos-host/readrun.py --scenario stor`, its new `--variant 4k`, `gpt`, `big` and `eject`; `tests/dos-host/ejtcall.asm` (`EJT.COM`); each run on a qcow2 overlay over its base image, deleted when the reading was written down |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, five runs at a time. The base images: MS-DOS 6.22 and FreeDOS 1.4 as in `docs/testing/dos-host-storage-leftovers.md`; MS-DOS 7.1 the installed Windows 98 SE of `docs/testing/dos-host-dos-modes.md` (its qcow2 image, SHA-256 `827f89f593c70f0cc310dd3a73b8c8f5c4ddebfb45c2ed5aed4fb876150d56ee`, converted to a raw copy for the overlays), started to its prompt (`MSDOS.SYS` `BootGUI=0`, `Logo=0`). The XMS driver alone. Every stick is QEMU's `usb-storage` on an image the script makes, plugged in after the driver has loaded; the keys typed on the PS/2 keyboard. Files of 1 KB and 64 KB were copied from `C:` to each volume and the 64 KB file compared there by `FC /B`; after QEMU closed the image, both were read from it on the host and compared.

## A stick of 4,096-byte blocks (task 3.4)

`--variant 4k`: a 64 MB image presented with `logical_block_size=4096,physical_block_size=4096`; its MBR's entry counts 4 KB blocks (one FAT16 partition from block 256, 1 MB in, to the end), its volume made with 512-byte sectors in its BPB (hidden sectors 2,048).

| DOS | Controller | Checks | The log | Seen in DOS | On the host |
|---|---|---|---|---|---|
| MS-DOS 6.22 | `usb-ehci` | 15 of 15 | `slot 0: a disk, QEMU QEMU HARDDISK, 16384 sectors of 4096 bytes`; `disk0 part 0 -> D:` | `DIR`, a file read, 1 KB and 64 KB written, `FC /B` no differences, `CHKDSK D:` 32,184 allocation units, 32,150 free | both files equal |
| FreeDOS 1.4 | `qemu-xhci` | 15 of 15 | the same | the same; its `CHKDSK` 32,184 clusters of 2,048 bytes, 32,150 free | both equal |

- **A stick of 4,096-byte blocks gets its letter and is read and written as a 512-byte disk;** its table is read in its own blocks. Before section 4.25 the host side registered 512-byte slots only, and such a stick got no letter and no line (not read again here; `rdcustor.c` at `e6924f0`, and `tests/dos-host/blkmodel.c` for the block layer's side).

## A GPT stick (task 3.3)

`--variant gpt`, with `/R:3`: a 128 MB image with a GPT (the protective MBR; the header and 128 entries at sectors 1 and 2, the backup copies at the end, both CRC-32s): a basic data partition of 32 MB from sector 2,048 holding a FAT16 volume, a Microsoft reserved partition of 8 MB with no file system, and a basic data partition of 64 MB holding a FAT32 volume; each FAT volume with a file named after it.

| DOS | Controller | Checks | Letters | The FAT16 entry | The FAT32 entry | On the host |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 14 of 14 | `D:`, `E:`; the third unit empty | `DIR`, the two files written, `FC /B` no differences, `CHKDSK` | WINUSB's placeholder: `Volume in drive E is FAT32`, `File not found` | equal |
| FreeDOS 1.4 | `qemu-xhci` | 19 of 19 | `D:`, `E:` | the same | `DIR` lists `FAT32.TXT`; the two files written and compared | equal on both |
| MS-DOS 7.1 | `usb-ehci` | 19 of 19 | `D:`, `E:` | the same | the same | equal on both |

- **A GPT's FAT entries get letters, each its own volume;** the reserved partition, with no file system, none: with three units reserved, two letters were given. FAT32 is DOS's where DOS mounts it, the placeholder on MS-DOS 6.22, as for an MBR stick.

## A 6 GB stick: a FAT32 volume of 5 GB, a FAT16 volume beyond 4 GB (task 3.3)

`--variant big`: a sparse 6 GB image; its MBR has a FAT32 partition (type `0Ch`) from sector 2,048 to 5 GB and a FAT16 partition of 64 MB from sector 11,000,000 (5.2 GB in, beyond sector 8,388,608, 4 GB). The FAT32 volume, written by the script (4 KB clusters): two filler files of 2,200,000,000 bytes, their clusters allocated and never written, then `HIGH.TXT`, in cluster 1,074,223 (sector 8,616,286 of the stick, beyond 4 GB), and the FSInfo's next free cluster after it, so that what DOS writes lands beyond 4 GB too. The FAT16 volume holds `HIGH16.TXT`.

| DOS | Controller | Checks | Letters | The FAT16 volume beyond 4 GB | The 5 GB FAT32 volume | Where DOS wrote, read on the host |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `usb-ehci` | 15 of 15 | `D:` the placeholder, `E:` | `DIR`, `HIGH16.TXT` read, the two files written and compared, `CHKDSK`; equal on the host | WINUSB's placeholder: `Volume in drive D is FAT32` | - |
| FreeDOS 1.4 | `qemu-xhci` | 23 of 24 | `D:`, `E:` | the same | `DIR`: the three files, 4,400,000,065 bytes, 957,153,280 bytes free; `HIGH.TXT` read; the two files written and compared; `CHKDSK D:` answers "FAT32 not currently supported" | `W1K.BIN` in cluster 1,074,224 (sector 8,616,294), `W64K.BIN` in 1,074,225; both equal |
| MS-DOS 7.1 | `qemu-xhci` | 24 of 24 | `D:`, `E:` | the same | `DIR`: 4,196.17 MB in three files, 912.82 MB free; `HIGH.TXT` read; the two files written and compared; `CHKDSK D:` 5,231,620 KB total, 1,307,905 allocation units of 4,096 bytes, 233,666 available | `W1K.BIN` in cluster 1,074,225 (sector 8,616,302), `W64K.BIN` in 1,074,226; both equal |

- **A FAT32 volume of 5 GB is DOS's on MS-DOS 7.1 and FreeDOS 1.4: a file beyond 4 GB of the stick is read, and DOS's writes land beyond 4 GB and are where DOS put them;** the request's 32-bit sector field carries the sector. On MS-DOS 6.22 the volume is the placeholder.
- **A FAT16 volume that starts beyond 4 GB of the stick is read and written on all three DOSes.**
- The one failed check is the script's: it waited for `CHKDSK`'s figures, and FreeDOS 1.4's `CHKDSK` (0.9.2) does not check FAT32.

## A stick stopped for its removal after writes (task 3.4)

`--variant eject`, with the test build: a 32 MB FAT16 stick; the two files written and compared; then `EJT D` (`EJT.COM`: INT 21h `440Dh`, `CX` `0849h`, DOS's own eject call), which the test build answers by `rdcu_stor_eject` (record 0002, section 4.25); QEMU's trace of each SCSI command its device parsed (`scsi_req_parsed`); `DIR` of the letter; the stick removed (`device_del`) and its image read on the host at once, QEMU still running; the same image plugged in again and the 64 KB file compared.

| DOS | Controller | Checks | `EJT D` | The log | SYNCHRONIZE CACHE at the device | `DIR D:` after it | At the removal, on the host | Plugged in again |
|---|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 17 of 17 | `EJT OK` | below | none before the call, 2 in it (after 11 WRITE(10)) | `Invalid drive specification` | both files equal | `D:`, `FC /B` no differences |
| FreeDOS 1.4 | `qemu-xhci` | 17 of 17 | `EJT OK` | the same | the same | `File not found. - 'd:'` (FreeDOS's words for a drive it does not have) | equal | the same |
| MS-DOS 7.1 | `usb-ehci` | 17 of 17 | `EJT OK` | the same | the same | `Invalid drive specification` | equal | the same |
| MS-DOS 6.22, the release build (the measure) | `piix3-usb-uhci` | 13 of 17 | `EJT ERR 0005` | no line | none | listed, the stick still in use | equal | `D:` |

The log, the same in each test build's run:

```
dos: blk: D: the eject call (the test build): device 0
dos: blk: device 0: slot 0 flushed its cache
usbnt: slot 0: ready for removal
dos: blk: device 0: slot 0 stopped
dos: blk: slot 0: the disk is gone
dos: blk: D: removed
dos: blk: device 0: 1 slot(s) stopped: it can be removed
```

- **The device's cache is flushed before the device is stopped:** two SYNCHRONIZE CACHE commands reach QEMU's device (the first pass's, and `UsbScsiEject`'s own), none before the call; then the slot is marked ejected, the unit empty, and its letter hidden from DOS (`cds_sync`). DOS's eject call reaches the driver as a generic IOCTL request on all three DOSes.
- **The stick plugged in again gets its letter back with its files.**
- **The release build answers DOS's eject call as before:** "unknown command" (DOS's error 5), nothing stopped (question 200).
- **What the host check does not show.** The block layer writes through: every write was a WRITE(10) inside its DOS request, and QEMU's device writes into the image file as it takes it, so the files were on the host at the removal in the measure as well, without SYNCHRONIZE CACHE. A device with a volatile write cache of its own is not in QEMU; the readings show that the flush is sent and the stop follows it, not that a cache was emptied by it.

## What was not read

- A machine and real sticks; a stick of 4,096-byte blocks that a BIOS numbered at boot (SeaBIOS does not offer one); 1,024- and 2,048-byte blocks; a 4,096-byte FAT volume (question 199; `blkmodel` only); a disk above 2 TB (`blkmodel` only).
- GPT and volumes above 2 GB on MS-DOS 8.0; `FDISK`; `SCANDISK` on the 5 GB volume; FAT12 sticks.
- The two passes' failure paths, a device of more than one logical unit, a device unplugged during the call (`ejmodel` only); the removal by the DOS tool (`RDCU_FN_USBEJECT`, task 4.1); the flush when the controllers stop (question 201); SMARTDRV or another cache in DOS before the eject call.
- Only one controller per configuration; every reading single.

## Read again after three fixes

`wt/stor` after its first readings: an eject refused whole where any logical unit of the device serves a BIOS disk (before, only the unit asked for was checked); the bounds of a DOS request and of read and write track written without a 32-bit wrap (three edits of WINUSB's `blk.c` lines, pinned); `RdcUsbTestEject` asked for only in the test build. Built by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` unchanged (`71e7beb...`); `RDCUCORE.BIN` 163,980 bytes, SHA-256 `9760ea6a581f4bb803364c1077b83a852aa056721b1f622ac528f80e06a34bcf`; the test build's 164,080 bytes, `3060c27626793a33b806d155ec4a8481af2ca64d87b43c5fd77504497a789fbc`. `blkmodel` 52 checks and `ejmodel` 15, 0 failures (the new boundary checks fail against `rdcublk.c` before the fix: 2 failures); the other checks as above; `dosranges.py check` 0 failures. Read again on MS-DOS 6.22, `piix3-usb-uhci`, `--variant eject`: 17 of 17 checks, `EJT OK`, the same seven lines in the log, SYNCHRONIZE CACHE at the device, the letter hidden, both files equal on the host at the removal, the stick back with its files; the log names `RdcUsbTestEject` once; and the release build (the measure): 13 of 17 as before, `EJT ERR 0005`, nothing stopped, and no line naming `RdcUsbTestEject` in its log (single).

## Read again with the core's safe removal (question 262)

Design record 0002, section 4.29: the maintainers answered question 262 (maintainers: "Use new call now (Recommended)"), and `rdcu_stor_eject`'s second pass calls rdc-usb-class-drivers' `UsbScsiRemove` (its record 0009, change S4) in place of `UsbScsiEject`; the first pass, every unit flushed before any is stopped, is kept. Branch `wt/dos-mediapoll` at `17c6cfd`, `dev` merged in. Built by `scripts\build.ps1 -Target all` with rdc-usb-core at `1fbca90` and rdc-usb-class-drivers at `74358da`, detached checkouts, compiled unmodified, no compiler warning: `RDCUDOS.SYS` 30,560 bytes, SHA-256 `3baf20ff68ed13840e31ec0a5ab3228a9cbb0c088ea28e803de964f7179d4f63`; `RDCUCORE.BIN` 188,256 bytes, `acab9d233aeca74984d8d8a7139c127e7a4baa506e8584a33254b4443a720a62`; the test build's 188,356 bytes, `eb1e92cd4985b8e7c7d9eaae6890f1333c0fc203ba21664669666f638e40e34e`. `ejmodel` 31 checks, `blkmodel` 56, `apimodel` 202, `cdmodel` 124, `irqmodel` 252, `keymodel` 146, `poolmodel` 1,415,194, `pitmodel` 900,819, `rtcmodel` 1,480,645, the arithmetic helpers' 102,236 and 9,136, the installer's 212, each 0 failures; the import check 0 failures; `dosranges.py check` and `arrival.py check` 0 failures; the text check passed. QEMU and the base images as above; four or six runs at a time. `readrun.py --scenario stor --variant eject` with the test build now also counts PREVENT ALLOW MEDIUM REMOVAL (`command 30`) and START STOP UNIT (`command 27`) in QEMU's trace; `--removable` presents the stick as a removable medium (`usb-storage` with `removable=on`).

| DOS | Controller | Stick | Checks | `EJT D` | SYNCHRONIZE CACHE at the device | PREVENT ALLOW MEDIUM REMOVAL, START STOP UNIT | `DIR D:` after it | At the removal, on the host | Plugged in again |
|---|---|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | fixed | 21 of 21 | `EJT OK` | none before the call, 2 in it (after 11 WRITE(10)) | 1, 0 | `Invalid drive specification` | both files equal | `D:`, `FC /B` no differences |
| MS-DOS 6.22 | `usb-ehci` | removable | 21 of 21 | `EJT OK` | the same | 1, 1 | `Invalid drive specification` | equal | the same |
| FreeDOS 1.4 | `qemu-xhci` | fixed | 21 of 21 | `EJT OK` | the same | 1, 0 | `File not found. - 'd:'` | equal | the same |
| FreeDOS 1.4 | `pci-ohci` | removable | 21 of 21 | `EJT OK` | the same | 1, 1 | `File not found. - 'd:'` | equal | the same |

The log, the same in each run:

```
dos: blk: D: the eject call (the test build): device 0
dos: blk: device 0: slot 0 flushed its cache
usbnt: slot 0: removed safely
dos: blk: device 0: slot 0 stopped
dos: blk: slot 0: the disk is gone
dos: blk: D: removed
dos: blk: device 0: 1 slot(s) stopped: it can be removed
```

- **The removal follows the flush:** PREVENT ALLOW MEDIUM REMOVAL reached the device once, after the last SYNCHRONIZE CACHE, in every run; START STOP UNIT only where the stick reported a removable medium. The core's line is now `removed safely` where it was `ready for removal`.
- **Nothing else changed:** the letter hidden, both files on the host at the removal, the stick back with its files, as in the readings above.
- A first run of the MS-DOS 6.22 UHCI configuration did not start: QEMU found its monitor's port taken (`Failed to find an available port`), a clash with another program on the host; run again on another port, it is the row above.
- Not read: a device that refuses either command (`ejmodel` only), a CD drive, a device of more than one logical unit; every reading single.

## The files

Each run's screens, port `E9h` log, QEMU's trace, command line and `result.json` were kept outside the repository with the guests, and deleted with them after this record was written; the script that made them is `tests/dos-host/readrun.py`.
