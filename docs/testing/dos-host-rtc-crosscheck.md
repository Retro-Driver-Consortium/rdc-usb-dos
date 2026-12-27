# The real-time clock's cross-check of the PIT clock

What was run for design record 0002, section 4.22 (roadmap task 12.5, questions 165 to 173), and what was read. Two readings: the first with two windows ahead in a row (question 167's (b)), the second after a review, with three (question 173), the look's frame wrapped within SS and nothing read above `FFFFFh`; the second's model and its two QEMU runs replace the first's where both are given. The model test is a build-host reading; **every guest reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/rtcimpl`. First reading: the check at commit `1e6b1a9`, on rdc-usb-core `18a307584e86feb108110165d55b63cde943c61d`. Second reading: `dev` merged in (`881e949`, section 4.23's core pin), the check with three windows at `29b094b`, the model at `6865101` |
| rdc-usb-core | First `18a3075`; second `1fbca9085b74d03bff78d8cff3590734262b19fe` (`src/dos/core.commit`), a clone at that commit |
| rdc-usb-class-drivers | `172b494a0560e408447dfb80b38b1a24ec9e41f6` (`src/dos/class.commit`), a clone at that commit |
| Build | `scripts\build.ps1 -Target src` on Windows 11, the pinned Open Watcom 2 (`binnt64`) and NASM 3.02: passed, no compiler or linker warning in `out\dos\build.log` |
| Outputs, second reading | `RDCUDOS.SYS` 29,472 bytes, SHA-256 `0b489e05f8e6f25f0312583a6917c562fe9750b9e48613b1404d622d205d7be2`; `RDCUCORE.BIN` 162,388 bytes, `681edf5d0a77be58aa4f6563288399ab562f02beaa7017fcb8cb007b739a528b`; the test build's 162,440 bytes, `cabb9df58a939f8c86c8c55d70cc441027a2d9b36a381e6b1330b532dc47a120`; the contract's version `00000003` at `+44` in both images |
| Outputs, first reading | `RDCUDOS.SYS` the same bytes; `RDCUCORE.BIN` 162,116 bytes, `4200283f43ee0a31e2e8164d8e8d19f2038c6335cc481e45009e66539e6d4901` |
| Without the check | `dev` at `90638e1`: `RDCUDOS.SYS` 29,440 bytes, `05ae16959e024b6111498f8281ec185c567a8d9faa3b0ab299f296920c7be9f1`; `RDCUCORE.BIN` 159,264 bytes, `110e96b63eee42cea85cde4e8bbdfb7716f41e48dc1390ac4f4cb637bb648daa` (159,424 at section 4.23's pin, by that section) |
| `rdcurtc.obj` (`wdis`), second reading | Code 2,005 bytes, constants 416, data 4, BSS 128 (first: 1,900 and 414) |

## The checks

| Check | Read |
|---|---|
| `rtcmodel` (new) | Second reading: 1,480,675 checks, 0 failures; 3,675,453 calls into the check (first: 1,306,086, 0 failures) |
| `pitmodel` | 900,819 checks, 0 failures, as before (its model is shared with `rtcmodel`; its cases unchanged) |
| `irqmodel`, `keymodel`, `ar32`, `ar16`, `insttest` | 167, 146, 102,236, 9,136 and 212 checks, 0 failures each |
| Import check | Its self-tests as expected; 2 binaries, 0 failures |
| `scripts/arrival/dosranges.py check` | 0 failures (366 ranges, 221 edits: the three writes of `poll_from` in WINUSB's lines are insertions; `rdcurtc.c` and `rdcurtc.h` listed as written new) |
| Text rule | Every file changed ASCII with CRLF |

## The model's cases

`tests/dos-host/rtcmodel.c` includes `pitmodel.c` for its 8254 and PIC, so that T is `rdcupit.c`'s own; the MC146818 as record 0002, section 4.22 lists it, the time registers giving the old time during the update. Each case starts from a fresh load. Read:

| Case | Read |
|---|---|
| An hour with no change: the BIOS divisor in each format and hour form, each cadence, drift of +200 and -200 parts a million; every tick called, mode 2 and mode 3; divisors 11,932 (modes 3 and 2), 11,931 (mode 2), 32,767 (mode 3), 65,533 and 65,400 taken as 65,536 | Nothing ahead, behind, unreadable or dropped; one restart (the start); a window a reading; readings from the idle points where they come, else from the timer |
| 65,536 written 32,768 and 1,193, by a count alone and by a control word, each mode and cadence | Detected in each, three windows after the change: 32,768, 52 s (timer) and 37 s (idle points) after it; 1,193, 30 s (first reading, two windows: 32 s, 22 s and 15 s) |
| The clock set back 5 s, 29 s (early and late in a window) and an hour; forward a minute and an hour | No faster rate; one window ahead for the small steps back; behind once for the minute; a restart for the hours |
| Midnight and noon crossed, each format and hour form (11:59:59 in the afternoon to 12:00:00 in the morning, 12 o'clock with and without the afternoon bit) | Nothing ahead or behind, one restart, nothing unreadable |
| A reading begun at 56 points from 300 us before a second to 2.45 ms after it, each format | 45 deferred (register A showing the update), 11 made at once, each made reading as the registers showed it, the next made after each deferral |
| The SET bit at a reading; held for 10 minutes | Deferred, the next made; held: readings dropped, nothing judged, a restart after it |
| Pauses of 1 ms, 2.5 ms, 1.1 s, 59 s and 60 s before each of the 15 accesses, at any point of the second and begun 300 us before an update | Below |
| A clock answering `FFh` | Off after eight unreadable readings, its line logged once |
| A clock stopped with a valid time, each cadence | Off after eight readings not advancing, no window judged, its line logged once |
| A clock stopped for 20 s and started again | Within a window: no faster rate. Across a reading: two windows ahead and no faster rate, at both cadences. In the first reading, with two windows, **a faster rate was logged across a reading at both cadences**, which led to question 173 |
| The history cleared by an unreadable reading, and by a dropped one, after two windows ahead and before a third | No faster rate; a faster rate after it logged only after three more windows ahead |
| IRQ0 held off 4 s between calls; a gap of 4 s inside a call; a start after 10 minutes; 10 minutes with no start | Behind, never ahead, for the first two; a restart and nothing judged across the gap for the others |
| No idle point within the grace | The timer makes the reading after the grace |
| A resident program on INT 28h ahead of the driver, between its write of `70h` and its read of `71h` | Its read returned register `0Dh` at each call that read the clock (7 of 138 reads), and only there |
| The NMI masked by a program through `70h` bit 7 | Unmasked after the reading, as the limit says |
| The look: 26 rows of byte sequences and addresses (patterns before and after IP and none, the second byte outside the window, linear 0, 1 and 2, IP `FFFEh` and `FFFFh`, the ten bytes and the frame ending at `FFFFFh`, a byte at `100000h`, CS:IP and the frame in the HMA, frames wrapped within SS with SP `FFFEh` and `FFFCh`); a pattern in an operand; an idle point; the RTC's interrupt | Each as the table says; three deferrals and the fourth read; no look from an idle point; no access from the RTC's interrupt; no byte read outside the frame (wrapped within SS) and the ten bytes, none above `FFFFFh` |
| 1,193 with a hook ahead passing on one IRQ0 in 55, each cadence | No window ahead or behind, no line |

At every access the port handler checked bit 7 of the index clear, interrupts off, register C never selected, `71h` never written, an index before each read, at most fifteen accesses a call, and the index left at `0Dh` after each call that made one.

**The pauses** (15 readings each line, one per access):

| Pause | At any point of the second: deferred, made (made wrong) | Begun 300 us before an update: deferred, made (made wrong) | Windows behind after |
|---|---|---|---|
| 1 ms | 0, 15 (0) | 14, 1 (0) | 0 |
| 2.5 ms | 0, 15 (0) | 6, 9 (0) | 0 |
| 1.1 s | 6, 9 (0) | 6, 9 (0) | 0 |
| 59 s | 6, 9 (0) | 6, 9 (0) | 15 and 15 (T lost the pause inside the call, section 4.20, rule 5) |
| 60 s | 0, 15 (6) | 0, 15 (6) | 15 and 15 |

"Made wrong": a reading made that read a register during its update or saw two times among its four time registers; the model fails any such reading but under a pause of a whole minute, the record's limit. No pause led to a faster rate, or to more than one window ahead or behind.

**The sweep** (r = D / D', 80 runs each: ten phases of the real-time clock's second, the change at eight points of a window; drift between -200 and +200 parts a million, formats and modes varied by run; each run up to twelve windows after the change): detected, the most windows from the change to the line, the longest time from the change to the line. Second reading, three windows ahead in a row; the first reading's, with two, after it.

| r | Idle points, three windows | The timer, three windows | Idle points, two windows | The timer, two windows |
|---|---|---|---|---|
| 1.00 to 1.09 | 0 of 80 each | 0 of 80 each | 0 of 80 each | 0 of 80 each |
| 1.10 | 80, 10 windows, 268.3 s | 0 | 80, 5, 131.9 s | 80, 9, 314.1 s |
| 1.11 | 80, 7, 167.8 s | 80, 7, 239.1 s | 80, 5, 120.5 s | 80, 5, 171.5 s |
| 1.12 | 80, 4, 102.7 s | 80, 4, 138.6 s | 80, 3, 75.9 s | 80, 3, 102.9 s |
| 1.15 | 80, 4, 96.8 s | 80, 4, 130.7 s | 80, 3, 70.7 s | 80, 3, 95.9 s |
| 1.16 | 80, 4, 92.7 s | 80, 4, 125.2 s | 80, 3, 66.8 s | 80, 3, 90.7 s |
| 1.20 | 80, 4, 89.6 s | 80, 4, 116.9 s | 80, 3, 64.6 s | 80, 3, 83.5 s |
| 1.25 | 80, 4, 83.1 s | 80, 4, 108.3 s | 80, 3, 59.0 s | 80, 3, 76.2 s |
| 1.30 | 80, 4, 77.0 s | 80, 4, 104.1 s | 80, 3, 53.9 s | 80, 3, 73.3 s |
| 1.5 | 80, 4, 64.2 s | 80, 4, 86.8 s | 80, 3, 44.2 s | 80, 3, 60.1 s |
| 2 | 80, 4, 46.3 s | 80, 4, 62.6 s | 80, 3, 31.3 s | 80, 3, 42.6 s |
| 4 | 80, 4, 45.7 s | 80, 4, 61.3 s | 80, 3, 30.7 s | 80, 3, 41.3 s |
| 16 | 80, 4, 45.3 s | 80, 4, 45.1 s | 80, 3, 30.3 s | 80, 3, 30.1 s |
| 55 | 80, 4, 45.4 s | 80, 4, 45.2 s | 80, 3, 30.5 s | 80, 3, 30.6 s |

Every ratio from 1.13 to 1.30 not in the table was detected in 80 of 80 runs within four windows (three with two windows) at either cadence. The model checks detection within four windows from 1.12 and none at 1.07 and below. Record 0002, section 4.22's coverage and latency figures are this table's.

**How the model was checked.** Changes made to `rdcurtc.c` by hand, one at a time, each run through the whole model; the first twelve on the first reading's check and model, the last three on the second's:

| Change | Failures |
|---|---|
| Register A not read again after the time | 10 (pauses of 1 ms begun before an update) |
| The seconds not read twice | 30 (pauses of 2.5 ms begun before an update) |
| The divider looked at after the update bit (the record's first order) | 2 (the clock answering `FFh` never turned off) |
| The index not left at `0Dh` after a deferral by SET | 36,980 |
| One window ahead taken for a faster rate | 14 (the clock set back) |
| The tolerance's part 1/64 in place of 1/32 | 80 (detected at 1.07) |
| The afternoon bit not taken off first in 12-hour form | 2,322 |
| The look's bound at the top of the HMA one byte high | 2 |
| No limit on the look's deferrals | 1 |
| dT bounded at 300 s, as the record first had it | 168 (1,193 never detected; the sweep at 16 and 55) |
| The time not advancing not taken as unreadable | 4 (the stopped clock never turned off) |
| The history not cleared by an unreadable reading | 2 |
| Two windows ahead in a row in place of three | 8 (the clock stopped across a reading) |
| The frame's offsets not wrapped within SS | 29 (the wrapped frames) |
| The look's bound at `10FFEFh`, as first built | 16 (the bytes at `100000h` and in the HMA) |

## QEMU

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu 486 -m 32`, `-rtc base=utc` (and `clock=vm` where said), `piix3-usb-uhci` with a `usb-kbd` on port 1 and a `usb-storage` stick (32 MB, FAT16, numbered by the BIOS, `D:` in DOS) on port 2; the base images of `docs/testing/winusb-1.2-baseline.md` under qcow2 overlays, `DEVICE=`. Run by `tests/dos-host/rtcrun.py` with `PITFAST.COM` (`tests/dos-host/pitfast.asm`), commands typed on the USB keyboard through QMP, `DIR D:` before each program. Every run below the first two is the first reading's, with two windows; the runs with no change and with `TIME` set saw at most one window ahead, so three windows change none of them. On a processor with no time stamp counter the driver logged `no time stamp counter: the PIT clock` and measured channel 0 in mode 2 (SeaBIOS's), and `PITFAST` wrote its rates in that mode. The machine running QEMU was shared with other work, which matters to the emulator's timing.

| System | Run | Read |
|---|---|---|
| MS-DOS 6.22, HIMEM alone, three windows (second reading) | `PITFAST 1 180` | 19:47:12 before; `... ran ahead of the real-time clock, 120122 ms against 61000 ms over three windows at 19:48:29 ...`: 77 s after the change; 3 windows, all ahead; 4 readings, all from the timer |
| MS-DOS 6.22, HIMEM alone, three windows (second reading) | `PITFAST 2 180` | 19:47:12 before; the line at 19:47:59 (1,681,651 ms against 46,000 ms): 47 s; the program's 180 s took 269 s of the real-time clock |
| MS-DOS 6.22, HIMEM alone | `PITFAST 1 180` (32,768, 180 s) | The real-time clock 18:58:12 before; `dos: rtc: the PIT clock ran ahead of the real-time clock, 80081 ms against 40000 ms over two windows at 18:59:09 ...`: 57 s after the change; 2 windows, both ahead; 3 readings, all from the timer |
| MS-DOS 6.22, HIMEM alone | `PITFAST 2 180` (1,193) | 18:58:13 before; the line at 18:58:44 (1,121,137 ms against 30,000 ms): 31 s; the program's 180 s of ticks took 264 s of the real-time clock (QEMU gave about two IRQ0s in three at 1,000 Hz) |
| MS-DOS 6.22, HIMEM alone | `PITFAST 3 180` (1,193, the hook passing on one in 55) | No faster rate; `... fell behind the real-time clock, 40040 ms against 58000 ms at 18:59:59 ...`, 4 windows behind (the hook passed on one in 55 of the IRQ0s QEMU gave, about two in three) |
| MS-DOS 6.22, EMM386 (VCPI) | `PITFAST 2 180` | 19:11:40 before; the line at 19:12:11: 31 s |
| FreeDOS 1.4, JEMM386 (VCPI) | `PITFAST 1 180` | 19:11:41 before; the line at 19:12:37: 56 s |
| MS-DOS 6.22, HIMEM alone, the host's clock | 600 s at the prompt, then `PITFAST 0 600` | No line of the check; 35 readings (20 from idle points), 34 windows, none ahead or behind |
| The same, `-rtc clock=vm` | The same | No line; 35 readings (20 from idle points), 34 windows, none ahead or behind |
| MS-DOS 6.22, HIMEM alone | 70 s at the prompt, `TIME` set 10 s back (DOS showed 19:05:17, 19:05:08 typed), 150 s, `TIME` set a minute forward (19:07:38 shown, 19:08:39 typed), 150 s | No faster rate; one window ahead after the step back; `... fell behind the real-time clock, 30000 ms against 90000 ms at 19:08:51 (IRQ0 held off or lost, or the time set forward)` once; 12 readings, all from idle points |

**The longest calls.** In the 20-minute runs with no change, the image's longest timer call (the figures' `the image's timer calls ..., longest`, by the PIT clock, the check's own time not in it) read 7.1 ms with the check and the host's clock, 23.4 ms with the check and `clock=vm`, and 13.8 ms without the check (`dev`, the host's clock): QEMU's own pauses are larger than any part the check adds. The check's own longest call (`the check's longest call`) read 378 us and 524 us in those runs, 378 us in the `TIME` run, 453 us and 746 us in the runs at 32,768 (where T runs twice as fast as the time), and about 54 ms in the runs at 1,193, where T runs 55 times as fast and a call crossing one of channel 0's periods reads a whole BIOS period. In QEMU each of the fifteen port accesses leaves the emulated processor; a machine's figure is not read.

Not read (the 30-minute runs below read the first): FreeDOS and EMM386 at each rate beside the one below, a program that calls DOS or the BIOS while channel 0 runs fast, and a machine of the 486 class (section 12's test plan).

## The 30-minute runs (task 12.5's cross-check, three windows)

Run for the readings the earlier sections left out: the runs with no change at the 30 minutes record 0002, section 4.22 asks for, on each system, `TIME` set during a run, and `PITFAST.COM` logged. **Every reading is an emulator reading, in QEMU, each configuration read once (single); no machine was read.** The setup is the section "QEMU"'s (QEMU 11.1.0, TCG, `-machine pc,usb=off -cpu 486 -m 32`, `-rtc base=utc` on the host's clock, UHCI with a keyboard and a stick, qcow2 overlays over the base images of `docs/testing/winusb-1.2-baseline.md`, `tests/dos-host/rtcrun.py`), with the check at three windows ahead in a row (question 173). At most two guests ran at a time, on a host shared with other work.

**Pin.** The seven runs of the table below are of rdc-usb-core `48c434c` (the pin of `dev` `a22cbb2`), not of the pin `dev` has since moved to; the section after the table reads the current pin.

**What was read.** This repository at `dev` `a22cbb2` (branch `wt/clock30`, no code changed), built by `scripts\build.ps1 -Target src`: rdc-usb-core at `48c434c357cb2637e116fb0787f859b837ecbf47` (`src/dos/core.commit`, dev's pin, a clone at that commit; the pin was not moved), rdc-usb-class-drivers at `427c03e71f57afc5d51a094e2e22e9dd9fffec97`. `RDCUDOS.SYS` 30,672 bytes, SHA-256 `46089e178179e77e8084627290fbff75a292337f30ced8976e9b227a47711671`; `RDCUCORE.BIN` 191,628 bytes, `0bba356d89e8c3c52a6b2decad0e663421f8a12479cbc98d7033498861dd7772`. The build's host tests passed (`pitmodel` 900,819 checks, 0 failures; `rtcmodel` as the build ran it, no failure). On every system the driver logged `no time stamp counter: the PIT clock`.

| System | Run | Read |
|---|---|---|
| MS-DOS 6.22, HIMEM alone | 30 minutes at the prompt, then `PITFAST 0 1800` (30 minutes in a program that calls neither DOS nor the BIOS) | No line of the check. 105 readings (60 from idle points), 104 windows, 0 ahead, 0 behind, 0 faster rates, 0 unreadable, 0 deferred; the check's longest call 1,070 us; the image's longest timer call 34.2 ms |
| FreeDOS 1.4, JEMM386 (VCPI) | The same | No line. 105 readings (60 from idle points), 104 windows, 0 ahead, 0 behind, 0 faster rates; the check's longest call 703 us; the image's longest timer call 29.6 ms; 1 IRQ0 lost by the shell's count |
| MS-DOS 6.22, EMM386 (VCPI) | The same | No line. 105 readings (60 from idle points), 104 windows, 0 ahead, 0 behind, 0 faster rates; the check's longest call 633 us; the image's longest timer call 17.4 ms |
| MS-DOS 6.22, HIMEM alone | 70 s at the prompt, `TIME` set 10 s back (DOS showed 16:51:26, typed 16:51:17), 150 s, `TIME` set a minute forward (16:53:47 shown, 16:54:48 typed), 150 s | No faster rate. 12 readings (all from idle points), 11 windows, 1 ahead (the step back), 1 behind: `... fell behind the real-time clock, 30000 ms against 90000 ms ... (IRQ0 held off or lost, or the time set forward)` once |
| MS-DOS 6.22, HIMEM alone | `PITFAST 1 180` (32,768) | Logged: `... ran ahead of the real-time clock, 120122 ms against 60000 ms over three windows ...`, 78 s after the command was typed; the run's figures: 3 windows ahead, 1 faster rate |
| FreeDOS 1.4, JEMM386 | `PITFAST 1 180` | Logged: 120121 ms against 60000 ms over three windows, 77 s after the command |
| MS-DOS 6.22, EMM386 | `PITFAST 2 180` (1,193) | Logged: 1801883 ms against 45000 ms over three windows, 47 s after the command; 3 windows ahead, 1 faster rate; the check's longest call 54.0 ms (T running 55 times fast) |

Every run read as the record asks: no false detection in 30 minutes at the prompt and 30 minutes in a program on any of the three systems, `TIME` set during a run raising no faster rate, and `PITFAST.COM`'s faster rates still logged on each system. Each quiet run was 60 minutes in all, the idle and the program halves each 30. The runs are of `dev`'s pin; `src/dos/core.commit` was not touched. Still not read: a machine of the 486 class (section 12's test plan), and `-rtc clock=vm` at 30 minutes.

### The same at the current pin (rdc-usb-core 0877504)

`dev` `e7a7cd5` merged into this branch: `src/dos/core.commit` at rdc-usb-core `0877504bd0da92e5b809ec03bdca66a0d69dbb95` (a clone at that commit), class pin `427c03e71f57afc5d51a094e2e22e9dd9fffec97` as before. `RDCUDOS.SYS` 30,704 bytes, SHA-256 `210700a9cfb22f450e6f8441ec2d15f70ca37ccef06074191c67f6355c2a5161`; `RDCUCORE.BIN` 197,672 bytes, `27111acde716fa1b21cc0911f80e7ebb17db39e2b9d4f20b385aeb3458c9c6fc`. The build's host tests passed (`pitmodel` 900,819 checks, `rtcmodel` 1,480,645 checks, 0 failures each).

**What changed between the two pins.** The clock's own files, `src/dos/rdcupit.c` and `src/dos/rdcurtc.c`, are the same at both. Of this repository's `src/dos` and `src/common`, only `rdcudos.asm`, `rdcuos.c`, `rdcutest.c` and `rdcutest.h` changed (15 lines); rdc-usb-core's change between `48c434c` and `0877504` is in `usbdisc.c`, `usbhub.c`, `usbsched.c`, `usbxfer.c`, `hcehci.c` and `usbnt.h`, no clock or PIT file. Because the image's scheduler and transfer files did change, one quiet run and the `PITFAST` case on each system were read again, not the whole table.

| System | Run | Read |
|---|---|---|
| MS-DOS 6.22, HIMEM alone | 30 minutes at the prompt, then `PITFAST 0 1800` | No line of the check. 105 readings (60 from idle points), 104 windows, 0 ahead, 0 behind, 0 faster rates; the check's longest call 567 us; the image's longest timer call 20.4 ms |
| MS-DOS 6.22, HIMEM alone | `PITFAST 1 180` (32,768) | Logged: 120122 ms against 60000 ms over three windows, 78 s after the command |
| FreeDOS 1.4, JEMM386 | `PITFAST 1 180` | Logged: 120119 ms against 61000 ms over three windows, 78 s after the command |

Emulator readings, each single, the setup as above. Not read at this pin: the quiet run on FreeDOS and under EMM386, `TIME` set during a run, and the 1,193 rate; those are of `48c434c`.

## The switch `/NORTCCHK` (question 172)

The maintainers answered question 172 with a switch now (record 0002, section 4.22, "The switch"). A third reading, of that switch only. The model test is a build-host reading; **both guest readings are emulator readings, in QEMU, each configuration read once (single).** No machine was read.

| Item | As read |
|---|---|
| This repository | Branch `wt/q172`, from `dev` at `5a9d251`, with the switch (the commit that brings this section) |
| rdc-usb-core, rdc-usb-class-drivers | `1fbca9085b74d03bff78d8cff3590734262b19fe` and `172b494a0560e408447dfb80b38b1a24ec9e41f6`, the pins, each a temporary checkout at that commit |
| Build | `scripts\build.ps1 -Target all` on Windows 11, the pinned Open Watcom 2 (`binnt64`) and NASM 3.02: passed, no compiler or linker warning in `out\dos\build.log` |
| Outputs | `RDCUDOS.SYS` 29,696 bytes, SHA-256 `71e7bebafb9d3e01f03980b9aeed7a6b45a74fffdb662126a8d91d7e187c3c98`; `RDCUCORE.BIN` 162,620 bytes, `e2eda4f029c9e7458c885a9883b50e399e85fcf17add4bb3cc4c281bf11e6921`; the test build's 162,672 bytes, `dd7604deee4176c291af8ca3598c0255bf9c62a42ee10f933bafaf38e4efd13d` |
| `rtcmodel` | 1,480,645 checks, 0 failures (the two new cases' 12 among them; the cases after them draw other random phases than before, so the total differs from the second reading's) |
| `pitmodel`, `irqmodel`, `keymodel`, `ar32`, `ar16`, `insttest` | 900,819, 167, 146, 102,236, 9,136 and 212 checks, 0 failures each |
| Import check | Its self-tests as expected; 2 binaries, and the candidate's 5, 0 failures |
| `scripts/arrival/dosranges.py check` | 0 failures (420 ranges, 394 edits: the switch's comparison, its equate and the parameter `p_own` are three insertions in WINUSB's lines of `rdcudos.asm`); its self-test 0 failures |
| Text rule | Every file changed ASCII with CRLF |

**The model's cases** (`rtcmodel.c`, `case_switch`, at each cadence): the switch read at INIT before the first call, as `ent_init` has it; the NMI masked and register `0Dh` selected by a program first; then an hour with a call at every IRQ0 (and every 10 ms from an idle point where the cadence has them), 1,193 written for 400 s, a resident program on INT 28h between its write of `70h` and its read of `71h` for 120 s, the look's pattern `in al, 71h` at CS:IP for 120 s of timer calls, a call from the RTC's interrupt, and a start again (`RDCU_TA_START`) followed by 600 s. Read: 949,311 calls with idle points and 492,875 with the timer, **0 CMOS accesses in each**; every count of `rdcu_rtc` 0, the check's longest call 0; the index and the NMI mask as the program left them (`8Dh`); the resident program's reads not disturbed; the switch's line logged once, no other line of the check's. With the flag's test at the entry of `rdcu_rtc_poll` removed by hand, the cases fail (3,315 and 2,490 CMOS accesses, the NMI unmasked, a faster rate logged).

**QEMU** (11.1.0, TCG, `-cpu 486`, `piix3-usb-uhci` with a keyboard and a stick, MS-DOS 6.22 with HIMEM alone, `tests/dos-host/rtcrun.py --plan fast --prog "1 180"`, its new `--switches` writing the switch after the driver's name in `CONFIG.SYS`):

| Driver's line | Read |
|---|---|
| `RDCUDOS.SYS /NORTCCHK` | At the start, after `core: init: ... no time stamp counter: the PIT clock`: `dos: rtc: /NORTCCHK: the real-time clock cross-check is off: ports 70h and 71h are not read for it`. `PITFAST 1 180` (32,768) ran its 180 s (the real-time clock 00:03:40 before, 00:06:40 after); no other line of the check, and the last figures: `RTC readings 0 (from idle points 0)`, deferred 0, restarts 0; `RTC windows 0, ahead 0, behind 0, a faster rate 0, off 0; the check's longest call 0 us`. No faster rate detected, as the switch intends |
| `RDCUDOS.SYS` | No line at the start; `PITFAST 1 180` (23:59:15 before, midnight crossed during the run): `dos: rtc: the PIT clock ran ahead of the real-time clock, 120121 ms against 60000 ms over three windows at 00:00:32 (channel 0 faster than measured?) ...`, 77 s after the change, as the second reading's 77 s; 4 readings, all from the timer, 3 windows, all ahead, a faster rate 1, the check's longest call 473 us |

A first run of the switch's reading had the switch written as a path of the build host by the shell that started the script; the driver found the token among the path's parts and turned the check off all the same (the same line and figures). It was run again with the switch as given, which is the reading above.
