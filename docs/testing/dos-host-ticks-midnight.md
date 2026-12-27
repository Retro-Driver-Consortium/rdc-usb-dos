# The resident waits, the DOS tool's wait and the image's last clock across midnight, on the build host

Readings for design record 0002, section 4.46: the APM stop's bound, the test of a resume after this driver's own suspend and the gate after a Ctrl+Alt+Del (`src/dos/rdcures.inc`), the DOS tool's wait for the driver's INT 2Fh hook (`src/dostools/rdcuinfo.c` with `rdcucall.c`) and the image's clock on the BIOS count (`src/dos/rdcutest.c`), each counted from the changes of `0:046Ch` or, for the resume, with a day added where the count went back, so that midnight, where the BIOS sets the count back to 0, no longer ends them at once or sets the clock back. Build-host readings, each run once; host-only, not read yet in a guest.

## What was run

Branch `wt/tick16`, from `wt/usbtick` at `15b9e5d` (design record 0002, section 4.45; not yet on `dev`). NASM 3.01 and Python 3.14.4 under Linux (WSL 2), and NASM 3.02 and Python 3.14.4 on Windows; Open Watcom 2.0 beta on Windows; gcc under Linux for the cut of `rdcutest.c` and the altered copies of `rdcucall.c` only.

| What | Result |
|---|---|
| `tests/dos-host/shellvec.py --nasm <NASM> --work <dir>`, both NASMs | 20,236 checks, 0 failures; 48 altered copies, each refused |
| The same on `wt/usbtick` at `15b9e5d`, for the measure (`dos-host-boot-loop-midnight.md`) | 19,990 checks, 0 failures; 34 altered copies, each refused |
| This branch's `shellvec.py` on the resident part before the change (`15b9e5d`'s `src/dos`), under Linux; the stub given the old names (`rst_tick`, `apm_t0`, `apm_now` in `AX`) and the boot loop its own routines | 20,191 checks, 48 failures: 31 in the cases that cross midnight or have the count set back, or the resume an hour later (below), and 17 in the gate entered again, which reads a counter the gate before the change does not keep |
| `tests/dos-host/wapitest.py`, both NASMs | 264 checks, 0 failures; 35 altered copies, each refused (unchanged) |
| `tests/dostool/tooltest.c` by `wcl386 -bt=nt -wx -we` with `rdcufmt.c`, `rdcufs.c`, `rdcudesc.c`, `rdcucall.c` and `trvec.c`, run on `tests/dostool/expected` | 243 checks, 0 failures (229 at `15b9e5d`: the 14 of group TICKS added) |
| `rdcuinfo.c` and `rdcucall.c` by `wcc -ml -bt=dos -ox -s -wx -we`, as the build compiles `RDCUTRDO.EXE`'s objects; `rdcutest.c` by `wcc386` with the build's flags for the image | compiled with no warning; not linked here |
| `python scripts/arrival/dosranges.py check` | 20 files, 535 ranges, 857 edits, 0 failures |

**The APM stop's 55 checks.** Eleven cases: stopped at the third call, stopped at the thirtieth from ten ticks before midnight; never answered from `1000h`, from 20 ticks before midnight, with midnight at the first call, at the bound's last call and one call before it, with the count set back to `10h` at the twentieth call and set 50 ticks forward there; refused at every call, from `1000h` and from 5 ticks before midnight. The tick moves on at each call of the timer entry, and each case is held to the calls (exactly 91 where it is never answered, 41 with the count set 50 forward), the driver's own count of them, `apm_late`, the three log strings and the two numbers logged (the calls and the ticks counted). Before the change seven cases fail (15 checks): across midnight the stop ended after 1, 5, 10, 20 or 90 calls and was taken as late, and with the count set back after 20; at the bound's last call it ended at 91 calls but logged 65,451 ticks.

**The restart gate's 54 checks.** Nine cases: the gate's count started where the stop ends, at `1000h`, at 0, 5 ticks before midnight, at midnight's first tick, 18 and 17 ticks before it, 8 ticks before the low word's carry, with the count set back to `10h` and set 10 ticks forward at the fifth tick; the gate called once a tick with `EAX` and `EBX` set. Each is held to the tick at which it opens (the 18th, the 8th with the count set forward), `EAX` kept by the start and `EAX` and `EBX` by the gate, `rst_on` cleared, `ho_owed` set, the line, the calls refused before, and a call refused once `rst_on` is 2. Before the change four cases fail (12 checks): the gate opened at the 1st, 5th or 17th tick, at the first call after midnight, and at the 5th after the count was set back.

**The gate entered again, 97 checks.** The gate called once with interrupts enabled after its first tick; at each of the call's 32 steps in turn (or at the first step after it where `IF` is set) a timer tick is taken, the count moved on and the gate entered again through a stub ending in `IRET`, as from the timer's hook. Each run is held to the ticks counted, 2, the gate still closed, and `IF` set again on return. Without the `CLI` in `rdcu_tick_past` an altered copy counts 3 where the inner entry falls between the outer read and its write.

**The resume's 40 checks.** Ten cases: an event 5, 90 and 91 ticks after the end of this driver's cycle; 30, 90 and 91 ticks after across midnight; at midnight's first tick; `10005h` ticks after (the same low word as 5 after); with the count set back by a program; with no cycle of this driver's. Each is held to `apm_mine` cleared, the event taken as this driver's own (no stop or start) or as a suspend not seen (the stop and the start, in that order), the log strings, and `apm_stoparg` put back. Before the change four cases fail: the three own events across midnight taken as a suspend not seen, and the event an hour later taken as this driver's own.

**The boot loop's 182 checks** of `dos-host-boot-loop-midnight.md` pass unchanged, the loop now counting with the resident routines.

**The 20 altered copies** of `shellvec.py` for this change, each refused (the six of section 4.45's boot loop replaced by them): of the routines, midnight's count back not seen, counted as no tick, the last reading not kept, the count not started at 0, the low word alone read as before, `EAX` not kept by the start, the counter read and written with interrupts on, `IF` not put back; of the boot loop, one call more than the bound and the units not given; of the APM stop, one call more than the bound, the counter not started, `apm_late` not set, the gate's counter read in place of its own; of the gate, one tick late, `BX` not kept, the start not owed; of the resume, midnight's day not added, the 16-bit difference as before, one tick more.

**Group TICKS of `tooltest.c`,** 14 checks: a wait of 110 ticks polled every tick ends at the 111th from `1000h`, from 0, across the low word's carry, across midnight, with midnight at the first, the last and the last but one tick and with the count set back by a program, and at the 61st with it set 50 ticks forward; no change counts no tick, five ticks between polls count five, a count back counts one and keeps its reading, and a start sets the count to 0. Six altered copies of `rdcucall.c`, each built with gcc into `tooltest` and refused: the difference from the first reading, as the tool had it (6 failures); the count back counted as no tick; its difference taken as it is; the last reading not kept; the count not started at 0; no change counted as a tick.

**The image's last clock.** `bios_ms` and `rdcu_ms`, cut from `rdcutest.c`, built by gcc with a model of the count (the counter and the PIT clock not set up), read once: from 30 ticks before midnight, 100 readings a tick apart each 55 ms on, across midnight; five ticks between readings 275 ms; the count set back, then on, 55 ms each; midnight between readings three ticks apart, 55 ms; never back. 0 failures. `rdcu_ms` as it was before the change fails 4 of its checks, and four altered copies (the count back as no tick, its difference as it is, the last reading not kept, `rdcu_ms` on the count itself) each fail. This reading is not part of the build.

## The driver's bytes

`rdcudos.asm` assembled alone with `-DRDCU_CONTRACT=0x0000000A` by NASM 3.01, and by NASM 3.02 with the same bytes:

| | Bytes | SHA-256 |
|---|---|---|
| `RDCUDOS.SYS`, this change | 35,296 | `38b1561f8f10e7ea8b731facd4262f03c033eecf1f335ea5dfa3a36ef7d34f88` |
| `RDCUDOS.SYS`, `wt/usbtick` at `15b9e5d` | 35,280 | `2497a7a9f1998d90555e72f183ece0554129de5b2eacf4f5d6bdad3ccbce108b` |

NASM's map of the symbols: `irq_part` at `4376h` and `resident_end` at `4991h`, at `15b9e5d` `431Eh` and `4939h`: the resident part 88 bytes longer without `/IRQ` and with it, the part discarded after INIT 72 bytes shorter, the file 16 bytes longer. `RDCUCORE.BIN`, `RDCUTRDO.EXE` and `RDCUBNCH.EXE` (which links `rdcucall.c` and so carries the two new functions unused) were not built here; these are not the whole build's outputs, and the whole build was not run (no build script changed).

## In a guest

Not read yet. The changed lines run at every start of the driver (the boot loop), at every APM suspend and resume event, after a Ctrl+Alt+Del and at each start of `RDCUTRDO.EXE`; the readings listed for the release round, on MS-DOS 6.22 and FreeDOS 1.4 in QEMU, are `tests/dos-host/apmrun.py --fake --powerloss --timed`, `rstrun.py`, `toolrun.py --mode int2f` and the driver's ordinary start and storage reading (`hostrun.py --hc ehci --mem raw --part 5 --fc8m`). Midnight itself is host-only: the rigs here do not place these waits on midnight, and the image's last clock is used only where neither the counter nor the PIT clock is set up.
