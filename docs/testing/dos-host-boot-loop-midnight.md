# The boot loop's bound across midnight, on the build host

Readings for design record 0002, section 4.45: `RDCUDOS.SYS`'s boot loop at INIT (`rdcu_usbboot` in `src/dos/rdcuinit.inc`) bounded at 182 BIOS ticks counted from the changes of `0:046Ch`, so that the count set back to 0 at midnight no longer leaves it unbounded, and a count set back by a program no longer extends it beyond 10 s. Build-host readings, each run once; not read yet in a guest.

## What was run

Branch `wt/usbtick`, from `dev` at `7017949`. NASM 3.01 and Python 3.14.4 under Linux (WSL 2), and NASM 3.02 and Python 3.14.4 on Windows, each with the same results below.

| What | Result |
|---|---|
| `tests/dos-host/shellvec.py --nasm <NASM> --work <dir>` | 19,990 checks, 0 failures; 34 altered copies, each refused |
| The same file as on `dev` (`7017949`), for the measure | 19,808 checks, 0 failures; 28 altered copies, each refused |
| `tests/dos-host/wapitest.py`, which takes `shellvec.py`'s interpreter | 264 checks, 0 failures; 35 altered copies, each refused (unchanged) |
| This branch's `shellvec.py` on `dev`'s `src/dos` (the loop before the change) | 12 failures, each `stopped: step limit after 3750 calls` |
| `python scripts/arrival/dosranges.py check` | 20 files, 535 ranges, 854 edits, 0 failures (`rdcuinit.inc` is written new and has no range) |

**The boot loop's 182 checks.** Thirteen cases, each with the control block's slot request `83h` and `02h`: "booted" at the third call, "USB not started" at the second, "booted" at the thirtieth from ten ticks before midnight; and never, from tick `1000h`, from 0, with the tick every second call, from 20 ticks before midnight, with midnight at the first call, at the bound's last call (182 ticks before) and one call before it, from 7 ticks before midnight with the tick every second call, with the count set back to `10h` at the fiftieth call, and with it set 100 ticks forward there. Each is held to: the calls of the timer entry, exactly 182 where the wait never ends (364 with the tick every second call, 82 with the count set 100 forward), and the driver's own count of them; ES and the stack as they were; `0:0470h` set by the BIOS's midnight alone and not cleared; the line "USB still settling after 10 s", one end of line and CF clear, and the units given to DOS as the slot request without its bit 7; or the summary, CF as the answer, and the control block untouched.

**The loop before the change** fails the six cases that cross midnight or have the count set back, with both slot requests: from 20 ticks before midnight, midnight at the first call, at the bound's last call, one call before it, with the tick every second call across midnight, and the count set back by a program. Each ran on to the interpreter's step limit (300,000 steps, 3,750 calls) without ending; across midnight it would not end at all, and with the count set back to `10h` not before the count came back to the old bound, `50B6h`. The cases that cross no midnight, and the count set forward, pass on it as on the change.

**The six altered copies,** each refused: midnight's count back to 0 not seen (the difference taken as it is); the count back counted as no tick; the last reading not kept; one call more than the bound; the count not started at 0; the units not given to DOS.

## The driver's bytes

`rdcudos.asm` assembled alone with `-DRDCU_CONTRACT=0x0000000A` (rdc-usb-core's `0.10` at the pin) by NASM 3.01, and by NASM 3.02 with the same bytes:

| | Bytes | SHA-256 |
|---|---|---|
| `RDCUDOS.SYS`, this change | 35,280 | `2497a7a9f1998d90555e72f183ece0554129de5b2eacf4f5d6bdad3ccbce108b` |
| `RDCUDOS.SYS`, `dev` at `7017949` | 35,216 | `62fbb2261dbdfbb4cea1dc63fabbcf1ab59a9a1e99c40eb4b3c1b48ff6fe6d2f` |

NASM's map of the symbols: `irq_part` at `431Eh` and `resident_end` at `4939h` in both. Of the first `4939h` bytes one differs, at `317h`: the displacement of a near jump into the init part, which moved by 64 bytes. These are not the whole build's outputs; the whole build was not run (no build script changed).

## Other readings of the tick count

Read in `src/dos`, `src/boot`, `src/dostools` and `src/common` on `dev` at `7017949`; not changed here.

- Equality only, where a change of the count is all that is asked: `poll16` (`rdcudos.asm`), `irq_spent` and the held line's tick (`rdcuirqs.inc`, `rdcuirq.c`), `rdcu_fp_poll` (`rdcures.inc`), the V86 check (`rdcuwin.inc`), `tick_wait` (`rdcuinfo.c`) and the benchmark's tick (`rdcubnch.c`). Midnight is a change like any other.
- The benchmark's elapsed time, `bn_ticks` (`rdcubrun.c`), adds a day where the count went back.
- 16-bit differences of the count against a bound, which midnight makes large, so that each ends at once rather than runs on: the APM stop's bound (`apm_stop_body`, `APM_TICKS`, `rdcures.inc` line 1372), the test of a resume within `APM_TICKS` of this driver's own suspend (`apm_resume`, line 1253), and the gate after a Ctrl+Alt+Del (`rdcu_rst_gate`, `RST_TICKS`, line 775). Read in the code, not run: across midnight the stop would be called late and the suspend refused, the resume taken as one of a suspend not seen, and the gate opened before its 18 ticks.
- The DOS tool's wait for the driver's INT 2Fh hook (`detect_all`, `rdcuinfo.c` line 140), 6 s: across midnight it ends at once.
- `rdcu_ms` (`rdcutest.c` line 178) falls back to the count times 55 only where neither the counter nor the PIT clock is set up; across midnight that clock goes back.
- `src/boot` on `dev` at `7017949` reads no tick count. The loader's boot loop and stop come with record 0017's step 3, written with the same count of ticks (its section 10.3), on its own branch.

## In a guest

Not read yet. The change runs at every start of the driver: the readings listed for the release round are the driver's ordinary start and storage reading (`tests/dos-host/hostrun.py --hc ehci --mem raw --part 5 --fc8m`) on MS-DOS 6.22 and on FreeDOS 1.4 in QEMU. A start whose boot loop crosses midnight is host-only: the loop's ten seconds are not placed on midnight in QEMU by the rigs here.
