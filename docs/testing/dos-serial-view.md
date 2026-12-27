# DOS USB serial port view (record 0047)

## Host

The host model in `tests/dostool/serptest.c` exercises the real command
parser, formatter and request setup against fake installation and INT
2Fh answers. Both build scripts run it and the altered copies generated
by `serpalter.py`, then check the linked EXE's file, stack and retained
memory budgets.

## Guest readings

The two FT232 emulator readings were repeated on the rebased build with
the same results. Each system and controller pair had one run on the
rebased build. Both ran in raw mode with
`tests/dos-host/serrun.py --view` and the matched interface 0.10 driver pair.
Both logs name the same `qemu-system-i386.exe` used in
[the generic-transfer readings](dos-host-generic-transfers.md#emulator-readings).
That build is QEMU 11.1.2 from the usb4-emu QEMU tree at commit
`7a1ff11a2c6bdc4f31e148b3c2d464b53c6550c4`, with the two patches in
`tests/qemu/patches` applied. Its executable has SHA-256
`4efad65f1795bc514117783c527118ad081768f30b0a3fbd8b90762967dddd0d`.

The files came from the full `scripts/build.ps1 -Target src` build with
`DOSJ=16`, after rebasing onto dev with the DOS UAS slice S3 merged.
The build exited 0 and logged 90 host-check pass lines. It used
rdc-usb-core at `4e47f1d4a81e9598a5a4fa51260c653f34571be5`
and rdc-usb-function-drivers at `29197a025e7df57632920facd8128fc084bcadb1`.
Both guest logs matched the build's SHA-256 entries for the shell,
release core and serial tool.

| Build output | Bytes | SHA-256 |
|---|---:|---|
| `RDCUDOS.SYS` | 57,312 | `268902f3b3e96c7d3fcb3b4d28ec7f0ba91dfc3fefa3c3c60f2f9cd43644bd2d` |
| Release `RDCUCORE.BIN` | 1,050,880 | `9a8b8a7d2cc4099449b0298a82dbd06261bd1eba37762dbb62f7d7d139fd352b` |
| Test `RDCUCORE.BIN` | 1,052,944 | `83921341f027ae9e99fab0b83f9bba0057c4ea3e25029da462c160dbcde63e5d` |
| `RDCUSERP.EXE` | 13,566 | `a9ef83decbe767155e67d55d69cb22cf83738ad10ecf279333b0a2ed63a9a9d2` |

| Observation | MS-DOS 6.22 on xHCI | FreeDOS 1.4 on UHCI |
|---|---|---|
| Guest job | `dosr2a-view-msdos622-xhci-r3` | `dosr2a-view-fd14-uhci-r3` |
| Attachment | FTDI FT232, first USB serial slot, COM2, VID:PID `0403:6001` | FTDI FT232, first USB serial slot, COM2, VID:PID `0403:6001` |
| Initial list | COM2 present, open, FOSSIL at 9600 bps. COM3 empty, closed, BIOS at 9600 bps | COM2 present, open, FOSSIL at 9600 bps. COM3 empty, closed, BIOS at 9600 bps |
| Set COM2 to 115200 | `COM2 configured rate: 115200 bps (takes effect when the port is next updated).` | `COM2 configured rate: 115200 bps (takes effect when the port is next updated).` |
| INT 14h function 03h | `AX 6018 CF=0`, CTS asserted and transmitter empty | `AX 6018 CF=0`, CTS asserted and transmitter empty |
| FOSSIL function 1Bh | `INFO E3`, still 9600 8N1 | `INFO E3`, still 9600 8N1 |
| List after status and information calls | COM2 still present, open, FOSSIL with the 115200 bps override | COM2 still present, open, FOSSIL with the 115200 bps override |
| INT 14h function 00h and final list | `AX 6018 CF=0`. Override cancelled. COM2 present, open, FOSSIL at 4800 bps | `AX 6018 CF=0`. Override cancelled. COM2 present, open, FOSSIL at 4800 bps |
| DOS command exits | All eight exit 0 | All eight exit 0 |
| Job result | 22 of 22 checks, exit 0 | 22 of 22 checks, exit 0 |
| QEMU `usb_serial_set_baud` rates in order | 9600, 115384, 4800 | 9600, 115384, 4800 |

COM3 stayed empty and closed in BIOS mode at 9600 bps in both readings.
On both legs, QEMU decoded the FT232 divisor as 115384 bps for the
115200 bps request because of bridge divisor rounding, as allowed by
design record 0047, section 6.

The first submissions, `dosr2a-view-msdos622-xhci` and
`dosr2a-view-fd14-uhci`, each passed every behaviour check but exited 1
with 14 of 22 checks. DOS ECHO left a trailing space in `EXIT 0 `, and the
rig compared it with `EXIT 0`. The earlier successful runs and the repeats above use the corrected
comparison in `serrun.py`, which strips trailing whitespace.

### Serving-guest FNINFO

Job `dosr2a-view-fn-ms-vcpi-r3` was a single QEMU reading on MS-DOS 6.22
with UHCI. `tests/dos-host/fnrun.py --mem vcpi` used the default interface
0.10 shell and release core from the rebased build above, with matching
SHA-256 values. The job exited 0.

| Probe | Observed reply |
|---|---|
| Installation and INFO version | Installation `DX=000A` and public block `version=000A`. INFO with 108 bytes gave `AX=0000 status=0000 retlen=108` and `version=000A`. INFO with four bytes gave `AX=0000 status=0000 retlen=4` and version word `000Ah` (returned bytes `0A 00 00 04`). |
| Native `0080h` (PORTS) | `AX=0000 status=0000 retlen=64` |
| Native `0081h` (RATE) | `AX=0000 status=0000 retlen=9600` for the slot selected from the first PORTS row |
| Native `0082h` through `008Fh` | Each gave `AX=0001 status=0001 retlen=0` (BADFN). |
| `D4h` compatibility entry, `0080h`, `0081h` and `0082h` | Each gave `AX=0001 status=0001 retlen=0` (BADFN). |

### Guest readings still owed under task 14.8-R2

The same serving-guest FNINFO run on the API 0.8 comparison pair is
owed. A build with `RDCU_API_V09=0` has yet to be made. The FreeDOS
FNINFO readings are also owed.

Other controllers have no reading. The Windows 3.x `COMM.DRV` and VCOMM
line writers were not built and have no reading. Retention of the override
across APM suspend and resume and across Windows hand-over and return was
read in the host model only. Those guest readings are still owed.
