# The wheel helper sends the saved pointer speed: host test and altered copies

Design record 0024, section 3.1; roadmap task 6.4; questions 803 to 806. Build-host readings of branch `wt/whl64`, each read once, with Open Watcom 2 and, for the quick iterations, GCC under WSL. Nothing here was read in a guest: the task is not ticked.

## What was run

| Run | Read |
|---|---|
| `tests/wintools/whltest.c` with `src/wintools/rdcuwspd.h`, built as `scripts/build.ps1` builds it (`wcl386 -bt=nt -wx -we`) and run on `src/wintools/rdcuwhl.c` | 99 checks, 0 failures, no warning |
| The same built by GCC (`-Wall -Wextra -std=gnu89 -pedantic`) | 99 checks, 0 failures, no warning |
| `tests/wintools/whlalter.py`, 46 altered copies of `rdcuwspd.h` and `rdcuwhl.c`, each built with `whltest.c` (Open Watcom, then GCC) and run | Each failed, each with its own check: a speed below 25 or above 400 sent; 25 and 400 refused; the ids asked from C1, to FE or from BF; an answer taken without `AL`, `BX`, `CX`, the signature or the major version; a block that cannot be read, or an interrupt that cannot be made, taken for an answer; an interface older than 0.4 sent the option, and 0.4 and 0.5 refused; the wrong option, function or value; a buffer offered or its address left; no segment, a wrong offset, no id, the check's function or the first id in the call; a call that could not be made said as sent; a busy driver not asked again, asked once less or without end, or asked with no wait; a refusal said as taken; the status read from the request; the key read under WINUSB's name, with the default 100, from another section or after the mouse driver's lookup; the call, the freeing or the DOS memory left out. One of the 46 (a block that cannot be read taken for one) ends the test in a crash on the build host, which counts as failing |
| `RDCUWHL.EXE` compiled and linked as `scripts/build.ps1` does it (`wcc -ml -zw -bt=windows -ox -s -wx`, `wlink`, the cursors drawn by `scripts/mkcur.py`) | No warning; 10,030 bytes; `scripts/check-imports.py`: 45 distinct imports, within its list (`GetWinFlags`, `GlobalDosAlloc` and `GlobalDosFree` added to it) |
| `RDCUTR16.EXE` compiled and linked as the build does it, with `rdcutree.c` changed in one comment only | No warning; 86,356 bytes, within the budget of 98,304; `scripts/check-imports.py`: 82 distinct imports, within its list |
| `python -I -B scripts/check-settings.py` | 22 switches and 7 settings read, each documented and written or listed (153 self-test cases, five of them new: the read key's row missing, its default differing, neither written nor listed; the written key's row missing from `docs/using/usb-tree.md` while `docs/using/win3-mouse.md` has the read key's row; neither document having it) |
| The same check on a copy of the tree (`--root`) with `RdcUsbMouseSpeed`'s row removed from `docs/using/usb-tree.md` only | Refused: `src/wintools/rdcutree.c writes [RdcUsbWheel] RdcUsbMouseSpeed and docs/using/usb-tree.md does not document it`; exit 1 (`win3-mouse.md`'s row for the helper's read no longer stands for it) |
| `python -B scripts/arrival/dosranges.py check` | 0 failures: `rdcuwhl.c` placed by the map with three insertions (the includes, the speed's functions after line 365, the call after line 463) in the place of the left-out lines 15, 366 to 433 and 464 |
| `python -I -B scripts/arrival/arrival.py check` | 0 differences in 73 files |
| `python -I -B scripts/check-api.py`, `scripts/check-lists.py`, `scripts/check-text.py` | 233 names, 0 differences; the summary sentences agree; 601 files, ASCII with CRLF line endings |

## What was not run

- A whole build by `scripts/build.ps1` or `scripts/build.sh`: both now build and run `whltest` and its altered copies (the calls are in the scripts), and compile `rdcuwhl.c` with `-I src/include`; the commands are those of the runs above, but the scripts themselves were not run on this branch.
- `scripts/arrival/dosranges.py --map scripts/arrival/tree-ranges.json check`, whose map needs a commit of rdc-usb-windows that the sibling checkout here does not hold; the branch changes no line that map places (`rdcutree.c`'s change is a comment, and `rdcuwhl.c` is not in it).
- A guest. The readings the task needs are in the branch's list of guest jobs: `RDCUWHL.EXE` in Windows 3.1 standard mode and Windows 3.0 real mode with `RdcUsbMouseSpeed=200` (the driver's log says "the pointer speed set to 200" once) and with no key or 500 (it says nothing). Real mode takes the call's INT 2Fh directly and `GlobalDosAlloc`'s segment, which no host test shows.
