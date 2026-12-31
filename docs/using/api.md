# Reference of the programming interface

[Developer guide](developer-guide.md) - [Integration](integration.md)

This page describes interface 0.13. Names are those of `rdcuapi.h` and `rdcuapi.inc`; [the list at the end](#all-names) gives every value.

## Finding the driver (AL=00h)

In: INT 2Fh, AH an id from C0h (`RDCU_MX_FIRST`) to FFh, AL=00h (`RDCU_AL_CHECK`), BX=CX=DX=0.

Out, from the driver: AL=FFh, BX=`RDCU_MX_BX`, CX=`RDCU_MX_CX`, DX the version, ES:DI the public block.

The public block (at least `RDCU_PB_BYTES` long; its own size is in it, and a later field is read only where the size covers it):

| Offset | Size | Name | Holds |
|---|---|---|---|
| `RDCU_PB_SIG` | 4 | signature | `RDCB` |
| `RDCU_PB_VERSION` | 2 | version | as DX |
| `RDCU_PB_SIZE` | 2 | size | the block's size in bytes |
| `RDCU_PB_ID` | 1 | id | the multiplex id |
| `RDCU_PB_STATE` | 1 | state | `RDCU_ST_SERVING` controllers served; `RDCU_ST_WINDOWS` handed to Windows; `RDCU_ST_ASIDE` standing aside under a protected-mode program started later; `RDCU_ST_NOHC` no controller served |
| `RDCU_PB_MOUSE` | 2 | mouse block | its offset from the public block |
| `RDCU_PB_MLAYOUT` | 2 | its layout | `RDCU_MB_LAYOUT` |
| `RDCU_PB_SEG` | 2 | segment | the driver's segment |
| `RDCU_PB_RSV` | 4 | reserved | 0 |

The state can change at any time. There are no callbacks: a program that wants to follow the devices lists them again on its own timer.

## Other functions on AL

| AL | Name | Purpose |
|---|---|---|
| 01h | `RDCU_AL_CALL` | the request block, below |
| 03h | `RDCU_AL_MOUSE` | the Windows mouse driver's mode: BL bit 0 four-byte wheel packets, bit 1 it reads the auxiliary port, bit 2 it reads the mouse block, bit 3 a PS/2 mouse is also read through the BIOS; BL=0 ends the mode. AX=0 done, 1 refused (a start within the mode, or an end with none) |
| 04h | `RDCU_AL_SER_STAGE` | the serial staging block, under [serial ports](#serial-ports) |

Any other AL answers AX=FFFFh.

The mouse block, for a Windows mouse driver: word 0 flags, word 2 the wheel word, then signed words of relative X (+4) and Y (+6), a signed byte of wheel movement (+8), a byte of buttons (+9, bit 0 left to bit 4 forward), a byte counted at every change (+10), a byte of flags (+11: bit 0 the absolute position is valid, bits 4 to 6 buttons pressed since the last read), absolute X (+12) and Y (+14), 0 to 65535. The reader takes the motion and clears it with interrupts off.

## The call (AL=01h)

In: AH the id, AL=01h, ES:BX a `struct rdcu_apireq` of `RDCU_REQ_BYTES` bytes, CX=0 (CX=`RDCU_PTR_MARKER` for the pointer functions only). Out: AX the status.

| Offset | Name | Field |
|---|---|---|
| `RDCU_REQ_FN` | `fn` | the function |
| `RDCU_REQ_STATUS` | `status` | the status |
| `RDCU_REQ_ARG0`, `RDCU_REQ_ARG1`, `RDCU_REQ_ARG2` | `arg0`, `arg1`, `arg2` | arguments |
| `RDCU_REQ_BUFLEN` | `buflen` | bytes at `buf` |
| `RDCU_REQ_RETLEN` | `retlen` | bytes written, or what the function or status names |
| `RDCU_REQ_BUF` | `buf` | real-mode segment (high word) and offset (low word), 0 none |
| `RDCU_REQ_RSV` | `rsv` | 0 |

### Status codes

| Name | Meaning |
|---|---|
| `RDCU_E_OK` | done |
| `RDCU_E_BADFN` | the driver does not know this function |
| `RDCU_E_NODEV` | no such device, handle or thing |
| `RDCU_E_IO` | the hardware failed |
| `RDCU_E_SMALL` | the buffer is too small; `retlen` holds the bytes needed |
| `RDCU_E_BUSY` | try again later |
| `RDCU_E_NOCORE` | the driver's main part did not start |
| `RDCU_E_AWAY` | Windows has the controllers, or the driver stands aside |
| `RDCU_E_DENIED` | refused, nothing done |
| `RDCU_E_BADARG` | an argument, flag, reserved field or address is not allowed |
| `RDCU_E_PENDING` | not finished (USB transfers) |
| `RDCU_E_USBSTALL` | the endpoint stalled |
| `RDCU_E_XFERTIMEOUT` | the transfer's time ran out |
| `RDCU_E_XFERCANCEL` | the transfer was cancelled |
| `RDCU_E_UNSUPPORTED` | allowed, but not something the driver can do |

Every function can answer `RDCU_E_BUSY`, `RDCU_E_NOCORE`, `RDCU_E_AWAY` and `RDCU_E_BADARG`; the tables below name the others. `retlen` is 0 after a failure unless the status says otherwise.

### Arguments

An argument a function does not read must be 0, and `rsv` too. The functions read:

| Arguments read | Functions |
|---|---|
| none | `INFO`, `USBTREE`, `TBTREE`, `HCS`, `INPUT`, `DISKS`, `UNITS`, `CDREQ`, `BIOSMAP`, `LOG`, `FLUSH`, `AUD_DEVS`, `CAM_DEVS` |
| `arg0` | `USBDESC`, `USBEJECT`, `AUD_VOLS`, `CAM_MODES`, `CAM_STOP` |
| `arg0`, `arg1` | `SETOPT`, `AUD_MIDI`, `AUD_MIDIIN`, `CAM_START`, `CAM_FRAME` |
| `arg0`, `arg1`, `arg2` | `RAWREAD`, `LOGX`, `AUD_OPEN`, `AUD_CTL`, `AUD_MIX` |

The USB, serial and pointer functions say what they read in their own sections. An option, mode or control that does not exist answers `RDCU_E_BADARG` (a camera mode outside the camera's list answers `RDCU_E_NODEV`); `RDCU_E_BADFN` means that the function is unknown; the one other case is `RDCU_FN_USBEJECT` of a device that is no storage.

### Arrays and single structures

A list is answered whole or not at all: where `buflen` is short, `RDCU_E_SMALL` with `retlen` the bytes needed. Call with `buf=0` and `buflen=0` to ask the size. A single structure (`rdcu_info`, `rdcu_input`, `rdcu_biosmap`) is written up to `buflen`, so a program built for an earlier minor version gets the part it knows; only no buffer at all is `RDCU_E_SMALL`, with `retlen` the structure's size.

With `RDCU_E_SMALL`, `retlen` is the bytes needed (`RDCU_FN_UNITS`: low word the bytes, high word the first drive, as on success): `CDREQ` `RDCU_CDREQ_MIN` or what the command takes, `LOGX` `RDCU_LOGX_MIN`, `RAWREAD` one sector, the volume records one record or the list, the settings path `RDCU_VOLS_PATHMAX`, cameras the list or the picture's header (0 for a later piece of a picture). `LOG` has no fixed need and gives 0. `retlen` is also 0 for a short pointer or serial exchange request, whose blocks have one fixed size, and where a camera start lacks memory. `RDCU_FN_AUD_DEVS` without a buffer is not an error: it answers `RDCU_E_OK` with the size in `retlen`.

## Driver information

### RDCU_FN_INFO (0001h)

Arguments: none. Buffer: `struct rdcu_info` (`RDCU_INFO_BYTES`; `RDCU_INFO_BYTES01` is the structure without the CD count). Also answered in 386 enhanced mode, from a copy taken before Windows started.

| Field | Holds |
|---|---|
| `version` | the interface's version |
| `state` | `RDCU_ST_...` |
| `first_drive` | the first drive the driver gave, 0 for A: |
| `contract` | the version of the controller cores' contract |
| `opts`, `own` | the switches in force; their bits are for this repository's tools |
| `core_commit`, `class_commit` | 20 bytes each: the source commits of the cores |
| `build` | the driver's version text, zero-ended |
| `hc_served`, `hc_left` | controllers running, and found but not run |
| `devices`, `disks`, `units`, `keyboards`, `pointers` | counts |
| `pool_free` | free bytes of the driver's memory |
| `uptime_ms` | milliseconds since the driver started |
| `cd_drives` | CD units |

The fields' offsets are `RDCU_INFO_VERSION` to `RDCU_INFO_CDDRIVES`.

### RDCU_FN_INPUT (0015h)

Arguments: none. Buffer: `struct rdcu_input`. The USB keyboards, mice and tablets (`dev`, at most `RDCU_IN_MAXDEV`, each with `id` and `kinds`: `RDCU_IN_KBD`, `RDCU_IN_MOUSE`, `RDCU_IN_TABLET`), the lock keys, the pointer speed, the flags `RDCU_INF_NOHID`, `RDCU_INF_NOKBC`, `RDCU_INF_WHEEL`, `RDCU_INF_WINMBOX`, `RDCU_INF_AUXBIOS` and `RDCU_INF_MBOX`, and the mouse block's flags and wheel words.

### RDCU_FN_LOG (0030h) and RDCU_FN_LOGX (0042h)

`RDCU_FN_LOG`: no arguments; the buffer receives the driver's log as text, whole lines from the oldest one kept, as many as fit. `retlen` the bytes. `RDCU_E_SMALL` for no buffer.

`RDCU_FN_LOGX`: `arg0` `RDCU_LOGX_NEWEST` (the newest lines that fit), `RDCU_LOGX_CURSOR` (from `arg1`, the epoch, and `arg2`, the next line, of an earlier answer) or `RDCU_LOGX_OLDEST`. `arg1` and `arg2` are 0 except with `RDCU_LOGX_CURSOR`. The buffer (at least `RDCU_LOGX_MIN`) receives an export image: little-endian 32-bit words, starting with `RDCU_LOGX_MAGIC`. Header words: `RDCU_LOGX_H_TOTAL` the image's bytes, `RDCU_LOGX_H_FLAGS` (`RDCU_LOGX_F_HEADER_ONLY`: only the header fitted; `RDCU_LOGX_F_CUT`: a section was shortened), `RDCU_LOGX_H_ENTRY` the size of a directory entry, `RDCU_LOGX_H_ENTRIES` their number, `RDCU_LOGX_H_AT` the directory's offset, `RDCU_LOGX_H_NEEDED` the size of a whole answer. A directory entry's words: `RDCU_LOGX_E_KIND` (`RDCU_LOGX_K_TEXT` text lines, `RDCU_LOGX_K_COUNTS` counters), `RDCU_LOGX_E_FLAGS`, `RDCU_LOGX_E_OFFSET`, `RDCU_LOGX_E_BYTES`, `RDCU_LOGX_E_EPOCH`, `RDCU_LOGX_E_FIRST`, `RDCU_LOGX_E_NEXT`, `RDCU_LOGX_E_LOST`. Skip a kind you do not know.

### RDCU_FN_SETOPT (0040h)

`arg0` the option: `RDCU_OPT_DEBUG` (the log's level, `RDCU_OPT_DEBUGMIN` errors to `RDCU_OPT_DEBUGMAX` trace) or `RDCU_OPT_SPEED` (the pointer speed in percent, `RDCU_OPT_SPEEDMIN` to `RDCU_OPT_SPEEDMAX`). `arg1` the value, held to the option's range, or `RDCU_OPT_ASK` to read only. `retlen` the value in force. An odd speed is kept as the even number below it. A value set lasts until the driver is loaded again. It changes the setting for every program.

## USB tree and descriptors

### RDCU_FN_USBTREE (0010h)

Arguments: none. Buffer: array of `struct rdcu_usbnode` (`RDCU_NODE_BYTES` each): for each controller its node, followed by the devices on it. `type` is `RDCU_UN_HC` or `RDCU_UN_DEV` (`RDCU_UN_PORT` is reserved; skip a type you do not know). Empty ports and hubs that the driver keeps to itself are not listed, and a device behind such a hub is listed under the controller.

A device's `id` is what the USB functions, `RDCU_FN_USBDESC` and `RDCU_FN_USBEJECT` take. A controller's id has `RDCU_ID_HC` set and a port's `RDCU_ID_PORT`. An id can be given to another device after a removal: check `vid` and `pid`, and for transfers the generation from IDENT.

| Field | Holds |
|---|---|
| `depth`, `port`, `parent` | the place in the tree |
| `speed` | 0 low, 1 full, 2 high, 3 SuperSpeed, 4 SuperSpeedPlus |
| `vid`, `pid`, `bcd`, `bcdusb`, `cls`, `sub`, `proto` | the descriptor's values; a controller's PCI ids |
| `driver` | `RDCU_UD_NONE`, `RDCU_UD_HUB`, `RDCU_UD_KBD`, `RDCU_UD_MOUSE`, `RDCU_UD_BOT`, `RDCU_UD_UAS`, `RDCU_UD_HIDOTHER`, `RDCU_UD_AUDIO`, `RDCU_UD_MIDI`, `RDCU_UD_TABLET`, `RDCU_UD_VIDEO` |
| `hctype` | `RDCU_HCT_UHCI`, `RDCU_HCT_OHCI`, `RDCU_HCT_EHCI`, `RDCU_HCT_XHCI` |
| `config` | the value of the configuration in use |
| `maxpower`, `iface_count`, `luns`, `letters` | current in mA, interfaces, storage units, drive letters |
| `portstatus` | `RDCU_PS_CONNECT`, `RDCU_PS_ENABLE`, `RDCU_PS_POWER`, `RDCU_PS_OVERCURRENT`, `RDCU_PS_COMPANION`, `RDCU_PS_SAFE` (stopped for removal); from bit `RDCU_PS_STATE_SHIFT`: `RDCU_PST_EMPTY`, `RDCU_PST_CONNECTING`, `RDCU_PST_ACTIVE`, `RDCU_PST_COMPANION` |
| `pciloc`, `mmio`, `irq` | a controller: PCI location, registers, interrupt line (FFh none) |
| `manuf`, `product`, `serial` | text, zero-ended |

`addr` is a device's address on its bus, and may change over a reset; 0 where it is not known. Other fields not named here (`nports`, `errors`, `xfers`, `slot`, `rsv`) can be 0. Offsets: `RDCU_NODE_TYPE` to `RDCU_NODE_SERIAL`.

### RDCU_FN_USBDESC (0011h)

`arg0` a device id. The buffer receives: a 16-bit length and the device descriptor; a 16-bit length and the configuration descriptor; a 16-bit length (0) for the BOS. `RDCU_E_NODEV` for an id that is not a device; `RDCU_E_SMALL`.

### RDCU_FN_USBEJECT (0012h)

`arg0` a storage device's id. Its caches are written and its units stopped, after which it may be unplugged. Write DOS's and any disk cache's buffers first (INT 21h AH=0Dh, and your cache's flush). `RDCU_E_BADFN` for a device that is no storage, `RDCU_E_DENIED` where it is refused, `RDCU_E_NODEV`, `RDCU_E_IO`. With `RDCU_E_DENIED`, `retlen` says why: `RDCU_EJECT_BIOS` (it holds a disk the BIOS serves), `RDCU_EJECT_FULL` (eight stopped devices are listed already) and, in 386 enhanced mode, `RDCU_EJECT_FILES` (a file is open on it), `RDCU_EJECT_WINDOWS` (it holds Windows or the swap file), `RDCU_EJECT_BUSY` (DOS is busy) and `RDCU_EJECT_UNKNOWN` (whether a file is open cannot be told).

### RDCU_FN_HCS (0014h)

Arguments: none. Buffer: array of `struct rdcu_hc` (`RDCU_HC_BYTES` each, at most `RDCU_HC_MAX`): every USB controller on PCI, served or not. `type` is `RDCU_HCT_...`. `state` is `RDCU_HC_SERVED`, `RDCU_HC_SWITCH` (left by a switch), `RDCU_HC_OTHER`, `RDCU_HC_BIOS`, `RDCU_HC_ABOVE4G`, `RDCU_HC_FAILED`, `RDCU_HC_KEPTOFF`, `RDCU_HC_NOTTAKEN` or `RDCU_HC_STOPPED`. For a controller left by a switch, `why` is `RDCU_HCW_NOHC`, `RDCU_HCW_NOTHC`, `RDCU_HCW_BADSW`, `RDCU_HCW_NOMSC`, `RDCU_HCW_TYPESW` or `RDCU_HCW_BOOTDISK` (`RDCU_HCW_TAKEN` not left; `RDCU_HCW_WINUSB` reserved). Also `irq`, `ehci` (a companion's EHCI, FFh none), `pciloc`, `vid`, `did`, `ports`, `node`, `base`, `base_hi`. Offsets: `RDCU_HC_TYPE` to `RDCU_HC_WHY`.

### RDCU_FN_TBTREE (0013h)

Arguments: none. Buffer: array of `struct rdcu_tbnode` (`RDCU_TNO_BYTES` each): each Thunderbolt or USB4 host interface served, then what it holds. `RDCU_E_NODEV` where none is served.

`type`: `RDCU_TN_HOST`, `RDCU_TN_ROUTER`, `RDCU_TN_ADAPTER`, `RDCU_TN_TUNNEL`, `RDCU_TN_ICMDEV`. `flags`: `RDCU_TNF_USB4`, `RDCU_TNF_ACTIVE`, `RDCU_TNF_FIRMWARE`, `RDCU_TNF_APPROVED`, `RDCU_TNF_TBT`; a host's bits under `RDCU_TNF_MODEMASK` (from `RDCU_TNF_MODESHIFT`) are `RDCU_TM_NONE`, `RDCU_TM_SOFTWARE` or `RDCU_TM_FIRMWARE`. `tunnel`: an adapter's or tunnel's `RDCU_TT_LANE`, `RDCU_TT_PCIE`, `RDCU_TT_USB3`, `RDCU_TT_DP`; on a host node how much follows: `RDCU_TV_WHOLE`, `RDCU_TV_BUSY` (ask again), `RDCU_TV_NOTBUILT`, `RDCU_TV_NOHANDLE`, `RDCU_TV_SHORT`, `RDCU_TV_NOROOM`, `RDCU_TV_BADVIEW`. A lane adapter's `src` is its state: `RDCU_LS_DISABLED`, `RDCU_LS_TRAINING`, `RDCU_LS_CL0`, `RDCU_LS_CLD`. A value not known is all ones: `RDCU_TN_NONE8`, `RDCU_TN_NONE16`, `RDCU_TN_NONE32`. Also `depth`, `port`, `vendor`, `device`, `route_lo`, `route_hi`, `dst`, `nhops`, `bw_up`, `bw_down` (Mb/s), `name`. Offsets: `RDCU_TNO_TYPE` to `RDCU_TNO_NAME`.

## Disks and drives

| Function | Arguments | Buffer and result | Statuses |
|---|---|---|---|
| `RDCU_FN_DISKS` (0020h) | none | array of `struct rdcu_diskinfo` (`RDCU_DISK_BYTES`) | `SMALL` |
| `RDCU_FN_RAWREAD` (0021h) | `arg0` disk index, `arg1` first sector, `arg2` low word the count, bit 31 "count only": the sectors are read and counted, nothing is copied and no buffer is needed; bits 16 to 30 are ignored | the sectors; `retlen` bytes | `NODEV`, `SMALL`, `IO` |
| `RDCU_FN_UNITS` (0022h) | none | array of `struct rdcu_unit` (`RDCU_UNIT_BYTES`); `retlen` low word the bytes, high word the first drive | `SMALL` |
| `RDCU_FN_BIOSMAP` (0025h) | none | `struct rdcu_biosmap` | `SMALL` |
| `RDCU_FN_CDREQ` (0023h) | none | a DOS request header of the CD device; `buflen` and the header's own length byte at least `RDCU_CDREQ_MIN` (else `SMALL`); `buflen` also as long as the command's fields (IOCTL input and output 20, play audio 22, seek 24, read long 25; else `SMALL`); its status word is set, 810Ch where the header's own length is short of those fields | `SMALL` |
| `RDCU_FN_FLUSH` (0041h) | none | no buffer; `retlen` disks written in the low word, not written in the high word | `IO` where one was not written |

There is no raw write. `RDCU_FN_RAWREAD` reads at most 64 KB, stops at the disk's end and counts in whole sectors of the disk's sector size.

`rdcu_diskinfo`: `index`, `kind` (3 USB), `present`, `shared` (the BIOS disk 80h+n-1 that is this disk, 0 none), `sectors_lo`, `sectors_hi`, `ssize`, `key`, `reads`, `writes`, `errors`, `model`, `serial`, `letters`, `usbdev` (the device's id). Offsets: `RDCU_DISK_INDEX` to `RDCU_DISK_USBDEV`.

`rdcu_unit`: `type` (`RDCU_UT_NONE`, `RDCU_UT_FIXED`, `RDCU_UT_SLOT`), `state` (`RDCU_US_PRESENT`, `RDCU_US_CHANGED`, `RDCU_US_WPROT`, `RDCU_US_EJECTED`, `RDCU_US_FOREIGN`, `RDCU_US_TAKEN`), `disk`, `part`, `key`, `key2`, `lba`, `sectors`, `serial`, `media`, `ptype`, `gen`, `lba_hi`, `bpb`, `label`. Offsets: `RDCU_UNIT_TYPE` to `RDCU_UNIT_LABEL`.

`rdcu_biosmap`: for BIOS disk 80h+k, `disk[k]` the driver's disk index plus 1 (0 none), `sectors[k]`, `sectorshi[k]`, `drives[k]` a mask of DOS drives (bit 0 A:); `flags` `RDCU_BM_KNOWN` when the masks are known. Offsets `RDCU_BM_DISK`, `RDCU_BM_SECTORS`, `RDCU_BM_SECTORSHI`, `RDCU_BM_DRIVES`, `RDCU_BM_FLAGS`; `RDCU_BM_BYTES02` is the size without the drive masks.

## USB transfers

A program can use a USB device that no driver of ours serves. A device that our own drivers serve cannot be taken over: hubs, keyboards, mice, storage and serial devices among them are never given out. A HID device that the driver declines is not given out.

Handles have `RDCU_USB_HANDLE_BIT` set. A transfer is started by one call, which gives a ticket, and collected by `RDCU_FN_USB_POLL`. No call waits for the device.

| Function | Arguments | Buffer | `retlen` on success |
|---|---|---|---|
| `RDCU_FN_USB_IDENT` (00A3h) | `arg0` device id | `struct rdcu_usbident` (`RDCU_USBIDENT_BYTES`) | 16 |
| `RDCU_FN_USB_OPEN` (00A0h) | `arg0` id, `arg1` generation, `arg2` the lease | none | the handle |
| `RDCU_FN_USB_CONTROL` (00A2h) | `arg0` handle, `arg1` bmRequestType, bRequest (bits 8-15), wValue (16-31), `arg2` wIndex and timeout in ms (bits 16-31) | OUT data; none for IN; `buflen` is wLength | the ticket |
| `RDCU_FN_USB_XFER` (00A4h) | `arg0` handle, `arg1` endpoint address, `arg2` timeout in ms | OUT data; none for IN, `buflen` the length wanted | the ticket |
| `RDCU_FN_USB_READQ` (00A7h) | `arg0` handle, `arg1` IN endpoint, `arg2` timeout | none; `buflen` the length | the ticket |
| `RDCU_FN_USB_POLL` (00A8h) | `arg0` handle, `arg1` ticket (0: only renew the lease), `arg2` `RDCU_USB_POLL_LARGE` or 0 | receives IN data or a benchmark's result | the bytes moved; for a benchmark the size of its result |
| `RDCU_FN_USB_CANCEL` (00A9h) | `arg0` handle, `arg1` ticket | none | 0; still collect the ticket |
| `RDCU_FN_USB_RESETEP` (00A5h) | `arg0` handle, `arg1` endpoint | none | the ticket of a clear-halt |
| `RDCU_FN_USB_BENCH` (00A6h) | `arg0` handle, `arg1` bulk endpoint | `struct rdcu_usbbench` | the ticket |
| `RDCU_FN_USB_CLOSE` (00A1h) | `arg0` handle | none | 0 |

The range `RDCU_USB_RESERVED_FIRST` to `RDCU_USB_RESERVED_LAST` (00AAh to 00AFh) is reserved, for isochronous transfers among other things, and answers `RDCU_E_BADFN`.

**IDENT.** `rdcu_usbident`: `generation` (changes when the id is another presentation; give it to OPEN), `max_transfer`, `max_control`, `vid`, `pid` and `flags`: `RDCU_USB_IDENT_ELIGIBLE` can be opened now, `RDCU_USB_IDENT_QUEUEOK` the controller queues reads, `RDCU_USB_IDENT_OWNED` already open. With a short buffer `RDCU_E_SMALL` and `retlen` 16. Offsets: `RDCU_USBIDENT_GENERATION` to `RDCU_USBIDENT_PID`.

**OPEN** takes the whole device. The high word of `arg2` is the lease in seconds (0 for `RDCU_USB_LEASE_DEFAULT`, else `RDCU_USB_LEASE_MIN` to `RDCU_USB_LEASE_MAX`; `RDCU_USB_OPEN_LEASE_SHIFT`); the low word, under `RDCU_USB_OPEN_FLAGS_MASK`, is 0. The lease frees the device of a program that ended without closing: each valid call on the handle renews it. `RDCU_E_DENIED` is a device that is not given out.

**Control requests.** The recipient must be the device, or an interface or endpoint of the configuration in use; anything else answers `RDCU_E_BADARG`. Class and vendor requests are then passed on. Of the standard requests only these are allowed, all reading (the others answer `RDCU_E_DENIED`): GET_STATUS (2 bytes); GET_CONFIGURATION (1 byte, device); GET_INTERFACE (1 byte, interface); and GET_DESCRIPTOR addressed to the device, for the device, configuration, string, device qualifier and other-speed descriptors. A standard GET_DESCRIPTOR addressed to an interface, as for a HID report descriptor, answers `RDCU_E_BADARG`. The driver never changes the configuration or an alternate setting for you.

**Limits.** A data transfer is at most `RDCU_USB_DATA_MAX` bytes, a control transfer at most `RDCU_USB_CONTROL_MAX`, further limited by `max_transfer` and `max_control`. Timeouts are 1 to `RDCU_USB_TIMEOUT_MAX` ms; 0 means 5 s (30 s for a benchmark). At most 4 devices can be open, and 8 queued reads per handle. On a UHCI controller one data transfer carries at most 4,096 bytes. Isochronous endpoints answer `RDCU_E_UNSUPPORTED`.

**POLL.** Collect the tickets of one endpoint in the order given out; asking a later one answers `RDCU_E_BADARG` with the oldest ticket in `retlen`. `RDCU_E_PENDING` not finished; `RDCU_E_SMALL` the result is kept, `retlen` the size; `RDCU_E_USBSTALL`, `RDCU_E_XFERTIMEOUT`, `RDCU_E_XFERCANCEL`, `RDCU_E_IO` end the ticket. So does `RDCU_E_BUSY` with reason 6, a transfer the controller had no room for: start it again, do not poll that ticket again. A result above 512 bytes is copied only when `arg2` has `RDCU_USB_POLL_LARGE`, which says that you call from a context that may wait. A stalled endpoint stays halted until RESETEP, after its tickets are collected.

**Removal.** After a device is unplugged, finished reads can still be collected and the handle closed; every other call answers `RDCU_E_NODEV`.

**BUSY reasons** in `retlen`: 1 another owner, 2 a device or pipe is draining, 3 a limit of tickets, handles or pipes, 4 the transfer memory is full, 5 try from a later context, 6 the controller has no bandwidth or pipe left.

**Contexts.** `POLL`, `CANCEL` and `CLOSE` may be called from an interrupt handler. They run with interrupts off, do one short step and answer `RDCU_E_BUSY` when the driver is in the middle of work or cannot do the step from there. Set `RDCU_USB_POLL_LARGE` only in a context that may wait. The others follow the [general rules](integration.md#rules-for-every-caller).

A longer program with several reads queued is [the queued-read example](dos-usb-transfer-example.md).

**Benchmark.** `rdcu_usbbench`: `bytes_per_transfer`, `count` (1 to 65535), `timeout_ms`, `depth` (1 to 8), `reserved` 0. POLL gives `rdcu_usbbench_result`: `bytes_moved`, `elapsed_ms`, `completed`, `peak_active`, `status`. Offsets: `RDCU_USBBENCH_BYTES_PER_TRANSFER` to `RDCU_USBBENCH_RESERVED`, size `RDCU_USBBENCH_BYTES`; `RDCU_USBBENCH_RESULT_BYTES_MOVED` to `RDCU_USBBENCH_RESULT_STATUS`, size `RDCU_USBBENCH_RESULT_BYTES`.

## Pointer sources

These calls are reserved: a program or driver of your own must not use them. They are described here because the header holds their names.

These calls have `CX=RDCU_PTR_MARKER` and their own rules: request and buffers in conventional memory, never overlapping. They may be called from a program, from an INT 08h hook after the earlier handlers have returned, and from an IRQ 12 handler after the end of interrupt. When the driver is at work they answer AX=`RDCU_E_BUSY` without touching anything: the latest state is sent again at the next tick.

| Function | Arguments | Buffer | Result |
|---|---|---|---|
| `RDCU_FN_PTR_REGISTER` (0090h) | `arg0` `RDCU_PTR_ID_WINHID`, `arg1` `RDCU_PTR_PROTO`, `arg2` flags | the name `RDCHID`, zero filled to `RDCU_PTR_NAME_BYTES` | `arg2` the token |
| `RDCU_FN_PTR_WITHDRAW` (0091h) | `arg0` id, `arg1` token | none | the source and its held buttons are gone |
| `RDCU_FN_PTR_MAILBOX` (0092h) | `arg0` id, `arg1` token, `arg2` operation | by operation | |

Any other id answers `RDCU_E_DENIED`. The header also names the ids `RDCU_PTR_ID_NONE`, `RDCU_PTR_ID_USB` (the driver's own USB devices) and `RDCU_PTR_ID_BIOS`; no source registers with them.

Flags: `RDCU_PTR_F_DISJOINT` says that the reports never repeat what the PS/2 auxiliary port carries. While the DOS driver reads a PS/2 mouse through the BIOS for the Windows mouse driver, only a source with `RDCU_PTR_F_DISJOINT` is accepted; another is answered `RDCU_E_DENIED`. `RDCU_PTR_F_AUX` (the source owns the auxiliary port's data) is refused with `RDCU_E_DENIED` in this release, and so is `RDCU_PTR_F_ROUTE`, which needs it. `RDCU_PTR_F_KNOWN` is the mask of the three.

**Lease.** The registration ends after `RDCU_PTR_LEASE_TICKS` BIOS ticks (about 2 seconds) without a successful mailbox call. Renew at least every `RDCU_PTR_RENEW_TICKS` ticks while there is nothing to send. `RDCU_PTR_TICK_WRAP` is the tick count at which the BIOS's clock returns to 0.

**Operations**, the low byte of `arg2`:

| Operation | Buffer | Does |
|---|---|---|
| `RDCU_PTR_OP_PUT` | one report | send it |
| `RDCU_PTR_OP_RENEW` | none | renew the lease |
| `RDCU_PTR_OP_READ`, `RDCU_PTR_OP_CLOSE`, `RDCU_PTR_OP_START`, `RDCU_PTR_OP_ACKDIS` | by operation | the BIOS relay: refused in this release |

`RDCU_PTR_CLAIM_TICKS` belongs to the relay. `RDCU_PTR_CALL_BYTES` is the driver's own work area size for a call.

**The report**, `RDCU_PTR_REPORT_BYTES` bytes:

| Offset | Name | Value |
|---|---|---|
| `RDCU_PTR_REPORT_DX`, `RDCU_PTR_REPORT_DY` | words | relative movement, right and down positive; 0 in absolute reports |
| `RDCU_PTR_REPORT_ABSX`, `RDCU_PTR_REPORT_ABSY` | words | absolute position 0 to 65535; 0 in relative reports |
| `RDCU_PTR_REPORT_WHEEL` | byte | -127 to 127, away from the user positive |
| `RDCU_PTR_REPORT_BUTTONS` | byte | all buttons now held: `RDCU_PTR_BTN_LEFT`, `RDCU_PTR_BTN_RIGHT`, `RDCU_PTR_BTN_MIDDLE`, `RDCU_PTR_BTN_BACK`, `RDCU_PTR_BTN_FORWARD` |
| `RDCU_PTR_REPORT_ID` | byte | your id; any other value is `RDCU_E_BADARG` |
| `RDCU_PTR_REPORT_FLAGS` | byte | `RDCU_PTR_REPORT_F_ABS` absolute, `RDCU_PTR_REPORT_F_OVERRUN` you dropped reports |
| `RDCU_PTR_REPORT_SEQ` | dword | 1 for the first report, one more for each new one; a repeat of a call that answered BUSY sends the same bytes again |

Success says the report was taken into a queue; the queue holds four and drops the oldest. Movement of all sources is added, a button is down while any source holds it, and the newest absolute position wins.

Statuses: `RDCU_E_NODEV` no live registration (register again; a repeated withdrawal of your last token is OK), `RDCU_E_DENIED`, `RDCU_E_SMALL`, `RDCU_E_BUSY`, `RDCU_E_UNSUPPORTED` (the mailbox protocol).

## Serial ports

The USB serial ports appear to DOS programs as INT 14h ports (BIOS and FOSSIL modes); most programs need nothing else. These functions list them and set rates above 38,400. They answer `RDCU_E_NODEV` where the port does not exist.

| Function | Arguments | Buffer | Result |
|---|---|---|---|
| `RDCU_FN_SER_PORTS` (0080h) | all 0 | array of `struct rdcu_serport` (`RDCU_SERPORT_BYTES`), one for each assigned port, two at most in this release; room for four | `retlen` bytes |
| `RDCU_FN_SER_RATE` (0081h) | `arg0` port index, `arg1` rate, 0 to ask | none | `retlen` the configured rate |

Rates: 110, 150, 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200. A rate set here is replaced by an INT 14h function 00h. `RDCU_SER_RESERVED_KICK` (0082h) is reserved.

`rdcu_serport`: `index`, `com` (the COM number), `state` (`RDCU_SER_STATE_PRESENT`, `RDCU_SER_STATE_OPEN`, `RDCU_SER_STATE_FOSSIL`), `kind` (`RDCU_SER_KIND_UNKNOWN`, `RDCU_SER_KIND_ACM`, `RDCU_SER_KIND_FTDI`, `RDCU_SER_KIND_PL2303`, `RDCU_SER_KIND_CP210X`, `RDCU_SER_KIND_CH34X`), `id` (USB tree), `vid`, `pid`, `rate`, `segment` and `offset` of the port's block in the driver, `name`. Offsets: `RDCU_SERPORT_INDEX` to `RDCU_SERPORT_NAME`.

### Serial exchange (RDCU_FN_SER_XFER, 0083h)

For a communications driver that moves bytes and line events itself (a Windows COMM driver). It takes a port away from INT 14h while held.

The request, its 96-byte block (`struct rdcu_serxfer`, `RDCU_SERXFER_BYTES`) and the data all lie in the driver's staging block of `RDCU_SERXFER_STAGE_BYTES`: AL=04h (BX=CX=DX=0) returns AL=FFh, BX=`RDCU_MX_BX`, CX=`RDCU_MX_CX` and DX its segment, 0 where there is none. Offsets in it: `RDCU_SERXFER_STAGE_REQ` the request, `RDCU_SERXFER_STAGE_RESULT` the 96-byte block, `RDCU_SERXFER_STAGE_TX` up to 1,024 bytes to send, `RDCU_SERXFER_STAGE_RX` up to 1,024 pairs received (data byte and status byte), ending at `RDCU_SERXFER_STAGE_END`.

Fill the `ack_` fields only on a transfer: take, release, status and lease requests want them zero.

`arg0` the port index (below `RDCU_SERXFER_SLOTS`), `arg1` `RDCU_SERXFER_OP_TRANSFER`, `RDCU_SERXFER_OP_TAKE`, `RDCU_SERXFER_OP_RELEASE`, `RDCU_SERXFER_OP_STATUS` or `RDCU_SERXFER_OP_LEASE`, `arg2` 0 except for a lease: `RDCU_SERXFER_LEASE_HOLD` or `RDCU_SERXFER_LEASE_RENEW`. `buflen` exactly 96. Zero every field you do not use.

Input fields: `token` (0 for a new take), `baud`, `data_bits`, `parity`, `stop_code`, `parity_check`, `settings_count`, `flow`, `xon`, `xoff`, `xon_lim`, `xoff_lim`, `root_psp` (take), `tx_off`, `tx_seg`, `tx_count`, `rx_off`, `rx_seg`, `rx_room`, `ack_overrun`, `ack_parity`, `ack_framing`, `ack_break`, `flags`, `user_rx_capacity`, `user_rx_free`, `ack_cts`, `ack_dsr`, `ack_ri_end`, `ack_dcd`, `manual`, `input_rsv`.

`flags`: `RDCU_SERXFER_F_RING_ONLY`, `RDCU_SERXFER_F_SETTINGS`, `RDCU_SERXFER_F_PURGE_TX`, `RDCU_SERXFER_F_PURGE_RX`, `RDCU_SERXFER_F_DTR`, `RDCU_SERXFER_F_RTS`, `RDCU_SERXFER_F_BREAK`, `RDCU_SERXFER_F_RETAKE`, `RDCU_SERXFER_F_REPLAY` (mask `RDCU_SERXFER_F_KNOWN`). `manual`: `RDCU_SERXFER_MANUAL_NONE`, `RDCU_SERXFER_MANUAL_SETXOFF`, `RDCU_SERXFER_MANUAL_SETXON`, `RDCU_SERXFER_MANUAL_SETRTS`, `RDCU_SERXFER_MANUAL_CLRRTS`, `RDCU_SERXFER_MANUAL_SETDTR`, `RDCU_SERXFER_MANUAL_CLRDTR`.

Output fields: `out_token`, `present`, `generation`, `lifecycle` (`RDCU_SERXFER_LIFE_AWAY`, `RDCU_SERXFER_LIFE_ABSENT`, `RDCU_SERXFER_LIFE_PRESENT`), `modem`, `line_events` (`RDCU_SERXFER_LINE_OVERRUN`, `RDCU_SERXFER_LINE_PARITY`, `RDCU_SERXFER_LINE_FRAMING`, `RDCU_SERXFER_LINE_BREAK`, `RDCU_SERXFER_LINE_ATTRIBUTED`), `modem_deltas` (`RDCU_SERXFER_MODEM_CTS`, `RDCU_SERXFER_MODEM_DSR`, `RDCU_SERXFER_MODEM_RI_END`, `RDCU_SERXFER_MODEM_DCD`), the channel bytes `overrun`, `parity_event`, `framing`, `break_event`, `cts`, `dsr`, `ri_end`, `dcd`, the counts `tx_taken`, `rx_returned`, `tx_core`, `tx_inflight`, `tx_ring`, `work` (`RDCU_SERXFER_WORK_RAN`, `RDCU_SERXFER_WORK_OWED`, `RDCU_SERXFER_WORK_STAGED`, `RDCU_SERXFER_WORK_READY`, `RDCU_SERXFER_WORK_MISMATCH`), `flow_state` (`RDCU_SERXFER_FLOW_REMOTE_HOLD`, `RDCU_SERXFER_FLOW_XOFF_SENT`, `RDCU_SERXFER_FLOW_TX_HALTED`, `RDCU_SERXFER_FLOW_BRIDGE_IDLE`, `RDCU_SERXFER_FLOW_MANUAL_HOLD`), `gates` (`RDCU_SERXFER_GATE_TX_PURGED`, `RDCU_SERXFER_GATE_RX_PURGED`, `RDCU_SERXFER_GATE_INITIAL_RELEASED`, `RDCU_SERXFER_GATE_SETTINGS_FAILED`), `out_rsv`, `settings_published`, `settings_applied`, `tx_purge_published`, `rx_purge_published`, `tx_purge_applied`, `rx_purge_applied`, `tail_rsv`. Offsets: `RDCU_SERXFER_TOKEN` to `RDCU_SERXFER_TAIL_RSV`.

Rules: a take gives a token that every later call carries. In each transfer, echo the last channel bytes in the `ack_` fields. A port in use answers `RDCU_E_BUSY` to a second taker. `AWAY` in `lifecycle` can be resumed when the status shows ready: take with `RETAKE`, the ended token and `root_psp`, then transfer with the new token, your saved settings and both `SETTINGS` and `REPLAY`, without an old break; `ABSENT` ends the session. Release the port before your program ends.

## Sound

Sound devices here are USB audio and USB MIDI. With none, `RDCU_FN_AUD_DEVS` lists nothing and calls that name a device answer `RDCU_E_NODEV`; the volume records and the settings path can still be asked. A stream number that is not open answers `RDCU_E_BADARG`. Data moves through a ring in your memory that the driver reads or writes on its own.

| Function | Arguments | Buffer and result |
|---|---|---|
| `RDCU_FN_AUD_DEVS` (0050h) | none | array of `struct rdcu_auddev` (`RDCU_AUDDEV_BYTES`) |
| `RDCU_FN_AUD_OPEN` (0051h) | `arg0` device and direction (bits 8-15: 0 play, 1 record), `arg1` rate 2000 to 384000, `arg2` bits (8, 16, 24, 32) and channels (bits 8-15, 1 to 8) and float (bit 16, 32 bits only) | the ring; `retlen` a stream number |
| `RDCU_FN_AUD_CTL` (0052h) | `arg0` stream, `arg1` `RDCU_AC_START`, `RDCU_AC_PAUSE`, `RDCU_AC_RESET` (forget queued data), `RDCU_AC_CLOSE` or `RDCU_AC_VOLUME`, `arg2` the volume, left and right in the two words | none |
| `RDCU_FN_AUD_MIX` (0053h) | `arg0` device, `arg1` a control, `RDCU_AUD_SET` to set it, `arg2` the value | none; `retlen` the value in force |
| `RDCU_FN_AUD_MIDI` (0054h) | `arg0` device, FFh the built-in synthesizer, `arg1` one short message, ignored where `buflen` is not 0 | or `buflen` bytes at `buf` |
| `RDCU_FN_AUD_MIDIIN` (0058h) | `arg0` device, `arg1` 0 read, 1 open, 2 close | for read the received bytes |
| `RDCU_FN_AUD_VOLS` (0056h) | `arg0` `RDCU_VOLS_GET`, `RDCU_VOLS_SET` or `RDCU_VOLS_PATH` | array of `struct rdcu_volrec` (at most `RDCU_VOLS_MAX`), or the settings file's path (at most `RDCU_VOLS_PATHMAX`) |

0055h, 0057h and 0059h are never or not yet given and answer `RDCU_E_BADFN`. `RDCU_E_BUSY` also means no stream is free or the device's bandwidth is taken.

`rdcu_auddev`: `id`, `type` (`RDCU_AUDT_HDA`, `RDCU_AUDT_AC97`, `RDCU_AUDT_USB`; USB only here), `caps` (`RDCU_AC_OUT`, `RDCU_AC_IN`, `RDCU_AC_MIDI`, `RDCU_AC_SYNTH`, `RDCU_AC_MIDIIN`), `insrcs` and `insrc` (`RDCU_AS_NONE`, `RDCU_AS_MIC`, `RDCU_AS_LINE`, `RDCU_AS_CD`, `RDCU_AS_AUX`, `RDCU_AS_MIX`), `rate`, `vid`, `pid`, `hwvol`, `gone`, `rsv`, `name`. Offsets: `RDCU_AUDDEV_ID` to `RDCU_AUDDEV_NAME`.

Mixer controls for `arg1` of MIX and places in a volume record: `RDCU_MX_MASTER`, `RDCU_MX_WAVE`, `RDCU_MX_SYNTH`, `RDCU_MX_INPUT` (`RDCU_MX_INGAIN` is the same), `RDCU_MX_CD`, `RDCU_MX_LINE` (`RDCU_MX_COUNT` of them), each left and right in two words from 0 to 65535; `RDCU_MX_SRC` the recording source; `RDCU_MX_MUTE` 0 or 1.

`rdcu_volrec`: `key` (a check value of the device's name and ids), `vol`, `insrc`, `mute`, `rsv`. Offsets: `RDCU_VOLREC_KEY`, `RDCU_VOLREC_VOL`, `RDCU_VOLREC_INSRC`, `RDCU_VOLREC_MUTE`, size `RDCU_VOLREC_BYTES`.

**Ownership.** The ring must be in a memory block of the same DOS program as the request block (the same PSP as its owner), not a block owned by DOS itself, and must not overlap the request block or another open ring; otherwise `RDCU_E_BADARG`.

**The ring** (`struct rdcu_ring`, header of `RDCU_RING_BYTES` bytes, then the data): `magic` = `RDCU_RING_MAGIC`, `size` the data's bytes (a multiple of the sample frame), `wr` bytes written by the producer, `rd` bytes taken by the consumer, `pos` bytes heard or recorded, `flags` (`RDCU_RF_UNDERRUN`, `RDCU_RF_OVERRUN`, `RDCU_RF_GONE` the device removed, or the driver ended the stream; your own `RDCU_AC_CLOSE` does not set it), `rsv` (write 0; the driver writes in it). In a playback ring `pos` counts what the device has played; `rd` leads it by what is mixed or still on its way to the device. Offsets: `RDCU_RING_SIZE`, `RDCU_RING_WR`, `RDCU_RING_RD`, `RDCU_RING_POS`, `RDCU_RING_FLAGS`, `RDCU_RING_RSV`. The counters are 32-bit and are taken modulo `size`. With a sample frame whose size is not a power of two (3 or 6 bytes, for example), the driver refuses a counter close to wrapping and ends the stream before it wraps: close and open again. The ring lies in conventional memory allocated through DOS, header and data within one segment. Publish your counter with one 32-bit store; read the driver's until two reads agree. Keep the memory until the stream is closed.

## Cameras

| Function | Arguments | Buffer and result |
|---|---|---|
| `RDCU_FN_CAM_DEVS` (0060h) | none | array of `struct rdcu_camdev` (`RDCU_CAMDEV_BYTES`); `RDCU_E_NODEV` with no camera |
| `RDCU_FN_CAM_MODES` (0061h) | `arg0` camera | array of `struct rdcu_cammode` (`RDCU_CAMMODE_BYTES`) |
| `RDCU_FN_CAM_START` (0062h) | `arg0` camera, `arg1` the mode's place in that list | none |
| `RDCU_FN_CAM_STOP` (0063h) | `arg0` camera | none |
| `RDCU_FN_CAM_FRAME` (0064h) | `arg0` camera, `arg1` offset into the picture | at offset 0 a `struct rdcu_frame` (`RDCU_FRAME_BYTES`) and then data; else data; `retlen` the bytes |

`arg1` 0 of FRAME takes the newest picture; larger offsets continue it. Cameras are stopped by the driver when no picture was read for about 10 seconds. `RDCU_E_BUSY` while another call works on the camera.

`rdcu_camdev`: `id`, `nmodes`, `gone`, `active` (mode plus 1), `usbdev`, `name`. Offsets: `RDCU_CAMDEV_ID` to `RDCU_CAMDEV_NAME`. `rdcu_cammode`: `fmt`, `frame`, `type` (`RDCU_CAM_YUY2`, `RDCU_CAM_MJPEG`, `RDCU_CAM_NV12`), `rsv`, `w`, `h`, `interval` in 100 ns, `maxsize` (0: the mode failed the estimate made for the list; `START` may still succeed). Offsets: `RDCU_CAMMODE_FMT` to `RDCU_CAMMODE_MAXSIZE`. `rdcu_frame`: `seq`, `size`, `w`, `h`, `type`, `rsv`. Offsets: `RDCU_FRAME_SEQ`, `RDCU_FRAME_SIZE`, `RDCU_FRAME_W`, `RDCU_FRAME_H`, `RDCU_FRAME_TYPE`.

## In Windows 3.x 386 enhanced mode

The driver information, the USB tree and descriptors, safe removal, the controller, input, disk and CD functions, and the serial, sound and camera functions of the parts you chose are answered. The Thunderbolt list and the sound volume records answer `RDCU_E_NODEV` (without the sound part, the volume records answer `RDCU_E_AWAY`). The log, the settings, the disk flush, the USB transfers and the pointer functions answer `RDCU_E_AWAY`.

## WINUSB's programs

`RDCUWAPI.COM`, loaded after the driver, answers WINUSB's own interface on INT 2Fh id D4h for programs written for WINUSB; see [WINUSB's programs on this driver](winusb-interface.md). It marks its answer to AL=00h with CX=`RDCU_WAPI_CX`. A program written for this interface does not need it.

## All names

<!-- names: written by scripts/check-devguide.py --write -->

| Name | Value |
|---|---|
| `RDCU_API_MAJOR` | 0 |
| `RDCU_API_MINOR` | 13 |
| `RDCU_API_VERSION` | 0x000D |
| `RDCU_API_VERSION_12` | 12 |
| `RDCU_FN_SER_XFER` | 0x0083 |
| `RDCU_AL_SER_STAGE` | 4 |
| `RDCU_SERXFER_TOKEN` | 0 |
| `RDCU_SERXFER_BAUD` | 4 |
| `RDCU_SERXFER_DATA_BITS` | 8 |
| `RDCU_SERXFER_PARITY` | 9 |
| `RDCU_SERXFER_STOP_CODE` | 10 |
| `RDCU_SERXFER_PARITY_CHECK` | 11 |
| `RDCU_SERXFER_SETTINGS_COUNT` | 12 |
| `RDCU_SERXFER_FLOW` | 14 |
| `RDCU_SERXFER_XON` | 16 |
| `RDCU_SERXFER_XOFF` | 17 |
| `RDCU_SERXFER_XON_LIM` | 18 |
| `RDCU_SERXFER_XOFF_LIM` | 20 |
| `RDCU_SERXFER_ROOT_PSP` | 22 |
| `RDCU_SERXFER_TX_OFF` | 24 |
| `RDCU_SERXFER_TX_SEG` | 26 |
| `RDCU_SERXFER_TX_COUNT` | 28 |
| `RDCU_SERXFER_RX_OFF` | 30 |
| `RDCU_SERXFER_RX_SEG` | 32 |
| `RDCU_SERXFER_RX_ROOM` | 34 |
| `RDCU_SERXFER_ACK_OVERRUN` | 36 |
| `RDCU_SERXFER_ACK_PARITY` | 37 |
| `RDCU_SERXFER_ACK_FRAMING` | 38 |
| `RDCU_SERXFER_ACK_BREAK` | 39 |
| `RDCU_SERXFER_FLAGS` | 40 |
| `RDCU_SERXFER_USER_RX_CAPACITY` | 42 |
| `RDCU_SERXFER_USER_RX_FREE` | 44 |
| `RDCU_SERXFER_ACK_CTS` | 46 |
| `RDCU_SERXFER_ACK_DSR` | 47 |
| `RDCU_SERXFER_ACK_RI_END` | 48 |
| `RDCU_SERXFER_ACK_DCD` | 49 |
| `RDCU_SERXFER_MANUAL` | 50 |
| `RDCU_SERXFER_INPUT_RSV` | 51 |
| `RDCU_SERXFER_OUT_TOKEN` | 52 |
| `RDCU_SERXFER_PRESENT` | 56 |
| `RDCU_SERXFER_GENERATION` | 57 |
| `RDCU_SERXFER_LIFECYCLE` | 58 |
| `RDCU_SERXFER_MODEM` | 59 |
| `RDCU_SERXFER_LINE_EVENTS` | 60 |
| `RDCU_SERXFER_MODEM_DELTAS` | 61 |
| `RDCU_SERXFER_OVERRUN` | 62 |
| `RDCU_SERXFER_PARITY_EVENT` | 63 |
| `RDCU_SERXFER_FRAMING` | 64 |
| `RDCU_SERXFER_BREAK_EVENT` | 65 |
| `RDCU_SERXFER_CTS` | 66 |
| `RDCU_SERXFER_DSR` | 67 |
| `RDCU_SERXFER_RI_END` | 68 |
| `RDCU_SERXFER_DCD` | 69 |
| `RDCU_SERXFER_TX_TAKEN` | 70 |
| `RDCU_SERXFER_RX_RETURNED` | 72 |
| `RDCU_SERXFER_TX_CORE` | 74 |
| `RDCU_SERXFER_TX_INFLIGHT` | 76 |
| `RDCU_SERXFER_TX_RING` | 78 |
| `RDCU_SERXFER_WORK` | 80 |
| `RDCU_SERXFER_FLOW_STATE` | 81 |
| `RDCU_SERXFER_GATES` | 82 |
| `RDCU_SERXFER_OUT_RSV` | 83 |
| `RDCU_SERXFER_SETTINGS_PUBLISHED` | 84 |
| `RDCU_SERXFER_SETTINGS_APPLIED` | 86 |
| `RDCU_SERXFER_TX_PURGE_PUBLISHED` | 88 |
| `RDCU_SERXFER_RX_PURGE_PUBLISHED` | 89 |
| `RDCU_SERXFER_TX_PURGE_APPLIED` | 90 |
| `RDCU_SERXFER_RX_PURGE_APPLIED` | 91 |
| `RDCU_SERXFER_TAIL_RSV` | 92 |
| `RDCU_SERXFER_BYTES` | 96 |
| `RDCU_SERXFER_SLOTS` | 4 |
| `RDCU_SERXFER_OP_TRANSFER` | 0 |
| `RDCU_SERXFER_OP_TAKE` | 1 |
| `RDCU_SERXFER_OP_RELEASE` | 2 |
| `RDCU_SERXFER_OP_STATUS` | 3 |
| `RDCU_SERXFER_OP_LEASE` | 4 |
| `RDCU_SERXFER_LEASE_HOLD` | 0 |
| `RDCU_SERXFER_LEASE_RENEW` | 1 |
| `RDCU_SERXFER_F_RING_ONLY` | 1 |
| `RDCU_SERXFER_F_SETTINGS` | 2 |
| `RDCU_SERXFER_F_PURGE_TX` | 4 |
| `RDCU_SERXFER_F_PURGE_RX` | 8 |
| `RDCU_SERXFER_F_DTR` | 16 |
| `RDCU_SERXFER_F_RTS` | 32 |
| `RDCU_SERXFER_F_BREAK` | 64 |
| `RDCU_SERXFER_F_RETAKE` | 128 |
| `RDCU_SERXFER_F_REPLAY` | 256 |
| `RDCU_SERXFER_F_KNOWN` | 511 |
| `RDCU_SERXFER_MANUAL_NONE` | 0 |
| `RDCU_SERXFER_MANUAL_SETXOFF` | 1 |
| `RDCU_SERXFER_MANUAL_SETXON` | 2 |
| `RDCU_SERXFER_MANUAL_SETRTS` | 3 |
| `RDCU_SERXFER_MANUAL_CLRRTS` | 4 |
| `RDCU_SERXFER_MANUAL_SETDTR` | 5 |
| `RDCU_SERXFER_MANUAL_CLRDTR` | 6 |
| `RDCU_SERXFER_LIFE_AWAY` | 0 |
| `RDCU_SERXFER_LIFE_ABSENT` | 1 |
| `RDCU_SERXFER_LIFE_PRESENT` | 2 |
| `RDCU_SERXFER_WORK_RAN` | 1 |
| `RDCU_SERXFER_WORK_OWED` | 2 |
| `RDCU_SERXFER_WORK_STAGED` | 4 |
| `RDCU_SERXFER_WORK_READY` | 8 |
| `RDCU_SERXFER_WORK_MISMATCH` | 32 |
| `RDCU_SERXFER_FLOW_REMOTE_HOLD` | 1 |
| `RDCU_SERXFER_FLOW_XOFF_SENT` | 2 |
| `RDCU_SERXFER_FLOW_TX_HALTED` | 4 |
| `RDCU_SERXFER_FLOW_BRIDGE_IDLE` | 8 |
| `RDCU_SERXFER_FLOW_MANUAL_HOLD` | 16 |
| `RDCU_SERXFER_GATE_TX_PURGED` | 1 |
| `RDCU_SERXFER_GATE_RX_PURGED` | 2 |
| `RDCU_SERXFER_GATE_INITIAL_RELEASED` | 4 |
| `RDCU_SERXFER_GATE_SETTINGS_FAILED` | 8 |
| `RDCU_SERXFER_LINE_OVERRUN` | 1 |
| `RDCU_SERXFER_LINE_PARITY` | 2 |
| `RDCU_SERXFER_LINE_FRAMING` | 4 |
| `RDCU_SERXFER_LINE_BREAK` | 8 |
| `RDCU_SERXFER_LINE_ATTRIBUTED` | 128 |
| `RDCU_SERXFER_MODEM_CTS` | 1 |
| `RDCU_SERXFER_MODEM_DSR` | 2 |
| `RDCU_SERXFER_MODEM_RI_END` | 4 |
| `RDCU_SERXFER_MODEM_DCD` | 8 |
| `RDCU_SERXFER_STAGE_REQ` | 0x0000 |
| `RDCU_SERXFER_STAGE_RESULT` | 0x0020 |
| `RDCU_SERXFER_STAGE_TX` | 0x00A0 |
| `RDCU_SERXFER_STAGE_RX` | 0x04A0 |
| `RDCU_SERXFER_STAGE_END` | 0x0CA0 |
| `RDCU_SERXFER_STAGE_BYTES` | 0x1000 |
| `RDCU_API_VERSION_11` | 11 |
| `RDCU_FN_PTR_REGISTER` | 0x90 |
| `RDCU_FN_PTR_WITHDRAW` | 0x91 |
| `RDCU_FN_PTR_MAILBOX` | 0x92 |
| `RDCU_PTR_MARKER` | 0x5054 |
| `RDCU_PTR_ID_NONE` | 0 |
| `RDCU_PTR_ID_USB` | 1 |
| `RDCU_PTR_ID_WINHID` | 2 |
| `RDCU_PTR_ID_BIOS` | 3 |
| `RDCU_PTR_F_AUX` | 1 |
| `RDCU_PTR_F_ROUTE` | 2 |
| `RDCU_PTR_F_DISJOINT` | 4 |
| `RDCU_PTR_F_KNOWN` | 7 |
| `RDCU_PTR_PROTO` | 1 |
| `RDCU_PTR_NAME_BYTES` | 16 |
| `RDCU_PTR_REPORT_BYTES` | 16 |
| `RDCU_PTR_REPORT_DX` | 0 |
| `RDCU_PTR_REPORT_DY` | 2 |
| `RDCU_PTR_REPORT_ABSX` | 4 |
| `RDCU_PTR_REPORT_ABSY` | 6 |
| `RDCU_PTR_REPORT_WHEEL` | 8 |
| `RDCU_PTR_REPORT_BUTTONS` | 9 |
| `RDCU_PTR_REPORT_ID` | 10 |
| `RDCU_PTR_REPORT_FLAGS` | 11 |
| `RDCU_PTR_REPORT_SEQ` | 12 |
| `RDCU_PTR_REPORT_F_ABS` | 1 |
| `RDCU_PTR_REPORT_F_OVERRUN` | 2 |
| `RDCU_PTR_BTN_LEFT` | 1 |
| `RDCU_PTR_BTN_RIGHT` | 2 |
| `RDCU_PTR_BTN_MIDDLE` | 4 |
| `RDCU_PTR_BTN_BACK` | 8 |
| `RDCU_PTR_BTN_FORWARD` | 16 |
| `RDCU_PTR_OP_PUT` | 0 |
| `RDCU_PTR_OP_RENEW` | 1 |
| `RDCU_PTR_OP_READ` | 2 |
| `RDCU_PTR_OP_CLOSE` | 3 |
| `RDCU_PTR_OP_START` | 4 |
| `RDCU_PTR_OP_ACKDIS` | 5 |
| `RDCU_PTR_LEASE_TICKS` | 36 |
| `RDCU_PTR_RENEW_TICKS` | 9 |
| `RDCU_PTR_CLAIM_TICKS` | 9 |
| `RDCU_PTR_TICK_WRAP` | 0x1800B0 |
| `RDCU_PTR_CALL_BYTES` | 52 |
| `RDCU_API_VERSION_09` | 0x9 |
| `RDCU_API_VERSION_10` | 10 |
| `RDCU_FN_SER_PORTS` | 128 |
| `RDCU_FN_SER_RATE` | 129 |
| `RDCU_SER_RESERVED_KICK` | 130 |
| `RDCU_SERPORT_BYTES` | 32 |
| `RDCU_SERPORT_INDEX` | 0 |
| `RDCU_SERPORT_COM` | 1 |
| `RDCU_SERPORT_STATE` | 2 |
| `RDCU_SERPORT_KIND` | 3 |
| `RDCU_SERPORT_ID` | 4 |
| `RDCU_SERPORT_VID` | 6 |
| `RDCU_SERPORT_PID` | 8 |
| `RDCU_SERPORT_RESERVED` | 10 |
| `RDCU_SERPORT_RATE` | 12 |
| `RDCU_SERPORT_SEGMENT` | 16 |
| `RDCU_SERPORT_OFFSET` | 18 |
| `RDCU_SERPORT_NAME` | 20 |
| `RDCU_SER_STATE_PRESENT` | 1 |
| `RDCU_SER_STATE_OPEN` | 2 |
| `RDCU_SER_STATE_FOSSIL` | 4 |
| `RDCU_SER_KIND_UNKNOWN` | 0 |
| `RDCU_SER_KIND_ACM` | 1 |
| `RDCU_SER_KIND_FTDI` | 2 |
| `RDCU_SER_KIND_PL2303` | 3 |
| `RDCU_SER_KIND_CP210X` | 4 |
| `RDCU_SER_KIND_CH34X` | 5 |
| `RDCU_MX_FIRST` | 0xC0 |
| `RDCU_MX_BX` | 0x4452 |
| `RDCU_MX_CX` | 0x5543 |
| `RDCU_WAPI_CX` | 0x4157 |
| `RDCU_PB_SIG` | 0 |
| `RDCU_PB_VERSION` | 4 |
| `RDCU_PB_SIZE` | 6 |
| `RDCU_PB_ID` | 8 |
| `RDCU_PB_STATE` | 9 |
| `RDCU_PB_MOUSE` | 10 |
| `RDCU_PB_MLAYOUT` | 12 |
| `RDCU_PB_SEG` | 14 |
| `RDCU_PB_RSV` | 16 |
| `RDCU_PB_BYTES` | 20 |
| `RDCU_MB_LAYOUT` | 0x0001 |
| `RDCU_ST_SERVING` | 0 |
| `RDCU_ST_WINDOWS` | 1 |
| `RDCU_ST_ASIDE` | 2 |
| `RDCU_ST_NOHC` | 3 |
| `RDCU_AL_CHECK` | 0x00 |
| `RDCU_AL_CALL` | 0x01 |
| `RDCU_AL_MOUSE` | 0x03 |
| `RDCU_FN_INFO` | 0x0001 |
| `RDCU_FN_USBTREE` | 0x0010 |
| `RDCU_FN_USBDESC` | 0x0011 |
| `RDCU_FN_USBEJECT` | 0x0012 |
| `RDCU_FN_TBTREE` | 0x0013 |
| `RDCU_FN_HCS` | 0x0014 |
| `RDCU_FN_INPUT` | 0x0015 |
| `RDCU_FN_DISKS` | 0x0020 |
| `RDCU_FN_RAWREAD` | 0x0021 |
| `RDCU_FN_UNITS` | 0x0022 |
| `RDCU_FN_CDREQ` | 0x0023 |
| `RDCU_FN_BIOSMAP` | 0x0025 |
| `RDCU_FN_LOG` | 0x0030 |
| `RDCU_FN_SETOPT` | 0x0040 |
| `RDCU_FN_FLUSH` | 0x0041 |
| `RDCU_FN_LOGX` | 0x0042 |
| `RDCU_LOGX_NEWEST` | 0 |
| `RDCU_LOGX_CURSOR` | 1 |
| `RDCU_LOGX_OLDEST` | 2 |
| `RDCU_LOGX_MIN` | 64 |
| `RDCU_LOGX_MAGIC` | 0x584C4452 |
| `RDCU_LOGX_H_TOTAL` | 3 |
| `RDCU_LOGX_H_FLAGS` | 4 |
| `RDCU_LOGX_H_ENTRY` | 5 |
| `RDCU_LOGX_H_ENTRIES` | 6 |
| `RDCU_LOGX_H_AT` | 7 |
| `RDCU_LOGX_H_NEEDED` | 11 |
| `RDCU_LOGX_F_HEADER_ONLY` | 0x01 |
| `RDCU_LOGX_F_CUT` | 0x04 |
| `RDCU_LOGX_E_KIND` | 0 |
| `RDCU_LOGX_E_FLAGS` | 3 |
| `RDCU_LOGX_E_OFFSET` | 4 |
| `RDCU_LOGX_E_BYTES` | 5 |
| `RDCU_LOGX_E_EPOCH` | 6 |
| `RDCU_LOGX_E_FIRST` | 7 |
| `RDCU_LOGX_E_NEXT` | 8 |
| `RDCU_LOGX_E_LOST` | 9 |
| `RDCU_LOGX_K_TEXT` | 1 |
| `RDCU_LOGX_K_COUNTS` | 2 |
| `RDCU_VOLS_GET` | 0 |
| `RDCU_VOLS_SET` | 1 |
| `RDCU_VOLS_PATH` | 2 |
| `RDCU_VOLS_MAX` | 16 |
| `RDCU_VOLS_PATHMAX` | 128 |
| `RDCU_FN_AUD_DEVS` | 0x0050 |
| `RDCU_FN_AUD_OPEN` | 0x0051 |
| `RDCU_FN_AUD_CTL` | 0x0052 |
| `RDCU_FN_AUD_MIX` | 0x0053 |
| `RDCU_FN_AUD_MIDI` | 0x0054 |
| `RDCU_FN_AUD_VOLS` | 0x0056 |
| `RDCU_FN_AUD_MIDIIN` | 0x0058 |
| `RDCU_FN_CAM_DEVS` | 0x0060 |
| `RDCU_FN_CAM_MODES` | 0x0061 |
| `RDCU_FN_CAM_START` | 0x0062 |
| `RDCU_FN_CAM_STOP` | 0x0063 |
| `RDCU_FN_CAM_FRAME` | 0x0064 |
| `RDCU_FN_USB_OPEN` | 0xA0 |
| `RDCU_FN_USB_CLOSE` | 0xA1 |
| `RDCU_FN_USB_CONTROL` | 0xA2 |
| `RDCU_FN_USB_IDENT` | 0xA3 |
| `RDCU_FN_USB_XFER` | 0xA4 |
| `RDCU_FN_USB_RESETEP` | 0xA5 |
| `RDCU_FN_USB_BENCH` | 0xA6 |
| `RDCU_FN_USB_READQ` | 0xA7 |
| `RDCU_FN_USB_POLL` | 0xA8 |
| `RDCU_FN_USB_CANCEL` | 0xA9 |
| `RDCU_USB_RESERVED_FIRST` | 0xAA |
| `RDCU_USB_RESERVED_LAST` | 0xAF |
| `RDCU_USB_HANDLE_BIT` | 0x80000000 |
| `RDCU_USB_OPEN_FLAGS_MASK` | 0xFFFF |
| `RDCU_USB_OPEN_LEASE_SHIFT` | 16 |
| `RDCU_USB_LEASE_DEFAULT` | 60 |
| `RDCU_USB_LEASE_MIN` | 60 |
| `RDCU_USB_LEASE_MAX` | 600 |
| `RDCU_USB_IDENT_ELIGIBLE` | 1 |
| `RDCU_USB_IDENT_QUEUEOK` | 2 |
| `RDCU_USB_IDENT_OWNED` | 4 |
| `RDCU_USB_POLL_LARGE` | 1 |
| `RDCU_USB_CONTROL_MAX` | 4096 |
| `RDCU_USB_DATA_MAX` | 65536 |
| `RDCU_USB_TIMEOUT_MAX` | 60000 |
| `RDCU_EJECT_BIOS` | 0 |
| `RDCU_EJECT_FILES` | 1 |
| `RDCU_EJECT_WINDOWS` | 2 |
| `RDCU_EJECT_BUSY` | 3 |
| `RDCU_EJECT_UNKNOWN` | 4 |
| `RDCU_EJECT_FULL` | 5 |
| `RDCU_OPT_DEBUG` | 4 |
| `RDCU_OPT_SPEED` | 5 |
| `RDCU_OPT_ASK` | 0xFFFFFFFF |
| `RDCU_OPT_DEBUGMIN` | 1 |
| `RDCU_OPT_DEBUGMAX` | 4 |
| `RDCU_OPT_SPEEDMIN` | 25 |
| `RDCU_OPT_SPEEDMAX` | 400 |
| `RDCU_E_OK` | 0 |
| `RDCU_E_BADFN` | 1 |
| `RDCU_E_NODEV` | 2 |
| `RDCU_E_IO` | 3 |
| `RDCU_E_SMALL` | 4 |
| `RDCU_E_BUSY` | 5 |
| `RDCU_E_NOCORE` | 6 |
| `RDCU_E_AWAY` | 7 |
| `RDCU_E_DENIED` | 8 |
| `RDCU_E_BADARG` | 9 |
| `RDCU_E_PENDING` | 10 |
| `RDCU_E_USBSTALL` | 11 |
| `RDCU_E_XFERTIMEOUT` | 12 |
| `RDCU_E_XFERCANCEL` | 13 |
| `RDCU_E_UNSUPPORTED` | 14 |
| `RDCU_REQ_FN` | 0 |
| `RDCU_REQ_STATUS` | 2 |
| `RDCU_REQ_ARG0` | 4 |
| `RDCU_REQ_ARG1` | 8 |
| `RDCU_REQ_ARG2` | 12 |
| `RDCU_REQ_BUFLEN` | 16 |
| `RDCU_REQ_RETLEN` | 20 |
| `RDCU_REQ_BUF` | 24 |
| `RDCU_REQ_RSV` | 28 |
| `RDCU_REQ_BYTES` | 32 |
| `rdcu_apireq` | structure |
| `RDCU_INFO_VERSION` | 0 |
| `RDCU_INFO_STATE` | 2 |
| `RDCU_INFO_FIRSTDRIVE` | 3 |
| `RDCU_INFO_CONTRACT` | 4 |
| `RDCU_INFO_OPTS` | 8 |
| `RDCU_INFO_OWN` | 12 |
| `RDCU_INFO_CORECOMMIT` | 16 |
| `RDCU_INFO_CLASSCOMMIT` | 36 |
| `RDCU_INFO_BUILD` | 56 |
| `RDCU_INFO_HCSERVED` | 88 |
| `RDCU_INFO_HCLEFT` | 89 |
| `RDCU_INFO_DEVICES` | 90 |
| `RDCU_INFO_DISKS` | 91 |
| `RDCU_INFO_UNITS` | 92 |
| `RDCU_INFO_KEYBOARDS` | 93 |
| `RDCU_INFO_POINTERS` | 94 |
| `RDCU_INFO_POOLFREE` | 96 |
| `RDCU_INFO_UPTIME` | 100 |
| `RDCU_INFO_BYTES01` | 104 |
| `RDCU_INFO_CDDRIVES` | 104 |
| `RDCU_INFO_BYTES` | 108 |
| `rdcu_info` | structure |
| `RDCU_CDREQ_MIN` | 13 |
| `RDCU_ID_HC` | 0x4000 |
| `RDCU_ID_PORT` | 0x8000 |
| `RDCU_UN_HC` | 1 |
| `RDCU_UN_DEV` | 2 |
| `RDCU_UN_PORT` | 3 |
| `RDCU_UD_NONE` | 0 |
| `RDCU_UD_HUB` | 1 |
| `RDCU_UD_KBD` | 2 |
| `RDCU_UD_MOUSE` | 3 |
| `RDCU_UD_BOT` | 4 |
| `RDCU_UD_UAS` | 5 |
| `RDCU_UD_HIDOTHER` | 6 |
| `RDCU_UD_AUDIO` | 7 |
| `RDCU_UD_MIDI` | 8 |
| `RDCU_UD_TABLET` | 9 |
| `RDCU_UD_VIDEO` | 10 |
| `RDCU_HCT_UHCI` | 1 |
| `RDCU_HCT_OHCI` | 2 |
| `RDCU_HCT_EHCI` | 3 |
| `RDCU_HCT_XHCI` | 4 |
| `RDCU_PS_CONNECT` | 0x00000001 |
| `RDCU_PS_ENABLE` | 0x00000002 |
| `RDCU_PS_POWER` | 0x00000008 |
| `RDCU_PS_OVERCURRENT` | 0x00000010 |
| `RDCU_PS_COMPANION` | 0x00000080 |
| `RDCU_PS_SAFE` | 0x00800000 |
| `RDCU_PS_STATE_SHIFT` | 24 |
| `RDCU_PST_EMPTY` | 0 |
| `RDCU_PST_CONNECTING` | 1 |
| `RDCU_PST_ACTIVE` | 2 |
| `RDCU_PST_COMPANION` | 4 |
| `RDCU_NODE_TYPE` | 0 |
| `RDCU_NODE_DEPTH` | 1 |
| `RDCU_NODE_SPEED` | 2 |
| `RDCU_NODE_PORT` | 3 |
| `RDCU_NODE_ID` | 4 |
| `RDCU_NODE_PARENT` | 6 |
| `RDCU_NODE_VID` | 8 |
| `RDCU_NODE_PID` | 10 |
| `RDCU_NODE_BCD` | 12 |
| `RDCU_NODE_BCDUSB` | 14 |
| `RDCU_NODE_CLS` | 16 |
| `RDCU_NODE_NPORTS` | 20 |
| `RDCU_NODE_DRIVER` | 21 |
| `RDCU_NODE_HCTYPE` | 22 |
| `RDCU_NODE_CONFIG` | 23 |
| `RDCU_NODE_MAXPOWER` | 24 |
| `RDCU_NODE_IFACES` | 26 |
| `RDCU_NODE_PORTSTATUS` | 28 |
| `RDCU_NODE_PCILOC` | 40 |
| `RDCU_NODE_MMIO` | 44 |
| `RDCU_NODE_IRQ` | 48 |
| `RDCU_NODE_LUNS` | 49 |
| `RDCU_NODE_LETTERS` | 52 |
| `RDCU_NODE_MANUF` | 60 |
| `RDCU_NODE_PRODUCT` | 92 |
| `RDCU_NODE_SERIAL` | 132 |
| `RDCU_NODE_BYTES` | 156 |
| `rdcu_usbnode` | structure |
| `RDCU_HC_SERVED` | 0 |
| `RDCU_HC_SWITCH` | 1 |
| `RDCU_HC_OTHER` | 2 |
| `RDCU_HC_BIOS` | 3 |
| `RDCU_HC_ABOVE4G` | 4 |
| `RDCU_HC_FAILED` | 5 |
| `RDCU_HC_KEPTOFF` | 6 |
| `RDCU_HC_NOTTAKEN` | 7 |
| `RDCU_HC_STOPPED` | 8 |
| `RDCU_HC_TYPE` | 0 |
| `RDCU_HC_STATE` | 1 |
| `RDCU_HC_IRQ` | 2 |
| `RDCU_HC_EHCI` | 3 |
| `RDCU_HC_PCILOC` | 4 |
| `RDCU_HC_VID` | 6 |
| `RDCU_HC_DID` | 8 |
| `RDCU_HC_PORTS` | 10 |
| `RDCU_HC_NODE` | 11 |
| `RDCU_HC_BASE` | 12 |
| `RDCU_HC_BASEHI` | 16 |
| `RDCU_HC_WHY` | 20 |
| `RDCU_HC_BYTES` | 32 |
| `RDCU_HCW_TAKEN` | 0 |
| `RDCU_HCW_NOHC` | 1 |
| `RDCU_HCW_NOTHC` | 2 |
| `RDCU_HCW_WINUSB` | 3 |
| `RDCU_HCW_BADSW` | 4 |
| `RDCU_HCW_NOMSC` | 5 |
| `RDCU_HCW_TYPESW` | 6 |
| `RDCU_HCW_BOOTDISK` | 8 |
| `RDCU_HC_MAX` | 16 |
| `rdcu_hc` | structure |
| `RDCU_IN_KBD` | 0x01 |
| `RDCU_IN_MOUSE` | 0x02 |
| `RDCU_IN_TABLET` | 0x04 |
| `RDCU_INF_NOHID` | 0x0001 |
| `RDCU_INF_NOKBC` | 0x0002 |
| `RDCU_INF_WHEEL` | 0x0004 |
| `RDCU_INF_WINMBOX` | 0x0008 |
| `RDCU_INF_AUXBIOS` | 0x0010 |
| `RDCU_INF_MBOX` | 0x0020 |
| `RDCU_IN_KEYBOARDS` | 0 |
| `RDCU_IN_POINTERS` | 1 |
| `RDCU_IN_NDEV` | 2 |
| `RDCU_IN_LOCKS` | 3 |
| `RDCU_IN_SPEED` | 4 |
| `RDCU_IN_FLAGS` | 6 |
| `RDCU_IN_MFLAGS` | 8 |
| `RDCU_IN_WHEELW` | 10 |
| `RDCU_IN_DEV` | 12 |
| `RDCU_IN_MAXDEV` | 8 |
| `RDCU_IN_BYTES` | 48 |
| `rdcu_input` | structure |
| `RDCU_DISK_INDEX` | 0 |
| `RDCU_DISK_KIND` | 1 |
| `RDCU_DISK_PRESENT` | 2 |
| `RDCU_DISK_SHARED` | 3 |
| `RDCU_DISK_SECLO` | 4 |
| `RDCU_DISK_SECHI` | 8 |
| `RDCU_DISK_SSIZE` | 12 |
| `RDCU_DISK_MODEL` | 32 |
| `RDCU_DISK_SERIAL` | 73 |
| `RDCU_DISK_LETTERS` | 94 |
| `RDCU_DISK_USBDEV` | 104 |
| `RDCU_DISK_BYTES` | 106 |
| `rdcu_diskinfo` | structure |
| `RDCU_UNIT_TYPE` | 0 |
| `RDCU_UNIT_STATE` | 1 |
| `RDCU_UNIT_DISK` | 2 |
| `RDCU_UNIT_PART` | 3 |
| `RDCU_UNIT_LBA` | 12 |
| `RDCU_UNIT_SECTORS` | 16 |
| `RDCU_UNIT_BPB` | 28 |
| `RDCU_UNIT_LABEL` | 53 |
| `RDCU_UNIT_BYTES` | 64 |
| `RDCU_UT_NONE` | 0 |
| `RDCU_UT_FIXED` | 1 |
| `RDCU_UT_SLOT` | 2 |
| `RDCU_US_PRESENT` | 0x01 |
| `RDCU_US_CHANGED` | 0x02 |
| `RDCU_US_WPROT` | 0x04 |
| `RDCU_US_EJECTED` | 0x08 |
| `RDCU_US_FOREIGN` | 0x10 |
| `RDCU_US_TAKEN` | 0x20 |
| `rdcu_unit` | structure |
| `RDCU_BM_DISK` | 0 |
| `RDCU_BM_SECTORS` | 8 |
| `RDCU_BM_SECTORSHI` | 40 |
| `RDCU_BM_BYTES02` | 72 |
| `RDCU_BM_DRIVES` | 72 |
| `RDCU_BM_FLAGS` | 104 |
| `RDCU_BM_BYTES` | 108 |
| `RDCU_BM_KNOWN` | 0x0001 |
| `rdcu_biosmap` | structure |
| `RDCU_RING_MAGIC` | 0x47524452 |
| `RDCU_RF_UNDERRUN` | 0x0001 |
| `RDCU_RF_OVERRUN` | 0x0002 |
| `RDCU_RF_GONE` | 0x0004 |
| `RDCU_RING_SIZE` | 4 |
| `RDCU_RING_WR` | 8 |
| `RDCU_RING_RD` | 12 |
| `RDCU_RING_POS` | 16 |
| `RDCU_RING_FLAGS` | 20 |
| `RDCU_RING_RSV` | 24 |
| `RDCU_RING_BYTES` | 32 |
| `rdcu_ring` | structure |
| `RDCU_AC_OUT` | 0x01 |
| `RDCU_AC_IN` | 0x02 |
| `RDCU_AC_MIDI` | 0x04 |
| `RDCU_AC_SYNTH` | 0x08 |
| `RDCU_AC_MIDIIN` | 0x10 |
| `RDCU_AS_NONE` | 0 |
| `RDCU_AC_START` | 1 |
| `RDCU_AC_PAUSE` | 2 |
| `RDCU_AC_RESET` | 3 |
| `RDCU_AC_CLOSE` | 4 |
| `RDCU_AC_VOLUME` | 5 |
| `RDCU_AS_MIC` | 0x01 |
| `RDCU_AS_LINE` | 0x02 |
| `RDCU_AS_CD` | 0x04 |
| `RDCU_AS_AUX` | 0x08 |
| `RDCU_AS_MIX` | 0x10 |
| `RDCU_MX_INGAIN` | 3 |
| `RDCU_MX_SRC` | 0x100 |
| `RDCU_MX_MUTE` | 0x101 |
| `RDCU_AUD_SET` | 0x80000000 |
| `RDCU_AUDT_HDA` | 1 |
| `RDCU_AUDT_AC97` | 2 |
| `RDCU_AUDT_USB` | 3 |
| `RDCU_AUDDEV_ID` | 0 |
| `RDCU_AUDDEV_TYPE` | 1 |
| `RDCU_AUDDEV_CAPS` | 2 |
| `RDCU_AUDDEV_INSRCS` | 3 |
| `RDCU_AUDDEV_RATE` | 4 |
| `RDCU_AUDDEV_VID` | 8 |
| `RDCU_AUDDEV_PID` | 10 |
| `RDCU_AUDDEV_INSRC` | 12 |
| `RDCU_AUDDEV_HWVOL` | 13 |
| `RDCU_AUDDEV_GONE` | 14 |
| `RDCU_AUDDEV_NAME` | 16 |
| `RDCU_AUDDEV_BYTES` | 64 |
| `rdcu_auddev` | structure |
| `RDCU_MX_MASTER` | 0 |
| `RDCU_MX_WAVE` | 1 |
| `RDCU_MX_SYNTH` | 2 |
| `RDCU_MX_INPUT` | 3 |
| `RDCU_MX_CD` | 4 |
| `RDCU_MX_LINE` | 5 |
| `RDCU_MX_COUNT` | 6 |
| `RDCU_VOLREC_KEY` | 0 |
| `RDCU_VOLREC_VOL` | 4 |
| `RDCU_VOLREC_INSRC` | 28 |
| `RDCU_VOLREC_MUTE` | 29 |
| `RDCU_VOLREC_BYTES` | 32 |
| `rdcu_volrec` | structure |
| `RDCU_CAMDEV_ID` | 0 |
| `RDCU_CAMDEV_NMODES` | 1 |
| `RDCU_CAMDEV_GONE` | 2 |
| `RDCU_CAMDEV_ACTIVE` | 3 |
| `RDCU_CAMDEV_USBDEV` | 4 |
| `RDCU_CAMDEV_NAME` | 6 |
| `RDCU_CAMDEV_BYTES` | 70 |
| `rdcu_camdev` | structure |
| `RDCU_CAM_YUY2` | 1 |
| `RDCU_CAM_MJPEG` | 2 |
| `RDCU_CAM_NV12` | 3 |
| `RDCU_CAMMODE_FMT` | 0 |
| `RDCU_CAMMODE_FRAME` | 1 |
| `RDCU_CAMMODE_TYPE` | 2 |
| `RDCU_CAMMODE_W` | 4 |
| `RDCU_CAMMODE_H` | 6 |
| `RDCU_CAMMODE_INTERVAL` | 8 |
| `RDCU_CAMMODE_MAXSIZE` | 12 |
| `RDCU_CAMMODE_BYTES` | 16 |
| `rdcu_cammode` | structure |
| `RDCU_FRAME_SEQ` | 0 |
| `RDCU_FRAME_SIZE` | 4 |
| `RDCU_FRAME_W` | 8 |
| `RDCU_FRAME_H` | 10 |
| `RDCU_FRAME_TYPE` | 12 |
| `RDCU_FRAME_BYTES` | 16 |
| `rdcu_frame` | structure |
| `RDCU_TN_HOST` | 1 |
| `RDCU_TN_ROUTER` | 2 |
| `RDCU_TN_ADAPTER` | 3 |
| `RDCU_TN_TUNNEL` | 4 |
| `RDCU_TN_ICMDEV` | 5 |
| `RDCU_TNF_USB4` | 0x01 |
| `RDCU_TNF_ACTIVE` | 0x02 |
| `RDCU_TNF_FIRMWARE` | 0x04 |
| `RDCU_TNF_APPROVED` | 0x08 |
| `RDCU_TNF_TBT` | 0x40 |
| `RDCU_TNF_MODESHIFT` | 4 |
| `RDCU_TNF_MODEMASK` | 0x30 |
| `RDCU_TM_NONE` | 0 |
| `RDCU_TM_SOFTWARE` | 1 |
| `RDCU_TM_FIRMWARE` | 2 |
| `RDCU_TT_LANE` | 0 |
| `RDCU_TT_PCIE` | 1 |
| `RDCU_TT_USB3` | 2 |
| `RDCU_TT_DP` | 14 |
| `RDCU_LS_DISABLED` | 0 |
| `RDCU_LS_TRAINING` | 1 |
| `RDCU_LS_CL0` | 2 |
| `RDCU_LS_CLD` | 7 |
| `RDCU_TV_WHOLE` | 0 |
| `RDCU_TV_BUSY` | 1 |
| `RDCU_TV_NOTBUILT` | 2 |
| `RDCU_TV_NOHANDLE` | 3 |
| `RDCU_TV_SHORT` | 4 |
| `RDCU_TV_NOROOM` | 5 |
| `RDCU_TV_BADVIEW` | 6 |
| `RDCU_TN_NONE8` | 0xFF |
| `RDCU_TN_NONE16` | 0xFFFF |
| `RDCU_TN_NONE32` | 0xFFFFFFFF |
| `RDCU_TNO_TYPE` | 0 |
| `RDCU_TNO_DEPTH` | 1 |
| `RDCU_TNO_PORT` | 2 |
| `RDCU_TNO_FLAGS` | 3 |
| `RDCU_TNO_VENDOR` | 4 |
| `RDCU_TNO_DEVICE` | 6 |
| `RDCU_TNO_ROUTELO` | 8 |
| `RDCU_TNO_ROUTEHI` | 12 |
| `RDCU_TNO_TUNNEL` | 16 |
| `RDCU_TNO_SRC` | 17 |
| `RDCU_TNO_DST` | 18 |
| `RDCU_TNO_NHOPS` | 19 |
| `RDCU_TNO_BWUP` | 20 |
| `RDCU_TNO_BWDOWN` | 24 |
| `RDCU_TNO_NAME` | 28 |
| `RDCU_TNO_BYTES` | 64 |
| `rdcu_tbnode` | structure |
| `RDCU_USBIDENT_GENERATION` | 0 |
| `RDCU_USBIDENT_MAX_TRANSFER` | 4 |
| `RDCU_USBIDENT_MAX_CONTROL` | 8 |
| `RDCU_USBIDENT_FLAGS` | 10 |
| `RDCU_USBIDENT_VID` | 12 |
| `RDCU_USBIDENT_PID` | 14 |
| `RDCU_USBIDENT_BYTES` | 16 |
| `rdcu_usbident` | structure |
| `RDCU_USBBENCH_BYTES_PER_TRANSFER` | 0 |
| `RDCU_USBBENCH_COUNT` | 4 |
| `RDCU_USBBENCH_TIMEOUT_MS` | 8 |
| `RDCU_USBBENCH_DEPTH` | 12 |
| `RDCU_USBBENCH_RESERVED` | 14 |
| `RDCU_USBBENCH_BYTES` | 16 |
| `rdcu_usbbench` | structure |
| `RDCU_USBBENCH_RESULT_BYTES_MOVED` | 0 |
| `RDCU_USBBENCH_RESULT_ELAPSED_MS` | 4 |
| `RDCU_USBBENCH_RESULT_COMPLETED` | 8 |
| `RDCU_USBBENCH_RESULT_PEAK_ACTIVE` | 12 |
| `RDCU_USBBENCH_RESULT_STATUS` | 14 |
| `RDCU_USBBENCH_RESULT_BYTES` | 16 |
| `rdcu_usbbench_result` | structure |
| `rdcu_serport` | structure |
| `rdcu_serxfer` | structure |

<!-- /names -->
