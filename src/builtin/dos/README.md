# src/builtin/dos: the DOS driver for built-in devices

`RDCULAP.SYS` (the loader, 16-bit) and `RDCULAP.BIN` (its 32-bit core), by design record 0058. Both and `RDCULAPI.MOD` carry the package mark of `rdculapm.inc`; the loader refuses an image, or an I2C module beside it, of another build (record 0058, section 3).

## Beside RDCUDOS.SYS

`rdculapx.inc`, resident: `lap_entry`, the far entry `RDCUDOS.SYS` calls once at its INIT through this driver's device header (the mark `LP01` at offset 18, the entry's far address at 22), and `ux_tick`, called at the end of the timer, idle and IRQ 12 handlers: the pointer's reports by INT 2Fh, and a USB mouse's packets for a client of the BIOS's pointing device. Record 0058, section 6, has the answers and what each means. The core knows of it by two flags of the control block: `CBF_PEER`, the pointer goes by the mailbox where no BIOS client is, and `CBF_NOPORT`, no pad is taken any more. Loaded after `RDCUDOS.SYS` this driver refuses to load.

`rdculapq.inc`, resident: whether IRQ 12 still comes to `int74` under another program's handler that says nothing of itself. `cp_byte` proves it at `int74`'s entry, `cp_tick` watches the vector and the time, `cp_after` asks the pad where the core allows it (`aq_ask`), `cp_settle` ends an open question before a program's BIOS call. The core reads the outcome in `aq_chain` (`aux_chain` in `rdculapd.c`). Record 0058, section 6.

`rdculapy.inc`, resident only with `/I2CKBD`: the keys of an I2C keyboard on their way to the keyboard controller, INT 16h, and the bytes INT 15h `4Fh` shows. It is the last part in memory; without the switch INIT gives it back to DOS, and the places that call it (`KY_PLACE` in `rdculap.asm`) stay empty. `rdculapz.inc`, INIT only, fills them and compares the BIOS's mark. `rdculapy.c`, in the core: from the event ring to the queue, and the let-go where the PC types the keyboard itself. Design record 0061.

`DEVICE=...RDCULAP.SYS` stands below the memory manager's line: a memory manager loaded after it leaves the driver unable to run; where the pad is in its own protocol it then stands down and says so.

## The keyboard controller's interface

The controller transaction, the watch and the stand-down (record 0058, sections 6 and 9) are files of their own. The loader and the core reach them through the calls below and nothing else.

| File | Holds |
|---|---|
| `rdculapk.inc` | NASM, `bits 16`, resident: included before the resident end |
| `rdculapj.inc` | NASM, `bits 16`, INIT only: included after the resident end |
| `rdculapk.c`, `rdculapk.h` | C, 32-bit, linked into the core |
| `rdculapo.h` | included before rdc-winhid's `kbc.c`: its port writes go through `kbk_outb`, which marks the block first |

### Loader, resident

Near calls. CS is the driver's segment, DS and ES are anything. Every register and the interrupt flag are kept, except what is named as a result.

| Call | From | Does |
|---|---|---|
| `kbw_tick` | INT 08h, after the old handler and before every guard | the watch, an owed `AEh`, the port put on again after a trip; it owes an `AEh` where the controller stands still |
| `kbw_key` | INT 09h, after the old handler and before the queue's drain | owes an `AEh` where the controller has not taken what the BIOS left in 0.2 ms |
| `kbw_irq12` | the head of the IRQ 12 handler, before every other branch | CF=1: the interrupt is ended, the handler returns at once. CF=0, ZF=0: it goes on with its reader. CF=0, ZF=1: it chains to the handler it replaced |
| `kbw_pass` | the head of the INT 15h `C2h` handling | CF=1: the call goes to what the driver replaced |
| `kbw_taken` | after each byte of the pad the loader reads from port 60h | the watch's progress count |
| `kbw_enter`, `kbw_leave` | around each call into the core (inside `callcore`), both with interrupts off and none let in between the core's return and `kbw_leave` | a marked step: a reader is at work. `kbw_leave` sends `AEh`, and `A7h` again where the port must stay off, after a call that wrote to the controller |
| `kbk_write` | the queue drain: AH = `D2h`, `D3h` or `D4h`, AL = the data byte | one pass under section 6's rule, called with interrupts off and both buffers empty. CF=1: not written, the entry stays queued. A `D3h` or `D4h` byte is dropped with CF=0 while the port must stay off |
| `kbk_open` | the start, and before the core takes the pad again (1606h, APM resume): BL = 1 to set the aux interrupt bit | the transaction of section 6. CF=1: nothing taken. CF=0: AL = the command byte as it now stands, IRQ 12 masked, the keyboard on or its `AEh` owed |
| `kbk_close` | a start that fails, 1605h: CL = 1 to leave the aux port on: only where the pad has answered its reset and is silent. The loader passes 0; the module knows of a silent pad by `kbk_pad_silent` | the aux interrupt bit and IRQ 12's mask as found, `AEh` |
| `kbk_standdown` | the core reports it cannot go on | section 6's steps 1 and 2 |

### Loader, INIT only

| Call | Does |
|---|---|
| `kbi_start` | starts the 10 s budget and sees that the controller takes commands. CF=1: nothing may be taken; the line to print is the module's |
| `kbi_end` | AL = 0 started, 1 failed. CF=1: an `AEh` is still owed (also one owed since `kbi_start` found the controller busy), or a failed start leaves the port off, so the driver stays loaded for its watch (INT 08h and 09h, INT 74h where the port was opened, and INT 19h, which takes them back) |

The 10 s budget is counted by `kbw_tick`, so INT 08h is hooked before `kbi_start`. With `/NOKBC`, `/NOPS2` or `/NOTP` neither `kbi_start` nor `kbk_open` is called.

The module owns no interrupt vector: the loader hooks INT 08h and IRQ 12 and calls in.

### Core

The loader passes one value in `core_params`: the linear address of the module's shared block `kbk_shared` (defined in `rdculapk.inc`, laid out in `rdculapk.h`, 6 bytes); the command byte is in that block. Beside it the loader passes the linear addresses of its count of IRQ0s, of IRQ 12's mask bit as it was before the last `kbk_open` (the core puts it back where it does not take the pad) and of a byte the core sets when the pad does not come back (the loader then calls `kbk_standdown`).

| Call | From | Does |
|---|---|---|
| `void kbk_core_init(u32 shared_lin)` | `ent_init`, before the first controller transaction | sets `kbc_no_capture` and `kbc_host_ccb` |
| `int kbk_may_take(void)` | before every step that turns the aux port on or resets the pad | 0: stood down, within a second of a trip, or the start's budget is spent |
| `void kbk_taken(void)` | after each byte of the pad the core takes from `kbc.c`, replies included | the watch's progress count |
| `int kbk_stood_down(void)` | the poll | nonzero: the core lets held buttons go and does no more on the port |
| `void kbk_pad_silent(void)` | a failed setup that leaves the pad reset and silent | `kbk_close` may leave the port on |

### Long waits

A call into the core runs with interrupts off. A wait for the pad's answer that has made it last a millisecond leaves the image (`core_yield`, `rdculape.asm`); `callcore` calls `kbw_leave`, lets the pending interrupts in with IRQ 12 masked, calls `kbw_enter` and calls the image again, which goes on where it was. The image stays marked busy meanwhile. A wheel types no arrow keys: two writes each, an E0 code cannot be kept whole beside the PC's keyboard.

### Time

`rdculapt.inc` (NASM, resident, reentrant, keeps no memory of its own but the mode of the timer's channel 0): `clk_begin` sets BX and EDX = 0; `clk_step` adds to EDX the input clocks (1193 a millisecond) passed since BX was last read and updates BX. Call it at least every 25 ms. Channel 0 is taken at its BIOS divisor, 65536. The 10 s budget, which outlasts that, is counted with interrupts on between its steps.

## Touch screens and their calibration

Design record 0062. An I2C screen is served by `RDCULAPI.MOD` with rdc-winhid's touch engine, a serial one (`/SERIAL:COM2,elo`) by `RDCULAP.BIN`; both take a fit from `RDCULAP.INI`, which `RDCULAPC.EXE` writes.

| File | Holds |
|---|---|
| `rdculaps.h` | what the program, the module, the loader and the core share in the peer block's settings, and the check of a fit |
| `mod/rdculapis.c` | the module's screens: their names, their fits, the gate while the program reads one |
| `rdculapu.c`, `rdculapu.h` | the serial screen in the core: the switch, the port's owner, the bytes, the pointer |
| `rdculapt.c`, `rdculapt.h` | the port's claim and release |
| `rdculapu.inc` | its interrupt handler and ring, behind the resident end: INIT keeps them only where the port was taken |
| `calib/rdculapc.c`, `calib/rdculapcd.c` | `RDCULAPC.EXE`: what it does, and DOS under it |

`twgest.c`, `twcfg.c` and `twhid.c` in the module and `twser.c` in the core are GPL-2.0-only by their headers.
