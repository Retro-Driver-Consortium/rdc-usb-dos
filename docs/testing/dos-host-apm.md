# Suspend under APM and the image's header: read in QEMU

Design record 0002, sections 4.14 and 4.15 (roadmap tasks 1.13 and 1.12; questions 33, 34 and 46): the version of rdc-usb-core's host contract in `RDCUCORE.BIN`'s header, checked at loading, with the core window kept one page table; INT 15h function 53h hooked, the controllers stopped before an APM suspend or standby and started afresh after it, and a resume event with no stop of the driver's served the same way. **Every reading here is an emulator reading, in QEMU, each configuration read once.**

QEMU's SeaBIOS has an APM BIOS: it answers the installation check (version 1.2, `PM`, flags `0003h`) and the real-mode connect, and returns at once from a suspend or standby (`5307h`) with carry clear, AH left at `53h`, without suspending anything; its Get PM Event (`530Bh`) reports no event. So nothing here is suspended, no controller loses its power and the time stamp counter does not jump: what is read is the driver's stop, the BIOS's call and the driver's start around it, and, through `APMFAKE.SYS` (`tests/dos-host/apmfake.asm`) loaded before the driver as a BIOS beneath it, a resume event and a suspend's loss made by software: each UHCI reset by its command register and every USB controller's PCI command register written zero inside the BIOS's call.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-apm` at `2df2a37` (on `dev` at `07b86d1`), by `scripts\build.ps1 -Target src`, no warning: `RDCUDOS.SYS` 26,832 bytes, `63385a30393e85d594ac77773fe12d7d65a38007b97ccd83dffd0f5fe40bcfa5`; `RDCUCORE.BIN` 129,128 bytes, `31e3b55d550b7084c2ddcc65c8c520928f62f73f55dfc4bc0dbbe7c3335fc3d2`; the test build's `RDCUCORE.BIN` 129,180 bytes, `ff06eb9a95cc0e893f67984eec3fbe484edc826176e0ad1a582b34685f4f5354` (read on OHCI) |
| The image of another version | The build's objects linked again from its own link file with `rdcuent.asm` assembled with `-DRDCU_CONTRACT=0x00000002` in place of the build's `0x00000001`: `RDCUCORE.BIN` 129,128 bytes, `dbb2c9cc9e81f65ebb9cb8116b18cd66f0473f61dc564cfbda469e98e8f082f4`, `00000002` at `+44`; never one `scripts\build.ps1` makes |
| rdc-usb-core, rdc-usb-class-drivers | Commits `89881157a776eccbed19fb650da6a9d0164028a3` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from checkouts at those commits; the core contract's version 0.1 from the core's `src/include/rdcuhost.h` |
| The checks | `pitmodel` 14,300 checks, 0 failures; `irqmodel` 167 checks, 0 failures; the build's check of `+44` in both images; `python scripts/arrival/dosranges.py check` 0 failures; `python scripts/arrival/arrival.py check`: 73 files, 0 differences, the exact comparison 0 differences |
| The test script | `tests/dos-host/apmrun.py` with `APMCALL.COM` and `APMFAKE.SYS` (`apmcall.asm`, `apmfake.asm`), on a qcow2 overlay over the base image, deleted with the stick when each run ended |

QEMU 11.1.0 with its SeaBIOS, TCG, `-machine pc,usb=off -m 32`, `-cpu pentium` (the time stamp counter as the clock) or `-cpu 486` (the PIT clock), on a Windows build host running seven guests at once; `smm=off` on the xHCI machine (the test plan's rule for an xHCI with a keyboard from boot). MS-DOS 6.22 with HIMEM alone (`raw`) or with EMM386 `NOEMS` (`vcpi`), FreeDOS 1.4 with HIMEMX alone or with JEMM386 `NOEMS`, `DEVICE=`.

In every run a `usb-kbd` is on the controller from boot and a 64 MB FAT16 stick (`STICK.TXT` on it) is plugged in at the prompt, `D:`. Every command of the run is typed through QMP, which QEMU sends to the USB keyboard once the guest has set it up; each command's key events were counted in the image's log (at least 20 for every command of every run: none came by the PS/2 keyboard). Before the first call and after each suspend, standby, loss or resume event: `DIR D:\` (`STICK.TXT` listed), a 64 KB file copied from C: to the stick and back to C:, both compared on the host after QEMU had closed the images.

## The runs

| Run | System, memory, processor | Controller | Calls read | Checks |
|---|---|---|---|---|
| 2 | MS-DOS 6.22, raw, pentium, `APMFAKE.SYS` | `usb-ehci` | I, C, S, B, O, L, Z, R, then 8 suspends more (S), each with `DIR D:\` | 113 of 113 |
| 3 | FreeDOS 1.4, raw, pentium, `APMFAKE.SYS` | `piix3-usb-uhci` | I, C, S, B, O, L, Z, R, `FDAPM SUSPEND` | 84 of 84 |
| 4 | MS-DOS 6.22, raw, pentium | `qemu-xhci` | I, C, S, B, O, then 8 suspends more | 84 of 84 |
| 5 | FreeDOS 1.4, JEMM386, pentium, `APMFAKE.SYS` | ICH9's EHCI with three UHCI companions | I, C, S, B, O, L, Z, R, `FDAPM SUSPEND` | 84 of 84 |
| 6 | MS-DOS 6.22, raw, pentium, `POWER.EXE` loaded before the driver; the test build | `pci-ohci` | I, C, S, B, O, `POWER`, S | 57 of 57 |
| 8 | MS-DOS 6.22, EMM386, 486 (the PIT clock), `APMFAKE.SYS` | `piix3-usb-uhci` | I, C, S, B, O, L, Z, R | 73 of 73 |
| 7 | MS-DOS 6.22, raw, pentium, the image of another version | `usb-ehci` | the load only | 4 of 4 |

The calls (`APMCALL x`): I the installation check, C the real-mode connect, S a suspend (`5307h`, BX `0001h`, CX `0002h`), B a standby (CX `0001h`), O a suspend of one device (BX `0100h`), L a suspend with the loss asked of `APMFAKE.SYS`, Z a suspend followed at once by Get PM Event with a resume event asked of `APMFAKE.SYS` (as an APM driver polls after its suspend), R Get PM Event with a resume event, 7 s after Z (more than 91 ticks of running time).

## What was read

**The calls' answers**, the same in every run: I `CF=0 AX=0102 BX=504D CX=0003`; C `CF=0`; S, B, O and L `CF=0` with AX, BX and CX as given (SeaBIOS leaves them); Z and R `CF=0 AX=000B BX=0003 CX=0000`, the fake's event.

**A suspend and a standby** (S, B, and the 8 more of runs 2 and 4): every one gave the shell's line `5307h, state 02` (or `01`), the image's stop (`the controllers stopped in` 2 to 17 ms, `UsbShutdown 0`), the shell's `the controllers stopped` after 2 to 58 calls of the timer entry within 0 or 1 BIOS tick, `back from the BIOS, CF=0 AH=53`, the start asked, and the image's start: in 2 to 5 ms on EHCI and OHCI, 5 to 8 ms on UHCI at the 486, 24 to 40 ms on UHCI under FreeDOS, 46 to 53 ms for ICH9's four controllers (once 200 ms, at `FDAPM SUSPEND`), 222 to 228 ms on xHCI (the interim core's own start). Then the keyboard and the stick were found again (`gone` then `on ... port`) and the commands after it typed on the USB keyboard, the stick listed, written and read, every file equal on the host. No stop reached its bound: no line of a fence, of a controller left off, of memory not released or of a start that failed.

**One device** (O): passed on; no line of the image's APM part after it.

**The heap and the DMA pages at each start** were the same at every start of a run: 88,496 bytes and 8 pages over 13 starts on EHCI (run 2); 84,960 bytes and 20 pages over 10 starts on xHCI (run 4); 86,656 bytes and 15 pages on UHCI; 102,608 bytes and 11 pages on ICH9; 83,328 bytes and 5 pages on OHCI. Each stop handed back the controller's pages (`handed back 208 in 13 call(s)` in run 2's figures) and each start took them again: a cycle costs the pool nothing.

**The loss** (L, runs 2, 3, 5 and 8): after the BIOS's call, the image wrote back each controller's command register, `PCI register 04 read 00000000, written back 00000107, now 00000107` (on ICH9 for the EHCI and the three UHCIs), started them, and the keyboard and the stick came back as after a plain suspend; on UHCI the controller had also been reset by its command register inside the BIOS's call.

**The resume events** (runs 2, 3, 5 and 8): Z gave one stop and one start, and the shell's `resume event 0003, after this driver's stop: nothing more`; R, with no stop of the driver's in the 91 ticks before it, gave `resume event 0003, no stop of this driver before it: the controllers stopped and started afresh`, a stop and a start, and the devices again.

**FreeDOS 1.4's `FDAPM SUSPEND`** (runs 3 and 5): FDAPM printed its steps (`Putting system into SUSPEND mode...`, its disks spun down, `Back on...`), its `5307h` reached the driver, and the stop and the start were made as for S; the stick and the keyboard after it as before.

**MS-DOS 6.22's `POWER.EXE`** (run 6), loaded before the driver: the boot and every step as without it; `POWER` reported `Setting = ADV: REG`, the processor idle 61 percent of the time, `AC Line Status : ONLINE`; a suspend with it loaded as without it. SeaBIOS posts no event, so POWER.EXE made no `5307h` of its own.

**The image of another version** (run 7): at loading, the banner and then `RDCUDOS: RDCUCORE.BIN is built for core contract 0.2; this RDCUDOS.SYS needs 0.1` on the screen, the same line in the log; the boot went on to the prompt; MEM /C's report, read back from the disk, lists no RDCUDOS and 64 KB of extended memory used (HIMEM's own), so no XMS block was taken. The image as built loaded in every other run.

## The build after `dev` was merged in

Branch `wt/dos-apm` at `33d5717` (`dev` at `6c250a6` merged in, with the keyboard's SysRq and repeat changes): `RDCUDOS.SYS` 26,864 bytes, `43182718b398815faa2dc21b85dc2fa120aa55a8796f01760308297f64accb77`; `RDCUCORE.BIN` 129,716 bytes, `662e1e09b3bb21cafca86a3c4ee1afce2a2d09ae4f0980efdad9b1ae63c21f15`; `keymodel` 146 checks, 0 failures, the other checks as above. Read again with `APMFAKE.SYS`: MS-DOS 6.22, raw, `usb-ehci`, the calls I to R, 73 of 73 checks; FreeDOS 1.4, raw, `qemu-xhci` (`smm=off`), the calls I to R and `FDAPM SUSPEND`, 84 of 84 checks, the loss read on xHCI as well (`PCI register 04 read 00000000, written back 00000107`), and both resume events as above.

## What was not read

A machine with APM (task 1.12's own test): a real suspend and resume, a controller without power after it, a time stamp counter reset by it (the clock's new base is set at every start here, but it did not jump), and a BIOS's own events. A suspend's bound passing (the 3,000 ms fence) and a controller left off after a stop not proven, which QEMU does not make. A suspend while a device request or a copy to the stick runs. The APM calls under Windows 3.x in 386 enhanced mode (`win_on`). OHCI with the loss. The 4 MB window's refusal (no image that large was made). No hand-back to the BIOS is built, so none was read.
