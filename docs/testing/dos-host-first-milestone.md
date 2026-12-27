# The DOS host's first milestone: the shell, the switch and the work stack, read in QEMU

What RDCUDOS.SYS and RDCUCORE.BIN of design record 0002, sections 4.1 and 4.2, do on MS-DOS 6.22 and FreeDOS 1.4: the shell and its mode switch with a self-test image and no USB (part 1), and the timer entry with the work stack's test sequence (part 2). **Every reading here is an emulator reading, in QEMU**; none was taken on a real machine. Each configuration was read **once** (a single reading), each reading including a warm restart, so each figure below comes from two boots of one run. Nothing was patched; where something failed, the failure is given with what it showed.

## What was built

| Item | As read |
|---|---|
| Part 1 | Branch `wt/dos-host-1` at `cafe182` (record 0002, section 4.1, committed before it at `95d4933`): `RDCUDOS.SYS` 13,248 bytes, SHA-256 `aa8924a206a3ef460e978c0a861991412e2f9adaad04b0925f3d2269d58a3986`; `RDCUCORE.BIN` 2,928 bytes, `62459ac953db4725074cd1e044484b188d00cfe7cd10ddfd9bab7210266fde57` |
| Part 2 | `7f733bc`: `RDCUDOS.SYS` 13,600 bytes, `90685356f322dd1b5641d9f86d53ed39ce7db7a878e780f5213b153b1bc66839`; `RDCUCORE.BIN` 5,360 bytes, `8c99cd544d870e89024942e15585aa2926170c53f244565536a5b70da08b0088` |
| The fix after the reading without a counter | `8d60c88`: `RDCUDOS.SYS` 13,616 bytes, `e2a2d45b651f1f819e8c701aa7cb8b72f0e261dec88ce4280cb3954eb38705bf`; `RDCUCORE.BIN` as `7f733bc`. It changes only the shell's path for a processor without a time stamp counter, so the readings of `7f733bc` on a processor with one were not taken again |
| Source of the adapted parts | WINUSB 1.2, https://github.com/ages2001/WINUSB, commit `931b07fed072d1234be0c9c70c0760d43a746722` (`candidate/winusb`) |
| Build | `scripts\build.ps1 -Target src`, with the pinned Open Watcom 2 (D32; `wcc386` and `wlink` of its 64-bit Windows host tree) and NASM 3.02 (question 37); no warning, no library linked, no name left unresolved |
| The range check | `python scripts/arrival/dosranges.py check`: 4 source files, 222 ranges, 44 edits, 0 failures; the four adapted files compared with 0 differences; `--self-test` 0 failures of 19 |

## The emulator and the guests

QEMU 11.1.0 (`qemu-system-i386 --version`), with the SeaBIOS it carries, on a Windows build host, TCG. Each run, by `tests/dos-host/hostrun.py` at the commit of the build it read:

```
qemu-system-i386 -machine pc,usb=off -cpu pentium -m 32 -vga std -display none -net none
  -serial none -parallel none -drive file=DISK,format=raw,if=ide,index=0 -boot c
  -debugcon file:E9LOG -qmp tcp:127.0.0.1:PORT,server=on,wait=off
```

and once with `-cpu 486`, QEMU's 486 model, which has no time stamp counter. Port `E9h` is QEMU's debug console, captured to a file; the image and the shell write their lines there. The screen was read from VGA text memory (QMP `pmemsave` at `B8000h`) with a screendump after each step; keys went in by QMP `send-key`.

The guests are copies of the installed disks made by the baseline reading of WINUSB 1.2 that ran beside this work (branch `wt/baseline-guests`, its `tests/guests/` and `docs/testing/winusb-1.2-baseline.md`, which say how they were installed), each copied before use: MS-DOS 6.22 on a 256 MB FAT16 disk (SHA-256 of the copy `1fb2d50e11c7915ff1f8423a4a6888b894bc0007d92e7b87c56560f4b8231e87`), FreeDOS 1.4 on a 1 GB FAT32 disk (`4aabb08c0fa67b80e8735541464d987c9ff55fea4babe1d20d4c1a278786c2ec`). Each run wrote its own start files into a copy of its own:

| Configuration | MS-DOS 6.22 (`CONFIG.SYS`) | FreeDOS 1.4 (`FDCONFIG.SYS`) |
|---|---|---|
| raw: the XMS driver alone | `DEVICE=C:\DOS\HIMEM.SYS`, `DOS=HIGH`, `DEVICE=C:\RDCU\RDCUDOS.SYS` | `DEVICE=C:\FREEDOS\BIN\HIMEMX.EXE`, `DOS=HIGH`, `DEVICE=...` |
| VCPI: with a VCPI server | `HIMEM.SYS`, `DEVICE=C:\DOS\EMM386.EXE NOEMS`, `DOS=HIGH,UMB`, `DEVICE=...` | `HIMEMX.EXE`, `DEVICE=C:\FREEDOS\BIN\JEMM386.EXE NOEMS`, `DOS=HIGH,UMB`, `DEVICE=...` |
| high: loaded high | As VCPI, with `DEVICEHIGH=C:\RDCU\RDCUDOS.SYS` | As VCPI, with `DEVICEHIGH=` |
| no VCPI | As VCPI, with `EMM386.EXE NOEMS NOVCPI` | As VCPI, with `JEMM386.EXE NOEMS NOVCPI` |

each with `FILES=30`, `BUFFERS=20`, `LASTDRIVE=Z` and the system's own shell line; `AUTOEXEC.BAT` (`FDAUTO.BAT`) set the prompt and path, appended a line to `C:\RDCU\BOOTS.TXT`, appended `MEM /C` to `C:\RDCU\MEMC.TXT` and echoed a marker.

## What each run did

1. Boot; the shell's lines on the screen and on port `E9h`; the marker at the prompt.
2. Part 2 only: when the log showed a 1 s wait of the work sequence beginning, `VER` was typed at once, and the screen read until its output appeared.
3. At the prompt, typed: `DIR C:\RDCU`; `COPY C:\RDCU\RDCUCORE.BIN C:\RDCU\COPY.BIN`; `FC /B` of the two (the second program run); `MEM` (a third).
4. Ctrl+Alt+Del by QMP; the second boot to the prompt and the driver's banner again; `DIR C:\RDCU`, showing `BOOTS.TXT` and `MEMC.TXT`; in part 2, the sequence's first round finished again.
5. QEMU stopped by QMP `quit` and waited for by its PID; `BOOTS.TXT` and `MEMC.TXT` read back from the copy.

## The readings

Part 1 at `cafe182`, part 2 at `7f733bc` (the 486 at `8d60c88`); "yes" is what was seen in that run, both boots.

| Check | DOS raw | DOS VCPI | DOS high | FD raw | FD VCPI | FD high |
|---|---|---|---|---|---|---|
| The switch used, as the shell found it | Raw, A20 was on | VCPI 1.00 | VCPI 1.00 | Raw, A20 was on | VCPI 1.00 | VCPI 1.00 |
| XMS driver version, revision | 3.00, 3.10 | 3.00, 3.10 | 3.00, 3.10 | 3.00, 3.26 | 3.00, 3.26 | 3.00, 3.26 |
| The block, locked, at physical | `01000000h` | `01000000h` | `01000000h` | `01000000h` | `01000000h` | `01000000h` |
| Loaded at segment; `MEM /C` | `029Bh`, conventional | `039Eh`, conventional | `CE4Ch`, upper | `0327h`, conventional | `0327h`, conventional | `CD0Ah`, upper |
| Self-test: checks 7Fh run, none failed | Yes, parts 1 and 2 | Yes | Yes | Yes | Yes | Yes |
| The XMS driver's view of the block holds the pattern | Yes | Yes | Yes | Yes | Yes | Yes |
| `DIR`, `COPY`, `FC /B` no differences, `MEM` | Yes | Yes | Yes | Yes | Yes | Yes |
| Warm restart: the banner and the prompt again | Yes | Yes | Yes | Yes | Yes | Yes |
| Part 2: the work sequence's rounds finish | Yes, 2 and 1 | Yes, 2 and 1 | Yes, 2 and 1 | Yes, 2 and 1 | Yes, 3 and 1 | Yes, 2 and 1 |
| Part 2: `VER` answered while a 1 s wait ran | Yes, 0.21 s | Yes, 0.21 s | Yes, 0.21 s | Yes, 0.21 s | Yes, 0.21 s | Yes, 0.21 s |
| Part 2: the frame kept across each park; the stack's bottom intact | Yes | Yes | Yes | Yes | Yes | Yes |

The rounds are those finished before the run went on and before it ended, in the first and the second boot; the run did not wait for all eight. "0.21 s" is the time from the last key of `VER` to its output on the screen, by the host's clock; in each run the log had not yet shown that wait's end when the output was seen.

The no VCPI configuration:

- **FreeDOS 1.4, JEMM386 `NOVCPI`:** refused at INIT, as designed (WINUSB's message, "RDCUDOS: V86 mode without VCPI server, core disabled"); the driver not installed, DOS went on (`DIR`, `COPY`, `FC`, `MEM` and the restart as above). Parts 1 and 2.
- **MS-DOS 6.22, EMM386 `NOEMS NOVCPI`:** **a finding.** INT 67h `DE00h` still answered VCPI 1.00, and the driver loaded and ran through the VCPI switch as in the VCPI column, its self-test and in part 2 its rounds included. Whether EMM386 4.49 accepted the option, and what it turns off, was not read.

The reading without a time stamp counter (`-cpu 486`, MS-DOS 6.22, raw):

- **At `7f733bc`: a failure.** The self-test's check 40h, the shell's data, failed ("checks failed 40h of 7F"): without a counter the shell entered the image without counting the call, so the image found the init call's count 0; the shell then shut the image down, freed the block and failed INIT ("RDCUDOS: not installed"), as designed for a failed self-test. Fixed at `8d60c88` (the calls counted, untimed).
- **At `8d60c88`:** every check of the table passed; the clock was the BIOS tick (the waits ended on ticks: 110 ms for 100, 1,045 ms for 1,000); the calls were not timed.

## The figures

Each from the image's and the shell's lines on port `E9h`; ticks of the time stamp counter, which the image calibrated at 2,996,016 to 3,010,708 kHz (QEMU's counter under TCG; a rate of the host, not of a modelled processor).

| Figure | Read |
|---|---|
| Resident size | 4,381 bytes (part 1), 4,678 (part 2), 4,708 (`8d60c88`); `MEM /C` 4,400, 4,704, 4,736 |
| The XMS block | 116 KB (part 1) and 132 KB (part 2): 16 KB of tables, the image with BSS and stack (29,392 and 48,288 bytes), the 64 KB test pool, 4 KB of slack |
| The core stack's high-water mark | 280 of 24,576 bytes, every run (the init entry's fill begins 256 bytes below its own frame, so this is an upper bound) |
| The work stack's high-water mark | 352 of 16,384 bytes, every run |
| The init call | 10,798 to 12,274 us; it holds the counter's calibration, a 10 ms count of PIT channel 2 |
| The self-test call | 1,970 to 4,117 us; a 64 KB pattern written and read, a 1 ms stall |
| The longest call that ran the work, inside the image | 2,060 to 2,204 us, against the test budget of 2 ms: the budget's stall, then the park |
| The longest timer call, by the shell's counter around the whole call | Raw: 2,157 to 6,444 us; VCPI and high: 2,235 to 10,220 us |
| Timer calls of 1 ms or longer, of 5 ms or longer | Per boot, 2 to 10 of 5,052 to 69,529 calls, and 0 to 3 |
| Timer calls | 5,052 to 69,529 per boot over one to three rounds, most from INT 28h at the prompt; INT 08h ticks found DOS unsafe, 34 to 255 per boot; no poll was refused as busy and no idle call met a BIOS disk call |
| The waits, against the time asked | 100 and 1,000 ms waits ended 0 to 15 ms late at the prompt; 132 to 175 ms late in the first round of a boot, while `AUTOEXEC.BAT` ran (InDOS set, no admitted call); never early |
| Parks and resumes | 2 parks and 2 resumes per round, as the sequence has two waits |

**What the long timer calls are.** The timer calls of 5 ms or longer did nothing but find the work not yet due, or ran it within its budget (the image's own count of a work call never passed 2,204 us); they came under the VCPI server and once on the raw path. Under TCG the counter follows the host's clock, so a pause of QEMU's thread on the host falls inside whichever call is running; these readings cannot tell such a pause from the switch's own cost. They are not a figure of any machine, and are given as read.

## What was not read

- Real machines, and 86Box.
- Windows 3.x started above the driver, and Windows 95's MS-DOS mode.
- MS-DOS 5.0, 6.0 to 6.21, 7.x and 8.0, and any other FreeDOS release; HIMEMX alone was the FreeDOS XMS driver read, JEMM386 its VCPI server; JEMMEX, QEMM and 386MAX not at all.
- DEVLOAD, and a small upper memory block; a DOS extender or DPMI host running.
- A20 off at a call, and a machine without port `92h`: A20 was on at every call read.
- An exception in the image.
- All eight rounds of the sequence; the INT 08h path at a busy program rather than the prompt was read only as the counts above.
- The PIT clock of record 0002, section 1, and anything of USB: neither is in this milestone.

## Where the run files are

Each run's screens, screendumps, port `E9h` log, QEMU command line and `result.json` were kept outside the repository with the guests; the scripts that made them are `tests/dos-host/hostrun.py`.
