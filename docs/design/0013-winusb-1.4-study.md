# 0013: WINUSB 1.4-pre studied for improvements to the DOS, Windows 3.x and Windows 95 drivers

**Status: proposed.** A study; of what it found, D1, D2 and D3 are built as section 3 describes them (3.1 to 3.3). The one patch it calls small is record 0014's. Questions 390 to 392 are decided under the maintainers' standing instruction, each by its recommended option, an independent review agreeing; not by the maintainers' own choice. Questions 393 (maintainers: "All of 1.4's" and "All four (Recommended)"), 394 (maintainers: "Both") and 395 (maintainers: "The preview as read") are answered.

**Roadmap tasks:** 0.10 (its DOS, Windows 3.x and Windows 95 part; with section 2B and the roadmap's reading of the snapshot's documents, ticked by question 663), and the tasks named at the entries.

**Its number.** 0013, 0014 and questions 390 to 395 are used by no other branch or worktree of this repository.

**Written from:** this repository at `55342ab`, whose line numbers it cites; WINUSB 1.4-pre, the snapshot of rdc-usb-core's `legal-provenance.md`, "Read again: WINUSB 1.4-pre", each file by its SHA-256 in section 8; WINUSB 1.2 at `931b07f`, the base of the code here; the two sibling studies, rdc-usb-core's design record 0053 (branch `wt/wu14core`; its I and W entries) and rdc-usb-windows's design record 0021 (branch `wt/wu14win`; its E entries), both as read before their merge.

**How.** Each file of WINUSB 1.4-pre's `src/core`, `src/dos`, `src/vxd`, `src/pdr`, `src/win`, `src/tools` and `src/inf` compared with WINUSB 1.2's of the same name, white space and line endings set aside; every difference read in `winstor.asm`, `platdos.c`, `wincd.asm`, `blk.c`, `corent.c`, `core.h`, `usb.c`, `msc.c`, `ohci.c`, `platvxd.c`, `vxdent.asm`, `pnp.c`, `ps2.c`, `winpdr.c`, `winsetup.c`, `winfmt.c`, `wininfo.c`, `dskbench.c`, `winwheel.c`, `usbtree.c` and `WINMOU.INF` (in `winstor.asm` not line by line in WINAUDIO's parts and the body of `int14`), and the function it changes read beside this repository's. Read at their heads only: `usbgen.c`, `wuboot.asm`, `userial.c`, `serchip.h`, `ser9x.c`, the tables of `fixvxd.py`. Compared by size at first, then read at their heads and functions for task 0.10 (section 2B): `uaudio.c`, `uavnd.h`, `uaquirk.h`, `aeng.c`, `uvc.c`, `ptp.c`, `usbwdm.c`, `winsound.c`, `wincomm.c`, `wincam.c`, `audtest.c` and the other INF files (their kinds are not begun here). WINUSB's own statements of what it saw on a guest are named as WINUSB's. Nothing was run for this record; record 0014 has its own readings.

Under amended roadmap decision D12, Setup refuses WINUSB. The DOS controller-selection rules are in record 0008, section 11.

## 1. Not begun or retired here

- **`src/vxd`, `src/win386`, `src/win95`, `src/pdr`, `src/sound`** hold no driver code. An entry about them feeds record 0010 (Windows 3.x, no code yet) or Phase 11 (Windows 95, no record yet).
- **`src/dostools`** has the tool (record 0012), not the disk benchmark or the sound test; **`src/wintools`** the wheel helper, not the USB Tree or the cameras.
- **Nothing here is retired.** rdc-usb-windows's retired folders (its `src/nt`, `src/ntwdm` and the host in `src/vxd`, its questions 491 and 493) have no counterpart in this repository.

## 2. The entries

Verdicts: **patch now**; **waiting** (a small fix, described in section 3, in a file an open branch changes or beside one); **design record**; **already here**; **not wanted**; **elsewhere**. Systems: M is MS-DOS, F FreeDOS; "both" where nothing read tells them apart.

### 2.1 The DOS driver

| # | WINUSB 1.4-pre: file, function | Here now | Value | Risk | Systems | Verdict |
|---|---|---|---|---|---|---|
| D1 | `winstor.asm`, `a20_enable` and `a20_restore`: bit 0 of port `92h` cleared in what is written back as well | `rdcudos.asm` clears it when A20 is opened (369) and writes back the byte as read at 377 and 403: where the port reads with bit 0 set, the write back sets it | A fix: a rise of that bit is the fast reset, at a poll or a call. Whether a machine reads it set was not read | Very low | Both, real mode, A20 off at the call | Built (3.1) |
| D2 | `winstor.asm`, `IRETRES`, used by `int13` and others: the caller gets the result flags and keeps its own IF, TF and DF | `int13` (`rdcudos.asm` 1094) ends with `retf 2` after a `popf` of the flags the older handler left: called with `pushf` from inside the INT, a handler that returns by `iret` leaves IF clear, and the caller's IF is lost. The other such returns here are right: the APM path calls with the caller's flags (record 0002, section 4.18), and `c2_serve` sets IF itself; `int13s` returns by `iret` | A fix: a program that does not set IF again after a disk call runs with interrupts off | Low | Both; a BIOS that returns by `retf 2` with IF set hides it | Built (3.2) |
| D3 | `winstor.asm`, `interrupt` and `is386`: the processor tested at INIT before the first 32-bit instruction, an 8086 refused too | `interrupt` runs `pushad` (199) before the test at 1385 to 1398, and that test takes an 8086, whose FLAGS bits 12 to 15 always read set, for a 386 | The message that asks for a 386 reached on an 8086 and a 286, instead of an invalid instruction | Low | Both; a processor this driver does not support (D9) | Built (3.3) |
| D4 | `winstor.asm`, `kq_drain`: no byte to the keyboard controller while IRQ 1 (a key), or IRQ 12 or the cascade (a packet), is masked at the PIC, since whoever masked it is talking to the device and would take the byte for an answer | The drain is held only while this driver's own hook has the BIOS's pointing device calls running (`kbc_hold`; record 0006, M9); the mask is not looked at | A fix of a race, with the BIOS's keyboard lights and a mouse driver's reset | Medium: a mask left on for good would hold the queue, where today the bytes go out | Both | Design record (a section of record 0003) |
| D5 | The same function: the entry taken and the tail moved with interrupts off | Section 6.7 of record 0003 | - | - | Both | Already here |
| D6 | `winstor.asm`, `a20_enable`: outside a hardware interrupt the XMS driver's local enable first, port `92h` second, so that HIMEM and a DPMI host that hooks the XMS chain (HDPMI) keep the state | Port `92h` first, XMS the fallback (`rdcudos.asm` 360 to 388) | The XMS driver's count stays true | Medium: the XMS driver entered from idle points and requests; record 0002, section 4.18, exists because it was re-entered | Both; HIMEM and HIMEMX read apart | Design record, with the DPMI readings made again |
| D7 | `winstor.asm`, `callcore`: no VCPI switch while Windows owns the machine | `rdcu_gate` (record 0002, sections 4.16 and 4.17), which also finds a VCPI server that went | - | - | Both | Already here |
| D8 | `winstor.asm`, `xms_alloc_high`: the block at the top of the largest free block (a filler of the rest), by XMS 3.0 above 64 MB; WINUSB states that Windows 3.0 in 386 enhanced mode stops at its logo when the largest free block starts above 16 MB, or with a block just above 16 MB and more than about 36 MB | The 1.2 form (`rdcudos.asm` 1820): just above 16 MB | Windows 3.0 in 386 enhanced mode over the loaded driver, with more memory | Low in code; where the block lands changes on every machine; the readings that check "above 16 MB" are made again | Both DOSes (HIMEM, HIMEMX); Windows 3.0 | Design record; first a reading of Windows 3.0 `/3` with the driver at 32 and 64 MB (tasks 6.1, 7.1) |
| D9 | `winstor.asm`, `cds_armed` (`int16`, `cds_sync`): empty slots hidden only from the first key read through the BIOS on, so that a CD redirector or network client of `AUTOEXEC.BAT` does not take a slot's letter | Hidden from the first tick; the installer gives MSCDEX its `/L:` (record 0011, question 180 (b)), and `docs/using/dos-cd-drives.md` says so | A redirector the installer did not write (SHSUCDX, a network client) | Medium: the letters show "not ready" until the first key; a batch that reads no key never arms it | Both; FreeDOS's SHSUCDX most | Design record (record 0002, section 4.9) |
| D10 | `winstor.asm`, `dpb_record`, `sd_service`: each unit's DPB recorded from the DPB chain, not only from the letter's entry; a DPB that was not recorded in time asked of SMARTDRV at a safe point (INT 2Fh `AX=4A10h` `BX=0007h`) | `cds_dpb`, from the letter's entry (record 0002, section 4.9.1) | Section 4.9.1's limit (a wrapper before the first tick), which no reading has met. WINUSB asks at a safe point, so that section's objection of a call from inside the timer does not hold for this form | Low to medium | M (SMARTDRV); on F, whether LBACACHE answers it is not read | Not wanted until the limit is met |
| D11 | The same routine: when a slot's medium goes, SMARTDRV's read cache of that drive turned off and on (`BX=0003h`), so that no block of the old medium comes back; a write-cached drive left alone | Nothing | Data of an old stick shown for a new one, where the cache does not see the change | Medium: an INT 2Fh call of another program | M | Design record, after a reading: two sticks in one letter under `SMARTDRV` |
| D12 | `blk.c`, `match_bios`, and `winstor.asm`, `bds_rebuild`: a BIOS disk plugged in again has its DPBs marked not accessed, so that DOS reads the FAT and directories again | The disk is served again by its identity (`rdcubm.c`, `rdcu_bios_match`); DOS treats it as a fixed disk and asks nothing | A stick changed on another computer while it was out: DOS goes on from its buffers and can write an old FAT over the new one | Medium: a byte of DOS's DPB (`17h` on DOS 3, `18h` later). Where the disk's contents changed, refusing it may be the safer answer | M as WINUSB describes it; F's DPB and buffers read separately | Record 0015: read, built another way; WINUSB's own mark read as solving part of it |
| D13 | `blk.c`, `match_bios`: a copy of a BIOS disk is not taken for it while the original is there | Two that match are refused as ambiguous; a later match is by identity (record 0002, section 4.5) | - | - | Both | Already here, stricter |
| D14 | `winstor.asm`, `i13xfer`: a BIOS disk that is gone answers `80h` (DOS: "not ready"), and the transfer names the BIOS disk, so that the disk that is it now serves it | `AAh` (record 0002, sections 4.5 and 5; `rdcustor.c` 356 and 368); the disk found by its place | What each DOS says of `AAh` is not read; `80h` may read better | Low | M and F turn BIOS codes into errors by tables of their own, so read apart | Read: record 0015, section 5; `80h` answered |
| D15 | `winstor.asm`, INIT: the BIOS disk's service put into `ORIG13` by INT 2Fh `AH=13h`, the vector only where DOS has none; before any file is read from DOS after the core's start | Hooked at the vector (`rdcudos.asm` 1466), before INIT returns | DOS's own disk calls reach it past a program that keeps the vector | Medium: what hooked the vector earlier is then above this service, and issue 0006's count changes with it | M; whether F answers `AH=13h` is not read | Design record, only with Windows 3.1's 32-bit disk access (X3) |
| D16 | `blk.c`, `classify`, `fsname`: fourteen more file systems named, and an unknown one, each with a letter; the GPT's reserved and BIOS boot partitions left out; no read past a volume's end | Six beside FAT, the rest without a letter (`rdcublk.c` 226 to 262); a short volume's second and sixteenth sectors read past its end | A letter for every partition; the labels | Low in code, but more letters taken and labels a user sees | Both | Question 393 (i) answered (maintainers: "All of 1.4's"): all of them, `UNKNOWN` included, with the bound of 3.4 and the GPT's two left out; roadmap task 3.9, built (record 0002, section 4.37) |
| D17 | `blk.c`: partitions up to the number of units; `DEFSLOTS` 4 | 16 and 16 units already; two units without `/R:n` (record 0002, section 4.5) | Two sticks without `/R:n` | A default | Both | The first already here; the default stays two (question 393 (ii); maintainers: "All four (Recommended)") |
| D18 | `usb.c`, `usb_irq_setup` and `usb_irq` (W4): a shared PCI line used; a line given up after more than 1,000 unclaimed interrupts within 250 ms | Record 0004: no controller's interrupt used; the faster poll from the RTC; a shared line a reason not to | A bound by time, where 1.2 counted 2,000 in a row | High; rdc-usb-core's record 0052 sets the order of the switch on | Both | Design record: record 0004's next stage reads it as a source (question 392) |
| D19 | `usb.c`, `hub_scan` (W3, I7): root ports read at most every 16 ms without a signalled change | Every pass of the worker: at most one for each of its resumptions, so 18.2 a second from the timer, 173 to 195 more with `/RTC` in a program (record 0004), and a request resumes it back to back | Few registers at the idle rates; during a request many | Low in code; with interrupts off no change is signalled | Both | Elsewhere: rdc-usb-core's I7. Its question, how many passes, is answered here for the idle rates and not for a request |
| D20 | `corent.c`, `usb_settle` again at `1606h` where a BIOS drive is on USB | At `1606h` the start is asked and not waited for (record 0002, section 4.16); a call before the disk is back is answered "not ready" | A machine started from USB reads its shell after Windows | Low to medium: a wait inside `1606h` | M (Windows 3.x on F not read in enhanced mode) | Design record (section 4.16), with the reading |
| D21 | `usbgen.c` (`WINF_USB_OPEN` and on): control, bulk and interrupt transfers for programs, up to eight receive transfers kept queued | Record 0007 has no such functions built | Programs for devices without a driver here | High: an interface to keep | Both, real mode and DPMI | Design record: record 0007's later functions |
| D22 | `userial.c`, `serchip.h`, `winstor.asm` `int14` and `ser_setup`: USB serial ports as COM ports, by INT 14h and FOSSIL | Nothing; rdc-usb-class-drivers has a serial record (its 0013) | A kind WINUSB 1.2 did not have | High | Both | Elsewhere for the core (`userial.c` and `serchip.h` name GPL-2.0-only, `serchip.h` Linux as a source); the DOS side is record 0016 (question 394 answered, "Both") |
| D23 | `wuboot.asm`, `wubootbs.asm`, `wubootin.asm`: a floppy or partition that starts a USB disk as drive `80h` without BIOS support | Nothing | Machines whose BIOS cannot | High: a second host, with no XMS driver and no DOS | Before any DOS, so both | Question 394 answered ("Both"): record 0017 |
| D24 | `winstor.asm`, `load_fw`; `uaudio.c`: firmware of USB audio devices | Phase 8 not begun | - | - | Both | Elsewhere (rdc-usb-class-drivers); the DOS loader with Phase 8 |
| D25 | `msc.c`: any refused SYNCHRONIZE CACHE but a departed device's is no write cache | rdc-usb-class-drivers' storage core (its record 0014 has read this version) | - | - | - | Elsewhere |
| D26 | `winstor.asm`, `/NORTC`, `/NOSER`, `/COM:n` | The RTC is used only with `/RTC` (record 0004) | - | - | Both | Not wanted (`/NORTC`); the others with D22 |

### 2.2 The tools and the installer

| # | WINUSB 1.4-pre: file, function | Here now | Value, risk, systems | Verdict |
|---|---|---|---|---|
| T1 | `winwheel.c`, `mark_show`: no topmost window on Windows 3.0, where `HWND_TOPMOST` "ends in an Unrecoverable Application Error" (WINUSB's comment) | `rdcuwhl.c` 213 to 216 at `55342ab`, WINUSB 1.2's lines: the wheel clicked over a window that scrolls, by default. Autoscroll had not been read; read since, Windows 3.0 stops after some rounds of it (record 0014) | A fix; low; Windows 3.0, real and standard mode | **Patch now: record 0014, section 1** |
| T2 | `winsetup.c`, `uninstall`: the files of the folder it was started from kept unless `CONFIG.SYS` loads the driver from there | `rdcusetu.c` 1362 to 1367: with no line of the driver in `CONFIG.SYS`, its own folder's files deleted, the installation source or a backup included | A fix; low; both DOSes | **Built: record 0009, section 5.1** |
| T3 | `winsetup.c`: asks before it begins and before it removes, lists what it will change, picks which Windows to clean up, `/Y` | The uninstaller asks nothing | Useful; low; both | Question 393 (iii) answered (maintainers: "All four (Recommended)"): the uninstaller asks, `/Y` for no questions; built, roadmap task 4.7, record 0009, sections 5.2 to 5.4, picking a Windows left out (question 452) |
| T4 | `winsetup.c`: only this machine's firmware files copied; `WINCOMM.DRV` | No firmware, no serial driver | - | With D22 and D24 |
| T5 | `winfmt.c`: a polled controller said to be "polled", a device with no name "USB device", values in one column | `rdcufmt.c` 135 to 138 prints `IRQ 0` for a controller with none, 276 `no IRQ` | The fact is wrong today (0 is the timer's line); very low; both | Question 393 (iv) answered (maintainers: "All four (Recommended)"): "polled" in both places; roadmap task 4.8, built |
| T6 | `dskbench.c`: writes as well, to a file or a raw disk | No benchmark yet | A raw write that destroys a disk without asking is not wanted as it stands | Design record when the benchmark is |
| T7 | `usbtree.c`: Windows 3.0's edit control made read-only by its window procedure; the buffer in DOS memory made smaller when there is little; tabs expanded in a saved report | No USB Tree yet (task 6.4) | Fixes; low; Windows 3.0 | Taken up with task 6.4 |
| T8 | `usbxfer.c`: the program of D21 | None | - | With D21 |
| T9 | `wininfo.c`, `wincd.asm`, `winpdr.c`, `WINMOU.INF`: version text alone | - | - | Nothing to take |

### 2.3 Windows 3.x in 386 enhanced mode and Windows 95

No code of either is here. Each entry is for the record named.

| # | WINUSB 1.4-pre: file, function | Records here | Value, risk, systems | Verdict |
|---|---|---|---|---|
| X1 | `usb.c`, `usb_quiesce` and `usb_forget`; `corent.c`, `core_shutdown` and `core_resume` (W5); `winstor.asm` at `1605h`: started from a USB disk, the DOS core keeps the controllers, polled, for WIN386's own file reads, and frees its state untouched when the VxD has had them | Record 0002, section 4.16, stops them at `1605h`, and the gate answers "not ready" from then on | A machine started from USB has no disk to enter enhanced mode from; high; Windows 3.x on M | Design record (record 0010, section 4). A core entry that frees a controller without touching it would be rdc-usb-core's |
| X2 | `platvxd.c`, `usb_boot_start`, `device_init`: taken over at `Sys_Critical_Init`, stopped at `Sys_Critical_Exit`, the DOS driver told (`CBF_REINIT`) to take them back at the next real-mode read | Record 0010, section 3: start at `Device_Init`, stop at `System_Exit` | X1's Windows half; high; Windows 3.x (`usb_boot_find_dos9x` is Windows 95's) | With X1 |
| X3 | `winstor.asm` `i13fd`, `platvxd.c` `fastdisk_init`: 32-bit disk access for a USB BIOS drive | Record 0010, section 9, writes it as a limit and section 11 does not carry it, as WINDISK's; in 1.4 it is WINUSB's too | Speed; high; Windows 3.1x | Design record after Phase 7's first images; record 0010's reason is out of date, to be corrected when it is next edited |
| X4 | D15's `ORIG13` | - | - | With X3 |
| X5 | `fixvxd.py`: the loader's and the arenas' limits as WINUSB measured them in QEMU (fixup tables at most `9B3Ch` bytes on Windows 3.0 and `BB3Ch` on 3.1; on 3.0 about `C0000h` of executable objects and `D2000h` of data, on 3.1 `240000h` and `80000h`); `WINUSB30.386` beside `WINUSB.386`; self-relocation | Record 0010, section 2.2, says one image | A driver Windows 3.0 refuses to load; low to read; Windows 3.0 and 3.1x | Design record: read against the built image's sizes. The figures are WINUSB's and not read here |
| X6 | `platvxd.c`, `calibrate_tsc` bounded, PIT channel 2 the fallback (E15) | Record 0010, section 6.2 | A stop at Windows' start; low; both Windows | A rule for that record: no unbounded wait on VMM's clock |
| X7 | `platvxd.c`, `plat_kbd_leds`; `ps2.c` without `ps2_kbd_leds` (E16): the PS/2 keyboard's lights are VKD's; a command behind it left its interrupt masked (WINUSB's statement) | Record 0010, section 7, carries WINUSB's lights | A dead keyboard after Windows; low | Record 0010 is to carry only the USB keyboards' part |
| X8 | `pnp.c`: a table allocated when first used (E14) | Record 0010 | Size; low | A rule for X5 |
| X9 | `usbwdm.c`, `pnpusb.c` (E13): the Windows 98 and ME bridge | No WDM binary here (D8, D20) | - | Not wanted |
| X10 | `ser9x.c`, `winucom.asm`, `wincomm.c`, `vxdent.asm`'s VCOMM services: serial ports in Windows | Nothing | - | With D22 |
| X11 | WINUSB's NT line, `SynthSigPatch` (E9) and the wheel flags (E17); the sound, ISA and FireWire switches of `platvxd.c` | - | - | Not for this repository's systems, or not USB |

### 2.4 The controller cores

W1, W2, W6 (WINUSB's EHCI interrupt claim, which is WINUSB's own defect), I1 to I13 and the EHCI queueing are rdc-usb-core's, which this repository builds unmodified. The DOS host submits no control transfer of its own above `UsbControl`'s 2,048 bytes (record 0053, I1), so I1's defect is not reached from here. **Elsewhere.**

### 2.5 The packaging

| Point | WINUSB 1.4-pre | Here | Verdict |
|---|---|---|---|
| P1 | `WIN3X\OEMSETUP.INF`: the mouse driver from Windows Setup's "Other mouse" | Branch `wt/dos-p6` builds and reads one | Elsewhere: that branch |
| P2 | Manuals as text in each folder (`MANUAL.TXT`, `WINUSB.TXT`, 105 KB each) | `docs/using/manual.txt`, carried in the package as `RDCUSB.TXT` (question 907; roadmap task 12.6) | Question 393 (v) answered (maintainers: "All four (Recommended)"): one text manual in the download; roadmap task 12.6 |
| P3 | The `bin` tree kept together, the installer taking files from the folders beside it | Record 0009: every file beside `RDCUINS.EXE` | Not wanted: one folder cannot be copied in part by folder |
| P4 | `bin\DOS`, `WIN3X`, `WIN9X` by system | No release yet (task 12.1, D17) | With task 12.1 |

## 2A. The faults and limits of the older WINUSB's lines, read in WINUSB 1.4-pre

Asked by the maintainers ("If the old winusb has issues, do also check the new winusb has solved that"). Each issue of `docs/issues`, each limit of `docs/using/dos-driver-limits.md` and of the records, and each finding of the WINUSB 1.2 readings that lies in code that came from WINUSB 1.2, with the same function in WINUSB 1.4-pre, read in the source and not run. "Unchanged" is the function's text equal to 1.2's. The hashes are section 8's. "Right" is said of WINUSB's fix.

| # | The fault or limit | WINUSB 1.4-pre: file, function | Solved? | Is its fix right? | Verdict here |
|---|---|---|---|---|---|
| O1 | Issue 0001: after function `11h` the wheel makes no cursor keys; a reset does not give it back | `winstor.asm`, `int33`: unchanged | Not solved | - | Already here (record 0003, section 6.5) |
| O2 | Issue 0002 and D47: FreeDOS with JEMM386, the driver high: the BIOS's reads into upper memory return nothing | `winstor.asm`, `read_bios_mbrs`: unchanged (the HMA tried, as here) | Not solved | - | The limit stays; record 0002, section 4.12, keeps the machine running |
| O3 | Issue 0003: Windows 2's pointer does not follow (the mailbox before the packets); Windows 1.04 draws no pointer | `platdos.c`, `ps2_flush`: unchanged. `winmouse.asm`: unchanged | Not solved | - | Windows 2's already here (record 0003, section 6.4); Windows 1.04's stays open (question 74) |
| O4 | Issues 0004 and 0005 (baseline findings 7 and 8): xHCI with a USB keyboard or mouse at boot, SeaBIOS's system management mode | Not in WINUSB's code | - | - | Closed as not the driver's |
| O5 | Issue 0006: the count of BIOS disk calls left at 1 after Windows 98 | `winstor.asm`, `int13`: the count unchanged; `usb_winback` and `1606h` do not put it back | Not solved. `int13`'s return is D2's | - | Already here (record 0002, section 4.24) |
| O6 | Issue 0007: a pool too small | The pool is this host's own code (`rdcuos.c`) | Not comparable | - | Open here as before |
| O7 | Issue 0008: a disk cache puts its header into the DPB | `winstor.asm`, `dpb_record`, `cds_sync`, `sd_service` | Solved, and the case here not served as well (a DPB wrapped before it was recorded); and the stale read cache dropped (D11) | Mostly: the question is asked at a safe point. An answer "another driver's" is kept for good, so a cache that comes and goes is decided once | Already here by section 4.9.1; D10, D11 |
| O8 | Issue 0009: an all-zero disk the BIOS numbered | `corent.c`, `api_biosmap`; `winstor.asm`, `read_bios_mbrs`: the match by the first sector's CRC alone | Not solved | It keeps the one-sector match | Already here, stricter (section 4.34) |
| O9 | Issue 0010 (branch `wt/dos-p6`): on Windows 3.0 the fourth and fifth buttons make no key, `USER` having no ordinal 289 | `winmouse.asm`: unchanged; it looks up 289 and its comment says `keybd_event` is Windows 3.0's | Not solved | - | The limit stays (question 366). Windows 3.0 as read there exports none |
| O10 | Beside issue 0010: Windows in standard mode does not start on FreeDOS 1.4, with no USB driver loaded as well | `win30fix.asm`, `win30x.inc`: unchanged, for Windows 3.0 above 16 MB; nothing of WINUSB touches DOSX on FreeDOS, and D8 changes only where a driver's block lies | Not solved; not a driver's fault | - | Elsewhere (the system's), left as read |
| O11 | Windows 3.0 in standard mode above 16 MB restarts | `win30fix.asm`: unchanged, WINUSB's own program for it (1.2 has it too) | WINUSB's answer is unchanged | Not read | Question 3 left it out; unchanged |
| O12 | The removal of a device taken out during the call answered as a failed flush (question 371, fixed on `wt/dos-syncfail`) | `msc.c`, `msc_eject` unchanged: it detaches the unit, marks the device ejected and says "is safe to remove" whether or not the flush failed, and its return decides the answer; `msc_sync` now fails only for a device that is gone | Partly: a device that is gone still answers `WINE_IO` (`usb.c`), not "no device" | No: any other sense, a medium error among them, now counts as "no write cache", so a failed flush is answered as safe; and after a failure the device is marked ejected | Already here, right (record 0012, section 6; `wt/dos-syncfail`). Not wanted; D25 is for rdc-usb-class-drivers with this warning |
| O13 | Record 0002, section 4.11: a write to a unit whose disk changed; DOS's buffers of one stick written to the next | `blk.c`, `dos_rw` and the media check: unchanged | Not solved | - | Already here (C1 to C4) |
| O14 | Record 0003, 6.7 (1): `RDTSC` on a processor without it, in the drain's timeout | `platdos.c`, `kq_drain`: unchanged; INIT refuses such a processor | Not solved, not reached by WINUSB | - | Already here |
| O15 | 6.7 (2): the shell's drain not atomic | `winstor.asm`, `kq_drain` | Solved, and the PIC's mask looked at (D4) | Yes: the entry is taken with interrupts off, and the tail moved before the bytes are sent | Already here |
| O16 | 6.7 (3) and 6.8 (3): a full queue drops a release; the mouse takes its room | `platdos.c`, `plat_key`, `ps2_flush`: unchanged | Not solved | - | Already here |
| O17 | 6.7 (4): a button's release kept for want of room | `platdos.c`, `ps2_flush`: unchanged | Not solved | - | Already here |
| O18 | 6.7 (5): the provider does not take the latched presses | `winstor.asm`, `m33_pull`: unchanged | Not solved | - | Already here |
| O19 | 6.8 (4): a refused enable of the pointing device enables | `winstor.asm`, `int15`: that test unchanged (its flags are now kept) | Not solved | - | Already here |
| O20 | Baseline finding 6, issue of the tablet: no motion by INT 33h | `platdos.c`, `plat_mouse_abs`; `m33_pull`: unchanged | Not solved | - | Already here (record 0003, section 6.1) |
| O21 | Record 0006, M6 and M8: `CBF_MBOX` cleared whoever set it; a helper that died | `winmouse.asm`: unchanged; `winwheel.c`: but `mark_show` (T1) unchanged in this | Not solved | - | Already here |
| O22 | The topmost window on Windows 3.0 (record 0014) | `winwheel.c`, `mark_show` and `WinMain` | Solved | Yes, as read in record 0014 | Patch now (T1) |
| O23 | Question 119's check that INT 2Fh is still the driver's (branch `wt/dos-tool2`) | `winstor.asm`, `chk2f`: unchanged; it takes the vector again where the installation check is not answered | Not changed | It has no look at whether a call still reaches it down the chain but the check itself | That branch, which looks |
| O24 | Baseline finding 1 (and Windows 95's 2): OHCI, a write of 4 KiB or more | `ohci.c`: a port-change flag alone | Not solved; QEMU's OHCI, an emulator limit | - | Already here as a test build's setting |
| O25 | Finding 2: FreeDOS, a stick present at boot cannot be read through its BIOS letter, with no driver as well | D15's `ORIG13`, where FreeDOS answers it (not read) | Not known | Not read | Not WINUSB's by the control; here a stick at boot is read on FreeDOS (`docs/testing/dos-host-fourth-milestone.md`) but for O2 |
| O26 | Finding 3: FreeDOS with JEMMEX, the restart hangs with sticks at boot | Nothing named for it; the VCPI guard (D7) and the INT 13h of a gone disk (D14) lie on the path | Not known | Not read | Not this driver's fault as read here; nothing to take |
| O27 | Finding 4: Windows for Workgroups 3.11 stops at its logo with sticks present at boot | `winstor.asm`, `callcore` (`.novcpi`): WINUSB's comment names this stop, a BIOS USB disk read while Windows owned the machine before its VxD | Solved by its statement | Yes for the jump through INT 67h; the read itself then fails, which X1 and X2 are for | Already here (D7) for the jump; X1 for the read |
| O28 | Finding 5: after 386 enhanced mode the sticks are gone for some seconds | `corent.c`, `core_resume`: waits (`usb_settle`) only where a BIOS drive is on USB | Partly: a stick with the driver's own letter is still gone at first | Partly | D20, for both kinds of letter |
| O29 | Finding 9: two sticks with one first sector | `blk.c`, `match_bios`: a copy not taken while the original is there; `api_biosmap` takes none of two | Partly: the one that is there first is the BIOS's, by one sector; the original gone, a copy is taken for it | Partly | Already here, stricter (D13) |
| O30 | Windows 95 baseline, finding 1: sticks present from power on, Windows does not start | `platvxd.c`, `usb_boot_find_dos9x`, `core_pnp_start_boot`; D7 | Not known: it names a start from USB with `WINUSB.SYS` loaded, the finding had none in `CONFIG.SYS` | Not read | Phase 11; a reading of 1.4 on Windows 95 with task 0.10 |
| O31 | Windows 95 baseline, finding 3: `WIN4G.VXD` missing at every start | Not a USB part (`winsetup.c`, WINDISK's package) | The file is in `bin\WIN9X` now | - | Not for this repository (D4) |
| O32 | `A20` (D1), `int13` (D2), the processor test (D3), the Windows 3.0 memory (D8): faults of 1.2's lines found by this comparison, in no issue here | Section 2.1 | Solved there | D1, D2 yes; D3 yes as to the processor, but its `interrupt` loads BX from the request before it saves the registers, so BX is not given back to DOS after any request; D8 by WINUSB's statement | D1 to D3 built here (3.1 to 3.3), BX kept; D8 waiting, and its reading |
| O33 | The limits of `dos-driver-limits.md` for a controller above 4 GB, an EHCI and its companions, a DOS mouse driver loaded first, `/RTC` and the clock chip, a timer made faster, APM, Windows without a USB driver, four disks | Each function unchanged in 1.4 where WINUSB has one (`pci.c`, `hid.c`, `int15`, `int70u` but `/NORTC`); it moves a controller below 4 GB (`pci.c`, unchanged; D4 leaves it out); X1 is its answer for a machine started from USB | Not solved but the last | - | The limits stay; X1 |

What it comes to: of the faults of 1.2's lines recorded here, WINUSB 1.4-pre solves three (O7, O15, O22) and the WfW stop (O27) by its statement, four in part (O12, O28, O29, and O33's one line), and leaves the others as they were; the ones it leaves are fixed here, or not the driver's, or limits (O2, O3's Windows 1.04, O9, O33). Two of its changes would undo what is right here: O12 and, were the text taken whole, O8's one-sector match.

## 2B. The files compared by size, read at their heads and functions

The files the first reading compared by size only, read again for task 0.10: in each, the comment at its head and the list of its functions, and, against WINUSB 1.2's file of the same name, which functions are new, which are gone and which have lines changed (each line's leading and trailing white space and the line endings set aside). The bodies are not read line by line; what a row says a function does rests on its name and its comment, and is marked so where nothing else shows it. Lines are counted as `wc -l` counts them. The INF files are compared whole, white space and line endings set aside. "Elsewhere" is rdc-usb-class-drivers'.

| File of WINUSB 1.4-pre | Lines, 1.2 to 1.4-pre | What its head and functions show | Verdict |
|---|---|---|---|
| `src/core/uaudio.c` | 916 to 4114 | USB Audio 1.0, 2.0 and 3.0 with the BADD profiles; 176 functions, 141 of them new and three of 1.2's gone (`choose_alt`, `implicit_fb`, `to_db`): format choice, clock selection, implicit feedback, bulk streams, the vendor devices (`vnd_*`), firmware loaded (`ezusb_load`, `uaudio_fw_*`), MIDI input and MIDI 2.0 (`midi_in_*`, `ump_*`) | Elsewhere: the audio core; here with Phase 8, as the rows "USB Audio" and "USB MIDI input" of the feature table added from WINUSB 1.4-pre |
| `src/core/uavnd.h` | new, 1438 | The vendor sub-drivers of Linux's ALSA USB audio driver as plain C (caiaq, line6, usx2y, 6fire, hiface, bcd2000, ua101); its head says it follows the Linux 7.4-rc3 drivers | Elsewhere (that repository's question 210 on such sources); Phase 8 |
| `src/core/uaquirk.h` | new, 1286 | The quirk tables of the same driver, generated by `genuaq.py` from Linux 7.4-rc3 (`quirks-table.h`, `quirks.c`, `implicit.c`, `mixer_maps.c`), by its head | Elsewhere; Phase 8 |
| `src/core/aeng.c` | 1556 to 1723 | The sound engine shared with WINAUDIO; seven functions new: USB MIDI input (`aeng_usbmidi_in`), a sound card's own MIDI output (`aeng_midi_hw`), the half-duplex test (`aeng_busy`), and MIDI through the bridge to WINAUDIO's Sound Blaster emulation (`br_alloc`, `br_midi`, `brc_midi`, `brc_in_close`; `/USBMIDI`, `/USBMIDIIN`) | Elsewhere: the engine with the audio core, Phase 8; the bridge not wanted (the row "USB MIDI to and from another package's emulated MPU-401") |
| `src/core/uvc.c` | 534 to 588 | Three functions new, `cam_name`, `ci_prefix` and `probe_set`, and `uvc_probe` and `probe_commit` changed; by their names, the camera's full name and the probe's values (inferred) | Elsewhere: the video core; Phase 9, the row "Cameras: the camera's defaults and shorter forms tried, its full name shown" |
| `src/core/ptp.c` | 615 to 646 | Two functions new: `cur_buttons`, and `ptp_set_buttons`, the buttons beside or below a pad, whose only callers are in `ps2tp.c`, the PS/2 touchpads. In the path a USB touchpad takes too (`hid.c`, `hid_cb`, to `ptp_input`), `frame` and `emit` changed: the tap held for a drag 300 ms where 1.2 had 180 (`DRAG_MS`); a finger in the bottom sixth of a clickpad not counted when its button press is read as left or right; an event sent when only the buttons changed, so that a release does not wait for motion | Elsewhere: the HID core, with task 2.5, for the shared changes to the gestures and the release; the separate buttons of `ptp_set_buttons` are PS/2 touchpads' only, which are left out ("What parity means") |
| `src/core/usbwdm.c` | 665 to 769 | The bridge of Windows 98 and ME to the WDM bus driver `WINUSBW.SYS`; `pipe_release` and `pipe_wait_drop` new, ten of 1.2's functions changed | Not wanted (X9) |
| `src/win/winsound.c` | 1852 to 2055 | `WINSOUND.DRV`; MIDI input of USB MIDI devices (`midMessage` changed; `icallback`, `midiin_byte`, `midiin_done`, `midiin_service` new) | Phase 8, task 8.3, as the row "USB MIDI input" |
| `src/win/wincomm.c` | new, 902 | `WINCOMM.DRV`, the communications driver of Windows 3.0 and 3.1 for WINUSB's USB serial ports, handing every other port to a renamed copy of the driver it replaces | Read whole by design record 0016 (its section 11 has the same hash); Phase 14, our own driver (D61) |
| `src/win/wincam.c` | 1543 to 1553 | `WINCAM.EXE`; `WinMain`, `list_cams`, `paint` and `status` changed, no function new | Phase 9, task 9.2 |
| `src/tools/audtest.c` | 768 to 1009 | `AUDTEST.EXE`, WINAUDIO's tool with WINUSB's USB audio devices; new: ISA sound cards and Sound Blaster settings (`isa_*`, `blaster*`, `sbset`, `sbtype`) and a MIDI input test (`midiin`) | The MIDI input test with task 8.7; the ISA cards not for this repository (not USB) |
| `src/inf/WINUSB.INF` | 169 to 175 | Beside comments and the version in the names (1.2 to 1.3): `WINUSBP.INF` and `WINUCOM.VXD` copied | Phase 14, task 14.7 (the Windows 95 table's row "USB serial ports by VCOMM") |
| `src/inf/WINUSBP.INF` | new, 78 | Class Ports for Windows 95, 98 and ME: CDC ACM and the FTDI, PL2303, CP210x and CH340 or CH341 chips as COM ports of VCOMM through `WINUCOM.VXD`, by its head | Phase 14, task 14.7 |
| `src/inf/WINUSBV.INF` | 50 to 302 | Beside the comments and the version: 26 makers and 73 names, 48 of cameras by model and 25 of makers' integrated cameras; its head says every UVC camera is served through the generic identifier and the list only names them | Phase 11, task 11.9, on Phase 9 (the Windows 95 table's row "USB cameras on Windows 95") |
| `src/inf/WINKBD.INF`, `WINMOU.INF`, `WINUSBA.INF`, `WINUSBD.INF`, `WINUSBH.INF`, `WINUSBS.INF` | as before | The version in the names (1.2 to 1.3) and the first comment line only | Nothing to take |
| `src/inf/OEMSETUP.INF` | 12, unchanged | - | Nothing to take |

What it comes to: none of these files holds a part of the DOS driver, the Windows 1 to 3 parts or the Windows 95 driver that the feature tables do not already name; each new kind is a row there (USB Audio's added formats and vendor devices, USB MIDI input, the cameras' names, the serial ports on Windows 95, and the touchpads' changed gestures in the row of USB touchpads), and the rest is not for this repository (the Windows 98 and ME bridge, the separate buttons of PS/2 touchpads, ISA sound cards, the bridge to another package).

## 3. What is waiting, described

Written from behaviour and from the specifications; no text of WINUSB. 3.1 to 3.4 are in the resident part or the image, so each needs MS-DOS 6.22 and FreeDOS 1.4 readings in QEMU when built.

- **3.1 (D1).** `rdcudos.asm` and its range map, which `wt/dos-tool2` changes. Bit 0 cleared before each of the two writes back. Host test: none today runs `a20_restore`; `tests/arith/i86.py` could, with port `92h` modelled as reading `01h`. A guest whose port reads bit 0 clear shows no difference. **Built**, so; the host test is `tests/dos-host/shellvec.py`, which both builds run: the driver's own lines of `a20_enable` and `a20_restore` on an interpreter, port `92h` reading bit 0 as it first read it, its other bits as before in what is written back, and the same for the XMS driver's way.
- **3.2 (D2).** The same file. The end of `int13` gives the caller the older handler's result flags in the INT's own frame and returns by `iret`. The other `retf 2` returns stay. Test: a program calls INT 13h with IF set over a small driver's handler, loaded first, that returns by `iret`, and reads IF, TF and DF. Issue 0006's count (`in13`) stays as it is. **Built**, so: the six arithmetic flags (OF, SF, ZF, AF, PF, CF) are the older handler's and every other flag the caller's. A handler below that sets IF for its caller by `retf 2` no longer does so for a caller that had it clear. Host test: `shellvec.py`, over handlers that return by `iret`, by `retf 2` with IF clear and set, and by an `iret` with DF set. Guest test: `tests/dos-host/i13run.py` with `IRET13.SYS` and `I13FLAG.COM`.
- **3.3 (D3).** The same file. INIT tests FLAGS with 16-bit instructions before `pushad`, both ways (bits 12 to 15 cannot be cleared: 8086; cannot be set: 286), and answers the request with an error and no units on 16-bit code alone. Test: the routine under `i86.py`; a 286 in an emulator that has one. **Built**, in a file of its own, `src/dos/rdcu386.inc`, new assembly (D43) in the part INIT discards; the resident part gains only the compare that goes there for an INIT request, and every register, BX included, reaches the driver's `pushad` as DOS gave it. The message is printed by INT 21h directly, so that `/Q` does not hide it and the banner is not printed before it. FLAGS are put back after the test, where the test before left bits 12 to 14 set for the rest of INIT. Tests: `shellvec.py`, in place of `i86.py`, which has no memory operands: the request entry on models of an 8086, a 286, a 386 and a 386 in V86 mode, the first two stopping at any byte they have no instruction for; `tests/dos-host/cpu86run.py` in 86Box, an 8088 and a 286.
- **3.1 to 3.3 are read in** `docs/testing/dos-host-1.4-fixes.md`.
- **3.4 (D16's bound).** `rdcublk.c` and the map: `classify` is given the volume's size and reads no sector at or past it (0: unknown). Host test in `blkmodel.c`: volumes of 1, 2 and 16 sectors at the end of a disk. Built: record 0002, section 4.37.
- **3.5 (T2).** `rdcusetu.c`, after `wt/dos-p6`: where `CONFIG.SYS` names no folder, the installer's default folder if it holds the driver and is not the program's own; never the program's own. No new words. Host test: the choice of the folder as a pure function in `rdcuedit.c`; then the uninstaller run from a source folder on each DOS. Built since, with two conditions more (record 0009, section 5.1) and the words of its section 5.4.
- **Waiting on a reading, not on a branch:** D8, D11, D12, D14 and D20, each with the reading its row names.

## 4. The order

1. Fixes: D1, D2, D3 (one change of `rdcudos.asm` after `wt/dos-tool2`; built), T2.
2. D12's reading and record, then D14's.
3. D8's reading, with Windows 3.0.
4. D4, D20, D11, D9, D6, each its own section.
5. X1 and X2 inside record 0010 before its code; X5, X6 and X7 as corrections of it.

## 5. MS-DOS and FreeDOS, where they differ

- **D10, D11:** SMARTDRV is MS-DOS's; whether FreeDOS's LBACACHE answers those calls is not read.
- **D12:** the DPB's access byte and what follows from it is MS-DOS's as WINUSB has it; FreeDOS's kernel is to be read, and it has no drive data tables (INT 2Fh `0803h`), so every FAT partition is taken there (record 0002, section 4.5).
- **D14, D15:** each kernel's error table, and its answer to INT 2Fh `AH=13h`, read apart.
- **D8:** HIMEM and HIMEMX may place blocks differently; the filler method must hold on both.
- Everything else of section 2.1 is the same code path on both as far as it was read.

## 6. For other repositories

rdc-usb-core: D19 (18.2 passes a second idle at the prompt, 191 to 213 with `/RTC` in a program, not read during a request), X1's free without a touch. rdc-usb-class-drivers: D22, D24, D25.

## 7. Provenance

WINUSB 1.4-pre's `LICENSE` is the GPL version 3 text, and some of its files name GPL-2.0-only. On that copy the maintainers answered rdc-usb-windows's question 643 (maintainers: "My statement covers it"), the option being "Your GPL-2.0-or-later statement is recorded as covering this copy too, including the files naming GPL-2.0-only." It is recorded here by reference to that question. No text of WINUSB 1.4-pre is copied by this study or by record 0014; an entry's code could arrive later by this repository's arrival rules (`AGENTS.md`, "WINUSB"; record 0002, section 4.1), each by its own change and its own line in `legal-provenance.md`. No legal conclusion is stated.

## 8. Files read

| File of WINUSB 1.4-pre | SHA-256 |
|---|---|
| `LICENSE` | `3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986` |
| `src/core/blk.c` | `a0c373b5fe0856aa5940b43e5cf15625f5dae6f0e5f06f46fa98dba84c254c19` |
| `src/core/core.h` | `4c19baa9b13b1ab739d0cf34bf1f6994fa9e5701c24954584f61d35ff46030a2` |
| `src/core/corent.c` | `6d0ab0c429b50406c5ac850786128c04b52cd587d2f26f45c62c55e431af591b` |
| `src/core/msc.c` | `9c48b78d418fc5331054ffc476580d8ff703f41c56ff595791271fce3c507714` |
| `src/core/ohci.c` | `f7e1cef445c192ee90d9cf6af77da2657e698ce1fbe44da1dc6028447c6c586b` |
| `src/core/usb.c` | `5c6b6aba47a596c7fc3b078a0c3e2af3e218f26d79d6a00df552ca4378ecc879` |
| `src/core/usb.h` | `398208b6c3f0f79438d08934d14012a6b2088b90d7810e734a0af83dc18acd66` |
| `src/core/usbgen.c` (its head) | `aa8629322814494a53f0a0fbd9760461c3890ae5dddd0aec065c609917f77c9e` |
| `src/core/usbwdm.c` (head and functions, section 2B) | `2eed3f050dbd671b47fb30a96bc420a5c0ea89ea3d76510230613de78ea4d6a4` |
| `src/core/userial.c` (its head) | `84fb25209e521af43dbf9c7acc53062b77df329f33b1dbf00149b8ee7b05656b` |
| `src/core/serchip.h` (its head) | `dd2a959015072f778a1ef16c749c1beb8105336b70cc0b146d6576ead464bfcf` |
| `src/core/uaudio.c` (head and functions, section 2B) | `79c6d221237d84b8b2f648a1ea66a021fba8930ef60f23a54d70ad18a9ee8a9c` |
| `src/dos/platdos.c` | `243fdbd0613d5355ee51f157cdea98d7e497a63f331850de389f3db810a38f27` |
| `src/dos/wincd.asm` | `c724f33dbea2fec952413f5be3c5ad447acadc885e36282e5aa50834b407be3a` |
| `src/dos/winstor.asm` (its differences) | `277f5414891a80828c2f5430ae0524eff49812cc96e7d9c799bc9e37f302cf9b` |
| `src/dos/wuboot.asm` (its head) | `1607262f6a4dd2c62afa17e43e7aab3c7ec2c0e06186f96459724875ab2ac6b3` |
| `src/dos/wubootbs.asm` (named only) | `278e439ee585f341b11ece168ab2a1fe20d254ac5ef87783b8ff0eff27ed6350` |
| `src/dos/wubootin.asm` (named only) | `16d20144c102c5db795561cc8e3df91ca3363afd0bcfe96b7a138e34d3952991` |
| `src/vxd/platvxd.c` (its differences) | `afb3af6d186087f304cbdada994c013d70381ca426dfe39fa324df5ab69685df` |
| `src/vxd/pnp.c` (its differences) | `8246ef2e6485692d6f46061fe63dab66699825986e088bb6f2f4c4e8acff27ec` |
| `src/vxd/pnpusb.c` (named only) | `40f96cd924be7f3a6fc9a52f8057248d3677dcee527fe35a79f9c40bf5a0ddc2` |
| `src/vxd/ps2.c` (its differences) | `517e422df4af0fe99fcc5c860a5173655686981ece61bccba22163be166d797a` |
| `src/vxd/ser9x.c` (its head) | `51ea22e5f385fc12067edaf3b6dae151675dd876f715766d69284ce3ad6f3b06` |
| `src/vxd/vxdent.asm` (its differences) | `be73461f261fad904b90827886b7496f52c6c60722561b4f310a310f6a70e840` |
| `src/vxd/winucom.asm` (named only) | `a7c44a883f059f7ddf39981d0650d5fc5a79521c66ead40f8982171b4133b476` |
| `src/pdr/winpdr.c` (its differences) | `78d4b2d384b188cc40a2170afa253e5a8b8d8859cffa8a478867f2085145eb8d` |
| `src/tools/dskbench.c` (its differences) | `4c1d0b892c349a570a00ccd93619ba525b6a461e71f2b01fb50b09d21c03a3d4` |
| `src/tools/usbxfer.c` (named only) | `9ee9368b0b7052f5370ae39e4d95a5ab5df4444ca66cb26eab111f2743612a42` |
| `src/tools/winfmt.c` (its differences) | `b24d4950642e125a8c090dc9ba325255901423385041d88dd1e9ff607e7c18e4` |
| `src/tools/wininfo.c` (its differences) | `a4f8e8e43070da4fbb11eb0b264df4b8aff9ad0e42072ea2817ae3d5c5ca05aa` |
| `src/tools/winsetup.c` (its differences) | `5142f5350298ef278b8cec40f81f4c6489b04e37fd897794334097da791d1d57` |
| `src/core/hid.c` (compared) | `e0489ceb2b22007602bc318d1c26e01b3e8a8b17e098b8213051c6cff643c6d4` |
| `src/win/winmouse.asm` (compared) | `2dcdaddc227797a984c4bfee03c4cd83557b1d5283e1abf6a5009846e0fc2324` |
| `src/win/usbtree.c` (its differences) | `83dd25e4d9099099d1d03441bb93fc03d690c435c98f01d84ab8c06fa2c92841` |
| `src/win/wincomm.c` (head and functions, section 2B) | `3b950dae51e8b60d28136a89f990b917973c475eb5d631e8f5b07808a97d8787` |
| `src/core/pci.c` (compared) | `522422afccda1512521aa0b7ce16cd37bec0126fe52f0be56c035590f3488125` |
| `src/dos/win30fix.asm` (compared) | `0af4fb131dd2983badb6a1955ebc98c3917aff98462c0c815889e0ca1c179374` |
| `src/dos/win30x.inc` (compared) | `e187e5ce7e6408d671fd74b53e421912a3c44d03f3540133c5d599d564df6e00` |
| `src/win/winwheel.c` (its differences) | `f3d3760fe43e2205d2a39325e10ab2df4b5eb2db168d63827d9764c9992b44fa` |
| `src/buildtools/fixvxd.py` (in part) | `cc4d76672a93de76b9d643c0f84bf0cd4252d0682f3195d110f488b0491372df` |
| `src/inf/OEMSETUP.INF` | `8ce455d3c5a76ee3cfeda22873291c868baa4c891cdf0c25d2b9e7b147af161b` |
| `src/inf/WINMOU.INF` (its differences) | `743b204cea67ae12e2af2ebacad674c4aafd835d94ad171519ccbe3d99f3fd72` |
| `src/core/uavnd.h` (head and functions, section 2B) | `bd9c1f053b82e3725f0b656532699d78e42f4e6ce61eff0b093dacf312200756` |
| `src/core/uaquirk.h` (its head, section 2B) | `71abb773e1a617914a4ac23ab67756ff82df1161f036d2d5b1efb8b1c2255208` |
| `src/core/aeng.c` (head and functions, section 2B) | `dfbe87913d521f920bdd16063275f7e5ca937541745db129770865ad487d7297` |
| `src/core/uvc.c` (head and functions, section 2B) | `620ff88afe03b44034c4977f587ffacc160280fab6f85bae2dceea18946c4731` |
| `src/core/ptp.c` (head and functions, section 2B) | `6eeafde931239860078bebbe1f23039e43a027ff8ca4da8cf69113e3f35b7426` |
| `src/win/winsound.c` (head and functions, section 2B) | `bf5f05695c7503ea2ba17345d048ad7c1889856c3ec964d2f1fca47bfd7620af` |
| `src/win/wincam.c` (head and functions, section 2B) | `e6535b8fad94543d4742aee381d266d7fae98b3dcc11f26f4d1ebd9142110303` |
| `src/tools/audtest.c` (head and functions, section 2B) | `25ff43a2e43934aec5d423cfa0d53e2c18e87728b9bd060dd27ddcd3932667b7` |
| `src/inf/WINUSB.INF` (compared, section 2B) | `fd852b71c2d7d35c6dcf191e390047cd5e6446acf18b5d9b1b1ae5a72e00847c` |
| `src/inf/WINUSBP.INF` (its head, section 2B) | `c95ded0ab398ab2c37b0510619e8519078dec3fe6b6df7cc1fd4d740eef9ebb0` |
| `src/inf/WINUSBV.INF` (compared, section 2B) | `590c10a773a411943ace760d7bba6b7b9c2ab2b972872c2a7d19b3be298c7733` |
| `src/inf/WINKBD.INF` (compared, section 2B) | `6f16eaaed548fd90cefd0a414f13b3b813577fdedb118109dacd817aa44abbf7` |
| `src/inf/WINUSBA.INF` (compared, section 2B) | `ccab03073a58897bc785289987adf519f5c4b3a7fd3e27118a9c91a5792e5dd2` |
| `src/inf/WINUSBD.INF` (compared, section 2B) | `9f74e6a26df019205f17ca1623edff63842de7d91827fd6c9a4cfd1bdf611423` |
| `src/inf/WINUSBH.INF` (compared, section 2B) | `f1508cc38c63dbdfd874c7c649fa8d4d2aa3f07578528cc3c776f9ac6883704f` |
| `src/inf/WINUSBS.INF` (compared, section 2B) | `ba71a74ebd468242f905f0cbb06b7a965c04d63c6df975a28c0758cc679ab4fe` |
| `src/bin-layout.txt` | `20c6ffb45127472648b3d995958d4b99595c4588bf69d1f4a0f892db306c2cc7` |

## 9. How it is tested

Sections 3.1 to 3.3 by `tests/dos-host/shellvec.py` and the readings of `docs/testing/dos-host-1.4-fixes.md`; nothing else is built. This record is held by the text check; record 0014 has its tests.

## 10. Questions

The roadmap's questions 390 to 395 carry them.

- **390. The order** (section 4): (a) as written, the fixes first (recommended); (b) Windows 3.x started from USB (X1 to X3) first. Decided as (a).
- **391. The status of a BIOS disk that is gone** (D14): (a) what MS-DOS 6.22 and FreeDOS 1.4 each show for `AAh` and for `80h` read first, and `80h` only where it reads as "not ready" and `AAh` does not (recommended); (b) `80h` now; (c) `AAh` kept. Decided as (a).
- **392. The shared line** (D18): (a) a source for record 0004's next stage, nothing now (recommended: that record's stages rest on the maintainers' answers); (b) record 0004 changed now. Decided as (a).
- **393. Words, defaults and letters a user sees** (D16, D17, T3, T5, P2). Answered: (i) (maintainers: "All of 1.4's"), which was not the recommended option; (ii) to (v) (maintainers: "All four (Recommended)"); the exact wording still goes to the maintainers as drafts.
- **394. Serial ports in DOS and Windows, and starting from a USB disk** (D22, D23): in this repository's scope or not. Both are in WINUSB 1.4-pre and neither in 1.2, from which the feature table is written. Answered (maintainers: "Both").
- **395. Is WINUSB 1.4 the release task 0.10 measures parity against** (D2)? The snapshot is called a preview. Answered (maintainers: "The preview as read").
