# The DOS driver at its edges: the generic IOCTL's query, INT 13h, nesting and one call's cost, read in QEMU

Readings for design record 0018 (section 8, ideas 1 to 4 and 6; section 9, P1 to P3) and design record 0002, section 4.39 (F1). Emulator readings, each single; no machine was read.

## What was built

| Build | What it is | `RDCUDOS.SYS` | `RDCUCORE.BIN` |
|---|---|---|---|
| With F1 | Branch `wt/jaifix` at `fca24fb` (`dev` at `97d22ef` merged), by `scripts\build.ps1 -Target all`: its `src` part completed, every host test passing (`blkmodel` 887 checks, 0 failures; `fsalter.py` 83 altered copies, each failed); its `candidate` part did not run (below) | 31,248 bytes, `a3b5b3f21f86ff3d6519d39ea39f5d79f57fcccb17c7557873b58a5979a7e347`, the same bytes as at `324bb7c` (`docs/testing/dos-host-image-length.md`) | 216,608 bytes, `8129f58f5eee50c2c2761950db453bccc707c01e9a2257e2cf69c87b65980836` |
| Before, the measure | The branch at `7c36aa6`, before F1 and before `dev`'s later merges, by `scripts\build.ps1` | 31,056 bytes, `c31f3b138ab423d13601082d6ff825975a3ca1b805a71c8e0645ac9bb84fcc06` | 214,160 bytes, `e72a63f2cac65582b3380aa8af05e3aff71c2ac1e17e49d2e114e3c90dcf86bf` |

Both with rdc-usb-core `96f64d3fe05ebcd14e28a1d77524efbb0cb77072` and rdc-usb-class-drivers `7aa690d10280caf6faa0d4a047a6e8c4454550ea`, checkouts at those commits. `dosranges.py check`: 0 failures. `-Target all` stopped in its `candidate` part: the loop over the test image's strings (`scripts/build.ps1`, 522) names its variable `$s`, and PowerShell's names ignore case, so it replaces `$S`, the candidate's source folder; NASM was then given `no command sent\dos\winstor.asm`. Not changed on this branch.

QEMU 11.1.0, its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, `piix3-usb-uhci`, each start on a qcow2 overlay over its base image, the base only read and the overlay deleted. MS-DOS 6.22 and FreeDOS 1.4 as in `docs/testing/winusb-1.2-baseline.md`; MS-DOS 7.1 is the Windows 98 SE disk of `docs/testing/dos-host-dos-modes.md` (its qcow2 image SHA-256 `827f89f593c70f0cc310dd3a73b8c8f5c4ddebfb45c2ed5aed4fb876150d56ee`, a raw copy), started to its prompt. Jemm 5.87's `JEMM386.EXE` and `JEMMEX.EXE` (`docs/references/README.md`). The scripts: `tests/dos-host/edgerun.py` with `ioctlq.asm`, `ioctltr.asm`, `i13edge.asm`, `i13gone.asm`, `nest13.asm` and `callcost.asm`, the scenarios as its head comment gives them. The sticks are made on the host: 64 MB, FAT32 for `query` and `trace` (FAT16 on MS-DOS 6.22), FAT16 for the others.

## The generic IOCTL's query (F1)

`query`: `IOCTLQ` on the stick's letter and on `C:`; the minor codes each category's query says are served, and the calls `60h`, `66h` and `67h` of each made.

| DOS | Build | Category `08h` | Category `48h` | Calls of `48h` |
|---|---|---|---|---|
| MS-DOS 6.22 | Before | The ten | None | Refused by DOS, `0001h` |
| MS-DOS 6.22 | With F1 | The ten | None | Refused by DOS, `0001h` |
| FreeDOS 1.4 | Before | The ten | None | Served |
| FreeDOS 1.4 | With F1 | The ten | The ten | Served |
| MS-DOS 7.1 | Before | The ten, and `4Ah`, `6Ah` | `4Ah`, `6Ah` alone | Served |
| MS-DOS 7.1 | With F1 | The ten, and `4Ah`, `6Ah` | The ten, and `4Ah`, `6Ah` | Served |

The ten are `40h`, `41h`, `42h`, `46h`, `47h`, `60h`, `61h`, `62h`, `66h`, `67h`. `C:`, the IDE disk, for comparison: MS-DOS 6.22 the ten and `68h` of `08h`, none of `48h`; FreeDOS 1.4 `46h`, `47h`, `60h`, `66h`, `67h` of both; MS-DOS 7.1 fifteen (the ten, `48h`, `49h`, `4Ah`, `68h`, `6Ah`) of both. MS-DOS 7.1 answers `4Ah` and `6Ah` itself, of the stick as of `C:`; the judgement leaves those two out there.

`trace`: `IOCTLTR` resident, then `CHKDSK`, `LABEL`, `FORMAT` and `CHKDSK` of the stick (on MS-DOS 7.1 `SCANDISK /CHECKONLY` as well); each generic IOCTL and query made, with its carry flag (`4411h` and `440Dh`, BX the drive and CX the code).

| DOS | Build | Queries of the stick (`4411h`), answer | Calls of `FORMAT` (`440Dh`) | Boot sector after `FORMAT` |
|---|---|---|---|---|
| MS-DOS 6.22 | Before | `0873h` refused (BX `0904h`), `0867h` served, `0868h` refused, `0846h` served | `0840h`, `0842h`, `0846h`, `0860h`, `0867h` | Serial `00000000`, label `NO NAME`, type `FAT12` |
| MS-DOS 6.22 | With F1 | The same | The same | The same |
| FreeDOS 1.4 | Before | None | `084Ah`, `0860h`, `4860h`, `4867h`, `486Ah` | Not recorded |
| FreeDOS 1.4 | With F1 | None | The same | Serial `346F1025`, label `EDGE2`, type `FAT32` |
| MS-DOS 7.1 | Before | `0873h` (BX `0E04h`), `4846h`, `4867h`, `4868h`, each refused | `084Ah`, `086Ah`, `4840h`, `4842h`, `4860h` | Serial `00000000`, label `NO NAME`, type `FAT32` |
| MS-DOS 7.1 | With F1 | `0873h` refused, `4846h` served, `4867h` served, `4868h` refused | `084Ah`, `086Ah`, `4840h`, `4842h`, `4846h`, `4860h`, `4867h` | The same as before |

No `440Dh` call of the trace was refused but `0870h` (`CHKDSK` on MS-DOS 7.1, either build), which `dos_ioctl` does not serve. `CHKDSK` and `LABEL` on the three, and `SCANDISK` on MS-DOS 7.1, asked no query. With F1, MS-DOS 7.1's `FORMAT` now makes the two calls the query used to refuse; nothing else changed on any DOS. The `FORMAT` of either MS-DOS printed a volume serial number, and the stick's boot sector holds none, with either build: `dos_ioctl` answers `46h` (set media ID) done and writes nothing (`src/common/rdcublk.c` 1001; WINUSB 1.4-pre's `blk.c` 967 the same), and MS-DOS 6.22 made that call before F1 as well. Not changed here. The FreeDOS rows of the build before are of an earlier form of `edgerun.py`, which kept every line of the trace and not the boot sector.

## INT 13h of a BIOS disk the driver serves (B2, B4; idea 1)

`edge`: `I13EDGE 81` on a stick SeaBIOS numbered `81h`, the driver serving it after loading; with `--no-driver`, the BIOS's own answers. Thirty cases on each DOS, each judged; after them the stick's image is the same bytes as before (sectors 10 to 12 written and put back). With either build and on both DOSes: SP, DS, ES, SI, DI and BP kept in every case, and BX, CX and DX as well in every case but functions `08h`, `15h` and `41h`, which answer in them and of which `I13EDGE` does not check those three; IF kept.

| Case | MS-DOS 6.22 and FreeDOS 1.4, either build: CF, AH | The BIOS (`--no-driver`) |
|---|---|---|
| Sector number 0, read and write (B2), and the status after | CF set, `04h`; status `04h` | CF set, `01h` |
| Count 0 | CF clear, `00h`, AL 0 | CF set, `01h` |
| 128 sectors; 4 sectors across a 64 KB boundary | CF clear, AL 128 and 4 (B4) | The same |
| Packet with buffer `FFFFFFFFh` | CF set, `01h` | CF clear |
| Packet past the end, over the end, at a high LBA | CF set, `04h` | CF set, `01h`, `0Ch`, `01h` |
| Packet of 8 bytes | CF clear, `00h`, the count 1 | The same |
| Packet count 0 | CF clear, `00h`, the count 0 | The same |
| Functions `05h`, `0Ah`, `0Bh`, `46h`, `F0h` | CF set, `01h` | `05h` CF clear; `46h` `B2h`; the others `01h` |
| `41h` (extensions present) | CF clear, `21h` | CF clear, `30h` |
| `08h`, `15h`, `48h`, reads and writes of sectors 10 to 12 | As the BIOS | - |

The same thirty answers on both DOSes and with both builds, the BIOS's as well: SP, DS, ES, SI, DI and BP kept in every case, and BX, CX and DX as well in every case but functions `08h`, `15h` and `41h`, which answer in them and of which `I13EDGE` does not check those three. IF was kept by the driver in every case; the BIOS's handler returned with IF clear in every case.

## A BIOS disk that is gone (section 3.2; idea 2)

`gone`: the first stick at boot (BIOS `81h`), a second plugged in after loading; the first unplugged and `I13GONE 81` run (reads and writes by CHS and by packet, at LBA 10, 40 and 70,000); a third plugged into its port and `I13GONE 81` again. On both DOSes and with both builds every call answered with CF set, and the second's and the third's images were the same bytes after it as before: no other disk was reached. The status: `AAh` with the build before, `80h` with F1's build, which carries record 0015 (question 391).

## Calls into the driver from interrupt handlers (B1; idea 3)

`nest`: `NEST13` copies 2 MB from `C:` to the stick's letter, then to the BIOS disk's, while its INT 08h and INT 09h handlers (keys sent by QEMU) call INT 13h `02h` of `81h` and the driver's `RDCU_FN_INFO`; they call DOS for nothing. Both copies were compared on the host and are the file copied.

| DOS | Build | Copy to | Calls, from INT 08h / INT 09h / with InDOS set | INT 13h of `81h`: served / `AAh` / other | `RDCU_FN_INFO`: served / busy / other |
|---|---|---|---|---|---|
| MS-DOS 6.22 | Before | The stick's letter | 57 / 14 / 71 | 71 / 0 / 0 | 8 / 63 / 0 |
| MS-DOS 6.22 | Before | The BIOS disk's | 59 / 19 / 78 | 16 / 62 / 0 | 16 / 62 / 0 |
| MS-DOS 6.22 | With F1 | The stick's letter | 63 / 14 / 77 | 77 / 0 / 0 | 9 / 68 / 0 |
| MS-DOS 6.22 | With F1 | The BIOS disk's | 62 / 18 / 80 | 24 / 56 / 0 | 24 / 56 / 0 |
| FreeDOS 1.4 | Before | The stick's letter | 64 / 12 / 76 | 76 / 0 / 0 | 14 / 62 / 0 |
| FreeDOS 1.4 | Before | The BIOS disk's | 64 / 21 / 85 | 12 / 73 / 0 | 13 / 72 / 0 |
| FreeDOS 1.4 | With F1 | The stick's letter | 69 / 11 / 80 | 80 / 0 / 0 | 18 / 62 / 0 |
| FreeDOS 1.4 | With F1 | The BIOS disk's | 73 / 29 / 102 | 21 / 81 / 0 | 21 / 81 / 0 |

A call made while the driver is in a call of its own is refused: INT 13h with `AAh` (AX `AA01h` the last), the interface with `RDCU_E_BUSY`; every INT 13h that was served gave the bytes the same call gave before the copy. Nothing else was refused; that no call ran inside another is inferred from these answers.

## One call's cost and the memory kept (P3; idea 6)

`cost`, the build before, with `-icount shift=3`: the guest's clock advances by its instructions alone, so the figures are a count, not a machine's time. `CALLCOST`: 4,096 INT 28h with interrupts off from one reading of the time stamp counter to the next; the driver answers each with a poll, one entry of the image and back. `MEM /C` as `AUTOEXEC.BAT` ran it at the start. The least of the 4,096, in ticks of the counter (1,000,017 kHz):

| DOS | Memory manager | With the driver | Without | `RDCUDOS` in `MEM /C`, conventional / upper |
|---|---|---|---|---|
| MS-DOS 6.22 | `HIMEM.SYS` alone (the raw switch) | 14,040 | 40 | 16,256 / 0 |
| MS-DOS 6.22 | `EMM386 NOEMS` (VCPI) | 15,080 | 712 | 16,256 / 0 |
| MS-DOS 6.22 | `EMM386 NOEMS`, `DEVICEHIGH=` | 15,096 | 712 | 0 / 16,288 |
| MS-DOS 6.22 | `HIMEM.SYS` and Jemm 5.87's `JEMM386 NOEMS` | Not loaded | 328 | - |
| MS-DOS 6.22 | `JEMMEX NOEMS` | 14,272 | 328 | 16,256 / 0 |
| MS-DOS 6.22 | `JEMMEX NOEMS`, `DEVICEHIGH=` | 14,256 | 328 | 0 / 16,288 |
| FreeDOS 1.4 | `HIMEMX` alone (the raw switch) | 13,744 | 40 | 16,160 / 0 |
| FreeDOS 1.4 | FreeDOS's `JEMM386 NOEMS` (VCPI) | 14,272 | 328 | 16,160 / 0 |
| FreeDOS 1.4 | The same, `DEVICEHIGH=` | 14,256 | 328 | 0 / 16,160 |
| FreeDOS 1.4 | `HIMEMX` and Jemm 5.87's `JEMM386 NOEMS` | 14,272 | 328 | 16,160 / 0 |
| FreeDOS 1.4 | `JEMMEX NOEMS` | 14,272 | 328 | 16,160 / 0 |
| FreeDOS 1.4 | `JEMMEX NOEMS`, `DEVICEHIGH=` | 14,240 | 328 | 0 / 16,160 |

The mean of the 4,096 was within 3 per cent of the least in every row. A second `CALLCOST` after `MEM /C` gave figures within 16 ticks of the first on FreeDOS; on MS-DOS 6.22 the script did not type it, so it was not read there. In this count a poll costs about 14,000 ticks under every manager. Each manager's figure is within 1,056 ticks of the raw switch's on the same DOS (EMM386's 1,040 and 1,056 the most, Jemm's 216 to 528), and without the driver the managers alone differ from the raw figure by 288 to 672: the switch is a small part of a poll here. A machine's switch, where a mode change costs far more than an instruction, was not read.

**MS-DOS 6.22 with `HIMEM.SYS` and Jemm 5.87's `JEMM386`:** the driver printed `RDCUDOS: cannot allocate extended memory` and did not stay. Jemm's `Readme.txt` (`NODYN`) says that where the XMS host does not export its handle table Jemm takes, at its start, half of the largest XMS block, at most 32 MB, for EMS and VCPI. Why the rest was not enough for the driver was not read. The same Jemm under `HIMEMX` on FreeDOS, and `JEMMEX`, loaded it.

## Not read

A machine; the cost of a switch on one. JAIUSB itself. A program other than `FORMAT` that asks the query first (none was found among those read). MS-DOS 8.0. The other controllers: UHCI alone was read.
