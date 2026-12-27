# Suspend under APM read again: the controllers without power, the counter reset, a suspend from the timer

Roadmap task 1.12 (design record 0002, sections 4.15, 4.18 and 4.35; question 46): the APM hook read again on the build of `dev`, with three things `docs/testing/dos-host-apm.md` lists as not read made by test code inside the suspend: each OHCI, EHCI and xHCI put into its state after power-on by its own reset, the time stamp counter written zero, and a suspend made from the timer while DOS copies a file to a stick and from it. **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read, QEMU's SeaBIOS suspends nothing, and everything a suspend does to the machine here is made by `APMFAKE.SYS`. One finding: issue 0016.

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `78adb79`, by `scripts\build.ps1 -Target src` with `-CoreDir` and `-ClassDir` naming checkouts at the pins; no warning, every check of the build 0 failures (among them `pitmodel` 900,819, `rtcmodel` 1,480,645, `poolmodel` 1,415,194, `ar32` 102,236, `insttest` 405 and `tooltest` 213 checks), the text, settings and lists checks OK: `RDCUDOS.SYS` 31,248 bytes, `a3b5b3f21f86ff3d6519d39ea39f5d79f57fcccb17c7557873b58a5979a7e347`; `RDCUCORE.BIN` 216,608 bytes, `8129f58f5eee50c2c2761950db453bccc707c01e9a2257e2cf69c87b65980836`; the test build's `RDCUCORE.BIN` 217,168 bytes, `94dfa630f45c9ac420b84fbc0f9c3b82d2f3b3b21fe88ad9e9052a9cda27b0a5` (read on OHCI, as `dos-host-bios-hand-back.md` reads it). The commit that adds this record changes only test code and documents, so the driver read is that build |
| rdc-usb-core, rdc-usb-class-drivers | `96f64d3fe05ebcd14e28a1d77524efbb0cb77072` and `7aa690d10280caf6faa0d4a047a6e8c4454550ea` (`src/dos/core.commit`, `src/dos/class.commit`), compiled unmodified from checkouts at those commits |
| The test scripts | `tests/dos-host/apmrun.py --fake --powerloss --timed`, with `APMCALL.COM` and `APMFAKE.SYS` as at `18fa726` (their first form; the section after the review reads them as changed), each run on a qcow2 overlay over the base image, the overlay and the stick deleted once the reading was written down |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -m 32`, `-cpu pentium` (the time stamp counter as the clock) or `-cpu 486` (the PIT clock), `smm=off` on the xHCI machines (`hostrun.py`, `smm_rule`), three guests at a time; the base images of `docs/testing/winusb-1.2-baseline.md`, MS-DOS 6.22 with HIMEM alone (`raw`) or with EMM386 `NOEMS` (`vcpi`), FreeDOS 1.4 with HIMEMX alone or with JEMM386 `NOEMS`. A `usb-kbd` from boot and a 64 MB FAT16 stick plugged in at the prompt, every command typed on the USB keyboard through QMP (the image's count of key events in its log says so).

## What each run did

Every step of `dos-host-apm.md`'s runs with `APMFAKE.SYS` (the installation check, the connect, a suspend, a standby, two suspends at once, one device, a suspend with the loss of `APMFAKE.SYS`'s first form, a suspend and at once a resume event, a resume event 7 s later with no stop before it; on FreeDOS `FDAPM SUSPEND`), each followed by `DIR` of the stick and a 64 KB file written to it and read back, compared on the host. Then, new here:

- **The power lost** (`APMCALL P`): inside the BIOS's call, before SeaBIOS's, `APMFAKE.SYS` resets each OHCI by HcCommandStatus's HostControllerReset and writes HcControl 0 (USBRESET), halts each EHCI and resets it by USBCMD's HCRESET (which clears CONFIGFLAG), halts each xHCI and resets it by USBCMD's HCRST, through a flat FS segment with A20 opened at port 92h; resets each UHCI by its command register; writes every USB controller's PCI command register 0; and writes the time stamp counter 0 (WRMSR 10h). The flat segment and WRMSR are made in real mode only: under EMM386 or JEMM386 it says on port E9h that it reset no controller by its registers and did not write the counter, and on the 486 that there is no counter. The section numbers of the controllers' specifications are in `apmfake.asm`'s heading.
- **A suspend from the timer at the prompt** (`APMCALL T18`): `APMFAKE.SYS`'s INT 08h, after the BIOS's handler and with interrupts enabled, makes INT 15h `5307h` (BX `0001h`, CX `0002h`) 18 ticks later, as an APM driver that polls from the timer would; `APMCALL Q` reads its answer back.
- **A suspend from the timer during a copy:** `TCOPYW.BAT` (`APMCALL T10`, then `COPY` of a 4 MB file from C: to the stick, then `APMCALL Q`) and `TCOPYR.BAT` (the same with a 4 MB file put on the stick when it was made, copied to C:); a critical error's prompt answered with R (retry) and counted; both files compared on the host; then the stick's FAT read on the host (both copies equal, the clusters in use all reached from a directory entry, each chain as long as its file).

## What was read

| Run | System, memory, processor | Controller | Checks passed | Not passed |
|---|---|---|---|---|
| m-uhci | MS-DOS 6.22, raw, pentium | `piix3-usb-uhci` | 136 of 137 | `BIG.BIN` (below) |
| m-ohci | MS-DOS 6.22, raw, pentium, the test build | `pci-ohci` | 136 of 137 | `BIG.BIN` |
| m-ehci | MS-DOS 6.22, raw, pentium | `usb-ehci` | 136 of 137 | `BIG.BIN` |
| m-ich9 | MS-DOS 6.22, raw, pentium | ICH9's EHCI with three UHCI companions | 136 of 137 | `BIG.BIN` |
| m-xhci | MS-DOS 6.22, raw, pentium | `qemu-xhci` | 136 of 137 | `BIG.BIN` |
| m-uhci-486 | MS-DOS 6.22, raw, 486 (the PIT clock) | `piix3-usb-uhci` | 135 of 136 | `BIG.BIN` |
| m-ehci-vcpi | MS-DOS 6.22, EMM386, pentium | `usb-ehci` | 135 of 136 | `BIG.BIN` |
| f-uhci | FreeDOS 1.4, raw, pentium | `piix3-usb-uhci` | 146 of 148 | `BIG.BIN`, `BIGR.BIN` |
| f-ohci | FreeDOS 1.4, raw, pentium, the test build | `pci-ohci` | 146 of 148 | `BIG.BIN`, `BIGR.BIN` |
| f-ehci | FreeDOS 1.4, raw, pentium | `usb-ehci` | 146 of 148 | `BIG.BIN`, `BIGR.BIN` |
| f-ich9 | FreeDOS 1.4, raw, pentium | ICH9's EHCI with three UHCI companions | 146 of 148 | `BIG.BIN`, `BIGR.BIN` |
| f-xhci | FreeDOS 1.4, raw, pentium | `qemu-xhci` | 146 of 148 | `BIG.BIN`, `BIGR.BIN` |
| f-xhci-vcpi | FreeDOS 1.4, JEMM386, pentium | `qemu-xhci` | 145 of 147 | `BIG.BIN`, `BIGR.BIN` |

13 readings, 1,825 of 1,844 checks passed; the 19 not passed are the comparisons of the files copied during a suspend made from the timer, below and in issue 0016.

**The steps of `dos-host-apm.md`**, every check of them passed in every run: the installation check `CF=0 AX=0102 BX=504D CX=0003`; each suspend and standby the shell's stop line, the image's stop, `back from the BIOS, CF=0 AH=53`, the start asked and made, the keyboard and the stick found again, the stick's files written and read, equal on the host; two suspends at once, two stops and two starts, the second stop after the first start; one device passed on; the loss's command register written back last (`PCI register 04 read 00000000, written back 00000103 last`, 2 such lines in each run, 8 on ICH9's four controllers: the image writes bus mastering back off and the core's start turns it on, record 0002, section 4.18); the resume events; `FDAPM SUSPEND`. 11 stops and 11 starts in each MS-DOS run and 12 of each in each FreeDOS run, none at its bound, no controller left off and no start failed; the heap and the DMA pages in use the same at every start of a run (87,600 bytes and 15 pages on UHCI, 84,304 and 6 on OHCI, 90,416 and 10 on EHCI, 107,360 and 14 on ICH9, 85,008 and 20 on xHCI).

**The power lost** (`APMCALL P`, answered `CF=0 AX=5307 BX=0001 CX=0002 IF=1` in every run): in real mode with the pentium, `apmfake: reset by its registers: programming interface 10`, `20` or `30` for the run's OHCI, EHCI (ICH9's EHCI among them) or xHCI, one each, none on UHCI alone, and `apmfake: the time stamp counter written zero`; on the 486 `the time stamp counter not written (virtual-8086 mode, or no counter)`; under EMM386 and JEMM386 `virtual-8086 mode: no controller reset by its registers` and the counter not written. After it, in every run, the command register written back, the start made, the keyboard and the stick found again and the stick's files written and read, equal on the host.

**A suspend from the timer at the prompt:** in every run `APMCALL Q` gave `SI=D300` (the timed call made, carry clear, AH `53h`), the log `apmfake: the timed suspend made from the timer`, the shell's `5307h, state 02`, the image's stop and start, then `the timed suspend returned CF=0 AH=53`; the stick's files written and read after it, equal.

**A suspend from the timer during a copy** (issue 0016 has the table by system and controller):

- **MS-DOS 6.22, every run:** the copy to the stick gave `Not ready writing drive D` (on OHCI none) and `Invalid disk change writing drive D` as critical errors, 2 or 3 in all, each answered with Retry, then `1 file(s) copied`; `BIG.BIN` was then on the stick with 0 bytes. The copy from the stick gave `Not ready reading drive D` 0 to 2 times, each answered with Retry, then the file whole, equal on the host. Each start after a timed suspend during a copy took 2 to 226 ms.
- **FreeDOS 1.4, every run:** no critical error was asked. The copy to the stick ended `Unable to write to file 'D:\BIG.BIN'; probably disc full?`, after 33.7 to 36.2 s of `Run chkdsk: Bad FAT I/O` lines on UHCI, OHCI, EHCI and ICH9 and within 1.0 s on xHCI; `BIG.BIN` 0 bytes. The copy from the stick ended `Unable to read from file 'D:\BIGS.BIN'` within 1.0 s, no file made. The start after the timed suspend during the copy to the stick took 32,898 ms on UHCI, 34,343 ms on EHCI and 32,769 ms on ICH9, against 388 ms or less for every other start of those runs; on OHCI it took 2 ms and on xHCI 225 ms (222 ms under JEMM386).
- **The stick's FAT** after both copies, in every run: both copies equal, no lost cluster, every chain as long as its file (the first form of the check, which did not look for cycles or cross-links; the section after the review has the full check).

So: in every reading the driver stopped the controllers before the suspend and started them after it, the power lost included, and the devices were served again. With a suspend made from the timer while a file was copied, MS-DOS's copy to the stick ended with the file empty and `COPY` saying it was copied, and FreeDOS's copies failed; in these runs, on UHCI, EHCI and ICH9, the start after the suspend during the copy to the stick took 33 to 35 s, on OHCI and xHCI it was short and the copy failed all the same (issue 0016; that the driver's work waited for FreeDOS to leave its function is inferred there, and the OHCI case is not explained).

## The build after `dev` was merged in

Branch `wt/next3` at `3ee4025` (`dev` at `fe35eb5` merged in, the pins moved to rdc-usb-core `7b54ca02d135c7948bfaebc1867ae0c9457986a1` and rdc-usb-class-drivers `a049a7f3b3d92fc0c969ee62ad112ef460218515`), by `scripts\build.ps1 -Target src` with checkouts at those pins, no warning, the checks of the build 0 failures: `RDCUDOS.SYS` 31,248 bytes, `48aeda6e41d78d427023dac120af76503b1fb2812e1149b7ecb0f729e9eb328a`; `RDCUCORE.BIN` 218,992 bytes, `10eee650ca830f4e7fae6f377b8c7ff19ce1695b39419999e768ffb3b0fdee51`. Read again with the same script, four runs:

| Run | System | Controller | Checks passed | Not passed | The timed suspend during the copies |
|---|---|---|---|---|---|
| h-m-uhci | MS-DOS 6.22, raw, pentium | `piix3-usb-uhci` | 136 of 137 | `BIG.BIN` | to the stick: 2 critical errors, Retry, `1 file(s) copied`, `BIG.BIN` 0 bytes; from it: 1, Retry, the file equal; each start 27 ms or less |
| h-m-xhci | MS-DOS 6.22, raw, pentium | `qemu-xhci` | 136 of 137 | `BIG.BIN` | the same with 3 and 1 critical errors; each start 222 to 224 ms |
| h-f-uhci | FreeDOS 1.4, raw, pentium | `piix3-usb-uhci` | 146 of 148 | `BIG.BIN`, `BIGR.BIN` | to the stick: the batch 34.7 s, `Unable to write`, `BIG.BIN` 0 bytes, the start after it 33,705 ms (every other 88 ms or less); from it: `Unable to read` within 1.0 s |
| h-f-ehci | FreeDOS 1.4, raw, pentium | `usb-ehci` | 146 of 148 | `BIG.BIN`, `BIGR.BIN` | the same, 35.7 s, the start 34,700 ms (every other 49 ms or less); from it: `Unable to read` within 1.0 s |

Every other check passed, the power lost and the timed suspend at the prompt among them, and the stick's FAT was consistent after the copies in each: the same results as the build before, issue 0016 the same.

## The test tools after the review

An independent review of the test code found that `APMFAKE.SYS` as first read reset an EHCI or xHCI even where its halt was not seen and printed its line even where the reset's end was not seen, that it wrote the counter without asking CPUID for WRMSR, and that the FAT check let cycles, cross-links and chains without their end pass. The test code was changed (an EHCI or xHCI reset only once seen halted; a reset counted and its line printed only once its end is seen, HCRESET, HCRST and CNR, or HostControllerReset, clear, a line with `FAILED` otherwise, and a failed reset fails the step; the counter written only where CPUID gives both TSC and MSR; `APMCALL Tn` takes one to four digits, 1 to 9999; the FAT check reports a cycle, a cross-link, a cluster outside the volume and a chain without its end mark, each a check), and the runs above read again with it, on the build of the section before (pins `7b54ca0` and `a049a7f`), HIMEM or HIMEMX alone, `-cpu pentium`:

| Run | System | Controller | Checks passed | Not passed | The power lost | The timed suspend during the copies |
|---|---|---|---|---|---|---|
| r-m-uhci | MS-DOS 6.22 | `piix3-usb-uhci` | 138 of 139 | `BIG.BIN` | the counter written zero (no controller of the run is reset by its registers) | to the stick: 2 critical errors, `BIG.BIN` 0 bytes; from it: 1, the file equal; the starts 24 ms |
| r-m-ohci | MS-DOS 6.22, the test build | `pci-ohci` | 138 of 139 | `BIG.BIN` | `reset by its registers: programming interface 10`, the counter | 2, 0 bytes; 0, equal; 2 ms |
| r-m-ehci | MS-DOS 6.22 | `usb-ehci` | 138 of 139 | `BIG.BIN` | `20`, the counter | 2, 0 bytes; 0, equal; 13 ms |
| r-m-ich9 | MS-DOS 6.22 | ICH9's EHCI and three UHCI | 138 of 139 | `BIG.BIN` | `20`, the counter | 2, 0 bytes; 0, equal; 77 ms |
| r-m-xhci | MS-DOS 6.22 | `qemu-xhci` | 138 of 139 | `BIG.BIN` | `30`, the counter | 3, 0 bytes; 1, equal; 226 and 222 ms |
| r-f-uhci | FreeDOS 1.4 | `piix3-usb-uhci` | 148 of 150 | `BIG.BIN`, `BIGR.BIN` | the counter | to the stick `Unable to write`, no `Bad FAT I/O` line, 1.0 s, `BIG.BIN` 0 bytes; from it `Unable to read`, 1.0 s; the starts 139 and 158 ms |
| r-f-ohci | FreeDOS 1.4, the test build | `pci-ohci` | 148 of 150 | `BIG.BIN`, `BIGR.BIN` | `10`, the counter | `Bad FAT I/O`, then `Unable to write`, 38.2 s; `Unable to read`, 1.0 s; 2 ms |
| r-f-ehci | FreeDOS 1.4 | `usb-ehci` | 148 of 150 | `BIG.BIN`, `BIGR.BIN` | `20`, the counter | the same, 38.2 s; 1.0 s; the start after the copy to the stick 37,198 ms, the other 53 ms |
| r-f-ich9 | FreeDOS 1.4 | ICH9's EHCI and three UHCI | 148 of 150 | `BIG.BIN`, `BIGR.BIN` | `20`, the counter | the same, 36.5 s; 1.0 s; 35,628 ms, the other 286 ms |
| r-f-xhci | FreeDOS 1.4 | `qemu-xhci` | 148 of 150 | `BIG.BIN`, `BIGR.BIN` | `30`, the counter | `Unable to write`, no `Bad FAT I/O` line, 1.0 s; 1.0 s; 226 and 229 ms |

No `FAILED` line in any of the ten logs: each EHCI and xHCI reset was preceded by its halt being seen, and every OHCI, EHCI and xHCI reset was seen to end. The stick's FAT after the copies, in each: both copies equal, no lost cluster, no cycle, cross-link or chain without its end, every chain as long as its file. Every check not in the table passed. FreeDOS on UHCI went another way this time: its copy to the stick failed within a second and the start took 139 ms, where the run of the first table and the run of the section before spent 33.7 and 34.7 s; which of the two a run takes is not read (the timer's ten ticks fall at a different point of the copy each time).

## What was not read

A machine with APM (task 1.12's own test): a BIOS that suspends the machine, a controller that has lost its power because the machine slept, a BIOS's own events. An APM driver of a vendor making the timed call: `POWER.EXE` and `FDAPM` were read only as `dos-host-apm.md` reads them. The power lost and the counter written zero under a memory manager (`APMFAKE.SYS` makes neither in virtual-8086 mode). Whether DOS's time went on right after the counter was written zero: the readings show the devices served after it, not the clock. Windows 3.x in 386 enhanced mode. The 4 MB copies on more than one delay after the timed call.

## The files

Each run's screens, port `E9h` log, QEMU command line and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/apmrun.py`.
