# The image file held to its header's length, read in QEMU and 86Box

Readings for issue 0014 (design record 0002, section 4.38; roadmap question 470). Emulator readings, each single; no machine was read.

## What was built

Branch `wt/dosdead` at `3fdf190`, rdc-usb-core `86e0fd7e8b15f0a006f8fc1913b2141853daa9ff` and rdc-usb-class-drivers `427c03e71f57afc5d51a094e2e22e9dd9fffec97`, checkouts at those commits, by `scripts\build.ps1 -Target src`, every host test passing; `dosranges.py check`: 0 failures. The images padded by 8 bytes (the release) and 12 (the test build). `scripts/build.sh`: its syntax read by bash and its padding commands run alone in Linux, giving the same file; the whole Linux build was not run.

| File | Bytes | SHA-256 |
|---|---|---|
| `RDCUDOS.SYS` | 30,992 | `6b54873be835a708a0bc513536e7a499f68471537034b94a033cc47b5b0a0042` |
| `RDCUCORE.BIN` | 207,360 | `cc69c9106a093865d9ba10a81a7035033637ea40bb8473e4cbab81313fa49d65` |
| Without the check: `RDCUDOS.SYS` of `fb27f76` | 30,944 | `b7683b4ff6a7aa54f2693185ff7f153417f7902ac99e04bb6f6b28cd9572e42e` |
| Without the check: `RDCUCORE.BIN` of `fb27f76` | 207,352 | `dbe0ff91316addb7628a4eb01384c39664080b976d776ef9c8581f319d04cd88` |

QEMU 11.1.0, its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, `piix3-usb-uhci` with nothing attached, each start on a qcow2 overlay over its base image, the base only read and the overlay deleted; MS-DOS 6.22 and FreeDOS 1.4 as in `docs/testing/winusb-1.2-baseline.md`.

## The readings

`tests/dos-host/loadrun.py`, the cases as its head comment gives them. Each refusal: the prompt reached, no exception.

| Case | MS-DOS 6.22 | FreeDOS 1.4 |
|---|---|---|
| `whole`, the XMS driver alone and with the memory manager (VCPI) | installed | installed |
| `nohc`, no USB controller | `no USB controller started`, `not installed`, the prompt | the same |
| `short1`, `shortsec`, `short16k`, `cut`, `long1`, `long16k`, `hdr` | `RDCUCORE.BIN is invalid`, each | the same, each |
| `cut` with VCPI; `cut` with `/Q` | `RDCUCORE.BIN is invalid`, each | the same, each |
| `chain`, the XMS driver alone | `cannot read C:\RDCU\RDCUCORE.BIN` (DOS gives an error) | `Bad FAT value` twice, then `RDCUCORE.BIN is invalid` |
| `chain` with VCPI | refused, one of the two lines, the prompt | the same |
| Without the check, `cut` | exception `0Dh`, no prompt | exception `06h`, no prompt |
| Without the check, `short16k` | exception `0Eh`, no prompt | exception `0Eh`, no prompt |
| Without the check, `chain` | `cannot read`, the prompt | no prompt and no report within 70 s; an exception in an earlier start |

**The issue's own floppy** (its first 1,474,560 bytes, all a 1.44 MB drive reads) in QEMU, its own driver files, with a UHCI that works: `Bad FAT value: 0x00000b21` three times and an exception `0Eh` at `80025ED1`. The same driver files on a floppy whose clusters all lie on the disk: `UHCI at 00:03.0`, the drives, the prompt; this branch's files on such a floppy the same. So the fault needs no stuck controller, and an altered QEMU was not built.

**86Box 6.0, the 430VX machine of the issue** (its UHCI a stub whose reset never completes), FreeDOS 1.4 from a floppy whose clusters all lie on the disk, this branch's files: `RDCUDOS: no USB controller started`, `RDCUDOS: not installed`, and the prompt, as MS-DOS 6.22 had it there.

## The header checked as well

Read again after the header's addresses were checked (`rdcu_hdr_sane`), on the branch with `dev` at `40c4fa5` merged, `324bb7c`, rdc-usb-core `96f64d3fe05ebcd14e28a1d77524efbb0cb77072` and rdc-usb-class-drivers `7aa690d10280caf6faa0d4a047a6e8c4454550ea`: `RDCUDOS.SYS` 31,248 bytes, `a3b5b3f21f86ff3d6519d39ea39f5d79f57fcccb17c7557873b58a5979a7e347`; `RDCUCORE.BIN` 214,160 bytes (no padding needed; the test build's 4), `e72a63f2cac65582b3380aa8af05e3aff71c2ac1e17e49d2e114e3c90dcf86bf`. The sources of both are as at that commit; after it only `loadmodel.c` and documents changed.

- `loadmodel`: 250 checks, 0 failures. Each of the twelve conditional jumps, subtractions and the complement of `rdculd.inc` taken out in turn: eleven fail it; the one that does not, `+12` below `+8`, is also implied by the stack's checks.
- `loadrun.py` in QEMU, 23 starts on each of MS-DOS 6.22 and FreeDOS 1.4, all as required: every case of the first table again with this build, `nohc` now held to its line `no USB controller started` on the screen, and the eight malformed headers (`h-end0`, `h-end64`, `h-end`, `h-img`, `h-ent`, `h-ent0`, `h-stk`, `h-64`), each `RDCUCORE.BIN is invalid` and the prompt; `h-ent` with VCPI as well. The floppies and 86Box were not read again.

## Not read

A machine. A disk that gives wrong bytes with no error. A cut file through a disk cache. MS-DOS from a floppy with such a chain.
