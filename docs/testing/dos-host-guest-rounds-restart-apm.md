# The stop at a restart and the APM suspend read again on the build of `dev`, in QEMU

Two rounds of guest readings on the build of `dev` (design records 0002, section 4.35, and 0019; roadmap tasks 1.3 and 1.12; issue 0016): the stop at a restart (`rstrun.py`), the fourth milestone's `hostrun.py --part 5`, a device's own failed flush (`flushrun.py`) and the APM hook with the power lost and a suspend from the timer (`apmrun.py --fake --powerloss --timed`), each on MS-DOS 6.22 and FreeDOS 1.4. **Every reading here is an emulator reading, in QEMU, each configuration read once (single) unless a section says it was read twice;** none was taken on a machine. No code changed: the readings are of `dev` at `3e60cd5`, which is before the stop that parks (issue 0016, design record 0002, section 4.42), before the restart gate made atomic and `rstrun.py`'s exact checks (questions 590 to 592) and before the shell's three lines; `dev` has since moved, and these runs are not made again on it. This record, the roadmap's text for tasks 1.3 and 1.12 and a paragraph of issue 0016 are all the branch adds.

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `3e60cd5`, by `scripts\build.ps1 -Target src` on the second machine with `-CoreDir` and `-ClassDir` naming checkouts at the pins; exit 0 (its `build.log`). `RDCUDOS.SYS` 32,224 bytes, SHA-256 `6206fff96ccd0580f42db82c8285c19e11b11e6470af744de8d7cc7347e2abfa`; `RDCUCORE.BIN` 218,992 bytes, `10eee650ca830f4e7fae6f377b8c7ff19ce1695b39419999e768ffb3b0fdee51`; the test build's `RDCUCORE.BIN` (read on OHCI) 219,536 bytes, `27b1e7169f133b378ae16e09d959d0533cb7dc9c99033c72f5b06c9fe4faa947`. These are the three hashes `dos-host-restart-stop.md` gives for the final build; the runs made on this machine used copies of the files, and their hashes, read again here, are the same |
| rdc-usb-core, rdc-usb-class-drivers | `7b54ca02d135c7948bfaebc1867ae0c9457986a1` and `a049a7f3b3d92fc0c969ee62ad112ef460218515` (`src/dos/core.commit`, `src/dos/class.commit`), compiled unmodified from checkouts at those commits |
| The flush test images | The test build's `RDCUCORE.BIN` with `RDCU_TEST_SYNCFAIL` 0F02h, 0F03h and 0F04h, 219,552 bytes each: 0F02h `17970535dafeabfa6e991e072ec20b8e9ae172faf92eb0e6b1cf17d9d637ad6f`, 0F03h `eabd987f07de1391b8e35a38282d75fde0cc9f68a7b731adbdb265e5a643f7f0`, 0F04h `23ca3d8e2201aababdc5f56537c1c398a63a91fa9867b48f297108ad8f62155f` |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -m 32`, `-cpu pentium`; the base images of `docs/testing/winusb-1.2-baseline.md` (the same files, by SHA-256, on both machines), each run on a qcow2 overlay over its base image. MS-DOS 6.22 and FreeDOS 1.4 with HIMEM or HIMEMX alone (`raw`) or with EMM386 or JEMM386 `NOEMS` (`vcpi`, `apmrun.py` only), as each script sets them.

## Which machine each reading was made on

The readings were queued as 62 runs. The second machine, which the readings go to first, was full of other guests for most of the queue, so the runs not yet made there were made on this machine, at most two at a time. A scheduler on the second machine that was meant to be stopped went on and made many of the same runs there with the same scripts and files, so that most runs of the later part were made on both machines; where it did, both results are given.

| Reading | Runs | Made on | Also made on |
|---|---|---|---|
| `rstrun.py` | 10 (two systems; UHCI, OHCI, EHCI, ICH9's EHCI with its UHCI companions, xHCI) | the second machine | the second machine again, six of the ten |
| `hostrun.py --part 5` | 8 (two systems; UHCI, OHCI, EHCI, xHCI) | the second machine: MS-DOS 6.22 on the four, FreeDOS 1.4 on UHCI and OHCI; this machine: FreeDOS 1.4 on EHCI and xHCI | FreeDOS 1.4 on EHCI and xHCI, on the second machine |
| `flushrun.py` | 24 (three cases; UHCI, OHCI, EHCI, xHCI; two systems) | this machine | the second machine, all 24 |
| `apmrun.py --fake --powerloss --timed` | 20 (two systems; the five controllers of `rstrun.py`; `raw` and `vcpi`) | this machine | the second machine, all 20 |

## The stop at a restart (`rstrun.py`)

The script, the order of its steps and what a run checks are those of `dos-host-restart-stop.md` ("How it was read"), at the script of `dev`: a stick written and read, `RTCSTOP K`, Ctrl+Alt+Del, `RTCSTOP B`.

| System | `piix3-usb-uhci` | `pci-ohci` | `usb-ehci` | ICH9's EHCI and three UHCI | `qemu-xhci` |
|---|---|---|---|---|---|
| MS-DOS 6.22 | 49 of 49 | 49 of 49 | 49 of 49 | 49 of 49 | 49 of 49 |
| FreeDOS 1.4 | 49 of 49 | 49 of 49 | 49 of 49 | 49 of 49 | 49 of 49 |

Each run ended with exit 0 and no check failed. Each kept log holds the count and the exit line only; the run's own screens and trace were deleted with its folder once the log was kept, so which hand-back answer, how many SYNCHRONIZE CACHE commands and which vectors were put back are not in these logs and are not claimed here (`dos-host-restart-stop.md` has them for the same build). The six runs made a second time on the second machine (MS-DOS 6.22 on xHCI; FreeDOS 1.4 on UHCI, OHCI, EHCI, ICH9 and xHCI) each gave 49 of 49 again.

## The fourth milestone's `hostrun.py --part 5`

`hostrun.py --system S --mem raw --hc C --part 5` (sticks copied to and from, compared in the guest and on the host): in each of the eight runs 52 checks of the result were true and none false, exit 0. The two runs of FreeDOS 1.4 on EHCI and xHCI made again on the second machine gave 52 true and none false as well. Six further runs of this reading made by the scheduler there (MS-DOS 6.22 on the four controllers, FreeDOS 1.4 on UHCI and OHCI) stopped at once with exit 1, because their run folders were not new or empty; they are void.

## A device's own failed flush (`flushrun.py`, issue 0011)

`flushrun.py`: a `usb-bot` with two `scsi-hd`, a file on each, the removal's step held by the test image's hook, QEMU's blkdebug put over one unit's image so that its next flush fails; three cases, each on UHCI, OHCI, EHCI and xHCI and both systems, 24 runs:

| The flush failed | Test image |
|---|---|
| Unit 0, second pass (step 3) | 0F03h |
| Unit 1, first pass (step 2) | 0F02h |
| Unit 1, second pass (step 4), issue 0011's case | 0F04h |

All 24 runs ended `flushrun: 0 failures`, exit 0, on this machine, and the same 24 runs on the second machine did too. The logs hold the script's step lines and the failure count, not each check; what `flushrun.py` checks in each case is as `dos-host-pins-96f64d3.md` gives it.

## The APM hook (`apmrun.py --fake --powerloss --timed`)

The steps of `dos-host-apm-timed.md` ("What each run did", with the script and `APMFAKE.SYS` as changed after its review): every suspend, standby and resume event, the power lost and the counter written zero, a suspend from the timer at the prompt, and a suspend from the timer during a copy to the stick and from it, the stick's FAT read on the host. Made on this machine; "Not passed" is the log's `FAILED` lines; "longest start" is the longest of the run's `apm: start` lines.

| System | Controller | Memory | Checks | Not passed | The longest start |
|---|---|---|---|---|---|
| MS-DOS 6.22 | UHCI | raw, vcpi | 138 of 139, 137 of 138 | `BIG.BIN` | 37 and 26 ms |
| MS-DOS 6.22 | OHCI | raw, vcpi | 138 of 139, 137 of 138 | `BIG.BIN` | 3 ms |
| MS-DOS 6.22 | EHCI | raw, vcpi | 138 of 139, 137 of 138 | `BIG.BIN` | 14 and 12 ms |
| MS-DOS 6.22 | ICH9 | raw, vcpi | 138 of 139, 137 of 138 | `BIG.BIN` | 80 and 81 ms |
| MS-DOS 6.22 | xHCI | raw, vcpi | 138 of 139, 137 of 138 | `BIG.BIN` | 225 and 239 ms |
| FreeDOS 1.4 | UHCI | raw, vcpi | 148 of 150, 147 of 149 | `BIG.BIN`, `BIGR.BIN` | 170 and 138 ms |
| FreeDOS 1.4 | OHCI | raw, vcpi | 148 of 150, 147 of 149 | `BIG.BIN`, `BIGR.BIN` | 2 and 26 ms |
| FreeDOS 1.4 | EHCI | raw, vcpi | 148 of 150, 147 of 149 | `BIG.BIN`, `BIGR.BIN` | 26,951 and 34 ms |
| FreeDOS 1.4 | ICH9 | raw | 147 of 150 | `BIG.BIN`, `BIGR.BIN`, no lost cluster | 423 ms |
| FreeDOS 1.4 | ICH9 | vcpi | 144 of 149 | five (below) | 366 ms |
| FreeDOS 1.4 | xHCI | raw, vcpi | 147 of 150, 146 of 149 | `BIG.BIN`, `BIGR.BIN`, no lost cluster | 264 and 263 ms |

20 runs, 2,844 of 2,880 checks passed, each run exit 0. Each run's stops and starts: 11 of each on MS-DOS 6.22 and 12 on FreeDOS 1.4 (11 in the ICH9 `vcpi` run), counted from the driver's `apm: stop` and `apm: start` lines. Every check not named in the table passed, the power lost and the timed suspend at the prompt among them.

What the table shows, against `dos-host-apm-timed.md`:

- **The same as there:** a suspend from the timer during a copy leaves `BIG.BIN` on the stick with 0 bytes in every run; MS-DOS 6.22 completes the copy from the stick (`BIGR.BIN` 4,194,304 bytes in all ten runs) and FreeDOS 1.4 makes none. A start took 26,951 ms in one run (FreeDOS 1.4, EHCI, `raw`, its tenth start) and 423 ms or less in the other 19; no run of FreeDOS on UHCI or ICH9 had a start of tens of seconds, which `dos-host-apm-timed.md` found there, so that long start was not reproduced on those. Which outcome a run takes is not read: the timer's ten ticks fall at a different point of the copy each time.
- **Not found there: clusters left allocated.** The check of the stick's FAT after the copies found lost clusters in four runs of FreeDOS 1.4, where `dos-host-apm-timed.md` found none in ten: ICH9 `raw` 1,283 (the first at cluster 3072), ICH9 `vcpi` 515 (3840), xHCI `raw` 2,048 and xHCI `vcpi` 2,048 (both from 2307). In these runs the directory entry of `BIG.BIN` has size 0, and 2,048 clusters are the length of `BIGS.BIN`, the 4,194,304-byte file in the same listing. No cycle, cross-link or chain without its end was found, and the stick's two copies of the FAT were equal. Each such run is single; whether the clusters are lost by FreeDOS's `COPY` alone, by the stop or by the start is not read.
- **FreeDOS on ICH9 with JEMM386 (`vcpi`)** went another way: the copy to the stick met a critical error prompt of FreeDOS (`Error writing to drive D: DOS area: drive not ready`, `(A)bort, (I)gnore, (R)etry, (F)ail?`) that the script does not answer, and the next batch was typed into it (`Bad command or filename`), so the batch did not run to its end; the checks "the batch ran to its end" and "the timed suspend was made from the timer" are two of its five not passed (the others are `BIG.BIN`, `BIGR.BIN` and the lost clusters). That the unanswered prompt is why the later checks failed is inferred from the two screens, not traced.

Made again on the second machine by the scheduler there (all 20 runs): MS-DOS 6.22 on UHCI, OHCI, EHCI and ICH9, both memory modes, the same counts and failures as here; MS-DOS 6.22 on xHCI 137 of 139 and 136 of 138, where the checks that the timed suspend was made from the timer, during the copy to the stick and from it, did not pass and `BIG.BIN`'s check did (so the timed call did not fall inside the copy; inferred). FreeDOS 1.4, all ten runs: `BIG.BIN`, `BIGR.BIN` and the lost-cluster check not passed in each, so 147 of 150 and 146 of 149 on UHCI, OHCI, EHCI and xHCI (raw and vcpi), 146 of 150 and 146 of 149 on ICH9, where in the `raw` run a fourth check, that the stick's two copies of the FAT are equal, did not pass as well. The lost clusters there were the same in all ten runs, 2,048 from cluster 2307, as in the two xHCI runs here. So lost clusters were found on FreeDOS 1.4 in all ten runs on the second machine and in four of the ten on this one (ICH9 and xHCI); with the same files, the same script and the same base images, the difference between the machines is not explained here, and where the timed call falls in the copy varies from run to run.

## Not read

- A machine; a firmware that serves USB through SMM and takes a controller back (QEMU models none); an APM BIOS that suspends the machine.
- The finer content of the `rstrun.py` and `flushrun.py` runs (each check of each run): the logs kept hold the count only.
- The cause of the lost clusters and of the long start on EHCI; issue 0016 stays open. (The lost clusters were read later: `dos-host-lost-clusters.md`.)

## Read again on `4e545e9`

`dev` at `4e545e9` (rdc-usb-core `7b54ca02d135c7948bfaebc1867ae0c9457986a1`, rdc-usb-class-drivers `a049a7f3b3d92fc0c969ee62ad112ef460218515`, the same pins), built by `scripts\build.ps1 -Target src` on the second machine; every model test 0 failures (the time stamp counter model 12,110 checks). `RDCUDOS.SYS` 33,456 bytes, SHA-256 `a2901720a2c92d5dec4ba034ee04f4268c50107c3e3ff5df2fed406970cbc939`; `RDCUCORE.BIN` 233,264 bytes, `330a22ceb6f15ffab4303710a4b7d3e99d72420f87cee9f3da65869066feac7e`; the test build's `RDCUCORE.BIN` 233,808 bytes, `4aad56f91d74facc6042dd90b6099808c6925088c6d608d31df8b1770d231ea0`; the flush test images 233,824 bytes each, 0F02h `ada0f471eb256edb17919c07c73c94e641518c61c41c9bea588b7cd3f4d9768b`, 0F03h `c23689d462f41bb9dbfee9169fb166c34876998f7831880570ccb37b208b5c72`, 0F04h `920f141ffb00f7849f4107c784c97eaceff71c68fad0d6eee33dc0651bd3230b`. The APM script is unchanged from the earlier build.

Two of the 62 queued runs were made, both on this machine, each single (emulator readings): `apmrun.py --fake --powerloss --timed` on FreeDOS 1.4 over xHCI, 150 of 150 checks with `raw` and 149 of 149 with `vcpi`, exit 0 each (the logs hold the counts only; why `vcpi` has one check fewer was not read). The retained logs cover only these two runs of the 62 queued. Nothing here changes the earlier sections' counts, and tasks 1.3 and 1.12 and issue 0016 are not changed by it. This queue's retained logs cover only the two FreeDOS xHCI runs. Separate EHCI readings on this build, on FreeDOS 1.4 and MS-DOS 6.22, are recorded in `dos-host-lost-clusters.md`.
