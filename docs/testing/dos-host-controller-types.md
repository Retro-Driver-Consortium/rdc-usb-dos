# The switches that leave a controller type to the BIOS, read in QEMU

Readings for roadmap task 1.5, its "a switch to leave each controller type alone": WINUSB's `/NOUHCI`, `/NOOHCI`, `/NOEHCI` and `/NOXHCI`, as design record 0002, section 4.27 builds them (roadmap questions 240 and 241, decided under the maintainers' standing instruction). **Every reading here is an emulator reading, in QEMU, each configuration read once (single);** none was taken on a machine. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-hctype` at `ccda287` (section 4.27's code and the model test), by `scripts\build.ps1 -Target all`, no warning: `RDCUDOS.SYS` 30,400 bytes, SHA-256 `cbb5ee21d33d0dc90be7adf35cec9d655b13de46c9dd4626c807a37f39068260` (30,352 on `dev` at `3e42866`; the 48 bytes more are the four rows of the switches' table, in the part DOS discards after INIT; resident 15,859 bytes as logged); `RDCUCORE.BIN` 170,584 bytes, `08bee2aee5f1e68fb945bcb0b4bfd1f48171ba206e9619db1ed1523259c1a45c` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `1fbca9085b74d03bff78d8cff3590734262b19fe` and `a5592e746c0df2c2f4a9fc32241936e695b29d18` (the pins of `src/dos/core.commit` and `class.commit`), detached checkouts at those commits, compiled unmodified |
| The checks | `irqmodel` 252 checks (167 before; the switches' bits and the scan under each of the 16 values of the setting), `pitmodel` 900,819, `rtcmodel` 1,480,645, `keymodel` 146, `apimodel` 74, `blkmodel` 52, `ejmodel` 15, the arithmetic helpers' `ar32` 102,236 and `ar16` 9,136, the installer's `insttest` 212, each 0 failures; `check-api.py` 66 names, 0 differences; the import checks 0 failures; `scripts/arrival/dosranges.py check` 0 failures (425 ranges, 400 edits; the two ranges that arrive, `winstor.asm` 77-80 and 4934-4941, and `rdcudos.asm` 0 differences) |
| The test script | `tests/dos-host/readrun.py --scenario hctype`, new; each run on a qcow2 overlay over its base image, deleted when the reading was written down |
| After `dev` was merged in | Branch `wt/dos-hctype` at `a74b510` (the pool's section 4.26 and the text check beside this section's code; the pool's model test linked with `rdcuirq.c`; the scenario's screen check counted on the screen), by `scripts\build.ps1 -Target all`, no warning: the text check 372 files, 0 failures; `RDCUDOS.SYS` 30,560 bytes, SHA-256 `8f4c94ffded454121084eb5433a6d345cc1c167fb9cea899f5b8efa0dc1e4562`; `RDCUCORE.BIN` 170,568 bytes, `60663e44c135f6ed6520086f502036a9d31b6ae713c9eecc462b322b90db7b8a`; `irqmodel` 252, `poolmodel` 1,415,194 (514 sizes), `pitmodel` 900,819, `rtcmodel` 1,480,645, `keymodel` 146, `apimodel` 74, `blkmodel` 52, `ejmodel` 15, `ar32` 102,236, `ar16` 9,136, `insttest` 212, each 0 failures; `check-api.py` 0 differences; the import checks 0 failures; `dosranges.py check` 0 failures (425 ranges, 404 edits); `arrival.py check` 73 files, 0 differences |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS, TCG, `-machine pc,usb=off -cpu pentium -m 32`, system management mode on (`--smm on`: no xHCI carries a keyboard or a mouse from boot), five runs at a time. The baseline's installed disks of MS-DOS 6.22 and FreeDOS 1.4, only read through the overlays; the XMS driver alone; the release build (`out\dos`).

## The machine

| Controller | QEMU device | At | Device |
|---|---|---|---|
| UHCI | `piix3-usb-uhci` | `00:04.0` | `usb-kbd` on port 1, from boot, given a display of its own so that keys reach it alone |
| OHCI | `pci-ohci` | `00:05.0` | `usb-mouse` on port 1, from boot |
| EHCI | `usb-ehci` | `00:06.0` | `usb-storage`, a 32 MB FAT16 stick with `ATBOOT.TXT`, from boot, `bootindex=9`: the BIOS's disk `81h`, DOS's `D:` |
| xHCI | `qemu-xhci` | `00:07.0` | `usb-storage`, a 32 MB FAT16 stick with `LATER.TXT`, plugged into port 1 at the prompt |

For each type the script checks: the setting `RdcUsbDisableControllers` as logged, the four bits of the switches given; for a type left, the log's line `left alone: /NO...` once, the screen's line `RDCUDOS: ... left to the BIOS (/NO...)` once on the screen as captured at the first prompt (none with `/Q`; the log keeps its copy of the screen's lines with `/Q` too, so the log is not what is counted), no line of the core's discovery (`found ... at`), no line of the controller started, no line of its registers read by the host (`as found`, `after the start`) and none of the interrupt table for it; for a type not left, nothing said and the controller found and started. Then the devices: a line typed on the UHCI's keyboard (its key events in the image's log where the UHCI is served, none where it is left), the HID core's mouse, the BIOS's disk `81h` taken over or not, `DIR D:`, the xHCI's stick given a letter or not (`DIR` of it where it is), and `MEM` on the PS/2 keyboard.

## The readings

| Switches | MS-DOS 6.22 | FreeDOS 1.4 | `RdcUsbDisableControllers` | Left, said in the log and on the screen | Started |
|---|---|---|---|---|---|
| none (the measure) | 21 of 21 | 21 of 21 | 0 | none | UHCI, OHCI, EHCI, xHCI |
| `/NOUHCI` | 23 of 23 | 23 of 23 | 1 | UHCI `00:04.0` | OHCI, EHCI, xHCI |
| `/NOOHCI` | 23 of 23 | 23 of 23 | 2 | OHCI `00:05.0` | UHCI, EHCI, xHCI |
| `/NOEHCI` | 23 of 23 | 23 of 23 | 4 | EHCI `00:06.0` | UHCI, OHCI, xHCI |
| `/NOXHCI` | 22 of 22 | 22 of 22 | 8 | xHCI `00:07.0` | UHCI, OHCI, EHCI |
| `/NOUHCI /NOOHCI /NOEHCI /NOXHCI` | 28 of 28 | 28 of 28 | 15 | all four | none: `RDCUDOS: no USB controller started`, `RDCUDOS: not installed` |
| `/NOUHCI /NOOHCI /NOEHCI /NOXHCI /Q` | 28 of 28 | 28 of 28 | 15 | all four in the log, none on the screen | none |

Every row, on both systems, is of the build after `dev` was merged in (`a74b510`), read with the screen counted: in every run each controller left had its log line once and its screen line once, none on the screen with `/Q`, and a controller not left neither. The first readings, of `ccda287` on both systems with the six runs without `/Q`, had the same results with the screen line found in the log's copy; the check counts the screen since.

The devices, the same on both systems:

| Switches | The UHCI's keyboard | The OHCI's mouse | The EHCI's stick (`81h`) | The xHCI's stick |
|---|---|---|---|---|
| none | the line typed; 44 key events in the image's log | attached by the HID core | taken over (`BIOS disk 81h is slot 0`); `DIR D:` lists `ATBOOT.TXT` | `E:`; `DIR E:` lists `LATER.TXT` |
| `/NOUHCI` | the line typed, through the BIOS; no key event in the image's log, no keyboard attached | attached | taken over; listed | `E:`, listed |
| `/NOOHCI` | 44 key events | not attached | taken over; listed | `E:`, listed |
| `/NOEHCI` | 44 key events | attached | not taken over; `DIR D:` lists `ATBOOT.TXT`, through the BIOS | `E:`, listed |
| `/NOXHCI` | 44 key events | attached | taken over; listed | no letter |
| all four | the line typed, through the BIOS | not attached | not taken over; listed, through the BIOS | no letter |

As logged with `/NOXHCI` (MS-DOS 6.22):

```
usbnt: dos: xHCI 00:07.0 (1b36:000d): left alone: /NOXHCI (left to the BIOS, not taken)
RDCUDOS: xHCI at 00:07.0: left to the BIOS (/NOXHCI)
```

- **Each switch leaves its type and only it.** The core's discovery does not find a controller of the type left, nothing starts it, and the host neither reads its registers nor lists its line; every other controller is started as in the measure.
- **The devices of a type left stay the BIOS's.** SeaBIOS goes on serving the keyboard on a UHCI left (the line typed reaches DOS, no key event passes through the driver) and the stick on an EHCI left (`DIR D:` through the BIOS's INT 13h, no take-over); a stick plugged into an xHCI left after loading gets no letter, the BIOS serving no device plugged in then.
- **With every controller left** the driver says so for each, says that no controller was started, and does not stay in memory; DOS goes on with the BIOS's USB keyboard and disk.
- **Not read here:** an EHCI with its companion controllers split by these switches (QEMU's ICH9 EHCI and UHCI functions), written as a limit in `docs/using/dos-driver-limits.md`; a machine.
