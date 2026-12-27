# The file systems named, and a controller said to be polled, read in QEMU

Readings for roadmap tasks 3.9 and 4.8 (questions 393 (i) and (iv); design record 0002, section 4.37; design record 0012, T10): a letter and a label for each partition of the file systems WINUSB 1.4-pre names, and `UNKNOWN`; a controller with no interrupt line shown as `polled` by the DOS tool. Emulator readings, each single; no machine was read.

## What was built

Branch `wt/fsnames` at `5c33c5a`, rdc-usb-core `86e0fd7e8b15f0a006f8fc1913b2141853daa9ff` and rdc-usb-class-drivers `427c03e71f57afc5d51a094e2e22e9dd9fffec97`, checkouts at those commits, compiled unmodified, by `scripts\build.ps1 -Target src`, every host test passing. After that commit only documents changed. The readings were first made with the build of `604571a` (`RDCUCORE.BIN` of 207,296 bytes, `bfbfc17ff54e1aeaf478c84186ad78ab1b0b981132af04295e788f0c373d2478`), with the same results, and made again with this one after the boot sector names were taken with the fields beside them and the tables bounded; the reading of the tool is of the first build, the tool being the same bytes.

| File | Bytes | SHA-256 |
|---|---|---|
| `RDCUDOS.SYS` (the bytes of `dev` at `fbf3150`) | 30,944 | `b7683b4ff6a7aa54f2693185ff7f153417f7902ac99e04bb6f6b28cd9572e42e` |
| `RDCUCORE.BIN` (`dev`: 205,784) | 207,352 | `dbe0ff91316addb7628a4eb01384c39664080b976d776ef9c8581f319d04cd88` |
| `test\RDCUCORE.BIN`, used on OHCI | 207,892 | `0949ad2684e5e912f1f63d8dc6987064fe83370192e8ef4ec3a39dd04b33410f` |
| `RDCUINFO.EXE` (`dev`: 49,500) | 49,574 | `f2939ed9a41c48dce97e367e3fd1367f2be0024a2f7937e697a2e74504ab7fe5` |

QEMU 11.1.0 (commit e470268ff4), its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, up to five guests at once, each on a qcow2 overlay over its base image, the base only read; MS-DOS 6.22 and FreeDOS 1.4 as in `docs/testing/winusb-1.2-baseline.md`, the XMS driver alone. The overlays and the sticks' images were deleted when this record was written, but for those of the first build's `fdisk` and `format` runs, which the maintainers delete themselves.

## On the build host

- `blkmodel`: 875 checks, 0 failures; `fsalter`: 78 altered copies of `rdcublk.c`, each failing as it must. `tooltest`: 213 checks, 0 failures, among them a controller with line `FFh`, 0, 16 and 15 in each of the two places.
- File systems made by their own programs, the first 132 KB of each put into a partition of its size and read by `rdcublk.c` under the model (a program not tracked). Named as they should be: ext2 and ext4 (e2fsprogs 1.47.2), XFS (xfsprogs 6.18.0), LUKS 1 and 2 (cryptsetup 2.8.4), APFS (apfsprogs 0.2.1), F2FS (f2fs-tools 1.16.0), HFS+ and HFSX (hfsprogs 540.1), HFS (hfsutils 3.2.6), Linux swap (util-linux), UFS1 and UFS2 (makefs 20190105), JFS (jfsutils 1.1.15), ISO 9660 with and without Joliet and Rock Ridge, and with UDF as a bridge, which is named `UDF` (genisoimage 1.1.11), UDF of 512-, 2,048- and 4,096-byte blocks (udftools 2.3), Btrfs (btrfs-progs 6.17.1), NTFS (ntfs-3g 2022.10.3), exFAT (exfatprogs 1.3.2); FAT16 and FAT32 (dosfstools 4.2) DOS's, FAT32 the placeholder for DOS 6.22. UFS2 was first not found, its super block being at 8 KB as `makefs` writes it; looked for there since. No volume was made of ReFS, BitLocker, HPFS or ReiserFS, nor UFS2 by `newfs` (64 KB): those rest on the specifications section 4.37 names and the model's images.

## The sticks

`readrun.py --scenario stor --variant fs`: two GPT sticks, each entry a partition of 2 MB that holds the signature (with the fields beside a boot sector name) and a pattern elsewhere. Stick A, sixteen entries: FAT16 (16 MB, with a file), Microsoft reserved, then ReFS, BitLocker, XFS, LUKS, Btrfs, F2FS, HFS, UDF, ISO 9660, Linux swap, APFS, JFS, ReiserFS, UFS. Stick B, ten: BIOS boot, a partition with nothing known, NTFS, exFAT, HPFS, ext, HFS+, Microsoft reserved, another with nothing known, FAT16. Stick A is plugged in; `DIR` of every letter; a file of 1 KB and one of 64 KB written to the FAT16 volume and compared; a copy, `MD`, `DEL` and `TYPE` at placeholders, `CHKDSK` of one; stick B plugged in beside it; both unplugged, stick B plugged in alone; a copy to `UNKNOWN` and `FORMAT` of `UNKNOWN` and of NTFS; then both sticks' bytes outside the FAT16 volumes compared on the host with what was made, and the files read there. `--variant fsboot`: stick A there at the start, no switch.

| Reading | DOS | Controller | Checks | Observed |
|---|---|---|---|---|
| `fs`, `/R:16` | MS-DOS 6.22 | `piix3-usb-uhci`, `pci-ohci`, `qemu-xhci` | 32 of 32 each | Stick A: `D:` FAT16, `E:` to `R:` the fourteen in the table's order, each label the file system's; none for the reserved partition. Stick B beside it: `S:`, `UNKNOWN`; the log `no free drive letter for partition 1 (use /R:n)`; the FAT16 volume after it none. Alone: eight letters, the FAT16 one last and read |
| `fs`, `/R:16` | FreeDOS 1.4 | `piix3-usb-uhci`, `usb-ehci`, `qemu-xhci` | 32 of 32 each | The same letters and labels |
| `fs`, no switch | MS-DOS 6.22, FreeDOS 1.4 | `piix3-usb-uhci` | 27 of 27 each | Two letters. Stick A: `D:` FAT16, `E:` `REFS`, the rest none, the log naming partition 2. Stick B beside it: none, the log naming partition 0. Alone: `D:` `UNKNOWN`, `E:` `NTFS`; its FAT16 volume, last in the table, none |
| `fsboot` | MS-DOS 6.22 | `piix3-usb-uhci` | 23 of 23 | The driver asked for more: fifteen letters, all of stick A's |
| `fsboot` | FreeDOS 1.4 | `piix3-usb-uhci` | 7 of 7, the letters not among them | None: the BIOS numbered the stick, and on FreeDOS every partition of such a disk is left to FreeDOS's own drives (section 4.5's rule, `already a DOS drive through the BIOS`), which reads no GPT. The FAT16 volume has no letter there either, as before this change |
| `gpt`, `/R:3` | MS-DOS 6.22, FreeDOS 1.4 | `piix3-usb-uhci` | 14 of 14, 19 of 19 | As before: FAT16 and FAT32, none for the reserved partition |
| `ext`, `/R:4` (a primary and two logical drives) | MS-DOS 6.22, FreeDOS 1.4 | `piix3-usb-uhci` | 16 of 16 each | As before |
| `4k` | MS-DOS 6.22, FreeDOS 1.4 | `usb-ehci` | 15 of 15 each | As before |
| `fdisk` (a partition made on a stick there at the start, the restart, `FORMAT`) | MS-DOS 6.22, FreeDOS 1.4 | `piix3-usb-uhci` | 25 of 25 each | As before: the new partition, not formatted yet, DOS's own drive, not given a second letter |
| `hostrun.py --part 5 --scenario format` | MS-DOS 6.22, FreeDOS 1.4 | `piix3-usb-uhci` | 14 of 14 each | A stick formatted through its letter: no placeholder on the way |

What DOS did at a placeholder, on both systems, nothing reaching the disk:

- `DIR`: the label, no file, at once. `TYPE` and `DEL` of a file that is not there: file not found. `CHKDSK`: an empty volume of 2,560 bytes.
- A copy: MS-DOS 6.22 `Write protect error writing drive R`, FreeDOS 1.4 `write-protection violation attempted`, once; after Fail, no file copied. `MD`: the same, once on MS-DOS and three times on FreeDOS.
- `FORMAT` of `UNKNOWN` and of NTFS alike: FreeDOS 1.4's ends with `write-protect error`, `Program terminated.`; MS-DOS 6.22's, after its question is answered Y, ends with `Divide overflow` at `Formatting   4K` and returns to the prompt, the machine going on. It is the placeholder's size of five clusters, WINUSB's (NTFS's was the same before this change by its code; not read on the build before). The partition's bytes were unchanged.

## The tool

`toolrun.py --no-irq 03.0` on `piix3-usb-uhci`: SeaBIOS always gives a controller a line, so the register 3Ch of the controller was written 0 from QEMU's monitor, the machine stopped for it, until the driver began its log. MS-DOS 6.22 and FreeDOS 1.4: 0 failures; the status, `/T` and `/H` each print `UHCI ... at 00:03.0, polled, 2 ports`, the driver's log `polled: no line assigned`. A controller with a line prints it as before (the host test).

## Not read

A machine; a real stick; a volume above 2 TB; Windows 3.x's File Manager at sixteen letters; a disk cache with placeholders beyond the disk cache's own readings.

## Earlier runs

A first run of `fs` with `/R:16` on both systems with the build before the merge of `dev` (rdc-usb-core `0877504`) gave the same letters and labels; two of its 31 checks failed by the script (a text expected of `DIR` that an empty volume does not print; the labels compared in another case). On FreeDOS the script at first had no answer to `FORMAT`'s question for a label, and expected `Directory of`, which FreeDOS does not print for an empty volume: those four runs were made again with the script as it is now, and the table gives them.
