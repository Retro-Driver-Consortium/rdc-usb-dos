# The DOS host's fourth milestone: USB mass storage as DOS drives, read in QEMU

What RDCUDOS.SYS and RDCUCORE.BIN of design record 0002, section 4.5, do on MS-DOS 6.22 and FreeDOS 1.4: rdc-usb-class-drivers' storage core and WINUSB's block layer, on rdc-usb-core's UHCI, OHCI and EHCI cores and its interim seam, polling only, give USB sticks drive letters, and keep the letter DOS gave a stick SeaBIOS numbered at boot by answering that drive number's INT 13h calls after the take-over. **Every reading here is an emulator reading, in QEMU**; none was taken on a real machine. Each configuration of the tables was read **once** (a single reading; the main runs each include a warm restart, so each of their figures comes from two boots of one run). Nothing was patched.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-host-4`; the driver's code at `6998566` (record 0002, section 4.5, committed before the code at `d304800`), the test script at `7eeb84b`. `RDCUDOS.SYS` 20,688 bytes, SHA-256 `5912b0b2abfc4a41013aede93302ab76fa0597e562936ca3e955f18deb15296a`; `RDCUCORE.BIN` 89,452 bytes, `70a4da45c959512bb8ec541104e4f99acaf98d74fe475615dfe030c1a9a20b51`; the test build's `RDCUCORE.BIN` (record 0002, section 4.5: `RdcUsbOhciOutPackets` 32, used on OHCI only) 89,504 bytes, `081847421c416f847d507defb8c28590eb4475a8fbc053686310b361ad5aa132`. 168,800 bytes with BSS and stacks once loaded (the map: 78,590 bytes of code, 10,810 of constants and data, 54,764 of BSS with the 16 KB work stack, the 24 KB core stack). The third milestone's were 16,032 and 51,964 bytes |
| rdc-usb-core | Commit `259f46bb0704986709d64923d87b3ba903085bc5` (`src/dos/core.commit`), read from a clone at that commit, since the sibling checkout's `dev` had moved on to commits that change `src/include`; its `src/include`, `src/common`, `src/uhci`, `src/ohci` and `src/ehci`, compiled unmodified |
| rdc-usb-class-drivers | Commit `cba9443c457cabf1f9c0b277d73c47cdd346cd86` (`src/dos/class.commit`), read from a clone at that commit; its `src/storage/usbmsc.c`, compiled unmodified with its `src/storage` and rdc-usb-core's `src/include` on the include path |
| Build | `scripts\build.ps1 -Target src` with the pinned Open Watcom 2 and NASM 3.02, WINUSB's options for its core image (`-q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei`), no library linked: no warning, no name left unresolved, no runtime helper of Open Watcom called (the 64-bit arithmetic of WINUSB's `blk.c` is written with the image's helpers, an edit the range map pins). `scripts\build.ps1` with no target still builds the candidate's 13 targets |
| The PIT clock's model test | Run by the build, unchanged: 14,300 checks, 0 failures |
| The range check | `python scripts/arrival/dosranges.py check`: 0 failures, five source files (`src/core/blk.c` added), seven destinations; `--self-test` 0 failures. `python scripts/arrival/arrival.py check`: 0 differences in the candidate's 73 files; `self-test` 0 failures |
| Source of the adapted parts | WINUSB 1.2, https://github.com/ages2001/WINUSB, commit `931b07fed072d1234be0c9c70c0760d43a746722`: `src/core/blk.c` into `src/common/rdcublk.c`; `src/dos/winstor.asm`'s `int13s`, `i13xfer` and `i13api` into `src/dos/rdcui13.inc`, its `bios_geom`, `read_bds` and `show_units` into `src/dos/rdcublki.inc`, and its block device header, request path, INIT end and messages into `rdcudos.asm`, each with the edits `scripts/arrival/dos-ranges.json` pins |

**Compiling the storage core with Open Watcom 2.** `usbmsc.c` compiled with no warning under `-wx -we`, unchanged, and needed no service the seam lacks: its upcall `OsScsiMediaChange` is the host's, as rdc-usb-class-drivers' record 0004, section 4, lists it. No obstacle to report there.

## The emulator, the guests and the sticks

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32` (or `-cpu 486`). The runs went five at a time beside each other and beside other QEMU processes on the same host, which held its processors busy throughout; so a run's figures include whatever its host thread lost, and none is a machine's figure. The guests are the installed disks of the baseline reading (`docs/testing/winusb-1.2-baseline.md`), each copied before use, with the third milestone's start files ("raw", "VCPI", "high").

The sticks are images `tests/dos-host/hostrun.py --part 5` makes for each run: an MBR with no disk signature and one partition from sector 63 (FAT16, 32 MB; or FAT32, 64 MB), holding `S1K.BIN`, `S64K.BIN` and `S8M.BIN` (1 KB, 64 KB and 8 MB of a seeded stream, the same bytes as `C:\RDCU\F*.BIN`) and a name file. QEMU's `usb-storage` on each; a stick present at boot has a `bootindex` after the IDE disk's, so that SeaBIOS numbers it (`81h`, `82h`) and DOS gives it a letter before `CONFIG.SYS` runs. The controllers as the third milestone's: `piix3-usb-uhci`, `pci-ohci`, `usb-ehci` alone, ICH9's EHCI with its three UHCI companions.

## What each run did

The main scenario (`--scenario main`), each run:

1. Boot with stick B on a root port (SeaBIOS's disk `81h`, DOS's `D:`). The driver's banner, the self-test, the storage core registered, the BIOS disks' sectors and the match in the log.
2. `DIR D:`; for each size, `COPY D:\S<size>.BIN C:\RDCU\RB<size>.BIN`, `COPY C:\RDCU\F<size>.BIN D:\W<size>.BIN`, the 1 KB and 64 KB pairs each compared by `FC /B` in the guest. Every command after `CLS`; a critical error answered `F` and counted as a failure.
3. Stick P plugged in by QMP `device_add` behind a hub on root port 2 (UHCI, OHCI, ICH9's companion) or on root port 2 (EHCI alone, which takes no hub): the letter the log gives it, `DIR`, the same copies, `CHKDSK`.
4. Ctrl+Alt+Del with both sticks in: SeaBIOS now numbers both; `DIR D:` and `DIR E:` show the files written before; a 64 KB copy from `E:` compared by `FC /B`; `MEM`.
5. QEMU stopped by QMP `quit`, waited for by its PID; then every `W*.BIN` on each stick image and every `RB*`/`RP*` file on the guest's disk compared with its bytes on the host.

The 8 MB pair is compared in the guest only by the host's comparison: MS-DOS 6.22's `FC /B` had taken more than six minutes, unfinished, over two 8 MB files on `C:` alone in a trial run under this host's load, so `--fc8m` was not given; every 8 MB copy was compared byte for byte on the host after QEMU closed the images.

The other scenarios: `twin`, two sticks at boot made with the same first sector (stick A's image copied whole, then one file replaced), each written and read 64 KB on its own letter; `fat32`, a FAT32 stick plugged in after loading; `unplug`, a stick unplugged by QMP `device_del` 2.5 s into `COPY /B X:\S8M.BIN NUL` and again into an 8 MB write, DOS's critical error answered `F`, then plugged again; `format`, `FORMAT` of a plugged stick answered as it asks, then a 64 KB file written, compared, and `CHKDSK`.

## The readings

The main table: the main scenario on each controller, MS-DOS 6.22 and FreeDOS 1.4, raw, VCPI and loaded high (24 runs, 52 checks each). "6/6" is the six runs of that column.

| Check | UHCI | OHCI (test build) | EHCI alone | ICH9 EHCI and companions |
|---|---|---|---|---|
| Banner, self-test, XMS view, the storage core registered | 6/6 | 6/6 | 6/6 | 6/6 |
| BIOS disk `81h` matched to the stick and served (log) | 5/6: not under FreeDOS loaded high | 5/6, as UHCI | 5/6, as UHCI | 5/6, as UHCI |
| `D:`: `DIR`, the 1 KB, 64 KB and 8 MB copies both ways, `FC /B` (1 KB, 64 KB) | 5/6; FreeDOS high: DOS's critical errors (below) | 5/6, as UHCI | 5/6, as UHCI | 5/6, as UHCI |
| The plugged stick: a letter (the first unit, `E:`), `DIR`, the copies, `FC /B`, `CHKDSK` | 6/6, behind the hub | 6/6, behind the hub | 6/6, root port 2 | 6/6, behind the hub on the first companion |
| Warm restart: both sticks numbered by SeaBIOS (`81h`, `82h`) and served, `DIR D:` and `DIR E:` with the files written, 64 KB read and compared, `MEM` | 5/6, as above | 5/6 | 5/6 | 5/6 |
| On the host after QEMU closed the images: every file written to a stick, and every file read from one to `C:`, equal to its bytes | 6/6 (FreeDOS high: the plugged stick's only) | 6/6, as UHCI | 6/6, as UHCI | 6/6, as UHCI |
| No wait off the work stack or with the lock held; the work stack's bottom intact | 6/6 | 6/6 | 6/6 | 6/6 |

Every other check of the 24 runs passed; the only failures are those of FreeDOS 1.4 loaded high, the same on all four controllers, below.

The other scenarios, MS-DOS 6.22 and FreeDOS 1.4, raw, once each:

| Scenario | Controller | MS-DOS 6.22 | FreeDOS 1.4 |
|---|---|---|---|
| Two sticks with the same first sector at boot | UHCI; ICH9 | 26/26 checks each: `81h` and `82h` each matched to its own stick, no ambiguous match; `DIR D:` shows `TWINA.TXT`, `DIR E:` `TWINB.TXT`; 64 KB written and read on each, compared in the guest and on the host | The same, 26/26 each |
| A FAT32 stick plugged in after loading | UHCI | The placeholder of record 0002, section 4.5: `DIR D:` "Volume in drive D is FAT32", "File not found"; a copy to it "Write protect error writing drive D", `F`, "Fail on INT 24", 0 copied (9/9 checks) | `DIR`, the three sizes both ways, `FC /B`, the host's comparison: 24/24 |
| Unplug during a read, then during a write; plugged again | UHCI | Read: "Read fault error reading drive D", `F`, "Fail on INT 24 - D:\S8M.BIN", the prompt; write: three critical errors ("Write fault error writing drive D", then twice "Invalid disk change writing drive D" as DOS wrote back its buffers), `F` each, the prompt; `DIR C:\RDCU` after; plugged again, the same letter, the first `DIR` met DOS's "Invalid disk change" for the lost buffers once, `F`, then `DIR` and a 64 KB read compared (22/22) | Read: "Error reading from drive D: DOS area: read fault", `F`, "Unable to read from file", the prompt; write: three critical errors ("write fault", then "drive not ready" writing and reading), `F` each, the prompt; plugged again as MS-DOS (22/22) |
| The same | EHCI alone | The 8 MB read had ended before the unplug (EHCI read it in under 2.5 s), so the unplug during a read was not made (21/22); the write as on UHCI | The same (21/22) |
| `FORMAT` of a plugged stick | UHCI | "Existing format differs from that specified", Y, "Formatting 31.34M", "Format complete.", in 6.8 s; then `DIR`, 64 KB written and compared, `CHKDSK` (14/14) | "Safe QuickFormat complete.", in 5.3 s, the word `YES` typed as it asks; then the same (14/14) |
| The main scenario on `-cpu 486`, the PIT clock | UHCI raw; ICH9 loaded high | 52/52 each | UHCI raw 52/52; ICH9 loaded high: the FreeDOS loaded high case below |

**FreeDOS 1.4 loaded high: the BIOS's stick not served.** Under FreeDOS's JEMM386 with the driver loaded high, SeaBIOS's reads of its USB disk at INIT wrote neither the HMA's buffer nor the upper memory block's (each filled with `E5h` first and found as it was: "BIOS disk 81h: the BIOS did not read sector 0"), so the disk was not matched, the INT 13h service passed `81h` on to SeaBIOS, and every access to `D:` ended in "Error reading from drive D: DOS area: sector not found" with `F` (14 critical errors per command, each soon after the last); the plugged stick and everything else of those runs passed. Read on all four controllers and on `-cpu 486`. Under MS-DOS 6.22's EMM386 loaded high the HMA served, on every controller. This is the limit record 0002, section 4.5, writes. A block of conventional memory asked of DOS during INIT (INT 21h `48h`) was tried for it at a build not kept: FreeDOS 1.4 then halted at the end of `FDCONFIG.SYS` with "dos mem corrupt ... PANIC: before 4a: MCB chain corrupted".

**Earlier builds, read and then changed** (each change in record 0002, section 4.5, "as built"; none of these runs is in the tables):

- Twice in about thirty runs under the host's load, the counter's calibration at INIT came out near 30,000,000 kHz, ten times the 3,000,000 of every other run; the image's 1.5 s boot wait then took about 15 s, the shell's boot loop ended at its 10 s guard ("USB still settling after 10 s"), and the match came after INIT had decided not to hook INT 13h, so `D:` failed as without the driver. The service is now hooked wherever the BIOS has a hard disk. The calibration itself (WINUSB's `calibrate`, the first milestone's) is not changed; in the runs of the tables the calibration read 2,994,327 to 6,455,932 kHz (twice the common figure in a few boots, never ten times), no boot loop ended at its guard, and so the hooked-later path was not read.
- The first milestone's self-test failed its clock check twice under the host's load (a 1 ms stall measured at two to six times its length), and the driver was not installed; it now takes the best of three stalls, and no self-test failed in the runs of the tables.
- Loaded high, the first build read each BIOS disk's sector into the HMA only: under FreeDOS's JEMM386 the stick's sector 0 read as the buffer's previous content; under MS-DOS's EMM386, once, the IDE disk's sector 0 read without its boot signature. The fill with `E5h` and the second buffer came from these.

## The take-over and the match

In every MS-DOS run and every FreeDOS run not loaded high, the log reads the IDE disk (`80h`: its sectors 0, 63, 64 and its root directory's first sector) and the stick (`81h`: 0, 63, 64, 190) through the BIOS before the take-over, then, at the boot wait's end, "BIOS disk 81h is slot 0 (QEMU QEMU HARDDISK): its INT 13h calls are served here", "disk0 part 0: already a DOS drive through the BIOS, skipped" (MS-DOS: its drive data tables name the partition; FreeDOS: every FAT partition, as WINUSB), and the units from `E:`. The IDE disk matched no USB disk and was left to the BIOS. After the warm restart both sticks were BIOS disks and both were matched, `82h` to the stick plugged in before the restart, by the same sectors.

**The twins** (the WINUSB defect of the baseline's finding 9): the two images' sectors 0, 63 (the boot sector) and 64 (the first FAT sector) were the same, their CRC-32s equal in the log (for example `525fbb65`, `933fb3cc`, `f97576d1` for both, FreeDOS on UHCI), and their root directories' sector 190 differed (`294ea17e` against `2d425774`); each BIOS disk matched exactly one stick, `81h` the one on root port 1. Two sticks equal in all four sectors and in size (a whole-stick copy), the ambiguous case, was not read.

**The functions served**, as read: DOS's own reads and writes of `D:` and `E:` through INT 13h, the counts in the image's figures: 91 to 141 INT 13h transfers by the end of a main run's second boot, none failed. Which functions each DOS called was not logged; `08h`, `15h`, `41h` and `48h` are answered from what was read at boot and were not checked one by one.

## Throughput and the figures

**Throughput**, KB/s, 8 MB over the host's seconds from typing `COPY` to the prompt back (so with DOS's own work and `C:`'s), main runs on the counter's clock (`-cpu pentium`), each column's range over its runs; under TCG and a loaded host, not a machine's figure:

| | UHCI | OHCI (test build) | EHCI alone | ICH9 |
|---|---|---|---|---|
| `D:` (INT 13h service) read, to `C:` | 128 to 206 | 229 to 752 | 1,078 to 2,482 | 1,078 to 2,482 |
| `D:` write, from `C:` | 123 to 197 | 84 to 297 | 999 to 2,276 | 999 to 2,276 |
| The plugged stick (block device) read | 196 to 589 | 616 to 1,820 | 1,223 to 2,731 | 589 to 694 (behind the hub, on the companion) |
| The plugged stick write | 184 to 589 | 109 to 773 | 1,170 to 2,482 | 565 to 677 |

FreeDOS loaded high is left out of the `D:` rows. On `-cpu 486` (the PIT clock) the same 8 MB took 11.8 to 16.6 s on UHCI (490 to 690 KB/s), and FreeDOS loaded high on UHCI moved the plugged stick's 8 MB at 589 KB/s on the counter's clock, against about 200 in the other UHCI runs; why is not told apart here. On OHCI the test build's 32-packet limit on OUT transfers (rdc-usb-core record 0009) is what QEMU needs for writes larger than its own limit; writes there are slower than reads.

**The figures** (the image's lines on port `E9h` after the second boot of each main run, as the earlier milestones'): the heap in use 95,152 (OHCI) to 122,608 bytes (ICH9) of 256 KB, of it 72 KB and 8 KB blk.c's bounce and sector buffers; DMA pages 38 (OHCI) to 54 (UHCI, ICH9) of 192, each stick's 64 KB buffer 16 of them; the work stack's high-water mark 1,616 to 1,624 of 16,384 bytes (692 in the third milestone), the core stack's 464 of 24,576; the worker's longest stretch between a resume and its next park 4,236 to 11,751 us; the longest deferred run up to 19,999 us; whole timer calls by the shell's counter up to 4,918 to 38,718 us per run, 0 to 13 of 5 ms or longer by the end of a run; the image's own timer calls up to 4,252 to 20,008 us. A storage request is served by back-to-back timer calls, each under the 2 ms test budget before its first park (record 0002, section 4.5), so a request adds calls, not longer ones; the long calls are, as in the third milestone, those the host's thread lost time in and those that wrote long lines to port `E9h`. In the unplug runs `OsDmaFree` was called at each detach and its 16 pages handed out again at the next attach ("freed 2, reused 2" over two unplugs).

On `-cpu 486`: channel 0 in mode 2, divisor 65,536, in every boot; by the last figures of a run, 965,482 to 1,229,651 readings, the edges Q counted 270 to 280, equal to the shell's IRQ0s or one fewer; one edge lost in one run (MS-DOS raw on UHCI, "lost 1 (at most 1 in a call)"), none in the others; no edge unseen by the phase, no count back, no mode change.

**Sizes and memory.** `RDCUDOS.SYS` resident 8,185 bytes (the third milestone's 4,728: the block layer's control block with 16 units' BPBs and labels, 2,260 bytes, the request blocks and loop, the INT 13h service and its tables), at segment `02A3h` (MS-DOS raw), `03A6h` (VCPI), `CE4Ch` (loaded high), `0333h` (FreeDOS raw and VCPI), `CD0Ah` (loaded high); the XMS block 1,212 KB (16 KB of tables, the image with BSS and stacks, the 1 MB pool, 4 KB of slack), locked at physical `01000000h` in every run. Two units at the first boot of a main run (`E:`, `F:`, "RDCUDOS: drives E: F:": one stick found at boot, its partition plus one, below the default of two); three at the second, with two sticks found at boot (WINUSB's rule counts their partitions whether or not DOS has them through the BIOS).

## What else was seen

- After `FORMAT` on MS-DOS 6.22, `DIR` gave the volume's old serial number, not the one `FORMAT` printed: blk.c answers the IOCTL "get media ID" from the unit's copy made at attach, which `FORMAT`'s writes do not renew (WINUSB's behaviour, kept).
- DOS's "Invalid disk change" prompt for the unplugged stick printed the label with one byte more and a serial number "0000-FF00": blk.c points DOS at the unit's 11-byte label, which is not followed by a zero (WINUSB's layout, kept).
- After an unplug during a write, the stick's FAT had lost clusters (a zero-length `W8M.BIN` and 1.8 MB less free): what DOS had allocated before the failure; `CHKDSK` was not run on it.

## What was not read

- Real machines and 86Box; MS-DOS 5.0, 7.x and 8.0; JEMMEX, QEMM, 386MAX, DEVLOAD; Windows above the driver.
- Booting from a USB stick (a machine whose boot disk is the stick).
- The ambiguous match (two sticks equal in size and in all four sectors), and so the "not ready" answer for it.
- A match made after INIT (the hook for it is built; the case did not come in the runs of the tables).
- UAS (switched off), CBI, devices with blocks other than 512 bytes, write-protected media, a card reader with several LUNs, extended partitions, GPT, a stick with more partitions than units, `/R:n` itself (the default was read), the letter given again when a stick is plugged into another port.
- The INT 13h functions one by one (`08h`, `15h`, `41h`, `48h`, the "done" functions), a nested INT 13h or device request.
- SCANDISK (only `CHKDSK`); `CHKDSK` after an unplug.
- `FC /B` in the guest of the 8 MB files (compared on the host instead).
- Interrupts; xHCI; the hand-back at a restart.

## Where the run files are

Each run's screens, screendumps, port `E9h` log, QEMU command line, stick images and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/hostrun.py --part 5`.
