# The pool, the longest calls and DOS's clock

What was run for roadmap tasks 1.14 and 1.15 (questions 30, 31, 44 and 48; design record 0002, sections 2, 9 and 4.26), and what was read: the switch `/POOL:n`, the pool's use by controllers and devices, the longest calls into the image, and DOS's clock over a 20-minute soak. The model test is a build-host reading; **every guest reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read. Under QEMU's TCG the time stamp counter follows the host's clock, so a guest call's length includes any time the host did not run the guest's thread: the figures are evidence, not a machine's figures.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/pool`, six builds: A, `dev` merged in at `b97a9fa` (the switch, the pool 1 MB by default, the heap at most 256 KB, the least `/POOL:n` 256 KB); B, `ae404b0` (the default 1,536 KB, the heap a quarter of the pool); C, `f508b82` (the least `/POOL:n` 512 KB); D, `dev` merged in again at `863665d`; E, D with the XMS block's clean-up; F, E with the least `/POOL:n` 1,536 KB |
| rdc-usb-core | `1fbca9085b74d03bff78d8cff3590734262b19fe` (`src/dos/core.commit`), a worktree at that commit |
| rdc-usb-class-drivers | `a5592e746c0df2c2f4a9fc32241936e695b29d18` (`src/dos/class.commit`), a worktree at that commit |
| Build | `scripts\build.ps1 -Target src` on Windows 11, the pinned Open Watcom 2 (`binnt64`) and NASM 3.02: passed each time, no compiler or linker warning |
| Outputs, A | `RDCUDOS.SYS` 30,480 bytes, SHA-256 `678b1cc74ef39479f359403071d7b17db2438442f41f51e5d26c4e0dbd2b0dd3`; `RDCUCORE.BIN` 168,708 bytes, `9535703f7b2be85ed4330787630eb7ab01293cfba0f452caa290d99d51b86506` |
| Outputs, B | `RDCUDOS.SYS` 30,480 bytes, `df25be39be4951734cf93a276af56594d4eb2d6c0d5cd587937e831456381f40`; `RDCUCORE.BIN` 168,692 bytes, `74e65e6c105d6e47511e61ee9d002bb2baa0283120c72ab2355f7202c2ac74ff` |
| Outputs, C | `RDCUDOS.SYS` 30,480 bytes, `6f5dc518c947bdbf568c7ffbb473f4b115ccbd6d1954e1a4082a525b14dae3ec`; `RDCUCORE.BIN` as B |
| Outputs, D | `dev` merged in again at `863665d` (record 0002, section 4.25's storage changes): `RDCUDOS.SYS` as C; `RDCUCORE.BIN` 170,052 bytes, `df4ef2ffedeedd36bef7d45ca6e28f8c83ca4973d563d38c56062280a0636b84`; its checks as below, with `blkmodel` 52 and `ejmodel` 15 checks, 0 failures, and `dosranges.py check` 0 failures (421 ranges, 403 edits) |
| Outputs, E | The XMS block given back on every failed INIT (`rdcu_emb_free`, called at `init_fail`), and `poolrun.py`'s comparison errors made failed checks: `RDCUDOS.SYS` 30,512 bytes, `395fc11cb6a1ffe2dfb9f9ebaddb4e9f201025270ff8028c3d97711b50a0a9a9`; `RDCUCORE.BIN` as D; every check as below, 0 failures (`dosranges.py check`: 421 ranges, 404 edits) |
| Outputs, F | The least `/POOL:n` the default, 1,536 KB, as the maintainers answered questions 207 and 209 ("Minimum = default"): `RDCUDOS.SYS` 30,512 bytes, `a3688b702087a15337702df28df0c04e7f3c6fc05e090e0c051c5c57cf0db5a9`; `RDCUCORE.BIN` as D; `poolmodel` 514 sizes (1,536 KB to 3,584 KB and the default), 1,415,194 checks, 0 failures, every other check as below, `dosranges.py check` 0 failures (421 ranges, 404 edits), `arrival.py check` 0 differences |
| Emulator | QEMU 11.1.0 with its SeaBIOS 1.17.0; the base images of MS-DOS 6.22 and FreeDOS 1.4 read only, through a qcow2 overlay per run, deleted after it |

## The checks

| Check | Read |
|---|---|
| `poolmodel` (new) | Build C: 770 sizes (512 KB to 3,584 KB every 4 KB, and the default), 1,723,834 checks, 0 failures; build B (from 256 KB): 834 sizes, 1,759,610 checks, 0 failures |
| `poolmodel` against changes made by hand to `rdcuos.c` (on build A's split) | Each failed it: the heap not rounded to pages (18,216 failures), the DMA pages' end one page past the pool (2,502), a run handed out again unzeroed (834), freed neighbours not joined (834) |
| `pitmodel`, `rtcmodel`, `irqmodel`, `keymodel`, `apimodel`, `ar32`, `ar16`, `insttest` | 900,819; 1,480,645; 167; 146; 74; 102,236; 9,136 and 212 checks, 0 failures each |
| Import check | 2 binaries, 0 failures |
| `scripts/arrival/dosranges.py check` | 0 failures (421 ranges, 400 edits: three replacements for `/POOL:n` and the changed `CORE_POOL` line) |
| `scripts/arrival/arrival.py check` | 0 differences |
| Text rule | Every file changed ASCII with CRLF |

`apimodel.exe`, which `dev` brought, was held by the build host's operating system after it was made (its thread suspended before any module loaded) for about twenty minutes in one build, and then ran (74 checks, 0 failures); nothing of this branch's.

## How it was read

`tests/dos-host/poolrun.py` (new), one run a configuration: the controllers and devices of `--layout`, the keyboards, mice and hubs present from boot, each stick (16 MB, FAT16, `F1M.BIN` of 1 MB) plugged in after the prompt, one at a time, until it had its letter; the image's figure lines read after the boot wait, after the sticks and after the copies (each stick's `F1M.BIN` to `C:` and `C:`'s back, compared on the host); with `--soak 1200`, DOS's `TIME` read against the host's clock, 20 minutes of `SOAK.BAT` (each stick's file read to `NUL` eight times and written once, over and over), and `TIME` again. The XMS driver alone (`raw`) unless VCPI is named. `pentium` has a time stamp counter; `486` has none, so the PIT clock is read. Up to 18 guests of this reading ran at once on a host of 32 threads, beside other work: the long calls below include that host's load.

## The switch `/POOL:n`

| `CONFIG.SYS` | Build | The image's line, MS-DOS 6.22 | FreeDOS 1.4 |
|---|---|---|---|
| No switch | B, C | heap 393,216 bytes, 288 DMA pages; XMS block 1,824 KB | the same |
| `/POOL:100` | C | taken as 512: heap 131,072, 96 pages; a UHCI, a keyboard and a stick served, the copies equal | the same |
| `/POOL:100` | B | taken as 256: heap 65,536, 48 pages; the image stopped with an exception (issue 0007) | the same |
| `/POOL:2050` | B, C | taken as 2,048: heap 524,288, 384 pages | not read |
| `/POOL:99999` | B, C | taken as 3,584: heap 917,504, 672 pages; XMS block 3,872 KB | the same (B) |
| `/pool:768` (small letters) | B (MS-DOS), C (FreeDOS) | heap 196,608, 144 pages | the same |
| `/POOL:` (no number) | B | passed over: the default | not read |

Each of these with a `piix3-usb-uhci`, a keyboard and a stick: the stick's letter, both copies equal on the host. The image's self-test wrote and read back the whole pool at each size. On build D: `/POOL:100` on MS-DOS 6.22 (heap 131,072, 96 pages, a UHCI, a keyboard and a stick served, the copies equal); every controller type with four SuperSpeed sticks on MS-DOS 6.22 with no switch (255,648 bytes of 393,216 and 155 of 288 pages at the end, every stick read and written) and on FreeDOS 1.4 with `/POOL:99999` (taken as 3,584: 255,648 bytes of 917,504, 155 of 672 pages, the same); the longest calls 4,263 to 6,364 us, none of the shell's over 6,926 us. The window: at 3,584 KB the tables (16 KB), the image (273,408 bytes with BSS and stack, 268 KB in whole pages) and the pool take 3,868 KB of the window's 4,096 KB; the XMS block of 3,872 KB is that and 4 KB of slack for aligning the tables to a page.

On build E, MS-DOS 6.22: `/POOL:512` (heap 131,072, 96 pages; a UHCI, a keyboard and a stick served, the copies equal); every controller type with four SuperSpeed sticks with no switch (255,648 bytes of 393,216 and 155 of 288 pages, every stick read and written); and a load that starts no controller (`irqbase.py --hc none`): `RDCUDOS: not installed`, and MEM gives extended memory 31,616 KB in all, 64 KB used (the HMA) and 31,552 KB free, so the XMS block of 1,828 KB was given back, once.

On build F, MS-DOS 6.22: `/POOL:512` taken as 1,536 KB (the self-test's pool 1,572,864 bytes, heap 393,216, 288 pages, XMS block 1,828 KB; a UHCI, a keyboard and a stick served, the copies equal); with no switch, every controller type with four SuperSpeed sticks: 255,648 bytes of 393,216 and 155 of 288 pages, every stick read and written. The readings above of pools below 1,536 KB were made on builds A to E, before the maintainers' answer.

## The pool's use

The heap in use and the DMA pages in use, from the image's figure lines (build A unless named; MS-DOS 6.22, `pentium`):

| Configuration | After the boot wait | After the sticks and copies |
|---|---|---|
| UHCI: keyboard, hub with a mouse; a stick behind the hub | 97,856 bytes, 18 pages | 106,928, 41 |
| UHCI: keyboard; a stick (build C, each pool) | 90,992, 8 | 100,064, 31 |
| `usb-ehci`: three sticks | 90,368, 4 | 113,840, 63 |
| ICH9: keyboard, hub with a mouse; two sticks | 116,672, 21 | 132,320, 60 |
| `qemu-xhci`: keyboard, hub with a mouse; four SuperSpeed sticks and one behind the hub | 100,976, 16 | 221,680, 150 (the fifth stick no letter: the storage core's four disks) |
| Every controller type (UHCI, OHCI, ICH9's EHCI and companions, `usb-ehci`, `qemu-xhci`): four keyboards, three mice, two hubs, four SuperSpeed sticks on the xHCI | 159,072, 48 | 255,648, 155 |
| The same, build B and C, default pool; MS-DOS 6.22 and FreeDOS 1.4 | 159,072 of 393,216, 48 of 288 | 255,648 of 393,216, 155 of 288 |
| UHCI, OHCI, `usb-ehci`, `qemu-xhci`: a stick on the OHCI, two on the EHCI, four on the xHCI | 111,600, 26 | 229,296 at most, 190 of 192 at most |

A stick costs, by the differences: on a UHCI about 9 KB of heap and 23 pages; on an EHCI about 8 KB and 20 pages; at SuperSpeed on the xHCI 24 to 30 KB and 27 to 34 pages. The heaviest case on build A left 6,496 bytes of its 262,144-byte heap and 37 of 192 pages: the heap, not the DMA pages, was the bound, which is why the heap is now a quarter of the pool. On the default since, the same case leaves 137,568 bytes of heap and 133 pages.

The storage core serves four disks (`RdcUsbStorageMaxDisks`, its default; `usbnt: msc 7 lun 0: no free disk slot (RdcUsbStorageMaxDisks=4)` for each stick past the fourth). The OHCI stick's write failed in each run that had one (`usbnt: ohci: unrecoverable error; controller failed`), QEMU's OHCI with the release build, as `tests/README.md` gives it; the critical error it left on the screen then kept the next stick's copy from being typed. Neither is the pool's.

**A pool too small** (issue 0007): `/POOL:256` (build B) stopped the image with an exception once the keyboard was set up, on both systems; `/POOL:512` (build C) with every controller type stopped loading in the boot wait with no line after the eighth device; `/POOL:768` (build B) with every controller type gave two sticks their letters and then the xHCI's commands timed out, 162 times, with no line that the heap or the pages ran out; on build A with `/POOL:2048` and sixteen sticks plugged in one after another on a `qemu-xhci` and a `usb-ehci`, the heap in use was counted at 267,696 bytes of its 262,144 and the copy to the first stick did not end (that run was stopped from outside).

## The longest calls

From the image's figure lines: the worker's longest stretch from a resume to its next park or yield, the image's longest timer call by its own time base, and, with a time stamp counter, the shell's longest whole timer call by its counter (the switch to 32-bit code and back included); first after the boot wait, then at the end of the run (in microseconds), with the calls of 5 ms or longer among all timer calls:

| Run | System | Stretch, boot / end | Image's call, boot / end | Of 5 ms or longer | Shell's call, boot / end |
|---|---|---|---|---|---|
| UHCI, hub, stick | MS-DOS 6.22, `pentium` | 4,630 / 6,935 | 4,940 / 6,951 | 1 of 174,884 | 14,346 / 14,346 |
| The same | MS-DOS 6.22, `486` | 5,427 / 5,427 | 5,741 / 5,741 | 1 of 163,687 | |
| OHCI | MS-DOS 6.22, `pentium` | 5,634 / 5,634 | 5,983 / 5,983 | 1 of 135,436 | 6,927 / 6,927 |
| `usb-ehci`, three sticks | MS-DOS 6.22, `pentium` | 7,331 / 7,331 | 7,630 / 7,630 | 2 of 195,126 | 8,545 / 12,697 |
| ICH9 | MS-DOS 6.22, `pentium` | 10,513 / 10,513 | 10,845 / 10,845 | 2 of 170,193 | 11,796 / 11,796 |
| `qemu-xhci`, five sticks | MS-DOS 6.22, `pentium` | 6,307 / 6,307 | 8,842 / 8,842 | 3 of 356,767 | 8,978 / 10,100 |
| The same | MS-DOS 6.22, `486` | 7,578 / 7,578 | 7,937 / 18,349 | 4 of 320,223 | |
| Four types, seven sticks | MS-DOS 6.22, `pentium` | 6,729 / 6,729 | 6,980 / 6,980 | 2 of 1,648,427 | 7,765 / 18,138 |
| The same | MS-DOS 6.22, `486` | 9,531 / 9,531 | 9,864 / 9,864 | 4 of 2,115,852 | |
| The same | MS-DOS 6.22, `pentium`, EMM386 | 11,382 / 31,235 | 11,879 / 31,372 | 4 of 2,182,843 | 18,413 / 31,548 |
| The same | FreeDOS 1.4, `pentium` | 8,683 / 8,683 | 9,023 / 17,025 | 6 of 3,812,536 | 10,120 / 17,330 |
| The same | FreeDOS 1.4, `486` | 8,447 / 8,447 | 8,746 / 11,875 | 5 of 4,041,754 | |
| Every type, four SuperSpeed sticks (build C, default pool) | MS-DOS 6.22, `pentium` | 9,203 / 9,203 | 9,517 / 9,517 | 3 of 233,733 | 10,477 / 10,477 |
| The same | FreeDOS 1.4, `pentium` | 9,000 / 9,000 | 9,247 / 9,247 | 3 of 385,028 | 15,304 / 15,304 |
| Soak, `usb-ehci` two sticks, UHCI keyboard | MS-DOS 6.22, `pentium` | 7,305 / 28,005 | 7,576 / 28,027 | 33 of 3,161,310 | 8,608 / 28,175 |
| The same | MS-DOS 6.22, `486` | 7,732 / 37,893 | 7,960 / 37,999 | 71 of 2,982,815 | |
| The same | FreeDOS 1.4, `pentium` | 7,739 / 32,435 | 8,043 / 32,466 | 48 of 3,606,455 | 9,410 / 32,614 |

Every call read was shorter than one period of the BIOS's timer (54.9 ms): the longest, 37,999 us, on the PIT path in the 20-minute soak with the host at its busiest. Outside the soaks and the run under EMM386 the longest stretch was 4.2 to 10.5 ms and the longest image call 4.2 to 18.3 ms, against the 2 ms budget a call (the work parks at its first wait after it; a step between waits is not cut). Calls of 5 ms or longer were at most 71 in about three million, about 2 in a million. The longest shell calls came at the boot wait or while sticks were enumerated (the shell's lines "longest call so far", with the phase they came in). Under TCG a call grows by whatever time the host's thread was not run, so how much of each figure is the driver's is not known; the soaks, at the host's busiest, gave the longest figures.

## DOS's clock over 20 minutes

`TIME` against the host's clock before and after the soak; the reading resolves about 0.05 s:

| Run | Rounds of `SOAK.BAT` | DOS's clock over about 1,200 s |
|---|---|---|
| MS-DOS 6.22, `pentium`, the driver, two `usb-ehci` sticks | 238 | 0.00 s |
| MS-DOS 6.22, `486` (PIT clock), the same | 235 | gained 0.02 s |
| FreeDOS 1.4, `pentium`, the same | 164 | gained 0.01 s |
| MS-DOS 6.22, no driver, `SOAK.BAT` on `C:` | 363 | gained 0.02 s |
| FreeDOS 1.4, no driver, the same | 313 | lost 0.02 s |

No drift beyond the reading's resolution with the driver, as without it, while the driver served the copies for 20 minutes. On the PIT path the real-time clock's cross-check made 38 windows in the soak with none ahead and none behind. So no tick was lost, as the longest calls (all under one tick, the PIC holding the one edge that comes) say it should not be: by question 30's answer no tick credit is added.

## What this does not show

Machines were not read; the interrupts-off figures of real controllers and of a BIOS's SMM, a serial transfer at 115,200 bit/s and PS/2 typing during the long cases (record 0002, section 12, "Interrupts-off windows") were not read. QEMU's OHCI is not read for writes with the release build. 86Box, QEMM, 386MAX and a 386 were not read. MS-DOS 5.0, 7.1 and 8.0 were not read. A pool too small for the devices is not handled cleanly (issue 0007).

## Commands

`python tests/dos-host/poolrun.py --base DISK.IMG --system msdos622 --driver out\dos --run RUNDIR --layout "uhci:kbd,hub[mouse];ohci:kbd;ich9:mouse;ehci:kbd;xhci:stick,stick,stick,stick,kbd,hub[mouse]" --slots 4 --copies`; `--pool N`, `--extra /pool:768`, `--cpu 486`, `--mem vcpi`, `--soak 1200`, `--no-driver`; a free `--port` for each guest run at once.
