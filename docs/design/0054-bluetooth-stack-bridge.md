# 0054 - A bridge for a separately installed Bluetooth stack in 386 enhanced mode

**Status: draft.** Built and host tested; no guest has run any of it. In the download as the part "Bridge to Bluetooth App" (record 0055; section 4.1).

The maintainers asked for the interface through which BTWIN, a separately installed Bluetooth stack, works with USBWIN, so that it works with this repository's drivers on Windows 3.0, 3.1 and Windows for Workgroups 3.11 in 386 enhanced mode. This record names BTWIN and USBWIN because their interface is what is built. User documents and Setup texts may name BTWIN where they describe the optional part that serves it.

## 1. What was read

- BTWIN 1.0, the published tree: `README.md`, `src/vxd/usbwvxd.h`, `btwusbv.c` (the transport), `btwvxd.asm` (the service calls), `comv.c`, `hidv.c`, `src/core/btusbid.h`, `src/win32/btwgui.c` (the Windows 3.x installer), `bin/`. Nothing of it was run, and nothing of it is copied into this repository.
- USBWIN 1.3: `src/inc/wdmbr.h` (the services), `src/core/usbwdm.c` (what they do), `btusbid.h`, `src/vxd/vxdent.asm` (the service table), `CHANGELOG.md`.

## 2. What the stack does on Windows 3.x

BTWIN's installer puts `BTWPORT.386` (the Bluetooth stack), `BTWUSB.386` (its USB transport) and its firmware modules in `SYSTEM.INI` `[386Enh]`. It works in 386 enhanced mode only. It has no DOS part, and none for Windows 1 and 2 or for Windows 3.x in real or standard mode.

`BTWUSB.386` and `BTWPORT.386` call the VxD with device id **3D34h** by VxD services (`int 20h`). On Windows 3.x they do not first look whether that VxD is there: Windows stops with an error where it is not loaded. The calls:

| Service | What it does | Who calls it |
|---|---|---|
| 0 | version word; bit 18: client services, 19: serial ports, 20: keyboards, mice and devices, 21: isochronous streams, 22: immediate bulk transfers | both |
| 8 | a device's cached device or configuration descriptor | transport |
| 10 | cancel a queued request | transport |
| 14 | register the client's `done` and `changed` callbacks | transport |
| 15 | claim the first Bluetooth controller no one has (Windows 3.x passes devnode 0) | transport, once a second while it has none |
| 16 | give it back | transport |
| 17 | list the claimed device's interfaces | transport |
| 18 | queue a request: transfer, select configuration or alternate, reset or abort a pipe, isochronous stream | transport |
| 19 | a control transfer carried out before the call returns | transport: every HCI command and the firmware loaders' vendor requests |
| 30 | a bulk transfer carried out before the call returns (version bit 22) | transport: DFU firmware data |
| 20 - 23 | serial ports for RFCOMM | port, only with version bit 19 |
| 24 - 27 | keyboard and mouse: add (boot protocol, no report descriptor on 3.x), report, remove, lock lights | port, only with version bit 20 |
| 28, 29 | devnodes | Windows 95 to Me only |

The transport keeps 4 event and 4 ACL IN transfers queued, sends up to 16 ACL OUT transfers at once, and drives one controller. It takes the callbacks as coming "at event time".

## 3. The shape: a small VxD with id 3D34h over the enhanced mode driver

The controllers, the device list and the transfers belong to `RDCUENH.386` (`RDCUW30.386` on Windows 3.0; record 0010). A VxD has one device id, and ours is `6D40h`. So:

- **`RDCUBTB.386`** (new): device id 3D34h, a service table of 33 entries, and nothing else. It holds no USB code and no state but one pointer.
- **The bridge in the enhanced mode driver** (new, `src/vxd/rdcuvbt.c`, portable C behind a table of host operations; `rdcuvbtg.c` binds it to the core): a class row that keeps Bluetooth controllers for the client, the request queue, the transfers and the keyboard and mouse reports.

**How the two find each other.** Windows 3.x has no service that says whether a VxD is loaded, and a service call to an absent one stops Windows. A VxD may send only four system control messages (Windows 3.1 DDK, `VDAG31.TXT`, `System_Control`); one of them, `Set_Device_Focus` (`0Fh`), may be sent by any VxD and names the device it is for. So the small VxD sends it with `EDX` = `6D40h` (the enhanced mode driver's id), `ESI` = `52420001h` and `EDI` = the address of one dword, through `System_Control` (VMM service 93h, in the 3.0 table too). The enhanced mode driver, built with the bridge, writes there the address of its table of entries (four instructions in its entry, under the build switch); a driver built without it, and every other VxD, lets the message pass. Where nothing answers, the version word is 0 and every call answers "nothing". The small VxD asks at its first call and again at each call until answered, so either load order works. **To be read in a guest** on 3.0 and 3.1: that the message reaches the driver at `Device_Init`, where the stack's transport reads the version word once and fails its load on 0.

Rejected: a second name or id on `RDCUENH.386` (one DDB, one id; and `6D40h` is how `RDCUMOUS.DRV` and the tools find it); services of `RDCUENH.386` called by the small VxD (no way to know it is loaded); the whole bridge in the small VxD (it would need the core's handles, or a second core).

## 4. What changes in the enhanced mode driver, and what a person installs

Everything is behind one build switch, `RDCU_WIN386_BT`. **The default images are what they were but for the package stamp**, which covers the whole source tree (section 10); the switch adds the two units, the control message and the class rows. `build-win386.py --bt` writes a second pair of images to `out\win\bt`, with `RDCUBTB.386` beside them.

For a person, the opt-in build means **two images of the same driver**: the one Setup copies today, and the one with the bridge. Both carry the same package stamp, so either starts from the same `RDCUDOS.SYS`; to use the stack, a person copies the `bt` image over `RDCUENH.386` (or `RDCUW30.386` on Windows 3.0), copies `RDCUBTB.386` beside it and adds `device=` with its path to `[386Enh]` of `SYSTEM.INI`.

**Could the services live in the one normal image at no cost instead?** At run time, yes: without `RDCUBTB.386` and a registered client the class rows decline every interface as before, no memory is taken from the DMA pool, and no transfer is made. The cost is the code and data in the image, which counts for Windows 3.0: all VxDs together must fit a fixed window there (record 0010, section 22.7; `MOST_KB` in `build-win386.py`). The sizes of both builds are printed by the build and recorded in section 10. The proposal: build it in by default, so that there is one image, once a guest has read it on Windows 3.0, 3.1 and 3.11, if the maintainers want the feature in a release and the Windows 3.0 image keeps its margin. Until then the switch keeps release 1 untouched.

**By hand** there is no check against USBWIN, and none that `RDCUBTB.386` is there while the stack is installed: the guide for it must say both.

**Setup** (`src/installer`, not changed here; a proposal for its owner): nothing in release 1. Later, one unchecked choice on the Windows 3.x page, "Support a separately installed Bluetooth stack", which copies `RDCUBTB.386` and writes its `device=` line, and which refuses where `SYSTEM.INI` loads `USBWIN.386`. The uninstaller takes the line out only if the stack's own lines are gone, else it warns: the stack without a 3D34h VxD stops Windows.

**USBWIN and this bridge exclude each other**: both are device 3D34h, and both would drive the controllers.

### 4.1 The part in the download, Setup and the DOS driver

The maintainers made the bridge a part the user chooses (record 0055), which replaces the proposals above for how a person installs it.

- **The download** carries both pairs of images in `WIN1-3`: `RDCUENH.386` and `RDCUW30.386`, and the ones built with the bridge as `RDCUENHB.386` and `RDCUW30B.386`, with `RDCUBTB.386`. Setup installs all of them beside the driver, so that the choice can be changed later from the installation folder.
- **The DOS driver** names the image with the bridge in the hand-over where `/NOBT` and `RdcUsbDosNoBt` are not set and that file is beside it, and the plain image otherwise. `RdcUsbDosNoBt` is read before the hand-over is prepared (the first pass of the settings file).
- **Setup** writes `device=` with the path of `RDCUBTB.386` into `[386Enh]` of each Windows 3.x that runs the enhanced mode driver where the part is chosen, and takes the line out where it is not. It is not written where `SYSTEM.INI` loads `USBWIN.386`. Where `SYSTEM.INI` still loads the stack's own `BTWUSB.386` or `BTWPORT.386`, the line and the file stay at a removal or when the part is left out, and Setup says so: without a 3D34h VxD the stack stops Windows. With the plain image behind it, `RDCUBTB.386` answers version 0 and the stack stays idle.

## 5. Behaviour

| Situation | What happens |
|---|---|
| No Bluetooth adapter | The claim answers 0 each second; nothing else |
| `RDCUBTB.386` loaded, the stack not installed | No client registers; Bluetooth interfaces are declined as before |
| The stack installed, `RDCUBTB.386` not | Windows stops at the stack's first call. This is the stack's own behaviour with no 3D34h VxD |
| `RDCUBTB.386` loaded, no bridge behind it (no DOS driver, so no enhanced mode driver; or the normal image) | Version 0; the stack logs that it needs a newer USB driver and stays idle |
| The bridge image loaded, its hand-over declined | The version is answered, since the stack may ask before the driver has decided; no controller is ever found, and the claim answers 0 |
| USBWIN loaded as well | Not supported; Setup refuses the pair |
| Unplug | Every queued request ends with "gone", the pipes close, the handles die; a replug is a new device that the next claim finds |
| Windows' exit | The driver's stop cancels and halts as for every device (record 0010, section 22). From the start of the stop every call answers "gone" and no callback runs |
| Windows' second start in one DOS session | All state is in cleared BSS |

## 6. Transfers, contexts and limits

**Where things run.**

| Call | Context | Waits |
|---|---|---|
| version, attach, claim, list, descriptor, queue, cancel, release, keyboard and mouse calls | any event context, `System_Exit` among them | never |
| queued requests, pipe open, close and reset | the driver's work stack (the class rows' service) | the pipe calls of the core |
| `done` callbacks | the same, never inside a core completion and never one inside another | the callback may call a transfer service |
| 19 and 30 from a callback | the work stack | for the transfer, in pieces of 1 ms, at most 5 s for the whole call (and 100 ms for the cancel), and no longer once the driver's stop begins |
| 19 from anywhere else | the caller's | never |

A wait on the work stack ends through the pump's deferred runs, which go on while the worker is parked; no work entry of a core is needed to complete a transfer, so a stall or an unplug that does need one ends the wait by its limit. The stack's protocol layers run on the driver's 16 KB work stack. **The depth they reach is not measured**, and a larger stack does not fit the image (section 10).

- **A request** is queued by the client and started on the work stack; its data goes through a buffer in the DMA pool, since the client's memory is not physically contiguous. 8 IN buffers and 8 OUT buffers of 1,100 bytes and one of 4,096 bytes are taken from the pool at the first claim and stay the bridge's for the rest of the Windows session, one such block. A request that finds no buffer waits, and the later ones of its pipe wait behind it. A queued request of more than 4,096 bytes is refused; the stack queues none while version bit 22 is set.
- **Service 19 from a callback** is carried out before the call returns, after what already waits on the default pipe. The default pipe is service 19's alone: a transfer queued on it by service 18, which the stack never does, is refused, so that one order holds there.
- **Service 19 from any other context** (the stack's own time-outs, a program's call into it) cannot wait for the core. It submits nothing itself: the work stack does, in order. **This is less than USBWIN does:** an OUT transfer is copied, queued in order and answered as done, so a stall or an unplug is not reported to that caller; an IN transfer is refused. The stack's OUT transfers from there are HCI commands, whose failure it sees as an answer that does not come. **That its firmware loaders' IN requests all come from callbacks is read from its source in part only; a guest must read it.**
- **Service 30** is carried out from the work stack only, in pieces of 4,096 bytes; from elsewhere it is refused, and the long write it stood for fails.
- **Isochronous streams are not offered** (version bit 21 clear): the bridge has no isochronous path. The stack then makes no voice link (Hands-Free). Audio to headphones (A2DP) uses the ACL pipes and needs none. What is missing: the isochronous request over `RdcuXferSubmit`'s isochronous form, its frame scheduling and the two callbacks.
- **Serial ports are not offered** (version bit 19 clear). USBWIN's ports for RFCOMM are its serial area with its `WINCOMM.DRV`, `INT 14h` and `VCOMM` front ends. This driver serves no serial port in enhanced mode (record 0016), so the stack's COM ports do not appear. Offering them means the serial service first.
- **Devnodes** (28, 29) answer "none": Windows 95 to Me only.
- **The buffers and the core.** A transfer is given as a list of the pool's pages where the core takes one (`SgMax`), so that after an unproven halt the core holds it and reports it kept, and as one contiguous address elsewhere, as the driver's disk transfers are; a controller whose unlink is not proven could then still reach a buffer the bridge has used again, which is why the block never goes back to the pool. A pipe whose close fails is not used again, and the configuration request that met it fails. After a kept transfer the controller's entry stays taken until the next start of Windows.
- **A release** also ends a service 19 or 30 call that is waiting, which answers gone, and an operation under way: no further pipe is opened for it.
- **A transfer the core keeps** (`RdcuSvcXferKept`, an unproven halt or unlink): the client has its request back, cancelled; the transfer and its buffer are never used or freed again.
- **A descriptor read** is answered from the bridge's own copy of the configuration taken on the work stack when the controller arrives. The copy holds 512 bytes; a controller with a longer configuration is not kept.
- **Which devices.** The class rows offer interfaces of class `E0h/01h/01h` and of the vendor class `FFh`; a controller known by its ids alone is found where its interface is one of those. A controller that is there before the client registers is kept too, since the driver enumerates after every `Device_Init`. One controller is kept, which is what the stack drives; a selection may name two interfaces.
- **Ownership at the end.** From the start of the driver's stop every call answers gone and no callback runs; the core's stop cancels the transfers, and a buffer it keeps stays with the DMA pool, which the stop's own rules hold back from DOS (record 0010, section 22). On release the client has every queued request back, cancelled, before the call returns, as it does from USBWIN: its `done` runs inside the release, also where the release is called from a callback or an event. A request whose pipe operation is under way comes back the same way and is not touched afterwards. After `vattach(NULL)`, and from the stop on, no callback runs.

## 7. Keyboards and mice

On Windows 3.x the stack passes boot protocol reports, for up to two keyboards and two mice (classic and low energy links). The bridge keeps them in a small ring and handles them on the driver's tick: a keyboard's report becomes key presses and releases through the driver's key translator, with typematic repeat of the last key after 500 ms, ten a second; a mouse's report becomes a pointer event on the driver's route to `RDCUMOUS.DRV`. The lock lights answered are those the driver reads from Windows for its USB keyboards. A report descriptor (game pads) is refused. Where the ring is full, the newest report of each device is kept apart, so the state each ends in, and with it every release, is not lost; removing a keyboard or mouse releases what it held. Each keyboard has a source of its own in the key translator, four beyond the sixteen of the USB keyboards in this build.

## 8. Windows 95 and Windows NT: not this interface

Windows 95 and Windows NT 3.1 to 4.0 are not given a 3D34h VxD. The route the maintainers chose there is BTWIN's WDM driver hosted by rdc-winwdm above this project's USB drivers. What BTWIN's tree shows it needs: `btwusbw.sys` is a Plug and Play WDM driver for `USB\Class_E0&SubClass_01&Prot_01` (and its listed device ids) that talks to the USB stack by URBs (imports of `USBD.SYS`: `USBD_ParseConfigurationDescriptorEx`, `USBD_CreateConfigurationRequestEx`; of the kernel: the usual attach, IRP, power, system thread, event and registry routines), and `btwport.sys` is the stack behind it as a service. So it needs a `USB\` devnode of the controller, those routines in the host, and the two loaded together. The names of those imports appear in rdc-winwdm's source; whether each is served to a loaded driver on Windows 95 and on each NT was not checked. BTWIN's Windows 95 tree has VxDs for USBWIN and no WDM transport of its own, so what `btwusbw.sys` assumes of Windows 2000 is the first thing to read. No code now.

## 9. Tests

- **Host:** `tests/win386/btmod.c` drives `rdcuvbt.c` with a model of the core and of the client: claim and release, the queue and its buffers, completion order, cancel, unplug inside a transfer, releases and stops inside waits, the version word, the reports; `btalt.py` builds it over altered copies that it must reject.
- **Guest, our own client (owed):** `RDCUBTT.386` (`tests/win386/btguest.asm`) calls 3D34h as a client does. For a device that is no controller, over a bridge built with `--bt --bt-any` (a test build alone), which drops the Bluetooth check and nothing else: its two class rows still offer only interfaces of class `E0h/01h` and `FFh`. With QEMU's `usb-serial` (class `FFh`): claim, list, descriptors, selection, control IN and a stall, a long bulk write whose bytes the host reads back from the character device, queued bulk IN, cancel, abort, release, a second claim, an unplug. With `usb-rtl8821cu` (our RTL8821CU model; its Bluetooth function answers no HCI command), over `--bt --bt-any` images, which keep it by its interface class: the two interface class rows, interrupt IN, and the stack's first command ending in a stall.
- **Guest, the stack itself (owed):** BTWIN with that model reaches the claim, the selection, the queued IN transfers and a first HCI command that stalls, and no further. BTWIN's own test controller model (`src/tests/qemu/dev-btctl.c` in its tree) is what reads HCI events, ACL data both ways, its keyboard and mouse and its firmware paths; whether it may run on a test machine outside a guest is the maintainers' to say.

Not read by any of these without that model: HCI events, ACL data as the stack frames it, the stack's own contexts for service 19, the keyboard and mouse path end to end. Isochronous streams are not offered.

## 10. Sizes

Memory in Windows of the images of the two builds with the sound, camera and serial parts, at core `b33af5ff` and function drivers `794c9f3d`:

| Image | Default | With `--bt` | With every function linked (record 0010, section 22.7) |
|---|---|---|---|
| `RDCUW30.386` (Windows 3.0) | 880 KB and 24 KB of pages | 896 KB and 24 KB of pages | 972 KB, 992 KB, with the same pages |
| `RDCUENH.386` (Windows 3.1, WfW 3.11) | 920 KB and 24 KB of pages | 936 KB and 24 KB of pages | 1,016 KB, 1,032 KB, with the same pages |

DOS counts `RDHO_NEED_VXD_KB`, 1,072 KB, for either (`rdcuho.h`); `RDCUENH.386` with `--bt` needs 1,060 KB of it. What Windows 3.0 loads for the stub image is held by `scripts/mkstub.py`. The default images of the bridge's change and of its base differ in the package stamp alone. An image of `--bt-any` carries no mark of its own: it is kept out of `out\` by the build script only.

## 11. Questions for the maintainers

1. Should the bridge be part of the normal images once read in guests (section 4), and in which release?
2. Should Setup offer it, and under which words?
