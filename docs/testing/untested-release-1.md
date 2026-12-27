# Untested in the first release

These parts were not tried in the systems named, or not tried at all, when the first release of this repository was made. They are listed so that nothing is taken as working that was not tried. What was tried is in the test records under `docs/testing/`. Each entry names its roadmap task, whose reading-owed task N.M-R stands after it in the roadmap; a planned guest reading that was not made is named in backquotes.

### The driver's start

- Task 1.1 and the driver move of design record 0002, section 4.46: the readings that show the move, sticks attached, copied and compared and unplugged, the keyboard, the CD drive, the DOS tool, and the heap and the DMA pages after the boot wait and after the sticks, were not made beyond the storage smoke.
- Task 1.6, a register window above 4 GB: a machine whose firmware places a controller there, and a Thunderbolt or USB4 host interface there, were not tried; the emulator's xHCI models with their BAR test code moved above 4 GB were.
- Task 1.1, the driver's ordinary start: the start on FreeDOS 1.4 over EHCI, with the summary printed and two sticks copied to and from and compared, was not tried (`smoke-fd14-ehci`).

### Controllers and power

- Task 1.4, the controller's interrupt: the switch that lets the driver use a controller's interrupt line, `/IRQ`, was not tried; without it the driver polls the controllers. The planned readings were not made: the line hooked and unmasked on FreeDOS 1.4 over UHCI, OHCI, EHCI and xHCI and on MS-DOS 6.22 over UHCI, OHCI and xHCI; the control runs without `/IRQ` on both systems over EHCI; and the lines let go at Windows' start, at `RTCSTOP K` and at INT 19h on both systems over EHCI (`dlane7-i-m-ohci`, `dlane7-i-m-uhci`, `dlane7-i-m-xhci`, `dlane7-n-m-ehci`, `dlane7-s-m-ehci`, `dlane7-i-f-ehci`, `dlane7-i-f-ohci`, `dlane7-i-f-uhci`, `dlane7-i-f-xhci`, `dlane7-n-f-ehci`, `dlane7-s-f-ehci`).
- Task 1.12, suspend and standby: a suspend made during a copy was tried on MS-DOS 6.22 and FreeDOS 1.4 over UHCI, OHCI, EHCI, ICH9's EHCI with its companions and xHCI (`docs/testing/dos-host-apm-timed.md`), and the copy made across it was lost in most of those runs; it was equal in the two runs read again with the disks held across a suspend (issue 0016, open), so the other runs were not read again on that build, and a standby was not tried. The readings planned for the APM stop's bound counted by tick changes, with a resume test adding a day, on MS-DOS 6.22 over EHCI and FreeDOS 1.4 over EHCI, were not made (`apm-msdos622-ehci`, `apm-fd14-ehci`).
- Task 1.3, the stop at a restart: the restart gate counted by tick changes, the stop at Ctrl+Alt+Del, the gate and INT 19h, was not tried on MS-DOS 6.22 over EHCI and FreeDOS 1.4 over EHCI (`rst-msdos622-ehci`, `rst-fd14-ehci`).

### Keyboards and mice

- Task 2.1, HID reports through the HID core: a keyboard that reports only in the report protocol was not tried; the emulator's keyboard is a boot keyboard. The USB keyboard through the HID glue and the adapter was not tried on MS-DOS 6.22 over EHCI, OHCI, UHCI and xHCI and on FreeDOS 1.4 over EHCI, OHCI and xHCI: `dl11-p6-msdos622-ehci`, `dl11-p6-msdos622-ohci`, `dl11-p6-msdos622-uhci`, `dl11-p6-msdos622-xhci`, `dl11-p6-fd14-ehci`, `dl11-p6-fd14-ohci` and `dl11-p6-fd14-xhci`.
- Task 2.2, the keyboard controller's path: whether a machine's BIOS waits at Pause was not tried.
- Task 2.3, the mouse: a mouse with five buttons, or with a horizontal wheel, was not tried.
- Task 2.4, absolute pointers: a touch screen, a digitizer and a real tablet were not tried; the emulator's tablet was tried.
- Task 2.5, touchpads: a touchpad was not tried; the emulator offers none.
- Task 2.2, the typematic rate: a keyboard's rate was not read in a program that polls only by the timer tick, nor the PS/2 keyboard's own repeat, nor the rounding of a rate between whole rates (`docs/testing/dos-host-sysrq-typematic.md`).
- The PS/2 byte fix (issue 0015): the final revision was not read in QEMU on MS-DOS 6.22 or FreeDOS 1.4; the readings are the earlier revision's (`docs/testing/dos-host-ps2-byte.md`).

### Storage

- Tasks 1.7, 3.5 and 1.3, a device plugged in later, a stick the BIOS numbered and a warm restart: the planned readings of a hot plug at a root port and behind a hub, a stick the BIOS numbered, and a warm restart were not made on MS-DOS 6.22 over OHCI, UHCI and xHCI and on FreeDOS 1.4 over EHCI, OHCI, UHCI and xHCI: `dl11-p4-msdos622-ohci`, `dl11-p4-msdos622-uhci`, `dl11-p4-msdos622-xhci`, `dl11-p4-fd14-ehci`, `dl11-p4-fd14-ohci`, `dl11-p4-fd14-uhci` and `dl11-p4-fd14-xhci`.
- Task 3.1, Bulk-Only and UAS: CBI devices were not tried; QEMU offers none. The storage core through the class adapter, with two sticks copied to and from and compared, was not tried on MS-DOS 6.22 and FreeDOS 1.4 over EHCI (`dl11-smoke-msdos622-ehci`, `dl11-smoke-fd14-ehci`).
- Task 3.6, the CD device: a USB CD or DVD drive's audio calls were not tried on a drive; the emulator's CD drive refuses them, and a real drive was not tried. (Task 3.6-R.)

### The programming interface and the DOS tool

- Task 1.11, beside another driver: `RDCU_FN_HCS`, naming whose a controller is, is host-tested only; `/NOMSC`'s EDD path with a BIOS that names a controller, the cases 5 (mice on both drivers with CuteMouse), 6's standard mode part (Windows 3.1 with each driver's stick opened in File Manager) and 7 (after a Ctrl+Alt+Del restart) and the machine readings of record 0008, section 7 were not tried (`docs/testing/dos-host-beside-another-driver.md`).
- The core commit the DOS tool reports after a pin move was not read in a guest (`docs/testing/dos-host-pins-7b54ca0.md`).
- Task 1.9, the WINUSB interface beside the driver: `RDCUWAPI.COM` with WINUSB 1.2's `WININFO.EXE` (`/T`, `/U`, `/P`, `/E`) and `USBTREE.EXE`, `RDCUINFO.EXE`'s line for it, and its refusal with WINUSB loaded were not tried on MS-DOS 6.22 and FreeDOS 1.4. `/WAPI` with MSCDEX's line, and a run without `/WAPI` keeping the line, were not tried on MS-DOS 6.22, and `/WAPI`'s line made by the installer, the program loaded at the start and the uninstaller taking its line out were not tried on FreeDOS 1.4 (`wapi-cd-msdos622`, `wapi-fd14`).
- Task 4.1, the DOS tool: the views, a stick copied to, stopped by `/E` and taken out, its file compared, and the tool's 110-tick wait for the re-hooked INT 2Fh, were not tried on MS-DOS 6.22 over EHCI, OHCI, UHCI and xHCI and on FreeDOS 1.4 over OHCI, UHCI and xHCI: `dl11-tool-msdos622-ehci`, `dl11-tool-msdos622-ohci`, `dl11-tool-msdos622-uhci`, `dl11-tool-msdos622-xhci`, `dl11-tool-fd14-ohci`, `dl11-tool-fd14-uhci`, `dl11-tool-fd14-xhci`, `tool-int2f-msdos622-uhci` and `tool-int2f-fd14-uhci`.
- Tasks 1.18 and 1.18-R, the generic USB transfers (`docs/testing/dos-host-generic-transfers.md`): the eight legs on MS-DOS 6.22 and FreeDOS 1.4 over UHCI, OHCI, EHCI and xHCI were read once each in QEMU against a test fixture; the four-opens case (the rig skips it) and the readings beyond the fixture were not made: APM stop and a fresh start with queued reads, the post-EOI timer-chain and INT 28h callers, buffers in UMBs and through VCPI, a DPMI client, the Windows 3.x and Windows 95 entries answering BADFN, and class I/O under generic bandwidth pressure with `usb-kbd` and `usb-storage`. A real USB device was not tried.

### Windows 1 and 2

- Task 5.2, the mouse through the DOS mouse interface: Windows 1.x and 2.x on a real machine with a USB mouse were not tried.

- Task 5.1, the keyboard and disks under Windows 1.0x and 2.x: Windows 1.04 was tried with a USB keyboard and with USB sticks shown as drives, but no program could be started there to open a file from a stick; a real machine was not tried.

### Windows 3.x

- Task 6.2, the Windows 3.x mouse driver: Windows 3.1 started over an installation the installer made, with the mouse driver then working, was not tried (`docs/testing/dos-host-installer.md`), nor was a real machine; the fourth and fifth buttons on Windows 3.0 were read and do nothing (issue 0010).
- Task 6.1, the DOS driver under Windows 3.0 in real mode and Windows 3.x in standard mode: the driver's use of a controller's interrupt line while Windows ran was not tried.
- Task 6.4, the USB Tree: Windows 3.0 and 3.1 in standard mode, FreeDOS 1.4 over xHCI and a machine were not tried; it was read in Windows 3.0's real mode (`docs/testing/dos-host-tree-real-mode.md`).
- Task 6.4, the wheel helper and the saved pointer speed: the helper sending the saved speed 200 to the driver, and with no key and then the key 500 sending nothing, were not tried on MS-DOS with Windows 3.1 in standard mode (`w31s-speed200`, `w31s-nokey`).

- Task 14.9-R, the Windows 3.x communications driver. Retail and RDC COMM answers were compared in the emulator for the printer port and, in Windows 3.0 real mode, for a USB serial port. The serial comparison in Windows 3.1 standard mode, the current driver's comparison on a UART, and every reading on real hardware are owed ([comm-test-program.md](comm-test-program.md#the-guest-matrix-with-a-usb-serial-port)).

### Windows 3.x in 386 enhanced mode

- Task 7.4, a paged-out buffer: no guest reading has made Windows move a caller's buffer out of memory. Windows 3.x does that for a DOS box only with 32-bit disk access, whose own driver fails in the emulator, with or without this driver. The driver's locking of the pages is covered by a host test (`tests/win386/diskmod.c`).
- Task 7.4, ending a program in its disk call: ending a Windows application (Ctrl+Alt+Del) or a DPMI client's DOS box (Close) while its request is under way was not read. In the emulator Windows ended neither during the request.
- Task 7.6, a Windows start given up before any driver loads: the reading was dropped. A missing driver file or a low `MaxPhysPage` does not make Windows give up; it goes on after a key. A start that fails and returns to DOS is read by the startup abort reading.
- Task 7.3, input under Windows 3.0 on xHCI: not read. The emulator's xHCI with a USB keyboard present at start stops Windows 3.0's start with no driver loaded at all (issue 0020). A real machine was not tried.
- Tasks 7.2 and 7.6, timing: the longest gap between passes, the longest pass and the longest span with interrupts off, per Windows version and across stop and restart, were not measured against any bound.
- Task 7.2, a decline by the driver itself: the guest reading that gave Windows 3.1x the Windows 3.0 image was dropped, DOS no longer offering that image to Windows 3.1x. The decline and DOS's restart are covered by the hand-over host model (`tests/dos-host/initmodel.py`).

### Windows 95 and 98 in MS-DOS mode

- Task 3.8, the MS-DOS mode: in the MS-DOS mode of Windows 95 and 98, Windows 95's releases other than OSR2, Windows 98 first edition's outstanding INT 13h call, and OHCI and EHCI controllers, were not tried.

### Starting from a USB disk

- Task 15.2, the boot sector, the loader and the FAT reader: the loader from a floppy, the memory hidden, MS-DOS 6.22 with HIMEM.SYS and FreeDOS 1.4 with HIMEMX started after it, `MEM /C` kept, and the loader with the bounded FAT reader starting each system, were not tried (`ld-msdos622`, `ms-msdos622`, `ld-fd14`, `ms-fd14`).
- Task 15.2, `RDCUCORE.BIN` started in mode 2: the image started by the loader, the stick found and named drive `80h`, and the controllers stopped, were not tried on MS-DOS 6.22 from power on over EHCI, with `RDCUBOOT.CFG`'s `/DISK:1` and `/WAIT:5` over EHCI, with a processor without a time stamp counter over UHCI, and over OHCI, UHCI and xHCI, and on FreeDOS 1.4 over EHCI, OHCI, UHCI, UHCI with a processor without a time stamp counter, xHCI, and xHCI from power on: `core-msdos622-ehci-boot`, `core-msdos622-ehci-cfg`, `core-msdos622-ohci`, `core-msdos622-uhci`, `core-msdos622-uhci-486`, `core-msdos622-xhci`, `core-fd14-ehci`, `core-fd14-ohci`, `core-fd14-uhci`, `core-fd14-uhci-486`, `core-fd14-xhci` and `core-fd14-xhci-boot`.
- Task 15.3, the disk served as drive `80h`: two IDE disks beside the USB disk, read and written as `81h` and `82h`, and the loader serving the disk on FreeDOS 1.4 over EHCI, were not tried (`hand154-serve-msdos622-uhci-ide2`, `hand154-serve-fd14-ehci`).
- Task 15.4, the hand-over to `RDCUDOS.SYS`: the hand-over on MS-DOS 6.22 over UHCI and xHCI and on FreeDOS 1.4 over EHCI, UHCI and xHCI, the refusal at `-m 4` with the driver refused before the stop and the loader serving on, the test build's `RDCUDOSF.SYS` failing INIT after the stop, and the undo, were not tried: `hand154-handover-msdos622-uhci`, `hand154-handover-msdos622-xhci`, `hand154-mem4-msdos622-ehci`, `hand154-undo-msdos622-ehci`, `hand154-handover-fd14-ehci`, `hand154-mem4-fd14-ehci`, `hand154-undo-fd14-ehci`, `hand154-handover-fd14-uhci` and `hand154-handover-fd14-xhci`.
- Task 15.5, the maker: the floppy made, started and undone on FreeDOS 1.4; the same on a DOS 3.0 BPB floppy on MS-DOS 6.22 and FreeDOS 1.4; the installer's offer and the uninstaller naming its partition, and the primary partition made and undone, on both systems, were not tried: `mkb-floppy-fd14`, `mkb-floppy30-msdos622`, `mkb-floppy30-fd14`, `mkb-install-msdos622`, `mkb-install-fd14`, `mkb-part-msdos622` and `mkb-part-fd14`.
- Task 15.6, the loader under a V86 memory manager: FreeDOS 1.4 from the start floppy with JEMMEX before `RDCUDOS.SYS`, the loader serving drive `80h` in V86 mode through JEMM's VCPI server, was not tried (`vcpi-fd14-jemm-ehci`).
- Task 15.7, Windows 3.x from such a disk: Windows 3.x in real and standard mode from a USB disk the BIOS cannot start was not tried, and no guest reading of the task was made.

- Record 0015, section 2.1, the BIOS disk's number given back after Windows 3.x in 386 enhanced mode: not read on Windows 3.0 and 3.11, over OHCI, EHCI or xHCI, or on real hardware, and an exchange during the controller stops is not tried (it cannot be seen).

### Sound and cameras

- Task 8.7, the DOS sound test program: `RDCUATST.EXE`'s installation check, empty and populated device lists, tone, WAV playback and recording, MIDI output and input, mixer, settings output and log are unread in a guest. Playback and capture with QEMU usb-audio on MS-DOS 6.22 and FreeDOS 1.4 follow S2 (design record 0035, section 13.6).
- Tasks 8.3 and 8.8, the Windows 3.x sound driver and its install: `RDCUINS /STD`'s sound install and `RDCUSND.DRV` on Windows 3.0 with the Multimedia Extensions and on Windows 3.1 in standard mode, and `RDCUMIX.EXE` on Windows 3.1 in standard mode, were not tried; the driver reaches a device only once the audio core is in the image (tasks 8.1 and 8.2). A MIDI interface was not read on any system: QEMU offers none, and design record 0035, section 9 plans playback and recording only.
- Task 7.10 and record 0035, section 14.7, the sound bridge for WINAUDIO (the public WINAUDIO project, commit 458786f17a5b14663024793e09d912e65e3c7b85, its `bin` files used only in guests, each by its SHA-256): DOS with this driver loaded before WINAUDIO.SYS, the start message naming the USB bridge and the Sound Blaster emulation heard through a USB Audio device (`/USBSB` where there is another sound device); the step-back case: USBWIN.SYS `/USB` (USBWIN 1.3, the maintainers' copy, files used by SHA-256: USBWIN.SYS, USBWCORE.BIN) loaded first, this driver second and WINAUDIO.SYS third, this driver stepping back and logging it and WINAUDIO bridging to USBWIN; the later case: this driver first, USBWIN.SYS `/USB` second and WINAUDIO.SYS third, this driver withdrawing its answer within seconds and logging it, WINAUDIO bridging to USBWIN; 386 enhanced mode and Windows 95, 98 and ME once their stub VxD exists. The case with this driver loaded before WINAUDIO.SYS is read in the emulator (`dos-audio-iso.md`, "WINAUDIO beside the driver"); the others were not read in a guest.
- High-speed USB audio on a bare EHCI controller needs real hardware. QEMU's usb-audio is full speed only. The EHCI playback leg uses a UHCI companion.
- Tasks 8.3-R and 8.8-R, the Windows 3.x sound driver and its install: there is no Windows 3.0 base with the Multimedia Extensions here, so installation, playback and mixer readings for that setup are still owed. The Windows 3.0 beep driver and the Windows 3.1 standard-mode sound readings were taken.
- Task 7.10 and record 0035, section 14.7, the sound bridge for WINAUDIO (the public WINAUDIO project, commit 458786f17a5b14663024793e09d912e65e3c7b85, its `bin` files used only in guests, each by its SHA-256): DOS with this driver loaded before WINAUDIO.SYS, the start message naming the USB bridge and the Sound Blaster emulation heard through a USB Audio device (`/USBSB` where there is another sound device); the step-back case: USBWIN.SYS `/USB` (USBWIN 1.3, the maintainers' copy, files used by SHA-256: USBWIN.SYS, USBWCORE.BIN) loaded first, this driver second and WINAUDIO.SYS third, this driver stepping back and logging it and WINAUDIO bridging to USBWIN. With WINAUDIO alone beside this driver the DOS cases are read in the emulator (`dos-audio-iso.md`, "WINAUDIO beside the driver"); the USBWIN cases were not read.
- Task 7.10, sound bridge legs C4: Windows 3.x in 386 enhanced mode and Windows 95, 98 and ME wait for the Phase 7 stub VxD.
- Task 9.3, the DOS tool: listing modes with `RDCUTRDO /C` and saving a frame that opens as a picture from QEMU's `usb-uvc` on MS-DOS 6.22 and FreeDOS 1.4 were not tried. These emulator readings wait on C3 (design record 0036, section 11.7).
- Tasks 9.2 and 9.4, the camera program and its install: a live picture and a photo on Windows 3.1 in standard mode were not tried. The program needs the video core in the image (task 9.1; design record 0036, section 8).

### Thunderbolt and USB4

- Tasks 10.1 to 10.4 and 10.7: the host interfaces, the firmware's and the driver's own connection manager, the PCI Express tunnels and USB3 tunnels, the PCI Express hot plug, the ASM4242 handover and the view of `RDCUTRDO /B` and the USB Tree were not read in a guest: a dock behind a tunnel under each manager, a USB3 tunnel's hub and a chain of two were not tried (design record 0034, section 12; `docs/testing/dos-tbt-host.md`). Tasks 10.5, 10.6 and 10.8 are not ticked.
- Task 10.4, PCI Express hot plug: an xHCI controller on a q35 root port, plugged in at the DOS prompt, taken out by the slot's button and plugged in again, and one present at power-on that the firmware had set up, were tried on MS-DOS 6.22 (`tests/dos-host/dockdos.py`). Not tried: a controller present at power-on that the firmware did not set up and only the driver places and starts, as a dock may be; a surprise removal; FreeDOS; an EHCI or OHCI controller plugged in so.
