# The DOS host with rdc-usb-core's interim xHCI core, read in QEMU

What RDCUDOS.SYS and RDCUCORE.BIN of design record 0002, section 4.6, do on MS-DOS 6.22 and FreeDOS 1.4: rdc-usb-core's interim xHCI core (WINUSB 1.4's `hcxhci.c`, its record 0011; interim by the maintainers' decision there, "xHCI98 move, plus USBNT as a stopgap", roadmap D46) beside its UHCI, OHCI and EHCI cores, on that core's interim seam, polling only, takes QEMU's `qemu-xhci` and `nec-usb-xhci` from SeaBIOS, enumerates a keyboard, a hub with a mouse behind it, a stick at SuperSpeed and one at high speed, follows devices unplugged and plugged again, keeps DOS working, and writes its log through a ring drained outside the worker's stretches. **Every reading here is an emulator reading, in QEMU**; none was taken on a real machine. Each configuration was read **once** (a single reading, each including a warm restart where the run reached it, so each figure comes from at most two boots of one run), at the build below; the readings at earlier builds are named as such. Nothing was patched.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `dev` at `2f0b0c1` (record 0002, section 4.6, committed before the code at `55624ee`, with its additions at `a9ecd52`, `de06a54` and `a2389b3`): `RDCUDOS.SYS` 16,032 bytes, SHA-256 `b266d6ba6e0d368e8e2335bc68684f1e6a736574783b1c3012f41d761be11353` (unchanged since the third milestone); `RDCUCORE.BIN` 65,796 bytes, `56ad47898fda1874275894f1704a85ae3c49e60dd8ad65b6f122323da4c3cbdd`; 157,952 bytes with BSS and stacks once loaded (the map: 57,038 bytes of code, 8,705 of constants and data, 67,564 of BSS with the 16 KB work stack and the 16 KB log ring, the 24 KB core stack). The third milestone's were 51,964 and 127,680 bytes |
| The build before the log was buffered | `631f13f` (the xHCI core and the halt of section 4.6, the halt's wait a fixed 150 ms): `RDCUCORE.BIN` 64,836 bytes, `1139f97f4164b7a2352cf33451cdb93ff224caf883eb9a1b04f05879f4c8db5a`, 140,560 bytes loaded |
| rdc-usb-core | Commit `41a6d821235df4583199f1d337f2e4555bd2ff1c` (`src/dos/core.commit`): its `src/include`, the seven files of `src/common`, `src/uhci/hcuhci.c`, `src/ohci/hcohci.c`, `src/ehci/hcehci.c` (with record 0010's waits that sleep after their first millisecond) and `src/xhci-interim/hcxhci.c`, compiled unmodified from the sibling checkout, no change in its working tree under those folders |
| Build | `scripts\build.ps1 -Target src` with Open Watcom 2 (D32) and NASM 3.02, WINUSB's options for its core image (`-q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei`): no warning; `hcxhci.c` compiled under `-wx -we` unchanged and needed no service the seam does not have; no library linked, no name left unresolved. The PIT clock's model test: 14,300 checks, 0 failures. `scripts\build.ps1` with no target still builds the candidate's 13 targets |
| The range check | `python scripts/arrival/dosranges.py check`: 0 failures; `--self-test` 0 failures. `python scripts/arrival/arrival.py check`: 0 differences in the candidate's 73 files |
| The test script | `tests/dos-host/hostrun.py --part 4` at `810cafa`, with `--hc xhci`, `nec` and `xhci+uhci` |

## The emulator and the guests

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), with the SeaBIOS it carries (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG; four runs at a time, beside other QEMUs of other work on the same host. A run of `--hc xhci`:

```
qemu-system-i386 -machine pc,usb=off -cpu pentium -m 32 -vga std -display none -net none
  -serial none -parallel none -drive file=DISK,format=raw,if=none,id=hd0
  -device ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0 -boot c
  -debugcon file:E9LOG -qmp tcp:127.0.0.1:PORT,server=on,wait=off
  -device secondary-vga,id=vga1 -device qemu-xhci,id=xh,p2=6,p3=4
  -drive if=none,id=stick,format=raw,file=STICK -drive if=none,id=stick2,format=raw,file=STICK2
  -device usb-kbd,id=kbd,bus=xh.0,port=2,display=vga1
  -device usb-hub,id=hub1,bus=xh.0,port=3 -device usb-mouse,id=mouse,bus=xh.0,port=3.1
  -device usb-storage,id=stickdev,drive=stick,bus=xh.0,port=1,bootindex=9
  -device usb-storage,id=stick2dev,drive=stick2,bus=xh.0,port=5
```

`--hc nec` the same with `nec-usb-xhci`; `--hc xhci+uhci` adds `-device piix3-usb-uhci,id=hc0` with the keyboard on its port 1 instead. QEMU numbers the USB 3.0 ports 1 to 4 and the USB 2.0 ports 5 to 10, so the keyboard is on root port 6 (high speed), the hub on 7, the mouse at 7.1 (full speed), the SuperSpeed stick on 1 and the high-speed stick on 9. Both sticks are blank 32 MB images: no class driver is in the image, so they are enumerated only. The guests are the installed disks of the baseline reading of WINUSB 1.2 (`docs/testing/winusb-1.2-baseline.md`), read only, each copied before use: MS-DOS 6.22 (SHA-256 `1fb2d50e11c7915ff1f8423a4a6888b894bc0007d92e7b87c56560f4b8231e87`) and FreeDOS 1.4 (`4aabb08c0fa67b80e8735541464d987c9ff55fea4babe1d20d4c1a278786c2ec`), with the start files of the first milestone's record ("raw", "VCPI", "high").

What each run did is the third milestone's (`docs/testing/dos-host-third-milestone.md`, "What each run did"): boot, each device looked for at its place and speed, `DIR`, `COPY`, `FC /B`, `MEM` at the prompt, the worker's figures after 128 passes, the mouse behind the hub and the keyboard at its root port unplugged and plugged again by QMP, `DIR`, Ctrl+Alt+Del, every controller and device found again, `DIR`, `MEM`, QEMU stopped by QMP `quit` and waited for by its PID. Every QEMU this work started ended with exit status 0.

## First: SeaBIOS's xHCI driver and the core

The first build of the core into the image (`0d52ccc`) read once on MS-DOS 6.22 raw with `--hc xhci`: the controller found and started (`xhci: 10 ports, 64 slots, ctx 32, scratch 0, version 100`), and then every command timed out (`xhci: command 9 timed out`, `enable slot failed`), each port's device given up, no device enumerated. Read again with QEMU's `usb_xhci_*` trace: SeaBIOS left the controller running (`USBCMD` `00000001h` as found) and polled its USB keyboard from its IRQ0 handler, writing `ERDP` and the keyboard's doorbell; an event the controller wrote to SeaBIOS's ring just before the core halted it was found by SeaBIOS after the core's reset and set-up, and SeaBIOS wrote `ERDP` with an address in its own ring; from then on QEMU queued no event. QEMU's xHCI offers no USB Legacy Support capability (the walk found none: `legacy support 00000000`), so the core's hand-off had nothing to ask. Record 0002, section 4.6, gained the host's halt before `UsbInit` (`631f13f`, a fixed 150 ms after it): with it the same run passed every check. On `-cpu 486` that fixed wait was read once to leave the race open (the same timeouts), so the wait became three IRQ0s counted by the shell, at most 1,000 ms (`2f0b0c1`); with it the 486 runs passed. A trace of one 486 run at `c7c3c16` (the fixed wait), which passed, showed SeaBIOS's write of `ERDP` and its doorbell while the controller was halted, before the core's reset. In the readings below the halt took 110 to 170 ms, three IRQ0s each time, at every boot.

## The readings

At `2f0b0c1`, once each.

| Configuration | MS-DOS 6.22 raw | MS-DOS 6.22 VCPI | MS-DOS 6.22 high | FreeDOS 1.4 raw | FreeDOS 1.4 VCPI | FreeDOS 1.4 high |
|---|---|---|---|---|---|---|
| `qemu-xhci` | 39 of 39 | 31 of 33: the warm restart stopped after HIMEM's line (below) | 31 of 33: the same | 39 of 39 | 39 of 39 | 39 of 39 |
| `nec-usb-xhci` | 39 of 39 | 0 of 1: the first boot stopped after HIMEM's line (below) | 39 of 39 | 39 of 39 | 39 of 39 | 39 of 39 |
| `qemu-xhci` beside `piix3-usb-uhci` | 41 of 41 | | | 41 of 41 | | |
| `qemu-xhci`, `-cpu 486`, the PIT clock | 40 of 40 | | | | | 40 of 40 (`nec-usb-xhci`) |
| `qemu-xhci`, SeaBIOS's USB keyboard after the take-over (`--no-bind`) | 19 of 19 | | | 19 of 19 | | |
| UHCI, OHCI, EHCI alone, ICH9's EHCI and companions (the third milestone's configurations, the new EHCI waits and OHCI order) | 31, 31, 28 and 35 of each | | | | | |

The checks of a full run: the banner, the self-test and the XMS driver's view of the block; the xHCI found and started and its line on the screen; its registers logged as found and after the start; each device enumerated at its place, at its speed (the keyboard high, the mouse full behind the hub, the stick super, the second stick high); no wait off the work stack or with the lock held, the work stack's bottom intact, no shortage of DMA pages or heap; `DIR`, `COPY`, `FC /B` no differences, `MEM`; the worker's passes at the prompt; the mouse behind the hub and the keyboard at its root port unplugged, seen gone, plugged again, enumerated again; `DIR` after; the warm restart with the banner, every controller and device found again, `DIR`, `MEM`. With the UHCI beside it, the UHCI's found and started and on the screen as well. On the 486, the PIT clock set up.

What the image read from each device: `usb-kbd` `0627:0001`, interface `03/01/01`, high speed on root port 6; `usb-hub` `0409:55aa`, full speed on 7; `usb-mouse` `0627:0001`, `03/01/02`, full speed at 7.1; `usb-storage` `46f4:0001`, `08/06/50`, SuperSpeed on root port 1 and high speed on 9. `qemu-xhci` is `1b36:000d`, `nec-usb-xhci` `1033:0194`; each HCI version 1.00, 10 ports, 64 slots, 32-byte contexts, no scratchpad buffer (`HCSPARAMS2` `0000000Fh`).

**MS-DOS 6.22 under EMM386 stopping after HIMEM's line.** In three of the runs above (and in three at the build `c7c3c16` before the halt's wait changed, which are not the table's readings), a boot of MS-DOS 6.22 with EMM386 stopped after `HIMEM is testing extended memory...done.` and went no further in 240 s: twice at a warm restart after a full first boot, once at a first boot; at the first boots nothing reached port `E9h`, so `RDCUDOS.SYS` had not begun its INIT (its banner is its first line). Twelve first boots of the same configurations with `CONFIG.SYS` lacking the driver's line (`--no-driver`; `qemu-xhci` and `nec-usb-xhci`, VCPI and loaded high, three each) all reached the prompt. In the third milestone, with UHCI, OHCI and EHCI, all eight MS-DOS 6.22 runs under EMM386 passed. FreeDOS 1.4 under JEMM386: no such stop in the twenty boots at the two builds. What stops, and whether the driver's presence in `CONFIG.SYS` or its previous boot has a part, is not told apart; not read again.

**SeaBIOS's USB keyboard after the take-over** (`--no-bind`): the controller found, every device enumerated as above; `VER` typed by QMP to the USB keyboard changed nothing on the screen, in both runs. (FreeDOS's "version" on the screen is the kernel's banner from before.) Each run then ended, since no restart could be typed.

## The take-over from SeaBIOS

Every run, both boots, the same values: `USBCMD` `00000001h` (running) and `USBSTS` `00000008h` as found, `CONFIG` 64 slots; no USB Legacy Support capability; halted by the host (`USBSTS` `00000009h`); after the core's start `USBCMD` `00000001h`, `USBSTS` 0. No 64-bit base register was left set (the core's line for it did not appear). The core's BIOS handoff and its 1,000 ms wait were not read.

## The figures

Each from the image's and the shell's lines on port `E9h`; under TCG the counter follows the host's clock, and with four runs at a time beside other work these are not a figure of any machine.

| Figure | `qemu-xhci` and `nec-usb-xhci` | `qemu-xhci` and UHCI | EHCI alone | ICH9 |
|---|---|---|---|---|
| Heap in use, allocations; DMA pages of 96 | 18,416 bytes, 33; 19 | 23,344, 36; 23 | 9,744, 9; 6 | 28,816, 31; 19 |
| The worker's longest stretch, boot wait and by 128 passes | 2,716 to 3,654 us, once 11,172 us | 3,106 to 3,452 us | 5,179 to 5,414 us | 5,358 to 7,068 us |
| The longest deferred run | 514 to 2,821 us | 647 to 9,484 us | 418 to 9,565 us | 445 to 10,492 us |
| The image's longest timer call | 2,851 to 4,073 us, once 9,813 us and once 12,937 us | 3,254 to 9,495 us | 5,511 to 9,575 us | 5,671 to 10,504 us |
| The shell's longest timer call, per boot | 3,885 to 14,852 us | 4,374 to 20,701 us | 7,010 to 9,739 us | 6,825 to 10,681 us |
| The shell's timer calls of 5 ms or longer, per boot | 0 to 14 | 0 to 5 | 1 to 2 | 1 to 3 |

Across them: the XMS block 688 KB (16 KB of tables, the image with BSS and stacks, the 512 KB pool), locked at physical `01000000h`; resident 4,728 bytes (unchanged), at segment `029Bh` (MS-DOS raw), `039Eh` (MS-DOS VCPI), `CE4Ch` (MS-DOS high), `0327h` (FreeDOS raw and VCPI), `CD0Ah` and `CA0Ah` (FreeDOS high); the work stack's high-water mark 664 to 692 of 16,384 bytes; the core stack's 448 of 24,576 bytes; no wait off the work stack or with the lock held; the boot wait ended 1,500 to 1,599 ms after `UsbInit`; a parked sleep ended at most 8 ms after its time; `OsDmaFree` called 0 times (no controller is released on this host); the PIT clock on the 486 runs: 32 edges counted by the phase against the shell's 33 IRQ0s at the figures, none lost.

**The log, buffered.** The ring held at most 785 to 792 bytes by the end of the boot wait (1,316 on ICH9) and 1,170 to 1,417 bytes in all; no line was cut in any run; the largest drain in one call 318 to 413 characters (256 and the rest of the line under way). With a ring of 512 bytes and a drain of 16 characters, built once for this and not committed, on MS-DOS 6.22 raw with `qemu-xhci`: 13 lines `dos: log: N line(s) cut, the buffer was full`, each cut line ending where it was cut with its newline, no shell line inside an image line, and every check of the run passing.

**Before and after the log was buffered,** the same configurations, once each (`631f13f` against `2f0b0c1`):

| Configuration | The worker's longest stretch | The image's longest timer call | The shell's timer calls of 5 ms or longer, per boot |
|---|---|---|---|
| MS-DOS 6.22 raw, `qemu-xhci` | 6,732 to 8,869 us, then 3,163 to 3,411 us | 7,002 to 9,317 us, then 3,538 to 3,837 us | 4 to 7, then 2 to 14 (the shell's longest at the prompt 13,862 us) |
| MS-DOS 6.22 raw, `nec-usb-xhci` | 6,502 to 16,462 us, then 2,930 to 3,017 us | 7,081 to 16,487 us, then 3,275 to 3,369 us | 3 to 6, then 0 |
| MS-DOS 6.22 raw, ICH9 | 13,697 to 14,378 us, then 5,358 to 7,068 us | 14,262 to 15,707 us, then 5,671 to 10,504 us | 3 to 6, then 1 to 3 |
| MS-DOS 6.22 raw, `qemu-xhci`, `-cpu 486` | 7,048 to 7,720 us, then 3,158 to 3,654 us | 7,606 to 17,777 us, then 3,503 to 4,073 us | (not timed by the shell without a counter) |

So with the log out of the calls, the worker's longest stretch on the xHCI machines fell from 7 to 16 ms to about 3 ms, about the call's 2 ms budget and the step that follows it; the image's longest timer calls likewise, with single longer ones left (12,937 us once, and deferred runs up to 9.5 to 10.5 ms with a UHCI or an EHCI beside), which are the cores' own steps or the host's pauses under TCG, not told apart. The third milestone's EHCI alone, with the EHCI core's inline waits, gave 6,264 to 21,090 us; with record 0010's waits that sleep after their first millisecond and the log buffered, 5,179 us. On ICH9 at `631f13f` the boot wait ended 2,196 to 2,251 ms after `UsbInit`, the log written inside the calls; at `2f0b0c1`, 1,524 to 1,525 ms.

## What was not read

- Real machines and 86Box; an xHCI with scratchpad buffers, with a USB Legacy Support capability, with a BIOS in SMM; a BAR above 4 GB; an Intel chipset's port routing; SuperSpeedPlus.
- Any transfer but enumeration's and the hubs' status: no class driver is in this image; the bulk endpoints, UAS and streams are not opened.
- The core's gaps G1 to G11 (record 0002, section 4.6), none exercised; `OsDmaFree` (never called here).
- The xHCI core's BIOS handoff and its forced take-over; the hand-back at a restart.
- What stops MS-DOS 6.22 under EMM386 after HIMEM's line with an xHCI (above).
- A transaction translator; a low-speed device; hot plug of the sticks.

## Where the run files are

Each run's screens, screendumps, port `E9h` log, QEMU command line and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/hostrun.py`.
