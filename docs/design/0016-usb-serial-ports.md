# 0016: USB serial ports in DOS, Windows 3.x and Windows 95

**Status: proposed; the DOS resident handler and image worker are integrated through step 2b (section 13.7), with step 4 bridge binding and the DOS guest rig (section 13.8, questions 1177 to 1180), and step 5's stop handling and test rigs (section 13.9, question 1181).** Its questions are the roadmap's 410 to 417, 427 to 430 and 843 to 848: 410 is decided by the maintainers as 512 bytes RX and 256 bytes TX per port at every port count; 411 to 415 are decided under the maintainers' standing instruction, each by its recommended option, an independent review agreeing, not by the maintainers' own choice; 427 to 429 are decided the same way, that review agreeing; 416 ("Write our own driver") and 417 ("Yes, as listed (Recommended)", as drafts) and 430 ("Only when asked (Recommended)") are answered by the maintainers; 843 to 848, step 3's, are decided under the standing instruction, each by its recommended option, review pending. The first release takes Phase 14 for DOS and for Windows 3.x in real and standard mode (question 1173). The enhanced mode parts of tasks 14.5, 14.6 and 14.9 to 14.11 come with Phase 7, which the first release waits for. Task 14.7 comes with Phase 11. Section 13 plans the remaining work with questions 1035 to 1037, decided under the standing instruction, an independent review agreeing.

**Roadmap tasks:** Phase 14 (14.1 to 14.11), from question 394 (maintainers: "Both").

**Its number.** 0015 is left for another branch; 0016 and questions 410 to 417 and 427 to 430 are used by no other branch or worktree of this repository.

**Rests on:** D2 and D60 (WINUSB 1.4-pre as read is the measure), D59, D7 (a device kind's logic is rdc-usb-class-drivers'), D8 (thin front ends), D14 (no file of Windows 1 or 2 changed), D34 (nothing waits long with interrupts off), D36, D43, D61 (the communications driver, a narrow exception to D4); record 0002 (sections 4.5, 4.15 to 4.18, 4.26, 5 and 6), record 0007 (the interface), record 0009 (the installer), record 0010 (386 enhanced mode), record 0013 (its D21, D22, D26, T4 and X10); rdc-usb-class-drivers at `e0fbe86`: its design record 0013 (the serial core, "the core's record" below), its questions 210 and 211 (its record 0014) and its `src/adapt`.

**Read.** WINUSB 1.4-pre: `src/core/userial.c` whole; `src/core/serchip.h` but the CP210x and CH341 request bodies (lines 330 to 461); of `src/dos/winstor.asm` the area (425 to 476), `int14` (2210 to 2789) and `ser_setup` (5829 to 5921), and the switches' names; `src/inc/winapi.h` 265 to 310; `src/win/wincomm.c` whole; `comm_install` of `src/tools/winsetup.c`; the manual's section 5b and its "Tests". Section 11 has the hashes. Nothing was run for this record but NASM 3.02, which assembles that `winstor.asm` to the bytes of the snapshot's `bin/DOS/WINUSB.SYS` (SHA-256 `c28a78c12a0701235e8346faf8fa2405980d3dc43e215de8755693fcce4a27f9`), so the sizes below are that file's.

## 1. What WINUSB 1.4-pre does

- **The area.** `WINUSB.SYS` keeps `struct winser` in its resident part: two ports, each a 64-byte block (`struct winserport`) and two rings, 1,024 bytes in and 256 out. The area and its two FOSSIL bytes are 2,706 bytes, `int14` with its data 1,165: 3,871 bytes resident together.
- **The core side** (`userial.c`). At most four devices: CDC ACM by its class, the chips by the ids in `serchip.h`. Two bulk IN transfers stay queued while the ring has room for both; one OUT of at most 1 KB; the status endpoint or, on a CP210x, a request each 100 ms; the settings sent when the front end has counted `setseq` up. A device takes the port its vendor and product id had before (`free_slot`).
- **The DOS side.** `int14` serves `DX` by the port's COM number and passes every other to the older handler: the BIOS's `00h` to `03h`, PS/2's `05h`, FOSSIL's `04h` to `1Bh`, the signature `1954h` at the entry's offset 6. A call that waits polls the core. It does not ask whether DOS is safe, since DOS's COM device calls it from inside DOS.
- **The numbers** (`ser_setup`). `/COM:n` and the following, or the first free entries of the BIOS table at `40:00h`, else COM5 and on. A free entry taken is written with the usual UART's address, and the count at `40:10h` follows.
- **Windows 3.x.** `WINCOMM.DRV` is put in `[boot]` `comm.drv=`, serves the USB ports from the area on a `SYSTEM.DRV` timer, and loads the driver it replaced from a copy in which it changes the module's name. In 386 enhanced mode the VxD moves the area's data, and `int14` then waits without polling.
- **Windows 95.** The VxD is a port driver of VCOMM (`ser9x.c`), with a small VxD that VCOMM loads (`winucom.asm`).
- **Its statement of what it saw:** device models in QEMU, CDC ACM on the four controllers and the chips on some, with MS-DOS 6.22, Windows 3.0, 3.1 and 98 and NT 4.0. FreeDOS is not named, and no real device was tried.

### 1.1 What the source shows that is not to be carried

| # | Where | What | Here |
|---|---|---|---|
| S1 | `userial.c` 440 to 442 and 479 | A transfer is at least the endpoint's packet long, and the buffer of each is 512 bytes: with a SuperSpeed bulk endpoint (1,024) the second transfer runs past its allocation. In DOS the 1,024-byte ring never has the 2,048 free bytes that line 111 asks for, so such a device receives nothing; where the ring is 4 KB the overrun is reached | A transfer is a multiple of the packet and the buffer has its size (the core's record, section 6) |
| S2 | `s14_send` (2479), `s14_recv` (2498) | In FOSSIL mode the loop has no end: no device, or one taken out, holds the machine. `s14_flush` (2593) looks at the device; these do not | A removal ends the wait with `AH` bit 7 (the core's record, section 8) |
| S3 | `s14_open` (2387) from `01h`, `02h`, `0Bh` and `19h` | DTR and RTS are set in the block without counting `setseq`, and `ser_apply` (236) sends nothing until it is counted: a program that begins with a send raises no DTR | A session's open queues the lines |
| S4 | `s14_info` (2755) | The driver information always says 9,600 8N1 | The line as set |
| S5 | `s14_flow` (2656), `sc_set_flow` | XON/XOFF is left to the chip: CDC ACM and CH34x have none, so a FOSSIL's XON/XOFF does nothing there, and its two directions are one bit | The core's own flow logic (its record, section 3) |
| S6 | `s14_finit` (2528) | `04h` empties no ring | Both emptied (the core's record, section 8) |
| S7 | `ser_rx_queue` (103) with the 1,024-byte ring | A high-speed device (512) is asked for more only once the ring is empty | The core holds what is not taken; no room rule (section 3) |
| S8 | `int14` | No owner of a port: two DOS boxes of Windows share one ring | Question 414 |

They are faults of code new since 1.2; "Solved?" in the sense of record 0013's section 2A does not arise. The chips' constants are facts; `serchip.h` names Linux 7.4-rc3's drivers as its source and GPL-2.0-only, and rdc-usb-class-drivers' questions 210 and 211 say what of it is used there.

## 2. What is built here

The serial logic is not written here (D7). The driver builds `src/class/serial` and the modules of rdc-usb-class-drivers through its adapter over rdc-usb-core, and this repository writes the DOS front end: the rings, INT 14h, the COM numbers, the switches.

| Device | Core's record | Task here |
|---|---|---|
| CDC ACM | The core itself | 14.2 |
| FTDI (QEMU's `usb-serial` is one) | `src/manufacturer/serial/ftdi` | 14.4 |
| PL2303, CP210x | Their modules | 14.4 |
| CH340, CH341 | Its question 211, which changes its question 174 for this one | 14.4; parity needs it |

**Not served, as in WINUSB:** a program that drives an 8250's registers itself, in DOS or in Windows 1 and 2 (no port trapping; a limit for `docs/using`, and no file of Windows 1 or 2 is changed, D14).

## 3. The front end in DOS

- **The rings** are resident and INT 14h reads and writes them with no mode switch. The core's `Rx` callback says how many bytes it took and keeps the rest, the device answered NAK, so a ring need not hold a whole transfer. The maintainers decided on 512 bytes RX and 256 bytes TX per port at every port count (question 410). Two ports with their 64-byte blocks take 1,664 bytes, against WINUSB's 2,704.
- **`Rx` and `TxPull`** can run from the deferred tick or from the worker's `UcPortWork`, which calls `UcRun`. Both reach the rings by the linear address the shell gives, as the block layer reaches its control block. Each pointer is written by one side, as one word; no lock.
- **INT 14h** (`rdcui14.inc`, a draft name; new assembly, section 7) is the dispatch of the core's record, section 8; its two modes, its sessions and its answers are taken whole. A call that must wait runs the image as the INT 13h service does: a request block of its own (`req_ser`), `rdcu_req_run`'s back-to-back timer calls, interrupts on between two calls (D34). It ends with `AH` bit 7 at the BIOS's time-out (`40:7Ch`, one second where it is 0), at a removal, or where the gate refuses (section 5). A FOSSIL wait, which has no time-out, still ends at a removal and at the gate.
- **Where it may run.** From a program, and from DOS's COM device, which is inside DOS: the InDOS rule holds back only the timer's polls (record 0002, section 5). Called from an interrupt while the image is entered, it answers from the rings alone and does not wait.
- **Data while nobody polls.** The core does not submit again, so nothing is lost between the device and the program. It does not stop what the device receives on its own line: a UART chip or a modem has a buffer of its own, and while polling is stopped or slow it can overrun. Only a flow control on that line (RTS and CTS, XON and XOFF, done by the chip or by the core as section 4 has it) prevents it. An overrun is reported where the device reports one: CDC ACM's and the PL2303's status (`serchip.h` 626 and 639), an FTDI's line status; a device that reports none loses bytes silently. It reaches the program as the line status's overrun bit, and is a limit for `docs/using`. The speed is the polls'; a program in INT 14h drives them itself. Step 4 reads 115,200 baud into an idle prompt and into a program that calls neither DOS nor the BIOS, with and without flow control.
- **The transfers** (question 412): `RdcUsbSerialRxTransfers` 2 and `RdcUsbSerialRxSize` 1,024 from this host's `OsGetConfig` answer. The core's defaults, 8 and 4,096, are 32 KB a port, which the 1,536 KB pool (record 0002, section 4.26) was not measured with; it is measured again with two ports in use.
- **COM numbers** (question 411): the first numbers whose entry at `40:00h` is 0, the entry left as it is. The core's record has the same rule ("the port numbers the BIOS data area does not claim"), and a filled entry makes a program look for a UART where there is none. What WINUSB fills it for, `MODE` and `COPY` to a COM device, is read first on MS-DOS 6.22 and on FreeDOS 1.4, with the entry 0 and filled; it is filled only on a DOS that a reading shows refusing the port without it. `/COM:n` sets the first number, as WINUSB's.
- **A device's number** follows the identity the core gives (vendor, product, serial number or place), so that two adapters of one kind keep theirs.
- **Rates above 38,400:** INT 14h cannot name them, and WINUSB has none in DOS. Question 413: an interface function lists the ports and sets a port's rate, reserved in record 0007 by its own change.
- **The tool and the tree** show a device as a serial port with its number (record 0012, a section when built).

## 4. What rdc-usb-class-drivers' core must give a DOS host

1. **Its form with no thread, tested:** every wait parks, `RdcuSrClose` and `Detach` among them (the core's record, section 11, where that test waits on its task 2.1).
2. **The contract's services on this host.** HID, storage and CD here run on rdc-usb-core's interim seam; serial would be this host's first core over `rdcuclle.h`. `rdcuclsv.h`'s services (the timer, the sleep, the work request, the memory) and the adapter's bind are supplied in `src/dos` once, for serial and later UAS.
3. **Entries from a foreground call:** `RdcuSrOpen`, `RdcuSrKick`, `RdcuSrControl` and `RdcuSrSetState` from the worker serving `req_ser`, no lock held; the callbacks may run in deferred or work context. The DOS timer finishes its deferred pass before starting or resuming the worker. A worker that parks can receive deferred completions before it resumes. The ring counts and software flow state rely on those callbacks running to completion without interleaving with work on this host.
4. **`Gone` at a stop.** The stop at `1605h` or before an APM suspend detaches every device (record 0002, sections 4.15 and 4.16): a session ends by `Gone`, the front end keeps the line settings and opens again when the same identity attaches. Its `Suspend` and `Resume` are not used by this host.
5. **No C runtime,** and 32-bit arithmetic with this repository's helpers only (record 0005).
6. **A CH34x module** (its question 211), without which the parity row stays open.
7. **Match rows a host can leave out** when it registers the class (`/NOSER`).
8. **A stated bound on one step** (its section 6: one step of one operation and one pass over at most four ports), measured here (task 1.14).

To be offered to that repository; nothing is changed there by this record.

## 5. Windows 3.x

- **Real and standard mode.** The DOS driver keeps the controllers; INT 14h answers in DOS boxes as in DOS.
- **386 enhanced mode before Phase 7.** At `1605h` the controllers are handed over: every port is gone, and INT 14h answers at once (`AH` bit 7, FOSSIL's waits too). After `1606h` the devices attach again.
- **386 enhanced mode with Phase 7** (record 0010): the VxD's serial instance moves the same resident rings, found through the hand-over block; INT 14h waits on the ring, gives up its time slice (INT 2Fh `1680h`) and ends as in section 3. A port belongs to the virtual machine that called it first, until that machine ends or the port goes; another is answered as with no device (question 414).
- **Windows programs:** sections 5.1 to 5.8.
- **`RDCUMOUS.DRV`, the wheel helper and the CD device** are not touched. A serial mouse stays Windows' mouse driver's, another reason to leave `40:00h` alone.

### 5.1 Windows programs: a communications driver of our own (question 416, D61)

The maintainers' answer is (b), "Write our own driver": `RDCUCOMM.DRV` (a draft name), module `COMM`, put in `[boot]` `comm.drv=`. It serves the USB ports, the PC's UARTs and its printer ports, because Windows 3.x loads one communications driver and USER calls it for all three. It loads no other driver, copies and patches no file of Windows ("patch no binary" stands), and the old `COMM.DRV` stays on the disk unchanged; Windows 1 and 2 are not touched (D14).

**The exception to D4, and its bounds.** The driver drives the 8250 family UARTs and the printer ports, which are not USB, for one reason: without them a Windows 3.x with this driver would lose ports it had. It covers this one 16-bit driver. The DOS driver, the VxDs and INT 14h still drive no UART and no printer port, and nothing is offered that Windows' own driver does not do for those ports: no shared ISA interrupts beyond what that driver serves, no special chips, no speeds it refuses. A machine without this driver keeps its own. D8 holds for USB: the driver has no controller or device-kind logic; its UART code is its own.

### 5.2 The interface, function by function

The exports WINUSB's driver has, by ordinal (`build.sh` 270 to 297; `wincomm.c`): 1 to 15, `WEP` 16, 17 to 20, and 100. Before any code the export table of `COMM.DRV` of Windows 3.0, 3.1 and for Workgroups 3.11 and what USER of each imports are read (static, the rules of `legal-provenance.md`); an ordinal found there and not below is added to this table. Read (`docs/testing/comm-exports.md`): the three tables hold these ordinals and no other; Windows 3.0 exports 1 to 18, with 19 and 20 in its entry table not exported; Windows 3.1 exports 1 to 20 and 100; Windows for Workgroups 3.11 exports 1 to 16, 19, 20 and 100, without 17 and 18; and USER of each imports 1 to 15 alone, each once and by ordinal.

| Ordinal | Function | What it does here |
|---|---|---|
| 1 | `inicom` (open, with a DCB) | The port's kind found by its id (`80h` and up is LPT; a USB port's number; else a UART with a base); `IE_BADID`, `IE_OPEN`, `IE_MEMORY` with no serial queues (LPT uses a resident transmit queue), `IE_HARDWARE` for a USB port with no device, a UART that does not answer or is in use, `IE_BYTESIZE`, `IE_BAUDRATE`, `IE_DEFAULT` |
| 2 | `setcom` | The DCB checked and applied to an open port; what is queued is kept |
| 3 | `setque` | USER's receive and transmit queues taken for COM, transmit only for LPT when supplied; called before the open and, again, for an open port with the interrupt held off |
| 4, 5 | `reccom`, `sndcom` | One byte; "none" and "full" as that driver answers them |
| 6 | `ctx` | A byte ahead of the queue (TransmitCommChar); one at a time: while the immediate slot holds a byte, 4000h, with nothing sent, as `$SNDIMM` tests the slot first. An LPT byte goes behind the queue, as `$SNDIMM` sends it through `$SNDCOM`, and 4000h answers one that cannot be queued or that meets a printer error before the call returns, as `$SNDIMM` maps DoLPT's error; such a byte is not printed later |
| 7 | `trmcom` | The queue sent out within the DCB's time-outs, the lines dropped, the interrupt and the vector put back, the port free |
| 8 | `stacom` | The errors collected and cleared, `COMSTAT`: the holds (CTS, DSR, RLSD, XOFF, XOFF sent, EOF, a byte waiting), the counts; an LPT port reads no input and no status bit, as stock, and in `cbOutQue` the bytes the printer has not taken, where stock, which keeps no printer queue, reads 0 |
| 9 | `cextfcn` | `SETXOFF`, `SETXON`, `SETRTS`, `CLRRTS`, `SETDTR`, `CLRDTR`, `RESETDEV` (LPT), `GETMAXLPT`, `GETMAXCOM`, `GETBASEIRQ` (a UART's; 0 for USB) and alias 11. Windows 3.0 serves nothing above 7 and an LPT port only `RESETDEV`: the other codes return the current error word. An unknown ID answers 8000h in AX on both versions, as GetDEB returns it. The retail Windows 3.1 driver also leaves 0BFFh in DX there, which is not copied |
| 10 | `cflush` | Either queue emptied; for a USB port the ring as well |
| 11, 12 | `cevt`, `cevtGet` | The event mask and the address of the event word; the word read and the requested bits cleared, on a COM port that is not open too, from the word `cevt` gave there, as `$EVTGET` reads the DEB's word without an open check. The modem status byte 35 bytes after the word, which programs read there. An LPT port has no event word: a null address and AX zero, with no event mask kept |
| 13, 14 | `csetbrk`, `cclrbrk` | Break; an LPT port answers the error word |
| 15 | `getdcb` | The port's DCB |
| 16 | `WEP` | The driver's exit, which every system's table has |
| 17, 18 | `SuspendOpenCommPorts`, `ReactivateOpenCommPorts` | Section 5.6; Windows for Workgroups 3.11's own driver has neither (question 852) |
| 19, 20 | `CommWriteString`, `ReadCommString` | Blocks; on 3.0 not exported, and USER calls 4 and 5, as its import records show |
| 100 | `EnableNotification` | `WM_COMMNOTIFY` (Windows 3.1): section 5.4 |

### 5.3 The three kinds of port

- **USB.** Sections 14.4 and 14.5 supersede the release 1 direct
  mapping and kick described here. Release 1 uses PORTS for assignment
  and SER_XFER for access, with only the resident handler writing its
  side of the rings. Earlier proposal: the resident rings of section 3, found by the DOS driver's interface on INT 2Fh (in protected mode by DPMI `0300h` and a selector by `0002h`, as `RDCUMOUS.DRV` finds its block); in 386 enhanced mode with Phase 7, the rings as the VxD moves them; before Phase 7, in enhanced mode, no USB port and the UARTs as ever. The driver moves bytes between ring and queue at each call for the port and on a `SYSTEM.DRV` timer, kicks the DOS driver after a write and after a read that made room (a function of the interface beside question 413's), and counts up the settings. The rings' sizes bound the speed: at 18.2 timer turns a second 512 bytes in are 9 KB/s and 256 out 4.6 KB/s, so the kick is what carries higher rates at the ring sizes decided in question 410.
- **UARTs.** Base and interrupt as Windows 3.1's own driver takes them (question 853): the base from the BIOS's table at `40:00h` where it names the port, else `COMnBase`, else COM3's `3E8h`; the interrupt from `COMnIrq` where set, else the driver's own table of 4, 3, 4, 3 for COM1 to COM4, with the two adjustments that table's source makes, and no port served with an interrupt of 0 or above 15. The settings Windows' own driver reads (`SYSTEM.INI` `COMnBase`, `COMnIrq`, `COMnFIFO` and their like) are read there from the shipped systems first: `docs/testing/comm-exports.md`; which FIFO and modem keys are honoured is question 854. Found by writing and reading back the scratch or interrupt enable register, a 16550A's FIFO by the interrupt identification register; a port whose entry is 0 is not looked for. The interrupt handler, in NASM, resident and fixed: receive, transmit, modem status, line status, the end of interrupt, with IRQ 3 and 4 shared by two ports only as that driver shares them. At last close, the PIC's mask bit and the old vector are put back as found, including a zero vector segment (section 13.3.1). `GETBASEIRQ` as it answers.
- **Printer ports.** Through the BIOS, INT 17h (question 428), so that a redirected or network printer keeps working: the queue sent from the timer and from the calls, `CE_OOP`, `CE_DNS`, `CE_IOE`, `CE_PTO` from its status and the DCB's time-out, `RESETDEV` as function `01h`. No register of the port is touched.

The caller masks the UART's IRQ at the PIC before the step 7a probe
and accounts for any latched request before restoring the PIC mask.
In the Windows 3.1 DDK's `286/COMM/IBMSETUP.ASM`, `Terminate` masks
the IRQ, generates a loopback receive request with receive interrupts
enabled, clears OUT2, then unmasks the IRQ to service that request.
The probe follows `InitCom60`'s IER-before-OUT2 order. It verifies
that the IER enable bits are clear before lowering OUT2 if it was
asserted, then restores IER and LCR before writing back the original
MCR. If OUT2 was clear, probing leaves MCR alone. The register model conservatively assumes a
falling OUT2 edge can raise an IRQ with no pending IIR source. It
also checks that a pending UART request reasserts while masked and
that IER and LCR are restored when OUT2 rises.

On Windows 3.0, UART initialization and DCB changes accept numeric baud
rates from 2 through 19200, inclusive, and use the integer divisor
115200/rate. A rejected setting leaves the applied DCB and UART registers
as they were. Five data bits with StopBits=2 are accepted and read back
as requested. The UART's STB bit selects 1.5 physical stop bits at that
word length. Standard-mode reactivation restores these same settings.
The Windows 3.0 DDK COMM sample's `IBMCOM.ASM` (`SetCom300` and
`SetCom400`) and the stock driver's DCB sweep establish the 3.0 rules.
Keep the Windows 3.1 path's existing numeric minimum of 3, indexed rates
and rejection of five data bits with StopBits=2. Host models check both
paths and verify the DCB and divisor across reactivation.

### 5.4 Queues, flow, events and notifications

One file of C with no Windows header, `rdcucomq.c` (a draft), shared by the three kinds and built by the host test: USER's queues with their counts; XON/XOFF both ways with `XonLim` and `XoffLim`; CTS, DSR and RLSD holds with the DCB's three time-outs; RTS and DTR as receive flow; `fNull`, `fParity` with `PeChar`, `EofChar` with `fBinary` clear, `EvtChar`; overrun of the queue (`CE_RXOVER`) and of the hardware (`CE_OVERRUN`); the event bits, edges and states apart; `WM_COMMNOTIFY`'s three causes: receive at the trigger or when bytes have rested, transmit below the trigger, new events, each posted once until re-armed. `PostMessage` is found in USER when it is first asked for (the driver is loaded by USER, which imports it), and is called from the timer's and the calls' context as Windows' rules for an interrupt-time caller ask; the UART's handler only marks what is due.

The WINUSB driver's source shows what is not to be carried: `enter` waits for ever on its own mark where it is called from an interrupt that came inside a call; the DCB's time-outs, `PeChar` and `EofChar` are not served; hardware flow is the chip's in one bit for both directions.

### 5.5 The modes of Windows 3.x

| Mode | UARTs | USB ports |
|---|---|---|
| 3.0 real mode | Real ports and vectors; the code and data in fixed segments, no DPMI, no selectors: `GetWinFlags` asked once | USB through the real-mode bridge with DOS-box hold and renewal (14.14.6) |
| 3.0 standard mode | The vector set through DOSX; the old one put back | USB withheld because DOSX lacks DPMI 0300h (14.14.6) |
| 3.1 standard mode | The vector set through DOSX; the old one put back | The staging block through a selector and INT 2Fh through DPMI; the DOS driver polls from INT 08h (14.4-14.5) |
| 3.0 and 3.1 386 enhanced mode | The same code; Windows' virtual communications device owns the hardware and the contention with DOS boxes, and is kept (question 427). Nothing of it is replaced | Phase 7's; until then none |
| WfW 3.11, 386 enhanced mode | It has its own pair of communications VxDs and a `COMM.DRV` of its own; what its driver and USER expect of each other is read first. Until then the installer leaves its line alone | With that reading and Phase 7 |

### 5.6 Other rules

- **Task switching in standard mode.** `SuspendOpenCommPorts`: each open UART's interrupt masked, its vector put back, its registers kept; `ReactivateOpenCommPorts`: taken again and registers rewritten. On Windows 3.0, the driver reports queue overflow and UART line errors through their usual paths. The Windows 3.1 path also reports a suspend-gap overrun. USB ports: suspend disarms service and holds each token before handoff. Reactivate renews the holds before rearming service (14.5).
- **A DOS box and a Windows program on one USB port:** section 5's owner; the system virtual machine is one like any.
- **A serial mouse:** its port belongs to Windows' mouse driver; how `COMM.DRV` knows it is taken is read, and the same is done.
- **A device unplugged while open:** `stacom` reports it (`CE_MODE`, as WINUSB's, until a reading says what programs expect), reads return what is queued, writes fail, the port stays the program's until it closes.
- **Another communications driver set** (question 429): the installer does not replace a driver that is not Windows' own; it says so.
- **The uninstaller** puts the old `comm.drv=` back, as the mouse driver's line.
- **Nothing in the registry** (D36); the driver's own keys, if any, in `[RdcUsb]`.

### 5.7 How it is tested

- **Host tests.** `rdcucomq.c` on both builds: each rule of 5.4 with a copy that breaks it and must fail; the DCB's checks for every field's least and greatest. The UART code against a register model of an 8250, 16450 and 16550A (bytes with each error, interrupts in each order, a lost transmit interrupt); the interrupt handler under `tests/arith/i86.py`.
- **The measure is Windows' own driver.** A 16-bit test program makes every call with every argument class and writes each answer; it is run first with the original `COMM.DRV` on a UART and a printer port, then with ours; the two files must be equal but for a listed difference with its reason. The same program then on a USB port against the UART's file.
- **Readings** in QEMU (`isa-serial` and `isa-parallel` to files and sockets, `usb-serial`): Windows 3.0 real, standard and 386 enhanced mode, Windows 3.1 standard and 386 enhanced mode, WfW 3.11, over MS-DOS 6.22, and Windows 3.0 real mode over FreeDOS 1.4 (standard mode does not start there, record 0013, O10); in each: the test program on COM1, LPT1 and a USB port (enhanced mode's USB with Phase 7); 64 KB each way at 9,600, 19,200 and the highest rate, compared on the host; Terminal; printing from Write, with the Print Manager on and off, `LPT1` and `LPT1.DOS`; break, DTR, RTS, CTS held; `WM_COMMNOTIFY` on 3.1; two ports open at once and IRQ 3 with IRQ 4; a DOS box opening an open port; a switch to a DOS program and back in standard mode with a port open; a serial mouse on COM1; the USB device unplugged while open; Windows left and started again; the driver taken out, with the original line and file as they were.
- **Real machines:** a modem and a printer on real ports; open until read.

### 5.8 Its risk

It is the largest part of Phase 14 and the only one whose fault costs a user something that worked: a modem or printer on an ordinary port. So it comes last, is installed only when asked for until its readings are complete (question 430), and one line of `SYSTEM.INI` undoes it.

Step 7g uses the installer's `/COMM` switch. It puts `RDCUCOMM.DRV` beside
Windows' own `COMM.DRV` in `SYSTEM`, and changes `[boot]` in `SYSTEM.INI`
only where `comm.drv` is absent, names Windows' own `COMM.DRV`, or still
selects the RDC driver from a previous setup. The stock and RDC names
may be bare or given by an unambiguous drive-qualified absolute DOS
path that resolves to that Windows installation's `SYSTEM` folder.
Other drivers and ambiguous selections are reported and left in place.
Windows for Workgroups 3.11 keeps its own driver as in section 5.5. Setup
looks for `WIN386.EXE` in `SYSTEM` and in the Windows directory. If found,
it reports the enhanced-mode limit and still installs for real and
standard mode.

Setup checks the staged and rollback names for the driver, `SYSTEM.INI`
and its kept original before changing any files, and checks them again
when staging. The installer keeps `SYSTEM.RDU` by record 0009's rules.
The `[RdcUsbComm]` entry `RdcUsbOldComm` records the exact original line
and its terminator, or the absence of the key or section. If the line
is too long to save, Setup names the `[boot] comm.drv` line and leaves
`SYSTEM.INI` and the driver files as they were. Uninstall also accepts
the earlier record format, which stored the line alone. Setup and
uninstall keep a Ctrl+Z (1Ah) that ends `SYSTEM.INI`, as they do every
INI file they edit. A file with bytes after its Ctrl+Z is named and left
as it was. Uninstall puts the kept original back only when the text,
with Setup's edits removed, has its lines and its Ctrl+Z: a Ctrl+Z
added or dropped since Setup is a difference, so the removal edits the
file, keeps the mark as the file has it and leaves `SYSTEM.RDU`.

Setup stages the driver and INI under one journal, with the driver
first. If recovery finds the driver swapped and the original INI still
in place or under its rollback name, it puts the driver back before
settling the INI. If the edited INI is live and the driver is missing,
recovery can publish its verified staged copy with the original INI
verified under its rollback name. The journal records the original
attributes before they are cleared and recovery restores them to the
settled live files before removing the journal. Earlier journal
formats can still be recovered. Windows' own file stays under its
original name.

Uninstall restores the saved line and terminator when the RDC driver is
still selected, or removes the added line. It keeps later selections
and other lines with their existing terminators. After the INI swap,
uninstall removes the installed copy when no line refers to it. The
ownership record stays until removal succeeds or DOS confirms the file
is absent. Cleanup compares resolved explicit references with the
installed path. An unresolved reference keeps the owned file when its
basename could name that file. A query or delete error leaves the record
for the next run. When COMM cleanup is pending, uninstall defers the
CONFIG.SYS edit and package deletion until cleanup succeeds. The first
transaction carries forward the planned CONFIG.SYS references when
deciding which Windows drivers to keep. Before a CONFIG.SYS transaction
can detach a package selected for deletion, the boot drive records its
directory in RDCUTX.PKG, published through RDCUTX.PK$. Uninstall reads
the record after journal recovery and checks the path again against
DOS's canonical local path. A pending record counts as work even on a
/K retry with no configuration changes left. After the configuration
edits, that retry publishes the keep decision and path in RDCUTX.KEP
through the same staging name, before it changes anything; a failed
write stops it with nothing changed, and an undone transaction retires
the record again unless an earlier run left it.
A later uninstall honors the decision even without /K. Setup can also
retire this completed keep transaction. Both retire the keep record
last, after flushing the retirement of RDCUTX.PKG and RDCUTX.FIN. On
a removal that deletes the package, uninstall deletes the other
package files first and publishes a second validated path record,
RDCUTX.FIN, through the same staging name. It then retires RDCUTX.PKG
and flushes the deletion before deleting RDCUUNI.EXE and attempting
to remove its directory. An error retiring RDCUTX.PKG leaves the
installed uninstaller available. RDCUTX.FIN supplies the path if the
executable deletion fails or removal is interrupted before it, even
with the edited CONFIG.SYS live. When multiple records exist their
paths must agree. Uninstall retires the final record after executable
cleanup. Either entry can retire a lone final record after verifying
that RDCUUNI.EXE is absent on the validated local path. Other package
files may still be present if references kept them during uninstall.
The final INI edit removes the ownership record through
the same journal and can put back a matching kept original.
Host tests cover repeat setup on disk, interrupted setup, attribute
recovery after both replacements are live, unrelated drive-relative
references, config references across deferred removal, package cleanup
on retry after a delete or attribute error, /K after a committed detach,
record and executable deletion failures and retries, the flush between
record and executable deletion, stale final records with retained files,
and a keep retry interrupted during record retirement. They also cover
exact restoration with unrelated INI edits. Settings self-tests cover
whitespace and ambiguous names in the preserved hardware override write
check, including includes and macros in source order. C bindings used
for profile names must be immutable literals. Macros that could change
or shadow a binding make it ambiguous. Settings self-tests check both
mutation of a writable key and macro-generated shadowing. Section 5.7
gives the guest readings. The driver built with this step has real- and
standard-mode UART support. The USB serial and BIOS printer backends
are steps 7d and 7c.

## 6. Windows 95

The VxD of Phase 11 presents each port to VCOMM. The core's record, section 7.1, answers VCOMM for a WDM binary, which is rdc-usb-windows'; a static VxD is WINUSB's form. Its design is a section of Phase 11's record; the DOS driver's rings are given over at Windows' start as in section 5. Task 14.7.

## 7. New assembly and sizes

INT 14h's dispatch and the rings' access, written in NASM from the core's record and FSC-0015 (D43; this section is their record), resident, beside `rdcui13.inc`. The resident part is 15,974 bytes at `0652a1d` (`resident_end` in NASM's listing). 1,200 to 1,500 bytes for the dispatch is an estimate from WINUSB's 1,165; with the rings, about 3 KB in all. The rings are placed last and given back with `/NOSER`. The image's growth is measured when the core is linked.

## 8. Steps, and how each is tested

| Step | What | Host test | Readings, MS-DOS 6.22 and FreeDOS 1.4 each |
|---|---|---|---|
| 1 | The folders built widened in `src/dos/class.commit` and its check | The pin check | - |
| 2 | The contract's services in `src/dos`, the core linked and registered, devices attached and logged, no INT 14h | The core's own suites there; here a model of the services (`sermodel.c`): attach, detach, the settings, a stop with a session open | QEMU's `usb-serial` attached and unplugged, once step 4's FTDI module is there |
| 3 | The rings, `req_ser`, INT 14h in both modes, the numbers | `tests/arith/i86.py`, its instructions extended as needed, runs the assembled dispatch over a fake request loop: the compatibility list of the core's record, section 8, the ring's wrap, the order of the pointers' writes, and each of S2 to S6 put back, which must fail | With step 4 |
| 4 | The modules | Theirs | `usb-serial` with a socket behind it on UHCI, OHCI, EHCI (with a companion) and xHCI: 8 KB each way compared on the host, the settings, DTR; `MODE` and `COPY` both ways; a test program in both modes; unplugged inside a waiting `02h`; EMM386 and JEMM386; the driver loaded high |
| 5 | Windows | - | INT 14h in a DOS box of Windows 3.1 standard mode and Windows 3.0 real mode; 386 enhanced mode begun and left with a port open (MS-DOS) |
| 6 | `docs/using`, the settings check | `check-settings.py` | - |
| 7 | The communications driver: the queues and the UARTs, then the printer ports, then the USB ports, then the installer (tasks 14.9 to 14.11) | Section 5.7 | Section 5.7, every mode |
| 8 | Real devices | - | A CDC ACM board and each chip, on a machine; open until one is read |

Stock QEMU has no CDC ACM, PL2303, CP210x or CH34x device. WINUSB's readings used a device model of its own, not brought here. Whether the simulators of the core's candidate (`acmemu.py`, `chipemu.py`) can be attached to a guest here is step 2's to find; until one can, those kinds have host tests alone and their rows stay open.

## 9. Risks

- **The first core over the contract in DOS:** a fault of the adapter looks like one of serial. Hence step 2 alone.
- **A call for each byte.** 115,200 baud is 11,520 bytes a second, and each call on an empty ring is a mode switch, more under VCPI. Read in step 4; `18h` and `19h` are a program's answer.
- **Other users of INT 14h** (a FOSSIL driver for UARTs, `MODE`'s redirection, a network program): the chain below is passed on as found; what is loaded later sees our ports first.
- **A device that NAKs for ever** holds FOSSIL's `08h` while it is plugged in: the specification's behaviour, written as a limit.
- **Composite devices** (a phone with storage, a modem with a card reader): one class each interface; the order of the class rows is read.
- **The communications driver:** section 5.8.
- **Memory:** about 3 KB resident for users with no serial device, as the default of two ports has it (question 417).
- **WINUSB on the same machine** (record 0008): both hook INT 14h, each with its own numbers; `/COM:n` keeps them apart.

## 10. Questions

- **410. The rings.** The maintainers decided on 512 bytes RX and 256 bytes TX per port at every port count. The rings are resident and the core holds bytes the receive ring cannot take.
- **411. The BIOS's table at `40:00h`.** (a) Free numbers taken and the table left, until a reading shows a DOS that refuses the port (recommended); (b) filled always, as WINUSB; (c) COM5 and on only. Decided as (a).
- **412. The transfers.** (a) Two of 1,024 bytes a port, from this host (recommended); (b) the core's eight of 4,096. Decided as (a).
- **413. Rates above 38,400 in DOS.** (a) An interface function, after the parity part (recommended); (b) another FOSSIL driver's extended functions; (c) none. Decided as (a).
- **414. A port's owner in 386 enhanced mode.** (a) The virtual machine that called first (recommended); (b) none, as WINUSB. Decided as (a).
- **415. Where the two phases stand.** (a) Phases 14 and 15, delivered before Phase 12 whatever their numbers, so that no reference to Phases 12 and 13 moves (recommended); (b) 12 and 13 renumbered. Decided as (a).
- **416. Windows 3.x programs** (sections 5.1 to 5.8). Options: (a) an exception to "patch no binary" for a copy of `COMM.DRV` made on the user's machine; (b) a driver of our own; (c) DOS boxes alone. Answered (maintainers: "Write our own driver"), (b), which was not the recommended option; the question as put is in the roadmap.
- **417. What a user sees.** `/NOSER`, `/COM:n`, two ports on without a switch, a line at loading such as `RDCUDOS: USB serial ports as COM2 COM3`. Answered (maintainers: "Yes, as listed (Recommended)"): built with these as drafts; the final wording is shown to the maintainers before release. The question as put is in the roadmap.

  The maintainers later accepted as written the `/NOSER` and `/COM:n` rows in [The switches of the DOS driver](../using/dos-driver-switches.md) and the loading line `RDCUDOS: USB serial ports as COM2 COM3`.
- **427. The UARTs in 386 enhanced mode.** (a) Windows' own virtual communications device kept, the driver working through it (recommended); (b) a VxD of ours. Decided as (a), an independent review agreeing.
- **428. The printer ports.** (a) Through INT 17h (recommended); (b) the registers. Decided as (a), an independent review agreeing.
- **429. Another communications driver set in `SYSTEM.INI`.** (a) Left, and said (recommended); (b) replaced, put back by the uninstaller. Decided as (a), an independent review agreeing.
- **430. What a user sees of the communications driver.** Answered (maintainers: "Only when asked (Recommended)"); drafts: its file's name and description (with ` (RDC)`, D11), whether the installer sets it by default or only when asked, its words. Recommended: only when asked until section 5.7's readings are complete, then by default.
- **843 to 848**, step 3's (section 12.7): `/COM:n` and a number the BIOS claims; the claim asked at each call; FSC-0015's functions that name no port; the area and `req_ser` between the handler and the image; a port with no device; the time-out's count of ticks. Each decided under the maintainers' standing instruction by its recommended option, review pending.

## 11. Provenance

Nothing of WINUSB is copied by this record. WINUSB 1.4-pre's licence statements and the maintainers' answer on them are record 0013's, section 7.

| File of WINUSB 1.4-pre | SHA-256 |
|---|---|
| `src/core/userial.c` | `84fb25209e521af43dbf9c7acc53062b77df329f33b1dbf00149b8ee7b05656b` |
| `src/core/serchip.h` (in part) | `dd2a959015072f778a1ef16c749c1beb8105336b70cc0b146d6576ead464bfcf` |
| `src/dos/winstor.asm` (in part) | `277f5414891a80828c2f5430ae0524eff49812cc96e7d9c799bc9e37f302cf9b` |
| `src/inc/winapi.h` (in part) | `28db0eb19e2bf4cb089ca10a32725788eddf7e0dd5b628b8870965f6605bf870` |
| `src/win/wincomm.c` | `3b950dae51e8b60d28136a89f990b917973c475eb5d631e8f5b07808a97d8787` |
| `src/vxd/ser9x.c` (named only) | `51ea22e5f385fc12067edaf3b6dae151675dd876f715766d69284ce3ad6f3b06` |
| `src/vxd/winucom.asm` (named only) | `a7c44a883f059f7ddf39981d0650d5fc5a79521c66ead40f8982171b4133b476` |
| `src/tools/winsetup.c` (`comm_install`) | `5142f5350298ef278b8cec40f81f4c6489b04e37fd897794334097da791d1d57` |
| `MANUAL.md` (5b, Tests) | `906096e1b62d1b85173a3848491272240eb3367efcfc82df72b1ef86e123c12f` |

## 12. Step 3: the rings and INT 14h, as built

**What is built.** The host tests assemble `src/dos/rdcui14.inc`, new assembly
(section 7 is its record), written from section 3, the core's record's section 8 and
WINUSB 1.4-pre's `int14` as read (section 12.5). Steps 1 and 2 put request kind 12
in `rdcutest.h` and build the image's worker, including the core's `Rx` and
`TxPull`, as section 13.6 records. Step 2b includes the resident handler,
calls `ser_setup` at INIT, hooks INT 14h and reads `/NOSER` and `/COM:n`.

**Its initial size**, from NASM's listing of the test's assembly: 3,614 bytes, of which the area is 1,680 (16 + 2 x 64 + 2 x (512 + 256)) and the handler with its data 1,934, `ser_setup` among them. Section 7 estimated about 3 KB.

### 12.1 The area

A 16-byte header (`RSER`, the ports, the flags with `/NOSER`, `/COM:n`, the area's size, the rings' sizes), two port blocks of 64 bytes, and last the rings, 512 bytes in and 256 out a port (question 410), so that `/NOSER` can give them back. Each field of a block has one writer (question 846):

| Writer | Fields |
|---|---|
| The handler | The COM number (at INIT); the session and FOSSIL mode; the count of changes; the rate (a dword), data bits, parity and stop bits in a DCB's values; DTR and RTS; the break; the flow control as function `0Fh` gives it; a count of each side's purges; the transmit ring's write count and the receive ring's read count; the transmit purge boundary (section 13.6); a copy of each of the image's event channels below, as last answered |
| The image | The device's presence and a generation counted at each attach and removal; the change count last taken; the transmit ring's read count and the receive ring's write count; a byte while bytes are on their way; the modem lines; an event channel for each kind of line error (overrun, parity, framing, break) and for each modem line's changes (CTS, DSR and DCD at each change, RI at each end) |
| Neither, after assembly | Each ring's offset in the area |

The ring counts are free-running words, a ring's index the count less its size's multiples. The handler writes a byte into the ring before the count that covers it, reads a byte before the count that passes it, and writes each count whole by one instruction; a change of the settings is written before the change count. A channel is a byte the image moves on at an event only where it equals the handler's copy, and otherwise leaves pending; the handler answers a channel that differs from its copy, once, and copies it. So an event between two calls is answered at the next, whatever came after it (a change and its change back, an overrun and then a parity error, more events than a byte counts), and so that neither side clears a field of the other's (WINUSB 1.4-pre's line status byte and purge byte are written by both sides: `s14_lsr` clears what `ser_rx_one`, `userial.c` 157, sets, and an error set between the two is lost).

### 12.2 `req_ser`

`struct rdcu_req` as `req_dos` and `req_i13` have it, `+4` the linear address of `ser_rq`: the operation (1, one pass), its status (FFFFh until served, 0 once), the port's index, and the area's linear address. `rdcu_req_run` runs it by back-to-back timer calls with interrupts on between them (D34). In one pass the worker takes the port's change count where it moved (the line, the lines, the break, the flow control and the purges as the upper edge's calls, `RdcuSrOpen` for a session not yet opened), moves the transmit ring to the device, lets the core's `Rx` fill the receive ring, and answers. Nothing else of the handler's calls reaches the image: a pass is how the handler both hands over a change and waits.

### 12.3 The handler

- **The port.** `DX` the port, `DH` 0 and `DL` + 1 one of the ports' COM numbers; COM1 to COM4 asked again at each call: an entry at `40:00h` that is not 0 makes the number the BIOS's, and the call goes on to the handler found, as it came (question 844). Every other call goes on likewise. FSC-0015's functions that name no port (`07h`, `0Dh`, `0Eh`, `11h` to `13h`, `15h`, `16h`; `11h` has the cursor in `DX` and `16h` a far address in `ES:DX`) are served whatever `DX` holds while one of these ports is in FOSSIL mode (question 845).
- **The signature** `1954h` at the entry's offset 6 and `1Bh` at offset 8.
- **Sessions.** Every call opens the port's session if it is not open: DTR and RTS set and the change counted, so that the image raises them at its next pass, before any byte (S3). `04h` on an open session initialises it in place: both rings emptied (the receive ring's read count to its write count; the image advances the transmit ring's read count through the write count saved at the purge) and each purge counted for the core (S6), the flow control cleared, a break ended (FSC-0015, function `1Ah`), DTR raised with RTS as it was, the line kept, FOSSIL mode; `AX` `1954h`, `BX` `051Bh`. `05h` in FOSSIL mode returns the port to BIOS mode and leaves the flow control as it is, since the image would apply a cleared one with the next change of any kind and drop a hold the device asked for; the next `04h`, or the next `00h` in BIOS mode, clears it with the change it counts itself. `05h` counts nothing and makes no pass, so that nothing reaches the device, but where a break is in progress: FSC-0015 has `05h` end it, and that one change is counted and made (where the core's record, section 8, has `05h` send nothing, FSC-0015's rule is taken); in BIOS mode it is the PS/2 BIOS's modem control (`AL` 0, the lines into `BL`; 1, `BL`'s set). A session stays open across a removal; the image ends its own session at a removal and opens it again at the next attach with the settings the block holds (section 4, item 4).
- **Waits.** `01h` and `02h` in BIOS mode end at the time-out with `AH` bit 7; in FOSSIL mode they have none. Both end at once, `AH` bit 7, where the device is not there or its generation moved (S2), asked again after each pass before either ring is touched, so that a device put in during a pass is not served the old call; or where no pass can be made. `08h` ends on the same conditions, sets `AH` bit 7 on failure in BIOS mode and preserves `AX` in FOSSIL mode (section 13.9). `01h`, `0Bh` and `19h` put nothing where the device is not there (question 847).
- **The time-out** (question 848). `40:7Ch` and on for COM1 to COM4, 18 ticks a unit, one second where the byte is 0 or the port has none; counted from the whole tick count (`40:6Ch`, a dword) at each pass, a count that went back (midnight, or a program that set it) counted as one tick.
- **No pass** is made, and the call is answered from the rings alone, where the gate refuses (record 0002, sections 4.16 and 4.17), the request was not served, or the call came while the image is entered (`busy`), while the interface's call, a device request or an INT 13h transfer is being run, or inside a pass of this handler's (section 3, "Where it may run"). The handler runs with interrupts off except inside a pass.
- **The status.** `03h`'s `AH`: bit 0 a byte to read, bits 1 to 4 the errors reported since the last answer, bit 5 room to send, bit 6 all sent and nothing on its way; in FOSSIL mode bits 0, 1, 5 and 6 only. `AL`: the lines in bits 4 to 7 and in bits 0 to 3 whether each changed since the last answer (RI: ended), from the image's counts; none with no device, its counts taken as answered; in FOSSIL mode bit 3 always set.
- **The other functions.** `00h` the line (FOSSIL mode: rate codes 000 and 001 are 19,200 and 38,400; the stop bit with 5 data bits one and a half, as FSC-0015 has it), `AX` the status; `06h` DTR; `07h` `AX` `121Ch`, `DX` 55; `09h` and `0Ah` the purges; `0Bh` `AX` 1 or 0; `0Ch` the next byte or `FFFFh` after one pass; `0Dh`, `0Eh` INT 16h; `0Fh` the flow control, bits 0, 1 and 3 kept apart for the core's logic (S5); `10h` `AX` 0, Ctrl+C and Ctrl+K not looked for; `11h`, `12h`, `15h` INT 10h; `13h` INT 29h; `16h` `AX` `FFFFh`; `14h` and `17h` nothing; `18h` and `19h` the blocks, each ring count written once after the bytes, two runs across the ring's end; `1Ah` the break; `1Bh` 19 bytes: FOSSIL 5.0, the name `RDCUDOS USB serial port` (a draft, question 417), each ring's size and room, 80 by 25, and the line as set, as `00h`'s `AL` gives it, the rate's code from the table of the port's mode, else from the other's (S4). A function above `1Bh`: `AX` `FFFFh`.
- **The COM numbers** (`ser_setup`, question 411): from `/COM:n`, or 1, each number from 1 to 4 whose word at `40:00h` is not 0 passed over (question 843); the table and the count at `40:10h` are not written.

### 12.4 How it differs from WINUSB 1.4-pre's `int14`

S2 to S6 are not carried (sections 1.1 and 12.3). Beside them: WINUSB fills a free entry at `40:00h` and the count at `40:10h` (`ser_setup`, 5835 to 5921), where question 411 leaves the table; it serves `DX` below 16 and does not ask the table at a call; it answers `0Dh` to `15h` only by `DX`; its time-out (`s14_tostart` and `s14_toover`, 2392 to 2431) is the low word's difference from the wait's start, which at midnight, when the count goes back to 0, is near FFFFh and ends the wait at once; its `19h` writes the transmit count after each byte; its `04h` empties no ring and leaves the flow control and a break; its modem status takes the changes its core (`userial.c`, `ser_msr`, 85 to 98) gathers into the modem byte, which the handler clears (`s14_msr`), the byte written by both sides; its `00h` takes the stop bit as two for 5 data bits. Those of its faults that come with code new since 1.2 are not faults of code that arrived here; nothing of it is brought in (D3 holds).

### 12.5 What was read

WINUSB 1.4-pre's `src/dos/winstor.asm` 2208 to 2789 (`int14` and its helpers) and 5829 to 5921 (`ser_setup`), and `src/core/userial.c` 145 to 265 (the receive ring's writes, the transmit pull, the settings' apply), their SHA-256 as section 11 gives them. FSC-0015, "Fundamentals of FOSSIL implementation and use", version 5 (FidoNet Technical Standards Committee), its functions `00h` to `1Bh`: the signature `1954h` at the entry's offset 6, then the highest function; `00h`'s bits (1.5 stop bits with 5 data bits); `03h`'s bits; `04h` raising DTR and keeping the rate; `05h` leaving DTR; `07h`, `0Fh`, `10h`, `16h` (`ES:DX`); `1Ah` (an initialisation or its end ends a break); `1Bh`'s structure. FSC-0015 says nothing of a function not supported; `AX` `FFFFh` is WINUSB's answer.

### 12.6 How it is tested

`tests/arith/ser14test.py` assembles the file between a stub of the shell's data (`busy`, `api_busy`, `req_dos`, `req_i13`) and runs it on `tests/arith/i86.py`'s machine, its instructions extended for this test (memory operands, the segment registers, INT and IRET, PUSHA and POPA, REP MOVSB, MOV of a 32-bit register's immediate, the upper half of the 32-bit register kept by a 16-bit move) and held by a self-test of its own, the handler reached through the vector table as a program reaches it, `ECX`'s upper half set before each call so that the request's kind must be set whole. `rdcu_gate` and `rdcu_req_run` are trapped: each call of `rdcu_req_run` is one pass of a fake worker that checks the request block and the arguments, takes the change count's fields as operations, moves the rings and moves the BIOS tick on. Every call is checked for the registers it does not answer in, the caller's flags as the machine keeps them (CF, ZF, SF, IF, DF and OF; some cases with several of them set), the order of the writes (each advance of a ring count published only bytes written before it) and that nothing is written in the image's fields or the header. The cases: the core's record's compatibility list (section 8 there) but the image's part of a removal, the ring's wrap with the counts across FFFFh, the time-out (each port's byte, midnight, the count set back by small and large steps, the low word's wrap, COM5), the device replaced inside a waiting call's pass, the modem lines' pulses and line errors of several kinds between calls, 256 changes of CTS and 256 overruns between two calls (a count moved on at every event would be back at the answer's copy), a break ended by `04h` and `05h`, the calls that may make no pass, INT 14h made from inside a pass, the COM numbers, and every other function. Then five altered copies, S2 to S6 put back, and six that break the order of the writes, each of which must fail. Both builds run it. The record of the run is `docs/testing/dos-serial-int14.md`.

### 12.7 Questions (843 to 848)

As the roadmap words them; each decided under the maintainers' standing instruction by its recommended option, review pending.

- **843.** `/COM:n` and a number the BIOS's table claims: passed over to the next free one (recommended), or taken.
- **844.** The claim asked at each call as well as at INIT (recommended), or at INIT only.
- **845.** FSC-0015's functions that name no port (`07h`, `0Dh`, `0Eh`, `11h` to `13h`, `15h`, `16h`): served whatever `DX` holds while a port is in FOSSIL mode (recommended), or by `DX` as WINUSB.
- **846.** Between the handler and the image: the area with one writer for each field, a change count, and `req_ser` as one pass (recommended), or a request for each operation.
- **847.** A port with no device: `01h`, `0Bh` and `19h` put nothing and answer at once (recommended), or the bytes kept for a device to come, as WINUSB.
- **848.** The time-out counted from the whole tick count's changes, a count that went back counted as one tick (recommended), or as the low word's difference from the wait's start, as WINUSB.

### 12.8 Open

The include line, the request kind, `ser_setup`'s call, the hook and the switches (the change after step 10); the worker and the core's callbacks (step 2); the readings (step 4).

## 13. Remaining work, the steps, and what each repository gives

Question 1173 puts the DOS and real and standard mode parts in the first release. The enhanced mode parts come with Phase 7 and Windows 95 VCOMM comes with Phase 11. This section is the plan for the rest, written before its code; it adds questions 1035 to 1037 (section 13.5), takes questions 1027 and 1028 of record 0035, section 13.5, for this record too, and changes nothing decided above.

**Read for it.** This repository at `42cfa71e`: a search of `src/dos` for `rdcui14`, `req_ser` and `NOSER` outside `rdcui14.inc` (none in a C, assembly or include file; `src/dos/README.md` names the file); `src/dos/rdcui14.inc` 63 and 250-260 (`SP_SEQ`, counted after every change of the block's settings) and 645-655 (`04h` keeping the line); `src/include/rdcuapi.h` (its function codes, the highest `0064h`); `src/comm`; record 0002, section 4.47.3. WINUSB 1.4-pre's `src/inc/winapi.h` (SHA-256 as section 11) 265-310 and 551-609 (its function codes: `0070h` to `0076h` its own device calls, no function for the serial ports, whose area its programs find in its control block). rdc-usb-class-drivers at `dev` `ad24448e`: `src/class/serial/rdcusrcl.c` 21-24 (the settings `RdcUsbSerialRxTransfers` 8 and `RdcUsbSerialRxSize` 4,096) and 28-32 (the class table matches CDC ACM by its class; a bridge's rows are its module's, which the host matches by the ids it installs), `src/adapt/rdcuclcb.c` 63-67 (the binding by interface class and subclass), the folders of `src/manufacturer/serial` (`ftdi`, `pl2303`, `cp210x`, `ch34x`), `src/adapt/rdcuclch.c` 317-341 (on the contract a setting is the host's answer by its name, through the host's callback), its record 0013, section 16.5. Nothing was run for this section.

### 13.1 Where it stands

| Step | At `42cfa71e` |
|---|---|
| 1, 2 | Not built |
| 3 | Built, host-tested, not in the driver (section 12) |
| 4 to 6, 8 | Not built |
| 7 | Begun: the queues, flow, events and notifications (`src/comm/rdcucomq.c`; questions 855 to 857); the exports and the UARTs' settings read (`docs/testing/comm-exports.md`; questions 852 to 854). Step 7a's UART code is built and tested in the host model (`docs/testing/dos-host-comm-uart.md`). Step 7b's interrupt entry and vector helpers are assembled and host-tested (`docs/testing/dos-host-comm-isr.md`). Step 7e part 1 supplies the portable dispatch and its host model. Part 2 builds the Windows entry and link and checks the image on both hosts (`docs/testing/comm-windows-glue.md`). Step 7f builds the comparison program and checks the host comparer (`docs/testing/comm-test-program.md`). |

### 13.2 What the record still leaves open

- **Q1. The change after step 10.** Section 12 left the include line, the request kind, `ser_setup`'s call, the hook and the switches to a change after record 0002's step 10. Step 10's parts are on `dev` (record 0002, sections 4.47 to 4.47.3), the image on the contract built beside the seam image; the change goes into the image record 0035's question 1027 names.
- **Q2. Section 4's asks, as they stand now.** Item 2 is met on this host: the contract's services are `src/dos/rdcusvc.c`'s, and storage and HID already run through the class adapter on the contract (record 0002, section 4.47.3), so serial is not the first core there. Item 6 is met: the CH34x module is in rdc-usb-class-drivers (`src/manufacturer/serial/ch34x`; its question 211). Item 7 needs nothing where `/NOSER` leaves the serial class table unregistered, as step 2b proposes, which leaves every serial device alone. Item 1 stands: the core's record left a host with no thread's parks of a waiting close out of its engine's slice (its section 16.5); whether a later slice reads it is not read here. Items 3, 4, 5 and 8 stand.
- **Q3. The transfers' settings.** Question 412's figures were to come from this host's `OsGetConfig`, a seam service; on the contract the host answers a setting by its name. Question 1036.
- **Q4. The ports' functions** (question 413) are divided between the DOS view (record 0047) and the communications driver's kick and access to the area (section 5.3). Question 1035.
- **Q5. The communications driver's build.** Only `rdcucomq.c` is in `src/comm`. Question 1037.
- **Q6. 386 enhanced mode** (section 5, the rows with Phase 7) and **Windows 95** (section 6, task 14.7, with Phase 11) wait for those phases.

### 13.3 The steps

Sizes as record 0035, section 13.3, gives them: estimates in lane-hours, guest readings not counted. The step numbers are section 8's, with letters for the parts added here.

| Step | What | Repository | Depends on | Size |
|---|---|---|---|---|
| K1 | The core's host with no thread read with the core: a waiting `RdcuSrClose` and `Detach` parked and ended, a session's teardown at a removal (section 4, item 1; its record 0013, section 16.5); a bound on one step of one operation and one pass over at most four ports stated (item 8) | rdc-usb-class-drivers | - | 4 |
| 1 | `src/class/serial` and `src/manufacturer/serial` in `src/dos/class.commit`'s folders and its check | rdc-usb-dos | - | 1 |
| 2 | The serial core in the image of the contract: its class table bound, the settings of question 1036, the glue in `src/common` (the core's `Rx` and `TxPull` to the area, the worker serving `req_ser`, a session ended at a removal and opened again at the attach), `sermodel.c` (section 8) with K1's parks checked on the host; Batch 1 measures the longest interrupts-off interval for one serial operation step and one full serial pass (task 1.14); the image measured and `RDCU_POOL_MAX` set again (record 0035, question 1028) | rdc-usb-dos | 1, K1; record 0035, question 1027 | 7 |
| 2b | Q1's change: `rdcui14.inc` in the resident part, `ser_setup` at INIT, the hook of INT 14h, `/NOSER` (the serial class table not registered, the rings given back) and `/COM:n` with the switches' and settings' checks, the line at loading (question 417) | rdc-usb-dos | 2 | 4 |
| 4 | The bridges bound: the chips' modules linked (FTDI, PL2303, CP210x, CH34x), a row of the vendor class registered with the binding for the bridges, filtered by the host by each module's ids (the binding matches by class and subclass alone, `rdcuclcb.c` 63-67), beside the core's CDC ACM row, and the interface set each binds, so that each bridge reaches the serial core; binding tests for each family, a composite device and `/NOSER`; their vectors run in both builds; the image measured again (question 1028) | rdc-usb-dos | 2 | 4 |
| 5 | The stop at `1605h` and before an APM suspend: every session ended by `Gone`, INT 14h answering at once while the gate is closed, the attach after `1606h` (section 5) | rdc-usb-dos | 2b | 2 |
| 6 | `docs/using` and the settings check | rdc-usb-dos | 2b | 2 |
| 6b | The ports' functions (question 1035) and the DOS tool's view of the ports (task 14.8) | rdc-usb-dos | 2b | 6 |
| 7a | The UARTs over a register model of the 8250, 16450 and 16550A (section 5.3) | rdc-usb-dos | question 1037 | 10 |
| 7b | The UART's interrupt entry and vector helpers in NASM (`src/comm/rdcucomi.asm`), assembled and run on `tests/arith/i86.py` (sections 5.7 and 13.3.1) | rdc-usb-dos | 7a | 6 |
| 7c | The printer ports through INT 17h (question 428) | rdc-usb-dos | 7e | 4 |
| 7d | The USB ports in the driver: the area by selector, the kick, the timer (section 5.3) | rdc-usb-dos | 6b, 7e | 5 |
| 7e | `RDCUCOMM.DRV`: part 1, portable dispatch for ordinals 1 to 15, 17 to 20 and 100, with the modes of section 5.5 and task switching of section 5.6 (section 13.3.2); part 2, the Windows entry, bounded WEP cleanup, task deadlines, task-side notification and export address checks, built on both hosts; enhanced-mode UART refusal and idle notification delivery open for main; guest readings owed | rdc-usb-dos | 7a, 7b | 8 |
| 7f | `RDCUCMT.EXE` and the answer-file comparer (section 5.7), built and checked on the host; the Windows COMM comparisons are owed ([test record](../testing/comm-test-program.md)) | rdc-usb-dos | 7e | 6 |
| 7g | Built: the opt-in installer and uninstaller (questions 429 and 430), [user steps](../using/win3-comm.md) and [host readings](../testing/comm-installer.md) (task 14.11) | rdc-usb-dos | 7e | 4 |
| B3 | 386 enhanced mode with Phase 7: the VxD's serial instance over the same rings, a port's owner (question 414), the driver's USB ports there; Windows for Workgroups 3.11's reading first (section 5.5) | rdc-usb-dos | Phase 7 (record 0010) | 10, rough |
| B4 | Windows 95 (task 14.7) | rdc-usb-dos | Phase 11 | not sized |

The original step 2 exit wording follows.

> The serial core in the image of the contract: its class table bound, the settings of question 1036, the glue in `src/common` (the core's `Rx` and `TxPull` to the area, the worker serving `req_ser`, a session ended at a removal and opened again at the attach), `sermodel.c` (section 8) with K1's parks and the step's bound measured (task 1.14); the image measured and `RDCU_POOL_MAX` set again (record 0035, question 1028)

rdc-usb-dos's part before B3: 69 lane-hours, of which the communications driver (7a to 7g) is 43; rdc-usb-class-drivers': 4 (K1).

#### 13.3.1 Step 7b, new assembly

`rdcucomi.asm` is the interrupt entry of question 1037(a) and section 7
(D43). Windows keeps its `_COMIRQ` code and DGROUP fixed and resident. Each
IRQ has its own entry and a slot for its previous DOS vector, PIC bit and
port records. The Windows 3.1 DDK COMM sample's `IBMINT.ASM`, `COMHandler`,
provides the shared-port walk and the rescan after a port reports work.
IRQ 3 and IRQ 4 can each take two ports. On a shared line, the entry
repeats a productive sweep until an idle sweep or a limit of four total
sweeps. At the limit, if the last sweep reported work, it sets the
retry_irq byte at offset zero of both port records. The C UART tick
consumes that byte through the same drain used for the C service limit.
Both ports can need a retry because a later visit can leave the earlier
UART asserting the edge-triggered line.

The entry saves the 16-bit general and segment registers and keeps the
saved flags and return address on the interrupted stack. A 1,024-byte
stack in DGROUP gives the far C call room independent of the interrupted
program; SS equals DS so Watcom can address stack locals through near
pointers. One resident guard protects that stack. A reentered call returns
with its frame restored; the active entry owns the EOI. DF is clear on the
C call. The original mask bit and saved vector segment decide EOI
ownership after either an idle or a claimed walk. The entry sends a
specific EOI and returns by IRET if the line was masked or if it was
unmasked with a zero saved segment. IRQs below 8 get one EOI on the master;
IRQs 8 to 15 get one on the slave first and one on the master's cascade
level 2. If the line was unmasked and the saved segment is nonzero, the
entry chains with the original interrupt frame, registers and entry flags.
A previous handler on an unmasked line must acknowledge every interrupt
it receives, as a conforming ISR does, even if its own sweep finds no
work. The DDK sample can chain without EOI when its own sweep finds
nothing (IBMINT.ASM 257-290), which can leave an IRQ claimed by RDC in
service. Acknowledging before chaining could let the previous handler's
non-specific EOI clear a different in-service level. Giving
one handler ownership also ensures that an idle IRQ on an originally
masked line gets acknowledged. The host model retains the in-service
bits across deliveries and checks both ownership paths with a different
level already in service. IRQ 7 and IRQ 15 first read
bit 7 of the corresponding 8259A in-service register (OCW3 0Bh), then
select the request register again (OCW3 0Ah). A spurious IRQ 7 returns
directly. A spurious IRQ 15 sends the master cascade EOI only and returns.

Step 7e supplies `int __far __cdecl rdcu_comm_service(struct rdcu_ur __far *ur)`
with Open Watcom's large or medium 16-bit calling convention. The symbol is
`_rdcu_comm_service`. The entry pushes the port segment and then its offset
and drops the two words after the far call. AX reports whether the port
handled work. The C wrapper obtains the driver's interrupt-safe time and
calls `rdcu_ur_isr(ur, now)`. The interrupt-time C path uses 16-bit
registers, has no stack checks, and makes no DOS or Windows calls. The
final link and guest readings must verify residency, stack use and DOSX
delivery. The standard-mode and 386-enhanced-mode guest readings must
each include a line left unmasked at install by a serial mouse driver
on the same IRQ. Check that the PIC's in-service bit for the delivered
IRQ clears afterward, including when only RDC claims the IRQ.

**Unmasked line at open: trust, or refuse?** Trust the previous handler
with the stated install-time precondition; if it cannot be met, refuse the
install; the alternative policy would leave all unmasked lines unhooked.
**Taken for the work: trust**, the recommended option, not the maintainers'
own choice and open to them. The step 7e guest readings include a serial
mouse driver sharing the IRQ and check the PIC's in-service state.

At the first-install call, the installer or host is responsible for
refusing an unmasked line with a previous handler unless that handler
acknowledges every delivered interrupt, even when its own sweep finds no work.
The optional dispatch host callback `line_ok` can refuse that call
before the vector is installed. A null callback trusts the host.
A prior handler that does not acknowledge every interrupt it receives
remains subject to the open maintainers' question above.

The far register helpers `rdcu_com_install` and `rdcu_com_remove` take
the IRQ (1 to 15) in AX and the port record in DX:BX. DX is nonzero.
For installation after a probe, CX carries the original PIC mask byte
and `PROBE_HELD`. CX is zero for reactivation.
They return 1 for success or 0 for rejection in AX, preserving the other
registers and flags. The caller runs them in task context, with the port
quiet on installation and quiesced on removal. The first installation
masks the line, saves and sets its DOS vector by INT 21h functions 35h and
25h, and unmasks the line on reactivation. After a successful UART
probe, dispatch holds the line masked across interrupt-state restoration
and the vector call, then unmasks it after the call succeeds. The helper
uses the pre-probe mask bit for last-close restoration and normal EOI
ownership. Probe and installation failures restore the saved bit
before returning. Holding the mask through vector installation closes
the absent-handler case on a successful open. The installed entry takes
the delivery and sends its specific EOI when the saved vector segment
is zero. An originally unmasked line with a prior handler chains to
that handler with the in-service bits intact, including for an edge
latched by the probe. The dispatch test observes the mask and the
delivery target when IF is restored. The interrupt-entry test checks
the mask hold and normal EOI ownership.

On the last close or when detach-all removes
an open port, the helper masks the line, puts back the old vector as
found by function 25h, including a zero segment, and restores just the
saved mask bit. With IRQ 4 initially unmasked, the host model checks
restoration with a zero segment and both zero and nonzero offsets. It
covers last close, detach-all with the port still open, and detach-all
after close. The DOS path
lets DOSX take the vector in standard mode (sections 5.5 and 5.6).
A second port and the first of two closes only change the slot. The
first slave hook unmasks master IRQ 2 and its prior state is restored
after the last user of the bit closes. A direct IRQ 2 hook participates
in this ownership so closing it cannot cut off a slave hook. Step 7e
uses the same helpers for standard-mode suspend and reactivate.

The DDK rotates master PIC priority in standard mode on open and close,
and rotates it again on reactivation (IBMSETUP.ASM 934-938, 1303-1307
and 2197-2198). Step 7b leaves priority as found. The standard-mode
guest reading covers receive overruns under competing interrupt load,
including after reactivation.

The interrupt entry passed 6,407 host checks, with all 55 altered copies
refused. See [the interrupt entry test record](../testing/dos-host-comm-isr.md).

#### 13.3.2 Step 7e, portable dispatch

Part 1 adds `rdcucomd.h` and `rdcucomd.c`, with one resident queue,
UART record and event block per COM1 to COM4. The event word is updated
during interrupt service and its full MSR shadow is at byte 35
(`IBMCOM.INC`). `cevtGet` returns the full word and clears only the
requested bits (`IBMCOM.ASM`, `$EVTGET`). Where the queries apply
(section 5.2), `GETBASEIRQ` returns base in
AX and IRQ in DX, with both words FFFFh for unresolved UARTs and both
zero for USB. The maxima are the DDK's highest IDs, 03h and 82h. An
assigned USB number takes precedence over a UART. Assigned USB ports
and LPT1 to LPT3 have no backend yet and fail open with `IE_HARDWARE`.
Steps 7c and 7d supply those backends.

Task-side C builds with `-zu` and does not assume SS equals DS. Dispatch
uses resident scratch fields for callback outputs and temporary DCB,
status and receive-byte storage. Task calls are serialized and scratch
shared with queue work is used under interrupt exclusion.

The host provides the BIOS COM table, the PS/2 and FIFO-key flags, the
[386Enh] keys and the UART ownership check for the mouse or virtual
communications device. Dispatch validates the DCB before installing a
vector. Dispatch masks the PIC bit and reads IER with DLAB clear,
then restores LCR. The UART is idle if all IER enable bits are clear,
regardless of OUT2. The UART model checks both IER states with OUT2
asserted. The dispatch model checks that an enabled IER prevents
probing and that opening an idle port preserves the original MCR
through the probe. The task-side vector callback uses the DOS route
for DOSX in standard mode. Dispatch keeps the successful probe's PIC
mask in effect until the vector is installed, as described in section
13.3.1. With no RDC slot hooked on an unmasked line, a supplied
`line_ok` callback can refuse the open before the probe touches OUT2.
A null callback trusts the host to meet the precondition for ordinary
IRQ delivery.
The step 7e guest readings verify this precondition in standard mode
with a serial mouse driver sharing the IRQ. They check that the PIC
in-service bit clears after delivery, including when only RDC claims
the IRQ.

Close and suspend gate the UART while its vector is still installed,
then let the PIC deliver any request latched by the OUT2 transition.
This also lets a shared UART's pending request run. Suspend stops
feeding the hardware transmitter and shares one 30-second budget
between draining it and waiting for IRQ delivery across all ports.
Close uses the remaining transmit no-progress budget for IRQ delivery.
The final decrease in queued output refreshes the budget even when
the transmitter is already empty at that observation. A transmit
timeout, including a DCB modem timeout, ends that wait.
At an expired deadline an enabled caller still gives an immediately
deliverable request one interrupt window. If the request remains
pending, dispatch keeps the hook and restores the UART.

Reactivation rewrites the UART settings. The Windows 3.1 path records
an overrun on each resumed port. On Windows 3.0 the queue and the UART
line status supply their respective errors, as in the stock reading and
the Windows 3.0 DDK's `ReactivateOpenCommPorts` and `InitAPort`.
The dispatch model checks an idle retake, a full software queue, and a
reported hardware overrun separately. It also checks escape functions
8 through 11 with and without a pending error on an open 3.0 UART
(`IBMCOM1.ASM`, `$EXTCOM`) and checks the 3.1 query results, including
both words of the base and IRQ reply. A rejected rollback removal keeps
the slot owned and quiet. A failed reactivation or another suspend retries removal of all
such slots. A successful removal restores the saved DOS IER after
restoring its vector ownership. If a failed suspend also fails to
reacquire a detached port, a later suspend drains and hands off the
still-active ports. It leaves detached ports with DOS and handles
quiet retaken slots through rollback. The host model exercises this
retry with reacquisition still blocked and close with OUT2 delivery
delayed after the final decrease in queued output.

Close applies the DCB modem-hold time-outs and the 30-second DDK
no-progress deadline to the software queue and shifter. Modem-hold
timestamps, UART ticks and the close deadline share the BIOS tick
clock, so a DCB time-out can expire while SYSTEM callbacks are stopped.
Close discards new ordinary RX traffic while still processing incoming
XON and XOFF. On an owned UART, close releases receive backpressure
before draining the transmitter, so any XON owed for a transmitted
XOFF leaves the shifter before a successful handoff. Unread input and
its pending receive notification stay queued until IRQ handoff succeeds.
A rejected handoff leaves both available to the still-open port and
restores the receive throttle saved before the drain. If close queued an
XON that has yet to reach the UART, rollback withdraws it and restores
the original debt at XonLim. If the XON reached the UART, rollback queues
the saved XOFF again under the normal transmit holds, even if SetCommState
changed or disabled the software flow settings. An XOFF withdrawn at
the start of close is also queued again. The UART restores DTR and RTS
from the rolled-back queue when restoring OUT2, before enabling IER.
The host model exercises both close-generated XON paths and observes
each MCR write at rollback to catch a transient RTS assertion.
A transmit timeout still drops the lines and frees the port if IRQ
handoff succeeds.

After close releases a UART, CEVT exposes the same resident per-port
block with the event word at close and the last modem status read.
SETQUE leaves both fields intact while the port is closed. CEVTGET
returns zero while closed. Reopening starts with a clean event
word and refreshes the modem shadow from the UART. Escapes, flushes and
break calls return the record's error word, zero after a close.
Windows 3.1 keeps its escape
queries 8 through 11 on both the direct ID and its wide alias. They
return 82h, 3 and IRQ:base (for both 10 and 11), respectively.
CTX accepts the first immediate character and returns 4000h while
that slot stays occupied, including across a stale-ID flush.
Reopening discards the stale slot.
STACOM answers from the record, with a null COMSTAT or a COMSTAT.
EnableNotification answers 1 and registers nothing. These calls do
not access the UART. The stock escape results for functions 2 through
6 carry incidental DX values of 5 or 4. RDC returns a zero high word.

GetDEB finds a DEB for COM1 to COM4 and LPT1 to LPT3 whether or not
the port is open, so these answers hold for any of those records that
is not open: closed or never opened, and whichever backend serves the
COM number. A closed USB port keeps its event block at its close
values, as a UART does, and CEVTGET reads that word and clears the
requested bits on any COM port that is not open. A closed LPT port
gives no event word and 4000h for CTX, and keeps the error word close
latched. An LPT port,
open or not, raises no WM_COMMNOTIFY: the stock driver has no printer
events, so a registered window gets neither CN_TRANSMIT as the printer
drains nor CN_EVENT on a printer error. EnableCommNotification still
answers 1, as `$ENANOTIFY` does. COM5 to COM9
have no DEB in the stock driver and stay invalid while not open. The
stock driver's writes to a port that is not open (the LCR, the MCR,
the printer reset and output through I/O base zero) are not copied.

CTX, STACOM, CEXTFCN, CFLUSH, CEVT, CEVTGET, CSETBRK and CCLRBRK
take the low byte of a nonnegative Win16 ID. For example, 0100h
selects the same COM1 record as 00h, including its occupied immediate
slot after close. Negative IDs keep their invalid-device behavior.

The comparison records two direct INICOM differences:

- Without SETQUE, RDC returns IE_MEMORY (-4). The DDK requires SETQUE
  first. Stock 3.0 returns success and the probe then calls TRMCOM.
  Stock 3.1 standard mode faults with no queues.
- With the port already open, RDC returns IE_OPEN (-2) to protect the
  live port from reinitialization. Stock 3.0 returns success on the
  direct call. USER checks for a duplicate before calling INICOM.

Block calls move up to 16 bytes per exclusion interval
from the data or space available at entry. Block read checks the error
word at entry. An error latched while copying stays pending for stacom
and the read finishes its original snapshot. Successful byte enqueue
returns zero, and stacom still reports latched errors. cevt changes
only the future event mask. getdcb returns the resident DCB address
for a valid UART ID before open and after close. On a full transmit queue, sndcom returns the accumulated error word
under the same exclusion as the enqueue (IBMCOM.ASM, SendCom50).
Task operations that can rearm triggers collect the pending causes
under exclusion before the operation and after each interrupt window
in a block transfer. The dispatch combines those causes with any
raised by the operation, then posts once after restoring the flags.
The host model raises a same-port transmit cause between write chunks
and a receive cause between read chunks. The next chunk rearms the
trigger, and each call still posts its saved cause once.
Registering or disabling notification replaces the old subscription.

Part 2 builds the far service wrapper of section 13.3.1, USER and DOS
callbacks, the SYSTEM timer, the NASM library entry, the Windows export
file and WEP, the link and import list on both build hosts. The new
`rdcucoml.asm` contains the library entry, the KERNEL `__0040H` selector
fixup, the BIOS INT 15h/C0 PS/2 query and the SYSTEM timer entry. The
entry saves flags and registers, loads DGROUP and switches to a fixed
512-byte driver stack with a reentry guard before calling the C timer
body. The UART IRQ, timer and task paths read the same clock derived
from the BIOS tick at 0040h:006Ch under exclusion. A backward count
advances the clock across midnight when valid counts straddle the
boundary within 1,024 elapsed ticks (about 56 seconds). This covers
a call lasting through the two-second USB deadline or the 30-second
UART stall limit, including when neither side is sampled in the
last or first 32 ticks.
Other backward changes rebase the clock with zero elapsed time,
preserving active deadlines. The IRQ makes no Windows call. Foreground
close and suspend deadlines advance even when SYSTEM stops calling the
timer. The host model checks the finite CTS time-out with a stopped
SYSTEM timer and the BIOS tick conversion across midnight and after a
backward clock correction during an active CTS hold. The host model
feeds the correction and the following forward ticks through the same
clock update that saves the last count for the Windows driver.
The normal trmcom drain and PIC handoff rules still apply.

The timer services each of four UARTs at most once per turn. Pending
notification causes stay in the resident queue until the next task-side
dispatch for that port which collects notifications. USER is called
from that task after interrupt exclusion is released. IBMINT.ASM's
notify_owner uses the DDK's bimodal callback interface. Main is to
decide how to provide idle WM_COMMNOTIFY delivery in a Windows context
supported by this driver. Until then a client which waits solely for
WM_COMMNOTIFY can miss delivery until its next call into COMM.

WEP inhibits timer work and cancels the SYSTEM timer before detaching
any UART. The unload path suppresses notifications, gates owned UARTs
without waiting for transmit or a pending edge, and restores all
installed IRQ vectors, mask bits and cascade ownership from the
assembly hook table. This uses the same last-user restore code as
normal close. The portable dispatch then restores saved UART state
or a quiet retake's saved DOS IER. A UART already handed back to DOS
is untouched. The host model checks these cases, including a stalled
shared line after a rejected normal close.

The export table follows question 852. The Pascal wrappers use the
DDK's `CCOM.ASM` interface. `cevt` returns the far address of the
resident event word and `cevtGet` returns the word with the clear mask
applied to the stored copy. The BIOS COM numbers are read live and a
withdrawn entry blocks opening the corresponding base when the driver
saw that base at load. The dispatch also refuses a port with any
IER enable bit set. Enhanced-mode UART opens return IE_HARDWARE before UART
or PIC access. The DDK's VCD acquire/release route (IBMSETUP.ASM, GetCOMport386 and
ReleaseCOMport386) depends on COMDEB and a ring-0 interrupt callback.
No compatible ownership route was established for RDC's port records.
The maintainers' decision for step 7e: the refusal stays and no ownership
path is built in 7e, since 386 enhanced mode belongs to step B3 with
Phase 7 (question 414). In 386 enhanced mode the driver serves the USB
ports only after B3; standard mode and real mode are served now. The user
document of step 7g says so.

The [dispatch test record](../testing/dos-host-comm-dispatch.md) and
[Windows glue record](../testing/comm-windows-glue.md) give the host
readings. The guest readings must verify DOSX delivery and the Windows
export results against section 5.7. In standard mode, verify the trust
policy with a serial mouse driver sharing an IRQ left unmasked at install
and check that the PIC in-service bit clears after delivery, including
when only RDC claims the IRQ. In enhanced mode, verify the open refusal,
including with a DOS box owning the port. Steps 7c and 7d owe
the printer and USB backends. Step 7g adds installation, removal and the
user document.

#### 13.3.3 Step 7f, COMM answer files

`RDCUCMT.EXE` calls USER's communications APIs and uses the required
DDK ordinals for initialization, live queue replacement and character
I/O. It asks the loaded COMM module for named optional entries.
Given no command line, it reads `C:\RDCU\CMT.ARG` in the same port and
answer path form. The file must contain one line of plain ASCII. Ctrl-Z
ends the line. This lets an unattended test use it as the SYSTEM.INI
shell, since Windows 3.x does not pass shell= arguments. A missing,
unreadable or invalid line shows the usage box.

The port and path may be followed by `SAFE`, `NOMODEM` and `PEERLOG`,
once each and in any order. `SAFE` skips `no-queues` because the stock
Windows 3.1 standard mode driver faults on INICOM without SETQUE.
Use `NOMODEM` with a TCP serial peer that cannot drive CTS, DSR or DCD.
The probe still measures receive and transmit delivery and uses the
received bytes to sample event delivery where notifications are available.
Both captures must record the modem skips in case order. Each capture
that reaches notification delivery must also record the event skips in
case order. The comparer reports these skips as unmeasured. The
controlled transitions `modem-low`, `modem-high`, `event-low` and
`event-high` are owed on a real or host-tty serial peer that can drive
those lines.

With `PEERLOG` in real or standard mode, the probe writes
`RDCUPEER <phase>|<instructions>` followed by LF to I/O port 0E9h
before each peer message box. It uses the phase and instructions as
passed. The answer rows and prompts stay the same. Check the parser,
the Win16 build and its imports on the host. In a guest, read the
debug console in both modes with and without the word.

The probe commits each complete answer row through DOS INT 21h function
68h, passing the Win16 file handle in BX, then requests a disk reset
through function 0Dh to flush a write-behind cache. It ignores errors
from both calls. A hang with interrupts off can still lose rows if the
cache ignores the reset. The row format and write-error handling stay
the same. Build with warnings as errors, check the imports and run the
comparer self-test. In a guest, check which earlier rows a hung capture
leaves after restart.

The capture includes the Windows version and mode, target port and
loaded driver identity. Controlled peer steps and explicit status
samples establish the preconditions for data, hold and error cases.
The hidden window counts receive, transmit and event messages on
successive stimuli. The comparer checks coverage and prerequisites
before allowing any agreed difference. An agreed difference found on
one Windows version, mode or kind of target port names that scope in
its entry, read against the capture header, and fails elsewhere. Stock
bytes printed on a closed LPT handle are allowed only in Windows 3.1
and only as the stock capture's closed-handle writes account for them.
The [test record](../testing/comm-test-program.md)
gives the commands, capture format and the normal shutdown and restart
procedure for WEP. The section 5.7 Windows comparisons are owed.

### 13.4 What each repository gives

**rdc-usb-class-drivers**, asked, nothing changed there by this record: K1, section 4's items 1 and 8; nothing else (Q2), the bridges' rows being the host's by that core's own rule (`rdcusrcl.c` 28-29). **rdc-usb-core**: nothing; serial uses bulk and interrupt transfers, which the contract has.

### 13.5 Questions 1035 to 1037

Each is decided under the maintainers' standing instruction (the words as at question 480) by its recommended option, (a), an independent review agreeing; not the maintainers' own choice.

- **1035. The ports' functions of the interface** (Q4; question 413; section 5.3). (a) Three functions at `0080h` to `0082h`, after the cameras' range and clear of `0070h` to `0076h`, which WINUSB 1.4-pre uses for its own device calls and this repository keeps free: `RDCU_FN_SER_PORTS`, an array of `struct rdcu_serport`, 32 bytes a port (its index, its COM number, its state: a device present, a session open, FOSSIL mode; the device's kind, its id in the tree, vendor and product; the rate in force; the area's real-mode segment and the port block's offset in it; a short name), answered whole or `RDCU_E_SMALL` (question 221); `RDCU_FN_SER_RATE` (`arg0` the port, `arg1` a rate in bits a second, 0 only asking), kept in a field of the image's own beside the port's block together with the value of a new field of the handler's, the line's generation, which the handler moves on at each `00h` alone; the override applied at the port's next pass, kept across `04h` (which keeps the line, section 12.3), the other changes `SP_SEQ` counts and a removal and attach, and given up once the line's generation differs from the one kept, so that every field keeps one writer (section 12.1); tested with `00h` asked again with the same line, `04h`, DTR and flow changes, an attach, and the generation's wrap; `RDCU_FN_SER_KICK` (`arg0` the port), one pass for the port as `req_ser` makes it, answered after it, which the communications driver asks after a write and after a read that made room; the interface's next minor; the names drafts; (b) one function with the three as sub-functions in `arg0`; (c) the area's address in the public block and no functions. Recommended: (a): one code a call, as record 0007 lays the interface out; the rate stays INT 14h's field where (c) would have a program write it, against section 12.1's one writer, and `SP_SEQ`, which counts every change, cannot tell a new line from another change, so the line's generation is its own field; and the communications driver finds the area by the call it already makes to find the driver (section 5.3).
- **1036. The serial core's settings on the image of the contract** (Q3; question 412). (a) This host's settings callback answers `RdcUsbSerialRxTransfers` 2 and `RdcUsbSerialRxSize` 1,024, question 412's figures, as values the driver sets, with no switch and no INI key; every other host keeps the core's defaults (8 and 4,096; `rdcusrcl.c` 23-24); the settings check holds them to a row of `docs/using/` as set by the driver; (b) the two read from `SYSTEM.INI`'s `[RdcUsb]` or a switch; (c) the core's defaults. Recommended: (a): question 412 fixed the figures for this host's memory, a user has no reason to change them before step 4's readings, and (c) is 32 KB a port, which question 412 turned down.
- **1037. The communications driver's build** (Q5; sections 5.1 to 5.4). (a) `RDCUCOMM.DRV` a 16-bit Windows driver built by Open Watcom 2 as `RDCUSND.DRV` is, by lines of `scripts/build.ps1` and `build.sh`, with `rdcucomq.c` shared with its host test, the UART's interrupt handler and the library entry in NASM (new assembly: a section of its step's record entry, D43), its imports held to a list (task 0.13), no C runtime (question 15); (b) all of it in NASM; (c) its C parts built by MSVC 6.0. Recommended: (a): the queues are C already and host-tested in both builds, and the sound drivers show the toolchain and the import check for a 16-bit Windows driver here.

### 13.6 Steps 1 and 2, as built

These steps serve the DOS part of the first release under question 1173.

These steps did not move the pin of rdc-usb-function-drivers: its serial
folders were already in `b0a6d00466df83201af2cb9d6764ef8acffdcc10`.
Both build scripts compare the class and manufacturer serial folders along
with the existing folders. The contract image links `rdcusrac.c`, `rdcusrch.c`,
`rdcusrpt.c` and `rdcusrcl.c` from that checkout. `src/common/rdcusrg.c`
supplies the empty module list for CDC ACM alone. Its row is registered
before the controllers start unless serial is disabled. The serial parser
selects the ACM control and data interfaces from a per-function view.
The DOS row hides foreign bulk pairs before parsing. For a separate
companion, both its base and selected alternate must be CDC Data
(class 0Ah). The adapter keeps the view alive through class detach.
It maps endpoint pointers from the view to the original descriptors
before checking interface ownership or opening a pipe. Binding and
other functions use the original configuration. Thus a combined ACM can fall back to its own endpoints
when adjacent storage has a bulk pair. The parser gives the Union
descriptor priority across the configuration. The view reserves every
CDC Data interface named by another CDC control interface's Union, of any
CDC subclass and at any place in its list, before looking for an adjacent
companion. Only the ACM
being bound is visible as ACM in that view, so a different ACM cannot take
its pair in the parser.
Without a Union, the view exposes bulk endpoints only on the next
interface number as a possible companion. If Call Management points
elsewhere, the parser can still use the ACM's own bulk pair. The pinned
CDC quirk table is empty. The row declines an unsafe pair before calling
the adapter, leaving a storage interface available in either descriptor
order. The
adapter claims a valid pair through the companion flag in `rdcuclac.h`
and refuses an overlap with any existing function. A single-interface
ACM function claims only itself. `OsGetConfig`
gives each port two 1,024-byte receive transfers, the only two settings
the pinned class reads here. `scripts/check-settings.py` checks the fixed
settings against their row in `docs/using/dos-driver-switches.md`.
The check requires the source to be `fixed`, even when a proposed source
is an existing switch. It compares the documented transfer count and
size to the values in `OsGetConfig`. The self-test substitutes `/Q` for
`fixed` and changes the documented size.

A session that a program opened on a number with no device, by asking its
status for instance, reserves that port only for a device the port
remembers. A port that never had a device is free for the first one, which
takes over the open session. And room that a program makes in a receive
ring the core waits on is seen by the timer's tick, which wakes the worker
then, not at its next round.

`rdcusrg.h` lays out the area and request. The host test compiles offset
and size assertions from `rdcui14.inc`'s equates, including `SPF_OPEN` and
`SRQ_PASS` against the corresponding C constants. The image publishes its
ring counts after the bytes they cover and changes an event channel only
when its copy in the shell has caught up. It prefers the free block last
used by the same vendor, product and interface, with the serial string's
full UTF-16LE contents from `RdcuDevInfo`. If there is no usable string it
uses the controller's PCI location and the full port path, including the
root port. It reads each parent's port from `RdcuDevInfo`. Ports above
15 can share a nibble in the core's route string and remain distinct in
this path. A block with the shell's open bit set stays reserved for its
remembered identity while the adapter is absent. An unrelated arrival may
use another block or attach without a COM number. Clearing the shell's
open bit makes the absent block available again.

The pinned core's common enumerator limits serial identity by descriptor.
Its `ReadString` in `src/common/usbenum.c` asks for at most 128 descriptor
bytes including the header. It keeps the declared length in byte zero
and reports the bytes captured in `RdcuDevInfo.SerialLength`. A larger
declared length identifies a truncated descriptor. The DOS row uses the
route in that case, so moving the adapter can lose its remembered COM
assignment. Adapters with the same captured prefix are matched by their
routes in this case.

The worker takes request kind 12, serves the named port and gives each
other open port a pass. Without an area, a normal take leaves a new
request alone. When the timer cannot run the worker, it completes a new
or an already taken serial request with status FFFFh and leaves it done
for the shell. The pass completes only a request it took up before
servicing the ports. A request taken while that pass is parked stays
taken for the next pass, including when the timer has already refused
an earlier request in the same slot. A pass takes up to one snapshot
per port, applies line coding, modem control, break and flow in order,
then takes the purges and kicks the rings. A full core control queue
leaves the snapshot at the first operation still owed. A request for a
port with an unapplied purge stays taken until the worker applies the
purge or cannot serve the port. The next nonblocking write can then use
the room freed by the transmit purge. On open, and at
every later change of an open port, the transmit pull stays gated from the
snapshot until the class service that runs its controls has returned, so a
deferred tick during line coding or modem control cannot send a byte at
the earlier rate or with the earlier lines. The gate opens when those
requests have ended, whether the device took them or not: a CDC ACM device
may lack line coding and line state (`bmCapabilities` D1, PSTN 1.2, section
5.3.2) and still carries data, and a stalled request tells no more than
that. A snapshot queues only the operations whose value differs from the
one last queued in the session, and all of them when the session opens, so
that a change of the break alone sends the break alone.

A byte leaves the transmit ring when the transfer that carries it has
ended well. The pull copies bytes and keeps their number; the read count
moves on in the completion, by the payload that was sent, the flow byte at
the head not counted. A transfer refused, put off by a suspend or failed
answers 0 bytes sent (`rdcusrif.h`, `TxDone`); its bytes stay in the ring,
the status does not say that all is sent, and they are sent again once the
core has the pipe working. A failed transfer can have delivered its first
packets, so a byte can reach the device twice and, while the device stays
attached, none is lost without a sign. A removal drops what the ring
holds: the generation moves, which ends a call that waits, but a program
that only asks the status after the device is back sees an empty ring and
all sent. The core resets a failed pipe three times and then leaves it halted for
the rest of the session (`UC_RESET_TRIES`), and no completion says so for
certain: a transfer a purge cancelled and one that failed both report 0
bytes. So the image judges by what it can see. It calls the transmitter
stopped where, for 5 s without a break, the ring holds bytes, the session
is open, no transfer is on its way, no pull is gated by a change of the
settings, and neither a received XOFF nor a low CTS that the port follows
holds the bytes, and the core has not pulled once in that time although
each pass asked it to. The time is compared in the worker's pass, in
`rdcu_ms` as an unsigned difference; whenever one of these does not hold
it starts again. A device that takes no data keeps its transfer on its
way, so it is slow and not stopped. The image then sets bit 1 of the
block's transmit state, beside bit 0 for bytes on their way. A pull or a
new session clears it; a purge does not. With the bit set the status
never says that all is sent, and a call that waits for the transmitter
(`01h` on a full ring and `08h`, in both modes) ends at once as where the
device is not there, so that no wait is left to an unplug. A transmit purge moves the read count to its
boundary and forgets the bytes in flight, and the completion then moves
nothing. A removal forgets them too.
The image publishes the pinned CDC core's asserted CTS default at
attach, without a delta. CDC may have no notification endpoint.
For a transmit purge, the shell publishes its write count in a
reserved word before it counts the purge and publishes the sequence. The worker snapshots that boundary and advances
its read count only through bytes still owed at that boundary. The shell
keeps the write count advancing, so a delayed purge preserves later
accepted bytes, including across count wrap. Both purges preserve the
transmit hold set by a received XOFF. A TX purge leaves the receive throttle alone. The
image tracks the flow byte at the head of bulk OUT until completion. If
the core reports zero bytes sent, the next pull sends the current flow
state, keeping any newer pending transition. An RX purge makes space and
queues XON when receive flow had sent XOFF. Gone makes the block absent
and advances its generation once. On removal the
image copies the shell's `rx_rd` into its own `rx_wr`, as section 12.1
allows. INT 14h function 02h tries the ring before its presence and
generation check. It checks them again after each pass, so an unplug
terminates the wait and the emptied ring cannot return an unread byte
from the departed device. The worker closes the core session after the
callback returns, leaving the shell's settings for reattach.

Both the deferred path and `UcPortWork` call `UcRun` in the pinned
engine. Both can reach the image's rings and software flow state. The
DOS timer finishes deferred work before entering or resuming the
worker. It may dispatch completions while the worker is parked. The
ring and flow callbacks run to completion in either context without
interleaving with one another, as sections 3 and 4 describe.

`rdcu_ser_area` and `rdcu_ser_request` take the area's and request slot's
linear addresses. With no area, or with no free port
for the device, the function is logged and declined before anything of it
is claimed, so that it stays open to a program's own transfers (record
0045). A port is free by the rule of section 13.6's identities, asked
before the bind. Until step 2b gives the image the area, every serial
function is therefore declined.
The user-visible log formats below are drafts. The sequences `\n`
represent a line ending.

- `dos: serial: CDC ACM %04x:%04x port %u (COM%u)\n`
- `dos: serial: CDC ACM %04x:%04x port %u\n`
- `dos: serial: the class was not registered\n`

**A refusal after the request is taken.** The gate can close while
`rdcu_req_run` is inside its loop: an interrupt between two timer calls
can stop the controllers for a restart, a suspend or Windows. From then
`rdcu_timed` answers -1 and the image is not entered, so nothing can move
the request on and the loop would not end. A serial request leaves the
loop at the first -1. Interrupts are off while the state is looked at and
changed, since a timer tick can enter the image:

- State 3: the pass was served. The slot is freed and the answer used.
- State 1: the image has not seen the request. The slot is freed, and the
  status stays FFFFh.
- State 2: a pass of the image's still holds the slot and `ser_rq`. The
  slot stays as it is, and neither it nor `ser_rq` is written again by
  the shell until the image puts state 3 there. The call ends with no
  pass made.

Before a new request is written, `s14_pass` looks at the slot. Where it
is not 0, the pass left there is run to its end first by the same loop,
without state 1 being written again. If that ends with the slot still
taken, no pass is made for the new call either. If the slot comes free,
the new request follows as usual, and the older answer is not used: its
port and its caller are gone. So one slot never holds two requests, and a
pass that parked before the refusal completes the request it took. A call
that gets no pass is answered as section 12.3 has it: from the rings, and
a call that waits ends at once, with `AH` bit 7 in BIOS mode.

**The BIOS's time-out inside a pass.** A pass can park on several control
transfers, each with its own second, for the other port too. So in BIOS
mode `01h` and `02h` look at their time-out (section 12.3) after each timer
call as well as after each pass. Where it has run out and the slot is not
at state 3, the loop is left as at a refusal, by the same three cases: a
request the image has not taken is withdrawn, and a taken one stays the
image's with its `ser_rq`. The time-out is also looked at before a request
is written, so that none is left behind by a call that has ended. `01h`
keeps its time-out for the pass it makes after the byte is in the ring;
that pass can be left the same way, and the call still answers that the
byte was taken.

**A device that goes inside a pass.** Every call that waits (`01h`, `02h`
and `08h`, in both modes) also looks at the port's presence and generation
after each timer call, and leaves the loop in the same way where they have
changed. FOSSIL mode's waits have no other bound, and the calls that do
not wait keep to the pass, which the transfers' own time-outs end.

The other kinds of request keep the loop as it was. Their state words are
the storage service's and the interface's, with rules of their own.

Step 2b wires the addresses and the disable flag from INIT and installs
the INT 14h handler. The bridge modules and guest readings are owed with
step 4. The Windows and APM readings are owed with step 5. Batch 1 will
measure the longest continuous interrupts-off interval for one serial
operation step and for one full serial pass over the configured ports
(task 1.14). The guest reading will include ring
movement, purges and completion or park/resume paths under load and
record the longest interval observed for each. The host model checks
the scheduling and parks.

The serial model exercises combined ACM beside storage in both
descriptor orders, with each function keeping its own endpoints and
the storage row seeing the original configuration. It covers a Union
and Call Management naming different targets, and Call Management
naming nonadjacent CDC Data with and without an ACM bulk pair. An alternate 1 pair in a filtered view must select that
alternate first and open both pipes with original descriptors. The
model fills the control queue, requests a TX purge on a full ring, and
checks a nonblocking write as soon as the request completes. A second
case writes a byte before the worker retries and checks that it survives.
The INT 14h interpreter checks that the shell publishes the purge boundary before the change count and accepts
the later byte. The timer model exercises immediate entry to the
idle worker on a serial request, and refusal paths where the worker
cannot run.

The serial model also checks that an existing companion owner keeps
its claim and that absent open sessions remain reserved. It exercises
reattach by full serial string or USB port path, ring publication in
work and deferred context, and a close that parks while completions
drain.

The relinked release and test images with the core's SMBIOS route
are 938,304 and 939,056 file bytes with API 0.8, and 951,360 and
952,112 with API 0.9. They need 1,064,960 page-rounded resident bytes
with API 0.8. With API 0.9 the release needs 1,089,536 and the test
image needs 1,093,632. Each also needs 16,384 bytes of paging tables.
With a 7,104 KiB pool in the 8 MiB core window, API 0.8 leaves 32 KiB
in both builds and API 0.9 leaves 8 KiB in release and 4 KiB in the
test build. The file sizes, host checks and altered copies are recorded in
[the DOS serial integration test record](../testing/dos-serial-integration.md).

### 13.7 Step 2b, the design

New assembly in `rdcudos.asm`, `rdcures.inc` and `rdcuinit.inc` (D43): the
rules below are its record. Nothing of it comes from WINUSB but the names
of the two switches (question 417).

**Where the handler lies.** `rdcui14.inc` is included between `rdcui13.inc`
and `rdcuirqs.inc`, behind a label of its own (`ser_part`). What stays
resident ends at

| Switches | `res_end` |
|---|---|
| none | `irq_part`: the handler, the area and the rings stay |
| `/IRQ` | `resident_end`: the interrupt's part stays too |
| `/NOSER`, or `/WIN` | `ser_part`: nothing of the serial ports stays |
| `/NOSER` with `/IRQ` | `resident_end`: the serial part stays, unused, since the interrupt's part lies behind it |

So `/NOSER` without `/IRQ` gives back the handler as well as the rings,
which section 12.1 asked for. Section 12's order of the area is kept. `old14`, the vector found, is kept
beside the other old vectors and not in `rdcui14.inc`: the restart's list
of vectors (`rst_vecs`) reads it whatever the switches, also when the
serial part's memory has gone to another program.

`/WIN` leaves USB to 386 enhanced mode, and DOS starts no controller. Its
serial ports are that mode's (step B3), so it takes the same way as
`/NOSER`.

**The switches.** `/NOSER` sets a bit of this repository's own switches
(`SW_NOSER`, `RDCU_SW_NOSER`). With it the shell gives no area, hooks no
INT 14h and prints no line, and the image calls `rdcu_ser_disable` before
the class is registered, so a serial function stays open to a program's
own transfers (record 0045). `/COM:n` takes one digit, 1 to 8, the first
COM number. A text that is not that is passed over, as every unknown
switch is, and the first number is 1. `/COM1`, the log's switch, is
another token and keeps its meaning.

**INIT's order.** `rdcu_params` runs after the switches are read. It puts
`/COM:n` in the area's header, calls `ser_setup` while the table at
`40:00h` is as the BIOS left it, and hands over the linear addresses of
the area and of `req_ser` in two new parameters at the end of `struct
rdcu_params`. The numbers are therefore in the blocks before the image can
attach a device and name its port. The parameters' mark changes with the
length, in both shells, the image's header and `rdcutest.h`, so a shell and
an image of different ages are refused as they are today and none reads
parameters the other did not write. `RDCUBOOT.BIN` gives both as 0: before
DOS there is no INT 14h to serve, and without an area the image declines
every serial function.

INT 14h is hooked last, after INT 16h and after the boot loop, with the
other vectors of DOS mode. A failed INIT ends before that point and leaves
the vector alone. The restart at INT 19h puts it back first, by a new first
row of `rst_vecs`, with the rule of the other rows: a vector that a later
program hooked is left and logged, but for one that was 0 when the driver
found it, which the list takes as never hooked and does not log.

At Windows' start the vector stays, as INT 13h and INT 16h do. The gate
refuses each pass, and the handler answers as section 12.3 has it. Ending
the sessions there and before a suspend is step 5.

**More calls that get no pass.** An interrupt handler can call INT 14h at
any time, so the handler's list of section 12.3 ("No pass") gains two
cases, asked at its entry with interrupts off:

- A call into the BIOS's own disk handler is running (`in13` not 0). The
  timer and keyboard paths do not switch the processor's mode then, and
  neither may a serial call.
- The controllers are being stopped, or are stopped, for Windows, a
  restart or a suspend. The stop's own calls pass the gate (`ho_pass`) and
  leave interrupts on between them, so a serial call made there would pass
  it too, and a receive with no time-out would keep the stop from going
  on. A count, `stop_run`, is raised for the whole of `apm_stop_body`,
  which all three stops use. Windows' hand-over and a restart are covered
  after it by `ho_on` and `rst_on`. An APM suspend has no such byte, so
  its path (`rdcu_apm15`) raises the count as well, from before its stop
  until its call for the start returns, over the BIOS's own call: after the
  resume, at the refused suspend and at a resume event this driver did not
  see coming. The handler makes no pass while the count, `ho_on` or
  `rst_on` is not 0. A stop that starts inside a waiting call runs to its
  end before the call goes on. On an admitted serial pass, `rdcu_timed`
  tries any start owed by the shell before making the original call. A
  refused attempt restores `ho_owed` for a later retry and the original
  call still proceeds. An accepted start can remain pending in the image
  or park in the worker. The controllers can serve the serial request
  once the worker has brought the required controller and its USB path
  back into service.

A call that is not for these ports goes on to the handler found with the
flags as it came. Where there was none (a vector of 0), it is answered as
the BIOS answers a port that is not there, `AH` 80h.

**The line at loading** (question 417), after the
drives' lines, left out with `/Q` and where the ports are off:

- `RDCUDOS: USB serial ports as COM2 COM3`

**Tests.** The INIT model (`initmodel.py`) runs the parse, `rdcu_params`
and the hooks in both API layouts: each switch alone and with `/IRQ` and `/WIN`, `/COM:n` with
0, 1, 8, 9, two digits and none, the table at `40:00h` with none, one and
four entries, the image entry selector, the resident end segment and offset returned to DOS
for each row above, the line, the order of
the vectors put back, and a vector a later program hooked. The class registration callback in
`ctmodel.c` records whether the image worker registers the serial row with
and without `/NOSER`. The loader and the DOS shell refuse an old image
mark. The linked image entry refuses an old parameter mark and reaches
its first write with the current mark. An altered entry without the
check reaches that write with the old mark.
Altered copies: `/NOSER` that hooks, `/NOSER` that keeps the area in the
parameters, `/NOSER` with `/IRQ` that cuts the interrupt's part off,
`/COM:n` not read, `ser_setup` called after the image's init entry, the
vector not put back, and `old14` in the part given back. The resident size
is measured before and after. The INT 14h model checks the four
no-pass conditions, including counts of 1 and 2 in `stop_run`, live
chain flags and the zero vector, with a copy that breaks each rule.
The shell model checks a count of 2 during the nested APM stop, 1 in
the BIOS's suspend call and during the start, and 0 on return. It runs a
returning suspend, a refused suspend after a late stop, and a resume
from an unseen suspend. Altered copies drop the fence in the BIOS
call or leave it raised on each of the three returns.

In a guest, with step 4's bridges: a byte each way through the BIOS's
functions and through a FOSSIL program, on MS-DOS 6.22 and FreeDOS 1.4,
with QEMU's serial device, and the loading line in both.

**As built.** The NASM symbols for API 0.8 give 22,331 to 26,112 resident
bytes with no switch, 24,414 to 28,194 with `/IRQ`, and 22,331 to
22,371 with `/NOSER` (which the earlier shell ignored). With
`/NOSER /IRQ` the new shell keeps 28,194 bytes. The room after
`initbuf` in the 64 KiB segment goes from 13,440 to 9,424 bytes.
API 0.9 gives 22,979 to 26,760 bytes with no switch, 25,062 to
28,842 with `/IRQ`, and 22,979 to 23,019 with `/NOSER`. With
`/NOSER /IRQ` it keeps 28,842 bytes. Room after `initbuf` goes from
12,384 to 8,368 bytes. Both shells use the existing 4 KiB INIT
buffer inside the image.

### 13.8 Step 4, the bridges: the design

New in this step: the four bridge modules linked into the image on the
contract, a second row of the class binding for them, the CDC ACM row
told apart from them, the guest rig and its DOS test program. Nothing of
it comes from WINUSB 1.4-pre. Questions 1177 to 1180 are this step's.

**Read for it.** This repository at `bd08d4aa`: `src/common/rdcusrg.c`
(the row, `ser_attach`, `ser_slot`, `ser_identity`, the empty module
list), `src/adapt/rdcuclcb.c` and `.h` (a row matches by class and, unless
`RDCUCL_CB_ANY`, subclass; `RDCUCL_CB_DECLINED`; at most 8 rows),
`src/adapt/rdcuclch.c` 447-516 (`RdcuClChAttachView`), `src/adapt/rdcuclad.c`
448-540 (the bound set: the offered interface, `RDCUCL_AC_CLAIMS_ALL`, or
one companion by `RDCUCL_AC_CLAIMS_COMPANION`), the registrations of the
storage (class 08h) and HID (03h) rows, `scripts/build.ps1` and `build.sh`
(the serial units in the image, `sermodel`, `ctmodel` and `ctlink`),
`src/dos/rdcuinit.inc` 1185 (`RDCU_POOL_MAX` 7104) and the build's check of
the core window. The serial design below was read at
rdc-usb-function-drivers commit `1c21f9df`. The DOS pin is now
`29197a02`. It carries the change from `5763f18a` that makes
`AcFindFunctions` exclude a vendor-protocol CDC ACM control interface
grouped by a valid RNDIS association (record 0002, section 4.48).
The sources read here were
`src/class/serial/rdcusrmd.h` (the module hook, `RdcuSrModules[]` defined
by the binary), `rdcusrml.c` (the list the Windows driver is built with),
`rdcusrch.c` (`AcChipFamily` by the ids of the modules built in, else
`AC_FAM_CDC`; `AcChipFindPorts`), `rdcusrac.c` 190-238
(`AcFindVendorPorts`: every interface at alternate 0 with a bulk pair a
port, at most `AC_MAX_FUNCS`, 4; with a module's `NotifyFromFirst` an
interrupt endpoint of interface 0 lent to a port that has none),
`rdcusrcl.c` 59-120 (`SrAttach`: the family by the device's ids, the
vendor walk for a bridge family, a port made only for an interface in the
bound set), the five files of `src/manufacturer/serial` and their README,
`tests/host/rdcusrtv.c` and `rdcusrtm.c` and `scripts/test-serial.ps1`
(the modules' vectors). QEMU's `hw/usb/dev-serial.c` as documentation of
the model: an FT232 BM, `0403:6001`, `bcdDevice` 0400h, one interface of
class FFh, subclass FFh, with a bulk pair. Nothing was run for this
section.

**The modules.** The image links `rdcusrft.c`, `rdcusrfb.c`, `rdcusrpl.c`,
`rdcusrcp.c` and `rdcusrcx.c` from the pinned checkout unmodified, as it
links the core. The module list replaces the empty one in
`src/common/rdcusrg.c`: FTDI, PL2303, CP210x and CH34x, in the order of the
pin's `rdcusrml.c`. That file itself is not linked: it says it is the
Windows driver's list, and the list is each binary's own choice
(`rdcusrmd.h`). Every id of the four tables is bound, those the Windows INF
marks "manual only" included: DOS has no other driver for them, and
`/NOSER` leaves them all alone (question 1177). The pin does not move.

**Which row takes what.** The core decides a device's kind by its ids
alone (`SrAttach`): where a module lists them, it walks the configuration
as a bridge's, whatever interface it was offered. The two rows therefore
split by ids first and class second:

| Interface offered | Ids in a module's table | Ids in none |
|---|---|---|
| Class 02h, subclass 02h (CDC ACM row) | declined, nothing claimed | as today (section 13.6) |
| Class FFh, any subclass (the new bridge row) | the bridge's port, by the checks below | declined, nothing claimed, nothing logged |

Every interface of the four families the modules name is of class FFh
(the families' data sheets; QEMU's model). A bridge whose interface
reports another class is not bound, and the record says so as a limit
(question 1178). The bridge row is registered after the CDC ACM row and
with it, both or neither: `/NOSER` registers neither. Rows in use are then
storage, HID, CDC ACM and the bridges: 4 of 8.

**The bridge row's Attach**, before anything is claimed, in this order:

1. The device's information read; its ids give the family by
   `AcChipFamily`. `AC_FAM_CDC` (no module lists them): declined, with
   no line, since every vendor-class device is offered to this row.
2. `AcChipFindPorts(family, ...)` run on the original configuration, as
   `SrAttach` will run it. The offered interface must be one of the ports
   it returns, with `CommIf` and `DataIf` both that interface. Otherwise
   (no bulk pair at alternate 0; a fifth port and on, beyond
   `AC_MAX_FUNCS`, which the walk drops without an error): declined, with
   no line. So the class's own walk cannot end with no port after the
   bind, which would leave the interface claimed and the presentation
   uncertain. This comes before the slot, so that an interface that is no
   port never logs a declined port.
3. The port's slot asked, as for CDC ACM (`ser_slot`, which matches the
   vendor, product and interface number beside the identity). None free,
   or no area: the declined line below, and declined.
4. The interrupt endpoint. Where the port's `NotifyEp` is not an
   endpoint of the offered interface's alternate 0, it came from
   interface 0 by `NotifyFromFirst` (PL2303 alone). Interface 0 is bound
   as the port's companion with `RDCUCL_AC_CLAIMS_COMPANION(0)`, so that
   the adapter lets the class open that pipe (`AdEndpointOk` checks the
   bound set), only where interface 0's alternate 0 is of class FFh and
   has no bulk pair: no other row takes such an interface, and it is no
   port of its own. If interface 0 is already owned, the adapter refuses
   the companion claim before class start and the host retries the offered
   interface alone. The host also binds the offered interface alone
   when no companion is eligible. In both cases the core runs without
   the notification pipe
   (`rdcusrpt.c` 1147-1154: data still flows, with no modem status). A
   port whose `NotifyEp` is on its own interface binds that interface
   alone.
5. `RdcuClChAttachView` with no view (a bridge's configuration needs no
   filtering) and the flags of step 4; then `RdcuSrPortInfo(inst, 0)` and
   `ser_arrival` as for CDC ACM. After the bind, the class's own attach can still fail:
   its instance or port not allocated, a bulk pipe that does not open
   (`UcPortOpenPipes`), or the module's own start (`UcPortInit`, a step
   that fails or a vendor request stalled, `rdcusrpt.c` 1193-1211). The adapter unbinds the
   interface after a failed attach. The host logs the failure and the
   presentation remains uncertain, which bars generic transfers.

The row is `{ "serial-bridge", 0xFF, RDCUCL_CB_ANY, ser_bridge_attach,
NULL, NULL, NULL, NULL }`: its Leaving, Left, Service and Tick are the
CDC ACM row's, which already serve every slot and every instance of the
serial class, so that a pass does not run the ports twice.

A device with several ports (FT2232, FT4232H, CP2105, CP2108) is offered
one interface at a time, each its own instance with one port, its own
slot and COM number, in the configuration's order. With two slots, the
third and fourth ports of a four-port chip are declined and logged and
stay unused: no program can open them either, since record 0045 opens only
a whole device no class took.

**The CDC ACM row** gains one check at its start: where `AcChipFamily`
answers a bridge family, declined before anything is claimed. Without it a
CDC ACM interface of a device whose ids a module lists would go to the
bridge walk, find no port in its set, and fail after the bind.

**The lines**, drafts beside step 2's (the family's name where step 2 says
`CDC ACM`; `%s` is one of `CDC ACM`, `FTDI`, `PL2303`, `CP210x`, `CH34x`,
question 1179):

- `dos: serial: %s %04x:%04x port %u (COM%u)\n`
- `dos: serial: %s %04x:%04x port %u\n` (declined: no slot or no area)
- `dos: serial: %s %04x:%04x port %u attach failed\n`

**The core window** (question 1028's rule (a), question 1180). The five
units add code and constant tables to the image, and API 0.9 left 8 KiB in
the release image and 4 KiB in the test image at a pool of 7,104 KiB
(section 13.6). The step's build measures both images; `RDCU_POOL_MAX` is
set to the next whole 64 KiB at or below what the window then leaves the
larger, and every file that states the most follows it, as a search for the old
figure finds them: `rdcuinit.inc`, `poolmodel.c`, `audsize.py`,
`shellapi.py`, `build-ho19.ps1`, the build checks' record, `README.md`,
and `docs/using`'s switches, limits, boot (with the memory figure it
gives for the most) and release notes pages and the manual.

The full build at `bec4d7cd` measured the shipped API 0.8 images. The release
`RDCUCORE.BIN` is 948,416 bytes on disk and 1,073,296 bytes with BSS and stack.
The test image is 949,168 bytes on disk and 1,074,048 bytes with BSS and stack.
Each rounds up to 1,052 KiB, or 1,068 KiB with the paging tables counted in
the window, leaving 7,124 KiB for the pool.

A full build of `b33ef47a` by `scripts/build.ps1` with `RDCU_API_V09=1`
measured both API 0.9 images: the release `RDCUCORE.BIN` 961,488 bytes on disk and 1,099,984 with
BSS and stack, the test image 962,240 and 1,100,752; 1,092 KiB with the
paging tables, leaving 7,100 KiB for the pool in both, so that 7,104 KiB no
longer fits. The next whole 64 KiB at or below 7,100 KiB is 7,040 KiB, the
`RDCU_POOL_MAX` for those images, which both builds' window checks
accept. One page table more is not asked. The measured UAS image later
lowered the maximum to 6,976 KiB (record 0046, section 5, question 1147).

**What stays.** The area, the request, INT 14h, the slots and identities,
the worker's pass, `/NOSER` and `/COM:n` (step 2b) are unchanged. The
session's settings reach a bridge through the core's step generator
(`RdcuSrSetState`, `RdcuSrControl`), which the modules drive; the glue
calls nothing of a module.

**Host tests**, run by both builds:

- The modules' vectors: the pin's `tests/host/rdcusrtv.c` with
  `rdcusrtm.c`, linked with `rdcusrac.c`, `rdcusrch.c` and the five
  modules, built and run by Open Watcom 2 in `build.ps1` as a Win32
  console program, and in `build.sh` as a Linux one through a small
  `windows.h` of this repository's tests (`tests/dos-host/srvwin`):
  `DWORD`, `VirtualAlloc` and `VirtualProtect` on `mmap` and `mprotect`,
  `ExitProcess`, the two page and two allocation constants; the guard
  page keeps its meaning there. Where Open Watcom 2's Linux library has
  no `mmap` or `mprotect`, the shim takes an over-sized buffer with no
  guard page, and the build's line says so.
- `sermodel.c`, with the modules linked into it and `ctmodel`/`ctlink`:
  for each family a configuration with its ids (FT232 as QEMU's model;
  FT2232 with two interfaces; PL2303 with its interrupt endpoint on
  interface 0 and, a second case, a port on interface 1 borrowing
  interface 0's, with a status notification sent on that endpoint that
  must reach the block's `msr` and function `03h`'s `AL`, and the same for
  the endpoint on its own interface; a port whose interface 0 is itself a
  port, or is held by another row, bound alone and with no modem status;
  CP2105 with two; CH340; CP210x's poll reaching the fake lower edge
  while the port is open and stopping at its close): the row takes each port, the
  COM numbers follow the configuration's order, a byte each way through
  the rings and the module's framing (FTDI's two status bytes stripped),
  the first line coding reaches the fake lower edge as the module's
  vendor request; a third port declined with no claim; vendor-class ids
  of no module declined with no line and no claim; a composite of bridge
  ids with a Bulk-Only mass-storage interface whose bulk pair the serial
  parser sees (storage keeps its interface and only the bridge gets a COM
  port); a composite with a CDC ACM interface (the CDC row leaves it
  unclaimed); a vendor interface with no bulk pair declined unclaimed;
  `/NOSER`:
  neither row registered, so a bridge is left unclaimed; `ctmodel.c`'s
  registration check reads both rows, with and without `/NOSER`, and
  checks that neither is registered when only one row is free.
- `seralter.py`, altered copies `sermodel` must fail: the family check
  dropped from the bridge row; the bridge check dropped from the CDC row;
  step 3's check dropped; the companion of step 4 not claimed; the bridge
  row registered with `/NOSER`; an empty module list; only one of the two
  rows registered or the check for two free rows dropped (`ctalter.py`).

**In a guest** (the readings step 2b owed and this step's): a rig of its
own, `tests/dos-host/serrun.py` on `hostrun.py`'s helpers, QEMU's
`usb-serial` (FT232) on UHCI or xHCI with its character device a TCP
client socket to a server the rig opens before QEMU starts. QEMU's model
attaches only while its character device is connected and detaches when it
closes, so the rig accepts the connection before the guest boots and holds
it until QEMU stops; the device is then present at boot. The USB keyboard
is captured as `hostrun.py` captures it. Where `hostrun.py` gives
`-serial none`, the rig gives `-serial file:` in the run's folder, so that
QEMU's COM1 is in the BIOS's table at `40:00h` and its bytes can be read. A DOS test program, `SERTEST.COM` from
`tests/dos-host/sertest.asm`, test code assembled by the rig with NASM as
`apmrun.py` assembles its programs (new assembly, D43: this paragraph is
its record): `SERTEST B n` initialises port `n` (`DX`, 0-based) by INT 14h
function `00h` at 9,600 bits a second, 8N1, sends a fixed line by `01h`,
carry and `AH` bit 7 checked, then polls by `03h` until a line ends or
10 s pass. It calls `02h` only with receive-ready (`AH` bit 0) set, so an
empty BIOS port does not start a blocking read. It prints what it sent
and read in hex and the last call's returned carry flag and `AH`.
`SERTEST F n` does the same in FOSSIL mode: `04h` answering `1954h`, which
keeps the line as it is (section 12.3), then `00h` for 9,600 bits a second
8N1, `0Bh` to send, `0Ch` to look before `02h` reads, `05h` at the end;
`SERTEST V` prints INT 14h's vector. Its output goes to a file on C: that the rig reads
after QEMU stops. The rig answers the line it receives with a line of its
own. Fixed test lines only; nothing typed at a keyboard is written to the
results.

For the `/NOSER` enumeration check, supply the default 0.9 build's driver
and its `RDCUXFER.EXE`. The rig selects the check when it recognizes the
driver's 0.9 public block before boot. With a 0.8 comparison build it
records the enumeration check as skipped and runs the other `/NOSER`
checks. The leg passes if all applicable checks pass.

| Leg | System, controller | Switches | Read |
|---|---|---|---|
| ser-ms-uhci | MS-DOS 6.22, UHCI | none | the loading line `as COM2 COM3`; the log's FTDI line with COM2; a line each way through BIOS mode and FOSSIL mode, equal on both sides; `SERTEST B 0`'s line in QEMU's COM1 file (the call for a port not ours goes on to the handler found) |
| ser-fd-xhci | FreeDOS 1.4, xHCI | none | the same |
| ser-ms-xhci-noser | MS-DOS 6.22, xHCI | `/NOSER` | no line, no serial line in the log; INT 14h's vector in segment F000h, the BIOS's (SeaBIOS), and not in the driver's; `SERTEST B 1` answered with carry set or `AH` bit 7 set for the port the BIOS lacks, and no bytes on the socket; with the 0.9 public block, `RDCUXFER /LIST` must list `VID 0403 PID 6001` |
| ser-fd-uhci-com3 | FreeDOS 1.4, UHCI | `/COM:3` | `as COM3 COM4`; the log's FTDI line with COM3; a line each way on port index 2 |

With them, the regression legs of step 2b's set that read storage, the
keyboard and the DOS tool, since the image changed. The longest interval
with interrupts off for one serial step and one pass (task 1.14) stays
owed to Batch 1.

**Documents.** `docs/legal-provenance.md` gains a paragraph for the five
module files, built from the pinned checkout and not arrived here, as the
storage core's paragraph has it: GPL-2.0-or-later, `rdcusrfb.c` with the
notices of Linux's `ftdi_sio.c` it carries, CH34x written in that
repository from facts of WINUSB 1.4-pre's `serchip.h`. The switches page
says that `/NOSER` also leaves FTDI, PL2303, CP210x and CH34x devices
alone. The maintainers approved the `RDCUXFER` wording in design record
0045, section 7.1. The limits page describes which bridge
classes and ports are served. The README's and the release notes' lists
of devices follow.

**Questions**, each to be decided under the maintainers' standing
instruction by its recommended option once an independent review agrees:

- **1177. Which bridge ids DOS binds.** (a) Every id of the four modules'
  tables; (b) only those the Windows INF lists, the "manual only" ids
  left; (c) a list of the DOS host's own. Recommended: (a): DOS has no
  other driver for them, QEMU's model is a "manual only" id, and `/NOSER`
  leaves every one alone.
- **1178. The bridge row's class.** (a) Class FFh, any subclass, the
  family decided by the ids; (b) a row of any class, so that a bridge
  reporting another class is bound too, every interface of every device
  then offered to it; (c) a row a family. Recommended: (a): every
  interface of the four families is of class FFh, and (b) would put the
  bridge row in front of storage and HID for every interface.
- **1179. The lines' wording.** (a) Step 2's lines with the family's
  name; (b) one line for every kind, `serial`. Recommended: (a), drafts.
- **1180. The pool's most after the bridges.** (a) Question 1028's rule
  as measured; (b) the bridges only with a switch. Recommended: (a).
  The serial bridge measurement set 7,040 KiB. The later UAS measurement
  lowered it to 6,976 KiB under question 1147 (record 0046, section 5).

#### BIOS tick wait for the full-screen DOS probe

The DOS guest test program adds assembly for `W n`. It parses an unsigned
decimal tick count (0 to 65535), samples the BIOS data area doubleword at
40:6Ch and waits for the elapsed count, with interrupts enabled throughout
the wait. The elapsed calculation accounts for the BIOS midnight rollover
at 1800B0h ticks. It prints `WAIT DONE` on completion and leaves the other
commands unchanged. The full-screen DOS switch probe uses `W 120` before
its INT 14h readings. Build the DOS test program and check the wait marker
and the INT 14h answers in the full-screen guest run.

### 13.9 Step 5, the stops: the design

Section 4 (item 4) and section 5 asked that the stop at `1605h` and the
stop before an APM suspend end every session by `Gone`, that INT 14h answer
at once while the gate is closed, and that the devices attach again after
`1606h` or after the suspend. This section describes the stop and start
paths, their serial changes and how they are read. Nothing of
it comes from WINUSB 1.4-pre. Question 1181 is this step's.

**Read for it.** This repository at `876de767`: the contract host's stop,
`apm_stop` in `src/dos/rdcuusbc.c` (1323), `rdcu_hcc_stop_all` and
`stop_one` in `rdcuhcc.c` (the stuck path at 512-540), `RdcuCtlStop` and
the core's absence upcalls (`rdcuhost.h`: every device told absent from
the stop's work context), `RdcuSvcDevAbsent` (`rdcusvc.c` 662) and
`RdcuClCbAbsent` (`src/adapt/rdcuclcb.c` 118); record 0002's sections 4.15,
4.16 and 4.18, whose text names the old seam's `UsbShutdown`;
`src/common/rdcusrg.c` (`ser_leaving`, `ser_absent`, `ser_gone`,
`ser_close_gone`, `ser_slot`, `ser_arrival`, `ser_open`); `rdcui14.inc`
(205-210, no pass while `stop_run`, `ho_on` or `rst_on`; 526-530, `03h` of
an absent port; the waits ended on `s14_gone`); `rdcuclch.c` 526-533 and
582-606 (a detach left owed); the pinned core's `rdcusrpt.c` 873-879 and
1225-1255 (`RdcuSrClose` without a wait on a dead port; `Gone` delivered by
`UcRun`); `tests/dos-host/sermodel.c` (`lifecycle`, 612-633),
`seralter.py`, `initmodel.py`, `readrun.py` (`sc_handover`, 4836-4846) and
step 4's `serrun.py`. Nothing was run for this section.

**What the built code already gives.**

- *Every session ended by `Gone`*, where the controller stops: the stop
  calls `RdcuCtlStop`, the core tells each device absent, the binding runs
  every row's Leaving (`ser_leaving`, which covers the bridges' ports too)
  before the class's Detach, so `ser_absent` makes each block absent and
  moves its generation once (the later `ser_gone` finds it absent already).
  The Detach's `UcPortStop` owes `Gone`, `UcRun` delivers it, `ser_gone`
  marks the close owed, and `ser_left` closes the core's session, which on
  a dead port does not wait. The block's settings and the shell's open bit
  stay. Where the twin leaves a detach owed (a reset of the device running,
  `ChDetachOne` answering busy), `Gone` comes at a later service, and until
  then `ser_slot` passes the slot over, since its port is still set.
- *INT 14h at once while the gate is closed*: no pass while `stop_run`,
  `ho_on` or `rst_on` is set; every wait (`01h`, `02h`, `08h`, FOSSIL's too)
  ends on the presence and generation check, `03h` of an absent port shows
  no lines.
- *The rings.* At Leaving the received bytes not read are dropped
  (`rx_wr = rx_rd`); bytes not yet sent stay counted while the device is
  absent, so `03h` can show them unsent, and are dropped at the next attach
  (`tx_rd = tx_wr`). The attach takes the current purge counts as its
  starting values, so an owed purge is not carried to the new session.
- *The attach after the start*: the devices are presented afresh; the
  identity finds the same slot in either order, and a block whose open bit
  is set opens a new session whose first line coding is the shell's
  settings (`ser_open` clears `configured`). The open bit is never cleared
  in a run, so a slot whose device does not come back stays reserved for it
  for the rest of the run.

**The change: a controller left stuck** (question 1181). Where a
controller's work entry does not end within the stop's bound, the stop
makes no `RdcuCtlStop`, so no absence is told; the controller is halted and
kept for the run. In both API layouts, the stop calls
`rdcu_ser_lost_host` to find serial slots by the controller saved at
attachment. This includes ports bound after the device table filled.
Each block becomes absent and moves its generation once. The serial
worker skips the lost slots, and the class twin skips new Work and
Deferred entries for their instances. Existing completions keep their
owners, the core sessions stay attached, and their slots stay reserved
for the run. API 0.9 still withdraws the listed generic transfers.

**New assembly (D43).** `apm_stop_body` advances a resident stop
generation when it raises `stop_run`, before enabling interrupts.
`rdcui14.inc` saves the generation in the INT 14h wait frame alongside
the port generation. The wait checks both generations. Under its interrupt
mask, `rdcu_timed` refuses a serial pass while `stop_run` is set or if the
waiting caller's saved stop generation differs. A stop that returns between
passes can therefore end the wait even if the port generation did not move.
The timer answers -1. The request loop frees a published request in state 1
or a completed request in state 3 and leaves a taken request in state 2 to
the image. `08h` checks presence before its empty transmit return. Failure
sets `AH` bit 7 in BIOS mode and preserves `AX` in FOSSIL mode.

**Host tests.**

1. `sermodel.c`, a case `stop_and_start` on what `lifecycle` does not
   cover: an FTDI port (step 4's) and a CDC ACM port open, the FTDI one in
   FOSSIL mode, bytes in both rings and a purge pending (the request held by
   the purge-owed path); every device made absent as the stop makes it;
   then each block absent once, the received bytes dropped, the held request
   reaching done; the devices presented again in the other order: same
   slots and COM numbers, the FOSSIL bit kept, the first line coding the
   shell's settings, the unsent bytes dropped, no stale purge applied to the
   new session. A second case: a detach left owed (a reset running), the
   slot passed over until `Gone` comes. A third: `rdcu_ser_lost_host`
   with open sessions, the blocks absent, no pass or deferred submit
   after the loss, and the slots kept. A separate case counts class Work
   and Deferred entries with the controller cancel words clear and a
   healthy instance due beside the quiesced one. The contract model calls
   `stop_one` with a port on a device outside the full device table in
   both API layouts. Altered copies in `seralter.py` cover the absent
   generation, a pass made for a lost slot, the shell's settings at
   restart, the attach-time purge baseline, and each of the class Work
   and Deferred guards.
2. `initmodel.py`'s interpreter, which runs `rdcui14.inc`: a wait in `01h`,
   `02h` and `08h`, in BIOS and FOSSIL mode, during which `stop_run` rises:
   the request loop answers -1 with the request at state 1 and at state 2,
   and the call returns the BIOS or FOSSIL failure value, including
   unchanged FOSSIL `AX` for `08h`. It also checks each wait on a presence
   or generation change and rejects an altered copy that keeps waiting
   while `stop_run` is set. In both layouts a waiting FOSSIL `02h` also
   sees the APM path return a late refusal between timer calls. The stop
   flag clears again and the port generation stays the same. The altered copy
   bypasses the stop generation check at the timer entry.
3. `ser14test.py` calls `08h` on an absent port with an empty transmit ring
   in BIOS and FOSSIL mode in both layouts. The altered copy skips its
   initial presence check.

**In a guest.**

1. `serrun.py --apm`, on MS-DOS 6.22 over UHCI and FreeDOS 1.4 over xHCI,
   SeaBIOS answering `5307h` with no `APMFAKE.SYS`: a new `SERTEST S n`
   (FOSSIL mode) sends a first line, waits until it is sent (`03h` bit 6)
   and reads its answer, makes the suspend itself (INT 15h `5307h`, BX
   `0001h`, CX `0002h`), then waits, at most 20 s, for the port to be back
   (`03h` showing CTS, which the attach sets), sends a second, different
   line and reads its own answer. The rig answers each of the two lines
   with a line of its own, so a stale answer cannot pass. Read: the log's
   stop and start, the FTDI line again with COM2, both exchanges equal.
   The fixed batch is typed without capturing USB keyboard reports.
2. `readrun.py --scenario handover --serial`, MS-DOS 6.22 and Windows 3.1,
   with a hub (`layout(hc, 3)`: UHCI has two root ports) for the keyboard,
   the stick and the serial device connected to the rig's socket as in
   `serrun.py`: `SERTEST B 1` before Windows starts and after it exits, each
   run only after the log's FTDI line (as the scenario waits for the
   keyboard and the stick), each with a line of its own. The second call
   adds the test program's selector `2` to send the second line.

`SERTEST S` is new assembly in test code (D43): this paragraph is its
record, beside section 13.8's.

Both were read with step 4's legs and the regression legs again, emulator
readings, single ([test record](../testing/dos-serial-stops.md)).

**Guest readings still owed.** A late or refused suspend (record 0002,
section 4.18), including a partial stop followed by a start, and a start
given up or owed (Windows refused at `1605h`, or a start the gate refused).
Read whether the serial devices attach when the start is made.

- **1181. A serial port on a controller left stuck at a stop.** (a) Its
  blocks made absent by controller, new class work suppressed, and the
  slot and core session kept;
  (b) leave FOSSIL waits unbounded on the stuck port; (c) time out FOSSIL
  waits. Recommended: (a): a halted controller sends nothing again in the
  run, and (c) changes FOSSIL's own rule that its waits have no time-out.
  To be decided under the maintainers' standing instruction by the
  recommended option once an independent review agrees.

### 13.10 Task 14.8, the port view RDCUSERP.EXE: the design

See [record 0047](0047-serial-port-view.md) for the design of the
DOS serial port view for roadmap task 14.8.

## 14. Completing Phase 14 for release 1

Question 1173 and the Phase 14 exit in the roadmap put DOS and Windows
3.x real and standard mode in release 1. The design below takes the
shared dispatch contract and resident COMM exchange as answered in
questions 1300 and 1301. The remaining design details are under D58. FD means rdc-usb-function-drivers.

**Read for it.** Here: this record, sections 1 to 13; record 0047,
sections 1 to 6;
`src/include/rdcuapi.h` 33-106 and 280-312, `src/dos/rdcui14.inc`
71-110, `src/mouse/rdcumous.asm` 270-381, `src/comm/README.md` 5-15
and 77-119, `src/comm/rdcucomd.c` 14-25, 508-530, 676-763 and
1030-1080, `src/comm/rdcucomm.c` 224-276, `src/comm/rdcucomq.h`
64-73 and 202-268, `src/common/rdcusrg.c` 381-397 and 624-660,
`docs/legal-provenance.md` 81 and 171, and `docs/roadmap.md` 549 through the Phase 14 exit, and questions 1300 to 1302. FD at `6294a3f3`: record 0013 (especially lines
205-226 and 404-443), record 0038, lines 321-420 (section 11, task
9.6), and `src/class/serial/rdcusrac.c` 190-214 and 298-443.
FD's DOS dispatcher request, asks 1-4, and the serial module list at
`b0521a13` were read, with the four existing family tables compared
at FD's two commits and at the DOS pin. For the renamed snapshot and its
candidate counterparts see section 14.12. The comparisons here are
source readings.

### 14.1 Where it stands and what remains

| Step | Release 1 state |
|---|---|
| 1, 2, 2b, 3 | Built: pin, worker, resident integration and INT 14h (sections 12 and 13.6-13.7) |
| 4, 5, 6 | Built: original four bridge families, stops, user instructions and settings checks (sections 13.7-13.9); guest exits still owed |
| 6b | Built: port view and rate, record 0047, sections 1-6; two separate single FT232 emulator readings, xHCI and UHCI, remaining legs in 14.8-R2 |
| 7a, 7b, 7e, 7f, 7g | Built: UARTs, ISR, portable dispatch and Windows entry, comparison program and opt-in setup (section 13.3 and its subsections); guest exits still owed |
| 7c, 7d | Printer and USB backends remain. The dispatch has placeholder rows (`src/comm/rdcucomd.c` 508-530) |

R1 is the FD INT 14h/FOSSIL conformance work. R2 is port ownership and
the single exchange. R3 is 7d, R4 is 7c, R5 is the new FD families, R6 is 14.5
for real and standard mode, and R7 is the guest work in 14.9-R, 14.10,
14.11-R and the release 1 parts of 14.8-R2. Step B3, including the
386 enhanced mode serial instance and its per-VM ownership, stays with
Phase 7. The Windows 95 VCOMM work belongs to Phase 11 and FD
tasks 9.5 and 9.6 (FD record 0038, section 11, with the DOS-box
dispatcher at line 420). Section 13.4 gives the repository split.

The COMM staging block is a separate allocation at INIT (14.5),
4,096 bytes and its paragraph padding from the conventional or UMB
load allocation. The shell needs room free below offset 10000h after
its INIT storage. The linked sizes, the segment room and the staging
cost for two and four ports are in
[the build-host measurements](../testing/dos-serial-decoder-measure.md).

### 14.2 USBWIN 1.3 compared

The USBWIN 1.3 snapshot is the one identified in record 0001,
section 11.9, and docs/legal-provenance.md. See 14.12 for
usbwin:src paths, counts and hashes. With CR removed, `wincomm.c` differs from the arrived WINUSB 1.4-pre
copy by the WINUSB to USBWIN names, including the section name in
`OldComm`'s lookup (lines 2-13, 199 and 280). The aligned INT 14h
regions in `winstor.asm` (1.3 lines 2209-2790, candidate lines
2208-2789) differ only in the FOSSIL name string (1.3 line 2222).
Sections 1.1 and 12.4 therefore still describe the corresponding
defects and differences, including the receive defects checked below.

`userial.c` has a different hash from section 11. S1 is still there:
`SER_RXLEN` is 512 and `SER_NRX` is 2 (lines 30-32). Lines 562-565
raise `rxlen` to a 1,024-byte SuperSpeed bulk endpoint's packet size
but allocate two 512-byte slices; lines 597-601 still use the
512-byte stride. The first such transfer spans both slices and the
second, if accepted, overruns the allocation. Separately, S7's
room test at line 115 requires space for both transfers before
queuing either: a ring smaller than twice rxlen starves even the
first transfer. The
external-port entries `userial_ext_add`, `userial_ext_remove` and
`userial_ext_event` (284-345; see 19-21) serve BTWIN's RFCOMM ports and
are outside D4's USB scope.

Both core files say GPL-2.0-only in their headers (`userial.c` 23,
`serchip.h` 9). The maintainers' statement for the snapshot, including
these files, is GPL-2.0-or-later (docs/legal-provenance.md 81). D7 and
section 2 put this logic in FD. This repository takes neither file.

`serchip.h` 92-135 is the vendor-ID table for FTDI, PL2303,
CP210x and CH34x. CDC ACM matches by class and subclass separately
(`userial.c` 508-535 and the CDC implementation in `serchip.h` 571-647). FD has those four modules. The
`sc_ids` comparison against their tables at the DOS pin (`src/dos/class.commit`)
leaves the following ids to pick up with a later pin: 0403:6006,
0403:6048, 0403:8372, 04BB:0A03, 0557:2008, 05AD:0FBA, 067B:AAA0,
0731:0528 and 10C4:EA61, EA63, EA7A and EA7B. Both FD commits read
contain these ids. The two other differences are deliberate in FD
record 0013, section 17: 10C4:EA80 is a CP2110 HID path and 10C4:80A9
has no corroborated CP210x identification. The request to FD asks
for the latter only if its identity can be substantiated. FD also
covers the SIO, high-speed FTDI and PL2303 revision behavior in that
section. CDC ACM's Union pairing and line/status path (`userial.c`
508-535, `serchip.h` 571-647) have counterparts in FD's record 0013,
sections 5-6 and 16, and its descriptor walker, which also has
fallback pairing and excludes RNDIS-associated interfaces. At
b0521a13, rdcusrac.c 389-443 covers notification, Union and
fallback pairing, the first alternate with a bulk pair, combined
interfaces, and the endpoint addresses and maxima returned. No missing
in-scope CDC ACM behavior was identified in that comparison. The
additional modules in section 14.7 extend the four families in
`sc_ids`.

Question 416(b) and section 5.1 stand. The reference `wincomm.c`'s
loader (279-294; the copy helper immediately above it) loads a renamed
copy of Windows' COMM.DRV. Its queue code is superseded here by
section 5.4. `find_area` (130-198) is left out because
`src/mouse/rdcumous.asm` already has the installation finder and
`RDCU_FN_SER_PORTS` gives the port list. The `service` ring loops
(327-413) and the DCB-to-port mapping in the settings path (483-497)
are a checklist for 7d; any adaptation is by function in a separate
change for that step, from the arrived
`candidate/winusb-1.4-pre/win/wincomm.c`. `windrvci.asm` 1-35 and
`windrvci.rc` 1-5 are the Windows 95 class-icon DLL for USB, HID
and imaging; they belong to the Phase 11 comparison alone.

### 14.3 The shared INT 14h and FOSSIL decoder (R1)

FD owns the shared semantics and conformance vectors in
`src/class/serial` (draft names `rdcusri14.h` and `rdcusri14.c`).
This proposes the corresponding amendment to FD record 0038,
section 11, task 9.6. Inputs are registers and a port snapshot:
open and mode, DCB line, modem state, errors and events, ring
counts and sizes, presence and generation, BIOS ticks and timeout
byte. One generated semantic table is the first executable
prototype. It defines reply encoding and continuations once for
both targets. Its ordered operations cover open, line, modem,
break, flow, selective purge, byte spans, waits, caller memory
and far-pointer relocation, BIOS and console calls, chaining and
portless selection. A continuation takes a fresh snapshot after
a wait or I/O result. The decoder allocates nothing and describes
operations for the host to execute. FD's V86 hook uses VCOMM and
VMM. DOS executes the ring-only COM device and interrupt answers
in the resident shell. The cores remain 32-bit.

S1a authorizes the prototype and measures linked 16-bit code,
data, glue and worst nested stack against the resident NASM
baseline, including the no-runtime link. S1b takes the numbers to
FD to select the representation. Under 1300(a), the common function
table and shared vectors are the floor on both paths. Adopt the
shared executable decoder only if S1a's measured linked size and
stack fit and its no-runtime link passes. Otherwise use separate
execution paths against the common table and vectors.

Measure the serial resident increment with and without serial,
including dispatch, fixed bookkeeping/sideband, the current
1,680-byte two-port area and the 3,344-byte four-port area,
caller and private stack high water, and the remaining room in
the shell's 64 KiB segment, including INIT storage and the
retained resident end. Charge the separate 4 KiB staging block
and its alignment padding to the conventional or UMB allocation
at INIT. The current ring sizes fit at both port counts. Account
for init_room's in-image 4 KiB fallback when the shell cannot
fit the 16 KiB INIT chunk below offset 10000h. Apply
the existing assembly/build segment and stack bounds to the
shell and the 8 MiB core window with page-rounded image,
paging tables and RDCU_POOL_MAX to the image (question 1028,
section 13.8 and both builds). The pointer-source increments
are separate. Record the actual serial sizes and available
headroom in S1a and check the linked S2/S5 sizes against these
caps. A build exceeding them fails; no feature drops silently.

FD owns both the shared vectors and a canonical machine-readable
function table under src/class/serial. Index the table by
function code and mode; give each row its register inputs read,
registers answered and preserved, flags, whether it names a
port and whether it may wait. FD's C runner and DOS's
tests/arith/ser14test.py must both consume the table and reject
missing coverage for any row or required ABI variant. Include
portless dispatch, chaining, flags, memory and far-pointer
relocation, partial completions, stop epochs, waits and ordered
side effects. Each vector carries the starting snapshot and
registers, expected replies, operations and changed snapshot.
Run DOS vectors against the real resident code in i86.py,
including ordering and flags. Mark FD-only cases explicitly
with a reason, such as per-VM ownership. Untagged differences
fail both sides. Keep the existing DOS-only cases and altered
copies in section 12.6 running independently of vector coverage.

DOS contributes the behavior of section 12.3 and the cases of
section 12.6. The first rows hold these answers:

- The entry has 1954h at offset 6 and 1Bh at offset 8. Function
  `04h` returns AX 1954h, BX 051Bh, purges both rings for the
  core, keeps the line, raises DTR, clears the flow byte and ends a break.
  `1Bh` writes min(CX,19) bytes at ES:DI and returns that length
  in AX. The FOSSIL 5 block includes a far name pointer, the line in force,
  both ring sizes and room, and the draft name
  `RDCUDOS USB serial port`.
- `05h` in FOSSIL mode returns to BIOS mode, keeps flow and
  DTR and makes no pass unless a break must end. In BIOS mode
  AL=1 sets modem control from BL. Every other AL reads
  modem control into BL, preserving BH. Both return status in AX.
- The BIOS timeout takes the byte at 40:7Ch and following for
  COM1-COM4, at 18 ticks per unit (approximately one second),
  one unit for zero or a port without a byte. Sample the full
  40:6Ch tick count at wait start and on timeout checks, which
  can run more than once inside a parked pass; a backward count, including midnight, is one tick.
  FOSSIL waits have no tick deadline. BIOS `01h` and `02h`
  use the deadline above. On failure both OR bit 7 into AH's
  line status. FOSSIL `01h` puts modem status in AL even on
  failure (`rdcui14.inc` 684-705); BIOS `01h` and either
  `02h` retain input AL. Test absence, changed generation,
  gate refusal and TX halt where applicable.
- `08h` waits for drain in either mode with L_TIMED=2
  (`rdcui14.inc` 799-818; only value 1 tests the deadline at
  353-359). It exits on absence, generation or stop change,
  pass refusal or TX halt. On failure BIOS ORs bit 7 into
  input AH; FOSSIL preserves AX. Give this its own vectors.

- `03h` AH in BIOS mode has bit 0 for RX ready, bits 1-4 for
  overrun, parity, framing and break, bit 5 for TX room and bit 6
  for empty and idle. FOSSIL uses bits 0, 1, 5 and 6. AL holds the
  line levels in bits 4-7 and the deltas in bits 0-3 (RI ends);
  bit 3 is always set in FOSSIL mode. See section 12.3 for absence.
- `00h` in FOSSIL mode uses codes 000 and 001 for 19,200 and
  38,400. A stop bit set with five data bits means one and a
  half stop bits. A function above `1Bh` returns AX FFFFh.
- The portless functions in question 845 (`07h`, `0Dh`, `0Eh`,
  `11h`-`13h`, `15h`, `16h`) use their own arguments whatever
  DX holds while a DOS port is in FOSSIL mode. `18h` and `19h`
  may cross the ring end and publish each changed count once,
  after the bytes. With no device `01h`, `0Bh` and `19h` put
  nothing; keep the function-specific answers in section 12.3.
- After portless dispatch, a matched numbered COM1-COM4 call
  checks its 40:00h entry and chains where claimed. Assignment starts at `/COM:n` or COM1, skipping those
  entries. Beyond COM4 use DX+1 for the numbers DOS assigned.

### 14.4 One resident handler and one COMM call (R2)

At an ownership reset, the image clears published TX queue counts and
flow state when it captures the reset snapshot, including a release
to closed DOS. While reset is pending, STATUS and TRANSFER leave these
fields zero and mask INITIAL_RELEASED and SETTINGS_FAILED. Once the image
acknowledges the reset, they can read the new session's publication.
A fresh TAKE starts a reset, so a gate from the preceding session is
masked in the first settings reply while that reset is pending. This
changes the existing mask in place and costs no shell bytes.

The close acknowledgement can precede retirement of the class bulk
cancels. If a new TAKE reaches the image in that interval, either class
BUSY status leaves the owner gates alone and wakes the worker for a retry.
The close still publishes its captured reset and purge counts at the
existing boundary. The pinned class interface offers no query for
completed session retirement.

COMM binds the result to its own caller settings count when the shell
reports STAGED. It accepts SETTINGS_FAILED only when the matching reply's
applied sequence is the publication captured for that count, including
when staging and application appear in the same reply. The image latches
a hard class-open refusal (not a busy one): it sets the failure gate and
settles the settings and the reset, and does not open the port again
until a new reset, so the gate shows in the reply that stages or on the
next poll, with applied equal to published. A gate from an
older publication leaves the exchange to retry within the open bound.

The host cases hold a class IN cancel across the owned close, seed a
stale shell gate before TAKE, and send stale COMM replies both before
and after staging. Altered copies restore each old decision.

The receive fence in ser_fence_rx depends on the pinned function
driver's private InPipe layout and its States/StHead ring, including
StCount and UC_STATES. Check this dependency when moving the pin.

Add the draft RDC multiplex function RDCU_FN_SER_XFER at 0083h.
0082h stays reserved and answers BADFN. The second entry in
`rdcui14.inc` shares the INT 14h serialization and ring helpers.
The handler alone writes every front-end field, including the
current COMM token. COMM has no area pointer. The image keeps its
section 12.1 fields and publishes lifecycle and applied counts
for the handler to consume under the same exclusion.

**Version and entry.** The previous default was 0.11. Carry forward 0090h-0092h
and their pointer probes. Publish 0.12 (minor 12, word 000Ch) in the
installation answer DX, the 20-byte public block and INFO.version.
Pair shell and image by the existing package identity check. Keep
PORTS and RATE at 0080h and 0081h, with the same arguments and the
same 32-byte PORTS row, state bits and layout. The RDC multiplex
AL=01h entry accepts XFER before the ordinary gate and request loop.
The image's native request dispatcher refuses 0083h, as does the
WINUSB-compatible D4h entry before forwarding, both with BADFN
and zero retlen. The matched RDCU_API_V09=0 comparison pair stays
at 0.8, refuses 0080h-0083h with BADFN and exposes no new state.
Extend FNINFO and fnrun.py for the version probes, the serving
default and 0.8 pairs, D4h, and the unassigned 0084h-008Fh range.
A valid XFER on a stopped 0.12 shell can report AWAY without calling
the image. All other earlier functions keep their established gate
and version behavior. For staging discovery, on the RDC multiplex ID alone, AL=04h
takes no arguments and returns AL=FFh, BX='RD', CX='CU' and DX
equal to stage_seg, the segment of the separate allocation.
INIT publishes it after extending the break address returned to
DOS. The value is zero when unavailable. Discovery makes
no image call, preserves other registers and caller flags, and
is available with the worker stopped. Legacy 0.8 and D4h keep
their existing answers. Clear BX, CX and DX before discovery, then check the signature
and segment after the 0.12 installation check. The new resident entries and
helpers and any new Windows INT 2Fh or INT 17h shim assembly are new assembly
under D43. Sections 14.4-14.6 give their entry, exclusion,
argument, result and test rules.

**Request.** Use the 32-byte rdcu_apireq. arg0 is the zero-based
PORTS slot. arg1 is 0 transfer, 1 take, 2 release, 3 status or
4 lease control. arg2 is zero except for lease control, where
0 holds the lease and 1 renews it and clears the hold.
buf points to an in/out block and buflen is exactly 96. All
integers are unsigned little-endian. Far pointers are offset then
segment. Zero all reserved and output bytes on input.

| Bytes | Input |
|---|---|
| 0-3 | Session token, low word then high word (DX:AX order). Zero for a fresh take |
| 4-7 | Baud in bits/s |
| 8-11 | Data bits, DCB parity, DCB stop code, DCB parity-check enable (one byte each) |
| 12-13 | Changed-settings count, modulo 65536 |
| 14-15 | Flow mask: bits 0/1 remote XON/XOFF TX hold and local RX XON/XOFF, bits 2-4 CTS/DSR/RLSD TX holds, bits 5/6 RTS/DTR RX flow |
| 16-17 | XON and XOFF characters |
| 18-21 | DCB XonLim (queued bytes on release) and XoffLim (free bytes at throttle), two words |
| 22-23 | Windows root PSP segment on take or conditional re-take, zero otherwise |
| 24-29 | TX far pointer and byte count, up to 1,024 bytes (14.5) |
| 30-35 | RX far pointer and room, up to 1,024 pairs (14.5). The span holds two bytes per position, data then associated status |
| 36-39 | Last answered overrun, parity, framing and break channels |
| 40-41 | Flags: bit 0 ring-only, bit 1 stage settings, bits 2/3 purge TX/RX, bits 4/5/6 DTR/RTS/break wanted, bit 7 conditional re-take, bit 8 saved DCB replay |
| 42-45 | USER RX queue capacity and free space (two words) |
| 46-49 | Last answered CTS, DSR, RI-end and DCD channels |
| 50-51 | Manual operation byte (0 none, 1 SETXOFF, 2 SETXON, 3 SETRTS, 4 CLRRTS, 5 SETDTR, 6 CLRDTR), reserved byte |

A normal fresh take supplies a zero token. Both forms of take
supply the Windows root PSP as specified in 14.5. Transfer and take may
suppress the optional pass with bit 0. Conditional re-take
supplies bit 7 and the ended token. Release supplies only its token
and bit 0. A transfer supplies the current token, the requested
settings, purges, spans and acknowledgement bytes. A replay
requires bit 1 and the newly re-taken token, and carries no old
break. A manual operation uses the same settings channel and is
staged separately from a full DCB update. Zero lengths require
null pointers. All unused fields and unknown flags are zero.
Status is always ring-only and takes just the token. It reads
lifecycle, counts and status without moving data, advancing
event acknowledgements or entering the worker. A successful take
returns the channel counters at the new owner's baseline.

Lease control is always ring-only. Supply the current nonzero
token at bytes 0-3 and zero all other input bytes, with no TX or
RX spans. Under the handler guard, hold sets the held bit and
clears the contest. Renew clears the held bit and the contest.
Neither form changes the token, moves bytes, acknowledges events,
stages settings or runs the worker. Both are idempotent. A live
slot with a non-matching token returns BUSY and the validated
mismatch bit with no lease change. The ordinary terminal
lifecycle answers take precedence.

| Bytes | Output |
|---|---|
| 52-55 | Token on a successful take, transfer, status or lease control, zero otherwise |
| 56-59 | Present flag, generation byte, lifecycle (0 AWAY, 1 ABSENT, 2 PRESENT), modem levels (8250 upper nibble) |
| 60-61 | COMM line error events (bits 0-3 overrun, parity, framing, break), modem deltas (bits 0-3 CTS, DSR, RI end, DCD) |
| 62-69 | Current image channel bytes in the order of 36-39 and 46-49 |
| 70-73 | TX bytes taken and RX bytes returned (two words) |
| 74-79 | Unsent core TX outside the ring (including pending flow), submitted TX still in flight, TX in the ring excluding its in-flight payload (three words) |
| 80 | Bits 0/1 worker ran/work owed, bit 2 settings or manual operation staged, bit 3 same stopped attachment ready, bit 5 stale or mismatched token |
| 81 | Bits 0/1/2/3 remote XOFF hold, XOFF sent, transmitter halted, bridge idle. Bit 4 manual TX hold |
| 82 | Bits 0/1 TX/RX purge accepted on this call, bits 2/3 initial gates released / applied settings failed |
| 83 | Reserved |
| 84-87 | Settings publication count and applied count (two words) |
| 88-91 | Published TX/RX purge counts and applied TX/RX purge counts (four bytes) |
| 92-95 | Reserved |

The request status and retlen are written in the request frame.
AX returns status; the token's DX:AX word order describes the
packed field. The call furnishes no token in registers.

Associated RX status uses the low four line-error bits in the
same order as byte 60 and bit 7 for byte/span attribution. Unknown
attribution is zero. Every call writes one complete result or
leaves all payload unchanged. AX equals request status when the
request can be answered. Use the existing numeric RDCU_E_
values: OK=0, BADFN=1, NODEV=2, SMALL=4, BUSY=5, NOCORE=6,
AWAY=7 and BADARG=9. Preserve the other caller registers and
INT frame flags. Initialize the request's reserved fields as
in record 0007. Export the packed C and NASM offsets and check
their equality in both builds. Validate the request address first
(existing BUSY in AX alone if the shell/handler is entered or the
request frame cannot be acquired; unsafe request address is BADARG
in AX alone). Check the ES:BX frame, result and nonempty spans against
the fixed staging block in 14.5 before any access. The one exception is
the frame's function word, the RDC multiplex entry's only way to tell
XFER from other functions: it is read first, and nothing else of the
frame is read before the staging address and entry guard checks. The ordinary
resident exclusion stays in force outside this dedicated block. Stage the input block once before opening
IF, and capture all operand spans before the pass. Perform
validated data copy and count publication under the guard; a
reentry never reuses the staged operands. Validate op, flags and slot range, then
length (SMALL for a short block, BADARG for oversized or invalid
fields/spans). These errors and NOCORE return zero retlen.

For a valid request apply these rules in order, both before the
optional pass and in the guarded commit after it.

1. Actual stop or removal wins. Consume the markers first. End
   the affected owner and return its terminal result on release,
   without publishing ring or settings changes to a stopped or
   replacement slot. Removal, an unassigned or disabled slot,
   or a missing device outside an ordinary stop gives NODEV/ABSENT.
   A remembered stop gives AWAY even after reopen, except for a
   conditional re-take with the exact ended token, ready set and
   worker admission open. Removal takes precedence over stop.
2. A transient worker refusal (busy, unsafe DOS or a momentarily
   closed gate) skips the pass and preserves pending work. A
   matched live token may still release, read status or accept
   bytes into the ring if its reset gates permit movement and
   the handler guard is free. A fresh take needs only that
   guard and a present, available slot. A take on a live owner
   or a mismatched request answers BUSY. A valid competing take
   marks the owner contested under 14.5 and returns BUSY
   while the owner is live. INT 08h runs contested expiry, and
   the Windows broadcasts end the session as specified in 14.5.
3. A pending wake is acknowledged only by the next HOOK poll
   that actually runs a pass for that port. Maintenance and
   resuming a park for other work leave that port's wake due.

For these lifecycle results and BUSY after validation, retlen is
96 and only presence, generation, state and applicable lifecycle
bits are filled; all movement and event fields are zero. Mark
a validated stale/mismatched token with bit 5, as distinct
from a temporarily busy handler entry. PRESENT
describes the current visible slot even when another caller owns
it. A stopped or removed token can never mutate that slot. An
accepted take, transfer, release, status or lease control answers OK
and retlen 96. Lease control fills only the returned token and
presence, generation and lifecycle fields. PENDING is unused. A blocked pass can leave the earlier work
owed and the current ring operation can still be accepted.

**Ownership and lifecycle.** Use a 32-bit per-open session cookie
(the token) allocated from an installation-wide serial.
Increment a 24-bit installation serial modulo 2^24, skipping
zero, and append the slot's current generation byte in the low
eight bits. Skip any value still held as live or ended in the
resident table. Full token and slot are checked on every call.
COMM discards an ended handle's ability to send when it closes,
and never queues an old XFER for execution. The serial wrap
does not exhaust opens. An arbitrary saved raw call held across
a full token cycle can alias a later token, so this field is
an ownership cookie within the stated call lifetime.

Take and release each publish a complete reset in one guarded
handler entry. Use the ring purge mechanism of `04h`
(`src/dos/rdcui14.inc` 746-753). Take sets SPF_OPEN even for an
unopened slot, as the ordinary handler does in s14_open (220,
281-286). Release returns to the closed DOS session, so the
next numbered DOS call uses s14_open and the BIOS mode by
default. The handler alone writes the front-end fields in the
table. COMM supplies changes by XFER while it owns the slot.

| Field | Take baseline | While COMM owns | Release and next INT 14h use |
|---|---|---|---|
| Open and mode | Open, DOS FOSSIL bit clear | No numbered DOS dispatch | Clear both; next call opens as BIOS, and 04h can select FOSSIL |
| Lease | Unheld and uncontested | Handler holds, renews or marks contested as in 14.5 | Clear hold, contest and root PSP on release, expiry, Windows session end, stop or removal |
| Legacy FLOW and break | Clear both | Legacy byte stays zero; token-qualified break writes SP_BRK | Clear both; DOS controls them as before |
| DCB flow mask and parity-check enable | No COMM flow or parity checking | Full DCB writes these; image uses the COMM mask while owned | Clear both; image uses DOS flow policy, including later SP_FLOW changes |
| XON/XOFF characters and limits | 11h/13h, limits zero with flow disabled | Full DCB writes validated characters and watermarks | 11h/13h and the DOS defaults of one quarter of RX capacity for both limits (AcDefaultDcb); no COMM thresholds |
| USER capacity and room | Zero, with first I/O gated | Matched XFER supplies validated capacity and room | Zero and ignored; DOS flow uses resident capacity and occupancy alone |
| Desired DTR and RTS | DTR high; preserve RTS for an open DOS port, otherwise high | DCB or manual modem operation sets desired levels; image may throttle independently | Both clear at close; s14_open raises both on the next DOS call |
| Manual TX hold | Clear | SETXOFF sets this hold; SETXON clears it and the remote XOFF hold | Clear; DOS uses only its own flow policy |
| Line and RATE | Keep line and line generation, with any override | Fresh DCB application advances line generation and supersedes RATE; saved DCB replay and manual operations leave generation and RATE intact | Keep the last line and generation, with any current override; DOS 00h supersedes RATE |
| Both rings and staged flow | RX discarded and TX purge boundary at current TXWR; count both purges | Token-qualified movement and independent purges | Same purge publication; image discards old flow bytes and holds with the old session |
| Settings and applied counts | Count a full settings change and return its publication count and both accepted purge counts | Handler publishes settings and purge counts; image alone advances the applied counts for completed boundaries | Count another full settings change; no COMM wait survives release; DOS uses the pending reset boundary |

The image snapshot starts from its previous DCB
(`src/common/rdcusrg.c` 733-753), so a reset is always counted,
even for identical settings. On either transition explicitly
apply every field in the relevant baseline, including image flow
state and temporary modem throttles, before reopening the gates.
On release the image closes the old session through ser_pass
(831-845), or applies the DOS baseline before servicing the first
DOS call if it opens before that pass. Keep the last line and
RATE under the normal replay rule in either case. Applied counts
keep their preceding values until the image completes the new
boundary. A take returns the accepted reset counts. After
staging the initial DCB, await the settings publication returned
for that DCB and both purge counts returned by take, for the new
token, with both gates released.

Publish the reset counts, owner and cookie under the same guard.
A refused attempt before commit leaves the current session
intact. No caller pointer survives either transition.

Use the existing `04h` and section 13.6 purge rules when a
purge is already outstanding. Publish RXRD at RXWR and the
current TXWR boundary before counting the new purges. A parked
settings snapshot applies only its captured counts and TX
boundary. An older completion advances only its own count
and TX boundary, never clears the newer publication. The next
snapshot handles the newest boundary. Keep pulls gated by the
existing pending settings/purges test through that boundary.
Gate RX and TX on both transitions as soon as the reset is
published, including callbacks that run before the next snapshot.
The current RX callback tests present and capacity (197-223);
check the reset there too. Discard queued RX and its sideband,
and old staged core RX and flow before acknowledging the reset,
including callbacks deferred from the previous session. Bulk IN
submitted before the boundary completes as cancelled in the class
adapter (`src/adapt/rdcuclad.c`), so its bytes and in-band status
never reach the class; one that completed first is held in the class
and dropped by the purge. Held RX
from the old boundary cannot be delivered to the new one. TX
completions may retire only their captured payload and boundary;
old completions cannot advance the new session's applied counts
or update its flow or event state. Bytes already delivered to the
bridge lie outside the purge. A DOS call arriving while release
is pending can publish its usual settings, with movement held
behind the reset; no snapshot or coalescing can omit the full
baseline and both reset purges. End any old transmitted software
throttle through the core's flow reset before enabling new data.

The byte counters must not lap an outstanding snapshot. Reserve
a count for reset by coalescing repeated purges at the latest
unpublished-to-the-worker count before wrap can reach the
applied count. Update its boundary under exclusion. When a
snapshot owns that latest count, advance to the next count for
the reset. The image records the reset count its snapshot holds in
the private owner row, which tells the handler a captured latest
count from an uncaptured one. The worker acknowledges only its
captured count and boundary. This also applies to DOS purges. Test a previously
closed first take, a take over a live DOS session with pending
purge, parked control and deferred RX/TX completion, and release
directly to DOS with a manual hold and nondefault watermarks.

At an actual stop publish the shell stop marker before
reopening the gate, under the handler's exclusion. Consume it
for COMM ownership independently of image Gone, record the
ended token and AWAY, and clear the live owner. A refused stop
before that boundary leaves ownership intact. When the ended
owner was COMM, make the next usable attachment start at the
closed DOS baseline before exposing it to either entry. That
initialization belongs to the new attachment and never applies
an ended token's counts, bytes or operations. Ordinary DOS
open and mode fields survive Gone as in 13.9. A physical Gone
or loss of usable identity is separately latched for COMM,
including departure detected while stopped. Stop-induced
Gone by itself does not set the removal marker. If departure
and same-identity reattach were both unobservable during
stop, apply the section 13.9 identity evidence on return;
an inconclusive match answers ABSENT. Consume it before
the next publication for that slot. It gives sticky ABSENT
for the ended token even if a replacement is already present.
An ordinary stop is still AWAY after a matching attachment
returns, including a full stop/start between turns. Mark
re-take ready only after the section 13.9 identity and
availability checks; inconclusive identity gives ABSENT.
Conditional re-take requires exactly the ended token and ready.
An intervening owner invalidates that right. A late release
with an ended token changes nothing. A fenced controller's
slot stays unavailable under 13.9; other slots remain usable.

On AWAY or ABSENT retain USER RX for reads, discard USER TX
including any immediate byte, report CE_MODE and zero output
queue, and refuse further writes. Only AWAY can resume: read
status with the ended token, re-take on ready, then stage the
saved DCB and modem state with replay and no saved break. Gate
new I/O until applied counts and gate status satisfy 14.5.
An ABSENT or conflicting owner keeps the handle failed until
close. Restart never replays pending user data.

**Writer and ordering.** Keep the eight DOS acknowledgement
bytes at block offsets 20-27. Each COMM call acknowledges only
the last returned channel value or its previously accepted
copy. The handler keeps the COMM mirror and last-returned
bytes in its private row, alongside live and ended 32-bit
tokens, reason, ready and generation. At take baseline the
DOS acknowledgements to the DOS counters and initialize the COMM
mirror and last-returned bytes to the current COMM channels.
At release discard those COMM acknowledgements and baseline DOS
to its own channels. Do this under ownership exclusion. The
image owns both counter sets and coalesces against the selected
bank (14.5).
Zero private state and both banks at INIT. The handler owns
settings and purge publications; the image owns the applied
counts. Carry independent TX/RX purge acceptance bits and
counts, so either boundary can complete while the other
is still owed.

For COMM settings, increment the caller's word count modulo
65536 on each application line set, including an identical
DCB. Keep one staged publication outstanding and coalesce
later caller changes to the newest snapshot before staging
it. Track unstaged changes explicitly, so wrap cannot make
a waiting change look acknowledged. Match the count in the
synchronous staging reply to that caller snapshot before
waiting on the handler publication count. The handler increments its own settings
sequence when it stages a change (including replay and manual
operations), modulo 65536, matching a single outstanding
COMM settings publication to the image's applied count. A
fresh application line set advances the handler's line
generation and supersedes RATE as in record 0047. A replay
restores the saved line and modem state without advancing line
generation. Manual modem, break and flow operations also keep
line generation. Serialize RATE with line publication and
the worker. Keep the existing line acknowledgement and
pending-work rule across wrap, and bind RATE after publication
to the newest line even while its settings are still pending.

Image applied counts describe the settings and purge boundaries
effective in the current core session. Publish them after
the corresponding class work has returned and the gates can
be released, using section 13.6's handling of an optional
control that the device declines. Existing done_seq alone
can precede that point. A failed initialization that cannot
establish a usable session completes with the failure bit.
A COMM flush succeeds when the image acknowledges the TX
and/or RX purge count the handler wrote for that call's
boundary. Hold each selected purge channel at its accepted
count until acknowledgement, except for the mandatory
ownership reset which ends that COMM wait. Compare each
selected channel independently, including across wrap. The task call holds the
port while checking completion by bounded turns until that
result, a terminal lifecycle change or its deadline. Use the DCB transmit
deadline with a two-second ceiling. On expiry report failure, leaving the published purge due.
Before acceptance resubmit the purge only after a definite AX-only
BUSY. Once accepted, poll without the purge flag, also through a
transient BUSY. Commit an accepted purge before reading a settings
failure in the same reply, and judge the flush by that channel's
applied count alone.
Post-boundary writes survive that purge by the TXWR rule;
discard USER bytes only on the selected side and at the
accepted boundary. The image discards pre-boundary RX before
publishing its applied count.

**Execution.** Enter with IF clear. Stage all inputs and
validate all addresses and spans before allowing a pass.
The optional pass runs first, before moving bytes, acknowledging
events or publishing settings, purges or ownership. Then in
one interrupts-off handler critical section revalidate the
present flag, generation and token and consume any new stop or
removal marker. Apply the ordered rules above, including ring-only
admission through a transient refusal. Then apply permitted
controls, move RX and TX, publish counts and
write the complete result and request status. A pending
initial or re-take boundary gates span movement until the
image reports both applied purges and applied initial DCB
settings for that token, with both gates released. There is no pass after
publication. A removal between the pass and the
critical section returns zero movement: no RX is consumed
and no TX accepted. Removal cannot occur inside the critical
section. Lifecycle changes run in the image's timer work;
controller IRQ entries handle the source and cannot execute
that work while interrupts are masked. A removal after the
commit cannot turn the accepted reply into a zero-movement
result. COMM advances by exactly the returned counts and
never replays an accepted prefix under that token or a later
one. Observe the same generation and stop checks before
post-pass INT 14h access (including peek and acknowledgements).

Use the admission and request block of INT 14h's own pass
(`rdcui14.inc` 292-345, `rdcures.inc` 1306-1345) for either
entry. XFER takes at most one bounded worker entry; it does
not use the waiting loop. Under exclusion, the shell reclaims
DONE before reuse when the previous caller has finished with
the result. With a free slot it writes ser_rq and publishes
NEW last. Only RDCU_TA_SER can take NEW
(`rdcuusbc.c` 1937-1954). After a refused entry, the publishing
shell withdraws a request still NEW under exclusion. An
untaken XFER request is also withdrawn when its one entry
returns without taking it. TAKEN belongs to the image until
it writes DONE, including the failed-service path. A
RDCU_TA_HOOK poll can finish TAKEN in ser_service but never
takes NEW or frees DONE (`rdcusrg.c` 888-901, 923-986).
The active shell waiter reclaims its DONE after reading it.
If a caller already returned, the shell poll reclaims DONE
when no active caller owns it; the next handler entry can
also reclaim it. Neither entry overwrites a TAKEN request.
Keep the occupied slot separate from ring-only admission.
No active XFER shares staged operands with a nested caller.
During TRANSFER's optional pass a nested numbered INT 14h
answers unavailable for every matched port, whether owned or
unowned, because the shell is mid-exchange. Unmatched or
BIOS-claimed calls chain. A take cannot change the port of an
active INT 14h wait. A parked core request by itself does not
bar a ring-only release.

The current tick can notice RX room (`rdcusrg.c` 990 onward).
It does not provide a durable immediate wake for every
ring-only TX, setting or purge. Add one pending-work byte with
one bit per enabled slot in `rdcui14.inc` for both entries. Set
the port's bit with accepted work and when a pass leaves TAKEN
or work due. INT 08h and legal INT 28h polls carry the due bits
to RDCU_TA_HOOK through poll_from, separately from IRQ rearm.
Echo ports whose serial pass retired their work and ports
that are absent at the end of the turn, so removal after a
mark cannot keep polling for the departed attachment. Clear
the echoed bits under IF clear, preserving newer or still-owed
work. A maintenance-only turn, an owed start or an older park
without that port's pass leaves its bit set. A parked pass or
deferred purge keeps work due through the worker wake and timer.
Every optional entry checks the timer's DOS safety rules
(InDOS, critical error and active BIOS disk call). The INT 28h
exception applies only to its legal idle path. While DOS is
unsafe, withdraw NEW and leave TAKEN, DONE and wake intact for
the next legal poll or task-side pass. Idle or the next safe
INT 08h can advance the work without a later application call.
An idle poll at a critical error still runs, because the keys of
DOS's "Abort, Retry, Fail?" prompt on a USB keyboard come from it.
It takes no due bits, re-arms no line and tells the image, which
runs no serial pass or serial tick and leaves a worker parked inside
one. Transfers already under way still complete, as they do from the
controller's interrupt at any moment.
Single QEMU readings with a USB keyboard on UHCI read `DIR A:` with
no diskette at the DOS prompt on MS-DOS 6.22 and FreeDOS 1.4. With
the change R repeated the prompt and F answered it until the batch
went on. With the driver built without the change both systems stayed
at the prompt through six keys.
With the change the prompt was also answered before and after a
Windows 3.0 real-mode session, on MS-DOS 6.22 and on FreeDOS 1.4
with the Windows files copied in, one run each.

`rdcu_timed` masks IF and can run the owed start before the
original entry (140-159). For the bounded XFER attempt, if a
start or gate-maintenance entry is first owed, spend the
entry on that alone, withdraw any still-NEW request and
leave the serial wake due. Recheck the gate and lifecycle
before commit under the ordered rules. No XFER attempts both
entries under one mask. On amended HOOK paths admit at most one
bounded image entry per masked step, including when API-stop
maintenance, an owed start and HOOK are all due (`rdcures.inc`
105-155). Carry any unserved step to the next legal poll.
A ring-only operation makes no image call; release of a live
token needs neither the worker nor a free req_ser.

**Owned numbered replies.** Do portless dispatch first. Its
FOSSIL scan skips owned slots; if another unowned
FOSSIL slot qualifies, serve the ordinary portless call. Then
match DX and do the live COM1-COM4 BIOS-table check before any
owned reply. Unmatched or BIOS-claimed calls chain as before.
A portless code reaching a matched owned numbered slot with
no eligible scan follows the table. Keep every register and
all caller flags except for the listed outputs; write no caller
payload and make no BIOS, DOS or worker call on this path.
Here "AH=80h" preserves AL. Preserve BH on BL answers.

| AH | Owned numbered reply (independent of prior DOS mode) |
|---|---|
| 00h | AX=8008h |
| 01h | AX=8008h |
| 02h | AH=80h, AL preserved |
| 03h | AX=8008h |
| 04h | AX preserved, BX preserved |
| 05h | AX and BX preserved |
| 06h | AX preserved |
| 07h | AX preserved, DX preserved |
| 08h | AX preserved |
| 09h, 0Ah | AX preserved |
| 0Bh | AX=0 |
| 0Ch | AX=FFFFh |
| 0Dh, 0Eh | AX preserved |
| 0Fh | AX preserved |
| 10h | AX=0 |
| 11h-15h | AX and DX preserved |
| 16h | AX=FFFFh |
| 17h | AX preserved |
| 18h, 19h | AX=0 |
| 1Ah | AX preserved |
| 1Bh | AX=0, ES:DI and memory preserved |
| Above 1Bh | AX=FFFFh |

Use these unavailable-port replies regardless of the prior DOS
mode. Mark a matched numbered call contested under 14.5 after
portless dispatch and the BIOS-claim check. An owned slot accepts
no DOS byte and has no saved mode to dispatch on. Keep owned refusal, ordinary absence and
transmitter halt as separate vector cases. Functions 06h, 09h,
0Ah, 0Fh and 1Ah have no side effects on this path.

**Checks.** Extend tests/arith/ser14test.py to enter both
resident entries and check every owned reply and each ordinary mode,
all registers/flags and writes, the mixed portless scan and
chaining, take/release around an open DOS session, stale tokens,
wrap, removal/replug and complete stop/resume between callbacks.
Exercise refusal, removal and replacement during the pass and
between the pass and commit, including already staged immediate
TX and RX, with exact replies. Inject an interrupt at each
publication boundary and after the commit. Exercise each
request state on refusal, safe and unsafe polls, idle entry,
owed start, maintenance alone, combined owed work, an older
park, stopped WEP and release through a refused worker gate.
Count a wake only on a HOOK pass for its port. tests/dos-host/sermodel.c
checks ABI results, payload validation, purges, counters and
event banks, old completions, refused stop and a stuck host.
Altered copies must catch ordinary handler dispatch on an owned
port, a second writer and acceptance of a stale token. Check invalid lease arguments and
tokens, held refusals with a live root after 92 ticks, ticks 91
and 92 of an unheld contest, renewal before expiry, and the absence of a contest for
unmatched, BIOS-claimed and portless calls served elsewhere. Check
staging bounds with a conventional load and DEVICEHIGH, including
both ends of the load UMB, overlap with the EMS frame, and alias,
wrap and overlap refusals. Drive both broadcast entries with held
and unheld tokens, DX bit 0 set and clear and win_on set and
clear, including a refused start and reentry before commit.
Check both purge counts, cleared owners and stale-token refusal.
Drive INT 08h with the root block still owned (held), freed
(unheld), reused by another owner (unheld), and with a corrupt
signature (unknown, held). Include coalescing, an invalid
extent and exhaustion of the arena bound. Verify that parent
evidence only adds life. A missing root, invalid or free parent,
loop or depth limit cannot clear the hold. Check ticks 91 and
92 after conversion to unheld, including tick wrap. Check fresh
take and conditional re-take with a valid root, a wrong owner
and an arena unsafe to read. Use altered copies for each
liveness vector and for either broadcast skipping the end or
losing a purge or owner clear. Measure
the worst masked interval on the section 3 timing basis for D34,
including four contested held slots at the arena walk bound.
Check that queued work progresses without a later foreground
COMM call.

**Waits that end on a departed or replaced port.** A numbered `01h` or
`02h` wait that ends because its port is gone answers as an empty port
did before the wait could see a replacement: where the device is not
there, or a stop took it, the line status of the rings with bit 7 (and
bit 0 where a byte was published as the stop began), and in FOSSIL mode
`01h`'s `AL` the modem status of no device with bit 3 (`8008h` for a
full transmit ring), `02h`'s `AL` kept. Where the port is present again
under a new generation, the call answers `AH` bit 7 alone, `AL` kept for
`02h` and bit 3 for a FOSSIL `01h`, and reads neither status bank: the new
attachment's events and counts are its own and a call it did not serve
does not acknowledge them. A program that tests only `AH` bit 7 sees the
same refusal in both cases, and one that reads FOSSIL's `AL` after `01h`
never sees its own character there. `initmodel.py` holds all of these
(presence, generation and completed-stop causes, BIOS and FOSSIL), and
`ser14test.py`'s replaced-in-receive vector holds the replaced answer.

### 14.5 Step 7d, the USB ports in RDCUCOMM.DRV (R3)

Use the installation finder in src/mouse/rdcumous.asm 270-327.
Require API 0.12 and a serving RDC entry for opening USB.
Discover the staging block reserved by INIT, then call
RDCU_FN_SER_PORTS with all arguments zero and a buffer for four
32-byte rows. Check status, bounded retlen and exact row alignment.
Match the requested COM number to the row's com byte and use its
index byte for XFER, including an assigned empty port. Refresh on
open and after a new installation answer. A known USB number wins
over the UART even when absent (`rdcucomd.h` 37-39, assignment
callback at 39); enhanced mode
keeps its existing non-USB path for release 1.

At the end of INIT reserve one separate resident 4,096-byte staging
block for all COMM ports and both modes, on a paragraph boundary.
Reuse the now-idle INIT image after the retained shell and before
the discardable INIT scratch buffers, within the memory DOS gives
INIT. Return the staging segment with offset 1000h as the break
address. The shell's protected resident span and 64 KiB size
accounting continue to cover the shell alone. Compute the exclusive
end base + 1000h in wider arithmetic. The whole interval must be
within the INIT allocation. Where EMS supplies a page frame
[frame_start, frame_end), require the block end at or below
frame_start or base at or above frame_end.
For a conventional load its end must be at or below A0000h.
For a DEVICEHIGH load in a UMB with bounds [umb_start, umb_end),
base must be at least umb_start and the end at most umb_end and
100000h. At or above A0000h only that load UMB qualifies. Its
allocated start is the shell's load address and its limit comes
from the INIT request. Reject a limit above 100000h or an EMS frame
whose bounds cannot be established. Obtain the frame segment from
LIM EMS INT 67h function 41h when the EMS vector has the EMMXXXX0
signature.

Publish stage_seg after setting the break address. Keep the block
reserved for the driver's resident lifetime. The handler copies the
spans with the CPU. /NOSER, /WIN and the RDCU_API_V09=0 profile
skip the reservation. If placement fails with serial enabled,
discovery returns segment zero and COMM USB open fails, with DOS
INT 14h still available.

Use the reported segment with offset zero in real mode and call
INT 2Fh directly. In standard mode own one writable LDT data
selector with base segment * 16 and limit 0FFFh, using the DPMI
descriptor calls as in src/mouse/rdcumous.asm 328-365. Allocate
and set it on the first candidate open and reuse it through the
last task-side access, including release retries. Free the
selector after a failed first open without cleanup, final close
or WEP; freeing it leaves the DOS block resident. Use the same
real-mode segment in the DPMI 0300h register frame. Recheck the
installation and staging segment before reusing a cached mapping
after an installation change. The transfer block is the only owned
mapping. For installation qualification, read the fixed RDCB header
prefix. Standard mode uses the DPMI 0002h shared segment alias, as
the wheel helper does, without configuring a staging descriptor.
Check the prefix span before reading it and require the signature,
the reported version and the serving state. The DOS shell still
admits each call against the live state.

Use offsets 0000h-001Fh for the request, 0020h-009Fh for the
result area (96 bytes for XFER or 128 bytes for PORTS),
00A0h-049Fh for up to 1,024 TX bytes and 04A0h-0C9Fh for up
to 1,024 RX data/status pairs. The handler requires the published
segment and the assigned subspan for every XFER pointer, including
ES:BX for the request, the in/out block and TX and RX. Validate
each byte length (twice the RX room for RX) in wider arithmetic:
offset plus byte length must be at most 1000h and within the
assigned subspan, with no wrap, overlap or segment aliases.
The private arena code and its state follow the public spans at
0CA0h. An empty TX or RX span has a null pointer. Permit the exact
PORTS request and result locations as staging operands while
keeping the ordinary PORTS caller checks for other callers.
Serialize access with the shared transfer-buffer reservation.

Fill the comd_ops USB row. Validate USER queues and the DCB,
take the token, then stage the initial DCB and modem settings.
An open completes only when a result for that token reports
the matching applied settings count, both applied initial
purge counts and released RX/TX gates. A terminal lifecycle
or initialization failure or expiry at 2 seconds fails open.
The USER receive watermarks are not checked against the queue
capacity, as SetCom300 and SetCom400 check neither: an open, SETCOM
or SETQUE with XonLim or XoffLim above the capacity succeeds, and the
image bounds the effective thresholds by the capacity. The rate and
framing checks are those of the Windows version: on Windows 3.0,
2 to 19200 with no CBR index.

Attempt ring-only release of any acquired token before returning
failure. A short TAKE reply can attest to a token for cleanup only
when AX and the request status both report success, the reported
length covers the token, generation and present lifecycle, and a
new nonzero token agrees with that generation. The short reply
always fails initialization. A conditional TAKE whose reply cannot
attest to the new token can release only the token carried in the
request. A mismatch ends cleanup of that old token. STATUS requires
a matching nonzero token, so an untrustworthy fresh TAKE reply or
an unreported new token from a conditional TAKE relies on resident
session-end broadcasts or contested expiry. Re-take
uses the same applied checks before enabling I/O again.
A complete saved DCB replay leaves RATE in force. setdcb
supplies the DCB characters and watermarks. ext supplies the
manual hold and modem operations and keeps GETBASEIRQ zero.
Break and flush use their XFER inputs. COMM keeps the requested
break state and its outstanding publication count separately from
the applied state. A retry of the same break waits for that count,
including after a timeout or a failed acknowledgement. Polling
preserves the requested break bit without staging settings or
manual controls again.

Split backend calls out of the common lock
(`src/comm/rdcucomd.c` 733-761 for ext, break and flush).
In task context reserve the port, the shared transfer buffer,
the queue prefix, RX room and any immediate byte under
interrupt exclusion. Drop the queue lock for XFER or BIOS
work. Apply the returned counts and causes to that same open
instance before releasing the reservation. UART register work
keeps its existing IRQ exclusion. Backend calls into DOS,
DPMI, BIOS or USER take place outside the queue lock.

**Close, queue replacement and exit.** Windows calls the
SYSTEM timer at interrupt time and COMM application entry
points in task context. A timer callback runs to completion
without waiting or calling the task-side service inline.
It can interrupt an application call; an application call
cannot run inside it. Each task call marks the port in
progress under interrupts off before using it. The timer
skips that port for this tick while marked. It does not queue
a turn for that port. A posted task-side turn checks the same
mark and the open-instance identity, reserves the port before
touching USER storage, runs to completion without yielding
into an application call, and drops the mark before posting
further service. The task-side INT 2Fh path uses a bounded
step with no USER dispatch or message pump. Check these
context rules in both modes.

Close, SETQUE and WEP mark closing or replacing under
interrupts off before reading the queues. Disarm service and
invalidate old posts at the same point. SETQUE commits new
USER pointers under exclusion after the current task call has
taken the mark, then restores service. Flush holds the mark
through its selected boundary result and never dispatches a
queued message while it owns the pointers. Close can make
its own bounded drain steps up to the DCB drain deadline,
with a two-second ceiling for an infinite timeout.
It never waits for a turn. It finishes with a synchronous
ring-only XFER release before returning USER storage. Keep
the token until OK or a terminal lifecycle answer (AWAY,
ABSENT or validated stale token). An AX-only BUSY does not
end the token. Normal task release runs with the buffer
reserved, no active XFER and no DOS writer for the owned
slot. A pending req_ser or another slot's parked image work
does not refuse a ring-only release. Prove the call context
for close and failed open in both modes. In the exceptional
AX-only refusal case keep the closing mark and token, make
one task-side retry after any transient admission guard has
cleared, and report close failure if release is still
unanswered. No successful close can return before release
or a terminal result. After either a failed first open or a failed close, the driver
owns the remaining token and may retry release in bounded
task turns, with USER pointers already dropped. Stop sending
keepalives for that token. A failed first open with no helper
endpoint, an interrupted shutdown or a failed WEP release
leaves cleanup to the resident expiry below. Verify the close
failure answer against stock USER and COMM, including a USER
that disposes of queues on failure.

WEP invalidates the registration and stops the timer first,
then makes one ring-only release attempt per token without
draining. If release of a held token is refused, attempt a
token-qualified lease renew to clear the hold. Free the
standard-mode selector after the last task-side use. An unanswered
token is subject to the resident session end and contested
expiry below.

**Resident session end.** On INT 2Fh 1606h in any mode and at
every new 1605h, end every token of the COMM session. In
`src/dos/rdcures.inc` 974-982, insert the owner end after the
old INT 2Fh call and pop dx, before the DX bit 0 branch or the
later checks of CX and win_on. In .end (1024-1034), insert the
same owner end after pop dx and before test dx, 1. Keep the
jnz .ret and the win_on test for the enhanced-mode hardware
return. Neither early return can then skip the COMM owner end.
Preserve the chained answers and the input mode bits.

Under the resident handler guard, consume stop and removal
first. For each still-live owner run the ring-only release
reset, purging both rings and publishing both purge counts as
for take and release, then clear the owner, token, hold, contest
and root PSP. A broadcast needs no worker pass or staging buffer.
If it interrupts an active handler, latch the session end so the
guarded commit consumes it before any further publication or
take. An interrupted call from the ended session cannot publish
an old token. An empty or repeated broadcast cleanup is harmless.

**Contested expiry.** For exit without a broadcast, including
Windows 3.0 real mode and a fatal exit, bind each token to the
Windows root PSP on take. In the Windows root context at COMM
initialization, COMM queries INT 21h AH=62h (BX is the caller's
PSP). Use the real-mode entry in real mode and a DPMI 0300h
simulated INT 21h in standard mode. Keep that root segment and
pass it in bytes 22-23 on each take and conditional re-take. At
the resident real-mode take entry, validate the supplied root
against its DOS memory block as described below. Return BADARG
for a malformed root segment or confirmed loss of ownership.
If the arena cannot be read safely or the walk is inconclusive,
return BUSY and retry in task context. Save the live root when
committing the take.

Take starts unheld and uncontested. A matched numbered INT 14h
call or a valid competing take marks a contest at the current
tick even on a held owner. Further contenders leave that mark
alone. A matching transfer, status or lease renew clears it,
even with zero bytes moved. A transfer or status leaves the
hold in force. Uncontested idle ownership does not expire.

In INT 08h use st_irq0 (`src/dos/rdcudos.asm` 1242-1273).
Under the handler guard, before worker safety and gate checks,
scan at most four slots. Defer a busy handler to the next tick.
For a contested held slot, test whether the Windows root PSP
still owns its DOS memory block. Use the DOS List of Lists
already obtained during INIT for drive letters (record 0002,
section 4.9). Read the current first MCB from offset -2 and
walk it by direct reads, with no DOS call from INT 08h.
The layout is in record 0035, section 3. Limit reads to the
conventional arena from that head to the end proved by its
links, at or below the conventional-memory ceiling from BIOS
INT 12h, A000h, and any established lower EMS frame. An
unverified upper-memory chain supplies no death evidence.
Validate the complete extent, and the location of any next
header, before accepting even a self-owned block as live.

The position-independent walk runs by far call in the
otherwise unused tail of the reserved COMM staging block.
INIT copies the template and initializes its state before
publishing the segment. Without that allocation, INT 14h
remains available and there is no positive death evidence.
Each contested slot can advance at most four headers per IRQ0,
with one extra candidate-root read at conclusion. A previously
chained handler that admits a nested IRQ0 does not spend that
tick twice. The private row holds the cursor. A task-side TAKE
uses a separate cursor and the same bounded step. Retry an
inconclusive TAKE. After a short successful walk, revalidate
only if the optional worker turn opened an interrupt window. A
take that needed multiple slices can commit without that turn.
Verify a complete multi-slice scan with a second pass comparing
its header count and contents signature before using the result. A different arena head,
qualified current PSP, count or signature discards the
previous evidence. Recheck the candidate root at the terminal step if its address
lies within the proved arena. Use this read to defer a negative
result when a root may have been recreated behind the cursor,
or to discard positive evidence if its header changed in the
meantime. While DOS is busy, return unknown without reading the
arena or discarding the cursor or the previous pass. Invalid headers
or extents, or a multi-step scan without a qualified current PSP,
discard the partial walk. A single-slice walk
accepts a valid PSP-sized block owned by its root once the
chain reaches its validated terminal extent. No parent pointer
is followed. In standard
mode the full-screen DOS program runs under DSWAP or WSWAP,
and Windows keeps its root block allocated while swapped out.
After a fatal exit or Windows 3.0 real-mode exit without a
broadcast, the block is freed or reused. When the arena confirms
the root is dead, clear the hold and start the unheld contest from
that tick. Further retries cannot move the deadline. Reallocation
to the same PSP segment with the same owner between checks is
indistinguishable from continued ownership.

Only INT 08h runs contested expiry. A contested unheld token
expires after 92 unsigned 32-bit elapsed IRQ0 ticks (about five
seconds at 18.2 Hz). Apply physical removal first, then any planned Gone recorded at
the controller stop boundary. A Windows session broadcast also
discards an ended AWAY token's re-take right before or after
readiness, keeping any deferred closed baseline. At expiry
perform the ring-only release reset, publish both purges and
end the token. A DOS retry or new take can then use the slot.

**Full-screen switch.** Before yielding to DOS, COMM disarms
USB service and sends lease control with arg2=0 for each live
USB token at SuspendOpenCommPorts. Allow one initial task-side
turn and two retry turns for refused holds, with a shared
110 ms deadline for the whole hold sequence. Each turn visits
only tokens still awaiting a hold and makes at most one bounded
ring-only call per token. Check the remaining time before
starting a call, allowing for its measured upper bound so the
call fits before the deadline. Leave interrupts enabled between
calls.
Do not pump messages or wait for helper service. A terminal
answer follows the usual lifecycle path. If any live hold is
still unacknowledged at the turn or time limit,
SuspendOpenCommPorts returns 0 and the driver reactivates.
Renew any acknowledged holds, reactivate any suspended UARTs and
restore USB service after acknowledged renewals. A missing or malformed
hold reply may follow a committed hold. If a retry cannot confirm it,
roll back by releasing that token and fail the local session with CE_MODE.
An AX-only BUSY proves that the call never admitted the hold.
Keep a refused renewal pending for bounded task-side retry with that
port's service disarmed. On exhaustion by time or turn count, fail the
handle with CE_MODE, preserve readable USER RX, discard USER TX and
arm a separate bounded token-release phase. Keep an unanswered token
and its held state for close or WEP. Cleanup reserves one BIOS tick
per call and clears its remaining turns on expiry so clock rollover
cannot restart it. Follow the UART failure path
in rdcu_comd_suspend (`src/comm/rdcucomd.c` 972-977 and
1001-1010), which ungates on failure and reactivates after a
failed first suspend when undoing a partial transition.

A held slot whose root PSP still owns its DOS block gives the
numbered INT 14h refusals in 14.4 even after 92 ticks of DOS
attempts. At ReactivateOpenCommPorts send lease control with
arg2=1 before rearming service. Read the equivalent pre-switch
and return notifications on Windows 3.0 real mode and invoke
the same hold and renew there. The static export reading leaves
those notifications to be verified. Establish that hold reaches
the handler before DOS handoff and renew before service resumes,
including simultaneous opens and a refused entry.

Read WEP with AX-only BUSY, exit without WEP, tick wrap, idle
renewal, stale posts across reload and DOS retry after contested
expiry with Windows never restarted. Verify that an unheld,
uncontested token outlives 92 ticks without helper service. Read
which exit and switch notifications reach COMM and the handler
in each release 1 guest.

**Writes and removal.** Each task-side write, including an
immediate write, offers the bytes in the XFER that reads
status, revalidates the token and lifecycle and accepts the
eligible prefix into the resident TX ring under one guard.
Preserve the immediate-byte priority and any earlier accepted
queue prefix; an immediate byte with no room is refused or
retried while the caller's reservation still holds. Count only
bytes this XFER accepted as newly written. A full ring or
AX-only BUSY admits no suffix to USER's queue. AWAY, ABSENT or
a stale token rejects the write with CE_MODE. Any USER TX
already queued before removal is discarded and reported with
CE_MODE at the next call that observes it. Return retained USER
RX on reads as in 14.4. There is no lifecycle publication
between the final guarded check and ring acceptance. Physical
departure can still happen after the handler accepts the
bytes, before they reach the bridge. The next task call or
service turn observes the ended session and drops unsent data.
Read stop and removal between staging and guarded acceptance,
then immediately after acceptance, for ordinary and immediate
writes.

If TRANSFER fails reply validation, end the session in COMM,
discard pending USER output and report CE_MODE through stacom.
Keep the token for ring-only cleanup and keep previously queued
USER input readable. The resident can commit movement before
writing its reply. STATUS counts describe current occupancy and
can change as the worker drains the ring, so they cannot identify
which bytes of the offered prefix were accepted. A definite
AX-only BUSY leaves the queues and session live for retry.
A malformed TAKE cannot open the port. Release any token
attested by the reply through the same ring-only cleanup path.

**Data and status.** The image and FD own both software-flow
directions for USB: they recognize incoming XON/XOFF once to
hold or release transmission, and generate outgoing XON/XOFF
and RX modem throttling from DCB characters, watermarks and
reported USER room combined with resident/held receive data.
Use a conservative room estimate while it is stale; stop
admission when the ring and the reserved staging space fill.
The image owns CTS/DSR/RLSD device TX gating; COMM still
accounts for the DCB's Windows-visible hold/deadline status.
Use XFER's remote XOFF hold, XOFF sent, TX halted and bridge
idle bits and the modem levels for COMSTAT and event decisions. Report
fXoffHold for either remote XOFF or manual TX hold. Keep both
causes separately, including when both are set. SETXOFF sets the
manual TX hold in the image. SETXON clears it and the hold of a
received XOFF, as the stock driver keeps one flag for both
(ExtCom_FN2). A later XOFF from the peer holds the output again.
SETRTS/CLRRTS and SETDTR/CLRDTR set the corresponding desired
line there. COMM owns presentation, time-outs and deadlines.
The image owns effective device-side holds, including any
independent hardware or RX throttle.
Keep the UART flow logic in the queue helpers for UART only.
DCB mapping supplies XonChar, XoffChar, XonLim and XoffLim
verbatim after DCB validation. A locally requested DTR/RTS
level is distinct from the core's temporary RX throttle.

Throttle when effective free space reaches XoffLim and
release when queued occupancy falls to XonLim. Bound effective
XoffLim below the current nonzero USER capacity so an empty queue
does not throttle. Bound effective XonLim below the resulting
throttle occupancy so a queue replacement cannot make the same
occupancy alternate between XOFF and XON. Zero capacity offers
no receive room. Include outstanding buffered bytes in the
conservative occupancy. Test capacity
before advancing RX. In the image, distinguish
an AcRxPut byte consumed deliberately (flow control) from an
unaccepted byte (full ring, retained by the core). In COMM,
reserve physical USER room for the worst-case number of
returned bytes including PeChar substitutions before requesting
RX. Under that reservation the queue helper reports queued,
deliberately filtered (for example fNull after parity handling),
or full. Only a queued or filtered byte commits the receive
position. Do not request beyond reserved space, so a full
queue never loses a resident byte through XFER. Any result
already taken from the ring is owned by the in-progress turn
until committed or explicitly discarded by a Windows flush or
session close. A Windows immediate byte is staged first when
eligible, retained until the returned TX count covers it.
An image-generated flow byte is retained and retried on failed
admission, before normal output, under the core's transmit
completion rule. Do not take the same byte from both layers.

Route each producer occurrence by the owner at publication.
With DOS owning the slot, use the same four line counters
read by s14_lsr (`rdcui14.inc` 493-525), including occurrences
reported with a packet. With COMM owning it, latch the
occurrence once in the COMM event bank, never in the DOS
counters. Attribute packet status to the matching ring
positions for RX data handling. Publish sideband and data
before the count. The event is latched at production and can
be reported even with full USER RX; RX delivery, filtering and
parity substitution never latch it again. Independent status
has no byte attribution, and the same packet status must not
also enter as a second notification. Retries of a held span
keep the original event identity, including partial admission.
For span-wide attribution apply the status to the reported span
and record that granularity. Apply the DCB fParity/fPeChar
and PeChar rules only to an associated byte. A COMM RX purge
discards purged bytes and sideband; an already latched COMM
event remains due to that owner. USB null filtering also applies
to the substituted parity character. At take re-baseline the DOS
counters by advancing their acknowledgements. COMM seeds its
acknowledgement bytes from the successful TAKE baseline and
latches events in each validated initialization snapshot before
echoing its counters. At release
discard COMM acknowledgements. Either reset discards old ring
bytes, their sideband and outstanding indications for the
previous owner; an old callback cannot deliver them to the new
one. Test the same errored FTDI packet under DOS and COMM,
including full USER RX, partial admission, purge and ownership
reset. Keep the existing event coalescing per channel.

Map the four line bits to CE_OVERRUN (0002h), CE_RXPARITY
(0004h), CE_FRAME (0008h) and CE_BREAK (0010h)
(`rdcucomq.h` 64-68). CE_RXOVER (0001h) is USER RX overflow.
Count the four-slot sideband and private storage in S2.

stacom computes cbOutQue as USER queued data plus an unsent
immediate byte plus the three disjoint XFER TX counts.
Subtract accepted bytes from USER before combining. In
`rdcusrg.c` 226-268 the submitted payload remains in the
ring until completion, so ring-only occupancy is
(unsigned 16-bit TXWR minus TXRD) minus in-flight ring
payload. Count submitted flow in flight and pending flow
outside both the ring and submitted payload. A partial
completion advances TXRD only by delivered payload, returning
the uncompleted tail to unsent occupancy. Failed submit leaves
the payload in the ring and keeps an owed flow byte due.
A halt leaves counts intact until flush, close or lifecycle
discard. EV_TXEMPTY needs a transition to zero with no
pending purge or flow and bridge idle. Completion means
acceptance by the bridge, as in FD record 0013.
Close keeps its token and USER queues pinned while sending accepted
USER output and reading STATUS. Empty means no USER output, zero
resident ring, core and in-flight counts, bridge idle, initial TX
gate released and the TX purge applied. As on UART close, an expired
DCB CTS, DSR or RLSD hold ends the drain. Zero and infinite timeouts
do not impose a DCB deadline. USB also limits the total drain to two
seconds, even with progress, because Windows waits synchronously
for DOS. The close always attempts token-qualified ring-only RELEASE
before dropping the queues. If the drain expires or a live port
cannot drain, close returns the UART timeout result even when RELEASE
succeeds. Refused release retries reserve one BIOS tick within their
budget. The mandatory final release may follow an expired drain.

**Timer and delivery.** At 115,200 baud, 8N1 takes ten bits
per byte, or 11,520 bytes/s each way. At 18.2 Hz a task wake
must move about 634 bytes each way, before scheduling slack.
S1c first reads the actual real- and standard-mode SYSTEM timer
and task-service interval while idle, including any post that
runs late. Request 20 ms (`rdcucomm.c` 33, 237-276 now requests
55 ms); the request alone cannot shorten the observed cadence.

The resident INT 08h poll already moves ring data to and from
USB (rdcudos.asm 1242-1273 and rdcusrg.c 919 onward), even
between COMM turns. USB NAK and the core's held RX protect
USB in-flight data; a bridge with neither enough buffering
nor wire flow control can still lose serial-wire data.
Measure that leg separately. INT 08h cannot move USER bytes.
With one task transfer per wake the current 512 RX and 256
TX rings therefore give at most about 9,318 and 4,659 bytes/s
at 18.2 Hz even with resident polling. Those rings need at
most 44.4 ms between RX turns and 22.2 ms between TX turns.
Two or more calls in one wake still need actual ring refill
or drain to exceed one ring's worth; a faster supported wake
would have to meet the TX interval including task delay.

Recommend task-side XFER for renewal and data service. At the
expected 18.2 Hz, 1,024 bytes per direction cover 88.9 ms at
115,200 8N1 and allow about 18,637 bytes/s each way with one
full turn per wake. This gives about 34 ms of slack above a
55 ms nominal wake, provided the resident worker keeps the rings
ready and the helper and USER queues can absorb the measured
burst. Measure the longest service gap and actual completed
bytes, including DPMI 0300h reflection of INT 2Fh in standard
mode and late posts. Keep the SYSTEM callback to posting and
notification. A published direct far entry would require a
separate protected-mode calling path, and a ring-only timer
call by itself would neither run the USB worker nor prove
task-side delivery into USER queues. Use the existing task-side
multiplex entry and require the measured idle stream gate.

S2 uses the fixed ring layout decided in question 410 in both
ownership states. Use S1c's cadence to assess the idle stream
at those capacities. Measure the RX status sideband, fixed
staging block, paragraph padding, handler and stack separately.
Measure USER queue headroom and the longest masked step at
full staging. If needed, split movement into bounded
guarded spans within one task turn and measure its total gap
and rate. Record S2's measured resident cost and 115,200 results.
If the gap exceeds the 1,024-byte budget even with eligible
reposts, or the resident or masked-step bounds fail, bring the
figures before closing the idle stream leg.

Keep INT 2Fh and BIOS calls on the task side in both modes.
The SYSTEM timer posts to a separate service task's window
and delivers armed WM_COMMNOTIFY of the USB ports by PostMessage
outside the lock. The printer turn posts none. Resolve PostMessage
in task context as in
`rdcucomm.c` 399-411. Record 0006 M8 uses PostMessage as the timer callback's only
USER call. The helper owns the window and survives
the first application. Before the first USB open can succeed,
the helper assigns a fresh serial and records the window and
loaded-module identity with it. The driver records the same
window and serial under its service guard. Every service or stop
post carries that serial; the helper compares it before
dispatch, and the driver validates it again before touching
a port. Keep one registration across simultaneous opens.

Messages carry no driver or USER pointers and hold no module
reference. After validating a service post, the helper takes
a task-side reference to the registered loaded module for that
dispatch. Acquire it only for the matching live registration,
without loading a driver for a stale message. Resolve the
single service entry with that reference held and revalidate
the serial in the call before taking any pointers. It releases the reference
on return, outside the driver and with no further call through
that entry. An active reference defers WEP until that last
reference is released. Last close invalidates the registration
before requesting task-side window teardown; WEP does the
same if shutdown reaches it first. A delayed stop can destroy
only its own registration's window. Keep a cleanup-only
registration after a failed open or close only while retrying
token release, with no USER state. Retire it at a terminal
reply or when a later call observes contested expiry. It holds
no permanent module reference. Prove startup, first-opener exit, last close, WEP
after the last reference, and stale posts across unload and
reload before depending on idle service.

The helper is RDCUCSV.EXE, a hidden Win16 task beside the driver.
The driver locates and starts it by the loaded module's filename.
The helper creates its broker and service windows on its task stack.
The broker assigns a nonzero 32-bit serial from its task-wide counter.
A claim returns the endpoint window, and a second message returns its
serial. Concurrent openers wait for the startup owner to publish its
result, with a two-second deadline and a ceiling of 4,096 yields.
No opener holds the DOS staging frame during startup or the wait.

Endpoint destruction and exit from the message loop invalidate the
matching registration, including its outstanding wake. The next USB
open checks the broker and re-registers or restarts the helper if
necessary. Existing ports resume idle service on that registration.
If replacement fails, the driver ends the affected USB sessions with
CE_MODE, keeping each token for cleanup on close. Each claim in the
same helper task gets a fresh serial even if its window handle is
reused. The helper's queue ends with its task.

Last close posts a stop after clearing the registration. If posting
fails, a synchronous call to the broker marks the matching window
and serial for retirement on the helper task. WEP clears the
registration locally. At ordinary unload it may post a stop. The
helper can retire an orphan during its loop or on a later claim.
At system exit WEP makes no USER call. No pending message carries a
reference to the driver.

Ordinal 101, RDCCOMMTASK, takes a window, a 32-bit serial and a
word selecting a probe, endpoint loss, or a numbered wake or wake
acknowledgement. It loads fixed driver DGROUP and pops eight Pascal
argument bytes. The helper probes the loaded module before taking
a LoadLibrary reference to its existing filename. It resolves the
turn through that reference and releases it with FreeLibrary after
return. Module and instance handles can differ. A failed acquisition
or missing turn acknowledges the consumed wake through the loaded
module when its control entry is available. After 16 timer callbacks
without an acknowledgement, the driver can post a fresh wake.
The window, serial and wake number prevent an older message from
consuming that wake.

The task's CODE is fixed and preloaded. Its preloaded, moveable
DGROUP uses an 8,192-byte task stack and a 1,024-byte local heap.
Its load, window and yield calls are resolved at task time through
GetModuleHandle and GetProcAddress. The USER and KERNEL functions that
`rdcucsv.c` resolves with GetProcAddress are absent from the helper's
static import allow list (`scripts/imports/rdcucsv.exe-win16.allow`).
The helper's static imports also include the Windows application startup's GetVersion, WaitEvent,
GetModuleFileName, InitTask and InitApp.
The driver uses its existing static import list.

In task context give each active port one bounded turn per
message, round-robin. Repost once if work made progress and more
is runnable. A blocked turn waits for the next timer. The helper
explicitly yields to other tasks every four dispatched messages.
A failed notification post restores only causes still armed for
that registration. A read below the receive threshold, transmit
rearm, event consumption or new registration can cancel the owed
delivery. The USB transmit threshold includes the full long sum
of the three resident output counts and queued local bytes.
Measure idle notification and streaming without further
application calls in real and standard mode. During sustained
bidirectional service, measure progress in a foreground task.
Both are release gates. Read WM_COMMNOTIFY where COMM serves
EnableNotification (ordinal 100). Read the armed event and
independent service on Windows 3.0. Read sustained
rate, actual cadence and maximum service interval, queue
high water, backpressure, task switches and DOS-busy delay.
The 115,200 8N1 idle stream at byte equality in both
directions is the release gate. For a continuous idle TX
capture longer than the ring, prime the service queue in
the test fixture before timing; the ordinary write API can
preload only the prefix the ring admits. Exercise that API
separately with ring-full writes and returned partial counts.
Use the normal service turns for all timed movement and state
how the fixture was primed in the test record. Repeat with the
measured sizing remedy if the first run falls short.

Extend comdmodel.c and comdalter.py with the complete exchange,
partial transfers, full versus filtered RX, pending immediate
and flow, events and attributed status, stale reply after
close, refusal/retry, purges, backpressure, callback reentry,
lock exclusion, and idle wake/notification. Include close,
SETQUE, failed open, WEP, stale queued messages and callback
interrupting each task call, in both modes. Check a hold accepted
on retry, exhaustion by turn count and by deadline, and a
partial hold followed by failed suspend and reactivation.
Altered copies must catch handing off after a refused hold,
an extra retry and skipping rollback. Contrast staged
settings with applied counts and exercise partial completion,
failed submit, pending flow, halt and flush in TX accounting. Retain comqmodel.c
and comumodel.c with their altered copies. Both builds check
the DOS/COMM 16-bit paths and the 32-bit image for no C runtime
and check the Windows driver's import list for the new entries.
Use RDCUCMT.EXE and the UART captures of section 5.7 for the
comparable behavior.

### 14.6 Step 7c, the printer ports (R4)

Step 7c merges with step 7d. S3 supplies the common task-side
turn and WM_COMMNOTIFY. The S4 probe covers the timing profiles
in [the timing record](../testing/comm-timing-probes.md).

Question 428 and sections 5.2-5.3 put LPT through INT 17h.
`rdcu_comd_inicom` (ordinal 1) selects LPT1-LPT3 through
`comd_kind` for ids 80h-82h. `lpt_bios` passes those ports as DX
0-2. `lpt_open` checks queues, duplicate open and printer status
with AH 02h. For a queued byte call AH 00h with
AL holding the byte; AH 01h is initialise, used by RESETDEV,
and AH 02h is status without sending. Interpret the returned AH
as BIOS printer status: bit 0 timeout -> CE_PTO, bit 3 I/O error
-> CE_IOE, bit 5 paper out -> CE_OOP, bit 4 clear (not selected)
-> CE_DNS. Bit 7 clear means busy; bit 6 is acknowledge. A busy
or faulted status poll leaves the byte queued. Advance the queue
once per accepted byte; after an ambiguous write timeout report
CE_PTO, remove the attempted byte from the queue and count it
as unsent in the drain result. There is no automatic resend
of that byte. An explicit new write is a new caller request. The
printer error map and timings are the proposed backend rules;
the stock COMM answers remain to be read.

A printer task turn polls readiness with AH 02h and then writes queued
bytes with AH 00h while the printer accepts them. Each printer stops on
busy, timeout or error, or after 256 write attempts. All printers share
an admission budget of about two BIOS ticks measured from the start of
the printer phase, after USB service. The budget stops further BIOS
admission, and an admitted call can run past it. Ready output left at
the budget limit, including output on a printer deferred by the shared
limit, requests another task wake.

A finite nonzero CtsTimeout measures the time without write admission
from the start of that printer's ready poll or from its last accepted
byte. The clock has BIOS tick resolution, so a sub-tick timeout permits
admission in the current tick. When readiness times out, latch CE_PTO and leave
the unadmitted byte queued. After progress, expiration of the shared
budget while ready output remains requests a continuation and leaves
CE_PTO clear. Check the applicable deadlines under interrupt exclusion
at BIOS admission.
At the nominal 55 ms SYSTEM cadence, one byte per timer wake would
limit each printer to about 18 bytes per second. The helper yields after
four messages and each wake also serves the eligible USB ports.
An eligible single-byte foreground call can still attempt one write.
WriteComm prints before it returns, as stock's DoLPT does, so that a
program that ends without a close has lost nothing. It prints while the
printer is ready, for two seconds at most, waits one BIOS tick for a busy
printer and stops at a printer error, so that a printer that is off or out
of paper holds no program. What is left stays queued and is counted in
`cbOutQue`; WriteComm adds its port to an already-posted wake or posts one
immediately for a registered helper. An exit with bytes still queued gives
all printers one drain in WEP, a byte from each in turn. Decided: each
printer has two seconds, which its own calls and the shared waits use up. The
two positions weighed were one limit of two seconds for all, which is the
shorter exit but lets a slow LPT1 cost LPT2 the bytes it could still print,
and a limit for each. Losing the queued bytes of a working printer is the
worse of the two. Printers that never become ready wait together, two
seconds in all; the longest exit is two seconds a port and the calls then
running, about six with three slow working printers. The drain runs whether or not the
helper has ended first. Decided: the two seconds do not cut short a BIOS
call that is already running. A printer that stops inside it, after it said
it was ready, holds the caller for the BIOS's printer time-out, as it does
under stock's DoLPT, which makes the same call; a shorter time-out could lose
or repeat a byte. The time of such a call counts, WriteComm starts no other
byte after it, and it is reported as CE_PTO. Windows 3.0 sends WriteComm a
byte at a time through SNDCOM: calls less than two BIOS ticks apart are one run
and share the two seconds. The run's prints end as WriteComm's do, at a
printer error, at a printer still busy after a tick or with the time, and a
byte is then queued with no printer call until the queue is full. A write queued while the task is running requests
a continuation when that turn returns. If no new output or progress
requests a continuation, a busy printer waits for the next SYSTEM tick.
Close gets a finite admission
deadline even with an offline printer and honours a shorter
finite DCB transmit deadline within its two-second cap. Start no BIOS attempt after
expiry; report CE_PTO and end the drain. Close discards unsent
bytes at that point. The deadline alone bounds admission,
since an admitted BIOS call can still run past it. RESETDEV uses AH 01h
once; cextfcn GETMAXLPT keeps the dispatch's existing highest id
82h through `rdcu_comd_cextfcn`. The host shim invokes the live INT
17h chain directly in real mode, and via DPMI 0300h in standard
mode. No printer payload buffer is needed for the register-only
BIOS calls. The reflected path uses the DPMI host's real-mode
stack. Keep the DPMI register frame in the caller's data
segment, initialize the frame and never pass a protected pointer
as a real-mode address. Run every potentially blocking INT 17h call from task-side
service outside the queue lock, as in 14.5. In the first S4
slice measure the maximum call time on the supported paths,
including busy, timeout and the chained hook. The close
claim requires a BIOS call bound, with at most one admitted
call's slack beyond the drain deadline. This is a measured compatibility profile for the tested
BIOS and hooks. With an arbitrary chained hook, synchronous
close stops admitting attempts at its deadline and returns
after any already admitted call returns. There is no bound on
that hook's return from this driver.

Close passes the same absolute deadline to the host for AH 02h and
AH 00h. The host prepares the arguments, then samples the BIOS tick
clock with hardware IRQs briefly masked, after the queue unlock.
At the same masked admission point, check the pinned reservation for
the port in DX. A reservation retired by suspend or shutdown remains
retired through reactivation, until its owner releases it. Skip BIOS
entry for a retired reservation and leave the prefix pending if the
queue instance survives.
Admission reserves one nominal tick for the phase of that clock.
With IF clear from the sample, STI immediately precedes INT 17h in
real mode or INT 31h in standard mode, so the processor's interrupt
shadow covers the transition into the interrupt instruction. The
queue exclusion is released throughout. In standard mode the entry
boundary is the invocation of DPMI 0300h. The time DPMI needs to dispatch
the real-mode vector is part of the admitted call. The host model
advances time on the queue unlock before each of the two entries and
separately exercises an admitted call returning late.

The current INT 17h vector gets the calls, including a DOS driver
or TSR's hook, and owns chaining. Redirection or network printing
is preserved where that chain intercepts INT 17h. A redirector
that acts only on DOS device or spooler calls is outside that
path; read LPT1 and LPT1.DOS with and without Print Manager.
The backend touches no printer I/O register. Whether stock
COMM uses the BIOS or the port is owed: pair the RDCUCMT LPT
captures of section 5.7 with an INT 17h observation and parallel
output comparison, including a redirected leg. Capture the open,
status, reset, timeout and close answers and compare the printed
stream. A stock answer-file comparison alone cannot identify
its call route.

Extend `comdmodel.c` and `comdalter.py` with a fake INT 17h:
script ready, busy, timeout, paper out, offline and I/O error,
alone and combined; assert AH/AL/DX, queue advancement, bounded
retry and close, RESETDEV and GETMAXLPT. Alter the polarity,
mapping, byte commitment and drain deadline separately. Read
real and standard mode invocation in guests.

The [printer host readings](../testing/comm-printer-ports.md) cover the
portable backend with a scripted INT 17h seam and the targeted Win16
build. The Watcom inline INT 17h and INT 31h sequences implement the
register-only shim above using the DPMI host's real-mode stack.
The common task entry serves the printer ports in real and standard
mode. The guest readings for those modes are owed.

### 14.7 FD's new families (R5)

At FD commit b0521a13 the module declarations under
src/manufacturer/serial are as follows. Public kinds 0-5 keep
their meanings (record 0047). Append these values once; the
DOS binding and the PORTS and RDCUSERP formatters use the
explicit mapping and these display names (draft). Unknown
values display as unknown and never index a table by FD enum.

| FD family | Declaration | Public RDCU_SER_KIND_ suffix and value | PORTS short label (draft) |
|---|---|---|---|
| AC_FAM_MCT | mct_u232/rdcusrmt.c:162 | MCT 6 | MCT U232 |
| AC_FAM_BELKIN | belkin_sa/rdcusrbs.c:87 | BELKIN 7 | Belkin/Per. |
| AC_FAM_ARK | ark3116/rdcusrar.c:143 | ARK 8 | ARK3116 |
| AC_FAM_OTI | oti6858/rdcusrot.c:194 | OTI 9 | OTi6858 |
| AC_FAM_FINTEK | f81232/rdcusrfn.c:198 | FINTEK 10 | F81232 |
| AC_FAM_MCS78 | moschip/rdcusrmc.c:242 | MCS78 11 | MCS7840/20 |
| AC_FAM_MCS77 | moschip/rdcusrmc.c:246 | MCS77 12 | MCS7720 |
| AC_FAM_MCS7715 | moschip/rdcusrmc.c:250 | MCS7715 13 | MCS7715 |
| AC_FAM_EXAR | xr_serial/rdcusrxr.c:264 | EXAR 14 | XR21V141x |

Replace the five-entry indexing in rdcusrg.c 615-658 with
lookup by FD family and selected pinned module metadata. Keep the
existing ACM/FTDI/PL2303/CP210x/CH34x mapping in the same lookup.
Use FD's matcher, interface/alternate selection and endpoint
rules as the source of the transport and its entire claim set.
Replace the blanket FFh assumption where a matched module needs
a different control/companion shape. Decline unsupported matches
before claiming any interface. MCT U232 reads data on the
interrupt RX pipe distinct from status; OTi6858 and F81232
require notification, and OTi has Ready/TxCheck admission.
F81232 supplies RX parsing/strip. At `b0521a13`, the MCS78,
MCS77 and MCS7715 declarations in
`src/manufacturer/serial/moschip/rdcusrmc.c` are at 242, 246
and 250, with AC_PORT_FIRST_ONLY at 243, 247 and 251.
The vendor matcher stops after the first accepted interface
(`src/class/serial/rdcusrac.c` 312-313), offering at most one
port per configuration for these modules. AcChipFindPorts
passes the flags to it (`src/class/serial/rdcusrch.c` 90-104).
MCS7715 also sets AC_PORT_SECOND_BULK to use the second bulk pair of
the accepted interface. Exar uses the CDC Union rule. Claim the selected data and
companion/notification interfaces together or unwind all claims.
Keep other composite interfaces eligible for their own driver.

Bind exactly the list AcChipFindPorts returns at the pin, up
to the available assigned slots. With enough slots the bound
count must equal the length of that list, and the claims must
match the listed functions. DOS's goal of four MCS7840 ports and two MCS7720 ports is
conditional on the open request to FD for per-port enumeration,
channel selection, nonoverlapping claims and a matching vector.
Read exact byte and modem traffic for each enumerated port in
one configuration. If FD provides a multi-port matcher, prove
its new list before enabling that mapping. The other families,
the four-slot limit and the resident and COMM plans proceed
independently of the open MosChip request.

Before moving the pin, run the FD vectors and the DOS binding
model against the candidate pin for every row. Prove the right
pipes and alternate selection, status and RX decoding, initial
control, TX admission including refusal and later progress,
actual data both ways, detach and cancellation. Include a
mixed composite device, every claimed interface, a four-port
adapter, rollback on partial failure, and a full slot set:
decline the next function before opening a pipe. Verify /NOSER.
Then move the pin when FD's interface and modules are final;
add the sources to both builds and record them as built-in
sources in legal-provenance.md with their notices. Use the
module ID tables at the pin and send evidenced ID changes to FD.

Question 417's default stays two. Question 1302 is answered
in 14.11. /SERPORTS:n takes 1 through 4, default 2. Parse once
at INIT and use the existing invalid-switch handling.
/NOSER takes precedence. Any new user-facing message about
the switch is DRAFT.
For n enabled slots with ring sizes R (RX) and T (TX), reserve
16 + n*(64 + R + T) bytes. Slot i has its 64-byte block at
16 + 64*i, RX at 16 + 64*n + (R + T)*i and TX R bytes after
RX. These are offsets from the area base. At the existing
512/256 sizes the area is 1,680 bytes at two and 3,344 at four.
Measure fixed handler and sideband storage separately in S2.
Validate the count and offsets in the image, and use the
enabled count in every loop. Assign /COM:n upward, skipping
BIOS claims for COM1-COM4; assign only through COM9. For
/SERPORTS:4 /COM:8 only slots 0 and 1 get COM8 and COM9,
the other reserved blocks remain unassigned and unbindable.
Report only assigned numbers. RATE's highest in-range slot
is n-1 (3 at four), with NODEV for unassigned or absent slots
as in record 0047 and BADARG for an out-of-range index.
Check four-slot shell and image bounds from 14.3 at build
time. Overflow fails the build.

Keep 32-byte PORTS rows and the segment:offset of the slot's
64-byte block as in record 0047. PORTS labels above occupy
at most 11 characters followed by NUL. The updated viewer
uses a four-row buffer and derives the slot range from
returned PORTS rows, including with a two-slot 0.10/0.11
image. A two-row reader gets SMALL and zero bytes if more
than two rows are assigned. It can still use a two-slot
configuration. Release 1 COMM uses PORTS only to identify
the slot, not to map its storage (sections 5.3 and 14.4).
Update switch documentation and checks with the viewer.

QEMU's usb-serial supplies the FT232 leg. FD owns the family
transport vectors. Phase 14 fixture task 14.4-F owns obtaining
each of the following matching devices or implementing an
equivalent guest fixture for each transport before its 14.4-R
reading. Exercise exact data both ways, line and modem
controls, status, detach and cancellation on each leg.

| Fixture or device for 14.4-F | Distinct stimulus for 14.4-R |
|---|---|
| CDC ACM with Union and combined-interface variants | Companion claims and notification |
| PL2303 revision supported by FD | Revision setup and status |
| CP210x bridge | Line coding and modem changes |
| CH340 and CH341 | Setup and flow |
| MCT U232 | Separate interrupt data and status |
| Belkin/Peracom | Vendor control and RX |
| ARK3116 | Register setup and break |
| OTi6858 | Notification and Ready/TxCheck retry |
| F81232 | Notification and RX parsing/strip |
| MCS7840 and MCS7820 | First accepted interface at b0521a13; compare bound count with AcChipFindPorts and read each listed channel |
| MCS7720 | First accepted interface at b0521a13; compare bound count with AcChipFindPorts and read each listed channel |
| MCS7715 | Second bulk pair and composite claim rollback |
| Exar XR21V141x | CDC Union selection |

All missing family legs remain owed in
`docs/testing/untested-release-1.md` until observed, with
the device or model and separate evidence for each leg.
Host vectors and a binding model do not close a guest leg.

### 14.8 Task 14.5, INT 14h in Windows 3.x DOS boxes (R6)

Read INT 14h at the DOS prompt before and after Windows 3.0
real mode. Separately read its full-screen DOS switch path and
the standard-mode DOS boxes. The controllers stay with DOS
during the switch. Use the hold and renew sequence in 14.5, which extends the
USB timer pause described in section 5.6.
Keep the DOS screen active for more than 92 IRQ0 ticks, with
BIOS and FOSSIL calls naming the owned port both before and
after that interval. The handler gives the immediate refusals
in 14.4 throughout. Verify the MCB liveness test during the
actual switch in both modes by recording the root block's
signature and owner. An unowned port remains usable. Return to
COMM and verify that the same token resumes transfers, then
close and verify DOS access to the original port.
Refuse a hold through the retry limit and verify failed suspend
and reactivation. Separately leave held tokens at broadcast
exit and at an exit without a broadcast. Read immediate owner
end on the broadcast and DOS access after contested expiry
without one, as in 14.5.
For enhanced mode the gate closes at
1605h and the resident answers at once as absent (section 13.9);
B3 supplies the later VxD-backed instance in Phase 7.

### 14.9 Guest readings (R7)

Step 7c merges with step 7d. S3 supplies the task-side printer turn
and WM_COMMNOTIFY. The S4 timing probe supplies the measured call
profiles. The integrated guest matrix below remains open.

Use the tracked capture procedures in
`docs/testing/comm-test-program.md` and
`docs/testing/dos-serial-bridges.md`. Keep the guest receipts
in the eventual test records.
Record each matrix leg as a single emulator reading, with the guest, device, mode, rates,
counts, answers and partial or unmeasured stimuli recorded in
`docs/testing/`. Host models cover the field and ordering
assertions; these legs read Windows or emulator behavior that
the models cannot establish. Use paired stock and RDC captures
where Windows' own answer is the measure.

| Task | Guest leg | What must be read |
|---|---|---|
| 14.9-R, 14.10 | MS-DOS 6.22 with Windows 3.0 and 3.1 standard mode, FT232 `usb-serial` and UART baseline | RDCUCMT answers at the same logical number. Compare 64 KB each way at 9,600, 19,200 and the highest supported rate on the host, with byte equality and no unexplained answer differences. Record timer and task-side cadence, worker turns, break/control lines and flow holds the fixture drives. Release gates: idle notification and a 115,200 8N1 idle bidirectional stream with byte equality and no further COMM call. Verify rearm and unsent-post retry |
| 14.5-R | DOS prompt outside Windows for the real-mode leg | Read BIOS and FOSSIL at the DOS prompt before starting Windows 3.0 real mode and after returning to DOS |
| 14.5-R, 14.9-R | Full-screen DOS switch in Windows 3.0 real mode and Windows 3.0 and 3.1 standard mode | Stay in DOS for more than 92 IRQ0 ticks. Prove prompt BIOS and FOSSIL refusal on the owned number before and after that interval, no 1954h and no leaked bytes. Read exact bytes on the unowned number where available. Observe hold before switching, renewal on return, resumed COMM bytes on the same token and DOS access after close. Force hold refusal through the retry limit and read failed suspend and reactivation. Verify the MCB liveness test by recording the root block signature and owner during each switch. Record the actual real-mode switching path |
| 14.5-R, 14.10 | Windows session end and abandoned ownership | Read held and unheld owner end on 1606h and at a new 1605h, including standard mode. After a refused WEP release or exit without a broadcast, contest the abandoned token and verify refusal until the INT 08h deadline, then read DOS access without restarting Windows. Record the root PSP at take and verify that loss of its MCB ownership clears the hold and starts the 92-tick unheld contest |
| 14.9-R, 14.10 | Windows 3.0 real mode on MS-DOS 6.22 and FreeDOS 1.4 | Repeat the COMM USB and UART comparisons and byte transfers with the real-mode address path; read DOS INT 14h outside Windows. Require the idle event/notification and the same 115,200 8N1 idle stream gate in real mode |
| 14.9-R | LPT on the real and standard mode matrix above | Compare stock and RDC LPT answers and output bytes. Observe INT 17h batches, bytes and BIOS ticks per turn, task reposts, RESETDEV, busy/error/timeout where the fixture supplies them, and printing from Write with Print Manager on and off, including LPT1.DOS and a redirector or chained hook. Measure printer throughput while a USB port transfers data and check the four-message yield |
| 14.10, 14.8-R2 | APM suspend/resume and unplug/replug while open | A stop ends the token; read AWAY including across a complete stop/resume between callbacks, the explicit re-take and DCB restore, and no stale bytes. Check refused stop, close while stopped, SETQUE, WEP, reentry and stale posted work in both modes. Leave an idle open uncontested beyond 92 ticks and verify that the token survives. Unplug gives CE_MODE and needs close/reopen. Read the port view and rate override across APM and COMM line changes, the other controller legs and the owed API 0.8 comparison and FreeDOS FNINFO probes of record 0047, section 6. The enhanced-mode and VCOMM writer readings stay with their phases |
| 14.9-R | Step 7e, byte arriving during open | Inject the byte inside the open window, distinguish it from a pre-open stale byte, compare delivery to the stock answer, and check that the subsequent stream works and close restores vector and mask (roadmap 14.9-R) |
| 14.11-R | Installer /COMM in the release 1 real and standard guests | Compare without and with /COMM, start with the installed driver, read UART, USB and printer, then remove and start with the original driver. Check exact reversal, unchanged stock file and preservation of unrelated edits, including applicable refusal and retry cases in `docs/testing/comm-installer.md` |

Keep the section 5.7 Terminal, serial mouse, simultaneous
opens, task-switch and restart cases in the real/standard
matrix, including USB alongside the UART and printer and the
unowned port remaining usable. Record a separately owed
reading for each missing fixture as in 14.7. Under question
1173 the release 1 matrix is DOS and real/standard Windows
3.x; 386 enhanced mode and VCOMM belong to Phases 7 and 11.

The above readings do not replace the DOS Phase 14 exit in the
roadmap: BIOS and FOSSIL, MODE and COPY, unplug during a wait and
reattach, EMM386/JEMM386, controller coverage, CDC ACM and each
shipped family. Use single emulator readings where those fixtures
exist and record any missing leg.

### 14.10 Steps and order

Sizes are estimates in lane-hours. Take the S1a measurements
before selecting the dispatch representation. Read real- and standard-mode
idle cadence in S1c before checking the S2 idle stream budget.
The S4 timing probe supplies evidence for S3's printer integration.
S5 needs the final FD transport
interface, and S6 uses the final pin for family legs.

| Step | What | Repository | Depends on | Size (lane-hours) |
|---|---|---|---|---|
| S1a | R1 reply, compact generated executable prototype, linked decoder/stack and serial resident baseline/cap measurements, common table and vectors, both runners | rdc-usb-function-drivers and rdc-usb-dos | Authorized measurement and prototype | 6 FD, 8 DOS |
| S1b | Select the measured executable if it fits; otherwise keep the common table and vectors with separate execution | rdc-usb-function-drivers and rdc-usb-dos | S1a, FD record 0038 section 11, 1300 | After measurement |
| S1c | Read actual real- and standard-mode idle timer and task-service cadence, including late posts, and derive the per-direction burst for 115,200 8N1 | rdc-usb-dos | SYSTEM timer and helper cadence probe | Before the S2 idle stream check |
| S2 | R2 SER_XFER resident entry, 0.12 ABI and refusal/version probes, bounded worker turn, conventional/UMB staging, broadcast owner end, bounded MCB liveness for lease expiry, sideband checks and linked resident and masked-step measurements | rdc-usb-dos | 6b, S1b, S1c cadence for the idle stream check, 1301, sections 12.1 and 13.9 | 16 |
| S3 | R3 step 7d and R4 step 7c together, with USB, lifecycle, task service and printer integration in 14.14 | rdc-usb-dos | S2, 7e, S4 timing evidence for the printer close profile | 21 |
| S4 | R4 BIOS call timing probe (14.13); the printer backend joins S3 | rdc-usb-dos | 7e | See the timing record |
| S5 | R5 family proof, pin, bounded port-count switch, build size and tests | rdc-usb-dos | FD families and final interface, S2, 1302; multi-port MosChip conditional as in 14.7 | 12 |
| S6 | R6/R7 DOS prompt and box, family, COMM, printer, lifecycle, view and setup readings | rdc-usb-dos | S1b-S5 as used by each leg, 7f, 7g, fixtures | 16, rough |

S2 is built in slices: S2a the request front end and staging, S2b
ownership (take, release, status, lease, owned replies, portless scan
and the image's reset), S2c TRANSFER data movement, spans, events and
flow, S2d the lifecycle, and S2e the rest. S2d gates every DOS release
and every ownership guest leg that carries S2b.

Against the four-port shell's 1,248-byte segment margin, budget 560
bytes for S2c, 480 for S2d and 208 for S2e. Count linked shell growth,
including alignment. The three slices together must fit the margin.

The maintainers decided question 410 as 512 bytes RX and 256 bytes
TX per port at every port count. The staging call limits in 14.5
stay at 1,024 TX bytes and 1,024 RX pairs. The fixed TX and RX spans run from 00A0h
to 04A0h and from 04A0h to 0CA0h respectively, within the separate
4,096-byte block.

**S2 resident CODE reservation**

The real contract 0000002Bh leaves the two-port shell at 64,800
bytes through initbuf, with 736 bytes free. The four-port shell
reaches 66,608 bytes, 1,072 bytes beyond the segment. Move XFER
validation and execution to a paragraph-aligned resident CODE
block. The two ring sizes and all numbered INT 14h functions stay.
Require 512 bytes of shell-segment room at four ports.

INIT qualifies the CODE range and sets the private far pointer
segment once before hooking INT 08h. The relative code template
shares the INIT sector buffer and is saved in the unused settings
buffer across image loading and page table setup. After copying the qualified template, INIT
extends the DOS break address and publishes the stage segment.
The far call requires both a staged frame and a completed CODE
copy. The reservation lives as long as the shell. CODE follows
staging, and any separate RX status range follows the last reserved
block. The same load allocation, conventional cap, EMS exclusion
and INIT scratch bound protect all three ranges. Caller request
and legacy payload spans cannot intersect CODE.

Without CODE, staging discovery and PORTS keep their existing
replies. When the guard admits XFER and its request frame exactly
matches the staging frame, it returns BADFN (0001h) in AX and
in the frame, with zero retlen and no payload access. Without
staging, XFER returns BADARG (0009h) in AX alone. The existing
busy guard takes precedence.

| Bytes | Two ports | Four ports |
|---|---:|---:|
| Shell through INIT storage before relocation | 64,800 | 66,608 |
| Segment room before relocation | 736 | -1,072 |
| Shell through INIT storage after relocation | 63,168 | 64,976 |
| Segment room after relocation | 2,368 | 560 |
| Linked shell reduction | 1,632 | 1,632 |
| Resident shell without /IRQ | 31,968 | 33,776 |
| Resident shell with /IRQ | 34,050 | 35,858 |
| XFER validation and reply | 541 | 541 |
| XFER span check | 46 | 46 |
| XFER zero-field check | 11 | 11 |
| XFER commit and its transfer, take, release, status and lease paths | 1,336 | 1,336 |
| Far returns to shell callbacks | 78 | 78 |
| CODE template | 2,012 | 2,012 |
| CODE reservation including paragraph padding | 2,016 | 2,016 |

The shell's XFER entry passes FS as the shell segment, CS as the
CODE segment and AX as the staging segment. The validator starts
with DS naming staging. Commit runs with DS naming the shell and
ES naming staging. Resident callbacks execute with the shell's CS.
The guarded entry keeps its interrupt and worker rules. Numbered
INT 14h, the timer and the Windows broadcasts keep their resident
routes.

The reduction is net of the far returns, the guarded entry and the
discarded-tail guards below. Each callback from CODE costs 6 more
stack bytes than the near call it replaces, and the entry 4.

CODE never runs from memory DOS owns. The far call is taken only
after INIT copied the template and the returned break address covers
CODE. With /NOSER or Windows-only operation the serial tail is not
retained, so no CODE is planned. The XFER guard reads the staging
segment before the serial nesting byte, and the timer tick and the
end-of-broadcast latch run only while the resident end still holds
the serial tail.

Check the copied entry at a different segment, the exact refusal,
caller spans, and the placement bounds and publication order with
both port counts. Assemble altered copies that bypass each bound
or publish an unusable reservation. Fill INIT's copy source, and
unreserved CODE paragraphs, with breakpoints before the replies are
checked. Assemble the shell again with the template moved by one
paragraph: only INIT's copy addresses may change outside the
template, and the template bytes must not change. Run the timer and
both broadcasts with a discarded serial tail filled with breakpoints.

The open D34 timing item includes TRANSFER's guarded commit to IRET
after the optional worker pass, at maximum ring movement of 512 RX
pairs and 256 TX bytes. The S2c aggregate-status reading of the completed, maintenance-first
and parked paths took 6,014 to 6,016 steps with IF clear, estimated at
about 1 ms on a slow 386. The calibrated DOS reading remains open.

**S2e DOS associated RX status**

S2e is complete on the DOS side. The class contract appends RxAssociatedState and RxDataSpan to the
size-qualified table accepted by RdcuSrOpen. A class header declaring
the extension gives the original table size as UCIF_CALLBACKS_BASE_SIZE.
The image compiler checks the exact layout and both callback types.
An incomplete declaration, an undeclared increase in table size or a
compiler error stops the build. The image zeroes the entire table and
normally advertises the base size. It advertises the capability at INIT
when built with the declared extension and selects the extended size
only after the shell publishes the reserved block. The current class pin uses the base table, keeps
the aggregate event path and returns zero in each RX pair's status
byte. The class producer and its deferred-span bookkeeping remain
owed in rdc-usb-function-drivers.

The sideband has its own paragraph-aligned range outside the shell
segment. It starts after CODE when reserved and after the 4,096-byte
staging range otherwise. Adjacency reuses the INIT bounds and
alignment. The staging range, including its private arena tail,
is disjoint from the CODE and sideband ranges. The sideband holds
one byte per RX slot, 1,024 bytes at two ports and 2,048 at four.
INIT zeroes the range and extends the resident end before publishing
it. When only staging fits, the image selects the base table.

INIT publishes the end of the reservation for caller span checks,
including when only staging fits. The pointer entry rejects
intersections with the shell and reservation. The legacy request
entry protects the walk tail and any sideband before reading a
frame or writing a reply. Cached INFO copies use the same span
check with the staging segment as the lower bound and the bounded
copy length. It compares normalized paragraphs and admits HMA
copies up to FFFFh:FFFFh without offset wrap. The image checks
legacy payload extents against the whole reservation before
translating the buffer. Both INFO routes reject a buffer inside
public staging before writing to it. Legacy DOS UMB and HMA spans
outside the reservation remain usable.

RxAssociatedState latches the line occurrence for the current owner
before any payload admission. RxDataSpan writes uniform status into
the admitted ring positions before RXWR. The class keeps the
occurrence and offset for a deferred suffix and drops both with the
bytes at a fence, purge or close. TRANSFER reads the resident byte
with each pair. Purge and the take, release and reset boundaries
discard the queued status with the bytes. Close and detach clear
the sideband for the port. The host checks use the pinned class FTDI
parser and deferred queue, with the extended callbacks supplied at the
DOS boundary. Recheck InPipe, States, StHead, StCount and UC_STATES
against the class that implements the extension before moving the pin.

The linked growth is 208 bytes at both port counts, including INIT
reservation, the resident span qualifier, access code, publication
and alignment. The four-port shell has 16 bytes of segment room. The measurements are in
`docs/testing/dos-serial-decoder-measure.md`.

**S2d resident lifecycle**

- Both entry paths consume physical loss before the planned Gone
  marker. The image publishes that marker at detach, including when
  the stop reply is intermediate and the shell later times out. The
  full-stop epoch also fences TAKE across its optional turn. A
  fence that did not detach a port leaves its ownership in place.
  A physical departure remains ABSENT for the ended token. The shell
  publishes the closed DOS baseline at the first usable attachment.
- The image supplies readiness after the section 13.9 identity match
  and arrival. Device presentation at the stopped path can establish
  a mismatch before class binding. A conclusive presentation with no
  matching usable interface also marks departure. An unconfirmed row
  is reconciled after the controller's successful restart and the
  5,000 ms discovery window, or at a failed restart. A controller
  still fenced or awaiting a restart does not start that window.
- Replies keep the visible slot fields on an inconclusive arena walk.
  Terminal BUSY clears the worker-ran bit. Conditional TAKE rechecks
  the ended token, readiness, gate and stop epoch around the optional
  pass. A numbered call during an exchange contests a matched owned
  slot without observing stop or loss. A matched unowned slot
  returns unavailable during that exchange. Ordinary nested calls
  also leave lifecycle evidence for an unguarded entry.
- The two Windows broadcasts end held and unheld owners and revoke
  stopped tokens' re-take right. An interrupted exchange drains the
  broadcast on its guarded return. INT 08h alone ages contests.
  It starts the 92-tick unheld interval at the conclusion that
  confirmed the root dead. INIT qualifies the optional current
  PSP word against INT 21h function 62h.

The linked fixes reduce the S2d shell by 16 bytes at each port
count. Relative to S2c, S2d adds 448 bytes at two ports and 464
bytes at four, leaving 2,032 and 224 bytes of shell-segment room.
The 4,096-byte staging block includes 600 and 644 bytes of
relocated code and private state at the two port counts. At
four ports the 208-byte S2e allocation fits with 16 bytes to
spare. The longest measured masked IRQ0 path with four
contested held slots is 1,052 instructions.

The build-host readings, deliberate alterations, and linked size
are in `docs/testing/dos-serial-int14.md` and
`docs/testing/dos-serial-decoder-measure.md`.

### 14.11 Questions

- **1300. How is the INT 14h/FOSSIL decoder shared?** (14.3).
  (a) Common machine-readable function table and vectors checked
  by both runners as the floor. Adopt the shared executable decoder
  only if S1a's measured linked size and stack fit and its
  no-runtime link passes. Otherwise the floor stands.
  (b) FD's decoder in the DOS image with a mode switch per call.
  (c) No sharing. **Recommended: (a)**.
  Answered (maintainers), (a).
- **1301. How does COMM take a USB port?** (14.4).
  (a) SER_XFER through the same resident handler, with a token
  and one writer of all front-end fields. (b) Direct area access
  with an owner, requiring a fence, lease and epoch protocol
  and a second front-end writer. (c) COMM as an INT 14h client,
  losing either FOSSIL blocks or full BIOS line-error status.
  (d) One function per operation, with more mode switches.
  **Recommended: (a)**. Answered (maintainers), (a).
- **1302. How many serial ports are enabled?** (14.7).
  (a) /SERPORTS:n, 1 to 4 with two by default, as in question
  417. (b) Keep a global cap of two. (c) Always reserve four.
  **Recommended: (a)** for adapters with more than two ports.
  Answered (maintainers: "Switch, default 2 (Recommended)"), (a).
  The switch name is approved as drafted. New user-facing
  message text remains DRAFT.

### 14.12 Provenance

USBWIN 1.3 is the snapshot identified in record 0001, section
11.9, and docs/legal-provenance.md. Paths below use that
record's usbwin:src convention.
`winstor.asm` was read at 2209-2790 and `ser_setup` located at 5836 for
the comparison of section 12.4. `wincomm.c` was compared whole
to the candidate (902 lines), with the finder, loader, ring
service and settings ranges read for section 14.2.
`userial.c` was read at 1-55, 103-145, 284-345, 508-535 and
562-621; `serchip.h` at 1-146 and 571-647. Both icon files
were read whole. Hashes are SHA-256 of the original snapshot
bytes, before removing CR for comparison.

| Snapshot path | Lines | SHA-256 |
|---|---:|---|
| `usbwin:src/core/userial.c` | 670 | `23a2ff940f11ad29f083f3065537aca953eb59c9a76288599cf48def06ee493c` |
| `usbwin:src/core/serchip.h` | 674 | `7b22703705dcd205f01bfedb3b559bdeb22910bd0ff64d9fae1345dba504376b` |
| `usbwin:src/win/wincomm.c` | 902 | `11b381cf222c59769d00074ca2715e75f461d0d4d35a53010a4b69127286711e` |
| `usbwin:src/win/windrvci.asm` | 35 | `7cdf8d7998f3a4d7d58097c2a348cfa00a8e857a1d3ea47a64a3f16d262c778e` |
| `usbwin:src/win/windrvci.rc` | 5 | `ac57535e914cb93e775ecdd6df328961c31793296c2ac6163b137d086670f4d8` |
| `usbwin:src/dos/winstor.asm` | 7750 | `588485feb4c67588febeea05f02e285fff181bf466c6f67a99efbe34aad9dd99` |

This section copies no code. The candidate files have already
arrived; there is no new arrival commit for them. If a step adapts
a named function, make a separate adaptation commit with a row
in `docs/legal-provenance.md` naming the actual source
`candidate/winusb-1.4-pre/win/wincomm.c` (SHA-256
`3b950dae51e8b60d28136a89f990b917973c475eb5d631e8f5b07808a97d8787`),
the adapted range (327-413 or 483-497 as used) and retained
notices. Cite `usbwin:src/win/wincomm.c` and its hash separately
as comparison evidence. With the FD pin move, record each
new pinned module as a built-in source with its notices.
This repository has no NOTICE.md; the provenance record is the
place for that row.

### 14.13 Probe instructions for S1c and the first S4 slice

The probes use the 8254 latch and read-back instructions through port
I/O, with flags saved during a sample. The Windows SYSTEM interrupt
entry preserves the interrupted flags and 32-bit registers across
a far call to its fixed C sampler. It clears direction for that call.
There is no printer call at SYSTEM interrupt time. The Win16 probe
uses RDTSC on the fixture's Pentium to resolve full channel 2
revolutions. The printer entries use the DPMI 0300h frame and the
direct INT 17h sequence of section 14.6. The DOS probe's Watcom
interrupt entry modifies the saved AX only for its synthetic status
and presence responses, or chains to the previous vector.

The clock setup, capture fields and guest matrix are in
[COMM timing probes](../testing/comm-timing-probes.md). Host fixtures
check the capture format, summaries and rejection of incomplete or
inconsistent data. Emulator readings are recorded after the rigs run.

### 14.14 S3: placement and slices

S3 joins the Windows USB backend of step 7d to the printer backend
of step 7c. Sections 14.4 to 14.6 define the protocol and replies.
S2a through S2e supply the DOS service. S3 uses the established API 0.12.
Section 14.14.2 accounts for its DOS shell and core image growth.

#### 14.14.1 Windows task and interrupt paths

| Place | Work in S3 |
|---|---|
| `rdcucomm.c` and Win16 entry thunks | In the Windows root context get the PSP with INT 21h AH=62h. Find a serving RDC installation at API 0.12 and verify the AL=04h signature and segment. Reserve the shared block across PORTS and each staged exchange, including token-only cleanup. Refresh PORTS on open and on a changed installation answer. Check status and whole 32-byte rows within the four-row buffer. Map the COM number to the slot index. An assigned empty slot still selects USB. |
| Win16 address and interrupt thunks | Real mode uses the reported segment with offset zero and direct interrupts. Standard mode owns one writable LDT selector with base segment times 16 and limit 0FFFh, and uses DPMI 0300h with real-mode registers for INT 2Fh and INT 21h. Recheck identity and segment before reusing the mapping. Release the selector after the last access, including failed first open without cleanup, token cleanup, last close and WEP. |
| `rdcucomd.c` and `rdcucomq.c` | Fill the `comd_usb` row and install USB assignment lookup. Key port state by slot and Windows open instance. Wire open, close, settings, transfer, status, break, purge, modem controls, lease and suspend/reactivate. Validate the DCB. Map rate, data bits, parity and parity check, stop bits, flow flags, XON/XOFF characters and watermarks, and desired DTR/RTS. Require the token, applied settings, both applied initial purges and released gates before completing open or re-take. Keep presentation, events and deadlines in COMM and device-side flow and holds in the image. GETBASEIRQ stays zero for USB. |
| XFER and queue commit | Reserve the port, queue prefix, immediate byte, RX room and block under exclusion. Stage bounded TX and RX pairs and call DOS after releasing the queue lock. Validate reply status, length, token, lifecycle and counts. Commit only the accepted prefix and reserved RX, with event acknowledgements, byte status, filtering and parity replacement as in 14.5. Distinguish AX-only BUSY from a completed reply. Count the three disjoint DOS TX counts once, preserve immediate priority and reject writes after lifecycle end. Give each eligible port one bounded turn per helper message. Each XFER admits at most the existing single optional worker pass. |
| Task-side lifetime and SYSTEM notification | Add the separate service task and window of 14.5, serial-qualified posts, transient reference to the loaded driver and one service entry. The timer keeps its UART work and posts service and armed WM_COMMNOTIFY outside exclusion. Failed posts retain their causes. Read armed events and independent service in Windows 3.0. SETQUE, close and WEP retire old posts before releasing queues. Cleanup-only retries keep the token without USER pointers. Hold before handoff and renew before rearming, with bounded rollback. |
| Printer row and task turn | Reuse the LPT row, portable backend and register-only INT 17h shim already in `rdcucomd.c` and `rdcucomm.c`. Wire `rdcu_comd_printer_turn` to the same task service and notification lifetime. Preserve AH=02h status, AH=00h write and AH=01h RESETDEV, bounded writes per port as in 14.6, deadline and reservation checks and the live INT 17h chain. DPMI supplies the real-mode stack in standard mode. |

Any new assembly for the Win16 thunks is under D43. Preserve flags
and non-result registers across direct or reflected interrupts.
The build checks cover the service entry, segment placement, imports and
no-runtime linkage.

Step 7c has foreground paths and portable printer-turn coverage.
Idle output, asynchronous notification retry and close, SETQUE and
WEP ordering depend on the task service and open-instance reservation
that USB needs. The two backends enter together with one registration
and the same exclusion rules. The S4 timing probe supplies the tested
INT 17h profile. An admitted call on an arbitrary chain can still
return after the deadline under 14.6.

#### 14.14.2 DOS inventory and byte budget

The S3 shell measurements through INIT storage are below. Free space
is measured against 65,536 bytes for each limit.

| DOS component | Before S3 | With S3 | S3 growth | Free with S3 | Free-space floor |
|---|---:|---:|---:|---:|---:|
| Default two-port shell through INIT storage | 62,752 B | 62,752 B | 0 B | 2,784 B | 2,720 B |
| Four-port shell through INIT storage | 64,560 B | 64,560 B | 0 B | 976 B | 912 B |

The core image changes include the rate-limited settings refusal log in
`ser_log_refusal` and the hard-failure path in `rdcusrg.c` that
acknowledges a reset and publishes a terminal settings failure when an
owned port cannot open. The 32 B shell budget covers the shared
`.channels` reply in `src/dos/rdcui14.inc`, called for both status and take
so a new owner gets the current event counters. Against the pre-S3
baseline (`b83d4143`), the serial CODE template grows by 7 B at either
port count. After alignment, the shell size through INIT storage is
unchanged. Each shell has 64 B free above its floor.

| DOS requirement for S3 | Existing provision |
|---|---|
| RDC installation answer, API 0.12 and INT 2Fh AL=04h discovery | Shell (`rdcumx.inc`, `rdcucall.inc`). The published segment is available while the image is stopped. |
| AL=01h PORTS (0080h), staging span checks, XFER (0083h) and reserved-code replies | Shell request entry and image PORTS handler. RATE stays at 0081h and 0082h stays reserved. |
| TAKE, RELEASE, STATUS, LEASE and TRANSFER, including re-take, guard, ring commit and worker admission | Shell (`rdcucall.inc`, `rdcui14.inc`). S3 uses the existing `req_ser` slot and worker request. |
| INT 14h owned replies, INT 08h contested expiry and INT 2Fh 1605h/1606h owner end | Shell entry points, publication fences and state (`rdcui14.inc`, `rdcudos.asm`, `rdcures.inc`). |
| Request, result, TX and RX spans and private arena walk | Separate 4,096-byte staging allocation. INIT copies the walk and private state before publication. |
| Staging and sideband placement, EMS and UMB checks and current PSP qualification | INIT (`rdcustg.inc`, `rdcuinit.inc`). INIT qualifies the SDA word with INT 21h AH=62h. Further INIT allocation room varies with DOS load bounds. |
| Applied settings and purge counts, flow, modem and RX status publications, stop and readiness | Image (`rdcusrg.c`). The current class pin gives zero status in RX pairs. The extended table supplies status when the sideband is allocated and the class supplies it. |

The [S2e placement reading](../testing/dos-serial-decoder-measure.md#associated-rx-status-s2e)
records a 594-byte private arena for two ports and 638 bytes for four.
The 160 bytes at [0000h, 00A0h) hold the request and result. The TX
and RX spans at [00A0h, 0CA0h) take 3,072 bytes. After those spans
and the private arena, 270 bytes remain for two ports and 226 for
four. COMM accesses its public spans through 0C9Fh. The optional
sideband brings the allocation to 5,120 bytes for two ports or
6,144 bytes for four, plus up to 15 bytes of leading paragraph
alignment. The S2 CODE allocation is separate from those spans.
The padded `RDCUCORE.BIN` grew by 528 B, from 1,270,832 B on the
pre-S3 baseline (`b83d4143`) to 1,271,360 B with S3. With BSS and stack
it grew from 1,442,048 B to 1,442,576 B. With page rounding and the
paging tables, both builds use 1,428 KiB. The current 6,720 KiB pool
cap leaves 1,472 KiB of the 8 MiB window for the image and tables,
with 44 KiB to spare.

The shell keeps vector chaining, entry guards, installation and
staging publication, ring indices and rings, token and event state,
the request slot, stop and broadcast fences, and the bounded timer
entry. DOS and Windows need authoritative serial state while the
image is parked, stopped or ineligible to run. Those paths share
one writer and preserve INT 14h even without staging. S3 uses the
existing entries and the live BIOS chain, with no new request code,
broadcast, vector hook, module, printer buffer or reflected stack
allocation.

#### 14.14.3 Windows memory and stack

Keep the current preloaded fixed CODE and DGROUP segments in both
modes. UART IRQ and SYSTEM callback code, their reachable C paths,
USER-visible event words and interrupt-visible state stay fixed.
S3 requires no moveable driver segment. Any later moveable segment
would be task-only and need its own placement check. Check linked
lengths and minimum allocations against 64 KiB per Win16 segment.
Keep the guarded 50-byte DPMI register frame and per-port state in
fixed data. USER retains its queues, and payloads occupy DOS staging.

Foreground XFER runs on the calling task's stack. Posted turns use
the helper task's own stack. The 512-byte DGROUP SYSTEM timer
stack and 1,024-byte DGROUP UART IRQ stack retain the roles in
13.3.1 and 13.3.2. Keep transfer arrays and the register frame off
task stacks. Count call frames, saved registers and interrupt-entry
saves before the private stack switches. Measure caller and helper
headroom under nested SYSTEM and UART entry. In real mode count
the direct INT 2Fh path on the task stack. In standard mode count
the protected-mode call and the DPMI-supplied real-mode stack
separately. Include INT 17h in the nesting check. The existing
160-byte timer-path estimate and DOS shell stack readings are
baselines for those paths. Task stack headroom remains to be read.

Read the linked fixed footprint and load/open under conventional
memory pressure in Windows 3.0 real mode, where fixed code and data
consume conventional memory. Read the stack and selector lifetime
in Windows 3.0 standard mode at the existing 16 MB timing profile,
and in Windows 3.1 standard mode. S3 needs no Windows 3.0 memory
fix or new DOS stack allocation.

#### 14.14.4 Slices and readings

Write each host fixture before its implementation slice. Each slice
has one acceptance boundary. Estimates exclude guest runs.

| Slice | Hours | Work and host fixture |
|---|---:|---|
| S3a (done) | 3 | Discovery, PORTS and mapping. Extend `comdmodel.c` and `comdalter.py` with a fake installation and direct/DPMI call seam. Cover signature and version, disabled or missing staging, malformed rows, assigned empty USB, installation change, exact spans, selector failure and teardown. Keep the DOS request and INIT fixtures as the protocol reference. |
| S3b (done) | 4 | USB dispatch, DCB mapping, first take, initialization and release. Script reply shapes, applied counts, partial open, AX-only refusal and terminal cleanup. Check task-only entry and lock release in both modes. |
| S3c (done) | 4 | XFER queue commit, controls and status. Check partial TX, immediate-byte priority, full or filtered RX, attributed status and independent errors, flow holds, disjoint counts, purge, backpressure, removal and stale replies. Retain the queue and UART fixtures and their altered copies. |
| S3d (done) | 4 | Endpoint, task turns and WM_COMMNOTIFY. Inject timer entry at reservation boundaries and failed or delayed posts. Check first-opener exit, simultaneous opens, module references, stale service and stop after reload, notification rearm and fairness. Check segment flags, stack frames, exports and imports. |
| S3e (done) | 3 | Hold/renew and rollback, re-take, SETQUE, close and WEP. Script both modes, accepted hold on retry, exhausted turn and time limits, partial rollback, queued work after retirement and release refusal. Run the S2d lifecycle fixtures and altered copies for comparison. |
| S3f (done) | 3 | Connect the LPT task turn to S3d. Extend `complmodel.c` and `complalter.py` through the common service entry. Check sharing with USB, bounded batches and task reposts, failed notification retry, chain errors, late return, deadline on unlock, reset and retirement without a duplicate byte. |

S3a is done in the Windows driver. Qualify the installation before
discovering or mapping staging. Stopped RDCB answers and PORTS
refusals have separate outcomes. PORTS also distinguishes an invalid
reply, an empty list, a list without the requested COM, and a match.
A validated list replaces the remembered COM assignments. A failed
refresh on the same installation leaves that set intact, so a known
USB COM fails the open without touching a UART. A changed or missing
installation clears the set. The USB open entry receives the slot
index from a fresh matching row, including an assigned empty slot.
S3a adds zero DOS bytes. Its
[host readings and linked segment sizes](../testing/comm-windows-glue.md#usb-staging-discovery-s3a)
are recorded separately.

S3b adds the Windows USB dispatch and its task-side control exchange.
Initialization captures the Windows root PSP. Open validates the USER
queues and DCB before take, then waits for the applied settings and
both initial purge boundaries with the gates released. The deadline
is two seconds. A failed open attempts release before returning.
AX-only refusal leaves an unanswered token with USER pointers dropped
if the cleanup retry also fails. Close and unload use ring-only
release. USB SETCOM, the modem and manual hold escapes, break and
directional flush use the same reserved staging block outside queue
exclusion. The conditional take and saved DCB replay are exercised
at the initialization boundary. Transfer and status follow in S3c, notifications in S3d, and hold
and renewal in S3e.
[S3b host readings and segment sizes](../testing/comm-windows-glue.md#usb-open-and-release-s3b)
cover both call modes.

S3c adds one foreground transfer per USB data call. The reservation
pins the USER queues while the call offers the pending immediate byte
first, the existing TX prefix next, and then the new write. USER TX
advances by the accepted part of its prefix. A foreground write
reports the accepted part of its own offer. RX pairs use physical USER
room, and associated status can substitute a parity character without
duplicating a line event. STATUS is a token-only ring read. The next
transfer carries the channel acknowledgements. A directional flush
commits its accepted boundary and waits for that channel's applied
count. AWAY, ABSENT and a validated mismatch retain USER RX and discard
USER TX. The task endpoint and the re-take sequence follow in S3d and
S3e. [Host readings and fixed segment sizes](../testing/comm-windows-glue.md#usb-transfer-and-status-s3c)
cover both call modes.

The stock comparison then aligned these answers with COMM.DRV
([readings](../testing/comm-windows-glue.md#stock-answers-on-usb-and-lpt-ports)).
Bytes the device does not take are queued in USER's buffer, as
`$SNDCOM` and SNDCOMSTR queue them, and an immediate byte waits in
the slot, so a full queue answers CE_TXFULL and a second immediate
byte 4000h. While an XOFF holds the output, received or set by
SETXOFF, nothing is offered: the queue and the immediate byte stay
USER's to count, flush or replace (XmitEmpty's CannotXmit). cbOutQue
counts the queue and the bytes the device holds, not the immediate
byte. A TX flush keeps the immediate byte. SETXON offers what the
hold kept at once. Without input flow control every byte the device
holds is taken and what the USER queue cannot take overflows with
CE_RXOVER, as DataAvail drops it; a full queue's status pulls them.
The settings failure gate is honoured only once the control's own
snapshot has completed, so the settings after a refusal apply.

S3e adds the lease transitions around the real- and standard-mode
switch entries. BUSY holds are retried before returning from suspend.
A partial switch renews the acquired holds, with unanswered renewals
left disarmed for bounded task-side retries. The suspend entry returns
the result to its caller. Question 1303 records the real-mode handoff reading.

AWAY retains the receive queue and probes the exact ended token.
Once ready, the driver takes the slot again, replays the saved DCB
and modem levels, and waits for the settings and initial purges to
apply. AX-only BUSY or an AWAY race on conditional TAKE keeps that ended
token disarmed for bounded task-side retries, while completed replay
on another port can resume. Use at most three additional turns within
two seconds. A validated conflict rolls back an acquired first token
in the same turn. ABSENT or a conflicting owner keeps the affected
handle failed until close. SETQUE retires the old wake and pending
transmit notification, adopts valid new USER spans and preserves
independent event notifications. Close delegates the final ring boundaries to
release, retains an unanswered token for bounded cleanup, and drops
the USER pointers. WEP releases every remaining token and renews
a held token if its release is refused.
[S3e host readings and segment sizes](../testing/comm-windows-glue.md#s3e-ownership-and-queue-lifetime)
cover both call modes.

S2d gates every DOS release and ownership guest leg that carries
S2b. Read the SDA current PSP location supplied by INT 21h
AX=5D06h and qualified at offset 10h against AH=62h on supported
MS-DOS and FreeDOS guests. Capture the Windows root PSP at
initialization and the qualified current PSP and root MCB owner
across DOS handoff and exit. An unknown arena result cannot
establish death. Run the 14.9 full-screen hold/refusal, renewal,
broadcasts, WEP refusal and abandoned held/unheld 92-tick expiry
legs, with mixed ports and the unowned DOS path. Read the actual
Windows switch callers and return handling, including real mode.

For D34, read the maximum contiguous IF-clear interval in DOS
for the ring-only transfer and the guarded commit after completed,
maintenance-first and parked worker turns, with maximum admitted
movement and S2e attributed RX. Include the real mode switch and
image, the four-contest IRQ0 arena path and ring-only lease and
release. Use the calibrated counter and PIT legs and record the
masked intervals separately from total task latency. The S2e host
fixture reached 7,071 masked instructions in the ring-only path
and 6,564-6,566 in the guarded commits after a worker turn.
The four-contest S2d fixture reached 1,052. These readings give
instruction counts and ordering evidence.

Use the remaining 14.9 matrix for stop/restart and unplug, actual
DPMI reflection, stack, idle notification, printer call time and
Print Manager/redirection, and the idle USB byte-equality gate.
The timing probe's 636-637 bytes per direction per wake exceed
each ring's capacity. Measure worker progress, longest service
gap and total bytes for bounded turns and eligible reposts under
load, including simultaneous UART, USB and LPT use. Observe
idle traffic without application-driven service and keep the
115,200 8N1 gate in both directions.

S3d adds the task endpoint and asynchronous event and threshold
delivery in real and standard mode. A wake snapshots the runnable
ports under the service guard. Close and queue replacement remove
their bits from a pending wake. The SYSTEM entry keeps one current numbered
wake and retries failed notification delivery. Each task
message visits eligible USB ports once, starting at the next port
in the rotation. A cleanup-only port retries ring-only release.
Both builds produce the helper beside the driver. Guest staging
places both files in the same directory. See the
[COMM Windows glue readings](../testing/comm-windows-glue.md).

S3f connects the LPT callback to the same registration and wake.
USB retains its rotating start port. A wake serves each eligible USB
port once and runs a bounded batch on each selected printer port. A
ready printer with more data can cause a task-side wake without waiting
for SYSTEM. The helper yields after four messages. Before an LPT port
reserves the BIOS frame, it checks that its bit still belongs to the
wake. SETQUE or close can retire that bit while an earlier port runs.
The SYSTEM callback posts the wake and retries notification causes.
The posted task invokes INT 17h. The foreground and close paths retain
their admission rules. An LPT opener counts itself before claiming the
helper and reserves the BIOS frame only after the claim. Idle retirement
honours the opening count if the last USB port closes during the open.
Suspend in either mode retires the BIOS reservation under exclusion
before handing off UARTs or USB leases. The reservation stays pinned
until its owner returns. A ready poll cannot admit a write after
retirement, and an admitted write returning after retirement consumes
the ambiguous byte once, latches CE_PTO and makes close report the loss.

Each helper dispatch owns the instance handle it acquires and releases
that same handle when it returns. The driver refuses nested service
turns. A nested stale wake can take and release its own reference while
the outer INT 17h call retains its reference.

When the qualified helper endpoint is lost, each open printer latches
CE_MODE and refuses further output. Its queue stays attached for
status, flush, and close. Close reports a timeout if bytes remain or
an admitted write was ambiguous. A later claim can serve new opens,
with a new registration serial even when USER reuses the HWND. The
failed printer must be closed and reopened before it can print again.
Only live printer opens keep a later registration alive.

See the [printer host readings](../testing/comm-printer-ports.md#common-task-service-s3f).

Setup with /COMM copies RDCUCOMM.DRV and RDCUCSV.EXE into SYSTEM before
publishing SYSTEM.INI. One journal covers both binaries, the INI and
the kept SYSTEM.RDU when it is replaced. Setup first publishes a staging
note listing the expected size and CRC of every stage. Recovery after an
interruption removes verified and empty stages, moves a stage whose bytes
cannot be verified aside, and retains the note if cleanup must retry.
The [RdcUsbComm] record adds RdcUsbCommHelper=1 to distinguish an installed
helper from an unrelated file beside an older driver-only installation.
A missing source refuses /COMM before journal recovery or retirement of
a completed uninstall record. A failed copy leaves the installed pair
as found.
Repeat setup adds the helper to an older installation when its destination
is free. Uninstall retires the record once both owned files are absent. See the
[communications installer readings](../testing/comm-installer.md).

#### 14.14.5 Questions for the maintainers

- **1303. What is enabled if a Windows switch path cannot honor a
  refused USB hold?** (14.5, 14.9). The S3e Win16 ordinal 17
  wrapper returns the suspend result. Establish whether the stock caller
  can use a failure result and which real-mode notification reaches
  the driver. If a required path cannot prevent handoff, (a) withhold
  USB COMM in that mode pending a supported handoff path, or (b)
  change the handoff requirement for that mode. **Recommended (a)**
  if the guest establishes that handoff cannot be refused. A Windows
  3.0 real-mode emulator reading established that WINOLDAP calls the
  suspend and reactivate entries, the DOS box cannot send on the held
  port, and Windows can use the port again on return. Enable USB COMM
  in real mode. How the stock caller handles a refused hold still
  needs a reading.
- **1304. What changes if bounded task turns miss the idle stream
  gate?** (14.5, 14.9). After measuring eligible reposts and worker
  progress, (a) keep the gate open and design a measured remedy
  outside the shell, preserving the existing ring sizes and ABI
  until a new design is agreed, or (b) revisit the 115,200 idle
  requirement. **Recommended (a)** if the guest measurement falls
  short.

#### 14.14.6 Corrections after the first guest readings

- USER need not give LPT any queues. Each LPT port has a separate
  256-byte transmit ring in fixed DGROUP, attached at each open if
  no transmit queue has been set. SETQUE takes only a supplied
  transmit queue for LPT. A port with an empty SETQUE uses its
  resident ring. WriteComm queues the bytes and task-side service
  sends them through the existing INT 17h path.
- Do not check the USB receive watermarks against the capacity, as
  SetCom300 and SetCom400 do not (section 14.5). On a failed open,
  retry a busy ring-only RELEASE with interrupts
  enabled, reserving one BIOS tick for each retry within the existing
  two-second close bound. On a new open or SETQUE, resolve any earlier
  pending release within the same bound before using a new queue or
  taking the port again. An unanswered token stays in cleanup state
  with no USER pointers. Close on an open handle keeps its existing
  drain and release rules.
- The stacom RX pull is gated on !win31 and is active for USB in
  Windows 3.0 real mode. With a COMSTAT and receive room, stacom
  pulls RX by TRANSFER before returning the
  counts, so USER can see input before calling reccom. With no room it
  reads STATUS. The host model enables USB in Windows 3.0 real mode and
  checks receipt after close, STOP, a fresh helper claim and wake.
  The Windows 3.1 status path keeps its STATUS call.
- At LibMain, Windows 3.0 standard mode skips the USB PSP call and
  discovery after the first guest reading returned IE_HARDWARE on
  every USB COM open. This skips the USB transport's DPMI calls. The
  separate INT 17h path has its own [guest reading](../testing/comm-timing-probes.md).
  In Windows 3.0 standard mode a USB-only COM open answers IE_HARDWARE
  and the COM list offers the PC range. UART and LPT dispatch remain
  available. Windows 3.0 real mode enables discovery and the real-mode
  bridge with the existing suspend and reactivate lease transitions.
  The [guest reading](../testing/comm-windows-glue.md#windows-30-real-mode-dos-box-handoff)
  records a successful hold and renewal.
- An empty suspend and reactivate pair in Windows 3.1 standard mode
  was followed by an IE_HARDWARE open that the host model did not
  reproduce. USB open, INICOM and SETQUE report refusal stages on
  port 0E9h through the same bounded writer as the switch events.
  Fixed codes A through Z and a through z report the refresh outcome,
  stage mapping, frame reservation, helper claim and open result.
  The [testing record](../testing/comm-windows-glue.md#usb-com1-open-after-an-empty-switch)
  lists the codes.
- Suspend and reactivate report entry, outcome and rollback reason on
  port 0E9h in real and standard mode. Each ring-only HOLD or RENEW
  reserves the staging frame with interrupts off, enables interrupts
  for the exchange even on a CLI entry, and restores the caller's IF
  afterward. The switch uses the existing turn and time bounds, with
  service disarmed throughout. The rollback trace distinguishes a
  UART refusal (1), an unavailable USB reservation (2), a USB
  deadline (3), and a refused lease or cleanup (4). In the trace,
  S and R are entry with mode (0 real, 1 standard), s and r are
  result (0 refused, 1 accepted), and B and b give the suspend and
  reactivate rollback reasons. Test CLI entry, acknowledged holds,
  and rollback when the DOS shell refuses the hold. The DOS shell's
  held INT 14h answers remain the ownership boundary.

#### 14.14.7 Failed opens and task transitions

Keep the deadline on ring-only release after a failed USB open and
when settling a retired token before SETQUE or open. Make at most four
attempts even when the BIOS tick stops. A token still outstanding is
left for retired-token cleanup. A refusal before TAKE detaches the
failed open's USER queues without creating a token. If SETQUE replaced
the queues while helper startup yielded, refuse the old open and leave
the replacement available for the next attempt.

A shutdown query grants the vote and leaves the helper serving.
Only a true end-session or the last-task timer commits to shutdown.
If SetTimer fails, the helper keeps serving and relies on a true
WM_ENDSESSION for shutdown.
If CLAIM returned an endpoint and SERIAL fails, restart from broker
discovery under the existing time and yield bounds.

The suspend and reactivate entries claim a guard with interrupts off
before calling the host. The owner keeps it through each lease call
and any rollback. A nested entry refuses the transition and restores
its caller's interrupt state. The owner can run rollback under the
same guard.

An LPT open that fails detaches the queue supplied for that attempt
while preserving a live or replaced queue. A subsequent open without
SETQUE attaches the resident transmit ring. An explicit LPT transmit
queue must fit within its Win16 segment, including when the last byte
is at offset FFFFh.

Exercise both frozen-clock release paths, canceled shutdown and stale
claim endpoints, nested reactivation during HOLD, queue lifetime on
failed USB and LPT opens, and the LPT segment boundary in host models.
The keylog check pins the 0E9h trace sites and checks that an added
direct writer is reported.

#### 14.14.8 USB open settings refusal

An open with 16-byte USER queues reaches the settings exchange in
the recorded real- and standard-mode runs. The Windows 3.0 real-mode
run also reaches the same refusal stage with 256-byte queues. The
comparison probe sets its own DCB only after the target OpenComm.
The stock initial DCB captured on Windows 3.1 has 10-byte receive
watermarks. Both fit the 16-byte queue. The shell copies the USER RX
capacity and free space separately from the fixed resident rings.
The image bounds the effective receive thresholds to that capacity
and applies only rate and framing through the serial class DCB call.
The settings path gives no minimum USER queue size beyond existing
queue checks.

On initial open, retain the o N stage and follow it with one N event
carrying two fixed hexadecimal digits. 00 through 0E give the AX
status of a failed exchange, including 00 for a rejected reply with
successful AX. 0F means the interrupt failed or AX is outside the
interface status range. 10 means an accepted exchange did not match
the owner or movement contract. 20 means the matching reply reported
SETTINGS_FAILED on completion of this open's settings. Classify in that
order and emit the detail before RELEASE. After N 20, emit one D line
with the sent baud divided by 100 (up to five decimal digits), the data
bits, parity and stop code as
three adjacent digits, then the flow and modem flag bytes in hex.
Capture those fields before the exchange can overwrite its frame.
The DOS image logs the refused set-state, control, break or flow step,
its result, and the numeric settings snapshot. Emit at most one
refusal line per second across the image. A full control queue is
retried as before. Host models check the trace fields and the image
log limit. Preserve settings, queue sizes, and open and cleanup results.

Exercise a 16/16 open with the stock DCB in both host transport modes.
Exercise failed delivery, a short BADARG reply, a successful reply with
a wrong token, and a matching reply with SETTINGS_FAILED for the
applied publication. An altered copy that loses the reported status must
fail. The next guest reading can use the additional event to locate the
refusal.

## 15. 386 enhanced mode, the part in the enhanced mode driver (DRAFT)

Tasks 14.5, 14.9 and 14.10 in 386 enhanced mode, as the serial part of record 0010, section 23. The part is built (`src/vxd/rdcuvser.c`, `--part serial`); nothing of it is read in a guest.

**The way.** The DOS driver's resident serial code (`src/dos/rdcui14.inc`) touches only its own ring area in conventional memory, which every virtual machine sees; the USB side of it is the image's worker (`src/common/rdcusrg.c`). In enhanced mode that split is kept: the resident code goes on serving `INT 14h` and the interface's serial functions (`80h` to `83h`) in whichever machine calls, and the part runs `rdcusrg.c` in the VxD on the same ring area, at its linear address. No call is forwarded for serial, and `RDCUCOMM.DRV` needs no second protocol. The other way, serving `RDCU_FN_SER_XFER` in the VxD, would write the shell's ownership, lease and buffer rules a second time in C and is not taken.

**What changes in the resident part.** The offer gives the driver in Windows the serial area's offset in the resident segment (the block's formerly reserved word; 0 where DOS serves no serial port, under `/NOSER` or where the serial tail was let go). The driver says that it serves the ports by a bit of the area's flags byte, `SAF_WIN` (04h), which the resident part clears when an offer is published and at `1606h`, and the driver at its stop. While that bit is set and Windows has the controllers, the serial gate stays open, a wait is made without asking the image for a worker pass (interrupts open for a moment, so that the driver's worker runs, and the call not counted as inside the handler for that moment, so that a machine closed there leaves no count that would keep the others from waiting), and `RDCU_SERXFER` takes and tells presence as in DOS. Without the bit the answers are those of today.

**The two calls that are forwarded.** The list of ports (`80h`) and the rate (`81h`) are answered by the image in DOS, which is stopped here; they alone go to the part, under record 0010, section 23. The list gives each port's block at the segment programs see. A port's USB tree number is FFFFh. `83h` stays with the resident code.

**The hand-over and back.** At `1605h` the ports stop as before an APM suspend (section 13.9) and the worker's state is left behind; the part starts fresh and presents each device it binds under the number its place had, so a program sees the port gone and back, as after a suspend. The worker keeps, in the area, a 32-bit mark of the adapter each number is for (its maker, product, interface, and serial number or else its place), so that a worker that starts fresh, in Windows, gives each adapter its number again in whichever order it finds them, and makes an owner stopped at the hand-over ready again where its own adapter is back. At `Sys_VM_Terminate` the part drains and stops as section 13.9 has it, and the DOS driver starts its own again. At a fatal stop, where nothing is detached, the part tells every port gone. It takes the area only where the whole of it, and every ring it names, lies inside the resident part.

**Focus and ownership.** A port belongs to the machine that opened it, by the shell's owner tokens (section 14.5); Windows' own communications device is not involved in a USB port. A DOS box that calls `INT 14h` on a port a Windows program holds gets the refusal of section 14.8. A machine that ends releases its tokens by the existing lease: nothing new.

**Buffers and time.** The rings and the staging block are those DOS already reserved: no locked memory is added. The part's code is `rdcusrg.c`, the serial core and the chip modules; its size is to be measured before a limit is chosen. The bulk transfers run from the worker pass (about 10 ms), as in DOS from the timer; the 115,200 idle stream of task 14.9-R is read in enhanced mode too.

**Tests.** The host model of the worker (`tests/arith`, `sermodel.c`) run with the VxD's host services; a model of the gate bit (no bit: today's answers, byte for byte). Guest: QEMU `usb-serial` (FTDI), the COMM comparison program in enhanced mode and a DOS box.

**Open.** Whether the worker's assumptions about DOS's host (the pool, the timer's clock, `rdcu_ser_poll`) hold on the VxD host unchanged; the size on Windows 3.0; a byte that arrives during the hand-over is dropped.
