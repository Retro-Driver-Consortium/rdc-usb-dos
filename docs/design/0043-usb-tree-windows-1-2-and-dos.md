# 0043: The USB Tree for Windows 1 and 2, and a full-screen USB Tree for DOS

**Status: proposed.** Roadmap tasks 4.9 and 5.5, with their readings 4.9-R and 5.5-R. Its questions are the roadmap's 1086 to 1094, each decided under the maintainers' standing instruction (the words as at question 480), not the maintainers' own choice; an independent review checks them. Every string a user sees here is a draft (`AGENTS.md`, user-visible strings).

**What the maintainers asked for:** "Win 1/2 Tree + DOS full-screen Tree". A USB Tree is required for DOS and for Windows 1, 2 and 3; Windows 3.x has `RDCUTR16.EXE` (record 0024). This record adds the other two: a USB Tree for Windows 1.0x and 2.x in real mode with the functions of `RDCUTR16.EXE` where those systems allow them, and an interactive full-screen text-mode USB Tree for DOS. Both share the Tree's model code with `RDCUTR16.EXE` and do not fork it.

**Rests on:** D6 and D25 (the names), D11 (the suffix ` (RDC)`), D14 (no file of Windows 1 or 2 changed), D15 (DOS before 5.0 not carried); record 0007 (the programming interface); record 0012 (the DOS tool: its call, its retries, its safe removal and its guard); record 0024 (the USB Tree for Windows 3.x: its window, its views, its edits E1 to E12, its list's model `rdcutrls.c`); record 0001, section 5.3 (`WINMOU12.DRV`, WINUSB's one program for Windows 1 and 2, and its `buildtools/nefix.py`, left out by D14 and read here for the fields Windows 1 and 2 look at).

## 1. The two programs

| Program | For | What it is |
|---|---|---|
| `RDCUTR12.EXE` | Windows 1.0x and 2.x in real mode, on `RDCUDOS.SYS` | One 16-bit Windows program for both (question 1086): the window of `RDCUTR16.EXE` made with what Windows 1.04 and 2.03 both have |
| `RDCUTRFS.EXE` | DOS, the prompt and a DOS session | A 16-bit real-mode DOS program, full screen in text mode (question 1089) |

Both find the driver as `RDCUTR16.EXE` does (record 0024, E9: the ids `C0h` to `FFh`, the answer `'RD'`, `'CU'`, the public block's signature `RDCB` and the interface's major version), make every call through INT 2Fh with the DOS programs' call (`rdcucall.c`: the status from `AX`, `RDCU_E_BUSY` tried again up to 18 times about 55 ms apart), and show the same views from the same code (section 4).

## 2. What was read

### 2.1 The programs Windows 1.04 and 2.03 bring

The fields of the NE header, read with a script from the programs in `C:\WINDOWS` of the two installed guests of `docs/testing/winusb-1.2-baseline.md` ("The guests"), and from `KERNEL.EXE`, `USER.EXE` and `GDI.EXE` on their Setup disks (`win1.04-floppies`, `win2.03-floppies`, the files of that record's table). Nothing of them is tracked; the facts are.

| | Windows 1.04 | Windows 2.03 |
|---|---|---|
| Linker version (NE offset 02h) | 4.0 (most), 5.0 (`CALC.EXE`, `PAINT.EXE`) | 5.1 (all but `WRITE.EXE`, 5.0) |
| Expected Windows version (3Eh) | 0 (most); 0200h (`CALC.EXE`), 0101h (`PAINT.EXE`) | 0201h (all) |
| Target system (36h), second flags (37h), fast-load area (38h) | 0, 0, none | 0, 0, none |
| Alignment shift (32h) | 4 | 4 |
| Program flags (0Ch) | 0006h (most) or 0002h | 0002h |

`Open Watcom 2`'s linker, `system windows`, writes the expected version 0300h, the target system 2, the flags 0302h and a shift of 1 for the same source.

**What both systems export,** by name and ordinal from their `KERNEL.EXE`, `USER.EXE` and `GDI.EXE`: every import of `RDCUTR16.EXE` (its list, `scripts/imports/rdcutr16.exe-win16.allow`) is there in both but these: `GetWinFlags` (KERNEL 132), `GlobalDosAlloc` and `GlobalDosFree` (KERNEL 184 and 185), `IsDBCSLeadByte` (KERNEL 207, 2.03 has it as another name at that ordinal and 1.04 not at all), `GetKBCodePage` (KEYBOARD 132), `wsprintf` (USER 420), `DrawFocusRect` (USER 466), and on 1.04 only `ExtTextOut` (GDI 351). Of these, `IsDBCSLeadByte` and `GetKBCodePage` are the C library's start-up code's, not the program's.

### 2.2 Which programs Windows 1.04 and 2.03 load (a probe in QEMU)

Emulator readings, in QEMU 11.1.0 on the second machine, each configuration read once (single); no machine was read. A probe program built from one source by `Open Watcom 2` (a window with a list box, an edit control, a button and a check box, a timer, a dialog with a scroll bar from a resource, a file written by the C library) in five forms: A as the linker wrote it; B, C and D rewritten by `scripts/neoldwin.py` (section 3.2) with the expected version 0, 0201h and 0100h; E as A with only the expected version made 0201h. Each started by `WIN.INI`'s `run=`, on the guests' MS-DOS 6.22 with `SETVER.EXE`, `HIMEM.SYS` and `DOS=HIGH`.

| | A | B | C | D | E |
|---|---|---|---|---|---|
| Windows 2.03 | Refused: "A newer version of Windows is required to run C:\P\P12A.EXE" | Ran: window, timer, dialog | Ran | Ran | Ran |
| Windows 1.04, `SETVER WIN100.BIN 3.40` set | Ran | Ran | Ran | Ran | Ran |

- **Windows 2.03 refuses a program marked for Windows 3.0,** and takes one marked 0, 0100h or 0201h; the other fields did not matter there (E ran).
- **Windows 1.04 on MS-DOS 6.22 starts no program unless `SETVER` gives `WIN100.BIN` a version of DOS 3.** MS-DOS 6.22's own table holds `WIN200.BIN 3.40` and no `WIN100.BIN`; with none, `run=NOTEPAD.EXE` did nothing (as `docs/testing/dos-host-windows-1-2.md` found for every program); after `SETVER WIN100.BIN 3.40` and a restart, Notepad and every probe ran. This is the cause of that record's finding that "Windows 1.04 on this guest starts no program".
- `GetVersion` answered 0301h on 1.04 (its low byte 1, the major version; its high byte 3) and 0302h on 2.03.
- Windows 1.04 draws a button's `&` as it is; Windows 2.03 underlines the letter.

## 3. `RDCUTR12.EXE`: the USB Tree for Windows 1.0x and 2.x

### 3.1 One program, marked for Windows 2.01 (question 1086)

One program serves both: marked with the expected version 0201h, as Windows 2.03's own programs are, so that Windows 2.x loads it as one of its own (section 2.2); Windows 1.04 loads it as it loads its own `CALC.EXE`, marked 0200h. It imports only what both systems export (section 2.1), and asks `GetVersion` at its start for the one behaviour that differs, the buttons' `&`.

Options not taken: **two programs,** one marked 0 for 1.0x and one 0201h for 2.x: nothing either would do differently, and two files to install and keep; **one marked 0** (1.0x's own): Windows 2.03 runs it too, but as a program of Windows 1, where 2.x programs are its own; **`RDCUTR16.EXE` itself:** Windows 2.03 refuses it (2.2), and it imports what neither system has.

Not read: Windows 1.01 to 1.03, Windows 2.1x and Windows/286 (only 1.04 and 2.03 are installed as guests); Windows/386 2.x is not carried (D15).

### 3.2 The toolchain and the rewrite (question 1087)

The repository's toolchain for Windows programs, as `RDCUTR16.EXE`'s: `wcc -ml -zw -bt=windows -ox -s`, `wrc -r -bt=windows`, `wlink system windows`, large model, Open Watcom's 16-bit C library for Windows (applications keep the runtime, question 15). Then:

- **`scripts/neoldwin.py`** (written new, Python 3, the standard library only) rewrites the linked program in place with the fields of section 2.1: the expected version 0201h, the target system, the second flags byte, the fast-load area and the CRC 0, the program-type bits 0300h cleared, the segments and resources moved to 16-byte alignment (a shift of 4), and every segment fixed (in real mode a far call into a moveable code segment of the program is safe only through the entry table's thunks, which the linker writes for exported entries alone). It checks its own result (every segment's and resource's bytes kept, every field as set) and has a self-test the build runs. WINUSB's `nefix.py`, which does the like for `WINMOU12.DRV`, was read for the fields and not copied; it also moves the NE header to 400h for the Setup programs that link a driver into `WIN100.BIN`, which a program does not need.
- **The C library's start-up imports** `IsDBCSLeadByte` and `GetKBCodePage`, which neither system has. The program links its own two functions of those names, answering for a single-byte code page (437; no lead byte), so that the linker takes them and imports neither. No other start-up import is missing.
- **The import list** `scripts/imports/rdcutr12.exe-win16.allow` holds every import, each one checked by name and ordinal against both systems' modules (section 2.1); the import check holds the program to it as every 16-bit Windows module (question 17).
- **Its budget:** held to 96 KB (98,304 bytes) by the build, as `RDCUTR16.EXE`.

### 3.3 What differs from `RDCUTR16.EXE`

| | `RDCUTR16.EXE` | `RDCUTR12.EXE` | Why |
|---|---|---|---|
| The tree's lines | Drawn by an owner-drawn list, with a coloured mark per kind | Characters in a plain list box's lines (`|  `, `+- `, `` `- ``), from `rdcutrui.c`'s `tu_prefix`; no coloured mark | Owner-drawn controls, `DrawFocusRect` and, on 1.04, `ExtTextOut` are not there |
| The requests' memory | `GlobalDosAlloc`, 48 KB down to 8 KB | Fixed global memory, 32 KB down to 8 KB, which is below 1 MB in real mode | `GlobalDosAlloc` is not there; Windows 1 and 2 run in real mode only |
| The call | Directly in real mode, by DPMI `0300h` in protected mode | Directly | Real mode only |
| The details pane | 30,000 bytes, tab stops at 80 dialog units, `ES_READONLY` or the pane subclassed on Windows 3.0 | 12,000 bytes, each TAB made spaces to column 24, the pane subclassed (record 0024, E8's way for 3.0) | No tab stops and no `ES_READONLY`; an edit control keeps its text in the program's data segment |
| The report's name | `COMMDLG.DLL` where there and not in real mode, else its own dialog | Its own dialog | Real mode |
| Text formatting | `wsprintf` | The C library's `sprintf` | `wsprintf` is not there |
| The buttons' letters | `&` | `&` on 2.x; no `&` on 1.0x, where it is drawn as it is | Section 2.2 |
| The mouse speed | Saved in `WIN.INI` on OK | Not saved (section 3.4) | |
| Its colours | The button face, the check box's background by `WM_CTLCOLOR` | Windows' own | |

The views (the driver's entry, the disks, a device's details and descriptors, the log, safe removal's steps and answers, the report's body) are `RDCUTR16.EXE`'s, from the same code (section 4); the dialogs are `rdcutree.rc`'s, the one resource file of both.

### 3.4 The mouse speed (question 1094)

The button and its dialog are `RDCUTR16.EXE`'s: `RDCU_FN_SETOPT`'s pointer speed set at once as the scroll bar moves, put back on Cancel, the button on only where a USB mouse is chosen and the interface is 0.4 or later. On OK the speed is kept by the driver until DOS starts again; it is not written to `WIN.INI`, since no helper reads it there when Windows 1 or 2 starts (`RDCUWHL.EXE` is for Windows 3.x). The driver's `/SPEED:n` keeps a speed across starts.

### 3.5 Windows 1.0x needs `SETVER` on MS-DOS 5.0 and later (question 1093)

Section 2.2: on MS-DOS 6.22 Windows 1.04 starts no program at all, this one included, until `SETVER WIN100.BIN 3.40` is set and DOS started again. That is DOS's and Windows', not this program's, and no file of Windows is changed for it (D14). `docs/using/usb-tree.md` says it; whether the installer sets it up with Windows 1 is task 5.4's, the installer's setup of Windows 1 and 2.

## 4. The shared model (question 1088)

Three files hold the Tree's model, each with no Windows and no DOS call, each run by a host test:

| File | What it holds | Used by |
|---|---|---|
| `src/wintools/rdcutrls.c` (record 0024) | Which nodes are listed, each entry's label and colour, the tree's line bits, the change check, a controller's, a port's and a device's details, the descriptors, safe removal's steps and words, the report's columns, the log's tail | All three programs, unchanged |
| `src/wintools/rdcutrvw.c` | The views over the driver: the tree asked again and compared, the disks and units with their partitions, the driver's entry, a device's details with its disks and descriptors, an entry's details by its place in the list, the log, safe removal's guard and steps, the report's body. Each program gives it a port: the driver's call, where the answers land and how many bytes they may take, a real-mode interrupt, the public block, and whether the driver answers or is away | All three programs |
| `src/dostools/rdcutrui.c` (written new) | The tree's lines as characters, the full-screen layout, folding, scrolling, the details' lines wrapped to a pane, the keys and the mouse's clicks as commands, the colours | `RDCUTRFS.EXE`; `RDCUTR12.EXE` for the tree's lines |

`rdcutrvw.c` is `rdcutree.c`'s views moved out of the window, not written again: `rd_sect`, `load_disks`, `disks_of`, `fetch_tree`'s call and change check, `tree_said`, `detail_dev`, `show_disks`, `show_driver`, the details by entry, the log, `eject`'s steps after its question, and `save_report`'s body, with `RDCUTR16.EXE`'s calls of them made through the port. WINUSB's lines among them keep their place in `scripts/arrival/dos-ranges.json`, their destination made `rdcutrvw.c`, the edits that were `rdcutree.c`'s going with them. `RDCUTR16.EXE` does what it did; its host test and its build's checks are kept, and its readings of record 0024 are not taken again by this record (task 6.4-R stays).

## 5. `RDCUTRFS.EXE`: the full-screen USB Tree for DOS

### 5.1 A program of its own (question 1089)

A new program, not a `/TREE` mode of `RDCUTRDO.EXE`: the DOS tool is a line-output program held to 64 KB (record 0012, section 3) that batch files and the readings run, and an interactive screen with its keyboard loop, its layout and the shared views would take it past its budget and mix two kinds of program. `RDCUTRFS.EXE` is a 16-bit real-mode DOS program in the large model, built as `RDCUTRDO.EXE` is (`wcc -ml -bt=dos -ox -s`), with `rdcutrls.c`, `rdcutrvw.c`, `rdcutrui.c`, the DOS tool's `rdcufmt.c`, `rdcufs.c`, `rdcudesc.c` and `rdcucall.c`, held to 100 KB (102,400 bytes) by the build. Its far arrays (the node table and its copy) are what make it larger than the DOS tool. It needs no new assembly: the screen is written directly to the text buffer, and the interrupts are made by the C library's `int86`.

### 5.2 The screen and the keys (question 1090)

```
 USB Tree (RDC)                                         Auto refresh on   F1 keys
 The driver and its controllers   | (the details of the entry chosen:
 Disks and partitions             |  a controller's PCI ids, place and ports; a
 # UHCI controller 00:01.2        |  device's ids, strings, speed, class, driver,
 +- # 1: QEMU USB Keyboard        |  power, interfaces, disks, partitions and
 `- # 2: QEMU USB HARDDRIVE (D:)  |  drive letters, and its descriptors)
 Arrows move  Enter fold  Tab pane  R refresh  E remove  L log  S save  A auto  Q quit
```

- **The panes:** the title on the first row, the keys or the last message on the last, the tree on the left two fifths of the width and the details on the rest, as `RDCUTR16.EXE`'s window. 25 rows as the screen is; 50 with `/50` (the 8x8 font of a VGA, 43 rows on an EGA), set back to 25 rows at the end; any text mode of 40 to 132 columns.
- **Colour and monochrome:** white on blue, the chosen entry black on cyan, the boxes white on red; on a monochrome adapter (mode 7, or `/M`) only normal, bright and reverse. Each entry's mark is the text colour nearest `rdcutrls.c`'s colour for its kind.
- **The keys:** Up, Down, Page Up, Page Down, Home and End move in the tree, or scroll the details where they have the keyboard; Enter or Space folds or unfolds a branch, Left or minus folds, Right or plus unfolds, a folded branch marked `[+]`; Tab moves between the tree and the details; R or F5 refreshes; A turns the automatic refresh (every 2 seconds, `RDCUTR16.EXE`'s timer) on or off; E or Delete stops the USB storage device chosen, after a question; L shows the driver's log, its newest lines; S saves the report, its name asked on the last row (`RDCUTREE.TXT`); F1 shows the keys; Q or Escape ends it.
- **Safe removal:** the question "Prepare "maker product" for removal? All files on its drives must be closed." answered by Y or Enter, N or Escape; then `rdcutrvw.c`'s steps (`RDCUTRDO /E`'s guard, DOS's disk reset, the cache's commit, `RDCU_FN_USBEJECT`) and their answer in a box, as `RDCUTR16.EXE` gives them.
- **The mouse:** where an INT 33h driver answers its reset (`RDCUDOS.SYS`'s own provider included), a left click chooses an entry, a click on the entry chosen folds or unfolds it, and a click in the details gives them the keyboard. No mouse is needed.
- **Where the driver does not answer**, has another major version or is away: the message of `RDCUTR16.EXE` in the details (record 0024, section 5), and in a DOS session of 386 enhanced mode the driver's entry alone.

### 5.3 The systems (question 1090)

It makes only calls MS-DOS 3.3 has (INT 10h, 16h, 21h, 2Fh and 33h), so it starts there and on FreeDOS; the driver it shows is for MS-DOS 5.0 and later (D15), so below 5.0 it says that the driver does not answer. The guard of safe removal asks DOS for the drive it started from (INT 21h `3305h`, DOS 4.0 on) and refuses where DOS gives none, as the DOS tool does.

## 6. The names (question 1091)

`RDCUTR12.EXE` (the USB Tree, Windows 1.0x and 2.x, after `RDCUTR16.EXE`) and `RDCUTRFS.EXE` (the USB Tree, full screen); sources `rdcutr12.c`, `rdcutrvw.c` and `.h` in `src/wintools`, `rdcutrfs.c`, `rdcutrui.c` and `.h` in `src/dostools`; `scripts/neoldwin.py`. Each begins `rdcu` and is 8.3; none is among the names of rdc-usb-windows' `docs/names-to-avoid.md` (no name found on any medium it read begins with `rdcu`), and none is a name of rdc-usb-windows' (its Tree for Windows 98 and NT is `RDCUTR32.EXE`). The title stays `USB Tree (RDC)`, the report `RDCUTREE.TXT`. The description linked into `RDCUTR12.EXE`: `RDCUTR12 USB Tree for Windows 1.0x and 2.x (RDC)`, a draft.

## 7. How it is tested (question 1092)

The Windows 1 and 2 front end translates window messages into calls of the shared model. The model queries the opening mouse speed and applies, accepts or restores the speed through the driver port. The model also decides when to start or stop the two-second timer and whether a tick during normal use calls for a redraw. Windows supplies the timer calls and draws the list and details when the tree's answer changes. A tick during the safe-removal question leaves the list and selection alone.

**Host tests,** built for the build host and run by both builds, a failure stopping the build:

- `tests/wintools/tvtest.c`: `rdcutrvw.c` against a model of the driver (its answers, refusals, busy answers, short and over-long lengths): the tree's change check, each view's text and refusal, the disks with a partition table, safe removal's guard and steps in order, the log, the report's body, the mouse speed (interface 0.4 gate, query, immediate changes, Cancel and session-only OK), and automatic refresh (timer start, off and on, the safe-removal question and the redraw decision).
- `tests/dostool/tuitest.c`: `rdcutrui.c`: the layout of 80x25, 80x50, 40x25 and too small; the tree's prefixes; folding (a folded hub hides its branch and not its siblings; nested folds; the list of folded entries full); scrolling at both ends; wrapping (CR LF, a lone LF, a word broken at a space and a word too long, a TAB to its column and past it, a wrapped line after a TAB, an empty text); every key and a question's keys; the mouse's regions; the attributes in colour and monochrome.
- `scripts/neoldwin.py --self-test`, and the build's check of the rewritten `RDCUTR12.EXE` (`--show`: expected version 0201h, shift 4, no moveable segment).
- `tests/wintools/treetest.c`: the shared list and its text.

`tests/wintools/treealter.py` is run separately from both builds. It builds altered copies of `rdcutrls.c` with `treetest.c`, and of `rdcutrvw.c` with `tvtest.c` when invoked with `--views`. Pass `wcl386 -q -bt=nt -l=nt -wx` after the script's `--` separator. Use the include directories and source list from the corresponding host test, substituting `{src}` for the source being altered and setting `-fe={exe}`. Omit `-we` so warnings stay nonfatal and all 26 list copies and 10 view copies can compile and fail a test assertion. The Tree range-map comparison is also separate from both builds. The WINUSB 1.2 map is retained as provenance (record 0041). The separate command for comparing the descriptor decoder map is `scripts/arrival/dosranges.py check --map scripts/arrival/tree-ranges.json`.

**The build** builds `RDCUTR12.EXE` into `out/win` and `RDCUTRFS.EXE` into `out/dos`, each held to its budget; `RDCUTR12.EXE`'s imports to its list.

**Guest readings** (QEMU; tasks 4.9-R and 5.5-R), with screendumps kept outside the repository and their SHA-256 in the test record:

- **Windows 1.04 and 2.03** on MS-DOS 6.22 with `RDCUDOS.SYS` on UHCI (`SETVER WIN100.BIN 3.40` for 1.04): a USB keyboard at boot, a USB stick plugged in at the prompt; `RDCUTR12.EXE` started by `WIN.INI`'s `run=`; the tree with the stick, the stick's details with its drive letter, the report saved, the stick stopped by Safe removal and its answer, the report saved again; each step's screendump. On xHCI and EHCI as the guests allow (issue 0004).
- **`RDCUTRFS.EXE`** on MS-DOS 6.22 and FreeDOS 1.4, on UHCI, EHCI and xHCI, every key typed on the PS/2 keyboard: the tree, a branch folded and unfolded, the stick's details, the log, `/50`, `/M`, a report saved and read on the host, the stick stopped after the question and taken out, Q; screendumps of each.

## 8. Limits

- Windows 1.04 and 2.03 were read in QEMU only; other releases of Windows 1 and 2 not at all.
- `RDCUTR12.EXE` shows no coloured mark per kind, and its details pane holds 12,000 bytes, past which the text ends with the decoders' cut mark.
- Neither program knows whether a program has a file open on a drive it stops (record 0012, section 13).
- `RDCUTRFS.EXE` takes the mouse's position as an 8x8 cell, as INT 33h gives it in text mode.

## 9. Questions

The roadmap's questions 1086 to 1094, each decided under the maintainers' standing instruction, an independent review checking: 1086 one program for Windows 1.0x and 2.x, marked 0201h; 1087 the toolchain, `neoldwin.py`, the two start-up functions and the import list; 1088 the shared model, `rdcutrvw.c` moved out of `rdcutree.c`; 1089 a program of its own for DOS; 1090 its screen, keys, mouse and systems; 1091 the names; 1092 how both are tested; 1093 `SETVER` for Windows 1.0x said in the user's document, its setup left to task 5.4; 1094 the mouse speed on Windows 1 and 2 not saved.

## How its counts were taken

NE fields and export tables read by short Python scripts over the guests' files and the Setup disks' modules (offsets as Microsoft's NE format gives them); the probe's readings as section 2.2 says, its results and screendumps kept outside the repository; sizes by the linker's output.
