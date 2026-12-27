# FDISK on a blank stick the BIOS numbered, read in QEMU

Readings for issue 0009 and roadmap questions 300 and 340 (design record 0002, section 4.34; roadmap task 3.5): a USB stick the BIOS numbered whose sector 0 is all zero. Two builds were read. The first matched such a disk on its sector count and sector 0 alone (question 300's rules); the second also requires the BIOS to say by its EDD 3.0 device path that the disk is USB (question 340, option (b)); the third, the one the branch holds, is the second with a returned size of 30 accepted, as EDD 3.0 returns it. **Every reading here is an emulator reading, in QEMU, each configuration read once (single);** none was taken on a machine.

## What was built

Branch `wt/iss09`, with the pins of `dev`: rdc-usb-core `0877504bd0da92e5b809ec03bdca66a0d69dbb95` and rdc-usb-class-drivers `427c03e71f57afc5d51a094e2e22e9dd9fffec97`, detached checkouts at those commits, compiled unmodified, by `scripts\build.ps1 -Target src`, no warning, every host test passing. Every reading used the release build.

| Build | Commit | `RDCUDOS.SYS` | `RDCUCORE.BIN` | Host test |
|---|---|---|---|---|
| The first: count and sector 0 | `7dbad35` | 30,704 bytes, `210700a9cfb22f450e6f8441ec2d15f70ca37ccef06074191c67f6355c2a5161` (`dev`'s bytes) | 198,432 bytes, `2122e427c5e388f68823bf296a31aae2d8c13ad0e15120d670d9b28e8f8d73ea` | `bmmodel` 30 checks, 10 altered copies each failing |
| The second: and the BIOS's word that it is USB | `01e00fe` | 30,816 bytes, `edb080451d26e2488c7b00e647657697efce4d457e6b9f14d22521dfe87d5c37` | 199,076 bytes, `91ded12f55f7ea8deb8fb385451b8aa22166a16ccd6a2a112b60a30ae336f336` | `bmmodel` 39 checks, 16 altered copies each failing |
| The third, the branch's: the second with a returned size of 30 accepted (EDD 3.0, section 5.8, table 3) | `1c2a1e8` | the same bytes | 199,076 bytes, `19bf0af6083550bfcecac8fbb0fc0a28549bfcf20d002002af12218e4210226e` | `bmmodel` 41 checks, 18 altered copies each failing |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`. Up to twelve guests ran at once, each on a qcow2 overlay over its base image, the base only read; MS-DOS 6.22 and FreeDOS 1.4 as in `docs/testing/winusb-1.2-baseline.md`. The XMS driver alone. The overlays and the stick images were deleted when this record was written. The test script is `tests/dos-host/readrun.py`, unchanged: `--scenario fdisk` and `--scenario stor`, as `docs/testing/dos-host-storage-fat12-fdisk.md` describes them.

`--scenario fdisk --variant blank`: a 32 MB stick with one FAT16 partition and a 64 MB stick all zero (no signature in sector 0) attached at boot, so that SeaBIOS numbers them 81h and 82h. At the prompt: `FDISK`; its menu; the table of disks; the first stick's partition; a primary partition of the whole third disk; the restart; `DIR` of the new letter before it is formatted; `FORMAT E: /U`; the two files written and the 64 KB file compared; `CHKDSK`; after QEMU closed the image, the partition table and both files read on the host.

## The second and third builds: SeaBIOS does not say its USB disks are USB

The table below is the second build's; the third, which differs from it only in accepting a returned size of 30 where the key, the length, the checksum and the interface type `USB` are valid, was read again on `piix3-usb-uhci` on MS-DOS 6.22 and FreeDOS 1.4 with the same log lines and the same counts (4 of 7 and 7 of 11). SeaBIOS's IDE disk, which returns 30 with the interface `ATA`, is refused as not USB by both; its USB sticks return 26 bytes and no device path.

What SeaBIOS answers to INT 13h `48h` asked for 66 bytes, as the driver logs it, the same in every reading of this build:

- 80h, the IDE disk: `the BIOS's EDD 3.0 device path: interface 41 54 41 20, size 30, not a valid USB one`: the EDD 3.0 fields are filled, interface `ATA`, the size returned 30.
- 81h and 82h, the two USB sticks: `no EDD 3.0 device path from the BIOS (size 26)`: 26 bytes, no device path.

So the blank stick is not identified as USB and, as section 4.34 requires, not served: `BIOS disk 82h: sector 0, CRC-32 b2aa7578, no boot signature`, then `BIOS disk 82h: no boot signature, and the BIOS does not say it is a USB disk: not matched, left to the BIOS`. `FDISK` cannot reach it, as before the fix:

| DOS | Controller | Checks | What `FDISK` did |
|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci` | 4 of 7 | its menu, then `Unable to access Drive 3.`; Esc ended it |
| MS-DOS 6.22 | `usb-ehci` | 4 of 7 | the same |
| MS-DOS 6.22 | `qemu-xhci` | 4 of 7 | the same |
| FreeDOS 1.4 | `piix3-usb-uhci` | 7 of 11 | its table of disks lists two disks (1,023 and 31 MB), not the third |
| FreeDOS 1.4 | `usb-ehci` | 7 of 11 | the same |
| FreeDOS 1.4 | `qemu-xhci` | 7 of 11 | the same |

The checks not passed are those of the disk `FDISK` cannot reach (on MS-DOS 6.22, `FDISK` reaching every disk; on FreeDOS, the three disks listed and the partition made; on both, the partition table and its signature on the host), as in `docs/testing/dos-host-storage-fat12-fdisk.md`'s reading of the same stick before the fix. On SeaBIOS issue 0009 therefore stands; the fix takes effect only on a BIOS whose EDD 3.0 answer names its USB disks, and no such BIOS was read.

The signed `FDISK` reading (`--scenario fdisk`, the second stick an MBR with only its signature), on `piix3-usb-uhci`: MS-DOS 6.22 25 of 25, FreeDOS 1.4 25 of 25, as in its earlier record (25 of 25): 82h matched by section 4.5's rule, its device path not used for a signed disk (`no EDD 3.0 device path from the BIOS (size 26)`, `BIOS disk 82h: sector 0, CRC-32 4365969f`, then `is slot 1`), the shell's second `48h` call changing nothing for it.

## The first build: the blank stick served

With the first build (count and sector 0 alone), SeaBIOS's blank stick was matched and served and the whole flow completed, on each DOS and controller:

| DOS | Controller | Checks | `FDISK`'s table of disks (MB) | Partition made on disk 3 |
|---|---|---|---|---|
| MS-DOS 6.22 | `piix3-usb-uhci`, `usb-ehci`, `qemu-xhci` | 25 of 25 each | 255, 31, 63 | type `06h`, start 63, 129,969 sectors |
| FreeDOS 1.4 | `piix3-usb-uhci`, `usb-ehci`, `qemu-xhci` | 25 of 25 each | 1,023, 31, 63 | type `06h`, start 63, 130,977 sectors |

- The log gave `BIOS disk 82h: sector 0, CRC-32 b2aa7578, no boot signature: matched on the count and this sector only` (the first build's wording), then `BIOS disk 82h is slot 1 (QEMU QEMU HARDDISK): its INT 13h calls are served here`.
- `FDISK` reached it; the partition was made and is on the stick at the host (type `06h`, start 63, signature `55AAh`); the restart (MS-DOS 6.22's `FDISK` restarts the machine itself; after FreeDOS's, Ctrl+Alt+Del), after which the stick carries its MBR and is matched by section 4.5's rule; `FORMAT` (MS-DOS 6.22: 66,396,160 bytes, 32,420 units of 2,048 bytes; FreeDOS: 67,060,224 bytes, 32,672 units); the two files written through the driver's INT 13h service and compared; `CHKDSK` (32,387 and 32,639 units free); both files equal on the host.
- On FreeDOS, sector 0 of 80h and 81h had other CRC-32s at the start after `FDISK` than before it, in the signed reading as well: Free FDISK writes those sectors too. The match uses the sectors read at each start, so nothing follows from it here.
- With that build, each once on `piix3-usb-uhci`, MS-DOS 6.22 and FreeDOS 1.4, with their earlier records' counts: `--scenario stor --variant gpt` with `/R:3` 14 of 14 and 19 of 19 (`dos-host-storage-blocks-removal.md`); `--variant fat12` 14 of 14 each (`dos-host-storage-fat12-fdisk.md`); the signed `FDISK` reading 25 of 25 each.

These readings show what the match does once a disk is accepted; they are not readings of the second build, which refuses the same stick on SeaBIOS.

## What was not read

- A BIOS that gives its USB disks an EDD 3.0 device path naming USB, in QEMU or on a machine: the case where the second build serves a blank stick. A machine and real sticks; a stick as bought.
- The GPT and FAT12 readings with the second build (its change is in the reading of BIOS disks at INIT and the match of unsigned ones; those sticks are plugged in after loading).
- In QEMU: two equal blank sticks the BIOS numbered, an IDE disk of the stick's sector count, and question 340's case, a blank IDE disk beside a blank stick of its count that the BIOS did not number. The host test covers each; no reading does.
- `FDISK` on MS-DOS 7.1 and 8.0; OHCI.
