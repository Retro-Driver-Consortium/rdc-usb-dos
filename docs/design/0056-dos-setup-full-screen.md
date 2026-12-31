# 0056: A full-screen text interface for RDCUINS.EXE

Status: Proposed

## What changes

`RDCUINS.EXE` shows full screens for its welcome, the Windows to set up, the
optional parts, the summary before the first change, the progress and the end,
where the start disk offer is asked too. What is checked, asked, written and
returned does not change. `RDCUUNI.EXE` is not changed.

## When the screens are used

Only when standard input and output are the console and none of `/Y`, `/Q`,
`/SHOW`, `/CHOICES` and the new `/PLAIN` is given. Every other run prints the
same plain text as before. An 80 column text mode is needed, or one that can
be set, and enough free memory (the next section); otherwise the run is plain.

## The memory

The screens need 104 KB free once the program is loaded (`SPARE_PARAS` in
`rdcscrd.c`), after the heap has given back what was read before. That is about
509 KB of free conventional memory in all. Before, it was 144 KB, with the heap
as it was: when the program had grown by about 100 KB, it was some 627 KB in
all, which hardly any PC has free, so nearly every run was plain and nothing
said so.

Read in QEMU on MS-DOS 6.22 with Windows 3.1, the heap's memory at each page: a
new installation and an update take 80 KB at most, the log's 16 KB included.
With a `WIN.INI` of 37 KB the heap takes more, and each text read is given back.
With one of 58 KB and 516 KB free the update ended with "Out of memory" at the
list of Windows, before any change; the plain run of the program before needed
about 10 KB more than the full screens do now.

MS-DOS 6.22 with HIMEM, SMARTDRV, MSCDEX and this driver loaded has 527,984
bytes free there. `scripts/check-setupmem.py`, in both builds, fails where the
program and the 104 KB no longer fit in that. The program is built for size
(`-os`), a segment a function (`-zm`), and the functions nobody calls are left
out by the linker (`eliminate`): 26 KB less. The start disk maker runs beside
Setup and takes 60 KB; where it does not fit, Setup says how to run it later.

## Code segments of at most 56 KB

`RDCUINS.EXE` and `RDCUUNI.EXE` are linked with `packcode=57344`, and
`scripts/check-codeseg.py` holds the two to it. The linker's own limit is 64 KB,
and a near call from the beginning of such a segment to its end then wraps past
it. A PC keeps the lower 16 bits of the address, as it should. QEMU, where it
links the blocks of code it has translated, goes to the address 64 KB lower if
that lies in the same 4 KB page as the call: read in its trace on MS-DOS 6.22 with
Windows 3.0, `call F8D9` at offset 0611h of `RDCUINS.EXE`'s second segment, at the
update from 0.1.1.0. Setup stopped there each time; with the linking of blocks
off, and on a real processor, it did not. In a segment of 56 KB the two ends of a
call that wraps are at least 8 KB apart in that wrong reckoning, never one page.

## The module

`rdcscr.c`, `rdcscr.h`, `rdcscrd.c` and `rdcscrd.h` are the files of the same
names in rdc-winhid (its design record 0043); the first three differ from them
as this record says. The installer's
`printf`, `fprintf` and `vprintf` go through them under `RDC_SCREENS`, which
the DOS build alone defines: without screens they are the C library's own.

## Questions

`win_choose`, `setup_parts`, `ask` and the start disk's drive have a screen
form that hands its answer to the same code. Esc asks whether to quit until
the first change; after it, Esc takes the answer No. While files are written
Ctrl+C and Ctrl+Break are ignored, as before. Where Setup leaves a
critical error to DOS, the screen is put away before DOS's prompt and drawn
again afterwards, so the choices of the prompt stay as they were.

## The restart question and the end

"Restart now" is the preselected choice of the restart question. Esc there, and
at a question asked while files are being written, takes the second choice:
"Restart later", or No. After the last page only the warnings and the last two
lines of the run stay on the DOS screen (`scr_replay_end`); the pages have
shown the rest. The restart question appears only once the keyboard has been
silent for 1.1 seconds, so that a held Enter does not answer it. A program that ends in the middle still leaves all it said.
`tests/installer/scrtest.c` holds these.

## Tests

Host: the module's test in rdc-winhid; the installer's host tests, which
build without `RDC_SCREENS`. Guest: owed. MS-DOS and FreeDOS, colour and
monochrome, each screen, the start disk maker's run, a redirected run and
`/CHOICES` from `SETUP.EXE`.
