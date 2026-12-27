# The DOS host's third milestone: OHCI, EHCI, hubs and the PIT clock, read in QEMU

What RDCUDOS.SYS and RDCUCORE.BIN of design record 0002, section 4.4, do on MS-DOS 6.22 and FreeDOS 1.4: rdc-usb-core's UHCI, OHCI and EHCI cores and its common code, on that core's interim seam (its record 0008), polling only, take QEMU's emulated controllers from SeaBIOS, enumerate a keyboard, a hub with a mouse behind it and a stick, follow devices unplugged and plugged again at the root and behind the hub, keep DOS working, and, on a processor with no time stamp counter, keep time by the PIT clock. **Every reading here is an emulator reading, in QEMU**; none was taken on a real machine. Each configuration was read **once** (a single reading, each including a warm restart, so each figure comes from two boots of one run). Nothing was patched.

## What was built

| Item | As read |
|---|---|
| This repository | Branch `wt/dos-host-3` at `c65d6a1` (record 0002, section 4.4, committed before the code at `5728d3c` and brought to what was built at `f90930d`): `RDCUDOS.SYS` 16,032 bytes, SHA-256 `b266d6ba6e0d368e8e2335bc68684f1e6a736574783b1c3012f41d761be11353`; `RDCUCORE.BIN` 51,964 bytes, `c12eb33d78d1302d233a72848b6e0043ee34a045df86f32abe33ca6b2acb2c62`; 127,680 bytes with BSS and stacks once loaded (the map: 44,590 bytes of code, 7,322 of constants and data, 51,124 of BSS with the 16 KB work stack, the 24 KB core stack). The second milestone's were 14,944 and 31,184 bytes |
| rdc-usb-core | Commit `259f46bb0704986709d64923d87b3ba903085bc5` (`src/dos/core.commit`, not moved: the core's `dev` head during the reading, `8ab4bca`, changes no file under the folders built from), its `src/include`, the seven files of `src/common`, `src/uhci/hcuhci.c`, `src/ohci/hcohci.c` and `src/ehci/hcehci.c`, compiled unmodified from the sibling checkout, with no change in its working tree under those folders |
| Build | `scripts\build.ps1 -Target src`, with the pinned Open Watcom 2 (D32; `wcc386`, `wlink`, and `wcl386` for the model test, of its 64-bit Windows host tree), WINUSB's options for its core image (`-q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei`) for this repository's files and the core's alike, and NASM 3.02 (question 37); no warning, no library linked, no name left unresolved. Built twice from the commit, the same bytes both times. `scripts\build.ps1` with no target still builds the candidate's 13 targets |
| The PIT clock's model test | `tests/dos-host/pitmodel.c` at `ffc3f45` with `src/dos/rdcupit.c` (unchanged since `c65d6a1`), built and run by the build: 14,300 checks, 0 failures; 12,343 readings checked, 11,815 of them exact, the rest within the late-IRQ0 cases' stated bounds (never ahead, less than a period behind). Each of five changes made to `rdcupit.c` by hand to see that the test sees it (no owed edge at a call's first reading; no edge counted there from the phase alone; no rule for an edge during a reading; the in-service bit not counted; every owed edge taken as lost at a call's end) made it fail: 5,552, 5, 552, 160 and 5,786 failures |
| The range check | `python scripts/arrival/dosranges.py check`: 0 failures, the files written new listed; `--self-test` 0 failures. `python scripts/arrival/arrival.py check`: 0 differences in the candidate's 73 files; `self-test` 0 failures |
| The test script | `tests/dos-host/hostrun.py --part 4`: the 24 runs of the main table with it as committed at `b7765ba` but for its BIOS disk reading (`bios_disk`), which those runs do not make and which was rewritten before that commit; the other runs at `b7765ba`, and the five BIOS disk runs read again at `ffc3f45`, which knows FreeDOS's critical error prompt |
| Source of the adapted parts | WINUSB 1.2, https://github.com/ages2001/WINUSB, commit `931b07fed072d1234be0c9c70c0760d43a746722` (`candidate/winusb`); no line of it arrives with this milestone beyond the range map's new edits (`int08`'s count and gate, INIT's hook of INT 08h, the banner, the pool) |

**Compiling OHCI and EHCI with Open Watcom 2.** `hcohci.c` and `hcehci.c` compiled with no warning under `-wx -we`, unchanged, and needed no header of this repository: no obstacle to list. Linked alone, the core's ten objects leave 23 names unresolved, the same 23 services of the seam as the second milestone's; `OhciOps` and `EhciOps` are now the cores' own, and the placeholders are gone. No runtime helper of Open Watcom was called.

## The emulator and the guests

QEMU 11.1.0 (`qemu-system-i386 --version`: the version QEMU reports, 11.1.0 (commit e470268ff4)), with the SeaBIOS it carries (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG. The runs went four at a time beside each other (`--hc` configurations in parallel), so a run's figures include whatever its host thread lost to the others. A run of `--hc ich9`, by `tests/dos-host/hostrun.py --part 4`:

```
qemu-system-i386 -machine pc,usb=off -cpu pentium -m 32 -vga std -display none -net none
  -serial none -parallel none -drive file=DISK,format=raw,if=none,id=hd0
  -device ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0 -boot c
  -debugcon file:E9LOG -qmp tcp:127.0.0.1:PORT,server=on,wait=off
  -device secondary-vga,id=vga1
  -device ich9-usb-ehci1,id=hc0,addr=1d.7,multifunction=on
  -device ich9-usb-uhci1,masterbus=hc0.0,firstport=0,addr=1d.0,multifunction=on
  -device ich9-usb-uhci2,masterbus=hc0.0,firstport=2,addr=1d.1,multifunction=on
  -device ich9-usb-uhci3,masterbus=hc0.0,firstport=4,addr=1d.2,multifunction=on
  -drive if=none,id=stick,format=raw,file=STICK
  -device usb-kbd,id=kbd,bus=hc0.0,port=1,display=vga1
  -device usb-hub,id=hub1,bus=hc0.0,port=2
  -device usb-mouse,id=mouse,bus=hc0.0,port=2.1
  -device usb-storage,id=stickdev,drive=stick,bus=hc0.0,port=3,bootindex=9
```

The other controllers: `-device piix3-usb-uhci,id=hc0` (2 ports: the keyboard on port 1, the hub on port 2, the mouse and the stick behind it at 2.1 and 2.2); `-device pci-ohci,id=hc0` (3 ports: keyboard 1, hub 2, mouse 2.1, stick 3); `-device usb-ehci,id=hc0` (6 ports and no companion: QEMU refuses to attach its full-speed `usb-hub` there, "speed mismatch", so the keyboard is on port 1, the mouse on port 2 with no hub, the stick on port 3; QEMU's `usb-kbd` and `usb-mouse` offer high speed, `usb_version` 2, and attach). The stick is a blank 32 MB image, so that DOS makes no drive of the BIOS disk SeaBIOS makes of it; the IDE disk is first in SeaBIOS's boot order. The keyboard is bound to the second display, as in the second milestone, so that QMP's keys reach the PS/2 keyboard.

The guests are the installed disks of the baseline reading of WINUSB 1.2 (`docs/testing/winusb-1.2-baseline.md`), read only, each copied before use: MS-DOS 6.22 (SHA-256 `1fb2d50e11c7915ff1f8423a4a6888b894bc0007d92e7b87c56560f4b8231e87`) and FreeDOS 1.4 (`4aabb08c0fa67b80e8735541464d987c9ff55fea4babe1d20d4c1a278786c2ec`), with the start files of the first milestone's record ("raw", "VCPI", "high").

## What each run did

1. Boot. The shell's lines, the boot loop: a line per controller and per device found in the boot wait on the screen and on port `E9h`; the marker at the prompt.
2. Each device of the configuration looked for in the log at its place (root port, hub ports), waiting up to 30 s for those found after the boot wait.
3. At the prompt: `DIR C:\RDCU`; `COPY C:\RDCU\RDCUCORE.BIN C:\RDCU\COPY.BIN`; `FC /B` of the two; `MEM`; the image's figures after 128 passes of the worker.
4. Hot plug by QMP: the mouse behind the hub `device_del`, seen gone, `device_add` a second later, enumerated again at its place; then the keyboard at its root port the same way; `DIR C:\RDCU`.
5. Ctrl+Alt+Del by QMP; the second boot to the prompt, every controller and device found again; `DIR C:\RDCU`; `MEM` after 3 s.
6. QEMU stopped by QMP `quit` and waited for by its PID. Every QEMU this work started ended with exit status 0, and none was left running.

## The readings

The main table: `--hc` uhci, ohci, ehci and ich9, each on MS-DOS 6.22 and FreeDOS 1.4, raw, VCPI and loaded high (24 runs, at `c65d6a1`). "6/6" is the six runs of that column, both boots where the check is made in both.

| Check | UHCI | OHCI | EHCI alone | ICH9 EHCI and companions |
|---|---|---|---|---|
| The banner, the self-test and the XMS driver's view of the block | 6/6 | 6/6 | 6/6 | 6/6 |
| Each controller found, started, and its line on the screen | 6/6 | 6/6 | 6/6 | 6/6, the three UHCI functions marked companions |
| The keyboard at its root port | 6/6, full speed | 6/6, full speed | 6/6, high speed | 6/6, EHCI port 1, high speed |
| The hub | 6/6, port 2 | 6/6, port 2 | Not attached (above) | 6/6, handed by EHCI to the first companion's port 2, full speed |
| The mouse behind the hub | 6/6, port 2.1 | 6/6, port 2.1 | 6/6 on root port 2, high speed | 6/6, UHCI port 2.1 |
| The stick | 6/6, port 2.2, full speed | 6/6, port 3, full speed | 6/6, port 3, high speed | 6/6, EHCI port 3, high speed |
| No wait off the work stack or with the lock held; the work stack's bottom intact | 6/6 | 6/6 | 6/6 | 6/6 |
| `DIR`, `COPY`, `FC /B` no differences, `MEM` | 6/6 | 6/6 | 6/6 | 6/6 |
| The worker's passes go on at the prompt | 6/6 | 6/6 | 6/6 | 6/6 |
| The mouse behind its hub unplugged, seen gone; plugged again, enumerated again | 6/6 | 6/6 | 6/6 (at its root port) | 6/6 |
| The keyboard at its root port unplugged, seen gone; plugged again, enumerated again | 6/6 | 6/6 | 6/6 | 6/6 |
| `DIR` after the hot plug | 6/6 | 6/6 | 6/6 | 6/6 |
| Warm restart: the banner, every controller and device found again, `DIR`, `MEM` | 6/6 | 6/6 | 6/6 | 6/6 |

What the image read from each device (port `E9h`; the client of every device): `usb-kbd` `0627:0001`, interface `03/01/01`, "QEMU USB Keyboard"; `usb-mouse` `0627:0001`, `03/01/02`, "QEMU USB Mouse"; `usb-hub` `0409:55aa`, device class `09/00/00`, the core's line "hub with 8 ports"; `usb-storage` `46f4:0001`, interface `08/06/50` (mass storage, SCSI, bulk-only), endpoints `81h` and `02h` bulk, 64 bytes at full speed, "QEMU USB HARDDRIVE". The core's own line for each but the hub: "no driver for this device". The screen's line for a device behind a hub gives its place, as `RDCUDOS: USB device 0627:0001 on UHCI port 2.1, full speed, interface class 03/01/02, 1 interface(s): QEMU QEMU USB Mouse` (a draft).

The other configurations, at `c65d6a1`, once each:

| Configuration | Run | Read |
|---|---|---|
| A two-level hub chain (`--chain`: a hub at port 2, a second hub behind it at 2.1, the mouse at 2.1.1) | MS-DOS 6.22 raw on UHCI; FreeDOS 1.4 VCPI on ICH9 | Both hubs and the mouse enumerated at 2, 2.1 and 2.1.1 (depth 2); the mouse unplugged and plugged again behind both; every check of the main table |
| Two controller types at once (`--hc uhci+ohci`: the keyboard on UHCI port 1, the hub on OHCI port 1 with the mouse at 1.1, the stick on OHCI port 2) | MS-DOS 6.22 raw; FreeDOS 1.4 raw | Both controllers started, each device on its own; every check of the main table |
| No time stamp counter (`-cpu 486`): the PIT clock | MS-DOS 6.22 raw on UHCI and on OHCI, loaded high on ICH9; FreeDOS 1.4 raw on UHCI and on OHCI, loaded high on ICH9 | The PIT clock set up (below), USB started, every check of the main table |

**A self-test that failed under the host's load.** In one run of the BIOS disk readings below (MS-DOS 6.22 raw on UHCI, first boot, with other QEMUs running on the host beside this work's four), the self-test's clock check failed: the 1 ms stall measured 17,774,758 counter ticks against 3,031,366 a millisecond as calibrated, about 5.9 ms, past the check's factor of two. The shell printed `RDCUDOS: self-test FAILED: checks failed 20h of 7F` and `RDCUDOS: not installed`, freed the block, and DOS went on; the drive DOS made of the stick then listed through SeaBIOS in 0.5 s. Under TCG the counter follows the host's clock, so a pause of QEMU's thread inside that 1 ms fails the check; it is the first milestone's check, unchanged, and is not changed here. The configuration was read again (below).

## The take-over from SeaBIOS

Every run, both boots, the same values for each controller type. The image logged each function before `UsbInit` and after it returned.

| Controller | Register | As SeaBIOS left it | After the core's start |
|---|---|---|---|
| UHCI (`8086:7020`) | Legacy support `C0h`; `USBCMD`; frame list; ports | `8F00h`; `00C1h`, running; `01FDE000h`; `0087h` `0087h` | `8F00h`; `00C1h`; `01044000h`, in the pool; `0083h` `0083h` |
| OHCI (`106b:003f`) | `HcControl`; `HcInterruptEnable`; `HcHCCA`; ports | `000000B7h`: operational, `InterruptRouting` clear; `80000000h` (MIE); `01FDFF00h`; `00110103h` each | `000000BFh`; 0; `01044000h`; `00010101h` each |
| EHCI alone (`8086:24cd`) and ICH9's (`8086:293a`) | `USBLEGSUP` at `68h`; `USBLEGCTLSTS`; `USBCMD`; periodic and async lists; `CONFIGFLAG` | `00000001h`: neither semaphore set; `C0000000h`; `00080031h`, running; `01FDF000h`, `01FDEF00h`; 1 | `01000001h`: the OS-owned semaphore set; 0; `00010031h`; `01045000h`, `01046000h`; 1 |
| ICH9's three UHCI companions | `USBCMD`; `USBSTS`; frame list | `0000h`, stopped; `0020h`, halted; `01FDD000h`, `01FDC000h`, `01FDB000h` | `00C1h`; 0; in the pool |

So in QEMU, with SeaBIOS: UHCI's legacy support register was already `8F00h`, as the core writes it; OHCI was operational under SeaBIOS's own driver, not in SMM (`InterruptRouting` clear), and the core took the path for that, putting it into reset and waiting 50 ms before its own reset, without the ownership change; EHCI's legacy support capability had neither semaphore set, so the core set the OS-owned one and cleared `USBLEGCTLSTS` with no wait and logged no forced take-over. No controller of QEMU models an SMM owner, so the core's paths for one (OHCI's `OwnershipChangeRequest` and EHCI's BIOS-owned semaphore, each with its 1,000 ms wait) were not read. On EHCI, at the warm restart the OS-owned semaphore was still set as the first boot left it (`USBLEGSUP` `01000001h` as found in the second boot), every run: QEMU's reset of the machine leaves that configuration register as it was. On ICH9 SeaBIOS had the keyboard and the stick on EHCI ports 1 and 3 (`PORTSC` `00001005h`, enabled) and the hub's port 2 handed to the companion (`00003002h`, port owner set); after the core's start the ports read `00001003h` (connected, change, not enabled) until the worker reset them.

**SeaBIOS's USB keyboard after the take-over** (`--no-bind`, so that QMP's keys go to the USB keyboard; MS-DOS 6.22 and FreeDOS 1.4, raw, once each on OHCI, EHCI alone and ICH9, the keyboard on EHCI's port 1 there): every configuration's controllers and devices were found as in the main table; at the prompt `VER` typed by QMP changed nothing on the screen (the screen before and after compared equal) in all six. With no keyboard class in the image, a USB keyboard types nothing in DOS once the driver has taken its controller, on each controller type, as the second milestone read for UHCI; a keyboard on the PC's own keyboard controller is not touched. (FreeDOS's "version" on the screen, which the script's check also reads, is the kernel's banner from before.) Each run then ended, since no restart could be typed.

**SeaBIOS's USB disk after the take-over** (`--bios-disk`: the stick a 32 MB image with an MBR and one FAT16 partition holding `RDCUSTCK.TXT`; raw, once each). At boot SeaBIOS made a BIOS disk of the stick, after the IDE disk, and both systems gave it drive `D:`. Then `DIR D:` at the prompt:

| | Without the driver (`--no-driver`) | With the driver, after its take-over |
|---|---|---|
| MS-DOS 6.22, on UHCI, OHCI, EHCI alone and ICH9 | `D:` listed (`RDCUSTCK TXT 46`, volume `RDCUSTIC`) in 0.5 to 1.5 s, every controller | After 30.7 s: `General failure reading drive D`, `Abort, Retry, Fail?`. Answered `F` nine times (ten on UHCI), the next prompt coming a few seconds after each (once `Volume in drive D has no label` among them), then `Fail on INT 24` and the prompt, 23 to 26 s after the first `F`. Read so on OHCI, EHCI alone and ICH9, and on UHCI when read again, after the self-test failure above (in the first run the driver was not installed, and `D:` listed through SeaBIOS in 0.5 s) |
| FreeDOS 1.4, on UHCI, OHCI, EHCI alone and ICH9 | `D:` listed in 0.5 to 1.5 s, every controller | After 25.6 to 25.7 s: `Error reading from drive D: DOS area: sector not found`, `(A)bort, (I)gnore, (R)etry, (F)ail?`. Answered `F` once: `File not found. - 'd:'` and the prompt, 2.6 s later. Read so on UHCI, OHCI and ICH9, and EHCI alone |

In every run with the driver, DOS then went on: `DIR`, `COPY`, `FC /B`, `MEM`, the hot plug and the warm restart all as in the main table, and the image logged no error of a controller and lost no device while DOS waited on the BIOS. So after the take-over, a BIOS call for a USB disk the BIOS had made reaches nothing: SeaBIOS's requests sit in its own schedule, which the controller no longer runs, until SeaBIOS's own timeouts, and DOS sees a disk error some 26 to 31 s after each command. What the storage work must provide is this drive's INT 13h calls served by the driver (task 3.5), or the drive kept from DOS; which, is for that work. The first run of the FreeDOS configurations was stopped and read again because the script did not yet know FreeDOS's prompt (fixed at `ffc3f45`); its stopped QEMUs were this work's, stopped by their PIDs and seen gone.

## The figures

Each from the image's and the shell's lines on port `E9h`, as the second milestone's; under TCG the counter follows the host's clock, so a pause of QEMU's thread on the host falls inside whichever call is running, and with four runs at a time these are not a figure of any machine.

| Figure | UHCI | OHCI | EHCI alone | ICH9 |
|---|---|---|---|---|
| Heap in use (`OsAlloc`), allocations; DMA pages | 16,288 bytes, 28; 23 | 3,200, 12; 6 | 9,744, 9; 6 | 28,816, 31; 19 |
| The worker's longest stretch, boot wait | 3,903 to 5,177 us | 4,828 to 17,693 us | 6,264 to 21,090 us | 8,523 to 13,264 us |
| The worker's longest stretch, by 128 passes | 4,472 to 30,527 us | 4,828 to 17,693 us | 6,264 to 8,501 us | 8,701 to 10,948 us |
| The longest deferred run (`UsbTick`), by 128 passes | 408 to 9,891 us | 425 to 2,967 us | 693 to 2,708 us | 541 to 10,006 us |
| The longest timer call by the shell's counter, per boot | 4,380 to 30,860 us | 5,438 to 17,823 us | 6,791 to 21,315 us | 9,221 to 18,353 us |
| Timer calls of 5 ms or longer, by the shell, per boot | 0 to 8 | 1 to 21 | 1 to 9 | 1 to 10 |

Across all four columns: the XMS block 660 KB (16 KB of tables, the image with BSS and stacks, the 512 KB pool, 4 KB of slack), locked at physical `01000000h` in every run; resident 4,728 bytes (`MEM /C`), at segment `029Bh` (MS-DOS raw), `039Eh` (MS-DOS VCPI), `CE4Ch` (MS-DOS high, upper memory), `0327h` (FreeDOS raw and VCPI), `CD0Ah` (FreeDOS high, upper memory); the init call 12,417 to 16,581 us with the counter's calibration; the self-test 3,584 to 5,839 us; the boot wait ended 1,500 to 1,598 ms after `UsbInit` returned; the work stack's high-water mark 664 to 692 of 16,384 bytes; the core stack's 448 of 24,576 bytes; parks 39 to 75 in the boot wait; no wait off the work stack or with the lock held, the lock's depth never above 1; a parked sleep ended at most 6 ms after its time; INT 08h ticks with DOS not safe 201 to 259 per first boot at the prompt, none in the boot wait; no poll refused as busy. With the two-level chain, the heap 19,536 bytes and 28 DMA pages (UHCI) and 32,064 and 24 (ICH9); with UHCI and OHCI together, 10,368 and 12.

**What the long calls are.** The calls of 1 ms or longer are those that ran the worker, which stalls until the 2 ms budget is spent and parks at its next wait, and those that wrote long lines to port `E9h` (the registers as found, the figures), which QEMU's debug console writes to its file a byte at a time; which step each long one was is not logged. On EHCI alone the longest stretches in the boot wait, 21,090 and 21,150 us, are each about 1 ms over 20 ms, which is what `AsyncWaitAdvance` (`hcehci.c` 162-179) can stall inline when the doorbell's interrupt-on-async-advance does not come; that this is the step is inferred, not read. A step that long is the core's, not a wait the host can park: it is evidence for open point 10, not a figure of a machine. The budget is a test figure, not a decision (record 0002, open point 10).

## The PIT clock

On `-cpu 486` QEMU's processor has no time stamp counter and no `CPUID` leaf with one; the shell said so (`RDCUDOS: no time stamp counter: the PIT clock; the shell counts its calls and does not time them`, a draft) and the image set up the PIT clock in each of the six runs, both boots:

- **Channel 0 as SeaBIOS leaves it: mode 2**, the rate generator, not mode 3, the divisor 65,536 (the largest count read 65,536 in all twelve boots). Status steady, low-then-high access; the read-back command answered.
- **IRQ0 late in QEMU.** A first build joined Q as N + p + L at each call's first reading, as section 1 has it. Read once on MS-DOS 6.22 raw with UHCI: in the boot wait 4,225 of 13,567 joins would have put T back, a period at a time: QEMU's channel 0 count had reloaded and its IRQ0 was not yet in the PIC. Record 0002, section 4.4, was changed to keep Q by shown and owed edges, and the model test was given an IRQ0 up to 2.5 ms and up to 20 ms late; the readings below are of that build.
- **Q against the shell's count.** At the figures after 128 passes, in every run: the edges Q counted (258 to 297) equalled the shell's IRQ0s or were one fewer (one IRQ0 before the epoch, or one edge still owed); no edge lost (L 0), none seen only by N and p inside a call (the bound between readings kept), no reading that would have put T back, no change of mode and no count above the divisor; 168 to 194 edges counted by the phase before IRQ0 showed them, never more than one owed at a time.
- **Readings.** 400,076 to 578,176 readings of channel 0 by 128 passes; the joins two more than the image's timer calls (the init and self-test calls).
- **What the clock served.** Every wait, deadline and budget of the image and the cores: the boot wait ended 1,511 to 1,599 ms after `UsbInit` by the PIT clock; a parked sleep ended at most 2 ms after its time; the worker's longest stretch by 128 passes 4,380 to 11,071 us, the image's longest timer call 6,445 to 13,063 us, 1 to 7 timer calls of 5 ms or longer per first boot (by the PIT clock, from the call's first reading to its last, so without the switch's own cost; the shell does not time calls without a counter). The init call, which measures the divisor with interrupts off for up to about two periods in mode 2, is not timed on this path.
- **Before the log was read every 64 characters.** At a build between `c65d6a1`'s PIT clock and its log readings, not committed, MS-DOS 6.22 loaded high on ICH9 with `-cpu 486`, one of eight runs at a time, lost six typed characters at `COPY` (`copy c:\rdcu\rd.bin`), its PIT figures showing two edges at a call's end that the phase had not seen (readings inside a call more than a period apart) and a longest timer call of 48,212 us measured; ran again alone at that build's successor, `c65d6a1`, and again in the table above, it passed every check. Which of the host's load and the log's length made that window, and how the keys were lost, is not told apart.

## What was not read

- Real machines, and 86Box; the PIT path on a machine; a 386.
- An SMM owner of OHCI or EHCI (QEMU models none), so the core's waits for one, its forced take-over and their 1,000 ms bounds; whether `OhciStart` disabling `MasterInterruptEnable` (`hcohci.c` 251) before it writes `OwnershipChangeRequest` (255) keeps the SMI an SMM driver waits for from being raised is for rdc-usb-core to read against the OHCI specification's ownership change and its `MasterInterruptEnable` (not read for this record); on QEMU the path was not taken.
- A transaction translator: QEMU's `usb-hub` is a full-speed hub, so no full- or low-speed device behind a high-speed hub; a low-speed device.
- xHCI; interrupts; any transfer but enumeration's and the hubs' status; class drivers.
- The PIT clock's invalid-clock rules and cross-checks, a program that reprograms channel 0, channel 0 in mode 3 (QEMU's SeaBIOS sets mode 2; mode 3 was read only in the model test), the case "Timing"; the PIT clock against the BIOS clock over ten minutes.
- The hand-back at a restart (task 1.3), Windows above the driver, MS-DOS 5.0, 7.x, 8.0, JEMMEX, QEMM, 386MAX, DEVLOAD, a small upper memory block, DOS extenders, A20 off at a call.
- How long the image's calls are against a machine's timer interrupt, since the figures are TCG's.

## Where the run files are

Each run's screens, screendumps, port `E9h` log, QEMU command line and `result.json` were kept outside the repository with the guests; the script that made them is `tests/dos-host/hostrun.py`.
