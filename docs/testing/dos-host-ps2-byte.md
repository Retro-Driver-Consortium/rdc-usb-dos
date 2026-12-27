# A byte of a PS/2 device while a USB keyboard types

Design record 0003, section 6.10; issue 0015. **The figures in the first two lists and the table are the earlier revision's. The final revision's evidence is the section after the table: host-only; not visible in a guest.** Earlier revision: **emulator readings, in QEMU, each single;** no machine was read, and the fault itself is not seen in QEMU with the build before either: it needs a byte of the PS/2 device waiting at a look, which the model of the host test makes and these readings do not.

- **The build, the earlier revision's** (the commit before the final revision below). `scripts\build.ps1 -Target src` with the pins of `src/dos`: `RDCUCORE.BIN` 214272 bytes, `42b494e471505668a1c3b312fe2f09291755379d581700906ff8ce2658101ce1`; `RDCUDOS.SYS` 30944 bytes, `3aa5617a467d1cb36af015f461b3061876179600b8a6769f28c29b985ebcf96a` (its resident part not changed). `kqmodel` 31 checks, 0 failures; its ten altered copies failing as they must; the other host tests and checks as the build runs them, 0 failures. `dosranges.py check`: 0 failures. The Linux build was not run (its line for the test added beside the Windows one's).
- **The machine, for the earlier revision's readings.** QEMU 11.1.0 with its SeaBIOS, `-cpu pentium`, `piix3-usb-uhci`; the base images of `winusb-1.2-baseline.md`; CuteMouse 2.1; `tests/dos-host/readrun.py`.

| Scenario | MS-DOS 6.22 | FreeDOS 1.4 |
|---|---|---|
| `ps2` (a PS/2 keyboard and mouse beside the USB ones, typed at and moved in turn) | every check passed | every check passed |
| `c2fix --check irq12` (a PS/2 mouse and a USB mouse moved in turn, quickly, for 30 s) | every check passed | every check passed |

## The final revision: host-only; not visible in a guest

The final revision keeps the wait's time as the clock read it, with a flag beside it, in place of WINUSB's `| 1`. The fault it removes needs a second look in the same even millisecond, which a guest does not show. **The guest readings above are the earlier revision's and are not carried over to this image: the final image was not read in QEMU on MS-DOS 6.22 or FreeDOS 1.4**, and QEMU is not expected to show the fault, so no guest reading is claimed to show it fixed.

- **The build.** The source-build log, `out\dos\build.log`, records the build with the pins of `src/dos` (rdc-usb-core at `96f64d3fe05ebcd14e28a1d77524efbb0cb77072`, rdc-usb-class-drivers at `7aa690d10280caf6faa0d4a047a6e8c4454550ea`) to its table of sizes and hashes (the log does not carry the whole run's exit status). `RDCUCORE.BIN` 214240 bytes, `563ff07bba3814f41f1bda9f0b3dd1e2d00103c8470aaf75183e6499fb705efe`; `RDCUDOS.SYS` 30944 bytes, `3aa5617a467d1cb36af015f461b3061876179600b8a6769f28c29b985ebcf96a` (its resident part not changed).
- **The host tests.** `kqmodel`: 35 checks, 0 failures. `kqalter.py`: 12 altered copies, each failing as it must, none not failing. The other host tests and checks as the build ran them, 0 failures in the log.

**Not read:** the final image in a guest (MS-DOS 6.22, FreeDOS 1.4); a machine; a PS/2 device whose interrupt is masked; the polling program of section 6.10's "What stays".
