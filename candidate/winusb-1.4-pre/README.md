# candidate/winusb-1.4-pre

WINUSB 1.4-pre's files that Phases 8, 9 and 14 adapt, as they arrived, unadapted: the sound drivers with their mixer and sound test programs (Phase 8), the camera program and its JPEG decoder (Phase 9), and the communications driver with the DOS tool's and the DOS driver's serial parts (Phase 14). **Nothing here is adapted, renamed or split.** Each file stays here until its phase's change adapts it into `src/`, and its row of `ARRIVAL.tsv` changes in that commit.

`candidate/winusb` holds WINUSB 1.2's files, the base of the DOS host and of the DOS tool. This folder holds the later versions of the files the three phases adapt, from the snapshot design record 0013 names (`docs/design/0013-winusb-1.4-study.md`), each pinned, so that a phase's source is here beside 1.2's. Seven of the fourteen are byte for byte those of `candidate/winusb` (`win/camjpeg.c`, `win/camjpeg.h`, `win/winbeep.c`, `win/wincam.rc`, `win/winmix.c`, `win/winmix.rc`, `win/winsndlb.asm`); six changed since 1.2 (`dos/winstor.asm`, `inc/winapi.h`, `tools/audtest.c`, `tools/wininfo.c`, `win/wincam.c`, `win/winsound.c`); and `win/wincomm.c` is not in 1.2's candidate.

## Source

WINUSB 1.4-pre, the snapshot design record 0013 names. It is not a git checkout and has no commit, so each file is pinned by its SHA-256 in `scripts/arrival/candidate-winusb-1.4-pre.json` and in its row of `ARRIVAL.tsv`; `git show` cannot give the text that arrived, and a copy of the snapshot read at `src/<source path>` gives it, byte for byte.

The snapshot's `LICENSE` is the GNU GPL version 3 text, byte for byte WINUSB 1.2's `LICENSE` (SHA-256 `3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986`); none of the fourteen files carries a copyright line, licence line or SPDX identifier of its own. They come on the author's grant as `docs/legal-provenance.md` records it (D3, D23), and the maintainers' answer to rdc-usb-windows' question 643 (maintainers: "My statement covers it") covers this copy too; they are carried under this repository's licence, GPL-2.0-or-later. The snapshot's files that name GPL-2.0-only are not here (design record 0013, section 8).

## What is here

| WINUSB folder | Files | Phase and task; proposed destination |
|---|---|---|
| `dos` | `winstor.asm` | Phase 14, task 14.3 (its serial ports and INT 14h); `src/dos` |
| `inc` | `winapi.h` | Phases 8, 9 and 14 (the interface's function codes and structures); `src/include` |
| `tools` | `audtest.c` | Phase 8, task 8.7 (the sound test program); `src/dostools` |
| `tools` | `wininfo.c` | Phase 14, task 14.8 (the DOS tool); `src/dostools` |
| `win` | `winsound.c`, `winsndlb.asm` | Phase 8, task 8.3 (the sound driver); `src/sound` |
| `win` | `winbeep.c` | Phase 8, task 8.6 (the beep driver); `src/sound` |
| `win` | `winmix.c`, `winmix.rc` | Phase 8, task 8.3 (the mixer program); `src/wintools` |
| `win` | `wincam.c`, `wincam.rc`, `camjpeg.c`, `camjpeg.h` | Phase 9, task 9.2 (the camera program); `src/wintools` |
| `win` | `wincomm.c` | Phase 14, task 14.6 (the communications driver); `src/comm` |

14 files: 8 C files and 2 headers, 2 NASM files and 2 resource scripts; 16,662 lines. Every byte of the fourteen is ASCII, TAB, CR or LF, and every line ends CRLF in the snapshot itself.

## What changed on arrival

Nothing. The snapshot holds these files as ASCII with CRLF line endings, and they are copied byte for byte, so `ARRIVAL.tsv`'s `source_sha256` and `sha256_here` are the same value in every row and `changed_on_arrival` reads "none". This repository's `.gitattributes` (`* text=auto eol=crlf`) leaves the working tree as it is.

## What is not here

The rest of the snapshot: its core, NT, VxD and WDM code, its other DOS, Windows and tools files, its tests, its icons and cursors, and its `bin` folder. Its loader files (`src/dos/wubootbs.asm`, `wuboot.asm`, `wubootin.asm`) arrive by their own map and record (design record 0017; `scripts/arrival/boot-ranges.json`). Nothing under `src/` includes a file of this folder.

## The checks

From the root of this repository:

```
python scripts/arrival/arrival.py check
python scripts/arrival/arrival.py check --source-dir <a copy of WINUSB 1.4-pre>
```

`check` checks both candidates. This one's part reads every row of `ARRIVAL.tsv`: the file is ASCII with CRLF, its SHA-256 is the manifest's and the plan's, and the row's destination and design record are the plan's. With `--source-dir`, each file here is also compared byte for byte with the copy's file. At the arrival: 14 files, 16,662 lines, 0 differences, and 0 differences against the copy.

The arrival is made again with `python scripts/arrival/arrival.py make-1.4-pre --source-dir <a copy of WINUSB 1.4-pre>` (or with `RDCU_WINUSB14PRE` naming the copy), which refuses a file whose SHA-256 is not the plan's or whose text is not ASCII with CRLF. Nothing here is built.
