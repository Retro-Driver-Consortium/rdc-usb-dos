# The disk DOS started from not read through the BIOS: the controllers left to the BIOS, read in QEMU

Design record 0002, section 4.12 (the roadmap's question 82, part 1, D51, which answers question 73; issue 0002; roadmap task 3.5): when the BIOS did not read sector 0 of its disk `80h` into the driver's memory at INIT and DOS started from a hard disk, the driver takes no USB controller, says so and is not installed. This record reads FreeDOS 1.4 started from a USB disk with JEMM386 and the driver loaded high, the case of issue 0002, and the other configurations of `docs/testing/dos-host-usb-boot.md`, which must take the controller as before. **Every reading here is an emulator reading, in QEMU, each configuration read once.**

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-dec`, the changes of the roadmap's questions 82 to 84 together, by `scripts\build.ps1 -Target src`, no warning; the ranges check 0 failures, the arrival check 0 differences, the self-tests 0 failures. Two builds were read, with the same `RDCUDOS.SYS`, 23,584 bytes, `c8f8df87f52ba5393250ef798b3925005e662ec22d5bccee18f7cb062fe27e79`: the first with `RDCUCORE.BIN` 121,744 bytes, `0bdaa8fe2588f97eb0a4b2d6ceb9c144cd5e934d4fa425350d28b8e5dfe7c370`; the second, with record 0002 section 4.11 as committed (only `src/common/rdcublk.c` differs), `RDCUCORE.BIN` 121,824 bytes, `8e010bd24aac858159f525350b6b1c7678eabdd543ddcc138e1287b356a08fc1`. Each row says which. This change is in `src/dos/rdcuinit.inc`, the init part only |
| The build before, the measure | `dev` at `02e0cea`: `RDCUDOS.SYS` 22,752 bytes, `2642869247b26339169272892c7bc2d5da03ff9c176a02b31ae980356a19eb21`; `RDCUCORE.BIN` 121,328 bytes, `db4630850d507f9018370be734594d7d2d4bdd526db2df5fbcdf47d5b8676942` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test scripts | `tests/dos-host/readrun.py --scenario usbboot`, which now accepts either outcome and checks the one met: the controller taken and `80h` served, or the controllers left to the BIOS with the driver's lines and no controller started; `tests/dos-host/hostrun.py --part 5 --mem high` |

QEMU 11.1.0, its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`. The machine of `docs/testing/dos-host-usb-boot.md`: the guest's own disk on a `usb-storage` device, `bootindex=0`, no IDE disk; the same steps (the prompt, `DIR`, a copy compared, 64 KB written, `CHKDSK`, `DIR C:\ /S` into a file, `MEM`, Ctrl+Alt+Del, the written file compared; on the host the files' bytes).

## FreeDOS 1.4 started from the USB disk, JEMM386, `DEVICEHIGH=`

| Controller | Switches | Build | The driver's lines | FreeDOS | Checks |
|---|---|---|---|---|---|
| `usb-ehci` | - | before | the banner, the controller, the disk, `drives D: E:` | stops: `Bad or missing Command Interpreter` | 5 of 10 |
| `piix3-usb-uhci` | - | this, first | the banner and the two lines below, `not installed` | the prompt; every step on `C:` through the BIOS; started again after Ctrl+Alt+Del, left to the BIOS again | 23 of 23 |
| `piix3-usb-uhci` | - | this, second | the same | the same | 23 of 23 |
| `usb-ehci` | - | this, second | the same | the same | 23 of 23 |
| `qemu-xhci` | - | this, first | the same | the same | 23 of 23 |
| `usb-ehci` | `/Q` | this, first | the two lines and `not installed` only | the same | 23 of 23 |

The lines, in the log as well (`dos: blk: BIOS disk 80h: the BIOS did not read sector 0` before them):

```
RDCUDOS: the BIOS did not read the disk DOS started from (80h) into the driver's memory: the USB controllers are left to the BIOS
RDCUDOS: load the driver with DEVICE= in place of DEVICEHIGH= to have it take them
RDCUDOS: not installed
```

In each run of this build no controller was started (the log has no line of a controller's core), and the USB disk went on answering the BIOS: `CHKDSK`, the copies and the listing were made on it, and on the host the files hold their bytes.

## The other configurations: the controller taken as before

| System | Memory, the driver's line | Controller | Build | `80h` matched and served | Checks |
|---|---|---|---|---|---|
| MS-DOS 6.22, started from the USB disk | XMS driver alone, `DEVICE=` | `piix3-usb-uhci` | this, first | yes | 22 of 22 |
| FreeDOS 1.4, started from the USB disk | XMS driver alone, `DEVICE=` | `usb-ehci` | this, first | yes | 22 of 22 |
| FreeDOS 1.4, started from the USB disk | JEMM386 (VCPI), `DEVICE=` | `qemu-xhci` | this, first | yes | 22 of 22 |
| MS-DOS 6.22, started from the USB disk | EMM386 (VCPI), `DEVICE=` | `usb-ehci` | this, second | yes | 22 of 22 |
| MS-DOS 6.22, started from the IDE disk, a stick the BIOS numbered `81h` beside | EMM386, `DEVICEHIGH=` | `usb-ehci` | this, second | yes: the controller taken, `81h` matched and served (`hostrun.py --part 5`) | 52 of 52 |
| FreeDOS 1.4, started from the IDE disk, a stick the BIOS numbered `81h` beside | JEMM386, `DEVICEHIGH=` | `piix3-usb-uhci` | this, second | the controller taken, as before; `81h` not read through the BIOS and so not matched: the limit of D47 for a disk DOS did not start from, as documented | 28 of 52: the 24 checks of `81h`'s service and of the files written through it |

## What the readings show

- **FreeDOS 1.4 started from a USB disk with JEMM386 and the driver loaded high now reaches its prompt** and runs on from `C:`, the controllers left to the BIOS, on UHCI, EHCI and xHCI, and again after a restart; with the build before it stopped while starting.
- **The configurations that worked take the controller as before:** DOS started from the USB disk with the driver loaded low, and DOS started from the IDE disk with the driver loaded high and a stick beside; under FreeDOS's JEMM386 that stick is not served, the limit of D47, which this change does not touch (the disk DOS started from was read).
- The second line is printed only where the driver is loaded high, and both with `/Q`.

## What was not read

- A machine, and a BIOS other than SeaBIOS; a BIOS that fails the read for another reason than the memory manager's mapping.
- A machine started from a USB disk on one controller with another controller beside it, which the driver then leaves to the BIOS as well (record 0002, section 4.12, "Why every controller").
- MS-DOS 6.22 with EMM386 and `DEVICEHIGH=` started from a USB disk, which stops in the emulator's firmware before the driver (issue 0005).

## Evidence kept

Each run's screens, port `E9h` log, QEMU command line and `result.json` were kept outside the repository with the guests.
