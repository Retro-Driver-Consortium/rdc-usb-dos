# The maintainers' wording review

This is a reading of the tree, not a test: every place where user-visible wording is marked as a draft for the maintainers, with the draft left as it stands. The reading was made at commit 73325d2. No software was run for it, and no draft was changed. The State column records later decisions and notes when a draft notice was removed.

The items were found by searching `docs/using`, `src/installer`, the repository's README files, `docs/names.md` and `docs/roadmap.md` for "draft", "for the maintainers" and "wording", then reading each hit to decide whether it marks user-visible wording. Software strings under `src` carry their mark in a comment or in the string itself. The installer's strings have no per-string mark: they are covered by the notice at `docs/using/dos-driver-install.md` line 3 and by the names' entries in `src/installer/README.md` and `docs/names.md`. `src/installer/OEMSETUP.INF` is the only INF file here, and the tree holds no `.nsi` file and no `DISK.TXT`; the Windows 95 INF files are decided but not built (`docs/names.md`, lines 99 to 101).

## What the State column means

- **open**: the wording is pending the maintainers and no decision in this tree records acceptance.
- **accepted as drafted (maintainers)**: the roadmap records the maintainers' answer accepting the wording.
- **standing instruction**: the roadmap records the question decided under the maintainers' standing instruction (an independent review agreeing, or its review pending, as the line says). The decision is not the maintainers' own choice, so the wording has not been accepted by them in their own words.
- **name decided**: a decision settles a name, although a source comment or a page still calls it a draft.

## The repository README

| File:line | What it marks | The draft text, briefly | Record or question | State |
|---|---|---|---|---|
| `README.md:6` | the status paragraph's list of documents not yet agreed | `the architecture, build and test and the test plan, each a draft for the maintainers to agree` | no question | open; documents, not software strings |
| `README.md` | the serial port tool row | Lists USB serial ports and shows or changes their configured rates | design record 0047, sections 4 and 5 | open |
| `README.md` | the generic programming interface row | `RDCUDOS.SYS` generic programming interface (interface 0.10) | design record 0047, section 1 | open |
| `README.md` | the generic USB transfer tool row | Sends generic USB transfers from DOS. Requires interface 0.9 or later in major 0 | design records 0045 and 0047, section 1 of 0047 | open |

## The pages in docs/using

| File:line | What it marks | The draft text, briefly | Record or question | State |
|---|---|---|---|---|
| `docs/using/README.md:5` | the index entry for the switches page | `its wording a draft` | question 80; task 1.10 | stale: the page itself is accepted as drafted (maintainers) |
| `docs/using/README.md:6-20` | the index entries for the other fifteen pages | each ends `(a draft)` | the page's own record, below | open as the pages say |
| `docs/using/cameras.md:3` | the page; the names below | `A draft: its wording is the maintainers' to settle ... and the names below are drafts` | question 11; design record 0036 | open |
| `docs/using/dos-benchmark.md:3` | the page; the program's name, switches, messages and exit codes | `A draft: its wording is the maintainers' to settle ... are drafts` | design record 0020, section 4; questions 580 to 588 | open; the record's questions were decided under the standing instruction |
| `docs/using/dos-boot.md:3` | the page; the file and switch names; the lines the programs show | `A draft: its wording is the maintainers' to settle ... are drafts too` | design record 0017, questions 423 and 425 | open |
| `docs/using/dos-cd-drives.md:3` | the page | `A draft.` | no record cited; the page's subject is design record 0011 | open |
| `docs/using/dos-driver-install.md:3` | the page; the messages the programs print; the names of the switches | `A draft: its wording is the maintainers' to settle, and so are the messages the programs print and the names of the switches` | no question cited; design record 0009; names at question 129, switches at question 135 | open |
| `docs/using/dos-driver-limits.md:3` | the page | `DRAFT: the wording of this page is a draft for the maintainers.` | no record cited; the page's subject is design record 0002 | open |
| `docs/using/dos-driver-switches.md:3` | the page; the switches of this driver's own | `The wording of this page is accepted as drafted (maintainers).` | D49; question 80; task 1.10 | accepted as drafted (maintainers); notice removed |
| `docs/using/dos-driver-switches.md` | the serial switches | the `/NOSER` and `/COM:n` rows | question 417; design record 0016, section 10 | accepted as drafted (maintainers); draft notice removed |
| `docs/using/dos-driver-switches.md` | the xHCI command timeout switch | the name `/XHCITO:n` and its row | design record 0002, section 4.47.8 | accepted as drafted (maintainers); draft notice removed |
| `docs/using/dos-sound.md:3` | the page; the names below | `A draft: its wording is the maintainers' to settle ... and the names below are drafts` | question 834; design record 0035 | open; question 834 under the standing instruction |
| `docs/using/dos-tool.md:3` | the page; the program's name, switches, messages and exit codes | `A draft: its wording is the maintainers' to settle ... are drafts` | design record 0012, section 4; questions 186 to 194 | open; the names and codes under the standing instruction |
| `docs/using/dos-usb-boot.md:3` | the page; `RDCUBOOT.BIN`, `RDCUCORE.BIN`, `RDCUBOOT.CFG`, `RDCUMKB.EXE`; the switches | `A draft: its wording is the maintainers' to settle ... are drafts` | design record 0017, question 425 | open |
| `docs/using/release-notes-0.1.0.0.md:3` | the release notes' skeleton | `Its wording is a draft until the maintainers approve it` | no question | open |
| `docs/using/sound.md:3` | the page; the names below | `A draft: its wording is the maintainers' to settle ... and the names below are drafts` | question 11; design record 0035 | open |
| `docs/using/thunderbolt.md:3` | the page | `DRAFT: the wording of this page is a draft for the maintainers.` | no record cited; the page's subject is design record 0034 | open |
| `docs/using/usb-tree.md:3` | the page; the window's title; the messages; the report's name; the setting's key | `A draft: its wording is the maintainers' to settle ... are drafts` | design record 0024, questions 652 and 653 | open; both questions under the standing instruction |
| `docs/using/win3-mouse.md:3` | the page; the names below | `A draft: its wording is the maintainers' to settle ... and the names below are drafts` | question 111 for the names and strings it enumerates; question 652 for the speed key; design record 0006 | the page's text open; question 111's enumerated names and strings accepted as drafted (maintainers); the speed key, `RdcUsbMouseSpeed`, not among them, a draft under question 652's standing instruction |
| `docs/using/winusb-interface.md:31` | the program's messages | `Its messages are drafts.` | question 117 for the program; no question for its messages | open |
| `docs/using/manual.txt:5` | the manual as a whole | `DRAFT: the wording of this manual is a draft for the maintainers, assembled from the documents in docs/using/` | the pages above | open; see the manual's sections below |
| `docs/using/manual.txt:7` | the sections' own notices | `each section keeps its own notice: some are accepted as drafted, others are drafts` | the pages above | as each section says |
| `docs/using/dos-serial-view.md` | the serial port view page | USB serial ports and rates, including the command, rates, override and exit codes | design record 0047, sections 4 and 5 | open |
| `docs/using/dos-usb-transfers.md:5-6` | driver and tool interface versions in step 1 | Load `RDCUDOS.SYS`, which publishes interface 0.10. `RDCUXFER.EXE` needs interface 0.9 or later in major 0. | design record 0047, section 1 | open |
| `docs/using/README.md` | the serial port view index entry | `RDCUSERP.EXE` lists the USB serial ports assigned by the DOS driver. Use it to view or change a port's configured rate. | design record 0047, section 5 | open |
| `docs/using/dos-driver-switches.md` | the serial port view sentence in the `/COM:n` row | `RDCUSERP.EXE` lists the assignments. | design record 0047, section 5 | open |
| `docs/using/release-notes-0.1.0.0.md` | the serial tool entry and generic USB transfer description | `RDCUSERP.EXE` lists ports and shows or changes rates. `RDCUXFER.EXE` needs interface 0.9 or later in major 0. The driver publishes interface 0.10. | design records 0045 and 0047 | open |

## The manual's sections

`docs/using/manual.txt` is the source of `RDCUSB.TXT`, the manual the program group's Read Me item opens (question 636). Its header is a draft. Each section then has its own notice, or none and so stands under the header.

| Section | Line | Its notice | Where its text comes from | State |
|---|---|---|---|---|
| 1. The systems | 42 | `[Wording pending: the maintainers have not settled this section's text.]` | none written | open |
| 2. Before you install | 63 | the same pending line | none written | open |
| 3. Installing and removing | 69 | the same pending line | none written | open |
| 4. The switches of the DOS driver | 93 | `The wording of this section is accepted as drafted (maintainers).` | `docs/using/dos-driver-switches.md` | accepted as drafted (maintainers) |
| 5. The driver's log | 254 | none | `docs/using/dos-driver-switches.md` | open under the header |
| 6. The switches that leave a controller type to the BIOS | 272 | none | the same | open under the header |
| 7. The switches that name controllers | 290 | none | the same | open under the header |
| 8. Another DOS USB driver | 322 | none | the same, and design record 0008 | open under the header |
| 9. What the switches that leave devices alone do not do | 341 | none | the same | open under the header |
| 10. USB disks and drive letters | 366 | none | `docs/using/dos-driver-switches.md`, `docs/using/dos-driver-limits.md` | open under the header |
| 11. Keyboards, mice and tablets | 390 | none | `docs/using/dos-driver-switches.md`, `docs/using/win3-mouse.md` | open under the header |
| 12. USB CD and DVD drives in DOS | 412 | `A draft: the wording of this section is the maintainers' to settle.` | `docs/using/dos-cd-drives.md` | open |
| 13. The Windows 3.x mouse driver and the wheel helper | 478 | `A draft: ... and the names below are drafts.` | `docs/using/win3-mouse.md`; question 111 | the names accepted as drafted (maintainers); the text open |
| 14. The USB Tree for Windows 3.x | 530 | `A draft: ... its window's title, its messages, the report's name and the setting's key are drafts.` | `docs/using/usb-tree.md`; questions 652 and 653 | open; the questions under the standing instruction |
| 15. The DOS tool, RDCUTRDO.EXE | 563 | `A draft: ... the program's name, its switches, its messages and its exit codes are drafts.` | `docs/using/dos-tool.md`; design record 0012 | open; the names and codes under the standing instruction |
| 16. Sound | 698 | the pending line | none written | open |
| 17. Cameras | 707 | the pending line | none written | open |
| 18. Serial ports | 717 | the pending line | none written | open |
| 19. Starting DOS from a USB disk | 728 | the pending line | none written | open |
| 20. Known limits of the DOS driver | 749 | `DRAFT: the wording of this section is a draft for the maintainers.` | `docs/using/dos-driver-limits.md` | open |
| 21. Reporting a problem | 1121 | the pending line | none written | open |

## The installer and OEMSETUP.INF

The installer and the uninstaller have no per-string draft mark. `docs/using/dos-driver-install.md:3` names their messages and switch names as drafts, `src/installer/README.md:10` names the two programs' names as drafts, and `docs/names.md` lists the words Windows shows.

| File:line | What it is | The draft text, briefly | Record or question | State |
|---|---|---|---|---|
| `src/installer/README.md:10` | the two programs' names | `RDCUINS.EXE`, the installer, and with -DUNINST as RDCUUNI.EXE, the uninstaller (the names drafts)` | roadmap question 129 | standing instruction |
| `src/installer/OEMSETUP.INF:9` | the disk's description Windows Setup shows | `Retro Driver Consortium USB driver disk` | question 365; design record 0006, section 11 | standing instruction |
| `src/installer/OEMSETUP.INF:13` | the mouse's description Windows Setup shows | `USB + PS/2 mouse with wheel (RDC)` | question 365; design record 0006, section 11 | standing instruction |
| `src/installer/rdcusetu.c` (all printed lines) | the installer's and uninstaller's messages: the warning prefix (line 70), the kept-file lines (333 to 358), the leftover-file refusal (390), the setup banner (1433), the usage line (1405), the Windows list and its question (953 to 1005), the "(Y/N)?" question (1357), the maker's offer (1382), the group items `Read Me`, `Camera` and `Uninstall` (1120, 1125, 1129) | `RDCUSB setup`; `Set up which of them? Numbers ...`; `Make one now` | `docs/using/dos-driver-install.md:3`; names at question 129; switches at question 135 | open; the names and switches under the standing instruction |
| `src/installer/rdcugrp.c:188-201` | the group helper's messages and captions | `Remove the USB driver from this computer?`; `A program did not let Windows close.` | `docs/using/dos-driver-install.md:3`; question 634 for the group's words | open; question 634 under the standing instruction |
| `src/installer/rdcuedit.h:28-35` | the INI sections and keys, the group's name, the manual's name, the mouse's kept description | `RdcUsbGroup`, `RdcUsbGroupItems`, `RDC USB`, `RDCUSB.TXT`, `USB mouse with wheel (RDC)` | group at question 634; manual at question 636; kept description at question 134 | standing instruction |

`OEMSETUP.INF` carries no word "draft": the two descriptions are drafts by the question above, not by a mark in the file. Its other words, `Version = "3.1"`, `rdcumous`, `x:*vmd`, are names Windows looks up and are kept (question 26).

## Strings the drivers, the loader and the tools print

Each row is a comment that marks user-visible text, or a string that carries the mark in itself.

| File:line | What it is | The draft text, briefly | Record or question | State |
|---|---|---|---|---|
| `src/dos/rdcudos.asm:32` | the driver's banner | `RDCUDOS (draft) - fourth milestone: USB mass storage as DOS drives, polling only` | design record 0002; no question | open |
| `src/dos/rdcuhid.c` | first keyboard event and lock-state notices | DRAFT `dos: hid: a key event arrived from a keyboard` and `dos: hid: lock state given to the core` | design record 0003, section 3.3 | open |
| `src/dos/rdcures.inc` | restart stop and test notices | DRAFT `shell: restart: stopping for a restart` and `shell: test: stopping for a restart ...` | design record 0019 | open |
| `src/dos/rdcudos.asm:549`; `src/boot/rdcuboot.asm:2968` | the fixed text of the exception report | `RDCUDOS CORE EXCEPTION (vector, error/EIP, ..., CR2): ` | question 35: the report and halt; `the report's wording is the maintainers', with the driver's other strings` | open |
| `src/dos/rdcuinit.inc:39` | every line the driver prints while it loads | `Every line printed is a draft: user-visible wording is the maintainers'.` | design record 0002, sections 4.5, 4.7, 4.8, 4.10, 4.12 and 4.13 | open |
| `src/dos/rdcuinit.inc:1525` | the lines where the BIOS disk DOS starts from cannot be read | `The lines are drafts.` | design record 0002, section 4.12; question 82 decided the behaviour | open |
| `src/dos/rdcuinit.inc:1669` | the line for a DMA block left locked at INIT | `one line says so ... a draft line` | design record 0002, section 4.13 | open |
| `src/dos/rdcudos.asm:50`; `src/dos/rdcutest.h:99` | the switch name `/IRQ` | `/IRQ, a draft name` | question 80 and D49 settled the name; design record 0004, section 14.9 | name decided; the comment trails the decision |
| `src/dos/rdcuinit.inc:1089`; `src/dos/README.md:56` | the switch name `/RTC` | `/RTC ... a draft name`; `the draft switch /RTC` | question 80 and D49 settled the name; design record 0004, stage 2 | name decided; the comments trail the decision |
| `src/dos/rdcuinit.inc:1097` | the switch form `/RTC:C` | `/RTC:C (a draft name)` | question 80 named `/RTC` and `/IRQ`; D49 does not name the forms; design record 0004, stage 2 | open for the form |
| `src/dos/rdcuinit.inc:1106` | the switch name `/IRQ` | `/IRQ (a draft name)` | question 80 and D49 settled the name | name decided; the comment trails the decision |
| `src/dos/rdcuinit.inc:1181` | the switch names `/HC:bb:dd.f,...` and `/NOHC:bb:dd.f,...` | `draft names, question 121` | question 121 decided both | name decided; the comment trails the decision |
| `src/dos/rdcuapid.c:115`; `src/include/rdcuapi.h:198` | the build string the interface answers | `RDCUDOS (draft)`; `a draft (question 118)` | question 118: the version and build string's form is decided at release | open |
| `src/dos/rdcui14.inc:123` | the name INT 14h function `1Bh` answers | `RDCUDOS USB serial port ... a draft (question 417)` | question 417 | open as a draft |
| `src/dos/rdcubm.c:432` | the loader's lines for the BIOS disks it takes out | `the lines of boot_takeout's outcomes (drafts, question 425)` | question 425; design record 0017 | open |
| `src/dos/rdcustor.c:446` | the loader's summary lines | `the loader shows these lines (drafts, design record 0017, question 425)` | question 425; design record 0017 | open |
| `src/boot/rdcuboot.asm:427` | the loader's settings file name | `RDCUBOOT.CFG (optional; its name a draft, question 425)` | question 425 | open |
| `src/boot/rdcuboot.asm:1766-1767` | the loader's banner and lines | `the lines, drafts (question 425)`; `RDCUBOOT (draft) - starts DOS from a USB disk the BIOS cannot start` | question 425 | open |
| `src/boot/rdcubfat.inc:41` | the line for a damaged FAT chain | `"the boot disk's FAT is damaged" ... a draft (question 425)` | question 425; question 761 decided where it is shown | open; the decision under the standing instruction |
| `src/cdrom/rdcucd.asm:16,273-280`; `src/cdrom/README.md:9` | the CD device's banner, device name and messages | `RDCUCD (draft) - USB CD/DVD drives of RDCUDOS for MSCDEX`; `Its messages are drafts` | design record 0011, section 5; no question | open |
| `src/dostools/rdcuinfo.c:594` | the DOS tool's banner | `RDCUTRDO (draft) - RDCUDOS.SYS status` | design record 0012, section 4; question 189 for the switches and exit codes | open for the messages; the names under the standing instruction |
| `src/dostools/rdcubnch.c:444` | the benchmark's banner | `RDCUBNCH (draft) - sequential read benchmark` | design record 0020, section 4; questions 580 to 588 | open; the questions under the standing instruction |
| `src/dostools/rdcuwapi.asm:563-567` | the resident program's messages | `the program's words: drafts, the maintainers' to approve`; `RDCUWAPI: already loaded.` | question 117 decided the program; no question for its messages | open |
| `src/common/rdcuini.h:9-12` | the mixer file's section prefix and key names | `the section and the keys are this repository's drafts under question 834's decision (a)` | question 834; question 836 for the names | standing instruction; question 836 holds them as drafts until the maintainers word them |
| `src/wintools/rdcuwhl.c:14-23` | the wheel helper's `WIN.INI` section and keys | `the section and key names drafts, record 0006, question 3` | question 111 for the six keys; question 652 for `RdcUsbMouseSpeed` | the six keys accepted as drafted (maintainers) at question 111; `RdcUsbMouseSpeed` a draft under question 652's standing instruction |
| `scripts/build.sh:533,555,566,730`; `scripts/build.ps1:891,907,914,1110` | the file descriptions linked into the Windows 3.x programs | `RDCUGRP program group helper of the installer for Windows 3.x (RDC)`; `RDCUTR16 USB Tree for Windows 3.x (RDC)` | `docs/names.md` lines 43 and 44 call the two descriptions' wording a draft; D11; questions 634 and 653 for the same programs' other names | open for these two descriptions; the mouse's and the wheel helper's descriptions (lines 533, 555 and 891, 907) are accepted at question 111 |
| `src/dostools/rdcuserp.c:8-16` | usage | `Usage: RDCUSERP`, `RDCUSERP /RATE port bps`, `RDCUSERP /?`, `Use 0 bps to show the configured rate.`, `A program that calls INT 14h function 00h (most terminal programs) cancels the rate override.` | design record 0047, section 4 | open |
| `src/dostools/rdcuserp.c:91-111` | the port list | `No USB serial ports assigned.`, `Port  State              Mode    Rate (bps)  VID:PID    Device`, `present` or `empty`, `open` or `closed`, `FOSSIL` or `BIOS`, and `----:----` and `-` for an empty slot | design record 0047, section 4 | open |
| `src/common/rdcusrg.c:112` | driver-supplied names in RDCUSERP's Device column | `USB serial`, `CDC ACM`, `FTDI`, `PL2303`, `CP210x`, `CH34x` | design record 0047, section 2 | open |
| `src/dostools/rdcuserp.c:118-128` | driver and serial call errors | `The DOS USB driver is away.`, `The DOS USB driver is busy.`, `The DOS USB core is unavailable.`, `No USB serial device on COMn.`, `Serial function failed (status N).` | design record 0047, section 4 | open |
| `src/dostools/rdcuserp.c:143-166` | installation, interface and port lookup errors | `RDCUDOS.SYS is not loaded.`, `RDCUSERP requires interface 0.10 or later in major 0.`, `Invalid port list from the DOS USB driver.`, `COMn is not an assigned USB port.` | design record 0047, section 4 | open |
| `src/dostools/rdcuserp.c:174-175` | the query and set results | `COMn configured rate: N bps.`, `COMn configured rate: N bps (takes effect when the port is next updated).` | design record 0047, section 4 | open |

## The names list

`docs/names.md` is where a chosen name is recorded. Its opening says a name whose wording is pending is marked so.

| File:line | What it is | The draft text, briefly | Record or question | State |
|---|---|---|---|---|
| `docs/names.md:10` | the list's rule for a draft name | `Where a name is a draft the maintainers' wording pending, it says so.` | none | rule, not an item |
| `docs/names.md:39` | the disk's description for Windows Setup | `Retro Driver Consortium USB driver disk` | question 365 | standing instruction |
| `docs/names.md:40` | the mouse's description for Windows Setup | `USB + PS/2 mouse with wheel (RDC)` | question 365 | standing instruction |
| `docs/names.md:41` | the description linked into `RDCUMOUS.DRV` | `RDCUMOUS USB mouse driver with wheel for Windows 3.x (RDC)` | question 111 | accepted as drafted (maintainers) |
| `docs/names.md:42` | the description linked into `RDCUWHL.EXE` | `RDCUWHL wheel, back / forward and autoscroll helper for Windows 3.x (RDC)` | question 111 | accepted as drafted (maintainers) |
| `docs/names.md:43` | the description linked into `RDCUGRP.EXE` | `RDCUGRP program group helper of the installer for Windows 3.x (RDC)` | `the wording a draft`; D11 | open |
| `docs/names.md:44` | the description linked into `RDCUTR16.EXE` | `RDCUTR16 USB Tree for Windows 3.x (RDC)` | `the wording a draft`; D11 | open |
| `docs/names.md:46` | the USB Tree's title | `USB Tree (RDC)` | question 653 | standing instruction |
| `docs/names.md:47` | the Program Manager group's name | `RDC USB` | question 634; `the words are drafts` | standing instruction |
| `docs/names.md:77,81` | the manual's name and its draft | `RDCUSB.TXT`; `its draft is docs/using/manual.txt` | question 636 | standing instruction |
| `docs/names.md:145` | the `WIN.INI` section and keys of the wheel helper and the USB Tree | `[RdcUsbWheel]`, its six keys and `RdcUsbMouseSpeed` | questions 111 and 652 | the six at question 111 accepted; the speed key at question 652 under the standing instruction |
| `docs/names.md:226` | the list's summary of what is not settled | `The wording of the descriptions, banners and log texts is the maintainers'.` | none | rule, not an item |

## What the roadmap records

The roadmap is where each draft's question and its answer stand. This table lists the lines that still call user-visible wording a draft, or that record a decision about it. A task line's "draft switch" is the switch's name or its state, as the line says.

| Line | What it records | The draft text, briefly | State |
|---|---|---|---|
| `docs/roadmap.md:154` (task 1.4) | the switches `/RTC`, `/RTC:C` and `/IRQ` | `the draft switch /RTC`; `/RTC:C`; `the draft switch /IRQ` | the names of `/RTC` and `/IRQ` were settled at question 80 and D49; the forms of `/RTC` are open; the line trails the decision |
| `docs/roadmap.md:160` (task 1.10) | the switches page | `its wording accepted as drafted (maintainers)` | accepted as drafted (maintainers) |
| `docs/roadmap.md:217` (task 3.9) | the file-system labels of placeholder volumes | `the labels are drafts` | open |
| `docs/roadmap.md:236` (task 4.8) | the word shown for a controller with no interrupt line | `the word is a draft` | open |
| `docs/roadmap.md:269` (task 6.5) | the manual's text | `the manual's text is task 12.6's, and the words are drafts` | open |
| `docs/design/0016-usb-serial-ports.md` | the serial loading line | `RDCUDOS: USB serial ports as COM2 COM3` | accepted as drafted (maintainers); question 417 |
| `docs/roadmap.md:672` (task 3.5) | the known-limits page | `docs/using/dos-driver-limits.md, a draft` | open |
| `docs/roadmap.md:731` (question 35) | the exception report's wording | `The report's wording is a user-visible string, the maintainers'` | open; the report and halt decided |
| `docs/roadmap.md:677` (D49) | the DOS driver's switch names | `no longer drafts`, `/RTC` and `/IRQ` named | decision; the source comments at `src/dos/rdcudos.asm:50`, `src/dos/rdcutest.h:99`, `src/dos/rdcuinit.inc:1089,1106` still say draft |
| `docs/roadmap.md:775` (question 79) | the log's switch names | `their names drafts with question 1` | question 80 decided the names; the log's line wording remains open (see `src/dos/rdcuinit.inc:39`) |
| `docs/roadmap.md:803` (question 107) | the mouse block's words and numbers | `As built, the words and numbers drafts` | decided: keep now, revisit with task 1.9 |
| `docs/roadmap.md:807` (question 111) | the mouse and wheel names, descriptions, classes, message and caption | `all drafts` | accepted as drafted (maintainers) |
| `docs/roadmap.md:813` (question 117) | the name `RDCUWAPI.COM` | `draft name RDCUWAPI.COM` | the option with that name was taken; its messages remain drafts |
| `docs/roadmap.md:814` (question 118) | the version and build string | `their form the maintainers' at release` | open until the release |
| `docs/roadmap.md:816` (question 120) | the interface's names | `all drafts` | accepted as drafted (maintainers) |
| `docs/roadmap.md:817` (question 121) | the switches `/HC:` and `/NOHC:` | `the draft switches` | decided |
| `docs/roadmap.md:825` (question 129) | the installer's and uninstaller's names | `RDCUINS.EXE and RDCUUNI.EXE, drafts` | standing instruction |
| `docs/roadmap.md:830` (question 134) | the `SYSTEM.INI` names and kept description | `drafts` | standing instruction |
| `docs/roadmap.md:861` (question 172) | the switch name `/NORTCCHK` | `name drafted, e.g. /NORTCCHK` | confirmed by the maintainers; closed |
| `docs/roadmap.md:878` (question 189) | the DOS tool's switches, exit codes and file names | `drafts` | standing instruction |
| `docs/roadmap.md:881` (question 192) | the function name `RDCU_FN_USBXDESC` | `draft name` | option (a), nothing more, was taken: the name is not used |
| `docs/roadmap.md:913` (question 241) | the two lines for a controller left by a switch | `the wording a draft` | standing instruction |
| `docs/roadmap.md:950` (question 365) | the two `OEMSETUP.INF` descriptions | `WINUSB's two with its name taken out` | standing instruction |
| `docs/roadmap.md:960` (question 393) | the words, defaults and letters a user sees | `Exact wording still comes to you as drafts` | open |
| `docs/roadmap.md:980` (question 417) | the serial ports' switches, defaults and loading line | `Use these as drafts?` | answered yes, as drafts; open |
| `docs/roadmap.md:988` (question 425) | the files, switches, defaults and every line of the start from a USB disk | `as drafts` | answered yes, as drafts; open |
| `docs/roadmap.md:993` (question 430) | the communications driver's file name, description and words | `Its names and words are drafts.` | open |
| `docs/roadmap.md:999` (question 454) | the uninstaller's words | `The draft text of section 5.4` | accepted (maintainers) |
| `docs/roadmap.md:1000` (question 455) | the line for a leftover file | `as a draft` | accepted (maintainers) |
| `docs/roadmap.md:1065` (question 634) | the group's and its items' words | `The words are drafts: task 6.5's words are the maintainers'.` | standing instruction |
| `docs/roadmap.md:1067` (question 636) | the manual's name | `RDCUSB.TXT` | standing instruction |
| `docs/roadmap.md:1078` (question 652) | the pointer speed key | `RdcUsbMouseSpeed (a draft key)` | standing instruction |
| `docs/roadmap.md:1079` (question 653) | the USB Tree's class, title and report | `drafts` | standing instruction |
| `docs/roadmap.md:1088` (question 678) | the boot sector's line for a missing loader | `the line stays the draft question 425 answered` | standing instruction; the wording open |
| `docs/roadmap.md:1127` (question 761) | the line for a damaged FAT chain | `a draft, question 425` | standing instruction; the wording open |
| `docs/roadmap.md:1155` (question 807) | the installer's switch `/WAPI` | `a draft name` | standing instruction |
| `docs/roadmap.md:1184` (question 836) | the sound interface's function, structure and mixer-section names | `held as drafts until the maintainers word them` | standing instruction; held as drafts |
| `docs/roadmap.md:1186` (question 838) | the camera calls' names | `under the drafts RDCU_FN_CAM_*` | standing instruction |
| `docs/roadmap.md:1232` (question 908) | a manual section whose page is not written | `opened by the line [Wording pending: the maintainers have not settled this section's text.]` | standing instruction |

## Markers that trail a decision

These are places where the draft mark stands although a decision recorded in the tree has settled the item. They are listed so that a reader does not settle them twice; none is changed here.

- `docs/using/README.md:5` calls the switches page's wording a draft; `docs/using/dos-driver-switches.md:3` and task 1.10 say it is accepted as drafted (maintainers).
- `src/dos/rdcudos.asm:50`, `src/dos/rdcutest.h:99`, `src/dos/rdcuinit.inc:1089` and `:1106`, and `src/dos/README.md:56` call `/RTC` or `/IRQ` draft names; question 80 and D49 settled both names.
- `src/dos/rdcuinit.inc:1181` calls `/HC:` and `/NOHC:` draft names; question 121 decided both.
- `docs/using/win3-mouse.md:3` calls the names below drafts; question 111 accepted only the names and strings it enumerates, and `RdcUsbMouseSpeed` is not among them: question 652 holds it as a draft. The page's own wording is open, not settled.
- `docs/roadmap.md:154` still calls `/RTC` and `/IRQ` draft switches after D49.

## Not counted

These hits on "draft" or "wording" are not user-visible wording, or not a draft for the maintainers, and so have no row above.

- The design records' own state as proposals or drafts: the status `Proposed draft` at `docs/design/README.md:25`; `docs/roadmap.md:686` (the blanket decision's "AGENTS.md draft").
- Numbers and internal mechanisms called drafts: `src/include/rdcuapi.h:20` (`every minor is a draft`, the interface's version), `src/dos/rdcures.inc:171` (`a draft figure`, the faster poll's interval), and the image-header entry at `docs/roadmap.md:1024`.
- Test-only material: `src/dos/rdcutest.h:97-101` (the test build's switches, except the user-visible `/IRQ` name, which is counted) and `RdcUsbTestSyncFail` at `docs/roadmap.md:952`.
- A design record's draft as a source: `docs/roadmap.md:1181` (`rdc-usb-core's record 0063 as drafted`).
- Prose naming rather than a string a user sees: `docs/roadmap.md:956` (question 385, how the NT-line source is named in documents), decided by the maintainers as to the wording.
- The test plan, which is a document draft rather than a user-visible string: `docs/testing/test-plan.md:3`, `docs/testing/README.md:78`.
- The import lists' draft generator: `scripts/README.md:32`, `scripts/check-imports.py`'s `--report`, and `scripts/imports/README.md:5`, whose lists are each called a draft for the maintainers but are import lists of candidate binaries, not user-visible wording.
- The earlier candidates' files under `candidate/`, which are WINUSB's own and not this repository's wording.
- The test records, which quote the draft strings as readings rather than marking them: `docs/testing/dos-host-log.md:3` (every line the driver prints), `docs/testing/dos-host-usb-keyboard.md:85` (the banner), `docs/testing/dos-host-installer.md:109` (`RDCUCD (draft)`), `docs/testing/dos-host-programming-interface.md:40` (`RDCUDOS (draft)`), `docs/testing/dos-host-second-milestone.md:65` and `docs/testing/dos-host-third-milestone.md:128` (screen lines), `docs/testing/dos-host-faster-poll.md:19` (the log's wording), and `docs/testing/dos-host-cd-device.md:43` (the CD device's lines).

## How to read it again

From the root of a clone, these list the hits the reading began from:

```
git grep -n -i draft -- docs/using docs/roadmap.md docs/names.md README.md src/installer
git grep -n -i -e "for the maintainers" -e wording -- docs/using docs/roadmap.md README.md src
git grep -n -i draft -- src
```

Each hit is then read against the questions and records the tables name. The manual is checked section by section, since its letters `[Wording pending]` and its per-section notices are the only marks some sections carry.
