# Windows 2.03 stopping on xHCI with a USB mouse at boot, traced in QEMU

Issue 0004 (the roadmap's question 75, its option (c), "the cause traced first", adopted for the work): on QEMU's xHCI, Windows 2.03 stopped while it started when a USB keyboard and a USB mouse were present at boot and `RDCUDOS.SYS` was loaded. This record traces it. **The cause is found, and it is not in the driver and not in Windows:** it is how QEMU, without hardware virtualisation, enters SeaBIOS's system management code after the video memory at `A8000h` has been written, and it stops the same machine with no driver loaded. Nothing in the driver was changed. **Every reading here is an emulator reading, in QEMU, each configuration read once.** No roadmap task is ticked by it.

## What was built

| Item | As read |
|---|---|
| This repository | `dev` at `e2dfe2a`: `RDCUDOS.SYS` 22,160 bytes, SHA-256 `1d44c7fee1cd2d9029c52790364e0df0e91d4af2ae2250a34a067bdcde0acf46`; `RDCUCORE.BIN` 120,408 bytes, `08d6a9cbc634a05998c62853bf0d728460ea641e306beb60bd3dbd42d64829c4`; by `scripts\build.ps1 -Target src` |
| rdc-usb-core, rdc-usb-class-drivers | Commits `fdc97bdcba3fe4500d354361dd5d56aad4db9045` and `ada271b9e9dca5e0ba65d5416cb4d54ef0a67eba`, compiled unmodified from the sibling checkouts |
| The test script | `tests/dos-host/readrun.py --scenario win`, with what this reading added to it: `--trace` (one more of QEMU's trace events), `--qemu-arg` (one more argument for QEMU), `--hand-start` (the steps type `WIN` themselves) and the step `hmp` (a line for QEMU's monitor, its answer kept); and two test programs, `tests/dos-host/modeset.asm` (`MSET.COM`) and `tests/dos-host/mlog.asm` (`MLOG.COM`) |

QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), its SeaBIOS (1.17.0, https://gitlab.com/qemu-project/seabios, commit b52ca86e094d), on a Windows build host, TCG, `-machine pc,usb=off -cpu pentium -m 16 -vga std`. The guest is the one of `dos-host-windows-1-2.md`: MS-DOS 6.22 with Windows 2.03 as its Setup left it, `HIMEM.SYS`, `DOS=HIGH`, a `usb-kbd` and a `usb-mouse` on root ports of `qemu-xhci` and a `usb-storage` stick, all present at boot.

## Where the processor is when the machine stops

`WIN` typed at the prompt; the screen goes to one colour and stays. QEMU's monitor, `info registers`, six samples 0.7 s apart, and again later:

| What | As read |
|---|---|
| The mode | `SMM=1` in every sample: the processor is in system management mode and does not leave it |
| The code segment | `CS =a000 000a0000`, the instruction pointer anywhere between `0000h` and `FFFFh` (`CFA4h`, `493Eh`, `BE0Eh`, `4C34h`, `7CFEh`, `BD60h`), other registers the same in every sample |
| The registers | `EAX=000000b5 EBX=000f7d2d ECX=00001234`: the values SeaBIOS loads before it writes `B5h` to port `B2h` to have a 32-bit function of its own called from 16-bit code through system management mode (its `call32_smm`: the code at `F7D2Dh` is `mov eax, esi`, `call edi`, then `B5h`, `5678h` and port `B2h` again for the way back). They are unchanged, so no instruction of SeaBIOS's handler has run: its first is `mov ax, cs` |
| The interrupt controller | `pic0: irr=01 imr=b8 isr=01`: interrupt 0 in service, never ended. The machine stopped inside the timer interrupt |
| The memory at `A8000h`, where the handler starts | By the monitor's `x` (the processor's own view, in system management mode): `8c c8 ea 6e d0 00 f0`, SeaBIOS's `mov ax, cs` and `jmp F000:D06E`. By `xp` (the view outside that mode): the video memory, zeros in Windows' cleared graphics screen |
| The memory map | `info mtree -f`: in the address space `cpu-smm-0` the range `00000h` to `BFFFFh` is the machine's RAM; in `cpu-memory-0` the range `A0000h` to `BFFFFh` is `vga-lowmem` |
| The word at `0:1EB9h` | Changes from sample to sample: the processor runs `00 00` (`add [bx+si], al`, BX+SI being `1EB9h`) over and over, round the 64 KB of the segment |

So the processor entered system management mode at `A000:8000h` and is running the video memory's zeros there, not the handler that the same address holds in that mode.

## The last things before it

QEMU's log of interrupts (`log int` given to the monitor before `WIN` is typed), its trace of every write to a device's memory (`trace-event memory_region_ops_write on`) and its log of the code it translates in the range `A0000h` to `BFFFFh` (`log in_asm` with `-dfilter 0xa0000+0x20000`), in the one file with the times:

| Order | As read |
|---|---|
| Each timer tick before | `Servicing hardware INT=0x08`, then four entries to system management mode, each followed by its return: SeaBIOS's timer handler asks its 32-bit xHCI code for the keyboard's and for the mouse's interrupt pipe, in and out for each. This goes on after the driver has taken the controller, with the driver and without it: SeaBIOS still has both pipes |
| Windows sets the graphics mode | SeaBIOS's log: `set VGA mode 6`, `set VGA mode 10`. For mode `10h` the video BIOS clears `A0000h` to `AFFFFh`: 65,536 single-byte writes to `vga-lowmem`, in order, 4,096 to each page, the page at `A8000h` among them. No timer interrupt is served while it clears: with the trace on it takes 0.28 s, five ticks |
| The next thing after the write to `AFFFFh` | `Servicing hardware INT=0x08`; the write of `B5h` to port `B2h`; `SMM: enter` with `EIP=00007d2a`, `EBX=000f7d2d`, `ECX=00001234` |
| What QEMU then translates | `0x000a8000: 00 00 addb %al, (%bx, %si)`, `0x000a8002: 00 00`, and so on through the segment: the video memory, where the 68 entries before it in the log had each been followed by its return. No `SMM: after RSM` follows |

Read as: QEMU's translator reaches the page at `A8000h` by what it remembered from the write the clear made to it a moment before, as video memory, and entering system management mode from real mode does not make it forget. That is the reading of the trace, not of QEMU's source.

## It needs neither the driver nor Windows

The same trace with the same slowed clear:

| The machine | Windows 2.03 |
|---|---|
| The driver, a USB keyboard and a USB mouse at boot | stops, as above |
| No driver, a USB keyboard and a USB mouse at boot | stops the same way, in system management mode at `CS=a000` |
| The driver, a USB keyboard at boot, the mouse plugged in at the prompt | stops the same way |

So with the trace on, the two configurations that started in `dos-host-windows-1-2.md` stop too: whether the machine stops depends on whether a timer tick has come due by the end of the clear, and the trace makes the clear long enough that one always has.

Without any trace, a program that asks for the mode again and again in Windows' place: `MSET.COM` sets mode `10h` and then mode `03h` a hundred times, writing a letter to port `E9h` after each pair.

| The machine | `MSET` | Then `WIN` |
|---|---|---|
| No driver, `qemu-xhci`, a USB keyboard and a USB mouse at boot | stopped after 1 pair, in system management mode | - |
| The driver, the same | stopped after 5 pairs, the same way | - |
| The driver, `piix3-usb-uhci`, a USB keyboard and a USB mouse at boot | 100 pairs, `MSET DONE` | - |
| The driver, `qemu-xhci`, USB sticks only | 100 pairs | Windows 2.03 starts |
| The driver, `qemu-xhci`, a USB keyboard and a USB mouse at boot, QEMU started with `-machine smm=off` | 100 pairs | Windows 2.03 starts: the MS-DOS Executive, the drives `A C D E F`, the pointer drawn |
| No driver, the same, `-machine smm=off` | 100 pairs | Windows 2.03 starts |

With UHCI SeaBIOS polls its pipes in 16-bit code and enters no system management mode at a tick; with sticks only it has no pipe to poll; with `smm=off` it has no system management mode and switches the processor itself. In each of those the machine goes on. In the stopped runs the page at `A8000h` read `ff` outside system management mode (text mode again), and the processor went round between `A000:8000h` and the BIOS's handler for an invalid instruction.

## What the readings show

- **The cause is the emulator's.** The machine stops when QEMU, emulating the processor itself, enters SeaBIOS's system management handler at the first timer tick after a program had the video BIOS clear the graphics memory: it runs the video memory at `A8000h` in the handler's place. It needs SeaBIOS polling a USB keyboard or mouse it found on an xHCI at boot (which it does at every tick through system management mode) and a write to that page with no change of processor mode before the tick.
- **It is not the driver's, and not the mouse's.** The same machine stops without the driver, and with the driver when the mouse was plugged in later; a hundred mode sets stop it within the first few. Why Windows 2.03 stopped in each earlier reading with the driver and a mouse at boot, and started in each without, was not established: it is a matter of when the tick falls, and the driver's own work at each tick takes time out of every period.
- **What issue 0004 supposed is not it:** the call that enables the BIOS's pointing device, and anything Windows 2.03's mouse driver does, come after the mode is set; the machine has stopped before them.
- **Nothing is to be fixed in the driver.** It could only keep SeaBIOS from polling by not taking the controller. For readings of Windows 1 and 2 on QEMU's xHCI with a USB keyboard or mouse at boot, QEMU is started with `-machine smm=off` (`readrun.py --qemu-arg=-machine --qemu-arg=smm=off`).
- **Windows 1.04's black screen on xHCI with a USB keyboard and mouse,** with the driver and without it (`winusb-1.2-baseline.md`, finding 7), fits the same cause and was not read again here.

## The calls Windows 2.03's mouse driver makes

Read with `MLOG.COM`, a resident test program loaded at the prompt before `WIN`, which writes every INT 33h call and every INT 15h `C2h` call to port `E9h` with what came back, changing nothing; on `piix3-usb-uhci` with the mouse at boot, on `piix3-usb-uhci` with the mouse plugged in at the prompt, and on `qemu-xhci` with `-machine smm=off`. The same nine calls in each, once, as Windows starts, and none after them while Windows runs and the mice are moved:

| Call | Registers | Answer |
|---|---|---|
| INT 33h `14h` (exchange the event handler) | CX 0 (no event) | from the driver's provider, which does not know the function: unchanged |
| INT 33h `00h` (reset) | | `FFFFh`, two buttons: the provider's; this sets its mailbox flag |
| INT 15h `C205h` (initialise) | BH 3, the packet's size | AH 0 |
| INT 15h `C201h` (reset) | | AH 0 |
| INT 15h `C203h` (resolution) | BH 3 | AH 0 |
| INT 15h `C207h` (the handler's address) | ES:BX | AH 0 |
| INT 15h `C200h` (enable) | BH 1 | AH 0 |
| INT 15h `C206h` (scaling) | BH 1 | AH 0 |
| INT 15h `C202h` (sample rate) | BH 2 | AH 0 |

So Windows 2.03's mouse driver, as Setup installed it, silences and resets a DOS mouse driver through INT 33h and then takes the mouse from the BIOS's pointing device by a handler of its own; it never asks INT 33h for a position and sets no INT 33h event handler. The pictures were as before: the pointer did not move with the USB mouse in any of the three, and moved with the PS/2 mouse where SeaBIOS had found no USB mouse at boot (issue 0003).

## What was not read

- A machine, and another BIOS: whether a machine's BIOS polls a USB keyboard or mouse through system management mode after the driver has taken the controller is its own matter, and a processor does not run stale code at an entry to that mode.
- QEMU with hardware virtualisation, and another version of QEMU or SeaBIOS; QEMU's source for the entry.
- `nec-usb-xhci`, on which the first reading saw the same stop; Windows 1.04 on xHCI.
- How often the machine stops without the trace, as a count: one run each.

## The files

Each run's pictures, port `E9h` log, QEMU command line, traces, monitor answers, SeaBIOS log and `result.json` were kept outside the repository with the guests.
