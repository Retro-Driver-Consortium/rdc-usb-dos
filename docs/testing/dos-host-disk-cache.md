# A stick plugged in under a disk cache

Design record 0002, section 4.9.1 (roadmap question 295; issue 0008; task 3.2): the driver's CDS entry known by the DPB recorded for its unit, so that a disk cache that puts its own device header into the DPB (MS-DOS 6.22's `SMARTDRV`) no longer leaves a stick's letter hidden after the plug, or shown after the unplug. **Emulator readings, in QEMU, each single**; no machine was read.

## What was read, and on what

- **The builds.** This branch's build, `scripts\build.ps1 -Target src` with rdc-usb-core at `1fbca90` and rdc-usb-class-drivers at `74358da` (the pins of `src/dos/core.commit` and `class.commit`), from temporary clones at those commits: `RDCUDOS.SYS` 30,672 bytes, SHA-256 `d4ee2e6626b9a65f7e6612f9e51a70d671b25e7546a8c2b8c32174ebd4ab88f0`; `RDCUCORE.BIN` 188,256 bytes, `acab9d233aeca74984d8d8a7139c127e7a4baa506e8584a33254b4443a720a62`, the same as the build before. The build before, `dev` at `6c3e2d3`, the same pins: `RDCUDOS.SYS` 30,560 bytes, `3baf20ff68ed13840e31ec0a5ab3228a9cbb0c088ea28e803de964f7179d4f63`. The build's model tests, the text check, the settings check, the import check and the installer's host test as each build runs them, all passed; `python scripts/arrival/dosranges.py check`: 507 edits, 0 failures.
- **The emulator.** QEMU 11.1.0 (its version line names commit `e470268ff4`) with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`; `piix3-usb-uhci` with a `usb-kbd` on port 1 and a `usb-hub` on port 2, a `usb-storage` stick of 32 MB (FAT16) on the hub's port 1 that SeaBIOS numbers `81h` and DOS mounts as `D:` through the BIOS, and a second stick of 32 MB (FAT16, holding `SECOND.TXT`) given to QEMU unplugged and plugged into the hub's port 2 through QMP at the prompt.
- **The guests.** MS-DOS 6.22 (`SMARTDRV.EXE` 5.01, from its own `C:\DOS`) and FreeDOS 1.4 (`LBACACHE.COM` from its `C:\FREEDOS\BIN`), the base images of `docs/testing/winusb-1.2-baseline.md`, with the XMS driver alone and the driver by `DEVICE=`, `LASTDRIVE=Z`, each run on a qcow2 overlay deleted when the readings were written down. The driver's two reserved units are `E:` and `F:`.
- **The script.** `tests/dos-host/cacherun.py` (its head comment gives every step), with `CDSDUMP.COM` (`tests/dos-host/cdsdump.asm`: each letter's CDS flags, its DPB with the DPB's drive, unit and device header, the DPB chain and the device chain from `NUL`) and `CDSTEST.COM` (`tests/dos-host/cdstest.asm`: `cds_sync` of `src/dos/rdcucds.inc`, included as the driver includes it, run on tables made in its own memory). The cache by `--cache`: `smartdrv` (`AUTOEXEC.BAT`, after its `PROMPT`, `PATH` and `SET` lines), `smartdrv-first` (its first line), `smartdrv-install` (`INSTALL=` at the end of `CONFIG.SYS`, after the driver's line), `smartdrv-late` (after the plug), `lbacache` (`FDAUTO.BAT`).

## The cause, as read with the build before

MS-DOS 6.22, `SMARTDRV.EXE` loaded by `AUTOEXEC.BAT`. `CDSDUMP` at the prompt, before the plug (the lines of the block devices):

| Table | Without SMARTDRV | With SMARTDRV |
|---|---|---|
| `E:`'s CDS entry | flags `0000`, DPB `0683:0000`, its drive `04`, unit `00`, device `02A3:0000` (the driver) | flags `0000`, DPB `0683:0000`, its drive `04`, unit `04`, device `0927:2192` |
| `F:`'s CDS entry | flags `0000`, DPB `0686:0000`, drive `05`, unit `01`, device `02A3:0000` | flags `0000`, DPB `0686:0000`, drive `05`, unit `05`, device `0927:2192` |
| `A:` to `D:` | DPBs naming `0070:006B` (DOS's own block driver), units `00` to `03` | the same DPBs naming `0927:21A4`, units `00` to `03` |
| Device chain after `NUL` | `02A3:0000` (attribute `08C2`, 2 units), `XMSXXXX0`, `CON`, ..., `0070:006B` (`08C2`, 4 units), ... | `0927:2192` (`08C2`, 2 units, strategy `01B3`, interrupt `0253`), `0927:21A4` (`08C2`, 4 units, the same entries), then the chain as without it |

`SMARTDRV` wraps each block driver it finds at its start: a header of its own for each, put at the head of the chain and into every DPB, the drive number as the unit; the CDS entries name the same DPBs. After the plug the driver's log said `disk1 part 0 -> E:`, but `E:`'s flags stayed `0000`: `cds_sync` (record 0002, section 4.9) touched only an entry whose DPB names the driver's own header.

## The readings

Each run: `CDSTEST.COM`; `CDSDUMP` before the plug, after it, and after the stick was removed through QMP; with `SMARTDRV`, its report before the plug and after `SMARTDRV E+`; `DIR E:`; a file of 65,536 bytes copied to `E:`; `SMARTDRV /C`; `DIR E:` after the removal; QEMU stopped and the second stick's image read on the host. A failure is any of: `CDSTEST` not 0 failures, `E:`'s flags not `0000` before the plug, `4000h` after it and `0000` after the removal, `DIR E:` not listing `SECOND.TXT`, on MS-DOS `DIR E:` after the removal not answering `Invalid drive specification`, the file not on the stick with the same bytes.

| System and cache | This branch's build | The build before |
|---|---|---|
| MS-DOS 6.22, no cache | 0 failures. `E:` `0000`, `4000`, `0000`; the file the same 65,536 bytes; after the removal `Invalid drive specification` | 0 failures, the same |
| MS-DOS 6.22, `SMARTDRV.EXE` by `AUTOEXEC.BAT` | 0 failures. `E:`'s DPB names `SMARTDRV`'s header `092E:2192` throughout; flags `0000`, `4000`, `0000`; `SMARTDRV E+` accepted, its report listing `E:` with read and write caching; the file copied, committed and the same 65,536 bytes on the host; after the removal `Invalid drive specification` | **3 failures**: `E:` `0000` after the plug; `DIR E:` listing nothing (`Invalid drive specification` on the screen); `SMARTDRV E+`: "Warning: Unable to use a disk cache on the specified drive"; no file on the stick |
| MS-DOS 6.22, `SMARTDRV.EXE` as `AUTOEXEC.BAT`'s first line | 0 failures, as the row above (header `092D:2192`) | not read |
| MS-DOS 6.22, `INSTALL=C:\DOS\SMARTDRV.EXE` | 0 failures, as above (header `0843:2192`): the DPBs were recorded before `SMARTDRV` wrapped them | **3 failures**, as the row of `AUTOEXEC.BAT` (header `083C:2192`) |
| MS-DOS 6.22, `SMARTDRV.EXE` after the plug | 0 failures. `E:` `4000` after the plug with the driver's header; after `SMARTDRV`'s start the DPB names `0934:2192`; `SMARTDRV E+` listing `E:`; the file the same 65,536 bytes; after the removal `E:` `0000` and `Invalid drive specification` | **3 failures**: the stick read and written (the file the same 65,536 bytes), but after the removal `E:` `4000` and `DIR E:` asking `Not ready reading drive E`, `Abort, Retry, Fail?`, which the script did not answer |
| FreeDOS 1.4, no cache | 0 failures. `E:` `0000`, `4000`, `0000`; after the removal `Invalid drive E:.` | not read |
| FreeDOS 1.4, `LBACACHE.COM` | 0 failures, as without it: `LBACACHE` changes no DPB and no device header (the driver's `0333:0000` throughout); after the removal `Invalid drive E:.` | not read; the DOS tool's readings found it working |

`CDSTEST.COM`: 17 checks, 0 failures, in every run (it tests the source of this branch, whichever driver is loaded). Its cases: a stick's letter shown at its root and its DPB recorded; another driver's letter left and the slot marked taken; an empty letter hidden; a cache's header and unit put into the DPB and the stick gone, the letter hidden; the stick back, the letter shown at its root; the entry made to name another DPB, left and the slot marked taken; a DPB never seen with the driver's header not touched with a stick present, then shown and recorded once it names the driver.

`MEM /C`: `RDCUDOS` 15,984 bytes with the build before, 16,096 with this branch's.

## Not read

A machine; `SMARTDRV` of MS-DOS 6.0 or 7.x, and other caches that wrap block drivers (PC-Cache, Norton Cache); the driver loaded high; Windows 3.x above a wrapped driver; the limit of record 0002, section 4.9.1 (a cache that wraps the driver before its first timer tick after DOS built its CDS), which no configuration read here reached.
