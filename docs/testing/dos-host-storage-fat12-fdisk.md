# GPT and a volume above 2 GB on MS-DOS 8.0, FAT12, and FDISK, read in QEMU

Readings for roadmap task 3.3's unread storage cases (design record 0002, sections 4.5 and 4.25; the earlier readings are `docs/testing/dos-host-storage-blocks-removal.md` and `docs/testing/dos-host-dos-modes.md`): a GPT stick and a 6 GB stick with a 5 GB FAT32 volume on MS-DOS 8.0; a FAT12 volume on MS-DOS 6.22, FreeDOS 1.4, MS-DOS 7.1 and MS-DOS 8.0; and `FDISK` on USB sticks the BIOS numbered, on MS-DOS 6.22 and FreeDOS 1.4. **Every reading here is an emulator reading, in QEMU, each configuration read once (single);** none was taken on a machine. No code of the driver was changed. One finding is recorded as issue 0009 (`FDISK` cannot reach a BIOS-numbered stick with no boot signature).

## What was built

The pins of `dev` at `0ee7537`: rdc-usb-core `c14f4faaf78e38863a3d98da35ef04cd7e84c828` and rdc-usb-class-drivers `427c03e71f57afc5d51a094e2e22e9dd9fffec97` (the pins of `src/dos/core.commit` and `class.commit`), detached checkouts at those commits, compiled unmodified, by `scripts\build.ps1 -Target all`, no warning. The outputs are the bytes of `docs/testing/dos-host-core-c14f4fa.md`: `RDCUDOS.SYS` 30,672 bytes, SHA-256 `46089e178179e77e8084627290fbff75a292337f30ced8976e9b227a47711671`; `RDCUCORE.BIN` 197,036 bytes, `9c662b0c0d16ea86150db7140d0010e770ef1e36e1a238ef0297607e4b405ab0`. Every reading here used the release build. The class core at `427c03e` carries its change S6 (media past 2 TB); no reading here has a disk that large (the 6 GB stick is the largest).

The test script is `tests/dos-host/readrun.py`, changed for these readings (test code): `--scenario stor` gains `--variant fat12` and `fat12sf`; `--system msdos80` is started from a start floppy (`--floppy`: the script copies the floppy, puts the two configuration files in the copy and answers the floppy's boot menu, as `hostrun.py` does); and there is a new `--scenario fdisk`, with `--variant blank` and `--no-driver`. `FDISK` is driven by what its screen shows (`fd_drive`: each question answered once from a list of patterns).

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, one guest at a time. Each run was on a qcow2 overlay over its base image, the base only read; the overlays, the sticks and the raw copies of the two installed Windows disks were deleted when this record was written. Bases: MS-DOS 6.22 and FreeDOS 1.4 as in `docs/testing/winusb-1.2-baseline.md`; MS-DOS 7.1 the installed Windows 98 SE and MS-DOS 8.0 the start floppy of Windows ME's CD over the installed Windows ME disk, both as in `docs/testing/dos-host-dos-modes.md` (the same SHA-256 for the two qcow2 images and the floppy; each qcow2 converted to a raw copy for the overlays). The XMS driver alone. Every stick is QEMU's `usb-storage` on an image the script makes: those of `stor` are plugged in after the driver has loaded, those of `fdisk` are attached at boot so that SeaBIOS numbers them. The keys are typed on the PS/2 keyboard. In each `stor` reading a 1 KB and a 64 KB file were copied from `C:` to the volume and the 64 KB file compared there by `FC /B`, and after QEMU closed the image both were read from it on the host and compared.

## GPT and a volume above 2 GB on MS-DOS 8.0 (task 3.3)

`--variant gpt` with `/R:3` and `--variant big`, as in `dos-host-storage-blocks-removal.md`: the GPT stick has a 32 MB FAT16 entry, an 8 MB reserved partition and a 64 MB FAT32 entry; the 6 GB stick a 5 GB FAT32 volume (two filler files of 2.2 GB, `HIGH.TXT` beyond 4 GB of the stick) and a 64 MB FAT16 volume from sector 11,000,000.

| Controller | Variant | Checks | Letters |
|---|---|---|---|
| `piix3-usb-uhci` | gpt | 20 of 20 | `D:`, `E:` |
| `usb-ehci` | gpt | 20 of 20 | the same |
| `qemu-xhci` | gpt | 20 of 20 | the same |
| `piix3-usb-uhci` | big | 25 of 25 | `D:` the 5 GB FAT32 volume, `E:` the FAT16 volume beyond 4 GB |
| `usb-ehci` | big | 25 of 25 | the same |
| `qemu-xhci` | big | 25 of 25 | the same |

- **A GPT's two FAT entries are DOS's drives on MS-DOS 8.0** (its start floppy reports DOS 8.00), the FAT32 entry through DOS's own FAT32 calls and the reserved partition with no file system none: with three units reserved, two letters. `DIR`, the two files written to each volume and the 64 KB file compared, `CHKDSK` of the FAT16 entry, and both files equal on the host, on each controller.
- **The 5 GB FAT32 volume is read and written on MS-DOS 8.0:** `DIR D:` lists `FILL1.BIN` and `FILL2.BIN` (2,200,000,000 bytes each) and `HIGH.TXT`, 4,196.17 MB in three files, 912.82 MB free; `HIGH.TXT` is read from beyond 4 GB of the stick; `CHKDSK D:` gives 5,231,620 KB total, 1,307,905 allocation units of 4,096 bytes, 233,666 available; the two files DOS wrote are in clusters 1,074,225 and 1,074,226 (sectors 8,616,302 and 8,616,310 of the stick, beyond 4 GB) and equal on the host. The FAT16 volume that starts beyond 4 GB: `HIGH16.TXT` read, the two files written and compared, `CHKDSK`, equal on the host. The figures are those of MS-DOS 7.1's reading.
- With `dos-host-storage-blocks-removal.md`, GPT and a volume above 2 GB are now read on MS-DOS 6.22, FreeDOS 1.4, MS-DOS 7.1 and MS-DOS 8.0 (the FAT32 entry and volume are the placeholder on 6.22).

## FAT12 (task 3.3)

`--variant fat12`: a stick of 8 MB with an MBR holding one FAT12 partition (type `01h`, 16,384 sectors from sector 63, 4,096-byte clusters, 2,044 of them), the file `FAT12.TXT`. `--variant fat12sf`: a volume of 1.44 MB with no partition table (its BPB in sector 0, media byte `F0h`, 2,880 sectors of 512 bytes, 2,841 clusters of 512 bytes), the same file; read on MS-DOS 6.22 and FreeDOS 1.4. Each: `DIR` of the letter, the file read, the two files written and the 64 KB compared, `CHKDSK`, both files read from the image on the host.

| DOS | Controller: checks passed, `fat12` | `fat12sf` |
|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` 14 of 14, `usb-ehci` 14 of 14, `qemu-xhci` 14 of 14 | the same, each 14 of 14 |
| FreeDOS 1.4 | the same, each 14 of 14 | the same, each 14 of 14 |
| MS-DOS 7.1 | the same, each 14 of 14 | not read |
| MS-DOS 8.0 | the same, each 15 of 15 (the start floppy's menu answered as well) | not read |

- **A FAT12 volume gets its letter (`D:`) and is read and written on all four DOSes and on each controller:** the log gives `16447 sectors of 512 bytes` and `disk0 part 0 -> D:` for the partitioned stick and `2880 sectors of 512 bytes` and `disk0 part 0 -> D:` for the stick with no table; `CHKDSK` gives 2,044 allocation units (2,026 free after the files) and 2,841 (2,710 free); both written files equal on the host.
- **A volume with no table is a unit as itself** (section 4.5, "which partitions get units"), read as a stick of the size of a floppy.
- `FORMAT` of a FAT12 volume and a stick of the size of a floppy that DOS formats were not read.

## FDISK on sticks the BIOS numbered (task 3.3)

`--scenario fdisk`: a 32 MB stick with one FAT16 partition and a 64 MB stick whose sector 0 holds an MBR with only its signature (no partition entry) are attached at boot, so that SeaBIOS numbers them 81h and 82h (the log: `3 BIOS disk(s)`) and the driver serves their INT 13h calls (`BIOS disk 81h is slot 0`, `BIOS disk 82h is slot 1`). At the prompt: `FDISK`; its menu; option 5, the table of fixed disks; option 4 for the first stick's partition; the third disk made current; option 1, a primary partition of the whole disk; the restart `FDISK` asks for; then `DIR` of the new letter before it is formatted, `FORMAT E: /U` answered as it asks, `DIR`, the two files written and the 64 KB compared, `CHKDSK`; after QEMU closed the image, the partition table `FDISK` wrote and both files read on the host.

| DOS | Controller | Checks | `FDISK`'s table of disks (MB) | Partition made on disk 3 | After it |
|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 25 of 25 | 255, 31, 63 | type `06h`, start 63, 129,969 sectors | below |
| MS-DOS 6.22 | `usb-ehci` | 25 of 25 | the same | the same | the same |
| MS-DOS 6.22 | `qemu-xhci` | 25 of 25 | the same | the same | the same |
| FreeDOS 1.4 | `piix3-usb-uhci` | 25 of 25 | 1,023, 31, 63 | type `06h`, start 63, 130,977 sectors | below |
| FreeDOS 1.4 | `usb-ehci` | 25 of 25 | the same | the same | the same |
| FreeDOS 1.4 | `qemu-xhci` | 25 of 25 | the same | the same | the same |

- **`FDISK` reaches both sticks through the driver's INT 13h service:** the sizes of the three disks, the first stick's partition (`D:`, `PRI DOS`, 31 MB, FAT16) and a write of the partition table to the second, which is on the stick at the host (type `06h`, start 63, signature `55AAh`).
- **The restart:** MS-DOS 6.22's `FDISK` restarts the machine itself ("System will now restart") and the driver loads again; FreeDOS's `FDISK` ends at the prompt after "You MUST restart your system", and Ctrl+Alt+Del was typed. After either the log gives `3 BIOS disk(s) ... 3 drive(s) DOS has of them`, `BIOS disk 82h is slot 1`, `disk0 part 0: already a DOS drive through the BIOS, skipped` and `disk1: no volume DOS can use`: the new partition is DOS's own drive `E:` through the BIOS, and the driver gives it no unit.
- **The unformatted drive:** `DIR E:` on MS-DOS 6.22 answers `Invalid media type reading drive E` and on FreeDOS `Error reading from drive E: DOS area: general failure`, a critical error answered F. `FORMAT E: /U` made it a FAT16 volume (MS-DOS 6.22: 66,396,160 bytes, 2,048-byte units, 32,420; FreeDOS: 67,060,224 bytes, 32,672 units; FreeDOS's `FORMAT` wants the whole word `YES`), the files were written through the driver's INT 13h service and compared in the guest, `CHKDSK` agreed (32,387 and 32,639 units free), and both files were equal on the host in the partition `FDISK` made.
- **`FDISK` did not set the new partition active** on either DOS (the table's flag is 0); it is the second disk's table, not the boot disk's.

### The blank stick: issue 0009

`--variant blank` makes the second stick all zero, as bought (no signature in sector 0), on UHCI. With the driver loaded the driver does not serve it (`BIOS disk 82h: sector 0, CRC-32 b2aa7578, no boot signature: not matched`, no `is slot` line for it), and:

| DOS | Driver | Checks | What `FDISK` did |
|---|---|---|---|
| MS-DOS 6.22 | loaded | 4 of 7 | its menu, then `Unable to access Drive 3.`; Esc ended it |
| FreeDOS 1.4 | loaded | 7 of 11 | its table of disks lists two disks (1,023 and 31 MB), not the third |
| MS-DOS 6.22 | not loaded (`--no-driver`, the measure) | 23 of 25 | three disks (255, 31, 63), the partition made, the restart, `FORMAT`, the two files written and compared and equal on the host |
| FreeDOS 1.4 | not loaded | 23 of 25 | the same (partition type `06h`, start 63, 130,977 sectors) |

The two checks not passed in each measure are the driver's banner and the count of the driver's banners after the restart, which cannot hold with no driver. So the stick and the BIOS allow it; with the driver loaded, `FDISK` cannot reach a stick the BIOS numbered whose first sector has no signature. Issue 0009; roadmap question 300.

## What was not read

- A machine and real sticks; a stick of that kind as bought (a real stick's first sector, a stick with a superfloppy volume in sector 0 and a BIOS that numbers it); a BIOS other than SeaBIOS.
- FAT12 on a stick of the size of a floppy on MS-DOS 7.1 and 8.0; `FORMAT` of a FAT12 volume; FAT12 in an extended partition.
- `FDISK` on a stick plugged in after loading (it is not a BIOS disk, and `FDISK` lists only BIOS disks); `FDISK` on the disk DOS starts from; `FDISK` on MS-DOS 7.1 and 8.0; a partition of more than 2 GB made by `FDISK` (FreeDOS's large-disk question was answered N); an extended partition made by `FDISK`; `FDISK /MBR`; deleting a partition.
- `SCANDISK` on the 5 GB volume; MS-DOS 8.0's `SCANDISK` (the start floppy has none).
- A disk above 2 TB (`blkmodel` only); OHCI (the readings are on UHCI, EHCI and xHCI); every reading single.

## The files

Each run's screens, port `E9h` log, QEMU's command line and `result.json` were kept outside the repository with the guests, and deleted with them after this record was written; the script that made them is `tests/dos-host/readrun.py`.
