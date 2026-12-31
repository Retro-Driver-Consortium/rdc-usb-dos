# 0010 - The 386 enhanced mode driver for Windows 3.x

**Status: Phase 7 begun.** Both Prepared images, the DOS offer and the host models are built. Section 19 records the built slices and startup evidence. Section 20 is the release-2 implementation draft. Live controller admission remains test-only and gated by sections 20 and 22. The maintainers decided to start this record ahead of Phase 6 finishing, design only and no code yet (roadmap question 141: "Start the record now (Recommended)"). It is the one design for Windows 3.0, 3.1, 3.11 and Windows for Workgroups 3.11 in 386 enhanced mode (roadmap question 140: "rdc-usb-dos only (Recommended)"), and it carries the decisions of rdc-usb-windows's design record 0010, superseded there (section 1). Every name, default and sentence a user sees is a draft. Where a choice is the maintainers', the options are listed and the record's proposal is marked as one; see roadmap questions 142 to 154, 1126 to 1128, 1182 to 1189, 1190 to 1196, 1199 and 1224 to 1232.

**Phase 7 build plan.** Section 19 specifies the split into a Windows 3.0 image and a Windows 3.1x image and the implementation branches at the current core pin. Read it with the earlier sections.

## What this record is

Roadmap task 7.1, and the services map of task 7.2: the enhanced mode driver, `RDCUENH.386` (record 0001, section 5.1), built as a VxD from the same body of code as the DOS driver (D8, D19); how it takes the controllers over from the DOS driver at Windows' start and gives them back at Windows' exit; its period; how it keeps to the controllers that are this driver's (task 1.11); each service the cores ask for, on the Virtual Machine Manager (VMM), VPICD and VTD of Windows 3.0 and 3.1; and the shape of tasks 7.3 to 7.5: the keyboard through VKD, the mouse to `RDCUMOUS.DRV`, the disks while Windows runs, and the two switches.

Sections 19 and 20 cover the Prepared builds, polling, qualified VPICD interrupt delivery and fallback, and the input and disk paths. Task 7.4 covers CD and DVD service. Tasks 4.2 and 6.5 cover installer steps, task 6.4 the USB Tree, and Phase 11 the Windows 95 driver (shared portions in section 12).

## What it rests on

Decisions of `docs/roadmap.md`: D8 (one body, thin front ends), D9 and D35 (the processor and the DOS driver's clock), D13 and question 7 (the hand-over for Windows 95, "Hand back, fresh start"), D19, D27 and D40 (32-bit cores), D28 and D46 (what each core starts from; the interim xHCI core), D34 and rdc-usb-core record 0007 (return and resume; the parked stack), D43 (new assembly), D49 (switch names after WINUSB's); questions 24 (the multiplex id found at run time; the VxD id `6D40h`), 36 ("Fresh start"), 92 ("Keep block + bus mastering off"), 103 (the BIOS hand-back waits for the core's), 104 ("Refuse Windows' start now"), 108 ("PS/2 via BIOS"), 109 ("Keep Windows' driver" until Phase 7), 128 (Windows 3.x with WINUSB's driver as well, open), 140 and 141.

Records of this repository: 0001 (sections 2.4, 2.5 and 5: WINUSB's hosts, the names `RDCUENH.386` and `RDCUMOUS.DRV`); 0002 (sections 2, 4.5, 4.13, 4.15, 4.16, 4.17, 6, 8 and 9: the DOS driver, its hand-over at INT 2Fh `1605h` and `1606h`, the services it supplies); 0003 (section 6: the mouse block and the INT 33h provider; the keyboard's set-1 bytes through the keyboard controller); 0004 (section 5.10: the RTC put back at Windows' start); 0006 (the mouse driver and its mailbox in real and standard mode); 0007 (the programming interface, its public block, question 113); 0008 (which controllers are this driver's, and WINUSB beside it).

**What was read.**

- This repository at `8b38cbcf57b2d4cbafd6bac7d0ed58911d1bc98e` (`dev`): the records above; `src/dos/rdcuos.c` (the DOS host's side of the interim seam), `src/dos/rdcuhid.c` (`OsKbdInput`, `OsMouseInput`), `src/dos/rdcustor.c` (`OsScsiMediaChange`), `src/dos/core.commit`, `src/win386/README.md`, `src/vxd/README.md`.
- rdc-usb-core at `18a307584e86feb108110165d55b63cde943c61d`, the original DOS pin (contract 0.3): `src/include/usbos.h` (153 lines; the interim seam, its 28 functions, which has since gone, record 0002, section 4.47.5), `src/include/rdcuhost.h` (the host contract, `RDCU_CONTRACT_MINOR` 3). Section 6 was read against `src/include/rdcuhost.h` at the commit named by `src/dos/core.commit` and the DOS host's `src/dos/rdcusvc.c` (record 0002, section 4.47). The rows for record 0042 were also read at the pin it names.
- rdc-usb-windows at `cd70cea7e1ddd3d7edefba9b1ed1ffb15cda2151`: `docs/design/0010-windows3-vxd-host.md` whole (443 lines, superseded by that repository's roadmap question 141, kept as history) and its roadmap questions 82 and 87 to 93 and 114 to 117 as that record quotes them; `src/vxd` (`rdcuent.asm`, `rdcuos.c`, `rdcustk.c`, `rdcuswt.asm`, `rdcuvxd.c`, `rdcuhost.h`, 1,939 lines: its Windows 95 VxD host), by name and size only.
- WINUSB 1.2, commit `931b07f`, as arrived in `candidate/winusb`: `vxd/platvxd.c` (1,966 lines), `vxd/vxdent.asm` (1,376), `dos/winstor.asm` (`int2f` `.winstart` and `.winexit` 978-1101, `sis` 366-371, the device request's `.vxd` 456-461, the BIOS disk call 2000-2015, `/WIN` at INIT 4070-4078 and the startup structure filled 4380-4383), `win/winmouse.asm` (`Enable` 196-236, `bios_ps2_enable` 286-334, `MouseCallback` 1069-1098), `build.sh` as record 0001, section 2.3, reads it.
- **The Windows 3.1 DDK** (`win31-ddk.iso`, the kit rdc-usb-windows's record 0010 names with its SHA-256), copies of these files taken off it and read, nothing run: `WIN31\DDK\386\INCLUDE\VMM.INC` (SHA-256 `37a636e5a3591cd7e29359a3606bf752236eea2eb930928d1fdafc6bc1c4d23b`), `VTD.INC` (`aa6f4ee931cdcd113c47d17ed3cf4f4ad218f0832d016a05d85baf477f6c1f4b`), `VKD.INC` (`11becff50b3fed4f080a795925788f670c2bde6f645926c8bf6198b61211b947`), `VMD.INC` (`dc2ff619f5ea897a140d008d47895cf97093763ba32e6132a05bd124b7aee45b`), `VPICD.INC` (`71dc75cc9511c57a8cf298ac1eda70d1fbfbe462b18f46ab7e3841184257e968`), `INT2FAPI.INC` (`a30607c10f1bc0934f2b4fbc207896eb86c15afaad4ea7790761861f0ebde3be`) and `WIN31\DDK\DOCUMENT\VDAG31.TXT` (`30832a50ec446a86d60f9f1918611c284cceac1f2512fe855affd9563ac5fb62`). The four hashes rdc-usb-windows's record 0010 gives for `VMM.INC`, `VTD.INC`, `VKD.INC` and `VDAG31.TXT` are the same.
- **The Windows 3.0 DDK** (the 5.25-inch floppy images, the Windows 3.0 DDK entry of rdc-usb-windows's `docs/references/README.md`, "Driver kits"): not read again here. Its facts are rdc-usb-windows's record 0010's reading (that record's "What it was written from" and sections 5.10, 10.2 and 12), cited as such: the 3.0 kit's VMM table is, name for name and number for number, the first 209 services of the 3.1 kit's (00h to 0D0h); VTD's services 0 to 6 and no `VTD_Get_Real_Time`; VPICD 0 to 11h; VKD 0 to 0Eh.

Not read: Windows' own behaviour in a guest for this record (no guest was run and nothing was built); a real machine.

## 1. What carries over from rdc-usb-windows's record 0010, and what the hand-over changes

Question 140 makes that record's decisions the starting points here, "to be reconciled with the hand-over". Each is listed with what becomes of it. "Carried" means taken as it stands, citing that record; the maintainers' answers quoted are rdc-usb-windows's roadmap questions, named so.

| Record 0010 (rdc-usb-windows) | Here |
|---|---|
| One image for Windows 3.0 and 3.1x, the differences chosen at run time from `Get_VMM_Version` (its roadmap question 93, "One image for 3.0 and 3.1x"; its section 3: Windows 3.0's VMM loads a VxD stamped `030Ah`, an emulator reading) | Superseded by two static images (sections 2.2 and 19.1) |
| Windows 3.0's clock: `Get_System_Time` alone, each wait rounded up to whole milliseconds plus one (its question 114, "The ms count alone"); USB not started where the count steps by more than a millisecond, logged (its question 115, "Don't start USB, log"); Windows 3.1x keeping `VTD_Get_Real_Time` (its question 116, "Keep VTD_Get_Real_Time"); the 3.0 DDK fetched and read (its question 117, carried out) | Carried whole: section 6.2 is its section 5.10 |
| The code shared with a Windows 95 VxD as common code under thin hosts (its question 87, "Common code + thin hosts") | Carried as a principle; the Windows 95 driver is now this repository's own (Phase 11), and question 140 allows the VxD helpers to live in rdc-usb-core (section 12; question 146) |
| A device id of its own (its question 88, proposed `6D41h`) | This repository's id is already decided: `6D40h` (question 24); `6D41h` is not used |
| The file `RDCUHCD.386` (its question 4, adopted for the work) | `RDCUENH.386`, decided by record 0001's question 11 ("Accept all as proposed") |
| A mouse driver of its own, `D3h` packets only a bounded test, chaining studied (its question 91, "Own .DRV, D3h only a test") | The mouse driver is `RDCUMOUS.DRV`, task 6.2's (section 8). Its open item "a VMD service that puts pointer motion into Windows" (its section 12, item 12) is settled by the 3.1 kit: `VMD.INC` has three services, `VMD_Get_Version`, `VMD_Set_Mouse_Type` and `VMD_Get_Mouse_Owner`, none of which gives motion |
| The exit: the controllers stopped safely first, each halt read back, bus mastering cleared as the last resort, the BIOS hand-back later (its question 92, "Safe stop first, hand-back later") | Carried (section 4.5), with the DOS driver's fresh start after it (record 0002, section 4.16) and question 103's answer for the hand-back |
| The startup gate: the VxD gated out where rdc-usb-dos's driver or WINUSB is found (its section 7, question 9, adopted for the work) | Turned round: this repository's DOS driver is the VxD's partner, not a driver to keep apart from (question 140). The VxD starts only on the DOS driver's hand-over (section 4.3); WINUSB's driver beside it is record 0008's case and question 128 |
| Storage through a real-mode companion of rdc-usb-dos's, bundled by rdc-usb-windows (its question 90) | No companion: the DOS driver itself holds the letters and the BIOS disk numbers and forwards each request to the VxD (section 9) |
| The interim xHCI core only, in its first images | Every core the DOS driver builds: UHCI, OHCI, EHCI and xHCI, at the commit `src/dos/core.commit` names (section 2.1) |
| The PCI BIOS asked once by nested execution at `Device_Init` (its section 5.6) | Not needed: the DOS driver found the PCI functions at its INIT and hands their list over (section 4.3) |
| Settings from `SYSTEM.INI` section `[RdcUsb386]` (its question 11, adopted for the work), kept apart from rdc-usb-dos's `[RdcUsb]` | The DOS driver's switches handed over, one set for both (section 10; question 151); no second section to keep apart from |
| The rest adopted for the work there: polling first and VPICD later, off by default (its question 6); mechanism #1 only (its question 14); the period and the budget (its section 5.3); the log on port `E9h` | Carried as adopted for the work, open to the maintainers as one set (question 154) |
| The pool as a ladder from 1 MB (its question 13) | Superseded by the separate VMM heap and locked XMS DMA ranges and the measured rungs (sections 6.3 and 19.3) |
| Its questions to rdc-usb-core: `WaitOp`'s unparkable waits (its question 17) and a stop without detaching (its question 18) | Questions about the interim core. The pinned xHCI core uses the contract's work and stop entries (sections 5 and 4.5) |
| Never installed together with rdc-usb-dos's driver (D22; its section 7) | No longer applies (question 140): rdc-usb-windows has no Windows 3.x driver. Its Windows 95 VxD, `RDCUHCD.VXD`, has a DDB stamped `0400h`, which Windows 3.1's VMM refuses (that record, section 3, an emulator reading) |

## 2. One body built as a VxD

### 2.1 What is built

The same sources as `RDCUCORE.BIN` (record 0002, section 4.3 onward): rdc-usb-core's `src/include`, `src/common`, `src/uhci`, `src/ohci`, `src/ehci` and `src/xhci` (record 0037, section 4) at the commit named by `src/dos/core.commit`; rdc-usb-class-drivers' HID and storage cores at `src/dos/class.commit`; this repository's `src/common` (the block layer, the key table, the speed table, the arithmetic helpers); and, in place of `src/dos`, a host of its own: `src/win386` for what is Windows 3.x's and `src/vxd` for what it shares with the Windows 95 driver (section 12). One commit of the cores is built into both images, so a fix reaches DOS and Windows together; the two images are separate links, as WINUSB's `WINUCORE.BIN` and `WINUSB.386` are links of the same 31 core objects (record 0001, section 2.3).

**The toolchain** (question 2, "Open Watcom 2 + NASM"): `wcc386` with the DOS image's options and WINUSB's `-nt=_LTEXT -nc=CODE` for the VxD's code segment; NASM for the entry; linked `format windows vxd` (static) and fixed by `fixvxd.py`, as WINUSB links `WINUSB.386` (`build.sh` 80-107; record 0001, section 2.3). The C runtime rule (question 15, record 0005) and the import check (record 0005: a list of the VxD services the image calls, each row with its number and whether Windows 3.0 has it) apply as for the DOS image.

### 2.2 The DDB, the name and the id

- **The file** `RDCUENH.386` beside `RDCUDOS.SYS` (record 0001, section 5.1); module and DDB name `RDCUENH ` (record 0001, section 5.2).
- **The device id** `6D40h` (question 24: a self-chosen, unregistered id, defined in one place; the duplicate check at load). With it `RDCUMOUS.DRV` and the tools find the VxD's entries by INT 2Fh `1684h` with `BX` `6D40h`, the Windows 3.x way (finding a VxD by name is a Windows 95 addition: rdc-usb-windows's record 0010, section 12, item 2).
- **The SDK version** `030Ah`, as WINUSB's Windows 3.x DDB (`vxdent.asm` 42-46): Windows 3.1 loads it and refuses `0400h`, and Windows 3.0 loads it (rdc-usb-windows's record 0010, section 3, emulator readings).
- **The init order** `Undefined_Init_Order` (`80000000h`), after VPICD, VTD and VKD, whose services it calls (the 3.1 kit's `VMM.INC`; the 3.0 kit gives the same order, as that record reads it). WINUSB uses `0A0000000h` (`vxdent.asm` 67-70); either is after VKD.
- **Two images for 3.0 and 3.1x.** Section 19.1 replaces the earlier single-image choice. Each checks its target through `Get_VMM_Version` at `Device_Init` and uses its own clock path (section 6.2).

### 2.3 New assembly (D43)

`src/win386`: the DDB, the control dispatch and the thunks of the time-out, the global event, the System VM event, the V86 and protected-mode entries; the wrappers of each VxD service of section 6.10. Each from WINUSB's `vxdent.asm` by the arrival method of record 0002, section 4.1, where it has the wrapper (`Control` 143, `V86Api` 167, `PMApi` 190, the thunks 179-262, the wrappers 416-1374), written new where it has not. The work stack and its switch, if shared with the Windows 95 driver or taken from rdc-usb-windows's `rdcuswt.asm`, by question 146. This section is the record D43 asks for.

## 3. Its states and the control messages

From rdc-usb-windows's record 0010, section 4.1, with the hand-over in place of its startup gate:

| State | Entered at | What holds |
|---|---|---|
| **Off** | Load | Nothing taken |
| **Not handed over** | `Device_Init`: no hand-over block, or one whose signature, version or contract does not match, or the DOS driver's state not "handed over" (section 4.3); or, on Windows 3.0, the clock check fails (section 6.2) | Nothing taken, no controller touched, the reason logged; until Windows exits |
| **Prepared** | `Device_Init`, the block accepted | The block read, the settings taken, the pool taken, each controller's window mapped and checked; no register written, no time-out armed |
| **Ready** | `Init_Complete` | The readiness gate set (no key, no pointer event, no forwarded request served before it), the time-out armed |
| **Starting** | Before the worker enters `RdcuCtlStart` | Counted as begun before the call (record 0010's section 5.9, item 1) |
| **Running** | The start pass finishes | Deferred runs, worker passes and forwarded requests for the controllers that started |
| **Stopping**, then **Stopped** or **Stop failed** | `System_Exit` | Section 4.5 |

| Message | What the VxD does |
|---|---|
| `Sys_Critical_Init` | Clears its uninitialized data (VMM does not; WINUSB's `vxd_control`, `platvxd.c` 1866-1869), keeps the reference data in `EDX`: the far address the DOS driver put in its startup structure (section 4.2). Nothing reads that data before the clear: the control procedure tests the message before it reads any of it, and a datum needed before the clear is kept in initialized data, which the loader writes from the file at each start (WINUSB's issue 13: Windows 3.1's loader does not clear an object's pages past the file's data, so at Windows' second start in one DOS session they hold the first session's values, and WINUSB 1.2's `vxd_control` read a pointer among them, `platvxd.c` 1862, before its clear; task 7.9, question 1084) |
| `Device_Init` | Section 4.3; every service restricted to initialization (`_PageAllocate` with `PageUseAlign`, the profile services, `Hook_V86_Int_Chain`, `Allocate_V86_Call_Back` where so restricted) is called here and never again |
| `Init_Complete` | The readiness gate and the time-out (WINUSB holds keys until VKD's focus VM can take them: `keys_ready`, `platvxd.c` 364-376) |
| `System_Exit` | Section 4.5 |
| `Sys_Critical_Exit` | Nothing more. WINUSB stops its core here on Windows 3.x (`platvxd.c` 1903-1910); this record stops at `System_Exit`, where VMM services and interrupts are still at hand, as record 0010 has it |

## 4. The hand-over

### 4.1 What the DOS driver does today, and what changes

Today (record 0002, section 4.16, adopted for the work): at INT 2Fh `1605h` with `DX` bit 0 clear, after the chain, the DOS driver closes its gate, stops every controller by the one stop it has (section 4.15's), empties its units and makes their letters invalid drives (`cds_sync`), puts the RTC back with `/RTC`, and returns no startup structure; nothing drives the controllers while Windows runs. At `1606h` it starts them afresh, devices found again as if plugged in.

With the enhanced mode driver (this record, proposed; question 142 for the form):

1. **The stop stays,** the same stop: the DOS driver hands over halted controllers, and the VxD starts each afresh through the core's start, which resets a controller from any state, as it takes one from the BIOS (record 0002, section 4.16, "The state the controllers are left in"). The devices are found again by the VxD. This is the form the maintainers chose for Windows 95 (question 7, "Hand back, fresh start") and for the DOS driver's own start after Windows (question 36, "Fresh start"). A live hand-over, the VxD adopting running controllers and devices, would need the VxD to take over the DOS image's controller and device state, which the two separate links of section 2.1 do not share; it is the other option of question 142.
2. **The letters stay valid.** Where the VxD will load (section 4.2), the units are emptied as now but `cds_sync` is not called: each letter stays the driver's and answers "not ready" until the VxD has found its disk again (section 9).
3. **The gate stays closed to the image,** as now, but forwards (section 9): a device request and an INT 13h call of a BIOS disk the driver serves go to the VxD's V86 entry once the VxD has published it in the hand-over block, and are refused as now until then. A call of its programming interface is refused while Windows runs (section 21.7). The DOS image is never entered while Windows runs, as now: in V86 mode under VMM there is no VCPI server to switch through (record 0002, section 4.17).
4. **The startup structure** is returned for the explicitly selected image (sections 4.2 and 19.1). DOS allocates and locks a separate XMS block for VxD DMA before the DOS stop at `1605h` (section 6.3).
5. **At `1606h`**, DOS takes back the offer, releases the VxD's XMS block when safe and starts eligible controllers afresh (sections 4.5 and 19.2).

### 4.2 How the VxD is loaded

WINUSB's way: at `1605h`, after the chain and the stop, the DOS driver returns in `ES:BX` a Win386 startup information structure (`winstor.asm` 1036-1042; `sis` 366-371) whose file pointer names the VxD beside the driver (`cb.vxdpath`, 4380-4383) and whose reference data is the far address of its control block; VMM loads the file with no `SYSTEM.INI` line and passes the reference data to it at `Sys_Critical_Init` in `EDX`, as `platvxd.c` keeps it (`vxd_refdata`, 1866-1868, read by `find_cb`, 595-600). The 3.1 kit's `INT2FAPI.INC` defines the structure (`Win386_Startup_Info_Struc`: `SIS_Version` 3, 0; `SIS_Next_Ptr`; `SIS_Virt_Dev_File_Ptr`; `SIS_Reference_Data`; `SIS_Instance_Data_Ptr`), and the chain's earlier structures are kept in `SIS_Next_Ptr` as WINUSB keeps them, so WINUSB's own structure and this one can both be in the list (record 0008, section 5; question 128).

The startup structure names no instance data (`SIS_Instance_Data_Ptr` is
zero) on either target: no resident data of the DOS driver differs between
VMs, and the forwarded requests use none (section 21.2). Enhanced mode uses
the closed block route from 1605h, including startup without an RDC SIS.

Proposed (question 143): the same, the reference data the far address of the hand-over block (section 4.3). With it the installer writes no `device=` line for this driver, and a `SYSTEM.INI` copied from another machine loads nothing of it. The other options are a `device=rdcuenh.386` line written by the installer, the VxD finding the DOS driver by INT 2Fh at `Device_Init` (rdc-usb-windows's record 0010 way, which needs nested execution of INT 2Fh at `Device_Init`, its section 12, item 16, open), and both.

**Without the DOS driver** (question 144): proposed, the VxD stays Off and logs why, since the letters and BIOS disk numbers that make storage work in Windows' DOS sessions are the DOS driver's (section 9) and the controller list is its (section 4.3). WINUSB starts on a control block of its own only on Windows 95, 98 and ME (`platvxd.c` 1509-1517, `vxd_standalone_cb`); on Windows 3.x it has the DOS driver's block. Task 7.5's "USB in enhanced mode only" is the DOS driver loaded with a switch (section 10), not the VxD alone.

### 4.3 The hand-over block, and the controllers that are this driver's

A block in the DOS driver's resident memory, reached from the reference data, of this repository's own, beside record 0007's public block (question 113). Section 19.8 has its fields. The controllers, the settings, the units and the BIOS disks are tables in the DOS core's own memory above 1 MB, which the block names by physical address, so that the resident part holds only what its 16-bit code and the VxD's answer need:

- a signature and a layout version; the DOS driver's version and build, which the VxD requires to be its own (one package: `RDCUENH.386` is never run on another release's `RDCUDOS.SYS`); the contract version, as the image's header carries it (record 0002, section 4.14);
- the DOS driver's state: handed over, or not (where its stop failed for every controller, or `/NOVXD` was given);
- **the controllers**: for each PCI function the DOS driver's discovery found, its bus, device and function, its type, its BARs as the DOS driver read them, and one of: served; left off (record 0002, section 4.13: its stop not proven, its memory kept); kept from the core (record 0008, sections 2 and 3: named by a switch, served by another driver, part of an EHCI group or an Intel routing that is not this driver's); the PCI mechanism and last bus the DOS driver used;
- **the settings**: the DOS driver's switch table, which the VxD reads through `RDCU_START.Settings` (section 10);
- **the units**: for each of the DOS driver's units, its letter, whether it held a disk at the stop, and the identity the storage core gave that disk (the identity record 0002, section 4.5, matches a BIOS disk by); and the BIOS disk numbers it served through INT 13h with their geometry;
- the mouse block's address (record 0003, section 6);
- the physical base and size of the separate locked XMS block for VxD DMA (sections 6.3 and 19.8);
- written by the VxD: its V86 entry (`Allocate_V86_Call_Back`, published at `Ready`), its state, and at exit the controllers it left off (section 4.5).

**The controllers that are this driver's** (task 1.11): proposed (question 145), the VxD takes exactly the functions the block names as served and not left off, and passes the `RDCU_PCI_ID` of each eligible function to `RdcuCtlCreate` after the checks in section 4.4. The host leaves every other function out of the list (record 0008, sections 2 and 3). The rules that chose them stay in one place, the DOS driver's (record 0008), and a switch that leaves a controller alone in DOS leaves it alone in Windows. A controller the DOS driver did not start because of `/WIN` (section 10) is in the list as served.

### 4.4 What the VxD checks before it touches a controller

At `Device_Init` the image first checks its target with `Get_VMM_Version`. On a wrong target it still validates the hand-over block, including the result area, as in section 19.8. It publishes Declined before hardware access if the block is valid. It leaves an invalid block untouched. In either case the image stays Off and returns success to VMM (section 19.1). On the correct target, the remaining checks, in order, with the first failure making the state **Not handed over**: the block's signature, layout and build; the contract version against the image's; the DOS driver's state; the VMM heap and XMS DMA range (section 6.3); each served controller's configuration space read again (vendor and device, class, BARs) and compared with the block's, a controller that changed or went (Windows may move nothing, but a memory manager's or a BIOS's call might) left out and logged; each window mapped and checked (section 6.4). No register of a controller is written before `Ready`.

### 4.5 The exit, and the give-back

The stop runs at `Sys_VM_Terminate`, on the work stack through the ordinary
pump, within one fixed limit (section 22.1). A stop that fails or runs out of
time ends in the fence of section 22.3.

The VxD publishes generation-matched halt, PCI fence, IRQ mask and
retention outcomes in the resident block before Windows returns.
At `1606h` DOS unlocks and frees the separate DMA XMS block and starts its
controllers afresh (unless /WIN was given) only on `RDHO_EXIT_SAFE` with every
started controller clean. A failed start, a failed or timed-out stop and a
missing outcome leave the block locked and all USB off until a restart, also
when every fence was verified (question 1328). A decline before any hardware
access is a different case: DOS starts its controllers again (sections 19.2
and 22.7).

At Windows' start the DOS driver's stop already includes the firmware hand-back under question 103 (record 0002, sections 4.35 and 4.47.1). At Windows' exit the VxD releases the stopped controllers to the DOS driver for its fresh start. Where the controller is returned to firmware, the pinned contract supplies `RdcuCtlBiosReturn` after release.

**A Windows that ends without `1606h`** (a restart from Windows): the controllers stay as the VxD's stop left them, as record 0002, section 4.16, writes for Windows 95.

### 4.6 Windows started from a USB disk this driver serves

Question 104's later part asked that disk's controller be kept while Windows runs, "with Phases 7 and 11". In 386 enhanced mode it cannot simply be kept: after `1605h` Windows' loader reads the VxD files, and VMM then runs DOS in V86 mode with no VCPI server, where the DOS image cannot be entered (record 0002, section 4.17); the VxD serves nothing before its `Device_Init`. Between the two the disk has no server. Proposed (question 152): the refusal of question 104 stays in Phase 7 as built; a later hand-over (the DOS driver serving through the loader's reads and handing over at the VxD's `Device_Init`) is designed only if a reading shows the files Windows reads in that window can be served, written meanwhile as a limit.

## 5. The period

Carried from rdc-usb-windows's record 0010, section 5.3, which is its Windows 95 host's as read there: a global time-out every 10 ms (`Set_Global_Time_Out`) schedules a global event (`Schedule_Global_Event`); the event runs `RdcuCtlDeferred` and runs or resumes `RdcuCtlWork` on its own stack. A wait (`RdcuSvcSleep`, `RdcuSvcEventWait`) stalls in short steps with the deferred run between them until the event's budget of 2 ms is spent, then parks (rdc-usb-core record 0007). WINUSB polls every 10 ms the same way (`timer_ms`, `vxd_timer`, `platvxd.c` 405-417). A kick (a controller's interrupt, once there are any, or a forwarded request) schedules the event at once, as WINUSB's `plat_kick` (332-338).

Measure the longest start and stop steps against the budget with the pinned cores. The `WaitOp` bounds in rdc-usb-windows's record 0010, section 5.3, describe its old interim xHCI core.

Whether the time-out is late on some releases (VTD's interrupt period in enhanced mode, record 0010's section 12, item 5, open): the first readings log the longest gap between events; `VTD_Begin_Min_Int_Period` (VTD's 3, in the 3.0 kit) is asked only if a reading shows a gap that matters, at the cost `VDAG31.TXT` states for a 1 ms period. A camera's stream takes a queue short enough to lose a picture at a late event (record 0036, section 13); a period asked of VTD changed no gap read there.

## 6. The services the cores ask for, in enhanced mode (task 7.2)

The contract mapped here is rdc-usb-core's `src/include/rdcuhost.h` at the commit named by `src/dos/core.commit`. The DOS image uses this contract (record 0002, section 4.47.5) and supplies its services in `src/dos/rdcusvc.c`. The enhanced mode host uses VMM, VTD and, when interrupts are enabled, VPICD. Its class binding uses the VKD and VMD paths of sections 7 and 8.

The time-out schedules the global event. The event runs the deferred and work entries. The V86 callback runs them inline for forwarded requests (section 9), as the exit does for shutdown (section 4.5). Once interrupts are enabled, the handler calls the core's interrupt entry. No nested BIOS or DOS calls run from those contexts. Forwarded submissions and request cancels use the contract's request context.

| Services in `rdcuhost.h` | Supplied in enhanced mode |
|---|---|
| `RdcuSvcMemAlloc`, `RdcuSvcMemFree`, `RdcuSvcDmaAlloc`, `RdcuSvcDmaFree`, `RdcuSvcDmaKeep` | Use the shared allocator with a VMM heap and the DMA range from the DOS driver's locked XMS block (section 6.3). Allocate zeroed memory and honor DMA alignment and boundary limits. Keep the backing XMS block locked past exit if the shutdown result cannot prove DMA is safe (section 4.5). |
| `RdcuSvcBusMasterOff` | Clear bit 2 of the PCI Command register and verify it reads clear. A function confirmed gone also satisfies the fence (section 6.5). |
| `RdcuSvcCtlLock`, `RdcuSvcCtlUnlock`, `RdcuSvcPollLock`, `RdcuSvcPollUnlock`, `RdcuSvcStageLock`, `RdcuSvcStageUnlock`, `RdcuSvcTimerLock`, `RdcuSvcTimerUnlock` | Save and restore interrupt flags in the contract's nesting order (section 6.1). |
| `RdcuSvcSerialHold`, `RdcuSvcSerialUnhold` | Answer unique without taking a lock. The first images name no device by serial. |
| `RdcuSvcAtomicAdd`, `RdcuSvcAtomicXchg` | Indivisible 386 increment or decrement and exchange on aligned words, with the contract's ordering (section 6.1). |
| `RdcuSvcStall`, `RdcuSvcSleep`, `RdcuSvcClockMs`, `RdcuSvcClockFine` | The clocks and stalls of section 6.2. Sleep runs deferred steps before parking and observes the cancel word (section 5). State the millisecond clock's resolution, fine counts per millisecond and the 10 ms tick in `RDCU_START`. Extend the fine count to 64 bits and report processor id 0. |
| `RdcuSvcKick`, `RdcuSvcWakeWork`, `RdcuSvcDeferAt`, `RdcuSvcTickWant` | Publish deferred kicks and the earliest deadline and record work wakes even while the worker runs or is parked (section 5). Apply a finer tick outside the call if the readings warrant it. |
| `RdcuSvcEventInit`, `RdcuSvcEventSet`, `RdcuSvcEventReset`, `RdcuSvcEventWait`, `RdcuSvcWaitCancel`, `RdcuSvcWaitCancelled` | Keep event state in the core's event words and use a host cancel word per controller. A wait polls and parks like sleep. It gives cancellation precedence and consumes only a synchronization event's signal. Setting the cancel word wakes the controller's waits. |
| `RdcuSvcPciRead`, `RdcuSvcPciWrite` | Access the supplied controller by mechanism #1. Save and restore the address register with interrupts off and report the bytes moved (sections 4.3 and 6.5). |
| `RdcuSvcPciReadAt`, `RdcuSvcPciWriteAt` | Mechanism #1 with the contract's restricted reach. Read permitted chipset functions. For a hot-plug grant, read or write the granted ports and subordinate functions. With no route, answer `RDCU_E_NOT_SUPPLIED` if called. See `rdcutbt.h`, record 0034, section 11.1, and question 829. |
| `RdcuSvcPhysMap`, `RdcuSvcPhysUnmap` | The first images offer only BAR windows (section 6.4). Optional non-BAR map returns `RDCU_E_NOT_SUPPLIED` and unmap has nothing to release. |
| `RdcuSvcXbufMap`, `RdcuSvcXbufUnmap` | The first images use the storage core's DMA bounce path (section 9). Client staging is unavailable: map returns `RDCU_E_NOT_SUPPLIED` and unmap has nothing to release. |
| `RdcuSvcConfigPut`, `RdcuSvcConfigGet` | Settings come from the block (section 10). With no run-time store, persistent put returns `RDCU_STORE_NOT_KEPT`, boot put returns `RDCU_STORE_FAILED` and get returns `RDCU_STORE_ABSENT`. |
| `RdcuSvcReportFailed`, `RdcuSvcXferKept`, `RdcuSvcKeptDone` | Record the failure and wake work. Notify the class adapter of each kept transfer so its storage stays reserved, and record the end of the notices for that start (record 0002, sections 4.47 and 4.47.3). |
| `RdcuSvcCtlStep` | Use the start and stop boundaries for routing or delivery where needed. Return success at unused boundaries and refuse a start that reaches reset or enable after the host fenced it (record 0002, section 4.47.1). |
| `RdcuSvcDevPresent`, `RdcuSvcDevAbsent`, `RdcuSvcDevAbsentDone`, `RdcuSvcDevRefunction`, `RdcuSvcDevDormantAll` | Present, withdraw, check withdrawal tickets and handle refunction through the class binding and host device table, following the DOS host's `src/dos/rdcuclb.c` and `src/dos/rdcusvc.c` (record 0002, section 4.47.3). Keep no dormant presentations at stop. |
| `RdcuSvcDevResetBegin`, `RdcuSvcDevResetRestore`, `RdcuSvcDevResetEnd` | Pass the port reset's three upcalls to the class adapter in work context (record 0002, section 4.47.3). |
| `RdcuSvcLogLine` | Enqueue a whole line or report it dropped. Drain outside the service to port `E9h` and, with `/COM1`, COM1 (section 6.7). |
| `RdcuSvcRegRead8`, `RdcuSvcRegRead16`, `RdcuSvcRegRead32`, `RdcuSvcRegWrite8`, `RdcuSvcRegWrite16`, `RdcuSvcRegWrite32`, `RdcuSvcIoIn8`, `RdcuSvcIoIn16`, `RdcuSvcIoIn32`, `RdcuSvcIoOut8`, `RdcuSvcIoOut16`, `RdcuSvcIoOut32` | Ordered ring-0 memory and port access at the specified width, with DMA writes visible before controller notification (section 6.4). |
| `RdcuSvcIrqSync`, `RdcuSvcDeliveryPolled` | Call directly while polling with no line connected. With a line connected, exclude that controller's interrupt entry while running the function. On a move to polling, keep serving the deferred period, kicks and deadlines (section 6.6). |

| New or changed with the pin's move (record 0042) | Supplied in enhanced mode |
|---|---|
| `RdcuSvcClockUnits` (new) | Extend the Windows elapsed clock across wraps. Convert the full elapsed count to complete units of 2^20 times 100 ns and return the low 32 bits. Verify it advances across sleep and interrupt-off time and can be called without waiting or taking a contract lock (section 6.2). |
| `RdcuSvcRetryFacts` (new) | With the xHCI message-interrupt retry burst disabled, return all facts as zero (record 0042, section 3.1). Run under the controller lock without waiting, allocating or re-entering the core. |
| `RdcuSvcDevRequestsIdle` (new) | Answer false until the host can establish that no request for this device is queued or active under the controller lock (record 0042, section 3.2). |
| `RdcuSvcDevClientState` (new) | In serialized work context, answer `RDCU_DEV_CLIENT_BUSY` while the presented clients' state is unverified (record 0042, section 3.2). |
| `RdcuSvcDeliveryPolled` (changed) | For xHCI keep the handler connected until the explicit `RdcuCtlDelivery` with `RDCU_IRQ_NONE` returns and the host drains the interrupt, or follow the close path's disconnect and drain (`rdcuxhc.h`). The first images poll from startup. |
| `RdcuSvcPciWrite` (changed) | A route that dispatches a write without a completion count or a reported failure may return `RDCU_E_PCI_UNCOUNTED` with zero moved. The core then verifies the register. Mechanism #1 continues to report the bytes it writes. |
| `RdcuSvcCtlLock`, `RdcuSvcPollLock`, `RdcuSvcStageLock`, `RdcuSvcTimerLock` (changed lock rules) | The new controller-lock observers must never wait. The optional xHCI test leaf can nest inside the controller, poll or staging lock, with no nesting in either direction with the timer lock. |

The xHCI-specific service changes are in `src/include/rdcuxhc.h`. The first images use the pin's default xHCI paths and its off adapter (`src/xhci/xhci_adapt_off.c`) for the optional configuration queue, selective suspend and test services, as DOS does with record 0042, section 2.

**The contract's version** is checked at `Device_Init` against the image's header (record 0002, section 4.14). `RDCU_START.Version` states the version this host implements and `RDCU_START.SettingsVersion` states the settings table version (section 10). Sections 6.2 and 6.10 give the Windows 3.0 clock and system service differences.

### 6.1 The lock

The production host initializes its executor and locks after the clear in section 3. As in rdc-usb-windows's record 0010, section 5.1, one processor suffices for exclusion: ring-0 code is not preempted by another VM's; the global event runs to its end and this host never blocks in one; only an interrupt handler can run inside it, and the contract's locks, interrupts off, exclude it. Take the controller lock before a nested poll or staging lock, and the timer lock innermost. Poll and staging locks never nest. No wait parks with a lock held. The forwarded requests (section 9) run inside a V86 callback, at ring 0, where the same holds.

### 6.2 The clock: Windows 3.0's, and Windows 3.1x's

Both images build rdc-usb-core's `hostlib/vxd/rdcvclk.c` with `RDCV_WIN3` and use its ordinary path (section 22.2). That needs no core change. The lane's own `rdcuvclk.c` is retired.

- **The choice** at `Device_Init`, made by `rdcv_prepare`: `Get_VMM_Version` below `030Ah` takes `Get_System_Time`; otherwise `VTD_Get_Real_Time` (1,193,182 counts a second; the 3.1 kit's `VTD.INC` lists it as VTD's eighth service and `VDAG31.TXT` documents it). Windows 3.0's VTD has seven services and no such count.
- **Windows 3.0's count** (`Get_System_Time`, VMM 3Fh) is in milliseconds. rdc-usb-core's readings on Windows 3.0 (its record 0035, section 13, questions 1302 to 1304; emulator readings, single each) say what it does: it advances during `Device_Init`; it moves with interrupts off but loses the timer's periods that pass meanwhile; and it may catch a lost period up later, about 55 ms ahead, in steps no read can tell from time itself.
- **The check** on Windows 3.0, made by `rdcv_prepare` before the pool, the register windows and any controller: 100 counts pass, at least 95 values are seen and no step is above 2, made up to three times. Then the rates of the time stamp counter and of port `80h` reads are taken against the count, over two windows of 100 counts; a window with another step is dropped, at most six are begun. A failed check declines the offer (section 22.7). With interrupts off at `Device_Init`, or the count standing still there, the helpers leave the check to `rdcv_arm` and map no window; that start is declined as well, since a decline there costs nothing and a second place to map windows would need its own proof.
- **Stalls** on Windows 3.0 are the time stamp counter's ticks, or port `80h` reads at twice the measured rate where the processor has no counter. Neither reads `Get_System_Time`, so a stall is right with interrupts off. **Waits** end only when the count and, where there is one, the counter both show the time.
- **The contract's millisecond count** (`RdcuSvcClockMs`, and `RdcuSvcClockUnits` made from it) may not be `Get_System_Time` itself: the contract asks that two readings differ from the time between them by less than one step of at most 16 ms, with interrupts off as well. On Windows 3.0 it is the counter's ticks at the helpers' rate, summed from the first call. The rate is taken a little high (up to about 5 per cent: at least 100 counts are divided by 97), so the count runs slow, never fast: a core's time limit comes late by that much, not early. A processor that runs faster after its rate was taken makes it fast; that is the limit the helpers' stalls state too. A deadline a core hands back (`RdcuCtlWork`) is a value of this count, so the executor turns it into the pump's clock before it waits for it.
- **Without a time stamp counter** (a 386 or 486) that count is `Get_System_Time`, held so that it never goes back, with a stated resolution of 16 ms. Such a processor is served (question 1328). A timer period lost with interrupts off and caught up later, 54.93 ms at most, moves that count, and Windows 3.1x's `VTD_Get_Real_Time` too, ahead of the time. What each kind of time does with it:
  - **Stalls** do not depend on it: port `80h` reads on Windows 3.0, VTD's forward steps with interrupts off on Windows 3.1x.
  - **Minimum waits** (port reset, reset recovery, power-good, every `RdcuSvcSleep`) are made of pieces of 10 ms, and a period caught up ends one of them at once. So without a counter `rdcu_exec_wait` makes one piece more. A class core's sleep and event wait are measured by the count itself, so they ask for 56 ms more (`rdcu_clock_span`). A deadline a core gives back from `RdcuCtlWork` is put 56 ms later for the same reason. None of them can come short, on either Windows.
  - **Upper limits** the driver sets (a synchronous request, a disk request, the caches, the stop) get the same 56 ms, so that a good device has the whole of them.
  - **Upper limits a core measures itself** by the contract's count, a controller's answer to a command or a schedule change for one, can end up to 55 ms early. The host cannot lengthen them, and a core's shortest are 10 to 36 ms. If one ends early the core takes its path for a controller that did not answer. The count is then also further from the time than the contract's 16 ms.
- **A core's wait** is made of pieces of at most 10 ms (section 22.2), and each ends in a pump. On Windows 3.0 a pump may come a whole timer period late, and a wait of 100 ms would then take ten of them. So with the counter each piece counts for the time it took, less one millisecond; without it, for its own length, with one piece more in the wait.
- **The DOS driver's clock is not carried into Windows.** The DOS host's calibration of the time stamp counter against the PIT (D35) is not handed over: WINUSB hands its counter's rate to its VxD (`cb->tsc_khz`, `platvxd.c` 1525-1533), and this record does not, because the maintainers chose Windows' own counts for Windows 3.x (that repository's questions 114 and 116).

### 6.3 Memory

This reverses rdc-usb-windows's record 0010, section 5.5, which put heap and DMA in a contiguous VMM allocation at `Device_Init` (question 1127, maintainers: agreed to a separate locked XMS block for VxD DMA). DMA memory must remain reserved across Windows exit when a controller's halt or fence is unproven. Keeping the VMM heap separate lets it be returned independently. The size of the contiguous VMM allocation available at `Device_Init` on Windows 3.0 is still unmeasured (section 19.3).

At `1605h` DOS allocates and locks a separate XMS block for VxD DMA before closing its gate or stopping its controllers. It keeps the XMS handle and passes the physical base and size in the hand-over block. The VxD validates and maps that range and uses it for DMA. DOS keeps its own image's XMS block for the DOS stop and fresh start. At `1606h` DOS unlocks and frees the separate block only when every started controller ended cleanly, or no controller began hardware access. In every other case, also after a verified fence, it keeps the block locked and USB off until a restart (sections 4.5 and 22.5, question 1328). Read allocation, lock, mapping, normal release and retention under HIMEM alone and under EMM386. Check whether the Windows loader has already reserved XMS at `1605h` or claims it later, and verify that the lock address under EMM386 is the physical address.

Under the XMS agreement, decided under the maintainers' standing instruction (delegated): one allocator for the separate heap and DMA ranges (question 1127 and section 19.3). At the contract 0.46 pin, rdc-usb-core's `hostlib/vxd/rdcvlib.h` defines `max_phys_page` as the inclusive highest physical page, `0FFFFFh`. Page `100000h` starts at 4 GB. In the split-pool path (core record 0116, section 2.1) the VMM heap is allocated as fixed, noncontiguous pages and the helper passes no physical-page limit to `_PageAllocate`. `max_phys_page` bounds the inclusive last physical page of the supplied DMA range, alongside the separate overflow, alignment and size checks. With no supplied range the legacy contiguous pool still uses `max_phys_page`. The DOS value of `0FFFFFh` continues to bound DMA below 4 GB. The VxD validates the DMA range separately (section 19.8).

Set the rungs from the measurements in section 19.3. Failure to fit a measured rung or to allocate and lock the XMS block is an expected decline of the offer and Windows startup continues through the prior chain. DOS records it in its own internal state before the stop and falls back to the `/NOVXD` path (section 19.2). DOS does the existing stop at `1605h` and returns the prior startup chain alone, so VMM loads no RDC VxD. The controllers DOS was serving stay halted while enhanced-mode Windows runs. At `1606h` DOS starts eligible controllers afresh through the ordinary return path. With `/WIN`, USB stays off.

### 6.4 The register windows

Carried from rdc-usb-windows's record 0010, section 5.5: at `Device_Init`, for each served controller, its BAR (memory for OHCI, EHCI and xHCI, below 4 GB; I/O for UHCI, needing no mapping) mapped with `_MapPhysToLinear` for the length the core uses and checked (a failure value, or all ones on the first read); the host gives those mappings in `RDCU_START.Windows` and keeps them for the life of Windows. The optional `RdcuSvcPhysMap` and `RdcuSvcPhysUnmap` cover ranges outside those BARs. WINUSB maps on demand (`plat_mmio`, `platvxd.c` 130-138); mapping ahead keeps every call that may be restricted to initialization at `Device_Init`.

### 6.5 PCI configuration

Mechanism #1 by ports at run time, as the DOS host, the address register saved and put back with interrupts off across each pair (record 0010, section 5.6, its question 14). The PCI BIOS is not asked: the DOS driver's INIT found the bus and the functions, and the block carries what it used (section 4.3).

### 6.6 Interrupts

Polling first, carried (record 0010, section 5.4, its question 6, adopted for the work; and the DOS driver, which uses no controller's interrupt: record 0004). The next step, not on by default: the lines through VPICD as record 0010, section 5.4, designs it (each physical IRQ virtualized once with `VPICD_Opt_Can_Share`; the mode chosen for every controller before any start, polling for all on any failure; the core's claim, `VPICD_Phys_EOI` and a kick in the handler; the lines masked before the stop). WINUSB virtualizes each line with sharing and unmasks it at once (`plat_irq_attach`, `platvxd.c` 294-313; `vxd_hwint` 346-362). Record 0004's stage 3 (a controller's interrupt in DOS) and this step are read together when either is taken up.

### 6.7 The log

Port `E9h` (QEMU's debug console; real hardware ignores the port), and COM1 where `/COM1` was given to the DOS driver, as WINUSB's VxD writes both (`plat_putc`, `platvxd.c` 98-108), its wait on the transmitter bounded as WINUSB bounds it. The screen (`/S`) is not written in Windows. The event drains whole lines outside `RdcuSvcLogLine` and outside contract locks. The DOS host's ring and its later flush (record 0002, section 8) are a DOS matter.

### 6.8 The settings table

The DOS driver's switch table from the block fills `RDCU_START.Settings`, so that `/XHCITO:n`, `/NOHID`, `/NOMSC`, `/SPEED:n` and every other switch mean the same in Windows (section 10). That includes this driver's own switches in the block's `own` word: `/MULTITT` answers rdc-usb-core's `RdcUsbHubMultiTt` with 1, as the DOS host answers it (record 0002, section 4.33), and its absence leaves the core's default, 0.

Intel 7, 8 and 9 series port routing is one of them (record 0002, section 4.47.6). DOS's stop at Windows' start restores the routing the firmware left, so the VxD binds rdc-usb-core's switchover (`RdcuXhciPswBind`, `rdcupsw.c`) to each xHCI controller it starts, unless `/NOROUTE` (`src/vxd/rdcuvpsw.c`). The core applies it at the start, after the takeover, and restores it at a proven stop, so DOS takes its own baseline again after Windows. As in DOS, the EHCI starts first: a device on a switchable port can show there until the xHCI's start moves it. A disk is matched by its place, which names the controller DOS had it on, so the short appearance on the EHCI takes no letter, and the unit waits for the disk as at any hand-over (section 9). A binding the core refuses leaves the routing alone. A route not restored at the stop makes the exit a retained one (section 22), so that DOS does not take the routing left behind for the firmware's.

The settings the class drivers read by name (`OsGetConfig`, `RdcuClChConfig`) are not in the core's table, so they are handed over too, as pairs of an id and a value (`RDHO_NAMED_LIST`, offer version 12): DOS writes a pair for each one the settings file or a switch gave, the VxD answers the class with it under the same name, an id it does not know is passed over, and a setting without a pair takes the class's own default, as in DOS. They are `RdcUsbHidReportWheel`, `RdcUsbHidMouseInterval`, `RdcUsbHidTouchHoldTime`, `RdcUsbStorageMaxDisks` and `RdcUsbStorageMaxTransferKB`; a new one is a new line of that list, with no new layout. `RdcUsbUasNoAtaPassThrough`, `RdcUsbUasFastReset`, `RdcUsbUasMaxCommands` and `RdcUsbUasFixedTag` are pairs of the same list, for the UAS engine both images link (record 0046, section 9.8).

### 6.9 What `OsNotifyChange` became

The interim seam's `OsNotifyChange`, counted on the DOS host, has no one service in the contract: a device's coming and going reach the class binding through the presentation upcalls of section 6's table, and a controller's failure through `RdcuSvcReportFailed`; nothing else is counted.

### 6.10 The VxD services used, and Windows 3.0

Numbers from the 3.1 kit's tables (`VMM.INC`, `VTD.INC`, `VPICD.INC`, `VKD.INC`, `VMD.INC`), counted from each `Begin_Service_Table` as rdc-usb-windows's record 0010, section 10.2, counts them, and each in the part of `VMM.INC`'s table above its line "END OF 3.00 SERVICE TABLE"; by that record's reading of the 3.0 kit (its VMM table the 3.1 kit's first 209 services, name for name; VTD 0 to 6; VPICD 0 to 11h; VKD 0 to 0Eh), each is in Windows 3.0, `VTD_Get_Real_Time` excepted. Read since in the 3.0 kit itself (its first virtual device disk's `VMM.INC`, `VTD.INC`, `VPICD.INC`, `VKD.INC` and `VMD.INC`, expanded): every service in either image's import list has the same number there, and the 3.0 `VKD.INC` is the 3.1 kit's file byte for byte. The values the wrappers pass and the fields they read are the same as well: the page flags, `Block_Svc_Ints`, `Block_Enable_Ints`, `High_Pri_Device_Boost`, `PEF_Wait_For_STI`, `PEF_Always_Sched`, `CB_VM_Status` with the `VMStat` bits used, `CB_High_Linear`, `Client_Reg_Struc`, the control messages and the startup structure of `INT2FAPI.INC`. The build checks both images' lists against each kit where it has the kit.

| Device | Services | For |
|---|---|---|
| VMM | `Get_VMM_Version` 00h, `Get_Sys_VM_Handle` 03h, `Schedule_Global_Event` 0Eh, `Cancel_Global_Event` 12h, `Set_Global_Time_Out` 3Ch, `Cancel_Time_Out` 3Eh, `_PageAllocate` 53h, `_MapPhysToLinear` 6Ch | The executor, the pool, the windows |
| VMM | `Get_System_Time` 3Fh | The 3.0 clock, on VMM 3.00 only |
| VMM | `Allocate_V86_Call_Back` 0Bh | The forwarded requests (section 9) |
| (none) | The DDB's protected-mode entry, which INT 2Fh `1684h` gives | `RDCUMOUS.DRV`'s registration (section 8) |
| VMM | `Call_Priority_VM_Event` 14h, `Save_Client_State` 8Dh, `Restore_Client_State` 8Eh, `Begin_Nest_Exec` 83h, `Simulate_Far_Call` 48h, `Resume_Exec` 85h, `End_Nest_Exec` 86h | The mouse's delivery into the System VM (section 8) |
| VMM | `Begin_Critical_Section` 1Fh, `End_Critical_Section` 20h; `Create_Semaphore` 25h, `Wait_Semaphore` 27h, `Signal_Semaphore` 28h under question 147's option (b) | The forwarded requests (section 9) |
| VTD | `VTD_Get_Real_Time` (3.1 and later); `VTD_Get_Version` 0 and `VTD_Get_Interrupt_Period` 2 logged; `VTD_Begin_Min_Int_Period` 3 and `VTD_End_Min_Int_Period` 4 only if section 5 needs them | The clock, the period |
| VPICD | `VPICD_Virtualize_IRQ` 1, `VPICD_Phys_EOI` 4, `VPICD_Physically_Mask` 8, `VPICD_Physically_Unmask` 9, `VPICD_Force_Default_Behavior` 11h | Interrupts, when on |
| VKD | `VKD_Force_Keys` 7, `VKD_Get_Kbd_Owner` 8 | The keyboard (section 7) |
| VMD | `VMD_Get_Mouse_Owner` 2 | The mouse in DOS sessions (section 8.3) |

No `Hook_V86_Int_Chain` for INT 13h in the first images: the DOS driver's own INT 13h hook forwards (section 9). No profile service: the settings come from the block (section 10).

## 7. The keyboard through VKD (task 7.3)

In DOS the driver writes a USB keyboard's set-1 bytes through the keyboard controller's command `D2h` (record 0003). In enhanced mode VKD virtualizes the keyboard controller and owns it; bytes written there by a VxD would race VKD's own reading. So, as WINUSB on Windows 3.x (`plat_key`, `platvxd.c` 189-208; `vxd_event` 378-403) and as record 0010, section 8.2, proposed: `OsKbdInput`'s events are turned into set-1 bytes by this repository's key table (`src/common/rdcukey.c`, the same as the DOS host's), queued whole key sequence or nothing, and given to VKD at the end of the event by `VKD_Force_Keys`, which forces them "into the keyboard buffer just as if they had been typed on the physical keyboard", "processed in the context of the focus virtual machine" (`VDAG31.TXT`); where VKD's buffer overflows (carry set), the rest waits for the next event, as WINUSB requeues them. The codes are forced one a call: `VKD_Force_Keys` restores `ECX` on Windows 3.0 and 3.1, so a call for several could not tell how many it took. Keys are held until the readiness gate and while VKD's focus VM is being created or cannot run, as WINUSB's `keys_ready` holds them (`platvxd.c` 364-376), so that a DOS session being started is not ended by a forced key. The lock lights follow the focus VM's BIOS shift byte at `0:0417h`, as WINUSB's `plat_kbd_leds` reads it (`platvxd.c` 1947-1966), and a PS/2 keyboard is left to VKD (task 2.8). Ctrl+Pause and Alt+Print Screen give the bytes record 0003, sections 3 and 3.1, give in DOS.

Reserve queue space for each admitted set-1 make's break. Track admissions by HID adapter slot and usage. The slot stays reserved through the detach releases. Distinct holds sharing a set-1 code share one make and release it on the last admitted hold's break. The translator combines modifier transitions across keyboards and retains each source's Print Screen or SysRq choice through release. Discard repeat makes first under pressure.

To be verified (record 0010, section 12, item 11): `VKD_Force_Keys` called from a global event on 3.0 and 3.1; whether forced keys pass VKD's hot keys (Alt+Tab, Ctrl+Esc, Alt+Enter, Ctrl+Alt+Del's local reboot); the shift byte kept current in each VM.

## 8. The mouse to `RDCUMOUS.DRV` (task 7.3)

### 8.1 What changes from question 109

Until Phase 7 the installer keeps Windows' own `MOUSE.DRV` wherever Windows starts in 386 enhanced mode, and `RDCUMOUS.DRV` does nothing there (question 109, "Keep Windows' driver"; record 0006, change M4 and section 8). With this driver, `RDCUMOUS.DRV` becomes the mouse driver in every mode: Windows 3.x loads one `mouse.drv` for all its modes, so the installer writes `mouse.drv=rdcumous.drv` and the wheel helper on every Windows 3.x it sets up, enhanced mode included (tasks 6.5 and 4.2), and the user document's line on enhanced mode (`docs/using/win3-mouse.md`) changes with it. Question 109's answer ends there, as its words say ("until Phase 7"); nothing is decided anew by this record about real and standard mode.

### 8.2 The route

WINUSB's lines that record 0006 left out as `later` (`winmouse.asm`, `Enable` 205-235 and `MouseCallback` 1069-1098; record 0006, section 2) are this route: in enhanced mode (INT 2Fh `1600h`) the mouse driver finds the VxD by INT 2Fh `1684h` and registers a callback with the VxD's protected-mode entry (function 1, `CX:DX`); the VxD accumulates motion and button changes from every mouse (`mouse_event`, `platvxd.c` 211-229, button changes queued in order so a click between two deliveries is not lost) and, at most one delivery outstanding, schedules a System VM event with `Call_Priority_VM_Event` (`High_Pri_Device_Boost`, `PEF_Wait_For_STI` and `PEF_Always_Sched`, 225-228), in which it calls the callback by nested execution (`vxd_vmevent`, 420-469: `Save_Client_State`, `Begin_Nest_Exec`, the registers set, `Simulate_Far_Call`, `Resume_Exec`, `End_Nest_Exec`, `Restore_Client_State`), with `DI` 1 for a tablet's absolute position. That is the System VM delivery contract rdc-usb-windows's record 0010, section 8.2, wrote for its mouse driver (that repository's question 91), carried.

Proposed (question 148): this route, WINUSB's lines arriving into `src/mouse/rdcumous.asm` by the arrival method, the VxD's id `6D40h` in place of WINUSB's `3D34h`, and the mailbox's layout (record 0006) the payload's meaning, so that the wheel, buttons 4 and 5, the tilt and an absolute position mean in enhanced mode what they mean in standard mode. The other option is the mailbox read from `RDCUMOUS.DRV`'s timer as in standard mode (record 0006, `Timer08`), the VxD writing the DOS driver's mouse block: one path in the mouse driver for every mode, but its latency is the System VM's simulated timer tick, which VMM gives the System VM only while it runs, where the System VM event is scheduled with a boost. The wheel helper (`RDCUWHL.EXE`) talks to the mouse driver's exports only and is unchanged.

The DDB declares the protected-mode entry for INT 2Fh 1684h. Under
record 0002, section 4.1 (New assembly), a short entry thunk preserves
the VMM registers and passes the System VM test and client frame to C.
VMM supplies the far address. Function 1 admits registration only from the
System VM with input Running. System VM termination and System Exit close
admission before retiring the callback. Function 2 disables it from the
System VM in every state. A refusal returns AX=1. The resident mouse block
uses the shared offer bounds and its size is checked at compilation.
Each posted release or delivery captures
the registration generation and ownership interval with its event number.

**Bounded producer (question 1197).** Accepted with corrections.
Queue up to 16 button changes in order, with room for pending motion
at the already delivered state. Deliver each button change together
with the position, wheel and pan reported with it, then deliver the
later motion at that state. Coalesce that later motion whether delivery
is blocked or merely lagging. If the coalesced motion has both kinds of
position, deliver relative motion first, then the latest absolute
position with the same buttons. Apply wheel and pan once.

Mouse reports are produced only in event context, such as the pump
event in section 20.3, and never at hardware interrupt time.
`Begin_Nest_Exec` dispatches no events, and the take precedes
`Resume_Exec`, so a producer cannot run between the peek and take.

Once PM entry succeeds and the registration is still current, take
the next report out of the pending queue just before calling Windows.
Reports arriving during the call or its unwind queue behind that
report, using its button state as the starting point. The callback
keeps its own report and the previous delivered buttons until it
returns. An event cannot start another delivery during the call or
unwind. Record the delivered buttons after unwind only if the
registration is still current. Failed PM entry leaves the report
queued for retry.

If a button change would exceed the queue's capacity, discard the
pending backlog and queue the device's current net state and the
triggering report's motion or absolute position. During a callback,
this preserves the report already taken and resynchronizes the queue
behind it. Count the loss once per overflow and log one line without
input data (DRAFT: "System VM mouse state resynchronized").
Re-registration clears pending entries and resets the last delivered
buttons to all-up. Host checks cover a lagging drag, an absolute tap
without hover, coalescing and both overflow thresholds, reports and
overflow during a callback, and re-registration.

### 8.3 The mouse in DOS sessions

Phase 7's exit asks for a USB mouse working in a DOS session. Windows' VMD virtualizes the mouse for DOS sessions with a DOS mouse driver loaded before Windows; this driver's INT 33h provider (record 0003, section 6) is such a driver, global to every VM, and reads the mouse block. Proposed (question 149): the VxD gives a USB mouse's motion to the mouse block, not to `RDCUMOUS.DRV`, while `VMD_Get_Mouse_Owner` names a VM other than the System VM (a DOS session run full screen), so the provider answers that session's INT 33h calls from it. The DOS gate is closed while Windows has the controllers, and INT 33h is neutral behind it; the provider answers there only while the block's result says Running, so not before the VxD serves, after a decline or after its stop. The VxD can write the block between any two instructions of the provider, CLI or not, so the provider takes and clears each word of it by one exchange. The presses, the buttons and a tablet's place are read again while a report arrives between them, eight times at most; after that the last values read stand, since no device reports that fast. The provider calls no INT 33h event handler, in DOS or in Windows; an event handler (function `0Ch`) in that session needs the provider's code run in that VM, which is to be designed with the reading. The provider's state is global to every VM, so two DOS sessions using it see one state: a limit, unless its state is declared instance data through the startup structure's instance list (`SIS_Instance_Data_Ptr`), which the reading decides.

### 8.4 A PS/2 mouse in enhanced mode

With `RDCUMOUS.DRV` the mouse driver in enhanced mode, a PS/2 mouse would go dead without a path of its own. In real and standard mode the maintainers chose a PS/2 mouse through the BIOS's pointing device calls, a narrow exception to D4 (question 108, "PS/2 via BIOS"), built in the DOS driver (record 0006, change M7). In enhanced mode the DOS driver's image is not entered, and WINUSB's mouse driver has its own lines for it: `bios_ps2_enable` (`winmouse.asm` 286-334: INT 15h `C205h`, `C201h`, `C203h`, `C207h` with its own handler, `C206h`, `C202h`, `C200h`, then VMD's protected-mode entry, found by INT 2Fh `1684h` with `BX` `000Ch`, called with `AX` `100h` and `BX` `7404h`, PS/2 on vector 74h, so that VMD routes IRQ 12 to the System VM) and `BiosCallback` (346-366). Proposed (question 150): those lines carried for enhanced mode, as question 108's exception extended to it, with basic motion and buttons only, as there. VMD's protected-mode function `100h` is not in `VMD.INC` (which lists services, not the entry's functions): to be verified in `VDAG31.TXT` or by reading. WINUSB's VxD driving the PS/2 port itself (`vxd/ps2.c`, not arrived, D4) is not carried.

Built (question 150). `RDCUMOUS.DRV` makes `bios_ps2_enable`'s calls in
386 enhanced mode, after the registration with `RDCUENH.386` and whatever
it answered: without the VxD, where it refuses, under `/NOVXD` and without
`RDCUDOS.SYS` the PS/2 mouse moves the pointer all the same. Where the
equipment word names no pointing device or a BIOS call fails, IRQ 12 is
not hooked and VMD is told nothing. Two points differ from WINUSB's lines:
the buttons of the PS/2 mouse and of the USB mice are kept apart and
combined, so that a report of one never releases a button held on the
other; and the device is disabled before its handler and vector 74h are
given back, no report being delivered once `Disable` runs.
Further, as Windows' own PS/2 driver does: a DOS mouse driver found at the
setup (asked by `INT 33h` `0015h`, never by a reset, which would take a
program's event handler) is enabled again at `Disable`; the BIOS is called with the other
interrupts of the first PIC masked; a failed enable takes the handler out
again, a failed setting included; VMD is told once it takes it; and the mask bits of IRQ 2 and IRQ 12
are given back. The interrupt's predecessor is entered with the registers
the interrupt found. One event is delivered at a time: a report of either
source that comes meanwhile is delivered after it, each change of the
buttons in its order with the movement that came with it, the movement
between two changes added up (eight entries at most, the last one taking
what comes past that); Windows and the wheel helper are called with
interrupts on; and nothing is posted once `Disable` ran. The
callback that was installed in the BIOS before is not known and is left
cleared where no DOS mouse driver puts its own back.
Motion and two or three buttons only; no wheel. A serial, bus or InPort
mouse is not served. The host model is `tests/dos-host/mousrdr.py`. Read in
a guest: owed.

## 9. The disks while Windows runs (task 7.4)

**The letters and the BIOS disk numbers stay the DOS driver's.** Windows 3.x's drives are DOS's: a DOS session, Windows' file manager and every program reach a USB stick through DOS and the DOS driver's block device, and a USB disk the BIOS numbered through INT 13h, which the DOS driver hooks (D45; record 0002, section 4.5). Both hooks are in the DOS driver's resident code, loaded before Windows, so global: they run in V86 mode in whichever VM makes the call.

**Forwarded to the VxD,** as WINUSB forwards (`winstor.asm` `.vxd` 456-461 for a device request, 2000-2015 for a BIOS disk call; `vxd_v86api`, `platvxd.c` 472-510): the DOS driver's resident code, finding the VxD's V86 entry in the block, far-calls it, and the VxD completes the request before the call returns. Strategy forwards the device request and Interrupt does nothing. The 16-bit part holds no state of a request and copies nothing. The VxD copies the packet and the data through the calling VM's memory at `CB_High_Linear` (as `plat_rm`, `platvxd.c` 146-150) and serves the request from its own block layer. That is the DOS image's code, compiled again: `src/common/rdcublk.c`, and `src/dos/rdcustor.c` with `rdcubm.c` and `rdcurw.c`, whose last part is `src/vxd/rdcuvsto.c` in the VxD. Section 21 gives the entry, the memory rules and the limits.

**How the calling VM waits** (question 147, option (a)). The callback enters VMM's critical section, gives the request to the work stack and drives the pump until the request completes or its limit passes. Windows is held meanwhile, as WINUSB holds it (`platvxd.c` 489-509). Interrupts stay on, and the pump goes on serving the controllers, the keyboard and the mouse.

**The units stay where DOS has them.** The control block in the DOS driver's resident part, with its unit table and the BPBs DOS has pointers to, is used in place by the VxD (section 21.6), so what DOS keeps of a drive stays valid in Windows and after it.

**A disk is DOS's only at the place DOS had it.** The DOS driver lets its disks go before Windows starts, and the VxD finds them again as devices come. The offer carries where each disk was: its controller's bus, device and function, the root port, and the port of each hub below it (`src/adapt/rdcuplac.h`). When the VxD's entry opens, each unit and each BIOS disk that DOS had a disk for is waited for, and a request for it waits with it. Each disk is looked at once, as it comes:

- A disk fits a unit by its place, by the identity the storage core gives it (maker, product, revision and serial number), its logical unit and the CRC-32 of its first 512 bytes, which the block layer keeps as last read or written and the offer carries. A BIOS disk must have the same capacity too. A place, or a first sector, that is not known fits nothing.
- The disk that fits gets the unit at once. If the partition is the same, with every byte the unit keeps of the volume (place, size, serial number, media byte, BPB and label), it goes on under its letter and DOS is told nothing. Otherwise it is a changed medium, which record 0002, section 4.11, keeps from being written until DOS has asked.
- Any other disk is another medium, also a copy of DOS's disk on another port, whichever comes first, and DOS's own disk on another port. It gets a free unit, as far as the DOS driver reserved letters at `CONFIG.SYS` time, once nothing is waited for any more.
- Two units or BIOS disks whose rows are equal in all of this have no disk in this session.

What is still waited for is given up once the devices have settled: for `RDCU_SETTLE_MS` (2,000 ms) no storage slot has changed, and no worker pass came more than `RDCU_SETTLE_GAP_MS` (500 ms) after the one before, as one does behind a device that is slow to answer; and at the latest after `RDCU_RETURN_MS` (15,000 ms). Such a unit is empty and answers "not ready", and a disk that comes later is a new one. DOS never asks whether a BIOS disk changed, so one that leaves in Windows answers "not ready" to the end of the session.

**A disk DOS served over UAS** is served over UAS in Windows too (record 0046, section 9.8): the hand-over says which disks DOS served so, and every other disk DOS had stays on Bulk-Only. Its identity, logical units and size are the same over both, so it is found again as above.

**Build BPB is DOS's word for all its sessions.** A changed unit is written again once DOS has built its BPB, whichever session asked: DOS's drives and buffers are one for all virtual machines in Windows 3.1, as they are one in DOS alone.

**No write is lost or put elsewhere, and none is called done that is not.** The buffer is the VxD's own, and one request's alone, from the first byte copied in to the last copied out or the end of its command, so a write given up may still reach the stick, with the right data at the right place, and never with another request's. Every write that is not known complete is an error to DOS. This differs from the DOS image in one point: there the second and later writes to a changed unit are dropped and answered as done (record 0002, section 4.11), and in Windows each of them is an error.

**The stop.** `Sys_VM_Terminate` closes the entry and has every disk write its cache before the controllers stop, `RDCU_FLUSH_MS` (30,000 ms) at most. A cache that was not written, or a disk gone by then whose cache could not be asked for, is logged and the exit is not a clean one (section 22.1). The units are then left as the DOS driver left them for Windows, without a disk and marked changed, and DOS finds the disks again after its own start.

**A stick pulled** during a request ends the request with the error of a departed disk, and DOS shows its usual critical error. A stick pulled after a write that was answered, and a cache that could not be written at 1605h, are not detected: DOS without Windows has the same, and keeping USB off would save nothing. Windows 3.0 makes a full-screen DOS box an icon once the second of these questions is answered with F, and a box without background execution stands still there until the user goes back to it (Alt+Tab); then the command goes on and ends. This is Windows 3.0 itself and not the driver: in QEMU (emulator readings, single) a floppy taken out of the PC's own drive during a copy, with `/NOVXD` and again with no driver of ours in `CONFIG.SYS`, left the box an icon in the same way. Windows 3.1 and Windows for Workgroups 3.11 do not do it. `tests/dos-host/enhancedrun.py --reading disk-pull` goes back to the box on Windows 3.0, and there alone.

**The swap file.** Windows opens its swap file while its devices initialize: PageSwap's `Device_Init` calls `PageFile_Init_File`, which opens the file and, for a permanent one, reads and writes through INT 13h to check it (the Windows 3.1 DDK, `386/PAGESWAP/PAGESWAP.ASM` 486 and `386/PAGEFILE/PAGEFILE.ASM`). From 1605h until `Init_Complete` publishes the entry, the USB drives answer "not ready". So Windows can open no swap file on a USB drive, permanent or temporary, and none is ever written through this path, which could not serve a page fault taken during its own request. No further detection is built. What Windows then shows is its own: for a permanent swap file, its message that the file is corrupt. Windows for Workgroups 3.11's page file device is to be read.

**What this path does not give, written as limits or to be read:** Windows 3.1's 32-bit disk access (`WDCTRL`) serves only a disk on a controller it knows, so a USB disk the BIOS numbered stays on the INT 13h path; WINUSB takes BlockDev only in its WINDISK build (`fastdisk_init`, `platvxd.c` 1009-1071, under `WIN_DISK`). How Windows for Workgroups 3.11's 32-bit file access treats a drive of a DOS block device is to be read. A cache (SMARTDRV, Windows for Workgroups' own) holding writes for a stick when Windows exits: the VxD's entry closes at `Sys_VM_Terminate`; what the cache has written back by then is to be read, and the user document says to stop the stick first. The same cache can also answer for a drive from 1605h to `Init_Complete`, when the driver answers "not ready".

**CD and DVD drives** that DOS gave a letter before Windows, through `RDCUCD.SYS` and MSCDEX or SHSUCDX, keep it. The letter is the redirector's and belongs to a unit of `RDCUCD01`; each request for a unit goes to the VxD as a disk's does (section 21.1), and the VxD serves it with the DOS image's own code: `src/common/rdcucdx.c`, `src/common/rdcucdl.c` and the CD core. What DOS answers or refuses, an eject, a door lock and audio included, Windows answers or refuses the same.

- **A unit keeps its drive.** The offer names the drive of each unit by its identity, its logical unit and its place (section 19.8). While Windows starts, a unit that had a drive is waited for with the disks, under the same limits, and a request for it waits with it. The drive that fits gets the unit at once. Any other drive gets the lowest free unit once nothing is waited for any more, and a later one as in DOS (record 0011, R6). Several drives of one make without serial numbers are told apart by their places.
- **A disc is another one until it is known not to be.** Every drive starts in Windows with its medium marked changed, so the redirector reads the disc's directory anew. A read is also refused once, with "invalid disk change" (810Fh), for each medium change that was not answered to IOCTL input 9 first, and the sectors read are not given to the caller. The MSCDEX half alone would give them: it repeats a read that met a unit attention, and the CD core finds a new disc ready. In plain DOS it still does so.
- **An answer that did not arrive is given again.** The drive forgets a change as it answers IOCTL input 9. If the caller's VM ended, or the request was given up, the next question about that unit is answered "changed".
- **The stop** has nothing to write for a CD. A play goes on or ends as the drive decides, and a door that a program locked in Windows and left locked stays so until it is unlocked or the drive is reset. After Windows the DOS driver finds the drives again, each at its unit, marked changed.

**Not in release 1.** While Windows runs in enhanced mode, the rest of the programming interface on INT 2Fh answers `RDCU_E_AWAY`, so what uses it has nothing to work with, and The disks and CD drives are driven over Bulk-Only, CBI or UAS (record 0046, section 9.8). The interface does not come free with the disks: it needs its worker, its waits and its handles in the VxD.

Task 7.10 adds NVMe attachment in enhanced mode, including the connection manager for tunnelled controllers. For disks given DOS letters under question 1115, question 1117 serves those letters in enhanced mode through the forwarded DOS calls above. Task 7.10-R reads that path.

## 10. Settings and switches (task 7.5)

**One set** (question 151, proposed): the VxD reads the DOS driver's switches from the block, so a setting is given once, on the `RDCUDOS.SYS` line, and means the same in DOS and in Windows; nothing is read from `SYSTEM.INI` in the first images. The other option is a `SYSTEM.INI` section for the VxD's own settings (rdc-usb-windows's record 0010, section 9, `[RdcUsb386]`; here it would be `[RdcUsb]`, question 1's answer).

**Task 7.5's two switches** (question 153), WINUSB's names as D49 keeps WINUSB's names: `/WIN`, the DOS driver serves no USB in DOS, real or standard mode and only hands the controllers' list to the VxD (WINUSB's `OPT_WINONLY`, `winstor.asm` 4070-4078); `/NOVXD`, the DOS driver returns no startup structure, so no enhanced mode driver loads and the controllers stay halted while Windows runs, as today (WINUSB's `OPT_NOVXD`, 1030-1031). Document the user-visible limit that `/WIN` leaves USB off at the DOS prompt before starting Windows, in real or standard mode Windows, and in DOS after Windows exits. The selector, installer and diagnostics are in sections 19.1 and 19.5.

## 11. WINUSB's `WINUSB.386` as read, and what is carried

`WINUSB.386` is one VxD of WINUSB's 31 core objects with `platvxd.c` and the Windows 95 files (`pnp.c`, `pnpusb.c`, `pnpblk.c`, `ps2.c`, `dsvxd.c`), built twice: `WINUSB.386` static with DDB `030Ah`, `WINUSB.VXD` dynamic with `0400h` (record 0001, section 2.3). It runs WINUSB's own controller code on WINUSB's `plat_*` seam; this driver runs rdc-usb-core's cores on rdc-usb-core's seam (D28), so `platvxd.c` is a source of the host's Windows 3.x mechanics, not of its seam.

| `platvxd.c`, `vxdent.asm` | What it does on Windows 3.x | Here |
|---|---|---|
| The DDB, `Control`, the thunks, the service wrappers (`vxdent.asm` 38-80, 143-262, 416-1374) | | Carried by the arrival method where this host calls the service (section 2.3); the Windows 95 and WINAUDIO wrappers left out |
| `vxd_control` (1858-1944) | `Sys_Critical_Init` keeps the reference data; `Device_Init` starts the core; `Sys_Critical_Exit` stops it | The dispatch carried; what each message does is section 3's |
| `find_cb` (595-612), `core_start` (1503-1577), `device_init` (1594-1612) | The control block from the reference data; its own pool from 1,024 pages; `core_init`; the V86 entry published in the control block, `CBF_VXD` set; the 10 ms time-out | The reference data and the V86 entry's publication carried, in the hand-over block (section 4.3); the pool as section 6.3; controller creation and start through `RdcuCtlCreate` and `RdcuCtlStart` |
| `calibrate_tsc` (579-592), `plat_ms`, `plat_udelay` (110-128) | The time stamp counter calibrated against `Get_System_Time`, or the DOS driver's rate | Not carried: the clock is section 6.2's, decided otherwise |
| `vxd_timer`, `plat_kick`, `vxd_event` (405-417, 332-338, 378-403) | The 10 ms time-out, the global event, `core_poll` and the keys | Their shape carried, the executor's (section 5) |
| `plat_key`, `keys_ready`, `plat_kbd_leds` (189-208, 364-376, 1947-1966) | VKD's forced keys, held until the focus VM can take them; the lights from the focus VM's shift byte | Carried (section 7) |
| `mouse_event`, `plat_mouse`, `plat_mouse_abs`, `vxd_vmevent`, `vxd_pmapi` functions 0 to 2 (211-250, 420-469, 515-544) | The motion accumulated, delivered to `WINMOUSE.DRV` by a System VM event | Carried (section 8.2) |
| `vxd_v86api` (472-510), `vxd_pmapi` function 3 (550-575) | The DOS driver's device requests and API calls, and protected-mode clients' API calls, run by the core inline | The path carried, the waiting as question 147 (section 9) |
| `plat_irq_attach`, `vxd_hwint` (294-362) | Each line virtualized and unmasked; the core's claim, `VPICD_Phys_EOI`, a kick | Its pieces carried with section 6.6's next step, the policy record 0010's |
| `plat_putc` (98-108) | Port `E9h` and COM1 | Carried (section 6.7) |
| `vxd_ps2_mouse`, `vxd_kbd_sink`, `ps2.c`, `vxd_pmapi` function 4 | WINUSB's VxD drives the PS/2 mouse port | Not carried (D4; section 8.4) |
| `bios_scan`, `i13_*`, `vxd_int13` (614-870) | Windows 95, 98 and ME only (`bios_scan` returns below VMM 4.0, 700) | Phase 11's |
| `fastdisk_init`, `int13_init`, the VDS fix (872-1105) | WINDISK's build only | Not carried (not USB, or another package) |
| The Sound Blaster emulation, the firmware files, the sound bridge | WINAUDIO's | Not carried (question 22) |
| `wdm_setup`, `vxd_standalone_cb`, the Plug and Play and CONFIGMG paths | Windows 95, 98 and ME | Phase 11's, or not carried (D20) |

## 12. What is shared with the Windows 95 driver, and with rdc-usb-windows

The Windows 95 driver (Phase 11) is a VxD of the same body on VMM 4.0; its record (task 11.1) says what it shares with this one. Proposed here, following rdc-usb-windows's question 87 ("Common code + thin hosts"): shared, the executor (the work stack and its switch, the worker's states, the event's budget, the waits and events), the allocator, the lock and port I/O and mechanism #1, the log, the key table; each system's own, the lifecycle (DDB, control messages, states, the hand-over), the system services, the settings, the input. `src/vxd` holds the shared part and `src/win386` this driver's.

**Whose code** (question 146). (a) Proposed: the executor and allocator of rdc-usb-windows's Windows 95 VxD host (`src/vxd`, read on Windows 95 there; 1,939 lines with its entry and header), moved into rdc-usb-core as VxD helpers, which question 140's answer allows ("VxD helpers shared with the Windows 95 host can live in rdc-usb-core"), so that it, this driver and this repository's Windows 95 driver build one copy; WINUSB's `platvxd.c` and `vxdent.asm` by the arrival method for the wrappers and the input (section 11). (b) The DOS host's executor (`src/dos/rdcuos.c`, `src/dos/rdcuswt.asm`) adapted to the VxD's events. (c) WINUSB's `platvxd.c` whole by the arrival method, its seam rewritten to rdc-usb-core's. The move in (a) is rdc-usb-core's and rdc-usb-windows's to agree; until it is made, (a) builds rdc-usb-windows's files from a pinned checkout, as the cores are built.

## 13. What changes, what stays

**Changes, once agreed and built:** in the DOS driver, the startup structure returned at `1605h`, the hand-over block, the letters kept valid, the gate forwarding to the VxD, the left-off list read at `1606h`, `/WIN` and `/NOVXD` (record 0002, section 4.16, revised by its own change); a new image, `RDCUENH.386`, from `src/win386` and `src/vxd`; in `RDCUMOUS.DRV`, WINUSB's enhanced mode lines (section 8); the installer writing `RDCUMOUS.DRV` for enhanced mode as well (section 8.1); the import list of the VxD; the user documents.

**Stays:** the DOS driver's stop and fresh start (record 0002, sections 4.15 and 4.16); the refusal of question 104 (section 4.6); the DOS image never entered while Windows runs (section 4.1); the real and standard modes (Phase 6); the cores, built from the same commit.

## 14. How it will be tested

Every reading is an emulator reading and is called that; a single reading is called single. QEMU, MS-DOS 6.22 with `RDCUDOS.SYS`, the Windows 3.0, 3.1 and Windows for Workgroups 3.11 guests started in 386 enhanced mode (`WIN /3` on 3.0), port `E9h` on `isa-debugcon`; controllers `piix3-usb-uhci` or `piix4-usb-uhci`, `pci-ohci`, `usb-ehci` and `qemu-xhci`; devices `usb-kbd`, `usb-mouse`, `usb-tablet`, `usb-storage`, `usb-hub`; the harness of `tests/dos-host/readrun.py`, whose `handover` scenario reads the hand-over today.

| Reading | What is read |
|---|---|
| E1. Build | Both images from one core commit; the VxD's import list with each row's Windows 3.0 column; the text and arrival checks |
| E2. Hand-over only | A VxD that reaches Prepared and writes no register: the block read and logged, the controllers' list, the clock's choice and on 3.0 the check's figures, the pool, each window; QEMU's trace of the controllers' registers empty from `1605h` to `System_Exit`; at `1606h` the DOS driver's fresh start as today |
| E3. Not handed over | No DOS driver (a `device=` line alone), `/NOVXD`, a block of another build: the VxD Off or Not handed over, logged, nothing touched |
| E4. Start and exit | The cores polling on each controller type; a keyboard and a stick, behind a hub; a clean exit (Stopped, each halt read), an exit while a device enumerates, an exit during the start; `WIN` started again, once by a test build that fills the uninitialized data with a pattern at `System_Exit`. A test-only probe checks for that pattern at the second start's `Sys_Critical_Init` before the clear and reports the result after the clear (task 7.9). The test-only VxD follows section 3; the devices again in DOS after each |
| E5. Keyboard | Types in Notepad and in a DOS session, windowed and full screen; the lights; Alt+Tab, Ctrl+Esc; the PS/2 keyboard still types; no key before Ready |
| E6. Disks | A stick's files read, written and compared from Windows' file manager and from a DOS session; a USB disk the BIOS numbered through INT 13h in a DOS session; a stick plugged while Windows runs gets a reserved letter; a stick pulled; the exit with SMARTDRV loaded |
| E7. Mouse | The pointer, the buttons, the wheel through `RDCUWHL.EXE`, buttons 4 and 5, a tablet's absolute position; a PS/2 mouse beside it (question 150); a USB mouse in a full-screen DOS session through INT 33h |
| E8. Releases | E2 to E7 on Windows 3.1, then Windows for Workgroups 3.11, then Windows 3.0 with its clock (record 0010's R12 carried: the 3.0 clock's figures against the host's clock, stalls against the time stamp counter on a Pentium-class guest, a guest with `-cpu 486`) |
| E9. Stop failure | A test build that takes a halt as not seen: Stop failed, bus mastering cleared, the controller left off by the DOS driver at `1606h` |
| E10. With WINUSB | WINUSB's driver and this one, a controller each (record 0008): each VxD takes its own; read before question 128 is put again |

## 15. To be verified

Carried open from rdc-usb-windows's record 0010, section 12: items 5 (VTD's period in enhanced mode), 7 (a level-triggered shared line under VPICD; `VPICD_Force_Default_Behavior`), 8 (`_MapPhysToLinear` for live controller use on 3.0), 11 (VKD's forced keys from a global event, hot keys, the shift byte), 13 (the `D3h` experiment, not taken here), 15 and 18 (`Get_System_Time`'s accuracy and its advance at `Device_Init` on 3.0). The Windows 3.0 diagnostic probe is complete. The MS-DOS 6.22 emulator readings confirmed DMA publication on Windows 3.0, Windows 3.1 and Windows for Workgroups 3.11 after the probe mapped the XMS range and checked the eligible controller windows. See [the transfer readings](../testing/dos-host-transfer.md#ms-dos-622). Settled here: item 12 (no VMD service gives motion; section 1). No longer needed: items 9 and 16 (the PCI BIOS and INT 2Fh by nested execution at `Device_Init`; sections 6.5 and 4.2).

New: V1, the VxD services of section 6.10 this record adds, in the 3.0 kit itself; V2, VMD's protected-mode function `100h` (section 8.4); V3, `Allocate_V86_Call_Back` callable after initialization or not (published at Ready, allocated at `Device_Init` either way); V4, what Windows for Workgroups 3.11's 32-bit file access does with a DOS block device's drive (section 9); V5, a DOS session's INT 33h event handler through the DOS driver's provider (section 8.3); V6, the order of the startup structures in the chain with WINUSB's driver loaded as well (record 0008).

## 16. Open points

- The hand-over block's layout and its relation to record 0007's public block (question 113): the block is reached from the startup structure's reference data whatever question 113 answers.
- The pool's size against the DOS driver's measured budget (question 31), and its top raised with Phase 9.
- The bounded stop with the pinned cores and the exit path if DMA cannot be fenced (sections 4.5 and 5).
- Which controllers WINUSB's `WINUSB.386` takes in enhanced mode beside this driver (question 128).

## 17. Questions for the maintainers

They are the roadmap's questions 142 to 154, each with its options and a recommendation there; the maintainers' answer stands under each.

1. The form of the hand-over (question 142): fresh start, recommended and chosen.
   Answered (maintainers: "Fresh start (Recommended)"; `roadmap.md`, question 142), put to them as: "DOS Q142 (Win3.x enhanced-mode driver, record 0010): the hand-over at Windows' start. (a) Fresh start: the DOS driver stops its controllers at INT 2Fh 1605h with its existing stop; the enhanced-mode VxD starts each afresh and finds the devices again; at 1606h (Windows exit) the DOS driver starts afresh, as already chosen for Windows 95 (Q7) and for DOS after Windows (Q36). (b) Live hand-over: the VxD adopts the running controllers and devices from the DOS driver's state. Which?"
2. How the VxD is loaded (question 143): the DOS driver's startup structure, recommended and chosen.
   Answered (maintainers: "Startup structure (Recommended)"; `roadmap.md`, question 143), put to them as: "DOS Q143: how RDCUENH.386 is loaded. (a) By the Win386 startup structure the DOS driver returns at 1605h, naming RDCUENH.386 beside the driver with the hand-over block as reference data, as WINUSB loads WINUSB.386; no SYSTEM.INI line. (b) A device=rdcuenh.386 line written by the installer; the VxD finds the DOS driver by INT 2Fh at Device_Init. (c) Both. Which?"
3. Without the DOS driver (question 144): the VxD stays Off, recommended and chosen.
   Answered (maintainers: "Stays off, logs (Recommended)"; `roadmap.md`, question 144), put to them as: "DOS Q144: the enhanced-mode VxD when the DOS driver isn't loaded. (a) It stays off and logs why: drive letters, BIOS disk numbers and the controller list all belong to the DOS driver. (b) It starts on its own with settings from SYSTEM.INI, serving keyboards and mice but no drive letters. Which?"
4. Which controllers (question 145): the DOS driver's list, recommended and chosen.
   Answered (maintainers: "DOS driver's list (Recommended)"; `roadmap.md`, question 145), put to them as: "DOS Q145: which controllers the enhanced-mode VxD takes. (a) Exactly those the DOS driver's hand-over block names as served (and not left off); every other PCI function hidden from the core (OS_PCI_ID_HIDDEN), so record 0008's rules live in one place. (b) Its own discovery with the same switches. Which?"
5. Whose code the VxD host starts from (question 146): rdc-usb-windows's VxD helpers moved to rdc-usb-core, with WINUSB's wrappers and input, recommended and chosen.
   Answered (maintainers: "Shared VxD helpers (Recommended)"; `roadmap.md`, question 146), put to them as: "DOS Q146: whose code the enhanced-mode VxD's host starts from. (a) The executor and allocator of rdc-usb-windows's Windows 95 VxD host (RDCUHCD.VXD), moved into rdc-usb-core as shared VxD helpers (Q140 allows), shared with this repo's Win95 driver, plus WINUSB's platvxd.c/vxdent.asm by the arrival method for service wrappers and input. (b) The DOS host's executor (rdcuos.c, rdcuswt.asm) adapted. (c) WINUSB's platvxd.c whole by the arrival method, its seam rewritten to rdc-usb-core's. Which?"
6. How a VM waits for a forwarded request (question 147): inline, recommended and chosen for the first images.
   Answered (maintainers: "(a) now, (b) read later (Recommended)"; `roadmap.md`, question 147), put to them as: "DOS Q147: how a Windows VM waits for a disk request forwarded to the VxD. (a) Served inline in the V86 callback inside a critical section, the worker run there until it completes, Windows held meanwhile, as WINUSB does. (b) The calling VM blocked on a semaphore while global events run the worker, read first against what DOS and DOSMGR allow. Which?"
7. The mouse's route in enhanced mode (question 148): WINUSB's callback, recommended and chosen.
   Answered (maintainers: "WINUSB's callback (Recommended)"; `roadmap.md`, question 148), put to them as: "DOS Q148: the mouse's route to RDCUMOUS.DRV in 386 enhanced mode. (a) WINUSB's: the mouse driver registers a callback with the VxD (INT 2Fh 1684h, id 6D40h); the VxD delivers via a System VM event with nested execution. (b) The mouse driver's timer reads a mailbox as in standard mode; the VxD writes the DOS driver's mouse block. Which?"
8. The mouse in DOS sessions (question 149): the mouse block while a DOS session owns the mouse, recommended and chosen.
   Answered (maintainers: "Via the mouse block (Recommended)"; `roadmap.md`, question 149), put to them as: "DOS Q149: a USB mouse inside Windows' DOS sessions (DOS boxes). (a) The VxD writes the DOS driver's mouse block while VMD names a DOS session as mouse owner, so the DOS driver's INT 33h answers there; event handlers designed with the reading. (b) None in the first images; Phase 7's exit met later. Which?"
9. A PS/2 mouse in enhanced mode (question 150): WINUSB's BIOS lines, recommended and chosen.
   Answered (maintainers: "Extend BIOS PS/2 (Recommended)"; `roadmap.md`, question 150), put to them as: "DOS Q150: a PS/2 mouse in 386 enhanced mode with RDCUMOUS.DRV. (a) Carry WINUSB's mouse-driver lines for it (bios_ps2_enable, BiosCallback, VMD told of a PS/2 mouse): Q108's narrow exception to D4 extended to enhanced mode, motion and buttons only. (b) None; the installer keeps Windows' own MOUSE.DRV where a PS/2 mouse is used. Which?"
10. The settings (question 151): the DOS driver's switches, one set, recommended and chosen.
   Answered (maintainers: "DOS switches only (Recommended)"; `roadmap.md`, question 151), put to them as: "DOS Q151: where the enhanced-mode VxD's settings come from. (a) The DOS driver's switches, handed over in the block: one set for DOS and Windows, nothing from SYSTEM.INI in the first images. (b) A SYSTEM.INI [RdcUsb] section for the VxD's own settings. Which?"
11. Windows started from a USB disk (question 152): the refusal kept, recommended and chosen.
   Answered (maintainers: "Keep refusal (Recommended)"; `roadmap.md`, question 152), put to them as: "DOS Q152: Windows started from a USB disk the DOS driver serves. Between 1605h and the VxD's Device_Init nobody can serve that disk. (a) Keep Q104's refusal, written as a limit. (b) Design a later hand-over now, the DOS driver serving through the loader's reads. Which?"
12. The names of task 7.5's switches (question 153): `/WIN` and `/NOVXD`, recommended and chosen.
   Answered (maintainers: "/WIN and /NOVXD (Recommended)"; `roadmap.md`, question 153), put to them as: "DOS Q153: names of task 7.5's switches. (a) WINUSB's, as D49 keeps WINUSB's names: /WIN (USB served only in 386 enhanced mode) and /NOVXD (the enhanced-mode driver not loaded). (b) Names of our own. Which?"
13. Record 0010's choices adopted for the work there (question 154): carried as a set, recommended and chosen.
   Answered (maintainers: "Carry as a set (Recommended)"; `roadmap.md`, question 154), put to them as: "DOS Q154: rdc-usb-windows record 0010's working choices, carried into the DOS enhanced-mode driver as one set: polling first, VPICD interrupts next (off by default); the memory pool by _PageAllocate as a ladder of 1 MB, 512 KB, 256 KB, failing cleanly below; PCI config mechanism #1; a 10 ms time-out with a 2 ms budget per global event, longest gap logged; the log on port E9h. (a) Carried as listed. (b) Each put separately. Which?"

## 18. The order of work

1. This record; the maintainers' answers.
2. The DOS driver's side, with no VxD yet: the hand-over block and `/NOVXD` (the startup structure returned only by a test build); E1 for the DOS image and the hand-over reading of record 0002, section 4.16, again.
3. The VxD that reaches Prepared and touches no controller; E2 and E3 on Windows 3.1.
4. The cores started, polling, with the exit of section 4.5; E4, E9.
5. The keyboard through VKD; E5.
6. The forwarded requests; E6.
7. The mouse; E7.
8. Windows for Workgroups 3.11 and Windows 3.0; E8.
9. Interrupts through VPICD, off by default.
10. The test records, the roadmap's state in words, provenance for each of WINUSB's lines that arrives, the READMEs and the user documents.

## 19. The Phase 7 build plan at contract 0.40 (rdc-usb-core `e2e4f52f`)

**Status.** Design for the work of tasks 7.1 to 7.6 and 7.9. Sections 3 to 14 supply the service map and the basis for the hand-over. The branches here refine the order of work in section 18. This section specifies the changes for the build. It keeps the answers to questions 142 to 153 where they apply. The two images replace the earlier single-image plan. The pool change below revises the pool part of question 154 and reverses the earlier VMM DMA allocation (section 6.3). Questions 1126 to 1128 in `docs/roadmap.md`, "Open questions", record the maintainers' answers, option (a) in each case: explicit image selection in DOS, a measured Windows pool ladder, and a configuration error for the two switches together. The same questions record the later agreements and design decisions. File and setting names introduced here are drafts. Branch A's first two steps (sections 19.6.1 and 19.6.2) build and pass their host models. Guest readings are owed.

The DOS shell's current broadcast and stop/start paths were read in `src/dos/rdcures.inc` and `src/dos/rdcuwin.inc` at `0ba496d82b35ad47dfd6694804187878320bd800`. The lifecycle uses `src/include/rdcuhost.h` at contract 0.40, rdc-usb-core `e2e4f52f`, the pin named by `src/dos/core.commit`. The Windows service readings are in sections 6.2 and 6.10, and the loader readings are in sections 3 and 4.2.

### 19.1 The images and where the code lives

| Option | Consequence |
|---|---|
| One static VxD with a run-time VMM version branch (section 2.2) | One file, with both service paths in the link. The Windows 3.0 path needs checks against accidental calls into the 3.1 service table throughout the image. |
| Two static VxD links from the same sources | Each has its own entry and service allowlist. The Windows 3.0 image links only services established for 3.0. The 3.1 image serves 3.1, 3.11 and Windows for Workgroups 3.11. The DOS side must select a file before VMM loads it. |
| Keep the DOS image running through a V86 monitor, or put USB in a Windows .DRV or helper | VMM owns the protected-mode environment. The DOS image depends on the mode switch described in record 0002, section 4.17. A .DRV can receive input or issue requests, but cannot supply the resident ring-0 controller host for all VMs and the VMM lifecycle. |

**Recommended.** Two static VxD links. Build the same controller, adapter, HID, storage, CD and common sources with a Windows 3.0 host and a 3.1x host. Keep the VMM glue in `src/win386` and the common VxD glue in `src/vxd`. Use the separately pinned core and function-driver commits from `src/dos/core.commit` and `src/dos/class.commit`. Keep device id `6D40h` and the same V86 and protected-mode interfaces in both links. Only one enhanced image can be admitted in a Windows session. The 3.1x image keeps `RDCUENH.386`. Reserve a distinct 8.3 filename for the 3.0 link after the checks in `docs/names.md`. Check both static driver headers, the DDB, loader acceptance and actual service calls on the target VMMs. Keep Open Watcom 2, NASM and the no-runtime rule of section 2.1.

Question 143 keeps the startup information structure. Under question 1126 (a), the explicit `/WINVXD:30` or `/WINVXD:31` selector names the file for the DOS launch configuration. Use separate launch configurations when installations share one DOS configuration. Decided under the maintainers' standing instruction (delegated): to have Setup write only `/WINVXD:31` until the Windows 3.0 clock and stall readings pass (question 1126 and section 6.2). The Windows 3.1 DDK's `INT2FAPI.INC` (hash under What was read) specifies the Windows version in DI for the `1605h` broadcast. Check DI at `1605h` only after a guest reading shows DI is set. Until then, use `Get_VMM_Version` at `Device_Init` as the in-VxD version check. A wrong-target image stays Off and returns success to VMM. If the block is valid it reports Declined before hardware access, so DOS can restart at `1606h` if it stopped. The loader reports a missing image or VMM refusal before `Sys_Critical_Init`. Section 19.2 gives the DOS return rules.

For 3.0, use the service inventory and clock gate of sections 6.2 and 6.10. Establish that its clock advances with interrupts disabled and that a bounded stall meets the minimum delay before enabling any controller. Run that check on a guest without TSC as well as one with it. For 3.1x use `VTD_Get_Real_Time` with wrap extension and measure the same bounds. If the 3.0 clock cannot meet the contract even at `Init_Complete`, the 3.0 link stays Off until a clock design is agreed and read.

### 19.2 The hand-over at 1605h and 1606h

1. **Ask the chain first.** The shell already calls the previous INT 2Fh handler before acting on either broadcast (`rdcures.inc`, `rdcu_int2f`). Keep its standard-mode `DX` bit 0 test, the `CX` refusal at start, and `rdcu_ho_refuse` (questions 104 and 152). A refusal leaves DOS in charge. The Windows loader files and companion image must be on media readable during the gap between stop and VxD initialization.
2. **Check the pool, then close the DOS gate and stop.** Before closing the gate, check the inventory against the measured rungs and allocate and lock the separate XMS DMA block (sections 6.3 and 19.3). DOS declines the hand-over where the block's lock address is not proved to be its physical address (section 19.8). One additional preflight decline is owed design: if at `1605h` a validated DI version check shows the selected image is for the wrong target. Section 19.1's guest reading is required before using DI. Both declines take the `/NOVXD` fallback below. On either decline or any other failure of the pre-stop check or reservation, release any partial DMA reservation and record the decline in DOS-internal state outside the hand-over block. Fall back to the `/NOVXD` path: perform the existing stop at `1605h` and return the prior startup chain alone, with no offer generation or RDC VxD load. Keep the controllers DOS was serving halted throughout enhanced-mode Windows. With `/WIN`, leave USB off. After a successful preflight, use `rdcu_ho_give` and the existing APM stop path, including cache flush, cancellation, DMA halt or fence and the existing firmware hand-back. Leave RTC and APM handling on their existing broadcast paths. Capture unit identities, media state, BIOS numbers and geometry before the stop clears them. Publish a fresh generation of the resident block only after the stop. It carries the eligible PCI functions, their identities and BARs, settings, unit snapshot, mouse block, and the XMS DMA physical base and size, with a size, version, package/contract match and a VxD result area. Distinguish controllers cleanly released, controllers left off and candidates never started under /WIN. Keep the previous startup structure linked from ours and return our structure in `ES:BX` for the selected image. The block is private to this pair of drivers and is separate from the public installation check (question 113).
3. **Validate and start in Windows.** At `Sys_Critical_Init`, dispatch by the control message before touching uninitialized data, clear it, and keep the reference data. At `Device_Init` validate the block's range, size, generation, state and package before consuming offsets or mappings. Validate the clock, reserve the VMM heap and validate and map the locked XMS range before accessing any controller. If this admission fails on a valid offer, report Declined before hardware access and unwind the VxD resources. Then recheck PCI identity and BARs and map register windows before creating each eligible controller. Enter Ready at Init_Complete and arm the worker as in section 3. Before its first hardware write, the worker marks the function Starting in the result area. Start afresh on that worker, permitting individual start failures only where their cleanup is safe. Publish input admission when the start pass reaches Running and requests can be served. Publishing the live V86/PM entry also requires the guard give-back answer in section 22.4. Requests before then return the existing not-ready result. The DOS core gate stays closed throughout V86 execution under VMM. A missing DOS driver or invalid block leaves the VxD Off. An invalid hand-over block cannot supply a trustworthy result area.
4. **Stop and report.** Apply sections 4.5 and 22.1: run transfer cancels, set the controller cancel word to RDCU_CANCEL_STOPPING and drive RdcuCtlWork to RDCU_WORK_IDLE before RdcuCtlStop. Use RDCU_CANCEL_GONE on the fenced path. Record halt, fence, IRQ mask and retention separately. A failed start takes the contract failure cleanup. A failed halt excludes that controller from restart.
5. **Take back in DOS.** At real-mode `1606h`, keep the BIOS request-count reset and RTC return of the existing handler. Reset the block route to DOS before `rdcu_ho_take`. No request can be pending at this boundary: WIN.COM issues real-mode `1606h` outside any device call, as task 7.4-R must qualify. Validate and consume the outstanding hand-back generation and clear forwarding before `rdcu_ho_take`. Release the DMA XMS block only under section 22.5's proof rule. Section 22.7 gives the Windows 3.0 once-only DOS notice and /WIN behavior. For a trustworthy Declined result after a DOS stop, restart the DOS-eligible controllers afresh. For a decline recorded in DOS before the stop, use the ordinary `/NOVXD` fresh start at `1606h` for eligible DOS controllers. That path uses the DOS-internal state without a VxD result. In every case `/WIN` leaves USB off in DOS. Keep the existing owed-start retry ahead of normal admission. The result area must distinguish a VxD that never began hardware access from one that began and failed to report a clean exit. Treat affected controllers in the latter case as unsafe. If the hand-over block was invalid at `Device_Init`, DOS treats the controllers' state as unknown and keeps them stopped or off without restarting them. Duplicate or late broadcasts and callbacks cannot revive an old generation. Verify the DOS state after the loader failures in section 19.1. Read restart without `1606h` separately, including a reboot requested from Windows.

The offer is in layout 16 (layout 15, which is layout 10 with the second spare byte of a PCI row the mark of record 0034, section 4.5, plus two rows for a dock's NVMe controllers, section 25; section 19.8): 168 resident bytes, with the result at
byte 88, and the tables in the DOS core's memory. Their settings hold one row
for each of the core's RDCU_SET_COUNT settings, so for N settings the tables
have 2352 + 12*(N - 8) bytes. An NVMe row names its function, identity, BAR0
and length, the addresses of its
queue pages and bounce buffer (DOS's own memory, kept for Windows), and is
empty where its bdf is 0FFFFh; DOS fills one only after its own stop of that
controller came out clean.
The current core 0.2.2.0 pin uses contract 0.47, table version 6 and twelve
rows (rdc-usb-core record 0121). The handover carries zero for setting 8,
the DOS INI value for setting 9, which defaults to 320 ms, and for settings 10
and 11, `RdcUsbXhciPacketAlign` and `RdcUsbXhciDoorbellReadback`, the value the
file or switch gave, else 1; both are xHCI-only rows. The DOS core
start table marks setting 8 absent, and settings 10 and 11 absent unless given.
Core 0.2.7.0 at contract 0.51 has table version 7 and a thirteenth row,
`RdcUsbIsoBeforeInterrupt` (rdc-usb-core record 0129), an EHCI-only row with the
INI value or 1: layout 21.
See [the DOS pin record](../testing/dos-pin.md).
Device_Init checks the layout number and size before anything else. A block of
another layout has its result elsewhere, so nothing is written to it and the
VxD stays Off. A private offer layout change uses a new number and
input-manifest package ID.

DOS INIT saves the cutoff it reports to DOS (`ser_part`, `irq_part`
or `resident_end`) in the block, with the resident segment. At an accepted
enhanced-mode 1605h, DOS selects the ordinary DOS route before publishing any
offer. At the DOS stop, it selects the closed block route even if no offer is
published, and returns to the DOS route if the stop is abandoned and Windows
does not start. At 1605h the shell revalidates the segment and the saved
extent. A failed preflight takes the stop path and leaves the prior chain
alone. Declines and startup without an RDC SIS stay on the closed block route.
Publishing the SIS or reporting Prepared does not change the route: on it
Strategy forwards once the V86 entry is published (section 21.1).

Before Prepared, Device_Init checks the exact package ID and validates the
SIS (section 21.6). Require both the generation word and the block route word,
the SIS and the path clear of the mouse block. A valid block with a stale
package receives Declined with the VxD Off.

**The letters (section 9).** The stop takes the disks from DOS's units, and
`cds_sync` would then mark their letters invalid. Windows reads the letters as
it starts, before its driver has found the disks again. So with an offer the
shell leaves each letter as it is, from the stop until the VxD has published
its V86 entry or has declined (`rdcu_ho_letters`). With the entry the VxD marks
the units it waits for as holding their disk, so their letters stay valid
through the wait of section 9. Before the entry, a request on such a letter
answers "not ready". Without an offer the letters become invalid at 1605h, as
before.

**New assembly (D43, by record 0002, section 4.1).** The INIT stores of the
extent in `rdcudos.asm`, and in `rdcuwin.inc` the checks of the 1605h offer
path, the reservation of the VxD's memory from XMS and its release, the letters
above and the check of the terminal result (section 22.5). DOS owns the 32-bit
`ho_active` hand-back generation. At `1605h` DOS gives the offer a fresh
generation, which the DOS image copies into the tables as it finishes them,
and publishes the offer with that generation in `ho_active`. The VxD publishes
the V86 entry in the result at `Init_Complete`, when the offer is Running.

At `Sys_VM_Terminate` the VxD withdraws the published entry before it
stops the controllers (section 21.3). The callback itself stays allocated,
and a call that still reaches it answers "not ready". `System_Exit`
records the hand-back outcomes against the original generation. DOS
resets its route at real-mode `1606h` before `rdcu_ho_take`. DOS uses `ho_active`
for hand-back validation and consumption before clearing it. Publish a replacement
only for a new enhanced-mode session after actual termination of the
previous session and its VM contexts.
A termination notification or a broadcast alone is insufficient.

The current USB boot guard covers DOS having booted from a BIOS disk served by this driver. The build must also check the case of a Windows directory or companion image on driver-served storage while DOS booted elsewhere. Phase 7's boot-from-USB reading exercises the refusal and confirms DOS remains usable. A successful enhanced boot in the loader gap needs a later design under question 152.

### 19.3 The host and the core (task 7.2)

Use the shared executor and allocator chosen in question 146. Under the XMS agreement, decided under the maintainers' standing instruction (delegated): extend rdc-usb-core's `hostlib/vxd/rdcvheap.c` as the sole allocator for the VMM heap and XMS DMA ranges, retire `src/vxd/rdcuvpol.c`, and build the core `rdcvclk.c` with `RDCV_WIN3` in place of `rdcuvclk.c` (question 1127). Section 6.3 defines the VMM heap's physical-page limit. At this pin the controller contract supplies create, start, work, stop, close, release and BIOS return. Windows supplies the work-stack switch and event admission, the VMM calls, PCI and mappings, clocks, interrupt exclusion, memory allocation and the DMA fence. The DOS shell owns the hand-over ABI and the VxD owns the Windows side. No live controller data is shared between their images.

The allocator extension and the change to `rdcv_prepare` in `hostlib/vxd/rdcvvmm.c` go through an rdc-usb-core lane. At the pin, `rdcv_prepare` obtains one contiguous `_PageAllocate` pool and passes it to `rdcv_heap_init`. Adapt it to initialize the VMM heap and the separate DOS-owned XMS DMA range for the enhanced-mode host. The change affects rdc-usb-windows's VxD hosts, which link the same helpers. Preserve their existing allocation path and check it through that lane.

Keep the question 154 target of a 10 ms timeout and a 2 ms worker slice. The timeout posts a global event. Honor wakeups, deadlines and the shorter periods the pinned core requires, including `RDCU_STARTED.WorkPeriodMs` and the required deferred cadence. Preserve a parked sequence's power gate and never park holding a contract lock. Measure the actual gap and service time under load. Poll first, with VPICD a following step and off by default. Complete the service map in section 6 for each link, including the four services in record 0042. Optional xHCI paths start with the same settings and off adapters as the pinned DOS image where applicable.

**Pool sizing.** The 1 MB, 512 KB and 256 KB ladder predates record 0042 and the reversal in section 6.3. Use the DOS model's 3,840 KB as a sizing input under question 1127. Measure heap and DMA separately, including controller and class state, stacks, alignment, boundary loss and staging. Establish the rungs for a small UHCI or OHCI set with a USB keyboard and stick on 8 and 16 MB machines. The largest contiguous allocation granted at `Device_Init` on Windows 3.0 and 3.1 is an owed reading at each memory size. It measures the VMM constraint and does not back DMA. A lower rung admits only a set proven to fit. Check the budgets and locked XMS reservation before the DOS stop. If no rung fits or the reservation fails, use the DOS-internal decline and `/NOVXD` fallback of section 19.2. Exercise allocation failures and partial unwind.

The core-side work for the first build is the shared VxD helper delivery, a reviewable per-core bound and proof for cancellation and stop at this pin, and coverage for host allocation failure and DMA retention. Keep the existing contract where it supplies those guarantees. Fix in the core any path that overruns the proved bound or loses the retention guarantee. Section 6 remains the Windows host's service map.

### 19.4 Requests, disks and input (tasks 7.3 and 7.4)

- The DOS block driver and INT 13h keep the letters and BIOS disk numbers. Forward only the driver's requests through the live V86 entry. Validate the request and buffer ranges before copying. Serialize requests through the worker under question 147's inline critical-section path with interrupts enabled between bounded steps. On timeout cancel and settle ownership before returning or retain an internal bounce buffer until it is safe to free, with no later access to the caller's memory. Section 21.3 gives the limit and what a request that reaches it answers. Unrelated BIOS requests still chain. Exercise DOSMGR, nested calls and a busy request from another VM.
- Strategy, the served INT 13h calls and the CD device's requests forward as
  section 21.1 says. The rest of the INT 2Fh interface keeps the closed answer
  of `rdcu_req_aside` (section 21.7).
- Rebind existing units by identity and preserve the media-change/write protection rules. New media use only letters reserved at DOS INIT. Verify CDS and DPB ownership under SMARTDRV and WfW's 32-bit file access. Use DOS block and INT 13h paths for these USB disks. Native 32-bit disk access is outside this branch.
- Carry `RDCUCD.SYS` and MSCDEX or SHSUCDX through the DOS driver's CD request interface and the V86 entry to the same CD and storage cores. Keep the DOS redirector's letters and unit numbers. Test a data disc read and compare, status and media change with and without a disc, an audio request where supported, and access from Windows and DOS sessions. Test absence, eject and an exit with I/O in progress.
- Send HID keyboard set-1 sequences to VKD for its focus VM after Ready. Preserve ordering and retry only VKD's unaccepted suffix. Read focus changes, lock lights, PS/2 keyboard coexistence and system keys in Windows and in full-screen and windowed DOS sessions.
- Deliver relative motion, buttons, wheel and absolute tablet position through the System VM callback to `RDCUMOUS.DRV` under question 148. Deregister it and invalidate queued deliveries when the driver disables or the VM goes away. Keep the BIOS PS/2 path of question 150. When VMD gives ownership to a DOS session, use the mouse block and INT 33h under question 149. Read windowed ownership separately from full screen and check that a DOS event handler runs only in its own live VM. Any shared state limit must be recorded if the guest shows the provider needs per-VM instancing before that case can be offered.

### 19.5 The two switches (task 7.5)

| RDCUDOS.SYS line | DOS and real/standard Windows | Enhanced Windows |
|---|---|---|
| Neither switch | DOS serves USB | Publish a startup structure after stopping DOS. Start DOS afresh at exit. |
| /WIN | Keep the resident shell and inventory, reserve storage slots, and leave the controllers untouched by DOS. | Publish eligible candidates without requiring them to have run in DOS. Serve USB in the VxD. Return without starting USB in DOS. |
| /NOVXD | DOS serves USB | Keep the existing DOS stop and restart on the broadcasts. Return the previous startup chain alone. |
| Both | Configuration error before controller access | USB stays off. |

Question 1128 (a) makes the two switches together a configuration error. Decided under the maintainers' standing instruction (delegated): to print the configuration diagnostics even under `/Q` for a malformed `/WINVXD` selector, `/WIN` without a selector, and `/WIN` with `/NOVXD` (question 1128). State the user-visible limit that `/WIN` provides no USB at the DOS prompt before `WIN`, in real or standard mode Windows, or in DOS after exit. The installer writes the selector under section 19.1's clock and stall gate.

Pass the other DOS switches in the hand-over block, including controller exclusions and storage and HID settings. Source those settings once (question 151), and document their interactions, reserved letters and the startup failures from loader rejection (section 19.1) and an invalid hand-over block at `Device_Init` (section 19.2) when the implementation lands.

### 19.6 Branches and exits

| Branch | Tasks and dependency | What it delivers |
|---|---|---|
| A. Host and build | 7.2, after agreement on 7.1 and the shared core helpers | Two host links and import lists, VMM wrappers and executor, pool and clock models, then a no-hardware Prepared milestone. |
| B. Transfer and switches | 7.2 and 7.5, after A fixes the block and service boundary | DOS shell and VxD hand-over, gates and rollback, settings, polling start and stop, and the installer and switch documentation changes for this path. |
| C. Input | 7.3, after B publishes readiness and the entries | VKD, the System VM callback and DOS mouse delivery. Can proceed beside D once those interfaces are fixed. |
| D. Storage and CD | 7.4, after B publishes the V86 entry | DOS mapping, forwarding and device/cache/media rules, CD redirectors and the boot refusal readings. |
| E. Repeated start | 7.9, from A's first control entry | Pre-clear audit and poisoned-data probe, repeated 3.1 and WfW starts. Land the rule with A and finish the guest evidence with B. |
| F. Release coverage | 7.6, after B through E | The supported version matrix and failure/recovery readings, linked from the roadmap. Resolve the clock, memory and DOS-box boundaries before claiming a release works. |

Build the work of tasks 7.2 and 7.3 only in host models and in emulator images behind a test-only flag (question 1127, maintainers: agreed to the test-only gate). The code of both is in the normal Windows 3.1x image, so that what the guest readings read is what is released; the closed gate of section 20.9 keeps production admission closed: Setup installs no such image and the settings file selects none. For each branch, host tests run before guest readings. Add a separate reading task for each outstanding guest reading listed in sections 14 (E2 to E10) and 19.7 as required by the roadmap rules. Sound, cameras, serial, NVMe, Thunderbolt and Windows 95 take their own phases or tasks.

### 19.6.1 Branch A's first step

Build two static VxDs, with the same DDB name and id and the SDK stamp
`030Ah` from section 2.2. The 3.0 target takes VMM `0300h`; the 3.1x
target takes `030Ah` and `030Bh` (3.10 and 3.11). A loader rejection
precedes the callbacks. A loaded image that sees a version outside its
target stays Off and returns success to VMM so Windows can continue.

`Sys_Critical_Init` dispatches on the message and clears the state word,
the entire uninitialized area in this step, before any state access.
The control sequence marker has file-backed initial data. Once admitted
by that clear, `Device_Init` queries the version once per startup. A
match sets Prepared for this milestone only. There is no startup block
access, controller ownership, or worker or callback publication.
`Init_Complete` leaves the state alone. `System_Exit` and
`Sys_VM_Terminate` return it to Off and close the initialization gate.
The message values follow the control-message definitions in the 3.1
DDK's `VMM.INC`, including `Sys_VM_Terminate` (`04h`).

#### New assembly

`src/win386/rdcuent.asm` uses WINUSB 1.2's static DDB layout, control
entry and VMM version wrapper from `vxd/vxdent.asm` at `931b07f`, by
`scripts/arrival/enh-ranges.json`. The DDB uses this driver's identity, draft version 0.1
and init order. The control entry passes just EAX (the message) to the
shared C dispatch, preserves the incoming registers, and clears carry
on return. The API and service table pointers are zero until their
implementations arrive. The wrapper keeps WINUSB's AX result convention
and encodes the sole VMM service directly. The hardware control and
startup paths of WINUSB's `vxd_control` do not arrive in this step.

### 19.6.2 Branch A's second step

Link the pinned shared VxD pump and work-stack switch. The enhanced-mode
adapter supplies the raw system clock and schedules each controller's work
and deferred entries using the periods from its start result. A wake
remains pending if it arrives during a pass. Cancellation makes that
controller's parked frame ready and requires an idle result observed
under cancellation before work settles. Each controller uses a resident
stack sized at attach, so other controllers can run while a wait is
parked. The power gate spans each parked pass. The 10 ms heartbeat
drives the pump, with one one-shot timeout for the earliest earlier
work or deferred deadline. Waits yield at the 2 ms slice's checkpoints
with interrupts enabled and the contract locks released.

The existing model separates the heap and DMA reservations. Its 3,840 KB
DOS input uses 1,536 KB of heap and 2,304 KB of DMA. Its lower candidate
uses 448 KB of heap and 816 KB of DMA for the bare single-xHCI trace.
These are model inputs. The amended allocator and the measured rungs
are specified in sections 6.3 and 19.3. The model injects a failure at
each reservation step and checks partial unwind, DMA retention and page
reuse. The XMS DMA reservation stays locked whenever the exit proof is
missing (section 19.2).

The no-hardware link initializes the helpers after the version gate.
It publishes no Ready state, arms no timeout and creates no controller.
The Windows 3.0 clock path of that link used Get_System_Time only; section
6.2 gives the clock that serves controllers. Its model checks
the 100-count probe and the rounded stall minimum. The 3.1x source
extends VTD_Get_Real_Time across low-word wraps, with backsteps filtered,
and carries the fraction when converting to milliseconds and clock
units. Loader, VMM allocation and IRQ-off clock readings remain owed.

#### New assembly

The Win386 VMM bridge passes register arguments for the timer and global
event services and adapts the allocation services' stack arguments and
EAX/EDX results. Its three callback entries preserve registers and pass
the VM handle and client register pointer to the shared pump. The
critical initialization path clears the full linked BSS before entering
the C dispatcher, including the shared helper state. Service numbers
follow the kit tables in section 6.10 and the shared helper service
inventory. The work-stack switch is linked from rdc-usb-core at the pin, including
its use for each controller's stack. The assembly markers bound the
BSS, and the build checks the markers against the linker map.

### 19.7 Tests

**Host models.** Model the chain and refusal flags, generation and size checks, Off/Prepared/Ready and shutdown transitions, version and service dispatch, each eligible/foreign/changed PCI function, wait and wake ordering (including clock wrap and cancellation while parked), pool boundaries and unwind, and the lifetime of forwarded requests and VM input callbacks. Assert the exact teardown sequence and the ownership of every DMA allocation on a normal stop, failed start and failed halt. Link each built image against its matching import allowlist, check driver headers and reject runtime imports. Test the four switch rows and reserve, remove, rebind and replace storage units, including the first stale write.

**Altered copies.** In scratch copies of the project's own sources or test models, omit the clear, move a state read before it, swap image target, accept an old generation, loosen PCI eligibility, skip the DOS gate, free a retained page, lose a wake, drop the not-ready reply or forward an out-of-range V86 buffer. Each check must fail for its intended reason. Use test instrumentation to inject a stuck halt, false register read, clock that stalls with interrupts masked, lost callback, and allocation failure at each start step. Keep guest poison and fault hooks out of production builds.

**Guest readings.** Use the test-only flag for tasks 7.2 and 7.3. Read DI at `1605h` before enabling the DOS version check. Read the small UHCI and OHCI sets and the largest contiguous grant at `Device_Init` on 8 and 16 MB configurations under Windows 3.0 and 3.1 (section 19.3). A PC with 4 MB is not served: the DOS core's least pool is 3,840 KB, so the reading there is a clean refusal, where the driver says that there is not enough extended memory and does not load, and DOS and Windows start as without it. Under HIMEM alone and under EMM386, read the XMS lock and passed base, normal `1606h` release, and the locked block and USB off when neither a halt nor a fence can be verified. Read refusal before the DOS stop separately from a failed preflight followed by the `/NOVXD` stop, prior chain alone and ordinary DOS restart at `1606h`. Check that `/WIN` leaves USB off on that fallback. Read a valid VxD decline followed by a DOS restart at `1606h`. Check the three configuration diagnostics with `/Q`. Use overlays and record the DOS, VMM and build version, both dependency pins, controller type, devices, command, logs and observed result. Start with Windows 3.1, then Windows 3.0 and Windows for Workgroups 3.11, and include 3.11 if supported as a separate release. Read UHCI, OHCI, EHCI (including a companion group) and xHCI, with a hub and at least keyboard and storage. Cover real/standard-mode broadcasts, no DOS partner, incompatible or missing image, startup abort, controller exclusion, /WIN, /NOVXD, USB boot refusal, DOS boxes, disk reads and writes, CD data reads, media changes, both cache paths, normal exit and return to DOS. Read stop during enumeration, during I/O and just after start, plus a failed DMA fence in an instrumented guest. Compare the stop, owner and restart traces at both sides of the broadcasts. For 7.9 run WIN twice in one DOS boot on 3.1 and WfW 3.11, once with the test variant that fills the uninitialized area at exit, checks the pattern at the next entry without dereferencing it and logs the observation after the clear. Read USB served on a 486-class guest without a time stamp counter (question 1328) and log the longest runnable event gap and IRQ-off interval. Mark emulator readings as such and label single readings. Section 14's earlier rows remain the basis for individual observations.

### 19.8 Branch B work plan

The DOS shell reserves the VxD's memory from XMS at an accepted 1605h for the
Windows 3.1x image alone, before it stops anything, in real mode and under a
VCPI server such as EMM386 alike. A refusal leaves Windows without an offer, and
so does too little free memory, which is weighed first (section 22.7).

The controllers and the VxD use the block by the address XMS gives for the lock,
which a memory manager may make another than the physical one, so it is proved
each time (question 1183). The shell writes a mark in each 4 KB page of the block
through its handle (function `0Bh`): the page's address by the lock, and in its
low 12 bits the BIOS tick count's. The DOS core then reads each page by that
address through its own page tables, whose entries are physical, and compares. The
same is done once more with the marks' low bit turned, so that marks an earlier
start left in memory that now belongs to another program cannot pass. One
page without its mark declines the hand-over as above. The shell writes through
the handle and the core only reads, so that a wrong address costs no other
program its memory. The same proof runs without a memory manager.

The shell saves and restores
`apm_noxms` around each XMS allocation, lock, unlock and free call so an
interrupt-time request cannot reenter HIMEM through the A20 path. The 3.1x VxD
maps that memory and the tables with `_MapPhysToLinear` during `Device_Init`.

The private block is packed little-endian. The definitions are in
`src/include/rdcuho.h` and `src/include/rdcuho.inc`, whose sizes and offsets the
build compares. Far pointers are offset16 followed by segment16. Reserved bytes
and unused rows are zero. No field contains a host pointer or a live core
handle. Layout 8 has two parts. The resident block has 168 bytes:

| Offset | Field | Bytes |
|---|---|---|
| 0 | Header: signature ASCII `RDHO` (4), block size (2), layout version (2), generation (4), DOS state (1: 0 revoked, 1 offered), target (1: 1 for 3.0, 2 for 3.1x), INIT's ownership switches (1), reserved (1), `RDCU_CONTRACT_VERSION` (4), package ID (32), mouse far pointer (4) and byte size (2), PCI, unit and BIOS counts (1 each), PCI mechanism (1), last PCI bus (1), reserved (1) | 64 |
| 64 | The tables' physical address and byte count (4 each) | 8 |
| 72 | The VxD's memory in XMS: physical address, aligned to 4 KB, and byte count (4 each) | 8 |
| 80 | Resident segment and resident byte count (2 each) | 4 |
| 84 | Eligible rows: bit N set where Windows may start PCI row N (2), reserved (2) | 4 |
| 88 | The VxD's result: echoed generation (4), phase (1), terminal answer (1), reserved (2), V86 entry (4, far pointer or zero), reason (4), 16 PCI row states (4 each) | 80 |

The tables are static data of the DOS image, in the locked XMS block the image
runs in, which Windows leaves alone. The image fills the rows before the stop,
and after it classifies the controllers, sets the eligible rows in the block,
stamps the tables with the offer's generation and gives their physical address.
At contract 0.47's twelve settings they have 2208 bytes:

| Offset | Field | Bytes |
|---|---|---|
| 0 | Signature ASCII `RDHT` (4), size (2), layout version (2), the offer's generation (4), reserved (4) | 16 |
| 16 | PCI inventory (16 rows of 48): BDF (2, bus << 8, device << 3, function), type (1: 0 UHCI, 1 OHCI, 2 EHCI, 3 xHCI), disposition (1: 0 excluded, 1 released, 2 left off, 3 /WIN candidate), vendor and device (2 each), class, subclass, interface and revision (1 each), raw BAR0 through BAR5 (4 each), subsystem vendor and device (2 each), IRQ line and owner (1 each, zero: section 22.11), reserved (6) | 768 |
| 784 | Settings: DOS option words as exported to the image (4 each), ownership switches (4), effective pointer speed (2), log level (1), slot request (1), core setting table version and count (2 each), a row for each core setting (12 each, ID, value and state as 4 each), the DOS linear address of the sound bridge's block, 0 for none (4; record 0035, section 14.7), reserved (8). Row states are 0 applicable, 1 unknown to this version, 2 excluded by a type switch | 176 |
| 960 | DOS units (16 rows of 44, in DOS unit order): letter (1, 0 = A:), type, state and partition (1 each), disk identity key and key2 (4 each), start LBA (8, in 512-byte sectors), sector count (4, same units), volume serial (4), media generation (1), reserved (3), CRC-32 of the disk's first 512 bytes (4, 0 not known), the disk's place: controller and root port (4: BDF << 8, port; 0 not known) and hub ports (4: four bits each, the disk's own lowest) | 704 |
| 1664 | Served BIOS disks (8 rows of 36): BIOS drive number (1), state (1), cylinders, heads and sectors per track (2 each, counts), disk identity key and key2 (4 each), capacity (8, in 512-byte sectors), CRC-32 and place as above (4, 4 and 4) | 288 |
| 1952 | The drives of the CD device's units (8 rows of 20, in unit order): present (1), reserved (3), drive identity key and key2 (4 each), place as above (4 and 4). A unit with no drive is all zero | 160 |
| 2112 | The stopped places (8 rows of 12, section 24.4): port and route (4 each, port 0 a free row), a bit for each slot the stop was applied to (2), seen on this side (1), stopped on this side (1) | 96 |

At `Device_Init` the VxD maps the tables, copies them once and maps nothing
of them afterwards. It checks the byte count, the signature, size, layout
version, generation and every row, and that the rows it may start are the
block's eligible rows. Anything else leaves the VxD Off with the block as it
was, and DOS keeps USB off at `1606h`.

The DOS shell keeps the 32-bit active generation (`ho_active`) outside the
block in resident memory.

The build embeds the same 32-byte SHA-256 package ID in DOS and both VxDs, computed once from the package input manifest (source contents, dependency pins and build variant). Match it and the contract exactly. DOS allocates a nonzero generation once per offer and retires it at exit, including an aborted start. Skip zero on increment. DOS clears the result and puts its current generation there before setting Offered.

The result area describes published offers. DOS keeps preflight declines in its internal state. Result phases are 0 Pending (DOS initialized), 1 Declined before hardware access, 2 Prepared, 3 Running, 4 Exit reported. Row states are 0 untouched, 1 Starting, 2 Running, 3 released cleanly, 4 failed with DMA fenced, 5 failed without a proven fence. Write Starting before the first hardware write. Publish the V86 entry only with Running, and clear it before draining at exit. Write the final row states before publishing Exit reported.

**DOS shell.** Parse `/WIN`, `/NOVXD` and the draft `/WINVXD:30` or `/WINVXD:31` selector in `src/dos/rdcuinit.inc` (`rdcu_switches`). Validate in `src/dos/rdcudos.asm` INIT before controller access. Under question 1126 (a), `/WINVXD:30` selects `RDCUW30.386` and `/WINVXD:31` selects `RDCUENH.386`. Setup writes `/WINVXD:31` until the Windows 3.0 clock and stall readings pass (section 19.1). Use separate launch configurations for separate Windows targets. The draft switch follows the unprefixed DOS switch convention in `docs/names.md`. Without a selector the shell keeps the existing stop/return path. Requesting /WIN requires a selector and a hand-over block in conventional memory.

Print the diagnostics from section 19.5 even with `/Q`. Under question 1128 (a), /WIN with /NOVXD leaves USB off before any controller access. /NOVXD alone preserves the existing DOS stop/restart, returning the old startup chain. /WIN alone reserves DOS slots and gathers eligibility by read-only PCI inventory, then offers candidates at enhanced start and leaves USB off on DOS return. With a selector and neither switch, DOS serves USB before and after WIN. With /WIN the DOS prompt and real and standard mode Windows have no USB service.

In `src/dos/rdcures.inc`, `rdcu_int2f` calls the chain first for both broadcasts. At 1605h preserve the standard-mode and CX refusal tests and the prior ES:BX. Keep `src/dos/rdcuwin.inc`'s `rdcu_ho_refuse` and check that the loader and selected image are readable during transfer. Refuse overflow before publishing an offer. Apply the guest gate on DI from section 19.1. Before the DOS stop, check the measured pool budget and allocate and lock the separate XMS block. On a failed preflight, record the decline in DOS-internal state and take the `/NOVXD` stop and return path of section 19.2. Return the prior ES:BX alone without publishing an offer. Extend `rdcu_ho_give` to snapshot units and PCI identities before stop, close the DOS gate, flush, stop or fence DMA, return firmware ownership as required and publish only after the DOS stop. Keep the existing RTC and APM broadcast paths.

For a published offer, return ES:BX to the resident 18-byte SIS from section 4.2 (DDK `INT2FAPI.INC`): version bytes 3,0, prior ES:BX link at 2, ASCIZ image path beside the DOS driver at 6, hand-over far pointer at 10, instance-list pointer at 14 (zero). Preserve the earlier chain on refusals and on duplicate starts. Use the image's existing discovery, settings and stop paths to supply the snapshot. Keep an independent resident copy of the active generation and DOS eligibility.

**VxD.** In `src/win386/rdcuent.asm`, forward EDX at `Sys_Critical_Init` after clearing BSS. In `src/vxd/rdcuvxd.c` at `Device_Init`, validate the image target and VMM version, the far pointer and resident range, then exact size, version, package, contract, generation, Offered state, counts, enums, mouse span and initial result. Reject wraps, duplicate BDFs and stale offers before using mappings. Reject an invalid block without writing it. For a valid block that declines admission, publish Declined before hardware access, including on a wrong target. The wrong-target path stays Off and returns success to VMM. Copy input fields to VxD storage before use.

Reserve the VMM heap, and validate and map the offered XMS DMA range before controller access. Give the executor room for the admitted inventory at this check or report Declined. Then recheck PCI identity and BARs of released rows and /WIN candidates only and map register windows before Prepared. At Init_Complete arm polling and start afresh on the worker. Publish Running and admission only after startup. The stop runs at Sys_VM_Terminate as section 22.1 says, and a failed start or stop ends in the fence of section 22.3. Keep the XMS block reserved through VMM exit under section 6.3.

At real-mode 1606h, `rdcu_int2f` preserves the BIOS request-count reset and RTC return. For a DOS-internal decline, take the ordinary `/NOVXD` fresh-start path, with `/WIN` leaving USB off. For a published offer, DOS unlocks and frees the XMS block only with the proof in section 6.3. Otherwise it keeps the block locked and USB off. With `/WIN`, a Pending or stale result leaves the DOS hand-over gate closed, so a second enhanced-mode startup request receives `CX=1` from the DOS driver at 1605h. After the chain and the existing mode and `win_on` checks, preserve the DOS check of nonzero `ho_active` against both header and result generations, Offered state and the phase and payload checks. Keep the Prepared or Declined untouched-payload check, and require the per-controller hand-back proof for a live offer. DOS alone consumes and clears `ho_active` and revokes the offer after validation, including on refusal, before any allowed `rdcu_ho_take` restart. The no-offer branch is for a genuinely absent offer. Restart a DOS-eligible row only when a trustworthy outcome confirms it was untouched or released cleanly. Pending alone cannot distinguish a loader abort from an invalid block. Keep affected controllers off unless a loader outcome independently proves no VxD entry. Treat stale results, missing final results after Starting and either fence-failure state as unsafe. Keep the existing owed-start retry before reopening DOS admission. Retry pending XMS cleanup only at the real-mode 1605h and 1606h broadcasts, outside interrupt-time calls and the driver's multiplex entry. Ignore late callbacks.

**Host checks.** Exercise exact offsets, SIS chain and refusals, both target images, all four switch rows, controller and unit snapshots, generation rollover and replay, bad counts/length/ranges, package mismatch, changed PCI identity or BARs, and loader abort versus invalid block. Check that Ready precedes writes, Starting precedes access, the gate stays closed in V86, forwarding is revoked before restart, and failed start/stop and DMA retention unwind in order. Require altered copies that drop the chain link, accept stale or short blocks, skip the DOS gate, admit a changed BDF, write before Starting, or restart an unsafe row to fail their matching assertions. Exercise valid, missing, stale and unsafe hand-back outcomes followed by a duplicate `1606h`.

**DOS emulator offer reading.** The test-only `RDCU_TEST_HO19` image
writes the classified offer to the driver's log and port E9h during 1605h.
The trace includes PCI identity and raw BARs, the complete settings table
and the snapshot counts. In the recorded DOS emulator readings a private
test bit under /WIN left only xHCI unstarted to exercise candidate
classification. The production /WIN path below replaces that test bit.
The halt fixture uses /NOXHCI to select
an injected loss of EHCI halt proof after the actual stop, keeping the
function fenced and its DMA allocations retained. WINSIM's diagnostic
variant reads PCI configuration before 1605h and supplies a simulated
Prepared result for the returned generation before 1606h. The ordinary
shell, core and WINSIM paths are independent of these fixtures.

The media fixture adds RDCU_TEST_HO20 to the HO19 diagnostic build.
It gives the companion a root-relative path while loading the driver and
core from the IDE disk as before. DOS selects the current drive before
WINSIM runs. The served leg mounts a FAT16 stick on the mixed rig's xHCI
port after DOS boots, uses the letter reported by the block driver and
copies the image to IDE before and after the refusal. The clear leg keeps
the IDE drive current and copies the image before starting. The rig
checks the copied bytes against the staged file. WINSIM does not load
the VxD; it supplies a synthetic prior startup record and simulates
Prepared on acceptance as in the released leg. The test shell logs the
pointer returned by the prior INT 2Fh handler so the served leg can check
it against the pointer returned on refusal.

#### New assembly

The first transfer step adds the resident SIS, path and block, with an
independent nonzero sequence counter and active generation. INT 2Fh links
the previous SIS after the existing stop succeeds, and revokes the block
before the existing return path. The compatibility path does not publish
a SIS. INIT checks the ownership switches before controller discovery.
The VxD entry passes EDX after the BSS clear. Its System VM wrapper uses
Get_Sys_VM_Handle and CB_High_Linear (04h), as defined in the 3.0 and
3.1 DDK VMM.INC, to address the conventional-memory exchange.
The wrapper distinguishes an unavailable VM handle from a zero linear base.
Both broadcasts save the incoming mode word across the chain. An
unconfirmed stop refuses the start through CX and keeps DOS admission
closed if the stop was attempted. A revoked offer clears the result's
generation and V86 entry as well as the header and forwarding entry. It leaves
the result's phase, by which DOS tells that Windows ended its start before the
VxD came to its own, and says so (section 22.7). A malformed
selector invalidates INIT even when another selector follows it.

The first transfer step published the header and DOS settings. The mouse
descriptor, pre-stop snapshots, media check and /WIN behavior are described below.
Prepared records that the no-hardware VxD validated the offer. At 1606h
Prepared or an untouched Declined result in the active generation permits
the existing full DOS restart. A missing or damaged result keeps the DOS
gate closed.

**Boot and companion media slice.** Keep the BIOS 80h boot guard in
`rdcu_ho_refuse`. For a selected image, resolve the drive of the resident
INIT path at 1605h. Use its explicit DOS drive letter, or INT 21h AH=19h
for a relative path so the check uses the same current drive as the
loader. A companion path with no identifiable DOS letter refuses the offer.

Read the current PSP with INT 21h AH=62h and its environment segment at
PSP:2Ch before disabling interrupts for the media check. In the DOS 3+
environment format, the double zero and a nonzero count word precede the
program's full path. Use its explicit drive letter if the path is rooted,
nonempty and terminated within the allocated environment block. Bound the
scan by the preceding DOS memory control block in conventional memory.
The PSP gives a segment without a length, so use the block's M/Z type
at offset 0, allocated owner at offset 1 and paragraph count at offset 3.
A missing, unreadable or malformed environment or path, including a UNC
path, supplies no loader drive and by itself permits startup. The current
PSP is expected to be the Windows loader's at 1605h. The guest readings
must establish which program the PSP and path actually identify.

With interrupts off, timer action 15 checks each identified drive against
the current DOS unit range from `rdcu_api_units`, with the zero-based drive
in bits 8 to 31. Include reserved letters and the BIOS partition letters
known from INIT where the image still serves the corresponding BIOS disk.
Result 70 clears the check and 71 identifies a driver-served letter. An
unavailable companion check also refuses. Keep interrupts off through the
existing snapshot and gate closure on success. A media refusal sets CX
through the existing broadcast path, logs the reason at E9h and displays
it through INT 21h AH=09h as the boot guard does. It preserves the earlier
ES:BX, open DOS gate, running controllers and RTC.

The drive comparison cannot identify drive aliases or CD redirector letters.
When `nmounted` is FFh, the BIOS partition check lets non-unit letters
through. This is always the case on FreeDOS and can occur on MS-DOS with
more than 16 BIOS drive data tables or an unmatched drive. The block layer
uses FFh to select its partition fallback. Preserving a partial list for
handover would require keeping its count separately.
The PSP path identifies a program only. It cannot establish the location of
the Windows directory when that differs from the loader's directory, or
the independent paths the loader will open. Keep the section 19.2
requirement to place all loader files on independently readable media.
File existence and loader acceptance remain section 19.1 cases.
The compatibility path still runs the BIOS boot guard.

Host checks cover the unit range, reserved units, explicit and relative
companion paths, served and clear loader drives, unusable environment
paths, the BIOS boot guard, both diagnostics and refusal before gate
closure or stop, including altered copies. On Windows 3.0, Windows 3.1
and Windows for Workgroups 3.11, read which PSP and loader path DOS returns
at 1605h. Boot DOS from independently readable media and read the refusal,
both diagnostics and continued DOS I/O with the companion on a driver
unit, then with the loader on a driver unit and the companion on
independently readable media. Repeat with both paths on independently
readable media and confirm startup. Read the USB boot guard separately.
These guest readings are owed.

**Mouse block slice.** After the stop, DOS publishes the far address of
its resident mouse block from `mq_flags` through `mb_absy`, with its
16-byte size, before marking the new generation Offered. Revocation
clears the descriptor. Both VxDs require the exact size, an unwrapped
16-bit span in conventional memory and no physical overlap with the
hand-over block. They validate the descriptor without accessing the
mailbox. The DOS build checks the resident span at assembly time, and
the layout model compares the size in the C and NASM headers. The DOS
broadcast model checks the descriptor on successive offers and its removal
at exit, with DS and the previous ES distinct from CS. Altered copies
that publish either of those segment registers fail the segment check.
The VxD model checks malformed spans
and expects the block to stay unchanged on rejection.

**DOS unit snapshot slice.** For a selected image, `rdcu_ho_give` asks
the image's private timer entry for the DOS unit snapshot before closing the
gate and entering the APM stop path. The assembly call packs the resident
block's linear address above the timer argument byte. The image answers
synchronously with interrupts off, without running the poll or worker. It
copies the table exposed by `rdcu_api_units` in DOS unit order, including
reserved slots and the last identities of absent media. The table already
uses 512-byte sectors. The start's upper byte is extended into the high
dword. The image refuses a count beyond the table or a letter past Z: and
clears unused rows on each successful capture. A capture failure preserves
the earlier startup chain and refuses the start before the DOS stop. The DOS
shell publishes the snapshot with the generation after a successful stop.

Both targets validate the count, consecutive letters, types, LBA ranges,
reserved bytes and unused rows before Prepared. They leave disk rebinding
and request forwarding to Branch D. The host checks exercise both mapped
and reserved rows, an altered capture failure and the offer validation.
The Windows 3.1 comparison of the offer with the DOS mapping and the DOS
volume read after exit are owed.

**Served BIOS disk snapshot slice.** The same pre-stop timer call captures
live INT 13h disks in ascending BIOS drive order. A row contains the BIOS
number, the served state, both storage identity keys, the shell's INT 13h
AH=08h geometry from `cb->biosgeom`, and the 64-bit count of 512-byte sectors
from the resident capacity fields. INIT fills those fields from INT 13h
AH=48h when available and uses the CHS fallback otherwise. BIOS-owned
numbers and numbers reserved by DOS for an ambiguous or departed disk have
no row. Slots past the count are zeroed. A count beyond the bounds or a
served row with invalid geometry or zero capacity refuses Windows before
the stop. The timed call returns a reason to the DOS shell, which writes
a distinct E9h line for an oversized table, out-of-range geometry, zero
heads with nonzero cylinders or sectors per track, or zero capacity. A
failed APM stop has its own E9h line.

Both VxDs check the count, number range and order, served state, geometry
bounds, nonzero capacity and zero tail before Prepared. Zero heads are
allowed only when cylinders and sectors per track are both zero. The
shell stores DH plus one in a byte, so a BIOS maximum head number of FFh
can produce zero even when the rest of the geometry is present. The host
models check the refusal reasons and shell diagnostics, sparse and full
tables, reserved or absent disks, and both VxDs' geometry checks. Altered
copies that lose a diagnostic, accept zero heads with other geometry, or
accept duplicate BIOS drive numbers fail. The guest comparison with INT 13h
before and after Windows is owed.

The published DOS unit and BIOS disk rows are a pre-stop view. Polls can
run during the APM stop, and a departure or media change in that window
can leave the rows one media generation stale when published. Branch D
must treat them as pre-stop observations and revalidate the device and
medium before rebinding or forwarding requests.

**DOS PCI inventory slice.** The same pre-stop timer action shares the
USB host function walk and configuration reads of `rdcu_api_hcs`. It
uses the last bus and mechanism #1 availability saved from the PCI BIOS.
The header records mechanism 1 and the last bus when available, or 0
for both when unavailable. The scan retains BDF, controller type, both
identity pairs, class, subclass, interface and revision. The six BAR
dwords are copied as read, including attributes and the upper dword of
a 64-bit BAR. The registers follow the PCI Local Bus Specification 3.0,
sections 6.1 and 6.2.5.1. Capture initializes every disposition to
`RDHO_EXCLUDED`.
The array is cleared before capture. Overflow, a repeated BDF, a
type/class disagreement or a row without mechanism #1 refuses the offer
before the stop.

Amended: the walk and the block's last bus go up to the later bus the hot plug reached, where one was; a full table then leaves out the rows past the PCI BIOS's last bus and keeps the offer.

Both VxDs check the bounded count, zero tail, unique BDFs, class and
type, reserved bytes, disposition range, and mechanism and last bus
before Prepared. Host models cover raw configuration values, a full
table and refusal paths, and altered copies exercise the snapshot and
validation checks. The comparison with PCI configuration in a
mixed-controller guest is owed.

**DOS PCI disposition slice.** After `apm_stop_body` succeeds, the DOS
shell calls the private timer entry again with interrupts off and the
handover pass still set. The new action uses the same linear-address
encoding as capture. It classifies the captured rows before the shell
publishes Offered. If a start is already owed (`ho_owed` is set), the
shell skips the call so the timer entry cannot start the controllers
before classification. On an owed start or a failed classification, the
shell logs the reason to E9h, preserves the startup chain, and refuses
Windows. With the stop and hand-back complete, DOS admission reopens
with a start owed before the next admitted call.

The image uses `rdcu_hc_why`, the captured BARs and the DOS controller
records, with no fresh PCI reads. Switch, driver and boot exclusions,
unusable windows and unserved rows stay excluded. An eligible /WIN row
without a DOS start is a candidate. DOS publishes a release when the row
matches a stopped controller, the stop did not take the global fence path, no DMA was kept and the
firmware return succeeded or found nothing owed. The firmware outcome is
cleared at the next start. A failed start, stuck or incomplete stop,
retained DMA, or missing or unsuccessful firmware return leaves the row
off. A controller left by RDCUBOOT.BIN because its halt was not proven
(`RDCU_HW_LOADER`) is left off if its type is enabled. The type switch
takes precedence and excludes a switched-off type. The stop result alone
can include a fence, and a stopped record alone can include an unproven
halt. An unrecorded firmware return gives no release proof. The captured
PCI identity cannot identify a replacement with the same tuple. Rechecking
the live PCI function is a later slice.

Both VxDs validate the disposition range and consider only released rows
and candidates eligible. Before Prepared they reject an eligible row
whose type is disabled by the offered settings, or a candidate without
/WIN ownership. Hardware admission stays closed in this slice. Host
models exercise the four dispositions, including an unproven loader halt
with its type enabled and switched off, and a failed halt from the
controller model. Altered copies cover the DOS ordering and refusal
checks, including the owed-start guard, and the VxD validation checks. The owed 1605h guest legs for the PCI inventory and
disposition slices (4 and 5) will read the default image's 4K INIT buffer
path. The cited r5 guest legs ran the 16K path.

**Ordered core settings slice.** The pre-stop timed snapshot captures the
current DOS option words, log level, pointer speed and slot request. It
exports the ordered IDs and effective values supplied by
`rdcu_svc_settings` to `RdcuCtlStart`, including defaults, and stamps the
table version. The table holds exactly `RDCU_SET_COUNT` rows. The build
checks the NASM count against the selected core header and the Win386
host model compares sizes and offsets between C and NASM. The host
models check a full table and reject a different table version or count.
The DOS fixture also rejects an oversized synthetic table.
The ownership word carries /WIN, /MULTITT and /IRQ. /IRQ is a startup
request outside the core settings table.

The xHCI timeout, SuperSpeed hub and Extended TBC rows follow /NOXHCI.
The ISO queue duration is supplied by the DOS host and carried with
its other effective settings. On EHCI, setting 9 sizes the queue of
high-speed pipes alone. The OHCI packet
budget follows /NOOHCI, and the AMD SMBus revision and `RdcUsbMaxPciBus`
follow /NOEHCI. `RdcUsbMaxPciBus` is the last bus the EHCI core searches
for the AMD SMBus function. The type switches mark these rows excluded
even when the inventory contains no function of that type. Every
captured PCI function of a switched-off type stays excluded.

Both VxDs check the table version and require exactly `RDCU_SET_COUNT`
rows with each ID equal to its row index before Prepared. They check
states and zero padding. The debug level and multi-TT rows must agree
with the scalar log level and /MULTITT. The last bus of the AMD SMBus
search must agree with the PCI header when mechanism #1 is present.
Prepared starts no hardware. Host models cover timed capture, refusal,
exclusions and validation, including altered copies with short, extra
or misnumbered rows. The slice was not read in a guest.

**Read-only /WIN startup slice.** INIT passes /WIN to the image only
after checking the switch combination, selector and hand-over block
range. If the block is outside conventional memory, INIT prints a
diagnostic even with /Q and refuses before controller access. With a
selector alone, an out-of-range block still uses the DOS stop and
return path. The image uses the ordinary read-only PCI scan and exclusion
plan, then the boot-media guard and controller record builder. It reads the assigned BARs and
leaves PCI configuration data and controller registers untouched. The
configuration mechanism still selects and restores the address at CF8h.
The normal block layer reserves empty slots with the default or /R:n
count and its drive-letter limits. No class, controller, or hot-plug
worker is started. The shell keeps INT 08h for its clock and empty
letter handling and INT 2Fh for the offer. It hooks INT 19h to restore
its vectors before chaining to the warm restart. The stop path checks
/WIN before calling the image because DOS has no controllers to stop.
The shell skips the DOS input, APM, controller interrupt and fast poll
hooks. It refuses the mouse mode call and answers requests to the empty
DOS units with drive not ready. The shell shares this reply with the
nested-request path (record 0002, section 5). It clears the word at +12h
only for the block layer's read (04h), write (08h) and write with verify
(09h), which use that word as the transfer count (rdcublk.c,
blk_dos_request and dos_rw). Media check (01h) uses +0Fh through +12h
for its label pointer, and build BPB (02h) uses +12h for a pointer.
The host model checks the status and the transfer count for all three
transfers, and the untouched payload and guard byte of a 13h-byte
media-check packet, on both refusal paths. An altered copy clears the
word unconditionally and must fail on the media-check guard.

**The disk DOS started from under /WIN.** No controller is started, so no USB
disk can be matched by its sectors, and a controller once started is lost to
the BIOS for good, so none is started to look. Where DOS started from a hard
disk (INT 21h 3305h: C: or later), the first of these that answers decides:

1. `RDCUBOOT` serves drive 80h: INIT refuses with the boot disk diagnostic
   without asking the loader to stop.
2. The BIOS's EDD 3.0 device path names a USB disk on PCI: that controller and
   its group are left to the BIOS, the others offered.
3. The path is whole (key, length, checksum) and names an interface that is not
   USB: as for any disk, below.
4. No USB controller is in the BIOS's use (`rdcubusb.c`, asked of the image by
   INIT's `RDCU_TA_BIOSUSB`): as for any disk, below. In use is a controller
   running or not halted, an OHCI out of reset or with interrupts routed to
   the BIOS, an EHCI or xHCI the BIOS owns, and one whose registers answer all
   ones or cannot be mapped. Nothing is written.
5. Otherwise the disk may be a USB disk, and it cannot be told on which
   controller: INIT refuses with section 4.12's line that the BIOS did not name
   the disk DOS started from (record 0002), on the screen with /Q as well. No
   controller is offered and Windows starts with the BIOS's service.

"As for any disk" is the check that was there before: an unread sector 0 leaves
the controllers to the BIOS (record 0002, section 4.12). A passive proof that
80h is an ATA disk, by the interrupt on line 14 or 15 during a read through the
BIOS, is rejected: the interrupt carries no drive's identity, so that a polling
BIOS, a shared or pending interrupt and a read answered from a cache all give a
wrong answer. Limits: a PC whose BIOS gives no such path and runs a USB
controller, for a USB keyboard for one, is refused though DOS is on an IDE or
SCSI disk, and loading without /WIN is the way to USB in Windows there; a BIOS
that names another interface for a USB disk is believed; a BIOS that stops its
controller between its calls is not seen to use it.

At 1605h, DOS captures the offer and classifies the eligible rows with
unstarted DOS discovery records as candidates, with no APM stop. If
there is no offer under /WIN, the startup log says that no controllers
were started or handed over. The ordinary exclusions and BIOS boot and
media guards still apply. At
1606h the offer is revoked and the gate opens without an immediate or
owed DOS start. 1607h chains. Shutdown takes the no-controller path.
The host models check PCI data writes, controller mappings, empty slot
reservation, INIT refusal for an out-of-range block, input hooks, the
restart hook, the startup chain and the return, including altered copies.
The Windows 3.0 and 3.1 readings of /WIN, /NOVXD, the conflict, and neither
switch are owed, including the candidate offer, DOS suppression and return
with USB off.

For the mixed-controller DOS fixture, test-only assembly logs entry to
the PCI BIOS probe and reports the saved input vectors and enable bytes
at INIT and at the end of the /WIN return. It also traces entry to the
APM runner. The test core traces writes
at the PCI configuration data boundary. WINSIM checks for a null startup
chain when INIT rejects /WIN with /NOVXD. For a candidate offer it keeps
the validated resident block pointer and reads the state, generations
and result phase after 1606h. Both legs record the ordering on port E9h.

**First guest leg.** Use the test-only flag. Stage and preflight overlays for Windows 3.1 on MS-DOS 6.22 and FreeDOS 1.4, each with UHCI, a USB keyboard and a USB stick, and Windows and the VxD on non-USB media. With the 3.1 selector, type and read a known file in DOS, start `WIN` in enhanced mode, observe the VxD acquire and enumerate both devices, then exit Windows normally. Verify the DOS restart by typing and rereading the file. Use independent input to operate Windows until Branch C and use enumeration evidence for the stick until Branch D. Capture 1605h/1606h, generation, owner and stop/start traces for both legs, label each emulator reading, and compare them for overlapping controller access.

### 19.9. Enhanced-mode startup diagnostics

The guest rig adds two controls. W2D keeps /NOVXD and appends a single
device line in the overlay's [386Enh] section to load RDCUENH.386 without
a DOS offer. W3N keeps W3's Windows 3.0 and 16 MB fixture with /NOVXD
and no RDCU VxD. The rig records the CPU registers and state, physical
startup structure and hand-over bytes, screen and E9 tail before sending
the Windows exit keys. The startup structure is located relative to the
matched resident block using the layout in the staged DOS shell.

New assembly for the diagnostic images emits one E9 line per checkpoint
with an RDCUVXD prefix and a one-byte checkpoint code. S is critical
entry, B and b bracket the BSS clear, and c follows the critical C
dispatch. D is Device_Init entry, V follows the version gate, A follows
the DOS alias lookup before the first block read, and P follows the
Prepared store. The assembly output routine preserves the general
registers and flags and uses no data from BSS. Normal assembly and C
builds omit the markers. The trace build uses the staged package header
and a separate output directory for W1T and W3T.

On a single emulator reading for each VMM target, the trace reached b
during Sys_Critical_Init. No c or D followed. The late CPU snapshots
were in real mode and give no faulting instruction.

In the next trace build, p marks each dispatch after the argument pushes.
The trace-only assembly entry emits E and jumps to the renamed C entry
with the original return address, arguments, registers and flags. The
first C statement emits e after the compiler's prologue. The critical
dispatch still emits c after return. Each Control message that reaches
the return path emits r before the register restore.

The --skip-c option requires --trace. Both diagnostic builds keep the
near call and its fixup. A short jump immediately before the call has
displacement zero for trace and five for skip. The return path uses a local call to read
that displacement relative to the return address to emit k in place of c when critical dispatch was
skipped. Each pair of diagnostic images must have identical sizes and
differ only in the short jump displacement. The normal images omit
the new assembly and C diagnostics and retain their exact import checks.

The entry declares both externs under _LTEXT, so the near C dispatch resolves in
the code object. Declared under _LDATA, NASM framed the call against the data object and
the loader's relocation was not applied at Sys_Critical_Init: Windows 3.0 and 3.1x showed a
black screen, with the last marker before the call (readings F1 and F3 with the call
resolved in the code object reached Program Manager and returned to DOS). The
diagnostic builds are made outside out/.

Check the rig's leg selection, overlay edits, timeout capture and transfer
expectations on the host. Compare default output byte for byte with
the staged images using the same package header. In the guest, compare
the pre-exit captures and the last marker with the two /NOVXD controls.
Capture the first protected-mode exception, including CS:EIP, the
vector and error code, CR2 on a page fault, the segment descriptors,
and the resolved call and BSS addresses.

## How its counts were taken

- Lines of a file: `wc -l` on the file at the commit named in "What was read".
- `usbos.h`'s functions: its function declarations at rdc-usb-core `18a3075`, `git show 18a3075:src/include/usbos.h`, each `Os` name declared with a `(` counted once: `OsAlloc`, `OsFree`, `OsDmaAlloc`, `OsDmaFree`, `OsStallUs`, `OsTimeMs`, `OsSleepMs`, `OsPciRead`, `OsPciWrite`, `OsPciBusMasterOff`, `OsMapMmio`, `OsUnmapMmio`, `OsIn8`, `OsIn16`, `OsIn32`, `OsOut8`, `OsOut16`, `OsOut32`, `OsLock`, `OsUnlock`, `OsEventInit`, `OsEventSet`, `OsEventReset`, `OsEventWait`, `OsWakeWorker`, `OsLogStr`, `OsGetConfig`, `OsNotifyChange`: 28.
- VxD service numbers: the position of each `VMM_Service`, `VTD_Service`, `VPICD_Service`, `VKD_Service` or `VMD_Service` line after its table's `Begin_Service_Table`, counted from 0, in the 3.1 kit's include files named in "What was read"; the 3.00 part, the lines before `VMM.INC`'s comment "END OF 3.00 SERVICE TABLE".

## 20. Release 2 implementation of Phase 7 (DRAFT)

This amendment takes sections 4 to 6 and 19 through the release-2 work. The
386 enhanced-mode driver is one static VxD per target, with fresh controller
and class instances built into it. DOS owns the resident exchange and the
return to real mode. Phase 6 remains the dependency for the mouse driver and
tools. The early work allowed by questions 141 and 551 continues in the host
models and Prepared links. Live enumeration uses the DOS pin after core
4.12 and 4.14 (initial root-port work and the Gone-port re-poll).

### 20.1 What has been built and read, and what remains

| Task | Built or read | Release-2 work |
|---|---|---|
| 7.1 | Sections 4 to 6 and 19 specify the ownership, service map and two images. | Settle this amendment's gates and the dependencies below. |
| 7.2 | Sections 19.6.1 and 19.6.2 built both Prepared links, the VMM wrappers and shared pump. Clock wrap, wake, deferred deadlines, parked cancellation, heap and XMS lifetime have host evidence in `tests/win386`, `docs/testing/win386-pool-model.md` and `docs/testing/win386-xms-model.md`. Sections 19.8 and 19.9 and the roadmap record Windows 3.0/3.1 startup diagnostics on MS-DOS 6.22. W1, W3, W2D, F1 and F3 were single emulator readings and passed 17 checks each after the entry relocation and DOS INIT buffer fixes, with the 16K fixture. The default 4K path through Windows is still owed. | Link the pinned controllers and contract services. Measure the clocks and pools, complete the ownership transfer and prove start, work and shutdown. Read 7.2-R. |
| 7.3 | Section 19.8 publishes and validates the resident mouse block. The VKD, callback, mailbox and absolute-position behaviors have host models in `docs/testing/win386-input-model.md`. | Connect actual HID reports to VKD and the windowed and full-screen pointer paths. Read 7.3-R. |
| 7.4 | Section 19.8 captures and validates DOS unit, INT 13h and PCI rows. `docs/testing/dos-host-handover-offer.md` records six single DOS QEMU readings with WINSIM's simulated Prepared on MS-DOS 6.22 and FreeDOS 1.4, with the 4K diagnostic build. PCI and settings were compared and snapshot counts checked. `docs/testing/dos-host-handover.md` records the older DOS stop and restart under Windows 3.1 and the V86 gate. | Read the actual protected-mode offer and serve disks and CD/DVD across the V86 entry. Read 7.4-R. |
| 7.5 | Section 19.8 builds read-only /WIN discovery and slot reservation, /NOVXD, conflict validation and dispositions. The same WINSIM record reads released, candidate and simulated loss-of-halt legs. | Finish admission, failed preflight and installer selection and read the switch matrix and quiet-mode diagnostics in Windows (7.5-R and 7.2-R). |
| 7.6 | Sections 19.8 and 19.9 build settings capture and validation, BIOS boot and companion/loader media checks, and startup diagnostics. Settings have the WINSIM reading above. | Read the protected-mode settings, media refusals, target matrix and recovery (7.6-R). |
| 7.7, 7.8 | Closed as moot by questions 140 and 550. | No Windows 3.x WINWDM coexistence work. |
| 7.9 | Sections 3 and 19.6.1 clear BSS before C uses state. The linked-image and stale-state host tests include altered copies. Section 19.9's dispatch relocation fix is covered by `tests/win386/entryseg.py`. | Read E4's poisoned second start under 3.1 and WfW 3.11 (7.9-R). |
| 7.10 | Pending. Questions 1115 to 1117 select the common block path, tunnel-only attachment and DOS letters through forwarded DOS calls. | Park 7.10 and 7.10-R outside Phase 7 for release 2. Resume after 3.10 and a separately planned enhanced-mode USB4 host provide the tunnel. Native 32-bit disk access stays later. |

### 20.2 Build, version and service gates (core 8.4, DOS 0.13 and 7.2)

Build from the DOS package's `src/dos/core.commit` (contract 0.47) and
`src/dos/class.commit`. See the [DOS pin record](../testing/dos-pin.md).
The host clock still requires the guest qualification in section 22.8.
Core record 0110 adds UHCI/OHCI `RdcuCtlSuspend` and `RdcuCtlResume`.
The 3.x host uses stop/fence and fresh start across ownership changes and
makes neither power call in release 2.
Release builds take all units from the package's pinned trees. Carry the two
pins, exact contract and same input-manifest package ID in the DOS shell,
DOS image and the two VxDs. Validate the private offer's signature, exact
size/layout, package/contract, generation, bounds and initial result. Record
Starting before the first write and publish the entry only at Running.

Extend `scripts/build-win386.py`, the current Open Watcom 2, NASM and WLINK
entry for `scripts/build.ps1 -Target src` in the Windows build, and keep its
`scripts/build.sh` invocation in step. Factor the DOS contract source selection
used by the two build scripts into a common inventory consumed by the VxD
compile-only check. Use core `src/include`, contract units of `src/common`,
`src/uhci/hcuhci.c`, `src/ohci/hcohci.c`, `src/ehci/hcehci.c` and the
DOS selection of `src/xhci`, including `xhci_adapt_off.c` for the optional
services left off in section 6. Add the DOS `src/adapt` contract binding and
shared `src/common` block, HID and CD glues and the class pin's common,
`src/basic/hid`, `src/basic/storage` and `src/basic/cdrom` units as those
slices land. The build slice compiles the controller and class inventories for both
VxD targets. Under question 1199, the poll slice links them with the Win386
contract services and the shared clock from the completed core 8.5 pin.
Leave `src/usb4` and NVMe outside the release-2 links. Use the existing static LE/VxD entry and full linked BSS clear
in `src/win386`, shared dispatch and host adapter in `src/vxd` and the
repository's runtime-free arithmetic.

From the same core pin build `hostlib/vxd`'s `rdcvexec.c`, `rdcvclk.c`,
`rdcvheap.c`, `rdcvpci.c`, `rdcvlog.c`, `rdcvcom.c` and `rdcvvmm.c`
with `rdcvlib.h`, `rdcvcpu.h` and `RDCV_WIN3`. Assemble `rdcvswt.asm`
and the applicable `rdcvsvc.asm` and `rdcvvtd.asm` thunks. Use one wrapper
per service, with target-specific assembly for VTD and the VMM bridges.
Compile-check `rdcvclk.c` and `rdcvheap.c` for both targets. The
diagnostic 3.1x link uses the helpers' own clock on its ordinary path
(question 1328), and `rdcuvpol.c` hands out the DMA range (section 22.5). Keep the
DOS-owned locked XMS DMA range independent of the VMM heap. Only a
clean stop, or a trusted result proving no access, releases DMA at `1606h`
(section 22.5).

Both links use DDB ID `6D40h` and SDK stamp `030Ah`. DRAFT selector
`/WINVXD:30` chooses `RDCUW30.386` (VMM `0300h` only).
`/WINVXD:31` chooses `RDCUENH.386` (VMM `030Ah` or `030Bh`).
Use `Get_VMM_Version` at `Device_Init`. Wrong target stays Off and lets
Windows continue, with Declined only on a valid offer. Check DI at `1605h`
only after the broadcast reading. Setup writes the 3.1x selector only
after its gate passes and adds 3.0 only after its own gate passes.
Keep the three configuration diagnostics of section 19.5 active under
`/Q`. Their wording and any new user-visible text are DRAFT.

Generate or verify wrapper operands against the public target DDK tables
and core `hostlib/vxd/services.txt`. Check additions in both kits. Extend
`scripts/imports/rdcuw30.386-x86.allow` and
`scripts/imports/rdcuenh.386-x86.allow` with each slice's actual service
calls. `scripts/check-imports.py` and the build's exact allowlist check
must pass for each normal image, with DDB, BSS and code relocation checks.
The 3.0 link must contain zero VTD real-time operands. Check a deliberately
wrong version, a late service in the 3.0 image, and a runtime import.

| Device | Services and reason |
|---|---|
| VMM | `Get_VMM_Version` selects the target. `Get_Sys_VM_Handle` and its high-linear alias address the resident offer. `_PageAllocate`, `_PageFree`, `_MapPhysToLinear` reserve/free the heap and map locked XMS and eligible BARs at admission. `Set_Global_Time_Out`, `Cancel_Time_Out`, `Schedule_Global_Event` and `Cancel_Global_Event` arm and drain the executor. `Get_System_Time` belongs to the earlier 3.0 clock path. The qualified 3.0 image declines under section 22.7. |
| VMM, VM entries | `Allocate_V86_Call_Back` at init provides the DOS forwarding entry, published at Running. `Begin_Critical_Section` and `End_Critical_Section` serialize inline forwarding (question 147). The DDB protected-mode entry via INT 2Fh `1684h` registers the mouse callback. `Call_Priority_VM_Event`, `Save_Client_State`, `Restore_Client_State`, `Set_PM_Exec_Mode`, `Set_V86_Exec_Mode`, `Begin_Nest_Exec`, `Simulate_Far_Call`, `Resume_Exec` and `End_Nest_Exec` deliver in the System VM and preserve its client frame. See section 20.8 for the PM execution gate. |
| VTD | `VTD_Get_Real_Time` on 3.1x. Check `VTD_Get_Version`, measure with `VTD_Get_Interrupt_Period`, and pair `VTD_Begin_Min_Int_Period` with `VTD_End_Min_Int_Period` under question 1189. |
| VPICD | `VPICD_Get_IRQ_Complete_Status` is read by the helpers' clock (section 22.2). For the later IRQ work only: `VPICD_Virtualize_IRQ`, `VPICD_Phys_EOI`, `VPICD_Physically_Mask`, `VPICD_Physically_Unmask` and `VPICD_Force_Default_Behavior` support controller delivery and teardown, subject to the shared-line checks below. |
| VKD and VMD | `VKD_Get_Kbd_Owner` and `VKD_Force_Keys` send set-1 sequences to the focus VM and retry the unaccepted suffix. `VMD_Get_Mouse_Owner` selects the target for motion. The callback and DOS mailbox carry motion, buttons, wheel and absolute position. Read the inherited PS/2 BIOS route of section 8.4, including VMD protected-mode function `100h`, before offering it. |
| V86MMGR, VDD, DOSMGR, others | No direct V86MMGR or VDD service in the first links. Use the VMM VM alias and callback ABI with caller-range validation and copy/bounce buffers. VDD continues to own display virtualization. DOSMGR and WfW 32-bit file access are interoperability readings of the DOS request path. PCI mechanism #1 uses ports with EFLAGS saved and restored. INT 13h and INT 2Fh use the DOS shell's hooks. |

### 20.3 Timing, ownership and /IRQ

The VMM timeout posts one global event, every 10 ms (question 154). A
pump pass gives the worker 2 ms before it yields at the next safe point.
Question 1328 sets the limits: nothing is measured before the driver starts,
no table of processors is kept, and a late event is logged and work goes on
(section 22).

Run `RdcuCtlDeferred` on its due period, kick and deadline, and
`RdcuCtlWork` on its own resident stack at the advertised
`RDCU_STARTED.WorkPeriodMs`, a wake or a parked deadline. `RdcuSvcKick`,
`RdcuSvcWakeWork` and `RdcuSvcDeferAt` record requests even inside a pass.
Under question 147(a), the V86 callback holds the critical section and drives
the same pump as the global event, under the pump's one ownership guard; a
nested entry is refused. Interrupts stay on between steps, and nothing parks
with a contract lock held.

Keep the DOS broadcast order and exclusions of sections 4 and 19.2. A chain or
media refusal leaves DOS running. A decline before the start releases what was
reserved and takes the /NOVXD return path. DOS IRQ and RTC stubs cease
delivery at hand-over (record 0004, sections 5.10 and 17). Every controller is
polled in Windows, with or without /IRQ, in release 1; section 22.4 keeps the
line rules for the later IRQ work. At `1606h` DOS revokes the generation before
it starts eligible controllers afresh with its own /IRQ and /RTC policy.

### 20.4 DOS worktrees in dependency order

Each row is its own rdc-usb-dos wt/ branch. Build the normal targets and
their test variants with Open Watcom 2/NASM. Run the listed models and
require each altered copy to fail its matching assertion in scratch.
The timing table of question 1127 is gone (question 1328). A normal image
opens when its target's guest readings are accepted (section 20.9).

Question 1199 moves the controller links and shared clock to the poll
slice and keeps the local clock pending core 8.5 and record 0115.
Decided under the maintainers' standing
instruction (the words as at question 480): (a), an independent review
agreeing; not the maintainers' own choice.

| Branch and dependency | Build | Host test and altered copy |
|---|---|---|
| `wt/p7-build`, after 7.1, with a pin update as dependencies land | Both Prepared images, exact imports and package ID. Compile the pinned controller and class inventories for both targets. Compile-check the shared clock and heap for both targets. Keep the local clock pending core 8.5 and record 0115, and the local pool pending transfer. 7.2 and 7.9. | `entryseg.py`, `vxdmodel.c`/`vxdalter.py`, `hostmod.c`/`hostalt.py`, core VxD suites and BSS poison. Wrong target, late service, wrong pin, pre-clear read, lost wake and early timeout. |
| `wt/p7-transfer`, after build and the split-pool delivery | DOS shell, both images, shared allocator wired to the split heap/XMS and generation validation, full switch and media paths and Prepared measurements. 7.2 and 7.5. | DOS broadcast models, `enhpoolmodel.c`/`enhpoolalt.py`, `enhxmsmodel.c`/`enhxmsalt.py`. Drop a chain link, accept a stale generation or changed BAR, skip the DOS gate, or release retained XMS. |
| `wt/p7-poll`, after transfer, core 4.12/4.14 and the completed core 0115 pin | Keep question 1199's link order. Replace the local clock with the pinned helpers' ordinary path and section 22's start, stop, fence and page rules. The 3.0 image declines. Live /IRQ belongs to the later IRQ slice. 7.2/7.6. | Section 22.8 plus the controller fixtures for periods, enumeration, start failure, a V86 callback with global events suppressed and a parked worker. Altered copies wait for a global event, start a second worker, access caller storage after timeout, write before Starting, lose root-port deadlines or restart an unsafe BDF. |
| `wt/p7-input`, after poll and agreed HID boundary | VKD, System VM callback and DOS mailbox, `RDCUMOUS.DRV` endpoint. 7.3. | `enhkbmodel.c`/`enhinalt.py`, focus change, callback lifetime and delivery from V86 execution. Retry accepted keys, lose wheel/absolute state, bypass the PM transition or deliver to a retired VM. |
| `wt/p7-storage`, after poll and lower-edge agreement | Shared DOS block/CD body and forwarding for DOS requests, INT 13h and INT 2Fh plus thin `RDCUCD.SYS`. 7.4. | Contract adapter/glue and storage/CD models, request serialization, media identity, high LBA, caches and timeout unwind. Accept an out-of-range buffer, rebind a duplicate letter or touch caller memory after timeout. |
| `wt/p7-irq`, after poll and core delivery agreement | Qualified /IRQ links on exclusive lines only (section 22.4), with 3.0 closed and DOS takeback using the original DOS policy. 1.21-R/core 3.34-2. | Trace with fake VPICD and the DOS IRQ models: switch before handler, credit a poll as IRQ, ACK a foreign dispatch, drop a handler with mask owed, suppress a polling deadline or virtualize a foreign V86/real-mode or unknown-owner line. Check that a foreign VxD sharer leaves the line polled and foreign delivery intact. |
| `wt/p7-release`, after transfer, poll, input, storage and IRQ | Target-specific installer/package gate, no diagnostic hooks in normal links, supported targets backed by the 7.2-R through 7.9-R evidence. | Package/install and rig preflight tests. Pair unlike images, enable an unqualified target, or lose a verification marker and require failure. |
The enhanced NVMe slice is parked outside release 2 (maintainers). Task
7.10 retains common block attachment for tunnel-granted PCI functions,
with DOS forwarding. It needs task 3.10 and a separately planned and
qualified enhanced-mode connection manager and hot-plug host. Release-2
USB input, storage and packaging have no dependency on that work.

#### Transfer diagnostics

The hand-over is the normal shell's and the normal 3.1x image's code.
RDCU_TEST_TRANSFER only adds figures on port E9h, and the diagnostic pair has a
package ID and a locator of its own.

The shell reserves 1,028 KB to offer 1 MB of whole pages. Without the proof of
section 19.8 it declines the reservation before the DOS stop. Failure keeps the
prior chain. The diagnostic shell logs the lock address, the size and the
handle, the release, and the restart at 1606h.

Both VxD links use the pinned split allocator. The 3.1x image takes 128 fixed
heap pages and maps the locked range. It compares the eligible PCI identities
and BARs and maps the register windows. The diagnostic image also tries
contiguous VMM grants up to 16 MB. Its E9h RDHO record holds the contiguous
peak within that bound, the fixed heap pages, the XMS base and its byte count,
in hexadecimal, and DMA OK follows when all is mapped. These sizes still need
the grant and demand readings of section 19.3. Prepared and Declined leave the
result payload untouched. A guest reading of a start that Windows abandons
before `Init_Complete` counts register writes from the DOS hand-over record to
the diagnostic DOS record before the restart on 1606h, and requires none.

The VMM heap is released independently of XMS. DOS consumes the result once.
It releases the reservation for an untouched, generation-matched Prepared or
Declined result, or a safe terminal one (section 22.5). The shell records cleanup
pending when it consumes this proof, finds a held reservation on revoke
with no published offer, or fails to release a reservation when give
refuses the start broadcast. A missing, stale, partial or changed result
leaves XMS locked and keeps the DOS gate closed without scheduling cleanup.

A failed unlock or free leaves cleanup pending. The gate stays closed
after revoke and stays open after give refuses the start broadcast.
Only the 1605h and 1606h broadcasts retry the release, and only
when no DMA XMS operation is in progress. Interrupt-time calls and the
driver's INT 2Fh multiplex entry never retry it. While Windows runs the
standalone retry stands aside: an enhanced-mode start whose free also
fails declines the reservation, so Windows starts without an offer with
cleanup pending, and its 1606h releases the reservation on the exit path
only after it clears the Windows flag, resets the BIOS request count and
revokes, then restarts DOS (step 5 of section 19.2's order).
A successful unlock clears the recorded lock state, so a failed free
is retried by itself. The release works in V86 mode under a VCPI server as in
real mode, since Windows has not started or has ended whenever it is made.
On successful free DOS emits the same free record, clears cleanup pending
and takes the same DOS return path as on first-try success, including
leaving USB off under /WIN. The pending state carries only the permission
from the consumed proof or the absence of a published offer.

Check transient unlock failure, transient free failure after successful
unlock, repeated failure and entry during an XMS call. Check that a multiplex call with cleanup pending makes no XMS
call and does not restart controllers. Fail release of a held reservation
with no published offer, both on refusal and on revoke, and check that a
later broadcast retries it. Check the three broadcasts of a refusal with a
failed free, an enhanced-mode start whose free fails again and an exit whose
free succeeds: the free comes after the Windows flag, the request count and
revoke and before the DOS restart, with no second unlock. Check that an enhanced-mode start can publish
a fresh offer linked to the previous hook after cleanup, and that it
honors an earlier hook's refusal. Check that unverified results never
schedule cleanup and that DOS admission after revoke stays closed until
the free succeeds.

### 20.5 Requests to other repositories

- UHCI interrupt length (core record 0117, section 4.2): the pinned
  `UhciSubmit` in `src/uhci/hcuhci.c` refuses more than eight packets
  (`UHCI_INT_TDS`), although the device advertises a `MaxTransfer` of
  4,096 bytes. The HID core sizes each read for the longest known input
  report on the report-driven paths that use report sizing. An actual HID
  device on one of those paths with a report longer than eight times its
  endpoint packet size has every read refused. Have rdc-usb-core accept
  interrupt transfers up to `MaxTransfer` by building the transfer in
  parts while it is the pipe's only transfer, or by refilling the TD ring
  as packets retire. The core owns this limit and its handling. The
  contract gives the DOS adapter only the device limit, with no
  controller-specific per-pipe limit to split at.

- Core 8.4 and task 3.39: delivered with the core 8.5 pin in the one DOS
  pin (the controller sets and shared helper interface). Extend
  `rdcv_prepare` and `rdcvheap.c` for separate VMM heap and supplied locked XMS DMA without
  changing existing Windows hosts' allocation path. Supply per-controller
  start, cancellation, stop/mask and retention bounds and the pin's
  4.12/4.14 port-work evidence.
Section 22 supersedes the Windows 3.0 live-clock portion of the
historical request below.

Core 0115 settles DOS's raw TSC interval, synchronous guard return,
controller stop with bus mastering disabled, and host hook ownership.
Sections 22.1 through 22.4 and 22.6 state the resulting rules.

The items below were written for the measured timing profile, which
question 1328 replaces with the fixed limits of section 22. They stay as the
history of the core requests and are not requirements of this driver.

- Core task 8.5 supplies the final section 7 contract in the DOS pin
  in `src/dos/core.commit`. The 3.1x observer and its verification of
  distinct IRQ0 passes were specified in section 22 and still
  require qualification in each guest leg.
- The pinned Windows 3.1 and WfW 3.11 legs must cover startup through
  publication, the stop window after primary loss and a normal
  `rdcv_close_admission` through the earliest original hard expiry,
  a refused stop entry with RDCV_ERR_BUSY while the pump guard is held,
  and a halt wait parked on the work stack which completes on the
  witness lower bound. Each leg compares verified IRQ0 services to
  debugcon through the same Irq0Serviced word and records the proved
  Irq0Advance. The Windows 3.0 leg records RDCV_CLOCK_NO_WITNESS before
  controller access.
- Core question 1692, whether USB may restart within the same Windows session after a clock fault, is decided by the maintainers as (a): USB stays off until Windows exits and DOS starts the controllers afresh at 1606h. This interface supplies RecoveryProof as NULL. Any same-session recovery requires a new decision and its own qualification.

> Core tasks 8.5 and 8.4 - elapsed clocks for the Windows 3.x host
>
> Extend the shared VxD clock helper for RdcuSvcClockMs,
> RdcuSvcClockFine and RdcuSvcClockUnits with a calibrated TSC elapsed
> source across interrupt-off spans on Windows 3.0 and 3.1x, including
> timer wrap, backward steps, missed periods and late catch-up. Keep a
> common elapsed epoch, publish resolution and rates, preserve fractional
> conversion and reconcile timer progress without double counting.
> Reconciliation never steps ClockMs backwards. Provide the qualified
> helper interface and commit for the DOS pin. The wait helpers' TSC
> checks do not extend these service clocks.
>
> The contract bounds are as stated in src/include/rdcuhost.h at core
> 0.2.0.0, commit f0a2fe431b16e12c331666d7d5b7b35ffbb803df.
>
> ClockMs: "A monotonic count of milliseconds, 32 bits, wrapping; its
> resolution is stated at start (RDCU_START.ClockResolutionMs), no coarser
> than 16 ms. It advances with interrupts disabled. The difference of
> two readings differs from the real time between them by less than one
> resolution step (0.8; record 0052, section 7.2): it holds for a count
> that floors real time to its step and for one that rounds it to the
> nearest step, and a core's elapsed-time rules rest on it (a difference
> of at least n + step means more than n ms passed)."
>
> ClockUnits: "Elapsed complete units of exactly 2^20 times 100 ns, low
> 32 bits, modulo 2^32. Host-defined epoch stable for a running lifetime;
> advances across sleep and interrupt-off time. Adjustments may move
> either way; unsigned subtraction preserves corrections."
>
> On 3.0, the qualified elapsed TSC is authoritative. Get_System_Time
> loses periods while interrupts are off and can check the TSC rate only
> in windows with verified timer service. On 3.1x, qualified VTD real
> time is authoritative after validated catch-up, with qualified TSC
> progress bridging interrupt-off and catch-up gaps. Check TSC rate
> against timer progress in windows of at least 100 ms with verified
> timer service and no missed periods or pending catch-up. Allow at most
> 0.5% deviation from the calibrated rate, including measurement
> uncertainty, or less if needed to keep the longest unchecked interval
> within the remaining ClockMs error budget. Bound drift between checks.
> On 3.0, require proof that the TSC stays within this bound for the
> running configuration or provide a separately qualified lossless
> elapsed source. Close live admission and stop safely if the rate is
> over tolerance or the unchecked interval cannot be bounded. Resume
> only after qualified recalibration or with a qualified source that
> preserves the running epoch and outstanding deadlines.
>
> Provide per-controller maximum lock/IRQ-off spans for admitted sets,
> calibration tolerances and host tests with altered copies that stall a
> clock past one period, count catch-up twice, expire a timeout early, or
> ignore the rate check and continue at the old TSC rate. Use a fake that
> slows and speeds up the TSC after calibration, including during an
> interrupt-off hold. Require the unchanged path to refuse or recover
> within the clock and minimum-wait bounds, and the altered copy to fail.
> The constant emulator TSC does not exercise this change. Core 0.2.0.0's
> rdcvclk.c records that a speedup can shorten 3.0 stalls. A slowdown on a
> variable-rate TSC would also make the proposed ClockMs run slow.
>
> Qualify against an independent reference using the hold and outcome in
> design record 0010, section 20.3. On no-TSC targets provide a qualified
> elapsed source and minimum-wait/stall proof, or keep live admission
> closed under question 1182(a). Include the required clock/wait
> evidence with the proposed pin.

Question 1328 replaces that condition: a processor without a counter is
served, with the waits of section 6.2.

- Core record 0109 describes the INTx delivery, watchdog, explicit switch
  and source-mask proof carried at the current pin. Core
  3.34-2 and DOS 1.21-R track the Windows 3.x reading. The Windows 95
  reading belongs to its separate batch.
- Function-drivers 1.3: record the DOS agreement for the `rdcuclle.h`,
  `rdcuclsv.h` and `rdcuclen.h` ABI over the pinned controller contract.
  DOS and the VxD supply the host services through `src/adapt`.
  Confirm device/function bind and presentation through `RdcuClCbPresentReport`,
  `RdcuClCbAbsent`/`RdcuClCbAbsentDone`, service/tick, three reset upcalls
  and kept-transfer handling. The class cores call `RdcuClDevControl`,
  `RdcuClPipeOpen`/`RdcuClPipeClose`, `RdcuClXferSubmit`/`RdcuClXferCancel`,
  pipe drain/reset and interface select. Agree completion context and
  exactly-once ownership, detach/reset ordering, and storage retained until
  drain or proved DMA containment. Provide joint adapter, HID, storage and
  CD tests with the accepted class pin.
- Function-drivers 12.1/12.2: align the roadmap and deliver the native
  Windows 3.x class-facing interfaces and fixtures. Both branches read
  still describe a WINWDM route. The release-2 DOS agreement needs the
  portable HID class table `RdcuHidClass` over `rdcuhdin.h`, including
  `OsKbdInput`, `OsMouseInput` and the `HidSetLeds` glue. Agree how its key
  events become ordered set-1 bytes and how reports and detach reach the
  host. Preserve absolute position for tablets and other pointer devices
  remaining in the class core. Account for Function-drivers 11.4's move
  of the touchpad portions of `rdcuhdco`, `rdcuhdrp` and `rdcuhdtp` to
  rdc-winhid. Keep existing DOS touchpad support at its qualified pin
  until the task 2.13 transition. Phase 7.3 requires keyboard, mouse and
  absolute pointer support. The rdc-winhid client and report-export
  interfaces await agreement in section 20.8. Supply the pinned
  storage/CD tables and block/media operations used by the DOS storage
  glue (read, write, flush, ready/change, eject and CD request, including `RdcuCdReady` and
  `RdcuCdReadBlocks` at the CD shim). Record
  their lifetime and status rules for the no-thread VxD. Confirm any
  needed change to the existing glues before the class pin moves. DOS owns
  the VKD, VMD, `RDCUMOUS.DRV`, DOS block and INT 13h routes and
  `RDCU_FN_CDREQ` forwarding. No WDM or class binary is a DOS dependency.

### 20.6 Emulator readings and host-only evidence

Use Windows 3.0, Windows 3.1 and Windows for Workgroups 3.11 bases. A
distinct retail Windows 3.11 base is still owed if qualified separately. Use MS-DOS 6.22 and FreeDOS 1.4 DOS-only controls where named
by the DOS readings. Use one fresh overlay per leg, except deliberate
second starts in one boot. No physical machine is required under D56/D63.
Configurations below can share a boot only where the required starting
state and evidence are preserved.

- **7.2-R.** Start with 3.1, then 3.0. Read DI at 1605h, Prepared, inventory,
  clock, heap and BAR/XMS maps, and verify zero controller writes in the
  no-hardware leg. On each target read 4/8/16 MB with small UHCI and OHCI
  sets and the largest contiguous VMM grant. Read HIMEM and EMM386 XMS
  lock address, allocation timing, normal release and retained DMA. Log requested and measured VTD periods,
  maximum runnable event gap and slice time. Apply section 20.3's timing
  bounds before qualifying the target. Apply section 22.8 with 3.0
  diagnostic only and 3.1/WfW 3.11 qualified independently.
  Distinguish refusal with DOS continuing, preflight decline with prior
  SIS and DOS stop/restart, and valid VxD Declined with restart.
- **7.3-R.** Read input on all three bases: keyboard focus and partial VKD
  acceptance, hot and lock keys and PS/2 coexistence. Read relative and absolute
  pointer, buttons and wheel, System VM callback, DOS mailbox/INT 33h,
  nested execution, press capture and VM transitions in both DOS display
  modes. Deliver while the System VM enters the event in V86 execution
  during a DOS/BIOS call. Verify PM callback execution and restoration of
  the prior mode and client state. Disable or close the receiving VM with
  delivery pending.
- **7.4-R.** Read 3.1's default 4K INIT offer against PCI config, DOS letters
  and pre/post INT 13h geometry and capacity. Read and write a stick in
  Windows and DOS sessions, read BIOS disk and CD data and compare contents.
  Exercise media change, reserved letters, both cache paths, SMARTDRV and
  WfW 32-bit file access, including exit during I/O. Read and write
  the stick in DOS after exit and start a second WIN. Section 21.4
  lists what the forwarding needs read.
- **7.5-R.** On 3.0 and 3.1 read default 4K INIT with /WIN, /NOVXD,
  their conflict and neither, independent and served boot/companion media,
  DOS suppression and return under /WIN, and all three /Q diagnostics.
- **7.6-R.** All three targets read the PSP and loader path, boot and media
  refusals with continued I/O, protected settings and exclusions. Spread
  UHCI, OHCI, EHCI with companions and xHCI across the matrix with a hub,
  HID and storage on 3.1 and WfW 3.11. Read 3.0's diagnostic refusal
  and once-only notice with and without /WIN. Read USB served on a
  486-class guest without a time stamp counter (question 1328): the
  reading records QEMU's answer for its processor and, with a diagnostic
  image, the counter figure in the VxD's own log. Record
  the effective VTD period, longest runnable event gap, slice time and
  IRQ-off stretch. Include real/standard broadcasts,
  no DOS partner, missing/wrong image, abort, stop during enumeration and
  after start, failed fence, exit and reboot without 1606h, and a
  separate-controller WINUSB check within the existing ownership rule.
- **7.9-R.** On 3.1 and WfW, run WIN twice in one DOS boot. Poison
  uninitialized data at the first exit and observe it before the clear at
  the second start without dereferencing it. Log after the clear (E4).
- **1.21-R / core 3.34-2.** On 3.1 first, then the other eligible targets,
  read /IRQ off as control, /IRQ with a real emulated IRQ claim after
  switch-on, a lost delivery while a device is active with hardware claim
  count stationary, watchdog or explicit polling fallback and continued
  equal-data I/O. Read a proven foreign VxD sharer and a foreign real-mode or V86 owner
  where the fixtures expose them. Check the latter line stays polled and
  the foreign handler continues receiving its interrupt.
  Capture DOS IRQ/RTC restoration and fresh I/O after 1606h, and /WIN off
  after exit. Keep the all-polled control and actual VPICD delivery distinct.
- **7.10-R (parked).** After 7.10 resumes, read DOS letters and both
  directions of copying through the forwarded calls using the 3.10-R
  tunnel fixture. Check direct NVMe absence and DOS I/O after exit.

For every leg record system, emulator and CPU model, dependency pins,
build variant, memory manager, PCI/device layout, switches, checkpoints,
data results and owner trace. Label single emulator readings. Deterministic
clock lag/wrap schedules, package and import corruption, exhaustive
allocation failures, late callbacks and forced mask/fence failures are
host-model evidence unless the guest fixture actually induces them.
A synthetic halt/fence loss proves the retention path only. Record a
hardware-failure reading only where the emulated device shows it. An
unavailable no-TSC, foreign-line or tunnel fixture leaves its runtime
reading owed. Do not claim physical interrupt latency from QEMU.

### 20.7 Draft questions under the maintainers' standing instruction

Numbers follow roadmap question 1181. For 1182 to 1187 and 1189,
option (a) is taken under the maintainers' standing instruction
(the words as at question 480), review pending; these are not the
maintainers' own choices. Question 1188 applies the maintainers'
release-2 scope.

1182. **Minimum waits on a 386/486 and the timing gate.** (a) Keep live
      admission closed until core 8.5 supplies a minimum-delay proof on
      the target and an IRQ-off elapsed-clock proof under section 20.3.
      Qualify no-TSC separately before admitting such a CPU. (b) admit only a TSC-qualified
      target immediately. (c) accept the stated early-return limit.
      **DRAFT, recommended (a):** Short waits and an IRQ-off clock can
      violate the pinned contract even if enumeration appears to pass.
      Replaced by question 1328: such a processor is served (section 6.2).
1183. **DMA provenance under EMM386.** (a) Admit only a measured, verified
      DMA physical range, evaluate VDS INT 4Bh if needed, and take
      the /NOVXD fallback when proof is absent. (b) use the XMS lock
      value alone. (c) decline all EMM386 configurations.
      **DRAFT, recommended (a):** Preserve the split allocation and
      release rule on both memory-manager configurations.
1184. **Forwarded timeout and VM buffers.** (a) Bounce in host-owned
      storage, cancel on timeout, retain internal storage until it
      settles and forbid later caller access. (b) keep the VM blocked
      until cancellation settles. (c) change to semaphore forwarding.
      **DRAFT, recommended (a):** Preserves question 147 and bounds
      the inline VM hold even when the core retains a transfer.
1185. **Shared IRQ and xHCI.** (a) Enable each proven VPICD line for
      qualifying cores under /IRQ, refusing a foreign real-mode or V86
      owner or unknown ownership. xHCI stays polled for release 2
      (maintainers).
      (b) enable all lines on a machine at once. (c) poll every target
      for release 2. **DRAFT, recommended (a):** Gives 1.21-R real
      delivery and fallback without surrendering foreign line service.
1186. **Windowed DOS pointer state.** (a) Retain the existing mailbox
      and require correct VM ownership and callback lifetime readings,
      with per-VM instancing if the shared state fails. (b) instance all
      state first. (c) limit delivery to the System VM.
      **DRAFT, recommended (a):** Tests the existing provider contract
      before enlarging the resident ABI.
1187. **Target and pool admission.** (a) Gate each image and measured
      inventory rung on 7.2-R/7.6-R and keep DI advisory until checked.
      (b) use the model pool sizes as shipping minima. (c) support
      only the largest machine. **DRAFT, recommended (a):** maps and
      free memory differ with VMM, controller mix and DOS memory manager.
1188. **Enhanced tunnel scheduling.** Implement the maintainers' release-2
      scope by parking 7.10 and 7.10-R until after release 2, after 3.10
      and a separately planned enhanced USB4 host. Keep questions 1116
      and 1117. DRAFT taken under the standing instruction for planning.
1189. **VTD minimum interrupt period.** (a) Request a 1 ms period
      while the executor is armed, pair begin/end on every path and
      qualify the measured period and event gap on each target.
      (b) keep the default period until a measured failure.
      **DRAFT, recommended (a):** Apply the qualification rule in
      design record 0010, section 20.3.

1199. **When the enhanced-mode controllers and shared clock link.**
      (a) Compile-check the pinned controller and class inventories and the
      shared clock and heap for both targets in the build slice. Keep the local
      clock pending core 8.5 and record 0115. Link the controllers and wire the
      shared clock in the poll slice, with the clock conditional on that
      delivery. Move the pool in transfer as planned.
      (b) Link the controllers and wire the shared clock in the build slice.
      **Recommended (a):** The build pin has no qualified shared clock, and
      poll supplies the Win386 contract services. See roadmap question 1199
      for the decision under the standing instruction.

### 20.8 Input interfaces and rdc-winhid

These are the interfaces Phase 7 preserves for DOS and Windows 1.x to
3.x. rdc-winhid's DOS and Windows 1.x to 3.x USB work waits for its
interface with rdc-usb-dos to be settled.

| Interface | Version and owner |
|---|---|
| Resident mouse block and mailbox | rdc-usb-dos owns layout 1 (`RDCU_MB_LAYOUT`, record 0006 section 3), including the INT 33h provider used by DOS and Windows 1.x/2.x, and the real/standard-mode Phase 6 driver. The enhanced offer carries the checked 16-byte resident span. |
| `RDCUMOUS.DRV` enhanced callback | rdc-usb-dos owns the first ABI specified by sections 8.2 and 20.8: INT 2Fh `1684h`, DDB ID `6D40h`, registration function 1 with `CX:DX`, mailbox payload meanings and `DI=1` for absolute position. It has no separate version word. The layout is the Phase 7 compatibility baseline. The endpoint is built, with delivery closed (section 22.10); the emulator proof is owed. |
| VKD route | rdc-usb-dos owns set-1 translation, focus routing and retry via the target's Windows 3.0/3.1x VKD service ABI. No separate RDC client ABI is published here. |
| INT 2Fh programming interface | rdc-usb-dos owns interface 0.8 by default and 0.9 in the build that enables the documented transfer extension (`src/include/rdcuapi.h`, records 0007 and 0045). Discover the version from the public block. |

DOS task 2.13 keeps the existing DOS touchpad path until rdc-winhid ships
the replacement. Phase 7.3 serves the keyboard, mouse and absolute
tablet paths before that shipment. USB touchpad service in enhanced
mode and the touchpad/game pad client hand-off wait on rdc-winhid.
rdc-winhid owns the touchpad/game pad engine and client design;
rdc-usb-dos owns USB enumeration and the resident/VxD host side.
Agree a versioned ownership, lifetime and skew rule jointly before
exporting raw reports to a third-party resident driver or VxD. The
function-driver lower edge remains the transport boundary.

For the mouse callback, `PEF_Wait_For_STI` gates interrupt state.
Save the System VM client state and check `VMStat_PM_Exec`. If the
event entered in V86, use `Set_PM_Exec_Mode` before setting up nested
execution so a mode change cannot overwrite its client breakpoint.
Confirm PM, begin nested execution and simulate the far call. End the
nest, restore V86 with `Set_V86_Exec_Mode` if switched, then restore the
saved client frame. Unwind on failure. If PM cannot be established,
leave delivery pending only while the registration and VM remain valid.
Both kits' `VMM.INC` list the mode services and `VMStat_PM_Exec` (bit 5).
The 3.1 kit's `VDAG31.TXT` documents the mode services, the nested
breakpoint and the save/restore order around nested execution. Verify
the operands against both tables and update each target's exact
allowlist. The 7.3-R V86-entry leg must show the PM callback and
restoration to the interrupted V86 client.

### 20.9 The release slice: the admission gate, normal links and the second start (DRAFT)

This is the `wt/p7-release` row of section 20.4, built as far as it
does not wait for the other slices or for a guest reading.

**The gate.** `scripts/enhgate.txt` holds one row per enhanced-mode
image: its file name, the VMM version its link targets, its state and
the roadmap reading tasks that must all be ticked before the state may
be open. Both rows are closed. No row may drop one of 7.2-R, 7.3-R,
7.4-R, 7.5-R, 7.6-R and 7.9-R, the readings question 1127 keeps
production admission closed for. Question 1328 replaces the measured timing
profile that question also asked for; the readings stay. `scripts/rdcu-package.py --gate`
refuses an open row while one of its readings is unticked, a row that
names a task the roadmap does not have, a row that lacks one of the
six, and a roadmap that lists one reading task twice, so that a later
ticked copy cannot stand for an unticked one. The Windows 3.0 row also
names 7.13-R, the readings of section 22.7 that only a Windows 3.0 guest can
show: the other tasks do not name the system they were read on, so a tick made
on Windows 3.1 alone does not open it. Ticking the named tasks and writing
`open` in the row is all that opens it.
The check does not open a row: opening one stays the maintainers'
decision under question 1127.

**The release check.** `scripts/rdcu-package.py --release` reads the built
`out` folder. `RDCUDOS.SYS` carries its identity marker once, and its
one offer carries the identity's contract and package; the diagnostic
shells keep the shipping identity but offer another package, and the
hand-over trace's text marks the trace shells, so either fails. Each
enhanced-mode image carries the shell's two pins and contract once and
the shell's package ID once; an image of another package, a transfer
build among them, is unlike the shell and fails. The two links share
their DDB, so each image's service calls must be its own import list
exactly: only the 3.1x link names VTD, and two images swapped under
each other's names fail. No image carries the diagnostic marker
emission below. Setup (`RDCUINS.EXE` and
`RDCUUNI.EXE`) names no image whose row is closed, and the shipped
`RDCUSBD.INI` selects none, its values read as the DOS driver's parser
reads them: decimal with leading zeros or hexadecimal after `0x`, only in
the `[RdcUsb]` section, without the comment after a blank, up to the
parser's 65,536-byte limit, and the last line of the name deciding. Setup copies no enhanced-mode image and
writes no selector of its own today; the selector reaches the DOS
driver only through a switch or a setting the user gives. When a row
opens, Setup's copy and its `/WINVXD:31` line land with it (section
19.1: the 3.1x image first), with their wording as drafts.
`tests/win386/relgate.py` runs the check on the folder as built and on
altered copies, each of which must fail with its named reason: a row
opened early, a row without 7.9-R, a row naming an unknown task, an
image of another package, a lost pin or DOS identity marker, Setup
naming a closed image, the settings file selecting one in decimal, with
a leading zero, in hexadecimal, before a comment or on a later line, a
service call that is not listed, a documented byte match's bytes a second
time, a missing link map or one of another image, a
diagnostic image among the normal
ones, a missing image, the two images swapped, the init-failure shell or
a traced shell in the normal shell's place, a later ticked copy of a
reading in the roadmap, and the Windows 3.0 row opened with every
reading ticked. With every reading
ticked in a copy of the roadmap, the same check accepts an open row.
A CD 20 whose two bytes no fixup writes is a service call unless a SCAN row of its list holds
for it (`scripts/imports/README.md`); nothing about the code around it
decides. The build and the release check apply that one rule, and the
release check needs the link maps.
Both builds run the three after the src target's last image.

**Normal links.** `scripts/build-win386.py` holds each normal link to
its exact units, refuses the symbols only the trace and poison builds define, and refuses the diagnostic marker emission in its
code: a character loaded into AL and written to port `E9h`, then the
next one, as the trace entry's and the transfer probe's markers are
assembled. The normal log writes nothing. The signature is not a
disassembly, so the build holds it both ways: each trace, poison and
transfer image must match it, which is how the release check tells such an
image among the normal ones, and each normal image must not. Altered
copies of each normal image add a test-only unit, a trace symbol and a
planted marker, and each fails.

Both normal links are live: each takes the hand-over, starts the controllers, and
serves input, the disks and the CD drives. What keeps them from users is the gate above,
which stays closed until its readings are accepted.

**Task 7.9: file-backed data.** WINUSB's issue 13 is that Windows
3.1's loader reads an object's pages from the file and leaves the rest
of them as the previous session left them. The build now checks each
linked image, normal and diagnostic: every byte of the data object's
initialized segments is read from the file (the alignment gap before
the BSS holds no datum and may be left out), no linked symbol lies
outside both the initialized data and the cleared BSS, and every other
object is read from the file whole. Altered copies cut the file's last
page before the end of the initialized data and add a symbol past the
BSS, and each fails. With section 19.6.1's linked clear check and
`tests/win386/entryseg.py`, this covers the rule of section 3 on the
host: nothing reads the uninitialized data before the clear, the clear
covers it, and what is read before the clear comes from the file.

**The E4 probe (task 7.9-R).** `scripts/build-win386.py --poison`
builds both images with the probe of `src/win386/rdcupsn.c`, outside
`out`, from the normal sources and the normal package, so it pairs with
the normal DOS shell. At `System_Exit`, after the dispatch, it fills
the linked BSS with a pattern and writes `RDCUVXD: F` and the dwords
filled. No later message of the session reaches the C dispatch, which
would read the pattern as state. At the next `Sys_Critical_Init` it
counts the pattern before the clear and again after it and writes
`RDCUVXD: Z`, the count before, the count after (zero when the clear
covers the BSS), the dwords cleared, 1 when its own state still
said filled and the dwords the clear did not make zero. That state is file-backed initialized data, so 1 would
mean the loader kept the first session's initialized data as well. The
probe's reads before the clear are the reads the normal images never
make. `tests/win386/poisonmod.c` drives it as the entry does, and the
nine altered copies of `tests/win386/poisonalt.py` (a short or long
fill, a fill on another message, no skip after the fill, a state kept
across the probe, the count after the clear reported as the count
before, a stale state lost, a count that stops at the first match and
what is left counted by the pattern)
each fail their named check. `tests/win386/entryseg.py` holds the four
steps' places in `Control`, their guard and the two `PUSHAD` frame
slots they use: the count's result in the saved `EBX` and the fill's
message from the saved `EAX`; altered copies that read the saved `ECX`
or write the saved `EDX` fail. The host model passes the message
directly, so this text check is what holds the hand-off. The rig leg that starts
`WIN` twice with these images and reads the two lines is
`tests/dos-host/enhancedrun.py --reading input-poison`
(`docs/testing/enh-second-start.md`).

#### New assembly

The `poison` macro of `src/win386/rdcuent.asm` (D43). It expands to
nothing outside the poison images, and the build holds the normal
entry's bytes (section 19.6.1). Each of its four steps calls into
`src/win386/rdcupsn.c` with the registers saved by `PUSHAD`. The count
leaves its result in `EBX` and the BSS start in `EBP` for the probe,
and keeps `EAX` zero for the clear. The skip keeps the flags of its
test through `POPAD` and jumps past the dispatch. The fill reads the
message from the `PUSHAD` frame and the BSS bounds with the same two
`DGROUP` fixups as the clear.

**What the two readings settle.** `docs/testing/enh-second-start.md`
states what 7.9-R will settle and `docs/testing/enh-xhci-legs.md` what
7.11-R will settle; each is a skeleton until its reading is made.

## 21. The forwarded disk requests

Section 9 says what the disks do while Windows runs. This section is the way
a request takes: the V86 entry, the memory it may touch, the wait and its
limit. It is built in both images (`RDCU_POLL_CLASSES`). Question 1328's rule of fixed, generous limits replaces the
site table, VM lifetime table, staging window, page locks and measured hold of
the earlier drafts (questions 1190 to 1195 and 1198).

### 21.1 The entry

At `Device_Init` the VxD allocates one V86 callback
(`Allocate_V86_Call_Back`, VMM service 0Bh). At `Init_Complete`, with the
offer Running, it writes the callback's address to `v86_entry` in the offer's
result. A zero segment there means that no request is forwarded. A stub calls it
only while an offer is published and not yet taken back (`rdcu_vxd_here`,
`rdcuwin.inc`): a nonzero word there alone is not enough, so that a stray write
never becomes a jump. Nor is it called once the real-mode 1606h has arrived,
before that broadcast goes down the chain: a handler there may use a disk, and
a driver in Windows that did not shut down whole leaves its entry behind. The result area is written by the shell at publication
and by the VxD after it, and by nothing else: a start refused before
publication clears nothing there. The XMS move of the memory's proof has its
own bytes for that reason; built in the result area, its handle read as an
entry after a refusal, and every later INT 13h call and device request jumped
to it.

The resident stubs push a selector word and far-call that address.

| Selector | Stub | What it hands over |
|---|---|---|
| 0, `RDCU_VDISK_DOS` | Strategy on the closed route | ES:BX, DOS's device request. Interrupt does nothing. |
| 1, `RDCU_VDISK_BIOS` | INT 13h for a BIOS disk the driver serves | The caller's registers. The answer is in the registers, and in the carry flag of the interrupt's own flags word on the caller's stack. |
| 2, `RDCU_VDISK_CD` | The interface's call `RDCU_FN_CDREQ` (`rdcucall.inc`) | ES:BX, the interface's request block, which names the header `RDCUCD.SYS` was given. The drive's answer is in the header's status word, and the block's status says whether there is one. |

Without an entry, Strategy answers "error, done, drive not ready"
(`rdcu_req_nready`), with the count cleared for 04h, 08h and 09h alone, and
INT 13h goes to the DOS driver's own service, whose gate refuses it with AAh.
Both stubs keep DOS's registers and flags. Because the request is complete
when Strategy returns, two VMs' Strategy and Interrupt pairs cannot meet in
shared storage.

`RDCUCD.SYS` completes each request in its Strategy too, in DOS and in Windows,
with the interface's request block on the caller's stack; its Interrupt does
INIT alone. The shell hands the request on before it takes the interface's
guard, so a VM that ends inside the call leaves nothing taken. Without an entry
the interface answers `RDCU_E_AWAY` and `RDCUCD.SYS` "error, done, drive not
ready". The shell sets the block's status to `RDCU_E_DENIED` before the call, and
the VxD changes it: `RDCU_E_BADFN` for a block of any other function, since this
entry serves one alone, `RDCU_E_SMALL` where the length the caller gave does not hold
the fields of the header's command (`RDCUCD.SYS` gives 30 always, so a command
is also held to the length its own header states and gets "error, done, general failure" if short), `RDCU_E_OK` only when the header got its status word. So a request the VxD
could not take is never told as served. The hand-over in `rdcucall.inc` and the block on the stack in
`rdcucd.asm` are new assembly (D43), a call of the entry above and a data
structure built with pushes, which C cannot do there.

The closed route itself is the DOS side's: the accepted 1605h selects it, with
and without an offer, `/WIN` and `/NOVXD` included, and 1606h resets it.

VMM calls the callback in the VM that made the call, with its handle and its
client frame. `src/win386/rdcuvmm.asm` turns interrupts on, calls
`rdcu_v86_call_c` (`src/vxd/rdcuvdsk.c`) and returns to the stub with
`Simulate_Far_Ret`. V86 code can imitate a stub, so nothing in the call is
trusted: an unknown selector does nothing, and section 21.2 bounds the memory.

### 21.2 The caller's memory

`src/vxd/rdcuvfwd.c` says for each DOS command which bytes are read and which
may be written. Nothing else of a packet is written back.

| Command | Data | Fields written back |
|---|---|---|
| 01h media check | none | status, the answer, the volume label's address |
| 02h build BPB | none | status, the BPB's address in the resident control block |
| 04h, 08h, 09h read and write | the count times 512 bytes, 64 KB at most | status, count, the volume label's address |
| 0Dh, 0Eh, 0Fh, 18h | none | status |
| 17h | none | status, the unit byte |
| 13h, 19h generic IOCTL | the block of each function the block layer serves, but track read and write | status |

Any other command, and the track read and write functions, answer "unknown
command" (8103h). Data over 64 KB, a range past `10FFEFh`, and a read into the
driver's own resident part are refused with nothing moved. A buffer past its
segment's end goes on in linear memory, as the DOS image serves it. INT 13h serves the functions the DOS driver's own service
does, in pieces of at most 64 KB, with the geometry and capacity of the offer.

For the CD device `src/vxd/rdcuvfwd.c` gives the fields of each command and the
length of each IOCTL control block, as the MSCDEX half reads them:

| Command | Data | Written back |
|---|---|---|
| 3 IOCTL input | the control block, 1 to 11 bytes by its code | status, the control block when there is no error |
| 12 IOCTL output | the control block, 1 or 2 bytes | status |
| 128 READ LONG | the count times 2,048 or 2,352 bytes | status, the count of sectors in the caller's memory, the sectors |
| any other | none | status |

An IOCTL whose transfer count (offset 18) is shorter than its control block is
refused with 810Ch and nothing moved: the caller's buffer would be too small.
The count itself is not written back.

READ LONG goes in pieces of 32 cooked or 27 raw sectors, each with its own
start, under the one limit of section 21.3. A piece that fails is not copied and
not counted. The header's own length is only held to the 13 bytes the interface
asks for in DOS; the fields of its command must lie where the driver may write.

The packet of a disk request is read by its own length, 32 bytes at most, and its status and
fields are written inside that length alone. The packet, the EDD packet, the
caller's stack words and the data go through one bounds check
(`rdcu_fwd_span`), the driver's resident part refused for everything written.
A packet that has no room for its status, or lies where the driver may not
write, is not carried out. An EDD packet that is short or lies there gets
status 01h.

The caller's memory may page in. `rdcu_vm_copy` touches it only from the
callback, inside the critical section, with neither the pump's guard nor a
lock held. The block layer runs on the work stack and sees only the VxD's own
copy of the packet and its 64 KB buffer. So a page fault in the caller's
memory can never wait for the USB code it interrupts.

While a copy pages, VMM may let the same VM or another run and make a disk
call. The buffer belongs to one call from before its first byte to after its
last, and to the command still using it when a call was given up. Another call
meanwhile is answered "not ready" at once.

A VM may end while its call waits for the critical section, for the disk or
for a page. It is looked at after each of these: its handle must be valid
(`Validate_VM_Handle`) and `VMStat_Not_Executeable` clear. The high-linear
alias is taken only then. For a VM that no longer runs nothing is copied, and
the callback ends without `Simulate_Far_Ret`, which would read its stack. If
the VM is ended inside a page fault its call never comes back; the control
message `VM_Not_Executeable`, whose VM the entry passes on, frees the buffer.

### 21.3 The wait, the limit and the stop

The callback holds VMM's critical section
(`Begin_Critical_Section` with `Block_Svc_Ints` and `Block_Enable_Ints`), so
one request runs at a time. It posts the request, takes the pump and drives it
with `rdcv_pump_until`.

**One limit for one request: `RDCU_DISK_MS`, 60,000 ms.** The storage core
gives one command 5 s for its command block, 20 s for its data and 20 s for
its status, and then recovers the device. The limit lets one command run to
the end of that and some recovery with it, so a slow but working stick is not
cut off. A second try after a full failure is given up. An INT 13h call has
the one limit for all its pieces. It is a constant: nothing is measured and no
setting changes it.

A request that reaches its limit answers an error: read fault (810Bh), write
fault (810Ah), "not ready" for the rest, and 80h for INT 13h, with the pieces
known done in the count. No further command is sent for it. The command
already on the bus ends in its own time on the VxD's buffer, and until then
every other request answers "not ready" at once, or AAh for INT 13h. A CD
request has the same one limit, for all the pieces of a read: a read that
reaches it answers 810Bh and any other request 8102h, and the CD link sends the
drive nothing more for it.

**The errors.**

| Case | DOS | INT 13h |
|---|---|---|
| Not Running, or a request given up still ending | 8102h | AAh |
| Refused packet or range | 810Ch | 09h |
| Command or function not served | 8103h | 01h |
| The disk gone or not back | as the block layer answers | 80h |
| A CD drive gone, not back or without a disc | 8102h, and what DOS answers for IOCTL input 6 and 9 with no drive | |
| A disc changed and not yet told | 810Fh, once | |
| The limit reached | 810Bh, 810Ah or 8102h | 80h |

**The stop** runs at `Sys_VM_Terminate`, before the phases of section 22.1:

1. The entry is withdrawn and no new request is taken.
2. A request given up earlier is let end.
3. Every disk writes its cache. Steps 2 and 3 have one limit together,
   30,000 ms.
4. The controllers stop.

If step 2 or 3 fails, the log says so, the controllers still stop, and the exit
is published as not clean: DOS keeps USB off until a restart. If
`Sys_VM_Terminate` never came, no cache is written and the exit is not clean
either.

**The exit flush's flags, a fault made and repaired.** The three flags of the
flush of what DOS and SMARTDRV hold (`rdcuvmm.asm`) were declared external
under the code segment, so both images wrote them into their own code. In the
3.1x image the writes changed the address the stop reads to see whether the
entry is open. The flush of the disks' caches at Windows' exit was sent in
every run read; the risk was that it depended on a chance value. A guest run
therefore cannot show this fault on the old images: the proof that fails on
them is the build's check (`check_externs` in `scripts/build-win386.py`),
which refuses them on all three flags.

### 21.4 Host checks and what a guest must read

`tests/win386/diskmod.c` links the request path, the block layer, its storage
side, the start and the stop as the image has them, on the pinned helpers of
the stop's model (section 22.8), with the CD link, the MSCDEX half and the CD
core over that repository's fake MMC drive (`diskcd.h`). Its sticks are memory, and each byte of a
stick is held to a second copy that only the requests DOS was told are done
change. `tests/win386/diskalt.py` alters one place at a time and requires
the scenario that covers it to fail. The scenarios are reads and writes, the
order in which sticks come back, a disk that is late, missing, changed or
another's, at another port or at one not known, devices that never settle, twins, BIOS disks, a stick
pulled during a write or gone at the stop, a command that
never ends and the stop after it, a flush that fails, a VM that ends at
each place, and a nested call. For the CD drives they are reads in one piece
and several, cooked, raw and by Red Book address, each IOCTL, the door, audio,
every refusal, a disc changed before a read, between two pieces and with the
drive away, an answer whose VM ended, a drive that hangs, two drives of one make
in the other order, a strange drive first, one that is late, and a disk's
request beside a drive's. Each disc has bytes of its own, so no sector passes
for another disc's. `tests/dos-host/cdstub.py` runs the assembled `RDCUCD.SYS`
and shell: the hand-over, the guard left free, no entry, another function, INIT
and two boxes' requests at once. `tests/dos-host/initmodel.py` and `shellvec.py` hold the stubs
and the closed route, and `tests/win386/locator.py` the control block's place.

These need a guest (task 7.4-R):

- the callback's interrupt state, and `Simulate_Far_Ret` with the selector
  still on the stack;
- the critical section beside DOSMGR's own, with disk calls from two DOS boxes
  and Windows;
- buffers in the HMA and in a page not present, through `CB_High_Linear`;
- a VM closed during a request, and what VMM does with the critical section it
  held (`tests/dos-host/enhprobe.py`, with the other readings of VMs' lives, the
  critical section, a wrapped return frame and two boxes in turns; its images are
  built with `--test-hold`);
- the heap left after the block layer's buffers and the CD drives' records;
- MSCDEX in Windows (`enhancedrun.py --reading disk-cd`): how it takes 810Fh on
  a read, its own use from two DOS boxes at once, and a CD audio program of
  Windows;
- SMARTDRV's write-behind cache at the start and the exit;
- Windows for Workgroups 3.11's 32-bit file access and page file.

### 21.5 Lower-edge prerequisite (question 1196)

The class build input is the commit in `src/dos/class.commit`, now
`fe22b2bc6de239b234f93141bdf70fa9913afc4a` (`fe22b2bc`) on
function-drivers branch `0.2.1.0` (record 0002, section 4.51). The
lower-edge agreement of this section was made at
`29197a025e7df57632920facd8128fc084bcadb1` (`29197a02`) on branch
`0.2.0.0`, which contains task 1.3 and the UAS validator. The earlier checkout pin `1c21f9df` was on
function-drivers' `dos-keylog-pin` development branch, outside the
`0.2.0.0` branch's history. Function-drivers record 0051 and DOS
record 0040 carry the adapter placement agreement.
Section 20.4 requires poll and the recorded lower-edge agreement
before integration.

[Function-drivers design record 0112](https://github.com/Retro-Driver-Consortium/rdc-usb-function-drivers/blob/0356e67e/docs/design/0112-class-cores-in-a-no-thread-host.md)
answers the lower-edge questions for class commit `29197a02`.
The maintainers agreed to task 1.6, the HID reset wait made safe,
and task 1.7, the `RDCUCL_E_KEPT` contract clauses for an adapter
that copies and for ownership at the entry of Complete. The
agreement is recorded at `0356e67e`. The first link keeps late
handback disabled, omits UAS and calls neither Suspend nor Resume.
The DOS APM stop and restart belong to the resident hand-over.
The DOS side uses the storage slot interface (`rdcumssc.h` and
`rdcumssl.c`), the CD commands (`rdcucdif.h` and `rdcucdmc.h`) and
the HID entries and host callbacks (`rdcuhdin.h`). Retain the named
CD read and ready paths `RdcuCdReadBlocks`, `RdcuCdReadSectors`
and `RdcuCdReady`. DOS owns adapter presentation, binding, service,
departure, reset and drain in `src/adapt`, and the storage and
HID glues and the CD link in `src/common/rdcucdl.c` own their
translations and lifecycle.

DOS owns the following obligations from FD 0112 section 9 items
3 to 5 and section 8. The fixtures are planned in `tests/win386`.
Run them on both target fixtures and require each altered copy to
fail its matching assertion. The transfer slice supplies the split
pool and allocator for obligation 2. The poll slice must prove the
adapter's transfer copy, ownership and retention using that pool.

| No. | Obligation | DOS delivery (section 20.4) | Required fixture or altered copy | State |
|---|---|---|---|---|
| 1 | Section 9 item 3 and I1: prove both states unreachable under section 7 (1): no reset above Work suspended in `RdcuClPipeReset`, and no `HidArm2` submit suspended beneath reset from Work, Attach, ResetEnd or a completion. Otherwise require task 1.6 merged with host tests and record the section 7 (2) adapter guarantee: stale handles cannot act on restored pipes, fence or settle old clear-halt before restore, no old completion reaches the restored endpoint or runs twice, and close reports `RDCUCL_E_KEPT` even if the parked call saw it first. | 7.3 and poll | HID reset over each `PipeUsers` holder and arm path, bounded sleeps including CANCELLED, generation change, deferred rearm and old pipe close with a keep. Include ResetBegin wait and drain in hold qualification, counting up to 2000 ms of requested sleep under FD 0112 section 7 I1 (2). Altered copy allows an old clear-halt on a restored pipe. | Open for this host. The DOS image's side is record 0002, section 4.51: the states shown unreachable there, and the adapter refuses a reset above a drain or a submit of its device |
| 2 | Section 9 item 4 and section 5.3: require task 1.7 agreed and merged under 5.3 (i), or class changes under 5.3 (ii). In (i) copy every submitted transfer through independently owned adapter storage and keep the adapter copy and slot for the run after `RDCUCL_E_KEPT`. Until that clause applies, the ordinary rule keeps the core descriptor, buffer and containing memory below. In either case `RdcuClDevControl` returns terminally, including `RDCUCL_E_TIMEOUT` with endpoint zero quiet and no late buffer or SETUP access. | transfer and poll | Kept copy with reuse of class storage and altered copy releasing kept storage early. Control timeout with local CBI and HID buffers and a late completion attempt. | Open |
| 3 | Section 8 and section 5.1: exactly one Complete per accepted `RdcuClXferSubmit`. Finish adapter bookkeeping before Complete. Return the descriptor, `Lower[]`, context and buffer at entry under the applicable ownership rule, accept resubmission from Complete and leave the old submission's class storage untouched after handback. A first-link kept completion is once with `RDCUCL_E_KEPT` and `Actual` zero; its drain reports `RDCUCL_E_KEPT`. I5: the first link never produces `RDCUCL_E_KEPT_PENDING`, `RDCUCL_E_HANDBACK` or `RDCUCL_E_HANDBACK_GONE`. | poll | Completion/cancel race, resubmit in Complete and detach with kept storage. Altered copies complete twice or touch an old descriptor after handback. `emit_kept_pending` emits a forbidden first-link status. | Open |
| 4 | Section 9 item 5 and section 4.2: before storage and CD dispatch, including the general packet callback, refuse every READ or WRITE whose block (data length divided by CDB block count) exceeds 64 KB. Check count and length before division. `SlotReadWrite` evidence is `rdcumsco.c:1928-1953`, `1994-2019`. The named 2048- and 2352-byte CD reads cover those calls only. | 7.4 | Boundary and malformed count/length fixtures for disk and general CD packets and named cooked and raw CD reads. Altered copy dispatches a block above 64 KB. | Built for the host (section 21.7) |
| 5 | Section 4.6 item 1 and section 8: deliver completions inside every class wait that owes progress and every acting lower-edge drain, in Deferred or a permitted lower-edge work-context wait, never in hardware interrupt context. Timeout or detach cancellation of a wait alone cannot release the part. `RdcuClSleep` and `RdcuClEventWait` may run Deferred but cannot run Work. | poll | Parked worker with global events suppressed, completion during waits, detach during a wait and synchronous drain delivery. Altered copy defers completion until after the hold. | Open |
| 6 | Section 4.6 item 2 and section 8: prove each resumed helper already has its owed completion, has uncancelled waits and a delivery path permitted in the wait, or cannot reach the loop incomplete. If waits only answer CANCELLED, deliver before resumption. No reliance on queued Work, a stuck reset or a suppressed event. A reset-gate-refused close or cancel does nothing itself; the reset's drain owes completion. Acting drains complete all transfers before returning. A gate-admitted cancel bars submits until close; ordinary cancel or reset admits submits again unless there is a keep. | poll | Parked `rdcuclsx.c:84-105` loop with acting and refused drains, detach, closed reset pipe and reset above a parked frame. Altered copy resumes a CANCELLED frame before completion. | Open |
| 7 | I7 and section 8: call HID Work at or after `*not_before` on `RDCUCL_WORK_PASS_DONE`, or earlier on wake. On `RDCUCL_WORK_IDLE` ignore `*not_before` and wait for a wake. Preserve `RdcuClWakeWork` during a pass and deliver a due `RdcuClTimerAt` in Deferred. Call `RdcuMsSlService` with the queue empty often enough for the effective `UsbScsiPollMs` interval (section 3.5); a due interval is a minimum gap. | poll and 7.3 | Fake clock, unset deadline on IDLE, wake during a pass, due Deferred timer and empty-queue media poll. Altered copy drops the in-pass wake. | Open |
| 8 | I6 and section 20.3: after early reply retain the live class request, data and sense buffers and enclosing state until the class call unwinds; retain anything still kept after unwind. Preserve single ownership of shared slot state, `SlBuf`, the arrival list and the CD drive's request and event while parked and after caller retirement. This proof is separate from transfer drain and `AbsentDone`. | 7.4 and poll | Bounded V86 hold, parked worker, early reply and VM destruction with competing requests, retained budget exhaustion and eventual unwind. Altered copy reuses a live request or releases retained storage before ownership proof. | Open |
| 9 | I2: exclude device reset across the entire parked outer storage operation, or prove every continuation harmless to restored pipes, device and request data, including recovery, clear-halts, sense fetch, flush, removal, retry and the next command of a split request. Include ResetBegin wait and drain in hold qualification. | 7.4 and poll | Reset injected at valid status, split boundary, sense, BOT and CBI recovery and follow-on commands. Altered copy allows a continuation to touch a restored endpoint. | Open |
| 10 | I8 and section 6.3: prove the CD ready/read paths supply valid 18-byte fixed-format sense, or normalize both formats and handle unavailable fields before packet result 2. Respect actual and additional sense lengths for bytes 2, 12 and 13. A result 1 fallback, if supported, also needs fixed format. | 7.4 | Fixed, descriptor, short and padded sense with absent ASC or ASCQ. Altered copy takes padding as valid sense. | Built for the host (section 21.7) |
| 11 | I9, section 6.3 and section 8: after `UsbScsiExecute` set CD packet `done` to the slot's `Transferred` on every mapping, including not present, 0x0A and CHECK CONDITION without usable autosense. It is the known prefix and a lower bound on failure. Pre-dispatch refusal gives zero. Serialize shared `RDCU_CD` state and `small` on the slot executor, consume a 12-byte CDB in `RdcuCdCmd`, and keep conversion helpers pure. | 7.4 | Split cooked READ with one successful command then device loss, and another then failed sense fetch, asserting `got` and result. Check pre-dispatch refusal and shared state. Altered copy zeros the count on failure. | Held by the existing CD link fixtures (section 21.7) |
| 12 | Section 3.2 and section 8: present every interface at alternate 0 and for HID put alternate 0 first for that interface number. Keep configuration and endpoint descriptors valid across reset. Accept bulk pipes of 32,768 bytes with `Transfers` 1, interrupt pipes up to 1,024 bytes and controls with their specified timeouts through `RdcuClPipeOpen`, `RdcuClDevControl` and `RdcuClDevInfo`. | poll and 7.3 | Binding and reset with multiple alternates, differing HID endpoints, descriptor lifetime and pipe/control limits. Altered copy presents HID alternate 1 first. | Open |
| 13 | Section 8: one Work per instance and waits served on its stack. Run Deferred between waits and from tick without nesting. Detach due during reset waits for it and no reset starts when about to enter Detach. Use one executor for the whole slot layer and per-instance serialization of slot and unit calls; no Detach inside those calls. Queue other callers through `UsbScsiQueue`. | 7.4 and poll | Parked storage operation with competing queued work, Deferred reentry and detach/reset in both orders. Altered copy starts a second executor or detaches inside a parked call. | Open |
| 14 | Section 8 and section 3.5: `RdcuMsSlAttachBegin` before Attach, `RdcuMsSlAttachEnd` after Attach and `RdcuMsSlDetachEnd` after Detach returns. Run `UsbScsiGetSlot` from the executor for 0 to 7. Supply `RdcuMsSlLock`, `RdcuMsSlUnlock`, `RdcuMsSlWake`, `RdcuMsSlDevice` and `RdcuMsSlConfig`. `OsScsiMediaChange` records and returns. | 7.4 | Arrival, departure, invalid index and media callback fixture with hook order and balanced locks. Altered copy runs detach-end before Detach. | Open |
| 15 | Section 8: `RdcuHidSetLeds`, `RdcuHidSetTypematic` and `RdcuHidInfo` may run with or without the lock outside interrupt context. Host callbacks run unlocked. `RdcuHidPadAllowed` returns promptly from Attach in Work. Repeat callbacks `RdcuHidRepeatBegins` and `RdcuHidRepeatAllowed` never wait. `RdcuHidRepeatAllowed` allows all keyboards without merging, or only the last keyboard that began a repeat when merging. Copy `RdcuHidKeys` and `RdcuHidPointer` stack events before returning if queued, whether called from completion (including inside a lower-edge wait), Deferred, Detach or ResetBegin as applicable. | 7.3 | Glue calls in both lock states, callbacks in all named contexts, two-keyboard repeat and queued event lifetime. Altered copy saves a stack event pointer. | Open |
| 16 | Sections 6.1 to 6.5: record enhanced-mode DOS, BIOS and CD status and byte-count mappings for ready and change, eject, write protection, partial reads and writes, missing medium, gone device, kept transfer and transport failure. Keep failed reset distinct from reset in progress using known reset lifecycle state: both alias to 0x84, ScsiStatus 02h and NOT READY 04h/02h. Use adapter evidence of keep, departure, submit and completion only where observed. A 0x04 alone cannot identify timeout, refusal or cancellation, and slot presence cannot identify gone or kept. Preserve the known transferred prefix and media-state distinctions. | 7.4 | Table-driven outcomes across DOS, BIOS and CD, including reset progress and failure, ready/change, prepared eject, DATA PROTECT, partial reads/writes and aliases of sections 6.1 and 6.5. Altered copies conflate the named statuses or merge failed reset with reset in progress. | Open |
| 17 | Section 9 item 5 records DOS-owned rules by reference: keep the adapter binding ticket, transfer slots and DMA storage until drain and ownership proof; use `RdcuClCbAbsentDone` to supply `RdcuSvcDevAbsentDone`. Distinguish one class completion from one V86 transport reply. Section 21.3 bounds the request. | poll and 7.4 | Detach/reset and kept storage while the binding is held, completion/cancel after early reply, and bounded hold/VM destruction. Altered copies release before the `AbsentDone` proof or complete or reply twice. | Open |

### 21.6 Locating the delivered startup declaration (decided, built for the data)

`SIS_Reference_Data` keeps the offer's far address, passed by VMM in
EDX at `Sys_Critical_Init`. The 1605h return keeps its existing
contract. The exact package supplies the resident offsets for the
SIS (`ho_sis`), offer (`ho_block`), image path (`ho_path`), shared
`ho_active` and route word, and the disks' control block (`cb`,
`RDCU_LOC_CB`), which the VxD uses in place (section 9).

Generate a C header from the assembled DOS shell's symbols, using
NASM evaluation or its map. The generator is `scripts/rdcu-package.py
--locator`, which assembles the shell with a table of its symbols after
it and writes `rdcuholoc.h` beside the package files. Its inputs are the
shell sources under `src` and the generator is one of the files that
`package_files()` hashes, so the package ID binds those offsets.
`rdcu-package.py check_dos` cross-checks the header against the built
shell: the SIS version bytes, the path and offer offsets and the zero instance
pointer in the SIS, the offer signature, clear shared storage, four-byte
alignment of the generation word, and the adjacency of the shared words
to the SIS, which is how zero storage is pinned.

At `Device_Init`, after `valid_offer` verifies the resident segment
and the VxD checks the package, require the reference offset to equal
the linked offer offset. Use the reference segment with the linked
SIS offset and verify the delivered SIS has version 3.0,
`SIS_Reference_Data` equals the original far reference, and
`SIS_Virt_Dev_File_Ptr` equals that segment with the linked path offset, and
the instance pointer is zero. The SIS with the shared words before it, and the
path, must lie in the resident extent and clear of the mouse block.

`Device_Init` runs this validation before Prepared
(`rdcu_vm_valid_startup`), and a failure publishes Declined with the
VxD Off. Its host checks cover both targets, a wrong offer origin,
invalid delivered SIS identity, path and instance pointer,
and a mismatch between the generated constants and shell bytes
(`tests/win386/vxdmodel.c`, `tests/win386/locator.py`).

The VxD takes the control block over only if it agrees with the offer: its own
linear address and segment, its place inside the resident extent, and the unit
count and first letter. If it does not, no disk is served and the rest of USB
starts.

### 21.7 What is built and what is not

| Part | State |
|---|---|
| DOS's device requests and INT 13h for sticks and disks | Built in the Windows 3.1x image. No guest has read it, and the gate of section 20.9 is closed. The resident stubs are in every shell; with no entry published they answer "not ready". |
| Storage transports | Bulk-Only, CBI and UAS, through the DOS storage glue (record 0046, section 9.8). |
| CD and DVD drives (`RDCUCD.SYS`, `RDCU_FN_CDREQ`) | Built in the Windows 3.1x image, behind the same gate. No guest has read it. With no entry published a CD drive answers "not ready". |
| The rest of the programming interface (INT 2Fh) | Not built. It answers `RDCU_E_AWAY`, except what the shell answers itself. |
| Generic IOCTL track read and write | Refused, 8103h. |
| Resident room | The shell with the live hand-over and these stubs ends at `7F7Ah`, 32,634 bytes; the shell before Phase 7's disks ended at `85E2h`. With record 0051's hold and ORIG13 entry in the same shell it ends at `82F6h`, 33,526 bytes (record 0002, section 4.52). Before the CD hand-over it ended at `8302h`, 33,538 bytes, and with it at `832Eh`, 33,582 bytes, 44 more; `RDCUCD.SYS` keeps 163 bytes in place of 191. The tables of section 19.8 are outside it. |

**The CD link shared with DOS** turns descriptor-format sense into fixed
format. It keeps only the bytes that the sense length and the additional
sense length cover, and returns no sense for an unknown response code
(obligation 10). It refuses a READ, WRITE or READ CD whose block exceeds
64 KB before the storage core sees it (obligation 4). The fixtures for
obligation 11, the known prefix in `done`, already pass.

## 22. The stop, the pools and the clock of the enhanced mode host (DRAFT)

This section is for tasks 7.2, 7.3, 7.4 and 7.6 on Windows 3.0, 3.1 and Windows
for Workgroups 3.11. Question 1328 replaces the measured timing profile,
the processor table and the clock readings of the earlier drafts
(questions 1224 to 1232, and the admission gate of question 1127) with one
rule: fixed, generous limits, checked while running. Section 22.7 gives what
Windows 3.0 does differently. The pin is `src/dos/core.commit`.

**The rule.**

1. The driver uses the core helpers' ordinary path: `rdcv_prepare` and
   `rdcv_arm`, never the qualified pair. `rdcv_clock_opted_in()` is zero for
   the whole lifetime.
2. A late service does not stop USB. When two pump passes are more than
   `RDCU_LATE_MS` (1,000 ms) apart, one line is logged in the Windows
   session, and work goes on.
3. A controller the core reports failed, or a stop that does not end within
   `RDCU_STOP_MS` (10,000 ms), ends USB for the session: bus mastering is
   turned off for every controller this driver started, each is read back,
   the outcome is logged, and DOS keeps USB off until a restart.
4. The user can switch the whole driver off: `RdcUsbDosWinVxd` in
   `RDCUSBD.INI`, or `/NOVXD` (section 19.5).

**The limits, and why these.** One xHCI command may take 5,000 ms, the core's
default command timeout, before the core gives up on it. The other waits of a
stop are short: at most 50.1 ms for a halt on each of at most eight
controllers, and the drain of transfers already cancelled. 10,000 ms lets one command run
to its timeout and leaves as much again for the rest, so a slow but working
controller is not cut off, and leaving Windows waits for USB no longer than
about ten seconds, with the exceptions section 22.1 names. The limit is one constant for the whole stop, not one for each
controller, and a longer command timeout set by the user does not lengthen it:
a stop that needs more ends as in point 3. 1,000 ms for late service is a
hundred heartbeats; it only chooses when to log.

### 22.1 The stop (questions 1224, 1225 and 1328)

The stop starts at `Sys_VM_Terminate`, where interrupts are on, VMM's
services all work and no pump is on the stack. `System_Exit` finds it done; if
`Sys_VM_Terminate` never came (a fatal exit), `System_Exit` runs no controller code and
goes straight to the fence of section 22.3.

1. **Close.** The disks' entry is withdrawn and their caches are written
   (section 21.3); a cache not written makes the exit an unclean one. Then take
   the stop once. New requests are refused: the client gate, input delivery and
   the start of further controllers all check the same word.
2. **Take the pump.** `rdcv_sync_begin`. A refusal means a pump is still on
   the stack, and the stop goes to the fence.
3. **Run the phases on the work stack.** `rdcu_stop_pending()` tells the
   worker to leave ordinary work and run the phases itself, in order, over
   every started controller:
   cancel the outstanding synchronous request; run `RdcuCtlWork` until it is
   idle; `RdcuCtlStop`, which also withdraws every device from its class
   driver; `RdcuCtlDelivery(NONE)`, only for a controller that was started
   with an interrupt line (none in release 1); `RdcuCtlClose` and the
   executor slot; the class side's hold of the controller; `RdcuCtlRelease`.
   Then the host checks what the release left: `RdcuCtlStop` answered a proven
   halt, no DMA was kept, no transfer was told kept, `RdcuSvcKeptDone` came and
   the synchronous request is settled. Only then is `RdcuCtlDestroy` called and
   the controller counted clean. A controller's
   cancel word is set to `RDCU_CANCEL_STOPPING` when the stop is taken, which
   ends ordinary waits, also one the worker is parked in. The waits of
   `RdcuCtlStop` and `RdcuCtlRelease` watch only `RDCU_CANCEL_GONE`.
   Since stopping is already set, `RdcuXferCancel` may answer
   `RDCU_E_CANCELLED`. That proves nothing drained and is not a failure: the
   transfer is settled by the stop and the release, or told kept, and the
   check above sees which. A controller that fails a step goes no further; the
   others still stop, and the whole stop counts as failed.
4. **Bound it.** The caller drives all this with one
   `rdcv_pump_until(done, expire, stop, RDCU_STOP_MS)` on its own stack. The
   pump runs the deferred pass, due deadlines and the worker, so completions,
   parked waits and timed core work go on as in normal running. The call
   returns when the worker reports the end of the phases, or at the limit.
5. **End.** `rdcv_stop` ends delivery and must find no callback active. If the
   phases all succeeded, each eligible row is published `RDHO_CLEAN` with
   `RDHO_IRQ_PROVED` (the controllers are polled; no line was touched) and the
   outcome `RDHO_EXIT_SAFE`. Anything else goes to the fence.

A worker that is stuck in a wait when the limit comes stays parked. No later
pass runs it, because `rdcv_stop` has ended delivery, and nothing it holds is
freed.

The limit is looked at after each pump pass. It cannot bound code that neither
waits nor returns; the cores' own register loops are counted, so none is
known. It also needs the timer: were the PC's timer to stop, the limit would
never come, but Windows itself does not run without it. A stop whose phases end
in the pass that passes the limit has ended, and counts.

### 22.2 The helpers on the ordinary path (question 1328)

Several helper calls of the earlier drafts do nothing, or refuse, on this
path. The host uses these instead; a host test runs the real helpers of the
pin, so that a later pin that changes one is seen.

| Need | Not this | This |
|---|---|---|
| Turn off bus mastering | `rdcv_contain`: answers `RDCV_OK` with no controller in its list | `rdcv_pci_bm_off` for each started controller |
| Wait with a cancel word | `rdcv_wait_ex`: a fault | `rdcv_wait` in pieces of at most 10 ms, the cancel word read between them; the pieces add up to no less than the time asked |
| Stall | `rdcv_stall_reserved`: returns at once | `rdcv_udelay` |
| Exclusion | `rdcv_lock_reserved` | `rdcv_lock` |
| Milliseconds, 2^20 x 100 ns units | `rdcv_elapsed_read`, `rdcv_clock_units` (always 0) | `rdcv_ms`, and the units worked out from it with its wrap counted |
| Deadlines | `rdcv_defer_record`: drops the request | `rdcu_exec_defer`, over the pump's one deadline slot |
| "Closing" | `rdcv_clock_closing`: always 0 | `rdcu_stop_pending` |
| Freed DMA pages | `rdcv_dma_free`: pages wait for a scrub that never runs | the page table of section 22.5 |

The image links the pinned helpers' own clock (`rdcvclk.c`), whose waits check the VTD count
against the time stamp counter where there is one, so that a wait does not
end early when VTD catches up a lost timer period. The same clock asks VPICD
whether the timer's own interrupt is waiting (`VPICD_Get_IRQ_Complete_Status`,
a read). No image virtualizes a line.

### 22.3 The fence and lost service (questions 1225, 1227 and 1328)

`rdcu_stop_retain` is the one failure path, for a failed or timed-out stop, a
failed start and a controller failure in normal running. It publishes the
closed state first, sets `RDCU_CANCEL_GONE` for every controller, then calls
`rdcv_pci_bm_off` for each controller whose start had begun. That call writes
the PCI command register and reads it back; it answers 1 only when Bus Master
Enable reads clear or the function reads as gone. From the closed state on,
`RdcuSvcPciWrite` refuses every write of that controller, so a start or stop that was
suspended cannot turn bus mastering on again. A controller that is not inside
its own start or stop is then also halted with `RdcuCtlHalt`, whose wait is bounded.
The row is
`RDHO_FENCED` for 1 and `RDHO_UNFENCED` for 0: "fenced" always means read back.
A return value that covers no controller is never taken as proof. Then
delivery ends, and `RDHO_EXIT_RETAIN` is published with the reason and logged.

The core reports a failed controller (`RdcuSvcReportFailed`) from its own
work, perhaps with its lock held. The host only records it there; the end of
the same pump pass makes the fence. No time-out watches the pump: if VMM stops
delivering events altogether, nothing in this driver runs. The memory the
controllers use still belongs to DOS then (section 22.5), and `System_Exit`
fences.

DOS reads the outcome at `1606h` as before: only `RDHO_EXIT_SAFE` with clean rows lets it
free the memory and start its controllers. Anything else leaves the block
locked, USB off and one message (section 22.7), until a restart.

### 22.4 IRQ disposition, stamps and direct entries (questions 1226 and 1228)

Retain VPICD ownership and the physical mask obligation per IRQ line,
with the DOS vector/PIC and PCI inventory proofs of section 20.3. At
this pin /IRQ may virtualize only lines exclusively owned by the
admitted set. A line shared with any foreign PCI function, foreign VxD,
real-mode or V86 owner, or of unknown ownership stays polled. Preserve
that line's foreign delivery. This tightens the earlier VPICD sharing
rule. xHCI remains polled.

The handler is written for the helpers' ordinary path (section 22.2) and for
question 1328's rule: fixed, generous limits checked while running, and polling
when one is passed. The helpers' IRQ span and its reservation are not used.
They only account the handler's time against a clock profile that this driver
does not have, and `rdcv_irq_span_begin` refuses every call without one; the
host test asks the pinned helpers themselves (section 22.11). The exclusion
does not come from the span. VPICD calls the hardware procedure with interrupts
off, the procedure never turns them on, and there is one processor, so the
handler runs beside no code that holds IF clear. `RdcuCtlInterrupt` takes no
lock and never waits (`rdcuhost.h`), so the time of one dispatch is that of its
register accesses.

The hardware procedure asks each controller of its line, sends one end of
interrupt with `VPICD_Phys_EOI` and returns. A dispatch with another handle
gets no end of interrupt and touches no controller. It refuses the line when

- 8 dispatches in a row were claimed by no controller. DOS's figure is 2,000
  (record 0004, section 5.9); here Windows 3.1's VPICD enables interrupts
  after the procedure returns with its frame still on the ring 0 stack, so a
  line that stays asserted nests a frame at each dispatch (WfW 3.11's does
  not);
- 20,000 dispatches came without one poll pass between them. At one interrupt
  in each microframe that is two and a half seconds in which the pump never
  ran: the line keeps the rest of Windows from running. This count does not
  bound the ring 0 stack: a source that stays asserted while a controller
  keeps claiming it would nest on Windows 3.1 too. No such case has been
  seen;
- the stop has ended USB (section 22.3), or the line is masked already.

A refused dispatch touches no further controller. The line is masked with
`VPICD_Physically_Mask` before the end of interrupt, so that an asserted level
line cannot come back. The PIC is read back; if the line is still open it is
masked in the PIC itself. If that does not hold either, no end of interrupt is
sent, so the line cannot interrupt again, and USB in Windows is asked to stop.
An interrupt still in service also holds back the lines of a lower priority, a
PS/2 mouse's IRQ 12 among them. So its end is sent once every controller of the
line has proved its source off, or after the fence. Should a controller cut off
from memory still hold a line that no mask closes, the next interrupt is kept in
service too, and those lines stay held back until the restart: the other choice
is an interrupt that never ends. That takes an interrupt controller whose mask register
does not keep what is written to it, at two attempts, and a USB controller that goes on
asserting its line after its stop. No PC is known to do so, and nothing more is done for it. From then on the controllers' interrupt entries are
polled, and at the next pass of the worker each is moved to `RDCU_IRQ_NONE`.
This is logged, USB goes on, and the line is not opened again in that session.
A line that delivers nothing is found by the cores' own watchdog in
`RdcuCtlWork`, which moves the controller to polling through
`RdcuSvcDeliveryPolled`.

VPICD's calls to mask, unmask and end an interrupt are made in any context; the
kit's document names only `VPICD_Virtualize_IRQ` as not asynchronous, and it is
called on the work stack. A line stays virtualized, with its mask request in
force, to the end of the session. `VPICD_Force_Default_Behavior` is not used.

At the end the source is off before the line is trusted closed. In the stop
each controller started with a line must answer `RDCU_OK` to
`RdcuCtlDelivery(RDCU_IRQ_NONE)`, which proves its own interrupt enables off.
It then leaves the handler, before `RdcuCtlClose`. The last one of a line masks
it. A line owes its mask from the moment VPICD gives it, also when its
controllers then start polled. Once delivery has ended, the PIC's mask register is read for every
line that VPICD gave; an open line makes the exit an unclean one
(section 22.3). A failed stop, a failed controller and a fatal exit mask every
virtualized line after the fences, and a dispatch in between touches no
controller. DOS does not rely on this: its stage 4 let the line go masked
before Windows started, and masks it again before it starts a controller.

For either V86 or protected-mode API entry, take `rdcv_sync_begin`, submit
under that guard, then wait with `rdcv_pump_until`, which gives the guard
back. A path that does not reach `rdcv_pump_until` calls `rdcv_sync_end`.

### 22.5 The pool across System_Exit and 1606h (question 1227)

Before Windows can touch a controller, DOS owns and locks the DMA XMS
block and records its handle, physical range and generation in resident
state. Every controller DMA target for the lifetime, including rings,
descriptors, scratch, transfer data and cancelled/kept buffers, is
within that proven physical pool. Bounce or refuse every outside
buffer, including buffers in the VMM heap or caller memory. Keep
CPU-only owner and callback references until retired as in section
22.1. No lost delivery can leave DMA to unreserved memory even if no
entry ever runs again. The Windows heap is never a fallback DMA pool.

The range is handed out in 4 KB pages by the page table of
`src/vxd/rdcuvpol.c`: first fit by physical address, pages zeroed when they are
given out, given back at once when freed, and kept for good when the core says
a controller may still reach them. The table is two bytes for each page, in the VxD's own
memory above 1 MB. It takes no byte of the DOS driver's resident part.

Publish separate per-controller halt, fence/readback and IRQ proofs,
and an explicit retained or safe-to-return result in the resident
hand-over block. Retention includes all unfinished callback references
and any kept core state for the remainder of the Windows lifetime.
On any outcome but `RDHO_EXIT_SAFE`, or none, leave the DOS XMS handle
locked across exit and USB off until a restart, also when every fence was
verified. `RdcuSvcDmaKeep` in a terminating VxD
alone cannot reserve physical memory after exit. At `1606h` consume
the generation-matched proof once before unlock and free. The other cases that
free and restart are those before any hardware access: a decline, Prepared, and
no answer at all (Pending), each with the rest of the result untouched. The VxD
publishes Running before its worker may touch a controller, so an offer that is
still Pending at `1606h` belongs to a Windows that gave up its start before the
VxD ran, for want of memory for one. A result that says Running and nothing after it
keeps USB off.

### 22.5.1 USB back after a Windows that failed while starting (studied, not built)

The wish: DOS serves USB again, with no restart, after Windows 3.x in 386
enhanced mode crashed or stopped while starting.

**What is served again already** (section 22.5): a Windows that declined the
offer with no reason given, gave up before the VxD ran (Pending), or ended
after `Device_Init` and before `Init_Complete` (Prepared). The VxD wrote no
controller register, and DOS starts the controllers at `1606h`.

**What is left** is a Windows that ends after `Init_Complete` published
Running. Either the VxD got `System_Exit` with no `Sys_VM_Terminate`, tried
to fence each controller it had started (a row reads `RDHO_UNFENCED` where
that failed) and published `RDHO_EXIT_RETAIN`, or it got nothing and the
result still says Running.

**What can be shown.** That no controller of the lost session reaches memory
DOS or a program uses: DOS keeps the pool locked until the restart, so every
address the VxD gave a controller stays reserved; DOS can clear Bus Master
Enable and read it back itself; and each core start halts and resets the
controller with Bus Master Enable off before it turns it on.

**What cannot be shown.** That the failed Windows left the rest of the PC as
it found it. The driver's resident part and its image in XMS may have been
written over, and its disks would then be written through them. The interrupt
controller's masks and the PIT's reload (the clock of a processor with no time
stamp counter) may be as Windows had them. Which control messages Windows 3.x
sends when it fails after `Init_Complete` has not been read, so it is not known
that any such end reaches `System_Exit`.

**Verdict.** Not shown safe as a whole. Nothing is built: a Windows that
reached Running and gave no safe exit keeps USB off until a restart.

**If the maintainers accept what cannot be shown,** the narrowest form is:
only with `1606h`, the offer's own generation and the VxD's published
`RDHO_EXIT_RETAIN` after `System_Exit` without `Sys_VM_Terminate` (it needs a
reason code of its own), with every eligible row clean, untouched or fenced;
the pool never freed; the controllers polled; a fenced-off row that is
`RDHO_UNFENCED` keeping every controller off; and no later hand-over to
Windows before the restart. A Running result with no answer stays as now.

### 22.6 Start (questions 1229 and 1328)

`Device_Init` validates the offer as in section 19.8, claims each eligible
controller's PCI identity and base address against configuration space, sizes
the memory window (Memory Space off while the size is read, the command and
address registers put back and read back), and maps it with `rdcv_map_ahead`, since Windows
3.x allows such a mapping only during initialization. It then calls
`rdcv_prepare`. No controller register is written. A failure declines the
offer, and DOS starts its controllers again at `1606h`. Where the command or address
register does not read back as it was, the decline carries a reason: the result is
then not untouched, and DOS keeps USB off until a restart.

`Init_Complete` calls `rdcv_arm`, publishes `RDHO_RUNNING` and wakes the
worker. The worker starts the controllers one after another through
`rdcu_poll_start`; each checks the row, the identity and the window again, the last two in
configuration space. Bus Master Enable stays as found: clear after DOS's
stop, and set where the firmware still has a controller `/WIN` left to Windows,
which the core's own start takes over. The xHCI core is granted the set. A
controller that fails to start ends as in section 22.3. Class drivers are bound before
the first controller starts. The controllers are polled, except under `/IRQ` in
Windows 3.1x, where a line of their own is used once they have started (section 22.11).

`rdcv_prepare` takes a small pool from VMM that this driver does not use: one
page. The heap is a fixed VMM allocation given to the helpers afterwards. It is
at least 512 KB (more where Windows has room, below), and 512 KB more for each xHCI controller Windows starts: that core keeps
its device and transfer state there and takes about 415 KB with a keyboard and a
mouse. A start that cannot have the memory is declined.

**More where Windows has room.** 512 KB is full with every part and several
devices: with a USB stick, a CD drive, a serial adapter, a keyboard and a mouse,
a camera's transfers were refused about 15 KB short, and a second stick would not
have fitted (measured, one UHCI, Windows 3.1x). Where `_GetFreePageCount` gives
1,024 free pages (4 MB) or more at the start, the heap is 768 KB instead of
512 KB, and 1 MB with the camera part. It is one piece; where it cannot be had,
the next smaller one is taken: 1 MB, 768 KB, 512 KB. The xHCI's 512 KB comes on
top of each. With the camera left out (`/NOCAM`) the first size tried is 768 KB,
also in an image built with the camera part. A machine with less than 4 MB free
keeps 512 KB. DOS asks Windows'
memory as before, for 512 KB. The memory is not taken for the camera's frames,
which are Windows' own pages.

While a program waits for a disk request, the controllers are looked at every
millisecond, not at each heartbeat of 10 ms, since a request has several steps.

### 22.7 Windows 3.0

USB inside Windows 3.0 in 386 enhanced mode is part of DOS release 1
(maintainers). That replaces the answer to question 1230, under which this
image declined every offer. `RDCUW30.386` is the same body as `RDCUENH.386`,
built from the same sources for VMM 0300h: the keyboard, the mouse, the disks
and the CD drives, the start, the stop, the fence and the limits are those of
the rest of section 22. Only what this section names differs.

| Item | Windows 3.0 |
|---|---|
| The clock | Section 6.2. The pinned helpers' `Get_System_Time` path, on the ordinary, not opted-in helpers. No core change. Core question 1691 closes the opted-in path to Windows 3.0; this driver never asks for it (section 22.2). |
| VMM services | `VTD_Get_Real_Time` is the only one missing. The image does not contain a call of it: `src/win386/rdcuvtim.c` answers the helpers' name for it from `Get_System_Time`, and nothing calls it once the helpers chose their clock. Every other service, number and flag is the same (section 6.10). |
| The pump and the events | The same time-out of 10 ms and global event (section 5). How late the time-out comes depends on VTD's interrupt period, which is not known for Windows 3.0: at worst a controller is looked at once each period of about 55 ms while nobody waits. That slows the start of a device and the first key of a burst, and loses nothing. While a program waits for a disk the caller's own pump looks every millisecond, whatever the time-out does. The diagnostic images write the number of pump passes, the time they span and the longest gap before `USB stopped`, and the times below. `VTD_Begin_Min_Int_Period` is in Windows 3.0 too and is added only if a reading shows a gap that matters. |
| The keyboard | `VKD_Force_Keys` and `VKD_Get_Kbd_Owner`, as section 7. |
| The mouse | `RDCUMOUS.DRV` unchanged: it finds the image by `INT 2Fh 1684h`, which Windows 3.0 has, under the same id. |
| The disks and CD drives | The same V86 entry (section 21). Windows 3.0 has no 32-bit disk access of its own. |
| Memory | The same: a fixed VMM heap of 512 KB or more (section 22.6), and 512 KB for each xHCI, taken at `Device_Init`, and the locked XMS block of section 6.3, which DOS now takes for this target too. A PC where either is refused gets the decline below. |
| `/IRQ` | Not served; the controllers are polled (section 22.11). |

**The memory Windows needs.** An offer that leaves Windows too little memory ends
its start: a PC with 8 MB and an earlier build got "Insufficient extended memory
available to run Windows" before the VxD ran (a single emulator reading, Windows 3.1).
So before anything is reserved the shell asks the XMS driver for the free memory
(function 08h), and the DOS core weighs it (`memory_for_windows` in `rdcuapid.c`,
the figures in `rdcuho.h`):

| Part | KB | From |
|---|---|---|
| Windows 3.1x itself, `RDHO_NEED_WIN31_KB` | 640 | Provisional, for 3.1 and WfW 3.11 alike. A PC with 10 MB and an xHCI, where Windows 3.1 started with an earlier build, leaves it 492 with the margin |
| Windows 3.0 itself, `RDHO_NEED_WIN30_KB` | 2,048 | Provisional. 1,024 for Windows, no reading yet, and 1,024 for the loaded copy of the driver's image, which is still there when the stub takes its pages (below) |
| The VxD's image, `RDHO_NEED_VXD_KB` | 1,072 | The image with the pages its sound part takes at its start (`RDCU_VSND_PAGED_KB`, 24: the sound engine's, synthesizer's and class records' buffers, which as zero data would count against what Windows 3.0 can load). The 24 KB count where the sound part is linked. `build-win386.py` fails any build where the image and those pages take more than the figure; with any optional part linked, and without `--images-only`, it also fails one where they take over 256 KB less (below: the margin until the figure is set again); the Windows 3.0 image is also held by the size of what is loaded for it (below). A refused block leaves USB sound and MIDI off and the rest of the driver starts |
| The disk requests' buffer, `RDHO_NEED_BUFFER_KB` | 64 | Taken at `Device_Init`, below |
| Its heap, `RDHO_NEED_HEAP_KB` | 512 | Section 22.6 |
| Each xHCI not left off, `RDHO_NEED_XHCI_KB` | 512 | Section 22.6 |
| The offer's own block, `RDHO_NEED_DMA_KB` | 1,028 | Section 6.3. It must also fit the largest free block |
| Margin, `RDHO_NEED_MARGIN_KB` | 64 | A choice. It covers what the other rows do not: a Windows that needs more than its provisional figure on some PC, and memory another program takes after the look. With the sound, camera and serial parts in the image, a PC with 10 MB and an xHCI (3,648 KB free) no longer gets an offer, and Windows runs on it without USB. That is accepted: the design size is 16 MB |

For Windows 3.1x that is 3,364 KB in all without an xHCI, 3,876 KB with one and 4,388 KB
with two; for 3.0, 1,408 KB more (4,772 KB without an xHCI). By calculation the emulated PC with HIMEM alone and the
driver's default pool has free, and with a disk cache of 2 MB that keeps its memory:

| PC | Free | With the cache |
|---|---|---|
| 8 MB | 1,600 KB: no offer | no offer |
| 10 MB | 3,648 KB: no xHCI (3.0: no offer) | no offer |
| 12 MB | 5,696 KB: up to four xHCIs (3.0: one) | 3,648 KB: no xHCI (3.0: no offer) |
| 16 MB | 9,792 KB | 7,744 KB |

A PC with 16 MB passes in both columns with up to five xHCIs. A memory
manager's own needs come off these figures. With less than the need DOS makes no offer:
it stops its controllers, Windows starts as with `/NOVXD`, and USB is served again
after it. The check of the companion's drive guards an offer alone and is not made. The
check of the loader's drive is (section 19.8): Windows is refused, before the stop, where
DOS serves the drive its loader came from. `/NOVXD` makes neither check: it keeps the
compatibility path, with the BIOS boot guard alone. The log has the figures at every start, under `/NOVXD` too, where they are
looked at and nothing is decided:

`dos: memory for Windows: free XMS T KB, largest block L KB; needed N KB: Windows W, its USB driver D, margin M: enough` (or `too little, no hand-over`)

The free memory is what the XMS driver has when the shell looks. A program that gives
memory back at the same broadcast, as a disk cache does, can do so after the look, so
the figure can be too low, never too high.

**The size Windows 3.0 can load.** Free memory is not enough for Windows 3.0. An image of
816 KB (code, data and BSS in whole pages) ended its start with the same "Insufficient
extended memory available to run Windows" before the VxD ran, with 8, 16, 32 and 64 MB, and
with no DOS driver loaded. Images made for the purpose, named by `device=` lines beside a
standard installation's own VxDs, gave the rule (emulator readings):

| Images | Result |
|---|---|
| One of 804 KB; three of 264 KB (792 KB together); one of 648 KB and two of 72 KB (792 KB) | Windows starts |
| One of 816 KB (this driver's), of 824 KB (code) or of 820 KB (nearly all BSS); four of 264 KB (1,056 KB); one of 264 KB and one of 648 KB (912 KB) | The message, with no VxD run |

These images, this driver's among them, had every object marked executable. So that limit is
on the executable objects of all VxDs together: Windows 3.0 puts the objects of every VxD into
two areas by their marking, and an object marked readable, writable, shared and not executable
goes into the second, which Windows' own VxDs leave nearly free; code runs there, the 386
having no no-execute bit. The fact is USBWIN 1.3's, from its build and manual
(`docs/legal-provenance.md`); read here in QEMU on 16 and 32 MB (single readings): beside
this driver's image of 720 KB so marked, a standard installation started with a further
760 KB of executable objects, with a further 160 KB of others, and with each of WINAUDIO's
and AUDIOWIN's `.386`, which it does not start beside with this image marked as the linker
leaves it ("Insufficient extended memory"). Where either area ends was not measured further.
The checked link of `RDCUW30.386` is marked so, all its objects (`build-win386.py`); what
ships is made from it, as described below. `RDCUENH.386`
keeps the linker's marking: by the same source Windows 3.1's second area is the small one.
So the 3.0 image must not be offered to Windows 3.1, where a `/WINVXD:30` left from
Windows 3.0 would now stop Windows' start and not merely load an image that declines. The
DOS driver keeps DI of `1605h` (the starting Windows' version): at 3.0Ah or above it
offers `RDCUENH.386` in its place where that file lay beside the 3.0 image at loading, and
otherwise nothing, so that Windows starts as with `/NOVXD`; the log says which.
The splitting of the driver into several VxDs does not help with either area. Windows 3.1
loads the image of 816 KB. Hence:

- the disk requests' buffer of 64 KB is not in the image: `rdcuvdsk.c` takes it at
  `Device_Init` from `_PageAllocate`, fixed and zeroed, and keeps it until Windows ends.
  Refused, the disks are not served in that session and the rest is;
- `RDCUW30.386` is compiled for size (`-os`), which saves 32 KB;
- every image is linked without the functions that nothing calls (below);
- the areas the image's parts would take are no longer held by the build: the stub below
  leaves almost nothing of the image in them.

**Without what nothing calls.** Both targets, with and without the bridge, compile every C
unit with `-zm`, each function in a segment of its own, and link with `option eliminate`, as
the DOS image is (record 0002, section 4.52). The descriptor's export is the root, and a
relocation is a use, so a function reached from assembly or through a table stays. Only code
goes: the data segments keep their sizes. A unit of which nothing is called is compiled and
linked but named by no line of the map; `build-win386.py` lists those (`UNCALLED_UNITS`) and
fails on any other difference from the link's units. With the sound, camera and serial parts
the images are 92 to 96 KB smaller in Windows (record 0054, section 10). `RDHO_NEED_VXD_KB`
is 1,072 while the parts of release 0.1.1.0 are added; it is set from the images once they
are merged, and the build's margin of 256 KB narrowed with it.

**Windows 3.0 without its loader's limit** (studied, not built). Of the 1,008 KB `mkstub.py` allows
for what is loaded for the stub image (the objects' bytes from the file and the relocation
table, each rounded up to whole pages), the image without what nothing calls takes 844 KB, 852 KB with the bridge. Were more
needed, the stub could read the objects from a file of its own at `Device_Init` into the
pages it takes, in place of the loader: the image's work at `Sys_Critical_Init` is to clear its
zero data, keep the DOS driver's reference and set its own starting state, so the stub would
call its control procedure with that message itself before `Device_Init`'s. The image
would then be in memory once instead of twice until `Init_Complete`, and the DOS driver would
not change. Reading a file from a VxD on Windows 3.0 has not been tried, and a missing or wrong
file would have to decline as now. Having DOS load the image into extended memory would need
resident code in the shell and save the second copy only if the image ran where DOS put it.
Windows 3.1 sets no such limit here: `RDHO_NEED_VXD_KB` is this driver's own count.

**Behind a resident stub.** `AUDIOWIN.386` takes 292 KB of the second area and 596 KB of
the first, and the driver's image does not fit beside it in either. `RDCUW30.386` as shipped
(and `RDCUW30B.386`) is therefore made by `scripts/mkstub.py` from the checked link:

- every object of the linked driver is marked init-discardable, which the loader puts
  outside both areas and frees after `Init_Complete`; a table of its relocations is one
  more such object;
- the only object that stays is the stub (`src/win386/rdcuvstub.asm`, under 1 KB), which
  holds the device descriptor. At `Sys_Critical_Init` it checks the table's sum, takes
  pages with `_PageAllocate` (fixed, zeroed), copies the objects there, applies the
  relocations and jumps into the copy's control procedure. Uninitialised data is in those
  pages alone;
- refused (no pages, or a table that does not check), the stub serves nothing and answers
  the DOS driver's offer with "declined", only where the block at the address it was given
  is that offer, at this build's offset and with this build's package (`rdcu_vxd_identity`).
  Windows starts.

The loaded objects stay until `Init_Complete`, so for that long the image is in memory twice.

What Windows 3.0's loader limits for them is their size in memory, zero data past the bytes
in the file included, summed over every VxD's: 1,024 KB started and 1,032 KB did not, alone
and beside `AUDIOWIN.386` (a test VxD, QEMU, 16 MB, single readings), and 1,040 KB did not
with 32 MB either. The stub image's zero data is in its own pages and not in these objects.
`mkstub.py` holds them to 1,008 KB. So the DOS driver no longer looks for `AUDWIN$`:
it offers Windows 3.0 the image with AUDIOWIN loaded as without it. Where 3.0 is offered
nothing (no `/WINVXD:30`), a `WIN386.EXE` on a disk this driver serves is refused as before
any offer. All of this is emulator reading: Windows 3.0 with this stub has not been run on
a real PC.

A PC whose other VxDs take more than what is left still gets the message, and Windows 3.0
does not start in 386 enhanced mode with the driver's VxD. DOS cannot see it beforehand;
after it, DOS says that Windows ended before the driver started (below).
`/NOVXD` leaves the VxD out, and Windows starts without USB.

**The times of a diagnostic image.** Before `USB stopped` it writes a second line,
`USB times: timer counts C pass us P interrupts off us I`, each number in eight
hexadecimal digits (`rdcuvexe.c`, `rdcuvfig.h`, with `RDCU_TEST_TRANSFER` alone;
a normal image has none of it).

| Figure | What it is | What it leaves out |
|---|---|---|
| C | The largest count read from the PC's timer 0 at the start of a pump pass, in counts of 1/1,193,182 s. The timer's period, which VTD sets, is at least that. | What had passed since the interrupt when the pass began. Where every pass comes late in the period, that is much of it. It does not say how often the period changed. |
| P | The longest pump pass, from the first of this driver's code in it to the end of its work, in time that passed: interrupts taken meanwhile are in it. | The pinned helpers' few instructions before and after. |
| I | The longest section with interrupts off in the VxD's own units: the exclusion around its tables, all that a controller core or a class core does under its lock (`RdcuSvcCtlLock`), and the /IRQ hardware procedure from its entry. | The pinned helpers' own sections, a stall of 3.1x's `rdcv_udelay` among them unless it is made under the lock, the clock's in `rdcuvtim.c`, VMM, VTD, VPICD and every other driver. It is not the PC's interrupt latency. |

P and I are taken with the time stamp counter where there is one, whose rate is
taken up to about 5 per cent high, so they read low by that much. Without it 3.1x's
come from VTD, and 3.0's from `Get_System_Time`: whole milliseconds, and I may miss
a timer period. A run whose stop is not clean writes no line.

**The decline.** The image declines before any controller access when the
version is not 0300h, the clock check fails, the memory or a register
window is refused, or the DOS core's tables cannot be mapped. The controllers stay halted while Windows runs. The matching
`1606h` outcome proves the DOS stop still holds and DOS starts
eligible controllers afresh unless /WIN was given. DOS prints the applicable notice once per Windows session at `1606h`; Device_Init
has no user interface. The first form needs proof of the DOS restart:
each controller DOS had let go is started again, one at least. The
start is made in the background, so the notice waits for it, 5 s at
most. Without /WIN, when the restart is not proved, DOS shows neither
notice below, and the driver's log has the controller's failure
(record 0002, section 4.13). The DOS core tells a decline by the
terminal answer in the offer's result, which the shell's revocation leaves; there is
none after a decline. The same notice is given where DOS could not reserve the VxD's memory
from XMS, so that Windows got no offer. After a clean session DOS shows nothing.

**What stays out.** `/IRQ`, which Windows 3.1x has (section 22.11). What Windows 3.1x
does not get either: starting Windows from a disk this driver serves, a swap file on a
USB drive, and devices other than keyboards, pointers, disks and CD drives. On a processor without a time stamp
counter, a core's own time limit can end early (section 6.2).

**What only a Windows 3.0 guest can show**, each fatal to this section if it fails:

1. The clock check can fail all three of its tries at one start and pass at the next (two
   emulator readings on Windows 3.0: one on a Pentium with 12 MB, one with `-cpu 486`). A
   failed check has taken nothing, so the VxD makes the preparation again, from `rdcv_init`,
   up to three times in all (`rdcuvxfr.c`), and declines after that, as below. `rdcv_init`
   forgets the register windows not mapped yet, so each preparation asks for them again. The helpers'
   bounds are the core's and are not changed.
2. `_MapPhysToLinear` at `Device_Init` maps the register windows, the DOS core's tables
   and the 1 MB XMS block. The 3.0 kit has the service and says nothing about its limits.
3. `_PageAllocate` gives the fixed heap on 8 and 16 MB.
4. Forced keys, the priority event into the System VM, and the V86 callback behave as on 3.1.
5. Interrupts are on at `Sys_VM_Terminate`, so that the ordered stop runs. Otherwise
   every exit ends in the fence, with USB off until a restart.

The words are in the DOS core's memory, above 1 MB. At `1606h` the
resident part asks the core whether there are any (`RDCU_TA_HO_NOTICE`
with no character); the core chooses them then and writes them to the log.
They are not written to the screen there: Windows sets the screen again
after the broadcast, and on Windows 3.1x words written at `1606h` were
gone when the prompt appeared (an emulator reading). The next time DOS
waits for console input (`INT 28h`) outside Windows, the resident part
asks for one character after another and writes each through the BIOS, on
a new line, once. It does not call DOS's character functions, which are
not to be called at that point. The cursor is left on a new line, where
the user types. A batch file or a program that follows `WIN` without
waiting for input puts the words off to DOS's next wait, and the log has
them whenever that comes. Words still waiting when Windows ends again (`WIN` twice in a
batch file) are kept where the later Windows had USB. Where it had none either, its own words
stand, or none where DOS's restart is not proved, since the earlier ones could then claim
what is not so. A line editor that
reads the keyboard by
`INT 16h` alone, and makes no `INT 28h`, puts them off the same way. All of
this is done also where USB stays off (section 22.3), past the closed gate
for those calls alone, in which the core reads its own memory and touches
no controller. After a clean exit of Windows the core has nothing to say,
and nothing is printed.

The real- and standard-mode USB routes of section 19.5 continue
without /WIN. The 16 MB standard-mode readings support the notices' standard-mode sentence. The single emulator readings in
`docs/testing/dos-host-dos-modes.md` cover Notepad stick read/write in
real and standard mode and a machine restart at Windows 3.0
standard-mode startup with 64 MB. The single emulator readings in
`docs/testing/dos-host-win3-mouse.md` cover USB mouse and keyboard
in standard mode and reproduce the above-16 MB restart at 32 MB
with and without a USB driver. The memory fix is left out under
roadmap question 3.

| Condition | Notice (approved by the maintainers) |
|---|---|
| Without /WIN, DOS restart proved | USB was not available while Windows 3.0 ran in 386 enhanced mode. USB is served again now. Under Windows 3.0, USB devices work in standard mode (WIN /S). |
| With /WIN | USB was not available while Windows 3.0 ran in 386 enhanced mode. USB stays off, as /WIN asks. |

The answer is still pending where Windows ended its start before the VxD came
to its own, on Windows 3.0 and 3.1x alike, for example with too little memory
for its VxDs. DOS tells that from the offer's result, whose phase the
revocation leaves, and says so in place of the notices above, after the same
proof of its restart:

| Condition | Notice (approved by the maintainers) |
|---|---|
| Answer pending, without /WIN, DOS restart proved | RDCUDOS: Windows ended before its USB driver started. USB is served again now. If Windows reported too little memory, remove other device= lines from the [386Enh] section of SYSTEM.INI, or start RDCUDOS with /NOVXD. |
| Answer pending, with /WIN | RDCUDOS: Windows ended before its USB driver started. USB stays off, as /WIN asks. If Windows reported too little memory, remove other device= lines from the [386Enh] section of SYSTEM.INI, or start RDCUDOS with /NOVXD. |

| Condition | Notice (approved by the maintainers) |
|---|---|
| Any exit whose stop is not proved clean (section 22.3) | RDCUDOS: USB is off until the PC is restarted. |
| Too little memory for Windows with its USB driver, any Windows, DOS restart proved | USB was not available in Windows: too little extended memory was free. USB is served again now. |
| The same with /WIN | USB was not available in Windows: too little extended memory was free. USB stays off, as /WIN asks. |

### 22.8 Host tests and altered copies

| Rule | Host test | Altered copy |
|---|---|---|
| The stop through the real helpers (22.1, 22.2) | `stopmod.c` links the pinned executor, clock, VMM, PCI and heap helpers on the core's own fake VMM. A worker parked in a long wait is ended, the phases run in order once for each controller, waits inside them complete, and `rdcv_stop` finds nothing active, with and without a time stamp counter and with the timer interrupt held. A stuck phase ends at `RDCU_STOP_MS` with every started controller fenced. | Skip the drain, ask a polled controller to move its delivery, drop the limit, publish safe after a time-out, or let one failure end the other controllers' stops. |
| The fence is read back (22.3) | `stopmod.c`: a command register that keeps Bus Master Enable gives `RDHO_UNFENCED`; one that clears it gives `RDHO_FENCED`; a controller not started is not touched. | Use `rdcv_contain`, take its return as proof, or fence only the first controller. |
| Late service (rule 2) | `stopmod.c`: a gap over the limit logs once and the controllers stay started; a second gap logs nothing. | Stop on a late pass, or log each time. |
| Waits (22.2) | `hostmod.c` and `stopmod.c`: no wait ends before its time over many pieces; the cancel word ends a wait within a piece, and wins over a signalled event, which stays signalled. | End a wait early, or ignore the cancel word. |
| Windows 3.0's clock (6.2, 22.7) | `stopmod.c` runs every scenario for both targets, on 3.0 through `rdcuvtim.c` and the helpers' `Get_System_Time` path, with and without a counter. With timer periods lost with interrupts off and caught up later, the cores' count never goes back, never runs fast and stays within its rate; time-outs served once in 55 ms do not multiply a wait; the stated resolution fits the clock. `caught-up`, for both targets and without a counter: a timer period caught up at each point of a sleep, a stall, a class core's sleep and its event wait leaves none of them short. `hostmod.c`: a core's deadline is waited for on the pump's clock. The times of a diagnostic image are held to a pass of 9 ms, a locked section of 4 ms and a timer of 20 ms. | `Get_System_Time` for the cores' count, a clock that goes back, a late pump that counts for nothing, a resolution too fine, a deadline on the wrong clock, each lengthening left out, a stall made from the clock, the lock left out of the times, a pass never ended, the timer's bytes in the wrong order. |
| Windows 3.0's offer and exit (22.7) | `vxdmodel.c`: both images prepare on their own version and offer. `initmodel.py`: the memory is reserved for a 3.0 offer and a clean exit starts DOS again. `ctmodel.c`: the notice comes after a decline alone. | The version and the target swapped, no memory for 3.0, a clean 3.0 exit refused, the notice after a session that had USB. |
| DMA pages (22.5) | `enhpoolmodel.c`: alignment, boundary, reuse after free, kept pages never handed out, nothing outside the range. | Free kept pages, or skip the zeroing. |
| The memory Windows needs (22.7) | `ctmodel.c`: the sum at its edge for each Windows, an xHCI, one left off, and no block for the offer; the notice. `initmodel.py`: the look comes before anything is reserved or stopped, too little gives a start without an offer, and `/NOVXD` only looks. | Reserve with too little, leave out a part of the sum, count a controller left off, reserve under `/NOVXD`. |
| The exit on the DOS side (22.5) | `initmodel.py`: an offer Windows never answered gives USB back, a changed result or one left at Running does not. `enhxmsmodel.c`: a retained or missing outcome keeps the lock and USB off. | Unlock on VxD exit, or accept a stale generation. |

Guest readings use Windows 3.0, Windows 3.1 and Windows for Workgroups 3.11 on MS-DOS 6.22:
start and leave Windows with USB back in DOS, keyboard and mouse in Windows
and in a DOS box, a controller that stops answering, and a second start in the
same DOS session.

### 22.9 Open items

- The DOS 1606h consumer accepts only CLEAN with IRQ_PROVED for eligible
  rows. FENCED retains the locked pool with the DOS gate closed, which is
  the rule of question 1328. Selective takeback stays out.
- Close takes the executor slot out of service under the lock and retains the
  controller if Deferred still owns it.

### 22.10 The input slice (task 7.3, DRAFT)

This slice connects the HID glue's reports to VKD, VMD and the Windows
mouse driver, in both images.

What is built:

- `src/win386/rdcuvinp.c` holds the host. The HID glue's
  `rdcu_key_event` reaches the key translator, whose `plat_key` queues
  set-1 bytes by HID adapter slot under section 7's rules. The queue then
  asks for its own input global event. `OsMouseInput` turns the HID
  core's button transitions into a button state. It reads
  `VMD_Get_Mouse_Owner` for each report: the System VM is Windows, another
  VM is a DOS owner, and no VM is no owner. Each report takes the
  section 8.2 producer or the mailbox route of section 8.3.
- The input global event reads `VKD_Get_Kbd_Owner` and the focus VM's
  `CB_VM_Status`. It forces the queue with `VKD_Force_Keys` and keeps the
  suffix VKD did not accept for a later event. It reads the focus VM's
  shift byte at `0:0417h` through `CB_High_Linear`. The event then gives
  the System VM callback its eligibility signal after a refused PM
  entry. It never calls into the HID class.
- The deferred class tick runs after `RdcuClCbTick` in the same
  deferred reservation. It applies a lock-light change through
  `HidSetLeds` and asks for the input event when keys remain, a light
  read is due or the callback waits for eligibility.
- Each mouse post goes to `Call_Priority_VM_Event` for the System VM with
  `High_Pri_Device_Boost`, `PEF_Wait_For_STI` and `PEF_Always_Sched`.
  Its reference dword is the post's ID, and the post's generation and
  ownership interval are kept in one of four slots by ID. A callback
  whose slot now holds another ID is refused. A reused slot cancels its
  older event if that event has not been entered. A post VMM does not
  schedule is retried on the next eligibility signal, as after a refused
  PM entry.
- The callback runs `rdcu_mouse_dispatch` with the section 20.8 order:
  `Save_Client_State`, `Set_PM_Exec_Mode` when entered in V86,
  `Begin_Nest_Exec`, the registers in the client's low words,
  `Simulate_Far_Call` and `Resume_Exec`, `End_Nest_Exec`,
  `Set_V86_Exec_Mode` if switched, and `Restore_Client_State`.
- The deferred class tick first moves a Prepared offer to Running:
  the mailbox is bound and PM registration opens once the offer this VxD
  prepared publishes `RDHO_RUNNING` with the same generation and is still
  active in the resident shell. Admission is tried after that step.
- Sys_VM_Terminate and System_Exit close delivery before the callback is
  retired. They cancel the pending input event and every priority event
  not yet entered, and drop the queued keys.
- `RDCUMOUS.DRV` in enhanced mode finds `RDCUENH.386`'s PM entry by
  INT 2Fh `1684h` with `BX=6D40h` and registers `MouseCallback` with
  function 1, `CX:DX`. It keeps the entry only when the VxD accepts.
  Disable calls function 2 first. `MouseCallback` arrives from WINUSB
  1.2's lines for `WINUSB.386` (`winmouse.asm` 207 to 216, 227 to 232,
  665 to 669 and 1069 to 1099, adapted), with this repository's VxD id
  the PS/2 lines apart (section 8.4). Without that VxD the driver gives
  no USB mouse and
  the PS/2 mouse alone moves the pointer.

#### New assembly

`src/win386/rdcuvmm.asm` gains the wrappers of `Get_Sys_VM_Handle`,
`VKD_Force_Keys`, `VKD_Get_Kbd_Owner`, `VMD_Get_Mouse_Owner`,
`Call_Priority_VM_Event`, `Cancel_Priority_VM_Event`, the nested
execution services and the two callback thunks. They are written new,
with registers as `VDAG31.TXT` gives them. Each preserves the registers
with `PUSHAD` and returns through the saved `EAX`. The nested execution
wrappers load `EBX` with the VM handle and `EBP` with its client frame.
The priority event thunk passes `EBX`, `EBP` and `EDX` to C.
`tests/win386/enhinalt.py` holds each wrapper's instructions and the
driver's registration, Disable and callback to these rules, and altered
copies must be refused.

#### Host checks

`tests/win386/enhinlive.c` runs the host against fake VKD, VMD and VMM
services through the real key translator and producer: the gate, the
move to Running on the published phase,
key retry of the unaccepted suffix, focus creation and blocking, lock
lights on the period and in the pump, motion, buttons, wheel and tablet,
V86 entry, the DOS owner, owner change with a held button, an
unscheduled post, slot reuse, close, client registers and two keyboards
holding one key. `enhinalt.py` runs 33 altered copies of the host and 18
of the wrappers, the input thunk's routing, the bindings and the driver; each must fail its named check.

#### What the readings settle

Delivery opens when the offer is Running with PM admission open. The driver
reads the lock lights every 10 class ticks. The readings of task 7.3-R settle these
points, which this slice does not decide:

- That `VKD_Force_Keys` from a global event types in the focus VM, passes
  VKD's hot keys and keeps the shift byte current (section 15, item 11).
- Whether USER calls the mouse driver's Enable before the offer runs.
  A refusal is not retried, so an early Enable leaves Windows without
  the USB pointer until the next Enable. If the reading shows the early
  case, the registration path needs a retry before admission opens.
- The System VM callback's latency under `High_Pri_Device_Boost` with a
  busy DOS session, and whether `PEF_Wait_For_STI` delays a release past
  an ownership change.
- The DOS-session route of section 8.3: VMD ownership in windowed and
  full-screen sessions, and the INT 33h event handler of question 149.
- Two USB mice share one button state, as the DOS host's `rdcuhid.c`
  does. A press held on one mouse is released by the other's release.

### 22.11 IRQ slice: what is built and what each reading settles (DRAFT)

Built and read in host models, and in an emulator: one reading each, on MS-DOS 6.22, of the
disk work on a USB stick with /IRQ given, on Windows 3.1 and on Windows for Workgroups 3.11,
read on commit `2ea55a26`. With UHCI, OHCI and EHCI the driver used the controller's line and
counted interrupts served on it, the exit was clean and DOS served the line again. With an
xHCI the controller stayed polled, and DOS served the line before and after. Not read in a
guest: a shared line, a refusal by VPICD, a limit met, and a line given up. FreeDOS 1.4 as
tested (kernel 2043, FAT32 386 build) did not start Windows in 386 enhanced mode, with or
without the driver (`docs/testing/dos-host-transfer.md`, "FreeDOS 1.4"), so no /IRQ reading
is made on it.

- **The offer.** Under /IRQ, and for Windows 3.1x only, DOS's classify writes
  the line and the exclusive owner into a row after the 1605h stop. The line
  must have been let go masked by stage 4 and have no foreign PCI function. Its
  vector as the driver found it at loading must point into the BIOS
  (F0000h to FFFFFh): any other handler is a device's that polling does not serve.
  Every controller of the stage 4 table on the line must be admitted, the table
  must list every controller, the line's vector must still enter the shell
  first (its segment), and the PIC must read the line masked. The shell asks
  nothing new and keeps its size.
- **DOS's own stacks.** MS-DOS puts its interrupt stacks (`STACKS=`, on by
  default) before the hardware vectors once CONFIG.SYS's drivers are loaded, so
  the vector then enters DOS first. `rdcu_irq_below_stacks` looks through that
  one handler: its segment is a type S block of DOS's data named by the
  paragraph before it, and it begins as a shared interrupt handler (EBh, the
  handler before it, 424Bh). The handler it names must be the shell's. Any other
  owner, and FreeDOS's stacks, leave the line polled. DOS logs the line, the
  vector, the handler below the stacks and the PIC masks, given or not.
- **DOS's side of the reading.** DOS serves the line only while a program runs
  outside DOS (record 0004, section 17). At the prompt and in a copy it polls, so
  the reading types keys while a program waits outside DOS.
- **The check.** The VxD refuses an offer with a line without an owner, an
  owner it does not know, a line stage 4 cannot admit, or a line without /IRQ.
- **The plan** admits a line on Windows 3.1x only. Every row naming the line
  must be an eligible UHCI, OHCI or EHCI. An xHCI or a function Windows does
  not own leaves the line polled. Windows 3.0 never plans a line.
- **The start.** The pinned UHCI, OHCI and EHCI cores switch delivery on only in
  the mode their start was given and enable it inside the start. This
  supersedes section 20.3's start with `RDCU_IRQ_NONE` for a controller on a
  planned line. Before its start the worker virtualizes the line once with a
  non-shareable descriptor, masks it, reads the PIC masked and publishes the
  controller in the handler list. The controller then starts with
  `RDCU_IRQ_LINE` and is moved to `RDCU_IRQ_NONE` at once, as DOS's stage 4
  does (record 0004, section 14). A failed start leaves the handler before
  `RdcuCtlClose`. A mask that does not read back starts the controller polled.
  Once all of the line's controllers have started, the worker unmasks the line
  and asks each for `RDCU_IRQ_LINE`. A refused virtualization, as for an IRQ
  another VxD holds, touches nothing and every controller on the line starts
  polled. A refused `RDCU_IRQ_LINE` asks `RDCU_IRQ_NONE` and keeps the handler
  until that proves the source masks. So does a start whose move to
  `RDCU_IRQ_NONE` fails: the core may have cleared its enables, so it is never
  switched on again and is polled at once.
- **The handler, its limits and the end** are section 22.4's.
- **The poll path** calls `RdcuCtlInterrupt` only for a controller that is told
  polled, and with the handler excluded where the controller has one. Deferred
  service and its deadlines go on as without a line. An interrupt asks for the
  pump at once, so its work does not wait for the next heartbeat.
- **The binding.** `src/win386/rdcuvmm.asm` has the hardware procedure's thunk
  and the wrappers of `VPICD_Virtualize_IRQ` (0003.0001), `VPICD_Phys_EOI`
  (0003.0004), `VPICD_Physically_Mask` (0003.0008) and
  `VPICD_Physically_Unmask` (0003.0009), in the Windows 3.1x image only.
- **What DOS sees.** A clean row is `RDHO_CLEAN` with `RDHO_IRQ_PROVED`, also
  when it had a line: the proof is folded into the outcome, and the layout does
  not change.

| Rule | Host test | Altered copies |
|---|---|---|
| Lines, limits, handler and proof (22.4) | `irqmod.c`: `rdcuvirq.c` on a fake VPICD, PIC and controller core | `irqalt.py` |
| The same through the pinned helpers | `stopmod.c`: two controllers on one line; an interrupt brings the pump without a heartbeat, a storm ends in polling, and the stop, a mask still owed, a line that stays open, opens late or is never masked by VPICD, and a fatal exit. The helpers' own IRQ span refuses | `stopalt.py` |
| The offer's line | `vxdmodel.c`, `ctmodel.c` | `vxdalter.py`, `ctalter.py` |

What a guest reading must settle, on Windows 3.1 and WfW 3.11 with UHCI, OHCI
and EHCI on a line of their own, with the polled run as its control
(`irq_verdict` and `read_irq` in `tests/dos-host/enhancedrun.py`):

| Question | What the reading shows |
|---|---|
| `VPICD_Virtualize_IRQ` accepts the line on the work stack after `Init_Complete` | The log names the line. A refusal shows as a run that stays polled |
| `VPICD_Phys_EOI` inside the hardware procedure ends the interrupt, and the next one comes | The count of claimed interrupts at the end, in the hundreds or more for the disk work |
| The line is given back to DOS | A clean exit, USB back in DOS, and DOS using the line again. That does not show that the mask held until then, since DOS masks the line again: the mask trace of task 7.6-R in `docs/roadmap.md` is what shows it |
| The limits are never met in normal work | The line is not given up |
| A line shared with another function, an xHCI and a run without /IRQ stay polled | No line named in Windows, and USB works |

## 23. Optional parts and the forwarded interface calls (DRAFT)

Serial ports (tasks 14.5, 14.6, 14.9 and 14.10), sound and MIDI (Phase 8), cameras (Phase 9) and the Bluetooth bridge are parts a user chooses. Keyboard, mouse, disks and CD drives are not: they are served as sections 7 to 9 say whether a part is chosen or not, and a part that is left out, missing or refused changes nothing of them.

**The interface.** `src/include/rdcuvpart.h` is the whole of what the core and a part know of each other: two tables of entries, one of the core's services and one of the part's, and one entry point that gives the second for the first. All entries run on the core's work stack, one at a time.

**The calls.** While Windows runs, the DOS driver's resident part answers the programming interface with `RDCU_E_AWAY` (section 9). For the functions of the parts (`50h` to `58h`, `60h` to `64h`, `80h` to `83h`) it hands the request block on through the V86 entry of section 21.1 with the selector 3, its status set to `RDCU_E_AWAY` first. The VxD copies the block and at most 64 KB of its buffer through the calling machine's memory, with the bounds of section 21.2, calls the part that owns the function and copies back the block and `retlen` bytes. With no such part the block is not touched, so a program sees what it sees today. A 16-bit program in protected mode reaches the same entry through DPMI's real-mode interrupt call, as its callers do in standard mode. A ring a program keeps (record 0035, section 3) is not copied: the part maps it, locked, until the stream closes, the machine ends or Windows ends.

**Rings, built.** The pages of a ring are locked by the core in the V86 callback, before the call goes to the worker: there the machine's memory may page in, which it may not under the worker. `_LinPageLock` and `_LinPageUnLock` (VMM 63h and 64h) are given the pages of the machine's high-linear alias, so the address is good in every machine. A ring the part did not map is unlocked when the call returns; a mapped one when the part unmaps it, when its machine ends, or at the part's stop. **New assembly** (D43): the two calls of these services in `src/win386/rdcuvmm.asm`, beside the other VMM calls of the file, since a C unit cannot issue a VMM service call.

**A part that is not as it should be.** A part that is missing, has no entry, gives no table or a table of another version or size, or names a range that is not its own or is taken, is no part; so is one whose start says no. Its functions stay unanswered (`RDCU_E_AWAY`) and the core's start goes on. The core publishes a range only after that part's start returned zero. What a part allocated or mapped is counted for it and taken back after a failed start and after its stop, and a machine's mappings when the machine ends. The exception is the sound part's pages, which stay until Windows goes: its class rows stay registered, and their service and a detach that waits still reach the records there. The parts are told of the end of each machine that has called one of them. The core holds 64 such machines at once and marks a machine's own place when it ends, so no number of ends between two passes of the worker loses a notice; a call from a machine past the 64, or under a handle whose last owner the parts were not told of yet, is answered busy and reaches no part. A ring locked for a call is unlocked at once where its machine ends before a part mapped it. The entries do not wait (the header): the core cannot recover from one that does not return, so a part is built and shipped with the driver and is no extension point for others.

**Memory.** A part's code, data and buffers count only where it is chosen. How a part is brought into memory depends on the room Windows 3.0 has for VxD images and is recorded here when the readings are in.

**Tests.** A host model holds the forwarding to the bounds of section 21.2 and to the three answers: no part, a part, a part refused at its start. An altered copy that writes back without a part, or past `retlen`, must fail.

## 24. The USB Tree and safe removal in enhanced mode (DRAFT)

In 386 enhanced mode `RDCUTR16.EXE`, `RDCUTRFS.EXE` and `RDCUTRDO.EXE` show the devices the enhanced mode driver serves and stop a USB stick or disk for its removal. A program's own USB transfers (record 0045) stay unanswered.

### 24.1 The calls

The interface's numbers and structures are record 0007's, unchanged. While Windows runs the resident part hands on, through the entry of section 23, `RDCU_FN_USBTREE` to `RDCU_FN_INPUT` (`10h` to `15h`), `RDCU_FN_DISKS`, `RDCU_FN_RAWREAD`, `RDCU_FN_UNITS` and `RDCU_FN_BIOSMAP`. These are no part (section 23): the core answers them, and they are there whatever parts are chosen.

`RDCU_FN_INFO` is answered by the resident part from its kept copy as before, then handed on, and the VxD writes the present counts over the kept ones. The state stays `RDCU_ST_WINDOWS`, so that a program that asks only for the state is told what it was told before. A program knows that the tree is served by asking for it: `RDCU_E_AWAY` means it is not.

The log (`30h`), the options (`40h`, `41h`) and the log's export (`42h`) stay unanswered: the enhanced mode driver keeps no log. The programs disable the mouse speed there.

### 24.2 Callers, buffers and time

The entry is run inside a critical section, so two virtual machines that ask at once are served one after the other; `RDCU_E_BUSY` is left for a request given up and still out, and the programs ask again a few times. A real-mode or V86 caller passes its own segment and offset; a program in protected mode passes DOS memory through DPMI's real-mode interrupt call, as in standard mode. The buffer is copied through the caller's memory with the bounds of section 21.2.

A device arrives and leaves on the work stack, and a call is answered on the work stack without a wait (the sector read apart), so one answer is of one moment. Between two calls the list may change: `RDCU_E_SMALL` and `RDCU_E_NODEV` are what a program then gets. A device's id is its place in the driver's table plus 1, and a place just freed is taken last, so that an id a program still holds does not soon name another device. No answer holds interrupts off.

### 24.3 What the VxD keeps

A table of the devices presented (the device, its controller, a generation), written by the presentation and absence upcalls. The walk of the tree, the descriptors and the disks' descriptions are one source with the DOS driver's (`src/common`). The controllers are the offer's PCI rows; why the DOS driver left one is carried in a row's spare byte, which the check of the offer's reserved bytes then leaves out.

### 24.4 Safe removal

`RDCU_FN_USBEJECT` is answered `RDCU_E_DENIED`, with the reason in `retlen`, and nothing is flushed or stopped, where:

| `retlen` | Reason |
|---|---|
| 0 | A BIOS disk the driver serves is on the device (as today: the disk DOS started from, and a permanent swap file, are of these) |
| 1 | A file is open on one of its drives |
| 2 | One of its drives holds Windows or the temporary swap file (`PagingDrive=`) |
| 3 | DOS is busy, so a write may be under way |
| 4 | Whether a file is open cannot be told: a machine's file entries cannot be read |
| 5 | The list of stopped places below is full and the device's place is not in it (standard mode too) |

Open files are read from DOS's system file table and FCB table, from the List of Lists, through the memory of every virtual machine in turn, since Windows gives a DOS session file entries of its own (`PerVMFiles=`). The tables are read in the entry, where a machine's memory may page in, inside the critical section, so that no machine runs between the look and the stop. A table of any machine that cannot be read, a chain that does not end or an entry size not known refuses as reason 4.

Reason 0 is the standard mode's condition, neither more nor less (record 0012, section 6): the DOS driver refuses a whole device any of whose disks the BIOS numbered, the stick that was plugged in when the PC started among them, since DOS has drives of it through INT 13h whose buffers no flush of this driver reaches, and it would write what it remembers of them.

The caches: the programs make DOS's disk reset and SMARTDRV's commit before the call, as in standard mode. Another machine could write between that and the call, so the entry makes both again itself, by nested execution in the caller's machine, inside the critical section and before it takes the buffer (the writes they cause come through the forwarded disk path), after the open-file look and with no other machine run until the stop is over; where either cannot be made, reason 3. The drives this stops are DOS block devices, which Windows for Workgroups' 32-bit file access does not take; a disk that serves a BIOS drive is refused. Then the storage glue synchronises the stick's cache and removes it (record 0012, section 6; a flush that fails stops nothing). The id a caller names is turned into the storage class's place of that device when the call runs, never used as it, and the units are found by the storage core's slots. A device of several logical units may have some stopped where a later one fails, as in standard mode; the stopped units are kept as stopped then too, the device is not shown as safe to remove, and another removal stops the rest.

A removal is of the whole device: every unit of every storage interface of it is flushed before any is stopped, a BIOS disk on any of them refuses it, and it is shown as safe to remove only where all were stopped. The DOS driver names a device by one index; the VxD numbers its storage interfaces apart and gives the storage glue the test of two indices being one device (rdcuvids.c). A unit stopped before a later one failed to stop is not started again: plugging the device in again does that. Files open on a disc are the redirector's and not in the file tables, so a device with a CD or DVD unit, a stick that presents one too, is refused as reason 4 in enhanced mode, with or without a disc: the class does not watch such a unit for a disc put in.

The units are left empty and marked changed, as after a disk taken out, so that a later read finds no disk and nothing kept for the old disk is written to another.

A stick stopped stays stopped until it is taken out. The stopped places (port and route) are kept in the hand-over tables, which lie in the DOS driver's locked memory: written by the DOS driver for a stick stopped before Windows, and by the VxD at each removal. The side that takes the controllers over stops a disk it finds at such a place again, before it is given a letter, and a row whose device is seen to leave is dropped, so that a stick taken out and plugged in again is a new one and works. The DOS driver's own stop of its controllers (Windows starting, a suspend) is not a leaving: the units go with their controllers, so it takes no row as seen before it looks at the emptied slots (`apm_stop`), and a unit that is not there is stopped again whenever it comes; so it does for a controller taken out in order (a PCI slot's button, not a surprise removal) and in the Windows 9x boot hand-over, whose controllers start again before the disks are watched, every row is applied again (a unit whose own stop had failed is then stopped too). A stick taken out while Windows runs without the driver (`/NOVXD`) is put back to a row that was never seen to leave, and is stopped once more. A controller that PCI Express hot plug then reports gone, also after its button's stop, has left with what was on it: the DOS driver marks the rows of its places as it reads the report, in any state of the hot plug's handle (`rdcu_stopped_gone`), and drops them at once, or at the end of the watch's pass where the report is read while the watch is inside one, so that a dock taken out and plugged in again brings its stick back. The side that made a stop does not repeat it by itself: a unit whose stop failed stays in use until the user removes the device again. A stick taken out and put back while neither side has the controllers is not seen to leave, and stays stopped until it is taken out once more; so does another stick put in its place then.

A device is shown as safe to remove only where every unit of it was stopped. A disk whose place cannot be written (on a hub port above 15, or behind more than eight hubs) is stopped but not listed: it is not kept stopped across a hand-over, a limit taken rather than one row for several disks. The list holds eight places; where it is full, the removal of a device at another place is refused as reason 5, the units flushed and none stopped, so that no stop is ever forgotten. No row is given up for a new one: a row whose device has not come may be of a stick behind a controller that did not start.

The disk reset and SMARTDRV's commit are made in the caller's machine only. DOS's buffers and a disk cache loaded before Windows are one for all machines; a write-behind cache loaded inside one DOS session alone is not reached, and none is supported there.

### 24.5 Tests

Host models hold the hand-on, the answers' bounds, the tree as devices come and go, and each refusal. Altered copies that drop the open-file look, the look at another machine's memory, the Windows drive, the DOS busy flag, the flush before the stop, or the stopped place on either side must fail. In the emulator: everything above, with a file held open in a second DOS session, on Windows 3.0 and 3.1x. What DOSMGR does with a session's own file entries is read there before the look is relied on.

## 25. NVMe drives of a dock

The part is optional and served only with `/NVME` (record 0052). Drives connected before Windows started, no hot plug. The computer's own drive is never touched.

**Offer** (layout 20, section 19.8). DOS gives a row only for a controller it served behind a tunnel whose own stop for Windows' start came out clean: `CC.EN` 0 read, Bus Master off. The row carries the function, BAR0 and the physical addresses of the queue pages (six of 4 KB) and the 64 KB bounce buffer. These stay DOS's, in its locked block, and are not handed out by DOS before Windows has ended. Windows' driver gives the controller no memory of Windows', so one it could not cut off writes nothing of Windows'.

**Admission** (`src/vxd/rdcuvnvm.c`), read only, at `Device_Init`: the row's generation, identity, class and BAR0 as configuration space has them; not on bus 0, and behind a PCI Express port that says its slot takes a card while running (Slot Implemented and Hot-Plug Capable); Bus Master off; then, Memory Space on, `CC.EN` 0. A row that fails any is left as found. So a built-in drive is refused by the VxD even if an offer named it; DOS's side never names one (record 0052, section 4).

**Start, requests, stop.** The command core and the block glue are the DOS driver's. The start runs on the work stack before the disks' letters are settled, which wait for it; DOS's unit rows match by identity and first sector, with no place. A waiting request's stalls park the work stack after 2 ms. A command that hangs resets the controller (disable first) and a read is given once more; a second hang within 60 s disables it, cuts it off and takes its disks out; a write that hung is reported uncertain. At Windows' exit each disk's cache is written, the controller shut down and Bus Master turned off and read back (Memory Space stays on, as DOS leaves it, record 0052, section 11), before the USB controllers stop; a fatal exit does the same without waiting. A drive whose data are not safe (record 0052, section 10.1) is marked in DOS's row and the exit goes on; USB is kept from DOS only where a controller is not proven stopped: not read disabled, Bus Master not read off, and its link not turned off at the port above. DOS starts it again from disabled as after a suspend and checks its identity, and serves no write to a marked drive. A request the forwarder gives up has its command disabled and cut off, and no further command of it is made. A start's waits are held to 4 s disabled, 8 s ready and 15 s of commands, so that two starts end within the 60 s of a disk request; a drive slower than that is not served in Windows.

**Limits.** A tunnel pulled in Windows takes its disks away; nothing comes back until DOS. Built and tested in the model (`tests/win386/vnvmmod.c`, `diskalt.py`); no emulator or real-computer reading yet: the emulator has no tunnel.
