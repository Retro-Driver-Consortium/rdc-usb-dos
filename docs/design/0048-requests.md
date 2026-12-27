# 0048 requests: texts for the maintainers of the other rdc repositories

Task 4.24 of `docs/roadmap.md` (design record 0048, sections 4 and 10.5). Each request is written to be passed, as it stands, to the maintainers of the repository it names. None is decided here, and none changes code here. Where a request is answered, the answer is recorded beside it, with no date.

## 1. rdc-winhid: a backup extension of its own

**Request.** Before rdc-winhid's DOS and Windows 1.x to 3.x Setup edits `CONFIG.SYS`, `AUTOEXEC.BAT`, `SYSTEM.INI` or `WIN.INI`, it chooses a backup extension of its own for the originals it keeps.

**Why.** Its installer is derived from rdc-platform-drivers' and keeps `.WNP` (its `src/vxd/installer/winsetup.c`), which is the platform's extension. Two installers that keep originals under one name can give back each other's original at removal. rdc-usb-dos keeps `.RDU` and USBWIN 1.3 keeps `.WNU` (record 0048, section 4, the proposed saved originals and removal).

## 2. rdc-winhid: the DOS driver's INT 2Fh identity and the registration call

**Request.** rdc-winhid's DOS driver (`RDCHDRV.SYS`) keeps a documented INT 2Fh installation check that `RDCUDOS.SYS` can read at INIT, and it reserves the registration call of the pointer-source contract.

**Why.** Question 1212 (decided by the maintainers) gives INT 33h and the pointer-source contract to rdc-usb-dos, and IRQ 12, the auxiliary port and the INT 15h C2h answers to rdc-winhid. The contract is a record of this repository (task 4.20), to be written before rdc-winhid's Stage 3. It needs, from rdc-winhid: the installation check's function and signature, a version that a compatible caller can test, and the registration call's number, so that the record and both drivers use the same ones.

## 3. rdc-winhid and rdc-platform-drivers: versions in their owner files

**Request.** Each package's owner file on DOS and Windows 1.x to 3.x carries the installed package's version: rdc-winhid's `RDCHOWN.INI` at the boot drive's root (its record 0019, section 4, already has a `Version` key for each file), and rdc-platform-drivers' `PLATOWN.LST` beside its DOS pair, or another file it names.

**Why.** Section 10.5 of record 0048 has rdc-usb-dos Setup name each other rdc package it finds, with its version. Where an owner file gives no version, Setup says "version unknown". It changes none of the other package's lines or keys in either case.

## 4. rdc-usb-windows: the identities of the two Windows 95 stacks

**Request.** The Setup of rdc-usb-windows and the Setup of rdc-usb-dos agree on the files that identify each one's installed Windows 95 stack. Each Setup checks the other's files before it changes any controller binding, and refuses where it finds them.
- rdc-usb-dos's later Phase 11 release identifies itself by `RDCU95.VXD` in Windows' `SYSTEM` folder and its INF files in Windows' `INF` folder.
- rdc-usb-windows identifies itself by the files its Windows 95 kit places, and by the rdc-winwdm host it needs.

**Why.** D21 and question 5 allow only one of the two stacks on one Windows 95. Questions 1065 and 1066 (record 0038, sections 13 and 14) recommend detection by installed files at install time, and by CONFIGMG's driver bindings at run time. The Windows 95 driver of rdc-usb-dos comes with the later Phase 11 release, so this request names what that release needs from the other side.

## 5. Every rdc installer: the other packages' lines kept

**Request.** Each rdc installer that edits `CONFIG.SYS`, `SYSTEM.INI` or `WIN.INI` keeps the lines and keys of the other rdc packages as it finds them. A new line of its own is placed so that `RDCUDOS.SYS` still loads after every block device driver and after the platform's and rdc-winhid's lines (question 1213).

**Why.** Question 1216 (decided by the maintainers) allows the packages to be installed in any order. The recommended order (the platform and rdc-winhid, then rdc-usb-dos, then rdc-usb-windows) holds only where each installer keeps what the others wrote.
