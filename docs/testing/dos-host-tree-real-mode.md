# The USB Tree in Windows 3.0's real mode: its memory moved by the C library

Design record 0024, U10 and E12; roadmap task 6.4. Emulator readings in QEMU, each read once.

## What was seen

In QEMU, on MS-DOS 6.22 with `RDCUDOS.SYS`, UHCI, a USB stick and a USB keyboard, Windows 3.0 was started in real mode (`WIN /R`) with `RDCUTR16.EXE` in `WIN.INI`'s `run=`. This was run with the build of `dev` and with trace builds of it. The report was not saved, and Windows did not return to the prompt. The ends differed from run to run:

- "System Error: Terminating current application", before any key.
- The guest halted with interrupts off.
- The hourglass stayed up after Alt+S, with the CPU looping in Windows' own code.

Without `RDCUDOS.SYS` the report was saved in real mode. With the driver and without the program, Windows went on answering keys.

## How it was found

Each reading saved QEMU's registers and the first megabyte at the start and after Alt+S. A scratch script walked Windows' real-mode global arena in each dump, through each block's header (the paragraph before it: owner, size, previous, next).

- **With the driver and without the program,** the chain reached its end in both dumps (177 headers at the start, 178 after Alt+S, the end's included).
- **Without the driver,** it reached its end in both dumps (127 headers at the start, 119 after Alt+S).
- **With both,** it was broken in every dump: once at the first `set_text`, once after the first Save. In two runs, whose dumps hold the request block, the broken header was the one in front of the program's `GlobalDosAlloc` block. A third run had the same bytes at the same address. That header held bytes 2 to 17 of a tree entry: the UHCI controller's, type 1, id 4000h, `8086:7020`.
- **The loop seen at the hourglass** is the walk of that chain. It follows the stray next field, 7020h (the PID), and never reaches the chain's end.

A trace build printed the 48 bytes from the DOS buffer's segment minus 2 around every call to the driver and at each traced function. The header was whole after the allocation and before the first `RDCU_FN_USBTREE` call. It was unchanged right after that call, and changed before `fill_list`. In between, `fetch_tree` makes no call to the driver: it copies the answer into `nodes` and calls `tl_changed`, which takes the change check's copy with `malloc` and copies the nodes into it.

The dump of an earlier run was read further. That build differed only by its trace and a local heap of 12,288 bytes. These were read:

- The C library's far heap began at segment 5CDDh, and the details' text pointer was 5CDD:0018.
- The copy's pointer was 5CDD:754E, two bytes before the end of the text's segment as the library first asked for it (7550h bytes). The copy's 19,968 bytes ran past that end, so the next paragraph, the next block's header, took its first node's bytes 2 to 17.
- Windows' arena showed 5CDDh's paragraphs inside a free block.
- The DOS buffer's header was at 6432h, 5CDDh plus 755h.
- What lay just before 5CDD:0018 was another program's data: the name `CONTROL.EXE`, then what reads as an icon's mask.

The library's `__GrowSeg_` was read in the program's code. It calls `GlobalHandle` and then `GlobalReAlloc` with flags 0002h (`GMEM_MOVEABLE`, the word at DGROUP 3814h), then goes on with the segment it held before the call. So the text's segment was grown by moving it. The library and the program kept the old segment, and the copy of the nodes was written over the next block's header. That the segment moved is inferred from the arena and the pointers; the move itself was not traced.

## The change

E12: the details' text and the change check's copy come from `tl_alloc`, which `rdcutree.c` gives as `GlobalAlloc` with `GMEM_FIXED` and `GlobalLock`, not from the C library's heap. `rdcutrls.c` calls `tl_alloc`, and the host test gives it from `malloc`.

## The host test

`tests/wintools/treetest.c`, the change check's group, with two checks added: the copy taken once by `tl_alloc`, and for the whole `MAXNODES` nodes.

| Build | What | Result |
|---|---|---|
| WSL gcc | the branch | 126 checks, 0 failed |
| WSL gcc | the test with dev's `rdcutrls.c` | 126 checks, 2 failed, the two added |
| Open Watcom `wcl386`, build-host build | the branch | 126 checks, 0 failed |
| Open Watcom `wcc -ml`, 16-bit `TREETEST.EXE` | the branch | compiled and linked with `-wx -we` |

Three altered copies of `rdcutrls.c`, under WSL gcc:

| Altered copy | Result |
|---|---|
| The copy taken again at every call | 4 failed: two of the change check, and the two added |
| Half the size asked | 1 failed: the size check |
| `malloc` in place of `tl_alloc` | 2 failed: the two added |

`RDCUTR16.EXE` was built by the build's flags with `-wx -we`: 86,356 bytes. `check-imports.py` found it within its list (82 imports). `dosranges.py check`: 0 failures, `rdcutree.c`, `rdcutrls.c` and `rdcutrls.h` 0 differences each. `dosranges.py --self-test`: 0 failures.

## The readings

`tests/dos-host/treerun.py` of this branch, in QEMU, each read once (emulator readings). The scenario is design record 0024, section 8: `TREETEST.EXE` at the prompt, the stick plugged in, Windows 3.0 started by `WIN /R`, the report saved, the stick stopped by Safe removal, the report saved again, the stick taken out, and Windows left.

The files:

- `RDCUTR16.EXE` was built from this change by the build's flags: 86,356 bytes, SHA-256 `a4b29d262c06fab3a568d057c9af1c26b3416f83749cdb67a05c6f1e652e18f2`.
- `TREETEST.EXE` was built from this change: SHA-256 `08896cbb6aeb928fc9e9331b528db0673670a57de12b7285501b3508bab1ef7e`.
- `RDCUDOS.SYS` was built from `af8cef1`, SHA-256 `62fbb2261dbdfbb4cea1dc63fabbcf1ab59a9a1e99c40eb4b3c1b48ff6fe6d2f`. This change touches no file of it.

| System | Controller | Exit | Checks | `TREETEST.EXE` in the guest |
|---|---|---|---|---|
| MS-DOS 6.22, Windows 3.0 in real mode | UHCI | 0 | 30 of 30 true | 126 checks, 0 failed |
| MS-DOS 6.22, Windows 3.0 in real mode | xHCI | 0 | 30 of 30 true | 126 checks, 0 failed |
| FreeDOS 1.4, Windows 3.0 in real mode (`C:\WINDOWS` from the MS-DOS image) | UHCI | 0 | 30 of 30 true | 126 checks, 0 failed |

In each, both reports were saved and read on the host. Each held the heading, the driver's status, the controller, the stick and the keyboard in the tree, and the decoded descriptors and the log. The first also held the stick's volume label and a partition, and the second marked the stick safe to remove. The stick's file was as written before, and Windows returned to the prompt. The logs, screens and reports are in the task's scratch folder, not tracked.

## What WINUSB 1.4-pre has

`src/win/usbtree.c`, SHA-256 `83dd25e4d9099099d1d03441bb93fc03d690c435c98f01d84ab8c06fa2c92841`: the text from `malloc` (972), and the report's file opened after it (`fopen`, 711). It is built with the same library's large model (its `src/build.sh`, SHA-256 `ead035ab4819c6dba2c197e7c16d0790a0a52412b9d7969261236c0220d1711d`). Not solved. Whether the save moves its text segment in real mode is inferred from the same code, and was not run on WINUSB.

**Not read:** a machine; FreeDOS 1.4 over xHCI; Windows 3.0 and 3.1 in standard mode with this change. In protected mode a selector keeps its value when its block moves (inferred; not read here).
