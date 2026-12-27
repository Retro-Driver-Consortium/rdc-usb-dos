# DOS settings file guest readings

Design record [0050](../design/0050-settings-file.md), sections 13 and 15.
These are planned QEMU emulator readings.

## What to run

From the repository root, supply the directory containing the DOS build's
`RDCUDOS.SYS` and `RDCUCORE.BIN`, clean DOS bases, and a new or empty run
directory outside the repository.

```text
python tests/dos-host/inileg.py --driver OUTDIR --run RUNDIR --base msdos622=DOS622.IMG --base fd14=FD14.IMG
```

Add `--base msdos71=DOS71.IMG` for the MS-DOS 7.1 leg. The runner reports a
skip if that base is omitted. Each system gets a separate run directory and
QMP port, starting at `--port 4910`. Use `--jobs 1` for serial execution.
The default controller is xHCI. Pass `--hc`, `--mem`, `--qemu` or `--nasm`
to select the controller, memory mode for the ordinary cases, or executable
paths.

`--scenario xhcirules` runs the two xHCI rules instead (`RdcUsbXhciPacketAlign`
and `RdcUsbXhciDoorbellReadback`, `/XPALIGN:n` and `/XDBREAD:n`), on xHCI only,
one fresh boot per case: no file and no switch, the file at 0, at 2, and at 7
and 4294967295, the switches at 2 over a file at 0, and `/NOINI` with
`/XPALIGN:1 /XDBREAD:2`. Each case checks the driver's setting lines (the
value and where it came from), the core's notes (a value above 2 read as 1,
and a rule off: 0, or 1 on QEMU's xHCI, which is not a listed controller), and
copies 384 KB to and from a stick on the controller and compares it. The core
puts its notes into the driver's log ring only, not on port E9h, so each case
saves the ring and its counts with `RDCUTRDO /X` before the copies; OUTDIR
must hold `RDCUTRDO.EXE` as well.

```text
python tests/dos-host/inileg.py --scenario xhcirules --driver OUTDIR --run RUNDIR --base msdos622=DOS622.IMG --base fd14=FD14.IMG
```

For one system, run the matrix directly.

```text
python tests/dos-host/readrun.py --scenario ini --driver OUTDIR --base DOS622.IMG --system msdos622 --run RUNDIR --hc xhci --mem raw
```

Each case starts from its own overlay. The settings file is written beside
the driver and read back on the host before boot. The no-file cases remove
any inherited copy from their overlays. The case reads port E9h as the
`log` scenario does. Each case keeps its screen captures, log and
`result.json`. The system directory holds the case results in its own
`result.json`, and the runner writes one `summary.json` for all systems.
A failed check gives a FAIL line and a nonzero exit.

## What to read

| Case | Expected evidence |
|---|---|
| none | File status `not found`. Every logged setting names its default. |
| untouched | The shipped `src/dos/rdcusbd.ini` has zero active settings and zero errors. Its per-setting lines match the no-file boot. |
| noini | `/NOINI` skips a file with active settings. The status says it was skipped and the per-setting lines match the no-file boot. |
| file | Drive reservation 3, xHCI command timeout 8000 ms and pointer speed 150 percent each name their file line. The startup screen identifies three reserved letters. `DIR` of the third gives the invalid-drive response used in the [empty letters reading](dos-host-empty-letters.md). |
| switches | `/R:3 /XHCITO:8000 /SPEED:150` gives the same values, each sourced to its switch. The file status is `not found`. |
| both | `/R:4` wins over the file's 3. The log names the switch and the overridden value. |
| bad | The log identifies the unknown key, out-of-range value, binary value and overlong line by line number. The three valid lines after them still apply and DOS reaches the prompt. |
| devicehigh | Every setting line in the shipped template is uncommented. DOS uses `DEVICEHIGH` with JEMM386 on FreeDOS or EMM386 on MS-DOS. The log gives an upper-memory segment and the expected file values and line numbers for three representative settings. Template diagnostics for empty lists and off flags are retained. |
| usbboot | DOS and the driver start from the USB disk with XMS alone. The driver reports serving BIOS disk 80h, logs the three file-sourced settings and DOS can list the file on C:. |

For an individual scenario, `--ini FILE` copies bytes verbatim as
`C:\RDCU\RDCUSBD.INI`. It can be combined with `--switches` and memory
modes supported by the selected scenario. With `usbboot`, the file is on
the boot USB disk. The matrix uses conventional memory for that case,
as documented in the [USB boot readings](dos-host-usb-boot.md).

For the separate Windows 3.1 enhanced-mode leg, use a Windows 3.1 base
with the enhanced-mode companion set up for the hand-over being read.
Supply an INI with `[RdcUsb]` and `RdcUsbDebugLevel=4`. Read the DOS
settings line and the companion's log for the merged level during hand-over.

```text
python tests/dos-host/readrun.py --scenario handover --system msdos622 --base WIN31.IMG --driver OUTDIR --run WINRUN --ini SETTINGS.INI
```

## Readings

| System | Result |
|---|---|
| MS-DOS 6.22 | TO BE READ |
| FreeDOS 1.4 | TO BE READ |
| MS-DOS 7.1 | TO BE READ |
| Windows 3.1 enhanced mode | TO BE READ |

The two xHCI rules (`--scenario xhcirules`), one emulator reading per system on
QEMU's `qemu-xhci`, with `--mem raw` (the XMS driver alone, `DOS=HIGH`) and the
driver and core image of the full build at `899a7cb1`:

| Case | Values given (packet align, doorbell read-back) | The core's notes | MS-DOS 6.22 | FreeDOS 1.4 |
|---|---|---|---|---|
| default | none | both rules off | pass | pass |
| file0 | 0, 0 by the file | both rules off | pass | pass |
| file2 | 2, 2 by the file | none | pass | pass |
| above2 | 7, 4294967295 by the file | both values read as 1; both rules off | pass | pass |
| switches | 2, 2 by the switches over 0, 0 in the file | none | pass | pass |
| noini | 1, 2 by the switches with `/NOINI` | packet align off | pass | pass |

A rule left on is not logged, so its reading is that the "off" note is absent
from a saved ring that holds both the settings file's line, logged before the
controller's start, and the line that says the controller started, and whose
counts give no record refused, given up or cleared. The stick is a
Bulk-Only disk; in every case 384 KB was copied to it and back and compared
equal. These readings do not cover UAS, a value of 1 on a listed Renesas
controller, or a real controller of any kind.

