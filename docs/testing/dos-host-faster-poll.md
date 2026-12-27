# The DOS driver's faster poll from the RTC, and its table of interrupt lines, read in QEMU

Design record 0004's stages 1 and 2 (roadmap task 1.4), as built on branch `wt/dos-irq`: the table of the controllers' interrupt lines, read and logged at loading and used for nothing; and a faster poll from the RTC's periodic interrupt behind the draft switch `/RTC`, the controllers still polled. Read with the switch off and on beside each other, from one build, with the baseline's script (`docs/testing/dos-host-irq-baseline.md` has its method). **Every reading here is an emulator reading, in QEMU under TCG, on a host that ran other guests at the same time; none is a machine's figure and none was taken on a machine. Each configuration was read once** with the switch and once without. No roadmap task is ticked by it.

The `/RTC` read here chained the BIOS's INT 70h handler on every interrupt, as `/RTC` does again since the maintainers' answer to record 0004's question 9 (`docs/testing/dos-host-rtc-lifecycle.md`, "After the code review").

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-irq` at `16b1d3a`: `dev` at `1414cc4` with the stages' code. `scripts\build.ps1 -Target src`: BUILD PASSED, no warning; the PIT model test 14,300 checks, 0 failures; the interrupt line table's model test (`tests/dos-host/irqmodel.c`) 167 checks, 0 failures. `RDCUDOS.SYS` 22,352 bytes (21,872 before), SHA-256 `a2bd77701f3c73e6721b8ff1b3ce64d5108d9926a7a08f8dc08279981a7c118e`; `RDCUCORE.BIN` 123,220 bytes (119,376 before), `74d9c0214ea4e5b5961361aa51f8af58da560b6bf03f4d339fe0131779c75eea` |
| The checks | `scripts/arrival/dosranges.py check`: 0 failures (111 edits; WINUSB's lines 1104 to 1203 and 4316 to 4322 of `winstor.asm` now class A, with three edits); `scripts/arrival/arrival.py check`: 0 differences |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test script | `tests/dos-host/irqbase.py` with `kwait.asm` and `rtcchk.asm` (`RTCCHK.COM`, 265 bytes), as this record's commit has them; `--config-extra /RTC` for the switch, `--restart`, `--ps2` |
| The emulator and the guests | QEMU 11.1.0, `qemu-system-i386 -machine pc,usb=off -cpu pentium -m 32` (`-cpu 486` where a row says so), TCG, SeaBIOS as QEMU ships it (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d); MS-DOS 6.22 with `HIMEM.SYS` (and `EMM386.EXE NOEMS` for V86 mode), FreeDOS 1.4 with `HIMEMX.EXE` (and `JEMM386.EXE NOEMS`) |

## Stage 1: the table of lines

The image reads the table before the cores start and logs it; the log's wording is a draft. In every run of this record, for its one controller (`usb-ehci` and `piix3-usb-uhci` at device 3 with pin D on line 10, `qemu-xhci` at device 3 with pin A on line 11), as the baseline's `info pci` and `info pic` have them:

- "dos: irq: edge/level registers 0c00 (plausible), PIC masks 8eb8, 1 controller(s)";
- "dos: irq: UHCI 00:03.0 pin 4 line 10: level, masked as found, vector f000:d44e, INTx disable kept (command 0107), MSI off, 0 other controller(s) of this driver on the line" (and the same for EHCI on line 10 and xHCI on line 11, each with its own vector);
- "dos: irq: UHCI 00:03.0: its line could be used", and "dos: irq: every controller's line could be used; no line is hooked by this build, every controller is polled".

The command register read `0107h` again after the start in the image's own log of the registers, and `info irq` at the end of each run counts no interrupt on lines 10 and 11. The table's other answers (a shared line, an edge line, no line, MSI on, a line in use, a null vector, more controllers than it holds) are read in the model test only: QEMU's `pc` machine with one controller gives none of them. Two controllers, a foreign function on the line and a machine were not read.

## Stage 2: the faster poll, off and on

**How it was read.** As the baseline: 40 presses of a key in each of three states, the latency from the press through QMP to the make code's write to the keyboard controller in QEMU's trace; the driver's calls a second in `KWAIT B`, a program that calls neither DOS nor the BIOS; three copies of 16 MB with a stick plugged in after loading (full speed on `piix3-usb-uhci`). New with this record: between the same two figure lines of the image, the milliseconds spent in calls into the image and in faster polls by the shell's time stamp counter, and the faster polls made and held by the allowance, over the host's seconds; `RTCCHK.COM` run in the guest after `KWAIT B` (the clock by INT 1Ah function 02h against the host's UTC when its line is seen, which is 3 to 4 s later; the BIOS ticks over INT 15h function 86h asked for 2 s and over function 8300h asked for 1 s); DOS's `TIME` (minutes and seconds against the host's) and `DATE` at the end of the run; and, with the switch, Ctrl+Alt+Del at the end and a line typed after the second boot. The two guests of a pair, one with the switch and one without, ran at the same time.

**Each run.** Latency: median / mean / 90th percentile / highest, ms. "In the image": ms a second in all calls / in faster polls. "Faster polls": made / held by the allowance, a second. Copies: stick to NUL / stick to `C:` / `C:` to stick, seconds. "Clock": the host's clock minus INT 1Ah's in seconds / the ticks of the 2 s wait / the ticks of the 1 s event wait. "TIME": the host's minus DOS's, seconds.

| Controller, system, mode | `/RTC` | At the prompt | In INT 16h | Own code | Calls a second, own code | In the image | Faster polls | Copies | Clock | TIME | Checks passed |
|---|---|---|---|---|---|---|---|---|---|---|---|
| `usb-ehci`, MS-DOS 6.22, real mode | off | 1.0 / 1.2 / 2.0 / 3.3 | 31.9 / 28.2 / 50.4 / 53.8 | 36.5 / 32.6 / 50.7 / 54.4 | 18.18 | 4.0 / 0.0 | 0.0 / 0.0 | 1.4 / 3.61 / 4.06 | 5 / 51 / 25 | 1 | all 18 |
| `usb-ehci`, MS-DOS 6.22, real mode | on | 1.0 / 1.0 / 1.5 / 2.5 | 3.0 / 3.0 / 5.5 / 6.2 | 3.5 / 3.4 / 6.0 / 7.8 | 200.26 | 21.0 / 19.1 | 182.2 / 0.0 | 1.43 / 3.78 / 4.22 | 6 / 50 / 26 | 1 | all 20 |
| `usb-ehci`, MS-DOS 6.22, real mode | on, every key on the PS/2 keyboard | - | - | - | 201.41 | 17.6 / 16.0 | 183.2 / 0.0 | 1.53 / 3.81 / 4.28 | 4 / 49 / 23 | 0 | all 20 |
| `usb-ehci`, MS-DOS 6.22, V86 mode | off | 1.2 / 1.2 / 2.0 / 3.4 | 25.6 / 26.8 / 49.1 / 52.4 | 24.0 / 23.9 / 42.5 / 54.0 | 18.22 | 3.1 / 0.0 | 0.0 / 0.0 | 1.4 / 3.69 / 4.13 | 5 / 50 / 26 | 0 | all 18 |
| `usb-ehci`, MS-DOS 6.22, V86 mode | on | 1.0 / 1.0 / 1.5 / 2.1 | 3.0 / 3.0 / 6.0 / 6.5 | 2.5 / 3.0 / 5.6 / 7.0 | 196.69 | 15.6 / 14.2 | 178.5 / 0.0 | 1.4 / 3.73 / 4.23 | 4 / 50 / 26 | 0 | all 20 |
| `usb-ehci`, FreeDOS 1.4, real mode | off | 1.0 / 1.1 / 1.5 / 2.5 | 31.5 / 30.9 / 53.8 / 54.6 | 23.0 / 25.7 / 50.5 / 52.2 | 18.23 | 3.6 / 0.0 | 0.0 / 0.0 | 2.1 / 5.83 / 6.35 | 5 / 48 / 25 | 0 | all 18 |
| `usb-ehci`, FreeDOS 1.4, real mode | on | 1.0 / 1.1 / 1.5 / 4.0 | 3.1 / 2.9 / 5.0 / 6.0 | 3.5 / 3.7 / 6.5 / 7.0 | 202.55 | 18.7 / 17.1 | 184.4 / 0.0 | 2.16 / 6.08 / 6.51 | 5 / 47 / 26 | 1 | all 20 |
| `usb-ehci`, FreeDOS 1.4, V86 mode | off | 1.0 / 0.9 / 1.5 / 2.5 | 26.3 / 27.6 / 51.4 / 54.8 | 28.5 / 27.7 / 50.6 / 55.1 | 18.22 | 3.1 / 0.0 | 0.0 / 0.0 | 2.07 / 6.0 / 7.1 | 6 / 50 / 26 | 1 | all 18 |
| `usb-ehci`, FreeDOS 1.4, V86 mode | on | 1.0 / 1.1 / 2.0 / 3.2 | 2.7 / 2.9 / 6.1 / 7.2 | 4.1 / 3.9 / 6.5 / 7.9 | 199.29 | 14.0 / 12.7 | 181.1 / 0.0 | 2.0 / 5.87 / 6.94 | 5 / 50 / 26 | 1 | all 20 |
| `qemu-xhci`, MS-DOS 6.22, real mode | off | 1.0 / 1.1 / 1.5 / 2.5 | 28.7 / 27.9 / 50.6 / 54.5 | 31.6 / 29.8 / 50.2 / 55.9 | 18.19 | 3.7 / 0.0 | 0.0 / 0.0 | 0.22 / 1.8 / 1.99 | 4 / 49 / 24 | 1 | all 18 |
| `qemu-xhci`, MS-DOS 6.22, real mode | on | 1.0 / 0.9 / 1.5 / 1.5 | 3.0 / 2.9 / 5.4 / 6.0 | 2.5 / 2.9 / 5.5 / 6.0 | 196.07 | 19.3 / 17.5 | 177.9 / 0.0 | 0.26 / 1.96 / 2.1 | 5 / 48 / 25 | 0 | all 20 |
| `qemu-xhci`, MS-DOS 6.22, V86 mode | off | 1.0 / 1.0 / 1.5 / 2.0 | 32.4 / 29.9 / 53.8 / 55.3 | 27.2 / 26.9 / 51.9 / 55.0 | 18.21 | 2.5 / 0.0 | 0.0 / 0.0 | 0.25 / 1.8 / 1.95 | 5 / 46 / 25 | 1 | all 18 |
| `qemu-xhci`, MS-DOS 6.22, V86 mode | on | 1.0 / 1.1 / 1.5 / 2.2 | 3.0 / 3.1 / 6.0 / 7.0 | 2.9 / 2.8 / 5.0 / 6.5 | 208.29 | 13.0 / 11.9 | 190.1 / 0.0 | 0.26 / 1.93 / 2.08 | 5 / 45 / 25 | 1 | FAILED: prompt after Ctrl+Alt+Del; a line typed after the restart |
| `qemu-xhci`, FreeDOS 1.4, real mode | off | 1.0 / 0.9 / 1.5 / 1.5 | 26.6 / 26.5 / 45.5 / 55.9 | 26.2 / 27.2 / 52.6 / 54.4 | 18.21 | 2.6 / 0.0 | 0.0 / 0.0 | 0.67 / 3.18 / 4.11 | 5 / 48 / 25 | 1 | all 18 |
| `qemu-xhci`, FreeDOS 1.4, real mode | on | 1.0 / 1.1 / 2.0 / 2.0 | 3.0 / 2.9 / 5.1 / 7.4 | 3.0 / 3.1 / 6.5 / 7.0 | 203.63 | 13.2 / 11.9 | 185.6 / 0.0 | 0.7 / 3.27 / 4.22 | 5 / 48 / 25 | 1 | all 20 |
| `qemu-xhci`, FreeDOS 1.4, V86 mode | off | 1.0 / 0.9 / 1.5 / 2.0 | 29.8 / 27.6 / 50.8 / 53.0 | 31.1 / 31.4 / 51.0 / 54.8 | 18.21 | 2.7 / 0.0 | 0.0 / 0.0 | 0.6 / 3.18 / 3.82 | 4 / 48 / 25 | 1 | all 18 |
| `qemu-xhci`, FreeDOS 1.4, V86 mode | on | 1.0 / 1.1 / 2.0 / 2.3 | 2.5 / 3.0 / 5.5 / 6.0 | 2.5 / 2.9 / 6.0 / 6.5 | 198.46 | 13.2 / 11.9 | 180.4 / 0.0 | 0.63 / 3.31 / 3.97 | 4 / 48 / 25 | 0 | all 20 |
| `qemu-xhci`, FreeDOS 1.4, V86 mode | on, every key on the PS/2 keyboard | - | - | - | 201.81 | 13.6 / 12.4 | 183.6 / 0.0 | 0.83 / 3.99 / 4.48 | 5 / 48 / 27 | 1 | all 20 |
| `piix3-usb-uhci`, MS-DOS 6.22, real mode | off | 2.0 / 2.2 / 4.0 / 4.5 | 26.4 / 27.8 / 51.0 / 56.1 | 29.9 / 29.3 / 48.1 / 55.8 | 18.21 | 3.4 / 0.0 | 0.0 / 0.0 | 19.59 / 21.21 / 21.87 | 4 / 51 / 26 | 1 | all 18 |
| `piix3-usb-uhci`, MS-DOS 6.22, real mode | on | 2.2 / 2.2 / 3.5 / 4.5 | 4.0 / 4.1 / 7.0 / 8.0 | 4.5 / 4.3 / 7.2 / 8.2 | 203.57 | 17.5 / 15.9 | 185.4 / 0.0 | 19.22 / 21.06 / 21.61 | 5 / 51 / 26 | 0 | all 20 |
| `piix3-usb-uhci`, MS-DOS 6.22, real mode | off, `-cpu 486` | 2.0 / 1.9 / 3.0 / 3.5 | 30.8 / 28.7 / 53.1 / 56.2 | 28.6 / 27.9 / 52.4 / 55.7 | - | 0.0 / 0.0 | 0.0 / 0.0 | 18.83 / 20.29 / 20.59 | 5 / 43 / 24 | 1 | all 18 |
| `piix3-usb-uhci`, MS-DOS 6.22, real mode | on, `-cpu 486` | 1.5 / 1.9 / 3.0 / 5.0 | 12.2 / 13.8 / 32.4 / 37.9 | 7.0 / 12.5 / 28.5 / 37.1 | - | 0.0 / 0.0 | 72.8 / 114.3 | 18.56 / 20.1 / 20.46 | 4 / 43 / 23 | 1 | all 20 |
| `piix3-usb-uhci`, MS-DOS 6.22, V86 mode | off | 2.0 / 2.0 / 3.3 / 3.6 | 25.0 / 27.7 / 49.1 / 54.6 | 29.5 / 26.9 / 49.3 / 53.5 | 18.2 | 2.3 / 0.0 | 0.0 / 0.0 | 19.41 / 20.97 / 21.7 | 5 / 48 / 25 | 0 | all 18 |
| `piix3-usb-uhci`, MS-DOS 6.22, V86 mode | on | 2.0 / 2.0 / 3.4 / 3.5 | 3.5 / 3.7 / 6.5 / 7.5 | 4.0 / 3.8 / 5.6 / 7.0 | 211.75 | 13.0 / 11.8 | 193.4 / 0.0 | 19.1 / 20.65 / 21.47 | 4 / 48 / 25 | 1 | all 20 |
| `piix3-usb-uhci`, FreeDOS 1.4, real mode | off | 2.0 / 2.1 / 4.0 / 4.5 | 24.0 / 23.2 / 42.2 / 52.5 | 34.6 / 31.0 / 51.2 / 54.5 | 18.19 | 2.3 / 0.0 | 0.0 / 0.0 | 20.27 / 22.82 / 23.92 | 4 / 51 / 26 | 1 | all 18 |
| `piix3-usb-uhci`, FreeDOS 1.4, real mode | on | 1.5 / 1.7 / 2.6 / 4.0 | 4.9 / 4.4 / 7.0 / 7.2 | 3.7 / 4.3 / 7.5 / 8.1 | 201.57 | 13.0 / 11.8 | 183.4 / 0.0 | 20.01 / 22.57 / 23.65 | 5 / 51 / 26 | 1 | all 20 |
| `piix3-usb-uhci`, FreeDOS 1.4, V86 mode | off | 2.0 / 2.1 / 3.5 / 5.5 | 28.6 / 28.9 / 52.3 / 55.6 | 22.0 / 25.1 / 50.2 / 55.7 | 18.22 | 2.3 / 0.0 | 0.0 / 0.0 | 20.15 / 22.35 / 23.08 | 5 / 47 / 24 | 1 | all 18 |
| `piix3-usb-uhci`, FreeDOS 1.4, V86 mode | on | 1.8 / 2.0 / 3.5 / 4.0 | 4.0 / 3.8 / 6.1 / 7.2 | 4.5 / 4.4 / 6.5 / 7.0 | 203.17 | 11.6 / 10.5 | 184.9 / 0.0 | 19.98 / 22.22 / 22.98 | 5 / 47 / 26 | 1 | all 20 |

The row marked "FAILED" passed its 18 other checks; its restart is under "The restart", below.

**Together** (the twelve configurations, `-cpu pentium`, with the switch and without; 480 presses a cell):

| | Without `/RTC` | With `/RTC` |
|---|---|---|
| A key in INT 16h function 00h | Median 27.3 ms, mean 27.7, 90th percentile 50.6, highest 56.1; 401 of 480 over 10 ms | Median 3.1 ms, mean 3.3, 90th percentile 6.0, highest 8.0; none over 10 ms |
| A key in a program's own code | Median 28.5 ms, mean 28.1, 90th percentile 50.1, highest 55.9; 396 of 480 over 10 ms | Median 3.5 ms, mean 3.6, 90th percentile 6.5, highest 8.2; none over 10 ms |
| A key at the prompt | Median 1.0 ms, highest 5.5 | Median 1.0 ms, highest 4.5 |
| Calls into the image a second, own code | 18.18 to 18.23 | 196.1 to 211.8 |
| Faster polls a second, made / held | 0 / 0 | 177.9 to 193.4 / 0 |
| Time in the image a second, own code | 2.3 to 4.0 ms | 11.6 to 21.0 ms, of it 10.5 to 19.1 ms in faster polls |
| The 2 s wait, ticks (36.4 is 2 s) | 46 to 51 | 45 to 51 |
| The 1 s event wait, ticks (18.2 is 1 s) | 24 to 26 | 25 to 26 |
| The host's clock minus INT 1Ah's, seconds (the line is seen 3 to 4 s after the call) | 4 to 6 | 4 to 6 |
| The host's clock minus DOS's `TIME`, seconds | 0 to 1 | 0 to 1 |

**The copies,** each with the switch against the same configuration without, 36 copies: the time with it is 97 to 118 per cent of the time without, the median 102 per cent; the largest difference in seconds is 0.25 longer (and 0.37 shorter). The 118 per cent is `qemu-xhci`'s read to NUL, 0.22 against 0.26 s, at what the reading resolves. During a copy DOS is inside its own function and no faster poll is made; the RTC's interrupt still comes, the BIOS's handler and the hook run, and that may be the two per cent. It is not told apart from the spread between two readings of one configuration, which the baseline had at up to a quarter.

**What the readings say.**

- A key in a program reaches the keyboard controller in about 3 ms with the faster poll, against about 28 ms without, and in none of 960 presses later than 8.2 ms: under one sixth of a tick at worst.
- The driver is then called about 200 times a second in a program that runs its own code, and spends 1.2 to 2.1 per cent of the time in the image. The allowance (14 ms a tick, a quarter) was not reached once on `-cpu pentium`; it is exercised by the `-cpu 486` row only.
- The prompt, the copies, the BIOS's clock, DOS's `TIME` and `DATE` did not move.
- **The BIOS's two waits run long in this emulator, with the switch and without it alike:** 2 s took 2.5 to 2.8 s and 1 s took 1.3 to 1.4 s. They count the RTC's periodic interrupts, and QEMU's RTC gives fewer than 1,024 a second here: the driver's own faster polls, one for every fourth interrupt, came at 178 to 193 a second, so about 740 interrupts a second. So what was read is that the faster poll does not change the BIOS's count in SeaBIOS; how long a wait takes on a machine was not read.
- **Every key on the PS/2 keyboard,** the USB keyboard beside it and polled at the faster rate (`usb-ehci` on MS-DOS 6.22 in real mode; `qemu-xhci` on FreeDOS 1.4 in V86 mode): all 20 checks, the commands typed and run, the copies, the restart.
- **`-cpu 486`,** where the shell has no time stamp counter and the allowance is four faster polls a tick: 72.8 made a second (four a tick) and 114.3 held; a key in a program at a median of 12.2 ms (INT 16h) and 7.0 ms (own code), 37.9 ms at most, against 30.8 and 28.6 and 56.2 at most without. The four polls come in the first 16 ms or so of a tick and none after, so a key pressed later in the tick waits for the next: a smaller gain than with the counter. Spacing the polls over the tick on this path is proposed in the design record and not made.

## The restart

With the switch, each run ends with Ctrl+Alt+Del: the RTC's periodic interrupt is left on by the driver (nothing turns it off yet: the design record's stage 3), SeaBIOS starts again and the driver loads again. Read: the prompt again and a line typed after it in 14 of the 15 runs that had the step.

**The one that did not** was MS-DOS 6.22 with EMM386 on `qemu-xhci`: after Ctrl+Alt+Del the second boot stopped after "HIMEM is testing extended memory...done.", before `RDCUDOS.SYS` was loaded (nothing of the second boot on port `E9h`), and did not reach the prompt in 300 s.

The same stop was met in this configuration at a cold boot, with the switch and without it: the pair's first reading stopped there in both guests, before either had loaded the driver, and the pair was read again (its rows above are the second reading). The configuration was then read six times more, three with the switch and three without, 5 presses a state, each ending with the restart. In all:

| MS-DOS 6.22, EMM386, `qemu-xhci` | With `/RTC` | Without |
|---|---|---|
| Cold boots that stopped after HIMEM's line, before the driver was loaded | 1 of 5 | 1 of 5 |
| Restarts by Ctrl+Alt+Del that stopped at the same place | 2 of 4 | 1 of 3 |

Every stop is at the same place, before the driver is loaded, and it comes without the switch as with it: it is not the faster poll's. Two of the five stops were cold boots in which the driver had not run at all. Whether the driver's first run makes the stop more likely at a restart than at a cold boot (3 of 7 against 2 of 10) these counts do not tell. The baseline's four boots of the configuration, on the build before this branch's code, did not meet it. It is the stop of issue 0005 (`docs/issues/0005-msdos-emm386-stops-on-xhci-with-usb-keyboard-or-mouse.md`, closed as not the driver's, roadmap question 88), counted here for the first time at restarts: 5 of 17 with that issue's 10 of 44, about one in four at cold boots and at restarts alike. These readings were made with system management mode on; the guest tests now start QEMU with `-machine smm=off` for this configuration, and `docs/testing/dos-host-rtc-lifecycle.md` reads it that way.

In no other configuration did a boot or a restart stop: 26 runs' cold boots, and 14 restarts with the switch (the eleven other configurations, the two runs on the PS/2 keyboard and `-cpu 486`).

## After `dev` was merged again

The readings above were made on the branch at its commit `16b1d3a` (the stages' code on `dev` at `1414cc4`). `dev` at `e2dfe2a` (the switches' table, `/NOMSC`, `/NOHID`, `/NOKBC`, `/SPEED:n`) was then merged in: `scripts/arrival/dosranges.py check` 0 failures, `scripts\build.ps1 -Target src` passed with both model tests, `RDCUDOS.SYS` 22,624 bytes (SHA-256 `84cec6863ab3dcfebc90e4e4ef1d5b266f6a618cfbb56f15653ca800af62f9a3`), `RDCUCORE.BIN` 124,248 bytes (`5f5518935411be38a02bbaf60ef46682630f5f209566d89a6aa23a25e9074da1`). One pair was read again on that build, `usb-ehci`, MS-DOS 6.22, real mode:

| | Without `/RTC` | With `/RTC` |
|---|---|---|
| A key in INT 16h function 00h, median / highest, ms (40 presses) | 36.5 / 54.8 | 3.0 / 7.0 |
| A key in a program's own code, median / highest | 27.5 / 54.9 | 2.9 / 6.0 |
| A key at the prompt, median / highest | 1.0 / 4.0 | 1.0 / 3.5 |
| Calls into the image a second, own code; faster polls made / held | 18.21; 0 / 0 | 209.03; 190.7 / 0 |
| Time in the image a second, own code | 4.0 ms | 20.4 ms, of it 18.7 in faster polls |
| Copies, seconds | 1.74 / 3.78 / 4.18 | 1.77 / 3.94 / 4.38 |
| The 2 s wait and the 1 s event wait, ticks | 48, 24 | 48, 24 |
| Checks | All 18 | All 20, the restart among them |

The same as before the merge. The other configurations were not read again on the merged build.

## What was not read

- Any machine; any BIOS but SeaBIOS: what a real BIOS's INT 70h handler does with the periodic interrupt always on is the design record's question 9, and its answer is not in these readings.
- The alarm (INT 1Ah functions 06h and 07h); a program that hooks INT 70h itself or sets the RTC's rate; a program that reads the CMOS with interrupts on; a DOS extender; Windows 3.x above the driver; WINUSB beside it.
- The allowance by time reached (a controller or device slow enough to spend 14 ms a tick); a mouse; sound.
- `DEVICEHIGH`; OHCI; ICH9's EHCI with its companions; a hub; more than one reading of a configuration.
- The faster poll after the restart, by its own figures: the second boot's figure lines are those of its boot wait, written before the RTC is turned on.
- The table's lines for anything but one controller alone on a masked level line.

## How to read it again

`python tests/dos-host/irqbase.py --base DISK.IMG --system msdos622 --mem raw --driver out\dos --run RUNDIR --hc ehci --config-extra /RTC --restart`, with `NASM` naming `nasm.exe`; without `--config-extra` for the row without the switch; `--ps2` for the PS/2 keyboard; `--cpu 486`. Two guests at a time need two `--port` values.
