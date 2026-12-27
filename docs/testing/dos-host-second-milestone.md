# The DOS host's second milestone: rdc-usb-core's UHCI core on the interim seam, read in QEMU

What RDCUDOS.SYS and RDCUCORE.BIN of design record 0002, section 4.3, do on MS-DOS 6.22 and FreeDOS 1.4: rdc-usb-core's UHCI core and common code, on that core's interim seam (its record 0008), polling only, take QEMU's emulated UHCI controller from SeaBIOS, enumerate the one device on it, print what they found, and leave DOS working. **Every reading here is an emulator reading, in QEMU**; none was taken on a real machine. Each configuration was read **once** at the build below (a single reading, each including a warm restart, so each figure comes from two boots of one run), and once before at the build before it (below). Nothing was patched.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-host-2` at `2227b3e` (record 0002, section 4.3, committed before the code at `8bccb57`): `RDCUDOS.SYS` 14,944 bytes, SHA-256 `984f5be88afc8e78714c2dbfbf38cb712bc00b9e8db4c0bc37721ba9c0a21e62`; `RDCUCORE.BIN` 31,160 bytes, `544b70b05a20d864200fb051f51acefc58cfc0cf82701703753a247ed546f254`; 105,712 bytes with BSS and stacks once loaded (the map: 26,318 bytes of code, 4,792 of constants and data, 49,956 of BSS with the 16 KB work stack, the 24 KB core stack) |
| The build before | `fe67e8d`: the same `RDCUDOS.SYS`; `RDCUCORE.BIN` 31,184 bytes, `86948260563daa26837e88b53393c77c38653e3c62b09b2aef3ab8d4b3c42fb8`. `2227b3e` changes only the refusal's line on the screen |
| After the pin moved | `7d45d37`: `src/dos/core.commit` moved to rdc-usb-core `259f46bb0704986709d64923d87b3ba903085bc5`, whose discovery asks for `RdcUsbMaxPciBus` and `RdcUsbDisableControllers` in place of WINUSB 1.4's names, and `rdcuos.c` answering them: `RDCUDOS.SYS` as above; `RDCUCORE.BIN` 31,184 bytes, `9dd189644b458b3e16039f28b35aedaca4967f8ad03e3b72d701f9ccd3f414fb`. Read once in nine configurations (below) |
| rdc-usb-core | Commit `8bca6e5453136e49da781dd4c7e742eaa2c31c65` (`src/dos/core.commit`), its `src/include`, the seven files of `src/common` and `src/uhci/hcuhci.c`, compiled unmodified from the sibling checkout, with no change in its working tree under those folders |
| Build | `scripts\build.ps1 -Target src`, with the pinned Open Watcom 2 (D32; `wcc386` and `wlink` of its 64-bit Windows host tree), WINUSB's options for its core image (`-q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei`) for this repository's files and the core's alike, and NASM 3.02 (question 37); no warning, no library linked, no name left unresolved. Built twice from the commit, the same bytes both times. `scripts\build.ps1` with no target still builds the candidate's 13 targets |
| The range check | `python scripts/arrival/dosranges.py check`: 0 failures, the files written new listed; `--self-test` 0 failures |
| Source of the adapted parts | WINUSB 1.2, https://github.com/ages2001/WINUSB, commit `931b07fed072d1234be0c9c70c0760d43a746722` (`candidate/winusb`) |

**Compiling the core with Open Watcom 2.** Every one of the eight files compiled with no warning under `-wx -we`, unchanged, and needed no header of this repository: no obstacle to list. Linked alone, the core's objects left 25 names unresolved: the 23 services of the seam that record 0008, "The first link", lists, and `OhciOps` and `EhciOps`, which discovery (`usbdisc.c`) names; the image supplies the services in `rdcuos.c` and the two tables as placeholders in `rdcuusb.c` (record 0002, section 4.3). Open Watcom called no runtime helper (no 64-bit division, no structure copy), so nothing of its library was needed.

## The emulator and the guests

QEMU 11.1.0 (`qemu-system-i386 --version`: the version QEMU reports, 11.1.0 (commit e470268ff4)), with the SeaBIOS it carries (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG. Each run, by `tests/dos-host/hostrun.py --part 3` at `2227b3e`:

```
qemu-system-i386 -machine pc,usb=off -cpu pentium -m 32 -vga std -display none -net none
  -serial none -parallel none -drive file=DISK,format=raw,if=ide,index=0 -boot c
  -debugcon file:E9LOG -qmp tcp:127.0.0.1:PORT,server=on,wait=off
  -device piix3-usb-uhci,id=uhci
  -device secondary-vga,id=vga1 -device usb-kbd,id=usbdev,bus=uhci.0,port=1,display=vga1
```

or, for the second device, `-device usb-mouse,id=usbdev,bus=uhci.0,port=1` with no second display. The USB keyboard is bound to the second display so that QMP's `send-key`, which names no display, reaches the PS/2 keyboard: with the binding every key typed reached DOS through the PS/2 keyboard, and without it the keys went to the USB keyboard (one reading per system, below). Port `E9h` is QEMU's debug console, captured to a file; the image and the shell write their lines there. The screen was read from VGA text memory (QMP `pmemsave` at `B8000h`) with a screendump after each step.

The guests are the installed disks of the baseline reading of WINUSB 1.2 (`docs/testing/winusb-1.2-baseline.md`), read only, each copied before use: MS-DOS 6.22 (SHA-256 `1fb2d50e11c7915ff1f8423a4a6888b894bc0007d92e7b87c56560f4b8231e87`) and FreeDOS 1.4 (`4aabb08c0fa67b80e8735541464d987c9ff55fea4babe1d20d4c1a278786c2ec`), the same images the first milestone read. The start files of each configuration are those of the first milestone's record ("raw", "VCPI", "high", "no VCPI"), written into the copy.

## What each run did

1. Boot. The shell's lines, then the boot loop inside INIT: the controller's line and one line per device on the screen and on port `E9h`; the marker at the prompt.
2. At the prompt, typed: `DIR C:\RDCU`; `COPY C:\RDCU\RDCUCORE.BIN C:\RDCU\COPY.BIN`; `FC /B` of the two; `MEM`.
3. Waited for the image's figures after 128 passes of the worker (the passes run from INT 08h and INT 28h at the prompt).
4. The USB device unplugged by QMP `device_del` and, a second later, plugged again by `device_add`; the log read for the device gone and enumerated again; `DIR C:\RDCU` typed.
5. Ctrl+Alt+Del by QMP; the second boot to the prompt, the controller and device found again; `DIR C:\RDCU`, showing `BOOTS.TXT` and `MEMC.TXT`; `MEM` after 3 s.
6. QEMU stopped by QMP `quit` and waited for by its PID; `BOOTS.TXT` and `MEMC.TXT` read back from the copy. Every QEMU this work started ended with exit status 0.

## The readings

At `2227b3e`, each configuration once; "yes" is what was seen in that run, both boots where the check is made in both.

| Check | DOS raw | DOS VCPI | DOS high | FD raw | FD VCPI | FD high |
|---|---|---|---|---|---|---|
| The switch used, as the shell found it | Raw, A20 was on | VCPI 1.00 | VCPI 1.00 | Raw, A20 was on | VCPI 1.00 | VCPI 1.00 |
| Loaded at segment; `MEM /C` | `029Bh`, conventional, 4,736 bytes | `039Eh`, conventional, 4,736 | `CE4Ch`, upper, 4,768 | `0327h`, conventional, 4,736 | `0327h`, conventional, 4,736 | `CD0Ah`, upper, 4,736 |
| Self-test, and the XMS driver's view of the block (section 4.1) | Yes | Yes | Yes | Yes | Yes | Yes |
| The PCI BIOS: mechanism #1, last bus 0 | Yes | Yes | Yes | Yes | Yes | Yes |
| `usb-kbd`: UHCI found at `00:03.0` (`8086:7020`), I/O `C000h`, 2 ports, started | Yes | Yes | Yes | Yes | Yes | Yes |
| `usb-kbd`: enumerated, its line on the screen | Yes | Yes | Yes | Yes | Yes | Yes |
| `usb-kbd`: `DIR`, `COPY`, `FC /B` no differences, `MEM` | Yes | Yes | Yes | Yes | Yes | Yes |
| `usb-kbd`: the worker's passes go on at the prompt | Yes | Yes | Yes | Yes | Yes | Yes |
| `usb-kbd`: unplugged, seen gone; plugged again, enumerated again; `DIR` after | Yes | Yes | Yes | Yes | Yes | Yes |
| `usb-kbd`: warm restart: the banner, the device found again, the prompt, `DIR`, `MEM` | Yes | Yes | Yes | Yes | Yes | Yes |
| `usb-mouse`: every check of the rows above | Yes | Yes | Yes | Yes | Yes | Yes |
| No wait served off the work stack or with the lock held; the work stack's bottom intact | Yes | Yes | Yes | Yes | Yes | Yes |

What the image read from each device, every run and every boot (port `E9h`; the core's own lines and the client of every device):

- `usb-kbd`: `0627:0001`, USB 2.00, device class 0, endpoint 0 of 8 bytes, one configuration of 34 bytes, 100 mA, interface 0 class `03/01/01` (HID, boot, keyboard), HID 1.11, endpoint `81h` interrupt of 8 bytes, interval 10; strings "QEMU" and "QEMU USB Keyboard"; full speed, root port 1, address 1. The screen's line (a draft): `RDCUDOS: USB device 0627:0001 on UHCI port 1, full speed, interface class 03/01/01, 1 interface(s): QEMU QEMU USB Keyboard`.
- `usb-mouse`: the same identifiers, interface class `03/01/02` (HID, boot, mouse), "QEMU USB Mouse".
- The core's own line for each: `device 0: no driver for this device`, since no class driver is in the image; the client of every device takes no interface.

At `7d45d37`, once each: the six configurations with `usb-kbd`, MS-DOS 6.22 raw and FreeDOS 1.4 high with `usb-mouse`, and MS-DOS 6.22 raw on `-cpu 486`: every check of the table passed (the refusal without a counter as below), the image answered the core's new names in every boot (`RdcUsbMaxPciBus` 0, `RdcUsbDisableControllers` 0Eh), and the figures fell in the ranges below but for the longest stretch of the worker, 11,107 us once, the longest deferred run, 9,954 us once, and the longest timer call, 11,276 us once, and up to 4 calls of 5 ms or longer in a boot; under TCG, as said below, these cannot be told from a pause of QEMU's thread.

At `fe67e8d`, each of the twelve configurations was read once before, by the same script at `8697705`, without steps 3 and 4: every check passed.

**The take-over from SeaBIOS** (every run, both boots, the same values). The image logged the UHCI function before the core's start and after it:

| Register | As SeaBIOS left it | After `UsbInit` returned |
|---|---|---|
| Legacy support (`C0h`) | `8F00h` | `8F00h` |
| `USBCMD` | `00C1h`: run, configured, 64-byte packets | `00C1h` |
| `USBSTS` | `0000h` | `0000h` |
| Frame list base | `01FDE000h`, in the guest's own memory below 32 MB | `0102E000h`, the first DMA page of the pool in the XMS block |
| Port 1, port 2 | `0087h` (connected, enabled), `0080h` | `0083h` (connected, not enabled: reset with the controller), `0080h` |
| PCI command | `0107h` | `0107h` |

SeaBIOS had already written `8F00h` to the legacy support register, as the core writes it, so in QEMU the handover is the core's controller reset and its own frame list; nothing of SMM or the keyboard emulation was in play. From then on SeaBIOS's USB keyboard typed nothing:

- **Without the binding** (`--no-bind`, MS-DOS 6.22 and FreeDOS 1.4, raw, `usb-kbd`; once each): QMP's keys went to the USB keyboard. Before the driver loaded SeaBIOS served it (the guests booted to the prompt as usual); at the prompt, after the driver had taken the controller, `VER` typed by QMP changed nothing on the screen in either system (the screen before and after compared equal). The run then ended, since no restart could be typed. That FreeDOS's script check "version on the screen" read yes is the kernel's own banner, already on the screen.
- With the binding, the PS/2 keyboard typed every command of the table, and Ctrl+Alt+Del restarted each guest. At the restart nothing was handed back (task 1.3): QEMU resets its devices at a restart, and SeaBIOS found the controller again in each run.

The other configurations, at `2227b3e`, once each:

- **No time stamp counter** (`-cpu 486`, raw, `usb-kbd`): MS-DOS 6.22 and FreeDOS 1.4: the self-test passed, the image refused USB, the screen showed `RDCUDOS: USB not started: no time stamp counter (the PIT clock is not in this proof);` and `RDCUDOS: not installed`, the block was freed, and DOS went on (`DIR`, `COPY`, `FC /B`, `MEM`, the restart); as record 0002, section 4.3, says.
- **No VCPI:** FreeDOS 1.4, JEMM386 `NOVCPI`: refused at INIT as in the first milestone. MS-DOS 6.22, EMM386 `NOEMS NOVCPI`: VCPI still answered, as the first milestone found, and the driver ran through the VCPI switch, the controller and the keyboard found as in the table; DOS went on.

## The figures

Each from the image's and the shell's lines on port `E9h`; ticks of the time stamp counter, which the image calibrated at about 3,000,000 kHz (QEMU's counter under TCG; a rate of the host, not of a modelled processor). "After the boot wait" is the image's figures when the boot wait ended (all 24 boots); "at the prompt" its figures after 128 passes (the first boot of each run, before the unplugging). The ranges are over the twelve runs at `2227b3e`.

| Figure | Read |
|---|---|
| The XMS block | 380 KB: 16 KB of tables, the image with BSS and stacks (105,712 bytes), the 256 KB pool, 4 KB of slack; locked at physical `01000000h` in every run |
| The pool in use | 7,488 bytes of the 64 KB heap in 8 allocations, none freed before the unplugging; 8 of 48 DMA pages |
| The init call | 11,299 to 13,272 us, with the counter's 10 ms calibration |
| The self-test call | 2,187 to 5,474 us |
| The boot wait | Ended 1,518 to 1,529 ms after `UsbInit` returned (its 1,500 ms and a last pass); INIT's boot loop made 25,106 to 43,174 calls into the image in all, back to back |
| The work stack's high-water mark | 640 of 16,384 bytes, every boot |
| The core stack's high-water mark | 444 of 24,576 bytes, every boot (an upper bound, as in the first milestone) |
| Parks and resumes | 25 to 27 parks and as many resumes in the boot wait; 24 to 28 parks by the first 128 passes, the passes after it each one resume and one yield |
| Inline stall steps of 50 us | 830 to 926 in the boot wait |
| The longest stretch of the worker between a resume and its next park or yield, inside the image | 2,721 to 3,593 us in the boot wait; at the prompt 2,704 to 3,677 us in eleven runs and 8,575 us once (MS-DOS raw, `usb-kbd`, in the same run as the longest deferred run below) |
| The longest deferred run (`UsbTick`) | 169 to 386 us in the boot wait; at the prompt 186 to 425 us in eleven runs and 5,581 us once |
| The longest timer call, by the shell's counter around the whole call | Per boot, 2,775 to 9,558 us; in the boot wait 2,775 to 4,032 us |
| Timer calls of 1 ms or longer, of 5 ms or longer | Per boot, 25 to 33 of 25,106 to 130,039 calls, and 0 to 3 |
| INT 08h ticks at which DOS was not safe | 200 to 209 per first boot at the prompt (DOS waiting for a line, InDOS set); none in the boot wait, which runs inside INIT; no poll refused as busy, no idle call inside a BIOS disk call |
| Waits served off the work stack or with the lock held | None; the lock's depth never passed 1 |
| A parked sleep ended after its time | 0 ms at most: at the prompt INT 28h calls the image thousands of times a second |

**What the long calls are.** The calls of 1 ms or longer are those that ran the worker: its inline wait stalls until the 2 ms budget is spent and parks at the next wait, and a stretch goes on past the budget until that wait; which step of the core each long stretch was is not logged. The budget is a test figure, not a decision (record 0002, open point 10). Under TCG the counter follows the host's clock, so a pause of QEMU's thread on the host falls inside whichever call is running; the single 8,575 us stretch and 5,581 us deferred run came in the same run and cannot be told from such a pause. These are not a figure of any machine, and are given as read.

## What was not read

- Real machines, and 86Box.
- OHCI, EHCI and xHCI; a hub; a device behind a hub; more than one device; a low-speed device; a storage device (it was left out: SeaBIOS would have given it a BIOS drive number, which this driver does not serve).
- Any transfer but enumeration's: no class driver, no interrupt or bulk endpoint opened.
- Interrupts: none was used; `/POLL`-like behaviour is fixed, no switch is read.
- The PIT clock: USB is refused without a time stamp counter.
- The take-over from a BIOS whose USB support runs in SMM, and the hand-back at a restart (task 1.3).
- Windows 3.x started above the driver, and Windows 95's MS-DOS mode.
- MS-DOS 5.0, 7.x, 8.0, other FreeDOS releases, JEMMEX, QEMM, 386MAX, DEVLOAD, a small upper memory block, a DOS extender or DPMI host.
- A20 off at a call.
- How long the image's calls are against a machine's timer interrupt, since the figures are TCG's.

## Where the run files are

Each run's screens, screendumps, port `E9h` log, QEMU command line and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/hostrun.py`.
