# 0020: The disk read benchmark

**Status: proposed, built.** Roadmap task 4.6 (D17); questions 580 to 588, decided under the maintainers' standing instruction (the words as at question 480), review pending; not the maintainers' own choice. The program's name, `RDCUBNCH.EXE`, is record 0001's, section 5.1, accepted with its other names by the maintainers' answer to question 27. The comparison with WINUSB's benchmark is record 0001, section 8.

**Rests on:** record 0007 (the programming interface: the installation check, the public block, `RDCU_FN_DISKS` and `RDCU_FN_RAWREAD`, which adds no function for this program); record 0012 (the DOS tool, whose way of finding the driver, of retrying a busy answer and of saying a refusal this program takes); record 0013, T6 (the writes of WINUSB 1.4-pre's benchmark); the feature table's row "The benchmark writes, to a file and to a raw disk" (a file: yes; a raw disk: no).

## 1. What WINUSB's benchmark does

WINUSB 1.2's `src/tools/dskbench.c` (155 lines, commit `931b07f`; `candidate/winusb/tools/dskbench.c`, SHA-256 `4aa630be17acb52b848d29f29adec775e08e4738b7352a7cc25240f1f799ac01`) builds `DSKBENCH.EXE`, a 16-bit DOS program in the large model. It reads one target in blocks and gives the time and the rate:

- **A DOS drive** (`d:` or `/D:d`): INT 25h in its large-partition form (`absread`, lines 20-50), the sectors counted as 512 bytes (line 116: `total = mb * 2048UL`).
- **A raw disk** of WINDISK (`/R:n`, multiplex id `WIN_MPLEX_DISK`) or of WINUSB (`/U:n`, `WIN_MPLEX_USB`): `WINF_RAWREAD` on INT 2Fh (`raw_read`, 52-70), with `/N` its count-only form (bit 31), nothing copied to DOS's memory.
- `/M:mb` (32 by default), `/B:sectors` (64 by default, held to 1 to 127), `/S:start`; a switch it does not know is passed over.
- **The clock**: the BIOS's tick count at `0040:006Ch` (`ticks`, 15-18), the run begun at a tick's edge (120, 137), 55 ms counted for each tick (`result`, 72-78).

WINUSB 1.4-pre's `src/tools/dskbench.c` (SHA-256 `4c1d0b892c349a570a00ccd93619ba525b6a461e71f2b01fb50b09d21c03a3d4`) adds `/W`, a raw write of `A5h` bytes from `/S` on with no question asked, and `/F:file`, a file written with `_dos_creat` (an existing file of that name emptied), closed, opened and read back, the file left on the disk; its read paths are 1.2's line for line (the two files compared, line endings set aside).

### 1.1 What is wrong in it, and whether WINUSB 1.4-pre solved it

Each was read in the source; none was run on WINUSB.

| | Defect or limit | WINUSB 1.2 | WINUSB 1.4-pre | Here |
|---|---|---|---|---|
| W1 | **A raw read that moves fewer sectors than asked skips sectors.** WINUSB's `WINF_RAWREAD` holds the count to the disk's `maxxfer` and to its 64 KB bounce buffer (`core/corent.c`, `WINF_RAWREAD`, 715-734), but the loop moves on by the block asked (`lba += chunk`, 148) while it counts the bytes it was given (147). On a disk of 4,096-byte sectors the default block of 64 sectors is held to 16, so 48 of each 64 sectors are passed over and the run ends four times further into the disk than it says | Present | Not solved: `dskbench.c` 1.4-pre's raw read loop is 1.2's, and its `corent.c` (SHA-256 `6d0ab0c429b50406c5ac850786128c04b52cd587d2f26f45c62c55e431af591b`), `WINF_RAWREAD`, still holds the count the same way (745-765), with `msc.c` (SHA-256 `9c48b78d418fc5331054ffc476580d8ff703f41c56ff595791271fce3c507714`) setting `maxxfer` to 64 KB over the block size (242) | B5: `bn_go` goes on from the last sector a transfer moved; the host test's measure models WINUSB's loop and finds the skip (section 7) |
| W2 | **The sector is taken as 512 bytes.** A DOS drive's block is `/B` times 512 bytes into the 64 KB buffer: a drive of 4,096-byte logical sectors would be asked for up to 127 of them, 508 KB, into 64 KB. A raw disk's run of `/M` megabytes counts `mb * 2048` sectors' bytes | Present | Not solved (the same lines) | B4: the sector size from DOS (INT 21h `36h`) or from `RDCU_FN_DISKS`, the block held to the buffer's whole sectors |
| W3 | **A run that crosses midnight** gets a tick count less than its start, an unsigned difference of about 2^32 ticks | Present | Not solved | B5: `bn_ticks`, the day's 1,573,040 ticks added back |
| W4 | **The rate's arithmetic.** 55 ms a tick where a tick is 65,536 / 1,193,182 s (54.925 ms), the bytes divided by the milliseconds before they are scaled, and 1,048 bytes a millisecond taken for a megabyte a second: each off by a part in a thousand or so | Present | Not solved | B5: `bn_result`, from the timer's rate in 64-bit arithmetic |
| W5 | **The disk's end.** A raw read past it is answered as an error (`raw read failed`) with the part read counted | Present | Not solved | B4: the run held to the disk's sectors, its end said |
| W6 | **A FAT32 drive**: only INT 25h is tried. MS-DOS 7.10 reads a FAT32 drive's sectors by INT 21h `7305h` (its FAT32 interface; that INT 25h refuses such a drive there is that interface's documentation as remembered, not read for this record). FreeDOS 1.4 refused INT 25h on its FAT32 drives in this record's readings: its own `C:` and a FAT32 stick were read by `7305h` (`docs/testing/dos-benchmark.md`) | Present | Not solved | B6 |
| W7 | **The file test** empties an existing file of the name given and leaves its own file on the disk | Not in 1.2 | Present | B7: a new file only, deleted after |
| W8 | **A busy driver** (`WINE_BUSY`) ends the run | Present | Not solved | B3: tried again, as the DOS tool does |
| W10 | **A busy driver's answer taken as done.** `raw_read` reads the status from the request block (69), which the driver's busy answer does not write (`winstor.asm`, `callcore`, 473-531: `-1` in `EAX`), so the status reads as the fill left it, 0, `WINE_OK`, and nothing was read. The same in `RDCUBNCH.EXE` before question 698, the driver's busy answer being `RDCU_E_BUSY` in `AX` alone (`src/dos/rdcucall.inc`, `.busy`), so a busy raw read was said as one that gave nothing, and was not tried again (inferred from the code; no run) | Present | Not solved: `dskbench.c` (SHA-256 `4c1d0b892c349a570a00ccd93619ba525b6a461e71f2b01fb50b09d21c03a3d4`) reads the block's status in both its calls (70, 91), its `winstor.asm`'s `callcore` answering busy as 1.2's (607-674) | B3: the status from `AX` (record 0007, section 3.3; question 698), by `src/dostools/rdcucall.c`, as the DOS tool's |
| W9 | **The clock is read through a pointer that is not volatile** in `while (t0 == ticks())`; a compiler may read it once and wait for ever. WINUSB's binary is not known to do so; this is the source's form. And a 16-bit program reads the 32-bit count as two words: the timer's interrupt may carry between them, a reading 65,536 ticks off | Present | Not solved | B9 |

## 2. What it measures, and what it does not

The benchmark reads in sequence and gives the time the reads took. Of a DOS drive it measures DOS's path with whatever is below it (a disk cache, the BIOS, this driver's INT 13h service or its block device). Of a raw disk it measures this driver's interface, the storage core and the controller, and with `/N` the device and the controller without the copy to DOS's memory. Of a file it measures DOS's file system with its buffers and any disk cache: with a cache that keeps what was written, the read back is the cache's speed. A raw write is not offered (the feature table's row, record 0013, T6).

## 3. What changes, against WINUSB's file

`src/dostools/rdcubnch.c` arrives from WINUSB 1.2's `dskbench.c` by the range map (`scripts/arrival/dos-ranges.json`): lines 1-71, 80-91 and 154-155 placed there with the edits B1 to B9, lines 72-79 (`result`) and 92-153 (the command line, the usage and the two read loops) left out as replaced by `src/dostools/rdcubrun.c` and the program's own functions. `rdcubrun.c` and `rdcubnch.h` are written new: the run with no DOS call in it, so that the host test runs the same code.

- **B1, the names.** The interface's header `rdcuapi.h` and its names (`rdcu_apireq`, `RDCU_FN_`, `RDCU_E_`); the banner `RDCUBNCH (draft)`.
- **B2, the command line** (`bn_args`). `d:` or `/D:d`, `/U:n` (0 to 255), `/F:file`, `/M:mb` (1 to 4,095, so that the bytes fit 32 bits), `/S:sector`, `/B:sectors`, `/N`, `/?`; exactly one target; `/N` with `/U` only, `/S` not with `/F`. A switch not known, a value out of range or not a number, or two targets is refused with the usage (question 586). WINDISK's `/R` is not carried (another package, D4; question 580); WINUSB 1.4-pre's `/W` is not known.
- **B3, the driver.** Found as the DOS tool finds it (record 0012, T2): the ids `C0h` to `FFh` asked, the public block's signature `RDCB` and the interface's major version checked; a driver of another major named. `RDCU_E_BUSY` is tried again up to 18 times a tick apart, the status read from `AX`, where the driver's busy answer is given alone, by the DOS tool's call (`src/dostools/rdcucall.c`; record 0012, section 5; W10); the other refusals are said as the tool says them. Only a raw disk needs the driver: a DOS drive or a file is read whether it is loaded or not.
- **B4, the disk.** `RDCU_FN_DISKS` gives the disk of index `n` (the index `RDCUTRDO /P` shows as `diskn`), its sector size and its sectors; a disk with no medium is refused, a start at or past its end refused, and a run held to its end, which is said (question 588). Past 32 bits of sectors the end is the 32-bit sector numbers' own. The block is `/B` sectors, 32 KB by default (64 of 512 bytes, WINUSB's default), at least one and at most the whole sectors of the 65,535-byte buffer (127 of 512 bytes, 15 of 4,096), for a DOS drive as well (question 583).
- **B5, the run** (`bn_go`). From a tick's edge, transfers of the block (the last one shorter) from the start, each going on from the last sector the one before it moved, never past the sectors asked; a transfer that moves no whole sector, or fails, ends the run with the part done counted and the sector named. The ticks over one midnight (`bn_ticks`). The result line (`bn_result`), WINUSB's form, from the timer's rate (1,193,182 Hz over 65,536 counts a tick) in 64-bit arithmetic, a run of no tick counted as one; under a second a second line says that the BIOS's clock steps by 55 ms (question 585).
- **B6, FAT32 drives.** The run's first sector is read once before the clock starts by INT 25h; where that fails, by INT 21h `7305h` with the same packet (DOS 7.10's FAT32 call, which FreeDOS also answers), the carry set before the call, since a DOS without the function returns with the carry as it found it and AL 0, and the run then uses it, said on the `Reading` line (question 582). Where both fail the error is said and nothing is timed.
- **B7, the file test** (WINUSB 1.4-pre's `/F`, written here; question 581). The file is created only where there is none (`_dos_creatnew`): an existing file is refused, never emptied. `/M` megabytes of `A5h` bytes are written in blocks, the file closed inside the time, opened and read back, and deleted; a write that stops (a full disk) is said and the part written counted, and the file is deleted all the same. The close's answer is checked: a close that fails is said, the read back is not made, and the exit code is 3.
- **B8, the exit codes** (question 584): 0 the run done; 1 the usage, not enough memory, or the driver not found; 2 the driver away (Windows has the controllers, or it stands aside) or busy; 3 no such disk or drive, no medium, a read or write that failed, or the file refused. A refusal of the driver's in the middle of a raw run is said as the DOS tool says it, with its exit code, after the part done is given.
- **B9, the clock** read through a volatile pointer, word by word, the high word read again until it holds.

## 4. The command line and the screen

```
RDCUBNCH (draft) - sequential read benchmark
usage: RDCUBNCH d: [/M:mb] [/B:sectors] [/S:start]
       RDCUBNCH /U:disk [/M:mb] [/B:sectors] [/S:start] [/N]   (a disk of the driver, see RDCUTRDO /P)
       RDCUBNCH /F:file [/M:mb] [/B:sectors]   (writes a new file, reads it back, deletes it)
  /N  measure the device only, without copying into DOS memory
```

A run says what it reads (`Reading 16 MB from disk0 (model) in 64-sector blocks...`) and one result line, `Raw disk: 16384 KB in 20.21 s = 810 KB/s (0.79 MB/s)` (a reading's, QEMU's UHCI), or for the file test two (`File write:`, `File read:`). Every string is a draft (`AGENTS.md`, user-visible strings); `docs/using/dos-benchmark.md` gives them to the user.

## 5. Options not taken

- **WINUSB's file as it is** (W1 to W9 kept): its numbers would be wrong on the disks of 4,096-byte sectors that record 0002, section 4.25, serves.
- **A finer clock** (the timer chip's counter read for each block, as the driver's own clock does without a time stamp counter): the BIOS's steps of 55 ms make a short run rough, which the program says (B5) and a larger `/M` mends; a program of its own reading the timer chip would also race the BIOS's tick handler. Question 585.
- **The raw write** (`/W`): not wanted (the feature table, record 0013, T6).

## 6. Limits

- The time is the BIOS's, in steps of 55 ms; a run under a second is marked, not refused.
- A DOS drive's run past the drive's end ends in DOS's read error at its end; the drive's size is not asked.
- The file test needs `/M` megabytes free; a cache that keeps written data makes the read back the cache's.
- At most 4,095 MB a run.

## 7. How it is tested

**The host test,** `tests/dostool/bnchtest.c`, with `rdcubrun.c`, built for the build host, a failure to stop the build, and as the 16-bit `BNCHTEST.EXE` for the guest, with `RDCUBNCH.EXE` itself, by lines of `scripts/build.ps1` and `build.sh`; the readings below used a build of `-Target src` with those lines applied: the command line (every switch, its bounds and refusals), the blocks of each sector size, the ticks over midnight, the sectors of a run, the run against a fake disk (all moved; a last block shorter; a driver that moves 4 of 15; a count of bytes that is not whole sectors; more than asked; the disk's end, a start at it, a run that ends there; an error; a transfer of no whole sector; a run over midnight; the file's close inside the time), and the result's lines byte for byte. The measure: WINUSB 1.2's raw read loop (`dskbench.c` 131-140), modelled in the test, run against a driver that moves 16 of 64 sectors, reads 1,024 sectors' bytes and skips 48 of each 64; `bn_go` on the same kind of driver reads every sector once. 68 checks.

**The range map** (`scripts/arrival/dosranges.py check`) compares `rdcubnch.c` with WINUSB's lines and the edits by C tokens; **the installer's host test** (`tests/installer/insttest.c`) holds `RDCUBNCH.EXE` among the names its journal may record.

**In QEMU** (`tests/dos-host/bnchrun.py`), on MS-DOS 6.22 and FreeDOS 1.4, with UHCI, OHCI, EHCI and xHCI: `BNCHTEST.EXE`; the BIOS's stick as a DOS drive (and from a first sector past it, both calls failing) and raw (with `/N`, `/B:127`, past its end, a start at its end, a disk that is none); the file test, and an existing file refused, the stick's image read after; the IDE disk for comparison; a second stick plugged in, FAT32 on FreeDOS, read through its letter and raw; the driver's log kept. The readings are `docs/testing/dos-benchmark.md`.

## 8. Questions

The roadmap's questions 580 to 588, each decided under the maintainers' standing instruction (the words as at question 480), review pending; not the maintainers' own choice: 580 the raw disk's switch, 581 the file test, 582 FAT32 drives, 583 the sector size and the block, 584 the exit codes, 585 the clock, 586 the command line read strictly, 587 the installer's list, 588 the disk's end.
