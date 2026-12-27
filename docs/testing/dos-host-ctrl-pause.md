# Ctrl+Pause from a USB keyboard as WINUSB sends it, read in QEMU

The roadmap's question 84 (D53), which answers question 64 (design record 0003, question K3): the departure built with the keyboard, Pause with Ctrl held sent as Break (`E0 46 E0 C6`), is taken out, and WINUSB's bytes are sent. This record reads what Ctrl+Pause then does, at `PAUSE` and in a program, beside the PS/2 keyboard of the same machine. **Every reading here is an emulator reading, in QEMU, each configuration read once.** Roadmap task 2.2 is not ticked by it: the BIOS's wait at Pause is still unread.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-dec`, the changes of the roadmap's questions 82 to 84 together, by `scripts\build.ps1 -Target src`, no warning; the ranges check 0 failures, the arrival check 0 differences, the self-tests 0 failures. Two builds were read, with the same `RDCUDOS.SYS`, 23,584 bytes, `c8f8df87f52ba5393250ef798b3925005e662ec22d5bccee18f7cb062fe27e79`: the first with `RDCUCORE.BIN` 121,744 bytes, `0bdaa8fe2588f97eb0a4b2d6ceb9c144cd5e934d4fa425350d28b8e5dfe7c370`; the second, with record 0002 section 4.11 as committed (only `src/common/rdcublk.c` differs), `RDCUCORE.BIN` 121,824 bytes, `8e010bd24aac858159f525350b6b1c7678eabdd543ddcc138e1287b356a08fc1`. Each row says which. This change itself is in `src/common/rdcukey.c`: seven lines of `rdcu_key_event` fewer, and the range map's edit that held them shortened |
| The build before, the measure | `dev` at `02e0cea`: `RDCUDOS.SYS` 22,752 bytes, `2642869247b26339169272892c7bc2d5da03ff9c176a02b31ae980356a19eb21`; `RDCUCORE.BIN` 121,328 bytes, `db4630850d507f9018370be734594d7d2d4bdd526db2df5fbcdf47d5b8676942` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test script | `tests/dos-host/readrun.py --scenario brk` (new), and `tests/dos-host/kbtest.asm` (`KBT.COM`: `KBT D 9` prints a growing number a line through DOS for nine seconds, `KBT B 9` through the video BIOS) |

QEMU 11.1.0, its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`; a `usb-kbd` present at boot with a display of its own, so that a key goes to it alone, and the machine's PS/2 keyboard; on `qemu-xhci` QEMU is started with `smm=off` (`docs/testing/test-plan.md`). Each command is typed on the PS/2 keyboard; 2.5 s later the chord is pressed on one keyboard, and 2.5 s after that the screen is read. For the USB keyboard the bytes written to the keyboard controller as from the keyboard (command `D2h`) are taken from QEMU's trace.

## What was read

"Interrupted": `^C` on the screen and the command ended, without another key at `PAUSE`, before its nine seconds in a program. "Not interrupted": `PAUSE` went on waiting and ended at the next key; the program ran to its end.

| Chord | Where | The USB keyboard, this build | The USB keyboard, the build before | The PS/2 keyboard |
|---|---|---|---|---|
| Ctrl+Pause | `PAUSE` | **not interrupted** | interrupted | interrupted |
| Ctrl+Pause | a program printing through DOS | **not interrupted** | interrupted | interrupted |
| Ctrl+Pause | a program printing through the BIOS | not interrupted | not interrupted | not interrupted |
| Ctrl+Scroll Lock | `PAUSE` | not interrupted | not interrupted | not interrupted |
| Ctrl+Scroll Lock | a program printing through DOS | not interrupted | not interrupted | not interrupted |
| Ctrl+Scroll Lock | a program printing through the BIOS | not interrupted | not interrupted | not interrupted |

| The bytes written as from the keyboard | This build | The build before |
|---|---|---|
| Ctrl+Pause | `1D E1 1D 45 E1 9D C5 9D`: Pause's sequence between Ctrl's make and break, WINUSB's | `1D E0 46 E0 C6 9D`: Break |
| Ctrl+Scroll Lock | `1D 46 C6 9D` | the same |

| Configuration | The USB keyboard and the PS/2 keyboard as in the table | Checks |
|---|---|---|
| MS-DOS 6.22, `piix3-usb-uhci`, this build, the first | yes | 9 of 9 |
| MS-DOS 6.22, `piix3-usb-uhci`, this build, the second | yes | 9 of 9 |
| FreeDOS 1.4, `piix3-usb-uhci`, this build, the first | yes; with Ctrl+Scroll Lock on the PS/2 keyboard at `PAUSE` FreeDOS's shell showed `^C` after the key that ended `PAUSE` | 9 of 9 |
| FreeDOS 1.4, `qemu-xhci`, this build, the first | as on UHCI | 9 of 9 |
| MS-DOS 6.22, `piix3-usb-uhci`, the build before | the third column | 8 of 9: the check of WINUSB's bytes, as it must |

After the chords a line typed on the USB keyboard arrived whole, every key event in the log, in each run.

## What the readings show

- **Ctrl+Pause on a USB keyboard no longer interrupts.** With WINUSB's bytes the BIOS sees Pause's own sequence with Ctrl down; nothing reaches DOS as Break. `PAUSE` waits on and a program printing through DOS runs to its end, where the build before, and the PS/2 keyboard of the same machine, give `^C`. This is what the maintainers chose ("As WINUSB"), and it is the cost WINUSB's lines have: a USB keyboard has no key that interrupts a DOS program as Ctrl+Break does. Ctrl+C is as it was.
- **A program that prints through the BIOS is interrupted by neither keyboard,** on either build: DOS acts on Break only inside one of its own calls.
- **Ctrl+Scroll Lock is no Break in SeaBIOS** from either keyboard; the two keyboards do the same there.
- **Pause alone** is as `docs/testing/dos-host-hid-leftovers.md` read it: its sequence is sent whole and SeaBIOS does not wait at it.

## What was not read

- A machine, whose BIOS waits at Pause and may take Ctrl+Scroll Lock as Break.
- WINUSB 1.2 itself with these chords: its bytes are read from its lines (`hid.c` 73-95), not from a run of it.
- Windows 1 and 2, where a program's own keyboard handler reads the bytes.

## Evidence kept

Each run's screens, port `E9h` log, keyboard controller trace, QEMU command line and `result.json` were kept outside the repository with the guests.
