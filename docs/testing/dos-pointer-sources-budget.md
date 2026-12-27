# Pointer sources: the measurements of record 0049, section 8

What the pointer-source work (design record 0049, slices 1 to 3: interface 0.11, the shell's pointer calls and route state, the image's publication, the RDCUMOUS reader) costs, against the budgets of section 8. Linked sizes are from full builds of both interface profiles at commit `37665464` of `wt/dos-ptr` (both exit 0, with the core and function-driver pins named in the build log); the instruction and stack figures below were read at `57dff956` and not repeated for the later fixes, which add at most a few compares to the AL=03h acquire and one flush call to the relay's button change, well inside the stated stretches; they are from `tests/dos-host/ifspan.py` on the real-mode emulator `tests/boot/rm386.py`. **Build-host and emulator readings; no machine and no guest was read.** The baseline is the build of the DOS release branch before the work (interface 0.10).

## Linked size

| Item | Baseline 0.10 | 0.11 (shipped) | 0.8 comparison | Budget (section 8) |
|---|---:|---:|---:|---|
| `RDCUDOS.SYS` | 56,192 | 59,936 | 56,208 | shell slices 1 to 3: at most 2,816 bytes (INIT hand-over a further 768, total at most 3,584) |
| Resident shell end (INIT buffer start) | DFE0h | EA20h | DB90h | |
| `RDCUCORE.BIN` | 1,050,880 | 1,054,304 | 1,039,856 | image code at most 4 KiB |
| with BSS and stack | 1,189,488 | 1,192,992 | 1,164,896 | |
| with the paging tables | 1180 KB | 1184 KB | 1156 KB | |
| largest pool the window leaves | 7012 KB | 7008 KB | 7036 KB | existing pool ceiling kept |

Reading: the resident shell grew by 2,624 bytes (EA20h less DFE0h) against the revised cap of 2,816 bytes for slices 1 to 3 (record 0049, section 8), 192 bytes under it; the INIT hand-over has its own further 768 bytes, so the shell total stays at or below 3,584. The image grew by 3,424 bytes against the cap of 4 KiB of code, 672 bytes under it. The page-rounded window leaves 4 KB less for the pool (the one-page step, accepted), and the default pool and `RDCU_POOL_MAX` still fit. The 0.8 profile's image is smaller than the baseline because it carries no interface 0.9 to 0.11 code; its shell is 16 bytes over the baseline (the BADFN dispatch for the three numbers). Reader mappings (RDCUMOUS.DRV, 3,767 bytes of object) are separate.

## Longest stretches with interrupts off

Executed instructions and a clock bound on a 386DX from the Intel 80386 Programmer's Reference instruction table, worst case per mnemonic (the table and its rounding rules are in the script; bus wait states, prefetch and external handlers are not in the bound). Marked call: entry to `IRET`.

| Path | Instructions | 386DX clock bound |
|---|---:|---:|
| REGISTER, expiry and relay reclaim (the longest) | 362 | 4,545 |
| REGISTER, initial claim | 309 | 3,944 |
| MAILBOX op 2, packet copy-back | 304 | 3,904 |
| MAILBOX op 4, fresh start | 287 | 3,626 |
| MAILBOX op 0, ring full with eviction | 280 | 3,576 |
| Request refused as busy | 15 | 235 |
| Resident expiry step alone | 58 | 669 |
| INT 08h retirement step | 124 | 1,547 |
| AL=03h acquire (BIOS capture stub) | 257 | 3,255 |
| Timer08, wheel timeout with absolute sample (the longest) | 185 | 1,904 |
| Timer08, snapshot window | 30 | 288 |

The longest stretch is about 4,545 clocks, 0.28 ms at 16 MHz. The full table (27 shell rows and six Timer08 rows) is printed by the script.

## Stack

| Path | Measured (beyond the entry frame) | Budget |
|---|---:|---:|
| Shell, longest path (initial claim, fresh start, expiry and reclaim) | 54 bytes | 64 |
| Timer08, nested delivery (all of it, with pre-existing code) | 60 bytes | 24 incremental |
| Timer08, increment over the pre-0049 reader at the same paths | +2 bytes at most | 24 |

## Not measured

- INIT AUX COMMIT: no implementation yet (it waits on rdc-winhid).
- The 32-bit image: no instruction-level reading exists, so its time and its 128-byte stack budget are unmeasured. The publication loop is bounded: at most four records per poll, each 16 byte-copy and up to 16 byte-compare iterations, and one aggregate-mask reconciliation.
- Actual producer interrupt stacks and the INT 74h chain's nesting.
- The linked image against the baseline per module: only the whole-file figures above were read.

Run: `python -B tests/dos-host/ifspan.py --nasm <nasm> --ndisasm <ndisasm> --work <dir> --obj <generated includes> --contract <value> --settings-count <RDCU_SET_COUNT from the core header> --timer-baseline <folder with the pre-work rdcumous.asm and rdcuapi.inc>`.

## Linked size at the merged tree with the core 0.43 pin

The interface 0.11 build of the tree that carries both the pointer sources and the Phase 7 work, at the core pin `0b0a0fef` (contract 0.43) and the function-drivers pin `29197a02`, full build exit 0.

| Item | The same tree without the pointer sources (interface 0.9) | Merged (interface 0.11) |
|---|---:|---:|
| `RDCUDOS.SYS` | 58,352 | 61,024 |
| `RDCUCORE.BIN` | 1,060,080 | 1,065,088 |
| `RDCUCORE.BIN` with BSS and stack | not recorded | 1,203,776 |
| with the paging tables | 1192 KB | 1192 KB |
| largest pool the window leaves | 7004 KB | 7000 KB |

The shell grew by 2,672 bytes between the two builds, inside the 2,816 byte cap for slices 1 to 3 and the 3,584 byte total with the INIT hand-over. The image grew by 5,008 bytes between them. That figure is not the pointer sources' own code: the two builds also differ by every other change the line of development carries (the serial and sound work among them), so the image code cap of 4 KiB is read from the pointer sources' own units, whose sources the merge did not change, and its measure above (3,424 bytes at the earlier pins) stands. The default pool and the pool ceiling fit in the window.
