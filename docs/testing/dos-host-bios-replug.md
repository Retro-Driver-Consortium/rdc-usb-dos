# A BIOS disk taken out, changed elsewhere and plugged in again, read in QEMU

Issue 0012 and design record 0015 (roadmap task 3.5; questions 391 and 400 to 409; issue 0013). **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| Before | The branch's base at `6f2d685`: `RDCUCORE.BIN` 199,076 bytes, SHA-256 `19bf0af6083550bfcecac8fbb0fc0a28549bfcf20d002002af12218e4210226e`; on OHCI the test build's, whose `RdcUsbOhciOutPackets` QEMU's OHCI needs |
| `RDCUDOS.SYS` before | 30,816 bytes, `edb080451d26e2488c7b00e647657697efce4d457e6b9f14d22521dfe87d5c37` |
| rdc-usb-core, rdc-usb-class-drivers, before | `0877504bd0da92e5b809ec03bdca66a0d69dbb95`, `427c03e71f57afc5d51a094e2e22e9dd9fffec97` |
| After | "The form as built", below |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`; the base images of `docs/testing/winusb-1.2-baseline.md`, MS-DOS 6.22 and FreeDOS 1.4, the XMS driver alone, `BUFFERS=20`; `piix3-usb-uhci`, `pci-ohci`, `usb-ehci`, `qemu-xhci`; one 32 MB FAT16 `usb-storage` stick with a serial number, which SeaBIOS numbers `81h` and DOS mounts as `D:`.

## What each run did

`replugrun.py`. At the prompt `DIR D:`, a file read from `D:` and 8 KB written to it (or, order *hold*, then a program that holds a file open with 100 bytes written and not flushed; order *late*, 64 KB copied to it as the last thing). The stick is unplugged through QMP, QEMU lets its image go, the image is saved, changed on the host and saved again, and the stick plugged in again at the same port. Then (*hold*) the program writes 5,000 bytes more, commits and closes; `DIR D:`, `DIR D:\SUB`, `TYPE D:\OLD.TXT`, 64 KB copied to `D:\NEW.BIN`, `DIR D:`, each critical error answered F. When QEMU has closed the image it is compared with the changed one sector by sector.

The changes: *none*; *files*, the host adds `HOST.BIN` (64 KB) in the root, replaces `OLD.TXT` and deletes `GONE.TXT`; *deep*, a 64 KB file added in a subdirectory, its clusters past the first FAT sector's; *format*, a new volume of half the size in the same place; *other*, another stick of the same model and serial number, 48 MB, with files of its own.

## Before

| Change, order | DOS | Controllers | Cache | What the final image held |
|---|---|---|---|---|
| files, copy | MS-DOS 6.22, FreeDOS 1.4 | UHCI, OHCI, EHCI, xHCI | none; `SMARTDRV` / `LBACACHE` | 16 of 16: `HOST.BIN` gone from the directory, 31 of its and `OLD.TXT`'s clusters overwritten by `NEW.BIN`, the old `OLD.TXT` entry back; a sector of each FAT and of the root directory DOS's old one with its own new file; no error shown |
| files, hold | both | all four, no cache; UHCI also with each cache; OHCI `SMARTDRV` | | 11 of 11: the same, and `OPEN.TXT` written over them |
| files, late | both | UHCI | none; each cache | 4 of 4: as files, copy |
| deep, copy | both | UHCI | none; each cache | 4 of 4: `DEEP.BIN` and `NEW.BIN` share clusters, 32 clusters of `DEEP.BIN` overwritten |
| format, copy | both | UHCI | none | 2 of 2: `HOST.BIN` gone, 51 of the new volume's clusters overwritten, `NEW.BIN` not readable as written |
| other, copy | both | UHCI | none | 2 of 2: both files gone, the other stick's FATs, all 32 root directory sectors and data written |
| none, copy and hold | both | UHCI | none | 4 of 4: the stick as it should be (the measure) |

In each the log said `BIOS disk 81h is slot 0 ...: its INT 13h calls are served here` after the plug.

## The form as built: never served again (question 407)

`RDCUCORE.BIN` 216,060 bytes, SHA-256 `8c0e458e8c055a5e3cd37b30c83ae2613de38626f50521f8d88285649284b7e7`; on OHCI the test build's, 216,616 bytes, `246e580c65445eea76f3b94de52fee095c7907120d7deb8f95b5f73eed9bf769`; `RDCUDOS.SYS` 30,944 bytes, `3aa5617a467d1cb36af015f461b3061876179600b8a6769f28c29b985ebcf96a`; rdc-usb-core `96f64d3fe05ebcd14e28a1d77524efbb0cb77072`, rdc-usb-class-drivers `7aa690d10280caf6faa0d4a047a6e8c4454550ea`. `bmmodel` 75 checks, 0 failures; `bmalter.py` 45 altered copies, each failed as it must; `scripts\build.ps1 -Target src` passed whole. 49 runs, each once:

| What | DOS, controllers, cache | The final image | The old letter; the disk |
|---|---|---|---|
| Unplugged, changed (*files*, copy), plugged in again | both; UHCI, OHCI, EHCI, xHCI; UHCI with `SMARTDRV` / `LBACACHE` too | 10 of 10 byte for byte as changed | "not ready"; letters of its own |
| Unplugged and plugged in again unchanged (*none*, copy) | the same | 10 of 10 byte for byte as it was unplugged | The same |
| A file held open meanwhile (*hold*), changed and unchanged | both, UHCI | 4 of 4 | The same; the 100 bytes in DOS's buffers and what was written after are lost, with DOS's errors |
| Another stick of the same model and serial number | both, UHCI | 2 of 2 as it was plugged in | The same |
| The hub it is on unplugged, both plugged in again | both, UHCI and xHCI | 4 of 4 | The same |
| APM suspend, the disk left in (`APMCALL S`) | both, UHCI and xHCI | 4 of 4 | The same (question 409) |
| APM standby, the disk left in (`APMCALL B`) | both, UHCI and xHCI | 4 of 4 | The same |
| Windows' broadcasts of 386 enhanced mode, the disk left in (`WINSIM`) | both, UHCI and xHCI | 4 of 4 | The same |
| The disk out: `DIR D:`, a copy to `D:`; then plugged in | both, UHCI | 2 of 2 | The same; `Not ready`, `drive not ready` |
| A primary and two logical drives (`ext`), unchanged; two primaries (`two`), the second changed | both, UHCI | 4 of 4 | The same; before the unplug no volume had a letter beside DOS's (issue 0013), where MS-DOS 6.22 had `G:` and `H:` besides |
| A FAT32 of 500 MB, changed | FreeDOS, xHCI | 1 of 1 | The same |

In every run the log has `its disk is gone; its calls are answered "not ready" until a restart` and, at the return, `it was away: not served again until a restart, letters of its own`, and one letter for each of its volumes, read by `DIR` at the end (but in the `SMARTDRV` runs, which ended before it). Without a cache each run's commands at the old letter cost MS-DOS 6.22 3 to 5 critical errors in order copy and 15 in order hold, FreeDOS 5 to 7 and 21, each answered F, and the prompt came back; the disk-out runs 10 and 16. The 2 `SMARTDRV` runs ended in its box at the first write to the old letter, which came back at each of five Retries; they were ended there, the image unchanged. `DIR` of the old letter right after may still be answered from DOS's buffers.

`hostrun.py --part 5`, main, on MS-DOS 6.22, EHCI, raw, and FreeDOS 1.4, xHCI, VCPI: 52 of 52 checks each.

**The departures before the match, read after** (`RDCUCORE.BIN` 216,200 bytes, `948819f0d8c3f70ec46a3fc7a4439367d8a9031eebb40aba803e972b25676c1c`; on OHCI the test build's, 216,756 bytes, `3a5a6feeee3a37e79f8d300026a5440df55e5161c1d161593d567a983f05924a`; `bmmodel` 108 checks, `bmalter.py` 53 altered copies). `--event bootswap` on MS-DOS 6.22 and FreeDOS 1.4, UHCI: the stick taken out while the driver waited for the disks at loading, another with its serial number and other contents plugged into its port, the stick into port 2. Both runs made it in time: the other in slot 0, the stick in slot 1 registered for the first time, `BIOS disk 81h matches slot 1, but 1 storage device(s) left since the driver's start`, `D:` "not ready", `E:` and `F:` for the two, the stick's image unchanged. Unplugged and plugged in again unchanged: MS-DOS on UHCI and OHCI, FreeDOS on EHCI and xHCI, served at boot and not after, 4 of 4.

**A medium moved between readers before the match, read after** (`--event mediaswap --change none`, xHCI, MS-DOS 6.22 and FreeDOS 1.4, each once, single; the build of the departure a command meets (design record 0015, section 2): `RDCUCORE.BIN` 216,624 bytes, SHA-256 `5f48c170c4ff64a2926e5aa2dce05fbc5813f21b2028fec3cee593f3f93e9feb`; `RDCUDOS.SYS` 31,248 bytes, `a3b5b3f21f86ff3d6519d39ea39f5d79f57fcccb17c7557873b58a5979a7e347`, as each run's `result.json` names them; rdc-usb-core `96f64d3fe05ebcd14e28a1d77524efbb0cb77072`, rdc-usb-class-drivers `7aa690d10280caf6faa0d4a047a6e8c4454550ea`; `scripts\build.ps1 -Target src` passed whole, with `bmmodel` 134 checks, 0 failed, `bmalter.py` 56 altered copies, `rwmodel` 114 checks, 0 failed, `rwalter.py` 9 altered copies, each failed as it must): the stick a removable medium in a reader (QEMU's `usb-storage` with `removable=on`), taken out of it through QMP while the driver waited for the disks at loading, the reader left in, and put into a second reader of another serial number on port 2. Each run's driver log (`e9.log`) and `result.json` are kept with the run, untracked. In both logs: slot 0 and slot 1 registered as disks; the match's read of slot 0 met `read of 1 at 0: SRB status 84, SCSI status 02, sense 6/3a/00, 0 moved`, then `slot 0: the disk is lost: nothing more is sent for it`, and no further line of slot 0's commands follows (the log names a command where it fails); `BIOS disk 81h is slot 1`, then at the match's end `slot 1 is not served: 1 departure(s) of a storage device or a medium seen since the driver's start: its INT 13h calls are answered "not ready" until a restart`; `disk0: no volume DOS can use`; `BIOS disk 81h: slot 1 has its disk's identity, but it was away: not served again until a restart, letters of its own`; `disk1 part 0 -> E:`; later `slot 0: medium out` and `slot 0: the disk is gone`. At the prompt `DIR D:` and the copy to it met the critical error "not ready" (MS-DOS 6.22: `Not ready reading drive D`; FreeDOS 1.4: `drive not ready`), each answered F; `DIR E:` listed the stick's `OLD.TXT`, `GONE.TXT` and `SUB`; the image compared with the one in use differed in no sector. The departure a command meets after the match, a served disk's 6/3Ah answered by another medium, is not shown by these runs, in which the 6/3Ah came at the match's own read; it is read on the host model (`rwmodel`, design record 0015, section 7), as the case of a medium moved between readers is (`bmmodel`, sequences 12 to 14). The runs of the builds before this one are not counted here, their logs not kept.

Not read: Windows itself (its broadcasts were made by `WINSIM.COM`), a suspend that takes power, a machine started from the disk taken out, MS-DOS with more than 16 drives.

## The two forms before (removed)

A watch of the disk's sectors, compared at its return, was built twice and read: the first form watched the first partition and at most 512 sectors of its FAT, the second every FAT volume and the whole FAT. Each left every changed image of its readings as changed but for two: the first form served a disk whose logical drive or second primary had changed, and the file written there by the host was lost on both DOSes (4 of 4). Question 407 decided against either.

## What each DOS shows for a disk that is gone (question 391)

The stick out, change *none*: `DIR D:` (answered from DOS's buffers, no error), then `COPY C:\RDCU\F64K.BIN D:\G.BIN`; the stick plugged in again, written and compared (the same, in every run). `AAh` the driver before; `80h` the same driver with `I13STAT.COM`, and then the driver after, which gave the same words. The stick's return is as in the first form's readings here; as built it gets letters of its own (above).

| DOS | Cache | `AAh` | `80h` |
|---|---|---|---|
| MS-DOS 6.22 | none | `General failure writing drive D`, Abort, Retry, Fail | `Not ready writing drive D`, Abort, Retry, Fail |
| MS-DOS 6.22 | `SMARTDRV` | its box, `A serious disk error has occurred while writing to drive D. Retry (r)?` | the same box (and with `03h`, the same) |
| FreeDOS 1.4 | none | `Error writing to drive D: DOS area: general failure` | `Error writing to drive D: DOS area: drive not ready` |
| FreeDOS 1.4 | `LBACACHE` | `LBACACHE flush: write error.aa81/CHS#0001` five times, then as without it | the same with `.8081`, then as without it |

One critical error in each run without `SMARTDRV`, F. Under `SMARTDRV` the stick was plugged in with the box up; after one Retry (an R) its prompt came back and both files were whole. The driver does not see the plug while the box is up and does so after the key.

## WINUSB 1.4-pre's mark of the DPB, made by a test program

The driver before, UHCI, change *files* unless said. `DPBMARK.COM` after the plug (order copy), or `HOLD.COM` itself before it writes on (order hold), sets `D:`'s DPB access byte (`18h`) to `FFh`.

| DOS | Order | Cache | What was left |
|---|---|---|---|
| MS-DOS 6.22 | copy | none; `SMARTDRV` | Right: the new directory listed, `HOST.BIN` and `OLD.TXT` whole, `NEW.BIN` beside them; *deep* the same |
| MS-DOS 6.22 | hold | none | `Invalid disk change writing drive D`, `Please insert volume` with a name of no volume and serial `0000-0000`; F; then 31 clusters of `HOST.BIN` overwritten, its chain cut to one cluster, 3 lost clusters |
| MS-DOS 6.22 | hold | `SMARTDRV` | The same box; `HOST.BIN` gone, 31 clusters overwritten, the old directory back: as with no mark |
| MS-DOS 6.22 | hold, change none | none | The same critical error on a disk that had not changed; the commit failed |
| FreeDOS 1.4 | copy | none | Right, *deep* too |
| FreeDOS 1.4 | copy | `LBACACHE` | `HOST.BIN` gone, 31 clusters overwritten: the cache answered with the old sectors |
| FreeDOS 1.4 | hold | none; `LBACACHE` | `HOST.BIN` gone, 31 clusters overwritten, no error |
| FreeDOS 1.4 | hold, change none | none | As it should be |

## Runs not counted

Runs that lost their QEMU connection on a loaded host, or were ended with the script that started them, were made again; five runs of an earlier build of the change were made again with the one named. The runs under `SMARTDRV` with the disk out waited 60 s for a prompt the box had already given back; their images were compared all the same.
