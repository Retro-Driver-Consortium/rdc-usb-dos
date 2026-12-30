# 0060 - Built-in input in Windows 3.x 386 enhanced mode: RDCULAP.386

**Status:** design, agreed under D58: its independent review agreed with changes, which are in the text below; what the code and the guests showed since is told in the rows it changes. Slice S6 of record 0058 (sections 4, 6, 7, 9 and 11 there ask for it). Task 17.3. PS/2 first; the I2C part is section 15. No text of this record is a text for users.

**First rule:** the PC's own keyboard never dies, and the pad's port is never on without a named owner who reads it and a watch that turns it off. "Port" is the keyboard controller's aux port; "VKD" is Windows' keyboard VxD, which also serves the PS/2 pointing device.

## 1. What it rests on

- Record 0058; `RDCULAP.SYS` as slices S1 and S2 leave it; record 0010, sections 8 and 22.10 (`RDCUMOUS.DRV`, `RDCUENH.386`).
- rdc-winhid at `d20d0524`: `src/vxd/rdch386host.c`, `rdchid386.asm`, `s4*`, and its record 0010, "Slice 4 the PS/2 touch pad in enhanced mode". It ran there on Windows 3.0, 3.1 and 3.11 in an emulator.
- The Windows 3.1 DDK as Microsoft shipped it to developers: its sample source of VKD, and its texts (`DDAG31`, `VDAG31`). Facts of behaviour were taken from it, no code. Windows 3.0's VKD is taken to behave the same; the guest rows on 3.0 read that.

What VKD does, each with the file it was read in, and to be seen again in a guest where a row depends on it:

1. At `Device_Init`, with the keyboard held off by itself, it sets the pointing device up through the BIOS (INT 15h `C205h` to `C200h`: three-byte packets, 1:1, 8 counts a millimetre, 40 a second, reporting on), hooks INT 15h, and shares IRQ 12. From then on it answers `C2h` of every virtual machine by itself and writes nothing to the device again (`386/VKD/VAD.ASM`, `VAD_Device_Init`, `VAD_Int_15_Emulation`).
2. Its IRQ 12 handler reads port 60h only where the status shows a byte of the pad, and counts bytes in threes for as long as Windows runs. A byte too many or too few garbles its pointer until Windows ends (`VAD.ASM`, `VAD_INT`).
3. A virtual machine sees a controller VKD makes up. `A7h`, `A8h`, `D3h` and `D4h` written in one are thrown away. (`VAD.ASM`, `VAD_Write_Command`; `VKDIO.ASM`.) **So the DOS driver's watch can neither see nor stop the pad while Windows runs.**
4. It keeps up to 32 bytes for a virtual machine and hands one on for each simulated interrupt, so a packet can reach a mouse driver long after the pad sent it. A pad's reset does not touch its count of three (`VAD.ASM`, `VAD_Request_Int`, `VAD_BIOS_Far_Call`).
5. At `System_Exit` it resets the device through the BIOS and gives the BIOS handler of the System VM back; its IRQ 12 handler throws bytes away from then on. At `Sys_Critical_Exit` it sends `AEh` (`VAD.ASM`, `VAD_System_Exit`; `VKD.ASM`, `VKD_Sys_Crit_Exit`).

## 2. Who has the port

| State | Port | Who reads the pad, and how it speaks | Watch |
|---|---|---|---|
| **D**, DOS | on | `RDCULAP.SYS`, the pad's own protocol | the DOS driver's tick |
| **C**, closed | off, until a BIOS call turns it on | nobody; a plain mouse, reset and silent | the DOS driver's tick, with section 8's question |
| **V**, VKD | on | VKD, a plain mouse, as on a PC without this driver | the VxD's, where it is loaded; else none, as on a PC without this driver |
| **X**, the VxD | on | `RDCULAP.386`, the pad's own protocol | the VxD's |
| **R**, between | off, or on inside one step of ours | the VxD, which has the claim on IRQ 12 and decodes nothing | the VxD's |
| **O**, off | off | the same; the pad is to be given back | the VxD's, which keeps it off |

`AEh` is owed by whoever wrote to the controller last, in every state, and is sent again at each tick until it is taken (record 0058, section 9, "One owner"). The VxD has a debt of its own by the same rule.

## 3. The transitions

| What happens | From, to | How |
|---|---|---|
| INT 2Fh `1605h`, enhanced | D to C | The chain is asked first, then the pad is reset and the port turned off (`kbk_close`). As S1. A refusal below leaves D untouched |
| VKD's `Device_Init` | C to V | VKD's BIOS calls pass our INT 15h (S1's closed state) and turn the port on. The BIOS sets the controller's aux interrupt bit |
| A BIOS that serves VKD's calls with a USB mouse | C, called V | The port stays off and VKD waits for bytes that never come. The VxD takes the pad as from V. Without the VxD, no pointer from the pad, as without the driver |
| A PC whose BIOS call fails there | C stays | No pointer from the pad in Windows, as without the driver. Not taken by the VxD (it shares with VKD or does nothing) |
| No VxD: `/NOVXD`, no file, no pad for it (section 4), Windows did not load it | V stays | Nothing of ours runs |
| The VxD's `Device_Init` cannot get its hooks | V stays | It returns success, does nothing more and answers registrations with a refusal. A VxD that returns an error could stop Windows' start |
| `Init_Complete`: the conditions of section 4 fail | V stays | The same, with the watch where the port is VKD's |
| `RDCUMOUS.DRV` registers | V to X | Section 5 |
| A key is there as a step begins | V, R or O stays | "Not begun" is a result of its own, apart from "failed": nothing was sent to the pad, and the step is asked again at the next look |
| Setting the pad up fails | R to O | Section 6 |
| The pad loses its protocol, resets itself, or APM says resume | X to R, set up again | On failure O |
| The watch finds a byte nobody takes | X to R, V to O | Port off for a second, then set up again or given back; the third time within a minute it stays O until Windows ends |
| `RDCUMOUS.DRV`'s Disable; no timer and no event can be had | X or R to O, and to V | Section 6 |
| `Sys_VM_Terminate` | X or R to O, and to V | Section 6, tried for half a second; then the port stays off |
| `System_Exit` without it (a crash), ours before VKD | the same | |
| `System_Exit` without it, VKD before ours | X to O, C or V | VKD's reset by the BIOS comes first. Our give-back resets the pad again after it, and where it does not get through the port is off. Our claim is not ended at VKD's call: DOS's own opening (`1606h` or section 7) resets the pad whatever it finds |
| `Sys_Critical_Exit` | any to C | `A7h`, `AEh`, no more: from here nobody reads the pad until DOS has it again |
| `1606h` | V, C or O to D | `kbk_open`: port off, a waiting byte dropped, the pad set up. The DOS driver's own bookkeeping starts afresh: nothing it saw during Windows counts |
| A `1605h` handler above ours refuses Windows after ours agreed | C to D | Windows itself sends `1606h` after a refusal (`DDAG31`, Interrupt 2Fh function `1605h`) |
| Windows ends without `1606h` | V or C to D | Section 7 |
| Windows is started again before section 7 has seen that | V or C stays | The pad was given back at the first `1605h` and nothing is given back twice; the VxD is offered as the first time |
| APM says resume | D | `RDCULAP.SYS` sets the pad up again itself, at a later tick, and tries again where the controller is busy. It waits for the owner's leave only where `rdc-platform-drivers`' DOS module is resident and a program with the BIOS's pointing device is there. Not run in a guest |
| The same | X | The VxD hears it from VMM (Windows 3.1) and sets the pad up again. Windows 3.0 has no such message; there section 8's signs of a lost pad have to do. Not run in a guest |
| SMBus takes the pad (S7) | X to X | The PS/2 side is off (`A7h`) before the first SMBus command; the watch goes on; the way back is a reset on PS/2, then X, V or O as above. Until S7 the no-SMBus bit is forced |

Not one of these waits for another program, and none reads or replays a byte of the keyboard.

## 4. When the VxD is offered, and when it takes the port

The DOS driver puts `RDCULAP.386` into the startup list at `1605h` only where the file was found beside it, without `/NOVXD`, **and where the VxD has something to do**: the core named the pad as one the VxD can read (a Synaptics pad of the new format, without `/NOENHTP`), or an I2C device is served. Every other PC loads nothing in Windows. Windows 3.0's limits on loaded objects are so met only by those who gain.

An I2C device is served, for this, where the DOS module's slot is filled and the module has told of a device in it, or a keyboard on I2C is typed there (section 16). The VxD takes the port only where all hold, else V stays: the DOS driver's block has the mark of this interface's version (`LV01`); it says the pad was ours at `1605h`; no `PLAT.386` or `WINUSB.386` with input is there (asked at `Init_Complete` for a V86 entry, and `WINUSB.386` again as `RDCUMOUS.DRV` registers for a protected mode one, which it has alone); IRQ 12 is virtualized and VKD answers `C206h`; the share of IRQ 12, the INT 15h hook and the idle callback were given; the timer chip's clock runs.

## 5. Taking the port (V to X)

- Asked for by `RDCUMOUS.DRV`, done in the VxD's timeout, never in the call. A timeout runs in whichever machine is current, and is not held back by a critical section or by a session that does not let the System VM run, as an event of the System VM would be; the watch may not wait for those. The steps touch no memory of any machine. What goes to the mouse driver does wait for an event of the System VM.
- **Only between two packets of VKD's:** our share of IRQ 12, entered before VKD's, counts the bytes that pass to it. No byte waits, and the count is the same as at the look before, at least 10 ms of VMM's time ago (a packet's bytes are 5 ms apart at most, packets 25 ms). No such moment in 200 looks: V stays. How far VKD is in its packet is taken for 0 at the first such pause after our share of IRQ 12 begins, which is looked for every 10 ms from the start, and only counted after that, so a pad that stands still inside a packet does not shift VKD's count (section 6, 3 fills the packet up). The owner changes with interrupts off at such a moment, so no `A7h` is sent first, though record 0058, section 7 asks for one at each change.
- **Not where a key waits** in the controller, nor where one comes on the wire within 2 ms of `ADh`: `AEh`, and a later look.
- rdc-winhid's controller layer runs with the host option S1 made (`kbc_no_capture`): it reads no byte of the keyboard, sends no `20h` and writes no command byte. `ADh`, and `A8h`, `A7h`, `D4h` with its byte are all it writes. The aux interrupt bit is set already: at `1605h` the DOS driver leaves it on where it offers the VxD, and else it is put back as found. That is needed: a BIOS that found a USB mouse at power-on serves VKD's calls with that mouse and leaves the bit clear (SeaBIOS; seen in a guest). Where it is clear all the same, no IRQ 12 comes, and the watch finds the first byte.
- **No long time with interrupts off.** A wait for the pad's answer that has lasted a millisecond sends `AEh`, lets the pending interrupts in, and goes on (S1's "Long waits"), never between a command and its data byte (a controller that has stood still for 20 ms after `D4h` is the exception; the keyboard's interrupt stays masked in that window, since its handler could write the byte the pad would then get), and never with a byte of the pad waiting, which VKD's IRQ 1 handler would take for a key. IRQ 12 is ended by our handler meanwhile and read by nobody but the waiting code; keys reach VKD.
- **This amends record 0058, section 7,** "no wait of ours holds events for the second a reset takes": a take, a set-up again and a give-back each stay in one event of VMM's, with interrupts let in. Timeouts and events of others, `RDCUENH.386`'s poll among them, wait as long: about half a second with the pads read, 1.1 seconds at most where a pad does not answer its reset. It happens as Windows starts and ends, and when a pad has lost its set-up. A DOS session, full screen or not, is no such moment: Windows does not call the mouse driver's Disable or Enable there (seen in guests of 3.0, 3.1 and 3.11). In those guests a take was 0.43 to 0.55 seconds and a give-back 0.31 to 0.33. Splitting it would need a change of the device code for every pad family.
- The clock for the short waits is the timer chip's channel 0, read by the read-back command with interrupts off, with VTD's divisor whatever it is: a reload between two readings counts only what was left before it, so a wait can only be longer than asked, and a chip that stands still ends the wait by a count of reads. No time stamp counter is used.

## 6. Giving it back (O to V)

First the decoding ends, and every button this driver holds is let go, in Windows and in the DOS session that has the mouse. That is so at every way out of X. Then, as one step with interrupts let in as above, and again at the next look where it was not begun:

1. The pad is reset, and `AAh 00h` seen. Without it: `A7h`, O, tried again once a second. **The port is VKD's only after that answer.**
2. VKD's set-up again: `E6h`; `E8h` 3; `F3h` 40. A command that gets no answer sends the pad back to 1, since a late `FAh` would be counted by VKD.
3. Where the count of bytes passed to VKD does not stand at a multiple of three (the watch took one), the answers to one or two `E6h` are let through to VKD, which completes its packet; the keyboard is held off and its interrupt masked meanwhile, since VKD's IRQ 1 handler reads port 60h without a look at whose byte waits. Where they do not pass, O.
4. `ADh`, and two milliseconds without a byte of the keyboard: a key in the output buffer would keep the pad's answer out. Then `F4h`, with interrupts off to its answer, 30 ms at most; the claim ends in the same stretch, so the first byte of the first packet is VKD's. Only a controller that stands still lets interrupts in there, since it has passed no `F4h` on.

An IRQ 12 with no byte of the pad waiting is ended by our handler in V too and reaches nobody below, as record 0058, section 9 has it for DOS.

## 7. Windows that ended without a word

`1606h` may never come after a crash. While it has handed over, the DOS driver asks at DOS's idle call (INT 28h), once a second at most, whether 386 enhanced mode runs (INT 2Fh `1600h`, answered 0 or 80h by DOS alone). Two such answers at least a second apart, **with a program running (its PSP) that is not the one that sent `1605h`**, and it does what `1606h` does. So Windows' own loader, waiting for a key at a message of its own, is not taken for the DOS prompt, and in a virtual machine VMM answers 3.

## 8. The VxD's watch

A timeout of VMM of 10 ms while X, 50 ms otherwise, from `Init_Complete` to the end, armed again at its own head; where VMM gives none, X is given up, and the System VM's idle callback asks again and makes the look itself. In each:

1. an owed `AEh`, then an owed `A7h`, is written where the input buffer is free;
2. a byte of the pad in the output buffer that is there at two looks at least 55 ms apart, with no byte taken between, has no reader (our handler and VKD's run at the interrupt, before any timeout). In V the time is half a second, as S1's for a reader that is not ours. Then `A7h`, the byte is read and dropped, the buttons are let go, and section 3's row follows. Section 6, 3 puts VKD's count right.

**The DOS driver's watch goes on, and asks before it acts.** While it has handed over, a byte's deadline that ends, or a debt to be paid, is preceded by one INT 2Fh `1600h`. Where enhanced mode runs, what it sees is the controller VKD makes up (section 1, 3): it does nothing, counts nothing, and keeps the debt as owed, since VKD would throw the `A7h` away. Where it does not, it acts as ever. Today it could stand down for DOS by three packets a virtual machine was slow to take. The VxD reads a debt left at `1605h` from the shared block and owes it itself.

A Windows that hangs with interrupts off is outside the rule, as in record 0058, section 9.

## 9. The mouse driver, and the interface (ABI 1)

`RDCUMOUS.DRV` finds the entry by INT 2Fh `1684h`, `BX=6D42h`, after `RDCUENH.386`'s, and keeps it.

| Call, by the protected mode entry, System VM only | Answer |
|---|---|
| `AX=0` | `AX` the version (0100h), `BX=1` this ABI, carry clear |
| `AX=1`, `BX=4D50h`, `CX:DX` the callback | `AX=1`: noted; the callback says what comes of it, also where a give-back is still under way. `AX=0`: I2C alone is served, from now. `AX=FFFFh`: refused, nothing is kept |
| `AX=2` | `AX=0`: done in the call: the callback is not called again; the port is VKD's when it returns, or the give-back goes on by the timeout |

`AX=1` is also the answer where the pad is asked for and an I2C device is served already. The callback runs in protected mode in the System VM, nested, one at a time, with the registers record 0010, section 8.2 has for `RDCUENH.386`'s: `AX`, `BX` motion or place, `CL` every button this VxD holds, `CH` those of them that are the pad's, `DX` wheel, `SI` tilt, and in `DI`: 0 motion, 1 a place, with 8 added while the port is ours; **2** the start's result (`BX` bit 0: the port is ours); **4** the port was given back. The callback stays registered after a refusal of the pad or a give-back, until `AX=2`.

**The BIOS route of record 0010, section 8.4 is not dropped.** Record 0058 asked for it to be dropped while the VxD has the device. VKD answers those calls without touching the device and gets no byte while X, so the route is silent by itself, and works again after X to V, whatever became of the VxD. Up to ten packets VKD still had in hand can come after `DI` 2; the driver leaves out eleven of them there, or those until `DI` 4. Each byte goes to one handler. What is left to do is the buttons, and a packet VKD still had in hand as the port was taken (section 1, 4). `RDCUMOUS.DRV` keeps this source's buttons apart, beside the PS/2 route's and the USB mice's, and only one of the two routes of the pad is ever believed: each report with `DI` bit 3 lets go what the PS/2 route holds, each packet of the PS/2 route lets go what `CH` last named, and so do `DI` 2 and 4.

A refusal is not asked again until the next Enable; that is at Windows' next start.

## 10. DOS sessions

`VMD_Get_Mouse_Owner` names the machine a report goes to. For the System VM: the callback. For another:

1. **It has a BIOS handler** (a DOS mouse driver): the VxD's INT 15h hook, entered before VKD's, notes each machine's handler and enable and passes the call on. The report goes to it as three-byte packets, as the BIOS makes them. Arriving code.
2. **It has none, and `RDCUDOS.SYS` serves INT 33h** (`RDCUENH.386` is there, seen by its protected mode entry as `RDCUMOUS.DRV` registers)**:** the report goes into the mouse block of `RDCUDOS.SYS` (record 0007's public block), as `RDCUENH.386` puts a USB mouse's there, in the same event context, so the two never interrupt each other. Motion is added; this source's button bits are set and cleared by its own edges only. The provider answers in Windows only while `RDCUENH.386` runs (record 0010, section 8.3): without it there is no INT 33h in a DOS session, for USB and for the pad.
3. **Neither:** nothing.

The machine that loses the mouse is told that the buttons are up.

A limit: with a button held on the pad and the USB mouse moved in the same DOS session, the button may show as let go until the pad's next report.

## 11. What arrives, and what changes in it

Into `src/builtin/vxd`: the entry and service wrappers (`rdchid386.asm`), the DOS sessions' feed (`s4dos.c`), the stand-in for the families left out (`s4pads.c`), and from the host (`rdch386host.c`) its packet queue, the call of the mouse driver, the look for other owners and the lost pad's signs. Its state machine is written new, as sections 2 to 8 have it, and `s4owner.c` waits for S7. Each in `docs/legal-provenance.md` with its blob. Changed:

- everything that saves, queues or replays bytes of the keyboard goes; so does the saved command byte;
- the settings gate, the calibration and PM diagnostics calls do not arrive in this slice;
- `RDTSC` and the DOS driver's rate go, the timer chip comes in; the C runtime goes, `rdcuar32.asm` comes in, and the map is held to no library module;
- the watch of section 8, the debt of `AEh` and the interrupts let in are new.

Device code comes from the pin (`src/dos/winhid.commit`); no change of the pin is needed. Families: Synaptics alone; every other pad stays V, a plain mouse. That is a limit of 0.1.1.0 to be said to users (DRAFT for S10: "In Windows 3.x 386 enhanced mode, gestures work on Synaptics touch pads. Other built-in pads work there as a plain mouse.").

**New assembly (D43).** In `src/builtin/vxd/rdculave.asm`, NASM: the DDB (device `6D42h`, name `RDCULAP `, init order `A0000001h`, after VKD and VMD), the control entry that clears the image's zero data at `Sys_Critical_Init`, thunks and service wrappers as they arrive, and one routine written new, which lets the pending interrupts in (`STI`, two `NOP`, `CLI`).

## 12. Memory

Target of record 0058: 160 KB for the VxD and its data. Both images' objects are read by the build, and the least memory by the guest rows at 4, 8 and 16 MB. The VxD allocates only a slice of each VM's control block. Without it (no memory, refused) V stands.

## 13. Tests

Host, on a model of the controller, VPICD, VKD and VMM, each case failing on an altered copy: every row of section 3; every write of a take and of a give-back followed by a controller that takes no more, for 0.3 s and for ever; a key and its release typed at each step, each reaching VKD once and in order; a packet cut at each byte by the take; VKD's count of three after every give-back; a key at each begin of a give-back; the watch dropping byte 1, 2 or 3 of VKD's packet, and VKD's count after it; an answer that comes after 40 ms; a packet VKD delivers after `DI` 2; Enable during a give-back; the clock with divisors of 1, 10 and 55 ms, in modes 2 and 3, and standing still; no timeout, no event; the longest time with interrupts off. `RDCUMOUS.DRV` in the interpreter of `tests/dos-host/mousrdr.py`: the registration, each answer, buttons of three sources, DI 2 and 4. The DOS driver: the offer's conditions, the watch's question, a debt kept, section 7 with and without Windows, a loader that waits for a key, and a Windows that ended into a program that never idles.

Guests: Windows 3.0, 3.1 and 3.11 in enhanced mode, with and without `RDCUDOS.SYS`: motion, tap, buttons, two-finger scroll, the keyboard typed at throughout; a DOS session, full screen and in a window; Windows ended and started again, the pad read in DOS between; `/NOVXD`; a processor without a time stamp counter; Windows ended by force, without `1606h`; the keyboard typed at after each change of owner; the longest event of section 5's amendment measured at Windows' start and end and at both ends of a full-screen DOS session, with a USB stick copying under `RDCUENH.386`; both orders in `SYSTEM.INI`; a plain mouse in the pad's place; 4, 8 and 16 MB.

## 14. What a review of the code changed

An independent review of the PS/2 part named twelve points of high weight. Changed after it: no window for the keyboard's interrupt while a byte of the pad or the data of `D4h` is due; the look made by the idle callback where there is no timeout; the port off at every critical exit; VKD's place in its packet kept through a pause; packets from before the take left out by `RDCUMOUS.DRV`; a session's button let go without a further report; the public block of `RDCUDOS.SYS` checked as a whole. Left as it is, with the reason:

- *A protected mode DOS program's own BIOS handler* would be called as a real mode one. The hook is of the V86 chain alone; such a program's call is answered by VKD's protected mode hook and never reaches it (read in the DDK's sample, not run).
- *The BIOS that fails `C200h` or `C207h` at Disable* keeps a handler that goes. Windows' own driver has the same, and nothing else can be asked.
- *The steps run in a timeout, not in an event of the System VM*: section 5 says why.

Two later reviews of the merged state named more. Changed after them: the keyboard's interrupt is let into a step only with a byte of its own waiting, decided by one look at the status; the timeout there is stays until another is had; the idle callback asks again for an event that was not to be had; a session's event is forgotten as it begins, so that a session that ends inside it cancels nothing; a new handler of a session gets nothing of the old one's; no mouse block inside the USB driver's header; a `WINUSB.386` found late, by its protected mode entry, ends every look at the port, which is turned on again (`A8h`) where the watch had turned it off; where a take leaves the pad reset and not taken, a report lets every button go; a word about a port that Windows has again drops no packet and lets go of no button. Left as it is, with the reason:

- *A controller that takes no command at the critical exit* leaves an `A7h` or `AEh` unsent. The steps wait 20 ms for it; one that stands still for longer has no driver that could help, and DOS's own opening of the port writes `AEh` again.
- *The mouse block and the DOS driver's block* are believed as far as their marks and layout numbers go: both are this repository's, loaded before Windows and the same memory for every machine.
- *IRQ 12 without a byte of the pad* is ended here and not passed on. The line belongs to the PS/2 port of the PC and is not shared with a PCI device while that port is in use.
- *The drain at `1605h`* gives up after 250 ms with a release still waiting; a controller that takes no byte for so long has no way to bring it later either.
- *A PC whose VMM gives no more timeouts* has the watch in the idle callback alone, which waits until no machine works. The pad is given back before that, and Windows' own mouse is then as it is without this driver.
- *A controller that stands still with a byte of the pad in it, while the port is given back to another driver found late,* gets no interrupt let in until it goes on: the pad's interrupt would come before the keyboard's. Interrupts are then off for as long as it stands, at most the 2 seconds after which the step gives up, and a key pressed meanwhile waits. Only the model shows it, at one place, with a controller made to stand for 60 ms and more; the driver before the reviews does the same there. The model's sweep names this case as the known limit and fails where the same comes in any other.
- *A pad that resets itself while Windows' own mouse driver has it* leaves VKD's count of three out of step: VKD takes the reset's two bytes for motion, as it does without this driver. The model does not judge VKD's packets after such a reset.
- *A program that never idles after a Windows that crashed* keeps the pad handed over until DOS idles once.

## 15. HID over I2C

The bus, the interrupt line and the devices' names come from `rdc-platform-drivers`' `PLAT.386`, which its DOS driver `PLATDRV.SYS` offers to Windows. This VxD is a client of its bus interface, version 1. No controller, no GPIO and no ACPI table is touched here.

- **When.** `PLAT.386` has answered with the bus among its capabilities, without input of its own and without the I2C client of its own tree; `/NOI2C` is not given. It stands beside the PS/2 part and does not depend on it: either is served alone.
- **The device code** is rdc-winhid's `i2c.c` as `RDCULAPI.MOD` builds it: a device is asked what it is before its power is set or it is reset, since firmware may be typing a keyboard there (record 0061). A device that can send letters is left as it is, unless section 16 applies.
- **Where the calls are made.** `PLAT.386` may be called in the System VM alone, not from an interrupt. So the poll is made in this VxD's event of the System VM, asked for at each timeout of 10 ms, and not in the timeout itself; section 16 has two exceptions for a keyboard. A session that keeps the System VM from running for long keeps the I2C pad still for as long; the PS/2 pad's watch does not wait for it.
- **The owners' notices** (attach, detach, suspend, resume, shutdown) come when `PLAT.386` likes. One that takes a bus away fences every transfer at once and is applied at the next poll, in order. More than 31 in one interval end the service.
- **Reports.** They go the way of the pad's: the same queue, the same call of `RDCUMOUS.DRV`, the same routes into a DOS session. `CL` holds every button of this VxD's, `CH` the PS/2 pad's; `DI` bit 3 is set in the PS/2 pad's reports alone, since only those silence the BIOS's route. A registration with no pad on the port is answered with `AX=0`. A message about the port lets every button go in `RDCUMOUS.DRV`; an I2C button still held is told again behind it.
- **The end.** At `Sys_VM_Terminate` the service closes and the devices are given back in the same message, else at `System_Exit`, both before `PLAT.386`'s own turn. In DOS `PLATDRV.SYS` and the module start them again at `1606h`.
- **Limits.** After a Windows that ended without `1606h`, an I2C device, a keyboard too, stays still in DOS until the next start: `PLATDRV.SYS` learns of the end by that call alone. A touch screen is a plain absolute pointer without calibration until slice S9.

Memory: the image takes 132 KB in Windows, 16 KB of them the I2C client's own pool, within the 160 KB of record 0058.

Tests: `lapvxd.py` has the two pads together and the I2C pad alone on its model, and `lapvxi.c` the client between a made-up bus and a made-up device part, with altered copies. In guests: Windows 3.0 and 3.1, the I2C pad beside a plain PS/2 mouse and beside the Synaptics pad, a DOS session, Windows started twice, DOS afterwards.

## 16. A keyboard on I2C

`RDCULAP.SYS` types such a keyboard where the user asks for it with `/I2CKBD` (record 0061) and says so with a bit in its control block. With that bit `RDCULAP.386` is offered to Windows also where there is no pad, and takes the keyboard; without it, it leaves such a device alone.

- **The keys** come from the device code whole, as set 1, and go to VKD by `VKD_Force_Keys` through the queue `RDCUENH.386` uses for USB keyboards (`src/win386/rdcuvkbd.c`, record 0010, section 7). So VKD's own keys, the machine with the focus and the DOS sessions get them as they get the PC's keyboard. A press is taken only where its release has room too; what is refused the device code offers again. The bytes of one key follow each other in one event. Whether a byte of the PC's own keyboard comes between them is VKD's order and is not looked at.
- **VKD's message.** On Ctrl+Alt+Del VKD shows Windows' message out of the very call that gave it Del, and waits there for a key. No event of the System VM comes before that call ends, so the keyboard would be dead with nothing else to answer the message. This VxD's timeout still runs: while such a call has not come back, it reads the devices and passes the keys on itself, whichever machine runs: the System VM may be stopped in that call, as at the next point's question. Where the message ends the very machine in which VKD was called, the call may not come back; it is forgotten as that machine ends.
- **DOS's "Abort, Retry, Fail?"** The machine that shows it has VMM's critical section and waits for a key, and the event above is held back until that section is free. So where that event has been asked for and has not come for 30 ms, the timeout reads the devices and hands the keys to VKD, in whichever machine runs, as the PS/2 keyboard's interrupt would. An event of the System VM above the section's boost was tried: Ctrl+Alt+Del at the question then waited for the section inside VKD, and with it the System VM. A pad's reports wait, and so do a device that is not set up yet and the lock lights.
- **Lights and repeat.** The lock lights are those of the machine with the focus, from its BIOS word. The repeat is a PC's first setting, 500 ms and 30 a second: VKD tells nobody what Windows sets on the keyboard itself.
- **The end.** At `Sys_VM_Terminate` the devices are given back, which lets every key go; the releases go to VKD at once, and the BIOS's words for Shift, Ctrl and Alt are cleared where a release of theirs was among them. After a suspend the devices are set up again; record 0061 names a limit for a pad without `/I2CKBD`.
- **No keyboard.** `RDCULAP.SYS` refuses the start of enhanced mode where this VxD is not offered and no other keyboard has typed (record 0061). This VxD does not stop Windows itself when it finds no bus later: `/NOVXD` on `PLATDRV.SYS`'s line, or a `PLAT.386` that does not answer, leave a PC with no other keyboard without one.
- **Limits.** The first set-up of a device waits for the end of its reset inside one event, about a second at most for each; nothing else of this VxD runs meanwhile, the watch of the PS/2 port among it. After a critical exit that no `System_Exit` came before, a Shift, Ctrl or Alt held on the I2C keyboard may stay down in the BIOS's words. More than 31 notices of `PLAT.386`'s that wait at once end the I2C service until Windows starts again. A key held on two I2C keyboards goes up with the first release.

Tests: `lapvxy.c` has the keys between made-up device code and a made-up VKD, `lapvxd.c` the timeout while VKD waits or the event is held back, both with altered copies. `lapvxi.c` has the timeout's read. In guests, Windows 3.0 and 3.1, with every key typed on the I2C keyboard: `enh.py --keyboard all`, and with `--dos-error` DOS's question about an empty drive answered in a session, on 3.1 after Ctrl+Alt+Del at it too, and with `--dos-error end` the session ended there by Enter. No row has a suspend, or a device that fails.
