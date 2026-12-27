# The DOS host after the merges: storage on six controllers read again, the stop after HIMEM, the calibration

What `RDCUDOS.SYS` and `RDCUCORE.BIN` do on `dev` after the merge of the fourth milestone's branch (design record 0002, section 4.5) beside the interim xHCI core (section 4.6), with rdc-usb-core's interrupt and removal changes (its record 0012) and the counter's calibration repeated until two readings agree (section 4.5, "Changed while built"). **Every reading here is an emulator reading, in QEMU**; each configuration of the tables was read **once** (a single reading; each main run includes a warm restart, so its figures come from two boots of one run). Nothing was patched.

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `de19f83` for the driver; `tests/dos-host/hostrun.py` at `7d829d9` (part 5's `--hc xhci` and `nec`) and `03f2b47` (`--unplug-after`, for the runs named "early unplug"). `RDCUDOS.SYS` 20,688 bytes, SHA-256 `5912b0b2abfc4a41013aede93302ab76fa0597e562936ca3e955f18deb15296a`; `RDCUCORE.BIN` 104,372 bytes, `0d98395263c450b85d580920fa4922ff19a7dd5ea76ae48ecedd95ead5f79052`; the test build's (used on OHCI only) 104,424 bytes, `68946443785db228ffde850abe6c94e448a8d6d209504f88569563e6ed84a104` |
| rdc-usb-core | `3daf9d1ba44433c23dd98f124872a3025c5aeb5d` (`src/dos/core.commit`) |
| rdc-usb-class-drivers | `3aaa20805f0b243dbcd5dec085913f00b4aa4e64` (`src/dos/class.commit`); its `src/storage` the same as at the commit pinned before, `cba9443` |
| Build | `scripts\build.ps1 -Target src`: no warning, the PIT clock's model test 14,300 checks, 0 failures; `scripts\build.ps1` (the candidate) 13 targets built; `python scripts/arrival/dosranges.py check` 0 failures, `--self-test` 0 failures; `python scripts/arrival/arrival.py check` 0 differences in the candidate's 73 files |

## The emulator and the guests

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4) with its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), TCG, `-machine pc,usb=off -cpu pentium -m 32` (or `-cpu 486`), on a Windows build host. Up to ten QEMU processes ran beside each other (six of the matrix, four of the boot counts), so the host's processors were busy throughout and a figure includes whatever a run's thread lost. The guests are copies of the baseline's installed MS-DOS 6.22 and FreeDOS 1.4 disks, with the start files "raw", "VCPI" and "high" of the earlier milestones. The scenarios are `hostrun.py --part 5`'s, as `dos-host-fourth-milestone.md` describes them.

On `qemu-xhci` and `nec-usb-xhci` (6 USB 2.0 and 4 USB 3.0 ports), part 5 puts the stick SeaBIOS numbers at boot on QEMU port 1, a USB 3.0 port (SuperSpeed, root port 1), and the stick plugged in after loading on QEMU port 5, a USB 2.0 port (high speed, root port 9), with no hub. Every xHCI run's log names the first `super speed` on root port 1 and the second `high speed` on root port 9.

## Storage: the main scenario

Six controllers, MS-DOS 6.22 and FreeDOS 1.4, raw, VCPI and loaded high: 36 runs, 52 checks each.

| | UHCI | OHCI (test build) | EHCI alone | ICH9 EHCI and companions | `qemu-xhci` | `nec-usb-xhci` |
|---|---|---|---|---|---|---|
| MS-DOS 6.22 raw | 52/52 | 52/52 | 52/52 | 52/52 | 52/52 | 52/52 |
| MS-DOS 6.22 VCPI | 52/52 | 52/52 | 52/52 | 51/52 (a) | 52/52 | 52/52 |
| MS-DOS 6.22 loaded high | 52/52 | 52/52 | 52/52 | 52/52 | 52/52 | 52/52 |
| FreeDOS 1.4 raw | 52/52 | 52/52 | 52/52 | 51/52 (a) | 52/52 | 52/52 |
| FreeDOS 1.4 VCPI | 52/52 | 52/52 | 52/52 | 52/52 | 52/52 | 52/52 |
| FreeDOS 1.4 loaded high | 28/52 (b) | 28/52 (b) | 28/52 (b) | 28/52 (b) | 28/52 (b) | 28/52 (b) |

A passing run: the banner, the self-test, the storage core registered; the stick SeaBIOS numbered (`81h`) matched and served, `D:` kept; `DIR`, 1 KB, 64 KB and 8 MB copied to and from it, the 1 KB and 64 KB pairs compared by `FC /B`; the stick plugged in after loading given a letter, the same copies, `CHKDSK`; a warm restart with both sticks numbered by SeaBIOS (`81h`, `82h`) and served, a 64 KB read compared, `MEM`; no wait off the work stack, the work stack's bottom intact; every file written to a stick and every file read to `C:` equal to its bytes on the host after QEMU closed the images.

- (a) "After the restart: 82h served": at the warm restart SeaBIOS offered one USB disk only. The log's reads through the BIOS name `80h` and `81h` and no `82h`, so the stick plugged in before the restart (behind the hub on the first companion) was not numbered by SeaBIOS at that boot. The driver gave it its own letter as for any stick, and everything else of the two runs passed. In the four other ICH9 main runs SeaBIOS numbered both. It happens before the driver loads; why SeaBIOS left it out is not read.
- (b) The limit of section 4.5, as `dos-host-fourth-milestone.md` read it, now on all six controllers: under FreeDOS's JEMM386 loaded high, SeaBIOS's reads of its USB disk at INIT wrote neither buffer, `81h` was not matched, and `D:` failed with DOS's critical errors; the 24 checks of that stick (and of `82h` after the restart) failed, every check of the plugged stick passed. The maintainers have decided to keep it as a documented limit (roadmap D47).

## Storage: the other scenarios

MS-DOS 6.22 and FreeDOS 1.4, raw, once each.

| Scenario | Controller | MS-DOS 6.22 | FreeDOS 1.4 |
|---|---|---|---|
| Two sticks with the same first sector at boot | UHCI, ICH9, `qemu-xhci`, `nec-usb-xhci` | 26/26 on each: each BIOS disk matched to its own stick | 26/26 on each |
| Unplug during a read, then a write, 2.5 s after the copy was typed; plugged again | UHCI | 22/22 (the read: one critical error; the write: three; `F` each, the prompt back) | 22/22, the same counts |
| The same | EHCI alone | 21/22: the 8 MB read had ended before the unplug | 21/22, the same |
| The same | `qemu-xhci`, `nec-usb-xhci` | 20/22 each: both 8 MB copies had ended before the unplug | 21/22 each: the read had ended before the unplug |
| Early unplug: the same, 0.6 s after the copy was typed | UHCI | 22/22 | 17/22 (c) |
| The same | EHCI alone | 22/22 | 17/22 (c) |
| The same | `qemu-xhci`, `nec-usb-xhci` | 21/22 each: the 8 MB read (SuperSpeed) had ended before the unplug; the write: three critical errors, `F` each, the prompt back, plugged again and read | 16/22 each: the read had ended; (c) |
| The main scenario on `-cpu 486`, the PIT clock | `qemu-xhci` (MS-DOS raw), `nec-usb-xhci` (FreeDOS raw) | 52/52 | 52/52 |

- (c) **FreeDOS 1.4, a stick unplugged early in a write: the critical errors do not end.** With the unplug 0.6 s after `COPY C:\RDCU\F8M.BIN D:\W8M.BIN` was typed, on every controller read (UHCI, EHCI, `qemu-xhci`, `nec-usb-xhci`), FreeDOS raised "Error reading from drive D: DOS area: read fault", then "drive not ready" with "Run chkdsk: Bad FAT I/O: 0x00000016", and after each `F` another, 103 critical errors in 240 s, the prompt never back. The driver answered every request: the log shows the disk gone, `D:` removed, and each later request refused as not ready. When the stick was plugged again it was registered and given `D:` again, and FreeDOS's writes of its buffered sectors were then refused with "invalid disk change" (blk.c's rule for a changed unit, WINUSB's), each `F` again followed by another. MS-DOS 6.22 in the same runs answered three critical errors and came back to its prompt, and FreeDOS did so with the 2.5 s unplug, which came during the file's data. So FreeDOS 1.4's kernel keeps retrying its FAT's I/O after `F` while the unit stays changed or gone; whether the driver should answer such a unit otherwise (as an empty drive, or "changed" once more before refusing) is not settled here.
- An unplug during a read on EHCI and xHCI, and during a write on `qemu-xhci` and `nec-usb-xhci` at 2.5 s, was not read: the copy had ended before the unplug.
- `OsDmaFree` and the runs it keeps (section 4.5) in every unplug run: "handed back 32 in 2 call(s), reused 2": each detach gave back its stick's 16 pages, and the next attach took them again.

## Throughput and figures

8 MB over the host's seconds from typing `COPY` to the prompt back, KB/s, every main run on the counter's clock and the two on `-cpu 486`; FreeDOS loaded high left out of the `D:` rows. Under TCG on a loaded host, not a machine's figure.

| | UHCI | OHCI (test build) | EHCI alone | ICH9 | `qemu-xhci` | `nec-usb-xhci` |
|---|---|---|---|---|---|---|
| `D:` read | 302 to 645 | 671 to 2,482 | 396 to 2,482 | 661 to 2,101 | 509 to 4,551 | 1,672 to 3,034 |
| `D:` write | 379 to 661 | 422 to 871 | 661 to 1,950 | 602 to 2,101 | 773 to 4,551 | 1,223 to 2,731 |
| Plugged stick read | 443 to 677 | 1,412 to 3,034 | 640 to 2,482 | 385 to 677 | 819 to 4,551 | 900 to 4,551 |
| Plugged stick write | 443 to 616 | 491 to 900 | 390 to 2,482 | 191 to 661 | 731 to 4,551 | 688 to 3,901 |

The image's figures on port `E9h`, the highest of each run's lines, the range over the runs of each controller (main, twin and unplug runs):

| | UHCI | OHCI | EHCI | ICH9 | `qemu-xhci` | `nec-usb-xhci` |
|---|---|---|---|---|---|---|
| Runs | 12 | 6 | 10 | 8 | 13 | 13 |
| Work stack used, of 16,384 bytes | 1,440 to 1,628 | 1,620 | 1,428 to 1,616 | 1,616 to 1,628 | 1,484 to 1,672 | 1,484 to 1,672 |
| Core stack used, of 24,576 bytes | 476 | 476 | 476 | 476 | 476 | 476 |
| Longest work stretch, us | 4,339 to 88,732 | 7,568 to 57,707 | 7,447 to 67,825 | 5,565 to 107,232 | 3,741 to 78,388 | 3,551 to 66,775 |
| Longest deferred run, us | 8,290 to 26,031 | 9,798 to 25,540 | 2,959 to 35,723 | 9,248 to 80,232 | 1,579 to 46,229 | 1,457 to 43,165 |
| Longest of the image's timer calls, us | 8,299 to 88,760 | 14,048 to 57,732 | 7,486 to 67,892 | 9,258 to 107,363 | 4,442 to 78,421 | 5,541 to 66,796 |
| Heap in use, bytes of 262,144 | 95,680 to 107,952 | 95,152 | 96,224 to 103,952 | 118,064 to 122,608 | 109,104 to 133,232 | 109,104 to 133,232 |
| DMA pages, of 192 | 26 to 54 | 38 | 22 to 42 | 46 to 54 | 31 to 58 | 31 to 58 |
| Log ring at most, of 16,384 bytes; lines cut | 1,529 to 1,710; 0 | 1,589 to 1,710; 0 | 1,529 to 1,710; 0 | 1,600 to 1,714; 0 | 1,529 to 2,016; 0 | 1,529 to 2,016; 0 |
| Breaches of the waits | 0 | 0 | 0 | 0 | 0 | 0 |

The long stretches and calls are those the host's thread lost time in, with ten emulators beside each other: the shortest of each column is the figure of a run that lost little, as in the earlier records. The fourth milestone's own reading had the longest stretch at 4,236 to 11,751 us with five emulators beside each other.

On `-cpu 486` (both runs): channel 0 in mode 2, divisor 65,536; by the last figures, the edges Q counted equal to the shell's IRQ0s or one fewer, none lost, none unseen by the phase, no count back, no mode change.

## The stop after HIMEM under EMM386 with an xHCI

`dos-host-xhci-interim.md` recorded three MS-DOS 6.22 boots under EMM386 with an xHCI controller that stopped after "HIMEM is testing extended memory...done." before the driver's INIT, and the baseline's finding 8 (`winusb-1.2-baseline.md`) the same with no driver at all. Counted again here, MS-DOS 6.22, `EMM386.EXE NOEMS`, `DEVICE=`, `qemu-xhci` with part 4's devices (a keyboard on QEMU port 2, a full-speed hub on port 3 with a mouse behind it, a stick on port 1 and one on port 5), first boots, a boot counted stopped when the screen stayed at HIMEM's line for 240 s (the runs) or did not change for 90 s (the probe series):

| Configuration | Boots | Stopped after HIMEM |
|---|---|---|
| With the driver's line in `CONFIG.SYS` | 12 | 3 |
| Without it (`--no-driver`) | 12 | 3 |
| Without it, the probe series (the same disk and devices) | 20 | 4 |
| Without it, the keyboard and the mouse left out (the hub and both sticks kept) | 12 | 0 |
| The 36 main runs of the table above (sticks only, no keyboard or mouse), of them 24 under EMM386 or JEMM386 (VCPI and loaded high) | 36 | 0 |

So the driver's line makes no difference (3 of 12 against 7 of 32 without it), and the stop needs a USB keyboard or mouse on the xHCI.

**Where the processor is.** At each of the four stopped probe boots QEMU's monitor was read (`info registers` 6 times, then 30 times per boot at two boots): every sample in System Management Mode (`SMM=1`), 57 of the 60 samples of the last two boots at SMBASE plus 8000h (`CS=A000`, `EIP=8000`, linear `A8000h`, where SeaBIOS's SMI entry is `mov ax,cs; jmp F000:D06E`) and 3 at `F000:FF53`, with `EAX=000000B5h`, `ECX=00001234h` in every sample. B5h and 1234h are SeaBIOS's command and entry id for running its 32-bit code through SMM ("call32 by SMM"), which SeaBIOS uses when the processor is in virtual 8086 mode and it cannot switch to protected mode itself. Nothing reached port `E9h` and the screen did not change.

**The finding.** With a USB keyboard or mouse on an xHCI, SeaBIOS polls them from its timer interrupt. Its xHCI code is 32-bit only, so for an xHCI each poll is a call into 32-bit code. Its UHCI, OHCI and EHCI interrupt polls run in 16-bit code (SeaBIOS's `usb_poll_intr`, which calls into 32-bit code for xHCI alone). Once EMM386 has put DOS in virtual 8086 mode, that call is made through SMM, and in about one boot in four here the processor stays in that path at EMM386's start and never returns to DOS. This matches what was seen: only xHCI, only with a keyboard or mouse, only under EMM386 (none under HIMEM alone; under FreeDOS's JEMM386 none in the twenty boots of `dos-host-xhci-interim.md`, none counted here), with or without this driver, before its INIT. Why SeaBIOS's SMM path does not return (SeaBIOS 1.17.0 (https://gitlab.com/qemu-project/seabios, commit b52ca86e094d) under QEMU 11.1.0's SMM emulation, or the moment EMM386 is in) was not read further; it is outside this repository's code. A warm restart runs SeaBIOS's xHCI code again before EMM386, so the restarts that stopped in the earlier record are by this reading the same case; no stopped restart was probed here.

## The counter's calibration

**How a tenfold figure arises.** WINUSB's `calibrate` counts the time stamp counter from the start of PIT channel 2's 10 ms one-shot to the first read of port 61h that finds its output high. Anything that stops the code in between lengthens the reading by the whole stop, and nothing shortens it. On a machine that is an SMI. Under QEMU's TCG it is the emulator's thread not being run while the PIT, on the host's clock, goes on, and so does the counter, which under TCG also follows the host. A stop of about 90 ms inside the 10 ms gives the tenfold figure the fourth milestone's runs read twice in about thirty boots. A wrapped counter is not the cause: the low dword's difference is taken unsigned and wraps once in about 1.4 s at this rate. Interrupts are off during the reading, so no handler of the guest reprograms channel 2 in between.

**What the fix does** (`de19f83`; record 0002, section 4.5, "Changed while built"): one reading is `cal_once`; `calibrate` takes readings until two agree within 1/16, keeps the shorter, replaces a reading that disagrees by the shorter of the two, takes at most eight, and keeps the shortest if none agree. The init line logs the count of readings and the last two's spread.

**What the boots read**, every boot of every run of this record with the counter (113 boots):

| | |
|---|---|
| The counter's rate | 2,980,113 to 3,010,335 kHz in every boot; none out of family (the fourth milestone's runs read 2,994,327 to 6,455,932, and twice about 30,000,000) |
| Readings taken | 2 in 99 boots, 3 in 10, 4 in 2, 5 in 1, 7 in 1 |
| Boots with no two readings agreeing | 0 |
| The last two readings' spread | at most 58 per mille |

In 14 boots of 113 a reading disagreed with the next by more than 1/16 and was replaced. The readings set aside are not logged, so how long they were is not known.

## What was not read

- Real machines and 86Box; MS-DOS 5.0, 7.x and 8.0; JEMMEX, QEMM, 386MAX, DEVLOAD; Windows above the driver.
- The twin and unplug scenarios under VCPI and loaded high; the FAT32 and `FORMAT` scenarios; unplug on OHCI and ICH9; twins on OHCI and EHCI alone; `-cpu 486` on the other controllers.
- An unplug during a read on EHCI, `qemu-xhci` and `nec-usb-xhci` (the 8 MB read ends before the earliest unplug the script makes).
- The stop after HIMEM: SeaBIOS's SMM path itself, and the stop under FreeDOS's JEMM386 (no FreeDOS boot with a USB keyboard on an xHCI was counted here).
- Why SeaBIOS did not number the second stick at two ICH9 warm restarts.
- How long the calibration's set-aside readings were.
