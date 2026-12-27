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
be set, and 128 KB of free memory; otherwise the run is plain.

## The module

`rdcscr.c`, `rdcscr.h`, `rdcscrd.c` and `rdcscrd.h` are the files of the same
names in rdc-winhid (its design record 0043); `rdcscr.c` and `rdcscr.h` differ
from them as this record says below. The installer's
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
