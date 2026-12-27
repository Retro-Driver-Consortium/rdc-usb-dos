# Leaving the USB boot disk's controller by EDD 3.0, read in QEMU

Design record 0002, section 4.12's option (b), and design record 0008, section 10.10 (roadmap task 1.11, questions 945 to 947). When the BIOS did not read sector 0 of disk `80h` into the driver's memory and DOS started from a hard disk, a usable EDD 3.0 path for a USB disk on PCI lets the driver leave the named controller and its EHCI group to the BIOS and take the rest. The driver leaves every controller with the BIOS and declines installation if the path is absent, names no controller it serves, or the controller table overflows. **Every guest reading here is a single emulator reading.** The two MS-DOS high-load attempts ended before the driver banner.

## What was run

`wt/dos111` at `640d534bdd4f2de3e7d045e102068ceeac5ce51a`, rdc-usb-core `d3d0edf6` (host contract 0.38) and rdc-usb-class-drivers `b0a6d004`. The driver hashes are in each result below. The DOS tool `RDCUTRDO.EXE` staged with the driver was byte-identical to the copy from the whole build (SHA-256 `04228fc5cc7c0de9f03b2389abefb81d423e98edcb571254cec4be89758fc0e6`).

QEMU 11.1.0 with SeaBIOS 1.17.0 (`b52ca86e094d`), TCG, `-machine pc,usb=off -cpu pentium -m 32`. DOS started from SeaBIOS's USB disk `80h` on EHCI. In L1 to L5 there was an xHCI beside it, with a stick plugged in after boot in the cases where xHCI started. L3 used the ICH9 EHCI and its three UHCI companions.

- L1 to L5 used `tests/dos-host/readrun.py --scenario bootpath`. `FAILBIOS.SYS` (`tests/dos-host/failbios.asm`) is a test driver beneath `RDCUDOS.SYS`, loaded first in `CONFIG.SYS`. With `U` it fails the driver's read of sector 0 of disk `80h`. With `E=hhhh` it supplies a checksummed EDD 3.0 PCI USB device path for the given PCI location. L2 used only `E=0028`, so the sector read was left to the BIOS and memory-manager configuration.
- L6 used `tests/dos-host/readrun.py --scenario usbboot --hc ehci` with SeaBIOS's own answer and no test driver. The DOS prompt and file checks passed on both systems, with both outcomes repeated after Ctrl+Alt+Del.

## What was read

| Leg | Queue job | System | Checks passed (exit) | What was observed | RDCUDOS.SYS SHA-256 | RDCUCORE.BIN SHA-256 |
|---|---|---|---|---|---|---|
| L1 | `q-dos111-l1-msdos622` | MS-DOS 6.22 | Pass 31/31 (0) | EHCI `00:05.0` left, xHCI `00:06.0` served | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |
| L1 | `q-dos111-l1-fd14-r2` | FreeDOS 1.4 | Pass 31/31 (0) | EHCI `00:05.0` left, xHCI `00:06.0` served | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |
| L2 | `q-dos111-l2-fd14` | FreeDOS 1.4 | Pass 31/31 (0) | JEMM386 high load, the BIOS itself did not read sector 0 (driver at `CD0Ah`, no `U`), same controller result as L1 | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |
| L2 | `q-dos111-l2-msdos622` | MS-DOS 6.22 | Fail 5/9 (1) | EMM386 high load, stalled before the banner | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |
| L2 | `q-dos111-l2-msdos622-r2` | MS-DOS 6.22 | Fail 5/9 (1) | EMM386 high load, SMM off, same stall | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |
| L3 | `q-dos111-l3-msdos622` | MS-DOS 6.22 | Pass 31/31 (0) | EHCI `00:1d.7` and UHCI `00:1d.0` to `00:1d.2` left, xHCI `00:06.0` served | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |
| L3 | `q-dos111-l3-fd14` | FreeDOS 1.4 | Pass 31/31 (0) | EHCI `00:1d.7` and UHCI `00:1d.0` to `00:1d.2` left, xHCI `00:06.0` served | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |
| L4 | `q-dos111-l4-msdos622` | MS-DOS 6.22 | Pass 21/21 (0) | Path names no served controller, worker gives its fallback, driver declines installation | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |
| L4 | `q-dos111-l4-fd14` | FreeDOS 1.4 | Pass 21/21 (0) | Path names no served controller, worker gives its fallback, driver declines installation | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |
| L5 | `q-dos111-l5-msdos622` | MS-DOS 6.22 | Pass 21/21 (0) | No path, shell leaves all controllers, driver declines installation | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |
| L5 | `q-dos111-l5-fd14` | FreeDOS 1.4 | Pass 21/21 (0) | No path, shell leaves all controllers, driver declines installation | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |
| L6 | `q-dos111-l6-fd14` | FreeDOS 1.4 | Pass 27/27 (0) | JEMM386 high load, SeaBIOS fallback and `DEVICE=` hint, driver declines installation | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |
| L6 | `q-dos111-l6-msdos622` | MS-DOS 6.22 | Pass 24/24 (0) | HIMEM alone, EHCI `00:03.0` taken and disk `80h` served | `907a87e0078d287d20cd7fafc2999da8af7392d7eeb5f3a7f0586a3d3ed4c9cd` | `4b4bb1325316a09ba13ea44664f8ed5265a80e0286465531a34efac7abb0d25a` |

L1, L2 on FreeDOS and L3 checked the messages on the screen and in the port `E9h` log, the controller states in `RDCUTRDO /H`, and files copied and compared on the boot disk and through the driver on the xHCI stick. The boot disk stayed with the BIOS. After Ctrl+Alt+Del the same controllers were left again and the written file still matched. In L4 (`U E=0048`) and L5 (`U` alone), no controller started. DOS reached its prompt with the BIOS serving the boot disk, and the file checks passed. L5 printed the no-path lines without the high-load `DEVICE=` hint. L6 on FreeDOS kept the disk with the BIOS on both boots. L6 on MS-DOS matched and served disk `80h` through the driver on both boots.

The first FreeDOS L1 job, `q-dos111-l1-fd14` (exit 1), stopped at a Python indentation error in the wrapper before QEMU. The corrected wrapper ran `q-dos111-l1-fd14-r2`.

## The changed EDD lines and table-overflow guard

Six single emulator readings of `88a65753`. QEMU 11.1.0 with SeaBIOS 1.17.0 (`b52ca86e094d`), with the same machine and CPU as above and a qcow2 overlay for each DOS base. DOS started from the BIOS's USB disk `80h` on EHCI `00:05.0`, with xHCI `00:06.0` beside it. All six used `tests/dos-host/readrun.py --scenario bootpath --mem raw --unread-fake`, with `FAILBIOS.SYS` loaded beneath `RDCUDOS.SYS` in `CONFIG.SYS`.

The staged binaries and their SHA-256 prefixes were `RDCUDOS.SYS` `82f23aa5`, `RDCUCORE.BIN` `1967b501` and `RDCUTRDO.EXE` `04228fc5`. Each job's `FAILBIOS.SYS` had SHA-256 prefix `c0e2b2ed`.

| Leg | Queue job | System | Checks passed (exit) | What was observed |
|---|---|---|---|---|
| a | `q-dosnext-a-msdos622` | MS-DOS 6.22 | Pass 30/30 (0) | EHCI left to the BIOS, xHCI served, stick at `D:` read and written |
| a | `q-dosnext-a-fd14` | FreeDOS 1.4 | Pass 30/30 (0) | EHCI left to the BIOS, xHCI served, stick at `D:` read and written |
| b | `q-dosnext-b-msdos622` | MS-DOS 6.22 | Pass 20/20 (0) | EDD line, then unmatched-controller line, driver declined installation |
| b | `q-dosnext-b-fd14` | FreeDOS 1.4 | Pass 20/20 (0) | EDD line, then unmatched-controller line, driver declined installation |
| c | `q-dosnext-c-msdos622` | MS-DOS 6.22 | Pass 21/21 (0) | 33 USB PCI functions, EDD line then table-full line, driver declined installation |
| c | `q-dosnext-c-fd14` | FreeDOS 1.4 | Pass 21/21 (0) | 33 USB PCI functions, EDD line then table-full line, driver declined installation |

In all six readings the screen and port `E9h` log showed the shell's changed EDD line ending in `the BIOS names its controller by EDD 3.0`. In leg a (`U E=0028`), `RDCUTRDO /H` showed EHCI left to the BIOS and xHCI served. After Ctrl+Alt+Del the same split was observed again and the boot disk copy still matched. The copies on the boot disk and the xHCI stick passed their byte checks.

In leg b (`U E=0048`), the worker logged that the BIOS named no USB controller for the boot disk. Leg c (`U E=0028`, `--boot-overflow`) added 31 `pci-ohci` functions in slots `0a` through `0d` to exceed the 32-entry ownership table. QMP `query-pci` listed all 33 USB functions and the driver's IRQ scan listed eight with 25 more. On the screen and in the log, the EDD line came before `more USB controllers than the table holds: the USB controllers are left to the BIOS`, then `RDCUDOS: not installed`. In legs b and c, no controller started, the xHCI stick received no drive letter, and DOS reached its prompt with the BIOS boot disk still usable. The boot disk copies passed their byte checks.

## The MS-DOS HMA control

The MS-DOS 6.22 read through the HMA under EMM386 and `DEVICEHIGH=` remains unread. Both L2 attempts stopped in `CONFIG.SYS` after HIMEM and `FAILBIOS` mode 16, before the RDCUDOS banner, with an empty port `E9h` log. The prompt and banner checks failed and the two host checks of the files that DOS would have written could not run. The retry disabled SMM and waited 120 seconds for the prompt. Neither attempt reached the controller decision. Legs a to c used the raw switch with the test driver forcing the failed read.

The stall matches the SeaBIOS USB-boot startup failure in [the earlier USB-boot record](dos-host-usb-boot.md). The earlier USB-boot record also saw the stall with DOS's own `ANSI.SYS` loaded high. The firmware mechanism for this USB-boot case remains undetermined. A machine whose BIOS supplies the path would add evidence (maintainers, question 432, D63).

## The timer call during INIT

The timer entry cannot start the worker between image INIT and the setting of `RDCU_HCSW_BOOT`. The disk probes enter the timer entry with `RDCU_TA_BIOS`, whose branch in `src/dos/rdcuusbc.c` returns before `work_run`. In `src/dos/rdcuinit.inc`, `rdcu_bootdisk` sets the flag on the named-controller path before `rdcu_usbboot` issues `RDCU_TA_BOOT`. The IRQ0 handler counts and chains during INIT. `polls_on` admits IRQ0 polling when INIT ends (`src/dos/rdcudos.asm`).

In the first MS-DOS L1 boot, `e9.log` shows the self-test passed (line 12), the USB EDD 3.0 path (16), the failed sector 0 read (17), the shell's decision printed after setting the flag (19), the worker start (20), EHCI left (30-31), and xHCI started (33, shown on the screen at 35). This run records the order of the decision and worker start. Individual IRQ0 arrivals were not sampled.

## Evidence kept

The queue job records and each QEMU run's `result.json`, screens, port `E9h` log, QEMU command line and SeaBIOS log were kept outside this repository.
