# 0008 - With SMARTDRV loaded, a stick plugged in later is an invalid drive

**State:** changed and read in QEMU; open until it is read on a machine and the review of question 295 agrees. The driver now knows its CDS entry by the DPB recorded for the unit (design record 0002, section 4.9.1; roadmap question 295, decided under the maintainers' standing instruction, review pending), and the readings of `docs/testing/dos-host-disk-cache.md` pass where the build before failed.

## What was observed

Found by the DOS tool's readings (record 0012, section 11; the tool's test record, on its branch): on MS-DOS 6.22 with `SMARTDRV.EXE` loaded by `AUTOEXEC.BAT`, a second USB stick plugged in at the prompt was given its letter by the driver (its log: `disk1 part 0 -> E:`), and the tool's `/E E:` called it safe to remove, but DOS answered `Invalid drive specification` to `DIR E:` and `COPY ... E:`, `SMARTDRV E+` said "Unable to use a disk cache on the specified drive", and no file reached the stick. Without `SMARTDRV` the same machine worked; `SMARTDRV` loaded after the stick had its letter worked; its `E-` and `F-` switches changed nothing; FreeDOS 1.4 with `LBACACHE.COM` worked.

Read again with `tests/dos-host/cacherun.py` and `CDSDUMP.COM` (`docs/testing/dos-host-disk-cache.md`):

- `SMARTDRV.EXE` loaded by `AUTOEXEC.BAT` or by `INSTALL=`: the letter's CDS flags stay `0000` after the plug; the same failures as above.
- `SMARTDRV.EXE` loaded after the plug: the stick is read and written, but after it is unplugged `DIR E:` asks `Not ready reading drive E`, `Abort, Retry, Fail?`: the letter's flags stay `4000h`.
- The cause: at its start `SMARTDRV` (5.01) puts two block device headers of its own at the head of the device chain and writes them into every DPB, with the drive number as the unit, so that DOS reaches every block driver through it. WINUSB's `cds_sync`, as arrived (record 0002, section 4.9), touches only an entry whose DPB names the driver's own header; from `SMARTDRV`'s start on it took the driver's letters for another driver's and left their flags as they were.

## On what

QEMU 11.1.0 with its SeaBIOS, `piix3-usb-uhci`, a `usb-storage` stick the BIOS numbered and a second plugged in at the prompt; MS-DOS 6.22 (`SMARTDRV.EXE` 5.01) and FreeDOS 1.4 (`LBACACHE.COM`), the base images of `docs/testing/winusb-1.2-baseline.md`. Emulator readings; no machine read.

## What would close it

The readings of `docs/testing/dos-host-disk-cache.md` on a machine with MS-DOS 6.22 and `SMARTDRV` at the start, the independent review of question 295, and the limit of section 4.9.1 (a cache that wraps the driver before its first timer tick after DOS built its CDS) written in the user's documents.
