# DOS started from the BIOS's USB disk and served by the driver throughout, read in QEMU

Design record 0051, sections 4.1 to 4.7 (roadmap tasks 16.2, 16.2-R2 and 16.2-R): the hold on the BIOS's USB disk numbers from before the first controller start, the ORIG13 entry, the unique match, a second disk beside the start disk, the restart at INT 19h. **Every reading here is an emulator reading, in QEMU, each configuration read once on the build named;** none was taken on a machine.

## What was built

| Item | As read |
|---|---|
| This repository | Commit `9bcbe5c7`, by `scripts\build.ps1 -Target all`, exit 0: `RDCUDOS.SYS` 61,824 bytes, SHA-256 `5b719fd5d8980bb1cf7b11cd7c2c9f9b143e628931887ddee0c95cf0b99340c8`; `RDCUCORE.BIN` 1,281,584 bytes, `603dfb2ab9b06dbcf8379243cd944f7941bcd25adb2b6249c2fc63c1d9aee27f`; the test build's `RDCUCORE.BIN` 1,283,536 bytes, `51db28a88135b886a85299948ed126df7bc86e100548df82d5485e5e09d58723` |
| rdc-usb-core, rdc-usb-function-drivers | Commits `a4db21a3eb516440c84829f0772ff85132e8b7e9` and `d729143d40d0e2d4bdd9d5700847bc4fc02f3de4` |
| The test script | `tests/dos-host/readrun.py --scenario usbboot`, with `--beside usb`, `ide` or `clone`, and `--scenario winrefuse` |

QEMU's own SeaBIOS (1.17.0, commit b52ca86e094d), TCG, `-machine pc,usb=off -cpu pentium -m 32`, as each run's `qemu.cmd.txt` and `seabios.log` have them. The files given to the runs were checked by SHA-256 against the build's, on the machine that ran them. The disk DOS starts from is a `usb-storage` device on the controller's first port, `bootindex=0`; SeaBIOS makes it drive `80h`. QEMU's OHCI stops on large writes, so its runs take the test build, which sends them in parts (`dos-host-pool.md`).

## The steps

The prompt; the log's lines of the match; `DIR`; a file copied and compared; 64 KB written; `CHKDSK` (FreeDOS 1.4's says that it does not take the FAT32 volume); every directory listed into a file; `MEM`; Ctrl+Alt+Del, to the prompt again, the written file compared; INT 19h from a program, to a third prompt, with a reset seen by QEMU and SeaBIOS's POST run again; then the files read from the disk's image on the host. With a second disk, `DIR` of it as well.

## The readings

| DOS | Controller | Memory | Beside it | Checks met | INT 13h calls by the vector, by ORIG13 |
|---|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | XMS alone | none | 24 of 24 | 292, 0 |
| MS-DOS 6.22 | `piix3-usb-uhci` | the memory manager, driver low | none | 24 of 24 | 293, 0 |
| MS-DOS 6.22 | `pci-ohci`, the test build | XMS alone | none | 24 of 24 | 292, 0 |
| MS-DOS 6.22 | `pci-ohci`, the test build | the memory manager, driver low | none | 24 of 24 | 293, 0 |
| MS-DOS 6.22 | `usb-ehci` | XMS alone | none | 24 of 24 | 292, 0 |
| MS-DOS 6.22 | `usb-ehci` | the memory manager, driver low | none | 24 of 24 | 293, 0 |
| MS-DOS 6.22 | `qemu-xhci` | XMS alone | none | 24 of 24 | 292, 0 |
| MS-DOS 6.22 | `qemu-xhci` | the memory manager, driver low | none | 24 of 24 | 293, 0 |
| MS-DOS 6.22 | `qemu-xhci` | XMS alone | a second USB disk | 26 of 26 | 292, 0 |
| MS-DOS 6.22 | `qemu-xhci` | XMS alone | an IDE disk | 26 of 26 | 292, 0 |
| MS-DOS 6.22 | `usb-ehci` | XMS alone | a copy of the start disk | 10 of 10 | not reached |
| FreeDOS 1.4 | `piix3-usb-uhci` | XMS alone | none | 24 of 24 | 314, 0 |
| FreeDOS 1.4 | `piix3-usb-uhci` | the memory manager, driver low | none | 24 of 24 | 361, 0 |
| FreeDOS 1.4 | `piix3-usb-uhci` | the memory manager, `DEVICEHIGH=` | none | 25 of 25 | 357, 0 |
| FreeDOS 1.4 | `pci-ohci`, the test build | XMS alone | none | 24 of 24 | 314, 0 |
| FreeDOS 1.4 | `pci-ohci`, the test build | the memory manager, driver low | none | 24 of 24 | 361, 0 |
| FreeDOS 1.4 | `pci-ohci`, the test build | the memory manager, `DEVICEHIGH=` | none | 25 of 25 | 357, 0 |
| FreeDOS 1.4 | `usb-ehci` | XMS alone | none | 24 of 24 | 314, 0 |
| FreeDOS 1.4 | `usb-ehci` | the memory manager, driver low | none | 24 of 24 | 361, 0 |
| FreeDOS 1.4 | `usb-ehci` | the memory manager, `DEVICEHIGH=` | none | 25 of 25 | 357, 0 |
| FreeDOS 1.4 | `qemu-xhci` | XMS alone | none | 24 of 24 | 314, 0 |
| FreeDOS 1.4 | `qemu-xhci` | the memory manager, driver low | none | 24 of 24 | 361, 0 |
| FreeDOS 1.4 | `qemu-xhci` | the memory manager, `DEVICEHIGH=` | none | 25 of 25 | 357, 0 |
| FreeDOS 1.4 | `qemu-xhci` | XMS alone | a second USB disk | 26 of 26 | 316, 0 |
| FreeDOS 1.4 | `qemu-xhci` | XMS alone | an IDE disk | 26 of 26 | 316, 0 |
| FreeDOS 1.4 | `usb-ehci` | XMS alone | a copy of the start disk | 10 of 10 | not reached |

- **Which entry DOS's own calls reach (task 16.2-R2).** MS-DOS 6.22 keeps an ORIG13 pointer, which was hooked in each of its runs and put back at INT 19h; FreeDOS 1.4 keeps none, and its log says so. In each of the runs that reached INT 19h every call came by the vector and none by ORIG13, so neither shows the ORIG13 entry to be needed; other DOS builds are not read, and it stays as question 1305 is answered. The counts are of the start after Ctrl+Alt+Del, from the driver's loading to INT 19h.
- **A second USB disk** the BIOS numbered `81h` is served from the other slot, and **an IDE disk** at `81h` is left to the BIOS, each read by its drive letter.
- **A copy of the start disk on the same controller.** SeaBIOS gives no device paths, so `80h` matches two disks: neither is served, and the driver says that a USB disk the BIOS numbered cannot be matched. The take-back is not proved, since SeaBIOS does not read the disk again after the hand-back, so the driver stays with the hold and asks for a restart, and DOS does not reach its prompt. Without the copy it does.
- **MS-DOS 6.22 under EMM386 with a driver loaded high from the USB disk** was read as a measure and does not start: with DOS's own `ANSI.SYS` in `DEVICEHIGH=` and this driver not on the disk's `CONFIG.SYS`, it stops at `Divide overflow` after HIMEM's line on `piix3-usb-uhci`, `usb-ehci` and `qemu-xhci`; with `RDCUDOS.SYS` in its place it reaches neither the driver's first line nor the prompt on the same three (on UHCI with the build above, on EHCI and xHCI with earlier test shells of the same branch). FreeDOS 1.4 under JEMM386 starts with the driver high.

## INT 19h, before and after

Read on `usb-ehci`, MS-DOS 6.22, XMS alone, with an earlier build (`RDCUDOS.SYS` of SHA-256 `1fb45aa480e72bc7b04d6ca6baa033d8e73236b3aaea896afed3d676e1f3f5d3`) whose INT 19h went on to the BIOS as record 0019 has it:

| Driver | `STACKS` | After INT 19h |
|---|---|---|
| none | the default | DOS started from the USB disk, the prompt |
| none | `0,0` | the same |
| the earlier build | the default | `Divide overflow`, and the prompt of the DOS that was |
| the earlier build | `0,0` | `Boot failed: could not read the boot disk` |
| the build above | the default | the machine restarted, the prompt |

Where the divide was made was not found: a run with QEMU's interrupt log (`log int`) switched on at INT 19h ended the same way, and the log has one divide exception (vector 0), 1 ms after a timer interrupt and before SeaBIOS had read the disk, without its address.

## Windows 3.1

`--scenario winrefuse`, `piix3-usb-uhci`: 10 of 10: `WIN /3` typed at the prompt of MS-DOS 6.22 started from the USB disk (the last run, with the script as committed with this record; the first gave 8 of 10, the same refusal and prompt on its screen, since the script then looked for the typed command, which Windows' loader clears away) is refused with the line of question 104, nothing is handed over, and DOS goes on from its disk. (`WINBOOT` has no key yet, and Windows 3.x on this path is task 16.3.)

## Not read

A machine; a BIOS that gives EDD 3.0 device paths for its USB disks; a BIOS that serves its USB disk again after the hand-back; Windows 3.x and Windows 9x started from the USB disk (tasks 16.3-R and 16.5-R).
