# The polled DOS driver's latency and throughput, read in QEMU: the baseline of design record 0004

What RDCUDOS.SYS and RDCUCORE.BIN measure today, polling everything from the timer, before any controller's interrupt is used (roadmap task 1.4; design record 0004, section 4): how long a key typed on a USB keyboard takes to reach the keyboard controller in three states of DOS, how often the driver is called in a program that runs its own code, and how long a 16 MB file takes to and from a high-speed USB stick. It is the figure the design of record 0004 must improve for keys and not worsen for the rest. **Every reading here is an emulator reading, in QEMU under TCG, on a host that ran other guests at the same time; none is a machine's figure and none was taken on a machine.** Each configuration was read once or twice, as its rows show. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `003d405` (the commit branch `wt/dos-irq` starts from; no file under `src/` changed by this branch), built by `scripts\build.ps1 -Target src` in the branch's own working tree: BUILD PASSED, the PIT model test 14,300 checks, 0 failures. `RDCUDOS.SYS` 21,872 bytes, SHA-256 `1c9fd8d2b5008c99a48a12eac2e2abe65e101152e427f494a772a183c4bad54f`; `RDCUCORE.BIN` 119,376 bytes, `56d82f8e790c83d640bba007d5894617d378fe168b7e8bf8d0f38de80d9bca53`; the test build's `RDCUCORE.BIN` (the OHCI row only) 119,412 bytes, `9d79be62612b963dc13914f85b2051559bbb54efe814e20d7ee0918d7b4ff8d2` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The driver's mode | Polling only: `RdcUsbUseInterrupts` 0, no line hooked or unmasked (record 0002, sections 4.3 to 4.6) |
| The test script | `tests/dos-host/irqbase.py` with `tests/dos-host/kwait.asm` (`KWAIT.COM`, 117 bytes, assembled by the script with NASM 3.02), both added by this record's commit; `hostrun.py`'s helpers |
| The emulator | QEMU 11.1.0, `qemu-system-i386 -machine pc,usb=off -cpu pentium -m 32`, TCG, SeaBIOS as QEMU ships it; Python 3.14.4 |
| The guests | MS-DOS 6.22 (`HIMEM.SYS`; `EMM386.EXE NOEMS` for V86 mode) and FreeDOS 1.4 (`HIMEMX.EXE`; `JEMM386.EXE NOEMS`), the installed images of the earlier records, each copied for its run |

## How it was read

One run of `irqbase.py` is one guest: one USB controller (`usb-ehci`, or `qemu-xhci` with 6 USB 2.0 and 4 USB 3.0 ports), a `usb-kbd` on it at boot (high speed on both), port `E9h` captured, and QEMU's trace of the writes to the keyboard controller's ports with the host's time on each line (`-trace pckbd_kbd_write_command -trace pckbd_kbd_write_data -msg timestamp=on`). The keyboard is bound to no display, so QMP's key events go to it once the driver has set it up.

- **The key latency.** 40 presses of the A key in each of three states, each sent by QMP `input-send-event` after a pause of 350 to 460 ms of random length (so that the presses fall anywhere in the BIOS tick's 54.9 ms), released 60 ms later. The latency of a press is the host's time from just before that QMP command to the trace line of data byte `1Eh` (A's make code) written to the keyboard controller after command `D2h`: the moment the driver hands the key to the keyboard controller, from which the BIOS's INT 09h takes it as it takes a PS/2 key. It holds QMP's own delay (the command returned 0.9 to 1.4 ms after it was sent, in a trial run of 20 presses), QEMU's delivery of the report on the keyboard's interrupt endpoint, and the driver's pacing of key events (record 0003). The two clocks are the host's, read by the script and by QEMU with about a millisecond between their steps; a make stamped up to 5 ms before its press is taken as that press's (in the first six runs, made before that allowance, 5 presses of 240 at the prompt were not matched for this reason and are left out of their rows).
- **The three states.** *At the prompt:* DOS inside its line input, InDOS set, the driver polled from INT 28h. *In `KWAIT W`:* a program inside INT 16h function 00h, key after key; DOS not entered; the driver polled by its INT 16h hook once a tick and from INT 08h. *In `KWAIT B`:* a program that calls neither DOS nor the BIOS and reads the BIOS's keyboard buffer in the BIOS data area in a loop, as a game does; the driver polled from INT 08h only.
- **The rate of the driver's timer calls** in `KWAIT B`: the shell's count of timer calls in two of the image's figure lines (one every 128 passes of the worker), over the host's time between the two lines' arrival in the capture of port `E9h`, which the script reads every 20 ms.
- **The copies.** A stick (QEMU's `usb-storage` on a 64 MB image with one FAT16 partition holding a 16 MB file) plugged in by QMP after the driver loaded, on a USB 2.0 port, at high speed on both controllers (the driver's log: "high speed"), served as a DOS drive by the driver's block device. Three copies, each typed and then timed from Enter to the prompt back under the copy's own line: `COPY /B X:\S16M.BIN NUL` (the stick alone), `COPY /B X:\S16M.BIN C:\RDCU\R16M.BIN` and `COPY /B C:\RDCU\F16M.BIN X:\W16M.BIN` (with `C:`, QEMU's IDE disk, and DOS's own work). The screen is read about every 0.05 s; in the first six runs it was read every 0.1 s after a first 0.4 s, so their times are given to 0.1 s and none is under 0.4 s. The two files written are compared with their bytes on the host after QEMU has closed the images.
- **The checks** of each run: the prompt after boot, the keyboard attached, `KWAIT` begun and ended in both forms, the stick given a letter, the three copies ended, no exception in the log, and the two comparisons on the host. All 16 runs passed all 13.

## The readings

**All runs together** (16 runs; latency in ms from the press to the make code's write):

| State | Presses matched | Lowest | Median | Mean | 90th percentile | Highest |
|---|---|---|---|---|---|---|
| At the prompt | 635 of 640 | 0 (within the clocks' steps) | 1.0 | 1.2 | 2.0 | 4.0 |
| In INT 16h function 00h (`KWAIT W`) | 639 of 640 | 0.5 | 28.6 | 28.5 | 49.9 | 56.1 |
| A program calling neither DOS nor the BIOS (`KWAIT B`) | 640 of 640 | 0 (within the clocks' steps) | 29.4 | 28.9 | 50.1 | 56.2 |

In the two program states 125 of 1,279 presses took more than 50 ms and 194 less than 10 ms: the latency is spread over the whole tick, as a poll once a tick gives. One press in `KWAIT W` was not matched in one run and was not looked into.

**The driver's timer calls in `KWAIT B`:** 18.19 to 18.23 a second in every run (256 or 512 calls over 14.05 to 28.13 s): one call a BIOS tick, a period of 54.9 to 55.0 ms.

**Each run.** Latency columns: median / mean / 90th percentile / highest, ms. Copies: seconds for 16 MB. "Longest call": the longest timer call by the shell's counter over the whole run, us. "Worker / poll / calls": the worker's longest stretch between a resume and its next park, the longest deferred run, both us, and the shell's count of timer calls by the last figure line.

| Controller, system, mode | At the prompt | In INT 16h | Own code | Timer calls a second, own code | Stick to NUL | Stick to C: | C: to stick | Longest call | Worker / poll / calls |
|---|---|---|---|---|---|---|---|---|---|
| `usb-ehci`, MS-DOS 6.22, real mode | 1.0 / 1.1 / 1.5 / 2.0 | 36.5 / 30.5 / 51.8 / 56.0 | 33.0 / 29.7 / 51.9 / 54.5 | 18.21 | 2.0 | 4.5 | 4.8 | 3,873 | 3,261 / 1,393 / 242,084 |
| the same, again | 1.0 / 1.2 / 2.0 / 3.5 | 29.9 / 28.9 / 47.9 / 54.9 | 30.8 / 28.7 / 48.9 / 54.8 | 18.20 | 2.09 | 5.17 | 5.09 | 5,520 | 4,410 / 4,273 / 218,752 |
| `usb-ehci`, MS-DOS 6.22, V86 mode | 1.0 / 1.1 / 1.9 / 4.0 | 32.6 / 30.7 / 49.2 / 54.8 | 30.9 / 29.5 / 48.1 / 52.0 | 18.20 | 2.0 | 5.0 | 5.3 | 12,930 | 5,182 / 1,472 / 243,642 |
| the same, again | 1.0 / 1.2 / 1.6 / 3.5 | 27.0 / 26.6 / 49.8 / 51.2 | 29.8 / 28.7 / 49.6 / 53.2 | 18.21 | 1.71 | 4.23 | 4.95 | 8,389 | 7,247 / 6,217 / 233,357 |
| `usb-ehci`, FreeDOS 1.4, real mode | 1.0 / 1.1 / 2.0 / 3.4 | 34.5 / 29.2 / 50.8 / 55.0 | 28.5 / 27.1 / 51.8 / 54.2 | 18.19 | 2.8 | 6.3 | 8.3 | 5,769 | 4,686 / 819 / 336,862 |
| the same, again | 1.0 / 1.1 / 1.5 / 4.0 | 20.0 / 23.1 / 50.0 / 56.0 | 35.9 / 30.2 / 51.6 / 54.6 | 18.20 | 2.79 | 6.78 | 9.12 | 20,898 | 7,765 / 1,357 / 326,595 |
| `usb-ehci`, FreeDOS 1.4, V86 mode | 1.0 / 1.1 / 2.5 / 3.0 | 26.7 / 26.9 / 48.3 / 53.8 | 25.5 / 27.2 / 49.6 / 54.5 | 18.21 | 2.81 | 6.84 | 8.23 | 15,564 | 3,722 / 4,096 / 339,832 |
| `qemu-xhci`, MS-DOS 6.22, real mode | 1.0 / 1.1 / 1.5 / 2.1 | 33.0 / 30.1 / 46.5 / 53.1 | 33.0 / 31.8 / 50.5 / 54.6 | 18.21 | 0.4 or less | 2.2 | 2.7 | 9,123 | 3,623 / 1,443 / 215,698 |
| the same, again | 1.0 / 1.0 / 1.5 / 2.0 | 23.1 / 26.5 / 50.2 / 55.8 | 31.1 / 31.0 / 51.0 / 56.2 | 18.21 | 0.26 | 2.45 | 3.01 | 5,382 | 4,196 / 1,469 / 189,779 |
| `qemu-xhci`, MS-DOS 6.22, V86 mode | 1.0 / 0.9 / 1.5 / 2.5 | 27.7 / 26.3 / 50.1 / 55.5 | 28.0 / 27.2 / 41.9 / 54.5 | 18.21 | 0.4 or less | 3.1 | 2.9 | 10,003 | 4,203 / 1,948 / 217,158 |
| the same, again | 1.0 / 1.1 / 1.9 / 3.5 | 34.1 / 30.0 / 48.6 / 52.0 | 28.9 / 26.0 / 47.5 / 52.0 | 18.19 | 0.26 | 2.03 | 2.19 | 15,296 | 4,285 / 1,758 / 206,303 |
| `qemu-xhci`, FreeDOS 1.4, real mode | 1.0 / 0.9 / 1.4 / 1.8 | 26.1 / 24.9 / 45.4 / 50.9 | 35.6 / 32.5 / 51.5 / 55.5 | 18.20 | 0.8 | 4.2 | 5.3 | 3,957 | 3,388 / 1,119 / 292,696 |
| the same, again | 1.0 / 1.1 / 1.5 / 1.7 | 37.3 / 34.6 / 53.1 / 54.5 | 25.0 / 27.6 / 51.0 / 54.0 | 18.22 | 0.9 | 4.78 | 6.16 | 3,929 | 3,467 / 1,273 / 295,022 |
| `qemu-xhci`, FreeDOS 1.4, V86 mode | 1.0 / 1.1 / 1.5 / 2.0 | 32.2 / 28.8 / 52.0 / 54.5 | 28.2 / 25.8 / 48.8 / 52.5 | 18.21 | 0.83 | 4.9 | 5.66 | 7,376 | 4,179 / 1,722 / 304,550 |
| `piix3-usb-uhci`, MS-DOS 6.22, real mode (full speed; beside the task) | 2.0 / 2.1 / 3.1 / 4.0 | 21.9 / 28.0 / 54.1 / 56.1 | 38.5 / 32.2 / 50.5 / 54.8 | 18.23 | 19.63 | 22.59 | 22.68 | 15,770 | 7,704 / 1,993 / 498,887 |
| `pci-ohci`, the test build, MS-DOS 6.22, real mode (full speed; beside the task) | 2.3 / 2.2 / 3.1 / 3.9 | 31.1 / 30.9 / 51.6 / 53.2 | 27.7 / 27.4 / 50.2 / 56.1 | 18.23 | 1.89 | 3.87 | 16.64 | 8,293 | 6,613 / 4,895 / 337,423 |

**The copies as throughput**, KB a second (16,384 KB over the seconds above), each cell the range over that row's runs:

| | Stick to NUL | Stick to C: | C: to stick |
|---|---|---|---|
| `usb-ehci`, MS-DOS 6.22 (4 runs) | 7,800 to 9,600 | 3,200 to 3,900 | 3,100 to 3,400 |
| `usb-ehci`, FreeDOS 1.4 (3 runs) | 5,800 to 5,900 | 2,400 to 2,600 | 1,800 to 2,000 |
| `qemu-xhci`, MS-DOS 6.22 (4 runs) | 63,000 in the two runs timed finely (0.26 s: close to what the reading can resolve) | 5,300 to 8,100 | 5,400 to 7,500 |
| `qemu-xhci`, FreeDOS 1.4 (3 runs) | 18,200 to 20,500 | 3,300 to 3,900 | 2,700 to 3,100 |

These are QEMU's figures, not a stick's: its `usb-storage` answers from the host's file cache, its EHCI moves what the driver queues within its emulated frames and its xHCI is not paced at all. They are a baseline for the same script on the same emulator and nothing else. On `usb-ehci` about 2,000 to 2,200 of a run's timer calls were 1 ms or longer and on `qemu-xhci` 72 to 111 (the shell's counts in the figure lines); where that difference comes from was not looked into.

**What the readings say.**

- At the prompt a key is at the keyboard controller within about 1 ms (4 ms at most): DOS's idle calls poll the driver back to back.
- In a program inside INT 16h and in a program that runs its own code, a key waits for the next BIOS tick: 28.5 and 28.9 ms on average, 56 ms at most, the same on both controllers, both systems and both modes. This is where an interrupt can gain.
- The driver is called 18.2 times a second in a program that runs its own code.
- A storage request is served by back-to-back calls (an EHCI or xHCI run's 190,000 to 340,000 timer calls are mostly those and the prompt's), so the copies do not wait for the tick.

## The line and the PCI bits

Read with QEMU's monitor in the same runs, and in one guest more that booted no system (SeaBIOS only, the devices below at device numbers 3 to 9), by the monitor's port writes to `CF8h` and `CFCh`:

- **In every baseline run:** `info pci` gives `usb-ehci` (`8086:24cd`, device 3) `IRQ 10, pin D` and `qemu-xhci` (`1b36:000d`, device 3) `IRQ 11, pin A`, as the driver's log has them ("found EHCI at 00:03.0 (8086:24cd) irq 10", "found xHCI at 00:03.0 (1b36:000d) irq 11"). `info pic` at the prompt and at the end: the first PIC's mask `B8h`, the second's `8Eh` (lines 9, 10, 11 and 15 masked) and its edge/level register `0Ch` (lines 10 and 11 level). `info irq` at the end counts interrupts on lines 0 and 1 only (for one run 2,263 and 554): the polled controller raised none.
- **INTx disable (command register bit 10) is kept by every USB controller model read:** `usb-ehci`, `qemu-xhci`, `nec-usb-xhci` (`1033:0194`), `piix3-usb-uhci` (`8086:7020`) and `pci-ohci` (`106b:003f`) each read `0107h`, then `0507h` after bit 10 was written, then `0107h` after it was written back; and `pci-serial` (`1b36:0002`) `0103h`, `0503h`, `0103h`.
- **Which devices share a line on `-machine pc`:** device 3 pin D on line 10; device 4 pin A on 11; device 5 pin D on 11; device 6 pin A on 10; device 7 pin A on 11; device 8 pin A on 11; device 9 pin D on 11. SeaBIOS uses lines 10 and 11 only, so any two PCI devices with a pin share one of two lines; a second device is put on the controller's line by its device number.
- **`pci-serial` as a sharer the monitor alone can drive** (design record 0004, section 8): at device 7, its receive interrupt enabled by a port write from the monitor and one byte sent into its character device from the host: its status register read `0008h` (interrupt status, bit 3) and the second PIC's request register `08h` (line 11); with INTx disable written, the status register still `0008h` and the request register `00h`; with it cleared again, `08h`; after the monitor read the receive register (`41h`), status `0000h` and request `00h`. So on QEMU both PCI 2.3 bits behave as record 0004, section 3.3, takes them, for that device; the interrupt status bit of the USB controller models was not read asserted, since the polled driver raises none.

## What was not read

- Any machine, any BIOS but SeaBIOS, any USB keyboard or stick but QEMU's.
- The latency from a key to a program seeing it (the BIOS's INT 09h after the keyboard controller is not timed), and a mouse's motion.
- `DEVICEHIGH`, `-cpu 486` (the PIT clock), ICH9's EHCI with its companions, `nec-usb-xhci`, a keyboard or a stick behind a hub, a SuperSpeed stick, the BIOS's disk served by INT 13h; UHCI and OHCI once each only.
- The cost of one call into the image by itself; the time a copy spends in the driver against DOS and `C:`.
- A third and later reading of any configuration; the spread between two readings is what the tables show.
- With the first run of OHCI, made by mistake with the production build, the write of 16 MB did not end within some minutes and the guest was stopped: QEMU's OHCI needs the test build's limit on OUT transfers for large writes, as `docs/testing/dos-host-fourth-milestone.md` says. Its row above is the test build's.

## How to read it again

For one row: `python tests/dos-host/irqbase.py --base DISK.IMG --system msdos622 --mem raw --driver out\dos --run RUNDIR --hc ehci`, with `NASM` naming `nasm.exe`; `--system fd14`, `--mem vcpi`, `--hc xhci` (or `uhci`, or `ohci` with `--driver out\dos\test`) for the others; two guests at a time need two `--port` values. The run's folder keeps the screens, the capture of port `E9h`, the trace and `result.json` with every latency. Once the driver takes interrupts (design record 0004, stage 2), `--config-extra` adds its switch to the driver's line and `--share` a second PCI device.
