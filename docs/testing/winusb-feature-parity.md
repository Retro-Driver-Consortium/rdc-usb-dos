# WINUSB's features, read again in the upstream driver's newer release, against this repository

The feature-parity audit asked for by the maintainers ("For usb-dos, you can use winusb as a reference on what features to have"): every user-visible feature of the upstream driver's newer release on DOS, Windows 1.0x, Windows 2.x, Windows 3.0 in real mode, Windows 3.x in standard and 386 enhanced mode, and Windows 95, 98 and ME, set against this repository's state. A reading of documents and source, no run; the roadmap's feature table is the record of the measure, and this record checks it, row by row, against a newer release. The maintainers then moved the bar to that release (question 1111, section 6), so what this reading found after the preview is planned, not left out.

## What was read, and the names used

- **The bar** is WINUSB's newer release where it makes sense (D60 amended by question 1111; maintainers: "Newer release (Recommended)"), replacing WINUSB 1.4-pre as read (`docs/roadmap.md`, "The reference"), which this document calls "the preview". What a still later release changes is read as any source is (D60). A feature a decision excludes stays excluded: D4 for its parts still out, D14, D64 (Thunderbolt networking) and the I2C touchpads.
- **The newer release** is the upstream driver's newer copy, in `rdc-usb-windows/temp` beside the older reading (its two top documents, its list of changes, its status page and its source tree). Its two top documents differ from the preview's (their SHA-256 differ from the ones "The reference" names), and its changes list builds after the preview's. It is called "the newer release" here, its manual "the newer manual" and its list of changes "the newer changes", each cited by section title or by the subject of an entry, not by any file name of it. Where a feature is in the newer release but cannot be told from the preview by these documents, the row says "not told apart from the preview".
- **Windows 98 and ME, and Windows NT** are rdc-usb-windows's (D20) and are only listed (section 3).
- **State words.** "Planned" is a task or a feature-table row that holds it, not begun. "Done" is a ticked task. "Built" is code merged with its task not ticked. "Roadmap" is a task or a phase that holds it, not built. "Missing" is a feature no roadmap line holds. "Out of scope" names its decision.
- **Beyond parity by decision.** This repository goes past the upstream driver in three places, by the maintainers' decisions, and they are not reopened here: the DOS tool's full-screen tree (task 4.9; design record 0043), a USB Tree for Windows 1 and 2 (task 5.5; design record 0043), and the other additions listed in section 4. The upstream driver has a DOS information tool and a tree for Windows 3.x and 95 only.

## 1. The table

Systems: DOS; W1/2 (Windows 1.0x and 2.x, real mode); W3.0r (Windows 3.0 real mode); W3s (3.x standard mode); W3e (386 enhanced mode, with Windows 3.0's own driver image); W95. A cell is the state here; "all" is every system the upstream feature is on and that this repository serves.

### 1.1 Host controllers and the core

| Upstream feature | Evidence (newer manual unless said) | State here |
|---|---|---|
| UHCI, OHCI, EHCI and xHCI controllers, EHCI low and full speed through companions or a transaction translator | Opening list; "4. How it works" | All: roadmap tasks 1.1 and 1.3 done, 1.5 open (the cores carried); W95 task 11.3 |
| Intel 7, 8 and 9 series EHCI ports routed to xHCI, with a switch to turn it off | "Options"; "Known limitations" (the chipset erratum) | All: task 1.5 (switch named there) |
| BIOS take-over, forced where the BIOS does not answer; the hand-back at a restart | "Real hardware notes"; "Known limitations" (BIOS legacy USB support); "3b"; newer changes (the hand-back when Windows shuts down) | All: task 1.3 done; W95 task 11.3 |
| Controller quirks of Intel, Etron, Fresco Logic, AMD, VIA | "Real hardware notes" | All: carried with the cores (task 1.5) |
| Interrupts, polling at safe moments, shared lines used with an interrupt not ours passed on, a runaway line dropped, a polling switch, a faster poll from the RTC and its switch | "4. How it works"; "Options"; newer changes, "Interrupts on shared lines" | DOS, W3s: task 1.4 done (record 0004), with the guest reading of its `/IRQ` open (1.4-R). Not built: a line shared with a foreign PCI function used and an interrupt none of ours raised passed on (record 0004 excludes it; question 392 (a) deferred it to record 0004's next stage): planned as task 1.20; W3e: Phase 7. The switch for no RTC is not needed here: the RTC poll is off unless asked (`/RTC`) |
| Registers above 4 GB moved below, and the same for every PCI device | "PCI resources above 4 GB"; options for both | Out of scope, D4 (PCI relocation); the controller is reported and not served (task 1.6 done) |
| Hubs, hot plug, a switch to leave each controller type alone | Opening list; "Options" | All: task 1.7 done, 1.5 open |
| The log: levels, to the screen, to a serial port, a quiet switch | "Options" | All: task 1.8 done |
| Queued transfers of a pipe on the controller at once (UHCI, OHCI, and EHCI where its submit still refuses a second transfer while the queue head is active; xHCI already) | Newer changes, "several bulk / interrupt transfers of a pipe on the controller at once" | Planned: task 1.19 (a request to rdc-usb-core and the contract path here); the feature table's new section holds the row |
| USB data throughput work: reads kept queued ahead for a polling program, interrupt moderation, buffers given to the controller as page lists, several transfers per pipe (the caller-visible zero-copy of buffers is the bridge's and the NT drivers', not here) | Newer changes, "USB data throughput" and the entries that follow it | Not told apart from the preview; rdc-usb-core's and the programming interface's (record 0007), the page-list buffers and several transfers per pipe are carried with the cores (task 1.5; the xHCI moderation interval, 40 microseconds in the newer release against the pinned core's 1 ms default, is read by task 1.19, which records EHCI's one microframe, the same in both; for UHCI and OHCI, and for EHCI if its submit still refuses a second transfer while the queue head is active, task 1.19), the receive read-ahead of up to eight queued reads with the interface's functions (task 1.18) |
| Isochronous xHCI streams with fewer interrupts (one for every eighth packet) | Newer changes, "xHCI isochronous streams with fewer interrupts" | Planned: task 8.10 (the bar of question 1111); rdc-usb-core's |
| The processor and memory rule: a 386 with PCI and XMS; the time stamp counter only where present | "1. Requirements" | D9: task 1.1 done; the counter path is task 1.2, open |
| A programming interface for programs and the tools | "Architecture"; "6a" | Done: task 1.9 (record 0007) |
| Generic transfers: a program or TSR opens a device with no class driver and moves control, bulk and interrupt data; the in-driver throughput test; a tool for them | "6a. Generic USB transfers"; tools list | Planned: task 1.18 (question 1107, taken as following from the bar of question 1111); the feature table has the row (Phases 1 and 4, record 0013 D21); task 1.9 is the interface's first set of calls, not these |
| Controllers restarted on resume from APM suspend | "3b. Windows 95 / 98 / ME" (Windows 95 only) | DOS: beyond parity (task 1.12). Windows 95: Phase 11, task 11.3 (the controllers' start), to be named there |

### 1.2 Keyboards, mice, pointers, touchpads

| Upstream feature | Evidence | State here |
|---|---|---|
| USB keyboards: LEDs, typematic, Pause, Print Screen, report-protocol-only keyboards; through the keyboard controller's path with a controller required | Opening list; "1. Requirements"; "4. How it works" | DOS, W1/2, W3.0r, W3s: tasks 2.1, 2.2, 2.9, 2.10 done. W3e: task 7.3. W95: task 11.5 |
| Mice: five buttons, vertical and horizontal wheel, INT 33h with a wheel call, the BIOS mouse calls, through the keyboard controller's auxiliary path | Opening list; "4. How it works" | Done: task 2.3 |
| Absolute pointers: tablets, touch screens, an emulator's tablet | Opening list | Done: task 2.4 (as relative motion in DOS and W1/2) |
| Pointer speed switch | "Options" | Done: task 2.6; the slider in the Tree: task 6.4 done |
| Switches to leave keyboards and mice, and the keyboard controller's path, alone | "Options" | Done: task 2.7 |
| USB touchpads: pointer, one-finger tap, two- and three-finger tap, double tap, tap and drag, two-finger scrolling both ways, three-finger swipe for back and forward, clickpad buttons, palms ignored, separate buttons below a pad | "4a. Touchpads" (the table of gestures) | Done as listed: task 2.5 (the HID core of rdc-usb-function-drivers; not read in a guest, task 2.5-R) |
| Touchpad gestures beyond that list: two fingers moving apart or together as zoom (a wheel notch with Ctrl held), a finger along the right edge of a one-finger pad as the wheel, a drag held when its finger lifts and comes down again within a moment, a TrackPoint's middle-button scrolling | "4a. Touchpads" (gestures table); the newer touchpad source's head comment, which lists the same gestures | Not in task 2.5's list. The pad logic is the HID core's, whose touchpad source holds taps and drag but not zoom or the edge wheel. Planned: task 2.11 (question 1106, maintainers: "Add all three (Recommended)"), the request text in section 7. The TrackPoint is a PS/2 part: D4 |
| Touchpads over I2C (precision touchpads and touch screens, LPSS and AMD controllers, the I2C switch) | "4a. Touchpads"; options | Out of scope: D4. The maintainers confirmed it for this repository |
| Touchpads over PS/2 (Synaptics, ELAN) and SMBus | "4a. Touchpads" | Out of scope: D4 |
| A PS/2 keyboard and mouse inside the driver, the mouse's wheel and buttons 4 and 5, a switch to leave the PS/2 mouse alone | Opening list; options | Out of scope: D4; a PS/2 keyboard and mouse are left working (task 2.8 done) |
| Touch screens and pens offered to a client driver of another package (multitouch, device mode, feature reports) | Newer changes, "Touch screens and pens" for the touch package's hook | Open as question 1112; a USB touch screen as an absolute pointer is task 2.4 |
| The wheel as cursor-key scrolling on Windows 1 and 2 | Supported systems | Done: task 5.3 |
| The wheel helper and autoscroll, back and forward from buttons 4 and 5, on Windows 3.x and 95 | "2. Files"; opening list | W3.x: task 6.3 done; W95: task 11.5. Not on W1/2 (D14) |
| The Windows 3.x mouse driver (wheel, buttons 4 and 5, tablets), installed through Windows Setup | "2. Files" | Task 6.2 done |
| The Windows 1 and 2 pointer: the upstream installer links its own mouse module into Windows' files when Setup chose no mouse | "3. Installation"; "Supported systems" | Kept as D14 has it (question 1109, maintainers: "Keep D14, document it (Recommended)"); `docs/using/win12-mouse.md` says to pick a mouse in Windows Setup (task 12.9) |

### 1.3 Storage

| Upstream feature | Evidence | State here |
|---|---|---|
| Bulk-Only and UAS (streams at SuperSpeed), 4K sectors, write protection, media change, safe removal | Opening list | Tasks 3.4 done, 3.1 (UAS) open |
| Drive letters: reserved slots, letters by serial number, empty slots hidden, hot plug; every partition gets a letter | "Options"; "4. How it works" | Tasks 3.2 and 3.9 done. Empty slots are hidden from the first tick here; the newer release (as the preview) hides them only from the first key read through the BIOS so that a CD redirector started from AUTOEXEC.BAT takes none (record 0013 D9): the installer gives MSCDEX its `/L:` past the reserved letters (question 180 (b); `docs/using/dos-cd-drives.md`; an existing `/L:` that overlaps them is kept with a warning, and then MSCDEX itself can take a reserved slot), and a redirector it did not configure (SHSUCDX, a network client) sees a hidden empty reserved letter as free and can take it, leaving it unavailable to a USB disk until a restart. The preview's first-key rule would show it as taken until the first key. The feature table's row "Empty letters hidden only from the first key on" marks it "to be read", with design record 0013, D9. The default of reserved slots is two here, four there: question 393 (ii), decided as two, put again as question 1113 |
| MBR, extended and GPT; FAT12 and FAT16; FAT32 where DOS reads it; read-only placeholder letters for other file systems | "4. How it works"; "Known limitations" | Task 3.3 done; the list of placeholders task 3.9 done |
| A USB boot disk served through the BIOS calls after the take-over; a disk changed on another computer read again | "4. How it works"; newer changes | Tasks 3.5 done; the second is record 0013 D12 (task 3.5) |
| SmartDrive and appearing and disappearing letters | Newer changes (issue 7) | Read in `docs/testing/winusb-issues.md`; task 3.2 |
| CD and DVD drives through MSCDEX, with audio calls | "2. Files" | Task 3.6 done |
| A switch to leave storage alone | "Options" | Task 3.7 done |
| MS-DOS mode of an installed Windows 95, 98 or ME served | "3b" | Task 3.8 done (D13): Windows 95 and 98 restarted into MS-DOS mode; Windows ME only as MS-DOS 8.0 booted from its startup disk, as the task limits it |
| NVMe drives behind Thunderbolt tunnels, and the NVMe switches | "4b"; options | Planned: D4 amended (maintainers: "USB4/TB NVME drives can be supported as well use, NVMENT"), the command core from rdc-nvmewin; tasks 3.10 and 10.9 to 10.13, design record 0044, questions 1115 to 1119. Directly attached controllers: question 1116 |
| SD card readers (the sister package's) | Opening table | Out of scope: D4, and another package |

### 1.4 Tools and installers

| Upstream feature | Evidence | State here |
|---|---|---|
| The DOS tool: status, tree, descriptors, safe removal, log, partitions, cameras, Thunderbolt | "6. Tools" | Task 4.1 done; cameras 9.3, Thunderbolt 10.7 done |
| The disk read benchmark, now also writing to a file | "6. Tools"; newer changes | Task 4.6. The write to a file: record 0013 T6, carried. The write to a raw disk: not carried (T6), as the feature table says |
| The installer from DOS finding every Windows installation, with a second run harmless; the uninstaller that asks | "3. Installation" | Task 4.2 done, 4.3 and 4.4 open, 4.7 done |
| The Windows 3.x program group with an uninstall item and the manual for Notepad | "2. Files" | Task 6.5 (the manual: 12.6) |
| The USB Tree: tree, disks, descriptors, log, safe removal, report, mouse speed, automatic refresh | "6. Tools" | Windows 3.x: task 6.4 done. Windows 95: Phase 11 (the table's row); the pointer speed the slider sets is kept in the settings file, not the registry the upstream driver uses there, and set again when the driver starts (task 11.12, D36; task 11.5 applies it at start-up). Windows 1 and 2: beyond parity (5.5) |
| The USB Tree taking little conventional memory when Windows has little of it, and saying so when there is none | Newer changes; the preview has it too (record 0024) | Not new: held by task 6.4 as built; its reading owed (task 6.4-R) records the memory taken and the message, the camera program's in task 9.2-R (notes to them) |
| The 16-bit memory fix for Windows 3.0 standard mode above 16 MB | "2. Files" | Out of scope: question 3 (not USB), put again as question 1114. The newer release's handling of Windows 3.0 at 32 MB and more (its own driver image's data) is record 0010's, task 7.1 |
| Windows/386 2.x | "Known limitations" | Not carried: D15 |

### 1.5 Windows 3.x, enhanced mode, boot

| Upstream feature | Evidence | State here |
|---|---|---|
| The 386 enhanced mode driver from the same core, taking over from the DOS driver; a driver image of its own for Windows 3.0; the switches for enhanced-mode-only and for no such driver | "2. Files"; "Options"; newer changes ("self-relocating") | Tasks 7.1 to 7.6 open; the 3.0 image: record 0010. 7.7 and 7.8 (the checks beside rdc-usb-windows's drivers) ticked, closed as moot after rdc-usb-windows dropped its Windows 3.x driver, neither check built |
| Booting from a USB disk where the BIOS cannot: a floppy or partition and its maker | "3d. Booting from USB" | Done: tasks 15.2 to 15.8; the maker ticked in 15.5 |
| Windows 3.x in enhanced mode started from such a disk; 32-bit disk access for the boot disk | "3d. Booting from USB"; newer changes | Roadmap, Phase 7 (D62; record 0013 X1 to X3) |
| Windows 95 and 98 started from a USB disk with the DOS driver in CONFIG.SYS | "3d"; newer changes | Roadmap: task 11.6 |

### 1.6 Sound, cameras, serial, Thunderbolt

| Upstream feature | Evidence | State here |
|---|---|---|
| USB Audio 1.0, 2.0 and 3.0, every type I format, all alternate settings, implicit feedback, vendor devices and mixer quirks of Linux's tables | "5. USB Audio and MIDI"; newer changes | Roadmap: 8.1, 8.2 (the audio core's); the vendor tables as that core carries them |
| USB MIDI output, input, a device for each cable, MIDI 2.0 | Same | Tasks 8.4; input and cables in the feature table's added rows |
| The mixer program and kept mixer settings | "2. Files"; "5" | Task 8.3 done (driver), 8.8 done (installer) |
| Windows 3.x sound driver, the Windows 3.0 real-mode beep driver, devices plugged while running | "2. Files"; "5" | Tasks 8.3 done, 8.5, 8.6 |
| Sound in DOS and the sound test program | "2. Files" | Task 8.7 (D16) |
| The General MIDI synthesizer built into the core | "5" | Task 8.9 (D37) |
| The DirectSound driver on Windows 95 with DirectX | "3b"; newer changes | Task 11.8 |
| The sister package's emulation of a sound card and its MIDI port | "5" | Out of scope: another package |
| UVC cameras, the camera program, a frame fetched by DOS programs; the camera's own name | "5a. USB cameras and WINCAM" | Tasks 9.1, 9.2 done, 9.3, 9.4 done; W95 task 11.9 |
| USB serial ports (CDC ACM, FTDI, PL2303, CP210x, CH340) by INT 14h and FOSSIL, the Windows 3.x communications driver, VCOMM on Windows 95 | "5b. USB serial ports" | Tasks 14.1 to 14.11 (D59, D61) |
| Thunderbolt and USB4: host interfaces, the firmware's and the driver's connection managers, PCI Express and USB3 tunnels, PCI Express hot plug, the switches | "4b. USB4 / Thunderbolt"; options | Tasks 10.1 to 10.4, 10.7 done; 10.5, 10.6, 10.8 open |
| Display tunnels and host-to-host links | "Known limitations" says neither is done | Nothing to carry. D64 (no networking) agrees |
| Bluetooth radios behind a ThinkPad's embedded controller switched on at start (a non-USB step: ACPI tables and the controller's ports) and its switch | "4c. Bluetooth radios behind the embedded controller" | Open: question 1112 (the switch-on is not USB) |
| Bluetooth controllers named as such in the tree and on Windows 95 | Newer changes, "Bluetooth controllers get their own device ids" | Open: question 1112 |
| A client interface of the driver for another package's drivers (claim a device, queue transfers, isochronous streams, touch hooks) | Newer changes, "A VxD client of the USB bridge" and the entries after it | Open: question 1112; another package's |

## 2. Windows 95 in the newer release

The Windows 95 rows of the roadmap's second table stand, with the controllers restarted on resume (section 1.1, task 11.3), the Start menu and desktop shortcuts the installation makes (task 11.10, with the uninstall item of the program group), and the original PS/2 mouse driver put back at uninstall (task 11.5's exception and task 11.10). Task 11.17 covers the devnode fallback for a USB controller Windows never enumerated (section 6, P9 below). Added by the newer release and checked against it: the Bluetooth device ids and the client interface (section 1.6, question 1112); the other Windows 95 items of the newer changes (the serial-port driver, the hand-back at shutdown) are rows of the roadmap's second table already, or of rdc-usb-windows's. Windows 95 start from a USB disk (task 11.6) and the DirectSound driver (11.8) are on the roadmap. The upstream driver's replacement of Windows' PS/2 mouse driver stands as question 6's exception to D4 (task 11.5).

## 3. Windows 98, ME and NT

The upstream bridge that gives other USB devices to Windows drivers on 98 and ME, its helper library, its host-controller INFs for 98 and ME, and its NT and 2000 and XP drivers and split set are rdc-usb-windows's (D20). Nothing here.

## 4. Beyond the upstream driver, by decision

The full-screen DOS tree and the Windows 1 and 2 USB Tree (record 0043); suspend under APM (task 1.12); a model test of the clock (task 12.5); serial and printer ports in the communications driver (D61); the manual as text (12.6). Not reopened.

## 5. Known differences, and the maintainers' answers

Each is an existing decision that differs from a feature of the upstream driver. The maintainers answered rows 1 to 5; rows 6 and 7 are put again as questions 1113 and 1114. The I2C touchpads (D4) were confirmed by the maintainers for this repository and are not raised.

| # | Decision | Upstream feature it differs from | Cost of the difference | Answer |
|---|---|---|---|---|
| 1 | D14: Windows 1 and 2 get the mouse through INT 33h only, no file of Windows changed | The upstream installer links its own pointer module in when Setup chose no mouse | An installation whose Setup chose no mouse has no pointer | Question 1109 (maintainers: "Keep D14, document it (Recommended)"): kept; `docs/using/win12-mouse.md` (task 12.9) says to pick a mouse in Setup |
| 2 | D4: NVMe drives behind tunnels | NVMe disks behind PCI Express tunnels as drives | None once built | Question 1110: first (maintainers: "Keep D4 as is (Recommended)"), then changed (maintainers: "USB4/TB NVME drives can be supported as well use, NVMENT"): carried (tasks 3.10 and 10.9 to 10.13; questions 1115 to 1119) |
| 3 | D4: PCI relocation left out | Registers above 4 GB moved below | A controller above 4 GB is reported and not served (task 1.6) | Question 1110 (maintainers: "Keep D4 as is (Recommended)"): stays out, a known difference |
| 4 | D4: PS/2 and SMBus touchpads, the TrackPoint | Their gestures in the driver | A PS/2 touchpad works as the BIOS's mouse, with no two-finger scrolling | Question 1110: stays out, a known difference |
| 5 | D60: the bar | The newer release's own additions | None now | Question 1111 (maintainers: "Newer release (Recommended)"): the bar is the newer release where it makes sense; the additions are planned (section 6) |
| 6 | Question 393 (ii): two reserved letters by default | Four (the newer source; its manual's opening list still says two) | Two fewer letters kept free until a disk with many partitions is plugged in | Put again as question 1113, recommended two |
| 7 | Question 3: the Windows 3.0 standard mode memory fix left out | Carried | Windows 3.0 standard mode above 16 MB is a limit | Put again as question 1114, recommended left out |

## 6. What the bar changed

The proposals of the first reading, with the maintainers' answers.

- **Task 2.11, question 1106 (maintainers: "Add all three (Recommended)"):** zoom as a wheel notch with Ctrl held, the right-edge wheel and drag lock, asked of rdc-usb-function-drivers' HID core (section 7).
- **Task 1.18, question 1107:** the generic transfers stay planned, as following from the bar (option (a)).
- **Questions 1108, 393 (ii) and 3, put again under the bar:** questions 1112 (Bluetooth items and the touch hook; recommended: Bluetooth controllers named as such, the rest left out), 1113 (two reserved letters) and 1114 (the Windows 3.0 memory fix), each with a recommended option and none decided here.
- **Question 1109 and task 12.9:** D14 kept and documented.
- **Question 1110, D4:** NVMe behind tunnels now carried (tasks 3.10 and 10.9 to 10.13, design record 0044 to be written, questions 1115 to 1119); the rest of D4 stays.
- **Question 1111, D60:** the newer release is the bar. The rows once marked "after the measure" are planned rows in the roadmap's feature tables: in the section "Added from WINUSB's newer release", tasks 1.19 (queued transfers on UHCI and OHCI), 2.11 and 8.10; in the preview's own rows, task 1.18 (the generic transfers) and task 1.20 (the shared line); in the Windows 95 table, task 11.17; task 12.8 is ticked on those tables.
- **Task 8.10:** the pinned xHCI core already asks for an interrupt every eighth packet on xHCI 1.0 and later and leaves the last packet unblocked; the task checks that the DOS contract path and the enhanced mode path deliver it and measures the interrupt rate on each, with task 8.1's readings, and asks rdc-usb-core only if a gap is shown.
- **Task 11.17:** a USB controller Windows never enumerated: the upstream driver starts it and hangs its devices under another controller's devnode; task 11.4 takes a controller only where this driver is installed. The task reads what Windows 95 does with such a controller and decides, in task 11.1's record, whether this driver serves it.
- **Not built, no task of its own:** D64 (Thunderbolt networking) and the I2C touchpads stay out; so do relocation above 4 GB and the PS/2 and SMBus touchpads with the TrackPoint (section 5).

## 7. The request to rdc-usb-function-drivers: touchpad gestures

For task 2.11. rdc-usb-dos builds the HID core's touchpad logic into its drivers and carries the events it gives to DOS by the paths of task 2.5. The core holds taps and drag; WINUSB's newer release also has three gestures it lacks. Asked, as additions to the touchpad logic, each with a switch to turn it off and each tested by the core's host tests, with no call of any operating system:

1. **Zoom.** Two fingers moving apart or together, past a distance the core sets and documents, give a zoom step each time that distance is passed again, in the direction of the movement. The core reports a step as a wheel notch with a "control key held" flag on the event; the host sends the key where it can (the DOS driver holds Ctrl while it reports the notch) and ignores the flag where it cannot. Two-finger scrolling stays as it is: the core tells the two apart by whether the fingers' distance changes more than their common movement, and says how in its record.
2. **A wheel at the right edge.** On a pad that never reported more than one contact, a single finger that touches down inside a strip along the right edge and moves along it gives vertical wheel notches instead of pointer movement, until it lifts. The strip's width is a setting with a default the core records. A pad that has shown two contacts does not use it.
3. **Drag lock.** After a tap followed by a touch that drags, the button stays held when the finger lifts and comes down again within a time the core sets (a setting with a documented default), until a tap or the time passes with no touch; the button is then released with one event.

For each: the event's fields added to the core's contract (versioned, as the core's other changes are), the host cases that show it (a finger path in, the events out, and for each gesture the paths that must give none: for zoom a palm and two fingers moving together in one direction; for the edge wheel a palm, a finger that starts outside the strip and a pad that has shown two contacts; for drag lock a lift after a plain tap and a touch after the time has passed), and the settings and switches named so that rdc-usb-dos can write them in `docs/using/`. What rdc-usb-dos does not ask: any PS/2, SMBus or I2C touchpad, or the TrackPoint's scrolling (D4). The request is raised in rdc-usb-function-drivers by its maintainers; here task 2.11 stays open until the core carries them.
