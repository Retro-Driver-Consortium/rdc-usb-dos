# Architecture

How the drivers of this repository are built, as far as it is decided. **To be completed by the design records** (`docs/design/`): the DOS driver (task 1.1; record 0002, `docs/design/0002-dos-driver.md`, proposed; record 0001, `docs/design/0001-winusb-placement.md`, maps WINUSB's files), DOS controller selection (task 1.11), the MS-DOS mode under an installed Windows (task 3.8), the 386 enhanced mode driver (task 7.1) and the Windows 95 driver (task 11.1). Until they are agreed, this document summarises `roadmap.md`, "The monolithic architecture", and points there; where the two differ, the roadmap holds.

## The monolithic architecture

Decided by the maintainers (D7, D8, D9, D19, D27, D28; `roadmap.md`, "The monolithic architecture" and "Decisions"):

- **One body of code, thin front ends** (D8). The driver for a system carries the host controller driver and the support for each device kind together in one body of code, built for each host. No WDM binary is loaded, there is no shim, and there is no separate class driver binary.
- **Three hosts.** The same body is built as the DOS driver, as the 386 enhanced mode driver for Windows 3.x, and as a Plug and Play VxD for Windows 95 that the configuration manager loads for the controllers that are its own and that makes a devnode for each device it serves (D19).
- **Thin front ends** (D8). The modules a system loads by its own rules hold no controller or device-kind logic and call into the body: the Windows mouse driver, the Windows sound driver and the CD device for MSCDEX; on Windows 95, the I/O supervisor port driver for disks and CD and DVD drives, and the mouse and sound front ends.
- **The controller logic is rdc-usb-core's,** built into the driver; a core asks its host for everything through the services declared in rdc-usb-core's `src/include`. The DOS, enhanced mode and Windows 95 hosts are written against that contract (rdc-usb-core's design record 0006), not against WINUSB's `core.h` (D28). What each core starts from is decided there (D28): xHCI98's core for xHCI and its connection manager for USB4 and Thunderbolt; WINUSB 1.4's code for UHCI, OHCI and EHCI; WINUSB 1.4's transfer, completion and work and deferred execution model as the shared foundation, with xHCI98's code behind adapters; WINUSB's BIOS hand-back and platform-specific strengths carried separately, with this repository's parity phases (D30). rdc-usb-core is under the Mozilla Public License 2.0 (its `LICENSE`; D24). It and rdc-usb-function-drivers are embedded as sibling checkouts for now, and as git submodules once pushed to the remote (D26).
- **The device-kind logic is rdc-usb-function-drivers',** as device-kind cores that this repository builds into its drivers (D7). The contract they ask their host through is proposed there and not yet written.
- **The processor:** a 386 with PCI and an XMS driver; timing from the USB controller's frame counter and the PC's interval timer, the time stamp counter only where present (D9). WINUSB's DOS host times by the time stamp counter alone (`src/dos/platdos.c` `plat_ms` and `plat_udelay`, 114-123), and its driver refuses a processor without one (`src/dos/winstor.asm` `do_init`, 4098-4120), so the DOS host's clock is built on the PC's interval timer where the processor has no time stamp counter, and on the counter, calibrated against the interval timer, where it has one: "TSC where present, PIT otherwise" (roadmap D35, task 1.2; record 0002, section 1).
- **32-bit cores** (D27): the controller cores are 32-bit flat code, with no 16-bit build; only the thin front ends are 16-bit.

Proposed in the roadmap, following WINUSB's arrangement, and not decided: no controller logic is written here; what this repository holds is the side of each system (the services the cores ask for, the interfaces of DOS, the side of the enhanced mode driver and of the Windows 95 VxD, the front ends on the Windows side, the tools and the installer).

```
   DOS, Windows 1 and 2,             Windows 3.x,                  Windows 95
   Windows 3.x real and standard     386 enhanced mode
   +---------------------------+     +-------------------------+   +-------------------------+
   | CD device | mouse | sound |     | mouse | sound           |   | port driver | mouse |   |
   | (MSCDEX)  | (Win 3.x)     |     | (front ends)            |   | sound (front ends)      |
   +-------------+-------------+     +-----------+-------------+   +-----------+-------------+
                 |                               |                             |
   +-------------v-------------+     +-----------v-------------+   +-----------v-------------+
   | DOS driver                |---->| enhanced mode driver    |   | Plug and Play VxD       |
   |  DOS host side            |     |  VxD host side          |   |  VxD host side,         |
   |                           |     |                         |   |  configuration manager  |
   +---------------------------+     +-------------------------+   +-------------------------+
   |                 the one body of code, built for each host                                |
   |  this repository's common part | rdc-usb-function-drivers' device-kind cores               |
   |  rdc-usb-core's controller cores and common code (and its USB4 connection manager)     |
   +------------------------------------------------------------------------------------------+
```

The arrow is the hand-over WINUSB makes (below): the enhanced mode driver takes the hardware over from the DOS driver while Windows runs. Whether the Windows 95 driver takes it over from the DOS driver in the same way is question 7.

## WINUSB's arrangement, as read

Read at WINUSB 1.2, commit `931b07f`, from its `MANUAL.md`, "Architecture", and its `src/build.sh`. It is the arrangement this repository's parity is measured against, not a decision about this repository's design.

- **The DOS driver is two files.** A 16-bit device driver, written in NASM (`WINUSB.SYS`, from `src/dos/winstor.asm`), loaded from `CONFIG.SYS`; and a 32-bit core image (`WINUCORE.BIN`, linked as a flat binary at offset `0x80004000`), which the device driver puts into an XMS block and enters by switching to protected mode for each request, directly in real mode or through VCPI under EMM386.
- **Events in DOS and in real and standard mode** come from the timer (INT 08h), only when DOS is not inside a function and no BIOS disk call is in progress (`src/dos/winstor.asm` `dos_safe`, 2031-2045), and from DOS idle (INT 28h) and a program's wait for a key (INT 16h), which check only that no BIOS disk call is in progress (1647-1655, 1684-1704). Requests from DOS and the programming interface enter the core without either check (record 0002, section 5).
- **The 386 enhanced mode driver** (`WINUSB.386`) is the same 32-bit core code built as a VxD. It is loaded automatically when Windows starts in 386 enhanced mode (INT 2Fh, function 1605h), with no `SYSTEM.INI` line; the DOS core lets go of the hardware, the VxD takes it over, and the DOS core takes it back when Windows exits. In enhanced mode the VxD runs every 10 ms.
- **The Windows 95, 98 and ME driver** (`WINUSB.VXD`) is the same objects linked a second time, with an entry built for Windows 9x, as a dynamically loaded Plug and Play VxD, with Plug and Play parts of its own (`src/vxd/pnp*.c`). Its disks reach Windows through the I/O supervisor port driver `WINUSB.PDR`.
- **The front ends:** the CD device for MSCDEX (`WINUCD.SYS`, NASM), the Windows mouse driver (`WINMOUSE.DRV`, NASM), the Windows sound drivers (`WINSOUND.DRV` for the multimedia system and `WINBEEP.DRV` for Windows 3.0, C with an assembly part).
- **The programming interface** is INT 2Fh with AH=D4h (`src/inc/winapi.h`).

## The layout

The folders of this repository, proposed (task 0.2). They follow the parts the roadmap names and the split of WINUSB's `src` tree, so that a part chosen by the comparison of task 0.9 has one place to arrive.

WINUSB's `src` tree at `931b07f`:

| WINUSB folder | Holds (its `MANUAL.md`, "Source tree", and `src/build.sh`) | Here |
|---|---|---|
| `core` | The 32-bit core of every system: PCI, ACPI, the block layer, the four controller types, hubs, HID, touchpads, mass storage, USB Audio, UVC, the sound engine and synthesizer, NVMe, USB4 and Thunderbolt, PCI Express hot plug | Divided, as proposed below |
| `inc` | Shared headers: the programming interface and control block, the VxD service numbers | `src/include` |
| `dos` | The DOS device driver, the DOS platform layer of the core, the CD device, the Windows 3.0 memory fix | `src/dos`; the CD device to `src/cdrom`; the memory fix as question 3 decides |
| `vxd` | The VxD platform layer and entries for Windows 3.x enhanced mode and Windows 9x, the PS/2 mouse, Plug and Play, `WIN4G.VXD` | `src/vxd`, `src/win386`, `src/win95`; the PS/2 mouse and `WIN4G.VXD` left out (D4) |
| `pdr` | The I/O supervisor port driver | `src/pdr` |
| `wdm` | The WDM bus driver of the USB WDM bridge, and `USBD.SYS`, for Windows 98 and ME | Not here: Windows 98 and ME are rdc-usb-windows's (D20) |
| `inf` | The INF files of Windows 9x, and `OEMSETUP.INF` for Windows 3.x Setup | `src/installer` |
| `win` | The 16-bit Windows modules: the mouse driver, the wheel helper, the USB Tree, the camera program, the sound drivers, the mixer, the program group helper, the class icon library | `src/mouse`, `src/sound`, `src/wintools` |
| `tools` | DOS programs: the installer and uninstaller, the DOS tool, the disk read benchmark, the sound test program; generators of cursors and GPIO tables | `src/dostools`, `src/installer`; the GPIO tables left out (D4) |
| `tests` | Host tests of the touchpad code; a usb-redir device emulator for QEMU | `tests`, for what is not left out (D4) |
| `buildtools` | Python build helpers | `scripts` |

The division of WINUSB's `core` proposed for the comparison of task 0.9, by the roadmap's division of the work (`roadmap.md`, "What parity means"; D4, D7), not decided:

- **To rdc-usb-core, not as the base of its cores:** the controller types and what they share (`uhci.c`, `ohci.c`, `ehci.c`, `xhci.c`, `usb.c`, `hub.c`), and USB4 and Thunderbolt with PCI Express hot plug (`nhi.c`, `tbt.c`, `icm.c`, `pcihp.c`; Phase 10 says this logic is the connection manager core's). Those cores start from xHCI98's and WINUSB 1.4's code (D28); what WINUSB alone has there (the BIOS hand-back at a restart, PCI Express hot plug done by the driver, its vendor quirks) is carried separately with this repository's parity phases (D30).
- **To rdc-usb-function-drivers:** the device kinds (`hid.c`, `ptp.c`, `msc.c`, `cdrom.c`, `uaudio.c`, `aeng.c`, `uvc.c`).
- **Here:** the block layer and drive letters (`blk.c`), the core's entry (`corent.c`), and the host services (`pci.c`, `winlib.c`, and the platform layers `src/dos/platdos.c` and `src/vxd/platvxd.c`).
- **Left out (D4):** `ps2tp.c`, `smbtp.c`, `i2c.c`, `dwi2c.c`, `gpio.c`, `nvme.c`, and the PCI relocation of `WIN4G.VXD`; for Windows 98 and ME only (D20), `usbwdm.c`. Record 0001 (section 3.2) proposes `kbc.c` and `acpi.c` here too: `kbc.c` drives the keyboard controller from its auxiliary side for the PS/2 touchpads and the VxD's PS/2 mouse only, and `acpi.c` serves only the touchpads over I2C, GPIO and PCI relocation. Amended since: the maintainers carry NVMe drives behind USB4 and Thunderbolt tunnels (D4, amended; roadmap tasks 3.10 and 10.9 to 10.13; design record 0044, to be written), so this line holds for the other parts and for NVMe on a controller that is not behind a tunnel until question 1116 is answered.
- **USB key and mouse input through the keyboard controller** does not go through `kbc.c`: the DOS host queues the keyboard controller's commands `D2h` and `D3h` with their data (`src/dos/platdos.c` `kq_move` and `kq_put`, 208-236), and writes them to the controller from both sides: from the core, by its own `kq_drain` (`platdos.c` 238-262), which `plat_key` (265-274) calls, and from the real-mode driver, by its `kq_drain` (`src/dos/winstor.asm` 785-815). That path is the DOS host's, in `src/dos` (record 0001, section 3.2).
- **To rdc-usb-function-drivers, with the audio core:** `synth.c` (the General MIDI synthesizer, which WINUSB builds into its own core), carried with the sound work (`roadmap.md`, D37).
- **To be read by the comparison:** `src/vxd/dsvxd.c` (the DirectSound part, "to be read" in the Windows 95 feature table).

| Folder here | Part | Phases |
|---|---|---|
| `src/include` | The programming interface and the VxD service numbers | 1, 7, 11 |
| `src/common` | This repository's part of the one body, shared by every host | 1 to 3 |
| `src/dos` | The DOS driver | 1 to 4 |
| `src/vxd` | The VxD side shared by the enhanced mode driver and the Windows 95 driver; what they share is for the design record of task 11.1 | 7, 11 |
| `src/win386` | The 386 enhanced mode driver | 7 |
| `src/win95` | The Windows 95 Plug and Play VxD | 11 |
| `src/cdrom` | The CD device for MSCDEX | 3 |
| `src/comm` | The Windows 3.x communications driver, `COMM.DRV`; its queues, flow control, events and notifications are shared by its three kinds of port, the USB ports, the UARTs and the printer ports (design record 0016, section 5.4) | 14 |
| `src/pdr` | The I/O supervisor port driver | 11 |
| `src/mouse` | The Windows 3.x mouse driver; on Windows 95, as question 6 decides | 6, 11 |
| `src/sound` | The Windows 3.x sound driver and the Windows 3.0 real mode sound driver; the Windows 95 sound front end | 8, 11 |
| `src/dostools` | The DOS tool, the disk read benchmark, the sound test program | 4, 8, 9, 10 |
| `src/wintools` | The USB Tree, the wheel helper, the mixer program, the camera program, the program group helper; the class icons of Windows 95 | 6, 8, 9, 11 |
| `src/installer` | The installer and uninstaller, run from DOS; `OEMSETUP.INF` and the INF files of Windows 95 | 4 to 9, 11 |

Each folder's `README.md` says the same in a line. Whether the enhanced mode driver and the Windows 95 driver share one folder, as in WINUSB, or have one each, as proposed here, is for the design records of tasks 7.1 and 11.1.

## Not here

- Windows 98 and ME, Windows NT and later: rdc-usb-windows (D20).
- The WDM route on Windows 95 and on Windows 3.x in 386 enhanced mode: rdc-usb-windows, never installed together with the drivers here (D21, D22). Not for Windows 3.x since question 140: rdc-usb-windows has no driver there.
- RDCUQUAL: rdc-usb-core (D18).
- WINUSB's parts that are not USB (D4).
