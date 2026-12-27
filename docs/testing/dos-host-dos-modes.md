# MS-DOS 7.1 and 8.0, the MS-DOS mode of Windows 95 and 98, and Windows 3.x in real and standard mode, read in QEMU

Readings for roadmap tasks 3.3 (FAT32 on MS-DOS 7.1 and 8.0), 3.8 (MS-DOS 7.x and 8.0 under an installed Windows 95, 98 or ME: the MS-DOS mode served, the controllers handed over before Windows starts) and 6.1 (the DOS driver under Windows 3.0 in real mode and Windows 3.x in standard mode: its events while Windows runs, extended memory above 16 MB). No code of the driver was changed. **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-reads` on `dev` at `7cda514`, by `scripts\build.ps1 -Target all`, no warning: `RDCUDOS.SYS` 29,440 bytes, `05ae16959e024b6111498f8281ec185c567a8d9faa3b0ab299f296920c7be9f1`; `RDCUCORE.BIN` 149,412 bytes, `fab0afa3fb27f86522816f41789841bc8ea74c82496b8d7fe52ffa542752b557`; `RDCUMOUS.DRV` 2,534 bytes, `b43dd80473b537e781ae2ba34d1aa46740c9aa1a350bfb36972583297ede3844`; `RDCUWHL.EXE` 7,618 bytes, `e332b2dc9f053df5ad062241c01b94c4f87b212b1deb32c5e4c5237c2c60fdea`: the same bytes as `docs/testing/dos-host-contract-0.3.md` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `18a307584e86feb108110165d55b63cde943c61d` and `2e9fe9e9e467d26e0479902a6f7d4734255b6e27`, plain clones at those commits, compiled unmodified |
| The checks | `pitmodel` 14,300 checks, `irqmodel` 167, `keymodel` 146, the arithmetic helpers' 102,236 and 9,136, each 0 failures; the import check's self-tests 0 cases not as expected, its 5 binaries within their lists |
| The test scripts | `tests/dos-host/hostrun.py --part 5` with `--system msdos71` and `msdos80` and `--scenario format32`; `tests/dos-host/readrun.py --scenario dosmode`, `win95` and `win3` with `--stick`; `tests/dos-host/vecs.asm` (`VECS.COM`); each run on a qcow2 overlay over its base image, deleted when the reading was written down |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium`; `qemu-xhci` with system management mode off where a USB keyboard or mouse is on it from boot (`hostrun.py`, `smm_rule`). The base images:

| Image | What it is |
|---|---|
| Windows 98 SE | An installed Windows 98 SE (4.10.2222), FAT32 `C:` of 4 GB; its qcow2 image, SHA-256 `827f89f593c70f0cc310dd3a73b8c8f5c4ddebfb45c2ed5aed4fb876150d56ee`, converted to a raw copy for the overlays. `MSDOS.SYS` has `DoubleBuffer=1`. For `dosmode` its CD, `win98se-4.10.2222.iso` (SHA-256 `c048c31e414e3fe4fec1cdbba42c62452f7df5e9f3afd62464823de4def7f584`), is attached, a copy, for Windows' own files |
| Windows ME | An installed Windows ME (4.90.3000), FAT32 `C:` of 4 GB; its qcow2 image, SHA-256 `4578c938fb42e9732727039984d4c86ac80d044517e2d1b5afd4a5787749b7b2`, converted to a raw copy |
| MS-DOS 8.0 | The floppy image the Windows ME CD boots from (El Torito, 1.44 MB emulation, at the CD's sector 21), taken from `winme-4.90.3000-oem.iso` (SHA-256 `aa7b36e0249e3fe4f100a976a98d2e06f94635cbd6b247610001a4f37ccb67c4`): SHA-256 `1320abddf0c76a664301afb6030becaa1ba8ada0f9354623d40654f5f65f88a4`. Its `CONFIG.SYS` and `AUTOEXEC.BAT` are replaced in the run's copy; its boot sector first shows a menu (1. Boot from Hard Disk, the default; 2. Boot from CD-ROM), answered 2. With Windows ME's disk as `C:` |
| Windows 95 OSR2 | The `osr2` image of `docs/testing/winusb-1.2-baseline-win95.md` (4.00.1111), with `-icount shift=2 -rtc base=localtime` |
| Windows 3.0, 3.1 | MS-DOS 6.22 with Windows 3.0 or Windows 3.1 in `C:\WINDOWS`, those of `docs/testing/winusb-1.2-baseline.md` |

## FAT32 on MS-DOS 7.1 and 8.0 (task 3.3)

`hostrun.py --part 5`: MS-DOS 7.1 is the Windows 98 SE disk started to its prompt (`MSDOS.SYS` `BootGUI=0`, `Logo=0`), `CONFIG.SYS` `DEVICE=C:\WINDOWS\HIMEM.SYS`, `DOS=HIGH`, the driver; MS-DOS 8.0 is the start floppy with the same lines (its `IO.SYS` loads an XMS driver itself, and `HIMEM.SYS` says one is already installed). `-m 32`.

`fat32`: a 64 MB stick with one FAT32 partition (type `0Ch`), made on the host with pyfatfs, plugged in after loading: `DIR`, files of 1 KB, 64 KB and 8 MB copied to and from it and compared by `FC /B` and on the host, `CHKDSK`; on MS-DOS 7.1 also `SCANDISK /CHECKONLY`, on the IDE disk's `C:` first as the measure. `format32`: the same stick plugged in, `FORMAT` answered as it asks, a 64 KB file written and compared, `CHKDSK`, and on MS-DOS 7.1 `SCANDISK`; the volume's boot sector read on the host after QEMU closed it.

| DOS | Controller | Reading | What was read | Checks |
|---|---|---|---|---|
| 7.1 | `piix3-usb-uhci` | `fat32` | `D:` given; the copies and every comparison equal in the guest and on the host; 8 MB read in 12.1 s, written in 14.8 s; `CHKDSK D:` 64,733,696 bytes, 126,433 units of 512 bytes (with its own note that `SCANDISK` checks a FAT32 drive); `SCANDISK` ended with an exit code not 0 on `D:` and on `C:` alike | 27 of 29 |
| 7.1 | `qemu-xhci` | `fat32` | the same; 8 MB read in 1.8 s, written in 2.7 s; `SCANDISK`'s log on both drives: no problem in the directory structure or the FAT, "The free space was being reported incorrectly" | 27 of 29 |
| 7.1 | `piix3-usb-uhci` | `format32` | `FORMAT D:`: "Formatting 62.72M", "Format complete", 126,432 units of 512 bytes; on the host the boot sector's OEM name `MSWIN4.1` and type `FAT32`; the file written and compared; `SCANDISK D:` exit code 0, its log no problem anywhere; on `C:` the free space count again | 18 of 19 |
| 8.0 | `piix3-usb-uhci` | `fat32` | as on 7.1, `SCANDISK` not run; 8 MB read in 12.7 s, written in 14.2 s; `CHKDSK` as on 7.1 | 26 of 26 |
| 8.0 | `qemu-xhci` | `fat32` | the same; 8 MB in 2.7 s each way | 26 of 26 |
| 8.0 | `piix3-usb-uhci` | `format32` | `FORMAT` (from Windows ME's `C:\WINDOWS\COMMAND`) as on 7.1, the boot sector `MSWIN4.1`, `FAT32`; the file written and compared | 16 of 16 |

The checks not passed are `SCANDISK`'s exit code on volumes whose files the script wrote on the host with pyfatfs: the stick of `fat32` and the IDE disk's `C:` (a disk the driver does not serve) show the same, the free space count; the volume MS-DOS 7.1's own `FORMAT` made, written through the driver, has none. So, by operation: a FAT32 stick plugged in after loading gets its letter and is read, written and compared, and `CHKDSK` reads it, on MS-DOS 7.1 and 8.0, each on UHCI and xHCI; `SCANDISK` (which locks the drive and reads it by DOS 7.1's FAT32 calls) was run on MS-DOS 7.1 only, on UHCI and xHCI on the pyfatfs stick and on UHCI on the formatted one, and on MS-DOS 8.0 not at all; `FORMAT` made the stick FAT32 on MS-DOS 7.1 and 8.0 on UHCI only, not read on xHCI. Not read: a FAT32 volume above 2 GB or with clusters above 512 bytes, `FDISK`, a stick the BIOS numbered at boot under these DOSes, GPT.

## MS-DOS mode under Windows 95, 98 and ME (task 3.8)

`dosmode`: the driver's line added to the disk's own `CONFIG.SYS` (after `HIMEM.SYS`), `MSDOS.SYS` `BootGUI=0`, `Logo=0`, `C:\WINDOWS\DOSSTART.BAT` writing a mark; a `usb-kbd` from boot, a 32 MB FAT16 stick plugged in at the first prompt. At the prompt: a line on the USB keyboard, a file written to the stick, `VECS.COM`; `WIN` typed on the PS/2 keyboard; Windows' boxes for hardware it had not seen (the second display adapter, the USB controller) cancelled by Esc until its taskbar shows; Windows' Shut Down box, "Restart in MS-DOS mode"; in MS-DOS mode `VECS.COM` again, then a line on the USB keyboard, `DIR` of the stick, a file written, the file written before compared; `EXIT` typed and Windows' second start. `VECS.COM` prints the vectors the driver hooks, DOS's InDOS byte and, by `--peek 0E45`, the driver's byte `in13`, its nesting count of BIOS disk calls (`src/dos/rdcudos.asm`; its offset from NASM's listing of this build). Windows 98 SE with `-m 64`, Windows 95 with `-m 32`.

| Windows | Controller | Before Windows | At Windows' start (`1605h`) | In MS-DOS mode after Windows (`1606h`) | `EXIT` | Checks |
|---|---|---|---|---|---|---|
| 98 SE | `piix3-usb-uhci` | the line, the stick as `D:`, the file written; `in13` 0 | handed over: UHCI command `0000`, status `0020` (halted), PCI command `0107`; Windows' desktop after 2 boxes | `the start asked`, the UHCI's I/O BAR (Windows left it reading `00000001`) written back to `0000C001`, PCI command `0103`; `shell: Windows ended: the USB controllers started afresh`; then no pass of the driver at all: the start not made, the keyboard not found again, no key event, the stick no letter; `in13` **1** | the stop asked during the owed start: the start made inside the broadcast (`started again in 346519 ms`), then the stop and the hand-over | 18 of 30 |
| 98 SE | `qemu-xhci` | the same | handed over: xHCI command `00000000`, status `00000009` (halted), PCI command `0107` | the same as on UHCI; `in13` **1** | the same (`346718 ms`) | 18 of 30 |
| 95 OSR2 | `piix3-usb-uhci` | the stick as `D:`; lines typed on the USB keyboard lost keys (below); `in13` not read in this run (`VECS.COM`'s own line garbled), its vectors read | handed over as on Windows 98 SE | `the start asked`, the I/O BAR written back as on 98 SE, `started afresh`, and the start made at once (`started again in 5 ms`); the keyboard found again, the stick again as `D:`, key events from the USB keyboard in the log; `in13` 0 | the stop and the hand-over again (`stop 2 ... in 14 ms`) | 16 of 30 |

The vectors (`VECS.COM`) on Windows 98 SE, UHCI and xHCI the same:

| | INT 08h | INT 09h | INT 13h | INT 16h | INT 28h | INT 2Fh | INT 70h | InDOS | `in13` |
|---|---|---|---|---|---|---|---|---|---|
| Before Windows | `0914:001F` | `0914:0028` | `0646:0148` | `0292:0D4A` | `0292:0D2D` | `09E5:01CC` | `0914:0035` | `00` | `00` |
| MS-DOS mode | `0914:001F` | `0914:0028` | `0BB0:0440` | `0292:0D4A` | `0292:0D2D` | `0BB0:03F6` | `0914:0035` | `00` | `01` |

What was read: the driver is at segment `0292h`; the vectors it hooks read the same before Windows and in MS-DOS mode but for INT 13h's and INT 2Fh's, which then point into segment `0BB0h` (that the chains below still reach the driver was not read); its count of BIOS disk calls is 0 before Windows and 1 in MS-DOS mode; with it not 0 the timer's entry, DOS's idle call and the keyboard BIOS's entry stand aside by their code (`dos_safe`, `int28`, `poll16`), as the log agrees (no pass after `1606h`); so the driver serves nothing in the MS-DOS mode Windows 98 SE restarts into. This is issue 0006. Why the count stays at 1 is not established: the stub `int13` decrements it unconditionally once its far call returns, so an increment went unmatched, by a call that never returned through the stub, a caller entering it again, a handler below leaving otherwise, or the double-buffering handler above (issue 0006 lists them); none was read.

On Windows 95 OSR2, with `-icount shift=2`, which this release needs in QEMU, the commands typed through QMP lost keys before Windows and after it alike (the line before Windows 42 of its 56 key events logged, in MS-DOS mode 19 of 54; the PS/2 keyboard's lines garbled as well), and two more runs with the keys held longer (`--key-scale` 1.5 and 3) lost more and repeated some; so the copies on the stick in MS-DOS mode were not read there (read since, with the commands run by a batch file and none typed: the section after Windows ME's paragraph). The 14 checks not passed are those typed commands' and what follows from them. The run in the table is the first, with the keys as on the other guests. On Windows 98 SE another handler (segment `0646h`; `MSDOS.SYS` has `DoubleBuffer=1`) is above the driver on INT 13h before Windows; on Windows 95 OSR2 the vector is the driver's own (before Windows INT 13h `0292:0D9B`, in MS-DOS mode `0F1C:042A`, INT 2Fh `0D51:01CC` and `0F1C:03F6`, `in13` 0).

**Windows ME:** the driver's line in its `CONFIG.SYS` (`readrun.py --scenario win95` on the Windows ME disk, `HIMEM.SYS` put first): Windows ME started to its desktop with nothing in the driver's log; the lines stay in `CONFIG.SYS`, but Windows ME's start loads no real-mode driver from it. Its MS-DOS 8.0 is read from its start disk above; Windows ME has no MS-DOS mode to restart into, so neither the hand-over nor the MS-DOS mode after it can be read there.

## MS-DOS mode under Windows 95 with the commands in a batch file; BootGUI=1; a PIF's own CONFIG.SYS (task 3.8)

Three readings the section above lists as not read, taken with `tests/dos-host/readrun.py --scenario dosmode` and its new options `--batch` and `--pif` (the script only; no code of the driver was changed). **Every reading here is an emulator reading, in QEMU, each configuration read once (single).** No machine was read.

| Item | As read |
|---|---|
| This repository | Branch `wt/dos38` on `dev` at `6c3e2d3`, by `scripts\build.ps1 -Target src`, no warning, every check run: `RDCUDOS.SYS` 30,560 bytes, `3baf20ff68ed13840e31ec0a5ab3228a9cbb0c088ea28e803de964f7179d4f63`; `RDCUCORE.BIN` 188,256 bytes, `acab9d233aeca74984d8d8a7139c127e7a4baa506e8584a33254b4443a720a62`; the driver's byte `in13` at offset `0E5E` (NASM's listing) |
| rdc-usb-core, rdc-usb-class-drivers | Commits `1fbca9085b74d03bff78d8cff3590734262b19fe` and `74358da0778dcae5aa3ddf4a4a07e0c441f3f0a3`, plain clones at those commits, compiled unmodified |
| Guests, QEMU | The Windows 98 SE and Windows 95 OSR2 images and the Windows 98 SE CD of the section above (the Windows 98 SE disk as a raw copy of its qcow2 image, `qemu-img compare` reporting them identical), each run on a qcow2 overlay deleted when the reading was written down; QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium`; Windows 95 with `-m 32 -icount shift=2 -rtc base=localtime`, Windows 98 SE with `-m 64` |

**The commands without typing (`--batch`).** The keys typed through QMP are lost on Windows 95 under the `-icount` it needs (the section above), so the commands of MS-DOS mode are run by `C:\WINDOWS\DOSSTART.BAT` (or, for a PIF, `C:\RDCU\PIFRUN.BAT`), the same file: it waits, with `CHOICE /T` as the delay, for `D:\STICK.TXT` of the stick the script plugs in with `device_add` once the USB keyboard is found again; lists `D:` into `C:\RDCU\MSDM.TXT`; copies `RDCUDOS.SYS` to `D:\AFTER.BIN` and compares it with `FC /B`; runs `VECS.COM` into the same file; then waits in `CHOICE` for one key, which the script sends on the USB keyboard (`x`), so that a key read through the driver in MS-DOS mode is a result of its own. `MSDOS.SYS` has `BootGUI=1` (`--gui-boot`), so no `WIN` is typed either. The keys that remain are the Shut Down box's (Ctrl+Esc, U, M, Enter on the PS/2 keyboard, as before) and, on Windows 95 only, `EXIT` typed on the prompt the batch file leaves, tried again every 25 seconds until Windows starts again. After QEMU closed, the script read `MSDM.TXT` from the disk and `AFTER.BIN` from the stick on the host.

| Windows | Reading | Controller | In MS-DOS mode | Windows again | Checks |
|---|---|---|---|---|---|
| 95 OSR2 | Restart in MS-DOS mode, `--batch` | `piix3-usb-uhci` | `the start asked`, the I/O BAR written back as before, `started afresh`, `start 1: 1 controller(s) started again in 13 ms`; the USB keyboard found again; the stick as `D:`; the batch file's listing of `D:` (`STICK.TXT`), the file copied and `FC /B`: "no differences encountered"; on the host `AFTER.BIN` on the stick is `RDCUDOS.SYS`; the `x` on the USB keyboard read by `CHOICE`; INT 13h `0D89:042A`, INT 2Fh `0E6C:01CC`, InDOS 0 | `EXIT` typed on the prompt; `stop 2` in 16 ms and the hand-over again | 14 of 14 |
| 95 OSR2 | Restart in MS-DOS mode, `--batch` | `qemu-xhci` | the same; the start made in 224 ms; the batch file's results as on UHCI; INT 13h `0D89:042A`, INT 2Fh `0E6C:01CC` | `EXIT` typed; `stop 2` in 3 ms and the hand-over again | 14 of 14 |
| 98 SE | `BootGUI=1`, no `--batch` (the commands typed, as in the section above) | `piix3-usb-uhci` | the driver loaded and Windows started by `IO.SYS` itself, the hand-over 1.0 s after the driver's boot wait; Restart in MS-DOS mode; the line at `1606h` ("1 BIOS disk call(s) ... the count put back to 0"), the start made in 164 ms, `in13` 0, INT 13h `0A1D:0440`, INT 2Fh `0B01:01CC`; the USB keyboard found again and its line typed, `DIR` of the stick, a file written, `AFTER.BIN` equal on the host | `EXIT` typed; `stop 2` in 22 ms and the hand-over again | 20 of 20 |
| 98 SE | `BootGUI=1`, no `--batch` | `qemu-xhci` | the same; the start made in 281 ms; `in13` 0 | the hand-over again | 20 of 20 |
| 98 SE | a PIF's own `CONFIG.SYS`, `--pif` | `piix3-usb-uhci` | see below | Windows' own "Press any key to continue..." answered on the PS/2 keyboard; the hand-over again | 13 of 13 |
| 98 SE | a PIF's own `CONFIG.SYS`, `--pif` | `qemu-xhci` | see below | the same | 13 of 13 |

**A PIF's own CONFIG.SYS.** The PIF was made once in the Windows 98 SE guest, by the Properties of a DOS program (`ATTRIB.EXE` in `C:\WINDOWS\COMMAND`) opened from Explorer on the PS/2 keyboard: Program tab, Cmd line `C:\RDCU\PIFRUN.BAT`, Advanced, "MS-DOS mode" with "Warn before entering MS-DOS mode" cleared, "Specify a new MS-DOS configuration", the CONFIG.SYS box left with Windows' lines (`DOS=HIGH,UMB`, `Device=C:\WINDOWS\Himem.Sys`) and `device=c:\rdcu\rdcudos.sys` added, the AUTOEXEC.BAT box as Windows filled it. The 1,217-byte file is a Windows file made in the guest and is not tracked; `--pif` takes it and puts it, with `PIFRUN.BAT`, in `C:\RDCU`. The driver's line is also in the disk's own `CONFIG.SYS`, so that Windows starts over the driver as before. After Windows' desktop (`BootGUI=1`) the PIF was run from Start, Run (`C:\RDCU\PIFRUN.PIF`, typed on the PS/2 keyboard). Read: Windows 98 printed "Windows 98 is now starting your MS-DOS-based program."; the machine restarted into the PIF's configuration, and the driver's banner came a second time, from the PIF's `CONFIG.SYS` (two banners in the log), with its line "RDCUDOS: drives D: E:"; the USB keyboard found, the stick (plugged in then) given `D:`, and the batch file's results as for Windows 95 (the listing, the file written and equal on the host, the `x` read by `CHOICE`; INT 13h `067B:0148` and INT 2Fh `0A1A:01CC` on UHCI). None of the lines at `1606h` came: this driver was loaded afresh by the PIF's configuration, not restarted. When the batch file ended Windows' "Press any key to continue..." waited; a key on the PS/2 keyboard let Windows start again, over the driver loaded from the disk's `CONFIG.SYS`, with the hand-over at its start (`shell: Windows starts in 386 enhanced mode`).

**Windows 98 first edition** was not read: the testing documents name no installed guest image of it (only its CD, `win98fe-retail.iso`), and making one is a Setup run of its own; the step was left. **Windows ME** has no MS-DOS mode: its start loads no real-mode driver from `CONFIG.SYS` and it has no "Restart in MS-DOS mode", so only its MS-DOS 8.0, started from its start disk, is read and served (the FAT32 section above); that part of task 3.8 is met by those readings.

## Windows 3.0 in real mode and Windows 3.x in standard mode (task 6.1)

`win3` as in `docs/testing/dos-host-win3-mouse.md` (its steps, Notepad with 200 lines, the USB mouse plugged in at the prompt, `RDCUMOUS.DRV` and the wheel helper), and with `--stick`: the 32 MB stick plugged in at the prompt (`D:`), Notepad started on `D:\LINES.TXT`, the line typed on the USB keyboard into it, then Notepad's File, Save, so that Windows reads the file from the stick and writes it back through the driver while it runs. The driver's XMS block is read from its line at loading.

| Windows, mode | Memory | Controller | The driver's XMS block | Read in Windows | Windows left | Checks |
|---|---|---|---|---|---|---|
| 3.1, standard (`WIN /S`) | 64 MB | `piix3-usb-uhci` | 1,288 KB at physical `01000000h` (16 MB) | `LINES.TXT` opened from the stick; the pointer, the click (7,275 pixels), the wheel's scroll through the helper (1,357) and back (0), no cursor key from the DOS driver, the PS/2 mouse (54), the line typed; saved: on the host the stick's `LINES.TXT` begins with the line typed | not left (below) | 21 of 23 |
| 3.0, real (`WIN /R`) | 64 MB | `piix3-usb-uhci` | at `01000000h` | the same (click 7,552, scroll 1,413); saved and read on the host | yes; after it the USB keyboard typing, INT 33h's motion 80, `DIR D:` | 30 of 30 |
| 3.0, standard | 16 MB | `qemu-xhci` | at `00110000h` (no extended memory above 16 MB) | the same (click 7,552, scroll 1,443); saved and read on the host | yes, the same after it | 29 of 29 |
| 3.0, standard | 64 MB | `piix3-usb-uhci` | at `01000000h` | the machine restarted as Windows started (`BOOTS.TXT` two boots, the driver loaded twice) | - | 21 of 30 |

Of the 3.1 reading's two checks not passed, one is Windows 3.1 not left by keys, as before (`docs/testing/dos-host-win3-mouse.md`); the other the script's: it looked for the saved line in capitals, and the file holds it as typed, in small letters (the check made case-blind after this reading). Windows 3.0 in standard mode above 16 MB restarts the machine with or without a USB driver (`docs/testing/dos-host-win3-mouse.md`): WINUSB's memory fix for it is left out (roadmap question 3).

**Windows 3.1 not left by keys, without the driver.** `win3 --no-driver --stock-mouse --exit-ps2`: MS-DOS 6.22 with no USB driver at all, Windows' own mouse driver, the keys that leave Windows (Alt+F, X, N; Alt+F, X, Enter; then Alt+F4, Enter) typed on the PS/2 keyboard. The same as with the driver: Notepad's File menu did not take X (a new, untitled Notepad with the N in it, its box asking to save), and Program Manager's box to end the session did not come; the prompt was not reached (6 of 14, the USB checks failing as there is no USB driver). So the limit is not the driver's; it is how these keys reach Windows 3.1 in standard mode through QMP here, not diagnosed further.

So, for task 6.1: while Windows 3.0 in real mode and Windows 3.x in standard mode run, the driver's timer work goes on: the USB keyboard and mouse are served, and a USB stick is read and written by Windows itself, on UHCI and xHCI; with 64 MB its XMS block is placed at 16 MB, above the memory Windows' standard mode can use. Not read: Windows 3.1 in standard mode above 16 MB on xHCI, Windows for Workgroups 3.11, OHCI and EHCI, a DOS program run from Windows, `/RTC`.

## What was not read

- Windows 98 first edition (no installed guest image); Windows 95's first release and OSR 2.5; a PIF that gives its own `AUTOEXEC.BAT` lines of a driver or a TSR; the "Restart in MS-DOS mode" shortcut Windows 98 can place on the Start menu (the Shut Down box's choice of it was read; the shortcut is not a different path in the driver, but it was not run); `BootGUI=1` on Windows 95 on its own (it was set there as the route of the batch readings, which start Windows without a typed `WIN`; the readings of its own, with the commands typed, were made on Windows 98 SE only).
- With rdc-usb-windows's drivers installed in Windows 95 or 98 (question 7): Windows' own USB drivers were not installed either (their boxes cancelled).
- A machine.

## How the readings were made

```
python tests/dos-host/hostrun.py --base W98SE.IMG --system msdos71 --mem raw --driver out/dos --run RUN --part 5 --scenario fat32|format32 --hc uhci|xhci
python tests/dos-host/hostrun.py --base WME.IMG --system msdos80 --floppy ME-START.IMG --mem raw --driver out/dos --run RUN --part 5 --scenario fat32|format32 --hc uhci|xhci
python tests/dos-host/readrun.py --scenario dosmode --system win98 --base W98SE.IMG --driver out/dos --run RUN --hc uhci|xhci --ram 64 --cdrom W98SE.ISO --win-wait 60 --peek 0E45
python tests/dos-host/readrun.py --scenario dosmode --system win95 --base OSR2.IMG --driver out/dos --run RUN --hc uhci --ram 32 --win-wait 60 --peek 0E45 --key-scale 3 --qemu-arg=-icount --qemu-arg=shift=2 --qemu-arg=-rtc --qemu-arg=base=localtime
python tests/dos-host/readrun.py --scenario dosmode --system win95 --base OSR2.IMG --driver out/dos --run RUN --hc uhci|xhci --ram 32 --win-wait 60 --gui-boot --batch --key-scale 3 --qemu-arg=-icount --qemu-arg=shift=2 --qemu-arg=-rtc --qemu-arg=base=localtime
python tests/dos-host/readrun.py --scenario dosmode --system win98 --base W98SE.IMG --driver out/dos --run RUN --hc uhci|xhci --ram 64 --cdrom W98SE.ISO --win-wait 60 --gui-boot --peek 0E5E
python tests/dos-host/readrun.py --scenario dosmode --system win98 --base W98SE.IMG --driver out/dos --run RUN --hc uhci|xhci --ram 64 --cdrom W98SE.ISO --win-wait 60 --pif PIFRUN.PIF --peek 0E5E
python tests/dos-host/readrun.py --scenario win95 --system win95 --base WME.IMG --driver out/dos --run RUN --hc uhci --ram 64 --boot-wait 300
python tests/dos-host/readrun.py --scenario win3 --base W31-DISK --system msdos622 --driver out/dos --run RUN --hc uhci --wincmd "C:\WINDOWS\WIN /S" --win-wait 60 --ram 64 --stick --late-mouse
python tests/dos-host/readrun.py --scenario win3 --base W30-DISK --system msdos622 --driver out/dos --run RUN --hc uhci|xhci --wincmd "C:\WINDOWS\WIN /R"|"C:\WINDOWS\WIN /S" --win-wait 60 --ram 64|16 --stick --late-mouse
python tests/dos-host/readrun.py --scenario win3 --base W31-DISK --system msdos622 --driver out/dos --run RUN --hc uhci --wincmd "C:\WINDOWS\WIN /S" --win-wait 60 --no-driver --stock-mouse --exit-ps2
```

At most two guests ran at once, each on its own QMP port.
