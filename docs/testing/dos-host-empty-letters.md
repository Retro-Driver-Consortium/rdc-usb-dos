# Empty drive letters hidden from DOS, read in QEMU

Design record 0002, section 4.9 (roadmap task 3.2; the roadmap's question 78): WINUSB's `cds_sync`, arrived by the range map, makes the letter of a reserved unit with no disk an invalid drive for DOS and a drive again when a disk comes. **Every reading here is an emulator reading, in QEMU, each configuration read once.** No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `2fd8663`, the commit that brings the lines: `RDCUDOS.SYS` 22,576 bytes, SHA-256 `a4674b69758935e95e49b218f27e345101455ad7bccdf02b9b6bd0c2dade32ae` (22,160 before), its resident part 9,707 bytes (9,303 before, 404 more); `RDCUCORE.BIN` unchanged, 120,520 bytes, `a49628722325e0d7ff3f34eb59b8ee37f839120aa9866d59405b2adedc5a29f1`; by `scripts\build.ps1 -Target src`, no warning. The ranges check 0 failures (294 ranges, 133 edits), the arrival check 0 differences, the self-tests 0 failures |
| The build before, for the measure | `dev` at `f7ddf74`: `RDCUDOS.SYS` `42c1d7476334abbd0b8a62e32a20e18d88624d7579abb308b09d4ac13caa242b`, the same `RDCUCORE.BIN` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test scripts | `tests/dos-host/readrun.py --scenario empty` (new), `--scenario win`, `stor`, `nomsc`, `usbboot`; `tests/dos-host/hostrun.py --part 5` |

QEMU 11.1.0, its SeaBIOS, on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32` (16 MB for the Windows guests); a `usb-kbd` on which every command is typed, `usb-storage` sticks of 32 MB with a FAT16 volume.

## What the scenario does

`--scenario empty`, with `/R:3` (three reserved letters) unless said: a stick the BIOS numbered at boot (DOS's `D:`, served through INT 13h; the driver's letters are then `E:`, `F:`, `G:`), or none (`--no-boot-stick`; the driver's letters `D:`, `E:`, `F:`). `DIR` of every one of those letters, four times: with no stick in the driver's units; with a stick plugged in; after it is unplugged; after it is plugged in again. A `DIR` is "listed" where it names the volume, "invalid" where DOS knows no such drive (MS-DOS: `Invalid drive specification`; FreeDOS's shell: `File not found. - 'e:'`, with no volume named), and "critical" where DOS asks Abort, Retry, Fail.

## The reserved letters

| System, controller, memory | Sticks | No stick in the units | A stick plugged in | Unplugged | Plugged in again | Checks |
|---|---|---|---|---|---|---|
| MS-DOS 6.22, `piix3-usb-uhci` | one at boot | `D:` listed; `E:`, `F:`, `G:` invalid | `E:` listed; `F:`, `G:` invalid | `E:` invalid again | `E:` again, listed | 17 of 17 |
| MS-DOS 6.22, `piix3-usb-uhci` | none at boot | `D:`, `E:`, `F:` invalid | `D:` listed; `E:`, `F:` invalid | `D:` invalid again | `D:` again, listed | 16 of 16 |
| MS-DOS 6.22, `qemu-xhci` | one at boot | as the first row | the same | the same | the same | 17 of 17 |
| MS-DOS 6.22, `usb-ehci`, a VCPI server, the driver loaded high | one at boot | the same | the same | the same | the same | 17 of 17 |
| MS-DOS 6.22, `piix3-usb-uhci`, no `/R:n` (two letters) | one at boot | `D:` listed; `E:`, `F:` invalid | `E:` listed; `F:` invalid | `E:` invalid again | `E:` again, listed | 17 of 17 |
| FreeDOS 1.4, `qemu-xhci` | one at boot | `D:` listed; `E:`, `F:`, `G:` invalid (`File not found. - 'e:'`) | `E:` listed; `F:`, `G:` invalid | `E:` invalid again | `E:` again, listed | 17 of 17 |
| FreeDOS 1.4, `piix3-usb-uhci` | none at boot | `D:`, `E:`, `F:` invalid | `D:` listed | `D:` invalid again | `D:` again, listed | 16 of 16 |
| FreeDOS 1.4, `piix3-usb-uhci`, a VCPI server | one at boot | as the row for `qemu-xhci` | the same | the same | the same | 17 of 17 |

**The measure, the build before,** the first row's and the sixth's configurations: each empty letter is "critical": on MS-DOS `Not ready reading drive E`, `Abort, Retry, Fail?`; on FreeDOS `Error reading from drive E: DOS area: drive not ready`, `(A)bort, (I)gnore, (R)etry, (F)ail?`; 13 of 17 checks in each, the four that ask for an invalid drive failing.

## Windows 2.03 and 1.04

`--scenario win` with its built-in steps, `piix3-usb-uhci`, the USB mouse plugged in at the prompt; the first stick is the BIOS's `D:`, the second is plugged in before Windows and gets `E:`, and the driver's second letter, `F:`, has no disk.

| | Windows 2.03 | Windows 1.04 | Before (`dos-host-windows-1-2.md`) |
|---|---|---|---|
| The drives in the MS-DOS Executive | `A C D E` | `A C D E` | `A C D E F`, the last answering `Cannot read from drive F:` |
| The rest of the steps (the keyboard, the sticks' files, Notepad and a file saved to the stick in 2.03, the wheel, leaving Windows) | as before, 14 of 14 | as before, 14 of 14 | |

**A stick unplugged and plugged in while Windows 2.03 runs,** read afterwards on the build of `b8ff552` (`RDCUDOS.SYS` `2642869247b26339169272892c7bc2d5da03ff9c176a02b31ae980356a19eb21`, the same lines of `rdcucds.inc`), `piix3-usb-uhci`, by hand with the steps of `--scenario win`: the second stick (`E:`) unplugged through QMP, the picture unchanged until the MS-DOS Executive draws its drives again; after Ctrl+C the drives are `A C D`, and Ctrl+E does nothing; the stick plugged in again (the driver's log: `disk1 part 0 -> E:`), and after Ctrl+C and Ctrl+E the drives are `A C D E` and the stick's file is listed. In Windows 1.04 this was not read.

## The earlier storage readings, made again

The walk runs at every timer tick beside DOS's own use of its structures.

| Reading | Configuration | Checks |
|---|---|---|
| `hostrun.py --part 5`, the main scenario: a stick the BIOS numbered and one plugged in, files of 1 KB, 64 KB and 8 MB copied both ways and compared, `CHKDSK`, a warm restart | MS-DOS 6.22, `piix3-usb-uhci`; FreeDOS 1.4, `qemu-xhci` | 52 of 52; 52 of 52 |
| `--part 5`, two sticks with the same first sector | MS-DOS 6.22 with a VCPI server, `piix3-usb-uhci` | 26 of 26 |
| `--part 5`, a stick unplugged during a read and during a write: DOS's critical error for each, the stick plugged in again and read | MS-DOS 6.22 and FreeDOS 1.4, `piix3-usb-uhci` | 22 of 22; 22 of 22. On `usb-ehci` (MS-DOS 6.22) both copies had ended before the unplug, as the fourth milestone's record has it for the read (20 of 22) |
| `readrun.py --scenario stor`, a stick given its letter again in another port | MS-DOS 6.22, `piix3-usb-uhci` | 15 of 15 |
| `--scenario stor`, a stick with a primary and two logical drives, `/R:4` | FreeDOS 1.4, `qemu-xhci` | 16 of 16 |
| `--scenario nomsc` | MS-DOS 6.22, `piix3-usb-uhci` | 13 of 13; the reserved letter now answers `Invalid drive specification` where it answered "not ready" (`dos-host-switches.md`); the BIOS's letter fails as before |
| `--scenario usbboot`, DOS started from the BIOS's USB disk | MS-DOS 6.22, `qemu-xhci` | 22 of 22 |

## What the readings show

- **An empty reserved letter is no drive to DOS.** `DIR` of it ends at once with `Invalid drive specification` (FreeDOS: `File not found`), with no critical error to answer, where the build before asked Abort, Retry, Fail.
- **A stick plugged in makes its letter a drive from the next tick,** and unplugging it hides the letter again; plugged in again it gets the same letter. A stick the BIOS numbered keeps its letter throughout: its unit is fixed, and DOS's own letter for it is not the driver's.
- **Loaded high and under a VCPI server** the walk reads the same structures and does the same.
- **In Windows 1.04 and 2.03 the empty letter has no icon** in the MS-DOS Executive, where it had one that could not be read.
- **With `/NOMSC`** the reserved letters, which stay empty, are invalid drives too: the user page's "still there and empty" becomes "hidden".
- The line at loading still names every reserved letter (`RDCUDOS: drives E: F: G:`), hidden or not: the roadmap's question 78, option (c).

## What was not read

- A machine; MS-DOS 5.0, 7.x and 8.0, PC DOS, DR-DOS; DOS 3.x's smaller structure (the driver does not carry DOS before 5.0).
- A program's current directory on a letter when its stick is unplugged; a letter another driver took meanwhile (MSCDEX, SUBST, a network), which WINUSB's lines leave alone and mark taken.
- A program that walks every drive (an installer, a file manager); the same letters under Windows 3.x.
- `LASTDRIVE` below the driver's letters.

## The files

Each run's screens, port `E9h` log, QEMU command line and `result.json` were kept outside the repository with the guests.
