# Six faults of the INT 15h C2h answer, the queue's reserve and the boot disk's guard, fixed, read in QEMU

Design record 0003, section 6.8, and design record 0002, section 4.12, "Where the BIOS does not say": six faults a code review found (a reading of `dev` at `07a10a0`, not a run), each checked against the code, all six holding, each fixed. And design record 0002, section 4.13, as the maintainers answered it: the bus mastering of a controller whose stop is not proven cleared. This record reads each in QEMU with the build before as the measure, and a short regression. **Every reading here is an emulator reading, in QEMU, each configuration read once.**

## What was built

| Item | As read |
|---|---|
| The fixed build | Branch `wt/c2-fix` (on `dev` at `8b5d9fb`, rdc-usb-core's pin `8988115`), by `scripts\build.ps1 -Target src`, no warning; the ranges check 0 failures, the arrival check 0 differences, the two model tests 0 failures. `RDCUDOS.SYS` 25,568 bytes, `51be1b0fa29ad6ec8374641f68e561939aef2e8c08840ef7f6f8f7fb672c6ce2`, resident 11,843 bytes; `RDCUCORE.BIN` 126,720 bytes, `06910fe673b974d8933636bb04e6a888bee3edbf15b3ebcfa344909547789202` |
| The build before, the measure | `dev` at `8b5d9fb`: `RDCUDOS.SYS` 25,312 bytes, `c839d2837417d96f79bfa6761db974b950c459b7dc53e9514b80db838951ffc7`, resident 11,727 bytes; `RDCUCORE.BIN` 126,284 bytes, `ef982f554d6c5b12180aea57fa0a325dd88186398baa43342a71ed3a2ded1dd1` |
| The forced build (section 4.13) | The fixed build with `src/dos/rdcuusb.c` compiled again with `-DRDCU_TEST_DMAKEPT` and the image linked again from the build's own link file with that object in place of the build's: `RDCUCORE.BIN` 126,828 bytes, `04d8b72b48ad1dec4228a8c69912089b5ee0c7bcb20389ad52facdcb2a1b9d82`; `RDCUDOS.SYS` the fixed build's |
| rdc-usb-core, rdc-usb-class-drivers | Commits `89881157a776eccbed19fb650da6a9d0164028a3` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from checkouts at those commits |
| The DOS mouse drivers | CuteMouse 2.1 beta 4 (`CTMOUSE.EXE`, 5,829 bytes, `822cf550c9e19a22785722d2306aa08ede10ff20bfe931d5a81a15f77c5f363e`, the file of the earlier mouse readings); Microsoft's `MOUSE.COM` 8.20, 56,408 bytes, `2dbab5f0334fa0db045d440b195a045e5bf1f261e3989fd7f26fdf8523d2ea43`, expanded on the build host from `MOUSE.CO_` of the Windows 3.1 guest's copy of its Setup disks, the file of `dos-host-bios-pointing-device.md`. Third-party programs, copied into the guest for the reading and not tracked |
| The test scripts | `tests/dos-host/readrun.py --scenario c2fix` (new), one `--check` a run, with `FAILBIOS.SYS` (`tests/dos-host/failbios.asm`, new: below the driver it fails INT 13h `08h` for `80h`, fails INT 15h `C2h` after a wait of a tick or two with interrupts enabled, or gives the BIOS a handler at loading), `C2T.COM` (`tests/dos-host/c2test.asm`, new) and `MLOG.COM` with its new `W` and `P` (`tests/dos-host/mlog.asm`); `hostrun.py` for the regression. Both scripts now run on a qcow2 overlay of the guest's disk, the base image only read |

QEMU 11.1.0, its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 32` unless said; MS-DOS 6.22 unless said; `piix3-usb-uhci` unless said, with QEMU's hub where three ports are needed; a `usb-kbd` bound to a display of its own and a `usb-mouse` from boot unless said.

## Each fault, the build before and the fixed build

| Fault (record 0003, section 6.8, or record 0002, section 4.12) | Reading | The build before | The fixed build |
|---|---|---|---|
| 1, the handler entered again from within itself; CuteMouse | `--check irq12 --inject`: the USB mouse plugged in at the prompt, CuteMouse loaded above `MLOG W P`, the USB mouse moved for 15 s; `MLOG W P` writes a packet with no motion (`08h 00h 00h`) to the keyboard controller as from the auxiliary device (`D3h`) inside each call made outside the BIOS's IRQ 12 handler, then spins with interrupts enabled | **291 calls entered again from within themselves** (`ML NEST 2`); each of the 291 packets taken inside the call (`ML TA`); 15 of 17 | 0 entered again; each of the 292 packets still waiting after the spin (`ML PE`), the second PIC's mask `9Eh` (IRQ 12 masked), its in-service register 0; 17 of 17 |
| 1, the same; `MOUSE.COM` 8.20 | the same | **292 entered again**, 292 taken inside; 15 of 17 | 0 entered again, 291 waiting; 17 of 17 |
| 1, the two mice moved in turn, quickly, no packet written | `--check irq12`: for 20 s QEMU's pointer switched between the PS/2 mouse and the USB mouse about 40 times a second, three reports of motion each time, then each mouse moved alone and read by INT 33h | CuteMouse: 0 entered again, 21 of 21; `MOUSE.COM`: 0 entered again, 21 of 21 | CuteMouse: 0 entered again, 21 of 21; `MOUSE.COM`: 0 entered again, 21 of 21 |
| 2, a call made while a call is answered | `--check nest --failbios C`: `C2T N`, about 5 s of `C203h` with BH 0 to 3 in turn, each followed by `C206h`, its CL compared, while the USB mouse moves and the handler calls `C204h` at each call | 49 handler calls in 23 rounds; **23 rounds of 23 wrong** (an error or CL not the resolution set) | 49 handler calls in 23 rounds; 0 wrong |
| 3, the mouse's bytes in the room kept for releases | `--check flood --failbios H`: `C2T E` enables the device for a handler the driver does not know (`FAILBIOS.SYS` gave it at loading), so that the packets go through the keyboard controller, which nobody reads from (record 0003, section 6.7, defect 1); left Ctrl, left Shift, right Ctrl and right Alt held on the USB keyboard, 40 reports of motion of 2,000 counts, the four let go; after the queue drained (about a minute) `ECHO FLOODQ` typed and `C2T K` | **3 key events refused** ("key queue full"); the line typed after it not shown (modifiers held), `C2T K` not reached; 7 of 10 | 0 refused; the line typed as it was; the BIOS's flags `00 00 10` (no modifier held; `0496h` bit 4 the enhanced keyboard); 11 of 11 |
| 4, a refused enable | `--check bh2`: `C2T X`: its handler, `C200h` BH 1, BH 0, then BH 2, the mouse moved for about 4 s, the handler's calls counted | BH 2 refused (`01h`, CF set); **the handler called 38 times after it** | BH 2 refused; the handler not called (0) |
| 5, `C206h`'s status | `--check status --failbios` (no letter): `C2T S`: `C202h` BH 4 (80 a second), `C203h` BH 3 and `C206h` BH 2 (scaling 2:1) answered by SeaBIOS; then `FAILBIOS.SYS` made to fail the calls, the handler given, `C200h` BH 1 answered by the driver; the left button held; `C206h` BH 0 | **BL `20h`, CL 2, DL 100** (no button, the settings the BIOS took not kept) | BL `34h` (left button, scaling 2:1, enabled), CL 3, DL 80 |
| 6 (record 0002, section 4.12), the BIOS naming no hard disk | `--check nobios --failbios D`: INT 13h `08h` for `80h` failed, DOS started from the IDE disk, a stick beside | **the controller taken**: the keyboard, the hub, the mouse and the stick started | the line `RDCUDOS: the BIOS did not name the disk DOS started from (80h): the USB controllers are left to the BIOS`, then `not installed`; no controller started; `DIR` on `C:` through the BIOS; 7 of 7 |

**Fault 1, as read.** With the two mice moved in turn by QEMU no handler was entered twice with either build: QEMU's PS/2 mouse gives its bytes in bursts that did not fall inside the driver's calls in these readings. With a packet written as from the auxiliary device inside the driver's call, the build before took IRQ 12 at once and SeaBIOS called the same handler inside it, with CuteMouse and with `MOUSE.COM`; the fixed build kept IRQ 12 masked until the driver's INT 74h had returned. With `P` the second and third bytes of `MLOG W P`'s packet are lost in QEMU's keyboard controller while IRQ 12 is masked (it holds one byte), so the PS/2 mouse's packets are out of step after it: the mice are not read after that reading, and the readings without `P` show both mice moving with the fixed build. Neither driver's handler was found to mask or unmask IRQ 12 in these readings. The other direction of the fix (no packet given while IRQ 12 is in service) was not provoked: in the readings with `P` every call made outside the BIOS's handler found IRQ 12 not in service.

**The nest reading's test driver.** `FAILBIOS.SYS C` answers a call made while it waits at once, without the wait; with the wait in the inner call as well, both builds hung in the first readings (the handler's calls took as long as the polls that bring packets), a fault of the test, not of the driver.

## Record 0002, section 4.13: the bus mastering cleared

`--check dmakept --hc xhci`: `qemu-xhci` with the keyboard and the mouse at boot (system management mode off), then `C2T P` (each USB controller's PCI command register by configuration mechanism #1) and `MEM`.

| Build | The driver's lines | The xHCI's command register (`00:04.0`) | MEM's extended memory used |
|---|---|---|---|
| The forced build | `RDCU_TEST_DMAKEPT: the start taken as failed`, `no USB controller started`, in the log `xHCI at 00:04.0, stop not proven: bus mastering cleared (PCI command 0107, now 0103)`, then `a USB controller's stop was not proven: the driver's XMS block is kept, allocated and locked` and `not installed` | `0103`: Bus Master Enable (bit 2) clear, the other bits as before | 1,328K: the block kept |
| The fixed build | the controller, the keyboard and the mouse; no line of bus mastering | `0107`: Bus Master Enable set | 1,328K: the driver loaded |

## The regression, on the fixed build

| Reading | Configuration | Checks |
|---|---|---|
| `hostrun.py --part 5` | MS-DOS 6.22, `piix3-usb-uhci` | 52 of 52 |
| `hostrun.py --part 7`, the driver's provider | MS-DOS 6.22, `piix3-usb-uhci` | 42 of 42 |
| `hostrun.py --part 7 --ctmouse`, `MOUSE.COM` 8.20, the mouse at boot | MS-DOS 6.22, `piix3-usb-uhci` | 45 of 45 |
| `hostrun.py --part 7 --cpu 486 --ctmouse`, CuteMouse, no time stamp counter | MS-DOS 6.22, `piix3-usb-uhci` | 45 of 45 |
| `readrun.py --scenario usbboot --mem high`: FreeDOS 1.4 started from the USB disk, JEMM386, `DEVICEHIGH=` | `piix3-usb-uhci` | 24 of 24: the controllers left to the BIOS with section 4.12's lines for a sector not read, as before |

## What the readings show

- **Each of the six faults is seen with the build before and not with the fixed build** where the emulator can provoke it: a handler entered again from within itself when IRQ 12 comes inside the driver's call, a call answered as another, key releases refused in a mouse flood, a refused enable that enabled, a status without buttons or the BIOS's settings, the controllers taken where the BIOS named no hard disk.
- **A controller whose stop is not proven is cut off from memory:** its Bus Master Enable cleared, the block kept.
- **The earlier readings are as they were.**

## What was not read

- A machine, and a BIOS other than SeaBIOS: in particular a BIOS that fails the pointing device calls by itself, and one that names no hard disk; both were made by `FAILBIOS.SYS`.
- A PS/2 mouse's own interrupt inside the driver's call: the IRQ 12 of these readings was made by a byte written as from the auxiliary device.
- A poll inside the BIOS's IRQ 12 handler, the other direction of fault 1.
- A wheel notch's keys in a full queue (fault 3's second part), and a controller that does not halt, which QEMU cannot make (rdc-usb-core's record 0015, section 7).
- FreeDOS 1.4 for the six faults, and OHCI, EHCI and xHCI for them.

## Evidence kept

Each run's screens, port `E9h` log, keyboard controller trace, QEMU command line and `result.json` were kept outside the repository with the guests; the run's disk images were deleted.
