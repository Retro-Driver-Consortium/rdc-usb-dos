# candidate/winusb

WINUSB's files that design record 0001 places in this repository, as they arrived, unadapted: the unadapted candidate of this repository's front ends, platform layers, thin drivers, tools and installer, which start from WINUSB's code (roadmap D28; task 0.9). The folder name `candidate/winusb` was decided together with the names of rdc-usb-core's former candidates (maintainers: "Accept all three").

**Nothing here is adapted, renamed, split or restructured.** Record 0001 (`docs/design/0001-winusb-placement.md`) and record 0002 (`docs/design/0002-dos-driver.md`) are both agreed under D58 (maintainers: "Existing and future"). The maintainers asked for the work on this repository to begin and for the parents' code to be pulled in; so the files arrive as they stand, WINUSB's `src` tree kept as it is (`core/`, `dos/`, `inc/`, ...), and each stays here until its own change moves it into `src/`, adapted, with its row of `ARRIVAL.tsv` updated in the same commit. Nothing under `src/` includes a file of this folder. The folder is empty when the last file has moved or been left out.

**Adapted from here so far** (each file stays whole here, kept for comparison): parts of `dos/winstor.asm`, `dos/dosent.asm`, `dos/platdos.c` and `core/core.h`, into `src/dos` for the DOS host's first milestone (design record 0002, section 4.1; roadmap question 29, adopted for the work), every line of the four placed in `scripts/arrival/dos-ranges.json`, kept there or left out with its class and place, and held to WINUSB's by `scripts/arrival/dosranges.py` until design record 0041 kept that map as provenance only; and by the same method, for design record 0006, `win/winmouse.asm` into `src/mouse/rdcumous.asm`, `win/winwheel.c` into `src/wintools/rdcuwhl.c` (with `win/winwheel.rc` as it is into `src/wintools/rdcuwhl.rc`, and `tools/mkcur.py` whole into `scripts/mkcur.py`), and the installation check and mouse mode of `dos/winstor.asm`'s `int2f` into `src/dos/rdcumx.inc`; and, for design record 0009, `tools/winsetup.c` into `src/installer/rdcuedit.c`, `rdcuedit.h` and `rdcusetu.c`. Their rows of `ARRIVAL.tsv` are unchanged, since nothing here moved.

## Source

WINUSB 1.2, https://github.com/ages2001/WINUSB, commit `931b07fed072d1234be0c9c70c0760d43a746722`. Each file's source path and blob are in `ARRIVAL.tsv`; `git show 931b07fed072d1234be0c9c70c0760d43a746722:<source path>` gives the text that arrived.

WINUSB's `LICENSE` at that commit is the text of the GNU General Public License, version 3; its `README.md` and `MANUAL.md` carry no licence statement. The code arrives under this repository's licence on the author's grant as `docs/legal-provenance.md` records it (D3, D23). None of the arrived files carries a copyright line, licence line or SPDX identifier of its own (`ARRIVAL.tsv`, "notices_in_source"; a search of the 73 files for "copyright", "(c)", "licence", "license", "SPDX" and "GPL" finds none).

## What is here

Every file record 0001, section 2.2, places in this repository whole or in part, and the two files of roadmap question 3. Each row of `ARRIVAL.tsv` gives, in "design_record", record 0001's proposed destination of that file.

| WINUSB folder | Files | Proposed destination (record 0001, section 2.2) |
|---|---|---|
| (root of `src`) | `bin-layout.txt`, `build.sh` | `scripts` (`build.sh` to be written again for this layout) |
| `buildtools` | `fixvxd.py`, `genicons.py`, `genserv.py`, `oslayout.py`; `mkdisk.py` | `scripts`; `tests` |
| `core` | `blk.c`, `corent.c` | `src/common` |
| `core`, split | `core.h`, `usb.c`, `pci.c`, `cdrom.c`, `aeng.c`, `audio.h`, `uvc.c` | Part here, part elsewhere (record 0001, section 4); brought whole |
| `dos` | `dosent.asm`, `platdos.c`, `winstor.asm`; `wincd.asm`; `win30fix.asm`, `win30x.inc` | `src/dos`; `src/cdrom`; roadmap question 3 (`winstor.asm` includes `win30x.inc`) |
| `inc` | `winapi.h`, `vxdsvc.h`, `vxdsvc.inc`; `wicons.h` | `src/include`; `src/wintools` |
| `inf` | the 9 INF files | `src/installer` |
| `pdr` | `pdrent.asm`, `winpdr.c` | `src/pdr` |
| `tests/qemu` | `uredir.py` | `tests` |
| `tools` | `wininfo.c`, `dskbench.c`, `audtest.c`, `winfmt.c`, `winfmt.h`, `winfs.c`, `winfs.h`; `winsetup.c`; `mkcur.py` | `src/dostools`; `src/installer`; `scripts` |
| `vxd` | `platvxd.c`, `vxd.h`, `vxdent.asm`; `pnp.c`, `pnpusb.c`, `pnpblk.c`, `pnpint.h`, `dsvxd.c` | `src/vxd` and `src/win386`; `src/win95` |
| `win` | the 18 text files: `winmouse.asm`; `winsound.c`, `winsndlb.asm`, `winbeep.c`; `usbtree.c`, `wincam.c`, `camjpeg.c`, `camjpeg.h`, `winmix.c`, `winwheel.c`, `wingrp.c`, `windrvci.asm` and the 6 `.rc` files | `src/mouse`; `src/sound`; `src/wintools` |

73 files: 28 C files and 10 headers, 9 NASM files and 2 NASM includes, 9 INF files, 6 resource scripts, 7 Python files, 1 shell script, 1 text file; 41,236 lines.

**What these files carry that the records would take out** (each stays in the file here until its own recorded change; line numbers as arrived):

- The other packages' paths, under `PKG_DISK`, `PKG_AUDIO`, `WIN_DISK`, `WIN_AUDIO` and `PDR_DISK`: in `dos/winstor.asm` (for example 17-42, the AHCI option ROM fix 2401-2561, Sound Blaster emulation 2563-3130, the V86 monitor and DPMI host 3131-3435), `core/corent.c` (200-333), `dos/platdos.c`, `vxd/platvxd.c`, `pdr/` (roadmap question 22).
- What is not USB (D4) inside kept files: PCI relocation in `core/pci.c` 139-771; the PS/2 parts of `inf/WINKBD.INF` and `inf/WINMOU.INF`; LPSS I2C in `inf/WINUSBS.INF`; the PS/2 touchpad paths of `dos/platdos.c` (`aux_start`, `aux_stop`, `aux_reprogram`); the PS/2 path of `win/winmouse.asm`.
- Windows 98 and ME (D20): the WDM bridge part of `inf/WINUSB.INF`; `vxd/pnpusb.c` includes `../inc/wdmbr.h`, which did not arrive.
- Windows 1 and 2 (D14): the `OLDWIN` build of `win/winmouse.asm`.
- The parts of the split files that go elsewhere: the MMC command set of `core/cdrom.c` (1-308) and the sound engine of `core/aeng.c` to rdc-usb-function-drivers; the generic USB layer of `core/usb.c` and the types of `core/core.h`, not carried as rdc-usb-core's base (D28); the bridge to WINAUDIO in `core/aeng.c` (roadmap question 23).
- WINUSB's seam: `dos/platdos.c` and `vxd/platvxd.c` implement WINUSB's `plat_*` functions of `core/core.h`; the hosts here are to be written against rdc-usb-core's contract instead (D28; record 0001, section 3.3).

## Not here

| WINUSB files | Why, and where they go |
|---|---|
| `core/uhci.c`, `ohci.c`, `ehci.c`, `xhci.c`, `hub.c`, `usb.h` | Controller logic and the shared USB layer: rdc-usb-core, whose cores start from xHCI98's and WINUSB 1.4's code (D28); WINUSB's BIOS hand-back and vendor quirks carried there separately (D30) |
| `core/nhi.c`, `tbt.c`, `tbt.h`, `icm.c`, `pcihp.c` | USB4 and Thunderbolt: rdc-usb-core `src/usb4` (D28); `pcihp.c` carried beside it with Phase 10 (D30) |
| `core/hid.c`, `ptp.c`, `msc.c`, `uaudio.c`, `srctab.h`, `synth.c`, `synthtab.h`; `buildtools/gensrc.py`, `gensynth.py` | Device-kind code: rdc-usb-function-drivers (D7, D37). The scan code table of `hid.c` may come here (roadmap question 18) |
| `core/winlib.c` | rdc-usb-core's to take or not (D28); its `mouse_speed` as roadmap question 18 decides |
| `core/acpi.c`, `acpi.h`, `dwi2c.c`, `gpio.c`, `gpiotab.h`, `i2c.c`, `i2cbus.h`, `kbc.c`, `nvme.c`, `ps2tp.c`, `smbtp.c`; `vxd/ps2.c`, `w4gplat.c`, `win4g.asm`; `tools/mkgpio.py`; `tests/host/tp/*` (6 files) | Not USB: left out (D4); `vxd/ps2.c` as roadmap question 6 decides |
| `core/usbwdm.c`, `inc/wdmbr.h`, `wdm/*` (3 files) | Windows 98 and ME: rdc-usb-windows's (D20) |
| `buildtools/nefix.py` | Patches Windows 1 and 2 files: left out (D14) |
| `win/*.ico` (10), `win/*.cur` (5) | Binary source files: not brought in until the maintainers decide how (roadmap question 16; `docs/legal-provenance.md`) |
| `bin/` (45 files) | WINUSB's release binaries and documents: never brought in (`AGENTS.md`) |
| `.gitattributes`, `.gitignore`, `LICENSE`, `MANUAL.md`, `README.md` | WINUSB's repository files and documents; read as recorded in `docs/legal-provenance.md`, not brought in |

63 of WINUSB's 136 files under `src` did not arrive. WINUSB is not monolithic by file: its controller code is in files of its own, so it is left out by file.

## What changed on arrival

Only the line endings, LF in WINUSB's objects to CRLF here (`ARRIVAL.tsv`, "changed_on_arrival", every row). Since this repository's `.gitattributes` stores text with LF in its objects, each file's blob in this repository is WINUSB's blob, the same SHA-1 as "source_blob_sha1" (`git ls-files -s candidate/winusb`). The ASCII rule forced nothing: every byte of the 73 files is ASCII, TAB, CR or LF (`apply_renames.py` refuses any other). WINUSB keeps its `.py` and `.sh` files with LF (its `.gitattributes`); here they have CRLF under the text rule, whether scripts are exempt being roadmap question 12. `build.sh` with CRLF does not run under bash as it stands; nothing runs it here (`scripts/build.ps1` builds the candidate).

## What record 0001's open points would change

Each point is a numbered question of `docs/roadmap.md`, "Open questions".

- **How the code arrives** (record 0001, question 5; roadmap 21). The record offers (a) group by group into the destinations or (b) every compared file at once with what D4 and D20 exclude taken out before arrival, and says WINUSB's tree brought in whole, as it stands, is not offered. This candidate is neither: it leaves out by file what the records send elsewhere or leave out, but carries, inside the files that arrived, the paths listed above. Under (a) or (b) those paths would be taken out on arrival into `src/`. The folder name is decided (maintainers: "Accept all three"). Adopted for the work, open to the maintainers, as an interim until adaptation: this form, the paths taken out as each file is adapted into `src/`.
- **The other packages' paths** (question 6; roadmap 22): removed on arrival or kept and compiled out. Adopted for the work, open to the maintainers: removed as each file is adapted into `src/`, this folder kept for comparison; the mixed conditions of `core/corent.c` (`WIN_DISK || WIN_USB`, `WIN_AUDIO || WIN_USB`) keep their USB bodies.
- **The split lines** (question 3; roadmap 19) of `core.h`, `usb.c`, `pci.c`, `cdrom.c`, `aeng.c`: which lines leave this folder for `src/`, and which go to rdc-usb-core or rdc-usb-function-drivers or are left out. Adopted for the work, open to the maintainers, as an interim: the files stay whole here, and the split is made at adaptation.
- **Controller discovery and the interrupt policy** (question 4; roadmap 20), adopted for the work, open to the maintainers, by its parts: the scan of `core/pci.c` to an optional helper in rdc-usb-core, the admission rules of `core/usb.c` (178-251, 355-370) kept as the DOS host's facts under the core's shared decision, the hooks and end of interrupt of `dos/winstor.asm` (2253-2347) the host's.
- **The scan code table and the pointer speed** (question 2; roadmap 18): whether parts of `hid.c` and `winlib.c` come here. Adopted for the work, open to the maintainers: they do; the set-1 translation and `/SPEED` come here, written against the HID core's output. Neither file is in this folder.
- **The bridge to WINAUDIO** (question 7; roadmap 23), adopted for the work, open to the maintainers: deferred to the sound work, and its code here (`core/aeng.c` 1139-1358, `dos/platdos.c` 175-189, `vxd/platvxd.c` 150-173, `dos/winstor.asm` 4437-4532) not deleted meanwhile; **the Windows 3.0 memory fix** (roadmap 3), which decides whether `win30fix.asm` stays and whether `winstor.asm` keeps its `%include "win30x.inc"`.
- **The VxD service numbers** (question 9; roadmap 25): `inc/vxdsvc.h` and `vxdsvc.inc` arrived as WINUSB generated them; generated here from a DDK instead, they would be replaced by the build. Adopted for the work, open to the maintainers: generated so, and compared with these two files before they are replaced. Decided as to tracking (maintainers: "No, generate at build only"): nothing this project generates from the DDK is tracked. These two files stay here only (maintainers: "Stay in the unadapted copy only"), as part of WINUSB's source as its author published it, kept for comparison; the build generates fresh tables for `src/` (record 0001, question 9).
- **The names** (questions 8, 10, 11; roadmap 24, 26, 27; section 5 of the record): the file, module, device, VxD, section and interface names, all unchanged here. The names record 0001, section 5, proposes are decided (maintainers: "Accept all as proposed"), a name Windows itself looks up kept; they are applied as each file moves into `src/`, and the names that section leaves undetermined stay open. Of question 8, the INT 2Fh multiplex id found at run time is adopted for the work, open to the maintainers; the VxD device id, provisionally `6D40h`, is adopted the same way (record 0001, question 8, lists the files here that carry `3D34h`, five of them as a literal of their own).
- **The hosts against the contract** (D28; question 13, roadmap 29): `platdos.c` and `platvxd.c` as they stand serve WINUSB's core, not rdc-usb-core's cores. Adopted for the work, open to the maintainers (question 13): the DOS host is written first and proved on rdc-usb-core record 0008's interim seam; these two files are not built as the host of a stepping stone.
- **The icons and cursors** (roadmap 16): tracked or generated. `tools/mkcur.py`, run by `scripts/build.ps1`, draws the five cursors byte for byte as WINUSB tracks them; `genicons.py` needs the Python Imaging Library, which the build host does not have, so whether it draws the ten icons as tracked is not read.

## The checks

From this repository's root, run `python -B scripts/arrival/arrival.py check`
to verify both DOS candidates against their recorded hashes. The source and
first-arrival hashes are in [the provenance record](../../docs/legal-provenance.md).
For the name and citation inventory, run
`python -B scripts/arrival/arrival.py citations --core DIR`.

At arrival, the token and text comparison covered 73 files, 225,466 code
tokens and 11,836 other lines, with zero differences. The exact comparison
covered 41,236 lines with zero differences after line-ending normalization.
The Git-backed comparisons and reconstruction command were retired by
design record 0041.

## The first build

`scripts/build.ps1` builds WINUSB's targets of the WINUSB package with the commands and options of `build.sh`, on a copy in `obj\winusb`, into `out\winusb` (both git-ignored); `scripts/README.md` says how to run it. Not built: `WINUSBW.SYS` and `USBD.SYS` (D20), `WIN4G.VXD` (D4), `WINMOU12.DRV` (D14). Thirteen targets build from this folder alone; five more need WINUSB's icons, and three (the core image and the two VxDs) need the files that did not arrive; the build takes those from a WINUSB clone named by `WINUSB_SRC`, read with git at the commit above, into its copy only.

Read once, with the pinned Open Watcom 2 (D32) and NASM 3.02 (question 37), against the release binaries tracked in WINUSB's `bin` at the same commit: sizes for all, bytes for all but the VxDs. Every compile and link ran with no warning (WINUSB's options make warnings errors: `-wx -we` for the 32-bit code, `-wx` for the 16-bit).

| Target | Bytes | Release | Same bytes |
|---|---|---|---|
| `WINUSB.SYS`, `WIN30FIX.COM`, `WINUCD.SYS` | 21,776; 787; 784 | the same | Yes |
| `WINUSB.PDR` | 10,797 | 10,797 | Not compared |
| `WINMOUSE.DRV` | 3,328 | 3,330 | No: NASM 3.02 assembles `movsx eax, ax` (`win/winmouse.asm` line 1009) as `cwde`, two bytes shorter; every other difference is an address moved by those two bytes |
| `WINSOUND.DRV`, `WINBEEP.DRV`, `WINWHEEL.EXE` | 18,268; 8,900; 7,798 | the same | Yes |
| `WININFO.EXE`, `DSKBENCH.EXE`, `AUDTEST.EXE`, `INSTUSB.EXE`, `UNINUSB.EXE` | 43,620; 16,334; 32,120; 74,810; 59,526 | the same | Yes |
| `USBTREE.EXE`, `WINCAM.EXE`, `WINMIX.EXE`, `WINGRP.EXE`, `WINDRVCI.DLL` (with `WINUSB_SRC`) | 73,934; 44,494; 7,628; 11,910; 2,722 | the same | Yes |
| `WINUCORE.BIN` (with `WINUSB_SRC`) | 226,702 | 226,702 | No: 2 bytes differ, the compile date that `__DATE__` puts in the build string (`core/corent.c` line 681) |
| `WINUSB.386`, `WINUSB.VXD` (with `WINUSB_SRC`) | 290,071 each | 290,071 each | Not compared |

## The names WINUSB gives, for the steps that follow

Counted by `arrival.py citations`; nothing is renamed. Record 0001, section 5, proposes this repository's names for each; none is decided (roadmap 27).

- **Comments citing WINUSB's own work:** none cites a task, design record, issue, release history or date of WINUSB's. rdc-usb-core's finder reports four, none of that kind: `Q15` in `core/aeng.c` line 200 (a fixed-point format), and three example paths of installed programs in the head comment of `win/wingrp.c` (the Windows folder's `USBTREE.EXE` and `WINMIX.EXE`, and `UNINUSB.EXE` in WINUSB's install folder).
- **Version and date in what the binaries carry:** `1.2` in the banners (`dos/winstor.asm` 19, 27, 37; `dos/wincd.asm` 248, 250), the INF headers, `DriverDesc` and `DiskName` strings, the port driver's version bytes (`pdr/pdrent.asm` 25) and the control block version `WIN_VERSION` `0x0120` (`inc/winapi.h` 9, written at `dos/winstor.asm` 4042); the build string `"WINDRV 1.2 " __DATE__` (`core/corent.c` 681), a date in every core image.
- **Names that name WINUSB or its family** (occurrences, files): `WINUSB` 596 in 43; `WINDRV` (the provider, `Provider="WINDRV"` in each INF) 118 in 32; the programs and drivers `WINMOUSE`, `WINSOUND`, `WINBEEP`, `WINWHEEL`, `WINCAM`, `WINMIX`, `WINGRP`, `WINDRVCI`, `WININFO`, `WIN30FIX` 267 in 39, `USBTREE` 26 in 15, `INSTUSB` and `UNINUSB` 18 in 7, `WINUCORE` and `WINUCD` 17 in 6; the interface's `WIN_` names 459 in 23, `WINF_` 172 in 21, `WINE_` 170 in 15, `CBF_` 93 in 5, `struct win...` 368 in 30; the image magic `W3CI` 2 in 2; the other packages `WINDISK`, `WINAUDIO`, `WINUDF` 273 in 29.
- **What the rules would make of them, proposed:** the files and modules as record 0001, section 5.1 (`RDCUDOS.SYS`, `RDCUCORE.BIN`, `RDCUCD.SYS`, `RDCUENH.386`, `RDCU95.VXD`, `RDCUPORT.PDR`, `RDCUMOUS.DRV`, ..., with `MOUSE`, `SOUND` and `OEMSETUP.INF` kept where Windows looks them up); the provider `Retro Driver Consortium` for `WINDRV` and the suffix ` (RDC)` on driver names (D11); the device and magic names as section 5.2 (`RDCUSB `, `RDCUCD01`, `RDCI`, `RDCB`, `RDRG`); the INI sections as section 5.3 (`[RdcUsb]`, `[RdcUsbWheel]`, `[RdcUsbGroups]`, `[RdcUsbCam]`, `[rdcusnd.drv]`); the interface prefixes `RDCU_` and `rdcu_` (section 5.5). Not in section 5: the source file names themselves (`winstor.asm`, `platdos.c`, ...), which take `rdcu` within 8.3 as they move into `src/` (D6), and the build string with its date, for which the no-dates rule (D38) and the maintainers' wording decide.
