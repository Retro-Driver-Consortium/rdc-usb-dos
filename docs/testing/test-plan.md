# Test plan

This plan (roadmap task 0.7) records the guest bases, controller coverage
and fixtures for the parity phases. The test records give the observed
results for each build and scenario.

## Rules for every reading

From `AGENTS.md`, "How work is done", and the exits of the roadmap:

- **A record says what was read.** What was run, on what, and what was observed: the build's commit; the system with its version, release and language; for Windows 3.x the mode it ran in; for Windows 95 its release and whether the OSR 2.1 USB supplement was installed; the memory managers loaded (the XMS driver, an EMM386 or none); any other USB driver present; and the machine or the emulator.
- **A reading on an emulator is called that,** naming the emulator, its version, the machine it modelled and the controller model it presented. **A single reading is called single.** Nothing is described as tested that was not.
- **An emulator may stand for a machine** (roadmap question 432, D63; maintainers: "Yes, for everything"): emulator readings, custom QEMU models and usb4-emu included, may close any hardware exit, each saying so; a reading on a real machine is extra evidence, not a requirement. Where an exit asks for a reading "on each system", an emulator reading meets it as an emulator reading, and the record says so. The rule this replaces, kept as history: "An emulator does not stand for a machine. Where an exit asks for real hardware, or for what only a machine has (a Thunderbolt dock, a USB touchpad, a UAS drive at SuperSpeed), an emulator reading does not meet it."
- **Machines are named by model and controller,** with the controller's PCI ids and its firmware version where they matter, never by a host name.
- **Media are named by file,** as `docs/references/README.md` lists them, with every update added after.
- **Guests can be rebuilt.** A record names the guest's settings (machine type, processor model, memory, controller models, disks, BIOS), so a fresh clone with its own media can set up the same guest.
- **No date.** A record names the commit and the versions it read, not when (`AGENTS.md`).
- **QEMU without system management mode for an xHCI with a USB keyboard, mouse or tablet at boot** (the roadmap's question 88). Such a guest is started with `-machine smm=off`: SeaBIOS polls those devices through system management mode at every timer tick, and QEMU emulating the processor itself can stop there, with any driver or none (issues 0004 and 0005). The guest scripts do it themselves (`tests/dos-host/hostrun.py`, `smm_rule`, used by `readrun.py`; `tests/guests/dosvm.py`); `--smm on` leaves the machine as it is, for a reading of the stop itself. A record of such a reading names the setting. Windows 3.0 in 386 enhanced mode was also seen to stop on QEMU's xHCI with a USB keyboard at boot and the mode off, with the driver and with none; for the `--leg` runs with the driver on an xHCI the guest rig (`tests/dos-host/enhancedrun.py`) attaches the keyboard after DOS has reached its prompt (issue 0020). Use the individual record for the setting of an earlier reading.

The repository's WINUSB 1.2 baseline records name commit 931b07f. The roadmap's "What parity means" describes the upstream verification with QEMU and SeaBIOS.

## The systems of parity

The release and mode scope is in the roadmap, "The systems of parity" (D13,
D15, D19, D20). Question 38 accepts the plan's form and the initial set
(MS-DOS 6.22, FreeDOS 1.4, Windows 1.04, Windows 2.03 and Windows 95 OSR2).
Question 39 puts QEMU UHCI first for each DOS phase. Use guest working copies
or overlays. Media and setup are recorded in [the media inventory](../references/README.md),
[the DOS and Win16 baseline](winusb-1.2-baseline.md) and
[the Windows 95 baseline](winusb-1.2-baseline-win95.md).

The controller column gives examples of recorded QEMU readings by system.
These are scoped to the named operations and drivers. Phase exits and their
individual records give the full criteria and any gaps.

| System and mode | Installed guest or media | Recorded QEMU controller coverage |
|---|---|---|
| MS-DOS 5.0 | 720 KB install set held. A 1.44 MB image is also held, with completeness unconfirmed. No installed base identified | No controller reading identified |
| MS-DOS 6.x | MS-DOS 6.22 installed, with three setup floppies recorded. No installed 6.0, 6.2 or 6.21 base identified | UHCI, OHCI, EHCI and xHCI for the DOS driver ([options and flush](dos-host-options-flush.md)). ICH9 EHCI with UHCI companions also read ([restart](dos-host-restart-stop.md)) |
| MS-DOS 7.0 | Windows 95 first release installed. No separate DOS 7.0 base identified | No DOS-driver controller reading identified for 7.0 |
| MS-DOS 7.1 | Windows 95 OSR2 and later variants listed below, and Windows 98 first edition and Second Edition installed | UHCI on Windows 95 OSR2 for the DOS-mode hand-over. UHCI and xHCI on Windows 98 FE and SE for DOS and hand-over cases. FAT32 work on UHCI and xHCI under SE ([DOS modes](dos-host-dos-modes.md), [98 FE](dos-host-win98fe.md), [98 SE INT 13h](dos-host-in13-windows98.md)) |
| MS-DOS 8.0 | Windows ME installed. The FAT32 record boots the Windows ME startup floppy with the installed disk attached | FAT32 read and write on UHCI and xHCI, format on UHCI. The installed Windows ME control loaded no real-mode driver and had no restart-to-DOS mode ([DOS modes](dos-host-dos-modes.md)) |
| FreeDOS 1.4 | Installed, with the live CD recorded | UHCI, OHCI, EHCI and xHCI for the DOS driver ([options and flush](dos-host-options-flush.md)). ICH9 EHCI with UHCI companions also read ([restart](dos-host-restart-stop.md)) |
| Windows 1.0x | Windows 1.04 installed on MS-DOS 6.22. No 1.01 or 1.03 base identified | UHCI for input and storage. UHCI, EHCI and xHCI for the USB Tree ([input and storage](dos-host-windows-1-2.md), [USB Tree](dos-host-tree-windows-1-2-and-dos.md)) |
| Windows 2.x, real mode | Windows 2.03 installed on MS-DOS 6.22. No 2.11 base identified. Windows/386 2.x is outside D15 | UHCI, OHCI and xHCI for input and storage, with the xHCI boot-input limitation below. UHCI, EHCI and xHCI for the USB Tree ([input and storage](dos-host-windows-1-2.md), [USB Tree](dos-host-tree-windows-1-2-and-dos.md)) |
| Windows 3.0, real, standard and 386 enhanced | Installed on MS-DOS 6.22. No separate Multimedia Extensions base identified | Real and standard mouse driver on UHCI and xHCI, plus real mode on a FreeDOS 1.4 test fixture. Enhanced-mode WINUSB baseline in its own record ([Setup](dos-host-win3-setup.md), [WINUSB baseline](winusb-1.2-baseline.md)) |
| Windows 3.1, standard and 386 enhanced | Installed on MS-DOS 6.22 | Standard mouse Setup on UHCI, OHCI, EHCI and xHCI, and DOS-driver hand-over at enhanced-mode entry and exit on UHCI and xHCI ([Setup](dos-host-win3-setup.md), [hand-over](dos-host-handover.md)) |
| Windows 3.11 retail, standard and 386 enhanced | Install floppies held. No installed base identified | No controller reading identified |
| Windows for Workgroups 3.11, 386 enhanced | Installed on MS-DOS 6.22 | WINUSB baseline across UHCI, OHCI, EHCI and xHCI, with gaps by operation. That record is evidence for WINUSB 1.2 ([WINUSB baseline](winusb-1.2-baseline.md)) |
| Windows 95 first release (4.00.950) | Installed, without the supplement | UHCI Device Manager control before WINUSB. No Windows-side driver reading identified ([Windows 95 baseline](winusb-1.2-baseline-win95.md)) |
| Windows 95 OSR1 (4.00.950 A) | No distinct installed base or media identified | No controller reading identified |
| Windows 95 OSR2 (4.00.950 B) | Installed, without the supplement | WINUSB 1.2 baseline on both PIIX UHCI models, OHCI, EHCI alone and with UHCI companions, and both xHCI models. DOS-side RDC hand-over on UHCI ([Windows 95 baseline](winusb-1.2-baseline-win95.md), [DOS modes](dos-host-dos-modes.md)) |
| Windows 95 OSR 2.1 | Installed as OSR2 with the USB supplement (registry 4.03.1214). The unsupplemented comparison is OSR2 | WINUSB 1.2 baseline on PIIX3 UHCI, OHCI, EHCI with UHCI companions and QEMU xHCI. The PIIX3 case retained Windows' UHCI driver ([Windows 95 baseline](winusb-1.2-baseline-win95.md)) |
| Windows 95 OSR 2.5 (4.00.950 C) | Installed without the supplement. No supplemented OSR 2.5 base confirmed | WINUSB 1.2 baseline on PIIX3 UHCI, OHCI, EHCI with UHCI companions and QEMU xHCI ([Windows 95 baseline](winusb-1.2-baseline-win95.md)) |

For standalone DOS use XMS alone and the applicable VCPI variants, including
EMM386 for MS-DOS and JEMM386 or JEMMEX for FreeDOS. Include low and high
loading where the scenario applies. For Windows 1 and 2 the mouse interface
is INT 33h (D14). For Windows 3.x, question 140 assigns the enhanced-mode
driver to this repository. The DOS-driver hand-over readings exercise the
DOS side. For Windows 95 record the supplement state for every run. Compare
with and without the OSR 2.1 supplement where the setup supports it, and
record outcomes or fixture gaps for each release. D21 calls for separate
installations for the RDC Windows 95 VxD and the rdc-usb-windows stack.
Windows 98 and ME guests here cover DOS-mode control cases under D13.

## Where readings are taken

### Emulators

Stock QEMU 11.1.0 supplies SeaBIOS and UHCI (PIIX3, PIIX4 and ICH9),
OHCI (pci-ohci), EHCI (standalone and ICH9 with UHCI companions), and xHCI
(QEMU and NEC). Stock fixtures include a full-speed hub, USB storage and
UAS, keyboard, mouse, tablet, audio and FTDI serial. A bare stock EHCI port
requires a high-speed device in the guest runner. Use the companion
configuration for low- or full-speed HID. Stock QEMU has no Thunderbolt or
USB4 host. See the xHCI boot-input rule above for the SeaBIOS SMM stop.

| Available fixture | Coverage it can exercise | Evidence and limits |
|---|---|---|
| Custom QEMU 11.1.2, rdc-models2 at dfacbff | EHCI single and multiple transaction translators, no-companion EHCI, PCI identities and OHCI ownership. xHCI port speed and link faults, SuperSpeed hubs, Intel PCH routing and synthetic legacy ownership. USB touchpad, touch and pen, audio/MIDI, UVC and vendor cameras, serial, printer, UFI floppy, card reader and bulk throughput | The older EHCI TT model has a DOS emulator reading ([core 0877504](dos-host-core-0877504.md)). The combined build inventory records model availability and smoke checks. Record the exact build and model options for a driver reading. The synthetic legacy owner has limits when generated xHCI extended capabilities are enabled. The printer's 1284.4 responder is minimal and its character backend can block. The bulk-only UFI model lacks READ FORMAT CAPACITIES, and FORMAT UNIT does not format |
| Custom QEMU 11.1.2, usb4-emu at de138c9 | Thunderbolt 3 and USB4 hosts, routers, dock presets, tunneled NVMe and fault cases | Model listing and startup smoke recorded. Record the build and BIOS firmware used. Phase 10 guest readings are tracked by their own tasks, including 10.7-R |
| Custom QEMU 11.1.2, qm-ohcilong at 3947a3a | OHCI bulk OUT with long TDs | The model's own WRITE(10) and readback check passed on the patched model and failed on stock 11.1.0. This build carries the OHCI fix alone |
| USB redirection (usb-redir) | Stock QEMU and the refreshed rdc-models2 and usb4-emu builds can attach socket-backed device simulators. The inventory includes UFI, UVC, audio, MIDI, serial and HID sources | UFI attachment and resets were smoke checked with both refreshed builds. That observation covers attachment, while data transfer and RDC driver behavior need their own readings |

86Box 6.0 is historical (question 41). Its UHCI and OHCI functions are
register stubs with no USB device or transfer path. Earlier readings remain
in issue 0014 and rdc-usb-windows's test record. No DOSBox-X controller
reading is recorded.

### The guest runners

[tests/guests/matrix.py](../../tests/guests/matrix.py) schedules the rows
of a supplied plan file and skips rows whose result.json already exists.
The default runner, baseline.py, takes the installed guest, controller and
Windows mode as row arguments. Select win95run.py for the Windows 95
baseline. Both take controller names from dosvm.py: uhci, uhci4, ohci,
ehci, ehcic (EHCI with companions), xhci and nec. The schedulable rows
depend on the supplied bases and arguments. Use the tracked scenario
runners in tests/dos-host/ and tests/boot/ for the RDC readings cited here.
See [the guest runner instructions](../../tests/guests/README.md).

For the enhanced-mode runner's /WIN reading, the check named "DOS input
hooks off at INIT and 1606h" uses the diagnostic shell's input-hook state
at those points. The keyboard probe counts driver-logged USB keyboard
events before and after Windows. /WIN starts no HID class in DOS, and
SeaBIOS legacy USB can still deliver the keystrokes to the DOS prompt.

### Real machines

Question 40 shares rdc-usb-windows's machine list. No machine is assigned to this plan. The following configurations can add real-machine evidence under D63.

- A machine for each controller type, UHCI, OHCI, EHCI with its companion controllers, and xHCI, that starts DOS from its BIOS, with a keyboard controller for the keyboard controller path (Phase 2; WINUSB M, "1. Requirements").
- An Intel 7, 8 or 9 series machine, for the routing of the EHCI ports to xHCI (task 1.5). rdc-usb-windows's test plan lists candidates of those series by model; none is named here.
- A machine whose BIOS has its own USB support, for the take-over and the hand-back at a restart (tasks 1.3, 11.3).
- A machine that starts from a USB stick (tasks 3.5, 11.6).
- A machine with a PS/2 keyboard and mouse beside USB (task 2.8).
- A controller with a register window above 4 GB, for the limit of task 1.6.
- A Thunderbolt 3 host under the firmware's connection manager, a USB4 host under the driver's own, and a Thunderbolt 1 to 3 Apple machine, with a Thunderbolt 3 dock and a USB4 dock (Phase 10).
- A machine on which Windows 95 and Windows 3.x install and run, for Phases 7 and 11.

### Devices

A SanDisk USB stick (0781:55AB) was read on stock QEMU EHCI with
USB passthrough. FreeDOS 1.4 exercised file I/O and MS-DOS 6.22 exercised
raw reads, each once. [Passthrough record](dos-host-real-stick.md)

To be named: a USB keyboard that works only in report protocol; a wheel mouse with five buttons; a tablet; a USB touchpad that reports as a touchpad; a stick with FAT16 and one with FAT32; a UAS drive; a USB CD or DVD drive; a USB 2.0 hub and a USB 3 hub; a USB headset and a USB MIDI interface; a UVC camera.

## Setup refusal and controller selection

Under amended D12, Setup refuses WINUSB and other known DOS USB drivers
before changing files. Task 4.5 covers exit code 5 on MS-DOS and FreeDOS,
with conflicts in the boot files and the selected Windows installations.
Task 1.11 retains the driver's own `/HC:` and `/NOHC:` switches. An EHCI
controller and its companions form one group. The WINUSB ownership
readings below document the behavior before the D12 amendment.

| Case | Evidence and remaining reading |
|---|---|
| Explicit controller lists, EHCI grouping and historical WINUSB query readings | QEMU on MS-DOS 6.22 and FreeDOS 1.4, each case single. The release-image record has 12 cases on each system (24 total), including WINUSB's INT 2Fh D400h answer, /HC and /NOHC, combined lists, malformed-list refusals and /NOMSC fallback. The three malformed lists per system produced the expected tool failures ([coexistence](dos-host-beside-another-driver.md)) |
| BIOS ownership of the DOS boot disk | Eleven passing single QEMU readings on MS-DOS 6.22 and FreeDOS 1.4 cover an injected EDD 3.0 path, an EHCI group left to the BIOS, xHCI served, and the fallback and USB-boot controls. RDCUTRDO /H showed the BIOS ownership reason ([boot-disk EDD](dos-host-boot-disk-edd.md)) |
| Remaining task 1.11 readings | Current /H switch reasons still need guest readings. The WINUSB query cases are historical under amended D12. The MS-DOS EMM386 and DEVICEHIGH USB-boot case is tracked as 1.11-R. The earlier /NOMSC coexistence run reached only the SeaBIOS fallback |

## The CD driver's audio calls

Roadmap task 3.6, design record 0011 (section 11, "On a machine"; its open point on the audio calls) and its test record. QEMU's `scsi-cd` refuses READ SUB-CHANNEL, PLAY AUDIO MSF and STOP PLAY/SCAN, so `RDCUCD.SYS`'s audio calls are read only on the host model and in the build; a reading in QEMU shows the refusals, not the calls. The audio data path still needs a guest reading. No machine, drive or audio-capable emulator fixture is identified for these calls.

**Machines.** From "Real machines" above: one machine of each of two controller types, an xHCI one and one of UHCI, OHCI or EHCI, each starting DOS from its BIOS; a third of another type where one is named. Each is named in the record by model and controller (PCI ids), as the rules above say. The same discs and drives are used on each, so a difference is the controller's.

**Drives.** From "Devices" above, "a USB CD or DVD drive": at least two drives with different USB bridge chips (named by vendor and product id, and by model), one a slim bus-powered CD or DVD drive and one a drive with its own power. Whether a drive has a headphone socket or a line output is noted: many USB drives have none, so what is heard is not a pass criterion (below).

**The audio CD.** A Red Book disc the maintainers make from their own material, so that no third party's recording is needed:

- at least four audio tracks of different lengths, one of at least 3 minutes and three of at least 60 seconds, so that a position can be sampled several times inside a track and a play range can cross a track boundary;
- a tone of a different pitch on each track, or a spoken track number, so that the track played is told by ear where a socket exists;
- the disc's table of contents written down beforehand (each track's start, the lead-out, each track's control nibble): the expected values the pass criteria use;
- a second disc, mixed mode or enhanced, with a data track first and audio after, for the control nibble and for the calls on a data track; and a data CD, as the control.

**What is exercised.** MSCDEX's calls, as request headers sent through INT 2Fh `1510h` to `RDCUCD01`, as `CDT.COM` of the CD device's QEMU readings sends them (one request, its status word and its control block printed):

| Call | Request | Read |
|---|---|---|
| Disc info and track info | IOCTL input 10 and 11 | The first and last track, the lead-out, each track's start and control nibble equal the written table of contents |
| Play | PLAY AUDIO, a start and a count | A whole track; a range across two tracks; a range inside one track; a count of 0 (WINUSB's seek) |
| Q-channel position | IOCTL input 12, sampled at least three times a few seconds apart while playing, and once stopped | Control and ADR, track, index, the track-relative and the absolute MSF; the position advances at the clock's rate and lies in the range played |
| Audio status | IOCTL input 15 | The paused flag and the start and end of the range, as played and as paused |
| Pause and resume | STOP AUDIO while playing (MSCDEX's first stop pauses), then RESUME AUDIO | The position holds while paused and goes on from it after the resume; status 15 shows paused, then not |
| Stop | The sequence: PLAY, STOP (pauses), STOP again while paused (ends the play), RESUME. Then PLAY, STOP, RESUME (plays again), STOP (pauses again, it does not end the play), STOP again (ends), RESUME | After each end the busy bit is clear and IOCTL input 15 shows no pause; the RESUME after an end answers `810Ch` (not paused); a STOP while playing, after a RESUME, pauses |
| Device status | IOCTL input 6 while playing | The busy bit set as record 0011 gives it, clear when stopped or at the range's end |
| Catalog number | IOCTL input 14 | The drive's answer, or its refusal, recorded; no pass criterion, drives differ |
| Volume | IOCTL input 4, IOCTL output 3 | Accepted and no effect, as WINUSB (record 0011, section 12): the status word of each is read; the sound is not expected to change |
| A data track and a data disc | PLAY AUDIO on a data track | Refused with the status record 0011 gives, no sound, the drive left working |
| The Q-channel on a data track and a data disc | IOCTL input 12 | May succeed, as the host model expects on a data CD: the control nibble marks the track as data (`41h`, as the CD device's QEMU reading read for track 1) and the track, index and MSF fields are read as given; success is not a failure, and a refusal by a drive is recorded, not counted against the driver |
| A disc replaced or removed while paused, and removed while playing | PLAY, STOP (paused), then the tray opened and a second disc put in, then IOCTL input 9 (media changed); and PLAY, then the tray opened with no disc put back, then IOCTL input 6 (device status), then the tray closed on a disc. The request that detects the change is sent first: while paused the driver sends the drive no command, and IOCTL input 15 answers from the state it holds, so read before the detection it can still show the earlier disc's paused range | Input 9 answers changed (`FFh`) after the replacement; input 6 shows no disc after the removal. After each detection, IOCTL input 15 shows no pause and a range of 0 to 0 (both the start and the end are LBA 0 in the MSF form, `RdcuCdLbaToMsf(0)`, as the host model checks it), the busy bit is clear, and RESUME answers `810Ch` (record 0011, question 182, the regression the core's clearing of the play state is to hold on a drive); no stale position from the Q-channel |

**How it is driven from DOS.** (a) `CDT.COM`, as it stands on the CD device's branch: it already takes IOCTL input and output with a control code and a byte (`CDT d I cc [tt]`, `CDT d O cc [aa]`) and PLAY, STOP and RESUME with their arguments (`CDT d P ssssssss nnnnnnnn`, `S`, `R`), and prints the status word and control block, so each row above is a line of a batch file. What remains for a separate change is the sampling loop, which sends IOCTL input 12 at a set interval and prints the clock beside each answer, and any further argument the rows need (a count of the samples, the interval): this is the measure. (b) A freeware DOS CD player that uses MSCDEX, chosen and recorded by file name, version, SHA-256 and source, never tracked (`AGENTS.md`, "Third-party material and provenance"), played through the same drive: play, pause, resume, stop, next and previous track, its time display read against (a)'s Q-channel readings. The player is a cross-check of what a real program does; it is not the measure. Both run on MS-DOS 6.22 with `MSCDEX.EXE` and on FreeDOS 1.4 with `SHSUCDX.COM`, raw and loaded high, so that both CD extensions are read.

**What is recorded**, beside what the rules above ask:

- the build's commit; the DOS and its CD extension with versions; the memory managers; the machine, its controller and the drive, each as named above; whether the drive was bus-powered;
- for each call, the status word before and after, the control block, and the sampled Q-channel fields with the interval between samples as timed by the program's own clock;
- the driver's log of the run, captured on its serial port (`/COM1`) by a machine at the other end, since a machine has no port `E9h`: the late commands (`cd: unit n: command xx took t ms, past its ms ms`), the figures line's counts of commands, failed commands and commands past their deadline, and the drive's attach line. That log gives no command and no sense by itself: the storage core writes each SCSI operation and its sense only at its trace level (`LOG_TRACE`). Prerequisite, a change of its own made before the reading: a trace build of the driver that carries that level to the serial port, so that each command's operation code, status and sense key, ASC and ASCQ are captured for a refusal to be told as the drive's or the driver's. Where no trace build is made, the reading records the counts only and claims no more than they show;
- what was heard, or "no socket", or "not listened to"; each reading is called single.

**Pass criteria.** A call passes on a drive when its row's expectation holds on both DOS systems on that drive:

- every request is answered and none hangs; each request completes in bounded time, by the storage core's stage bounds (record 0011, section 3, "The deadline"; question 185): a command is not ended at the CD core's `ms`, and a late answer is allowed where ending it would leave the device mid-command, provided it is delivered as answered, logged and counted. A late command is read for that handling: its log line is present, the figures line counts it, the status word MSCDEX received is the answer the drive gave, and the drive answers the next request;
- the Q-channel's track and absolute MSF are in the range played at every sample, advance between samples by the time elapsed (within two seconds over ten), and hold while paused;
- pause, resume and the two stops end in the states the table gives, with the status words of record 0011, section 4;
- a play of a range ends by itself at its end, the busy bit clearing;
- with the trace build, no failed command other than a refusal the table expects; without it, the figures line's failed count equals the refusals the table expects, no more;
- the player of (b) plays, pauses, resumes and stops through the same calls with no error shown, its time within two seconds of the Q-channel's.

The audio calls pass as a whole when each passes on at least two drives of different bridge chips and on a machine of each controller type read. A call a drive refuses with sense (ILLEGAL REQUEST on READ SUB-CHANNEL or PLAY AUDIO MSF) passes for the driver where the trace build's log shows the command was sent as the CD core builds it and the sense was returned to MSCDEX as the status word of record 0011 (with no trace build the refusal is recorded and cannot be told from the driver's); it is then a drive limit, recorded with the drive and its bridge ids, and the call is not counted as read on that drive. The volume rows are read for their answers only.

**Where the result goes.** A new test record, `docs/testing/dos-host-cd-audio-machine.md`, with its row in `docs/testing/README.md`: one line for each call on each drive, machine and DOS. Task 3.6-R remains open for the audio calls. D63 permits an emulator or a custom model when it exercises the audio commands and meets the same criteria. Stock QEMU's refusals cover only the refusal path. A call that fails, or a drive that refuses what others serve, goes to `docs/issues/` with what was observed, and the pass criteria are not softened to match. Record 0011's section 15 and its open point on the audio calls are updated by the change that adds the test record, not before. The sampling loop and its arguments are a separate change with its own host-checkable parts, made before the reading.

## Phases: what is read where

The roadmap gives the exits. The fixtures below are for planned readings,
and the system table links to recorded readings. Under D63, real machines
can add evidence in any phase.

| Phase | Systems | QEMU fixture or remaining gap |
|---|---|---|
| 0 | Build host | Fresh-clone build, task 0.3. See [build checks](build-checks.md) |
| 1 | Each DOS in scope | UHCI first, then OHCI, EHCI with and without companions, and xHCI. Use custom TT, ownership and routing models for the corresponding cases, and two controllers for controller selection |
| 2 | Each DOS in scope | USB keyboard, mouse and tablet, and PS/2 beside USB. Custom HID model for touch, pen and the USB precision touchpad. Record the exact protocol and button coverage |
| 3 | Each DOS in scope, including the DOS-mode guests | USB storage, UAS, USB boot and CD data. The audio-capable CD fixture is still missing |
| 4 | Each DOS in scope | Installer, uninstaller and DOS tool on guest copies. Include the Setup refusal cases of task 4.5 |
| 5 | Windows 1.04 and 2.03 | QEMU with the SMM rule above for xHCI boot input. The system table gives the recorded controller and case coverage |
| 6 | Windows 3.0 real and standard, Windows 3.1 and retail 3.11 standard | QEMU on the DOS host. A retail Windows 3.11 installed base is still missing |
| 7 | Windows 3.0, 3.1, retail 3.11 and Windows for Workgroups 3.11 in 386 enhanced mode | QEMU for VxD ownership and return to DOS. The DOS-only hand-over and WINUSB baseline readings are separate observations |
| 8 | DOS and the Windows 3.x modes of Phase 8 | Stock USB audio, custom audio and MIDI models, or redirected simulators. No Windows 3.0 Multimedia Extensions base identified |
| 9 | DOS and the Windows 3.x modes of Phase 9 | Custom UVC and vendor camera models or redirected UVC simulators |
| 10 | DOS and Windows 3.x where Phase 10 applies | usb4-emu hosts and docks, firmware-managed and driver-managed cases, cascading, hot plug and tunneled NVMe. Follow the task's topology and controller requirements |
| 11 | Each Windows 95 release and applicable supplement state | UHCI, OHCI, EHCI with and without companions, and xHCI. Use separate installations for the D21 checks. The baselines and missing release variants are listed above |
| 12 | Each system and feature the parity tables cover | The fixtures and gaps of the phases it gathers |
| 13 | As each item specifies | As each item specifies |
| 14 | DOS and the Windows 3.x modes of Phase 14 | Stock FTDI, custom USB serial or redirected serial simulators. Use emulated PC serial and printer ports for the corresponding non-USB cases |
| 15 | MS-DOS 6.22, FreeDOS 1.4 and the Windows 3.x modes in the exits | Start through the loader on QEMU. Read each controller and the BIOS-disk, VCPI and hand-over cases specified by the tasks |

## Open for the maintainers

Questions 38 to 42 record the accepted form and initial releases, QEMU
UHCI first, the shared machine list, the decision to drop 86Box, and the
programs considered before D12 was amended. The gaps above describe available
fixtures and recorded coverage. Each roadmap exit retains its own reading
requirements.
