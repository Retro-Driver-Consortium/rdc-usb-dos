# The DOS host with the core's halt of a running xHCI alone, read in QEMU

rdc-usb-core's interim xHCI core, from its commit `fdc97bd` (its design record 0013), halts a controller it finds running and sleeps 220 ms before its reset at every start. This repository's driver had the same halt in its own code, before `UsbInit`, with a wait for three IRQ0s (design record 0002, section 4.6). This record is the reading that decided the removal of the host's code: the image built with the core's wait only, on the xHCI configurations, with a USB keyboard on the xHCI at boot (the case in which SeaBIOS polls its ring from its timer interrupt) and on `-cpu 486` with the PIT clock (where a fixed 150 ms failed once, `docs/testing/dos-host-xhci-interim.md`). **Every reading here is an emulator reading, in QEMU**; none was taken on a machine. No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| With the host's halt still in place | `dev` at `ff6602c`: `src/dos/core.commit` on rdc-usb-core's `fdc97bdcba3fe4500d354361dd5d56aad4db9045`, `src/dos/class.commit` on rdc-usb-class-drivers' `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`; `RDCUDOS.SYS` 21,776 bytes, SHA-256 `7186c810f8ea85519f3a087ac6072bdcc84146c427d1ec4f05ffaae0a2dbb8a5`; `RDCUCORE.BIN` 119,788 bytes, `c40e9c619ab9fd941193d6b36b3f923c5cd6359b50a065b7e0886bd424e25f47` |
| With the core's wait only | The source of the commit that brings this record (`src/dos/rdcuusb.c` without `xhci_halt`, its constants and counter, its call, and the worker's wait for three IRQ0s), built before it was committed, the same pins: `RDCUDOS.SYS` the same; `RDCUCORE.BIN` 119,344 bytes, `f7deabb4f8497bb719299b6d9df9269c15bc56edb349c3a7e59c774972838c4b`; the test build's image 119,396 bytes, `42b07e4e41919b7015f873952d520949a013c616020c4f4949d0caf77af30c5c` (not used here) |
| Build and checks | `scripts\build.ps1 -Target src` with Open Watcom 2 and NASM 3.02: no warning; the PIT clock's model test 14,300 checks, 0 failures. `scripts/arrival/dosranges.py check` 0 failures; `scripts/arrival/arrival.py check` 0 differences |
| The test script | `tests/dos-host/hostrun.py` at `ff6602c`, parts 4, 5 and 6, `--hc xhci` and `nec` |

## The emulator and the guests

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), with the SeaBIOS it carries, on a Windows build host, TCG, `-machine pc,usb=off -m 32`, `-cpu pentium` or `-cpu 486`; three runs at a time, beside other QEMUs of other work on a loaded host. The guests are the baseline's installed disks of MS-DOS 6.22 and FreeDOS 1.4 (`docs/testing/winusb-1.2-baseline.md`), each copied before use, with the start files of the first milestone's record: "raw" (HIMEM.SYS or HIMEMX alone), "VCPI" (EMM386 or JEMM386, `DEVICE=`), "high" (the same with `DEVICEHIGH=`).

- **Part 4** (the third milestone's reading, as `docs/testing/dos-host-xhci-interim.md` gives its command line): on the xHCI a `usb-kbd` on a root port, a `usb-hub` with a `usb-mouse` behind it, a `usb-storage` stick at SuperSpeed and one at high speed, all present at boot; each device looked for at its place and speed, DOS's commands at the prompt, the mouse and the keyboard unplugged and plugged again, Ctrl+Alt+Del, everything found again. 39 checks, 40 on `-cpu 486` (the PIT clock's line).
- **Part 6** (the keyboard's reading, `docs/testing/dos-host-usb-keyboard.md`): a `usb-kbd` alone on the xHCI at boot, every command typed on it, Ctrl+Alt+Del from it. 36 checks.
- **Part 5** (the fourth milestone's main scenario): a stick at boot that SeaBIOS numbers and one plugged in after loading, no keyboard on the xHCI. 52 checks.

Each run is two boots, the second after Ctrl+Alt+Del, and the core starts the controller in each.

## With the host's halt still in place

Read first, so that the pin's move was read by itself: part 4, each once, MS-DOS 6.22 raw on `qemu-xhci` and FreeDOS 1.4 raw on `nec-usb-xhci`, 39 of 39 checks each. In each of the four boots the host's lines ("running as found, halted (status 00000009) before the core's start"; "3 IRQ0s to the BIOS" in 120 to 140 ms) were followed by the core's, "xhci: halted, 220 ms for the firmware before the reset": the core found the controller halted and added its wait. No command timed out.

## With the core's wait only

| Reading | System | Start files | Processor | Runs on `qemu-xhci`, on `nec-usb-xhci` | Boots | Checks passed in every run |
|---|---|---|---|---|---|---|
| Part 4, a keyboard on the xHCI at boot | MS-DOS 6.22 | raw | `pentium` | 2, 2 | 8 | 39 of 39 |
| Part 4 | FreeDOS 1.4 | raw | `pentium` | 2, 2 | 8 | 39 of 39 |
| Part 4 | FreeDOS 1.4 | VCPI | `pentium` | 2, 2 | 8 | 39 of 39 |
| Part 4 | FreeDOS 1.4 | high | `pentium` | 2, 2 | 8 | 39 of 39 |
| Part 4, the PIT clock | MS-DOS 6.22 | raw | `486` | 2, 2 | 8 | 40 of 40 |
| Part 4, the PIT clock | FreeDOS 1.4 | raw | `486` | 2, 2 | 8 | 40 of 40 |
| Part 4, the PIT clock | FreeDOS 1.4 | VCPI | `486` | 1, 1 | 4 | 40 of 40 |
| Part 6, the keyboard alone at boot | MS-DOS 6.22 | raw | `pentium` | 1, 1 | 4 | 36 of 36 |
| Part 6 | FreeDOS 1.4 | raw | `pentium` | 1, 1 | 4 | 36 of 36 |
| Part 5, no keyboard | MS-DOS 6.22 | VCPI | `pentium` | 1, 1 | 4 | 52 of 52 |
| Part 5, no keyboard | MS-DOS 6.22 | high | `pentium` | 1, 1 | 4 | 52 of 52 |
| Part 5, no keyboard | FreeDOS 1.4 | raw | `pentium` | 1, 1 | 4 | 52 of 52 |

36 runs, 72 boots, every check of every run passed (1,480 checks). A keyboard was on the xHCI at boot in 30 runs (60 boots); 10 runs (20 boots) were on `-cpu 486`, each with the driver's line "no time stamp counter: the PIT clock".

In every one of the 72 boots, on both controllers:

- the registers as found: `USBCMD` `00000001h` (running), `USBSTS` `00000008h`; no USB Legacy Support capability;
- the core's line "xhci: running as found (command 00000001, status 00000008), halted", then "xhci: halted, 220 ms for the firmware before the reset" (71 boots; 226 ms in one, MS-DOS 6.22 loaded high on `qemu-xhci`, part 5), the time by the driver's clock;
- no host line of a halt (the code is gone), no "timed out", no "enable slot failed"; every device of the configuration enumerated at its place and speed.

So the collision of record 0002, section 4.6, did not appear in any boot with the core's wait alone, on the counter's clock or on the PIT clock. The host's halt was removed on these readings.

## What was not read

- **MS-DOS 6.22 under EMM386 with a USB keyboard or mouse on the xHCI at boot.** Left out on purpose: that combination stops inside SeaBIOS's call32-by-SMM path after HIMEM's line in about a quarter of boots with or without this driver (`docs/testing/dos-host-merge-reread.md`, "The stop after HIMEM under EMM386 with an xHCI"), so it says nothing about the wait. MS-DOS 6.22 under EMM386 was read with sticks only (part 5).
- How many IRQ0s reached SeaBIOS inside the 220 ms: the image no longer counts them, and the core cannot (its record 0013, section 2).
- FreeDOS loaded high on `-cpu 486`; MS-DOS 6.22 with EMM386 on `-cpu 486`; `qemu-xhci` beside a UHCI; more than one xHCI.
- A machine; a BIOS other than SeaBIOS; a BIOS with the USB Legacy Support capability (the core's hand-off and its wait after it); a host slower or more loaded than this one was, where a timer tick could be held off longer than the allowance covers.
- The image at the pin before (`3daf9d1`) without the host's halt, as a control: not built; the failure it would show is the one of `docs/testing/dos-host-xhci-interim.md`, "First: SeaBIOS's xHCI driver and the core".

## Where the run files are

Each run's screens, port `E9h` log, QEMU command line and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/hostrun.py`.
