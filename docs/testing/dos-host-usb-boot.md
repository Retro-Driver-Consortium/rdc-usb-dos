# DOS started from a USB disk, read in QEMU

What happens when DOS itself starts from a USB disk the BIOS serves, and `RDCUDOS.SYS`, loaded from that disk, then takes the disk's controller from the BIOS (roadmap task 3.5; design record 0002, section 4.5: the driver matches a disk the BIOS numbered and serves its INT 13h calls, so that DOS's letter keeps working). No code was changed for it. **Every reading here is an emulator reading, in QEMU, each configuration read once;** none was taken on a machine. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `003d405`: `RDCUDOS.SYS` 21,872 bytes, SHA-256 `1c9fd8d2b5008c99a48a12eac2e2abe65e101152e427f494a772a183c4bad54f`; `RDCUCORE.BIN` 119,376 bytes, `56d82f8e790c83d640bba007d5894617d378fe168b7e8bf8d0f38de80d9bca53`; the test build's `RDCUCORE.BIN` (the setting `RdcUsbOhciOutPackets`, for QEMU's OHCI) 119,412 bytes, `9d79be62612b963dc13914f85b2051559bbb54efe814e20d7ee0918d7b4ff8d2`; by `scripts\build.ps1 -Target src` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test script | `tests/dos-host/readrun.py --scenario usbboot` |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32`, three runs at a time beside other QEMUs on a loaded host.

## The machine

The guest's own disk, a copy of the baseline's installed MS-DOS 6.22 (256 MB, FAT16) or FreeDOS 1.4 (1 GB, FAT32), is given to QEMU as a `usb-storage` device on the controller's first port, with `bootindex=0`; there is no IDE disk and no other disk. SeaBIOS makes the USB disk its drive `80h` and starts DOS from it; DOS's `C:` is that disk. `CONFIG.SYS` loads the XMS driver and then `C:\RDCU\RDCUDOS.SYS` from it, and the driver reads `RDCUCORE.BIN` from it, through the BIOS, before it takes anything. Then it takes the controller, finds the disk as its own USB disk, matches it with the BIOS's `80h` by the sectors it read through the BIOS before, and serves INT 13h for `80h` from then on. The keys are typed on the PS/2 keyboard.

On `qemu-xhci` and `nec-usb-xhci` the disk is on a USB 3.0 port (SuperSpeed), and once on a USB 2.0 port (high speed).

## What each run did

The prompt after boot; in the log the driver's banner, its self-test and the line `BIOS disk 80h is slot n`; then, all on `C:`, the disk DOS started from: `DIR C:\RDCU`; `RDCUCORE.BIN` copied to another file and the two compared by `FC /B`; a file of 64 KB copied; `CHKDSK C:`; `DIR C:\ /S` written into a file on the disk; `MEM`; Ctrl+Alt+Del; the prompt again, with `80h` matched again; the 64 KB copy compared by `FC /B`. After QEMU has closed the image, on the host: the 64 KB file and the copy of `RDCUCORE.BIN` hold their bytes, the listing names the driver's files, and both boots wrote their line into a file.

## What was read

| System | Memory | Controller, the disk's speed | Checks passed | DOS started and the driver loaded from the disk | `80h` matched and served | Read, written and compared after the take-over | After Ctrl+Alt+Del |
|---|---|---|---|---|---|---|---|
| MS-DOS 6.22 | XMS driver alone | `piix3-usb-uhci`, full speed | 22 of 22 | yes | yes | all equal, in the guest and on the host | started again from the disk, `80h` served, the written file equal |
| MS-DOS 6.22 | XMS driver alone | `pci-ohci`, full speed, the test build | 22 of 22 | yes | yes | all equal | the same |
| MS-DOS 6.22 | XMS driver alone | `pci-ohci`, full speed, the release build | 12 of 22 | yes | yes | `DIR` read; the first copy ended in `Write fault error writing drive C`, and every later command failed | the machine started again from the disk; nothing written was there to compare |
| MS-DOS 6.22 | XMS driver alone | `usb-ehci`, high speed | 22 of 22 | yes | yes | all equal | the same |
| MS-DOS 6.22 | XMS driver alone | `qemu-xhci`, SuperSpeed | 22 of 22 | yes | yes | all equal | the same |
| MS-DOS 6.22 | XMS driver alone | `qemu-xhci`, high speed (a USB 2.0 port) | 22 of 22 | yes | yes | all equal | the same |
| MS-DOS 6.22 | XMS driver alone | `nec-usb-xhci`, SuperSpeed | 22 of 22 | yes | yes | all equal | the same |
| MS-DOS 6.22 | EMM386, `DEVICE=` | `usb-ehci`, high speed | 22 of 22 | yes | yes | all equal | the same |
| MS-DOS 6.22 | EMM386, `DEVICEHIGH=` | `usb-ehci`, high speed | none: 4 readings | no: the screen stops after HIMEM's line, the driver's banner never comes | - | - | - |
| FreeDOS 1.4 | XMS driver alone | `piix3-usb-uhci`, full speed | 22 of 22 | yes | yes | all equal | the same |
| FreeDOS 1.4 | XMS driver alone | `usb-ehci`, high speed | 22 of 22 | yes | yes | all equal | the same |
| FreeDOS 1.4 | XMS driver alone | `qemu-xhci`, SuperSpeed | 22 of 22 | yes | yes | all equal | the same |
| FreeDOS 1.4 | JEMM386, `DEVICE=` | `usb-ehci`, high speed | 22 of 22 | yes | yes | all equal | the same |
| FreeDOS 1.4 | JEMM386, `DEVICEHIGH=` | `usb-ehci`, high speed | failed | the driver loaded | **no:** `BIOS disk 80h: the BIOS did not read sector 0` | nothing: FreeDOS stops at `Bad or missing Command Interpreter` | - |

11 configurations with every check passed (242 of 242), three that did not.

- **DOS started from a USB disk goes on running from it after the take-over,** on UHCI, OHCI, EHCI and both xHCI models, at full, high and SuperSpeed, on MS-DOS 6.22 (FAT16) and FreeDOS 1.4 (FAT32), with the XMS driver alone and with a VCPI server when the driver is loaded low. The driver, read from the disk through the BIOS, takes the disk's controller, matches the disk with the BIOS's `80h` and serves its INT 13h calls; `C:` stays `C:`. Files were read, written and compared; `CHKDSK` ran on MS-DOS (FreeDOS 1.4's `CHKDSK` says `FAT32 not currently supported` and was kept as that); every directory was listed into a file of 162 lines (MS-DOS) that the host then read from the image. The driver's own units came after it (`RDCUDOS: drives D: E:`), empty.
- **After Ctrl+Alt+Del the machine started from the USB disk again** in each of the 11: SeaBIOS found its boot disk on the controller the driver had driven, with no hand-back by the driver (task 1.3 has none yet), and the second boot matched and served `80h` again. This is SeaBIOS, which resets and starts its controllers itself at a restart; a BIOS that expects the controller as it left it is not read.
- **QEMU's OHCI with the release build: the first large write fails,** `Write fault error writing drive C`, and the boot disk then answers nothing more. This is the limit the fourth milestone found on QEMU's OHCI (`dos-host-fourth-milestone.md`: QEMU's OHCI needs the test build's setting `RdcUsbOhciOutPackets`, rdc-usb-core's record 0009); with the test build the reading passed. On a boot disk the same limit costs the machine its `C:`.
- **MS-DOS 6.22 with EMM386 and the driver loaded high: the machine stops while `CONFIG.SYS` runs, before the driver.** Four readings, each the same: the screen ends with HIMEM's line, the driver's banner is never printed and its log is empty. The measure: the same machine and `CONFIG.SYS` without this driver, with `DEVICEHIGH=C:\DOS\ANSI.SYS` in its place, stopped at the same place with `Divide overflow`, twice; without any `DEVICEHIGH=` line, with the driver or without it, it reached the prompt (once with the driver, 22 of 22; twice without). So what fails is DOS loading a driver into upper memory from the BIOS's USB disk under EMM386, on SeaBIOS, whatever the driver: not attributable to this driver. The cause was not looked into further; it is the same kind of place as the next.
- **FreeDOS 1.4 with JEMM386 and the driver loaded high: the boot disk is lost.** The driver loads; its reads of the disk through the BIOS return nothing there (the known limit, D47, `docs/using/dos-driver-limits.md`), so it cannot match `80h`, takes the controller all the same, and gives the disk a letter of its own, `D:`. `C:` is then dead, and FreeDOS stops at `Bad or missing Command Interpreter`. For a stick that only carries data the limit costs that stick's old letter; for the disk DOS started from it costs the machine. Entered as issue 0002 and the roadmap's question 73, and added to the limits page.

## What was not read

- A machine and its BIOS: how a BIOS's own USB disk support answers INT 13h while the driver takes the controller, a BIOS that serves the disk from SMM, a BIOS that numbers a USB disk as a floppy or a "super floppy" (a volume with no partition table), booting from a USB CD or floppy drive.
- A boot disk behind a hub; a boot disk and a second stick at boot; the boot disk unplugged while DOS runs from it; the boot disk on a UAS device.
- Windows 3.x or Windows 95's MS-DOS mode started from such a disk; a DOS started from the disk with a memory manager other than those of the table.
- Speed: no throughput was measured.

## The files

Each run's screens, port `E9h` log, QEMU command line, SeaBIOS log and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/readrun.py`.
