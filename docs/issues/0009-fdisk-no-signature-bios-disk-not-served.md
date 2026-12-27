# 0009 - A USB disk the BIOS numbered, with no boot signature, is not served: FDISK cannot reach it

**State:** fixed only where the BIOS identifies its USB disks; open on SeaBIOS. Found by the readings of `docs/testing/dos-host-storage-fat12-fdisk.md` (emulator readings, single). Fixed by roadmap question 300's option (a), an independent review agreeing, with question 340's option (b) (confirmed by the maintainers, "Keep fail-closed"; first taken on the independent review's view), question 300 decided under the maintainers' standing instruction: design record 0002, section 4.34, `src/dos/rdcubm.c` and the shell's `rdcuinit.inc`. Such a disk is now served only where the BIOS's EDD 3.0 device path says it is USB; QEMU's SeaBIOS gives its USB disks no device path, so in QEMU the blank stick is still not served and `FDISK` still cannot reach it (`docs/testing/dos-host-storage-blank-fdisk.md`, emulator readings, single). No BIOS that names its USB disks, and no machine, was read.

## What was observed

A USB stick that the BIOS numbered at boot and whose first sector holds no `55AAh` signature (a new, all-zero stick) is not matched by the driver, and nothing answers its INT 13h calls after the take-over:

- The driver's log, MS-DOS 6.22 and FreeDOS 1.4: `BIOS disk 82h: sector 0, CRC-32 b2aa7578, no boot signature: not matched`, then `3 BIOS disk(s), 3 read for the match`. The other stick of the run, with a partition table, is `BIOS disk 81h is slot 0 ...: its INT 13h calls are served here`; the blank one gets no such line.
- MS-DOS 6.22's `FDISK`, started at the prompt: its menu, then `Unable to access Drive 3.`; Esc ended `FDISK`.
- FreeDOS 1.4's `FDISK` (Free FDISK 1.4.3): its table of fixed disks lists two disks (1,023 MB and 31 MB) and not the third.
- The measure, the same machine, the same two sticks and no driver (`--no-driver`): `FDISK` on MS-DOS 6.22 lists three disks (255, 31 and 63 MB), makes a primary partition on the third, restarts the machine, `FORMAT E:` makes the volume, a 1 KB and a 64 KB file are written and compared, and the files and the partition table are found on the host's copy of the stick. So the failure is with the driver loaded, not the stick or the BIOS.
- The case beside it, read as well: the same second stick with an MBR holding only its signature and no partition entry is matched (`BIOS disk 82h is slot 1 ...`), and `FDISK` on MS-DOS 6.22 and FreeDOS 1.4 reaches all three disks, shows the first stick's FAT16 partition, makes the partition on the second, and after the restart `FORMAT` makes a volume that is written, compared, checked by `CHKDSK` and found on the host, each on UHCI, EHCI and xHCI (the test record, 25 of 25 in each of the six).

## The cause as read

`rdcu_stor_bios` (`src/dos/rdcustor.c`) marks a BIOS disk `bad` when its first sector has no `55AAh` signature, and `match_all` skips a disk so marked, so `serve_bios` is never called for it: no storage unit is bound to the BIOS disk and the driver's INT 13h service has no answer for its number. Section 4.5 of design record 0002 documents this: a BIOS disk the driver cannot match is left to the BIOS, the match being the sector count and the CRC-32 of each sector the BIOS read at boot. That documented behaviour fails for `FDISK` here, because the driver has taken the controller over and the BIOS can no longer reach the disk. Where the calls of an unmatched number go, and why they fail with the driver's controller taken over, was not traced; the readings show only the effect on `FDISK`.

## On what

QEMU 11.1.0 with its SeaBIOS, `piix3-usb-uhci`, two `usb-storage` sticks attached at boot (a 32 MB stick with one FAT16 partition, a 64 MB stick all zero), the IDE disk of MS-DOS 6.22 and of FreeDOS 1.4 (the base images of `docs/testing/winusb-1.2-baseline.md`), the release build at rdc-usb-core `c14f4fa` and rdc-usb-class-drivers `427c03e`. Emulator readings; no machine read, and a real stick with an unsigned first sector (as bought) was not read.

## The fix

A BIOS disk whose sector 0 has no signature now keeps its sector count and the CRC-32 of that sector as its evidence, and is served by a disk of the storage core only when all of these hold: the BIOS says by its EDD 3.0 device path (INT 13h `48h` asked for 66 bytes: size, key, length and checksum valid, interface type `USB`) that it is a USB disk; the BIOS gave its count by `48h`; no other BIOS disk (IDE, USB, or one whose sector the BIOS failed) has that count or a count that cannot be told from it; and exactly one disk not already serving a BIOS disk has the count and the same sector 0. Otherwise it is left to the BIOS as before, with a log line naming the rule; two disks matching it are not answered "not ready" (design record 0002, section 4.34). A disk with a signature is matched as before.

The USB rule (question 340) is there because without it a disk the BIOS does not call USB could be served from a USB disk: an unsigned IDE disk and a stick of its count that the BIOS did not number (a blank stick, or one whose sector 0 alone was erased, with data elsewhere) would match, and the IDE disk's writes would go to the stick. It fails closed: on a BIOS that does not name its USB disks, a blank stick is left as it was before the fix.

Host test: `tests/dos-host/bmmodel.c` (41 checks: a blank stick the BIOS names USB matched; two equal blank sticks refused; an IDE disk with the same count refused; question 340's case, a blank IDE disk and an unnumbered blank stick of its count, not matched; a valid USB path returned with EDD 3.0's size of 30 matched; a missing or invalid device path refused; a signed disk matched as before; and the cases beside them) and 18 altered copies of `rdcubm.c` built by `tests/dos-host/bmalter.py`, the USB check skipped among them, each of which it fails; both run by `scripts\build.ps1 -Target src` and `scripts/build.sh`.

## The readings after the fix

`readrun.py --scenario fdisk --variant blank`, the all-zero 64 MB stick and the 32 MB FAT16 stick attached at boot, the driver loaded, on MS-DOS 6.22 and FreeDOS 1.4, each on `piix3-usb-uhci`, `usb-ehci` and `qemu-xhci` (`docs/testing/dos-host-storage-blank-fdisk.md`):

- **The build the branch holds** (`RDCUCORE.BIN` 199,076 bytes, SHA-256 `19bf0af6083550bfcecac8fbb0fc0a28549bfcf20d002002af12218e4210226e`, read on UHCI; the build before it, which refused a returned size of 30, on all six): SeaBIOS answers the 66-byte call for its USB disks with 26 bytes and no device path (`no EDD 3.0 device path from the BIOS (size 26)`), so the driver logs `BIOS disk 82h: no boot signature, and the BIOS does not say it is a USB disk: not matched, left to the BIOS`, and `FDISK` behaves as in "What was observed": MS-DOS 6.22's says `Unable to access Drive 3.`, FreeDOS's lists two disks, on all six. The signed `FDISK` reading is unchanged.
- **The first build, without the USB rule** (`RDCUCORE.BIN` 198,432 bytes, `2122e427c5e388f68823bf296a31aae2d8c13ad0e15120d670d9b28e8f8d73ea`): the blank stick was served and the whole flow completed on all six (25 of 25 in each): `FDISK` listed three disks, made the partition, the restart, `FORMAT`, files written and compared, `CHKDSK`, the table and files on the host. That build is not the fix; it shows what the match does once a disk is accepted.

## What would close it on SeaBIOS

A BIOS that names its USB disks in its EDD 3.0 answer, read with the blank stick; or a change of SeaBIOS's answer. Not read: a machine, a real stick as bought, a BIOS other than SeaBIOS.
