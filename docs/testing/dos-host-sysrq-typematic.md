# Alt+Print Screen as SysRq and the typematic rate of INT 16h function 03h, read in QEMU

The roadmap's questions 64 and 65, tasks 2.9 and 2.10: a USB keyboard's Alt+Print Screen sent as SysRq, as WINUSB 1.4 sends it, and its repeat following INT 16h `AX=0305h`, so that `MODE CON RATE= DELAY=` works (design record 0003, sections 3.1 and 3.2). **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-kbd` at `ba93b1b` (`dev` at `07b86d1` with sections 3.1 and 3.2), by `scripts\build.ps1 -Target src`, no warning: the PIT model test 14,300 checks, 0 failures; `irqmodel` 167 checks, 0 failures; `keymodel` (new, `tests/dos-host/keymodel.c`) 146 checks, 0 failures; `python scripts/arrival/dosranges.py check` 0 failures; `python scripts/arrival/arrival.py check`: 73 files, 0 differences, 0 permitted regions applied, the exact comparison 0 differences; the self-tests 0 failures. `RDCUDOS.SYS` 25,584 bytes, SHA-256 `d4b65483cb0a56d7077c32335fdec4f8590c6b48675e0a3eb57451c3797b6c5e` (its resident part 11,867 bytes, the offset of `resident_end`); `RDCUCORE.BIN` 127,308 bytes, `dcd7ea4e4de0a2445c2b047fd6e092c254ce1a23e822737ff5d923aacf81bdd8` |
| The build before, the measure | `dev` at `07b86d1`: `RDCUDOS.SYS` 25,568 bytes, `51be1b0fa29ad6ec8374641f68e561939aef2e8c08840ef7f6f8f7fb672c6ce2` (resident part 11,843 bytes); `RDCUCORE.BIN` 126,720 bytes, `06910fe673b974d8933636bb04e6a888bee3edbf15b3ebcfa344909547789202` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `89881157a776eccbed19fb650da6a9d0164028a3` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from checkouts at those commits |
| The test scripts | `tests/dos-host/readrun.py --scenario sysrq` and `--scenario typematic` (new, at `3bfc8e8`), with `tests/dos-host/sysrq.asm` (`SYSR.COM`, new); `--expect-fixed` for the build before |

QEMU 11.1.0, its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`; `piix3-usb-uhci` with a `usb-kbd` present at boot with a display of its own, so that a key goes to it alone, and the machine's PS/2 keyboard. MS-DOS 6.22 and FreeDOS 1.4, the driver loaded low with HIMEM and no EMM386 (`readrun.py`'s `--mem raw`). Commands are typed on the PS/2 keyboard. The bytes written to the keyboard controller as from the keyboard (command `D2h`) are taken from QEMU's trace of its ports, each with QEMU's time stamp (`-msg timestamp=on`, microseconds).

## Alt+Print Screen

`SYSR 10` hooks INT 15h and INT 05h for ten seconds; 2.5 s after it starts the chord is made on one keyboard: Alt pressed, 0.15 s later Print Screen, held, released, 0.15 s later Alt released. "Held" is 3 s, past the repeat's delay; "brief" is 0.12 s. SYSR counts INT 15h function `4Fh` with AL `54h` and `D4h`, function `85h` with AL `00h` and `01h`, and the calls of INT 05h, and passes each on.

| Chord | Keyboard, build | Bytes written as from the keyboard | `4Fh` 54h / D4h | `85h` 00h / 01h | INT 05h |
|---|---|---|---|---|---|
| Left Alt+Print Screen, held 3 s | USB, this build, MS-DOS 6.22 | `38`, `54` 46 times, `D4 B8` | 46 / 1 | 46 / 1 | 0 |
| Left Alt+Print Screen, held 3 s | USB, this build, FreeDOS 1.4 | `38`, `54` 44 times, `D4 B8` | 44 / 1 | 44 / 1 | 0 |
| Left Alt+Print Screen, held 3 s | USB, the build before, MS-DOS 6.22 | `38`, `E0 2A E0 37` 46 times, `E0 B7 E0 AA B8` | 0 / 0 | 0 / 0 | 46 |
| Left Alt+Print Screen, held 3 s | PS/2, every run | (not in the trace: QEMU's own keyboard) | 1 / 1 | 1 / 1 | 0 |
| Right Alt+Print Screen, brief | USB, this build, both systems | `E0 38 54 D4 E0 B8` | 1 / 1 | 1 / 1 | 0 |
| Right Alt+Print Screen, brief | USB, the build before | `E0 38 E0 2A E0 37 E0 B7 E0 AA E0 B8` | 0 / 0 | 0 / 0 | 1 |
| Right Alt+Print Screen, brief | PS/2, every run | | 1 / 1 | 1 / 1 | 0 |
| Print Screen alone, brief | USB, every run | `E0 2A E0 37 E0 B7 E0 AA` | 0 / 0 | 0 / 0 | 1 |
| Print Screen alone, brief | PS/2, every run | | 0 / 0 | 0 / 0 | 1 |

| Configuration | Checks |
|---|---|
| MS-DOS 6.22, this build | 20 of 20 |
| FreeDOS 1.4, this build | 20 of 20 |
| MS-DOS 6.22, the build before (`--expect-fixed`) | 14 of 14 (its checks are the measure's: Print Screen's bytes with Alt held, no `54h`) |

After the chords a line typed on the USB keyboard arrived whole, every key event in the log, and the keyboard queue was never full, in each run.

What the readings show:

- **Alt+Print Screen on a USB keyboard is SysRq now,** with either Alt: the BIOS's INT 09h handler passes `54h` and `D4h` to INT 15h function `4Fh` and calls function `85h` with AL `00h` and `01h`, as for the PS/2 keyboard's Alt+Print Screen, and no longer calls INT 05h. A program that hooks INT 15h sees it. With the build before, Alt+Print Screen was Print Screen: INT 05h was called, and held, once for each repeat (46 times).
- **The repeat is SysRq's make,** `54h` again, as WINUSB 1.4 and an enhanced keyboard send it, and the release one `D4h`. Here the repeat came at about 18 a second (44 to 46 in the 2.5 s after the delay), the rate of the timer tick's poll while a program runs (record 0003, section 2).
- **SeaBIOS calls INT 15h function `85h` at every `54h`,** a repeat's too (46 calls for one press). The PS/2 keyboard of QEMU does not repeat (a key held through QMP gets no repeat from QEMU's PS/2 keyboard), so the two keyboards are compared on the brief chord only, where they agree. A BIOS that keeps SysRq's state (the AT BIOS keeps it at `40:18h`, bit 2) would call it once a press; that is the BIOS's, not read here.
- **Print Screen alone** is as before: WINUSB's bytes and INT 05h once.

## The typematic rate

At the prompt, `r` is held on the USB keyboard for 3 s and let go; the delay is the time between the first two makes of `13h` in the trace, the period the mean of the gaps between the makes after that. First before any call, then after `MODE CON RATE=1 DELAY=4` and after `MODE CON RATE=32 DELAY=1`. Each `MODE` is followed by the driver's log line.

| Setting | Build, system | The driver's line | Delay, ms | Period, ms (least to most) | Makes in 3 s | Characters on the screen |
|---|---|---|---|---|---|---|
| None yet | this build, MS-DOS 6.22 | none | 499.1 | 33.0 (31.4 to 33.7) | 77 | 77 |
| `RATE=1 DELAY=4` | this build, MS-DOS 6.22 | `typematic BX=031f from INT 16h 0305h: delay 1000 ms, 2 a second, given to the core` | 1000.1 | 500.2 (499.6 to 500.8) | 6 | 6 |
| `RATE=32 DELAY=1` | this build, MS-DOS 6.22 | `typematic BX=0000 ...: delay 250 ms, 30 a second` | 250.0 | 33.0 (32.0 to 34.0) | 85 | 85 |
| None yet | this build, FreeDOS 1.4 | none | 498.0 | 33.0 (31.9 to 34.2) | 77 | 77 |
| `RATE=1 DELAY=4` | this build, FreeDOS 1.4 | `BX=031f`: 1000 ms, 2 a second | 999.5 | 500.2 (499.8 to 500.8) | 6 | 6 |
| `RATE=32 DELAY=1` | this build, FreeDOS 1.4 | `BX=0000`: 250 ms, 30 a second | 250.0 | 33.2 (31.7 to 48.4) | 84 | 84 |
| None yet | the build before, MS-DOS 6.22 | none | 498.9 | 33.0 (32.0 to 34.1) | 77 | 77 |
| `RATE=1 DELAY=4` | the build before, MS-DOS 6.22 | none | 500.3 | 33.1 (32.0 to 43.5) | 77 | 77 |
| `RATE=32 DELAY=1` | the build before, MS-DOS 6.22 | none | 500.5 | 33.0 (32.0 to 35.4) | 77 | 77 |

| Configuration | Checks |
|---|---|
| MS-DOS 6.22, this build | 13 of 13 |
| FreeDOS 1.4, this build | 13 of 13 |
| MS-DOS 6.22, the build before (`--expect-fixed`) | 13 of 13 (its checks are the measure's: the default after both calls, no line from the driver) |

What the readings show:

- **`MODE CON RATE= DELAY=` changes a USB keyboard's repeat now,** on both systems: `RATE=1 DELAY=4` gives a first repeat after 1 s and then one every 500 ms; `RATE=32 DELAY=1` a first repeat after 250 ms and then one every 33 ms. Before any call the core's 500 ms and 30 a second hold, as the maintainers' answer has it. With the build before, every setting gave the default.
- **Both systems' `MODE` make the call as the record has it:** BX `031Fh` for `RATE=1 DELAY=4` and `0000h` for `RATE=32 DELAY=1`, so `RATE=r` is BL `32 - r` and `DELAY=d` is BH `d - 1`, in MS-DOS 6.22's `MODE` and in FreeDOS 1.4's.
- **At the prompt the repeat keeps the rate asked for:** DOS waits for a key through INT 28h there, which polls the driver often. In a program that polls only by the timer tick it is held to about 18 a second, as the SysRq reading above shows; the setting is not read there by this record.
- **SeaBIOS does not pass the setting to the PS/2 keyboard:** the trace holds no command `F3h` to the keyboard after either `MODE`, with this build or the build before. The PS/2 keyboard's own repeat was not read.
- **The whole-number rate:** the two settings read are whole rates (2 and 30 a second); a setting between them is rounded to the nearest whole rate (record 0003, section 3.2), which `keymodel` checks for every value and no reading here does.

## What was not read

- A machine, and a BIOS other than SeaBIOS: in particular one that keeps SysRq's state and calls INT 15h function `85h` once a press.
- OHCI, EHCI and xHCI: the change is in the key translation and the INT 16h hook, not in a controller's path; not read on them.
- Ctrl or Shift with Print Screen, which this change leaves as WINUSB sends them.
- A program that reads the setting back (INT 16h `AX=0306h`, which some BIOSes answer): the driver does not answer it, and what SeaBIOS answers was not read.
- Two USB keyboards; a keyboard in report protocol; WINUSB 1.2 itself.

## Evidence kept

Each run's screens, port `E9h` log, keyboard controller trace with times, QEMU command line and `result.json` were kept outside the repository with the guests.
