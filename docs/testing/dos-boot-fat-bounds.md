# The loader's FAT reader held to the volume

What was run for design record 0017's edits B21 and B22 (section 10.1, "The chain held to the volume"; roadmap task 15.2, questions 759 to 764), and what was read. Host readings only. The two loader readings in QEMU named below are queued and have not been read. Nothing here is ticked.

## What changed

`src/boot/rdcubfat.inc`: `disk_init` takes the volume's last cluster from the BPB (the count of its clusters plus 1, at most `0FFF6h`) and refuses a BPB with no data area or less than one cluster of it; `fat_next` answers 1 for an entry that is no cluster of the volume and `0FFFFFFFFh` for a FAT sector it cannot read; `file_read` refuses an entry or a first cluster outside the volume, and a chain whose entry after the file's last cluster is not an end mark, setting `fat_bad`. `src/boot/rdcuboot.asm`: `fatal` shows `the boot disk's FAT is damaged` in place of the read error's line where `fat_bad` is set. `scripts/arrival/boot-ranges.json`: the edits that make these lines, each pinned with its reason; B11's two constants back to WINUSB's, the mark now refused as past the volume.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/ldrfat`, from `dev` at `7017949` |
| WINUSB 1.4-pre | `src/dos/wuboot.asm` `1607262f6a4dd2c62afa17e43e7aab3c7ec2c0e06186f96459724875ab2ac6b3`, `src/dos/wubootbs.asm` `278e439ee585f341b11ece168ab2a1fe20d254ac5ef87783b8ff0eff27ed6350` (record 0017, section 13) |
| `RDCUBOOT.BIN` | 5,156 bytes, its CRC-32 `873A41F5` written by `scripts/bootcrc.py`, SHA-256 `2156dd324709917b1304378696fb3ab8cc63894db27627e42072533a0fc2fc46`, from NASM 3.02 |
| `RDCUBS.BIN` | 512 bytes, SHA-256 `57cb123c0bbd1f110c98fa379284d9bd53c34a06c0fb1a106bec3d965ad522dd`, as `dos-boot-sector.md` has it: `rdcubs.asm` is not changed |

## WINUSB 1.4-pre

Read in the snapshot's files above: `wuboot.asm`'s `fat_next` (its lines 548 to 597) takes any entry below `0FF8h` (FAT12) or `0FFF8h` (FAT16) and at least 2 as the next cluster, with no bound by the volume; `file_read` (646 to 716) reads each cluster it is given and stops at the file's size without requiring the saved next entry to be an end mark; `disk_init` (414 to 453) counts the clusters for FAT12 or FAT16 and keeps no bound. `wubootbs.asm`'s `.clu` (124 to 176) reads until an end mark with no bound. Neither check is there: not solved in WINUSB 1.4-pre.

## The checks

| Check | Read |
|---|---|
| `scripts/arrival/dosranges.py --map scripts/arrival/boot-ranges.json --source-dir <the snapshot> check` | 3 files, 45 ranges, 51 edits; `src/boot/rdcubs.asm`, `src/boot/rdcuboot.asm` and `src/boot/rdcubfat.inc` 0 differences; 0 failures |
| `tests/boot/boottest.py run` (Python 3.14, NASM 3.02, the first build host) | 123 checks, 0 failed |
| `tests/boot/boottest.py alter` (the same) | 30 altered copies, each failing at least one check; the copies as they are, 0 failed |
| `tests/boot/ldrtest.py run` (the same) | 57 checks, 0 failed; at most 186,903 instructions in a case |
| `tests/boot/ldrtest.py alter` (the same) | 30 altered copies, each failing at least one check; the file as it is, 0 failed |
| The whole build | Not run on this branch: the batch's build runs it |

The fake BIOS of both tests now counts a read past the volume (its BPB's sectors after the hidden ones) as a fault of the case; the boot sector, whose limits (question 679) let it follow a damaged chain, is held to that only where it must load the file whole.

**`boottest.py`'s new cases**, each read by the FAT reader through `fattest.asm`, which now ends with code 4 where `file_read` refused the chain (`fat_bad`) and 3 where a read failed: on a 1.44 MB floppy (clusters 2 to 2,848, room in the FAT for 3,072 entries) the first cluster 1, just past the volume and at `0FF0h`; cluster 1, the cluster just past the volume and cluster 3,000 in the chain; the volume's last cluster in the chain (read whole); a chain that loops back, a cluster that is its own next, the last cluster's next the first, a chain longer than its file, and `RDCUCORE.BIN` with its last cluster's next inside the file; on FAT16 partitions, the cluster just past the volume in the chain, and a run of clusters that goes on from the volume's last into the one past it; 65,526 clusters with `0FFF7h` before the last and the chain whole through it (the cap at `0FFF6h`); BPBs whose total ends before and at the data area, and a 720 KB BPB with less than a cluster after it. The cases that were read errors for a chain (a free cluster, a chain cut short, the bad cluster's mark) now end with code 4.

**`ldrtest.py`'s new cases**: a BPB whose total ends before the data (`the boot disk's BPB is not one RDCUBOOT can read`); `RDCUCORE.BIN` with a cluster just past the volume, cluster 3,000 and cluster 1 in its chain, and its first cluster past the volume; a 20,000-byte `RDCUCORE.BIN` that starts, and the same with its chain looping back and with its last cluster's next the first. Each damaged one shows `the boot disk's FAT is damaged`, a key, INT 18h, the vectors and `40:13h` as they were, and no read past the volume.

**Altered copies.** `boottest.py`: B10 undone (`jb .bad` made `jb .done`), the range check in `fat_next` taken out, the first cluster's check taken out, B22 undone (no end mark asked for), a FAT sector not read made a damaged FAT (twice: in `fat_next`, and at the size), each of the two BPB refusals taken out, the last cluster one too many, the cap taken out; B11's two altered copies of WINUSB's constants are gone with the constants. `ldrtest.py`: the damaged FAT said as a read error, and every read error said as a damaged FAT.

## Read in a guest

Not read yet: the readings `ld-fd14` and `ld-msdos622` (FreeDOS 1.4 and MS-DOS 6.22, each started by the loader from its own floppy) are queued.
