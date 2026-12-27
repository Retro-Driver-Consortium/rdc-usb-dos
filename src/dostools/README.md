# dostools

DOS programs: the DOS tool, the disk read benchmark, WINUSB's programming interface for this driver, the maker of the start floppy or partition and the sound test program (roadmap tasks 4.1, 4.6, 1.9, 15.5 and 8.7). The folder name is proposed (`docs/architecture.md`, "The layout").

`rdcuwapi.asm` is `RDCUWAPI.COM` (design record 0007, sections 5 and 14; roadmap question 117): a resident program, loaded by choice after `RDCUDOS.SYS`, that answers WINUSB's INT 2Fh `D4h` for programs written for WINUSB and passes their calls to the driver. It is written new, in NASM, as a `.COM`; WINUSB 1.2's `inc/winapi.h` and `dos/winstor.asm` were read for the layouts and codes only. Its host test is `tests/dos-host/wapitest.py`.

The DOS tool, `RDCUTRDO.EXE` (design record 0012), a 16-bit real-mode DOS program built by Open Watcom 2 in the large model:

| File | What it is |
|---|---|
| `rdcuinfo.c` | The program: finding the driver, the calls of the programming interface (design record 0007), the views and safe removal; from WINUSB 1.2's `src/tools/wininfo.c` |
| `rdcufmt.c`, `rdcufmt.h` | The text of the interface's answers, the reading of an answer's count and the guard of a safe removal, shared with the host test; from WINUSB 1.2's `src/tools/winfmt.c` and `winfmt.h` |
| `rdcufs.c`, `rdcufs.h` | Partition tables and file systems; from WINUSB 1.2's `src/tools/winfs.c` and `winfs.h` |
| `rdcudesc.c`, `rdcudesc.h` | A device's descriptors decoded field by field; from rdc-usb-windows' `src/tree/rdcu_tr_core.c` and `.h`, xHCI98 3.6.0.0's USB Tree |
| `rdcucall.c`, `rdcucall.h` | The call of the programming interface: the request block filled, the status from `AX`, a busy answer tried again; shared with the benchmark and the host test; written new |

The disk read benchmark, `RDCUBNCH.EXE` (design record 0020), a 16-bit real-mode DOS program in the large model:

| File | What it is |
|---|---|
| `rdcubnch.c` | The program: a DOS drive's reads, a raw disk's through the programming interface, the file test; from WINUSB 1.2's `src/tools/dskbench.c` |
| `rdcubrun.c`, `rdcubnch.h` | The run: the command line, the reads in blocks of whole sectors, the BIOS's clock and the result lines, shared with the host test; written new |
| `rdcucall.c`, `rdcucall.h` | The call of the programming interface, the DOS tool's (above) |

The generic USB transfer tool, [RDCUXFER.EXE](../../docs/using/dos-usb-transfers.md) (design record 0045, section 7), a 16-bit real-mode DOS program in the large model, written new:

| File | What it is |
|---|---|
| `rdcuxfer.c` | DOS installation check, INT 2Fh calls, BIOS tick wait, break handlers and file I/O |
| `rdcuxfr.c`, `rdcuxfr.h` | The command line, transfer requests, polling and queued reads, shared with `tests/dostool/xfertest.c` |

The [DOS serial port view](../../docs/using/dos-serial-view.md),
`RDCUSERP.EXE` (record 0047), is a 16-bit real-mode DOS program in the small
model.

| File | What it is |
|---|---|
| `rdcuserp.c`, `rdcuserp.h` | The serial view and rate command, shared with `tests/dostool/serptest.c`; written new |
| `rdcucall.c`, `rdcucall.h` | The shared request setup and BUSY retry |

The maker of the start floppy or partition, `RDCUMKB.EXE` (design record 0017, sections 9 and 10.7), a 16-bit real-mode DOS program in the large model, written new:

| File | What it is |
|---|---|
| `rdcumkb.c` | The program: the drive's facts (IOCTL `4409h`, INT 21h `3305h`, the driver's interface, the loader's mark in memory), INT 25h and 26h, the BIOS's hard disks' sector 0 through INT 13h, the files and the question |
| `rdcumkbs.c`, `rdcumkbs.h` | The sector and the order of writes, shared with the host test: the BPB read and refused or taken, the boot sector merged around it, the primary partition found, the runs of the maker and of its undo over a table of the disk's calls |
| `rdcucall.c`, `rdcucall.h` | The call of the programming interface, the DOS tool's (above) |

The boot sector it writes is `RDCUBS.BIN` as built from `src/boot/rdcubs.asm`, which the build writes as `rdcubsec.h` (`scripts/bin2h.py`) for it to include.

The sound test program, `RDCUATST.EXE` (design record 0035, step S4b), a 16-bit real-mode DOS program in the large model:

| File | What it is |
|---|---|
| `rdcuatst.c` | DOS entry point, sound and log interface calls, playback and recording |
| `rdcuatc.c`, `rdcuatc.h` | Command parsing and sound test helpers shared with the host test |
| `rdcuawav.c`, `rdcuawav.h` | The RIFF WAV reader and the 44-byte header of a PCM file the program writes, 8 or 16 bits to a sample and one or two channels, and WINUSB's test tone; from WINUSB 1.4-pre's `src/tools/audtest.c` (questions 858 and 859) |
| `rdcuacfg.c`, `rdcuacfg.h` | The mixer settings file `RDCUAUD.VOL`: its name, and the records of a device's six volume controls, its recording source and its mute, read and written (question 860); the record's fields WINUSB 1.4-pre's `struct winvolrec` |

The DOS camera commands (design record 0036, section 11.7):

| File | What it is |
|---|---|
| `rdcucamt.c`, `rdcucamt.h` | Camera and mode listing and a one-frame capture, shared with `tests/dostool/camttest.c` |
| `rdcucamf.c`, `rdcucamf.h` | A frame's BMP: the size, the header, a row converted from YUY2 or NV12 to B, G, R by WINUSB's camera's BT.601 tables, and the whole frame written bottom-up with each row padded to four bytes, up to 4,096 pixels wide (`CF_MAX_W`: the converted row is an ordinary buffer, which a far pointer of the 16-bit large model must not run past); a Motion-JPEG frame saved as the camera sent it, refused unless SOI begins and EOI ends it (roadmap questions 849 to 851). Shared with the host test |

The camera commands and frame writers are written new. The conversion follows WINUSB 1.4-pre's `src/win/wincam.c` as read and copies no line of it. Its host test is `tests/dostool/camftest.c` and its altered copies are made by `tests/dostool/camfalter.py`.

Each file but `rdcuserp.c`, `rdcuserp.h`, `rdcuxfer.c`, `rdcuxfr.c`, `rdcuxfr.h`, `rdcucall.c`, `rdcucall.h`, `rdcubrun.c`, `rdcubnch.h`, `rdcucamt.c`, `rdcucamt.h`, `rdcucamf.c`, `rdcucamf.h`, `rdcumkb.c`, `rdcumkbs.c`, `rdcumkbs.h`, `rdcuawav.c`, `rdcuawav.h`, `rdcuacfg.c`, `rdcuacfg.h` and `rdcuatc.h` arrived by a range map (`scripts/arrival/dos-ranges.json`, `tree-ranges.json` and `atst-ranges.json` for `rdcuatst.c` and `rdcuatc.c`), its rows in `docs/legal-provenance.md`; the four sound files were adapted by hand from WINUSB 1.4-pre's `src/tools/audtest.c`, their rows there too. The host tests are in `tests/dostool`. Playback, recording, MIDI and mixer commands need the resident USB sound core (design record 0035).
