# 0007 - A pool too small for the devices is not handled cleanly

**State:** open. As the maintainers answered questions 207 and 209 ("Minimum = default"), `/POOL:n` takes no pool smaller than the default, 1,536 KB, which the heaviest case read fits with room to spare (design record 0002, section 4.26; roadmap questions 206, 207 and 209), and the limit is written in `docs/using/dos-driver-limits.md`, "How many controllers and devices". The paths that fail are not yet found. The fourth observation below was made with a pool larger than the default, on a build whose heap did not grow with the pool, with more sticks than the storage core serves: a pool of the default size or more is not shown to be safe for every set of devices, only for those read.

## What was observed

Design record 0002, section 2, asks that an allocation that fails make the core fail the start of that controller or that one operation, the host log which, and the rest go on. Four readings of the pool's switch (`docs/testing/dos-host-pool.md`) found otherwise:

- **A heap smaller than one controller and a keyboard take.** `/POOL:100`, taken as the least then allowed, 256 KB: a heap of 64 KB and 48 DMA pages. With a `piix3-usb-uhci` and a USB keyboard the image stopped while it loaded, right after the keyboard was set up, with the exception report:

  ```
  RDCUDOS CORE EXCEPTION (vector, error/EIP, ..., CR2): 0000000E 00000000 F000D445 00000008 F000D445
  ```

  A page fault at `F000D445`, the address a far pointer of the real-mode interrupt table would give if read as a linear address: by inference, a call through a pointer taken from a structure at address 0, after an allocation that returned nothing. The heap's first lines were in the log ring and not yet written when the image stopped, so which allocation failed was not read. MS-DOS 6.22 and FreeDOS 1.4 the same. With 128 KB of heap (`/POOL:512`, the least for a time, before the maintainers' answer) and 192 KB (`/POOL:768`) the same devices were served.
- **The least pool with every controller type.** `/POOL:512` (128 KB of heap, 96 DMA pages) with a UHCI, an OHCI, ICH9's EHCI with its three companions, a `usb-ehci` and a `qemu-xhci`, keyboards, mice and hubs: loading stopped in the boot wait after the eighth device (a mouse behind the UHCI's hub), with no exception report and no further line; these controllers and devices need about 159 KB of heap at the boot wait.
- **The heap spent by xHCI sticks.** `/POOL:768` (192 KB of heap, 144 DMA pages) with every controller type and four SuperSpeed sticks on a `qemu-xhci`: two sticks got their letters; at the third the xHCI's commands began to time out (`usbnt: xhci: command 9 timed out`, `enable slot failed (-1)`, then commands 15 and 16 timed out 162 times), the worker stopped writing its figures, and no line said the heap or the DMA pages ran out.
- **The heap's count past its size.** The build before the heap was made a quarter of the pool (256 KB of heap whatever the pool), `/POOL:2048`, sixteen sticks offered on a `qemu-xhci` and a `usb-ehci` (four served, the storage core's limit): the figure lines gave the heap in use as 243,568 and then 267,696 bytes of 262,144, with no "heap is full" line, and the copy to the first stick did not end. A count above the heap's size means a block was handed out that the heap does not hold, by inference a free block's header overwritten by a write past the end of a block next to it. `tests/dos-host/poolmodel.c` finds no such fault in `rdcuos.c` itself at any size the switch gives.

## On what

`RDCUDOS.SYS` and `RDCUCORE.BIN` of branch `wt/pool` (the builds of `docs/testing/dos-host-pool.md`), QEMU 11.1.0 with its SeaBIOS, MS-DOS 6.22 and FreeDOS 1.4, the XMS driver alone; emulator readings, each read once.

## Guest readings on the release line (commit 07cf4fb7)

Emulator, one run of each, `/NOSND /NOCAM /NOTB`, MS-DOS 6.22 and FreeDOS 1.4.

- At the automatic pool, 1,536 KB with UHCI and 2,560 KB with one xHCI controller, with four and six sticks and a CD drive behind a hub: the pool did not run out (no heap-full line). Sticks past the free drive letters or past `RdcUsbStorageMaxDisks` got none; no stop.
- At `/POOL:1536` with xHCI and four sticks: the four were refused, each with "RdcuSvcMemAlloc: the heap is full" (the line names no device), the keyboard and mouse stayed and DOS stayed usable; no stop, no exception.

Not covered: a refusal at an automatic pool (none of these device sets reaches it), a refusal for lack of DMA pages, controllers refused at load, camera and sound devices, real hardware.

For a later version: a stick past the last free drive letter or past the most disks leaves no log line.

## What would close it

The failing paths found: in the image's own code, in rdc-usb-core's cores and in rdc-usb-class-drivers' storage and HID cores, each allocation's failure followed to its end with a pool sized to fail at each one in turn (a test build that fails the n-th `OsAlloc` or `OsDmaAlloc` would do it), and the core's or the class's part taken to those repositories; then the least `/POOL:n` is lowered once small pools fail cleanly (the maintainers' answer to questions 207 and 209). Until then the least is the default.

## The failing paths, by reading and by host sweeps

Read at the pins `src/dos/core.commit` and `class.commit` name; nothing here was reproduced in a guest. No use of a null pointer, double free or lock left set was found at the sites read, so the page fault of the first observation has no known path at these pins. A failed allocation is logged by the allocator ("the heap is full" or "no pages left"), which does not name the device.

**This repository.** The adapter's life of a function (bind, two pipes, two control transfers, a bulk transfer, detach) is run once with each heap and each DMA allocation failing (`tests/adapt/rdcuclcd.c`): nothing is left behind and the next run passes.

| Place | What fails | Before | Now |
|---|---|---|---|
| `src/adapt/rdcuclad.c`, `AdCtlGet` | a larger control buffer | the buffer the device had was freed first, so that even small requests could then fail | the new one is taken first, in whole pages; refused, the old one stays |
| `src/common/rdcublk.c`, `blk_init` | the second of its two buffers | storage went on and would use a null sector buffer (at loading only) | as for the first: "no heap for the block layer" |
| `src/common/rdcucdl.c` (a CD drive), `rdcusrg.c` (a serial view), `src/dos/rdcuclb.c` (audio, MIDI), the adapter's bind, pipe open and storage glue, the Thunderbolt and ACPI allocations | their records and buffers | refused, undone | unchanged |

**rdc-usb-core** (not changed here):

| Place | What fails | What follows |
|---|---|---|
| `xhci/xhci_adapt.c`, `xhciAdaptXferSubmitIn` | the node every transfer takes from the heap | a working disk, sound stream, serial or MIDI pipe fails while the heap is full |
| `xhci/xhci_adapt.c`, `xhciAdaptCtlStart` | the scratch area | the controller reported a good start and never enumerated anything; at core pin b33af5ff the start is refused and logged ("xhci: start refused: no memory for the scratch page", core design record 0122) |
| `common/dmapool.c` (UHCI, OHCI, EHCI) | a page | pages are not given back before the controller's release: a refused device can keep the last ones after it is unplugged |
| `common/rdcudev.c`, `UsbDlDevReset` | a pipe reopened after a port reset | the device stays presented and dead until it is plugged again, with no line |
| `common/rdcudev.c`, `TakeReq` | the spare transfer | a submit is refused although a request is in hand |
| `xhci/xhci_cfgctl.c`, `hcdCfgIsoPageRelease` (not shown to be reached) | a retire record | the controller's memory is kept for the run |
| `common/usbenum.c`, `common/usbhub.c`, the xHCI enumeration and pipe opens | several | the refusal names no device, or the wrong reason |

**rdc-usb-function-drivers** (not changed here):

| Place | What fails | What follows |
|---|---|---|
| `basic/hid/rdcuhdco.c`, `HidClWork` | a poll's request | tried again every 10 ms, the allocator's line each time, which fills the log |
| `basic/hid/rdcuhdco.c`, attach; `basic/uas/rdcuasxp.c`, `uasParseInterface` | the report descriptor, the interface | said as "not supported" or a bad configuration |
| `basic/storage/rdcumsco.c`, `MscAttachLun` | a transfer after INQUIRY (not followed to the end) | a unit presented not ready |

Not read: rdc-usb-core's `usb4`, parts of the xHCI command and recovery code, and the failure paths of the HID pass-through attach.
