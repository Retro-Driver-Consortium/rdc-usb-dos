# 0006 - In the MS-DOS mode Windows 98 SE restarts into, the driver serves nothing

**State:** changed and read; cause read, the fix taken for the work (design record 0002, section 4.24; the roadmap's question 174, open to the maintainers) merged into `dev` and read on UHCI and xHCI (`docs/testing/dos-host-in13-windows98.md`). Seen in QEMU only (emulator readings, `docs/testing/dos-host-dos-modes.md` and `docs/testing/dos-host-in13-windows98.md`). What is read below is kept apart from what is not established.

## What was observed

MS-DOS 7.1 of an installed Windows 98 SE (4.10.2222), `RDCUDOS.SYS` in its `CONFIG.SYS` after `HIMEM.SYS`, `MSDOS.SYS` set to stop at the prompt (`BootGUI=0`), a USB keyboard and a 32 MB stick on QEMU's `piix3-usb-uhci`; `tests/dos-host/readrun.py --scenario dosmode`.

- At MS-DOS's prompt before Windows the driver serves: a line typed on the USB keyboard, the stick plugged in and given `D:`, a file written to it.
- `WIN` typed: at INT 2Fh `1605h` the controllers are handed over as on Windows 3.1 and Windows 95 (the UHCI halted, status `0020`, PCI command `0107`), and Windows 98 starts.
- Windows ended into MS-DOS mode by its Shut Down box ("Restart in MS-DOS mode"): `1606h` comes, the driver asks the start (`dos: apm: the start asked`; the UHCI's I/O BAR, which Windows left reading `00000001`, written back to `0000C001`, the PCI command register written back to `0103`; `shell: Windows ended: the USB controllers started afresh`). From then on nothing: no timer pass of the driver's (no `figures` line), the start not carried out, the USB keyboard not found again, no key event from it, the stick given no letter. `DIR D:` and the copies fail. The PS/2 keyboard works.
- `EXIT` typed: Windows starts again; at its `1605h` the stop is asked while the start is still owed (`the stop asked during the start: made once the start has ended`), and the start is carried out then, inside the broadcast (`start 1: 1 controller(s) started again in 346519 ms`), immediately followed by the stop and the hand-over.

## What was read about the cause

`tests/dos-host/vecs.asm` (`VECS.COM`), typed on the PS/2 keyboard before Windows and in MS-DOS mode, printed the vectors the driver hooks and the driver's byte `in13` (the nesting count of BIOS disk calls, `src/dos/rdcudos.asm`, at offset `0E45h` in the build read, from NASM's listing):

| | INT 08h | INT 13h | INT 16h | INT 28h | INT 2Fh | InDOS | `in13` |
|---|---|---|---|---|---|---|---|
| MS-DOS's prompt before Windows | `0914:001F` | `0646:0148` | `0292:0D4A` | `0292:0D2D` | `09E5:01CC` | `00` | `00` |
| MS-DOS mode after Windows | `0914:001F` | `0BB0:0440` | `0292:0D4A` | `0292:0D2D` | `0BB0:03F6` | `00` | `01` |

**Observed.** The driver is at segment `0292h`. The vectors it hooks read the same values before Windows and in MS-DOS mode, except INT 13h's and INT 2Fh's, which in MS-DOS mode point into another segment (`0BB0h`); that the chains below those values still reach the driver's handlers was not read. `in13` is 0 before Windows and 1 in MS-DOS mode. With `in13` not 0 the driver's three entries stand aside by their code: the timer's (`dos_safe`), DOS's idle call (`int28`) and the keyboard BIOS's (`poll16`); this agrees with the log, which has no pass of the driver's after `1606h`. So the start asked at `1606h` is not made until the next `1605h` runs it from the broadcast, where `in13` is not asked. On Windows 98 SE another handler (segment `0646h`) is above the driver on INT 13h before Windows (`MSDOS.SYS` has `DoubleBuffer=1`); on Windows 95 OSR2, where the start after Windows is made and `in13` reads 0 in MS-DOS mode, INT 13h's vector before Windows is the driver's own.

**Not established; possible causes.** The counting stub (`int13`) increments `in13`, makes a far call to the handler below it and decrements `in13` unconditionally when that call returns. A count left at 1 therefore means one increment not matched by a return through the stub, by any of: an INT 13h call entered through the stub that never returned to it (Windows switching away inside it and not resuming it); the stub entered again by a caller while an earlier entry had not returned, one of the two not coming back; a handler below the stub leaving it otherwise than by returning to its far call; or the double-buffering handler above it taking part in any of these. None of them was read in that reading; the next section reads the first of them.
Which of these it is, and what owns the segment `0BB0h`, was not read.

## On what

QEMU 11.1.0 with SeaBIOS, TCG, `-cpu pentium -m 64`; the Windows 98 SE CD attached for Windows' own files. The build is named in `docs/testing/dos-host-dos-modes.md`. Windows 95 OSR2's MS-DOS mode is read in the same record.

## The call that does not return (read with a trace)

A test build that writes every entry and exit of the counting stub to port `E9h` (`-DRDCU_TRACE13`, design record 0002, section 4.24; `docs/testing/dos-host-in13-windows98.md`), on the same scenario: of 26,718 entries on Windows 98 SE, 26,716 came back through the stub. The two that did not are one call, made once at each start of Windows while Windows runs:

```
T13+ n=00 ax=0301 dx=0000 at=FCB2:2FF7 ss=13BC:0240
```

INT 13h function `03h` (write one sector) for BIOS drive `00h`, the first diskette drive, entered from `FCB2:2FF7`, a segment of Windows' own. No exit follows it; the next call runs with the count at 1, and after `EXIT` the same call raises it to 2. The stub (`src/dos/rdcudos.asm`, `int13`: the increment, the far call to the handler below, the decrement when that call returns) is not at fault as written: Windows 98 SE never lets this call return to it. On Windows 95 OSR2 (4,425 entries, all returned) no such call is made, which is why the fault was not seen there. What Windows does with the call below the stub was not traced.

## What is left

Design record 0002, section 4.24 puts the count back to 0 at `1606h` and holds the stub's decrement at 0 (its option (a)), with the other options; (a) is taken for the work under the maintainers' standing instruction, an independent review agreeing, not the maintainers' own choice (the roadmap's question 174). Read on branch `wt/i0006`: Windows 98 SE's MS-DOS mode served on UHCI and xHCI (30 of 30 checks each), Windows 95 OSR2 and Windows 3.1 as before. The branch is merged into `dev`, so the issue is no longer open; roadmap task 3.8 goes on as the record says.
