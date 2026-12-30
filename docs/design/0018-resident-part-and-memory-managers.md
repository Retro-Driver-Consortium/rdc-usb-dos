# 0018: A smaller resident part, and the DOS driver as a module of a memory manager

**Status: proposed.** A study. Questions 490 to 493 are decided under the maintainers' standing instruction (quoted at question 390), each by its recommended option (493 as reworded), an independent review agreeing; not a pick of the maintainers. P1 to P4 followed (record 0002, section 4.39; `docs/testing/dos-host-edges.md`); P5 to P7 not.

**Roadmap tasks:** 1.1, 1.4, 3.5; D8, D9, D34, D47.

The numbers of the sections, faults (F1, B1, B3) and proposals (P1 to P7) are cited by other documents and stay. "Here" is this repository at `2e83976`. The code of this record's proposals is written here; none is taken from another project.

## 3. The points studied

### 3.1 The driver's core as a module of the Jemm memory manager

A module of Jemm (`Tools/JLOAD/JLOAD.txt` of Jemm at `89cd461f539120cbb4c37f677987e64823930cc7`) runs in ring 0 in Jemm's own address space. It would need no mode switch, A20 code, VCPI code, descriptor tables or private stacks in the 16-bit driver, and could keep a few KB of conventional memory.

**What this driver keeps,** by NASM's listing of `rdcudos.asm` (the file it makes is the one of `docs/testing/dos-host-pins-96f64d3.md`, 30,944 bytes on disk): **16,102 bytes** resident (`resident_end` at `3EE6h`). Of these the control block is 2,260, the two request and poll stacks with the VCPI return frame 2,112, the GDT, IDT and TSS 432, and the INT 13h service with its tables 1,046; the rest is the hooks, the switch, the programming interface, the mouse provider and packets, Windows' hand-over, APM and the RTC. WINUSB 1.2's was 12,474 (record 0002, section 2).

**What would be gained:**

| Point | Here | Gain |
|---|---|---|
| Conventional memory | Loaded high by `DEVICEHIGH=` (record 0002, section 7.2): none, about 16 KB of an upper memory block | About 13 KB of upper memory; of conventional memory where the driver must be loaded low (D47: FreeDOS, JEMM386, a USB disk at boot) or where no block is large enough |
| The time of the mode switch | Each call switches twice (record 0004, section 3.1) | Little, in a count of instructions read for P3 in QEMU with `-icount` (`docs/testing/dos-host-edges.md`): one INT 28h answered by a poll took 14,040 ticks at least by the raw switch and 15,080 by VCPI under EMM386 on MS-DOS 6.22, 13,744 and 14,272 on FreeDOS 1.4, against 40 to 712 without the driver. On a machine the switch was not read |
| Timer interrupts | D34: work parks and returns, interrupts are on between the calls. No call as long as one tick, DOS's clock within 0.02 s over 20 minutes of copies (record 0002, section 4.26; emulator readings) | Nothing |
| Polls while DOS is inside a function | Refused by `dos_safe` | Keys, pointer motion and plugs served during another driver's long disk call; how much is seen is not read |

**Would it fit?** In principle, as a second host of the same body (D8). It needs an image that can be placed anywhere, a relocatable PE, other mapping services and a second 16-bit front end, all beside the present ones; HIMEM alone, EMM386, QEMM and the others stay as they are. Jemm and its loader must be of the same version. *Cost:* large: a second build and every storage, keyboard and mouse row of the test plan read again. *Risk:* a fault in the module is a fault in the memory manager's ring 0.

**What gives the same without Jemm.**

1. `DEVICEHIGH=`, today.
2. The resident part made smaller. The service of INT 13h needs only the test of the drive number in real mode; decoding, checking and answering can run in the image, which sees all of the first megabyte. The same is true of part of the interface and of the hiding of empty letters. Tables and the interface's kept answer, not read by DOS, can lie in the extended memory block. Not estimated: each move is an edit of WINUSB's lines, and a call that is made often (INT 33h) must not cost a mode switch.
3. The two stacks of 1,024 bytes shrunk, once their high-water marks are read (record 0002, section 2, asks for the reading).
4. Under a VCPI server, polls while DOS is inside a function. WINUSB's reason for `dos_safe` is A20 handling, block moves and BIOS 32-bit transitions. Under a server that emulates A20 by paging the first is not touched; the third is. A build for tests that admits such polls under a server would show what is gained and what nests.

### 3.2 The room, measured for release 0.1.1.0

Byte counts from NASM's symbol map of `rdcudos.asm` at commit `3157f197`. The resident part is 36,314 bytes with everything kept. Its last 7,008 are the serial part (4,914) and then `/IRQ`'s (2,094): without `/IRQ` the resident part ends before the second, without the serial part and without `/IRQ` before both, and with `/IRQ` both stay, the serial bytes before it included, but for a load with `/WIN`, which keeps neither. The shell's segment holds the resident part and INIT, so a byte that leaves the segment frees one below the floor past INIT's end (record 0002, section 4.50); a byte moved from the resident part to INIT frees conventional memory and no segment room. No gain below is read; each is an estimate. Nothing of this is built.

**The resident part (P5), in the order to take where room is wanted:**

| Step | Bytes there today | Gain | Risk |
|---|---:|---|---|
| The report of a stop at a suspend (`st_mask_text`) fetched from the image one character at a time, as the notice after Windows is | 896 | about 850 | Low: a rare path, where a mode switch for each character costs nothing that matters |
| The two stacks of 1,024 bytes shrunk once their high-water marks are read (the image already writes them to the log) | 2,048 | about 1,024 | A stack overflow where a path was not read |
| The INT 13h service's logic in the image (question 491) | 1,899 (`rdcui13.inc`, of which the service's routine 733) | at most about 1,500 | Lines of WINUSB; a call DOS makes often, the change line's among them, has to stay in real mode |
| The lines written to port `E9h` moved out | 3,030 | about 2,700 | What a debugger reads changes, and some are written where the image cannot be entered |
| The programming interface's code (`rdcu_api` 880, `api_usb_request` 256, `api_kept_info` 159 with its padding) and its saved answer (`api_kept` 108) | about 1,400 | part of it | Not estimated |

The control block with the full BPBs (2,260 bytes) stays: DOS reads it.

**INIT's part from a second piece.** INIT's part is 27,958 bytes, 16,678 of code and data and 11,280 of buffers that hold code too. A piece loaded at INIT into another segment would need far calls and segment overrides, memory past the image that `DEVICEHIGH=` may not give, and the shell's host tests made again; a missing or wrong piece would be refused by a mark, the package ID and a sum, as the image is. Gain about 3 to 6 KB, cost large. Not taken now.

### 3.4 Interrupt lines shared with other devices

Record 0004's stage 4 admits no line a foreign PCI function shares, and its give-up masks a line it was admitted to exclusively, on purpose. Foreign shared lines are left to a later record, for which its "Ownership by the PCI status register" is the source. B3 is a rule for that record (question 493); stage 4 is unchanged.

## 4. Two faults such designs must avoid

- **B1, nesting.** A driver that takes interrupts while it waits inside a transfer can enter its core a second time: a poll then sends a medium test on the pipes the outer command is using, or uses the control transfer's one buffer again. Excluded here: a call runs with interrupts off to its end, a wait parks, work is never nested (record 0002, sections 5 and 9).
- **B3, a shared line masked.** A line given up after too many unclaimed interrupts must not be masked in the interrupt controller where another function shares it, for example a disk controller: it stays unmasked, the controller's INTx is turned off in its PCI command register, and the controller is polled.

## 5. A fault found here

**F1.** The IOCTL query (device command `19h`, INT 21h `4411h`) answered category `08h` alone, while the generic IOCTL serves `08h` and `48h` (the FAT32 parameters), so a program that asks first was told that the FAT32 calls do not exist. Solved: record 0002, section 4.39, `48h` where DOS has FAT32.

## 6. For the shared repositories

- *rdc-usb-core, the interrupt switch (its records 0049 and 0052):* B3. Giving a line up must be the controller's doing (it stops asserting), not a mask of the line by a host.
- *The storage core's medium poll:* B1. A host that polled from an interrupt would send a medium test inside another command on the same pipes. The DOS host cannot (record 0002, section 5); a host that can must hold it off.

## 8. Test ideas

1. INT 13h on a BIOS disk the driver serves, from a program: sector 0, count 0, 128 sectors, a buffer across 64 KB, the packet with buffer `FFFFFFFFh`, a packet shorter than 16, an LBA past the end, functions not served; AL and the packet's count, registers, flags and the stack checked after, on both DOSes.
2. A BIOS disk pulled out with a second stick there, and a third plugged in: INT 13h for the old number reaches no disk, the images compared sector by sector. It extends record 0015's `replugrun.py`.
3. A program that calls INT 13h and the interface on INT 2Fh from its timer and keyboard handlers while it copies to a stick (B1's case): each answered or refused by the driver, and the copy unchanged. It calls DOS for nothing there, so that a failure cannot be DOS's being entered twice by the test.
4. `4411h` for categories `08h` and `48h`, every function the generic IOCTL serves and those it does not (F1), in `blkmodel.c`.
5. With the later shared-line record: a QEMU machine whose disk controller shares the USB controller's line, a long copy on it, and the line not masked (B3).
6. `MEM /C` low and high on JEMM386 and JEMMEX, against the 16,102 bytes; a call's length under raw, EMM386, JEMM386 and JEMMEX (P3).

## 9. Proposals, ranked

| # | What | Effort | Risk | Waits for |
|---|---|---|---|---|
| P1 | F1: the IOCTL query answers category `48h` with the same list, in `src/common/rdcublk.c` (WINUSB's line, so `dos-ranges.json` as well), with `blkmodel.c` and altered copies | Small | Very low: a program is told of calls that exist | Nothing |
| P2 | Test ideas 1 to 4 | Small to medium | None to the driver | Idea 2: record 0015's merge |
| P3 | A reading of one call's cost and of `MEM /C` under raw, EMM386, JEMM386 and JEMMEX. It decides P5, P6 and question 490 | Small | None | Nothing |
| P4 | B3's rule recorded for the later shared-line record; stage 4 of record 0004 unchanged | Text | None | Question 493 |
| P5 | The resident part smaller (section 3.1, alternatives 2 and 3): the INT 13h logic into the image, then the stacks after a reading, then the interface's data; one change each, with its byte count | Medium | Medium: lines of WINUSB held by the range map, stack use | Question 491 |
| P6 | Polls under a VCPI server while DOS is inside a function, in a test build | Medium | High: DOS is not reentrant, the BIOS's 32-bit paths, servers differ | Question 492, P3 |
| P7 | A Jemm module as an optional mode | Large | High | Question 490; P3 and P5 first |

## 10. Questions

Questions 490 to 493 of the roadmap: 490 (a), no module of Jemm is built; 491 (a), a staged design, measured first; 492 (a), an experimental build only; 493 (a) as reworded, no switch that forces a shared line. P1 to P3 change no architecture and need none.
