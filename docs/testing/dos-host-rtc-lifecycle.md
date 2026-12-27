# The RTC's lifecycle, the two ways of the BIOS's handler and the spaced polls, read in QEMU

Design record 0004's stage 3, the part the faster poll needs (roadmap task 1.4), as built on branch `wt/dos-irq`: the RTC kept as found and put back when a restart is seen and when Windows starts in 386 enhanced mode, taken again when Windows ends; the BIOS's INT 70h handler chained only while it may have work (the switch `/RTC`), with WINUSB's way, chained every time, kept under `/RTC:A`; the polls spaced over the tick where the processor has no time stamp counter; and the twelve configurations of `docs/testing/dos-host-faster-poll.md` read again with the switch and without. **Every reading here is an emulator reading, in QEMU under TCG; none is a machine's figure and none was taken on a machine. Each configuration was read once in each batch.** No roadmap task is ticked by it.

## What was built, and the two batches

| Item | As read |
|---|---|
| The first batch, on a quiet host | Branch `wt/dos-irq` at `dd85666` (the stage's code on `dev` at `e2dfe2a`) with the working tree's changes that commit `cf33184` then brought to the test script and its programs only (`WINSIM.COM`, DOS's clock compared with itself): `RDCUDOS.SYS` 23,360 bytes, SHA-256 `f4c6146826e7fadc2e16d4e130110115989a4157eabcee712b57237410b1fb88`; `RDCUCORE.BIN` 124,360 bytes, `791e95b42ea4d405d183e92bbd88d864dd1b51c4feb4b52f1ae00c6600e11788`. It was stopped from outside before its last five runs ended (three configurations) |
| The second batch, on the final merged build, on a host with every processor busy | Branch `wt/dos-irq` at `72089c9` (`dev` at `4920e03` merged in); the same two files are built at `37c02f8`, where `dev` at `974574d` is merged (no driver code changed there). `scripts\build.ps1 -Target src`: BUILD PASSED, both model tests (14,300 and 167 checks, 0 failures); `scripts/arrival/dosranges.py check` 0 failures (144 edits); `scripts/arrival/arrival.py check` 0 differences. `RDCUDOS.SYS` 23,952 bytes, `7184abcf3de5397a3d9d0c77da7cc0740aaf56d6ad9697aa138314198b6fbc20`; `RDCUCORE.BIN` 125,296 bytes, `548dc9eec79f9952b201896bfab954a5611e4f3940c34a0146fe69f6847c5b56`. While it ran the host had about twenty other guests and all 32 of its processors at 100 per cent: its latencies, copies and BIOS waits are the host's starvation and are given only so that nobody takes them for the driver's; what does not depend on timing (what the shell logs at each loading and each event, the checks of function) is taken from it |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, unmodified |
| The test script | `tests/dos-host/irqbase.py` with `kwait.asm`, `rtcchk.asm` (now with the alarm), `rtctake.asm` and `winsim.asm`; `--restarts N`, `--take`, `--drift S`, `--win s|3`, `--winsim` |
| The emulator and the guests | QEMU 11.1.0, `qemu-system-i386 -machine pc,usb=off -cpu pentium -m 32` (`-cpu 486` where said), TCG, SeaBIOS 1.17.0 (https://gitlab.com/qemu-project/seabios, commit b52ca86e094d); MS-DOS 6.22 and FreeDOS 1.4 as before; Windows 3.1 on MS-DOS 6.22, the image of `docs/testing/winusb-1.2-baseline.md` without WINUSB |

## How it was read

As `docs/testing/dos-host-faster-poll.md`, and:

- **The RTC as found.** At INIT, with the switch, the shell logs to port `E9h` what it finds before it changes anything: "shell: rtc as found: A=26 B=02 line 8 mask=0 INT 70h=F000:D42A" (registers A and B, line 8's mask bit, the vector). When it puts the RTC back it logs "shell: rtc put back: ..." with the registers as they then read, and "shell: rtc taken again: ..." at Windows' end. A run with `--restarts 10` restarts eleven times by Ctrl+Alt+Del (typed on the USB keyboard, or on the PS/2 keyboard with `--ps2`) and so has twelve loadings; the check is that all twelve "as found" lines are the same and have the periodic interrupt's enable (register B bit 6) clear. Without the lifecycle the second loading would find it set: SeaBIOS keeps register B over a restart.
- **`RTCCHK.COM`** now also sets an alarm 3 s ahead by INT 1Ah function 06h and counts the ticks until the BIOS calls INT 4Ah (36 to 73 ticks on a machine, the clock's second not being known closer), then resets it.
- **`RTCTAKE.COM`** takes the periodic interrupt as a program would: its own INT 70h handler that does not chain, 256 Hz, 2 s, then the interrupt turned off, 1,024 Hz set and the vector put back. After it the script reads the faster polls a second and the key latency in a program again.
- **DOS's clock.** `TIME` is read to the hundredth against the host's clock at the first prompt and again later; the difference of the two differences is what DOS's clock lost or gained. (An MS-DOS 6.22 guest started after about 21:43 UTC shows `TIME` 565 s ahead of the clock INT 1Ah gives, from its first prompt, with the driver's switch and without it and before the driver has done anything with the RTC; FreeDOS does not. Not looked into; it is why the clock is compared with itself.) `--drift 600` stays 600 s in a program that calls neither DOS nor the BIOS, where the faster poll runs all the time, between two such readings.
- **Windows.** `WIN /S` or `WIN /3` typed at the prompt (on the PS/2 keyboard), a screen kept after 100 s, Alt+F4 and Enter, the prompt awaited; then the faster polls a second in a program and `RTCCHK` again. **`WINSIM.COM`** makes the two broadcasts of 386 enhanced mode (INT 2Fh `1605h` with DX zero, and `1606h` 3 s later) and nothing else of Windows.

## The twelve configurations again, on the quiet host

Latency: median / mean / 90th percentile / highest, ms. "In the image": ms a second in all calls / in faster polls. "Faster polls": made / held, a second. Copies: stick to NUL / to `C:` / from `C:`, seconds. "BIOS": the ticks of the 2 s wait / of the 1 s event wait / until the alarm. "TIME": seconds DOS's clock lost since the first prompt. "Restarts": with the switch each run ends with eleven restarts.

| Controller, system, mode | `/RTC` | At the prompt | In INT 16h | Own code | Calls a second, own code | In the image | Faster polls | Copies | BIOS | TIME | Restarts | Checks passed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `usb-ehci`, MS-DOS 6.22, real mode | off | 1.0 / 1.0 / 1.5 / 2.0 | 21.0 / 25.3 / 53.0 / 54.8 | 23.2 / 26.2 / 47.7 / 54.9 | 18.21 | 4.0 / 0.0 | 0.0 / 0.0 | 1.78 / 4.19 / 4.91 | 52 / 26 / 38 | 0.01 | - | all 19 |
| `usb-ehci`, MS-DOS 6.22, real mode | on | 1.0 / 1.1 / 1.7 / 2.5 | 3.1 / 3.0 / 5.5 / 6.0 | 3.1 / 3.0 / 5.0 / 7.5 | 198.03 | 20.9 / 19.0 | 179.7 / 0.0 | 1.93 / 4.93 / 4.64 | 53 / 26 / 44 | 0.02 | 12 loadings, 1 kind(s) of "as found", 0 stopped | all 23 |
| `usb-ehci`, MS-DOS 6.22, V86 mode | off | 1.0 / 1.1 / 2.2 / 2.9 | 26.7 / 26.8 / 46.8 / 51.9 | 21.5 / 26.2 / 53.1 / 57.0 | 18.21 | 3.2 / 0.0 | 0.0 / 0.0 | 1.59 / 3.93 / 4.33 | 45 / 23 / 43 | 0.0 | - | all 19 |
| `usb-ehci`, MS-DOS 6.22, V86 mode | on | 1.0 / 0.8 / 1.4 / 1.5 | 3.0 / 2.9 / 4.9 / 6.0 | 3.2 / 3.1 / 5.5 / 8.3 | 203.99 | 18.4 / 16.8 | 185.8 / 0.0 | 1.66 / 4.0 / 4.41 | 52 / 25 / 50 | -0.01 | 12 loadings, 1 kind(s) of "as found", 0 stopped | all 23 |
| `usb-ehci`, FreeDOS 1.4, real mode | off | 1.0 / 0.9 / 1.5 / 2.0 | 23.4 / 25.0 / 48.9 / 52.7 | 23.0 / 25.7 / 50.0 / 53.6 | 18.2 | 3.5 / 0.0 | 0.0 / 0.0 | 1.9 / 4.88 / 6.0 | 46 / 25 / 46 | -0.02 | - | all 19 |
| `usb-ehci`, FreeDOS 1.4, real mode | on | 1.0 / 1.0 / 1.5 / 3.0 | 3.5 / 3.1 / 5.2 / 6.0 | 3.0 / 3.1 / 5.5 / 7.0 | 213.25 | 17.4 / 15.9 | 194.9 / 0.0 | 2.01 / 5.02 / 6.14 | 47 / 24 / 42 | 0.0 | 12 loadings, 1 kind(s) of "as found", 0 stopped | all 23 |
| `usb-ehci`, FreeDOS 1.4, V86 mode | off | 1.0 / 1.0 / 1.5 / 3.4 | 28.6 / 27.4 / 50.0 / 54.2 | 26.0 / 26.5 / 49.8 / 52.5 | 18.21 | 2.9 / 0.0 | 0.0 / 0.0 | 1.92 / 4.89 / 6.0 | 48 / 24 / 50 | -0.01 | - | all 19 |
| `usb-ehci`, FreeDOS 1.4, V86 mode | on | 1.0 / 1.0 / 1.5 / 2.4 | 3.5 / 3.1 / 5.0 / 7.0 | 3.4 / 3.2 / 5.9 / 8.5 | 200.06 | 15.1 / 13.8 | 181.9 / 0.0 | 2.1 / 4.9 / 6.13 | 48 / 25 / 51 | 0.02 | 12 loadings, 1 kind(s) of "as found", 0 stopped | all 23 |
| `qemu-xhci`, MS-DOS 6.22, real mode | off | 1.0 / 0.9 / 1.5 / 1.5 | 19.1 / 24.8 / 49.3 / 52.3 | 26.7 / 25.9 / 52.3 / 59.7 | 18.2 | 4.3 / 0.0 | 0.0 / 0.0 | 0.19 / 1.77 / 1.9 | 49 / 25 / 39 | 0.03 | - | all 19 |
| `qemu-xhci`, MS-DOS 6.22, real mode | on | 1.0 / 1.0 / 1.5 / 2.0 | 3.0 / 2.8 / 4.6 / 6.2 | 4.0 / 3.5 / 5.4 / 6.2 | 205.45 | 21.7 / 19.8 | 187.4 / 0.0 | 0.22 / 1.76 / 1.89 | 52 / 27 / 51 | -0.02 | 12 loadings, 1 kind(s) of "as found", 0 stopped | all 23 |
| `qemu-xhci`, MS-DOS 6.22, V86 mode | off | 1.0 / 0.9 / 1.5 / 2.0 | 23.7 / 23.1 / 51.0 / 54.6 | 30.3 / 28.5 / 49.8 / 53.0 | 18.2 | 2.8 / 0.0 | 0.0 / 0.0 | 0.19 / 1.83 / 2.13 | 50 / 26 / 37 | 0.02 | - | all 19 |
| `qemu-xhci`, MS-DOS 6.22, V86 mode | on | NOT READ |
| `qemu-xhci`, FreeDOS 1.4, real mode | off | 1.0 / 1.0 / 1.5 / 2.2 | 28.6 / 27.8 / 47.4 / 55.0 | 31.2 / 27.9 / 48.3 / 49.8 | 18.21 | 3.3 / 0.0 | 0.0 / 0.0 | 0.7 / 3.92 / 5.36 | 52 / 25 / 54 | -0.56 | - | all 19 |
| `qemu-xhci`, FreeDOS 1.4, real mode | on | 1.0 / 0.8 / 1.5 / 1.8 | 3.4 / 3.1 / 5.5 / 6.5 | 2.0 / 2.4 / 4.6 / 5.2 | 211.8 | 17.7 / 16.1 | 193.4 / 0.0 | 0.67 / 3.31 / 3.91 | 47 / 23 / 48 | 0.04 | 12 loadings, 1 kind(s) of "as found", 0 stopped | all 23 |
| `qemu-xhci`, FreeDOS 1.4, V86 mode | off | 1.0 / 1.2 / 1.5 / 4.0 | 22.9 / 26.3 / 49.0 / 55.5 | 30.0 / 27.9 / 51.0 / 55.5 | 18.2 | 4.0 / 0.0 | 0.0 / 0.0 | 1.09 / 5.99 / 7.69 | 54 / 27 / 51 | 0.01 | - | all 19 |
| `qemu-xhci`, FreeDOS 1.4, V86 mode | on | 1.0 / 1.0 / 1.5 / 2.1 | 3.5 / 3.4 / 6.0 / 13.4 | 3.0 / 3.0 / 5.4 / 5.5 | 192.92 | 25.5 / 23.1 | 174.7 / 0.0 | 0.8 / 3.88 / 4.87 | 54 / 27 / 43 | - | 12 loadings, 1 kind(s) of "as found", 0 stopped | 22 of 23; not: DOS's TIME moved with the host's since the first prompt, within 2 s |
| `piix3-usb-uhci`, MS-DOS 6.22, real mode | off | 2.0 / 2.0 / 3.5 / 4.0 | 32.4 / 31.5 / 51.0 / 55.6 | 19.3 / 24.7 / 48.8 / 53.5 | 18.2 | 4.6 / 0.0 | 0.0 / 0.0 | 19.66 / 22.4 / 23.02 | 54 / 26 / 54 | 0.02 | - | all 19 |
| `piix3-usb-uhci`, MS-DOS 6.22, real mode | on | 1.5 / 1.8 / 3.5 / 3.5 | 3.5 / 3.5 / 6.0 / 7.7 | 3.9 / 4.0 / 6.5 / 8.0 | 190.99 | 32.3 / 29.2 | 172.8 / 0.0 | 19.16 / 22.47 / 23.03 | 54 / 27 / 47 | -0.01 | 12 loadings, 1 kind(s) of "as found", 0 stopped | all 23 |
| `piix3-usb-uhci`, MS-DOS 6.22, V86 mode | off | 1.5 / 1.8 / 3.5 / 4.5 | 34.4 / 29.0 / 45.9 / 54.5 | 28.9 / 27.7 / 45.5 / 51.4 | 18.2 | 3.2 / 0.0 | 0.0 / 0.0 | 19.75 / 22.3 / 23.06 | 53 / 26 / 41 | 0.04 | - | all 19 |
| `piix3-usb-uhci`, MS-DOS 6.22, V86 mode | on | 1.5 / 1.5 / 3.0 / 3.5 | 4.5 / 4.0 / 7.0 / 8.0 | 4.0 / 3.7 / 6.0 / 6.5 | 194.86 | 19.9 / 18.0 | 176.6 / 0.0 | 19.27 / 21.81 / 22.63 | 52 / 27 / 45 | -0.02 | 12 loadings, 1 kind(s) of "as found", 0 stopped | all 23 |
| `piix3-usb-uhci`, FreeDOS 1.4, real mode | off | NOT READ |
| `piix3-usb-uhci`, FreeDOS 1.4, real mode | on | NOT READ |
| `piix3-usb-uhci`, FreeDOS 1.4, V86 mode | off | NOT READ |
| `piix3-usb-uhci`, FreeDOS 1.4, V86 mode | on | NOT READ |

"NOT READ": the batch was stopped before these five runs ended; they are in the second batch's table only.

**Together:** With `/RTC` (9 configurations, 360 presses in each state): a key in a program in INT 16h at a median of 3.3 ms (mean 3.2, 90th percentile 5.5, at most 13.4; one press of the 360 over 10 ms), in a program's own code 3.2 (3.2, 5.5, at most 8.5). Without it (10 configurations, 400 presses): 25.5 (26.7, 49.0, at most 55.6) and 26.7 (26.7, 49.4, at most 59.7). At the prompt about 1 ms either way (at most 3.5 with the switch, 4.5 without). 191 to 213 calls into the image a second in a program's own code, against 18.2; 173 to 195 faster polls a second, none held; 15.1 to 32.3 ms a second in the image, against 2.8 to 4.6. The copies with the switch at a median of 1.00 of their time without (0.63 to 1.18, 27 pairs). The BIOS's 2 s wait 47 to 54 ticks with the switch and 45 to 54 without, its 1 s event wait 23 to 27 both ways, the alarm set 3 s ahead 42 to 51 against 37 to 54: long by the emulator's RTC, alike. DOS's `TIME` lost -0.02 to 0.04 s since the first prompt with the switch, -0.56 to 0.04 without. All 108 loadings with the switch found the RTC the same (`A=26 B=02 line 8 mask=0 INT 70h=F000:D42A`); 99 restarts, 99 "put back" lines, none stopped. The one check not passed (FreeDOS 1.4, `qemu-xhci`, V86 mode, with the switch) is the script's: the screen held `DATE`'s prompt when the first `TIME` was to be read, so there was nothing to compare ("-" in the table).

## The same on the final merged build, on a starved host

All twenty-four runs of the final merged build, read on a host with every processor busy (twenty other guests while most of them ran): the latencies, copies and BIOS waits below are the host's starvation as much as the driver's, and are given so that nobody takes them for the driver's. The xHCI runs were made with system management mode on (the batch began before `irqbase.py` had the rule of `docs/testing/test-plan.md`), except the two of MS-DOS 6.22 in V86 mode on `qemu-xhci`, which were read again after the batch with `-machine pc,usb=off,smm=off`: in the batch, with the mode on, the run without the switch stopped after HIMEM's line at its first boot and the run with it stopped at 9 of its 10 restarts, inside SeaBIOS before the driver was loaded (issue 0005; that run was ended from outside and is not in the table).

| Controller, system, mode | `/RTC` | At the prompt | In INT 16h | Own code | Calls a second, own code | In the image | Faster polls | Copies | BIOS | TIME | Restarts | Checks passed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `usb-ehci`, MS-DOS 6.22, real mode | off | 4.5 / 9.1 / 29.0 / 42.3 | 30.5 / 29.0 / 52.0 / 62.0 | 30.0 / 31.5 / 59.0 / 70.2 | 18.13 | 5.9 / 0.0 | 0.0 / 0.0 | 4.88 / 10.84 / 11.89 | 74 / 76 / 47 | 0.15 | - | 17 of 19; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `usb-ehci`, MS-DOS 6.22, real mode | on | 21.5 / 22.3 / 45.5 / 70.5 | 15.5 / 21.8 / 52.1 / 79.4 | 8.5 / 13.6 / 40.0 / 57.0 | 96.15 | 24.4 / 18.5 | 78.1 / 0.2 | 6.76 / 10.65 / 8.12 | 69 / 54 / 38 | 0.02 | 12 loadings, 1 kind(s) of "as found", 0 stopped | 21 of 23; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `usb-ehci`, MS-DOS 6.22, V86 mode | off | 47.2 / 48.8 / 98.8 / 127.1 | 54.5 / 59.6 / 112.9 / 150.6 | 42.6 / 45.4 / 86.8 / 119.4 | 17.48 | 8.0 / 0.0 | 0.0 / 0.0 | 8.06 / 16.67 / 15.32 | 221 / 88 / 38 | 5.18 | - | 15 of 19; not: RTCCHK: the clock by INT 1Ah within 14 s of the host's; RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks); DOS's TIME moved with the host's since the first prompt, within 2 s |
| `usb-ehci`, MS-DOS 6.22, V86 mode | on | 7.0 / 10.4 / 24.0 / 48.3 | 15.2 / 19.2 / 35.5 / 94.0 | 5.5 / 18.1 / 67.5 / 110.6 | 71.66 | 18.3 / 13.7 | 53.8 / 0.1 | 7.67 / 28.46 / 25.93 | 82 / 68 / 48 | 3.62 | 12 loadings, 1 kind(s) of "as found", 0 stopped | 20 of 23; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks); DOS's TIME moved with the host's since the first prompt, within 2 s |
| `usb-ehci`, FreeDOS 1.4, real mode | off | 15.5 / 18.6 / 52.1 / 58.9 | 34.5 / 32.5 / 59.9 / 75.2 | 34.0 / 30.7 / 51.6 / 59.1 | 18.21 | 4.8 / 0.0 | 0.0 / 0.0 | 3.28 / 9.55 / 17.14 | 87 / 46 / 39 | 0.07 | - | 17 of 19; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `usb-ehci`, FreeDOS 1.4, real mode | on | 3.9 / 9.1 / 31.0 / 56.6 | 12.4 / 14.8 / 29.9 / 60.1 | 4.5 / 8.7 / 29.5 / 31.0 | 72.13 | 18.2 / 14.0 | 54.1 / 0.1 | 3.6 / 10.77 / 14.83 | 80 / 48 / 48 | 0.82 | 12 loadings, 1 kind(s) of "as found", 0 stopped | 21 of 23; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `usb-ehci`, FreeDOS 1.4, V86 mode | off | 2.5 / 8.1 / 31.6 / 36.5 | 31.0 / 32.7 / 58.6 / 76.6 | 31.0 / 30.1 / 52.5 / 72.0 | 18.21 | 4.6 / 0.0 | 0.0 / 0.0 | 3.36 / 11.56 / 17.0 | 108 / 49 / 45 | 0.02 | - | 17 of 19; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `usb-ehci`, FreeDOS 1.4, V86 mode | on | 9.9 / 15.7 / 44.3 / 73.6 | 17.1 / 31.4 / 73.5 / 123.3 | 13.9 / 22.2 / 55.2 / 131.3 | 87.01 | 24.3 / 14.8 | 69.0 / 0.0 | 9.18 / 31.81 / 32.42 | 79 / 52 / 53 | 1.77 | 12 loadings, 1 kind(s) of "as found", 0 stopped | 21 of 23; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `qemu-xhci`, MS-DOS 6.22, real mode | off | 2.1 / 5.0 / 16.0 / 28.4 | 25.0 / 27.8 / 53.4 / 64.0 | 23.0 / 24.4 / 50.4 / 60.0 | 18.21 | 5.6 / 0.0 | 0.0 / 0.0 | 0.63 / 18.59 / 16.46 | 64 / 47 / 37 | 0.08 | - | 18 of 19; not: RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `qemu-xhci`, MS-DOS 6.22, real mode | on | 1.4 / 2.2 / 5.0 / 10.8 | 2.4 / 3.7 / 7.1 / 17.9 | 3.8 / 5.3 / 7.6 / 43.0 | 155.66 | 27.6 / 24.2 | 137.3 / 0.0 | 1.09 / 5.43 / 10.23 | 59 / 36 / 53 | 0.01 | 12 loadings, 1 kind(s) of "as found", 0 stopped | 22 of 23; not: RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `qemu-xhci`, MS-DOS 6.22, V86 mode | off | 5.0 / 5.9 / 12.5 / 21.9 | 13.7 / 20.1 / 47.6 / 66.9 | 26.5 / 29.0 / 55.1 / 64.0 | 18.2 | 7.4 / 0.0 | 0.0 / 0.0 | 2.89 / 21.28 / 19.6 | 518 / 65535 / 50 | -0.04 | - | 16 of 19; not: RTCCHK: the clock by INT 1Ah within 14 s of the host's; RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `qemu-xhci`, MS-DOS 6.22, V86 mode | on | 2.4 / 7.5 / 23.0 / 37.2 | 4.0 / 5.7 / 10.4 / 42.2 | 3.4 / 4.1 / 7.9 / 23.5 | 166.27 | 31.0 / 27.9 | 148.1 / 0.0 | 0.46 / 4.53 / 6.7 | 57 / 32 / 54 | 0.01 | 12 loadings, 1 kind(s) of "as found", 0 stopped | all 23 |
| `qemu-xhci`, FreeDOS 1.4, real mode | off | 1.5 / 3.6 / 7.8 / 42.9 | 28.6 / 28.4 / 52.6 / 72.0 | 19.9 / 23.4 / 49.1 / 62.0 | 18.21 | 4.5 / 0.0 | 0.0 / 0.0 | 1.62 / 8.31 / 10.79 | 60 / 29 / 46 | -0.03 | - | all 19 |
| `qemu-xhci`, FreeDOS 1.4, real mode | on | 1.5 / 1.8 / 3.7 / 6.9 | 4.5 / 7.2 / 15.9 / 46.3 | 4.5 / 5.6 / 12.4 / 19.1 | 103.13 | 20.7 / 16.2 | 84.8 / 0.1 | 2.4 / 15.6 / 15.54 | 113 / 69 / 52 | 0.01 | 12 loadings, 1 kind(s) of "as found", 0 stopped | 21 of 23; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `qemu-xhci`, FreeDOS 1.4, V86 mode | off | 5.8 / 19.1 / 70.4 / 163.5 | 26.5 / 34.2 / 74.6 / 89.8 | 23.1 / 27.7 / 55.5 / 88.9 | 17.83 | 6.8 / 0.0 | 0.0 / 0.0 | 3.31 / 23.53 / 22.12 | 81 / 59 / 43 | 7.75 | - | 16 of 19; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks); DOS's TIME moved with the host's since the first prompt, within 2 s |
| `qemu-xhci`, FreeDOS 1.4, V86 mode | on | 4.4 / 10.1 / 33.5 / 42.4 | 4.5 / 13.2 / 34.3 / 114.2 | 6.9 / 20.3 / 63.0 / 85.1 | 92.08 | 30.4 / 15.0 | 74.2 / 0.2 | 4.8 / 28.42 / 40.2 | 110 / 65535 / 37 | 8.06 | 12 loadings, 1 kind(s) of "as found", 0 stopped | 19 of 23; not: RTCCHK: the clock by INT 1Ah within 14 s of the host's; RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks); DOS's TIME moved with the host's since the first prompt, within 2 s |
| `piix3-usb-uhci`, MS-DOS 6.22, real mode | off | 12.5 / 17.6 / 47.5 / 73.2 | 37.5 / 35.6 / 62.5 / 78.7 | 36.5 / 34.6 / 62.5 / 75.0 | 18.23 | 5.5 / 0.0 | 0.0 / 0.0 | 29.3 / 38.96 / 38.18 | 107 / 42 / 49 | 0.4 | - | 17 of 19; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `piix3-usb-uhci`, MS-DOS 6.22, real mode | on | 7.0 / 16.5 / 54.9 / 76.5 | 6.0 / 10.7 / 28.0 / 31.4 | 6.0 / 12.0 / 40.2 / 58.1 | 110.36 | 22.4 / 18.3 | 92.0 / 0.0 | 31.53 / 36.82 / 40.61 | 84 / 45 / 42 | 0.21 | 12 loadings, 1 kind(s) of "as found", 0 stopped | 21 of 23; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `piix3-usb-uhci`, MS-DOS 6.22, V86 mode | off | 6.0 / 7.8 / 20.4 / 25.9 | 36.4 / 34.1 / 55.5 / 89.0 | 40.0 / 35.8 / 53.4 / 58.0 | 18.21 | 5.0 / 0.0 | 0.0 / 0.0 | 24.11 / 31.16 / 31.31 | 59 / 32 / 38 | 0.1 | - | all 19 |
| `piix3-usb-uhci`, MS-DOS 6.22, V86 mode | on | 3.9 / 6.1 / 15.5 / 20.7 | 6.0 / 13.6 / 31.9 / 115.8 | 5.2 / 6.3 / 15.0 / 27.4 | 159.3 | 23.2 / 19.7 | 141.0 / 0.0 | 25.1 / 31.36 / 50.16 | 71 / 33 / 53 | 0.14 | 12 loadings, 1 kind(s) of "as found", 0 stopped | 21 of 23; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `piix3-usb-uhci`, FreeDOS 1.4, real mode | off | 1.9 / 2.9 / 9.0 / 13.0 | 35.5 / 33.8 / 53.0 / 55.3 | 34.0 / 30.3 / 50.9 / 81.3 | 18.2 | 5.0 / 0.0 | 0.0 / 0.0 | 23.67 / 29.99 / 30.28 | 72 / 31 / 54 | 0.0 | - | 18 of 19; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear |
| `piix3-usb-uhci`, FreeDOS 1.4, real mode | on | 14.0 / 14.3 / 25.1 / 35.0 | 23.0 / 27.9 / 55.6 / 65.1 | 12.5 / 18.5 / 42.9 / 68.0 | 95.45 | 28.9 / 20.8 | 77.1 / 0.2 | 48.35 / 50.48 / 49.74 | 88 / 62 / 44 | 0.22 | 12 loadings, 1 kind(s) of "as found", 0 stopped | 21 of 23; not: RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `piix3-usb-uhci`, FreeDOS 1.4, V86 mode | off | 14.0 / 14.6 / 23.6 / 27.6 | 37.2 / 37.6 / 57.5 / 64.1 | 36.4 / 37.0 / 64.7 / 73.3 | 18.21 | 7.3 / 0.0 | 0.0 / 0.0 | 64.95 / 82.5 / 89.43 | 513 / 65535 / 50 | 0.21 | - | 16 of 19; not: RTCCHK: the clock by INT 1Ah within 14 s of the host's; RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear; RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |
| `piix3-usb-uhci`, FreeDOS 1.4, V86 mode | on | 3.0 / 7.0 / 26.0 / 35.0 | 4.9 / 5.2 / 10.0 / 19.5 | 4.1 / 5.2 / 8.4 / 37.0 | 162.03 | 30.1 / 26.0 | 143.8 / 0.0 | 22.4 / 31.49 / 32.83 | 58 / 34 / 37 | 0.54 | 12 loadings, 1 kind(s) of "as found", 0 stopped | 22 of 23; not: RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks) |

**What can be taken from it:** What does not depend on timing holds in all twelve configurations: 144 loadings with the switch, every one finding the RTC as `A=26 B=02 line 8 mask=0 INT 70h=F000:D42A`; 132 restarts, 132 "put back" lines, none stopped; the files copied equal; DOS's `DATE` right. The checks not passed are the BIOS's waits (the 2 s wait at 57 to 518 ticks, the 1 s event wait not ended in the script's time in some runs) and DOS's `TIME` against the host's (up to 8 s apart in four runs), with the switch and without alike, and the BIOS clock's 14 s check in four runs (three of them without the switch): the host's. The faster poll still shortens a key in a program here, a median of 6.0 ms in INT 16h and 5.2 in its own code with the switch against 32.1 and 31.0 without (480 presses each), but makes only 54 to 148 faster polls a second, and the copies range from 0.16 to 2.75 of their time without: none of this is a figure of the driver's. The quiet host's figures above are of `dd85666`; stage 3's code is the same in both builds, the rest differs by what `dev` brought; the final build's timing on a quiet host was not read.

## The lifecycle

**Restarts.** With `--restarts 10` each run loads the driver twelve times. On the quiet host, 9 configurations with `/RTC` and 2 with `/RTC:A`: all 132 loadings found the RTC as `A=26 B=02 line 8 mask=0 INT 70h=F000:D42A` (the periodic interrupt off), "put back" was logged at every one of the 121 restarts, none stopped. On the final build, all 12 configurations with `/RTC`: the same in all 144 loadings and 132 restarts. Without the lifecycle the second loading would find register B `42`: SeaBIOS keeps register B over a restart (`docs/testing/dos-host-faster-poll.md`, its restart). The PS/2 keyboard's Ctrl+Alt+Del (`--ps2`) and the 486 runs, one restart each: the same.

**INT 70h at a restart.** It was never this driver's by then: MS-DOS 6.22 puts its own code on INT 70h after `CONFIG.SYS` (`064D:0052`, `0667:0052` in these guests) and FreeDOS 1.4 its own (`0070:001D`), with the driver's code behind them on the chain. So the vector was left alone every time ("put back" with the vector 0 times), and the BIOS's restart builds the vectors anew. That is why `1606h` takes the RTC again without asking the vector (record 0004, 5.10).

**Windows 3.1 in standard mode** (`WIN /S`, `/RTC`): started, left by Alt+F4, the prompt back; nothing put back, as designed (DX bit 0 set); 182 faster polls a second in a program afterwards on the quiet host, 170 on the busy one; all checks, also without the switch.

**Windows 3.1 in 386 enhanced mode** (`WIN /3`). On `dd85666` it did not finish starting: the hourglass after 100 s, with `/RTC`, with `/RTC:A` and without the switch; "put back" was logged at `1605h`. On the final merged build it started and came back to the prompt, with `/RTC` and without it; with `/RTC` the log has "shell: rtc put back: A=26 B=02 line 8 mask=0 INT 70h=0667:0052" at `1605h` and "shell: rtc taken again: A=26 B=42 ..." at `1606h`, and the faster poll ran afterwards (171 a second over the run, a busy host). Without the switch the two lines are absent, as they should be; the script counts their absence as two checks not passed. Which of `dev`'s merged changes let Windows start was not looked into; the driver still does not hand its controllers over at `1605h` (record 0002, section 6).

**The two broadcasts alone** (`WINSIM.COM`, final build): "put back" at `1605h` with register B `02`, "taken again" at `1606h` with `42`, then 152 to 156 faster polls a second (a busy host); MS-DOS 6.22 with `/RTC` and `/RTC:A`, FreeDOS 1.4 with `/RTC` (where INT 70h is FreeDOS's `0070:001D`).

## The two ways of the BIOS's handler

`/RTC` (the BIOS's handler chained only while it may have work) against `/RTC:A` (WINUSB's way, chained every time), MS-DOS 6.22, `usb-ehci`, real mode, quiet host:

| | `/RTC` | `/RTC:A` |
|---|---|---|
| A key in a program, median ms, in INT 16h / own code | 3.1 / 3.1 | 3.0 / 2.9 |
| The BIOS's 2 s wait / 1 s event wait / alarm 3 s ahead, ticks | 53 / 26 / 44 | 48 / 24 / 51 |
| RTC interrupts answered by the shell / with the BIOS's handler chained, in the run with `RTCTAKE` | 84,607 / 10,033 | 0 / 94,423 |
| In the 600 s run (`--drift 600`), MS-DOS 6.22 and FreeDOS 1.4 | 535,235 / 5,102 and 548,247 / 5,267 | not read |
| Restarts, 11 each: the RTC as found at every loading, "put back" at every restart | the same (9 configurations) | the same (MS-DOS 6.22 `usb-ehci` real mode, FreeDOS 1.4 `qemu-xhci` V86 mode) |

With `/RTC` about nine interrupts in ten are answered by the shell; the BIOS's handler is chained for the rest, while its waits run (`RTCCHK`'s) and while the alarm is set. Nothing the readings resolve differs: SeaBIOS's handler does nothing that counts when no wait is in progress, so it makes no difference whether it is called. A BIOS that counts its wait down at every periodic interrupt whether one was asked or not would differ; none was read. The choice of (b) is by argument (record 0004, question 9).

## A program that takes the RTC

`RTCTAKE.COM` with `/RTC` (MS-DOS 6.22 `usb-ehci` real mode, FreeDOS 1.4 `qemu-xhci` V86 mode) and with `/RTC:A` (MS-DOS 6.22), quiet host: it counted 501, 504 and 502 interrupts in its 2 s at 256 Hz, so neither the driver's code nor the BIOS's handler took them from it. After it ended (the periodic interrupt turned off, its vector put back): no faster poll (0 a second over 14 s), 3.6 to 3.9 ms a second in the image, and a key in a program at a median of 27.0, 34.0 and 25.9 ms, the tick's poll. The BIOS's next wait (the `RTCCHK` that follows) turned the periodic interrupt on and off again; `int70u` found it off at the wait's end and turned it on, and the faster poll was back (record 0004, question 10 (a)). The BIOS's waits after it read as before (49, 48 and 48 ticks for 2 s). On the starved host (final build, MS-DOS 6.22, `/RTC`) the program counted 133 interrupts, the host's, and the faster poll was off after it as well.

## DOS's clock over ten minutes

`KWAIT B`, which calls neither DOS nor the BIOS, for 600 s between two readings of DOS's `TIME`, quiet host:

| | `/RTC` | Without |
|---|---|---|
| MS-DOS 6.22, `usb-ehci`, real mode | lost 0.01 s; 188.8 faster polls a second over 589 s, 18.1 ms a second in the image | gained 0.01 s; 3.3 ms a second in the image |
| FreeDOS 1.4, `qemu-xhci`, V86 mode | gained 0.05 s; 194.6 faster polls a second, 15.2 ms a second | lost 0.01 s; 2.6 ms a second |

The reading resolves about 0.05 s (the screen's hundredths, read at the moment the line is seen). Neither way did DOS's clock lose a tick in ten minutes with the faster poll running all the time. Both MS-DOS runs show `TIME` about 565 s ahead of the host's from the first prompt, with the switch and without: the offset this record compares away (How it was read).

## Without a time stamp counter: the polls spaced

`-cpu 486`, so no time stamp counter: the allowance is four polls a tick, now one for every sixteenth RTC interrupt (about 15.6 ms apart at 1,024 Hz) where stage 2 made them at the tick's start. Quiet host:

| | `/RTC`, spaced | Without |
|---|---|---|
| MS-DOS 6.22, `piix3-usb-uhci`, real mode: a key in a program, median / most, ms, INT 16h and own code | 11.0 / 24.0 and 8.0 / 21.0; 47.1 faster polls a second | 27.7 / 53.8 and 23.7 / 55.3 |
| FreeDOS 1.4, `usb-ehci`, V86 mode | 9.1 / 20.9 and 10.2 / 23.0; 46.1 a second | 25.9 / 54.1 and 21.0 / 53.5 |

`docs/testing/dos-host-faster-poll.md` read stage 2's bunched polls in the first of these configurations at a median of 12.2 and 7.0 ms and 37.9 at most: spaced, the most is lower (24.0 and 21.0 against 37.9) and the median about the same. Both runs restarted once by Ctrl+Alt+Del: the RTC found the same at both loadings, put back once. The BIOS's 2 s wait 48 to 52 ticks with the switch and without. On the starved host the same runs made 32.0 and 4.2 faster polls a second, the host's.

## After the code review

Design record 0004, section 13: a code review of this stage's code found three faults, and the maintainers answered questions 9 to 13. Read again on the fixed build. **Emulator readings, QEMU 11.1.0 under TCG, each configuration once, on a host running other guests at the same time: the timing figures below are that host's and are given only beside the checks of function.**

| Item | As read |
|---|---|
| The fixed build | Branch `wt/dos-irq` at `bee60c3` (the driver's code; the test script at `ea4fcac`). `scripts\build.ps1 -Target src`: both model tests (14,300 and 167 checks, 0 failures); `scripts/arrival/dosranges.py check` 0 failures (144 edits); `scripts/arrival/arrival.py check` 0 differences. `RDCUDOS.SYS` 24,160 bytes, SHA-256 `9c6436640022fef873e10bb1fa54dfe91e365a559f84d9641c9fb141a7a7a532`; `RDCUCORE.BIN` 125,296 bytes, `548dc9eec79f9952b201896bfab954a5611e4f3940c34a0146fe69f6847c5b56` (unchanged) |
| The build before the fixes | `c7dfc7c`'s, the second batch's above: `RDCUDOS.SYS` 23,952 bytes, `7184abcf3de5397a3d9d0c77da7cc0740aaf56d6ad9697aa138314198b6fbc20`; there `/RTC` was the BIOS's handler chained only while it may have work |
| The switch | `/RTC` now chains the BIOS's INT 70h handler on every interrupt (question 9, the maintainers' answer); `/RTC:A` the same; `/RTC:C` the earlier way |
| The script | `tests/dos-host/irqbase.py` on a qcow2 overlay over each base image, with `--stop` (`WINSIM.COM`, then `RTCSTOP.COM` W, K and, after a restart, B), `--mask2` (`MASK2.SYS` before the driver: line 2 of the first PIC masked as the driver finds it) and `--brief`; the shell's RTC lines now carry line 2's mask |

**Finding 1: Windows' start while a BIOS wait runs.** `RTCSTOP W` starts the BIOS's event wait (INT 15h function 8300h, 1 s), makes the `1605h` broadcast, and counts the ticks until the BIOS sets the flag, giving up after 546 ticks; then `1606h`.

| Build, system, controller, switch | The wait's flag, ticks | The shell's line at `1605h` |
|---|---|---|
| Before the fixes, MS-DOS 6.22, real mode, `usb-ehci`, `/RTC`, `MASK2` | `00`: not set in 546 ticks, the wait cancelled | "put back: A=26 B=02": the periodic interrupt turned off under the wait |
| Fixed, the same | `80` after 30 ticks | "put back but for the BIOS's wait: A=26 B=42 line 8 mask=0 line 2 mask=0" |
| Fixed, FreeDOS 1.4, real mode, `qemu-xhci` (`smm=off`), `/RTC:C` | `80` after 31 ticks | the same |
| Fixed, MS-DOS 6.22, `usb-ehci`, no switch | `80` after 36 ticks | none (the RTC is not the driver's) |

The 1 s wait runs long in this emulator with the driver's switch and without it (30 to 36 ticks for 18), as the BIOS's waits do above. A first form of the fix, read once before it was committed, left the next taking to keep the masks the driver had left for the wait as found, so that the next putting back (`RTCSTOP K`) left line 2 unmasked; the fix as committed keeps the masks as found before (record 0004, section 5.10), read below.

**Finding 3: line 2, masked as found.** MS-DOS 6.22, real mode, `usb-ehci`, `/RTC`, `MASK2.SYS` loaded before the driver. Fixed build: the driver found line 2 masked at both loadings ("as found: ... line 2 mask=1"); at `1605h` (`WINSIM`) "put back: ... line 2 mask=1", at `1606h` "taken again: ... line 2 mask=0"; at `1605h` inside a BIOS wait (`RTCSTOP W`) line 2 left open for the wait ("line 2 mask=0"); at a Ctrl+Alt+Del seen and not made (`RTCSTOP K`) "put back: ... line 2 mask=1", and the program read the first PIC's mask `BC` afterwards (line 2 masked); after a restart by Ctrl+Alt+Del, at INT 19h (`RTCSTOP B`) "put back: ... line 2 mask=1". Before the fixes the same run read the mask `B8` after `RTCSTOP K`: line 2 left unmasked, though masked as found. Without `MASK2` (every other run here) line 2 was found unmasked and left so.

**INT 19h.** The putting back at INT 19h was read for the first time here (above). The start that INT 19h makes then did not reach DOS's prompt within 300 s in any of the five runs that called it: before the fixes and after them, with `/RTC`, `/RTC:C` and without a switch (MS-DOS 6.22 showed "Starting MS-DOS..." or nothing after "Booting from Hard Disk...", FreeDOS 1.4 "Loading FreeDOS"). So it is not the RTC's part. A likely reason, not looked into: the driver's other hooks stay on their vectors when INT 19h starts DOS again without the BIOS's start, which record 0002, section 7.3, and task 1.3 leave open.

**Finding 2** (the ownership test of `/RTC:C` asking register B as last found) has no reading of its own in SeaBIOS: register B is the same at INIT and at `1606h` there (`02` before the driver takes it). The runs with `/RTC:C` read as `/RTC` did before: below.

**The lifecycle again, with `/RTC` chaining every interrupt.** Each run once; "Restarts": three more after the first, so five loadings.

| Controller, system, mode, switch | A key in INT 16h / in a program's own code, median ms | Faster polls a second | RTC interrupts answered by the shell / chained | `RTCTAKE`, then | `WINSIM` | Restarts | Checks passed |
|---|---|---|---|---|---|---|---|
| `qemu-xhci` (`smm=off`), MS-DOS 6.22, real mode, `/RTC` | 3.7 / 4.9 | 116 | 0 / 109,260 | 501 interrupts in its 2 s; a key at 20.5 ms after it | put back `B=02`, taken again `B=42`; 128 faster polls a second after it | 5 loadings, all "A=26 B=02 line 8 mask=0 line 2 mask=0"; put back at each of the 4 restarts; none stopped | 29 of 31 |
| `qemu-xhci` (`smm=off`), FreeDOS 1.4, V86 mode, `/RTC` | 2.8 / 4.2 | 128 | 0 / 118,132 | 405; no faster poll after it (0 a second), a key at 25.3 ms | the same; 107 | the same | 29 of 31 |
| `piix3-usb-uhci`, MS-DOS 6.22, V86 mode, `/RTC` | 6.6 / 5.9 | 129 | 0 / 135,566 | 408; 0 a second after it, a key at 32.4 ms | the same; 99 | the same | 29 of 31 |
| `usb-ehci`, FreeDOS 1.4, real mode, `/RTC:A` (`--brief`) | not read | 122 after `WINSIM` | 0 / 22,251 | not read | the same | not read | all 12 but the two waits |
| `usb-ehci`, MS-DOS 6.22, real mode, `/RTC:C` (`--brief`) | not read | 68 after `WINSIM` | 11,295 / 7,386 | 242 in its 2 s (the host) | the same | not read | all 15 but the two waits |
| Windows 3.1 in 386 enhanced mode (`WIN /3`, PS/2 keyboard), MS-DOS 6.22, `usb-ehci`, `/RTC` (`--brief`) | not read | 127 after Windows | 0 / 18,880 | not read | started, left by Alt+F4, the prompt back; "put back: A=26 B=02 ... line 2 mask=0" at its start, "taken again: A=26 B=42" at its end | not read | all 12 but the two waits |

The two checks not passed in every run are `RTCCHK`'s BIOS waits: the 2 s wait at 69 to 96 ticks and the 1 s event wait at 35 to 54 (the script asks 35 to 64 and 17 to 32), as on the busy host of the second batch above; no run without the switch was made beside them in this batch, so the readings do not separate the host from the driver there. Everything else held: with `/RTC` and `/RTC:A` every RTC interrupt was chained, none answered by the shell; with `/RTC:C` the shell answered most and chained the BIOS's handler while its waits ran; the copies equal; DOS's `TIME` and `DATE` right; every loading found the RTC the same and every restart put it back.

## What was not read

- Any machine; any BIOS but SeaBIOS. The reason for chaining the BIOS's handler only while it may have work is a BIOS that counts its wait at every periodic interrupt; SeaBIOS does not, so both ways read alike here and the choice is not decided by a reading.
- A restart the driver does not see (a reset by port, a jump to the BIOS).
- INT 19h called by a program, before the code review; it was read after it ("After the code review").
- Windows 3.1 in 386 enhanced mode on the first batch's build (it did not finish starting there, with the switch or without); Windows 3.0, Windows for Workgroups, Windows 95 over MS-DOS mode; a DOS extender; WINUSB beside the driver.
- The timing figures of the final merged build on a quiet host.
- The allowance by time reached; a mouse; sound.
- The port `70h` read back on a machine. QEMU 11.1.0 reads it as `FFh` whatever index was written (its monitor, `o /b 0x70 0x8d` then `i /b 0x70`).

## How to read it again

`python tests/dos-host/irqbase.py --base DISK.IMG --system msdos622 --mem raw --driver out\dos --run RUNDIR --hc ehci --config-extra /RTC --restart --restarts 10`; `--config-extra /RTC:A` for WINUSB's way; `--take`; `--drift 600`; `--winsim`; `--win s` or `--win 3 --ps2` with a disk image that holds Windows 3.1; `--cpu 486`. Two guests at a time need two `--port` values. A run folder's disk copies can be deleted once `result.json` is written.
