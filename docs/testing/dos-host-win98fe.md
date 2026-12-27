# Windows 98 first edition: the DOS driver at the prompt, its hand-over at Windows' start and the MS-DOS mode Windows restarts into, read in QEMU

Readings for roadmap task 3.8's part "Windows 98 first edition", which `docs/testing/dos-host-dos-modes.md` listed as not read for want of an installed guest image. No code was changed. The driver read is `dev`'s pin (`src/dos/core.commit` at rdc-usb-core `c14f4fa`, `src/dos/class.commit` at rdc-usb-class-drivers `427c03e`), built from `dev` at `0ee7537`. **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built and read

| Item | As read |
|---|---|
| This repository | `dev` at `0ee7537`, by `scripts\build.ps1 -Target all`, rdc-usb-core and rdc-usb-class-drivers as plain clones at the two commits above, compiled unmodified: `RDCUDOS.SYS` 30,672 bytes, `46089e178179e77e8084627290fbff75a292337f30ced8976e9b227a47711671`; `RDCUCORE.BIN` 197,036 bytes, `9c662b0c0d16ea86150db7140d0010e770ef1e36e1a238ef0297607e4b405ab0` (the bytes of `docs/testing/dos-host-core-c14f4fa.md`). The driver's byte `in13` at offset `0E5E` (NASM's listing, `-DRDCU_CONTRACT=0x00000004`) |
| The guest | Windows 98 first edition, installed headless by rdc-usb-windows' `tests/guests/ntwdm/win98fe.py` from the retail CD's `WIN98` folder, as the base of rdc-usb-class-drivers' VCOMM probe: a raw disk image of 1,044,610,560 bytes, one FAT16 partition from sector 63, SHA-256 `72f53be3fe26ecb73097a31f8084fbd4cf230a49a9be5b2c03696a7418ead2b7`. It is not the image of rdc-usb-windows' `docs/testing/ntwdm-win98-reference.md` (that image was no longer available); the same script made both. The image was opened only through qcow2 overlays with it as a read-only backing file, and its hash was the same after the readings. The retail CD (a copy, SHA-256 `d8cc13d94cc749bb2ea55df9e612c4fa989cc132b9873293f498760c8ddbc69b`) was attached for Windows' own files |
| QEMU | 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 64 -icount shift=1` (the first edition's image needs `-icount shift=1`, as the reference record says; the xHCI run adds `smm=off`, as `readrun.py` does for it) |
| The scenario | `tests/dos-host/readrun.py --scenario dosmode --system win98` as `docs/testing/dos-host-dos-modes.md` describes it: the driver's line added to `CONFIG.SYS` (the disk's own has none; `HIMEM.SYS` put first), `MSDOS.SYS` `Logo=0` and `BootGUI=0` (or 1 with `--gui-boot`), `DOSSTART.BAT` writing a mark or, with `--batch`, running the MS-DOS mode commands |

## The readings

| Reading | Controller | Before Windows | Windows' start (`1605h`) | In MS-DOS mode after Windows (`1606h`) | `EXIT` | Checks |
|---|---|---|---|---|---|---|
| Typed commands, `BootGUI=0`, `WIN` typed, keys held twice as long (`--key-scale 2`) | `piix3-usb-uhci` | the driver's banner, the USB keyboard found, `drives D: E:`, the stick `D:`; `VECS` read: INT 13h `0682:0148` (a handler above the driver), InDOS 0, `in13` 0 | handed over 0.8 s after `WIN`: UHCI command `0000`, status `0020` (halted), PCI command `0107`; Windows' desktop at once, no box to cancel | `shell: Windows ended: 1 BIOS disk call(s) entered while it ran had not returned through the driver; the count put back to 0`; the start made, the USB keyboard and the stick `D:` found again; `VECS`: INT 13h and INT 2Fh in segment `0C11h`, `in13` **0** | the stop and the hand-over again | 18 of 30 (below) |
| `BootGUI=1`, the commands run by `DOSSTART.BAT` (`--batch`), keys held 3 times as long | `piix3-usb-uhci` | the driver loaded, Windows started by the start itself | handed over 0.8 s after the driver's boot wait: UHCI command `0000`, status `0020`, PCI command `0107` | the same line at `1606h`, the start made in 8 ms, the keyboard found again; the batch saw the stick, listed `D:`, copied `RDCUDOS.SYS` to `D:\AFTER.BIN`, `FC /B`: "no differences encountered", `VECS` run, the `x` sent on the USB keyboard read by `CHOICE`; on the host `AFTER.BIN` on the stick is `RDCUDOS.SYS`; INT 13h `0A49:0440`, INT 2Fh `0B2D:01CC`, InDOS 0 | the stop (`stop 2` in 15 ms) and the hand-over again | 13 of 14 |
| The same | `qemu-xhci` | the same | handed over 0.6 s after the boot wait: xHCI command `00000000`, status `00000009` (halted), PCI command `0107` | the same line at `1606h` (`stop 1` in 2 ms at Windows' end), the start made in 222 ms; the batch's results as on UHCI, `AFTER.BIN` equal on the host | the stop and the hand-over again | 13 of 14 |

The one check not passed in each batch reading is the script's, "the stick plugged in in MS-DOS mode: a letter": the script waits 40 s for the letter and the guest, under `-icount shift=1`, gave it later; the batch file itself saw the stick's file (`BATCH.STICK.SEEN`) and the driver's log has the letter `D:`. In the typed reading the 12 checks not passed are all of commands typed on the USB keyboard at the prompt, before Windows and in MS-DOS mode (the line, `DIR`, the copies and the comparison, and the host's check of the file they were to write): the keys were lost under `-icount`, as on Windows 95 OSR2 in `docs/testing/dos-host-dos-modes.md`; the checks that read the driver (the banner, the stick's letter, the hand-over, the start asked, the keyboard and the stick found again, the second hand-over) all passed. The batch method of that record is the way round it, and carries the MS-DOS mode readings above.

## What was read

- The DOS driver at the DOS prompt of Windows 98 first edition's MS-DOS 7.1, before Windows, on UHCI only (typed reading): loaded from `CONFIG.SYS` after `HIMEM.SYS`, the USB keyboard found and a stick served as `D:` (after the CD's `E:`); the commands typed there were lost (above). The batch readings (UHCI and xHCI) start Windows from the start itself with `BootGUI=1` and plug the stick in only after Windows has ended into MS-DOS mode, so they read the driver loading and the hand-over on both controllers but not the prompt before Windows; xHCI at the prompt before Windows was not read.
- The hand-over at Windows' start: the core's stop, the controller left halted (UHCI `0020`, xHCI `00000009`), the stop shared with the APM hook (record 0002, sections 4.15 and 4.16); Windows' desktop reached on both controllers.
- The MS-DOS mode Windows restarts into ("Restart in MS-DOS mode" from the Shut Down box), on UHCI and xHCI: the count of BIOS disk calls put back to 0 at `1606h` (section 4.24; the same line as on Windows 98 SE, so the first edition too leaves one such call outstanding at its start), `in13` 0 (typed reading), the start made afresh at `1606h`, the keyboard and the stick found again, and the stick listed, written and compared in MS-DOS mode (batch readings, both controllers).
- `EXIT` into Windows again: the stop and the hand-over a second time, on both controllers.

## What was not read

- Which INT 13h call the first edition leaves outstanding (the trace build of `docs/testing/dos-host-in13-windows98.md` was not run here): only the driver's own line at `1606h` shows that one entered the stub and did not return.
- Commands typed on the USB keyboard in MS-DOS mode on this guest (lost under `-icount shift=1`; the batch file's `CHOICE` read one USB key); xHCI in the typed reading; OHCI and EHCI; `BootGUI=1` with the commands typed; a PIF's own `CONFIG.SYS`; Windows 98 first edition without `-icount` (its image stops in NDIS without it); a FAT32 disk (this disk is FAT16).
- With rdc-usb-windows' drivers installed in Windows 98 (question 7); a machine.

## How the readings were made

```
python tests/dos-host/readrun.py --scenario dosmode --system win98 --base FE.IMG --driver out/dos --run RUN --hc uhci --ram 64 --cdrom WIN98FE.ISO --win-wait 60 --peek 0E5E --key-scale 2 --qemu-arg=-icount --qemu-arg=shift=1
python tests/dos-host/readrun.py --scenario dosmode --system win98 --base FE.IMG --driver out/dos --run RUN --hc uhci|xhci --ram 64 --cdrom WIN98FE.ISO --win-wait 60 --peek 0E5E --key-scale 3 --gui-boot --batch --qemu-arg=-icount --qemu-arg=shift=1
```

Each run on a qcow2 overlay of `FE.IMG`, deleted when the reading was written down.
