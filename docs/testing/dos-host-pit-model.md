# The PIT clock's counter-model test, written whole

What was run for design record 0002, section 4.20 (roadmap task 12.5, question 161), and what was read. Build-host readings, each made once; no guest and no machine was read. Six readings: the first on the first form of the model; the second after the model was brought to the 8254's data sheet (record 0002, section 4.20, "The model"); the third after a count of 0 was told by OUT and what was read before it, and the model's control word cleared a count not yet loaded; the fourth after a 0 left unplaced at a call's first reading stopped counting an edge of its own; the fifth after such a 0 following a reading with OUT low counted the edge OUT's rise shows; the sixth with a limit case of IRQ0 held off across calls added, `rdcupit.c` unchanged; below.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-pit`, commit `9a550e9`: `tests/dos-host/pitmodel.c` with section 1's remaining cases, and `src/dos/rdcupit.c` with an odd divisor in mode 3 taken as the even value below it |
| rdc-usb-core | `18a307584e86feb108110165d55b63cde943c61d` (`src/dos/core.commit`), a clone at that commit |
| rdc-usb-class-drivers | `2e9fe9e9e467d26e0479902a6f7d4734255b6e27` (`src/dos/class.commit`), a clone at that commit |
| Build | `scripts\build.ps1 -Target src` on Windows 11, the pinned Open Watcom 2 (`binnt64`) and NASM 3.02: passed, no warning in `out\dos\build.log` |
| Outputs | `RDCUDOS.SYS` 29,440 bytes, SHA-256 `05ae16959e024b6111498f8281ec185c567a8d9faa3b0ab299f296920c7be9f1`; `RDCUCORE.BIN` 149,412 bytes, `e35d461331a1a0b2763eddb18e2f93e8ef88100098372415dc934c38ba4be56c`; the test build's 149,464 bytes, `29176a40fdfb36eff9885c0707a85f46730237f13f0d5c24d0480550e2ec0f46`; the contract's version `00000003` at `+44` in both images |

## The checks

| Check | Read |
|---|---|
| `pitmodel` | 411,785 checks, 0 failures; 199,415 readings, 16,894 of them exact; 3,210,877 port accesses. Before this change: 14,300 checks, 0 failures |
| `irqmodel`, `keymodel`, `ar32`, `ar16` | 167, 146, 102,236 and 9,136 checks, 0 failures each |
| The import check | Its self-tests 0 cases not as expected; `out\win` 2 binaries, 0 failures |
| `python scripts/arrival/dosranges.py check` | 0 failures |

## The model with `rdcupit.c` changed by hand

Each change was made to a copy of `rdcupit.c` at `9a550e9`, built with the model alone and run, to see that the model sees it:

| Change | Failures | Where |
|---|---|---|
| An odd largest count in mode 3 rounded up, the line before this change | 1,515 | The odd mode 3 cases (11,931 and 32,767), every loading |
| The edge the PIC holds not counted at a call's end where the phase counted none | 2,332 | A reading missing inside a call, each mode |
| The slack above the divisor 64 counts instead of 16 | 359 | The divisor 11,932 written 11,972, each mode |
| An owed edge kept past a call's end while the PIC holds one | 5,042 | The 5 s call and a reading missing inside a call, each mode |

## The second reading: the model on the 8254's data sheet

The model's odd mode 3 counts and its writes while running were checked against the 8254's data sheet (order number 231164-005, `docs/references/README.md`) and brought to it: in mode 3 with an odd divisor the high half reads N - 1, ... 2 and then 0 for one clock (Figure 18), where the first form read N, N - 1, ...; a count written alone is loaded at the next reload, of a half period in mode 3; a control word resets the counter at once, OUT high and a null count. `src/dos/rdcupit.c` was changed for the 0 (the measurement leaves it out of the largest count; `position` takes it as the count 0 in mode 3 below 65,536). Cases added: a count of 0 read inside calls (mode 3 at 11,931 and 32,767, 400 calls each), and the divisor reprogrammed by a control word and a count, with and without a call reading the null count between them.

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-pit`, commit `f13ec68` |
| Build | `scripts\build.ps1 -Target src` with the same pins, kits and clones: passed, no warning in `out\dos\build.log` |
| Outputs | `RDCUDOS.SYS` 29,440 bytes, SHA-256 `05ae16959e024b6111498f8281ec185c567a8d9faa3b0ab299f296920c7be9f1` (unchanged); `RDCUCORE.BIN` 149,476 bytes, `b4b826ca70efd786c02aba08ae7d27e30a2ab63e0e447061d0fa93c22145bb14`; the test build's 149,512 bytes, `26a792e37627bfa23dc44f3c71bd087f09b5c8c3bfdb939eb6c75ee255e9a222` |
| `pitmodel` | 424,853 checks, 0 failures; 204,012 readings, 15,255 of them exact; 3,710,923 port accesses |
| `irqmodel`, `keymodel`, `ar32`, `ar16` | 167, 146, 102,236 and 9,136 checks, 0 failures each |
| The import check; `dosranges.py check` | 2 binaries, 0 failures; 0 failures |
| `rdcupit.c` as at `1ce7c75`, built with the new model alone | 6,630 failures, all in the odd mode 3 cases: six of the 16 loadings took the divisor as 65,536 after reading the 0 while measuring, and T was ahead of the time and outside the part (1,200 of each in each of the two cases of counts of 0 inside calls; 760 and 152 in the odd loadings) |

## The third reading: a count of 0 told by OUT and history

`src/dos/rdcupit.c` places a count of 0 in mode 3 by OUT, the PIC's request bit and the reading before it (`zero_place`, record 0002, section 4.20, rule 3), not by the divisor taken; the model's control word clears a count written and not yet loaded. Cases added: counts of 0 forced inside calls at 65,533, 65,535 and 65,281 (four loadings each: 65,533 and 65,535 taken as 65,536 at all four, 65,281 at one); 65,536 written 11,931 and 11,931 written 65,536, by a count alone and by a control word, with calls begun just before a 0 and calls of close readings over two periods; a count, a control word and another count, each mode.

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-pit`, commit `2a158b3` |
| Build | `scripts\build.ps1 -Target src` with the same pins, kits and clones: passed, no warning in `out\dos\build.log` |
| Outputs | `RDCUDOS.SYS` 29,440 bytes, `05ae16959e024b6111498f8281ec185c567a8d9faa3b0ab299f296920c7be9f1` (unchanged); `RDCUCORE.BIN` 149,684 bytes, `7bea5b32f3b2e635a497069320651703158bebce4b398dd69751fa659f98a5da`; the test build's 149,736 bytes, `4ed091c9cf59ef7e93e5d80003dd1bd3a7ee1117a58b42ddb25a9cc682767b8b` |
| `pitmodel` | 869,693 checks, 0 failures; 422,540 readings, 16,645 of them exact; 5,682,979 port accesses |
| `irqmodel`, `keymodel`, `ar32`, `ar16` | 167, 146, 102,236 and 9,136 checks, 0 failures each |
| The import check; `dosranges.py check` | 2 binaries, 0 failures; 0 failures |
| `rdcupit.c` as at `da0207e`, built with the new model | 147,260 failures: the forced counts of 0 at 65,533 (342 over three loadings), 65,535 (742 over four) and 65,281's loading taken as 65,536 (232); 65,536 written 11,931, 59,467 by a count alone and 86,477 by a control word; 11,931 written 65,536 none |
| The model with its control word not clearing the count | 24 failures, 12 in each case of a count, a control word and another count |

## The fourth reading: an unplaced 0 with the request bit already counted

`src/dos/rdcupit.c`'s `join` takes a count of 0 that `zero_place` leaves unplaced as showing an edge only where N and p do (record 0002, section 4.20, rule 3, the fourth change). The case added keeps interrupts off after a call whose last reading counted the pending IRQ0, so that the request bit is still set at the next call, begun just before the high half's 0 (three exits in four; the fourth turns interrupts on), at 11,931, 32,767, 65,533 and 65,535, 300 rounds each; it asks that a 0 was left unplaced at least once in each.

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-pit`, commit `70b9729` |
| Build | `scripts\build.ps1 -Target src` with the same pins, kits and clones: passed, no warning in `out\dos\build.log` |
| Outputs | `RDCUDOS.SYS` 29,440 bytes, `05ae16959e024b6111498f8281ec185c567a8d9faa3b0ab299f296920c7be9f1` (unchanged); `RDCUCORE.BIN` 149,732 bytes, `6cc23f3275e4a7da3b3c499b7c4f5f96bfb0d4fce3603095c0fba55753ad4f57`; the test build's 149,784 bytes, `5a846be18b3b65ee4e35dd149c09f110adab2b23e5a509575ac391a159e8f3ed` |
| `pitmodel` | 890,109 checks, 0 failures; 429,740 readings, 15,468 of them exact; 5,965,995 port accesses |
| `irqmodel`, `keymodel`, `ar32`, `ar16` | 167, 146, 102,236 and 9,136 checks, 0 failures each |
| The import check; `dosranges.py check` | 2 binaries, 0 failures; 0 failures |
| `rdcupit.c` as at `2a158b3`, built with the new model | 9,265 failures, all in the new case: 3,178 at 11,931, 2,894 at 32,767, 1,744 at 65,533, 1,449 at 65,535 (T a period ahead) |

## The fifth reading: an unplaced 0 after OUT low

`src/dos/rdcupit.c`'s `zero_place` places a 0 at a call's first reading with OUT high after a reading with OUT low at the period's start, the place going down counting the edge OUT's rise shows (record 0002, section 4.20, rule 3, the fifth change). The case added makes one call a period with interrupts off throughout (on every 50th), its first reading on the high half's 0, the readings inside after 0 to 39 clocks and then up to 2 ms, its last in the low half, at 11,931, 32,767 and 65,533, 400 calls each; the case of interrupts left off between calls now reads inside a call after a varying delay. No case lets T run ahead beyond its rule's stated part (rules 6, 8 and 9).

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-pit`, commit `8fff4b7` |
| Build | `scripts\build.ps1 -Target src` with the same pins, kits and clones: passed, no warning in `out\dos\build.log` |
| Outputs | `RDCUDOS.SYS` 29,440 bytes, `05ae16959e024b6111498f8281ec185c567a8d9faa3b0ab299f296920c7be9f1` (unchanged); `RDCUCORE.BIN` 149,732 bytes, `9f3652ff16f801ed1e8b372487a867f2c56d4aa99f5ba0f8b418ecf355eaa8c0`; the test build's 149,784 bytes, `1dcf35839e48fc1ce0445822c35b9311c3cd2ca3e159cbae01cf01e9f73ec89f` |
| `pitmodel` | 899,718 checks, 0 failures; 433,340 readings, 15,160 of them exact; 6,141,053 port accesses |
| `irqmodel`, `keymodel`, `ar32`, `ar16` | 167, 146, 102,236 and 9,136 checks, 0 failures each |
| The import check; `dosranges.py check` | 2 binaries, 0 failures; 0 failures |
| `rdcupit.c` as at `70b9729`, built with the new model | 1,746 failures, all in the new case: 579 at 11,931, 582 at 32,767, 585 at 65,533 (T a period behind at each call, never ahead) |

## The sixth reading: IRQ0 held off across calls (a limit)

A case added to the model, `rdcupit.c` unchanged (record 0002, section 4.20, rule 7): mode 3 at 65,536, IRQ0 held off across calls with the request bit set and counted, each call's first reading at a reload's 0 with OUT high where it lands, no reading inside, its last a quarter period in; six rounds of 40 calls, in three of them the port accesses timed at two clocks each so that every first reading is on the reload's 0; after each round IRQ0 delivered and eight calls checked. Read: T stopped advancing where the first readings were on the 0 (125 periods lost of 240 edges held off; 129 counts of 0 at first readings, all left to N and p); after each delivery T had lost whole periods, no more than the edges held off, gained none, and counted exactly from there: recovery held, 0 failures.

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-pit`, commit `d7aa896` |
| Build | `scripts\build.ps1 -Target src` with the same pins, kits and clones: passed, no warning in `out\dos\build.log`; the images the fifth reading's, by SHA-256 |
| `pitmodel` | 900,819 checks, 0 failures; 433,544 readings, 16,125 of them exact; 6,199,411 port accesses |
| `irqmodel`, `keymodel`, `ar32`, `ar16` | 167, 146, 102,236 and 9,136 checks, 0 failures each |
| The import check; `dosranges.py check` | 2 binaries, 0 failures; 0 failures |

## What was not read

The uses of the clock while it is invalid, its re-sync and its cross-checks (record 0002, section 4.20, which `rdcupit.c` does not carry out; the real-time clock's cross-check is left to a change of its own); the counter path's own model test; any guest or machine with the changed `rdcupit.c` (the changes touch only a count read as 0 in mode 3 and a divisor in mode 3 that is odd, which no guest read so far ran: QEMU's channel 0 was read in mode 2, `dos-host-third-milestone.md`).
