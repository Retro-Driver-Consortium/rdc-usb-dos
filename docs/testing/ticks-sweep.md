# Task 1.10 read on dev, tasks 0.3, 0.12 and 6.2 left open

Copyright (c) 2026 Retro Driver Consortium. Contributors: ages2001 and yeokm1. Licensed under CC BY 4.0 (SPDX-License-Identifier: CC-BY-4.0); see LICENSE-docs.md.

What was read to tick roadmap task 1.10 and to leave tasks 0.3, 0.12 and 6.2 open: `dev` at `af8cef1`, on the tree of a branch made from it that changes documents only. Each clause is read in the files and records as they stand. Nothing was built and no guest was read (host-only; not visible in a guest): the tick is a document. `scripts/check-text.py`, `scripts/check-lists.py` and `scripts/check-settings.py` pass on the branch (584 files; 32 ticked tasks with every summary sentence agreeing; 22 switches and 6 settings read, each documented and written or listed).

## Task 0.3: `build-and-test.md`, not ticked

The document still said that the scripts were not yet written, that the toolchain of a part written new here and the linking of parts of different toolchains were open for the maintainers, that NASM's pin was to be confirmed, and that rdc-usb-core's build document was still to be written and rdc-usb-class-drivers had not yet stated its cores' toolchain. It was brought to the answers the roadmap records (questions 2, 10, 11, 12 and 37, each with the maintainers' words as the roadmap gives them) and to the two build scripts and the checks as they stand; both of those other repositories have a `docs/build-and-test.md`.

| Clause of task 0.3 | Where it is met |
|---|---|
| The toolchain of each part, each keeping its source project's toolchain (D5) | `docs/build-and-test.md`, "The rule" and "Toolchain of each part" |
| The toolchain of a part written new here (question 2) | "Decided by the maintainers": Open Watcom 2 and NASM (maintainers: "Open Watcom 2 + NASM (Recommended)") |
| How the build links parts of different toolchains into one body | "The rule" and "Building": the parts of one body are all compiled by Open Watcom 2 (the cores of rdc-usb-core and rdc-usb-class-drivers from their checkouts at the commits `src/dos/core.commit` and `src/dos/class.commit` name), assembled by NASM and linked by `wlink`; no object of another toolchain is linked. Read in the document; `scripts/build.ps1` was not re-read line by line here |
| Where to fetch each: filename, version, SHA-256, URL | "Where each toolchain is fetched" and `tools/README.md`; Python 3, QEMU and 7-Zip by version with no hash, as the document says |
| How to build from a fresh clone | "Setting up a build host", "Building" and "The Linux build" |
| Open Watcom 2 pinned as the installed snapshot (D32, D38), its files by name, size and SHA-256, no upstream tag | the same sections; commit `384387dcd4e58e7ad0f447fc2d89678274f1e810` as the task states; the files and hashes are in `tools/README.md` and were not recomputed here |
| NASM 3.02 held, its pin to be confirmed (question 37) | question 37 is decided in the roadmap (maintainers: "Confirm all (Recommended)"); the task line now says pinned |

Closed afterwards, for the tools' filenames and hashes: `toolchain-files.md`. As read for this record, not met, so the task stays open: it asks for each tool's filename, version, SHA-256 and URL, and Python 3, QEMU and 7-Zip are recorded by version only, with no filename or hash. Not read here: no whole build or fresh-clone build was run for this record; `docs/testing/build-checks.md` records a fresh clone for the text check only.

## Task 1.10: the driver's switches documented

Only the maintainers' wording was open (the roadmap line said its wording was a draft). The wording is accepted as drafted (maintainers). The switches:

| Clause | Where it is met |
|---|---|
| `/R:n`, `/SPEED:n`, `/NOHID`, `/NOKBC`, `/NOMSC`, `/NOUHCI`, `/NOOHCI`, `/NOEHCI`, `/NOXHCI`, and the log's `/Q`, `/V`, `/D`, `/COM1`, `/S` | one row each in `docs/using/dos-driver-switches.md`; the driver's own switches `/RTC`, `/POOL:n`, `/NORTCCHK`, `/MULTITT`, `/HC:list`, `/NOHC:list` and `/IRQ` are documented there too |
| The page matches what the driver reads | `scripts/check-settings.py` takes the switches from the driver's source (the routine's `; switch:` lines in `src/dos/rdcuinit.inc`, lines 703 to 711, and its other parser) and holds each to a row of the page; it passed on this branch |
| Names decided | question 80 |
| The switches read in a guest | `docs/testing/dos-host-switches.md` (`/SPEED:n`, `/NOHID`, `/NOKBC`, `/NOMSC`), emulator readings on MS-DOS 6.22 and FreeDOS 1.4; the other switches' readings are in the records of their own tasks and were not re-read here |

## Task 0.12: not ticked

Left open, as the earlier reading of it left it (`ticks-task-0-12.md`): the clause "builds the same output as `scripts/build.ps1`, the two kept in step" is read at older commits only, and the scripts have changed many times since. Reading it needs both builds run on `dev` and their outputs compared, which this branch does not do.

## Task 6.2: not ticked

Left open: roadmap question 366 and issue 0010 keep Windows 3.0's fourth and fifth mouse buttons as a limit (they do nothing there, because Windows 3.0's `USER` has no `keybd_event`), and the question's own option (a) says "the task left open for the maintainers". That decision was taken under the maintainers' standing instruction, not by them, and the task line states it; nothing in this branch changes that.
