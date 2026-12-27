# The clusters left allocated on FreeDOS 1.4 after a suspend during a copy, read

`docs/testing/dos-host-guest-rounds-restart-apm.md` found lost clusters on the stick's FAT after `tests/dos-host/apmrun.py --fake --powerloss --timed` on FreeDOS 1.4 with the build of `dev` at `3e60cd5`: in four of ten runs on this machine and all ten on the second machine, with `BIG.BIN` at 0 bytes (issue 0016). This record reads where they come from and reads the current build again. **Every reading here is an emulator reading, in QEMU, each configuration read once (single);** none was taken on a machine. No code changed: this record, a line of the testing index, a paragraph of issue 0016 and a line of the earlier record are all the branch adds.

## What was built

| Build | Built | `RDCUDOS.SYS` | `RDCUCORE.BIN` |
|---|---|---|---|
| `dev` at `3e60cd5` (the old build: before the stop that holds a disk, design record 0002, section 4.42) | on the second machine, `scripts\build.ps1 -Target src`, exit 0 | 32,224 bytes, `6206fff96ccd0580f42db82c8285c19e11b11e6470af744de8d7cc7347e2abfa` | 218,992 bytes, `10eee650ca830f4e7fae6f377b8c7ff19ce1695b39419999e768ffb3b0fdee51` |
| `dev` at `bd3176f` (section 4.42 and the shell's three lines in) | the same | 33,456 bytes, `225b5f9301599cccc9858c8226b16b67029224ab6e2c30f16a8578b79fa3fb4b` | 232,560 bytes, `adaf76c4320bb079006eb48ae7e06939506d670fafe84982950f4235264240af` |
| `dev` at `4e545e9` (the current build; `dev` has since moved to `806be32`, which changes no file under `src/` or `tests/`) | the same; its `build.log` ends at the line `scripts\build.ps1` writes just before its `exit 0` for `-Target src` (lines 694 and 695), the host suites and altered copies before it at 0 failures (`tscalter`: 14 altered copies, 0 not failed as they must) | 33,456 bytes, `a2901720a2c92d5dec4ba034ee04f4268c50107c3e3ff5df2fed406970cbc939` | 233,264 bytes, `330a22ceb6f15ffab4303710a4b7d3e99d72420f87cee9f3da65869066feac7e` |

The old build's hashes are those `dos-host-guest-rounds-restart-apm.md` gives. Each at rdc-usb-core `7b54ca0` and rdc-usb-class-drivers `a049a7f` (`src/dos/core.commit`, `src/dos/class.commit`). The current build's files were copied to this machine for its runs; the hashes of the copies are the same.

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -m 32`, `-cpu pentium`; the base images of `docs/testing/winusb-1.2-baseline.md` (the same files, by SHA-256, on both machines), each run on a qcow2 overlay over its base image. The old build's run, made with the rig of its own tree, used `-machine pc,usb=off,smm=off` (its `qemu.cmd.txt`). FreeDOS 1.4's image holds kernel build 2043 and `FreeCom version 0.86 - WATCOMC` (the boot screen and the image's `COMMAND.COM`).

## The readings

`apmrun.py --fake --powerloss --timed`, the steps of `dos-host-apm-timed.md`; HIMEM or HIMEMX alone (`raw`) unless named. "Held" and "back" are the counts of the driver's `held across the suspend` and `is back: served as before` lines.

| Build | System | Controller | Memory | Made on | Checks | `BIG.BIN`, `BIGR.BIN` | The stick's FAT | Held, back | The longest start |
|---|---|---|---|---|---|---|---|---|---|
| `3e60cd5` | FreeDOS 1.4 | `qemu-xhci` | raw | the second machine | 147 of 150 | 0 bytes, none | both copies equal; 2,048 lost clusters from cluster 2307 | 0, 0 (`D: removed` 12 times) | 271 ms |
| `bd3176f` | FreeDOS 1.4 | `usb-ehci` | raw, vcpi | the second machine | 150 of 150, 149 of 149 | 4,194,304 bytes each | both copies equal, no lost cluster | 24, 11 | 56 and 37 ms |
| `bd3176f` | FreeDOS 1.4 | ICH9's EHCI and three UHCI | raw | the second machine | 150 of 150 | 4,194,304 bytes each | both copies equal, no lost cluster | 24, 11 | 346 ms |
| `4e545e9` | FreeDOS 1.4 | `usb-ehci` | raw | this machine | 150 of 150 | 4,194,304 bytes each | both copies equal, no lost cluster | 23, 11 | 39 ms |
| `4e545e9` | MS-DOS 6.22 | `usb-ehci` | raw | this machine | 139 of 139 | 4,194,304 bytes each | both copies equal, no lost cluster | 22, 10 | 12 ms |

In the old build's run the three checks not passed are the two copies and the lost clusters. The copy to the stick ended within a second with `Unable to write to file 'D:\BIG.BIN'` and the copy from it with `Unable to read from file 'D:\BIGS.BIN'`, as in the earlier record. In the five runs of the later builds no write was refused or dropped (no `write to a changed unit refused` or `dropped` line), no disk was `no longer held`, and no critical error was asked in any step. Each log has one `D: removed`, after `apm: no BIOS hand-back: the start follows at once`.

## The lost chain, read on the stick

The old build's run kept the stick's image. Read on the host (the boot sector, both FATs and the root directory; 512-byte sectors, 4 to a cluster, so 2,048 bytes a cluster, FAT16):

- `BIG.BIN`'s directory entry: start cluster 0, size 0.
- The lost clusters are one chain, 2307 to 4354 in order, ended by `FFFFh`. It lies between `W11.BIN` (clusters 2275 to 2306) and `W13.BIN` (from cluster 4355).
- 2,048 clusters of 2,048 bytes are 4,194,304 bytes, the length of `F4M.BIN`, the file copied. The first 180 clusters (2307 to 2486, 368,640 bytes) hold `F4M.BIN`'s first 368,640 bytes, each at its own place in the file, and the other 1,868 are zero.

The earlier record's counts on this machine fit the same chain: 1,283 lost from cluster 3072 and 515 from cluster 3840 if contiguous, each would end at cluster 4354 (3,072 + 1,283 and 3,840 + 515 are 4,355). Each begins at the first cluster of a FAT sector (256 entries a sector: 3072 is 12 times 256, 3840 is 15). That the earlier sectors of the chain were not on the disk in those runs is inferred; those images were not kept.

## Where the chain comes from, read in FreeDOS's source

FreeDOS's sources were read from the FreeDOS project's repositories, FreeCOM's at `https://github.com/FDOS/freecom` and the kernel's at `https://github.com/FDOS/kernel`, at the versions on the image:

| File | Version | SHA-256 |
|---|---|---|
| FreeCOM `cmd/copy.c` | FreeCOM 0.86, commit `f1b8f4f464eae5a70348b6d362484d733d45c427` | `de695c12e912452b09fde24346a5ef5dd20f3dd87ac54e855ecfe628d900cc2e` |
| FreeCOM `lib/truncate.c` | the same | `84594b1043230e30431a8e9c4a3d34451489010648994452be98bd18f5908aa6` |
| kernel `kernel/fatfs.c` | kernel build 2043, commit `4f7bdda16a84c416a82a2616aa67335ca4f2bd74` | `fe8d9bfb7fd79ef008981c4b1ef7c9226e1dcb6822a267d5b7db77d673df7661` |

- FreeCOM's `COPY` of one binary file sets the length of the file it makes before it copies a byte: `copy.c` 389 to 410, `lseek(fdout, filelength(fdin), SEEK_SET)` and then `truncate(fdout)`, its comment saying this "writes all required entries to the FAT". `truncate` (`truncate.c`) is INT 21h `4000h` with CX 0, a write of no bytes at that offset.
- In the kernel a write of no bytes past the file's end extends the file: `rwblock` (`fatfs.c` 1189) calls `dos_extend` (1215), which calls `map_cluster` with `XFR_WRITE` (1049 to 1069) and so allocates the chain to the offset, cluster by cluster, through `extend` (882); then the size is set to the offset and the clusters past it freed (1239, 1240). The FAT's sectors are changed in the kernel's buffers.
- The directory entry, the start cluster and the size, is written at the close: `dos_close` (214 to 231) calls `dir_write_update`.

Inferred from the source, the log and the final image, with the old build: `COPY` presizes the file, so the whole 2,048-cluster chain is allocated before the data; the old stop takes the stick out during the copy (`D: removed` at each suspend); and the failure leaves allocated FAT entries with no directory entry naming the chain. FreeCOM then closes the file and deletes it (`copy.c` 430 to 434); what those calls did on the stick was not traced. That is what the stick shows: the chain at its full length behind an entry of start 0 and size 0, and the file's first 180 clusters of data. When those FAT sectors are written to the disk is not read. That it is the removal and not the driver's writes is inferred from the five later runs: there the stick is held across the suspend (section 4.42), the copy ends, and no cluster is lost. The driver has no write cache of its own: a DOS write is written to the device before the request is marked done (`dos_rw`, `src/common/rdcublk.c` 902 to 959, through `blk_write_abs`, 99), and the only write marked done unwritten is section 4.11's drop (`stale_write`, 890 to 895, logged `write to a changed unit dropped`; no such line in these runs).

MS-DOS 6.22's `COPY` was not read; none of the earlier MS-DOS 6.22 runs found lost clusters.

## Not read

- A machine. The other eighteen configurations of the current build (FreeDOS 1.4 and MS-DOS 6.22 on each controller and memory mode), and the old build on EHCI and ICH9 on the second machine, are left for after the first release (repeat runs).
- Why the earlier runs found the chain in all ten runs on the second machine and in four of ten on this one; that it follows where the timed suspend falls in the copy and when FreeDOS writes its FAT sectors is inferred.
