# 0048: Installing, using, upgrading and removing rdc-usb-dos on each system

**Status: Proposed, for the maintainers.** It decides nothing itself. Roadmap tasks 4.2 to 4.4, 4.7, 5.4, 6.5, 7.1, 11.10, 11.12, 12.4 and 12.6 are the ones it joins; its questions are the roadmap's 1200 to 1223. Every file name, switch, message and document title that this record proposes is a DRAFT (`AGENTS.md`, user-visible strings).

**What the maintainers asked for:** a plan of how a user installs, uses, upgrades and removes this repository's drivers on each system they serve, with USBWIN 1.3 as the parity reference, and of how they sit beside rdc-winhid, rdc-platform-drivers and rdc-usb-windows, with the release folder layout and the user documents. Mostly this record documents and reconciles what exists, and names the gaps as proposed tasks (section 7).

## What it rests on

- `AGENTS.md` and `docs/roadmap.md`: D12 to D22, D36, D49, D56, D58 to D63; questions 1, 3, 4, 5, 6, 7, 8, 13, 109, 131 to 137, 140, 143, 144, 151, 393, 636 to 639, 655, 1150 (UAS preferred at high speed) and 1177 to 1181.
- Records 0002 (the DOS driver and its hand-over, sections 4.16 and 6), 0006 (the Windows 3.x mouse driver), 0009 (the installer and the uninstaller), 0010 (the enhanced mode driver), 0012 (the DOS tool), 0016 (serial ports), 0017 and 0019 (the USB start disk, the stop at a restart), 0034 (Thunderbolt and USB4), 0035 and 0036 (sound, cameras), 0038 (the Windows 95 driver), 0043 (the USB Tree for Windows 1 and 2 and for DOS). [Record 0047](0047-serial-port-view.md) covers `RDCUSERP.EXE`, the DOS serial port view.
- USBWIN 1.3 (GPL-2.0-or-later), the parity reference, cited as `usbwin:<path>` with a section title or line range, as every earlier record cites WINUSB; its installer is `usbwin:src/tools/winsetup.c` (`INSTUSB.EXE`, `UNINUSB.EXE`). The snapshot read is identified by the SHA-256 of `README.md` (`1f7fcc34f56029f6b54443dee063bfcb719d72f56de585ba7c427c3e69c3594e`), `MANUAL.md` (`411aff40f2fa7c5997ebf0f49844480d7df5d01d1522315fa9fa6953c0c293b8`), `src/tools/winsetup.c` (`fc329fbda84baba0877b1cea9ab8e687ee73c4d98ee735c9acd2d1c776a4a7d3`) and `src/bin-layout.txt` (`e202859317d3d4182c8071a143d28ce9025e8763973e75a4b977faf44263f8a5`); its licence is GPL-2.0-or-later as the maintainers state it (`docs/legal-provenance.md`), whatever the snapshot's own text says.
- Other repositories, as read in their worktrees and cited by record and section: rdc-winhid (record 0001, section 7.7 and decision 18; task 8.7, the release layout), rdc-platform-drivers (its roadmap, "Release layout", and record 0004, section 10) and rdc-usb-windows (its 0.1.9.0 download and its records on the Windows 9x drivers).

## What it decides, and what it does not

It changes no code. It proposes: one installer and one release layout for every system (sections 1 and 2); one section per system (3.1 to 3.7) saying what the user runs, what changes, the restart, the tool and the settings, the diagnostics, the upgrade, the uninstall and the memory; the coexistence rules with the other packages and the install order (section 4); the user documents (section 5); the memory guidance (section 6); the gaps as tasks (section 7); and 24 questions (section 8). A statement is marked built (with its task or record), decided (with its D or question number) or proposed (here).

Maintainers' recent decisions it respects: the DOS first release waits for Phase 7; by question 1173 (a) Phases 8, 9 and 14 ship for DOS and Windows 3.x in real and standard mode; Phase 11 (Windows 95) is a later release, so the `95/` folder, questions 1210 and 1223 and tasks 4.18 and 4.19 belong to that later release; the maintainers' answer to question 1150 (UAS preferred at high speed; it is carried by record 0046, section 4, and its question on the UAS branch, and is not yet merged here); `RDCUSERP.EXE` as the port view's name; task 2.13 waits (USB touch pads stay in this repository until its DOS and Windows 1.x to 3.x interface settles, then move to rdc-winhid, which must also ship them, task 2.13); xHCI stays polled in Phase 7 for release 2; no binary is patched (`AGENTS.md`), so where USBWIN's install would patch one, the original is kept and the exception is a numbered question.

## 1. The install model, common to every system

### 1.1 One package and one installer

Decided (D17, D19-D22). One download includes the developer tools and serves DOS, Windows 1.x through 3.x and Windows 95 with the drivers of this repository. Windows 98 and Me are covered here only for their DOS environment (D13). The Windows 95 driver and the rdc-usb-windows alternative are separate choices for an installation.

Built (record 0009, tasks 4.2-4.5 and 4.7). The two DOS programs are built from `src/installer/rdcusetu.c`, with the uninstaller selected by `UNINST`. Setup takes its file list from beside its own executable and defaults to the boot drive's \RDCUSB directory. The core, DOS driver and uninstaller are required. Run from DOS. The parser accepts:

- `RDCUINS [directory] [/W:windir] [/ALL] [/NOWIN] [/STD] [/DOS] [/WAPI] [/COMM] [/O switches...]` and `/?`. Section 1.2 gives the selection and option rules. `/WAPI` adds the interface helper to AUTOEXEC.BAT when present, except on a Windows 9x boot volume. `/COMM` opts into the Windows 3.x communications driver on the applicable installations (record 0016).
- `RDCUUNI [/K] [/W:windir] [/Y] [/REBOOT]` and `/?`. Section 1.7 covers removal. Section 1.3 lists both programs' exit codes.

Built. Setup probes installation file signatures in the roots and first two directory levels of local fixed drives and in PATH. `/W:windir` probes one named location, including a deeper directory. The ordinary console run offers a numbered list, with a subset, all or none as answers; the list holds at most 16 installations and a longer one is cut. `/ALL` selects all found and `/NOWIN` skips this search. With no Windows found, Setup continues with DOS only. Detection includes installations whose Windows-side changes are still pending. See record 0009, section 4.7, and `win_scan`, `win_select` and `windows_install`.

Decided (D12), built in `setup_check` and the scanner in `src/installer/rdcuedit.c`. Before recovery or writes, Setup refuses a known competing DOS USB driver in the boot configuration, including FreeDOS's FDCONFIG.SYS and the direct `CHAIN` targets of `CONFIG.SYS`. It also refuses active WINUSB components in selected Windows 3.x INIs. An unreadable configuration stops Setup.

Found on the way. The list of known drivers (`usb_drivers` in `src/installer/rdcuedit.c`) names WINUSB.SYS and other DOS USB drivers, not USBWIN 1.3's own `USBWIN.SYS` and its CD device `USBWCD.SYS` (its core image `USBWCORE.BIN` is loaded by the driver and is not a line of `CONFIG.SYS`; usbwin:src/bin-layout.txt; usbwin:README.md, the note on the renamed driver), so a line that loads them is not refused. Only WINUSB's line is told to use `UNINUSB.EXE`; for the others Setup says to remove the line. Proposed (task 4.25): recognize USBWIN's names and name its `UNINUSB.EXE` for them, under D12.

Built (record 0009, sections 4.1, 4.4-4.5 and 5.3). Copies are staged beside their destinations. Before the swap the program publishes the checked recovery journal `RDCUTX.LOG` at the boot drive's root. Each live file moves to its rollback name before the staged file takes its place. The next run settles interrupted swaps using the journal and the file fingerprints. The uninstaller also uses the staging note `RDCUTX.STG`. An interruption between renames can leave a file temporarily under its rollback name. Package replacement, individual install edits and the uninstall edit set have their own transaction boundaries. The first original of a changed configuration file is kept as `.RDU` for the installation, with a fresh baseline when an edit starts from a file with none of this package's changes. Repeating the same setup leaves equivalent boot lines and INI keys alone and avoids duplicate entries. Package files can still be recopied.

Proposed (1200-1202). Keep one installer pair and let Setup find the sibling payload folders relative to its executable. The current source-directory lookup remains the baseline for the built behavior. USBWIN similarly expects its sibling folders to stay together (usbwin:README.md, "Repository layout"; usbwin:src/bin-layout.txt). See also rdc-winhid, roadmap task 8.7, and rdc-platform-drivers, record 0004, section 10, for the per-system layout precedent.

### 1.2 USBWIN 1.3 installer parity

The reference is the DOS INSTUSB/UNINUSB pair in USBWIN 1.3. The RDC column describes the code in `src/installer` and record 0009. The last column identifies proposals and decided exceptions.

| Item | USBWIN 1.3 behavior and source | RDC today (built) | Gap or exception |
|---|---|---|---|
| Directory | Defaults to the newest selected Windows directory, or takes a positional destination (usbwin:README.md, "Installation"; usbwin:src/tools/winsetup.c, 4448-4461). | Positional destination, otherwise \RDCUSB on the boot drive. | Different default. |
| `/NOWIN` | DOS-only setup (usbwin:MANUAL.md, section 3; usbwin:src/tools/winsetup.c, 4520-4526, also accepts `/NO32`). | Skips Windows selection and setup. With `/DOS`, the boot Windows 9x installation still gets its IOS.INI safe-list entry. | Decided safe-list exception, roadmap question 655. |
| `/O` | Rest of command line becomes the driver's options. Omission keeps the existing options (usbwin:MANUAL.md, section 3; usbwin:src/tools/winsetup.c, 4507-4519). | Same pass-through to RDCUDOS.SYS. | Proposed switch-change workflow, 1222. |
| `/W:dir` | Names one Windows for install or removal (usbwin:MANUAL.md, section 3, "Uninstall"; usbwin:src/tools/winsetup.c, 4520-4522 and 4759-4763). | Both programs accept a single named Windows. Boot-file edits still apply where applicable. | None. |
| `/ALL` and finds every Windows | Plain DOS scans fixed-drive roots and two levels plus PATH. The 9x DOS box probes WINDIR alone. Install selects from the list or takes all with `/ALL` (usbwin:MANUAL.md, section 3; usbwin:src/tools/winsetup.c, 1306-1395 and 4523-4528). | Bounded scan as in 1.1, with explicit paths for installations outside it. Default uninstall takes every Windows found. | The 9x DOS-box setup route is proposed, 1210. |
| Boot order and manual setup | Installs after the memory managers and WINDISK and documents the DOS CD device, MSCDEX, Windows Setup mouse selection and WIN.INI wheel keys (usbwin:MANUAL.md, section 3, "Manual installation", lines 257-296). | Places the DOS driver after memory managers and block device drivers, adds the optional CD device and applicable MSCDEX line, and supplies the real/standard Windows 3.x mouse and wheel setup (record 0009, sections 4.2, 4.8 and 4.10). | System sections give the numbered automatic and manual steps, 1220. |
| `/DOS` | Adds the DOS driver to CONFIG.SYS on 9x (usbwin:MANUAL.md, sections 3 and 3b; usbwin:src/tools/winsetup.c, 4527-4529). | Adds the DOS line and IOS.INI safe-list entry. | Decided, roadmap questions 136 and 655. |
| `/NOSOUND`, `/NOCOMM` | Opt out of Windows sound and replacement communications drivers (usbwin:MANUAL.md, section 3; usbwin:src/tools/winsetup.c, 4536-4541). | Supported real/standard sound setup is tied to `/STD` and available files. Communications is opt-in with `/COMM`. | Different controls. |
| `/STD` | The USB installer has no `/STD` parser branch (usbwin:src/tools/winsetup.c, 4498-4553). | Enables applicable Windows 3.0/3.1 real and standard mode setup. | Proposed compatibility handling after Phase 7, 1209. |
| `/K` | Uninstall keeps package files (usbwin:MANUAL.md, section 3, "Uninstall"; usbwin:src/tools/winsetup.c, 4700-4716 and 4754-4756). | Keeps the package while reversing its configuration and group entries. | None. |
| `/Y` and quiet | UNINUSB skips its selection and confirmation questions. DOS INSTUSB has no `/Y` or `/Q` switch (usbwin:MANUAL.md, section 3, "Uninstall"; usbwin:src/tools/winsetup.c, 4498-4553 and 4754-4763). | RDCUUNI accepts `/Y`. RDCUINS has `/ALL` and redirected input behavior. | Proposed installer `/Y` and `/Q` (both DRAFT), 1203. |
| `/REBOOT` | Uninstall waits for a key before restarting, including from the Program Manager item (usbwin:MANUAL.md, section 3, "Uninstall"; usbwin:src/tools/winsetup.c, 4893-4915). | Same on success. Failure returns after a key without restarting. | Explicitly interactive even with `/Y`. |
| Originals and second run | Saves `.WNU` originals once, keeps options unless `/O` is given and avoids duplicate group items (usbwin:MANUAL.md, section 3; usbwin:src/tools/winsetup.c, 762 onward). | Saves `.RDU` originals and stages replacements. | Proposed upgrade and multi-package restore rules, 1206 and 1207. |
| Group items | Program Manager group with tools, manual and uninstall on 3.x, Start Menu group on 9x (usbwin:MANUAL.md, section 3; usbwin:src/tools/winsetup.c, 2110-2150). | RDC USB Program Manager group via RDCUGRP; its uninstall item exits Windows and invokes RDCUUNI. | Proposed Windows 95 Start Menu links, 1223. |
| 9x desktop shortcuts | Creates program links on the desktop and removes them during uninstall (usbwin:MANUAL.md, section 3; usbwin:src/tools/winsetup.c, 2066-2109 and 2266-2301). | No 9x shortcuts. | Standing desktop exception. Proposed Start Menu links only, 1223. |
| Files in use | Queues replacement or deletion through WININIT.INI for next startup (usbwin:MANUAL.md, section 3b; usbwin:src/tools/winsetup.c, 3498-3519 and 4721-4741). | Requires exit to DOS and uses staged swaps, with no deferred WININIT.INI queue. | Locked-file handling belongs to the Windows 95 preparation and upgrade designs, 1210 and 1206. |
| WIN30FIX | Ships WIN30FIX.COM for the Windows 3.0 standard-mode XMS limit above 16 MB (usbwin:MANUAL.md, section 2, line 164; usbwin:src/bin-layout.txt; usbwin:src/tools/winsetup.c, line 123). | No program is shipped: `RDCUDOS.SYS` does the same while it is loaded (record 0002, section 4.16.1; this changes the answers to questions 3 and 1114). | Built; guest reading owed. |
| WINMOU12 linking | Replaces the stub MOUSE module in the Windows 1/2 kernel and overlay, keeping `.WUB` and `.WUO` originals. A mouse already chosen through Setup stays (usbwin:MANUAL.md, section 3; usbwin:src/tools/winsetup.c, 2654-2669 and 3102-3137). | Leaves all Windows 1/2 files in place and provides INT 33h. | Decided D14; 1208 brings the exception to the maintainers. |
| `device=usbwin.vxd` | Writes a 9x SYSTEM.INI device line along with other settings (usbwin:MANUAL.md, section 3b; usbwin:src/tools/winsetup.c, 3405-3447). | Detects 9x and can make the DOS safe-list edit. | Windows 95 preparation follows its Plug and Play design, record 0038 and 1210. Windows 3.x enhanced mode follows the 1605h startup structure, roadmap question 143. |
| Device Manager | Stages INF and driver files, then Windows 95 Remove and Refresh uses New Hardware Found. Windows 98/Me use Update Driver and Have Disk (usbwin:README.md, "Installation"; usbwin:MANUAL.md, section 3b). | RDCUINS does not stage the Windows 95 Plug and Play files. | Proposed Windows 95 route, 1210. Windows 98/Me native drivers are outside D20. |
| No arguments | INSTUSB explains its actions and asks before searching (usbwin:MANUAL.md, section 3, "Uninstall"; usbwin:src/tools/winsetup.c, 4569-4578). | RDCUINS goes straight to the search and then offers the Windows list, when applicable. RDCUUNI lists planned changes and asks before applying them. | Document the difference with unattended use, 1203. |
| Installed state and log | Setup prints its actions and selections (usbwin:src/tools/winsetup.c, 4580-4695 and 4744-4890). | Setup prints actions and warnings. RDCUTX.LOG is for recovery. | Proposed read-only report and persistent install log, 1204 and 1205. |

### 1.3 Unattended use and exit codes

Built. `RDCUINS /ALL` skips Windows selection, `/W:windir` fixes the target and `/NOWIN` bypasses selection. The selection of Windows installations is asked only on a console: with redirected input Setup takes every Windows found without asking, and on a console the end of input keeps the whole list. The offer of the start-disk maker still reads input and can start a separate write. Redirection is therefore not a safe substitute for an unattended switch. `/ALL` only answers the Windows selection. `RDCUUNI /Y` skips the change confirmation, with all found Windows or the one named by `/W:`. The reboot key prompt is separate. Setup and the uninstaller refuse to run inside Windows or a task switcher (exit 2), and the exit status 0 of `RDCUINS` says the package was installed, not that the optional start-disk maker succeeded. Refusal and recovery checks still run.

| Exit | Code path in the built programs |
|---|---|
| 0 | Completed, including completion with warnings, help, or nothing to remove. `/REBOOT` can restart before a caller receives a status. |
| 1 | Bad arguments or a failed operation, including incomplete recovery/removal, or declined uninstall confirmation. |
| 2 | Windows or a task switcher is active. |
| 3 | Fatal editor allocation failure (`exit(3)` in `src/installer/rdcuedit.c`). |
| 5 | Installer refusal on a competing driver (`SETUP_CONFLICT` in `src/installer/rdcusetu.c`). |

Found on the way. RDCUUNI's usage synopsis omits `/Y`; its help body and parser include it. The README installer synopsis omits `/COMM`, which the installer accepts.

Proposed (1203). Installer `/Y` (DRAFT) takes every found Windows as `/ALL` does, answers no optional question and stops on ambiguity. Installer `/Q` (DRAFT) suppresses routine output while retaining failures and the exit status. Document the return-code contract for automation, including refusal, ambiguous targets and restart behavior. Put installer options before `/O`.

### 1.4 How settings are changed

Decided (roadmap question 13, task 0.5). Every switch and key a driver reads must be written by the installer AND documented in `docs/using/`. D36 keeps configuration in switches and INI files, apart from the system's own Plug and Play needs.

| Setting | Built path and proposed work |
|---|---|
| RDCUDOS.SYS switches | Built (record 0009, section 4.6). Repeat Setup with `/O` followed by the complete desired switch list; Setup rewrites the line in every eligible menu configuration with that one list (the first old tail is the one kept), so options that differ by menu choice are not kept apart. The supplied tail replaces the previous switches, and omitting `/O` preserves them. Use the installed destination and intended Windows selection again. See `docs/using/dos-driver-switches.md`. Proposed (1222), pair this with the read-only display in 1.5. |
| Windows INI keys | Built for the applicable Windows 3.x boot, load, sound, wheel and communications settings; the DOS safe-list path writes IOS.INI on Windows 9x (records 0009, 0016 and 0035). Each system's instructions identify its own sections and keys. Proposed, close the installer write and documentation gaps for each driver-read setting, including the keys currently changed by hand. |
| RDCUBOOT.CFG | Built (record 0017). Put the optional switch file beside RDCUMKB before making the start disk. The maker copies it and the loader reads it from that disk's root, for example `/DISK:1` to select the first eligible USB disk. It is separate from the CONFIG.SYS line. See `docs/using/dos-boot.md`. |
| RDCUSND.VOL | Built (record 0035, section 5). The DOS driver reads the INI-text mixer settings beside the core. RDCUMIX writes the saved volumes and recording source. Setup's file list can copy a supplied file. See `docs/using/dos-sound.md`. |
| SETTINGS.TXT | Proposed documentation (1217, filename DRAFT for this package). List each switch and key, its default, effect and how Setup writes it. Keep the operating instructions in `docs/using/`; no driver reads SETTINGS.TXT. |

### 1.5 Diagnostics common to all

- Built (record 0002, section 4.10). The DOS driver sends diagnostic output to port E9h by default. `/COM1` sends the running log to the first serial port while the load messages still go to E9h. `/S` mirrors log output to the text screen, `/D` adds detail and driver `/Q` reduces the load-time screen messages. Driver `/Q` belongs after `/O` in Setup.
- Built (records 0012, 0034 and 0043). RDCUTRDO shows loaded status, versions and switches, controllers, the tree and descriptors, input devices, disks, partitions and drive letters. Its log view and export read the resident ring, separate from the early loading messages. RDCUTRFS gives the full-screen DOS tree, details, log and report. See `src/dostools`, `docs/using/dos-tool.md` and `docs/using/usb-tree.md`.
- Decided name, separate record 0047. RDCUSERP.EXE is the port-view tool. Its shipment and install placement follow that record.
- Proposed (1205). `RDCUINS.LOG` (DRAFT) in the installed directory records one line per change. Remove it with the package. `RDCUTX.LOG` continues to be the recovery journal.
- Proposed (1204). `RDCUINS /SHOW` (DRAFT) reports versions, the installed driver line and switches, Windows installations set up, kept originals and journal state. It reads the journal without triggering recovery or changing files.

Found on the way. `docs/using/dos-tool.md` and `docs/using/usb-tree.md` describe RDCUTRFS, but the built installer's `pkgfiles` omits it. Record 0047 adds RDCUSERP.EXE to the package copy list.

### 1.6 Upgrade in place

Built (record 0009, sections 4.1, 4.4 and 4.5). Rerunning Setup at the same destination from a source package stages and swaps the files it finds. It retains the driver's switches when `/O` is omitted and retains the saved baseline for configuration files it still owns. This path has no package version or downgrade check. The current copy list includes RDCUSND.VOL when supplied, so the existing mixer settings require explicit preservation in an upgrade design.

Proposed (1206). A newer Setup upgrades the installed destination using the staged swap, keeps switches, saved settings and the original baselines, and refuses downgrades. Apply the same conflict checks and recovery rules as on first installation. Use the system section for the restart needed to load the new driver.

### 1.7 Uninstall and exact restore

Built (record 0009, section 5; `un_stage` in `src/installer/rdcuedit.c`). RDCUUNI previews the edits, asks unless given `/Y`, stages the resulting configuration, and commits the edits before deleting eligible files. It removes the configuration before the next start; the resident driver stays until restart. The install folder normally comes from CONFIG.SYS, with the guarded default-folder fallback of record 0009, section 5.1. `/K` retains the package. The source package and files still referenced by surviving configuration are protected by the directory and reference checks. A separately made start disk is listed when detected; its undo is RDCUMKB `/U` (record 0017).

| File or item | Byte-exact restore as built | Line or key removal as built |
|---|---|---|
| CONFIG.SYS and AUTOEXEC.BAT | Copy the kept CONFIG.RDU or AUTOEXEC.RDU byte for byte when the reversed text matches the original. This restores original line endings and any DOS end-of-file marker. | Remove RDCU driver lines and installer-owned boot additions, including the applicable MSCDEX arguments and RDCUWAPI invocation. Retain unrelated edits and report a differing backup. |
| SYSTEM.INI, WIN.INI and IOS.INI | Restore the kept original when the reversed text matches it. SYSTEM.INI also checks line endings in the match. Where Setup created the `[SafeList]` section of `IOS.INI`, the empty header can be left, so the file then differs from its original. | Restore saved driver values where still owned, remove this package's keys or list items, and retain unrelated entries. Keep and report the original when it differs. A missing original has its own branch (no restore, lines removed). |
| PROGMAN.INI and the group file | Setup creates no kept original of `PROGMAN.INI`; an existing backup is honored. | The group's line, its number in `[Settings] Order` and the group file are removed by the group cleanup, which is not the byte-exact test above. |
| Copied drivers, utilities and Program Manager group files | The text backup rule applies to configuration files. | Remove package-owned files and group entries when eligible, retaining files still named by surviving configuration. |
| Windows 1.x/2.x binaries and a separately made start disk | Windows binaries are left original under D14. The boot maker has its own saved sector and undo. | RDCUUNI leaves the start disk and Windows 1/2 files in place. |

Found on the way. Record 0009, section 5, describes a match of the reversed lines. The code has the additional SYSTEM.INI line-ending check. The built comparison is against the original after reversing edits.

Proposed (1207), new behavior and task 4.14: the built uninstaller compares the text after its own edits are reversed with the original (record 0009, section 5; `src/installer/rdcuedit.c`), not the live file with what Setup wrote. For shared files, also record the bytes Setup wrote or a fingerprint permitting comparison with the live file. Restore the kept original byte for byte only when the live file still equals the installer-written version. Otherwise reverse only this package's owned lines and keys, report the line-by-line removal and retain the original. Each package uses its own backup extension. Preserve later edits made by another package regardless of install order. A whole original is also not given back where it holds a predecessor's state that a later package has since changed or removed: package B's original can hold package A's lines, so after A is removed B's original is stale. The cases to test are both orders of removal and a rerun of an install after the predecessor was removed; how the recorded bytes advance at an upgrade (4.13) and how a key changed since is kept are part of the task.

### 1.8 Windows files and the no-binary-patching rule

Decided (AGENTS.md and D14). Keep Windows binaries original. Supported configuration edits to text files, copying separate drivers, and the system's ordinary Setup and Plug and Play paths are installation operations.

| USBWIN action read in the installer | RDC disposition |
|---|---|
| Link WINMOU12.DRV into WIN100.BIN or WIN200.BIN and its matching .OVL; link Setup's MOUSE module back during removal (usbwin:src/tools/winsetup.c, 2654-2669 and 3010-3137; usbwin:MANUAL.md, section 3). | Keep the original BIN and OVL and use Windows Setup's Microsoft mouse selection with the DOS mouse service. Bring any OEM mouse alternative to the maintainers under 1208. |
| Edit an existing binary MIDI Mapper configuration MIDIMAP.CFG to select the synthesizer (usbwin:src/tools/winsetup.c, 2399-2547 and 2609 onward; usbwin:MANUAL.md, section 3). | Keep the existing binary file original. Bring any automatic mapper change to the maintainers under question 1208, where it is an edit of a binary data file that `AGENTS.md` does not allow. The user selects the MIDI mapper in Windows' own Control Panel. |
| Change SYSTEM.INI, WIN.INI and IOS.INI or write WININIT.INI, and install separate driver files (usbwin:src/tools/winsetup.c, 3150-3180 and 3405-3640; usbwin:MANUAL.md, sections 3 and 3b). | These are text settings and separate files. Keep originals and account for each applicable edit in the system section and uninstall plan. |

### 1.9 The template of the system sections

Proposed system-section template, in order. (1) What the user runs, including unattended use. (2) What changes, with boot files and load order, INI sections, program groups, paths and system-specific drivers. (3) Restart needs. (4) DOS tool, settings and diagnostics. (5) Upgrade in place. (6) Uninstall and exact restore. (7) Memory footprint guidance from build checks and maps, with unknown figures identified. (8) Built behavior and gaps against USBWIN 1.3. Use "Nothing" where a heading has no operation. Cite section 1.x for common behavior and give each system's differences. User pages use numbered steps with Windows screenshots and fenced DOS screens (1219-1220).

## 2. The release layout of the download

| Reference | System folders | Entry point and shared files |
|---|---|---|
| USBWIN 1.3 | `bin/DOS` (also Windows 1.x and 2.x), `bin/WIN3X`, `bin/WIN9X` (95, 98 and Me together), and `bin/NT` with `2kxp`, `SPLIT` and `OEMDISK` below it | `INSTUSB.EXE` and `UNINUSB.EXE` in DOS. The installer uses the intact tree. Several Windows binaries, including the tree, mouse, wheel and sound front ends, occur in both Windows folders. See usbwin:README.md, "Installation" and "Repository layout"; usbwin:src/bin-layout.txt; usbwin:src/tools/winsetup.c, `own_dir` and install entry. |
| rdc-usb-windows 0.1.9.0 | `95/`, `98-me/` (with `fe/` for first edition), `nt3-4/`, `nt-x86/`, `nt-x64/`, `tools/`, `USBDRV/` (function drivers) | Shipped root contains `INSTALL.BAT`, `INTEGRATE.TXT`, `LICENSE`, `LICENSE-docs.md`, `readme.txt`, `SETTINGS.TXT` and `SHA256.TXT`. The batch entry uses `tools/rdcuinst/` and selects a system payload. See rdc-usb-windows, `releases/0.1.9.0`, root listing, `INSTALL.BAT`, and `readme.txt` folder list. |
| rdc-winhid | Planned (task 8.7, not ticked): `dos/` includes Windows 1.x through 3.x real and standard mode. `win1-3/` is for enhanced mode. Then `95/`, `98-me/`, `nt3-4/`, `nt-x86/`, `nt-x64/` and `tools/`. | Per-Windows-level `SETUP.EXE` (decision 26), `RDCHCF32.EXE` in tools, and root `readme.txt`, `SETTINGS.TXT`, `LICENSE`, `SHA256.TXT`. The early-system folders ship as their code does. See rdc-winhid, roadmap task 8.7. |
| rdc-platform-drivers | Planned family folders (its roadmap, "Release layout", not ticked) `dos/`, `win1-3/`, `95-98-me/`, `nt3-4/`, `nt-x86/`, `nt-x64/` with lowercase driver subfolders. DOS and early Windows payloads are self-contained and both carry `PLATDRV.SYS`. | `PLATINST` and `PLATUNIN` on DOS, 3.x and 9x, manual installation on NT 3.x and 4.0. Root `readme.txt`, `SHA256.TXT`, `LICENSE` and `LICENSE-docs.md`. See rdc-platform-drivers, roadmap "Release layout" and record 0004, section 10. |

**Built here.** The build scripts put binaries in `out/dos` and `out/win`, with separate object and test outputs. `scripts/rdcu-package.py` generates a common hand-over package ID for the DOS and enhanced images. It creates build headers. `scripts/build-win386.py` reads those headers when linking the enhanced images. The release-1 Installation section assumes a single assembled source folder. `RDCUINS` derives that folder from its executable path, tests required files there and stages copies to the installation directory (default `RDCUSB` at the boot drive root). `RDCUDOS.SYS`, `RDCUCORE.BIN` and `RDCUUNI.EXE` are required. Its optional copy list is `RDCUCD.SYS`, `RDCUWAPI.COM`, `RDCUINS.EXE`, `RDCUTRDO.EXE`, `RDCUBNCH.EXE`, `RDCUMKB.EXE`, `RDCUBOOT.BIN`, `RDCUMOUS.DRV`, `RDCUWHL.EXE`, `RDCUGRP.EXE`, `RDCUSND.DRV`, `RDCUBEEP.DRV`, `RDCUMIX.EXE`, `RDCUATST.EXE`, `RDCUCAM.EXE`, `RDCUSND.VOL` and `RDCUSB.TXT`, where supplied. The Windows setup can then copy mouse and sound drivers into the appropriate Windows `SYSTEM` directory. The separate `/COMM` path stages `RDCUCOMM.DRV` and `RDCUCSV.EXE` straight from the source folder into `SYSTEM` (record 0016, step 7g and section 14.14). See `scripts/build.ps1`, `scripts/build.sh`, `src/installer/rdcusetu.c` (`pkgfiles`, `setup_install`, `windows_comm_install`) and `docs/using/release-notes.md`, "Installing".

**Found on the way.** The release notes list `RDCUTR16.EXE` and `OEMSETUP.INF` as package contents. Neither is in the current installer copy list. `OEMSETUP.INF` is staged by the builds for Windows Setup (record 0006, section 11). The list also omits both enhanced-mode images and the later `RDCUTR12.EXE` and `RDCUTRFS.EXE` (record 0043). The release notes describe release 1 while `releases/README.md` records no published release contents.

**Proposed release 2 tree.** Archive name `rdc-usb-dos-2.zip` and single top folder `rdc-usb-dos-2/` are DRAFT. Entries name the intended payloads and their existing or recorded filenames. Sound and camera entries follow the Phase 8 and 9 task scope and ship with the corresponding completed support. The Windows 95 entries are Phase 11 payload names from `docs/names.md` and record 0038. The 95 mouse INF must reference the Phase 11 replacement image, shown under its current mouse name pending confirmation of that build's output. `RDCUW30.386` is the existing DRAFT name in record 0010.

```text
rdc-usb-dos-2/
  readme.txt
  SETTINGS.TXT
  LICENSE
  LICENSE-docs.md
  LICENSE-core.txt
  NOTICE.TXT
  SHA256.TXT
  dos/
    RDCUINS.EXE
    RDCUUNI.EXE
    RDCUDOS.SYS
    RDCUCORE.BIN
    RDCUCD.SYS
    RDCUWAPI.COM
    RDCUMKB.EXE
    RDCUBOOT.BIN
    RDCUTRDO.EXE
    RDCUTRFS.EXE
    RDCUBNCH.EXE
    RDCUSERP.EXE
    RDCUMOUS.DRV
    RDCUWHL.EXE
    RDCUTR16.EXE
    RDCUTR12.EXE
    RDCUGRP.EXE
    OEMSETUP.INF
    RDCUSND.DRV
    RDCUBEEP.DRV
    RDCUMIX.EXE
    RDCUATST.EXE
    RDCUCAM.EXE
    RDCUXFER.EXE
    RDCUCOMM.DRV
    RDCUSB.TXT
  win1-3/
    RDCUENH.386
    RDCUW30.386
  95/   (the later Phase 11 release)
    RDCU95.VXD   (the later Phase 11 release)
    RDCUPORT.PDR
    RDCUMOUS.DRV
    RDCUICON.DLL
    RDCUUSB.INF
    RDCUDSK.INF
    RDCUHID.INF
    RDCUSND.INF
    RDCUCAM.INF
    RDCUSYS.INF
    RDCUKBD.INF
    RDCUMOUS.INF
  tools/
    RDCUQUAL.EXE
    RDCUQUAL.TXT
```

**Proposed allocation.** Keep the DOS programs and all Windows 1.x through 3.x real and standard payloads in `dos/` (1201a). `RDCUTR12.EXE` is a Windows 1.x/2.x application. D14 gives those systems the DOS INT 33h mouse interface, so there is no `RDCUMO12.DRV` in the download. The boot-sector image `RDCUBS.BIN` is embedded in the maker (record 0017). Mixer settings `RDCUSND.VOL` are normally created by `RDCUMIX.EXE` (record 0035). Add the Trees and the port-view program to the installed copy list, with Windows Setup's mouse INF available with its mouse payload. `win1-3/` adds just the enhanced-mode images, which Setup stages beside the installed DOS driver. Both images must be from the matching DOS/Win386 build. Use the launch configuration selector of record 0010, section 19.1. Setup writes the Windows 3.1x selection first, with the Windows 3.0 selection subject to that record's clock and stall gate. `95/` supplies the VxD, IOS port driver, replacement mouse front end, class icons and PnP INF files. `tools/` holds the developer tools the installer leaves in the extracted download (1218a). D17, D18 and the decision on question 4 put the core checkout's RDCUQUAL in this download.

**Proposed layout and lookup.** Prefer 1200a to a flat download. Keep USBWIN's relative discovery within one extracted archive, with the RDC per-system folder names. USBWIN's all-systems tree duplicates shared front ends and groups three 9x systems with different RDC USB stacks. D19-D21 give this package the monolithic Windows 95 VxD and give Windows 98 and Me to rdc-usb-windows. The dedicated `95/` folder identifies the PnP payload for this VxD, separately from the WDM payloads in the other download. Under 1202a, resolve `dos/` from the actual `RDCUINS.EXE` path, then resolve `../win1-3/` and `../95/` from it, independent of the working directory. Validate the selected payload before staging any changes, including a matching DOS/enhanced set. If a selected sibling is missing, identify it and ask the user to extract the whole archive again (message wording DRAFT). A DOS-only install needs its DOS payload. Under 1202b, the user would have to combine the files by hand and distinguish same-named payloads. Keep the DOS copy list in `dos/` and give the selected sibling payloads explicit staging destinations.

**Proposed texts and hashes.** Prefer 1217a. `readme.txt` is the short entry guide. `SETTINGS.TXT` documents all switches and keys, with Setup writing settings as decided in question 13. `dos/RDCUSB.TXT` is the single full text manual and the Program Manager Read Me target. `SHA256.TXT` lists the SHA-256 of every other shipped file by archive-relative path, including the texts and notices. The root carries the GPL and documentation licence texts (D24), rdc-usb-core's unmodified MPL 2.0 licence and a notice identifying its repository and built commit (D42), and the function core's repository and built commit (question 60). `LICENSE-core.txt` and `NOTICE.TXT` are DRAFT filenames.

## 3. The systems

One section for each system, each with the headings of section 1.9, in the order MS-DOS and FreeDOS, the USB start disk, DOS 7 and the DOS boxes of Windows 9x, Windows 1.x and 2.x, Windows 3.x in real and standard mode, Windows 3.x in 386 enhanced mode, Windows 95. A statement is built (task or record named), decided (D or question named) or proposed.

### 3.1 MS-DOS and FreeDOS

**Status: Proposed.** Decided scope (D9, D15, D20, roadmap "The systems of parity"): MS-DOS 5.0 through 6.22 (5.x and 6.x), 7.0, 7.1 and 8.0, and FreeDOS 1.x, on a 386 or later with PCI and XMS. Built (task 3.3): FAT12 and FAT16 across this range, FAT32 on MS-DOS 7.1, 8.0 and FreeDOS. See section 3.3 for DOS with Windows 9x installed.

#### What the user runs

Built (record 0009, task 4.2): exit Windows and run `RDCUINS.EXE` from the unpacked DOS package. An optional directory overrides `\RDCUSB` on the start drive. Use `/NOWIN` for DOS only, `/W:windir` for a particular Windows installation, `/ALL` to select every installation found, `/WAPI` for the compatibility interface, and `/?` for usage. Put `/O` and the complete driver switch list last. `/ALL` answers the Windows selection only. The offer to make USB start media still asks (section 3.2). Decided (D12): Setup refuses known competing DOS USB drivers before changes, with exit code 5. It scans `CONFIG.SYS`, `FDCONFIG.SYS` and direct `CHAIN` targets. Remove the other driver with its uninstaller first. (Record 0009 and `src/installer/rdcusetu.c`.)

Proposed (questions 1203, 1204 and 1205): DRAFT `/Y` selects all found Windows installations, stops on ambiguity and suppresses prompts, with documented exit codes. DRAFT `/Q` quiets Setup. DRAFT `/SHOW` reports the installed versions, actual driver line and switches, Windows installations set up, saved originals and journal state without editing. DRAFT `RDCUINS.LOG` records one line per change in the install directory and is removed with the package files.

#### What changes

Built (record 0009, sections 4.1, 4.2 and 4.10, records 0007 and 0011): Setup copies `RDCUDOS.SYS`, the matching `RDCUCORE.BIN`, the packaged utilities and optional companions. In each eligible `CONFIG.SYS` menu configuration, load HIMEM or HIMEMX before EMM386 or JEMM386, or use the combined JEMMEX, QEMM or 386MAX setup as applicable. Keep VCPI available when a manager puts DOS in V86 mode. Place `DEVICE=<install-dir>\RDCUDOS.SYS` after the memory managers and all other block drivers that allocate drive letters. A menu choice without XMS gets no driver line. For FreeDOS using `FDCONFIG.SYS` or chaining to a separate file, add the device line manually in the configuration actually loaded.

Built (record 0011 and `docs/using/dos-cd-drives.md`): put `DEVICE=<install-dir>\RDCUCD.SYS` immediately after the DOS driver when using USB CD/DVD. In `AUTOEXEC.BAT`, use MSCDEX with `/D:RDCUCD01 /L:F`, or in the FreeDOS startup batch file (possibly `FDAUTO.BAT`), use `SHSUCDX.COM /D:RDCUCD01,F`. `F` is an example. Choose a letter after all USB disk slots (normally two, or `/R:n`, with enough for the partitions present at boot). Set `LASTDRIVE` high enough for all CD units. Setup can add `LASTDRIVE=Z` where absent and add or amend MSCDEX where available, preserving an existing letter choice and warning of a conflict. Enter the SHSUCDX command by hand.

Built (records 0007 and 0009): with `/WAPI`, Setup places `<install-dir>\RDCUWAPI.COM` before the first command in `AUTOEXEC.BAT`, or repoints an existing invocation. Programs using the RDC interface directly can run without it. For DOS-only Setup, changes to `SYSTEM.INI`, `WIN.INI`, Program Manager and `IOS.INI`: Nothing.

Found on the way: `docs/using/dos-cd-drives.md` describes automatic CD setup as MS-DOS only. `src/installer/rdcusetu.c` edits `CONFIG.SYS` and looks for MSCDEX on its non-9x path without a FreeDOS-specific guard there. Conflict detection covers `FDCONFIG.SYS` and direct `CHAIN` targets, but those edits target `CONFIG.SYS` and `AUTOEXEC.BAT` only.

#### Restart needs

Built (record 0009): restart after install, a startup switch change, file replacement or removal so DOS processes the new device and batch lines. `RDCUUNI /REBOOT` requests the restart.

#### The DOS tool and how settings are changed

Built (record 0012, task 4.1, records 0036 and 0043): `RDCUTRDO` gives status, active switches, pool free space, controllers, disks, letters and the populated tree. `/T` includes empty ports, `/D id` decodes descriptors, `/H` lists controllers and BIOS disks, `/I` shows input, `/P` shows partitions and `/U` shows drive letters. `/L` prints the resident log and `/X` exports it with counters. Redirect either to a file if needed. `/B` queries Thunderbolt/USB4 where supported, and `/C` is the client syntax of the camera interface: the driver answers that no camera is available until its video core is built (`src/common/rdcuapi.c`). `/E id` or `/E d:` flushes and stops eligible USB storage for removal. `RDCUTRFS.EXE` provides the full-screen tree. See `docs/using/dos-tool.md`.

Built (record 0009): run `RDCUINS /NOWIN /O switches...` against the same installation to replace the startup switch list. Omit `/O` to preserve it. Use the relevant `CONFIG.SYS` line on a manually configured FreeDOS boot. Proposed (question 1222): document the existing `/O` path with DRAFT `/SHOW` to inspect the saved line. No DOS settings INI is needed. See `docs/using/dos-driver-switches.md`.

#### Upgrade in place

Built (record 0009, sections 4.4 and 4.5): rerunning Setup stages the package files and swaps them with journal recovery, then edits configuration files individually. It keeps the first saved originals and the existing driver switches unless `/O` is supplied. A failure in a later configuration edit can leave earlier edits in place. Proposed (question 1206): make the newer-over-older workflow explicit and detect and refuse downgrades before replacement.

#### Uninstall and exact restore

The restore rule of section 1.7 governs here: a whole original is given back only where the live file equals what Setup wrote and no predecessor's state is replayed; where either test cannot be made, or fails, only this installer's lines and keys are removed.

Built (record 0009, section 5): run `RDCUUNI` in DOS. `/Y` accepts the listed changes, `/K` leaves package files installed while undoing configuration edits, and `/REBOOT` restarts afterwards. Setup saves the original once as `.RDU` (for example `CONFIG.RDU` and `AUTOEXEC.RDU`), analogous to USBWIN's `.WNU`. The uninstaller strips RDC device and compatibility lines and CD additions, then restores the original bytes when the remaining text matches the saved original, preserving other edits line by line. Remove manually added FreeDOS or chained configuration and startup lines by hand. Proposed (question 1207): explicitly verify the installed state for byte-exact restoration, otherwise remove only the package's own lines and keys and report that outcome. Each package keeps its own backup extension. Decided (AGENTS.md): preserve original system binaries. (usbwin:MANUAL.md, section 3, lines 240-255.)

#### Memory footprint guidance

Built (record 0002, sections 2 and 7): the DOS shell is resident in conventional memory or a suitable UMB with `DEVICEHIGH`. With FreeDOS and JEMM386, use `DEVICE` if a BIOS-numbered USB disk is present at boot. High loading can make BIOS reads into the driver's memory fail and can leave the boot disk's controllers to the BIOS or prevent installation. The locked XMS pool defaults to 3840 KB, independently of the shell's location. `/POOL:n` selects 3840 to 6720 KB in 4 KB steps. The core and tables also use XMS. Proposed (question 1221): use the shipped build's size check and assembly or link map, reconcile the shell's selected resident end (`res_end`, reported at INIT) with the DOS memory listing, and report conventional and UMB bytes, optional residents and XMS separately. Print the applicable build figure at Setup completion. The current per-configuration resident and UMB byte counts are unknown here. The on-disk SYS file size includes initialization code.

#### What exists today, and the gaps against USBWIN 1.3

Built: DOS Setup, removal, CD integration and the DOS reports (tasks 4.1 and 4.2, records 0009 and 0011). USBWIN likewise preserves old options absent `/O` and keeps one original. Its DOS tool also offers `/LU`; `RDCUTRDO` has no operation of that name (it reads any switch beginning `/L` as the log) and the log is shown by `/L` and saved by `/X`. Proposed task: document the DOS view differences in numbered steps with DOS screen excerpts. Proposed Setup and memory tasks are in the Gaps table. (usbwin:MANUAL.md, section 3 and the DOS tool options.)

### 3.2 Booting from USB

**Status: Proposed.** Built scope (Phase 15, record 0017): start DOS from a bootable USB disk using a BIOS-startable floppy or primary partition when firmware cannot boot the USB disk itself.

#### What the user runs

Built (task 15.5): from DOS run `RDCUMKB d:` for the start medium, `RDCUMKB d: /Y` to accept the listed writes, and `RDCUMKB /?` for usage. Use a formatted FAT12 floppy large enough for the files (1.44 MB for the documented package), or an eligible primary FAT12 or FAT16 partition other than the running DOS start partition. The target and USB boot disk require 512-byte sectors. At the end of Setup, `RDCUINS` offers to make the medium, asks which drive and launches the maker without `/Y`. Proposed (question 1203): unattended package setup leaves the separate boot-sector operation to an explicitly targeted maker invocation.

#### What changes

Built (tasks 15.2 to 15.5): the maker copies and compares `RDCUBOOT.BIN`, `RDCUCORE.BIN` and optional `RDCUBOOT.CFG` in the target root, saves the start sector in `RDCUBOOT.SAV`, and writes and verifies the new sector around the BPB. Formatting, installing DOS on the USB disk and selecting a bootable partition are separate preparations. The maker leaves the partition table and USB disk alone. The BIOS boots the start medium. The loader starts the core, serves the USB boot disk via INT 13h as drive `80h`, and shifts the BIOS hard disks behind it. At INIT, `RDCUDOS.SYS` stops the loader's controller service, starts its own and takes over `80h`. If takeover fails, the driver attempts to restart the loader. The loader stays in the INT 13h chain to translate the other BIOS disk numbers. CONFIG startup is as section 3.1, with the order HIMEM or HIMEMX, then `RDCUDOS.SYS`, and no V86 manager (`dos-boot.md`). AUTOEXEC and Windows INI or group changes specific to the maker: Nothing. (Record 0017, sections 10.2 to 10.5 and 10.7.)

#### Restart needs

Built (records 0017 and 0019): restart with the USB disk attached and choose the prepared medium in BIOS boot order or a boot manager. After DOS takes over, at Ctrl+Alt+Del or INT 19h that the driver sees, it flushes disk caches, stops the controllers and hands them back to the BIOS before restart. A reset the driver cannot see bypasses that sequence.

#### The DOS tool and how settings are changed

Built (record 0017): before DOS, set optional `RDCUBOOT.CFG` in the start medium's root. `/DISK:n` chooses the disk, otherwise the first with a boot signature is selected. `/WAIT:s` changes the 15-second discovery wait. `/S`, `/D` and `/COM1` control early diagnostics. Controller exclusions `/NOUHCI`, `/NOOHCI`, `/NOEHCI` and `/NOXHCI` apply to this stage, and `/NOROUTE` leaves Intel xHCI port routing as found. Use the loader's screen and log for early failures and `RDCUTRDO /H`, `/U` and `/L` after the DOS driver loads. A USB keyboard on a controller taken by the loader is unavailable before `RDCUDOS.SYS`, including at the DOS boot menu. Use PS/2, or keep a separate keyboard controller with BIOS legacy support excluded at both stages. For DOS-side switch changes, use section 3.1. (`docs/using/dos-boot.md`, "Limits".)

#### Upgrade in place

Built (task 15.5): rerun the maker from the updated package to refresh the matching loader and core. On an existing RDCUBOOT medium the original sector stays saved once. Check the medium's optional configuration before refreshing it because a supplied `RDCUBOOT.CFG` is copied again. Treat the DOS package upgrade and the start-medium update as separate operations.

#### Uninstall and exact restore

The restore rule of section 1.7 governs here: a whole original is given back only where the live file equals what Setup wrote and no predecessor's state is replayed; where either test cannot be made, or fails, only this installer's lines and keys are removed.

Built (record 0017, section 10.7): run `RDCUMKB d: /U` from the folder used to make the disk, before removing the package. It restores the saved sector byte for byte if the present sector is still RDCUBOOT's and removes the loader, core and unchanged copied configuration, with `RDCUBOOT.SAV` deleted last. An edited configuration is kept. If running from the target root, the maker keeps its source files there. `RDCUUNI` reports marked local fixed drives and leaves the media for the maker to undo. DOS configuration restore is as section 3.1. (`docs/using/dos-boot.md`, "The installer's offer" and "Running the maker".)

#### Memory footprint guidance

Built (tasks 15.2 and 15.6): the loader hides conventional and extended memory from DOS and retains both after takeover. `docs/using/dos-boot.md` estimates about 11 to 14 KB conventional and about 5 MB extended for the loader, including its VCPI page in the conventional figure. The DOS driver then allocates its own XMS block. `/NOHIDE` exposes memory still in use and can allow DOS to overwrite it. Proposed (question 1221): report build-specific loader and DOS resident figures separately, using the image header, build map and the loader's reported reservation. Exact release figures are unknown here.

#### What exists today, and the gaps against USBWIN 1.3

Built (tasks 15.2 to 15.8): the floppy or partition bootstrap and INT 13h disk service are counterparts to `UWBOOT.COM`, `UWBOOT.BIN` and `USBWCORE.BIN`. USBWIN's `uwbootin.asm` is its maker, `uwbootbs.asm` its start sector and `uwboot.asm` its loader. RDC uses a separate maker with `/U` and a saved sector, and the loader's V86 calls can use the active manager's VCPI server. USBWIN 1.3 documents real-mode loader calls. A manager with VCPI disabled cannot serve the RDC loader's V86 path. The order for this release is HIMEM or HIMEMX, then `RDCUDOS.SYS`, with no V86 memory manager: `docs/using/dos-boot.md` keeps the VCPI path out of the instructions on purpose until reading 15.6-R. (usbwin:src/dos/uwbootin.asm, maker header, usbwin:src/dos/uwbootbs.asm and usbwin:src/dos/uwboot.asm, loader entry, usbwin:MANUAL.md, section 3d "Machines whose BIOS cannot boot from USB: UWBOOT".)

Built (task 15.7): Windows 3.x real or standard mode can use the disk once `RDCUDOS.SYS` serves it. Enhanced mode from that disk is release 2 Phase 7 scope (D62, record 0010). The DOS hand-over currently refuses a start that would lose the boot disk. Windows 95 boot from such a disk depends on Phase 11's boot-disk work (record 0038, section 4). Related decisions by name: rdc-usb-windows, "Boot from USB" (Setup driver media and installed-system conversion).

### 3.3 MS-DOS mode and DOS boxes under Windows 95, 98 and Me

**Status: Proposed.** Decided (D13, D20 to D22, questions 5 and 7): the DOS package serves DOS 7.0, 7.1 or 8.0 before Windows and in real MS-DOS mode where available. The Windows USB driver owns controllers and enumerates devices afresh once Windows starts. On Windows 95 select one Windows USB stack. Windows 98 and Me use the separate rdc-usb-windows package for Windows-side RDC USB support.

#### What the user runs

Built (record 0009): from DOS, run `RDCUINS /DOS` to request the driver line on a Windows 95, 98 or Me installation. `/NOWIN /DOS` still requests the IOS safe-list change. The remaining Setup options are as section 3.1. Proposed (question 1211, task 4.22): add a DRAFT Setup notice that Me's own startup does not load the line and has no Restart in MS-DOS mode. Built: Setup writes the line into the boot drive's `CONFIG.SYS`, which is not the `CONFIG.SYS` of a start floppy; the guide gives separate steps for putting the driver on the start disk that MS-DOS 8.0 is started from. The safe-list and `CONFIG.SYS` edits apply where `MSDOS.SYS` of the boot drive names a Windows directory with `SYSTEM\VMM32.VXD`; an absent `IOS.INI` is skipped, and with no XMS driver or no place for the line `CONFIG.SYS` is left alone before the separate `IOS.INI` edit. Found on the way: the common Setup path writes the line with `/DOS` and prints generic restart guidance, without a Me-specific notice. (`src/installer/rdcusetu.c`, `setup_install`.)

Proposed installation sequence for 98/Me: set up the DOS side in real DOS first, then install the Windows package from Windows using its release instructions (`INSTALL.BAT`, with the `98-me` driver files). The two installation steps configure different startup paths. (rdc-usb-windows, release 0.1.9.0, `readme.txt` and `INSTALL.BAT`.)

#### What changes

Decided (questions 136 and 655), built (record 0009): Setup leaves `CONFIG.SYS` alone without `/DOS`. With it, startup device order is as section 3.1 and Windows' `IOS.INI` gets `RDCUDOS.SYS` under `[SafeList]`. This tells IOS to retain Windows disk access and avoids the associated compatibility-mode warning. It does not supply Windows USB drives. Setup leaves MSCDEX and `RDCUWAPI.COM` out of `AUTOEXEC.BAT` on these machines. Load them in the real-DOS startup path as needed, for example MSCDEX with `/D:RDCUCD01` in `DOSSTART.BAT` on Windows with MS-DOS mode. Windows INI and Program Manager edits for the DOS-only route beyond `IOS.INI`: Nothing.

#### Restart needs

Built (task 3.8, record 0002, sections 4.16, 4.28 and 4.35): restart for startup edits. On Windows start, INT 2Fh `1605h` closes the DOS service path, flushes disks, stops the controllers and hands back those whose stop was in time (record 0002, section 4.35; the BIOS's keyboard service is not guaranteed). A boot disk served by the driver stops the start of Windows (`dos-driver-limits.md`). Decided (question 7, record 0038, section 4): the Windows 95 VxD starts its own controllers afresh. Each Windows driver uses its own state. Found on the way: `dos-driver-limits.md` says the DOS driver does not give the controllers back to the BIOS at Windows start. Record 0002, section 4.35, records the built BIOS hand-back at the stop. The safe list itself has no role in controller ownership. When Windows returns to DOS with `1606h`, the DOS driver starts fresh and rediscovers devices. On restart from Windows there is no return to the old DOS session.

#### The DOS tool and how settings are changed

Built (records 0002 and 0012): use section 3.1 from real DOS. In a Windows DOS box, the DOS driver's USB disk slots are empty while Windows owns the controllers. The box sees the drive letters Windows mounts and exposes, including any USB volumes mounted by the Windows stack. Windows supplies its keyboard and mouse input to the box. `RDCUTRDO` reports that the DOS driver is away (exit 2 for unavailable requests), or absent if it was never loaded. Change DOS switches via `/O` with `/DOS` as needed, and use the Windows package's controls for its drivers. (`docs/using/dos-driver-limits.md`, "Windows started from DOS", `docs/using/dos-tool.md`, "In Windows".)

USBWIN 1.3 lists MS-DOS mode and DOS boxes in its README and names keyboard, mouse and disks in MANUAL section 3b. It also says that the DOS drive letters are hidden at Windows start and the Windows VxD and port driver take over the disks. `/DOSDISK` is accepted there for compatibility and has no effect. Built here: normal DOS storage gets drive letters without `/DOSDISK` and there is no corresponding switch. `/DOS` controls whether Setup writes the startup line on these systems. (usbwin:README.md, system support table, usbwin:MANUAL.md, section 3b "The DOS driver on Windows 9x" and "Options", `docs/using/dos-driver-switches.md`.)

#### Upgrade in place

Built: use the same directory and `/DOS` to update the DOS route as in section 3.1. Update the Windows driver separately through its own package. Proposed (question 1206): retain the startup switches and originals and refuse a DOS package downgrade.

#### Uninstall and exact restore

The restore rule of section 1.7 governs here: a whole original is given back only where the live file equals what Setup wrote and no predecessor's state is replayed; where either test cannot be made, or fails, only this installer's lines and keys are removed.

Built (record 0009): run `RDCUUNI` from DOS as in section 3.1. It removes the RDC startup entries and the `RDCUDOS.SYS` entry in `IOS.INI`'s `[SafeList]`, restoring `IOS.RDU` byte for byte where the remaining text matches. The separate Windows stack has its own uninstaller. Proposed (question 1207): apply the conditional restore rule from section 3.1 when other packages have edited the same files.

#### Memory footprint guidance

Built (record 0002): the real DOS allocation is as in section 3.1. A DOS box does not start a separate USB core or take another XMS pool. The originally loaded DOS shell and XMS allocation stay with the parked DOS driver. Proposed (question 1221): report the DOS footprint and the amount visible in a Windows DOS box separately. Per-system DOS box byte counts are unknown here.

#### What exists today, and the gaps against USBWIN 1.3

Built: the DOS hand-over, `/DOS` gate and safe-list editing (task 3.8, records 0002 and 0009). Proposed task: document Windows-owned letters and input, the DOS/Windows installation sequence and the Me startup limitation in numbered steps with screenshots for Windows steps (question 1211). Record 0038, section 10, scopes full DOS-tool requests in a Windows 95 DOS session to later Windows-side work. Proposed task: document the diagnostics available in each environment.

### 3.4 Windows 1.x and 2.x

Windows 1.0x, 2.03 and 2.1x in real mode. Windows/386 2.x is outside scope (D15). New work in this section is Proposed.

#### What the user runs

Built (record 0009, sections 4.6-4.7). Exit Windows and run `RDCUINS` at the DOS prompt. Select the numbered Windows entry or use `/W:windir` for one installation, `/ALL` for all detected installations or `/NOWIN` for DOS only. `/ALL` skips the selection prompt; the prompt is asked only on a console, and with redirected input Setup takes all entries. Setup refuses a known competing DOS USB driver (D12). To start the USB Tree on Windows 1.0x under MS-DOS 5.0 or later, load `SETVER.EXE` and give `WIN100.BIN` its version-table entry (`docs/using/usb-tree.md`); this is a user step, not a Windows file changed by Setup. In Windows' own Setup select a Microsoft mouse, for example the Microsoft Mouse (Bus or Serial) entry in the configurations described in issue 0003. Run `WIN` after restarting DOS.

Proposed (question 1203). DRAFT `RDCUINS /Y` takes all detected installations without questions and stops on ambiguity. DRAFT `/Q` quiets Setup, with documented exit codes. This Setup switch is distinct from the DOS driver's `/Q` passed after `/O`.

#### What changes

Built (record 0009, sections 4.7 and 4.10, and task 5.4). Setup lists Windows 1.0x and 2.x as served by the DOS driver and lists Windows/386 as outside scope. The common DOS installation writes `RDCUDOS.SYS` after the XMS driver, other memory managers and block drivers. Its optional CD and `/WAPI` edits to `AUTOEXEC.BAT` are the same as for DOS. The DOS driver serves the USB keyboard, disks as DOS drive letters and the INT 33h mouse interface. Windows 2.03's own pointer takes motion through the BIOS pointing-device path (record 0003, sections 6.4 and 6.6).

Nothing in Windows is written (decided, D14): no startup file, linked mouse module, INI edit or program group. Built (record 0043, section 3). Start `RDCUTR12.EXE` from MS-DOS Executive by navigating to the folder containing it and opening the file. The package can place the executable in a DOS-side tools or installation folder. Proposed: add the executable to Setup's copy and removal list outside the Windows tree. The current `pkgfiles` in `src/installer/rdcusetu.c` omits it. There is no Program Manager on these systems.

#### Restart needs

Built (records 0009 and 0019). Exit Windows before installing, changing the DOS driver's startup line or removing it. Restart DOS to load the new line or release the removed driver. Start `WIN` again. Open the USB Tree from MS-DOS Executive after Windows starts.

#### The DOS tool and how settings are changed

Built (records 0012, 0043 and 0009, section 4.6). At the DOS prompt run `RDCUTRDO /T` for the tree, `/D id` for descriptors or `/L` for the driver log. The Windows Tree also shows disks, descriptors and the log, saves a report and offers safe removal. Use `RDCUINS /O switches...` to replace the startup switches, including `/SPEED:n` for pointer speed at boot (question 1222). The wheel issues cursor keys (task 5.3). There are no Windows wheel-helper settings in this path.

Proposed (questions 1204-1205). DRAFT `RDCUINS /SHOW` reports versions, the DOS line and switches, detected installation state, kept originals and journal state without writing. DRAFT `RDCUINS.LOG` records one line per install change and is removed with the package. The DOS tool's driver log serves runtime diagnosis.

#### Upgrade in place

Built (record 0009, sections 4.4-4.6). Rerunning Setup uses staged replacement and keeps the existing switches unless `/O` is supplied. Kept originals are retained for the existing installation. Proposed (question 1206). Define and verify a version-aware staged upgrade that keeps the originals and the switches and refuses a downgrade.

#### Uninstall and exact restore

The restore rule of section 1.7 governs here: a whole original is given back only where the live file equals what Setup wrote and no predecessor's state is replayed; where either test cannot be made, or fails, only this installer's lines and keys are removed.

Built (record 0009, section 5). Exit Windows and run `RDCUUNI` from DOS. Check its list, confirm and restart. Nothing in Windows is restored because Setup wrote nothing there (D14). The common DOS edits are reversed. If the resulting lines match a kept `.RDU` original, the uninstaller restores it byte for byte. Otherwise the edited file and the original are kept. The restore rule is section 1.7's.

#### Memory footprint guidance

Built layout (records 0002, section 2, and 0043, section 3). Windows and its applications run in real-mode memory. The DOS resident driver occupies conventional memory or a UMB where `DEVICEHIGH` is usable, and the core and pool use XMS. The Tree uses real-mode global memory while open, including its request buffer. Proposed (question 1221). Publish the current build's resident byte count from its resident boundary and build check, use the map and configured XMS pool for the separate memory entries, and measure free conventional memory and actual UMB use at startup. Print the footprint at the end of Setup. Record the Tree's measured additional cost separately. Current per-system figures are unknown here. An enhanced-mode Windows DOS box is inapplicable.

#### What exists today, and the gaps against USBWIN 1.3

Built (tasks 5.1-5.5). Windows 1.04 draws no pointer with the recorded mouse choice. Windows 2.03 followed only a USB mouse plugged in after the BIOS's search with the packet change in record 0003, section 6.4. Later, the BIOS pointing-device answers in section 6.6 also let the pointer follow a boot-present USB mouse in the recorded configurations. Other 2.x releases need their own evidence. DOS applications can use INT 33h. The wheel acts as cursor keys.

Found on the way: issue 0003 and the packet test record describe the section 6.4 limit. Task 5.2 and `docs/testing/dos-host-bios-pointing-device.md` record the later section 6.6 result behind `docs/using/win12-mouse.md`'s boot-present claim. Keep the two results tied to their respective driver paths.

USBWIN 1.3 lists keyboard, DOS drive letters, mouse and cursor-key scrolling on these systems. When Setup chose no mouse, INSTUSB replaces the stub MOUSE module by linking `WINMOU12.DRV` into `WIN100.BIN` or `WIN200.BIN` and the corresponding `.OVL`. It saves the original BIN and OVL as `WIN?00.WUB` and `WIN?00.WUO`. UNINUSB links the saved MOUSE module back. A mouse chosen in Setup is kept, with USB motion reaching the PS/2 driver through the 8042 path. The linked module gets USB input from `USBWIN.SYS` and PS/2 input through the 8042. Sources: usbwin:README.md, Supported systems. usbwin:MANUAL.md, 3. Installation, lines 231-257 (Windows 1.0x / 2.x and Uninstall). usbwin:src/tools/winsetup.c, lines 3099-3137 and 3283-3300.

Proposed (question 1208). (a) Keep D14 and every Windows file: the user picks a Microsoft mouse in Windows Setup; DOS programs use INT 33h; Windows 2.03's own pointer reads the BIOS pointing-device packets (record 0003, section 6.4 and 6.6), not INT 33h; Windows 1.04 draws no pointer in the recorded configuration; the MIDI mapper is chosen in Control Panel. This is the recommended parity exception. (b) Is a request to amend D14, not an option inside it: an opt-in mouse module through Windows Setup's OEM selection with the original kept and restored, which rewrites Windows files; the edit of the binary `MIDIMAP.CFG` stays out under the no-binary-patching rule in either option.

Decided in rdc-winhid (record 0001, section 7.7, point 3, and decision 18). When rdc-usb-dos is present it owns INT 33h, and rdc-winhid installs `RDCMO12.DRV` only when rdc-usb-dos is absent. The shared pointer-source registration remains contract work.

Proposed user guide skeleton (questions 1219-1220, DRAFT image names under `docs/using/images`). Use numbered steps on the Windows 1/2 page and assemble its text into `RDCUSB.TXT` within the 48,000-byte manual budget.

1. Exit Windows, run Setup and choose the detected installation. Show the DOS prompt and selection as fenced text.
2. Restart DOS and use Windows Setup's Microsoft mouse choice. Show the DOS Setup screen as fenced text. Start `WIN`; show the Executive and its drive letters in `win12-executive.png`.
3. Open the Tree from MS-DOS Executive and inspect a device. Show the selected executable in `win12-open-tree.png` and the device view in `win12-usb-tree.png`. Describe the wheel as cursor keys and state the pointer limits.
4. Exit Windows, rerun the newer installer or change switches with `/O`, and restart. Show the DOS commands as fenced text.
5. Exit Windows, run `RDCUUNI`, confirm and restart. Show its DOS change list as fenced text.

### 3.5 Windows 3.x in real and standard mode

Windows 3.0 real and standard mode and Windows 3.1 standard mode. Windows for Workgroups 3.11 starts in enhanced mode only (record 0009, section 4.7). New work in this section is Proposed.

#### What the user runs

Built (records 0009, sections 4.6-4.8, and 0016). Exit Windows and run `RDCUINS /STD` in DOS. Use `/W:windir` to target a particular real or standard installation. Add `/COMM` to opt into the communications driver. Selection and unattended use are as section 3.4 (question 1203). The built Setup uses an explicit `/STD` for mouse and wheel before Phase 7 integration and does not infer the intended mode from `AUTOEXEC.BAT` (decided, questions 109 and 133). Proposed (question 1209). Once Phase 7 installs the mouse driver for every Windows 3.x, drop `/STD` (decided, question 1209: no DOS release is published and no script depends on it). Keep sound eligibility tied to the supported Windows version and mode.

Built alternative for mouse setup (record 0006, section 11). In the Windows directory run Windows' `SETUP` from DOS, select the mouse line and the manufacturer disk entry, supply the folder with `OEMSETUP.INF` and `RDCUMOUS.DRV`, choose the RDC mouse and accept. Windows 3.0 asks for the folder again when copying. Set up the wheel helper separately on this route.

#### What changes

Built (records 0009, 0006, 0016, 0035 and 0036). The common DOS startup edits are as section 3.4. `RDCUDOS.SYS` keeps serving USB while Windows runs in real or standard mode (task 6.1, record 0002, section 6). WfW 3.11 is skipped by the built real/standard Setup path.

| File or location | Built change |
|---|---|
| Windows `SYSTEM` and `SYSTEM.INI` | With `/STD` and both mouse files present, Setup copies `RDCUMOUS.DRV`, sets `[boot] mouse.drv=rdcumous.drv` and sets its `[boot.description]` entry. `[RdcUsb]` saves the previous driver and description as `RdcUsbOldMouse` and `RdcUsbOldMouseDesc`. Windows Setup's OEM route also writes `[386Enh] mouse=*vmd` (record 0006, section 11). RDCUINS writes no `[386Enh]` device line. |
| Sound in `SYSTEM.INI` | With `/STD` and the applicable package files, Windows 3.1 and Windows 3.0 with Multimedia Extensions get `RDCUSND.DRV` in `SYSTEM` and `[drivers] wave=`, `midi=` and `aux=` entries. Windows 3.0 gets `RDCUBEEP.DRV` and `[boot] sound.drv`; plain 3.0 keeps its `[drivers]` entries. `[RdcUsb]` keeps the displaced settings as `RdcUsbOldWave`, `RdcUsbOldMidi`, `RdcUsbOldAux` and `RdcUsbOldSound`. |
| Communications in `SYSTEM.INI` | `/COMM` copies `RDCUCOMM.DRV` to `SYSTEM` and sets `[boot] comm.drv` when the key is absent or uses Windows' own driver. `[RdcUsbComm] RdcUsbOldComm` records the previous line or its absence. The built Setup describes PC serial support here. Windows USB serial and BIOS printer delivery are Phase 14 work. |
| `WIN.INI` and Program Manager | With the mouse setup, `[windows] load=` adds the installed path to `RDCUWHL.EXE`. `[RdcUsbWheel]` gets line count and direction defaults where absent. `[RdcUsbGroup]` holds the pending group and `run=` starts `RDCUGRP.EXE` once. At the next Windows start it uses DDE to make the `RDC USB` group in Program Manager and clears its startup request. The group gets Read Me for the packaged manual in Notepad and Uninstall for the DOS uninstaller when present, plus Camera when `RDCUCAM.EXE` is present. |
| Applications and `IOS.INI` | Setup carries `RDCUCAM.EXE` and `RDCUMIX.EXE` where supplied. Start the mixer or Tree from File Manager or a manually added Program Manager item. The built `RDCUTR16.EXE` is absent from the installer copy list, and the group code adds neither Tree nor Mixer. Proposed: package the Tree and add group entries for the Tree and the available mixer. Nothing in `IOS.INI` for these Windows versions. |

Built (record 0009, section 4.8). If a `SYSTEM.INI` or `WIN.INI` edit has no room, Setup abandons that file's edit and leaves the file as it was; a driver or package file already staged is not taken back, so a rerun after a partial installation is part of task 4.13. The optional communications edit reports the same limit before staging its INI and driver together. `/COMM` adopts the communications slot where it is absent or names Windows' own driver; a later rerun with the slot already ours stages the driver again, and what a sound or communications slot displaced is recorded as found at that run.

Decided (questions 140, 143-144 and 151, record 0010). The separate enhanced-mode route takes over at INT 2Fh `1605h` and returns control at `1606h`. Its startup structure names the matching Win386 image beside the DOS driver. It uses the DOS switches and stays off without the DOS driver. The build and shell have `RDCUW30.386` for Windows 3.0 and `RDCUENH.386` for the 3.1x line, selected by DRAFT `/WINVXD:30` or `/WINVXD:31` (record 0010, section 19, and `src/dos/rdcuinit.inc`). The real/standard path uses neither image. No `device=` or other `[386Enh]` line is written by RDCUINS for VxD loading.

#### Restart needs

Built (records 0006 and 0009). Exit Windows, run `RDCUINS` in DOS, restart DOS and start `WIN /S` for standard mode or `WIN /R` for Windows 3.0 real mode. Program Manager creates the requested group through the helper on that Windows start. Restart Windows after editing settings the helper reads at startup. Restart DOS after a DOS driver change.

#### The DOS tool and how settings are changed

Built (records 0006, 0009, 0012, 0024, 0035 and 0036). Use `RDCUTRDO` for DOS reports, `RDCUINS /O switches...` for boot settings, and `RDCUTR16.EXE` for the Windows tree, descriptors, disk and driver logs, report and safe removal. `[RdcUsbWheel]` in `WIN.INI` holds `RdcUsbWheelLines`, `RdcUsbWheelInvert`, `RdcUsbXButtons`, `RdcUsbAutoScroll`, `RdcUsbAutoScrollSpeed`, `RdcUsbNoAutoScroll` and the Tree's saved `RdcUsbMouseSpeed`, which the helper reapplies at startup. Windows 3.0 has no topmost windows, so the autoscroll marker uses an ordinary window raised to the top (record 0014). Buttons 4 and 5 have no action on Windows 3.0. On 3.1 the setting enables Alt+Left and Alt+Right. The mixer and DOS volume tool use `RDCUSND.VOL`. The camera front end uses `[RdcUsbCam] RdcUsbCamFolder` for capture output. Proposed install inventory and install log as section 3.4 (questions 1204-1205 and 1222).

#### Upgrade in place

Built and Proposed as section 3.4 (question 1206). Exit Windows and target the same installation folder and Windows entry. Keep the prior saved mouse, sound and communications settings and the DOS switches under the existing rerun rules. Restart DOS and Windows. Verify that the upgraded helper and group request produce a single set of startup entries and group items.

#### Uninstall and exact restore

The restore rule of section 1.7 governs here: a whole original is given back only where the live file equals what Setup wrote and no predecessor's state is replayed; where either test cannot be made, or fails, only this installer's lines and keys are removed.

Built (record 0009, sections 4.11 and 5). Exit to DOS and run `RDCUUNI`, or use the Uninstall item. On Windows 3.1 the helper uses `ExitWindowsExec` to close Windows and run the DOS uninstaller with its restart handoff. Windows 3.0 lacks `ExitWindowsExec`; its item closes Windows and gives the DOS command to run at the prompt. Confirm the change list and restart DOS.

Setup keeps `SYSTEM.RDU` and `WIN.RDU` for the installation. The uninstaller restores former mouse, sound and communications selections when the installed selections still own their slots, removes its helper startup tokens and settings, and drops a pending group request. It removes the matching group's entry in `PROGMAN.INI` and its number in `[Settings] Order`, then deletes the group file after the swap. Setup creates no persistent `PROGMAN.RDU` for that cleanup. Drivers still referenced are kept. The DOS and INI files follow the built byte-exact rule in section 3.4. The restore rule is section 1.7's. Each package uses its own backup suffix. USBWIN keeps its originals once as `.WNU` files, including `SYSTEM.WNU` and `WIN.WNU` (usbwin:MANUAL.md, 3. Installation, Uninstall).

#### Memory footprint guidance

Built layout (records 0002, section 2, 0006 and 0024). Windows 3.0 real mode draws from conventional memory. Standard mode uses extended memory for Windows but still needs conventional memory for DOS and for buffers that cross to real mode. Count the DOS resident portion and its XMS allocation separately from the running Windows mouse and wheel helper. The helper stays loaded through `load=` and the Tree needs low memory for requests while open. Proposed (question 1221). Use the current build's resident boundary and check for the DOS resident bytes, the configured XMS pool, and the helper's link map for its segments, stack and heap. Measure the conventional or UMB use after boot and the additional Windows and helper load by mode. Report actual DOS-box retention where applicable. Current per-mode totals are unknown here. Windows 3.0 standard mode above 16 MB has the Windows limit recorded in task 6.1 and record 0006, which the resident driver removes (record 0002, section 4.16.1).

#### What exists today, and the gaps against USBWIN 1.3

Built (tasks 6.1-6.4 and record 0009, section 4.11). The mouse, wheel, Tree and Windows group wiring exist. Sound and camera work keeps its Phase 8 and 9 scope. The mixer and beep and MMSYSTEM front ends are built (record 0035). The camera executable and its conditional group item are built, with usable capture depending on the video work in record 0036.

USBWIN installs `WINMOUSE.DRV` and starts `WINWHEEL.EXE` from `WIN.INI`. `WINGRP.EXE` creates its program group at the next start and its items include USB Devices, Camera, Volume Control, Disk Info, Read Me and Uninstall. It installs `WINBEEP.DRV` for Windows 3.0's beeps and real-mode sound API, `WINSOUND.DRV` for MMSYSTEM wave, MIDI and auxiliary sound, and `WINCOMM.DRV` for Windows serial ports. USBWIN supplies `WIN30FIX.COM` for Windows 3.0 standard mode with more than 16 MB (usbwin:MANUAL.md, section 2, files table). The omission here is decided (questions 3 and 1114). Sources: usbwin:README.md, Installation and Repository layout. usbwin:MANUAL.md, 2. Files, 3. Installation (including the manual steps before 3b) and 5b. USB serial ports. usbwin:src/bin-layout.txt, lines 10-23 and 40. usbwin:src/tools/winsetup.c, lines 2159-2193 and 3151-3186.

Found on the way: the root README's Setup synopsis omits `/COMM`, which `rdcusetu.c` parses and advertises. The root README also describes the Win386 folders as placeholders, but the build lists both enhanced variants and the DOS shell names both. The installer copy list and mode checks still reflect the earlier installer path. The build's camera executable and the conditional group item are further along than the root README's decoder-only list.

Proposed user guide skeleton (questions 1219-1220, DRAFT image names under `docs/using/images`). Use numbered steps on the real/standard mode page and assemble its text into `RDCUSB.TXT` within the manual budget.

1. Exit Windows, run `RDCUINS /STD /W:windir` with the chosen target and optional `/COMM`, and check the DOS summary in fenced text. Show the alternative manufacturer-disk mouse choice as fenced DOS text.
2. Restart DOS and start the right Windows mode. Show the resulting Program Manager group and Read Me item in `win3-standard-group.png` and the Windows 3.0 real-mode group in `win30-real-group.png`.
3. Open a document and use the wheel. Open the USB Tree and show the diagnostics in `win3-standard-tree.png`. Where sound or camera support is supplied, show the mixer in `win3-mixer.png` and capture window in `win3-camera.png`.
4. Exit Windows, rerun Setup to upgrade or use `/O` to change the DOS switches. Show the DOS commands in fenced text and restart in the same mode.
5. Use the Uninstall item shown in `win3-uninstall.png` or exit Windows and run `RDCUUNI`. Show the Windows 3.0 DOS command handoff and the change list as fenced text. Restart DOS.

Proposed verification. Compare the Windows 1/2 file trees before and after install, upgrade and removal. Read the two Windows 2.03 mouse arrival cases separately. On each supported Windows 3.x mode, check OEM selection and the installed mouse and wheel, inspect the next-start group, then exercise repeated Setup, full INI files, exact restore and removal after a third-party edit. Use the two Windows 3.x uninstall handoffs as separate cases.

### 3.6 Windows 3.x in 386 enhanced mode

Phase 7 covers Windows 3.0, 3.1, 3.11 and Windows for Workgroups 3.11 for release 2 (D19, question 140, record 0010, section 19.1).

Phase 7's active paths are gated: record 0010, section 19, keeps production hardware admission closed until its readings pass, and roadmap tasks 7.2 and 7.3 describe the input and controller slices as host models so far. This section describes what a release build does once those tasks pass; until then only the host models, the images and the offer exist. A declined start (the VxD off, its log naming the reason) is the behavior that already holds.

#### What the user runs

Built (record 0009, section 4.6). Run `RDCUINS.EXE` from DOS, select the Windows installation, or use `/W:windir` for one or `/ALL` for every Windows found. Keep the common refusal for another DOS USB driver (D12). Proposed here (1203-1205, 1209). Add DRAFT `/Y` for unattended selection of all installations with a stop on ambiguity and documented exit codes, DRAFT `/Q` for quiet Setup, a read-only DRAFT `/SHOW` for the installed version, line, switches, Windows targets, originals and journal state, and DRAFT `RDCUINS.LOG` for one line per change. `/STD` is dropped with the enhanced mode step of Setup (question 1209, task 4.17).

#### What changes

- **CONFIG.SYS and AUTOEXEC.BAT.** As section 3.5 for DOS and the optional CD device (built, record 0009, sections 4.2 and 4.10). Load the XMS driver and any EMM386 first, then `RDCUDOS.SYS` after other block device drivers. The optional `RDCUCD.SYS` follows it, with MSCDEX set up before SMARTDRV and WIN where applicable. Nothing enhanced-mode-specific in `AUTOEXEC.BAT`.
- **Images and loading.** Setup will copy `RDCUENH.386` (3.1 and both 3.11 editions) and the Windows 3.0 variant `RDCUW30.386` beside `RDCUDOS.SYS`. The DOS line selects the image with DRAFT `/WINVXD:31` or DRAFT `/WINVXD:30`; the selector belongs to each configuration's own line and stays out of the `/O` list, which `RDCUINS` writes to every eligible configuration. Record 0010, sections 19.1 and 19.8, directs Setup to write only the 3.1x selector until the Windows 3.0 clock and stall checks pass. Use separate DOS launch configurations for different VMM targets; Setup does not write the Windows 3.0 selector until that gate passes, and with both Windows 3.0 and 3.1x on one machine it cannot give one `CONFIG.SYS` line to both. At INT 2Fh `1605h` the DOS driver flushes disks, stops its controllers and returns the chained Win386 startup structure naming the selected image and referring to the hand-over block. The VxD validates the offer and starts the eligible controllers. At exit the VxD stops them and returns ownership for a fresh DOS start at `1606h`, subject to the halt and ownership checks (decided loading, question 143, record 0010, section 19.2).
- **SYSTEM.INI.** Setup will write nothing to `[386Enh]` for this VxD. It needs no key there. The `device=` line at the end of record 0010 (section 19.9, W2D) was an overlay diagnostic that forces a load without a DOS offer. Setup will copy `RDCUMOUS.DRV` into Windows' `SYSTEM` and write `[boot] mouse.drv=rdcumous.drv` and its `[boot.description]` entry for every mode (decided, questions 109 and 133). Use section 3.5's sound choices once the enhanced-mode services are available (Phase 8, record 0035). Set `[boot] sound.drv=rdcubeep.drv` on Windows 3.0, and set the `[drivers]` `wave`, `midi` and `aux` entries to `RDCUSND.DRV` on 3.1x or 3.0 with the Multimedia Extensions (`src/installer/rdcuedit.c`, `sndkeys`). Keep the optional `/COMM` installation of `RDCUCOMM.DRV` under `[boot] comm.drv`, gated on Phase 14's enhanced-mode support. WfW 3.11 keeps its own communications driver until its communications VxDs and driver path are accounted for (record 0016, sections 5.5 and 13.6).
- **WIN.INI and programs.** As section 3.5 (record 0009, sections 4.8 and 4.11). Add `RDCUWHL.EXE` to `[windows] load=` and the existing `[RdcUsbWheel]` defaults where absent. Set `[RdcUsbGroup] RdcUsbGroupItems` and the one-time `RDCUGRP.EXE` entry in `[windows] run=` for the RDC USB Program Manager group (1223). Use the same manual, uninstall and available tools as section 3.5. Proposed group items include USB Tree and the mixer and camera program where shipped. Camera use follows Phase 9 (record 0036). Proposed here (1214). rdc-winhid and the platform can register pointer sources through the shared contract for this mouse driver (rdc-winhid, record 0001, section 7.7). IOS.INI changes for enhanced mode itself: Nothing.

#### Restart needs

Use a fresh DOS boot after installing or changing the DOS line or updating either half of the hand-over pair, then start Windows in enhanced mode. With the matching DOS shell already resident, Windows-only INI changes and the Program Manager helper take effect at the next Windows start (records 0009 and 0010, sections 4.3 and 19.2). A machine restart from Windows has no `1606h` DOS return. The normal exit path gives the controllers back to DOS, with an unsafe controller kept off and its DMA reservation retained where required (record 0010, section 19.2).

#### The DOS tool and how settings are changed

Decided (question 151). One set of driver switches comes from the DOS line in the hand-over block. The enhanced-mode VxD reads nothing from `SYSTEM.INI`. The wheel helper's `WIN.INI` keys are separate (record 0009, section 4.8). Built `RDCUINS /O switches...` replaces the DOS options. Proposed DRAFT `/SHOW` reads them back (1204, 1222).

- **Task 7.5 and question 1128.** `/WIN` requires a selector and serves USB only in enhanced Windows, leaving it off at the DOS prompt before and after WIN and in real and standard mode. `/NOVXD` leaves DOS service enabled before and after Windows, stops it for enhanced mode and passes the prior startup chain. Both together are a configuration error diagnosed before controller access, even under DOS `/Q`, with USB off. With neither switch and a valid selector the normal hand-over applies (record 0010, sections 19.2 and 19.5).
- **Diagnostics.** With no DOS driver there is normally no offer and no load. If loaded without a valid partner, the VxD stays off and logs the reason (decided, question 144; the installer's message and the guide say so). The VxD log drains to port `E9h` and to COM1 with `/COM1` (record 0010, section 6.7). Built today, `RDCUTRDO.EXE` in a DOS box reports the DOS driver away and exits with code 2 while Windows owns the controllers. `RDCUTR16.EXE` (USB Tree) shows driver status in that mode. The live Windows reports need the Phase 7 request route through the VxD (record 0010, section 19.4, and `docs/using/dos-tool.md` and `docs/using/usb-tree.md`).
- **Drives.** Task 7.4 carries existing and reserved DOS letters and BIOS disk numbers across the hand-over. Windows and its DOS boxes use the DOS block, INT 13h and CD redirector paths forwarded to the VxD. Rediscovered disks rebind by identity and new media use reserved letters. WfW 3.11 32-bit file access is a cache compatibility case. Native 32-bit disk access for these USB disks is outside task 7.4 (record 0010, section 19.4). Keep Windows' loader and the VxD on media readable during the startup gap. Boot from a USB disk served by this DOS driver still has the refusal described in record 0010, section 19.2.

#### Upgrade in place

Proposed here (1206). Run a newer `RDCUINS` from DOS after leaving Windows. Stage the matching DOS shell, core and both VxDs together through record 0009's journal, keep the original backups, preserve the DOS options unless `/O` is given, retain the selector for each target, and refuse a downgrade. Boot DOS with the new pair before WIN. The VxD requires the matching DOS build (record 0010, section 4.3).

#### Uninstall and exact restore

The restore rule of section 1.7 governs here: a whole original is given back only where the live file equals what Setup wrote and no predecessor's state is replayed; where either test cannot be made, or fails, only this installer's lines and keys are removed.

Built basis (record 0009, sections 4.4, 4.11 and 5). Exit Windows and run `RDCUUNI.EXE` or use the Program Manager uninstall item. The Windows 3.0 helper exits to DOS for the user to run it. The uninstaller compares the configuration after removing its edits with the original and uses `.RDU` to restore the original bytes where the texts match. USBWIN keeps `.WNU` (usbwin:MANUAL.md, section 3, "Uninstall"). The restore rule is section 1.7's: where it does not allow the original, undo the RDC-owned lines, keys and list entries only, restore the mouse, sound and comm bindings where they still belong to this installer, remove the RDC USB group and its pending helper entries, and report the preserved edits. Remove both companion images when no selected installation still uses them. No `[386Enh]` device line to remove and no Windows binary patch.

#### Memory footprint guidance

Proposed here (1221). Use the DOS build's resident-end listing and check, the two link maps from `scripts/build-win386.py` and their image checks, and the run-time pool and DOS-box measurements to fill the table and print the applicable figures at the end of Setup. Include conventional resident bytes, UMB use and what remains resident in a DOS box. Record 0010, sections 6.3, 19.3 and 19.7, calls for 4, 8 and 16 MB configurations with small UHCI and OHCI sets and the largest contiguous VMM grant at `Device_Init` on Windows 3.0 and 3.1. Measure the VMM heap separately from the DOS-owned, locked XMS DMA block. Measure the lock address, release and retained-block cases under HIMEM alone and with EMM386. The contiguous grant, usable pool rungs and DOS-box figures are not yet known for the release package.

#### What exists today, and the gaps against USBWIN 1.3

Built slices include the two image links, startup offer, selector and switch handling, settings capture and DOS unit snapshot (roadmap 7.2, 7.4-7.6, record 0010, section 19). xHCI stays polled for release 2 (maintainers' release decision, record 0010, sections 6.6 and 19.3). USBWIN 1.3 puts `USBWIN.386` and `USBWIN30.386` beside its DOS driver and loads the target through the startup structure (usbwin:README.md, "Installation", manual step 3; usbwin:MANUAL.md, section 2 file list and "Building"; usbwin:src/bin-layout.txt, lines 26-27).

**Found on the way.** `src/installer/rdcusetu.c` still gates the mouse and sound setup on `/STD`, skips WfW 3.11, and neither stages these VxDs nor writes the selector. Its `/COMM` path still warns that enhanced-mode UART opens are refused. These are the current installer and Phase 14 limits behind the proposed integration above.

### 3.7 Windows 95

This section is the later Phase 11 release: the first DOS release waits for Phase 7 and does not carry Windows 95.

Phase 11 covers every release of Windows 95, with and without the OSR 2.1 USB supplement, for release 2 (D19, D20, record 0038); a difference in the New Hardware Found steps between releases is a verification item, since USBWIN's text describes only the generic flow (usbwin:MANUAL.md, section 3b).

#### What the user runs

Proposed here (1210). Run `RDCUINS.EXE` from DOS or a Windows 95 DOS box with the `95/` payload available. After it prepares the files, open Device Manager in Windows, select the controller to move, choose Remove and then Refresh, and choose the RDC matching driver on rediscovery. Follow the New Hardware Found steps as that release presents them. A controller already bound to the OSR 2.1 supplement is moved only by choice. A Windows-side DRAFT `SETUP.EXE` is a later task (usbwin:MANUAL.md, section 3b). Use the selection and proposed unattended and reporting switches of section 3.6 (1203-1205). Unattended preparation ends before interactive Device Manager binding.

Decided (D12, D21, question 5). Refuse alongside the rdc-usb-windows Windows 95 stack and its rdc-winwdm host. Proposed detection uses agreed installed-file markers before Setup changes anything (1065) and a CONFIGMG binding check at the first start (1066). If the rival stack is installed, the VxD takes no controller and logs why. The other package's Windows 95 release uses rdc-winwdm (rdc-usb-windows, release 0.1.9.0, `readme.txt`, `INSTALL.BAT`, `SETTINGS.TXT` and `95/`; record 0038, sections 13-14).

#### What changes

- **Windows files and PnP.** Proposed (record 0038, sections 2, 3, 6-9 and 14). Stage `RDCU95.VXD` and the question 6 replacement mouse driver in Windows' `SYSTEM`, `RDCUPORT.PDR` in `SYSTEM\IOSUBSYS`, and the prepared controller INF and separate device-kind INFs in Windows' `INF`. The INF provider is `Retro Driver Consortium`, with ` (RDC)` in each displayed Device Manager name (D11, task 11.10). CONFIGMG loads `RDCU95.VXD` as DevLoader for controllers bound to its INF. The VxD enumerates child devnodes. IOS loads the thin port driver for disks and CD/DVD drives and it forwards I/O to the VxD. The OSR 2.1 supplement's own files and other controller bindings stay in place (task 11.4).
- **Input and INI files.** VKD receives set-1 USB keyboard bytes through `VKD_Force_Keys`. Proposed here, set `[boot] mouse.drv` to the Phase 11 replacement, retaining PS/2 mouse operation through it (question 6, 1214, record 0038, section 8). In the proposed shared pointer arrangement rdc-winhid and the platform register as sources and install no second mouse driver (rdc-winhid, record 0001, section 7.7). Write Phase 11's settings to `SYSTEM.INI` as below. Record 0038 specifies CONFIGMG loading. The early-start mechanism needed for USB boot reads around the DOS stop is open in task 11.6 (record 0001, section 11, controller INF comparison). Windows 3.x Program Manager and communications entries: Nothing. Phase 11 sound, camera and serial child support follows tasks 11.8, 11.9 and 14.7.
- **CONFIG.SYS, AUTOEXEC.BAT and IOS.INI.** With `/DOS` only, add the DOS line after the memory managers and other block drivers and make the corresponding `[SafeList]` entry for `RDCUDOS.SYS` in the existing `IOS.INI` of the Windows installation that starts from that CONFIG.SYS (questions 136, 655; built, record 0009, sections 4.2 and 4.10). Proposed 1210 reuses that condition for safe-list preparation. The optional DOS CD device follows the DOS line. AUTOEXEC.BAT changes: Nothing. At `1605h` the DOS driver flushes and stops its controllers and hands them back to the BIOS. Windows starts its own controllers afresh and rediscovers the devices. No Phase 7 offer or shared state (D13, question 7, record 0038, section 4). If Windows returns through `1606h`, DOS starts its eligible controllers afresh (record 0002, section 4.16).
- **Shortcuts.** Proposed here (1223). Write `.LNK` files for the supplied tools and guide under `Start Menu\Programs` and journal their ownership for removal. Desktop icons: Nothing.
- **The sequence.** Proposed (1210, task 4.18). (1) `RDCUINS` from DOS or a DOS box stages the files under staging names and writes a record of what it intends. (2) In Windows, before Device Manager changes anything, a Windows-side step (a draft helper of task 4.18) records the controller bindings and the mouse driver in use. (3) The user binds the controller; the controller loads in that session. (4) The replacement mouse driver is configured through the mouse INF and its Plug and Play exception (record 0038, sections 8 and 14), not by an INI line alone, and its restart need is a verification item; USBWIN separates a controller's live binding from the PS/2 takeover at the next start (usbwin:MANUAL.md, section 3b). (5) Removal restores the recorded bindings from Windows first; only then does `RDCUUNI` delete the files they name, and with no record it reports what it cannot undo and keeps the files a binding still names.

#### Restart needs

Proposed (1210). Remove and Refresh can load the new Plug and Play binding during the Windows session. Ask for a restart only when Setup stages replacements for files Windows has in use; the controller loads without one, but the mouse binding and its restart are not claimed here until Phase 11 proves them (usbwin:MANUAL.md, section 3b separates the controller's live binding from the PS/2 takeover at the next start). Queue a temporary copy and a package-owned rename in `WININIT.INI` for the next Windows start, keeping unrelated entries (usbwin:MANUAL.md, section 3b; usbwin:src/tools/winsetup.c, lines 3497-3521, which copies a temporary file and appends the pair, with a rename section made only for a fresh file). The files that must switch together (the VxD, the port driver, the INF files and the mouse driver) are queued as one set, and a failed or cancelled queue is undone by the uninstaller; both are part of task 4.18. A new or changed `/DOS` line takes effect on the next DOS boot. On a Windows restart the Windows VxD stops and returns eligible controllers to firmware and the BIOS starts the next session without a DOS `1606h` return (record 0038, sections 4 and 6.4).

#### The DOS tool and how settings are changed

Decided (D36 and question 1, options (a) and (c)). Driver settings use switches and INI files only. Record 0038, section 12, puts the Windows options string in `SYSTEM.INI` (`[RdcUsb]` per record 0001, section 5.3) with the full setting name for the key. Other sections also start with `RdcUsb`. Registry entries are limited to what Plug and Play and its loaders require. `RDCUINS /O` changes DOS options only (1222). Proposed DRAFT `/SHOW` reports the DOS line and Windows settings and DRAFT `RDCUINS.LOG` records setup changes (1204-1205).

Proposed Phase 11 diagnostics are the VxD log at port `E9h` and COM1 when enabled, CONFIGMG status and driver bindings in Device Manager, and Windows USB Tree views when a Phase 11 request path exists (record 0038, sections 5, 10 and 13). `RDCUTRDO` can report the resident DOS driver's status in a DOS box. With the controllers handed away it reports that state and exits with code 2. With the DOS driver absent it reports no driver. A DOS-box route to the VxD for full reports and its log is still to design (record 0038, sections 10 and 17). Task 11.7 uses the Windows input and storage paths for keys, pointer and drive access in DOS boxes.

**Found on the way.** Windows 95 does not need the DOS driver. Records 0038 (sections 1, 3 and 4) and 0009 (section 4.2) and question 136 give a Plug and Play start from the BIOS with no `/DOS` line, and question 7 has the VxD start the controllers afresh whatever the DOS driver did, so nothing waits for `RDCUDOS.SYS`; the off-and-log rule of question 144 is Phase 7's alone.

#### Upgrade in place

Proposed here (1206). Stage the new Phase 11 files and matching DOS files when installed. Preserve the existing controller selections, Windows INI and DOS options, and the first saved originals. Refuse downgrades. Apply the preceding `WININIT.INI` path to locked files. Keep the live set coherent until the queued replacements run. Preserve device bindings where their INF identity still matches. Any migration requiring a binding change uses the Windows Device Manager step.

#### Uninstall and exact restore

The restore rule of section 1.7 governs here: a whole original is given back only where the live file equals what Setup wrote and no predecessor's state is replayed; where either test cannot be made, or fails, only this installer's lines and keys are removed.

Proposed here (1207, 1210, 1223). Before switching drivers, a Windows-side step (task 4.18, not the DOS installer, which cannot read live Plug and Play state) records the selected controller and mouse identities and their previous INF and driver bindings or their original unbound state. While Windows is running, remove the RDC child entries and controller bindings, restore the original mouse binding and reselect the saved controller drivers in Device Manager or a later Windows helper. For the OSR 2.1 supplement, select its previous driver for each moved controller. For an originally unbound controller, leave the rediscovered controller unbound. This restores binding choices. Exact devnode restoration needs a Windows-side design and verification of what CONFIGMG can preserve, including original hardware profiles. Plain DOS `RDCUUNI` can restore files and INI lines, and cannot remove live Device Manager entries or recreate the original PnP state. If only DOS is available, keep the binding record and report the pending Windows steps before removing files still referenced by a binding. USBWIN saves and restores PS/2 devnode values through its running VxD or real-mode REGEDIT (usbwin:MANUAL.md, section 3b and the PS/2 uninstall note). Use Windows' PnP route here (D36).

Extend record 0009's staged uninstall and `.RDU` originals to the Phase 11 files. The restore rule of section 1.7 applies; where it does not allow the original, remove its DOS and safe-list lines, INI keys, list entries and owned shortcuts individually, restoring a replaced key only while its installed value still belongs to RDC. Remove the package-owned install log with the files (1205). Remove staged INFs and driver files after bindings are restored, preserve other packages' changes and report any deferred cleanup. No binary patching.

#### Memory footprint guidance

Proposed here (1221). Fill the table from the Phase 11 link map and import/image checks, the run-time `_PageAllocate` grant with DMA physical pages below 4 GB, IOS port driver allocations, child-devnode overhead and the actual DOS-box footprint (record 0038, sections 5 and 9). With `/DOS`, report the DOS build's resident and UMB use and XMS pool separately. Print the applicable measured package figures at the end of Setup. Phase 11 figures are not yet known.

#### What exists today, and the gaps against USBWIN 1.3

Built (record 0002, sections 4.16 and 4.35; record 0009, section 4.2). DOS hand-back, the optional DOS installation and the corresponding IOS safe list exist. Phase 11's VxD, port driver, bindings and Windows installer steps are design work (record 0038, roadmap 11.1-11.12 and 11.14). **Found on the way.** The current `windows_install` in `src/installer/rdcusetu.c` leaves Windows 95 setup to the future Phase 11 driver, and the current DOS Setup route refuses Windows sessions. DOS-box preparation, queued replacements and Windows removal are additional work.

USBWIN 1.3 stages `USBWIN.VXD`, `USBWIN.PDR` and `win4g.vxd`, supports the Remove and Refresh route and uses an early boot entry as well as CONFIGMG loading. The RDC design leaves PCI relocation out (D4), keeps Windows binaries original, and leaves USBWIN's Windows 98/ME WDM bridge outside this repository (D20). Controllers with register windows above 4 GB are left alone. The early USB boot read path needs the Phase 11 design in task 11.6 (usbwin:MANUAL.md, sections 3b and 3c, and "PCI resources above 4 GB"; record 0038, section 4).

## 4. Coexistence with the other packages and the install order

**Decided boundaries.** rdc-winhid owns non-USB input, including PS/2, serial pointing devices and I2C input (its roadmap's Phase 3 and task 8.7; some of it is planned, not shipped). The platform owns the bus and platform services. As rdc-winhid's decision 18 prescribes, a combined installation has one Windows pointer driver and one DOS INT 33h provider. With both DOS drivers loaded, rdc-usb-dos supplies INT 33h and owns the pointer-source contract. rdc-winhid owns IRQ 12, the 8042 aux port and the INT 15h C2h answers. That division prevents both drivers reading the same aux bytes or answering the same BIOS calls. Windows 2.03's pointer reads the BIOS pointing-device (INT 15h C2h) answers, not INT 33h (record 0003), so the contract must also say how USB motion reaches those answers when rdc-winhid owns them; that is its own verification case, and Windows 1.04's lack of a pointer stays a limit. The DOS driver's present BIOS PS/2 path is the limited path described in records 0002 and 0006. The coexistence switch-off belongs to the new contract. USB touch pads stay here until the DOS and Windows 1.x through 3.x interface settles, then move to rdc-winhid (task 2.13). D4 and D61 leave native serial pointing devices to rdc-winhid while preserving the Windows 3.x communications driver's native COM/LPT responsibilities. See rdc-winhid, record 0001, section 7.7 and decision 18.

**Proposed pointer-source contract (1212a, 1213a).** Write its record here before rdc-winhid Stage 3. At INIT each DOS driver discovers the other by its INT 2Fh installation signature and compatible interface version. With winhid present, RDCUDOS switches off its BIOS PS/2 read and C2h-answer path before accepting winhid events. A registration call assigns a mailbox source ID. Define the version, event format (relative and absolute motion, buttons and wheel), mailbox lifetime, and return values for duplicate, incompatible and failed registration. Associate reports and release of held buttons with that source ID. Make registration idempotent and arbitrate before either driver consumes the same aux input. If neither side can establish compatible ownership, refuse the combined input path and identify the conflict.

| DOS load case | Proposed outcome |
|---|---|
| winhid first | winhid can initially provide INT 33h. RDCUDOS finds it at INIT, asks it to relinquish INT 33h and keeps winhid's aux ownership. Publish RDCUDOS as the sole provider and register winhid for delivery. Specify how the predecessor vector is restored or handed over without leaving winhid as an active provider in the chain. |
| RDCUDOS first | winhid finds the RDCUDOS signature at INIT, claims the aux path after RDCUDOS disables its BIOS PS/2 path, registers, and installs no INT 33h provider. |
| Either driver alone | RDCUDOS keeps its USB provider and existing BIOS PS/2 behavior. WinHID serves its own non-USB devices and can provide its own INT 33h. |
| Boot menu omits either driver or startup fails | Use actual resident signatures at each boot. A failed registration leaves one INT 33h owner and one aux owner, with no stale mailbox source. Define the rollback for both initialization orders and the repeat registration on restart. |

**Platform boundary.** rdc-platform-drivers builds `PLATDRV.SYS`, the DOS loader, and uses (as planned for its releases) `PLAT.386` in enhanced mode and `PLAT.VXD` on 9x. The older input path delivers to `PLATMOU.DRV`. The platform roadmap removes input from the loader and VxDs and retires the platform pointer front end after rdc-winhid task 3.2, subject to the staged I2C hand-over in rdc-winhid record 0001, sections 7.7 and 14. The reduced platform supplies PCI, ACPI, I2C-controller and GPIO services. Its installers are `PLATINST` and `PLATUNIN`. Check for an older input-capable platform before winhid takes the aux path. The winhid plan recognizes a platform version marker and can disable the old input switches when that build supports them. It refuses an unrecognized older build.

**Proposed enhanced-mode coexistence (1215a).** The platform and USB VxDs may load together. Their IDs are `6D41h` for PLAT and `6D40h` for RDCUENH (also the Windows 3.0 variant and the recorded RDCU95 ID). WinHID uses `6D42h` when its own VxD is present. See `docs/names.md`, rdc-platform-drivers record 0001, section 11 and record 0004, and rdc-winhid `src/include/hidid.h`. Both platform and USB DOS loaders must chain INT 2Fh `1605h` in either order, preserve the other's startup information and honor a refusal. Check `1606h` exit with both loaders too. RDCUDOS supplies its VxD through the Win386 startup structure, leaves `SYSTEM.INI [386Enh]` free of an RDCUENH `device=` line, and passes the DOS switches to the VxD (decisions 143, 144 and 151, record 0010). Each installer preserves the other packages' loader and INI entries. Prefer XMS and the memory manager first, then the platform and winhid lines as applicable, then `RDCUDOS.SYS` after every other block-device driver, then its CD front end where used (record 0009).

**9x boundary.** D13 and question 7 retain the DOS service in MS-DOS mode and give the controllers back at Windows start. On Windows 95 the selected Windows stack starts the hardware afresh. The Windows 95 VxD needs no DOS driver (see section 3.7). D21 and question 5 require reciprocal installer refusal if the other Windows 95 stack is installed, with removal instructions. At Windows start the driver that detects the competing installation leaves the controllers alone and logs why. Proposed implementation from record 0038, sections 13 and 14: agree installed identities and have each setup check them before changes (our VxD/INF identity on their side, their installed Windows 95 stack on ours). At runtime check controller binding through PnP and CONFIGMG, within D36. The monolithic Windows 95 installation excludes rdc-winwdm. The alternate rdc-usb-windows path uses rdc-winwdm first where that release supports Windows 95. On 98 and Me, rdc-usb-windows owns Windows USB. RDCUDOS relinquishes any controllers it took in DOS at `1605h`, and restarts them on `1606h` when DOS regains control (record 0002, hand-over). Setup leaves 9x `CONFIG.SYS` alone unless `/DOS` is requested and applies the decided IOS safe-list handling (136, 655). Me's normal Windows startup does not load the DOS driver, which can serve MS-DOS 8.0 from a start disk.

**Found on the way.** Today `RDCUINS` checks CONFIG.SYS and the FreeDOS equivalent for known competing DOS USB drivers and checks selected pre-9x Windows 3.x INIs for WINUSB components (D12, `src/installer/rdcusetu.c`, `setup_check`). The 9x targets are skipped by that INI check. The rdc-usb-windows 0.1.9.0 readme says its Setup checks for the required WINWDM host and stops on the 95 OSR 2.1 USB supplement. It tells users to remove WINUSB on 95 and says Setup does not check for it there. Its `INSTALL.BAT` dispatches the non-NT console route to `98-me`. The reciprocal Windows 95 identities and refusals remain integration work. An RDCUDOS DOS line on 98 or Me must not trigger a Windows-stack conflict.

**Ownership with the proposed coexistence work in place.** The pointer column assumes the applicable packages are installed. Before the contract exists, rdc-winhid record 0001, section 7.7 requires its installer to refuse replacing another package's `mouse.drv`.

| System | rdc-usb-dos | rdc-winhid | rdc-platform-drivers | rdc-usb-windows / rdc-winwdm | Windows pointer owner |
|---|---|---|---|---|---|
| DOS | USB and INT 33h | Non-USB input and aux/BIOS ownership, registered pointer source | DOS platform loader and bus services | None | None |
| Windows 1.x / 2.x real | DOS USB and INT 33h | Non-USB source. Its `RDCMO12.DRV` is for use without rdc-usb-dos under its decision 18. | DOS platform services | None | Windows 2.03's pointer reads the BIOS pointing-device answers (record 0003); DOS programs use INT 33h; D14. |
| Windows 3.x real / standard | DOS USB and mailbox | Non-USB source | DOS platform services | None | `RDCUMOUS.DRV` reads the mailbox. |
| Windows 3.x enhanced | Phase 7 USB through `RDCUENH.386` or `RDCUW30.386` (decision 140) | Non-USB source | `PLAT.386` for platform services | None | `RDCUMOUS.DRV` through the enhanced callback, as Phase 7 provides. |
| Windows 95, monolithic choice | DOS USB before Windows, `RDCU95.VXD` in Windows | Non-USB source | `PLAT.VXD` for platform services | Excluded | Phase 11 replacement mouse driver (question 6). |
| Windows 95, WDM choice | Other package selected | Non-USB input where supported | `PLAT.VXD` for platform services | rdc-usb-windows owns Windows USB, hosted by rdc-winwdm | Windows/WinHID path for this choice, outside this package. |
| Windows 98 / Me | DOS USB where loaded, with D13 hand-back | Non-USB Windows input | `PLAT.VXD` for platform services | rdc-usb-windows owns Windows USB, through the system's WDM host | Windows/WinHID path outside this package. |

**Proposed options.**

| Question | Recommended option (a) | Alternative (b) and the deciding fact |
|---|---|---|
| 1212 | RDCUDOS owns INT 33h. WinHID owns aux hardware and registers its source through the contract. | WinHID owns INT 33h when present. This reverses decision 18's contract owner and requires routing the USB pointer into WinHID. |
| 1213 | Support both CONFIG.SYS orders. Write the platform and winhid lines first where applicable, and RDCUDOS after block drivers. | Enforce one order. That simplifies initial discovery but couples both installers and every boot menu to one ordering. |
| 1214 | One RDC USB mouse front end in enhanced mode after Phase 7 and on 95 after Phase 11. WinHID contributes pointer events. A reduced platform supplies bus services, with any transitional platform input routed through the shared source path. | Let the WinHID front end own the pointer until Phase 11. That changes the enhanced-mode default after Phase 7 and needs an explicit driver-slot transition. The pre-Phase-7 state in 7.7 predates the planned RDC USB enhanced front end. |
| 1215 | Allow both platform and RDC USB VxDs with the distinct IDs and startup chaining above. | Refuse the pair. The two VxDs own different controllers, so refusal costs access to unrelated platform services; both startup orders, with an unreduced and a reduced platform, are a test case. |
| 1216 | Allow either installation order where the packages can coexist. Detect the other packages' files and lines, and preserve them. Document the recommended sequence below. | Require one order. Boot prerequisites and hardware ownership still need their own checks regardless of which installer ran first. |

**Proposed install order (1216a).**

1. Install the applicable platform package first, then rdc-winhid. That makes the platform bus available to the input client and lets winhid detect any old platform input code before taking IRQ 12 and the aux port.
2. Install rdc-usb-dos on supported DOS and early Windows systems, or for the required DOS service on 98/Me. Setup can then recognize the existing input sources and insert RDCUDOS after the existing block drivers. On 95, select the monolithic path or the WDM path before changing controller bindings.
3. Install rdc-usb-windows last where it supplies Windows USB, notably on 98/Me. On the exclusive 95 WDM path, put rdc-winwdm before rdc-usb-windows and omit the monolithic package. The recommendation applies to installation order. The boot dependencies and exclusions above apply in every order.

**Proposed saved originals and removal (1207a).** Each installer saves its own originals once under a package-specific extension and keeps them across updates. RDCUINS uses `.RDU`, with a journal (record 0009). USBWIN 1.3 uses `.WNU` (usbwin:MANUAL.md, "Installation" and "Uninstall"). Platform Setup uses `.WNP`. WinHID's inherited `src/vxd/installer/winsetup.c` still uses `.WNP`; its installer must choose its own extension before shared-file edits are enabled. Compare each live file to the installer's recorded post-edit state. If it matches and the original holds no predecessor's state that a later package changed or removed (section 1.7), restore the kept original byte-for-byte. If it differs, reverse only the package's own lines or keys where still present and report that the original was kept. Leave a later package's replacement values and references in place. In particular, a saved predecessor mouse value that names a subsequently uninstalled package must not be resurrected. The built RDCUUNI logic already edits out its own changes and restores the original bytes when the resulting lines match the original (record 0009, section 5). Option 1207b always restores the original and can erase changes made by a later installer.

## 5. User documents per system, as numbered steps with screenshots

**Proposed (1219, 1220).** The page names and captions below are DRAFT. Make
one numbered procedure per system, with shared procedures for upgrade,
removal and settings. A step marked Screen carries an ASCII transcript in a
fenced text block. Its path is the capture name under docs/using/images.
Keep the transcript inline in the page as the published copy. A step marked
PNG refers to a file under the same directory. Use the caption and alt text
to identify the prompt, choice or result the reader should look for.

### 5.1. MS-DOS and FreeDOS (dos-driver-install.md)

1. Check the DOS version, PCI and XMS requirements. Remove a known DOS USB
   driver before running Setup (D9, D12, D15).
2. Exit Windows. Run RDCUINS /NOWIN from the DOS package, giving the
   installation directory as its argument. Screen: dos-install.txt shows the destination
   and Setup's list of changes (built, record 0009).
3. Review the active CONFIG.SYS or FDCONFIG.SYS boot configuration. Explain
   placement after XMS, any VCPI manager and the other device drivers. On
   MS-DOS check the CD entries when Setup adds them, and on FreeDOS follow
   dos-cd-drives.md for the manual CD setup (built, records 0009 and 0011).
4. Restart DOS. Screen: dos-start.txt shows the startup banner, controller
   and assigned or reserved drive letters.
5. Read the memory table. Use RDCUTRDO /H for the controllers and /L for
   the log, and follow dos-tool.md for safe disk removal (built, record 0012).
6. Follow changing-settings.md to change the boot switches, or
   upgrade-remove.md to replace or remove the installation.

### 5.2. USB start disk (dos-boot.md)

1. Choose a bootable FAT12 or FAT16 start floppy or primary partition with
   512-byte sectors. Identify its drive letter and the target USB disk
   separately, and read the loader-only and hand-over memory requirements
   (built, record 0017 and the existing dos-boot.md).
2. At the end of Setup take the maker offer, or run RDCUMKB d: from DOS.
   Check which volume will be written before confirming. Screen:
   boot-maker.txt shows the drive and the maker's confirmation.
3. Keep RDCUBOOT.SAV and the required files at the start volume's root.
   Use RDCUBOOT.CFG there for disk selection, wait or controller settings.
4. Plug in the target USB disk and start from the prepared volume. Screen:
   boot-drive80.txt shows the selected disk as 80h and the loader's
   memory line. Explain that the BIOS drive numbers and DOS letters can shift.
5. Confirm the hand-over line if RDCUDOS.SYS is loaded. Explain the
   loader-only restriction to the start disk and the Windows startup
   restriction when that disk depends on RDC support (record 0017,
   dos-boot.md and dos-driver-limits.md).
6. For an upgrade follow the common page for the installed driver and
   verify the separate loader and core on the start volume. For removal,
   run RDCUMKB d: /U before removing the installed tools. Keep the maker's
   repeat-run and saved-sector instructions on this page (record 0017).

### 5.3. MS-DOS 7/8 and Windows 95, 98 and Me DOS boxes (dos-win9x.md)

1. Identify whether the session is real MS-DOS mode or a DOS box inside
   Windows. For Me, use an MS-DOS 8.0 start disk for real DOS.
2. From real DOS use RDCUINS /DOS if the DOS driver is wanted. Screen:
   win9x-dos-setup.txt shows the CONFIG.SYS and IOS.INI edits. Explain
   the opt-in and the SafeList entry (built, record 0009).
3. Restart into the intended DOS boot choice and use RDCUTRDO /H and /L.
   Explain any CD and WINUSB interface lines that must be loaded by hand
   in MS-DOS mode (built, src/installer/rdcusetu.c). Describe the Me
   start-disk requirement in the page and Setup's proposed notice.
4. Start Windows. Explain controller hand-back, the DOS driver's empty
   drive letters while Windows owns the controllers, and the fresh DOS
   start on return to DOS (D13, records 0002 and 0038).
5. In Windows open a DOS box and read the status. PNG:
   win9x-dos-box.png shows the DOS-box window and the DOS tool's
   hand-over status. Use the separate Windows 95 page for the native VxD.
   For native Windows 98 and Me use rdc-usb-windows (D20).
6. Read the DOS-box memory row, then follow changing-settings.md or
   upgrade-remove.md. Restart into DOS to verify the resulting boot
   choice and SafeList change.

### 5.4. Windows 1.x and 2.x (win12-mouse.md)

1. Check the Windows edition and mouse limits in the existing page.
   Windows/386 2.x is outside the supported systems (D15).
2. On Windows 1.0x under MS-DOS 5.0 or later, load SETVER.EXE and give
   WIN100.BIN its version-table entry (usb-tree.md). Exit to DOS and
   install RDCUDOS.SYS using the DOS page. Screen:
   win12-dos-start.txt shows the driver and the USB pointing device in DOS
   after restart (built, records 0003 and 0009).
3. In Windows Setup select the Microsoft mouse for the applicable edition.
   Screen: win12-mouse-choice.txt shows the DOS text-mode Setup choice.
   The RDC installer leaves Windows files as found (D14). The DOS
   INT 33h interface and the BIOS pointing-device packets used by
   Windows 2 are described in the existing page.
4. Start Windows and try the pointer in an application. PNG:
   win12-pointer.png shows the pointer on the Windows 2.03 desktop. Keep
   the edition-specific pointer and wheel limits next to this step.
5. Use the DOS tool before Windows starts or after exiting. Consult
   usb-tree.md for RDCUTR12.EXE where available (record 0043).
6. Use the DOS memory row and the shared settings and upgrade/remove
   pages. Revisit Windows Setup separately if changing its mouse choice.

### 5.5. Windows 3.x real and standard mode (win3-real-standard.md)

1. Exit to DOS and select the Windows installation with RDCUINS /W:windir.
   Explain the built /STD requirement and the Phase 7 mouse selection
   change (record 0009 and the roadmap's decision on the mode).
2. Review SYSTEM.INI [boot], WIN.INI wheel and group changes and the
   files copied. Screen: win3-standard-setup.txt shows the selected
   Windows and the mouse and group entries. Link the opt-in /COMM
   procedure and the applicable sound, mixer and camera pages for the
   files carried in the package (records 0006, 0009, 0016, 0035, 0036).
3. Restart DOS, then use WIN /R on Windows 3.0 or WIN /S where supported.
   For Windows 3.0 real mode also restart DOS after switching COMM.DRV
   in either direction (win3-comm.md).
4. In Program Manager open RDC USB. PNG: win3-standard-group.png shows
   Read Me and Uninstall. The group opens the manual in Notepad when
   RDCUSB.TXT was bundled (built, record 0009).
5. Try the mouse and wheel and open the USB Tree. PNG:
   win3-standard-tree.png shows the selected device and its details.
   Go to the DOS tool for the DOS log and controller report.
6. Check the conventional memory table and change the wheel and driver
   settings through changing-settings.md. For upgrade or removal use
   upgrade-remove.md, including the Windows 3.0 exit-to-DOS route.

### 5.6. Windows 3.x 386 enhanced mode (win3-enhanced.md)

1. Identify Windows 3.0 or 3.1x, check the memory table and select a DOS
   boot configuration that loads RDCUDOS.SYS low (Phase 7, record 0010).
2. Run Setup from DOS. Setup writes only the 3.1x selector until the
   Windows 3.0 clock and stall checks pass (record 0010, sections 19.1
   and 19.8). Place the matching RDCUW30.386 or RDCUENH.386
   beside the DOS driver on media accessible during hand-over. Document
   the corresponding /WINVXD selector. Screen: win3-enhanced-setup.txt
   shows the DOS line and image selection (proposed installer integration).
3. Restart DOS and start Windows in enhanced mode. Describe the 1605h
   startup structure, the shared DOS switches and the effect of choosing
   a boot entry without the DOS driver: Windows starts with RDC USB
   service off. The startup structure supplies the image path and Setup
   leaves the SYSTEM.INI [386Enh] load entries as found (record 0010).
4. Open the USB Tree and check the controller status in Windows. PNG:
   win3-enhanced-tree.png shows the status and controller list. Describe
   input, storage and tool behavior for the shipped Phase 7 configuration.
5. Exit to DOS and check RDCUTRDO /H and /L for the return to DOS service
   at 1606h. Explain the status or log to inspect if the offer is declined.
6. Use changing-settings.md for the shared switches and upgrade-remove.md
   for replacing or removing the DOS driver and companion images together.

### 5.7. Windows 95 Plug and Play (win95-install.md)

1. Identify the Windows 95 edition and remove an existing conflicting
   Windows USB package. Explain the installer refusal and startup check
   against rdc-usb-windows (D21, record 0038).
2. Run RDCUINS for the selected Windows 95 installation using the
   proposed DOS preparation route. Explain the files, INF placement
   and conditional /DOS and IOS.INI edits. Screen: win95-prepare.txt
   shows the installation selected and the files to be copied.
3. Run the Windows-side capture step that records the bindings (proposed,
   task 4.18). Then, in Device Manager, select the controller and the
   supplied INF using the edition's driver-selection path. PNG: win95-controller.png
   shows the controller and driver selection. Parity reference:
   usbwin:README.md, "Installation", and usbwin:MANUAL.md, section 3b.
4. Restart as requested. Confirm the RDC controller entry and pointer.
   PNG: win95-installed.png shows the installed controller properties.
   Explain the VxD's fresh start after DOS hands back its controllers
   and the replacement mouse driver's PS/2 support (record 0038).
   Distinguish a Windows-only start from a boot choice that omits a DOS
   partner needed for hand-over. Say that the VxD does not
   need the DOS driver.
5. Read the Windows locked-memory row and use the Windows diagnostics;
   use the DOS tool for real DOS or DOS-side state. Cross-reference
   dos-win9x.md for DOS sessions and changing-settings.md for settings.
6. For upgrade or removal follow upgrade-remove.md and the controller
   binding and original mouse restoration steps here, then restart and
   check Device Manager. The Windows 95 installer flow is proposed
   under Phase 11.

### 5.8. Upgrade and removal (upgrade-remove.md)

1. Exit to DOS for the DOS installer and uninstaller. Identify the
   installation directory and each Windows installation to change.
2. Record the current switches, installed files and originals kept.
   Screen: upgrade-inventory.txt shows the proposed read-only inventory.
3. Run the newer installer on the existing directory. Explain the built
   staged swap and preserved options without /O (record 0009). Identify
   version checking and downgrade refusal as proposed work.
4. Restart into each affected boot route and check the driver, the
   settings and the applicable Windows tool using its system page.
5. To remove, undo any separately made start volume first. Run RDCUUNI
   from DOS, or use the Windows 3.x group item and follow its exit or
   restart instructions. PNG: remove-win3-group.png shows the Uninstall
   item. Screen: remove-summary.txt shows the uninstaller's list
   before confirmation (built, records 0009 and 0017).
6. Review restoration. Explain the proposed .RDU rule: restore original
   bytes only when the post-install file still matches and no
   predecessor's state is replayed (section 1.7), and remove the
   installer's entries individually where there are other edits. Explain
   /K and /W:windir and the separate Windows 95 device restoration.
   USBWIN 1.3's kept-original reference is usbwin:MANUAL.md, section 3 (Uninstall paragraph),
   and usbwin:src/tools/winsetup.c, lines 19 and 762.
7. Restart and check the affected boot menus, Windows driver selections
   and any retained files.

### 5.9. Changing settings (changing-settings.md)

1. Read the current DOS driver line in the active boot configuration.
   Explain /SHOW (DRAFT) when the proposed inventory is available.
2. Find the supported switch, units and default in dos-driver-switches.md
   or SETTINGS.TXT. For controller selection read the PCI locations
   from RDCUTRDO /H (built, record 0012).
3. From DOS rerun RDCUINS in the installed directory context, giving
   /O followed by the complete desired driver switch list. Keep the
   other Setup selections appropriate to the system. Screen:
   settings-options.txt shows the command and resulting line. /O
   consumes the remainder of the command line (built, record 0009).
4. Use the relevant file and key reference for RDCUBOOT.CFG,
   RDCUSND.VOL and WIN.INI wheel and tree settings. In enhanced mode
   the DOS driver line also supplies the VxD settings (record 0010).
   PNG: settings-tree-speed.png shows the USB Tree's Mouse speed dialog.
5. Restart the affected environment for startup settings and check the
   startup report and RDCUTRDO /H or /L. Explain which tree controls
   act during the session and where the tree saves settings. Mouse speed
   applies immediately and OK saves RdcUsbMouseSpeed in WIN.INI under
   [RdcUsbWheel] (usb-tree.md).
6. To reverse a change, reapply the previous complete switch list or
   restore the previous value in the applicable file. Follow the
   system page for the restart and diagnostic check.

### 5.10. Page set, captures and manual

**Proposed.** Use docs/using/README.md as the index. Keep the DOS install,
DOS boot and Windows 1/2 URLs for their revised system pages. Merge
dos-usb-boot.md into dos-boot.md and update incoming links before retiring
the duplicate. Move the shared installation and removal material from
dos-driver-install.md to upgrade-remove.md, and its Windows routes to the
applicable system pages. Keep win3-mouse.md for manual setup and wheel
reference, and win3-comm.md, sound.md, dos-sound.md, cameras.md, usb-tree.md,
dos-tool.md, dos-driver-switches.md, dos-driver-limits.md, dos-cd-drives.md,
thunderbolt.md, dos-benchmark.md, winusb-interface.md, dos-usb-transfers.md,
dos-usb-transfer-example.md and release-notes.md as linked references.
Remove testing statements from revised usage text and retain relevant
readings under docs/testing.

Capture the screens from later guest runs of Setup and the corresponding
restart, Windows selection, tools and removal in those installations. For
a text screen transcribe the visible lines and preserve their order. For a
Windows screen capture the relevant window and omit unrelated personal
details. No captures are supplied by this record. The DOS-only install and
USB start disk pages use text screens throughout. The other pages use PNGs
only for Windows windows and dialogs. In RDCUSB.TXT every page is text
mode only, including the Windows 1/2, Windows 3.x, Windows 95 and DOS-box
pages. A short instruction at the same step identifies the control or
result shown online.

**Built.** docs/using/manual.txt is a maintained text assembly with
numbered subjects and some wording placeholders. Task 12.6 and record
0013 P2 put it in the package as RDCUSB.TXT. The installer copies
RDCUSB.TXT when present beside itself and the Windows 3.x group opens
it in Notepad (record 0009, sections 4.1 and 4.11).
scripts/build.ps1 invokes scripts/check-text.py, which rejects a manual
of 48,000 bytes or more (the maintainers raised the ceiling from 40,000 for
reading in EDIT). No page-to-manual assembly script is present in
the build scripts. The current file is 42,216 bytes in this checkout.

**Proposed.** Mark the compact manual text in each procedure with stable
section identifiers and assemble those sections in the index order.
Preserve the step numbers, prerequisites, commands, restart, settings and
restore steps and the memory rows. Include the applicable driver switches
and settings in one shared reference. Use compact cross-references, trim
duplicate explanations and long sample reports, and leave extended tools
and examples to the reference pages. Emit plain ASCII with CRLF, count the
final bytes after conversion and fail at 48,000 or more. Check that the
tracked manual reproduces from these sections and that the package copies
the identical bytes as RDCUSB.TXT beside RDCUINS.EXE.

The existing scripts/check-switches.py and scripts/check-settings.py
compare source readers with usage documentation. Keep those checks and
extend coverage to every switch and key of the shipped installer, drivers
and tools, including values and defaults where checked. A proposed
scripts/check-using.py (DRAFT name) checks the expected page set and index,
consecutive steps and caption placement, fenced text captures and PNG
links. Each image reference must resolve with exact case, and each
published image must be referenced by a step. Check ASCII and CRLF
through scripts/check-text.py. That check currently treats every tracked
or unignored file as text. To track the proposed PNGs, provide an explicit
exception limited to the referenced PNG files under docs/using/images,
validate their PNG signature there, and retain the text check for all
pages, transcripts and manual output.

Found on the way. The current usage page describes /STD for real or
standard mode. The Phase 7 installer change to write the mouse driver
for all modes is future work. The Windows 95 guide also needs to align
the existing DOS limits page's BIOS hand-back wording with record
0038's Phase 11 fresh-start route.

## 6. Memory footprint guidance

**Proposed (1221).** Each system page gives the cost at startup and
during use. Report conventional and upper memory separately, plus XMS
and locked Windows pages where applicable. Name the boot route, memory
manager, load placement, pool choice and device inventory behind a
figure. Separate bytes on disk, installed resident bytes, peak
application allocation and total machine RAM. Report preserved DOS
memory separately from allocations belonging to Windows and from
memory free to programs in a DOS box.

### 6.1. Sources and tables

**Built evidence.** In scripts/build.ps1 the DOS shell is assembled
flat by NASM. Its nominal resident boundary is resident_end in
src/dos/rdcudos.asm; the span the report prints is res_end, which the
IRQ path changes (src/dos/rdcuinit.inc), so each figure names the
switches it was read with. docs/testing/dos-host-programming-interface.md
records the boundary read from the assembly listing. The /V startup
report and MEM /C provide different quantities, the resident span and
the DOS-reported placement and allocation. Use both when filling the
table. The DOS build log reports RDCUCORE.BIN file bytes, image bytes
with BSS and stack, page table overhead, and fit at both pool limits.
It computes those from the image header, core window and pool
constants. Its linker map gives the linked region details.
docs/testing/build-checks.md, "The DOS pool maximum after the serial
bridges", records the current maximum. The Contract image tables in
docs/testing/dos-serial-integration.md record historical file and
resident image sizes and window headroom. Those image sizes go with
their build and pool limit.

The rows marked "not yet measured" are the proposed release-manual
rows and say so until a matching reading exists. The rows marked
design evidence are emulator readings of their own configurations,
kept here as evidence and not carried into the manual.

#### MS-DOS and FreeDOS

| Component and mode | Resident bytes | Conventional / upper bytes | XMS pool (KB) | Source |
|---|---:|---|---|---|
| RDCUDOS.SYS, release DEVICE and DEVICEHIGH | not yet measured | not yet measured | 3840 default and minimum, up to 6720 with /POOL:n | NASM listing and /V for the resident span, MEM /C for each placement, dos-driver-switches.md and build-checks.md for the pool |
| Design evidence only (an emulator reading, not a release figure): DOS shell, build at 2fd8663 | 9,707 | not yet measured | not yet measured | docs/testing/dos-host-empty-letters.md, resident part |
| Design evidence only (emulator reading): MS-DOS 6.22, EMM386 NOEMS, DEVICEHIGH | not yet measured | 0 / 16,288 | not yet measured | docs/testing/dos-host-edges.md, CALLCOST table |
| Design evidence only (emulator reading): FreeDOS 1.4, JEMM386 NOEMS, DEVICEHIGH | not yet measured | 0 / 16,160 | not yet measured | Same table, FreeDOS loaded-high row |
| Core image, stack, tables and complete XMS block, release | not yet measured | Nothing | Pool plus build and alignment overhead | DOS build log and core map, confirm complete block with /V |

Explain when a suitable UMB is available and when to use DEVICE instead.
Retain the FreeDOS/JEMM386 workaround for a BIOS USB disk present at
boot (dos-driver-limits.md). Loading high changes where the shell is
kept. The core and pool still use XMS.

#### USB start disk

| Route | Hidden conventional | Extended blocks kept | Total RAM guidance | Source |
|---|---|---|---|---|
| Loader alone | About 11 to 14 KB including the VCPI case | About 5 MB for loader tables, image and pool | 7 MB by size arithmetic for the BIOS reservation described in the source | dos-boot.md, "The memory it keeps", record 0042 section 3.3, loader symbol map and startup memory line |
| Loader plus RDCUDOS.SYS at default pool | Same loader reservation plus shell, release shell not yet measured | Loader block stays hidden and the DOS driver takes its own block | 11 MB by the same arithmetic | Same sources plus DOS build log and MEM /C |

Explain that firmware reserves vary, the loader takes memory from
2 MB or above, and /NOHIDE does not recover that memory. The larger
DOS pool requires more room, as shown in dos-boot.md.

#### MS-DOS 7/8 and Windows 95, 98 and Me DOS boxes

| Session | Conventional / upper bytes | XMS pool or retained block | Source |
|---|---|---|---|
| Real DOS with driver | not yet measured | 3840 KB default pool, up to 6720 KB | dos-driver-switches.md, release /V and MEM /C in the actual DOS boot |
| DOS box after boot with RDCUDOS.SYS | not yet measured | not yet measured | Compare matching boots and DOS-box MEM /C and free-memory readings, then correlate with the DOS startup log and Windows ownership |
| DOS box after boot without RDCUDOS.SYS | not yet measured | not yet measured | Use the same Windows edition and DOS-box configuration as the comparison baseline |

Tell the reader which costs are carried from DOS after hand-back and
what the box can use. An empty DOS USB drive letter does not account
for the shell or its XMS block.

#### Windows 1.x and 2.x

| Component | Conventional / upper bytes | Extended allocation | Source |
|---|---|---|---|
| DOS shell while Windows runs | not yet measured | 3840 KB default pool, up to 6720 KB | DOS build and startup data, MEM /C before Windows, dos-driver-switches.md |
| RDCUTR12.EXE when open | not yet measured | not yet measured | rdcutr12.map and runtime allocation reading, record 0043 |

Explain the DOS ownership and report the optional tree's running
cost separately from the DOS driver.

#### Windows 3.x real and standard mode

| Component | Conventional memory used | Other allocation | Source |
|---|---|---|---|
| DOS shell and core | not yet measured | 3840 KB default XMS pool, up to 6720 KB | DOS table and release boot readings, dos-driver-switches.md |
| RDCUMOUS.DRV while loaded | not yet measured | not yet measured | rdcumous.map fixed code/data plus loader allocation reading |
| RDCUWHL.EXE while running | not yet measured | not yet measured | rdcuwhl.map plus runtime heap and stack reading |
| RDCUTR16.EXE while open | not yet measured | not yet measured | rdcutree.map plus runtime allocations, including request buffer |

Use the maps emitted by scripts/build.ps1 for code, data and declared
stack and heap sizes. Measure conventional memory separately in real
and standard mode. Count the application's actual runtime storage and
attribute protected-mode allocations by location. Show what leaves
with the application and what remains loaded while Windows runs.

#### Windows 3.x 386 enhanced mode

| Installed RAM | Largest contiguous VMM grant at Device_Init | VxD heap and separate locked XMS DMA pool | Source |
|---|---|---|---|
| 4 MB | not yet measured | not yet measured | Record 0010 section 19.3 and docs/testing/win386-pool-model.md, proposed reading on Windows 3.0 and 3.1 |
| 8 MB | not yet measured | not yet measured | Same sources, separate grant and demand measurements on each VMM |
| 16 MB | not yet measured | not yet measured | Same sources, separate grant and demand measurements on each VMM |

These RAM configurations come from the pool model's fixture and
measurement plan. Report the selected heap and DMA rung, the loaded
VxD's segments from the matching release map, the DOS shell and
pool still held during Windows, and any retained DMA block on exit.
State whether the grant covered the eligible controllers and
devices and how a declined start appears in the log. Keep synthetic
model budgets out of the user-facing footprint.

#### Windows 95 Plug and Play

| Component | Locked bytes or pages | Source |
|---|---|---|
| RDCU95.VXD fixed segments | not yet measured | Matching Phase 11 release VxD linker map and loaded lock report |
| Shared VxD pool and DMA pages while controllers are active | not yet measured | Runtime _PageAllocate and stop accounting, record 0038 sections 4 and 5 |
| DOS driver memory carried into Windows or a DOS box | not yet measured | DOS/Windows session table above, with the selected /DOS route recorded |

Distinguish static locked memory from runtime pool, per-controller
usage and any allocation retained after a failed stop. A Windows
95 VxD that starts owns its own allocations after the fresh start
(record 0038).

### 6.2. Installer summary, small machines and size checks

**Proposed (1221).** At the end of Setup print the selected system and
load route, resident shell bytes from the matching build, expected
conventional or UMB placement, the effective DOS pool and whether
the startup or Windows allocation still needs a runtime reading.
For the start disk give the separate loader and hand-over RAM rows
when that route is selected. For enhanced mode and Windows 95 label
grants and locked pages as runtime figures. Setup runs before the
restart and cannot know the actual UMB placement or Windows grant.
Supply its static figures from the same build output used for the
tables and use "not yet measured" where there is no applicable
reading. Wording is DRAFT.

**Built behavior, proposed guidance.** Start with the default pool
on a small machine. Use /NOHID or /NOMSC if the corresponding USB
input or storage service is unnecessary. These switches reduce the device
demand on the pool; the XMS block taken stays the configured size, so they do not return extended memory. /NOMSC can leave a BIOS-served boot disk unserved and /NOHID a keyboard that the BIOS served; keep a working input device and the boot disk in mind. Check the BIOS boot disk and keep an input
device that works with the chosen setting. Use /NOUHCI, /NOOHCI,
/NOEHCI or /NOXHCI to leave a whole controller type to the BIOS, or
/HC:list to select the necessary PCI controllers and account for EHCI
companions. Read RDCUTRDO /H and the startup log to verify which
controllers are served. Use a larger /POOL only when the device set
needs it and XMS can hold the complete allocation. Values below
3840 KB are clamped to 3840 KB and the maximum is 6720 KB. See
dos-driver-switches.md and dos-driver-limits.md, "How many controllers
and devices".

**Proposed check.** Keep the current core-window failure in both
builds. Add a comparison of the NASM resident boundary and linker
map/header fields with a checked-in baseline keyed by release
target, variant and dependency pins. Store runtime readings with the
DOS/VMM version, memory manager, inventory and switches and compare
only like configurations. Report the metric, old and new values,
delta and source. Reject a stale published figure or an unexplained
increase until the baseline and derived manual and installer figures
are reconciled. Check missing fields as missing and do not fill them
with file sizes.

Found on the way. Older serial-integration size tables use the pool
limit of their build. The current 6720 KB figure is recorded in
build-checks.md and dos-driver-switches.md. The build's core-window
report alone does not give the DOS shell's UMB use or a Windows
runtime grant.

## 7. Gaps and proposed tasks

Each is a proposed task of `docs/roadmap.md` (Phase 4 for the installer, Phase 12 for the download and the documents), none ticked. Task numbers 4.10 to 4.25 and 12.10 to 12.15 are this record's (they continue the roadmap's lists, which `scripts/check-lists.py` requires to be unbroken; a number is stable once adopted (D10), and a clash with another branch is settled when the branches meet); each waits for its question where one is named, and a task whose question is open does not start before the maintainers answer.

| Task | What | Question | Section |
|---|---|---|---|
| 4.10 | `RDCUINS.EXE` `/Y` and `/Q` (stopping where the list of Windows installations was cut at 16), and the exit codes of both programs documented, including that the maker's failure does not change `RDCUINS`'s status (the uninstaller's usage line gains its `/Y`) | 1203 | 1.3 |
| 4.11 | `RDCUINS /SHOW`: the read-only report of what is installed; the repeated `/O` documented as the way to change a switch | 1204, 1222 | 1.4, 1.5 |
| 4.12 | `RDCUINS.LOG`, one line per change, removed with the package files | 1205 | 1.5 |
| 4.13 | Upgrade in place: the package's version recorded, a downgrade refused, the switches, the originals and `RDCUSND.VOL` kept | 1206 | 1.6 |
| 4.14 | Uninstall with another package's edits in the same file: the written bytes recorded, the original put back byte for byte only where the live file still equals what Setup wrote and no predecessor's state is replayed, otherwise this installer's lines and keys removed; both orders of removal tested | 1207 | 1.7 |
| 4.15 | The installer's package list brought up to date: `RDCUTR16.EXE`, `RDCUTR12.EXE` (the Windows 1.x and 2.x Tree, started from the MS-DOS Executive), `RDCUTRFS.EXE`, `RDCUXFER.EXE` and `OEMSETUP.INF` copied, the Program Manager group given the Tree and the mixer items | 1201, 1220 | 2, 3.4, 3.5 |
| 4.16 | Setup finds the payload of the other folders by relative path from its own folder, and names a missing sibling folder before it changes anything | 1202 | 2 |
| 4.17 | The enhanced mode step of Setup: the mouse driver and the Windows items for every Windows 3.x, Windows for Workgroups 3.11 included, `/STD` dropped (question 1209), `RDCUENH.386` and its Windows 3.0 variant staged beside the DOS driver, the gated `/WINVXD:31` selector written to each configuration's own line, never through `/O` and conflicts between Windows installations of different VMM targets reported, Windows 1.x and 2.x kept as they are | 1209 | 3.5, 3.6 |
| 4.18 | (The later Phase 11 release.) The Windows 95 step of Setup: the VxD, the port driver, the mouse driver and the INF files staged, `IOS.INI`, queued replacements of files in use as one set with recovery, and the Windows-side step that records the controller and mouse bindings before Device Manager changes them | 1210 | 3.7 |
| 4.19 | (The later Phase 11 release.) The Windows 95 removal: the recorded controller and mouse bindings put back from Windows before the files they name are deleted, an absent record reported, and the Start Menu shortcuts made and removed | 1207, 1210, 1223 | 3.7 |
| 4.20 | The pointer-source contract with rdc-winhid, as a record of this repository (detection by the INT 2Fh signature at INIT, the BIOS PS/2 path off, the registration call and the mailbox source id, every order of loading, and how USB motion reaches the BIOS pointing-device answers that Windows 2.03 reads), before rdc-winhid's Stage 3; then its code | 1212, 1213, 1214 | 4 |
| 4.21 | Setup beside the platform's and rdc-winhid's installers: their lines in `CONFIG.SYS`, `SYSTEM.INI` and `WIN.INI` kept, their version markers read, the order of the lines | 1213, 1215, 1216 | 4 |
| 4.22 | `/DOS` on Windows Me: Setup says that Windows Me's own start does not load the line | 1211 | 3.3 |
| 4.23 | The memory figure printed at the end of Setup | 1221 | 6 |
| 4.24 | Requests to the other repositories, written as texts for the maintainers: a backup extension of each package's own (rdc-winhid's installer is derived from the platform's and keeps `.WNP`), the INT 2Fh signature and the registration call, and the Windows 95 installed-stack identities of questions 1065 and 1066 | 1207, 1212, 1216 | 4 |
| 4.25 | Setup recognizes USBWIN 1.3's driver names (`USBWIN.SYS`, `USBWCD.SYS`) among the known DOS USB drivers and names its `UNINUSB.EXE` for them | none (D12) | 1.1 |
| 12.10 | The download assembled in the per-system folders, with `SHA256.TXT`, the licence texts and the notice of rdc-usb-core, and a check of the tree | 1200, 1201, 1217, 1218 | 2 |
| 12.11 | `RDCUSB.TXT` assembled from the system pages; `scripts/check-using.py` (a draft name) holding the page set, the steps, the images and the budget; `scripts/check-text.py` told of the PNG files under `docs/using/images` | 1219, 1220 | 5 |
| 12.12 | The numbered-steps pages, one for each system, with the DOS screens as text and the Windows screens as PNG files; the pages `dos-usb-boot.md` and `dos-boot.md` merged | 1219, 1220 | 5 |
| 12.13 | The memory tables of section 6 filled from the build and from readings, each figure with its source | 1221 | 6 |
| 12.14 | A check that holds the footprint figures against a baseline kept for each release target | 1221 | 6 |
| 12.15 | The disagreements between the documents and the code found while writing this record, mended: the installer's synopsis in `README.md` without `/COMM`, the uninstaller's usage text without `/Y`, `dos-cd-drives.md` on FreeDOS, the DOS limits page on the hand-back to the BIOS at Windows' start against record 0002, section 4.35, and the root `README.md` on the enhanced mode images | none | 1, 3 |

Decided exclusions, not gaps: USBWIN's linking of `WINMOU12.DRV` into Windows 1 and 2 (D14; question 1208 asks only whether to amend it), its desktop shortcuts on Windows 9x (the standing rule of no desktop icons), its WDM bridge for Windows 98 and Me (D20) and its PS/2, I2C and PCI relocation parts (D4). Task 7.x and 11.x work that already exists is not repeated here: the Windows 95 mutual exclusion is tasks 11.11 and 11.14, the early USB boot read is task 11.6, the enhanced mode driver's own readings are tasks 7.2 to 7.6.

Checks that exist and hold this work: `scripts/check-switches.py`, `scripts/check-settings.py` and `scripts/check-text.py`.

## 8. Questions for the maintainers

Each is also a numbered question of `docs/roadmap.md`, "Open questions". Those marked "decided by the maintainers" are the maintainers' own choice; those marked decided were taken under the maintainers' standing instruction, not by the maintainers; those marked open are for the maintainers. Questions 1200 to 1229 are this record's block; 1224 to 1229 are kept free.


1200. **The download's layout** (section 2). (a) Per-system folders: `dos/`, `win1-3/`, `95/`, `tools/`, and at the root `readme.txt`, `SETTINGS.TXT`, `LICENSE`, `LICENSE-docs.md` and `SHA256.TXT`, as rdc-winhid's task 8.7, the platform's release layout and rdc-usb-windows's download name their folders. (b) One flat folder, as `RDCUINS.EXE` copies from today. Recommended: (a): the sibling repositories ship or plan folders of these names (rdc-usb-windows ships `95/` and others; rdc-winhid's task 8.7 and the platform's release layout plan `dos/` and `win1-3/`), and a user who has more than one package finds the same names; the installer is still run from DOS in `dos/`. Decided by the maintainers: (a).

1201. **What `dos/` holds** (section 2). (a) The DOS driver, the DOS programs, the installer and every file for Windows 1.x to 3.x in real and standard mode, as rdc-winhid's task 8.7 puts them. (b) A separate folder for Windows 3.x. Recommended: (a): the installer copies these files together from one place, and Windows 1.x to 3.x real and standard mode run on the DOS driver. Decided by the maintainers: (a).

1202. **How `RDCUINS.EXE` finds the files of the other folders** (section 2). (a) By relative path from its own folder: the download's tree stays together, as USBWIN's `bin` tree does (`usbwin:README.md`, "Repository layout"), and Setup says plainly which sibling folder is missing. (b) The user copies everything into one folder first. Recommended: (a): it is USBWIN's way and the user copies nothing by hand. Decided by the maintainers: take all recommended, so (a).

1203. **Unattended installation** (section 1.3). (a) Add `/Y` (no questions; takes every Windows found, as `/ALL` does, and stops on any ambiguity) and `/Q` (quiet) to `RDCUINS.EXE`, with documented exit codes. (b) Rely on redirected input alone: Setup asks the selection only on a console and takes every Windows found without asking when input is redirected, and the start-disk maker's offer still reads input. Recommended: (a): the uninstaller already has `/Y`, and a script should not depend on how input is redirected. Decided by the maintainers: (a). The switch names `/Y` and `/Q` are final; the exit codes are documented with them.

1204. **Seeing what is installed** (section 1.5). (a) `RDCUINS /SHOW`, read-only: the versions, the driver's line and switches, the Windows installations set up, the originals kept and the journal's state. (b) None; the user reads `CONFIG.SYS` and the INI files. Recommended: (a): a support request starts from this list, and USBWIN's `INSTUSB` with no argument already says what it will do. Decided by the maintainers: (a).

1205. **An install log** (section 1.5). (a) `RDCUINS.LOG` in the installation folder, one line for each change made, removed with the package's files. (b) The screen only. Recommended: (a): the installer's changes to several files are otherwise known only by comparing them with the originals. Decided by the maintainers: (a).

1206. **Upgrade in place** (section 1.6). (a) A newer `RDCUINS.EXE` run over an older installation replaces the files through the staged swap, keeps the switch list (one list, which Setup writes to every eligible configuration's line) and the originals saved by the first installation, and refuses a downgrade; the staged swap makes each file whole, not the whole upgrade, and a rerun completes or undoes an interrupted swap from the journal. (b) The user runs the older uninstaller first. Recommended: (a): USBWIN keeps the old options unless `/O` is given and saves its originals once (`usbwin:MANUAL.md`, installation), and the staged swap already makes a replaced file whole or not at all. Decided by the maintainers: take all recommended, so (a).

1207. **Uninstall where another package edited the same file** (section 1.7). (a) The kept original is put back byte for byte only where the live file still equals what this installer wrote and the original holds no predecessor's state that a later package has since changed or removed; otherwise, or where either test cannot be made, only this installer's lines and keys are taken out, and the uninstaller says so. Each package keeps its originals under its own extension. (b) The original is always put back, which drops the lines of any package installed after this one. Recommended: (a): the built uninstaller already keeps later edits of the user by comparing the text after its own edits are reversed with the original (record 0009, section 5); (a) adds the comparison of the live file with what Setup wrote, for the other rdc packages that edit `CONFIG.SYS`, `SYSTEM.INI` and `WIN.INI`, and is new behavior (task 4.14). Decided by the maintainers: take all recommended, so (a).

1208. **Windows files that USBWIN rewrites** (section 3.4). (a) Keep D14 and every file of Windows as it is: on Windows 1.x and 2.x the user picks a Microsoft mouse in Windows Setup; DOS programs use INT 33h, Windows 2.03's own pointer reads the BIOS pointing-device packets (record 0003) and Windows 1.04 draws no pointer in the recorded configuration, as built; a MIDI mapper is chosen in Windows' own Control Panel. (b) A request to amend D14 and the no-binary-patching rule of `AGENTS.md` (and to reopen question 1109, where the maintainers chose to keep D14), not an option inside it: an opt-in mouse module chosen through Windows Setup's OEM selection, with the original kept and restored. USBWIN links `WINMOU12.DRV` into `WIN100.BIN` and `WIN200.BIN` and keeps `WIN?00.WUB` and `WIN?00.WUO`, and edits the binary `MIDIMAP.CFG` (`usbwin:MANUAL.md`, installation; `usbwin:src/tools/winsetup.c`); that rewrites Windows' own files, which `AGENTS.md` forbids, so the `MIDIMAP.CFG` edit stays out in either option. Recommended: (a): it restates D14, the rule of `AGENTS.md` that no binary is patched and the maintainers' answer to question 1109; (b) stays a note for the maintainers. Decided by the maintainers: take all recommended, so (a).

1209. **`/STD` once the enhanced mode driver exists** (section 3.5). (a) `/STD` is accepted and ignored, with a note, once the mouse driver is written for every Windows 3.x as question 133 decides. (b) It is dropped. Recommended: (b): no DOS release is published and no script depends on `/STD`; (a) is kept only if it costs nothing. Decided by the maintainers: take all recommended, so (b).

1210. **The install route on Windows 95** (section 3.7). (a) `95/` carries the INF files; `RDCUINS.EXE` (from DOS or a DOS box) prepares the files, the INF files and `IOS.INI` as USBWIN's `INSTUSB.EXE` does, and a Windows-side step records the controller and mouse bindings before the user picks the controller in Device Manager (Windows 95: Remove, then Refresh); a Windows-side `SETUP.EXE` is a later task. (b) A Windows `SETUP.EXE` first, as rdc-usb-windows documents (its `readme.txt` names `SETUP.EXE`) and rdc-winhid plans (its task 5.8, not ticked). Recommended: (a): it is USBWIN's route (`usbwin:MANUAL.md`, section 3b), but it needs a Windows-side step for the bindings; the choice waits for the Phase 11 release. Decided by the maintainers: take all recommended, so (a). It belongs to the later Phase 11 release.

1211. **`/DOS` on Windows Me** (section 3.3). (a) As built: `/DOS` writes the line into the boot drive's `CONFIG.SYS`, and Setup says (a new notice, task 4.22) that Windows Me's own start does not load it, so that the driver serves MS-DOS 8.0 started from a start disk, which has a `CONFIG.SYS` of its own to put the line in. (b) `/DOS` is refused on Windows Me. Recommended: (a): the line is harmless and the guide gives the start disk's steps. Decided by the maintainers: (a). The notice's wording stays a draft until the maintainers see it in full.

1212. **One INT 33h owner beside rdc-winhid** (section 4). (a) This repository owns INT 33h and the pointer-source contract; rdc-winhid owns IRQ 12, the 8042 auxiliary port and the INT 15h C2h answers (its decision 18). `RDCUDOS.SYS` finds rdc-winhid by its INT 2Fh signature at INIT and turns its own BIOS PS/2 path off. (b) rdc-winhid owns INT 33h where it is present. Recommended: (a): it is the split rdc-winhid's record 0001 (section 7.7 and the clarification under its decision 18) assumes; the contract is a record of this repository, written before rdc-winhid's Stage 3, and it must also say how USB motion reaches the BIOS pointing-device answers that Windows 2.03 reads. Decided by the maintainers: take all recommended, so (a).

1213. **The `CONFIG.SYS` order of the two DOS drivers** (section 4). (a) Any order works: only the driver loaded second finds the first at INIT, and the first learns of the second through the registration call. The installers write rdc-winhid's or the platform's line first and `RDCUDOS.SYS` after every block device driver. (b) One enforced order. Recommended: (a): a user's `CONFIG.SYS` is edited by hand and by other installers. Decided by the maintainers: take all recommended, so (a).

1214. **The Windows pointer driver on Windows 3.x enhanced mode and Windows 95** (section 4). (a) This repository's mouse driver is the one (`RDCUMOUS.DRV` on Windows 3.x in every mode after Phase 7; the replacement mouse driver on Windows 95, question 6); rdc-winhid and the platform register as pointer sources and install no second pointer driver. (b) rdc-winhid's own driver serves there until Phase 11; this would reopen question 133 (this repository's mouse driver for every Windows 3.x after Phase 7). Recommended: (a): one pointer driver per machine (rdc-winhid's decision 18). Decided by the maintainers: take all recommended, so (a).

1215. **The platform's VxD and this repository's on Windows 3.x enhanced mode** (section 4). (a) Both may be installed: their VxD ids differ and both answer INT 2Fh 1605h in the chain, in either order; this repository's VxD owns the USB controllers and no other controller's registers. (b) Setup refuses. Recommended: (a): the two own different controllers; both orders, with an unreduced and a reduced platform, are a test case. Decided by the maintainers: take all recommended, so (a).

1216. **The install order of the packages** (section 4). (a) Any order for components that can coexist: each installer detects the others' lines and files and keeps them; the download's `readme.txt` names a recommended order (the platform and rdc-winhid, then rdc-usb-dos, then rdc-usb-windows). On Windows 95 exactly one of this repository's VxD and rdc-usb-windows's stack with rdc-winwdm is installed (D21, question 5), and the second installer refuses. (b) A required order. Recommended: (a): the package a user already has installed decides the order, not the user's choice; the one exclusion is D21's. Decided by the maintainers: take all recommended, so (a).

1217. **The download's text files** (section 2). (a) A root `readme.txt` (the short guide), `SETTINGS.TXT` (every switch and key, as documentation) and the one text manual `RDCUSB.TXT` in `dos/`. (b) One file. Recommended: (a): rdc-usb-windows's download has the first two, and question 636 puts the manual beside the package files. Decided by the maintainers: (a).

1218. **`tools/`** (section 2). (a) `tools/` holds RDCUQUAL (carried, question 4) and the developer programs the installer does not copy; the payload of each system stays in its own folder (`dos/`, `win1-3/`, `95/`). (b) Everything in `dos/`. Recommended: (a): the installer copies only its package list and the per-system payloads are placed by questions 1201, 1202 and 1210. Decided by the maintainers: (a). `RDCUXFER.EXE` goes in `dos/`; `tools/` holds `RDCUQUAL` and the developer programs.

1219. **Screenshots in the user documents** (section 5). (a) Numbered steps with PNG screenshots under `docs/using/images` for the Windows steps, and the DOS text screens as fenced text blocks; captions say what the step shows and nothing about test coverage. (b) Text only. Recommended: (a): the standing rule for usage documents. Decided by the maintainers: take all recommended, so (a).

1220. **The user documents per system** (section 5). (a) One numbered-steps page for each system (install, use, upgrade, remove), assembled into `RDCUSB.TXT` within its 40,000 byte budget. (b) `dos-driver-install.md` alone. Recommended: (a): `dos-driver-install.md` is a switch reference, not a guide for one system. Decided by the maintainers: take all recommended, so (a).

1221. **Memory footprint in the documents** (section 6). (a) A table for each system filled from the build's own check and map (resident bytes, the XMS pool) and from readings (upper memory in use, what a Windows DOS box keeps, a Windows grant), each figure with its source, and the installer prints the build figures at its end and says which runtime figures it cannot know. (b) Prose only. Recommended: (a): a figure written by hand goes stale, one read from the build does not. Decided by the maintainers: take all recommended, so (a).

1222. **Changing a switch after installation** (section 1.4). (a) `RDCUINS /O` again, as built (it writes the one list to every eligible configuration's line; the per-configuration `/WINVXD` selector is kept out of that list), with `/SHOW` to read the current line. (b) A small editor tool. Recommended: (a): `/O` already rewrites the one line and keeps the originals. Decided by the maintainers: take all recommended, so (a).

1223. **Shortcuts on Windows 95** (section 3.7). (a) Shortcut files in the Start Menu's Programs folder, written by `RDCUINS.EXE` and removed by `RDCUUNI.EXE`; no desktop icons (the standing rule), where USBWIN writes shortcuts on the desktop. (b) None on Windows 95. Recommended: (a): the tools are otherwise found only in Windows' folder. Decided by the maintainers: take all recommended, so (a). It belongs to the later Phase 11 release.

## 9. What changes, what stays, and how it is tested

**Changes, once agreed:** the installer and the uninstaller (tasks 4.10 to 4.25), the download's layout and the documents under `docs/using` (tasks 12.10 to 12.15), and, with the maintainers' answers, a contract record for the pointer source.

**Stays:** the DOS driver and its switches, the drivers of Windows 1 to 3, the installer's journal, the staged swap and the originals kept once as `.RDU`, D12, D13, D14, D36 and the rule that no binary is patched. This record changes no code (task 4.20's contract will change the DOS driver's) and adds no file but itself and its rows in `docs/design/README.md` and `docs/roadmap.md`.

**Tested:** nothing is run by this record. Each task above carries its own host tests (`tests/installer`) and, where it changes what an installation does on a system, the guest readings that task names; a reading of an installation's files before and after install, upgrade and removal is the proof the parts need (the Windows 1 and 2 trees byte for byte, `CONFIG.SYS`, `SYSTEM.INI` and `WIN.INI` against their originals, a third-party edit made between install and removal).

## 10. Release 1: how the tasks are built

Questions 1200 to 1223 are decided by the maintainers (take all recommended). This section fixes, for the first DOS release, the details that the tasks of section 7 leave open, for tasks 4.10 to 4.16, 4.21 to 4.25, 12.10, 12.11 and 12.15. Task 4.17 (the enhanced mode step of Setup) is also needed before release 1, since that release waits for Phase 7. It is built as its own task on section 10.4's folder lookup, and question 1209 drops `/STD` with it. Tasks 4.18 to 4.20 and 12.12 to 12.14 are not part of this section. Every new file name, message and exit code here is a DRAFT until the maintainers see it in full (`AGENTS.md`, user-visible strings). The switch names `/Y` and `/Q` are final (question 1203). `/STD` stays in Setup as built until task 4.17 drops it. The package version is the maintainers' (below).

### 10.1 The version and the state file (tasks 4.11, 4.13)

- **The version.** The package version is one constant, `RDCU_PKG_VERSION` in `src/installer/rdcuver.h`. Setup, the uninstaller and `scripts/rdcu-dist.py` all read it. For the first DOS release it is `0.1.0.0` (maintainers), and the download is `rdc-usb-dos-0.1.0.0.zip` with the single top folder `rdc-usb-dos-0.1.0.0/`. Versions compare as four unsigned numbers, most significant first.
- **The state file.** Setup keeps its own state in `RDCUINS.INI` (DRAFT) in the installation folder. It is an INI text file that only Setup and the uninstaller write, and no driver reads it (D36 covers what a driver reads). It holds:
  - `[RdcUsbSetup]`, with `RdcUsbSetupVersion` (the version installed) and one `RdcUsbSetupWindowsN` key, numbered from 1, for each Windows installation set up.
  - `[RdcUsbWritten]`, with one key for each shared text file that Setup edited, named by its full path. The value is the size and CRC-32 of the bytes Setup wrote (section 10.3).
  - `[RdcUsbOriginals]`, with one key for each kept original, named by the edited file's full path: `taken` where this Setup took the `.RDU` itself, `kept` where it found one that it did not take (section 10.3).
  - It holds at most 96 keys beside the installations. In a full one the oldest `done` mark, written record or original's mark of an installation that is not on the list any more gives way to a new key.
  - It is read strictly: a key that does not parse, a repeated key, a version that is not four numbers, or a path that is not absolute makes the file damaged.
- **The state file goes through the journal, in an order that fails safe.** It is never written on its own: each change of it is a staged replacement in a journal transaction of its own (record 0009, section 4.4), placed so that a reset between it and the change it describes leaves the safe reading.
  - The version is raised in a transaction before the package swap. A reset between the two leaves a state that claims the newer version over older files. A rerun of the newer Setup completes the upgrade, and an older Setup refuses, as it should.
  - Where the driver's line in `CONFIG.SYS` or `FDCONFIG.SYS` names another folder with a state file, or, on a first installation into a folder, the default folder has one, the run moves the installation: that state is held to the same version and damage tests, and its Windows installations and keys join the new folder's state, since the uninstaller reads the state of the folder that the line names (the line in `FDCONFIG.SYS` first, where that file is there, as it is the one FreeDOS reads). Of two records of one file the new folder's stays, but for written bytes where the other's are those of the file, and an original that the other took; the group file keys are the other's, and no `done` mark is kept. The old folder's files stay. An installation in a folder of the user's choice whose line was taken out by hand is found only by the uninstaller in that folder; the guide says so.
  - A Windows installation is added to the list in a transaction before its first edit, so that an installation whose edits are cut short is already recorded and the uninstaller cleans it. It is removed from the list in a transaction after the uninstaller's edits of it have all been made.
- **Pending cleanup.** One rule says whether a Windows installation still has something of this package to clean: a probe of it finds this package's entries in its INI files, the `RDC USB` group in `PROGMAN.INI` or its recorded group file, or this package's files in its `SYSTEM` folder that no surviving configuration names (record 0009, section 5: files still named are kept). A driver that another installation's lines name counts as named here too, as it does for the deletion, so the probe never selects an installation for a file the deletion then keeps. An installation whose only remains are files still named is retained: it is not selected for cleaning, and the uninstaller names it and the files kept, so a batch always moves on past it. It stays on the list as long as the state file is kept (by a batch or `/K`); it does not hold the full removal, which deletes the state, and the named files are then the user's to delete. An installation with no entry left and only files that could not be deleted (a driver in its `SYSTEM` folder, the communications pair with its `[RdcUsbComm]` record, or its recorded group file) is incomplete: it is named, the run ends with exit code 1, the state file is kept, and a batch takes such installations only after every one that still has entries. A batch counts, in the state file (`[RdcUsbTries]`, one key for each Windows installation), each installation it took that still has cleanup pending, and the next batch takes the ones with the lowest count first, so whatever keeps one pending never holds back another. Setup takes the counts out. An installation from before versions were recorded has no state file and no counts. The probe goes by the tests the removal itself makes, in the file it edits; an installation with an INI file the uninstaller cannot edit is not taken, and counts as one that cannot be read. An installation that this Setup edits and that is not cleaned for either reason is named, and makes the run a batch; so does a recorded folder where no Windows is found but `WIN.INI`, `SYSTEM.INI` or `PROGMAN.INI` still is. The package, its DOS lines and the state are kept until it is cleaned too, and the run ends with exit code 1. The communications pair is judged as one, as its deletion is, by record 0009, section 5.1's rule: a line of `SYSTEM.INI` keeps the copy whose path it names, and a line of any other file read that names the driver, or a line anywhere that names the helper, keeps both files in every Windows. `CONFIG.SYS`, `AUTOEXEC.BAT`, `FDCONFIG.SYS`, `FDAUTO.BAT` and `IOS.INI` are read for this, and for the other Windows drivers, before anything is chosen and as they then are, comments and Setup's own lines included, since a batch edits none of them. A name written behind a line that the full removal takes out so keeps its file all the same, and the file is named. The full removal edits `FDCONFIG.SYS` and `FDAUTO.BAT` too (record 0009, section 4.2.1), so in all four boot files a line that it takes out keeps nothing, and a line that it leaves keeps every package file it names. In the INI files that a cleanup edits, only what it leaves counts: Setup's own sections and entries go, with any text in them or straight behind them. `/SHOW` reads the same references as the uninstaller, of the recorded installations and the first 16 that its scan finds (a limit of the report). A startup batch file of any other name, or one that these call, is not read (a limit).
- **References before deletion.** Before it deletes any package file, the uninstaller reads the surviving references in every recorded and every found installation, those it skipped or passed over included, and keeps each file that one of them still names (record 0009, section 5). Its `WIN.INI`, `SYSTEM.INI` and `PROGMAN.INI` are read. Where one of them cannot be read, or there are more of those not cleaned than the program can hold in memory (48), every package file counts as one it may name, and is kept. The same rule chooses what the uninstaller cleans and what is taken off the list. The choice is made once every installation is known and its references are read, so the order they are found in does not matter. Every run of either program (a `/NOWIN` run included) first works out, in memory, which recorded installations a probe finds with nothing pending (their removal finished before the list was updated); the limit of 16 below and the choice of what to clean use that pruned list. The pruning is written only with the run's first change of the state file, in that transaction; a run that refuses, or whose confirmation is declined, writes nothing of its own but a batch's counts, without which the same installation would stop every batch (the recovery of an earlier run, section 10.2, step 5, has already been made). Setup prunes only an installation with nothing of the package left at all, which needs no other installation's references.
- **The group file.** Setup asks Program Manager for the group by name, and Program Manager chooses the group file's name, which the uninstaller reads from `PROGMAN.INI`. Before the edit of `PROGMAN.INI`, the uninstaller records that file's full path, size and CRC-32 in the state file (`[RdcUsbGroupFiles]`, one key for each Windows installation), in its own transaction; it replaces the key by a `done` mark after the file is deleted. The probe looks for the recorded file too, so a reset between the two steps leaves the file found by the next run. A file named on the network, with no drive letter, is one the state cannot hold: it gets no record, and a reset between the two steps leaves it. A group file that another Windows installation's `PROGMAN.INI` still names after the run's edits is kept. Where that installation is one a later run cleans, the key stays, and that run deletes the file together with the last entry that names it; else the key becomes the `done` mark. Where the `PROGMAN.INI` of one cannot be read, the file is kept with its record, and the removal is not done, so that a later run settles it. With no record, the group is looked for among the files in Windows' own folder first, where Program Manager makes them, since an entry may name another installation's group. Setup, before it asks for a new group, keeps such a file and its record by the same test on every installation its scan finds, with `/W:` too, and those the state lists, and asks for no group, with a warning. The entries that go are every one, in every installation the run cleans, that names a group file the run deletes. Where such a record exists for an installation, the uninstaller settles it first, before its group cleanup:
  - Where `PROGMAN.INI` still has a `[Groups]` entry naming the recorded file and the file still has the recorded size and CRC-32, the edit of `PROGMAN.INI` never took place: the normal group cleanup runs on that entry, not on another group of the same name, takes out every entry that names the file, and deletes the file. The record is kept until the file is deleted.
  - Where an entry names the recorded file but the file differs, it cannot be told whether that is this package's group changed by the user or a group made again since, and the safe reading is taken: the group is left, file and entry, named as left, and the record is replaced by a `done` mark.
  - Where no entry names the recorded file, the edit took place: the file is deleted where it still has the recorded size and CRC-32, and left otherwise. The record is then replaced by a `done` mark for that installation.
  - With a `done` mark, no later run takes an `RDC USB` group of that installation for this package's: one made since is the user's, and it is left and named. The mark stays in the state file until the state file itself is deleted with the package's files, or until Setup asks for a new group for that installation. Setup takes the mark, or a record left by a removal that did not finish (its file deleted first where no entry names it), out in a transaction of its own just before it writes that request, so that the new group is this package's. Where that file cannot be deleted, or `PROGMAN.INI` cannot be read, the record stays and Setup asks for no group, with a warning.
  - Where the recorded file cannot be deleted, the record stays as it is and the state file is kept with it, so that the next run tries again. The run says so and exits 1.
  - No record is made where there is no state file to hold it (an installation from before versions were recorded).
  - A shared file's `[RdcUsbWritten]` value is written in a transaction after that file's edit. A reset between them leaves the earlier value or none. The uninstaller reads either as a file that differs (section 10.3), and so removes lines and keys only.
  - No existing transaction changes its layout: the package swap, record 0050's settings-and-boot group and the communications driver's publication keep their own files and recovery.
  - The journal's list of the destinations it may recover gains `RDCUINS.INI` and `RDCUINS.LOG`.
  - Before the state file's staged copy is made, a note at the boot drive's root (`RDCUTX.SSG`, in the form of record 0009, section 5.3's, written as `RDCUTX.SS$` until it is whole) names it with the size and CRC-32 it is to hold. The note goes once the copy has been swapped in or deleted. A reset before the journal therefore leaves a copy that the next run's recovery settles by the note, after the journal, and not a staged name that the run refuses.
- **The Windows list.** The list is the union over runs, and holds at most 16 installations, the uninstaller's limit (record 0009, section 5). A run that would record a 17th refuses before any change, with exit code 1, and names the recorded ones. A run adds the installations it sets up; a `/NOWIN` run adds none. A recorded path is used only where it still holds a Windows installation; one that does not is reported and left on the list. `RDCUUNI` reads the state from the folder that `CONFIG.SYS`'s line names, else from its own folder where the state file is there, else from the default folder. The installations that a state in the other two of these folders records are cleaned too, by its records. It cleans every recorded installation, and every installation its scan finds, that has cleanup pending: those that the fewest batches left pending first, then those with entries left before the incomplete ones, and of each kind the recorded ones first; an installation with nothing pending is not counted. The uninstaller's scan probes each installation it finds before it takes a slot of its 16, keeps only those with cleanup pending, and goes on scanning to count the rest, so that more than 16 is seen and said. Where more than 16 distinct ones have cleanup pending, it cleans 16 of them and changes nothing else: the DOS lines and the package's files stay, and the state file stays, with the cleaned installations and the in-memory pruning taken off its list in the batch's state transaction, so the next run finds the package as this one did. It names the rest and says to run it again. The DOS edits and the deletion of the package's files are made only by a run that has cleaned every recorded and found installation with cleanup pending. A file that the run then cannot delete in a Windows folder, or a group file, does not hold them back: nothing in Windows names the package any more, and the next run finishes the deletion by the state. `RDCUUNI /W:dir` cleans that one installation and removes its key once its edits are made. It makes the same scan as a run without `/W:`: the references of every other installation, recorded or only found, are read before anything is deleted, and where another one has cleanup pending, the run is a batch, which leaves the DOS lines and the package's files. A batch that finds nothing it can change says so and exits 1. A run that finds an earlier run's removal of the package's files unfinished is a batch by the same rule: the package's files and that run's note stay for the run that is not one. Where recorded installations remain after a run, the uninstaller names them and keeps the files they still use (the built reference check). `/K` keeps the state file and the log. Where a file in a Windows folder is left, its note at the boot drive's root (`RDCUTX.KEP`) stays too, so that the next run finds the state although the driver's line is gone.
- **Upgrade (question 1206).** Before any change of the run (section 10.2 gives the order), Setup reads the destination's state:
  - If the installed version is older than or equal to this Setup's version, Setup goes ahead through the staged swap as built.
  - If the installed version is newer, Setup refuses with exit code 6, and nothing of the run is changed.
  - If the folder has `RDCUDOS.SYS` but no `RDCUINS.INI`, it is an installation from before versions were recorded, by a build that had no version check. Setup upgrades it and says so.
  - If `RDCUINS.INI` is damaged, Setup refuses with exit code 1, and nothing of the run is changed. Its message names the file and gives `RDCUINS /SHOW` and `RDCUUNI` as the ways on.
  - The downgrade refusal holds only for a Setup that has this check. An older build's Setup does not read the state file.
  - An installed `RDCUSND.VOL` is never replaced, because it holds the user's mixer settings.
  - `RDCUSBD.INI` keeps record 0050's rule: it is edited in place, and its fingerprint `RDCUSBD.CRC` is committed with the settings and boot edits. A user's changed settings are left in place at removal.

### 10.2 Unattended and quiet runs, the order of a run, exit codes (task 4.10)

- **The order of a run.** Setup works in this order:
  1. It reads the arguments. A bad argument ends the run with exit 1, and `/?` ends it with exit 0.
  2. It refuses to run inside Windows or a task switcher (exit 2).
  3. `/SHOW` reports and ends here (section 10.3): it runs no recovery.
  4. It makes the built refusals that come before recovery, unchanged: the Windows scan and selection, the conflict check (D12) and the communications driver's missing sources.
  5. It runs the built recovery of an earlier, interrupted run, which finishes or undoes only that run's changes.
  6. It makes the rest of the preflight: the state file and version test (section 10.1) and the folder lookup (section 10.4). Nothing of this run is written before the preflight passes, not even the log. A refusal here (exit codes 1, 4 and 6) leaves nothing of this run changed; the recovery of step 5 may already have settled an earlier run's files.
  7. It makes the changes.
- **`/Y`.** Setup asks no question.
  - The Windows selection takes every installation found, as `/ALL` does.
  - The scan counts distinct installations, a directory found twice once. With 16 or fewer, all are taken. A 17th distinct one makes the list incomplete, so under `/Y` Setup stops with exit code 4 before any change of the run. Without `/Y`, the cut list is offered with a line saying it was cut, as built.
  - `/W:dir` names one installation, and `/NOWIN` names none. Neither can be ambiguous. As built, `/NOWIN` takes precedence over `/W:dir` and `/ALL`, and `/W:dir` over `/ALL`; `/Y` adds nothing to them but the answers below.
  - The offer of the start-disk maker is not made.
  - Every other place where the built Setup reads the console is listed in a table in `src/installer/rdcusetu.c`. Each has a stated answer under `/Y`, or it stops the run with exit code 4 before any change.
  - `RDCUUNI /Y` skips its confirmation, as built. `/REBOOT` still waits for a key, with or without `/Y` (section 1.2), and the usage text says so.
- **`/Q`.** Setup's routine lines are not printed. Questions, warnings, failures and the last line, which gives the outcome, are always printed. Setup's `/Q` stands before `/O`; the driver's own `/Q` follows `/O`, as built.
- **The exit codes.** The maker's own failure does not change Setup's status. Both tables are in `docs/using/dos-driver-install.md`, and the uninstaller's usage line names `/Y` (task 12.15).

| Exit | `RDCUINS.EXE` | `RDCUUNI.EXE` |
|---|---|---|
| 0 | Done (warnings included), or help shown. | Done, nothing to remove, or help shown. |
| 1 | A bad argument, a failed step, a damaged state file. | A bad argument, a failed step, an incomplete removal, or the confirmation declined. |
| 2 | Windows or a task switcher is running. | Same. |
| 3 | The editor ran out of memory. | Same. |
| 4 | Under `/Y`, stopped at a question with no safe answer; nothing of the run changed. | Not used. |
| 5 | Another DOS USB driver was found (D12). | Not used. |
| 6 | A downgrade was refused; nothing of the run changed. | Not used. |

### 10.3 The report, the log, the written bytes and the originals (tasks 4.11, 4.12, 4.14)

- **`RDCUINS /SHOW`.** It stays read-only and runs no recovery. It prints:
  - this Setup's version and the installed one, and the installation folder;
  - the DOS driver's lines in `CONFIG.SYS` and `FDCONFIG.SYS`, and the settings file;
  - the Windows installations recorded as set up, apart from those found set up now and not recorded, and the reverse;
  - each kept original (`.RDU`) beside a file that Setup edits;
  - the other rdc packages found (section 10.5);
  - the journal's state: none, an interrupted change that recovery can settle, or a journal that recovery would refuse (damaged, or naming files that do not match); and, with no journal, the uninstaller's note of a removal that is not finished. The two journal states are told apart by the same checks recovery makes, without acting on them.
- **`RDCUINS.LOG`.** The log (DRAFT name) is in the installation folder and gets one line for each change made:
  - a line naming the version, written at the start of the change step;
  - then one line for each file copied, file edited, original kept and Windows installation set up.
  - The uninstaller adds its own lines while it works, a batch too, in the folder whose state it keeps. It removes the file with the package's files, and keeps it with `/K`. An installation from before versions were recorded, with no state file, gets no lines from a batch.
  - The log is an account and not a journal: a line missing after a reset does not change what recovery does.
- **The written bytes (question 1207).** After it edits `CONFIG.SYS`, `AUTOEXEC.BAT`, `SYSTEM.INI`, `WIN.INI` or `IOS.INI`, Setup records the size and CRC-32 of what it wrote. A run that makes no edit to a file keeps the earlier record of that file, because recording the file as it was found would count another package's later edits as Setup's.
- **A saved value is valid** (a mouse, sound or communications driver this package displaced) where it names Windows' own driver for that slot, or a driver file present in that Windows installation's `SYSTEM` folder that belongs to no rdc package, or a driver of another rdc package (`PLATMOU.DRV`, `RDCMOU.DRV`) that is present in that `SYSTEM` folder and whose owner file (section 10.5) is present and still lists it. A file present alone is not enough for another rdc package's driver, since a package can be removed and leave its driver behind. The record that a key was absent is always valid.
- **A whole original back, byte for byte.** The uninstaller gives the kept original back only where three tests all hold:
  1. Its `[RdcUsbOriginals]` mark is `taken`, and the live file still has the recorded size and CRC-32.
  2. The text left after this package's edits are reversed equals the original, as the built test has it.
  3. Every saved value the reversal would put back is valid.
- **Otherwise, key by key and line by line.** Where a test fails, or where there is no record, the uninstaller removes only this package's lines and keys and says that the original was kept:
  - A slot is given back only while it still holds this package's value, key by key:

| Key | Saved value valid | Saved value invalid | Saved as absent |
|---|---|---|---|
| `[boot] mouse.drv` | Put back | `mouse.drv` written | The key removed |
| `[boot] sound.drv` | Put back | `sound.drv` written | The key removed |
| `[boot] comm.drv` | Put back | `comm.drv` written | The key removed |
| `[drivers] wave`, `midi`, `aux` | Put back | The key removed | The key removed |

  - The uninstaller names each key it wrote or removed in place of a saved value.
  - `[boot.description]` is rewritten only while it still holds this package's description; one changed since is left. Where only the `[boot]` line was changed, this package's description goes: the saved one is put back if the driver is the saved one again, else the key is removed.
  - A key that the user or another package changed since is left as it is.
- **The originals.** This rule replaces record 0009, section 4.4's refresh of a kept original.
  - A first original (`.RDU`) is taken only where no `.RDU` exists and `[RdcUsbOriginals]` has no key for the file. The mark `taken` is written first, in its own transaction, and the `.RDU` after it; the `.RDU` is then trusted for a whole restore.
  - The copy is made as record 0009 makes it, through its staged file; a staged copy left before its journal was published keeps record 0009's stated limit (section 5.3: it is named, refused and removed by hand).
  - A mark whose `.RDU` is missing counts as no mark. A reset between the mark and the copy, or between an uninstall's deletion of the `.RDU` and the removal of its key, therefore leaves a state from which the next run takes a fresh original, and it never makes Setup's own copy look like one it found.
  - An `.RDU` found with no key (left by an installation from before versions were recorded, or kept by an uninstall that found later changes) is marked `kept`. It is never replaced and never used for a whole restore, so that file's removal is always key by key and line by line. A later `[RdcUsbWritten]` record of the file does not change its mark.
  - A kept original of either mark is never replaced, even where this package's lines have gone from the live file (taken out by the user or another installer).
  - An edit of the uninstaller's own, made while the first test held, is recorded in `[RdcUsbWritten]` as Setup's are. `/COMM`'s removal edits `SYSTEM.INI` twice, the driver's line first and the package's record once the files are deleted, and the second edit can so give the original back whole. A reset before that record is saved leaves the earlier one, and the original is then kept.
  - An uninstall that gave a whole original back deletes the `.RDU` it used and the file's key, so that the next installation takes a fresh one. With `/K` the state file stays, without those keys.

### 10.4 The package list and the folders (tasks 4.15, 4.16)

- **The package list.** Setup's list gains `RDCUTR16.EXE`, `RDCUTR12.EXE`, `RDCUTRFS.EXE` and `OEMSETUP.INF`, beside `RDCUXFER.EXE`, which is already there. Where their files were copied, the Program Manager group gains the USB Tree and the mixer items (item names DRAFT).
- **The release set.** For release 1 this is the DOS files, and `RDCUENH.386` and `RDCUW30.386` from `win1-3/`. The two images are copied beside the DOS driver, also where Setup is run from the installation folder itself. Writing the `/WINVXD` selector is task 4.17's.
- **The download layout.** The download's `dos/` carries `RDCUDIST.TXT` (DRAFT), written by `scripts/rdcu-dist.py`: the version, and for each file of the release set its folder, name, size and CRC-32. It travels with `dos/`, so a `dos/` copied alone is still known as the download's.
  - The siblings are found from Setup's own folder, whatever the current directory.
  - What a run needs: the `dos/` files always; and `win1-3/`'s two images where a Windows 3.x installation is selected, where the installation folder already holds either image, or where any configuration that keeps the driver's line has an effective `/WINVXD` selector after the run: on its line, or as `RdcUsbDosWinVxd` in `RDCUSBD.INI`, this run's `/SET` included (record 0050). Setup's move of keyed switches into `RDCUSBD.INI` leaves `/WINVXD:` on each configuration's own line, since each configuration selects its own image (section 3.6; record 0050, as amended). On FreeDOS the one plain line that Setup writes into `FDCONFIG.SYS` (record 0009, section 4.2.1) keeps the selector of the line it replaces there or, where that file has none of the driver's lines, that of the line in the `CONFIG.SYS` that FreeDOS leaves unread. `/WINVXD:` given after `/O` is refused as a bad argument (exit 1), since `/O` writes one list to every configuration; writing the selector is task 4.17's. `RdcUsbDosWinVxd`, where the user sets it in the file or with `/SET`, applies to every configuration that has no selector on its line. Every rewrite of a configuration's driver line (a new `/O` list, the move into `RDCUSBD.INI`, an upgrade, a run such as `/NOWIN /O /SPEED:150`) carries that line's own existing `/WINVXD:` selector through unchanged, rather than one line's options for all. The preflight reads each configuration's selector from the same edit plan the run then carries out. An upgrade therefore never leaves a new `RDCUDOS.SYS` beside older images. A run that needs neither (`/NOWIN` on an installation with no enhanced mode part) needs no sibling.
  - Before any change, Setup checks each needed file against `RDCUDIST.TXT`, but for `RDCUSBD.INI` where Setup's own folder is an installation too (its `RDCUINS.INI` is there): its settings are Setup's and the user's since. A missing `WIN1-3` folder, a file missing from it, or a size or CRC-32 that differs is named, with the advice to extract the whole archive again, and Setup exits 1.
  - Wherever the images are copied, or are already in the installation folder after the run, Setup checks that `RDCUDOS.SYS` and the two images carry the same hand-over package ID (`scripts/rdcu-package.py`), in both layouts, and refuses a mixed set before any change.
- **Any other layout** (a build's output or a test kit, with no `RDCUDIST.TXT`). Setup takes the two images from beside itself where they are present. Where they are missing and no selector would be effective after the run, it warns that Windows in 386 enhanced mode will have no USB from this package, and goes on. Where they are missing and a selector would be effective, it refuses before any change, with exit code 1, in this layout as in the download's.

### 10.5 Beside the other packages (tasks 4.21, 4.22, 4.24, 4.25)

- **The other packages.** Setup finds rdc-platform-drivers by its `PLATDRV.SYS` line, and rdc-winhid by its `RDCHDRV.SYS` line. It reads each one's owner file: `PLATOWN.LST` in the folder that the platform's line names, and `RDCHOWN.INI` at the root of the boot drive (rdc-winhid's record 0019, section 4).
  - It names each package found, with the version where the owner file gives one, or "version unknown" where the owner file is missing or unreadable.
  - It changes none of their lines or keys.
- **The order of the lines.** `RDCUDOS.SYS`'s new line goes after their lines, as it goes after every block device driver (question 1213). A menu configuration with no place that follows them gets no line, with a warning, as the built rule does for a configuration with no XMS driver.
- **The Windows Me notice.** With `/DOS`, the notice is printed when the Windows installation that starts from the edited `CONFIG.SYS` (the one named by the boot drive's `MSDOS.SYS`) is Windows Me, as its `USER.EXE` version 4.90 says. The notice says that Windows Me's own start does not load the line, and that the driver serves MS-DOS 8.0 started from a start disk (question 1211; wording DRAFT).
- **The requests to the other repositories.** Task 4.24's requests are written as `docs/design/0048-requests.md`, as texts for the maintainers.
- **USBWIN.** USBWIN 1.3's `USBWIN.SYS` and `USBWCD.SYS` join the known DOS USB drivers, and the message names its `UNINUSB.EXE` (D12).

### 10.6 The memory figure (task 4.23)

At its end Setup prints:
- the resident size of `RDCUDOS.SYS` for each eligible boot configuration it wrote: the build writes each resident end that INIT can select, with the settings that select it (`src/dos/rdcuinit.inc`), and Setup prints the one that configuration's effective settings select, its switches and the settings file under record 0050's precedence;
- for each eligible boot configuration it wrote, the XMS pool that its switches and the settings file give, under record 0050's precedence and limits (a switch before the file, then the default of 3840 KB, within 3840 to 6720 KB);
- the core image's XMS.

It then says that where DOS places the driver, and what Windows takes, are known only after the restart. The figures come from the build that made the files (a header the build writes), and are never typed by hand.

### 10.7 The download and the manual (tasks 12.10, 12.11, 12.15)

- **The download.** `scripts/rdcu-dist.py` assembles it from a build's `out/dos` and `out/win`, the core checkout at its pin, and the tracked texts in `src/dist/`. The tree for release 1 is section 2's without `95/`. It takes only a build that finished (`out/dos/build.ok`), of this version and these sources (the package ID), and names this repository's commit in `NOTICE.TXT`; a manual with a screenshot placeholder is refused.
  - `dos/` also holds `RDCUSBD.INI`, which Setup requires; `RDCUCSV.EXE` beside `RDCUCOMM.DRV`, the helper Setup's `/COMM` needs with it (both from the build's `out/win`; the copies the build stages in `out/dos` must be the same bytes); and `RDCUDIST.TXT` (section 10.4).
  - `tools/` holds `RDCUQUAL.EXE`, `RDCUQUAL.TXT` and `QUALREP.BAT`, as rdc-usb-core's own build script makes them. `RDCUQUAL.EXE` begins with the DOS/32A extender, whose licence asks that its text go with a binary copy, so `tools/` also holds that text, unmodified but for CRLF line ends, as `DOS32A.TXT` (maintainers). The script reads it from the Open Watcom folder that rebuilds RDCUQUAL, and builds nothing where it is missing or empty.
  - `RDCUSB.TXT` is the assembled manual.
  - `LICENSE-core.txt` is rdc-usb-core's licence, unmodified apart from CRLF line ends.
  - `NOTICE.TXT` names the repositories and the commits built (D42, question 60). It also names every program that carries the Open Watcom C run-time library, with that library's licence and the address of its source (maintainers; `docs/legal-provenance.md`, "Third-party code in the shipped programs"). The script finds the programs by the library's own line in each and refuses a tree whose notice does not name them.
  - `SHA256.TXT` lists every other file by its path in the archive.
  - The build's test programs (`RDCUCMT.EXE`, `RDCUPT17.EXE`, `RDCUTIM.EXE` and the `test` folders) are not in the download.
  - The 8.3 rule holds for the files in `dos/`, `win1-3/` and `tools/`. The root texts and the top folder keep their names.
  - The script's `check` mode holds an assembled tree to the expected list, the hashes, the names and the text rule.
- **The manual.** `scripts/rdcu-manual.py` assembles `RDCUSB.TXT` from the pages of `docs/using`.
  - Each page holds its manual section as a fenced text block, between the lines `<!-- RDCUSB.TXT section NN -->` and `<!-- /RDCUSB.TXT -->`.
  - The sections are taken in their number order, 00 (the title and the contents, in `docs/using/README.md`) first; each number from 00 up is used once, and section 00's contents list must name every later section by its title line.
  - The build checks that the tracked `docs/using/manual.txt` is that assembly, byte for byte, and under 48,000 bytes.
- **The page checks.** `scripts/check-using.py` holds the page set against the index, and the manual's sections against the pages. Where a page has numbered steps or images, it also holds the step numbers and the image links. Writing the per-system pages and their captures is task 12.12's. Task 12.11 can start before 12.12: it builds the assembly and its checks on the pages there are, and it closes once the release's required pages assemble and pass its checks.
- **The PNG files.** `scripts/check-text.py` accepts a PNG file under `docs/using/images` that a page names and that carries the PNG signature, and nothing else that is not text.
- **Task 12.15.** Its mends are made in the documents it names, and in the uninstaller's usage text in `src/installer/rdcusetu.c`.

### 10.8 How it is tested

- **Host tests.** `tests/installer` gains fixtures for each item above, each with altered copies that must fail:
  - the version compare and the refusal;
  - the state file, damaged, and in each of its journal transactions interrupted;
  - `/Y` and `/Q`, and each exit code;
  - the run order, with nothing written before the preflight;
  - `/SHOW`'s report;
  - the log;
  - the written-bytes test in both orders of removal and after a rerun, with a saved value whose file is gone, and with another rdc package's driver left in `SYSTEM` after its owner file has gone;
  - more than 16 recorded and found installations at removal;
  - a reset at each step of a target's recording, of an original's mark and copy, and of the removal of both;
  - the originals never replaced;
  - the folders, in both layouts;
  - the other packages' lines and order;
  - the Me notice;
  - the memory figure.
- **The scripts.** The download and manual scripts have their own fixtures and altered copies.
- **Guest readings on MS-DOS 6.22 and FreeDOS 1.4:**
  - an install from an assembled download;
  - `/SHOW`;
  - an upgrade over an earlier build, and a refused downgrade;
  - `/Y` with Windows 3.1 present;
  - a removal after a third-party edit;
  - `/COMM` from the assembled download, which needs `RDCUCOMM.DRV` and `RDCUCSV.EXE` together.
- **The names.** `RDCUINS.INI`, `RDCUINS.LOG` and `RDCUDIST.TXT` are checked against the names rules and listed in `docs/names.md` (`AGENTS.md`, names).
