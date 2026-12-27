# 0018: JAIUSB studied: WINUSB 1.2 as a module of the Jemm memory manager

**Status: proposed.** A study: nothing is taken. Questions 490 to 493 are decided under the maintainers' standing instruction (quoted at question 390), each by its recommended option (493 as reworded), an independent review agreeing; not a pick of the maintainers. P1 to P4 followed (record 0002, section 4.39; `docs/testing/dos-host-edges.md`); P5 to P7 not.

**Asked by the maintainers:** "See if we can learn anything from here https://github.com/Baron-von-Riedesel/JAIUSB".

**Roadmap tasks:** 1.1, 1.4, 3.5; D8, D9, D34, D47.

**Its number.** 0018 and questions 490 to 493 are used by no other branch or worktree of this repository.

**Read, not run.** For the study no program, script or binary of JAIUSB or of Jemm was run, and no guest was started. Every statement about them in sections 1 to 7 is of their source. Afterwards Jemm 5.87's `JEMM386.EXE` and `JEMMEX.EXE` were run in QEMU for P3 alone; JAIUSB was never run (`docs/testing/dos-host-edges.md`). Line numbers are of the file at the commit; "here" is this repository at `2e83976`.

## 1. What was read

| Source | Commit | Read |
|---|---|---|
| JAIUSB, https://github.com/Baron-von-Riedesel/JAIUSB | `d255dd748a436479d54d6ad78384c72c4f09439b`, v1.1 by its `History.txt` | Its Readme, `src/jlm`, its differences from WINUSB 1.2 in `src/core` and `src/inc`, its build files. Hashes in section 11 |
| Jemm, https://github.com/Baron-von-Riedesel/Jemm | `89cd461f539120cbb4c37f677987e64823930cc7` | `Tools/JLOAD/JLOAD.txt`, `JLM/README.TXT`, parts of `Readme.txt`, of `src/JEMM32.ASM` (`Yield`, `Simulate_*`, the interrupt entry) and of `Tools/JLOAD/VMM.ASM` (`_PageCommitPhys`) |
| WINUSB 1.2 | `931b07f` | The base compared with |
| WINUSB 1.4-pre | The snapshot of record 0013, section 8 | `blk.c`, `usb.c`, `platdos.c`, for the faults of sections 4 and 5 |

**How its own changes were found.** Its `History.txt` says v1.1 is based on WINUSB v1.2. Its tree was compared with WINUSB 1.2's, line ends and white space aside. In `src/core` seven files differ: `blk.c`, `core.h`, `corent.c`, `nvme.c`, `usb.c`, `winlib.c`, `xhci.c`; most of what they change is debug lines and code for sound and Windows switched off. Every other file of `src/core`, among them `uhci.c`, `ohci.c`, `ehci.c`, `hub.c`, `hid.c`, `msc.c`, `kbc.c` and `pci.c`, is 1.2's. `src/jlm` replaces WINUSB's `src/dos`.

## 2. The changes that are its own

| # | Change | JAIUSB's source |
|---|---|---|
| J1 | The core is a Win32 PE module with a device block, loaded into Jemm's address space by `JLOAD.EXE`; the 16-bit driver calls it through a V86 entry found by INT 2Fh `1684h` | `jlmstor.asm`, `load_core`; `jlment.asm` 49, 74 to 94 |
| J2 | No mode switch, A20 code, VCPI code, descriptor tables or private stacks in the 16-bit driver | `jlmstor.asm`, `callcore` 360 to 371 |
| J3 | The timer, IRQ 1, IRQ 12 and the controllers' lines hooked by V86 callbacks put into the interrupt vector table, and served in ring 0 | `jlment.asm` 556 to 625, 669 to 787 |
| J4 | The main waits of the core call Jemm's `Yield`, so that pending interrupts are taken | `usb.c` 420, `xhci.c` 239, `nvme.c` 65 and 94, `platjlm.c` 128 |
| J5 | INT 13h for the BIOS's disks answered in ring 0 from the caller's registers | `jlment.asm` 176 to 504; the 16-bit part is the test of the drive number, `jlmstor.asm` 1558 to 1572 |
| J6 | 16 units in place of 24, each with its full BPB in the unit itself | `winapi.h`, `WIN_MAXUNITS`, `struct winunit`; `blk.c` 151 |
| J7 | IOCTL query answers category `48h` as well | `blk.c` 1034 |
| J8 | `/NOPOLL`: the controller's interrupt used on a line other devices share | `usb.c` 211 |
| J9 | A key's release is put over the queue's last entry when the queue is full | `platjlm.c` 209 to 222 |
| J10 | A gone disk's INT 13h status `80h` in the ring 0 service (the V86 form beside it, not built, has `AAh`) | `jlment.asm` 491 |
| J11 | Left out: Windows (`WINAWARE` 0: no `1605h`, no `1606h`), the INT 33h provider, `dos_safe`, the count of BIOS disk calls, the touchpad's interrupt, the setting of the busy flag round a core call | `jlmstor.asm` 24 to 37, 363 to 365 |

## 3. The points asked

### 3.1 Running in Jemm's memory context

**How it is done.**

- *Interrupts.* Ring 0 code runs with interrupts off. A hardware interrupt comes to Jemm's handler, which sends it to the V86 vector; a V86 callback there brings it to ring 0 (J3). A controller's interrupt calls the core, then a whole poll, sends the end of interrupt and returns to the interrupted program; one the core does not claim goes to the older vector (`cbirqproc`).
- *Waiting.* `Yield` (`JEMM32.ASM` 2032) enables interrupts for one instruction where the interrupted program had them on, and does nothing otherwise. An interrupt taken there runs in V86 mode, nested, before `Yield` returns.
- *A20 and the modes.* None of it is needed: the module lives in Jemm's page directory and conventional memory is linear as it is. Registers and the pool are mapped by `_PageReserve` and `_PageCommitPhys` (`platjlm.c` 138, 616).
- *While DOS is inside a function.* No mode switch is made, and `dos_safe` is gone (J11): a poll runs whatever DOS does, a `COPY` included.
- *INT 13h* is J5; *INT 2Fh* is still a 16-bit hook that calls the core.

**What it keeps in conventional memory:** about 2.5 KB by its Readme, not measured here. By its structures about 2 KB of that is the control block with its units and the touchpad extension, so a few hundred bytes are code. The pool is 3,584 KB of XMS, as WINUSB's.

**What this driver keeps,** by NASM's listing of `rdcudos.asm` (the file it makes is the one of `docs/testing/dos-host-pins-96f64d3.md`, 30,944 bytes on disk): **16,102 bytes** resident (`resident_end` at `3EE6h`). Of these the control block is 2,260, the two request and poll stacks with the VCPI return frame 2,112, the GDT, IDT and TSS 432, and the INT 13h service with its tables 1,046; the rest is the hooks, the switch, the programming interface, the mouse provider and packets, Windows' hand-over, APM and the RTC, most of which JAIUSB has not (J11). WINUSB 1.2's was 12,474 (record 0002, section 2).

**The gain for this driver, point by point.**

| What JAIUSB states | Here | What would be gained |
|---|---|---|
| 2.5 KB of conventional memory | Loaded high by `DEVICEHIGH=` (record 0002, section 7.2): no conventional memory, about 16 KB of an upper memory block. WINUSB 1.2 loads so as well (`docs/testing/winusb-1.2-baseline.md`). Jemm provides upper memory itself | About 13 KB, of upper memory; of conventional memory where the driver must be loaded low (D47: FreeDOS, JEMM386, a USB disk at boot) or where no block is large enough |
| The time of the memory context switch | Each call switches twice (record 0004, section 3.1): a poll 18.2 times a second at idle, a storage request back to back | Little, in a count of instructions: read for P3 in QEMU with `-icount` (`docs/testing/dos-host-edges.md`), one INT 28h answered by a poll took 14,040 ticks at least by the raw switch and 15,080 by VCPI under EMM386 on MS-DOS 6.22, 13,744 by the raw switch and 14,272 by VCPI under JEMM386 and JEMMEX on FreeDOS 1.4, against 40 to 712 without the driver. Not a machine's time: on a machine the switch was not read |
| No timer interrupt lost | D34: work parks and returns, interrupts are on between the calls (`rdcu_req_run`). Read: no call as long as one tick, DOS's clock within 0.02 s over 20 minutes of copies (record 0002, section 4.26; emulator readings) | Nothing |
| (not stated) polls while DOS is inside a function | Refused by `dos_safe` (`rdcudos.asm` 1203) | Keys, pointer motion and plugs served during another driver's long disk call; how much is seen is not read |
| A ring 0 debugger | None | For development only |

**Would an optional module mode fit?**

- *Architecture (D8).* In principle: a second host of the same body, as 386 enhanced mode is to be. It needs an image that can be placed anywhere (the image is linked for its window at `80000000h`), a relocatable PE, services in place of `rdcuplat.c`'s mapping, and a second, smaller 16-bit front end, both kept beside the present ones. It replaces nothing: HIMEM alone, EMM386, QEMM, 386MAX, VCPI without Jemm, DPMI hosts and Windows above the driver stay as they are (record 0002, section 6). Jemm has no DPMI host and no virtual machines, and a program of another VCPI client runs outside its context (`JLOAD.txt`).
- *Systems.* Jemm and JLoad must be of the same version, "else JLoad will refuse to do anything" (`JLOAD.txt`). JAIUSB also needs a time stamp counter; this driver does not (D9, D35).
- *The parked work stack (D34)* would fit: it is the module's own, switched with interrupts off. The yield of J4 must not be used (B1).
- *Licence.* Stated as found in section 11. An interface file of our own would be written from the names and numbers as facts, with their source cited. Nothing of JAIUSB is taken.
- *Cost:* large. A PE build, a second set of hooks, new assembly (D43), and every storage, keyboard and mouse row of the test plan read again under Jemm. *Risk:* a fault in the module is a fault in the memory manager's ring 0; today one in the image is reported before the machine halts.

**What gives the same without Jemm.**

1. `DEVICEHIGH=`, today.
2. The resident part made smaller. J5 shows that the service of INT 13h needs only the test of the drive number in real mode; decoding, checking and answering can run in the image, which sees all of the first megabyte. The same is true of part of the interface and of the hiding of empty letters. Tables and the interface's kept answer, not read by DOS, can lie in the extended memory block. Not estimated: each move is an edit of WINUSB's lines, and a call that is made often (INT 33h) must not cost a mode switch.
3. The two stacks of 1,024 bytes shrunk, once their high-water marks are read (record 0002, section 2, asks for the reading).
4. Under a VCPI server, polls while DOS is inside a function. WINUSB's reason for `dos_safe` is A20 handling, block moves and BIOS 32-bit transitions. Under a server that emulates A20 by paging the first is not touched; the third is. A build for tests that admits such polls under a server would show what is gained and what nests.

### 3.2 Disks mounted by the BIOS

`api_biosmap` (`corent.c`) is WINUSB 1.2's, called once from the module's start (`jlment.asm` 508, `get_biosmap`): the CRC-32 of the first sector of each BIOS disk is compared with that of each disk of the core, and the disk of that number is then served through INT 13h (J5). "Adopted" and "taken" mean this; the Readme adds that hot plug does not work for such disks.

**By the source the limit is worse than stated.** The map keeps the disk's index in the core's array. `blk_unregister` (`blk.c` 708) moves the last disk into the hole, and `blk_register` puts a new disk at the end. A BIOS disk pulled out while another stick is there, or pulled out with a later plug, leaves the index naming another disk: INT 13h for the old number then reads and writes **that** disk (`WINF_RAWIO`, `corent.c`). WINUSB 1.2 has it too (read in source, not run); in WINUSB 1.4-pre the transfer names the BIOS disk (record 0013, D14).

**Here**, at `2e83976`, a BIOS disk that came back is served again by its identity (`rdcu_bios_match`, `rdcubm.c`), which a stick of the same model and serial number shares. What rules that out, the maintainers' "Never serve it again" (question 407), is record 0015's, built on branch `wt/biosreplug` (`BS_AWAY`), not in this baseline. Whether this baseline's map can name another disk is read in section 8, idea 2. The match at loading is stricter than one sector (record 0002, sections 4.5 and 4.34). Nothing is adopted. J10's `80h` agrees with question 391's result.

### 3.3 Drive letters and partitions

- *"2 by default, may increase":* WINUSB 1.2's rule (`slotreq` bit 7), in this driver since `rdcublk.c` arrived (712); decided at loading. The default of two is the maintainers' (question 393 (ii)). Letters do not grow after loading there either. The most is 16 here as there.
- *Partitions DOS cannot handle:* 1.2's placeholder units; more kinds are named here (record 0002, section 4.37).
- *Full BPBs inside the units (J6):* here they are in the control block's range as well. No gain.

### 3.4 Interrupt modes

`/POLL` is WINUSB's. `/NOPOLL` (J8) uses a line that another function shares: where a controller claims, the driver sends the end of interrupt itself; where none does, it goes to the older vector. WINUSB 1.4-pre shares lines without a switch (record 0013, D18). A level line still asserted by the neighbour interrupts again, so the claim rule holds. What fails is the line given up (B3). Record 0004's stage 4 does not reach this: it admits no line a foreign PCI function shares, and its give-up masks a line it was admitted to exclusively, on purpose. Foreign shared lines are left to a later record, for which its "Ownership by the PCI status register" is the source. B3 is a rule for that record (question 493); stage 4 is unchanged.

## 4. Faults of its own, read in its source

| # | Fault | Here |
|---|---|---|
| B1 | **Nesting.** Interrupts are taken in the waits (J4), and no flag refuses a second core call (J11). The timer's poll is refused during a `Yield` (`jlment.asm` 605); a controller's interrupt is not (`cbirqproc`, 556): `ent_irq` runs a whole poll inside another request. The poll's `msc_tick` (`msc.c` 498) sends TEST UNIT READY to a removable unit every 1.5 s on the pipes the outer command is using, and `usb_control`'s one buffer (`usb.c` 10, 441) is used again inside an outer control transfer. The interrupt that ends the waited transfer is the likely one to arrive | Excluded: a call runs with interrupts off to its end, a wait parks, work is never nested (record 0002, sections 5 and 9). JAIUSB is an instance of mechanism (B), which that section weighed and did not take. That the nesting corrupts a transfer is a hypothesis from the source; it was not run. Here, read in QEMU: INT 13h and the interface called from INT 08h and INT 09h during copies were each served or refused (`AAh`, busy), the copies unchanged (`docs/testing/dos-host-edges.md`) |
| B2 | **INT 13h with sector number 0 unbalances ring 0's stack:** the CHS path pushes the count (`jlment.asm` 231) and leaves by `is_badsec` (249, 262) without removing it; the procedure's own restore and return take the wrong words | `rdcui13.inc` restores by its frame and pushes nothing there; read in QEMU on MS-DOS 6.22 and FreeDOS 1.4: CF set, `04h`, SP and the registers kept (`docs/testing/dos-host-edges.md`) |
| B3 | **A shared line is masked.** A line given up after 2,000 unclaimed interrupts in a row (`usb.c`, `usb_irq`, `irq_give_up`) is masked in the PIC (`platjlm.c` 546). In 1.2 such a line was never shared; with `/NOPOLL` it is the neighbour's, for example a disk controller's. WINUSB 1.4-pre masks a shared line too ("also a shared line", `platdos.c` 636), after more than 1,000 in 250 ms; whether a busy disk controller reaches that was not read | Not stage 4 of record 0004, which admits no foreign shared line. A rule for the later shared-line record: a line a foreign function shares stays unmasked when it is given up; the controller's INTx is turned off in its PCI command register and it is polled |
| B4 | **A count not kept.** `i13xfer` holds the sectors done in `ECX` across a `cdecl` call (`jlment.asm` 475, 483), which need not keep it: AL and the packet's count may be wrong | Not its form |
| B5 | **Registers mapped short and cached.** The page count leaves out the offset in the first page (`platjlm.c` 144), so an unaligned range can end a page short, as ACPI tables may; a failed reserve is answered with an address (`-1` with the offset), and the failure of the pool's reserve is not seen (617); neither cache flag of `_PageCommitPhys` is given, where 1.2 sets both bits; a range is mapped anew each time | `plat_mmio` (`rdcuplat.c`) has 1.2's whole length, its reuse and its uncached pages |
| B6 | **`/NOKBC` turns the timer's poll off too** (`jlment.asm` 702: the jump passes the timer's vector) | `/NOKBC` is only the key and packet queue's |
| B7 | **The calibration waits without a bound** on port `61h` (`platjlm.c` 574), where 1.2 gives up after 500,000 reads and counts channel 0 | Kept as 1.2's (`cal_once`) |
| B8 | **A shorter key queue.** 1.2's second queue of 256 is gone and 20 entries remain; a sequence is put in by the byte, and a release overwrites the last entry (J9), which may be part of another key's | `plat_key` puts a whole sequence or none and keeps room for releases (record 0003, section 6.7) |
| B9 | **A failed start goes on:** the init call's answer is not looked at (`jlmstor.asm` 2119) and the block driver stays | `rdcu_report` and `rdcu_fail` (`rdcudos.asm`) |

## 5. Faults fixed there that WINUSB or this driver has

| # | Fault | WINUSB 1.2 | WINUSB 1.4-pre | JAIUSB | Here |
|---|---|---|---|---|---|
| F1 | The IOCTL query (device command `19h`, INT 21h `4411h`) answers category `08h` alone, while the generic IOCTL serves `08h` and `48h` (the FAT32 parameters). A program that asks first is told that the FAT32 calls do not exist | Present | Not solved (`blk.c` 1088; its `dos_ioctl`, 942, takes `48h`) | Solved, the same function list for both | Solved: record 0002, section 4.39, `48h` where DOS has FAT32 |
| F2 | A key's release dropped when the queue is full | Present | Present | Another form (B8) | Solved (record 0003) |
| F3 | INT 13h of a disk that is gone says `AAh` | Present | `80h` | `80h` | `80h` on `wt/biosreplug` (question 391) |

F1 is the one fix for this repository, made (record 0002, section 4.39). No controller core, hub, HID or storage fix is in JAIUSB, so there is nothing to carry from them.

## 6. For rdc-usb-core and rdc-usb-class-drivers

JAIUSB fixes nothing that is in either. Two rules its faults show, neither asking for a change now:

- *rdc-usb-core, the interrupt switch (its records 0049 and 0052):* B3. Giving a line up must be the controller's doing (it stops asserting), not a mask of the line by a host.
- *rdc-usb-class-drivers, the storage core's medium poll:* B1. A host that polled from an interrupt would send a medium test inside another command on the same pipes. The DOS host cannot (record 0002, section 5); a host that can must hold it off.

## 7. Not applicable, and why

- *The sound and Windows parts of the diff:* JAIUSB only leaves WINUSB's out.
- *The `Yield` in waits:* B1, and D34 decided otherwise.
- *`/NVME`, `/NOI2C`, `/NOTP`, `/NOSMB`, the touchpad and Thunderbolt switches:* WINUSB's, and not USB or not this phase (D4).
- *V86 callbacks at the interrupt vectors (J3):* a service of Jemm, with no counterpart under another memory manager.
- *16 units (J6):* here already.

## 8. Test ideas

1. INT 13h on a BIOS disk the driver serves, from a program: sector 0 (B2), count 0, 128 sectors, a buffer across 64 KB, the packet with buffer `FFFFFFFFh`, a packet shorter than 16, an LBA past the end, functions not served; AL and the packet's count (B4), registers, flags and the stack checked after, on both DOSes.
2. A BIOS disk pulled out with a second stick there, and a third plugged in: INT 13h for the old number reaches no disk (section 3.2), the images compared sector by sector. It extends record 0015's `replugrun.py`.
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
| P4 | B3's rule recorded for the later shared-line record; stage 4 of record 0004 unchanged, no `/NOPOLL` | Text | None | Question 493 |
| P5 | The resident part smaller (section 3.1, alternatives 2 and 3): the INT 13h logic into the image, then the stacks after a reading, then the interface's data; one change each, with its byte count | Medium | Medium: lines of WINUSB held by the range map, stack use | Question 491 |
| P6 | Polls under a VCPI server while DOS is inside a function, in a test build | Medium | High: DOS is not reentrant, the BIOS's 32-bit paths, servers differ | Question 492, P3 |
| P7 | A Jemm module as an optional mode | Large | High | Question 490; P3 and P5 first |

## 10. Questions

Decided under the maintainers' standing instruction (quoted at question 390), an independent review agreeing, not a pick of the maintainers: 490 (a), 491 (a) as a staged design, measured first, 492 (a) as an experimental build only, 493 (a) as reworded. P1 to P3 change no architecture and need none.

- **490. An optional mode as a module of Jemm (section 3.1).** (a) Not built; loading high and P5 give the memory, and P3 is read first (recommended); (b) built after the parity release, a host of the body for DOS with Jemm alone; (c) its design record alone, now.
- **491. A smaller resident part (P5).** (a) A staged design, measured first: the stacks' use and each step's bytes read, then the INT 13h logic moved into the image, one change each (recommended); (b) no change, `DEVICEHIGH=` gives it; (c) all of it in one change.
- **492. Polls while DOS is inside a function, under a VCPI server (P6).** (a) An experimental build only, its reading of the gain and of what nests, then a decision (recommended); (b) not taken; (c) a switch, off by default.
- **493. A switch that forces a shared line, `/NOPOLL` (P4; question 392).** (a) None, and record 0004's stage 4 unchanged: it admits no foreign shared line; the later shared-line record takes the rule that such a line stays unmasked when the driver gives it up (recommended); (b) the switch, with that rule; (c) shared lines without a switch, as WINUSB 1.4-pre.

## 11. Provenance

JAIUSB carries no licence file; its `Readme.txt`, section 7, reads "It's GPL v3, same as WinUSB.". Its changes to WINUSB are another author's, and the maintainers' statement on WINUSB is not read to cover them. Jemm's `Readme.txt`, section 9, reads "JEMM386/JEMMEX: partly Artistic License (see ARTISTIC.TXT for details)" and lists its tools as "Public Domain". Stated as found, with no conclusion. **Nothing of either is taken: no code or substantive text, apart from attributed quotations.**

| File of JAIUSB at `d255dd7` | SHA-256 |
|---|---|
| `Readme.txt` | `3bf0770e786d64465587654ccaa423fa066bb2f40b047de4ad4bc4249434092f` |
| `History.txt` | `bb832ca1fe2668e921865f096a0b884ceeeba1dbb2335afa2b7bb73cc96730e2` |
| `src/jlm/jlment.asm` | `a613df98869c34b74598e9b31d4fbec9478fc8b0ae4496bb04600597097209a5` |
| `src/jlm/jlmstor.asm` | `ef4f5a640cbe5d650dfe2cf40c9457fa50e19b6b40a63513ceba3af5620ad25e` |
| `src/jlm/platjlm.c` | `08190ba0d948adb056f9ca02cf810312d5b481ec288532226e02057aeae51864` |
| `src/core/blk.c` | `e4aa194f2bbacb69273e0ab2167e1295663765a6ae859152a3771f56eab29589` |
| `src/core/usb.c` | `3cf4f3aa42a47bf6e0078be314d1908aa98bd0ec11ae67c738c3c95b7cbc33c9` |
| `src/core/xhci.c` | `2accfd7629c36f9de02f946b6e4b61cb8fa47268ab4e20c6c71dab0b3f22610b` |
| `src/core/nvme.c` | `67295f8a0247ba499757251c361d4b5f54f1d68cd7bbf998c9f9089c4587f059` |
| `src/core/corent.c` | `f7a41d718ee3cbdbd384fdd6fb988cdb494f00902a1d5b388fd4b56049f74c70` |
| `src/core/winlib.c` | `98d6c750534d2bebb620da1d9a88e1e27ab26c5780e3efb79a13081f02c23cbc` |
| `src/inc/winapi.h` | `7240cd021bd4dd5f65455f9cbf552e81876676e6f0fe07af646c7e327830addc` |
| `inc/JLM.INC` | `c70eb6e1858f6c915952bb003747e29fa023f6b2f3bdd10607ecac09efa3b04f` |

WINUSB 1.4-pre's files are those of record 0013, section 8. Record 0015 was read on branch `wt/biosreplug`, merged since.

## 12. How it was checked

`diff -w` of each file of `src/core` and `src/inc` of both trees, the line ends made equal first. The resident size is `resident_end` in NASM's listing of `src/dos/rdcudos.asm` assembled with the contract's version. `python scripts/check-text.py` over this branch. An independent review read the record: F1 confirmed, its corrections made.
