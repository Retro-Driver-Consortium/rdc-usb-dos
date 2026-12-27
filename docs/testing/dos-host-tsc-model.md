# The counter path's model test

What was run for design record 0002, section 4.43 (roadmap task 12.5, questions 605 to 609), and what was read. Build-host readings, each made once, and one smoke reading in QEMU on each of MS-DOS 6.22 and FreeDOS 1.4 (emulator readings, each single); no machine was read. Section 4.43, "How it is tested", says why no more was taken in a guest.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dlane2`, commit `4706513`: `tests/dos-host/tscmodel.c` and `tscalter.py`, and `src/dos/rdcuplat.c` with questions 605 to 607 and 609 |
| rdc-usb-core | `7b54ca02d135c7948bfaebc1867ae0c9457986a1` (`src/dos/core.commit`), a clone at that commit |
| rdc-usb-class-drivers | `a049a7f3b3d92fc0c969ee62ad112ef460218515` (`src/dos/class.commit`), a clone at that commit |
| Build | `scripts\build.ps1 -Target src` with Open Watcom 2 and NASM on a second build host: passed (`BUILD EXIT 0`, 1,366 s), the model and its altered copies run inside it |
| Outputs | `RDCUDOS.SYS` 33,456 bytes, SHA-256 `225b5f9301599cccc9858c8226b16b67029224ab6e2c30f16a8578b79fa3fb4b`; `RDCUCORE.BIN` 232,672 bytes, `caaa215f0f58de1557a744ebf434ea0ef25230d4387ade23bc4679d7eb42e23b`; the test build's 233,200 bytes, `0c8629efdc6b218509e3dbcad0c36f3eb3bed24962f86c4a71a1c5a65fed15b3` |

## The checks

| Check | Read |
|---|---|
| `tscmodel` (Open Watcom 2, in the build, and alone on the first build host) | 12,110 checks, 0 failures; the calibration's error at INIT by channel 2 113 to 275 ppm, by channel 0 60 to 2,780 ppm; at each divisor and mode some readings crossed a reload, and at each case of (2a) and (2c) a stop was made at some place |
| `tscmodel` (gcc 15.2 `-m32 -O2` under WSL) | 12,110 checks, 0 failures; the same figures |
| `tscmodel` with `dev`'s `rdcuplat.c` (gcc under WSL) | 2,845 failures in 12,110 checks: 865 waits short on channel 2; by channel 0, 531 calibrations out with no stop, 1,002 checks of the stop cases (2a), 288 of (2c) and 124 waits; 2 calibrations low with a stop at channel 2's count; 32 clock readings past 2^32 ms; 1 after the counter was set to 0 |
| `tscmodel` with the reload rule first tried (a step over 4,096 counts; gcc under WSL) | 346 failures in 12,110 checks; at the divisor 64,000 in mode 2 and 59.904 MHz, `tsc_per_ms` 52,197 |
| `tscmodel` with the reload rule second tried (the step before, unbounded; gcc under WSL) | 303 failures in 12,110 checks |
| `tscmodel` with the reload rule third tried (the step before held to twice the least step; gcc under WSL) | 190 failures in 12,110 checks, the cases (2c); at 65,536 in mode 3 and 99,999,999 Hz, `tsc_per_ms` 50,039 |
| `tscalter.py` (Open Watcom 2 in the build and alone; gcc under WSL) | 14 altered copies, each failing the model as it must |
| The build's other host tests | `pitmodel` 900,819 checks, `rtcmodel` 1,480,645, `irqmodel` 315, `keymodel` 146, `kqmodel` 35 (and `kqalter`'s 12 altered copies each failing), `poolmodel` 1,415,194, `hidemodel` 526, `apimodel` 202, `cdmodel` 124, `blkmodel` 887, `ejmodel` 56, `loadmodel` 250, `bmmodel` 134, `rwmodel` 114, `holdmodel` 60, `ar32` 102,236, `ar16` 9,136, `shellvec` 19,808, `insttest` 406, `tooltest` 213, `bnchtest` 68, all 0 failures; `fsalter` 83, `bmalter` 56, `rwalter` 9 and `shellvec`'s 28 altered copies each failing; `check-api` 215 names, 0 differences |
| `python scripts/arrival/dosranges.py check`, `--self-test` | 0 failures each (on the first build host, against rdc-usb-core's checkout with its `external/WINUSB`, which the second lacks) |
| `python scripts/arrival/arrival.py check` | 73 files, 0 differences (the first build host) |
| `scripts/check-text.py`, `check-lists.py --check` and `--lint`, `check-settings.py` | OK (the first build host) |

The figures of the calibration's error by divisor, by channel 0 (gcc under WSL, the model's case (2), twelve places and four rates each), in ppm: 65,536 mode 2 +208 to +373, mode 3 +190 to +368; 65,534 mode 2 +210 to +388, mode 3 +217 to +413; 64,000 mode 2 +200 to +419, mode 3 +202 to +548; 61,440 mode 2 +200 to +521, mode 3 +191 to +460; 61,438 mode 2 +203 to +590, mode 3 +217 to +501; 60,000 mode 2 +204 to +417, mode 3 +224 to +484; 32,768 mode 2 +180 to +389, mode 3 +170 to +590; 11,932 mode 2 +194 to +517, mode 3 +254 to +634; 2,000 mode 2 +534 to +1,170, mode 3 +1,068 to +2,105; 1,194 mode 2 +840 to +1,853, mode 3 +1,569 to +2,780. With a stop in channel 0's loop once: case (2a) +180 to +2,140, case (2c) +60 to +2,630.

## What `dev`'s file read

At 59.904 MHz by channel 2, `plat_udelay(1000)` took 59,001 counts and 984,920 ns, with `tsc_per_ms` 59,908 (question 605). At 200 MHz, 5 s of the counter past 2^32 ms, `plat_ms` read 13,013 where the counter's count modulo 2^32 gives 18,014: the clock stood at `ms_base - 1` (question 606). By channel 0 at the divisor 32,768 in mode 3 and 59.904 MHz (the first place), `tsc_per_ms` was 15,905 and `plat_udelay(1000)` took 250,430 ns (question 607). A 90 ms stop right after channel 2's count was written in the first reading left the calibration more than a count a millisecond low, and in every reading left it low (question 609).

## The altered copies

Each a copy of `rdcuplat.c` at this commit with one change, built with the model and run; each failed it:

| Change |
|---|
| The wait by WINUSB's whole counts a microsecond |
| The wait 0.2 per cent short of its rate |
| The clock saturating at 2^32 ms (the modulo dropped) |
| The clock's high half dropped |
| The reload (the count going up) not caught: WINUSB's 16-bit difference |
| The reload counted as none |
| The reload counted as twice the count down to it |
| The counter read after channel 0's first read (WINUSB's order) |
| The counter read after channel 2's second byte (WINUSB's order) |
| Mode 3 counted as mode 2 |
| The longer reading kept |
| No two readings taken as agreeing |
| Any two readings taken as agreeing |
| The one-shot's count 12 clocks short |

An alteration first tried, two readings taken as agreeing within a half instead of 1/16, was not failed by the model (a 90 ms stop makes one reading ten times the other); it was replaced by "any two readings taken as agreeing". The model does not tell 1/16 from a half.

## The altered copies' time

`scripts\build.ps1 -Target src` printed nothing after `tscmodel`'s own line for 15 minutes and more on the second build host while `tscalter.py` ran: each altered copy ran the whole model, every failure on, unoptimised, and the build prints a step's output only when the step ends. Branch `wt/tscfix` changes how the copies are run (record 0002, section 4.43, "The build"): the model ends at its first failure with `TSCMODEL_FIRST_FAIL` set, which `tscalter.py` sets for the copies only; the copies are built with `-ox`; each build and each run reads nothing and writes into `build.txt` or `run.txt` in its copy's folder; a line for each copy, with its seconds, goes into `tscalter.log` in the work folder as it ends; and a build or run not ended in `--timeout` seconds (600) is stopped with the programs it started and counted as not failed, so the step fails; where it cannot be stopped so, or cannot be started in a job object on Windows, the step ends at once with that said. Each figure is from one run (single); the model's own run in the build is unchanged.

| Run | Read |
|---|---|
| `tscmodel` as the build makes it (no `-ox`), second build host | 12,110 checks, 0 failures; 105 s (`dev`), 106.1 s (this branch) |
| The same with `-ox`, this branch | 12,110 checks, 0 failures, the same calibration figures; 25.9 s |
| `tscalter.py` of `dev` (`4e545e9`), Open Watcom 2 as the build runs it, second build host | 14 altered copies, each failing as it must; 1,648 s |
| `tscalter.py` of this branch at `fbae304`, without `-ox`, second build host | 14 altered copies, each failing as it must; 506.1 s, the copies 0.1 to 103.4 s |
| `tscalter.py` of this branch at `6b20ecb`, with `-ox` as the build runs it, second build host | 14 altered copies, each failing as it must; 122.7 s, the copies 0.1 to 23.3 s |
| `tscalter.py` of `dev` (`4e545e9`), gcc `-m32 -O2` under WSL | 14 altered copies, each failing as it must; 408 s |
| `tscalter.py` of this branch as it stood just before `fbae304` (the same but for how a timed-out program is stopped), gcc `-m32 -O2` under WSL | 14 altered copies, each failing as it must; 117.0 s |
| A copy that loops for ever (`plat_udelay`'s loop made `for (;;) cpu_pause();`, an alteration added for this run only; at `6b20ecb`), `--timeout 30` (second build host) and `20` (WSL) | stopped at its time limit and counted as not failed as it must, the step's exit 1; 30.1 s and 20.6 s |
| A compile command that does not end (a `ping` of 1,000 s through `cmd /c` on the second build host, `sleep 1000` through `sh -c` under WSL; at `6b20ecb`), `--timeout 5` | each of the 14 builds stopped at 5 s and counted, the step's exit 1, in 70.2 s and 70.0 s; no `ping` or `sleep` left running |

The copies that still take longest fail late in the model: in the run with `-ox` above, the clock's two (case 5) 23.3 and 22.9 s, the counter read after the count's second byte (case 2b) 20.8 s and any two readings agreeing (case 3) 19.7 s; the other ten 0.1 to 9.2 s. A first version stopped a timed-out build with `taskkill /T`; on the second build host each of the 14 `ping` programs was left running, and each stop took about 40 s where 5 s was asked (the 30 s wait after it, inferred from the times), so that it now uses a job object; why `taskkill` did not stop them there was not read (that the account may not list processes is inferred). `dev`'s script also looked for lines starting with `FAIL`, which the model's lines (`tscmodel: FAIL`) never do, and so named each copy's exit code alone; the line now quotes the model's first failure. `scripts/build.sh`'s line, with `-ox` added the same way, was not run; no whole build was run for this change. At `da629c6` (a program whose job object cannot be made is stopped and the step fails; the build's lines carry their seconds) the three runs on the second build host were repeated once: 122.5 s with the 14 copies failing as they must, the looping copy stopped at 30.1 s, the 14 hung builds stopped at 5.0 s each in 70.2 s with no `ping` left. At `4f51da7` (the suspended program let run by `ResumeThread` on its threads, found by a thread snapshot) they were repeated once more: 97.4 s with the 14 copies failing as they must, the looping copy stopped at 30.1 s, the 14 hung builds in 70.4 s with no `ping` left; and on the first build host, Open Watcom 2 with `-ox`, 14 copies failing as they must in 81 s.

## The smoke readings in QEMU

`tests/dos-host/toolrun.py --mode main --hc uhci` on the build of `4706513` above, QEMU 11.1.0 (`-machine pc,usb=off -cpu pentium -m 32`) on a second build host, one run each (emulator readings, each single; the rig's results and the driver's log kept with the readings):

| System | The calibration (the image's log) | The rig |
|---|---|---|
| MS-DOS 6.22 | `time stamp counter 3792916 kHz (calibration: 2 readings, the last two 1 per mille apart)` | 1 failure: `ST.TXT: no line matching 'Interface version +0\.4$'` (the status shows `Interface version 0.3`); the tool's exit codes as the rig expects them, the second stick's letter E, and the file copied to it read back on the host the same 65,536 bytes |
| FreeDOS 1.4 | `time stamp counter 3792970 kHz (calibration: 2 readings, the last two 1 per mille apart)` | The same one failure; the same exit codes, letter and file |

The one failure is the rig's at `4706513`: `toolrun.py` there checks interface version 0.4 (line 752), which `src/include/rdcuapi.h` at `4706513` does not have (`RDCU_API_MINOR` 3); inferred, not read on a tree with 0.4. No other controller was read.

## Not read

No more guests: below 49.7 days question 606 leaves `plat_ms` the same, QEMU's channel 2 shows in port `61h` so question 607's path is not taken, question 609 lengthens the calibration's reading by one port write, and question 605 lengthens a wait by at most a count a microsecond in `tsc_per_us`; that a guest cannot show these is a judgement, not a reading. No machine with a counter, and none whose channel 2 does not show.
