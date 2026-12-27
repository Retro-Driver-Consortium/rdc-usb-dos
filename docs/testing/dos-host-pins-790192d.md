# Both pins moved to rdc-usb-core 790192d and rdc-usb-class-drivers 1372957: built, its smoke read in a guest

Design record 0002, section 4.44 (roadmap questions 733 and 734, decided under the maintainers' standing instruction, review pending). **Built; its smoke read in a guest, the rest not read yet.** The whole build, with its model tests and checks, was run on the build host. Of the readings listed at the end, the smoke of the storage core through the class adapter, `hostrun.py --mem raw --part 5 --fc8m` on QEMU's `usb-ehci`, read once on MS-DOS 6.22 and once on FreeDOS 1.4 (emulator readings, each single), with the build of this branch at `ac0dbfa`, whose images are byte for byte those of `013f640`: each 56 of 56 checks passed and 12 of 12 files compared equal on the host (sticks copied to and from, `FC /B` in the guest) ("The smoke", below); the others are for the release round.

## Why the scripts changed

With `src/dos/core.commit` at `790192d` and `class.commit` at `a049a7f`, the build stopped at `wcc386` of rdc-usb-core's `src/common/usblogx.c`: E1022, "Missing or misspelled data type near 'RDCU_U32'", from its lines 46 and 47 on. Its `usblogx.h` includes `rdcuhost.h`, and `src/dos/rdcuhost.h`, first in the include path, defines no `RDCU_U32`. With `class.commit` at `1372957` as well, it stopped at `rdcuhdin.h` line 22: E1055, "Unable to open 'rdcuclen.h'", a header of the class checkout's `src/include`, not then among the include folders.

Before the scripts were changed, the units the new pins add were each compiled alone with the image's options (`-q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei`) and the class checkout's `src/include`, `src/common` and `src/adapt` added to the include folders: `rdcustor.c`, `rdcuhid.c`, `rdcucdl.c` and `rdcuapid.c` of this repository, `rdcumsco.c`, `rdcumssl.c`, `rdcumssg.c`, `rdcuhdco.c`, `rdcuhdrp.c`, `rdcuhdtp.c`, `rdcuhdsg.c`, `rdcuclac.c`, `rdcuclsh.c`, `rdcuclut.c` and `rdcuclsx.c` of the class checkout, each with exit 0 and no message.

## The build

`scripts\build.ps1 -Target src` with Open Watcom 2 and NASM, this repository at `b15afd2`, rdc-usb-core at `790192dad907ea673b186dd42e206aaa7c5bce3b` and rdc-usb-class-drivers at `13729576a1a00c6cc065c24cb8e02be3abc7ab91` (clones at those commits), finished with exit 0. It said "the core contract's version 0.10 (-DRDCU_CONTRACT=0x0000000A)" and "the images' headers carry the contract's version 0000000A at +44". The checks at the end of its log, each 0 failures: `pitmodel` 900,819, `rtcmodel` 1,480,645, `tscmodel` 12,110, `irqmodel` 315, `keymodel` 146, `kqmodel` 35, `poolmodel` 1,415,194 (514 sizes), `hidemodel` 526, `apimodel` 233, `cdmodel` 124, `blkmodel` 887, `ejmodel` 56, `loadmodel` 250, `bmmodel` 134, `rwmodel` 114, `holdmodel` 60, `ar32` 102,236, `ar16` 9,136, `shellvec` 19,808, `insttest` 431, `tooltest` 226, `bnchtest` 68, `treetest` 124 and `boottest` 104 checks; the altered copies of `irqalter` (21), `kqalter` (12), `fsalter` (83), `bmalter` (56), `rwalter` (9), `tscalter` (14), `shellvec` (28) and `boottest` (23) each failing as they must; `check-api` 224 names, 0 differences; the settings check, 22 switches and 6 settings; the import checks, 0 failures. No compiler warning (the image's options make one an error). The class pin's units are in the link of both images; no name was left unresolved.

The build before, for the sizes: the same script run on this repository's `dev` at `c4d0a2a` with its pins, rdc-usb-core `7b54ca0` and rdc-usb-class-drivers `a049a7f`, exit 0 ("the core contract's version 0.7"). Compared byte for byte, `RDCUDOS.SYS` differs in two bytes, at offsets 30,489 and 30,553 (from 0), `07h` before and `0Ah` after: the contract's version in its check at loading.

| Output | Bytes before | Bytes after | SHA-256 after |
|---|---|---|---|
| `RDCUDOS.SYS` | 35,216 | 35,216 | `4efa3f74d00277879da6a43d2c0c07f544c99e5176739c206a6a0e916e638c1a` |
| `RDCUCORE.BIN` | 233,456 | 247,696 | `15fb1df51c92944b02f3783bf7bc4e394b7c763e2537d645180588cca01da1fb` |
| `test\RDCUCORE.BIN` | 233,984 | 248,240 | `cf7bb0bf8fa7f5b2810703655e1f515df1fb7a05ed2e174dab7a379dde3a9786` |

Every other output of the two builds has the same SHA-256 but `test\TOOLTEST.EXE` (150,720 and 150,722 bytes), which carries its build folder's path.

Beside the build, on this tree, with rdc-usb-core's checkout at `790192d` (which holds `external/WINUSB`): `dosranges.py check` with `dos-ranges.json`, `tree-ranges.json` and `boot-ranges.json`, 0 failures each, and `arrival.py check`, 0 differences (73 files). The Linux build (`scripts/build.sh`, changed in step with `build.ps1`) was not run.

## The smoke

Read in QEMU 11.1 with SeaBIOS on the second build host, `-machine pc,usb=off`, `-cpu pentium`, 32 MB, the DOS's base under a qcow2 overlay, `RDCUDOS.SYS` loaded after the XMS driver alone (HIMEM.SYS; HIMEMX.EXE), a stick the BIOS numbered (`81h`) and a stick plugged after the boot:

| System | Checks | Compared on the host | Of the build |
|---|---|---|---|
| MS-DOS 6.22 | 56 of 56 passed | 12 of 12 equal | `ac0dbfa` |
| FreeDOS 1.4 | 56 of 56 passed | 12 of 12 equal | `ac0dbfa` |

Each once: single emulator readings. The driver's boot lines named the EHCI at `00:03.0` and the stick; the files written and read in the guest (1 KB, 64 KB, 8 MB, through the BIOS disk, the plugged stick and C:) are the ones compared. The build's images are byte for byte those of `013f640`.

## Not read yet in a guest

What the move changes at run time is in record 0002, section 4.44: every storage and HID transfer through the class adapter's bounce buffers, a stick's DMA pages in two runs of 32 KB where they were one of 64 KB, the storage core's commands through its unit core, the slot layer and the glue. Beyond the smoke above (storage on EHCI), none of it was run. The readings for the release round, each on MS-DOS 6.22 and FreeDOS 1.4, on QEMU's `piix3-usb-uhci`, `pci-ohci` (the test build), `usb-ehci` and `qemu-xhci` where a controller is named, as section 4.40's were:

- `hostrun.py --part 5 --fc8m`: sticks copied to and from, compared in the guest and on the host (on `usb-ehci` read as the smoke, above; the other controllers not read yet);
- `hostrun.py --part 4 --bios-disk`: hot plug at a root port and behind a hub, a stick the BIOS numbered, a warm restart;
- `hostrun.py --part 6`: the USB keyboard;
- `toolrun.py --mode main`: the DOS tool's views, a stick stopped by `/E` and taken out;
- `hostrun.py --part 5 --scenario unplug`: a stick unplugged during a read and a write;
- `poolrun.py` with a keyboard, a mouse and two sticks: the heap and the DMA pages after the boot wait and after the sticks, against section 4.40's figures;
- `cdrun.py --scenario basic` on `piix3-usb-uhci`: the CD link over the slot layer.
