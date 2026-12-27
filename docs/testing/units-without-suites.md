# C units built into a shipped binary without a host suite

This note compares the C files of this repository that `scripts/build.ps1 -Target src`
(and its Linux twin, `scripts/build.sh`) compile into a shipped binary with the C files
the host tests compile into their programs, and lists the units no host suite links. It
is a reading of the build's source rows and of the tests' rows as they stand; it is not a
claim about a unit's quality.

## What was compared

A unit is one `.c` file of this repository. A unit is built into a shipped binary when
the build's link list names its object, or when a shipped unit includes it by
`#include "x.c"` (the image's `rdcustor.c`, `rdcuusb.c` and `rdcutest.c` do this for the
units beside them). A unit has a host suite when a test program of `tests/` names the
unit's source in the build's compile row or includes it by `#include`, and the build runs
that program. The images are the two `RDCUCORE.BIN`s (the release image and the test
build's) and the shipped programs of `out/dos` and `out/win`.

The core's and the class-drivers' checkouts and the candidate trees are not this
repository's C, and assembly is out of scope.

## The units without a host suite

| Unit | Built into | Host suite today |
|---|---|---|
| `src/common/rdcuspd.c` | `RDCUCORE.BIN` (the pointer speed) | none; a suite is added by this change |
| `src/dos/rdcutest.c` | both `RDCUCORE.BIN`s (the four entries, the log ring) | none |
| `src/dos/rdcuusb.c` | both `RDCUCORE.BIN`s (the seam form) | none; the contract form (`rdcuusbc.c`, included by it under `RDCU_ON_CONTRACT`) is included by `tests/dos-host/ctmodel.c` |
| `src/dos/rdcuapid.c` | both `RDCUCORE.BIN`s (the DOS side of the interface) | the contract form only, through `tests/dos-host/ctmodel.c`; the seam form's own rows are not linked |
| `src/dos/rdcutpl.c` | both `RDCUCORE.BIN`s (`rdcuplt.h` on the DOS host) | none; a suite is added by this change |
| `src/dos/rdcustor.c` | both `RDCUCORE.BIN`s (the storage core's DOS side) | none for the file itself; the units it includes (`rdcufl.c`, `rdcuhold.c`, `rdcubm.c`, `rdcurw.c`, `rdcuej.c`) each have one |
| `src/dos/rdcuhid.c` | both `RDCUCORE.BIN`s (the HID core's DOS side) | none; a suite is added by this change |
| `src/installer/rdcusetu.c` | `RDCUINS.EXE`, `RDCUUNI.EXE` | none; `rdcuedit.c` beside it has `tests/installer/insttest.c` |
| `src/installer/rdcugrp.c` | `RDCUGRP.EXE` | none |
| `src/dostools/rdcuinfo.c` | `RDCUTRDO.EXE` | none; `rdcufmt.c`, `rdcufs.c`, `rdcudesc.c` and `rdcucall.c` beside it have `tests/dostool/tooltest.c` |
| `src/dostools/rdcubnch.c` | `RDCUBNCH.EXE` | none; `rdcubrun.c` beside it has `tests/dostool/bnchtest.c` |
| `src/dostools/rdcumkb.c` | `RDCUMKB.EXE` | none; `rdcumkbs.c` beside it has `tests/dostool/mkbtest.c` |
| `src/sound/rdcubeep.c` | `RDCUBEEP.DRV` | none; the pure parts in `rdcubep.c` have `tests/sound/beepmodel.c` |
| `src/wintools/rdcutree.c` | `RDCUTR16.EXE` | none; `rdcutrls.c` beside it has `tests/wintools/treetest.c` |
| `src/wintools/rdcumix.c` | `RDCUMIX.EXE` | none; `rdcumixc.c` beside it has `tests/wintools/mixtest.c` |
| `src/wintools/rdcuwhl.c` | `RDCUWHL.EXE` | partial: `tests/wintools/whltest.c` tests `rdcuwspd.h` and reads the one line of `rdcuwhl.c` that sends the saved speed; the program is not linked |

Two files of `src/dos` are compiled but not linked into a shipped image, so they are not
in the table: `rdcusvc.c` and `rdcuhcc.c`, the contract build's units ("compiled, not
linked", `scripts/build.ps1`), are included by `tests/dos-host/ctmodel.c` and
`ctlink.c`. `rdcutbo.c` is compiled only by `tests/dos-host/tbomodel.c`.
The communications driver's host-only units are in the following table.

| Unit | Host suite |
|---|---|
| `src/comm/rdcucomq.c` | `tests/dos-host/comqmodel.c` and `tests/dos-host/comqalter.py` |
| `src/comm/rdcucomu.c` | `tests/dos-host/comumodel.c` and `tests/dos-host/comualter.py` |
| `src/comm/rdcucomi.asm` | `tests/arith/comisrtest.py` |
| `src/comm/rdcucomd.c` | `tests/dos-host/comdmodel.c` and `comdalter.py` (dispatch), `tests/dos-host/complmodel.c` and `complalter.py` (printer ports) |

## The three taken, and why

The three simplest units that are pure, or whose operating-system calls the models of
`tests/dos-host` already fake, are taken first:

1. `src/common/rdcuspd.c`, the pointer speed: two multiplications, two divisions and two
   remainders, no hardware and no operating-system call. `tests/dos-host/spdmodel.c`
   runs one sequence of reports (the unit keeps its remainders between calls) and holds
   the percentage at 0, 100, 200, 300, 400 and 510 percent, a count in two, four and
   eight, the truncation toward zero and one remainder for each axis. Altered copies it
   must fail: the 0 percent early return removed; both remainders dropped; the two
   remainders swapped between the axes; the division rounded up.
2. `src/dos/rdcutpl.c`, `rdcuplt.h` on the DOS host: wrappers over the pool, the time
   base, the log, configuration space, the register window, the deferred run and the
   budget. `tests/dos-host/tplmodel.c` fakes each of those host calls, as the existing
   models do, and holds the log's 158-character limit and its newline, the once-only line
   of a kept block, the bus/device/function split of a configuration location, the
   handling of a zero-length and a wrapping peek, and the offset of the register reads
   and writes. Altered copies it must fail: a line past the limit taken; the once-only
   line made every time; the device field read from the wrong bits; the wrap test one
   value stricter.
3. `src/dos/rdcuhid.c`, the HID core's DOS side: the key events' 8 ms pacing and ring,
   the lock state's mapping to the core's order, the typematic setting, and the pointer
   events' buttons. `tests/dos-host/hidhostmodel.c` fakes the core's and the class's
   calls and the clock, and holds the first event sent at once, a second one queued and
   sent one per gap, the ring's full case in order with nothing dropped, the lock bits'
   mapping, the typematic setting taken once per change, and the mouse buttons' bits and
   the absolute path. Altered copies it must fail: the gap one millisecond short; the
   ring's full test one entry late; the lock bits' mapping swapped; the timer's drain
   without the gap; the right button's bit given the middle's.

The suites are registered in `scripts/build.ps1` and `scripts/build.sh` (the pointer
speed's and the HID side's after the key translation's, the host helper's after the
contract services'), and their rows are in `tests/README.md`. No defect was found in the
three units.
