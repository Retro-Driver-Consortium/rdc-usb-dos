# 0038 - The Windows 95 Plug and Play VxD

**Status: Proposed, for the maintainers; nothing built by it.** It is the one design for Windows 95, every release of it, with and without the OSR 2.1 USB supplement (roadmap Phase 11, D19, D20), the record of task 11.1 and the services map of task 11.2. Every name, default and sentence a user sees is a draft. Where a choice is the maintainers', the options are listed and the record's proposal is marked as one; its questions are the roadmap's questions 1056 to 1069.

## What this record is

Roadmap task 11.1, and the services map of task 11.2: the Windows 95 driver, `RDCU95.VXD` (record 0001, section 5.1), built as a Plug and Play VxD from the same body of code as the DOS and enhanced mode drivers (D8, D19); how the configuration manager loads it for the controllers whose installed driver is its own, and how it makes a devnode for each device it serves; how it takes the controllers at Windows' start, from the BIOS or from the DOS driver of the MS-DOS mode as question 7 decides, and gives them back at a restart; what it shares with the enhanced mode driver of Phase 7 (record 0010, section 12); and the shape of tasks 11.3 to 11.12 and 11.14 to 11.17.

Tasks 11.8 and 11.9 develop the audio, MIDI, camera, Thunderbolt and USB4 paths named here. Tasks 11.10 and 11.11 join the DOS installer's records to Phase 11. Task 11.12 supplies the settings wording, and task 11.14 implements the run-time check.

## What it rests on

Decisions of `docs/roadmap.md`: D4 as amended (NVMe behind USB4 and Thunderbolt tunnels), D8 (one body, thin front ends), D9 and D35 (the processor and the clocks), D13 (the MS-DOS mode served, the controllers handed over before Windows starts), D19 (Windows 95 as a VxD in WINUSB's style), D20 (Windows 98 and later are rdc-usb-windows's), D21 (never installed together with rdc-usb-windows's Windows 95 drivers), D27 and D40 (32-bit cores), D28 (the core host contract), D34 (long waits returned and resumed), D36 (nothing in the registry beyond what Plug and Play itself needs), D43 (new assembly), D49 (DOS switch names after WINUSB's), D60 (the newer release as the parity bar), D64 (no Thunderbolt or USB4 networking between computers); questions 1 (the INI sections named with `RdcUsb`, the keys the full setting names, the switches WINUSB's, the programming interface new with WINUSB's beside it), 5 (each installer refuses when the other is installed, and a driver that finds the other at start takes no controller and logs why), 6 (Windows' mouse driver replaced, as WINUSB replaces it, a PS/2 mouse kept working through it), 7 (the DOS driver hands the controllers back before Windows starts, and the VxD starts them afresh), 24 (the VxD device id `6D40h`), 146 (the VxD helpers shared with the Windows 95 host live in rdc-usb-core), 160 (keep both D21), 1084 (clear uninitialized data before use), and 1112 to 1119 (the parity and NVMe decisions). The author's grant for the WINUSB 1.4-pre copy is recorded in record 0013, section 7, with rdc-usb-windows's roadmap question 643.

Records of this repository: 0001 (sections 2.4, 2.5 and 5: WINUSB's hosts and the names `RDCU95.VXD`, `RDCUPORT.PDR`, `RDCUCAM.EXE` and the INI sections); 0002 (the DOS driver, its stop, its hand-over, its switches); 0008 (which controllers are this driver's, and WINUSB beside it); 0010 (the enhanced mode driver, section 12: what is shared); 0013 (the WINUSB 1.4-pre study, section 2.3 for the VxD comparison, observations O30 and O31 for Windows 95, and section 2B for the Windows 95 INF files); 0016 (USB serial ports, section 6 and task 14.7); 0017 (the loader, section 10.5); 0019 (stop at a restart); 0034 (Thunderbolt and USB4); 0035 and 0036 (sound and cameras, whose Windows 95 parts are tasks 11.8 and 11.9); 0037 (the xHCI core on the host contract); 0040 (the class adapter and glues).

**What was read.**

- This repository at `f1d84f76` (the original `dev` base): `AGENTS.md`; `docs/roadmap.md` (Phase 11 and its feature table, "The feature table for Windows 95", decisions D19, D21, D36, questions 1, 5, 6, 7); `docs/design/0010-enhanced-mode-driver.md` (393 lines, its section 11, which reads `platvxd.c` and `vxdent.asm` with line ranges, and section 12); `docs/design/0013-winusb-1.4-study.md` (its sections 2.3 and 2B); `candidate/winusb/README.md`; `candidate/winusb-1.4-pre/README.md`; `candidate/winusb/ARRIVAL.tsv` (the rows of the VxD and port driver files); `src/win95/README.md`, `src/vxd/README.md`, `src/pdr/README.md` (each says no code is there yet).
- This repository at `0d4e72d4` (`dev`): the current Phase 11 and feature table, the decisions and tasks in `fragments/dosissues/docs/roadmap.md`, `fragments/dosparity/docs/roadmap.md` and `fragments/dosparity2/docs/roadmap.md`, record 0010 as amended for issue 13, record 0040, and the DOS host's contract build (`src/dos/core.commit`, `src/dos/README.md`).
- WINUSB 1.2, commit `931b07f`, as arrived in `candidate/winusb`, the Windows 95 files read at their heads: `vxd/pnp.c` (the head comment: the VxD is the DevLoader of its PCI controllers, handed over by CONFIGMG with CONFIG_START/STOP, the enumerator of their child devnodes and the driver of those children; 18715 bytes), `vxd/pnpusb.c` (the WINUSB part: the controllers and one child devnode per USB device; it includes `../inc/wdmbr.h`, which did not arrive, D20), `vxd/pnpblk.c` (the disk services of the VxD for its I/O Supervisor port driver, called through the VxD's service table in `vxdent.asm`), `vxd/dsvxd.c` (the DirectSound HAL of `WINUSB.VXD`, Windows 95/98/ME with DirectX 3 or later), `vxd/pnpint.h` (3773 bytes), `pdr/pdrent.asm` (the port driver's DDB, control dispatch, IOS calls and the services of `WINUSB.VXD`; its DDB stamped `0400h`, device id 0, name `WINUSBPD`), `pdr/winpdr.c` (one DDB per devnode the VxD created for a disk, one DCB per disk; CD/DVD drives get a SCSI bus DCB), `vxd/vxd.h` and `vxd/vxdent.asm` by record 0010's section 11. `platvxd.c` (1966 lines) and `vxdent.asm` (1376 lines) are read there line by line for their Windows 3.x parts; their Windows 95 and Plug and Play parts (`bios_scan`, `i13_*`, `vxd_int13`, `wdm_setup`, `vxd_standalone_cb`, the Plug and Play and CONFIGMG paths) are named by record 0010, section 11, as "Phase 11's, or not carried (D20)".
- WINUSB 1.4-pre, the snapshot design record 0013 names: `src/vxd/platvxd.c` and `src/vxd/vxdent.asm` (their differences from 1.2, read by record 0013), `src/vxd/pnp.c` and `src/pdr/winpdr.c` (their differences), `src/inf/WINUSBV.INF` (Phase 11, task 11.9), the INF files whose Windows 95 rows the feature table names. None of these files is in `candidate/winusb-1.4-pre`; the record 0013 hashes name them.
- rdc-usb-windows at `cd70cea7e1ddd3d7edefba9b1ed1ffb15cda2151` by record 0010's reading: `src/vxd` (its Windows 95 VxD host, `rdcuent.asm`, `rdcuos.c`, `rdcustk.c`, `rdcuswt.asm`, `rdcuvxd.c`, `rdcuhost.h`, 1939 lines) by name and size only.

Not read: the bodies of WINUSB's `pnp.c`, `pnpusb.c`, `pnpblk.c`, `dsvxd.c` and `winpdr.c` line by line (their heads only); the Windows 95 DDK's `VMM.INC`, `VWIN32.INC` and `VCOMM.INC` service tables (record 0010 read the 3.1 kit's); a guest running Windows 95 (nothing was run, nothing was built); a real machine.

Record 0001, section 11, compares the Windows 95 VxD, port driver and related Windows sources in the candidates against this design and the core contract. It records the candidate files, line ranges and pins for the proposed adaptations.

## 1. What carries over from record 0010, and what Windows 95 adds

Record 0010, section 12, proposes the split between the enhanced mode driver and the Windows 95 driver, following rdc-usb-windows's question 87 ("Common code + thin hosts"): shared, the executor (the work stack and its switch, the worker's states, the event's budget, the waits and events), the allocator, the lock and port I/O and mechanism #1, the log, the key table; each system's own, the lifecycle (DDB, control messages, states, the hand-over), the system services, the settings, the input. `src/vxd` holds the shared part, `src/win386` the enhanced mode driver's, and `src/win95` the Windows 95 driver's. Question 146 chose shared VxD helpers. Record 0010, section 6, maps their Windows host mechanics onto the contract; section 5 here maps the Windows 95 differences.

Windows 95 adds, on top of that shared part:

- **Plug and Play** (D19): the configuration manager loads the VxD as the DevLoader of each PCI controller whose installed driver is its own, and the VxD makes a devnode for each USB device it serves, as WINUSB's `pnp.c` and `pnpusb.c` do. There is no startup structure from the DOS driver for the loading; the hand-over of the hardware is the DOS driver's stop at Windows' start (question 7).
- **The I/O supervisor port driver** (task 11.6): a thin front end, `RDCUPORT.PDR`, in place of the enhanced mode driver's forwarding through the DOS driver's resident hooks.
- **The settings from INI files** (task 11.12), independent of the DOS driver's switch table (section 12).
- **The run-time check and the installer's refusal** (tasks 11.11 and 11.14; question 5).

## 2. One body built as a Plug and Play VxD

### 2.1 What is built

The controller sources used by `RDCUCORE.BIN` are rdc-usb-core's `src/include`, `src/common`, `src/uhci`, `src/ohci`, `src/ehci` and `src/xhci` at the commit in `src/dos/core.commit` (record 0002, section 4.47.5, and record 0037). This repository supplies `src/common` and the adapter, class binding, host twin and storage and HID glues in `src/adapt` (record 0040). The device-kind cores come from rdc-usb-function-drivers at the pin in `src/dos/class.commit`, with audio and video following their Phase 11 tasks and core dependencies. The VxD host uses `src/vxd` for shared code and `src/win95` for Windows 95 code. The thin port driver in `src/pdr` is linked separately. The hosts build from the same core pins, in separate images (record 0001, section 2.3, gives WINUSB's corresponding links).

**The toolchain** (question 2, "Open Watcom 2 + NASM"): `wcc386` with the DOS image's options and WINUSB's `-nt=_LTEXT -nc=CODE` for the VxD's code segment; NASM for the entry; linked `format windows vxd` (dynamic, for the Plug and Play VxD) and fixed as WINUSB fixes `WINUSB.VXD` (`candidate/winusb/build.sh` 80-109 and `candidate/winusb/buildtools/fixvxd.py`; record 0001, section 2.3). WINUSB also links its port driver as a dynamic VxD and gives the output a `.PDR` extension (the same build script, 116-137). The C runtime rule (question 15, record 0005, section 3) and the import check (record 0005, section 5: a list of the VxD services the image calls) apply as for the DOS image; the port driver takes its own import list.

### 2.2 The DDB, the names and the id

- **The file** `RDCU95.VXD` (record 0001, section 5.1); module and DDB name `RDCU95  ` (record 0001, section 5.2). The port driver is `RDCUPORT.PDR` (record 0001, section 5.1), DDB name to be chosen beside it.
- **The device id** `6D40h` (question 24), the same id as the enhanced mode driver's, defined in one place; a program can use the INT 2Fh `1684h` API by id, and the port driver can find the DDB with `Get_DDB` (WINUSB's `pdrent.asm`). The load rejects a duplicate id, and the port driver verifies the DDB name and interface signature (question 24). WINUSB's id is `3D34h` (five files carry it as a literal, record 0001, question 8).
- **The SDK version** `0400h` (VMM 4.0), as WINUSB's Windows 95 DDB; rdc-usb-windows's `0400h` DDB was refused by Windows 3.1's VMM (record 0010, section 1).
- **The init order** `Undefined_Init_Order` (`80000000h`), after the services it calls.
- **Dynamic loading** comes from the dynamic VxD link (section 2.1). WINUSB 1.2 sets the DDB flags field to zero in both entries. The enhanced mode driver is static (record 0010, section 2.2). WINUSB's port driver DDB has SDK `0400h`, device id 0 and undefined init order. The port driver sets the DRP reference at run time (`pdrent.asm`).

### 2.3 New assembly (D43)

`src/win95`: the DDB, the control dispatch, the V86 and protected-mode entries, and the wrappers of each VxD service it calls, from WINUSB's `vxdent.asm` by the arrival method, where it has the wrapper, written new where it has not. `src/pdr`: the port driver's DDB, control dispatch and IOS calls, from WINUSB's `pdrent.asm`. The Windows 95 wrappers (VMM 4.0's, `VWIN32`'s, the configuration manager's) are WINUSB's, in the part of `vxdent.asm` record 0010 leaves to Phase 11; the 3.x wrappers stay with the enhanced mode host as record 0010, sections 2.3 and 12, specify. This section is the record D43 asks for.

## 3. The states and the Plug and Play messages

From WINUSB's `pnp.c` and `platvxd.c` as read at their heads and by record 0010, section 11, with the run-time check (section 13) and the DOS driver's hand-back (section 4) in place of WINUSB's own start:

| State | Entered at | What holds |
|---|---|---|
| **Off** | Load | Nothing taken |
| **Not started** | `Device_Init` or the first `CONFIG_START` of a controller: the run-time check found rdc-usb-windows's drivers installed (section 13), or no controller is this driver's | Nothing taken, no controller touched, the reason logged |
| **Prepared** | The first `CONFIG_START` accepted | The controller's existing devnode and assigned resources recorded; the pool taken; each controller's window mapped and checked; no register written |
| **Ready** | VxD initialization complete for its load path | The readiness gate set (no key, no pointer event, no port driver request served before it) |
| **Running** | The controller's contract start succeeds | Deferred runs, worker passes, the port driver's requests |
| **Stopping**, then **Stopped** or **Stop failed** | Per-controller `CONFIG_STOP`, dynamic unload or system exit | Section 6.4 |

The control dispatcher tests the message before reading uninitialized data. `Sys_Critical_Init` or `Sys_Dynamic_Device_Init` clears that data before any use. State required before the clear, including any guard against clearing again on a repeated dynamic init, lives in initialized data outside the cleared range (WINUSB 1.2's `dyn_state`, `platvxd.c` 1223 and 1912-1919). This is the rule of question 1084 and task 11.15, shared with record 0010, section 3. Confirm initialization, readiness and unload on the dynamic CONFIGMG path, including loading after system initialization (W2 and W4).

The configuration manager sends `CONFIG_START` and `CONFIG_STOP` for each controller whose installed driver is this VxD (it is the controller's DevLoader). The VxD is loaded once, as WINUSB's is, and its first accepted `CONFIG_START` prepares the body; each accepted start uses the controller devnode CONFIGMG supplied and starts that controller once ready. A child devnode (a USB device) is made as the core finds the device, under the controller's devnode, with the compatible ids and class that place it in Device Manager (task 11.10).

## 4. The hand-over from the DOS driver (question 7)

The maintainers chose for Windows 95 (question 7, "Hand back, fresh start") and for the DOS driver's own start after Windows (question 36, "Fresh start"): at INT 2Fh `1605h`, before Windows starts, the DOS driver flushes every disk's cache, stops its controllers and hands them back to the BIOS (record 0002, sections 4.16, 4.28 and 4.35), then returns; the VxD, loaded later by the configuration manager, starts each controller afresh through the core's start and finds the devices again. There is no live hand-over and no shared state: the VxD is a separate link of the same body (section 2.1), and the DOS image is not entered while Windows runs.

**Windows 95 started from a USB disk the DOS driver serves** (feature table, the row "Windows 95 started from a USB disk with the DOS driver in `CONFIG.SYS`"): where Phase 15's loader is used, it hands the disk to `RDCUDOS.SYS` (record 0017, section 10.5). The DOS driver serves it before the stop at `1605h`, and the VxD must rediscover it at its fresh start. WINUSB's `usb_boot_find_dos9x` and `core_pnp_start_boot` are the references (record 0013, O30). Task 11.6 must account for boot reads between the DOS stop and the VxD's start. The start floppy or partition is a separate feature-table row and reading (W6). A Windows that ends without `1606h` (a restart from Windows) leaves the controllers as the VxD's stop left them, as record 0002, section 4.16, writes for Windows 95.

## 5. The services the cores ask for, on Windows 95 (task 11.2)

The service map is for rdc-usb-core's `src/include/rdcuhost.h` at the pin in `src/dos/core.commit` (the four services record 0042 added included). The DOS host supplies it through `src/dos/rdcusvc.c` and manages the controllers through `src/dos/rdcuhcc.c` (record 0002, sections 4.47 to 4.47.5). Record 0010, section 6, supplies the VxD mechanics. Use the pinned header for context and ordering requirements. Initialize the full `RDCU_START`, including its `Firmware` field, which the DOS host leaves zero (record 0040, section 3).

| Service | The DOS host today | Windows 95 |
|---|---|---|
| `RdcuSvcMemAlloc` and `RdcuSvcDmaAlloc` | The pool in the XMS block | A pool from `_PageAllocate` during initialization, following record 0010, section 6.3, sized also for audio and camera frames. Supply physical addresses for DMA below 4 GB and honor the requested alignment and boundary |
| `RdcuSvcClockMs` and `RdcuSvcClockFine` | Time stamp counter calibrated against the PIT, or the PIT clock (D35) | `VTD_Get_Real_Time` (`FineRate` 1,193, `ClockResolutionMs` 1), as for Windows 3.1x (record 0010, section 6.2) |
| Waits, events, `RdcuSvcDeferAt` and `RdcuSvcWakeWork` | The worker on its parked stack, called again from the timer | The worker on its parked stack, resumed by a global event from `Set_Global_Time_Out`, as WINUSB's `vxd_timer` (record 0010, section 5) |
| Contract locks, atomics and `RdcuSvcIrqSync` | Serialized DOS host entries and contract lock tracking | Save and restore `EFLAGS` for interrupt exclusion and follow the contract's lock ordering and IRQ synchronization. Shared-line delivery is covered below |
| `RdcuSvcPciRead` and `RdcuSvcPciWrite` | Mechanism #1 by ports | Use CONFIGMG to obtain each devnode's assigned resources (task 11.2). For direct PCI configuration cycles, serialize mechanism #1 and save and restore the address register with interrupts off |
| `RdcuSvcPhysMap` and `RdcuSvcPhysUnmap` | Uncached pages in the core window, the unmap releasing nothing; the controller's register window itself given in `RDCU_START.Windows` (`src/dos/rdcuhcc.c`) | Map each assigned register window with `_MapPhysToLinear` during controller preparation and give it in `RDCU_START.Windows` (record 0010, section 6.4); the optional `RdcuSvcPhysMap` covers only ranges outside those windows and answers `RDCU_E_NOT_SUPPLIED` in the first images, `RdcuSvcPhysUnmap` having nothing to release (record 0010, section 6) |
| `RdcuSvcIoIn8` through `RdcuSvcIoOut32` | Port instructions | Port instructions at ring 0 |
| `RdcuSvcLogLine` | A bounded ring, with output to port `E9h`, COM1 and the screen according to settings | Port `E9h`, and COM1 with `/COM1` (record 0010, section 6.7) |
| `RdcuSvcConfigGet` and `RdcuSvcConfigPut` | No run-time store: get answers `RDCU_STORE_ABSENT`, a persistent put `RDCU_STORE_NOT_KEPT` and a boot put `RDCU_STORE_FAILED`; the switch table reaches the cores through `RDCU_START.Settings` (`src/dos/rdcuhcc.c`) | The INI settings (section 12) fill `RDCU_START.Settings`; no run-time store, with the same three answers (record 0010, section 6) |

The core's device upcalls (`RdcuSvcDevPresent`, `RdcuSvcDevAbsent` and the related services) feed the class binding through the adapter in `src/adapt` as in record 0002, section 4.47.3, and record 0040. The class outputs go to the Windows host: keyboard and mouse events (section 8), media changes (section 9), and the audio and camera paths (section 11). The DOS endpoints are in `src/dos/rdcuhid.c` and `src/dos/rdcustor.c`.

Polling is the first delivery mode (record 0010, section 6.6). For task 11.16, a level-triggered line shared with a PCI network card goes through VPICD. Use the contract's `RdcuCtlInterrupt` result to claim only this controller's interrupt and leave an unclaimed interrupt to the other handler. Defer work to the worker. On stop, end this controller's interrupt delivery and synchronize its handler without leaving the shared IRQ masked for the other driver. The precise VPICD sequence needs the Windows 95 reading (record 0010, section 15, item 7, leaves that sequence open for Windows 3.x). W11 covers WINUSB's issue 12 scenario (`docs/testing/winusb-issues.md`, "Issues 10 to 15").

## 6. The controllers (task 11.3)

### 6.1 Discovery

The VxD uses the controller devnode and assigned resources handed to it by CONFIGMG, then creates USB device devnodes below it, as WINUSB's `pnp.c` and `pnpusb.c` describe. The controllers are the UHCI, OHCI, EHCI and xHCI cores at the pin in `src/dos/core.commit`. The core takes over from the BIOS through the contract's start entry (record 0002, section 4.47, record 0037 and task 1.3); the hand-back at a restart is the same stop joined to the hand-back (record 0002, section 4.35, and record 0019, built for the DOS driver), made on Windows 95 where the VxD sees the stop.

### 6.2 Which controllers are this driver's

The configuration manager already names them: the VxD is the DevLoader of a controller only where its INF claims the controller (task 11.10), so a controller whose installed driver is rdc-usb-windows's is never handed to this VxD. The OSR 2.1 USB supplement's drivers keep the controllers they serve (section 7). This is also the baseline for a controller Windows 95 never enumerated. Task 11.17 reads the case of a PCI Express or ExpressCard controller plugged in after Windows starts, including WINUSB's newer behaviour of placing device devnodes under another controller (`docs/testing/winusb-feature-parity.md`, section 6). The reading must precede any change to the installed-controller rule of task 11.4.

### 6.3 Hubs and hot plug

The cores' discovery finds devices on root ports and behind hubs, and a device plugged or unplugged while Windows runs makes or removes its devnode, as the core reports it (task 1.7's cores).

### 6.4 The stop and the give-back

On `CONFIG_STOP`, close admission for that controller and bring its work to rest. On the last stop, or at system exit, bring the body to rest. Carry the shutdown protocol of record 0010, section 4.5, through the contract order used by the DOS host (record 0002, section 4.47, "The controllers"): cancel waits, run work to idle, stop, close and release. End interrupt delivery as described in section 5. Keep the state and DMA memory of a controller whose halt cannot be proved, mark it Stop failed and clear bus mastering as the last resort. Use `RdcuCtlBiosReturn` for eligible controllers at a restart, following the DOS host's hand-back order and exclusions (record 0002, sections 4.35 and 4.47; record 0019). This is the restart's counterpart of the hand-back that record 0010, section 4.5, and question 103 describe.

## 7. Beside the OSR 2.1 USB supplement (task 11.4)

The feature table: "Only the controllers whose installed driver is its own taken; the rest left to Windows' drivers". On a Windows 95 with the OSR 2.1 USB supplement, the supplement's controller drivers include `OPENHCI.SYS` and `UHCD.SYS` (`docs/testing/winusb-1.2-baseline-win95.md`, "What Device Manager shows for the controller before WINUSB (controls, N)"); this VxD's INF is installed only on the controllers the user moves to it, and the supplement's drivers keep the rest. Nothing of the supplement is uninstalled or patched: a controller the supplement serves is never handed to this VxD, and a controller this VxD serves is not handed to the supplement's (section 6.2). The installer (task 11.10) documents moving a controller back.

## 8. Keyboard and mouse (task 11.5)

The feature table: "Keyboards, mice, absolute pointers and USB touchpads: the HID rows of the table above, on Windows 95", and "The replacement of Windows' PS/2 mouse driver" (question 6). WINUSB's way on Windows 95:

- **The keyboard** goes through Windows' own keyboard path: the HID core's key events become the set-1 bytes of `src/common/rdcukey.c` and are given to VKD by `VKD_Force_Keys`, as the enhanced mode driver does (record 0010, section 7), the lights from the focus VM's shift byte.
- **The mouse** reaches Windows as question 6 decides (maintainers: "Replace, as WINUSB"): the installer writes the replacement mouse driver, which WINUSB's `WINMOU.INF` names, as the configured replacement for Windows' PS/2 mouse driver, a PS/2 mouse kept working through it (the narrow exception to D4). The USB mouse's motion, wheel, buttons 4 and 5 and a tablet's absolute position are delivered to it by a System VM event with nested execution, as WINUSB's `mouse_event` and `vxd_vmevent` do (record 0010, section 8.2); WINUSB's `input_kind` in `pnpusb.c` and the PS/2 parts of `WINMOU.INF` are the question-6 exception, the rest of the PS/2 paths left out (D4). Absolute pointers and USB touchpads reach it the same way, through the HID core.
- **The DOS sessions** (task 11.7): a USB keyboard types and a USB mouse moves in a DOS box through the same VKD and VMD paths, and the drives are served there (section 9); what task 11.7 adds to task 11.5 and 11.6 is the readings, not a separate path.

## 9. Storage: the I/O supervisor port driver (task 11.6)

WINUSB's `pdr/pdrent.asm` and `pdr/winpdr.c` are the shape, a thin front end (D8): one DDB per devnode the VxD made for a disk, one DCB per disk; reads and writes go to the VxD's service table (the disk services of `pnpblk.c`, called through `vxdent.asm`'s services). WINUSB's port driver completes the request after the synchronous service returns. CD and DVD drives get a SCSI bus DCB whose SRBs the CD core executes. This VxD's port driver is `RDCUPORT.PDR`, the same shape with this repository's names, and it serves disks, sticks, UAS drives and CD and DVD drives through the storage cores, hot plugged, with safe removal, and Windows 95 started from a USB disk (section 4). Under D4 as amended and questions 1115 to 1119, the DOS driver will serve NVMe behind a USB4 or Thunderbolt tunnel through its block layer, with Windows 1 to 3 using those DOS letters. The NVMe command core from rdc-nvmewin lives in this repository. On Windows 95, question 1118 leaves NVMe to rdc-nvmewin's miniport once Windows 95 enumerates the function. That answer assigns no tunnel setup to rdc-nvmewin and no NVMe disk service to this VxD.

The block layer is this repository's `src/common` (the DOS image's same code), the storage core bouncing the data through its DMA pages as the DOS host does (record 0002, section 2). A disk the BIOS numbered is served through the VxD's INT 13h path, WINUSB's `bios_scan` and `vxd_int13` (`platvxd.c`, record 0010, section 11), as the DOS driver serves it (record 0002, section 4.5).

## 10. The DOS sessions of Windows 95 (task 11.7)

The keyboard, the mouse and the drives served in a DOS session of Windows 95: the keyboard and mouse through the paths of section 8 (VKD and VMD), the drives through the port driver and, for a BIOS disk, the VxD's INT 13h path. The DOS driver stops serving controllers at `1605h` (section 4). Proposed for the first VxD images (question 1068): defer a Windows-side route for the DOS tools' `RDCU` requests. This leaves the status-only scope of task 4.1 and question 785 in place. The full DOS tool in a Windows 95 DOS session remains a feature-table requirement, with its VxD route to be designed (section 17).

## 11. Audio and MIDI, cameras, Thunderbolt and USB4 (tasks 11.8 and 11.9)

**Audio and MIDI** (task 11.8): the sound driver of Phase 8, a thin front end (D8), on the isochronous transfers of Phase 8, with the mixer settings kept across a restart (R, "1.2"; the feature table), and the DirectSound HAL (`dsvxd.c`) where DirectX is installed (the feature table, settled: needs DirectX installed). **Cameras** (task 11.9): a camera gets a devnode in "Imaging devices" and is used through the camera program, no Video for Windows interface (the feature table, settled); `WINUSBV.INF`'s maker list is Phase 11's (record 0013, section 2B). **Thunderbolt and USB4** (task 11.9): use the host interfaces, connection managers and tunnels of Phase 10 once the host interface's devnode is given to the VxD (record 0034). Apply the feature-table behaviour to USB devices behind the tunnel within the controller ownership rule in section 6.2. D64 excludes networking between computers and the core's networking pieces from the build. NVMe follows question 1118 (section 9).

Tasks 11.8 and 11.9 use the work of Phases 8 to 10. Task 14.7 calls for presenting USB serial ports to VCOMM (record 0016, section 6), using the Windows 95 host for that attachment and the serial core for device logic. Its VCOMM registration and the treatment of DOS serial rings across the fresh start still need a design consistent with question 7. Task 13.3 and question 1112 apply to the names shown for Bluetooth controllers in Windows 95. The client interface, ThinkPad radio switch-on and touch hook are outside that answer. Question 1113 keeps two reserved DOS letters, and question 1114 leaves out the Windows 3.0 standard-mode memory fix.

## 12. The settings (task 11.12)

Nothing in the registry beyond what Plug and Play itself needs (D36). The settings are read from INI files, the sections named with `RdcUsb` and the keys the full setting names, as question 1 decided (options (a) and (c)). The options string comes from `SYSTEM.INI` (record 0001, section 5.3). Switch names follow question 1 where a setting uses the same switch names as DOS (D49). The installation writes them and `docs/using/` documents them, as the settings check (record 0005, section 12) holds every setting to both. Where a setting means the same as a DOS driver switch, the one INI key holds it; the VxD reads its own settings after the DOS stop.

## 13. The run-time check against rdc-usb-windows's Windows 95 drivers (task 11.14)

Question 5, option (c) with (a): a driver that finds the other's installed at Windows' start takes no controller and logs why; the installers' refusal is task 11.11. Proposed (question 1066): before accepting its first `CONFIG_START`, the VxD asks CONFIGMG whether rdc-usb-windows's Windows 95 host or WDM stack is installed for any USB controller. If present, the VxD stays Not started and logs why. The exact devnode identification still needs the reading. Question 1066 also offers using a file placed by the other installer. D36 limits any registry access to the information Plug and Play itself needs.

## 14. The install (task 11.10)

As WINUSB's documents describe it, with this repository's names (record 0001, section 5; D11): the controller installed by removing its entry and letting Device Manager find it again; one INF file and device class per device kind, with their icons; the provider `Retro Driver Consortium` and the suffix ` (RDC)` in every name Device Manager shows (task 11.10's words; rdc-usb-windows `AGENTS.md`); the uninstall. The INF files start from WINUSB's (`WINKBD.INF`, `WINMOU.INF`, `WINUSB.INF`, `WINUSBA.INF`, `WINUSBD.INF`, `WINUSBH.INF`, `WINUSBS.INF`, `WINUSBV.INF`), to be adapted by the arrival method with PS/2 support limited to the mouse exception of question 6 and the WDM bridge left out (record 0001, section 2.2; D4, D20), renamed to this repository's names, the provider and suffix applied. The installer's steps join the DOS installer's records (tasks 11.10 and 11.11). Question 1065 proposes detecting the other installation by its installed files. Question 5 already requires refusing installation if that stack is present.

## 15. What changes, what stays

**Changes, once agreed and built:** the DOS driver's hand-over at `1605h` already built (record 0002, section 4.16) stays as it is; a new image, `RDCU95.VXD`, from `src/vxd`, `src/win95` and the cores; the port driver `RDCUPORT.PDR` from `src/pdr`; the replacement mouse driver; the INI settings and their keys; the INF files; the import lists of the VxD and the port driver; the user documents.

**Stays:** the DOS driver and the enhanced mode driver as they are; the shared core pins; the DOS image never entered while Windows runs; WINUSB's names only where the rules keep them (record 0001, section 5; D11).

## 16. How it will be tested

Every reading is an emulator reading and is called that; a single reading is called single. QEMU, a Windows 95 guest (OSR 2.1 and a release without the supplement), port `E9h` on `isa-debugcon`; controllers `piix3-usb-uhci` or `piix4-usb-uhci`, `pci-ohci`, `usb-ehci` and `qemu-xhci`; devices `usb-kbd`, `usb-mouse`, `usb-tablet`, `usb-storage`, `usb-hub`; a host test of each pure part in `tests/`, as the DOS host's parts have theirs.

| Reading | What is read |
|---|---|
| W1. Build | The image and the port driver from the same core pins as DOS and the adapter and glues in `src/adapt`; each import list; the text, arrival and settings checks |
| W2. Devnodes only | A VxD that reaches Prepared and writes no register: each CONFIGMG controller devnode, the pool, each window; readiness when dynamically loaded after system initialization; no controller touched before Ready |
| W3. Not started | rdc-usb-windows's drivers found (a test build that plants them): Not started, logged, nothing touched |
| W4. Start and exit | The cores polling on each controller type; a keyboard and a stick, behind a hub; a clean stop, a stop during a start; the devices again after |
| W5. Keyboard and mouse | A USB keyboard in Notepad, the mouse with the wheel and buttons, a tablet; the replacement mouse driver with a PS/2 mouse |
| W6. Disks | A stick's files read, written and compared; a CD or DVD drive; a stick hot plugged; safe removal; a USB disk the BIOS numbered; Windows 95 started from a USB disk, including through the Phase 15 start floppy or partition |
| W7. DOS sessions | A DOS box types and reads the drive letters |
| W8. Audio and MIDI, cameras, Thunderbolt | The rows of tasks 11.8 and 11.9, as the feature table names them |
| W9. The install | The INF files, Device Manager's names, the provider and suffix, the uninstall |
| W10. The hand-over | From `1605h` the controllers handed back and the VxD's fresh start; a restart |
| W11. Shared PCI interrupt | Task 11.16: plug and unplug USB devices while QEMU's `rtl8139` moves data on the same level-triggered PCI interrupt, including when the USB controller is stopped. Read on a machine with the same sharing where available |
| W12. Second Windows start | Task 11.15: with `BootGUI=0`, run `WIN` again without restarting the machine. A test build fills uninitialized data with a pattern at exit and records whether the second start sees it before clearing. The test probe checks the bytes without using them as driver state |
| W13. Controller absent from CONFIGMG | Task 11.17: read what Windows 95 enumerates when a PCI Express or ExpressCard USB controller is plugged in after start, and where devices and storage letters appear. Record this before deciding whether to serve that controller |

## 17. Open points

- The VxD helpers of record 0010, section 12, question 146, option (a): rdc-usb-windows's Windows 95 VxD host moved into rdc-usb-core, until which the shared part builds rdc-usb-windows's files from a pinned checkout, as the cores are built. The move is rdc-usb-core's and rdc-usb-windows's to agree.
- The DOS driver's `RDCU` programming interface in a DOS box of Windows 95 (section 10): the feature table names the DOS tool in a DOS session; its route is to be designed with the reading.
- The exact registry or devnode route of the run-time check (section 13), the shared-line VPICD sequence (section 5), and whether to serve a controller Windows 95 never enumerated (task 11.17, section 6.2).
- Whether `dsvxd.c`'s DirectSound HAL is built for Windows 95 alone or beside the 3.x sound drivers.

## 18. Questions for the maintainers

The roadmap's open questions 1056 to 1069 hold the options and recommendations. They are open. Where an alternative would change an existing decision, that decision stands until the maintainers explicitly revisit it.

| Question | Subject | Section |
|---|---|---|
| 1056 | Sources for the Windows 95 host | 1, 2 |
| 1057 | Child devnodes | 3 |
| 1058 | Port driver file and DDB names | 2.2 |
| 1059 | DOS-to-Windows takeover | 4 |
| 1060 | Storage path | 9 |
| 1061 | Mouse driver | 8 |
| 1062 | INI sections and keys | 12 |
| 1063 | Sound driver and DirectSound HAL scope | 11 |
| 1064 | Cameras and USB4 or Thunderbolt tunnels | 11 |
| 1065 | Installer's detection of the other stack | 14 |
| 1066 | Run-time detection of the other stack | 13 |
| 1067 | Order of work | 19 |
| 1068 | DOS tools in a Windows 95 DOS session | 10 |
| 1069 | Systems for the DirectSound HAL | 11, 17 |

## 19. The order of work

1. This record; the maintainers' answers.
2. The VxD that reaches Prepared and touches no controller (W1, W2, W3).
3. The cores started, polling, with the stop of section 6.4 (W4 and W12); the later shared interrupt reading of task 11.16 (W11).
4. The port driver and the storage path (W6).
5. The keyboard and the replacement mouse driver (W5).
6. The DOS sessions (W7).
7. The settings, the INI files and the documents (task 11.12).
8. The install (task 11.10) and the installer's refusal (task 11.11).
9. Audio and MIDI, cameras, Thunderbolt and USB4 (tasks 11.8 and 11.9), as the earlier phases' cores land. Read the controller case in task 11.17 before deciding its scope (W13).
10. The test records, the roadmap's state in words, provenance for each of WINUSB's lines that arrives, the READMEs and the user documents.

## How its counts were taken

- Lines of a file: `wc -l` on the file at the commit named in "What was read".
- WINUSB's Windows 95 files by size: `pnp.c` 18715 bytes, `pnpusb.c` 20446, `pnpblk.c` 10299, `dsvxd.c` 24564, `pnpint.h` 3773, `pdrent.asm` 4804, `winpdr.c` 27296, `platvxd.c` 70105 (1966 lines), `vxdent.asm` 32730 (1376 lines), `vxd.h` 6810, `vxdsvc.h` 19197, `vxdsvc.inc` 19272.
