# 0004 - The controller's interrupt in DOS

**Status: Proposed, for the maintainers; its second form (section 12 says what changed from the first). Its stages 1 and 2 are built on its branch, and of stage 3 the part that the faster poll needs: the table of interrupt lines, logged only; a faster poll from the RTC behind a draft switch, off by default, the BIOS's INT 70h handler chained on every interrupt (the maintainers' answer to question 9); and the RTC put back as found at a restart and at Windows' start. Of stage 4 (section 14), fitted to rdc-usb-core's switch of its record 0052: the image's half, built and read on the build host's model and in QEMU through a test build; and the shell's half behind the draft switch `/IRQ` (section 14.9), the stubs kept resident only with it, built and checked on the build host and not read yet in a guest (section 14.11); without the switch the release image uses no controller's interrupt. Stage 6 (section 15), a line shared with a foreign PCI function behind `/IRQ`, built and checked on the build host's models, not read yet in a guest. Questions 9 to 13 are answered by the maintainers (section 11), and what a code review found in stage 3's part was fixed (section 13); questions 14 to 22 are decided under the maintainers' standing instruction (section 14). Its choices are marked "adopted for the work, open to the maintainers"; the work proceeds on them by the stages of section 9 and stops where a maintainer's answer changes one.**

## What this record is

Roadmap task 1.4: "the controller's interrupt where it can be used, polling from the timer otherwise and faster polling for a controller on a shared line, work done only when DOS can take it, a line that keeps firing dropped, and a switch for polling only". Without `/IRQ`, the DOS driver polls everything: no controller's line is hooked or unmasked and every core is started with interrupts off (record 0002, sections 4.3, 4.4 and 4.6), and before this record it polled a program's devices once a BIOS tick.

This record says what WINUSB 1.2 does with a controller's interrupt under DOS, what rdc-usb-core offers a host that wants one, what DOS and the PC put in the way, what the polled driver measures today (the baseline, `docs/testing/dos-host-irq-baseline.md`), and then the design: a faster poll first, since it reaches most of what there is to gain at far less risk; then which lines could be used for a controller's interrupt, the order in which a line is hooked and let go, what runs in the interrupt handler and what is left for a later call, when a line is given up for polling, the switches, how it is tested, and the stages. Built with it: the baseline's reading script and its guest programs, test code; stage 1, the table of lines with its model test; and stage 2, the faster poll, read in QEMU (`docs/testing/dos-host-faster-poll.md`).

It is not the hand-back to the BIOS at a restart (task 1.3; record 0002, section 7.3), a line shared with a foreign PCI function only as section 15 has it (question 1's option (b), taken up by roadmap question 392 (a)), not message-signalled interrupts (not used), and not the enhanced mode driver's interrupt (Phase 7), though section 6 says what this design leaves for them.

## What it rests on

- **Decisions of `docs/roadmap.md`:** D9 (a 386 with PCI; the time stamp counter only where present), D12 as amended (Setup refuses another known DOS USB driver), D28 (the controller logic is rdc-usb-core's), D30 (what only WINUSB has arrives with the parity phases), D34 ("Return and resume": one step a call, interrupts back on between calls), D36 (switches and INI files only), D43 (new assembly needs a design record: section 5.13 is that record). Question 20 (interrupt or polling and the fallback: shared decision machinery in the core, the DOS host keeping WINUSB's admission rules as host facts; hooking and acknowledging at the interrupt controller the host's alone) is adopted for the work there and followed here. Question 1 (the switches' names) is open, so every switch name here is a draft.
- **Record 0002 of this repository:** section 3 (how the driver is entered: the table of WINUSB's hooks, the four rates), section 4 and 4.2 (the switch to 32-bit code, the work stack), section 5 (admission: `dos_safe`, the private stacks, the context flags, the lock as nothing), section 7.3 (restart), section 8 (the row "Interrupt" and the switch `/POLL`), section 9 (interrupts off for each whole core call).
- **rdc-usb-core at `fdc97bdcba3fe4500d354361dd5d56aad4db9045`** (the commit `src/dos/core.commit` names): its design records 0006 (the host contract: "Interrupt", choices 10 and 14, the gap G5 `irq_sync`, the teardown order of choice 8), 0007 (the parked work stack and the time budget per call), 0012 (the interrupt each core claims, and a controller that reads all ones); `src/include/usbos.h` (the interim seam), `src/include/usbnt.h` (the controller operations), `src/common/usbdisc.c`, `src/common/usbxfer.c` and the four cores' `Start`, `Poll` and `Interrupt` functions.
- **WINUSB 1.2** at commit `931b07fed072d1234be0c9c70c0760d43a746722`, read in a clone at that commit: `src/dos/winstor.asm`, `src/dos/platdos.c`, `src/core/usb.c`, `src/core/pci.c`, `MANUAL.md`. Line numbers are WINUSB's at that commit, the same as `candidate/winusb`'s for the files that arrived.

### What was read, and what was not

Read: the files above, at the lines cited; this repository's `src/dos/rdcudos.asm`, `rdcures.inc`, `rdcuos.c`, `rdcuusb.c`; `scripts/arrival/dos-ranges.json` for what of WINUSB's interrupt path arrived; QEMU 11.1.0's monitor (`info pci`, `info pic`, `info irq`, and port writes to `CF8h` and `CFCh`) for the facts of section 3.5. Not read: SeaBIOS's source (what its handler on an unused hardware interrupt vector does is taken from no source here and is to be read in the guest, section 8); any real BIOS; the PCI Local Bus Specification (the two PCI 2.3 bits of section 3.3 are cited by their bit numbers as WINUSB and QEMU use them; the section numbers are to be taken from the specification when it is held, and its fetch record written in `docs/references/README.md`); the 8259A data sheet (the same); Windows 3.x's DOSX and its virtual PIC device; any machine. WINUSB under Windows was not read for this record.

## 1. What WINUSB 1.2 does with a controller's interrupt under DOS

**It hooks the line, for some controllers.** The decision is made in the core, per controller, at its start (`usb_irq_setup`, `usb.c` 202-225). A controller is **polled**, with its INTx turned off in its PCI command register (`pci_intx`, `pci.c` 792-797: bit 10), when any of these holds, and the log says which:

| Test | Where | Log |
|---|---|---|
| The switch `/POLL` | `OPT_POLL`, `usb.c` 205; `MANUAL.md` 473: "no controller interrupts, polling only (for IRQ problems)" | "/POLL" |
| The interrupt line register (configuration space `3Ch`, read in `pci.c` 82 and 119) is 0, above 15, or 2 | `usb.c` 206 | "no IRQ assigned" |
| The line is edge triggered by the edge/level control registers (ports `4D0h` and `4D1h`) | `irq_level`, `usb.c` 179-182; 207 | "ISA (edge triggered) IRQ" |
| Another PCI function that has an interrupt pin (`3Dh` not 0) and is not one of WINUSB's own USB controllers holds the same line | `irq_shared`, `usb.c` 185-196; 208 | "IRQ shared with other devices" |
| The platform refuses the line | `plat_irq_attach`, `platdos.c` 629-634: 0, 2 and above 15 refused | "IRQ not available" |

Its comment gives the reason for the fourth (`usb.c` 198-201): "An IRQ is used only when it is a PCI line that no other device uses: on a shared line a device nobody serves (or the BIOS handler of another one) can keep it asserted. Polled controllers do not assert INTx at all." So **under DOS WINUSB never takes a line that another PCI function shares.** Several of its own controllers may share one.

**How it hooks.** The core's `plat_irq_attach` only sets a bit in the control block (`cb->irqmask`). After the core returns from INIT, `hook_irqs` (`winstor.asm` 4564-4607) installs for each bit one of sixteen stubs (`irqs0` to `irqs15`, 2253-2262) on vector `08h`+n or `70h`+(n-8), keeps the old vector (`oldirq`), and unmasks the line in the PIC, with the cascade (IRQ 2) for a line of the second PIC. Because the handler is installed after the core's start, the core starts with INTx off and turns it on at the first poll (`hc->intx_later`, `usb.c` 217-222; `intx_on_now`, 227-236; `usb_poll`, 874).

**What the handler does** (`irq_common`, 2264-2361):

- It chains to the old vector at once when Windows has taken the hardware (`handover`), when a core call is in progress (`busy`) or when the IRQ stack is in use (`irq_onstk`).
- When DOS is safe (`dos_safe`: no BIOS disk call in progress, the InDOS and critical error flags zero), it switches to the IRQ stack and calls the core (`FN_IRQ`, `ent_irq`, `platdos.c` 892-901), which asks every controller on that line (`usb_irq`, `usb.c` 355-372) and, when one claimed, runs a whole poll (`core_poll`) in the same call. Then the 8042 queue is drained. **When a controller claimed, the handler sends the end of interrupt itself** (to the second PIC first for lines 8 to 15) and returns; **when none did, it chains** to the old vector and sends none.
- When DOS is not safe, it does not enter the core. On a line in its shared set (`cb->shirq`, below) it leaves the line unmasked, sets INTx disable in the PCI command register of each of its controllers on that line from real mode (`intx_off`, 2364-2399, which saves and restores the configuration address register, since "the interrupted code may be between CF8h and CFCh"), and chains. On any other line it masks the line in the PIC, sends the end of interrupt and returns. Either way the line's bit is kept in `irq_deferred`, and the next safe poll calls `FN_IRQ` for it and unmasks the line (`do_poll`, 2067-2084; `irq_unmask`, 2101-2123); the core turns INTx back on when it finds it off (`usb.c` 363).
- The shared set (`find_shared_irqs`, `usb.c` 254-279) is lines 14 and 15 always (the IDE lines), and any line on which another PCI function, with or without a pin, has the same value in `3Ch`. Since a line shared with a function that has a pin is not hooked at all, the set matters for lines 14 and 15 and for functions without a pin.

**A line that keeps firing** (`usb.c` 355-372, 239-251): each `FN_IRQ` that no controller claims adds to a count for the line, and a claimed one clears it; at more than 2,000 in a row the line is given up: "IRQ %d keeps firing for another device, controllers switched to polling", the controllers' INTx is turned off, they are marked polled, and the line is masked in the PIC (`plat_irq_detach`, `platdos.c` 636-642). The vector stays hooked. Nothing returns a line to interrupts.

**A polled controller** gets the RTC's periodic interrupt as a faster chance to poll (`int70u`, `usb_rtc_on`, `usb_rtc_off`, `winstor.asm` 1114-1204; record 0002, section 3), and every poll is held to one in 40 ms unless the core asked for one sooner (`ent_poll`, `platdos.c` 876-890).

**Message-signalled interrupts** are turned off for every function it takes (`pci_wake`, `pci.c` 813-840: "MSI and MSI-X off (the drivers use INTx or polling)").

**Not found in WINUSB:** anything that restores a vector, the PIC's mask or the INTx bit when the driver stops or the machine restarts (record 0002, section 7.3: no hook of its DOS driver sees a restart); a check that the line named in `3Ch` is the line the function's pin reaches; a limit on how often the handler may enter the core.

**What of this arrived in `src/dos`, by the range map** (`scripts/arrival/dos-ranges.json`):

| WINUSB's lines | What | In the map |
|---|---|---|
| `winstor.asm` 2016-2047, 2052-2053, 2056-2066, 2085-2094, 2098-2099 | `int13`, `dos_safe`, `do_poll` without its deferred interrupts | Arrived, class A, in `rdcudos.asm` |
| `winstor.asm` 2067-2084 | `do_poll`: the interrupts met at unsafe moments, served first | Left out, class "later" (record 0002, section 14, step 4) |
| `winstor.asm` 2100-2124 | `irq_unmask` | Left out, "later", the same place |
| `winstor.asm` 2263-2399 | The sixteen stubs, `irq_common`, `intx_off` | Left out, "later", the same place |
| `winstor.asm` 4564-4608 | `hook_irqs` | Left out, "later", the same place |
| `winstor.asm` 1102-1205 | The RTC path | Left out, "later", the same place |
| `platdos.c` 629-643 | `plat_irq_attach`, `plat_irq_detach` | Left out, "later", the same place |
| `platdos.c` 699-933 | `ent_poll`, `ent_irq` and the other entries | Left out, class "seam": WINUSB's dispatch is not carried (D28) |
| `usb.c` | The decision, the shared set, the count of misses | Not in this repository: the core's files went to rdc-usb-core's comparison (record 0001) |

So the shell holds `irq_stack`, `irq_onstk` and `do_poll` as WINUSB has them, and nothing of the interrupt path itself.

## 2. What rdc-usb-core offers

**The entry.** Each core has an `Interrupt` operation (`USB_HC_OPS.Interrupt`, `src/include/usbnt.h` 275): it answers whether the controller raised the interrupt and acknowledges exactly what it claims. `UsbInterruptAll` (`src/common/usbxfer.c` 173-185) asks every running controller, for a host with one handler for all. The four, as record 0012 changed them and as they stand at the commit:

| Core | Function | Claims when | Acknowledges | With interrupts off |
|---|---|---|---|---|
| EHCI | `EhciInterrupt`, `hcehci.c` 1206-1232 | A cause enabled in `USBINTR` is set (`STS_INTR`: transfer, error, host system error) | Exactly those, in one write; never Interrupt on Async Advance, which the unlink wait owns | Reads nothing, "not ours" |
| UHCI | `UhciInterrupt`, `hcuhci.c` 850 on | `USBSTS` 4:0 | Exactly those | Reads `USBSTS`, claims the two fatal errors only |
| OHCI | `OhciInterrupt`, `hcohci.c` 1054-1078 | `HcInterruptStatus` masked by `HcInterruptEnable`, bits 6:0 | Exactly those; writes the HCCA's done head 0 on `WritebackDoneHead` | Reads both registers, never claims |
| Interim xHCI | `XhciInterrupt`, `hcxhci.c` 1688-1719 | Interrupter 0's Interrupt Pending with its Interrupt Enable | `EINT`, then `IP`, `IMAN` read back | Reads nothing, "not ours" |

Each answers "not ours" for a controller that is not running, is marked removed, or reads all ones. A fatal error a handler acknowledges is kept for the poll to log. The handlers take no lock and call no service of the host; record 0012 states the two inherited windows in which a UHCI or OHCI handler can claim, and acknowledge, one cause that no longer raises the line.

**The xHCI entry is for a pin interrupt only** (record 0012, A.5): with MSI or MSI-X the controller clears Interrupt Pending itself and the handler would answer "not ours" to every message, so a host that builds the interim core must leave MSI and MSI-X disabled in the function's capabilities.

**The mode is set at each controller's start, by one setting for all.** Each core's `Start` reads `OsGetConfig("RdcUsbUseInterrupts", 0)` (`hcehci.c` 393, `hcuhci.c` 181, `hcohci.c` 249, `hcxhci.c` 647) and sets the controller's own enables from it: EHCI `USBINTR`, UHCI `USBINTR` and the legacy support register's PIRQ enable (`2000h` to configuration space `C0h`, `hcuhci.c` 232; `8F00h`, PIRQ off, before), OHCI `HcInterruptEnable`, xHCI `IMAN` and `USBCMD.INTE`. `OsGetConfig` takes a name and no controller, so on the interim seam the host cannot give one controller interrupts and another not; and no operation moves a started controller from one mode to the other. Discovery clears INTx disable in every controller's PCI command register before its start (`usbdisc.c` 82-85) and reads `3Ch` into `IrqLine` (41), which it logs and nothing else uses.

**The poll does the work in both modes.** Each core's `Poll` walks its schedule or its event ring whatever the mode (`EhciPoll`, `UhciPoll`, `OhciPoll`, `XhciPoll`); with interrupts on it leaves the acknowledgement of the causes to the handler. So an interrupt is a reason to poll now, and nothing is completed by the handler itself. The NT host does it so: its handler calls the controller's `Interrupt` and queues the deferred call to `UsbPollAll` when the answer is "ours" (record 0012, A.1).

**The seam services an interrupt needs: none new.** The interim seam (`usbos.h`) declares no interrupt service: connecting the line is the host's alone ("The host connects the interrupt and calls the core's interrupt entry; the core asks nothing to connect it", record 0006, "Interrupt"). What the host must hold to is the context: the handler may run while the lock is held on a host where the lock does not exclude it (NT's, record 0012, A.1); on this host every core call runs with interrupts off from entry to return (record 0002, section 9), so a handler never runs inside another entry and the lock stays the depth count of record 0002, section 4.3. Under the contract of record 0006 the same holds: `ctl_interrupt` in interrupt context, what it may touch as choice 10 (a) lists, the gap G5's `irq_sync` reduced on this host to a direct call, and the teardown's step 4 (the interrupt disconnected and drained before `ctl_close`) is the order of section 5.10.

**The move to polling at run time** is choice 14 of record 0006: adopted for the work there, the core may move a controller to polled delivery and tell the host (`RdcuSvcDeliveryPolled`); the interim seam and the four cores at the commit have no such move.

**The time budget** (record 0007; maintainers: "A stated time budget"): every call into the image has a budget, 2 ms as this host's test figure (`WORK_BUDGET_MS`, `rdcuusb.c`), after which the worker parks at its next wait. What this host has measured against it, under QEMU's TCG: the worker's longest stretch 4.2 to 11.8 ms and the longest deferred run up to 20 ms in the fourth milestone's runs (`docs/testing/dos-host-fourth-milestone.md`, "The figures"), and in the baseline of this record the longest timer call of a run 3.9 to 20.9 ms by the shell's counter, the worker's longest stretch 3.3 to 7.8 ms and the longest deferred run 0.8 to 6.2 ms (`docs/testing/dos-host-irq-baseline.md`). An interrupt adds calls; section 5.8 says which part of a call an interrupt may run, and 5.2 and 5.9 how their time is bounded.

**No test of the interrupt path on a running controller exists in rdc-usb-core:** its harness polls (record 0012, C), and the handlers rest on the four register-model host tests. This host would be the first to run them on an emulated controller.

## 3. What DOS and the PC put in the way

### 3.1 How the driver is entered today, and on what stack

- **Three stacks.** A background entry (INT 08h, INT 28h, INT 16h) switches to the shell's `irq_stack` (1,024 bytes in the resident part, `rdcudos.asm` 987, guarded by `irq_onstk`) in `do_poll` (938-964), and calls the image through `callcore` (221-314). `callcore` turns interrupts off, sets `busy`, and switches mode: in real mode a raw switch with the driver's own GDT, IDT and page directory, A20 by port `92h` (the XMS local enable is refused while `irq_onstk` is set, 363-364); in V86 mode a VCPI switch, INT 67h `DE0Ch`. In 32-bit code `pm32` (392-412) loads the image's stack (24,576 bytes in the XMS block) and calls the entry. The timer entry there runs the deferred run and resumes or starts the worker on the work stack (16,384 bytes, record 0002, section 4.2), which parks back.
- **Interrupts are off from `callcore`'s entry to its return.** Nothing of the image runs with interrupts on. A hardware interrupt that becomes pending meanwhile is taken after the return, in real or V86 mode.
- **A device request or an owned INT 13h call** runs the timer entry back to back on `rq_stack`, with interrupts on between the calls (`rdcu_req_run`, `rdcures.inc` 280-299), until the worker has served it. DOS is inside its own function then: InDOS is set.
- **The poll period.** INT 08h polls when `dos_safe` allows, 18.2 times a second. INT 28h polls on every idle call DOS makes, with no rate limit. INT 16h polls at most once a tick while a program waits for a key or asks for one. No RTC interrupt was used before this record's stage 2 (5.2). The baseline (section 4) reads all three.

### 3.2 Real mode and V86 mode

- **Real mode** (an XMS driver alone): the PIC's vectors are the BIOS's, `08h` to `0Fh` and `70h` to `77h`, and a hooked vector is entered directly.
- **V86 mode under EMM386 or JEMM386:** a hardware interrupt arrives at the memory manager's protected-mode handler, which reflects it to the V86 task's vector. The driver's stub then runs in V86 mode and enters the image by the VCPI switch, from inside a reflected interrupt. That is what INT 08h does today on every tick, so the path is not new in kind; what is new is that the PIC's in-service bit of the controller's line is set meanwhile, and that the line is level triggered (3.3).
- **A VCPI client or DPMI host above** (a DOS extender, Windows 3.x standard mode's DOSX): hardware interrupts are reflected to the real-mode or V86 vectors by the extender when no protected-mode handler takes them; a client that moved the PICs' vector bases for its own protected mode still reflects to `08h` and `70h` on. An interrupt a host keeps in protected mode never reaches the driver (record 0002, section 6), which is one more reason the timer poll stays (5.3).
- **A20.** In real mode a background entry can enable A20 by port `92h` only; where that fails, the entry is not made (record 0002, section 6, the A20 row). An interrupt that cannot be served for that reason is handled as one met at an unsafe moment (5.7).

### 3.3 The PIC, the line, and level triggering

- **Two 8259s:** lines 0 to 7 on vectors `08h` to `0Fh`, lines 8 to 15 on `70h` to `77h` through the cascade on line 2. An end of interrupt for a line of the second PIC goes to both. The BIOS's handler of INT 71h (line 9) sends the end of interrupt and calls INT 0Ah, for programs written for line 2 on the PC; a hook on INT 71h runs before that.
- **A PCI interrupt is level triggered and active low,** routed by the chipset to one of the PIC's lines, which the BIOS sets to level in the edge/level control registers (`4D0h`, `4D1h`). A level line stays asserted until every device asserting it has been made to stop: a handler that returns without quieting its device is entered again at once after the end of interrupt, and a line nobody quiets stops everything of lower priority. This is the "storm" of rdc-usb-core record 0012, A.1.
- **The line a function uses is what the BIOS wrote into `3Ch`.** It may have written 0 or `FFh` (no line: an xHCI on a machine whose firmware routes it to the I/O APIC or to messages only, a controller the BIOS gave no line because none was left), or a value that is not the line the pin reaches (a stale or wrong value). `3Dh` says whether the function has a pin at all.
- **Two bits of PCI 2.3** let a host quiet and question a function without knowing its registers: command register bit 10, INTx disable (WINUSB's `pci_intx` and `intx_off`; rdc-usb-core's discovery clears it), and status register bit 3, interrupt status, which reads whether the function has an interrupt pending whatever bit 10 says: it stays set while bit 10 keeps the pin quiet, so only the two together say that the pin is asserted (5.6). A function older than PCI 2.3 has neither: the bit reads back 0 after 1 is written. Read on QEMU 11.1.0 by writes through the monitor (section 3.5): each of its USB controller models read keeps bit 10, and a device made to assert its line shows bit 3 with bit 10 set and clear. That a function keeps bit 10 is not evidence that the bit quiets its pin; for the USB controller models that is not read yet (5.7).
- **Which lines may be shared with what.** Another PCI function on the same chipset input (a disk controller, a network card, the graphics adapter); on lines 14 and 15 the IDE channels in compatibility mode; an ISA device where the BIOS routed a PCI input to a line an ISA card also uses (a misconfiguration, and edge against level). A sharer's handler may be a DOS driver loaded before or after this one (a packet driver, a SCSI driver), the BIOS's (its disk code waiting inside INT 13h for its own interrupt, which is why `in13` exists), or nobody's.

### 3.4 DOS

- **DOS cannot be entered at any moment,** and the image cannot be entered while DOS is inside its own functions: `dos_safe` (`rdcudos.asm` 922-935; record 0002, section 5) refuses while InDOS or the critical error flag is set or a BIOS disk call is in progress, because DOS calls the XMS driver and the BIOS from inside its functions and a mode switch in the middle of those is not safe. A controller's interrupt can arrive at exactly such a moment, and on a level line it cannot simply be left for later: it must be quieted first.
- **The hooks already there:** INT 08h (which counts IRQ0s first, the PIT clock's count, record 0002, section 4.4), INT 28h, INT 16h, INT 13h, INT 09h, INT 74h, INT 15h, INT 33h. The INT 08h hook chains first and then polls, so the BIOS's own tick handler has sent its end of interrupt before the image is entered.
- **The log** is a ring in the image, drained to port `E9h` at the end of each timer call (record 0002, section 4.6); an interrupt's lines go into it like any other.
- **A handler already on the vector.** On a line nobody uses, the vector as found is the BIOS's handler for an unexpected interrupt; what it does (an end of interrupt only, or the line masked as well, or nothing) differs between BIOSes and was read in none here. On QEMU with SeaBIOS the lines of its PCI inputs are masked as found (3.5).

### 3.5 Read on QEMU 11.1.0 for this record

Emulator readings, each once, with the monitor; `-machine pc` (i440FX and PIIX3), SeaBIOS as QEMU ships it.

- `usb-ehci` at device 3: `IRQ 10, pin D`; the driver's log: "found EHCI at 00:03.0 (8086:24cd) irq 10". `info pic` at the DOS prompt, driver loaded and polling: the second PIC's mask `8Eh` and its edge/level register `0Ch`: lines 10 and 11 level, and lines 9, 10, 11 and 15 masked. `info irq` after a whole baseline run counts interrupts on lines 0 and 1 only: polled, the controller raised none.
- `qemu-xhci` at device 3: `IRQ 11, pin A`. SeaBIOS routes every PCI input to line 10 or 11, so any two devices with a pin share one of two lines, by their device numbers.
- INTx disable is kept by `usb-ehci`, `qemu-xhci`, `nec-usb-xhci`, `piix3-usb-uhci` and `pci-ohci` (the command register read `0107h`, `0507h` after the write, `0107h` after it was written back).
- QEMU's `pci-serial`, made to assert its line from the monitor alone: interrupt status (status register bit 3) set and the PIC's request bit for line 11 set; with INTx disable written, interrupt status still set and the request bit clear; cleared again, the request bit set again. The readings are in the baseline's record, "The line and the PCI bits".

### 3.6 Windows 3.x above the DOS driver, later

- **Phase 6, real and standard mode** (task 6.1: "the events of task 1.4 while Windows runs"): the DOS driver keeps the hardware (record 0002, section 6). Its interrupt hook stays on the real-mode vector; in standard mode DOSX must reflect the line to it, from protected mode included. That reflection is not read. If it does not happen for a line, the non-delivery rule of 5.9 gives the line up and the timer poll serves, as today.
- **Phase 7, 386 enhanced mode:** at INT 2Fh `1605h` the DOS driver lets the hardware go and the enhanced mode driver takes it; the virtual PIC device treats a line that is unmasked when Windows starts as belonging to every virtual machine. So the DOS driver must leave each line as it found it before Windows starts: the order of 5.10, run at `1605h`, and its taking again at `1606h`. What the enhanced mode driver does with the line is task 7.1's record.

## 4. What is gained: the baseline

`docs/testing/dos-host-irq-baseline.md` has the readings, the script and the method. In short, on QEMU 11.1.0 (TCG; emulator readings, not a machine's), the driver of `dev` at `003d405`, a `usb-kbd` and a high-speed `usb-storage` stick on `usb-ehci` and on `qemu-xhci`, MS-DOS 6.22 and FreeDOS 1.4, real mode and V86 mode:

| What | Read |
|---|---|
| A key's latency at DOS's prompt (the driver polled from INT 28h), from the press to the make code's write to the keyboard controller | Median 1.0 ms, at most 4.0 ms (635 presses) |
| The same in a program inside INT 16h function 00h | Median 28.6 ms, mean 28.5, 90th percentile 49.9, at most 56.1 (639 presses) |
| The same in a program that calls neither DOS nor the BIOS | Median 29.4 ms, mean 28.9, 90th percentile 50.1, at most 56.2 (640 presses) |
| The driver's timer calls in such a program | 18.19 to 18.23 a second: one a BIOS tick, 54.9 to 55.0 ms |
| 16 MB from the stick to NUL, to `C:`, and from `C:` to the stick, `usb-ehci`, MS-DOS 6.22 (4 runs) | 1.7 to 2.1 s, 4.2 to 5.2 s, 4.8 to 5.3 s |
| The same, `usb-ehci`, FreeDOS 1.4 (3 runs) | 2.8 s, 6.3 to 6.8 s, 8.2 to 9.1 s |
| The same, `qemu-xhci`, MS-DOS 6.22 (4 runs) | 0.26 s (close to what the reading resolves), 2.0 to 3.1 s, 2.2 to 3.0 s |
| The same, `qemu-xhci`, FreeDOS 1.4 (3 runs) | 0.8 to 0.9 s, 4.2 to 4.9 s, 5.3 to 6.2 s |
| The longest timer call of a run, by the shell's counter | 3.9 to 20.9 ms; the worker's longest stretch 3.3 to 7.8 ms; the longest deferred run 0.8 to 6.2 ms |

The latencies are over all 16 runs (the 14 above, and one each on `piix3-usb-uhci` and `pci-ohci`, which read the same); the figures were the same in real mode and in V86 mode. The copies are QEMU's figures, not a stick's.

**What follows from it.**

- **The gain is in input latency, in programs that do not sit at DOS's prompt.** A key waits for the next tick: up to 55 ms, about 30 ms on average, in a program inside INT 16h and in a program that calls neither DOS nor the BIOS. A mouse's motion waits the same way. An interrupt would bring that to the time of one call into the image.
- **At the prompt there is nothing to gain:** DOS's idle calls poll the driver back to back and a key arrives within the reading's resolution.
- **In storage there is nothing to gain and something to lose.** A request polls back to back until it is done, with interrupts on between the calls; an interrupt there would only add a mode switch to a call that was coming anyway. The design must keep the copies' times (5.7: the line is held while a request runs; the faster poll is not made then either).
- **The poll period is the BIOS tick,** 54.9 ms as read, in a program that runs its own code.

So the design is judged by: the key latency in the two program states brought well under a tick; the prompt's and the copies' figures not worse than the baseline's ranges; the longest call not longer; and no new way for DOS, the BIOS or another driver to stop working.

## 5. The design

Every point of this section is proposed. Where a point is this record's own choice among options, it says "adopted for the work, open to the maintainers" and section 11 lists it as a question. The record was read again against the code after its first form, and this section is its second form: what the first form had wrong is named where it was changed, and listed in section 12.

### 5.1 The order of the gains: a faster poll first, the controller's interrupt after

The baseline (section 4) says what there is to gain: one tick of input latency in programs, nothing at the prompt, nothing in storage. A poll every 4 to 8 ms reaches most of that gain without touching a PCI line, a PIC mask or a controller's mode, and it fails safe: when it does not come, the tick's poll serves, as today. A controller's interrupt reaches the rest (a millisecond or two) at the cost of everything section 3 lists. So the work is ordered by risk (adopted for the work, open to the maintainers, question 3):

1. the table of lines, logged only (stage 1, built);
2. **the faster poll from the RTC's periodic interrupt,** the controllers still polled (5.2; stage 2, built behind a draft switch and read: `docs/testing/dos-host-faster-poll.md`);
3. the lifecycle: what the driver puts back at a restart and at Windows' start, and takes again at Windows' exit (5.10; stage 3);
4. only then a controller's interrupt, on a line no foreign function shares, behind `/IRQ` (5.3 to 5.9; stage 4);
5. a line shared with a foreign function: not designed here; a later record of its own (question 1).

### 5.2 The faster poll

**WINUSB** (section 1): for a polled controller it hooks INT 70h, turns the RTC's periodic interrupt on (the rate as found, or 1,024 Hz where none is set), chains the BIOS's handler first on every interrupt, turns the periodic interrupt on again when the BIOS has turned it off at the end of its own wait, and on every fourth interrupt polls when DOS is safe (`int70u`, `usb_rtc_on`, `usb_rtc_off`, `winstor.asm` 1104-1203; the hook at INIT, 4306-4322). Its core then holds polls 40 ms apart unless one was asked for sooner (`ent_poll`), so its polled key waits up to 40 ms.

**Built** (stage 2; adopted for the work, open to the maintainers, question 3 (c)):

- **WINUSB's lines arrive** in `rdcudos.asm`: 1104-1203 and 4316-4322, by the range map, with three edits. The BIOS's handler is chained first, so it reads the RTC's status register C, serves its own wait and alarm, and sends the end of interrupt to both PICs; the driver's code never touches the PICs for this interrupt.
- **The poll is the ordinary one:** the same `do_poll`, the same timer entry of the image, on the IRQ stack, under the same admission (`dos_safe`, `busy`, `irq_onstk`), with interrupts off for the whole call. Nothing new can be entered from it, and what it finds refused it leaves to the tick. INT 08h's, INT 28h's and INT 16h's polls and the request loop stay exactly as they were.
- **No 40 ms spacing.** WINUSB's reason for it (a long poll makes a virtual machine replay ticks) is met by the allowance instead.
- **The allowance bounds time, not calls** (`rdcu_fp_poll`, `rdcures.inc`): the shell times every call into the image with the time stamp counter; once the faster polls of the current BIOS tick have taken 14 ms together (a quarter of a tick; a draft figure), no more are made until the tick count at `40:6Ch` has moved. On a processor without a counter the shell cannot time a call, and the allowance is four faster polls a tick. A deferred run was read at up to 6.2 ms in the baseline, so a count alone would not bound anything.
- **The switch `/RTC`** (a draft name) turns it on; without it the RTC is not touched and the vector not hooked. Off by default until its readings are accepted (question 2).
- **Counted** in the shell's statistics and the image's figure lines: faster polls made, held by the allowance, the time in all calls into the image and in faster polls.

**What it reads** (`docs/testing/dos-host-faster-poll.md`; QEMU, emulator readings): section 5.2.1 below.

**Who owns the RTC.** Built with stage 3's part for the faster poll (5.10), and read (5.2.2):

- **The BIOS's handler is chained on every interrupt** with `/RTC`, as WINUSB chains it (question 9, the maintainers' answer: "Pass every one on"). `/RTC:A`, the name this way had while (b) was the default, is accepted as the same, so that no command line breaks. **`/RTC:C`** (a draft name; a draft name is accepted as it comes unless the maintainers object) keeps the other way, for a BIOS shown not to bear the first: the handler chained only while it may have work (`rdcu_rtc_own`, `rdcures.inc`): while the BIOS's wait is in progress (`40:A0h` bit 0, set by INT 15h functions 83h and 86h), while an alarm or update interrupt is enabled in register B (INT 1Ah function 06h), or where the periodic interrupt was enabled as the driver last found it, at INIT or at Windows' end (somebody's before this driver). Otherwise the shell answers the interrupt itself: register C read, the end of interrupt to the second PIC and then the first. Until the code review that test asked register B as found at INIT only (section 13, finding 2).
- **The BIOS's wait services** still turn the periodic interrupt off when their count ends; `int70u` turns it on again, as WINUSB's does.
- **The RTC's rate** is left as found when one is set; where none is, `usb_rtc_on` sets 1,024 Hz and the lifecycle puts the register back.
- **The CMOS index port** (`70h`) cannot be read back on a PC (QEMU 11.1.0's reads `FFh` whatever index was written), so what it held before an access here cannot be saved and put back, and neither can its bit 7, the NMI mask. What is done instead: every access of the driver's is made with interrupts off; the index is written with bit 7 clear (NMI not masked); and when the driver is done with the RTC the index is left at `0Dh` on every path: the interrupt handler, the putting back, the taking again at Windows' end and, since the code review (section 13), at INIT too, where `usb_rtc_on` had left `0Ch` (WINUSB leaves `0Bh` in its handler). What a BIOS's own handler writes there was not read here. What remains is written as a limit (question 12, the maintainers' answer: accepted). A program that writes `70h` and then reads or writes `71h` with interrupts on can have the driver's interrupt come between the two: it then reads register D, or its write goes to register D, which ignores it, instead of the register it chose; that is so during any BIOS wait without this driver, and with `/RTC` it is so all the time. A program that masked the NMI through `70h` bit 7 has it unmasked by the driver's next access, and an NMI already pending is then taken. An NMI handler that writes `70h` between the driver's index write and its data access is not excluded: the driver would then read, or write its byte into, the register that handler chose. Interrupts off do not hold an NMI back, and masking it through bit 7 for the access would still leave it unmasked afterwards, since the bit as found cannot be read.
- **A program that takes the RTC** (hooks INT 70h, sets its own rate, turns the periodic interrupt off when it ends): while it has the vector and does not chain, the faster poll is not made and the tick's poll serves; after it has turned the periodic interrupt off, the faster poll stays off until something turns it on again, which the BIOS's next wait does (`int70u` then finds it off at the wait's end and turns it on, as after any wait). The driver does not take it back by itself (question 10 (a), the maintainers' answer: as built). Read (5.2.2).
- **At a restart the driver sees, and at Windows' start in 386 enhanced mode,** the RTC is put back as found: 5.10. While a BIOS wait runs then, only the faster poll stops (5.10).
- **Without a time stamp counter** the allowance's four polls a tick are spaced over the tick: one for every sixteenth interrupt (15.6 ms apart at 1,024 Hz), where stage 2 made them at the tick's start (question 13, the maintainers' answer: accepted as a stated limit).

#### 5.2.1 Read with it off and on

QEMU 11.1.0 under TCG, emulator readings on a host running other guests; MS-DOS 6.22 and FreeDOS 1.4, real mode and V86 mode, `usb-ehci`, `qemu-xhci` and `piix3-usb-uhci`, each of the twelve configurations once with the switch and once without, from one build (`docs/testing/dos-host-faster-poll.md` has every row and the method):

| What | Without `/RTC` (12 runs) | With `/RTC` (12 runs) |
|---|---|---|
| A key in a program inside INT 16h function 00h, press to keyboard controller | Median 27.3 ms, mean 27.7, 90th percentile 50.6, at most 56.1 (480 presses) | Median 3.1 ms, mean 3.3, 90th percentile 6.0, at most 8.0 (480 presses) |
| A key in a program that calls neither DOS nor the BIOS | Median 28.5 ms, mean 28.1, 90th percentile 50.1, at most 55.9 | Median 3.5 ms, mean 3.6, 90th percentile 6.5, at most 8.2 |
| A key at the prompt | Median 1.0 ms, at most 5.5 | Median 1.0 ms, at most 4.5 |
| Calls into the image a second, in such a program | 18.2 | 196 to 212, of them 178 to 193 faster polls; none held by the allowance |
| Time in the image a second, in such a program, by the shell's counter | 2.3 to 4.0 ms | 11.6 to 21.0 ms (1.2 to 2.1 per cent), of it 10.5 to 19.1 ms in faster polls |
| 16 MB, stick to NUL / to `C:` / from `C:`, each configuration against itself | The reference | 97 to 118 per cent of the time without, over the 36 copies; the median 102; no copy more than 0.25 s longer |
| The BIOS's 2 s wait (INT 15h function 86h), BIOS ticks | 46 to 51 | 45 to 51 |
| The BIOS's 1 s event wait (INT 15h function 8300h), BIOS ticks | 24 to 26 | 25 to 26 |
| The clock by INT 1Ah, DOS's `TIME` and `DATE` against the host's | Right in every run (`TIME` within 1 s) | Right in every run (`TIME` within 1 s) |

So with the faster poll a key in a program reaches the keyboard controller in about 3 ms instead of about 28, never later than 8.2 ms in 960 presses; nothing else that was read moved. The BIOS's own waits run long in this emulator with the switch and without it alike (2 s takes 2.5 to 2.8 s: QEMU's RTC gives fewer than 1,024 interrupts a second under TCG on this host; the driver read 178 to 193 polls a second from every fourth, about 740 interrupts a second), so they say that the faster poll does not disturb the BIOS's count, and nothing about a machine.

Also read with the switch on: every key of a run typed on the PS/2 keyboard with the USB keyboard beside it, on two configurations (all checks); a restart by Ctrl+Alt+Del and a line typed after it, in 14 of 15 runs. On `-cpu 486`, where the shell has no counter and the allowance is four polls a tick: 72.8 faster polls a second made and 114.3 held, a key in a program at a median of 12.2 and 7.0 ms and at most 37.9, against 30.8 and 28.6 and at most 56.2 without: the four polls fall in the first part of each tick, so the gain is smaller there; spacing them over the tick (one poll for every sixteenth interrupt, say) is the change proposed for that path, not made yet.

**One configuration stops at boot, with the switch and without it.** MS-DOS 6.22 with EMM386 on `qemu-xhci` stopped after HIMEM's line, before `RDCUDOS.SYS` was loaded, in 2 of its 10 cold boots (one with `/RTC` on the driver's line, one without; neither had run the driver) and in 3 of its 7 restarts by Ctrl+Alt+Del (2 of 4 with the switch, 1 of 3 without). It is not the faster poll's. It is issue 0005 (`docs/issues/0005-msdos-emm386-stops-on-xhci-with-usb-keyboard-or-mouse.md`), the stop inside SeaBIOS's system management path, closed as not the driver's (roadmap question 88); these counts are the first at restarts. No other configuration stopped at a boot or a restart (14 restarts with the switch).

#### 5.2.2 Read with the lifecycle, the two ways of the BIOS's handler, and the spaced polls

`docs/testing/dos-host-rtc-lifecycle.md` has every row and the method; QEMU 11.1.0 under TCG, emulator readings, none on a machine. The timing figures are from a batch read on a quiet host on the branch at `dd85666` (before `dev`'s last merge); the batch on the final merged build ran on a host with every processor busy, and only what does not depend on timing is taken from it (the record says which).

| What | Read |
|---|---|
| A key in a program, with `/RTC` (the BIOS's handler chained only while it may have work), 9 configurations, 360 presses a state | In INT 16h: median 3.3 ms, 90th percentile 5.5, at most 13.4. In a program's own code: median 3.2, at most 8.5. Without the switch (10 configurations): 25.5 and 26.7, at most 55.6 and 59.7 |
| Faster polls a second, time in the image | 173 to 195 made, none held; 15 to 32 ms a second in the image, against 2.8 to 4.6 without |
| The two ways of the BIOS's handler, `/RTC` against `/RTC:A`, the same configuration | A key: 3.1 / 3.1 ms against 3.0 / 2.9; the BIOS's 2 s wait 53 against 48 ticks, its 1 s event wait 26 against 24, the alarm 44 against 51 (set 3 s ahead, a second not known closer). With `/RTC`, of about 95,000 RTC interrupts in a run the shell answered about 85,000 itself and chained the BIOS's handler for about 10,000 (the waits and the alarm); with `/RTC:A` all were chained. No difference that the readings resolve: SeaBIOS does not count unasked |
| The BIOS's waits and the alarm, with the switch against without, the same configurations | 2 s wait: 47 to 54 ticks against 45 to 54. 1 s event wait: 23 to 27 against 23 to 27. Alarm set 3 s ahead: 42 to 51 against 37 to 54. All long by the emulator's RTC, alike |
| DOS's `TIME` over 600 s in a program, the faster poll running | Lost 0.01 s (MS-DOS 6.22, `usb-ehci`) and gained 0.05 s (FreeDOS 1.4, `qemu-xhci`) with the switch; gained 0.01 and lost 0.01 without. The reading resolves about 0.05 s |
| Restarts by Ctrl+Alt+Del, 11 in each configuration | The RTC as found at every one of the 12 loadings: `A=26 B=02`, the periodic interrupt off, line 8's mask and INT 70h as at the first; "put back" logged at every restart: 9 configurations on the quiet host and all 12 on the final merged build on a busy host (144 loadings; MS-DOS 6.22 with EMM386 on `qemu-xhci` there without system management mode: with it, 9 of its 10 restarts stopped inside SeaBIOS before the driver was loaded, issue 0005). With `/RTC:A` the same, two configurations. INT 70h was never this driver's at a restart: MS-DOS's and FreeDOS's own code is on it by then (5.10) |
| Windows 3.1 in standard mode over the driver, with `/RTC` | Started, left by Alt+F4, the prompt back; nothing put back, as designed; 182 faster polls a second in a program afterwards; all checks |
| Windows 3.1 in 386 enhanced mode | On the stage's first build (`dd85666`) it did not finish starting within 100 s, with `/RTC`, with `/RTC:A` and without either; "put back" was logged at `1605h`. On the final merged build it started and came back to the prompt with the switch and without it; with `/RTC` the RTC was put back at `1605h` (register B `02`) and taken again at `1606h` (`42`), the faster poll running afterwards. Which of the merged changes made the difference was not looked into |
| The two broadcasts by themselves (`WINSIM.COM`) | "put back" at `1605h` with register B `02`, "taken again" at `1606h` with register B `42`; 152 to 156 faster polls a second afterwards (a busy host). MS-DOS 6.22 and FreeDOS 1.4, `/RTC` and `/RTC:A` |
| A program that takes the RTC (`RTCTAKE.COM`: its own INT 70h handler, 256 Hz, the periodic interrupt turned off when it ends) | It counted 501 to 504 interrupts in 2 s; after it no faster poll (0 a second) and a key in a program at 26 to 34 ms again; the BIOS's next wait then turns the periodic interrupt on again and the faster poll is back. Three runs, both ways of the BIOS's handler |
| `-cpu 486`, the four polls a tick spaced | 46 to 47 faster polls a second; a key in a program at a median of 9.1 to 11.0 ms, 24.0 ms at most, against 21.0 to 27.7 and 55.3 at most without; with the polls at the tick's start (stage 2) the median was 12.2 and 7.0 and the most 37.9 |
| Every key on the PS/2 keyboard, the USB keyboard beside it | All checks (`piix3-usb-uhci`, MS-DOS 6.22, V86 mode) |

### 5.3 The rule for a controller's interrupt: the polls stay

Stage 4, not built. Interrupts add chances to run; they replace nothing. Every controller keeps being polled from INT 08h, INT 28h, INT 16h, the faster poll and the request loop, in both modes. So nothing depends on an interrupt arriving: a line that is masked by another program, reflected by nobody, held at an unsafe moment or given up costs the latency of the polls and no more.

**The poll's own acknowledgement, and the invariant it rests on.** A controller started with interrupts on leaves the acknowledgement of its causes to its `Interrupt` operation (section 2). When its line is not being delivered, something must still acknowledge them, so the host calls `Interrupt` for each such controller before each poll of the cores: before the timer entry's deferred run (`UsbTick`, `rdcuusb.c`) and before the deferred run a waiting worker makes (`rdcu_inline_poll`, which calls `UsbPollAll`). That is safe on this host only because of how it serializes, and the invariant is stated here so that nothing breaks it unnoticed:

- every call into the image is made by `callcore` with interrupts off from entry to return, and `busy` refuses a second one, so no interrupt handler, of this driver or any other, runs while any code of the image or the cores runs;
- inside a call, the deferred run is never entered while it is running (`in_poll`), and the host calls `Interrupt` only where it is about to make a deferred run, never from inside one and never from inside another `Interrupt`;
- `Interrupt` before `Poll`, always in that order, for one controller at a time.

A host that ran the cores with interrupts on, or a second processor, would need the contract's own rule (rdc-usb-core record 0006, G5); section 10 asks rdc-usb-core to state the sentence with this serialization and this order in it.

### 5.4 Which lines are used

Decided by the host, at INIT, before the cores start: the table of `rdcuirq.c` (stage 1, built; logged today, used by nothing). A controller's line is **admitted** when all of these hold:

1. The switch for polling only is not given (5.11).
2. The function has an interrupt pin (`3Dh` not 0) and `3Ch` is a line from 3 to 15 that is not 8 or 13.
3. The edge/level control registers read plausibly (the bits of lines 0, 1, 2, 8 and 13 clear) and name the line level triggered.
4. MSI and MSI-X are off in the function's capabilities. (Stage 1 reads them and writes nothing; turning them off for a controller the driver takes, as WINUSB does, comes with stage 4.)
5. **No foreign PCI function has the line** (except as section 15 admits a shared line): no other function with an interrupt pin and the same `3Ch`, of any class, this driver's own controllers not counted. This is WINUSB's rule (adopted for the work, open to the maintainers, question 1 (a)). Several controllers of this driver may share a line that is otherwise theirs alone.
6. The line is not 14 or 15, and was masked in the PIC as found (a line found unmasked is in use by somebody the PCI scan does not show). For a line shared with a foreign function, section 15 replaces only the "masked in the PIC as found" requirement with "open at the PIC as found".
7. The line's vector, as found, is not null.

**One mode for all, until the core can answer per controller** (section 2): `RdcUsbUseInterrupts` is answered 1 only when every controller the driver starts is admitted; otherwise everything is polled.

**The first form of this record admitted a shared line** where this driver's controllers keep the two PCI 2.3 bits. That is withdrawn: its ownership test was wrong (5.6, the first point), a foreign device's storm on such a line cannot be contained by this driver at all, and on the readings so far the faster poll reaches most of the gain. A shared line is left to a later record.

### 5.5 The order at loading

1. **The table** (5.4) and the decision, logged.
2. **The stubs hooked,** one for each admitted line, the old vectors kept; live from this moment. The PIC's masks are not touched yet.
3. **The cores start,** with interrupts on. The lines are masked as found (rule 6), so nothing arrives and the boot wait runs polled, as today.
4. **The lines unmasked,** at the end of INIT where the polls are admitted, with the cascade's bit for a line of the second PIC. From here a line is **delivered**.

A failure of INIT after step 2 runs 5.10 before the block is freed.

### 5.6 What runs in the interrupt handler

The stub is 16-bit code in the resident part, adapted from WINUSB's `irq_common` (5.13). It runs with interrupts off from its first instruction to its return or its chain. For an interrupt on a line of this driver, in order:

1. **Spurious.** For line 7 and line 15 the PIC's in-service bit is read first (`rdcu_irq_spurious`): a spurious interrupt on line 7 gets no end of interrupt; one on line 15 gets the end of interrupt to the first PIC only, for the cascade. Neither is counted as unclaimed. (The first form had no such test.)
2. **The line's state.** Given up or handed over: chain to the old vector, nothing else.
3. **Can the image be entered now.** Not while a request loop of this driver is between its calls, not unless `dos_safe` allows, not beyond the allowance (5.9). If not: **held** (5.7).
4. **The call.** On the IRQ stack, `callcore` with a fifth entry of the image (5.8), the line as its argument. **A call that `callcore` refuses** (A20 could not be turned on from an interrupt, where the XMS fallback stays refused as it is today; a VCPI switch that failed; `busy`) **takes the held path,** and never the chain: the controller may be asserting, and chaining it as "not ours" would leave a level line asserted with nobody to quiet it. (The first form chained it.)
5. **The end.** The image answered "ours": the device is quiet by then (its `Interrupt` operation acknowledged the cause); the stub sends the end of interrupt, **to the second PIC first and then to the first** for lines 8 to 15, and returns. The image answered "not ours": counted as unclaimed and chained, no end of interrupt sent by the stub.

**Where a stub reads or writes configuration space** (the held path's quieting where it uses INTx disable, and any later stage's ownership test): interrupts are off across the whole sequence, the configuration address register is saved first and put back on every way out, before any chain; the command register is written as 16 bits at offset 4, never 32, so that the status register's write-one-to-clear bits above it are never written. `rdcuirq.c`'s accesses are written so and its model test holds them to it.

**Ownership by the PCI status register, for the later shared-line record:** a function is asserting its line only when interrupt status (status bit 3) is set **and** INTx disable (command bit 10) is clear (`rdcu_irq_owned`). The first form took status bit 3 alone. That is wrong, and this record's own baseline shows it: the bit stays set while INTx is disabled (`pci-serial`: status `0008h` with the PIC's request bit clear). A controller this driver had quieted at an unsafe moment, its cause still pending, would have read as "asserting"; every interrupt of a foreign sharer would then have been taken as ours, ended at the PIC and never chained, and a BIOS disk handler waiting inside INT 13h for its interrupt, with `in13` keeping the poll that would clear ours away, would have waited for good.

### 5.7 Held: an interrupt that cannot be served now

When step 3 or step 4 of 5.6 says no, the line must still be made to fall, and on a line that is this driver's alone that is WINUSB's rule for an unshared line: **the line masked in the PIC, the end of interrupt sent (second PIC first), the return,** the line's bit kept as held. The next admitted poll, from whichever hook, calls the controllers' `Interrupt` operations (5.3), runs, and unmasks the line. A request loop does the same when it ends.

INTx disable is not used to hold a line in stage 4. That a function keeps the bit (stage 1's table reads it, and every QEMU model keeps it) is not evidence that the bit quiets the function's pin; before any stage relies on it, each controller model is read asserting, quieted by the bit, and asserting again when the bit is cleared (section 8). The PIC's mask needs no such evidence on a line with no other user.

**While a request runs, the line stays held from its first interrupt to the request's end** (adopted for the work, open to the maintainers, question 5 (a)).

### 5.8 What the image does in an interrupt call, and what is parked

The fifth entry (`RDCU_E_IRQ`, a draft name): for each running controller on the line its `Interrupt` operation; if one claimed, one deferred run (`UsbTick`), under `in_poll`; the call's figures. **Parked,** that is, left for the next timer call: the worker, the log's drain, the figures' lines. An interrupt call never resumes the worker (question 6 (a)), so its length is the length of one deferred run.

### 5.9 A line given up, and the allowance

The stub counts, per line; the image reads the counts at each timer call and decides. The figures are drafts, to be set by stage 4's readings (question 4 (a)).

| Rule | Condition | Why |
|---|---|---|
| **The allowance** | The interrupt calls of the current BIOS tick have taken more than a stated time together (the faster poll's allowance and form: 14 ms a tick by the counter, a count where there is none) | Not a fault: the line is held until the next tick's poll. A count of calls alone bounds nothing: a deferred run was read at 6.2 ms |
| **Unclaimed** | 2,000 unclaimed interrupts in a row with no claimed one between | WINUSB's figure and rule: on a line that should be this driver's alone, something else holds it |
| **Not delivered** | In 8 polls in a row, a controller's `Interrupt` operation called by the poll claimed, while the line was delivered, was not held, and the PIC's request bit for the line was clear | The pin does not reach the line `3Ch` names, or something masks it |

**Given up** means: the stub only chains from then on; the line masked again in the PIC (it was masked as found, rule 6 of 5.4); one log line; the controllers polled from then on with the poll's own acknowledgement. Nothing returns a line to interrupts before the next loading.

**Withdrawn from the first form:** the rule that sent an end of interrupt for a line whose in-service bit stayed set (a handler that is not this driver's is not this driver's to end, and the bit may belong to a handler still running); and the rules for a shared line.

**What giving up cannot cure.** A controller whose pin reaches a line other than the one `3Ch` names keeps asserting that other line, and masking the named line does nothing for it; only its core can quiet it. That is the run-time move to polling asked of rdc-usb-core in section 10; until it exists the rule "not delivered" logs it and the switch for polling only is the cure.

### 5.10 The lifecycle: when a line, and the RTC, are let go and taken again

Stage 3, before any general use of `/IRQ`. (The first form put this after the interrupt's delivery; a line left unmasked or a controller left with its enables set across a restart or under Windows is a fault of the first day, not a refinement.) **Its part for the RTC is built;** its part for a controller's line comes with stage 4, in the same places.

**What is kept as found,** at INIT before anything is changed (`rdcu_rtc_found`), and logged: register A, register B, line 8's mask, line 2's mask (the cascade, which `usb_rtc_on` unmasks with line 8), INT 70h. Registers A and B and the two masks are read again each time the driver takes the RTC (`rtc_snap`: at INIT and at Windows' end). Where the last putting back left them for a BIOS wait (below), the rate and the masks are the driver's own and are kept as found before; and a periodic interrupt found on while a BIOS wait runs is the BIOS's, which turns it off itself, and is kept as off.

**Where the driver sees that it must let go** (built, with the switch `/RTC` only):

| Event | Seen in | What is done |
|---|---|---|
| Ctrl+Alt+Del | The BIOS's keyboard intercept, INT 15h function 4Fh, scan code `53h` with Ctrl and Alt down in the BIOS's flags (`rdcu_restart_watch`, called first in the driver's INT 15h hook). It sees a PS/2 keyboard's keys and a USB keyboard's, which reach the BIOS through the keyboard controller. The key is not taken | The RTC put back, and INT 70h put back where it is still this driver's |
| INT 19h | A hook (`rdcu_int19`) | The same, then the chain |
| Windows' start in 386 enhanced mode, and of Windows 95, 98 and ME | INT 2Fh `1605h` with DX bit 0 clear (`rdcu_int2f`), after the others on the chain, and only when none of them refused the start (CX zero) | The RTC put back; the vector left |
| Windows' end | INT 2Fh `1606h` with DX bit 0 clear, after a `1605h` that let go | The RTC taken again (`usb_rtc_on`) |
| Windows' start in standard mode (DX bit 0 set) | The same hook | Nothing: the driver keeps what it has |

**Putting back** (`rdcu_rtc_stop`): the periodic interrupt's enable as found (`usb_rtc_off`, WINUSB's), the rate as found where the driver set one, line 8's mask as found, line 2's mask where it was masked as found (and so unmasked by the driver), the index left at `0Dh`; logged with the registers and both masks as they then read. **While a BIOS wait runs** (`40:A0h` bit 0, INT 15h functions 83h and 86h) only the faster poll stops: the periodic interrupt, the rate and lines 8 and 2 are left as they are, since the wait needs them, and the BIOS turns the periodic interrupt off itself when its wait ends; logged as "put back but for the BIOS's wait". (Before the code review the enable was put back as found whatever ran, so that a wait begun after the driver took the RTC never ended once Windows started: section 13, finding 1.) Every putting back is this one routine: at Windows' start, at a restart seen whether or not it is made, at INT 19h. The driver has no unloading.

**The vector, and what "still this driver's" turned out to mean.** At a restart INT 70h is put back only where it still points at this driver's code. Read on MS-DOS 6.22: it never does by then. MS-DOS puts its own stack switch on INT 70h after `CONFIG.SYS` is done, so the vector is DOS's and the driver's code is behind it on the chain; the driver then leaves the vector alone, its code stays on the chain doing nothing (`usb_rtcon` clear: it chains), and the BIOS's restart builds the vectors anew. So at Windows' end the RTC is taken again without asking the vector: the driver's code was on the chain when Windows started and nothing took it off. (The first writing of this section asked the vector there, which on MS-DOS would never have taken the RTC again.)

**A restart that is seen and then does not happen** (a program that takes Ctrl+Alt+Del for itself after the BIOS's intercept): the faster poll stays off until the next loading, and the tick's poll serves. Written as a limit (question 11, the maintainers' answer: as built).

**For a controller's line, with stage 4,** in the same places and at a failure of INIT: the stub's state set to "handed over", the line's mask as found, the cores stopped (`UsbShutdown`, with the hand-back of task 1.3 when that exists), the vector where it is still the driver's; and at Windows' end **the vectors hooked again first** where they were put back, then the cores started, then the lines unmasked. A line is never unmasked, and a controller never started with interrupts on, while its code is not on the vector's chain.

**386 enhanced mode, read twice.** Windows 3.1 started with `WIN /3` over the driver did not finish starting on the first build of this stage (`dd85666`), with the switch, with `/RTC:A` and without either: the hourglass after 100 s, "put back" logged at `1605h`. On the final build, with `dev`'s later work merged, it started and came back to the prompt with the switch and without it, and with `/RTC` the RTC was put back at `1605h` and taken again at `1606h` (5.2.2). Which of the merged changes made the difference was not looked into. The driver still does not let the controllers go at `1605h` (record 0002, section 6): its polls then run inside Windows' virtual machines, and that is record 0002's hand-over, not this record's. The two broadcasts were also read by themselves, with a program that makes them and nothing else of Windows.

**A restart the driver does not see** (a reset through port `64h`, `CF9h`, a jump to `FFFF:0000`) leaves the RTC's periodic interrupt on. With SeaBIOS the next start goes on and the driver finds the interrupt on and takes it as found; what a real BIOS makes of it is not read.

### 5.11 The switches

- **`/RTC`** (its name decided, D49): the faster poll, the BIOS's INT 70h handler chained on every interrupt (question 9). Off without it. Built. **`/RTC:A`**: the same. **`/RTC:C`** (a draft name): the BIOS's handler chained only while it may have work (5.2).
- **`/IRQ`** (a draft name): the controllers' interrupts on admitted lines, stage 4. Off without it. Read by the shell since section 14.9's change; not read yet in a guest with `/IRQ` (section 14.11).
- **`/POLL`** (WINUSB's name, a draft): no line hooked, every core started with interrupts off, and no faster poll. It matters once a default is anything but polling.
- **The default is polling** (adopted for the work, open to the maintainers, question 2 (c)), and each of the two is put to the maintainers again with its readings before it becomes one.

### 5.12 What is counted and logged

Built: the table's lines at INIT (stage 1); the faster polls made and held and the time in the image (stage 2). With stage 4: per line, interrupts taken, claimed, unclaimed, spurious, held by reason, given up by rule; the longest interrupt call; **the high-water marks of the shell's IRQ stack and request stack** (filled with a pattern at INIT and read by the image, as the image's two stacks are today), since an interrupt now arrives on whatever stack was running and switches to a 1,024-byte one.

### 5.13 New assembly, and what arrives from WINUSB

`AGENTS.md` (D43) asks a design record for new assembly; this section is that record.

- **Arrived with stage 2,** class A in `scripts/arrival/dos-ranges.json`: `winstor.asm` 1104-1203 (`int70u`, `usb_rtc_on`, `usb_rtc_off`) and 4316-4322 (the INT 70h hook at INIT). Three edits: `int70u`'s call of `do_poll` made a call of `rdcu_fp_poll`; the hook made only with the switch; the flag for the figures. **With stage 3's part,** four edits more: `int70u` asks `rdcu_rtc_own` before it chains the BIOS's handler, and passes the chain over where the interrupt was answered; it leaves the CMOS index at `0Dh` before it returns; INIT keeps the RTC as found and hooks INT 19h and INT 2Fh; and the driver's INT 15h hook (WINUSB's `int15`, arrived with record 0003) calls `rdcu_restart_watch` first. WINUSB's lines 4306-4315, which turn the RTC on when one of its controllers is polled, read its control block and are not carried.
- **New with stage 2,** in files written new: `rdcu_fp_poll` and its counters (`rdcures.inc`), the switch (`rdcuinit.inc`). **New with stage 3's part,** in `rdcures.inc`: the RTC kept as found, put back and taken again (`rdcu_rtc_found`, `rdcu_rtc_stop`, `rdcu_rtc_end`), `rdcu_rtc_own`, the restart watch, the INT 19h and INT 2Fh hooks, the spacing of the polls without a counter; in `rdcuinit.inc`: the two hooks' installation and the switch's second form (`/RTC:A` then, `/RTC:C` now). **With the code review's fixes** (section 13), in `rdcures.inc`: `rtc_snap` and `rtc_took` (what is kept, read at each taking; the index left at `0Dh` after `usb_rtc_on`), line 2's mask kept and put back, a BIOS wait left running at a putting back. No line of WINUSB's changed.
- **Stage 4 written new** (question 17; section 14.5): WINUSB's sixteen stubs and `irq_common` (2253-2361), `irq_unmask` (2100-2124), `hook_irqs` (4564-4608) and `do_poll`'s lines for the interrupts met at unsafe moments (2067-2084) were read for their steps and do not arrive; `rdcuirqs.inc` is new, its stubs, `irq_common`, the hold, the allowance, the call on the IRQ stack, the hooking at INIT's end and the letting go at a restart; the unmasking after a hold is the image's (`rdcu_irq_unhold`). `intx_off` (2364-2399) is not used.
- **In C, written new, built:** `rdcuirq.c` and `rdcuirq.h`, the table and the stub's two decisions, and with stage 4 its rules (section 14), built for the image and for the build host against `tests/dos-host/irqmodel.c`.

## 6. What stays for later phases

- **Phase 6:** the reflection of line 8 and of a controller's line by DOSX in standard mode, read there.
- **Phase 7:** the enhanced mode driver's own interrupt and period. This record gives it a DOS driver that leaves every line and the RTC as found at `1605h` (5.10).
- **Task 1.3 and record 0002, section 7.3:** the restart paths call 5.10.
- **Task 1.11** (another DOS USB driver beside this one): WINUSB uses the RTC too; two hooks on INT 70h chain, and each turns the periodic interrupt on. To be read with that task.
- **A line shared with a foreign function:** a record of its own, starting from 5.6's ownership rule and from the evidence 5.7 asks for. A rule for it (design record 0018, B3; question 493): when the driver gives such a line up, the line stays unmasked at the PIC, since it is the other function's as well; the controllers' INTx is turned off in their PCI command registers and they are polled. The masking of 5.9 ("Given up") stays what it is, for a line admitted exclusively; no switch forces a shared line. Section 15 is that stage.

## 7. What changes, what stays

**Changed by the stages built** (1 and 2):

- The image builds `rdcuirq.c`, reads the table before the cores start and logs it. Its only writes are to each USB controller's command register: bit 10 set and the register as found again, 16 bits wide.
- The shell reads `/RTC`, `/RTC:A` and `/RTC:C`; with any, it hooks INT 70h, INT 19h and INT 2Fh, keeps the RTC as found, turns its periodic interrupt on and polls from it within the allowance, and puts the RTC back at a restart it sees and at Windows' start in 386 enhanced mode. Its INT 15h hook, which is there without the switch too, looks for Ctrl+Alt+Del first and does nothing without the switch. The shell's statistics gain five fields, the image's figures a line. By these two stages `RDCUDOS.SYS` grew from 21,872 to 22,352 bytes and `RDCUCORE.BIN` from 119,376 to 123,220 (before `dev`'s later changes were merged in).
- Without `/RTC` the driver's behaviour is the baseline's but for the table's log lines; the readings with it off are in the stage's record beside those with it on.

**To change with stages 3 and 4:** as 5.3 to 5.10.

**Stays:** every poll and its admission, the three stacks, the mode switch, interrupts off for each whole call, the lock as a depth count, the worker and its budget, the boot wait, the log's ring; rdc-usb-core and rdc-usb-class-drivers unmodified at the commits `core.commit` and `class.commit` name; no controller logic in this repository.

## 8. How it is tested

**On the build host: the model test** (`tests/dos-host/irqmodel.c`, built and run by `scripts\build.ps1 -Target src`; 167 checks, 0 failures as built): `rdcuirq.c` against a model of configuration mechanism #1, the PICs' masks, the edge/level registers and the vectors. Its cases: a controller alone on a masked level line; each of the ten reasons, one at a time; a function that names the line without a pin; two controllers of this driver on one line; a controller type left alone counted as foreign; one controller refused and so no mode for all; a multi-function device; none; more than the table holds. After every scan: the configuration address register as it was before (an interrupted program's own access of `CFCh` reads its own function), every command and status register as before, no write reaching a status register, no write of another width. The stub's decisions: **interrupt status independently of INTx disable** (the four combinations), and the spurious test for lines 7 and 15.

With stage 4 the model grows (built: section 14.7, where what it holds is listed) the PICs' request and in-service bits, the end of interrupt and a C transcription of the stub's steps: a clean interrupt; an interrupt at each unsafe moment, during a request loop and with the call refused (held, the line down, served by the next poll, unmasked again); a spurious 7 and 15; the allowance; each rule of 5.9; the orders of 5.5 and 5.10.

**In QEMU, stage 2** (read: `docs/testing/dos-host-faster-poll.md`): the baseline's script with the faster poll off and on, on MS-DOS 6.22 and FreeDOS 1.4, real mode and V86 mode, `usb-ehci`, `qemu-xhci` and `piix3-usb-uhci`: the key latency in the three states, the copies, the time in the image a second, the faster polls made and held; a program that uses the BIOS's clock services (`RTCCHK.COM`: INT 1Ah, INT 15h functions 86h and 8300h) and DOS's `TIME` and `DATE` against the host's clock; every key typed on the PS/2 keyboard with the USB keyboard beside it; a restart by Ctrl+Alt+Del; `-cpu 486` for the allowance by count.

**In QEMU, stage 4:** the same script with `/IRQ`; `info irq`'s counts and `info pic`'s masks; the earlier milestones' readings again; and **for each controller model, the evidence 5.7 asks for**: the controller made to assert its line, the PIC's request bit read set; INTx disable written, the bit read clear; cleared again, the bit read set. Two controllers of this driver on one line.

**Withdrawn from the first form:** the reading that held a foreign device's line asserted for good and expected DOS to go on answering. Nothing this driver does can contain that on a line it shares, and on a line it does not share it does not arise.

**Not readable in QEMU, named for machines:** a real BIOS's handler on INT 70h with the periodic interrupt always on (question 9); a real BIOS's handler on an unused line; a chipset without the edge/level registers; a `3Ch` that is wrong; Windows 3.x standard mode above the driver.

## 9. The stages

| Stage | What | State |
|---|---|---|
| 0 | The first form of this record and the baseline | Done: `docs/testing/dos-host-irq-baseline.md` |
| 1 | The table of lines in C with its model test; the driver logs it and uses it for nothing | Built; the model test in the build; the table's lines read in QEMU on each controller model of stage 2's runs |
| 2 | The faster poll from the RTC's periodic interrupt behind `/RTC`, the controllers still polled | Built; read in QEMU: `docs/testing/dos-host-faster-poll.md`, and again on the final build in `docs/testing/dos-host-rtc-lifecycle.md` |
| 3 | The lifecycle (5.10): the RTC and, later, the lines put back at a restart the driver sees and at Windows' start, taken again at Windows' exit; with task 1.3 and record 0002, section 7.3 | Its part for the RTC built and read in QEMU: `docs/testing/dos-host-rtc-lifecycle.md`; the BIOS's handler chained only while it may have work (question 9 (b)), the spaced polls without a counter. Windows' own start in 386 enhanced mode not readable until record 0002's hand-over; a controller's line with stage 4 |
| 4 | A controller's interrupt on an admitted line behind `/IRQ` (5.3 to 5.9), EHCI and xHCI first, then UHCI and OHCI; after rdc-usb-core's interrupt-enabled harness (section 10) | Begun (section 14): the image's half built, its model test and altered copies, read in QEMU through the test build `RDCU_TEST_IRQ`; the stubs in the driver behind the switch `/IRQ`, kept resident only with it (section 14.9), built and checked on the build host; not read yet in a guest with `/IRQ` (section 14.11) |
| 5 | The defaults put to the maintainers with the guest and machine readings; `docs/using/` (task 1.10) | Not begun |
| 6 | A line shared with a foreign PCI function | Section 15 (task 1.20) |

Stage 4 is begun: section 14.

## 10. What it asks of rdc-usb-core

Asked there, as that repository's own records; nothing of it is done from here. Each with what would make it accepted by this host.

1. **The interrupt mode per controller at start.** Accepted when: a host can answer for one controller (by its bus, device and function) that it is polled while another is not; a controller answered "polled" sets none of its own enables (UHCI's PIRQ enable included) and its poll acknowledges; a host test shows two controllers of one type in the two modes.
2. **A started controller moved to polling at the host's request.** Accepted when: the move is one operation, called in the context the contract names, serialized against that controller's interrupt entry and its poll; after it the controller's own enables are clear and its poll acknowledges; **causes pending at the move are not lost** (they are acknowledged and their completions found by the next poll); and for UHCI, whose two fatal causes cannot be masked through `USBINTR`, the record says what holds the line then (the legacy support register's PIRQ enable, or the host's INTx disable or mask) and who does it.
3. **A sentence in the contract** that a host may call a controller's interrupt entry from its poll path when the line is not delivered, stating the serialization it requires (no other entry of that controller running; on a host with interrupts on or a second processor, under the same exclusion as the interrupt itself) and the order (the interrupt entry before the deferred entry of the same controller), and that the cores' polls do not depend on which of the two called it.
4. **An interrupt-enabled harness configuration with real vector delivery,** before this host's stage 4: `RdcUsbUseInterrupts` 1, the harness kernel taking the controller's interrupt through the PIC on its vector, for each of the four cores. Accepted when its configurations pass as the polled ones do. Without it stage 4 would be the first reading of the four interrupt entries on any emulated controller.

### 10.1 The four asks against rdc-usb-core at the pin

Read at rdc-usb-core `7b54ca0` (the commit `src/dos/core.commit` names since record 0002, section 4.41): its records 0049 (the harness with real interrupt delivery; its section 5 designed asks 1 to 3) and 0052 (a controller's interrupts switched on only once its host's handler is connected, which built record 0049's sections 5.2 and 5.3), its `src/include/usbnt.h` and `usbos.h`, `tests/host/test_irq_uhci.c` and `tests/harness/irq.c`, and its test records `docs/testing/harness-interrupt-delivery.md` and `docs/testing/interrupt-switch.md`. Nothing of the harness was run again here; what those records read was read on the core's branches, at `59bf60f` and after, and is taken as they state it.

| Ask | At `7b54ca0` | Met? |
|---|---|---|
| 1. The mode per controller at start | Every core starts masked whatever `RdcUsbUseInterrupts` says, the setting deciding only the descriptors' interrupt-on-completion bits (record 0052, section 3; `usbnt.h` 712-720); a host switches each controller on by `UsbControllerInterrupts` (`usbnt.h` 734-747) once its handler is connected, and a controller it does not switch on is served by its polls with every enable clear, UHCI's PIRQ enable written `8F00h` (record 0052, section 3's table). Record 0052, section 6.4, takes this host's ask as met by that choice (its question 414 (a)) | **Met in what it asks the cores to do.** Its acceptance's third part, "a host test shows two controllers of one type in the two modes", was not found at the pin: `test_irq_uhci.c` holds one controller (`static USB_HC Hc;`, line 194), and the harness switches every running controller on (`irq.c`, `HarnessIrqInit`, line 328). The mode lives in each controller's own state (`Hc->Irq.Live`; `UseIrq` in each core's private state), so two controllers of one type in the two modes are inferred, not read. This host's model test shows its own side of it, two UHCI controllers of which only the admitted one is switched on, on a fake core (section 14.7) |
| 2. A started controller moved to polling | `UsbControllerPolled` (`usbnt.h` 748-757), record 0049's section 5.2 as built with record 0052: one entry, work context, serialized as `UsbAddController`; the enables and the live mode cleared inside `OsInterruptSync` with the lock held, UHCI's PIRQ enable written `8F00h` after the lock is released, then one `UsbPollAll`, so that causes pending at the move are acknowledged and their completions found by that poll; for UHCI the record says what holds the line between the two (the handler claims the two fatal causes, record 0049, section 5.2, step 2). The core's watchdog makes the same move (`UsbIrqWatch`, `usbnt.h` 758-772). Read on the host tests named in `interrupt-switch.md` with both compilers, and in the harness with `--plant-irq masked --irq-watch` (each controller moved to polling, its transfers passing by polling) | **Met** |
| 3. The contract's sentence on the poll path | `usbnt.h` 722-729: a host may call a controller's interrupt entry from its poll path when its line is not being delivered, immediately before `UsbPollAll` and in that order, no other entry of that controller running at the same time; on a host with interrupts on or a second processor, under the handler's exclusion; the cores' polls do not depend on which called it | **Met on the interim seam**, which this host uses. Not yet in record 0006's contract (`src/include/rdcuhost.h` has no such sentence at the pin; record 0049, section 5.3, puts it there at the contract's next change) |
| 4. An interrupt-enabled harness with real vector delivery | Record 0049: eight interrupt configurations (`uhci-irq`, `ohci-irq`, `ehci-irq`, `ehci-uhci-irq`, `ehci-ohci-irq`, `xhci-irq`, `xhci-nec-irq`, `xhci-ehci-uhci-irq`), each controller's interrupt taken through the 8259 on its vector; every check of the polled configuration passing, and again with record 0052's switch: 503 checks passed, 6 not read, none failed (`interrupt-switch.md`, "Every configuration") | **Met**, as read on the core's branch (emulator readings, each configuration single). So stage 4 is not the first reading of the four interrupt entries on an emulated controller |

`OsInterruptSync`, which records 0049 and 0052 ask of every host, is supplied by `src/dos/rdcuos.c` as a direct call (record 0002, section 4.36; question 481). So nothing section 10 asks stands in the way of stage 4; ask 1's two-controller host test and ask 3's sentence in record 0006 are left with rdc-usb-core.

## 11. Open points and questions for the maintainers

Each is to be entered in `docs/roadmap.md`, "Open questions", with the next free numbers when this branch is merged. Answers marked adopted are adopted for the work, open to the maintainers. Questions 9 to 13 have the maintainers' answers, entered beside each; questions 14 to 22, stage 4's (section 14), are entered there as 553 to 560 and 688, each decided under the maintainers' standing instruction; the others have none yet.

1. **A line shared with a foreign PCI function.** (a) Never used, as WINUSB: such a controller is polled; controllers of this driver may share a line that is otherwise theirs. (b) Used where every controller of this driver on the line keeps the two PCI 2.3 bits. (c) Used on any shared line. **Adopted: (a).** (b) is not withdrawn for good: it is left to a record of its own, after the evidence of 5.7 and with the ownership rule of 5.6. Section 15 takes up (b) under roadmap question 392 (a).
2. **The defaults.** (a) Interrupts and the faster poll on where they can be, `/POLL` to turn them off, as WINUSB. (b) Polling, switches to turn each on, for good. (c) Polling while the stages are read, by the draft switches `/RTC` and `/IRQ`; each default decided again with its readings. **Adopted: (c).**
3. **The faster poll.** (a) Carried as WINUSB, with its 40 ms spacing, for a polled controller only. (b) Not carried. (c) Carried without the spacing, under an allowance of time a tick, and before any controller's interrupt. **Adopted: (c),** built as stage 2.
4. **The figures** (the allowance's 14 ms a tick and 4 polls a tick without a counter; every fourth RTC interrupt; 2,000 unclaimed in a row; 8 polls). (a) Set from the readings and written here. (b) Made settings a switch can change. **Adopted: (a).**
5. **Interrupts while a storage request runs.** (a) Held for the request's length. (b) Served, each with its call. **Adopted: (a).** The faster poll is not made then either: DOS is inside its own function and `dos_safe` refuses it.
6. **The worker resumed from an interrupt call.** (a) No. (b) Yes, within the budget of record 0007. **Adopted: (a).**
7. **The names:** the switches `/RTC`, `/IRQ` and `/POLL`, the entry `RDCU_E_IRQ`, the files `rdcuirq.c`, `rdcuirq.h`, `irqmodel.c`, `rtcchk.asm`, `kwait.asm`, and every log line of this record: drafts (roadmap question 1; `AGENTS.md`, "Names").
8. **For rdc-usb-core's maintainers:** the four requests of section 10, with their acceptance.
9. **The BIOS's INT 70h handler with the periodic interrupt always on** (5.2). (a) Chained first on every interrupt, as WINUSB: the switch `/RTC:A`. (b) Chained only while it may have work (its wait in progress, an alarm or update interrupt enabled, the periodic interrupt enabled as found); otherwise the driver reads register C and sends the two ends of interrupt itself: the switch `/RTC`. (c) `/RTC` refused where a list of BIOSes says so. **Adopted: (b),** built, with (a) kept under its own switch for the comparison. Both read alike on SeaBIOS (5.2.2); the reason for (b) is a BIOS that was not read, so the choice is by argument, not by a reading. Answered: (maintainers: "Pass every one on"), put to them as: "DOS faster poll, question 9. /RTC should pass every real-time-clock interrupt on to whatever handler was there before (today's /RTC:A behaviour), because the previous handler may be a BIOS or another resident program and the driver can't reliably tell when it has no work; the risk is an odd BIOS getting interrupts it didn't ask for. Which default?" Built so: `/RTC` chains the BIOS's handler on every interrupt, `/RTC:A` is accepted as the same, and (b) stays as the switch `/RTC:C` (a draft name, accepted as it comes unless the maintainers object) for a BIOS shown not to bear (a) (5.2, 5.11).
10. **A program that takes the RTC from the driver** (5.2): (a) the faster poll stops and the tick serves, until the BIOS's next wait turns it on again, as built; (b) the driver takes the periodic interrupt back by itself at some later moment. **Adopted: (a).** Answered: (maintainers: "Program keeps it (Recommended)"), put to them as: "A program takes the real-time clock for itself while the driver is using it. What then?" As built.
11. **A restart that is seen and does not happen** (5.10): (a) the faster poll stays off until the next loading, as built; (b) the driver takes the RTC again when a number of ticks have passed and it is still running. **Adopted: (a).** Answered: (maintainers: "Stay on slow poll (Recommended)"), put to them as: "The driver sees a restart announced (it gives the clock back), but the restart never happens. What then?" As built.
12. **The CMOS index port** (5.2): it cannot be read, so it is not saved and put back; the driver writes it with interrupts off and bit 7 clear and leaves it at `0Dh`. (a) As built, written as a limit of `/RTC`. (b) The driver also hooks nothing more but documents which programs are known to read the CMOS with interrupts on. (c) The faster poll taken from another source than the RTC where one is named. **Adopted: (a).** Answered: (maintainers: "Accept both (Recommended)"), put to them as: "Two stated limits. 12: the clock chip's index port cannot be read back, so the driver touches it with interrupts off and leaves it at a fixed register. 13: on machines without a timestamp counter it polls four times per tick, spaced out. Accept both?" Accepted as a stated limit, in `docs/using/dos-driver-limits.md`, with the wording 5.2 now has: the index left at `0Dh` on every path, INIT included; reads and writes of a program interrupted between its two steps; the NMI mask bit; an NMI handler's access.
13. **Without a time stamp counter** (5.2): (a) four polls a tick, spaced, one for every sixteenth interrupt of the RTC, as built; (b) more polls a tick there, the image timing its own calls on the PIT clock and telling the shell. **Adopted: (a);** (b) weighed if a 386 or 486 is found to need more. Answered: (maintainers: "Accept both (Recommended)"), put to them as: "Two stated limits. 12: the clock chip's index port cannot be read back, so the driver touches it with interrupts off and leaves it at a fixed register. 13: on machines without a timestamp counter it polls four times per tick, spaced out. Accept both?" Accepted as a stated limit, in `docs/using/dos-driver-limits.md`.

14. **The mode of each controller** (section 14.1; the roadmap's question 553). (a) Each admitted controller switched on alone, by rdc-usb-core's `UsbControllerInterrupts`, every other polled with its enables clear, section 5.4's one mode for all withdrawn; (b) one mode for all kept, nothing switched on unless every controller is admitted; (c) a line's controllers all or none. **Adopted: (a),** decided under the maintainers' standing instruction as its recommended option, not a pick of the maintainers: the one mode for all was there only because the setting had no controller, and the switch gives each its own (section 10.1, ask 1).
15. **The interrupt call's form** (section 14.3; question 554). (a) The timer entry with `RDCU_TA_IRQ` and the line in its argument, answered with `RDCU_TR_CLAIMED`; (b) a fifth entry of the image, `RDCU_E_IRQ`, as section 5.8 drafted; (c) the stub calling the ordinary timer call. **Adopted: (a),** decided as question 14: the image's header, its count of entries and the shell's check of them stay as they are; (c) would resume the worker from an interrupt, which question 6 (a) refuses.
16. **The rules for a line not delivered and for a storm** (section 14.4; question 555). (a) rdc-usb-core's watchdog, `UsbIrqWatch`, at each pass with the interrupt calls' claims; the poll path calling the interrupt entry only where a line is not delivered, as the core's sentence allows; section 5.9's rule of 8 polls withdrawn; 2,000 unclaimed in a row and the allowance kept as this host's; (b) section 5.9's rules as written, the poll path calling every switched-on controller's entry; (c) both. **Adopted: (a),** decided as question 14: one body of rules tested in rdc-usb-core, a read that acknowledges nothing, and a poll path within the core's sentence; record 0052, section 7.1, leaves the unclaimed rule to the host.
17. **The stub's lines** (sections 5.13 and 14.5; question 556). (a) Written new, WINUSB 1.2's stubs and `irq_common` read for their steps and not carried as text; (b) WINUSB's lines arrived as class A of the range map, with edits, as section 5.13 drafted. **Adopted: (a),** decided as question 14: every decision but the stack switch differs from WINUSB's (a refused call held, the spurious test, the allowance, the line's state from the image), so an arrival would be edits on nearly every line.
18. **Giving a line up** (section 14.4; question 557). (a) The line masked at once in the call that decides it, its controllers moved to polling at the worker's next pass; (b) both at the next pass; (c) the controllers moved, the line left unmasked. **Adopted: (a),** decided as question 14: `UsbControllerPolled` is work context, and a line nobody quiets must not stay open until then; (c) is the rule for a line shared with a foreign function (section 6), which this stage does not admit.
19. **Where a held line is unmasked** (section 14.5; question 558). (a) After the poll path and the deferred run of the next timer call from a hook or INIT's boot loop, never in a request loop's call, a line held for the allowance once the BIOS tick has moved; (b) as (a), and also at the request loop's last call, which needs a line in `rdcu_req_run`; (c) at the worker's pass. **Adopted: (a),** decided as question 14: it needs no shell code, and the next poll from a hook comes within a tick.
20. **The test build `RDCU_TEST_IRQ`** (section 14.8; question 559). (a) A reading's own build, never made by the build scripts, that switches the controllers on behind a line kept masked and reads the PIC's request bit around the poll path; (b) none, the image's half read only with the stubs; (c) a switch of the release image. **Adopted: (a),** decided as question 14: it reads the core's switch and the poll path on each emulated controller without using the shell's stubs, and adds nothing to the release image.
21. **The lines at a stop** (section 14.6; question 560). (a) Masked as found and handed over first, before the flush; hooked again after the start and switched on at the next pass; (b) handed over after the flush, before `UsbShutdown`. **Adopted: (a),** decided as question 14: the flush and the stop then run polled, with no interrupt call between the stop's back-to-back calls.
22. **Stage 4's part resident for every user, or with `/IRQ` only** (section 14.9; the roadmap's question 688). (a) Kept only where `/IRQ` is given: `rdcuirqs.inc` the last part of the resident part, the driver's end given to DOS before it otherwise, the restarts calling it through a flag; (b) kept for every user, as this section first said ("`rdcudos.asm` includes `rdcuirqs.inc` in the resident part"): 1,563 bytes of conventional memory more for a user who does not give the switch. **Adopted: (a),** the recommended option: the default is polling (question 2 (c)), so most users would pay for code they never run, and without `/IRQ` the image never reads the block. Decided under the maintainers' standing instruction (quoted at question 14), an independent review checking it; not a pick of the maintainers.

Open points that are not choices: what a real BIOS's handlers do (INT 70h; an unused line's vector); whether DOSX reflects lines 8 and the controller's; what a BIOS makes of a controller's line left asserted at a restart it was not told of; the section numbers of the PCI specification, the 8259A data sheet and the RTC's data sheet for the bits this record names.

## 12. What the second form changed

The first form of this record (commit `f1057e7`) was read again against the code. What was found, and where it is answered:

| The first form | Now |
|---|---|
| Took PCI status bit 3 alone for "asserting", though a function it had quieted keeps the bit set; on a shared line a foreign interrupt would have been ended and never chained | Ownership is status bit 3 with command bit 10 clear (5.6; `rdcu_irq_owned`, in the model test); and no shared line is used (5.4) |
| Did not say that configuration space is reached with interrupts off, the address register put back on every way out, the command register written as 16 bits | 5.6; `rdcuirq.c` and its model test |
| Had no test for a spurious interrupt on line 7 or 15, and no order for the two ends of interrupt | 5.6, steps 1 and 5 |
| Took a kept INTx disable bit for a quieted pin | 5.7: the PIC's mask on a line with no other user; the bit's effect read per model before any use |
| Expected DOS to answer with a foreign line asserted for good, and ended an interrupt left in service by another handler | Both withdrawn (5.9, section 8) |
| Chained an interrupt whose call into the image was refused | The held path (5.6, step 4); the stacks' high-water marks measured (5.12) |
| Put the restart and Windows' start after the interrupt's delivery | Stage 3, before `/IRQ` (5.10), with the vectors hooked again before anything is restarted or unmasked |
| Bounded interrupts by 16 calls a tick | An allowance of time (5.2, 5.9), built for the faster poll |
| Called `Interrupt` from the poll without the invariant that makes it safe | 5.3: the serialization stated, both deferred runs covered, no recursion |
| Asked rdc-usb-core for four things without saying what would do | Section 10's acceptance |
| Put a shared line at stage 3 and the faster poll at stage 5 | The faster poll first (stage 2, built); a shared line left to its own record |

## 13. What a code review found in stage 3's part

A code review of the RTC's lifecycle as built (a reading of the code, not a run) found three faults, each read again against the code and found to hold, and fixed:

| Finding | What was wrong | Fixed |
|---|---|---|
| 1. Putting back could stop a BIOS wait | `usb_rtc_off` puts register B's periodic interrupt enable back as found at the taking, whatever runs since. A program that starts the BIOS's event wait (INT 15h function 8300h) after the driver took the RTC, with the enable clear as found, then Windows' start (`1605h`): the enable cleared, the wait never ends | While a BIOS wait runs (`40:A0h` bit 0) a putting back stops only the faster poll and leaves the enable, the rate and lines 8 and 2 as they are; the next taking keeps the rate and masks as found before (5.10) |
| 2. The ownership test asked a stale register B | `rdcu_rtc_own` (now the switch `/RTC:C`'s) asked register B as found at INIT, while `usb_rtc_on` takes register B again at Windows' end | Registers A and B and the masks are read at every taking (`rtc_snap`), and the test asks those (5.2) |
| 3. The cascade's mask changed and never put back | `usb_rtc_on` unmasks line 2 of the first PIC (the cascade) with line 8; a putting back put back line 8 only | Line 2's mask is kept at each taking and put back where it was masked, that is, where the driver unmasked it, by every putting back (Windows' start, a restart seen whether or not made, INT 19h; there is no unloading) (5.10) |

Judged and written as limits, not changed: an NMI handler that writes the CMOS index between the driver's index write and its data access, for reads and for writes alike, and the NMI mask bit that every index write of the driver's clears (5.2, question 12). Corrected: the index is now left at `0Dh` after the taking at INIT too, as the record said of every path. Found sound and kept: the order of the two ends of interrupt where the shell answers the interrupt itself (the second PIC, then the first), no end of interrupt after a chain, the admission of the faster poll (`dos_safe`, `busy`, `irq_onstk`), the bits of register B kept, no RDTSC on the path without a time stamp counter, the PCI configuration accesses. Read in QEMU: `docs/testing/dos-host-rtc-lifecycle.md`, "After the code review".

## 14. Stage 4 fitted to rdc-usb-core's switch (its record 0052)

Stage 4 is begun: the image's half is built and read on the build host's model and, through a test build, in QEMU; the shell's half, the stubs (`src/dos/rdcuirqs.inc`), is in the driver since task 1.3's change of the shell's files landed, behind the draft switch `/IRQ` and kept resident only with it (section 14.9), checked on the build host and not read yet in a guest (section 14.11). Without `/IRQ` the release image behaves as before: no line is wanted and `RdcUsbUseInterrupts` answers 0.

Each choice below that sections 5.3 to 5.13 did not make is a question of section 11 (14 to 22; the roadmap's 553 to 560 and 688), decided under the maintainers' standing instruction by its recommended option, an independent review to check it; none is the maintainers' own choice.

### 14.1 What rdc-usb-core's switch changes in sections 5.3 to 5.10

This is the interim seam sequence. Contract 0.41 supersedes the start,
poll and teardown orders in sections 14.1 to 14.6 and 14.9, as described
in section 17.

- **The cores start masked.** Step 3 of section 5.5 said "the cores start, with interrupts on"; at the pin every core starts with none of its own enables set whatever `RdcUsbUseInterrupts` says (record 0052, section 3). `RdcUsbUseInterrupts` now decides only that the cores build their descriptors for interrupts: `OsGetConfig` answers it 1 where a line is wanted, 0 otherwise as before (`rdcuos.c`, `rdcu_irq_built`). After the line is unmasked, each of its controllers is switched on by `UsbControllerInterrupts` (record 0052, section 9.4). The rule of section 5.10 "a controller never started with interrupts on while its code is not on the vector's chain" becomes "never switched on".
- **No one mode for all** (question 14). Section 5.4 ended with `RdcUsbUseInterrupts` answered 1 only where every controller was admitted, because the setting had no controller. With the switch the mode is each controller's: an admitted controller is switched on, any other stays polled with its enables clear (ask 1, section 10.1), and a controller of this driver on an admitted line that the table does not admit (MSI on, say) is not switched on either.
- **Giving up cures what it could not.** Section 5.9's "what giving up cannot cure", a pin that reaches another line, is cured by `UsbControllerPolled`, which clears the controller's own enables (record 0052, section 9.4).

### 14.2 The former seam order

| Step | Where | What |
|---|---|---|
| 1 | The worker, before `UsbInit` (`irq_plan`, `rdcu_irq_plan`) | The table of stage 1; with `/IRQ` and the shell's block, each line of an admitted controller marked wanted in the block, one log line a line |
| 2 | `UsbInit` | Every core started masked, its descriptors built for interrupts where a line is wanted |
| 3 | INIT's end, the shell (`rdcu_irq_hook`, after section 14.9's change) | Each wanted line's vector kept and pointed at its stub; the line still masked as found; its state "hooked" |
| 4 | The worker's next pass (`rdcu_irq_pass`) | Each hooked line unmasked, with the cascade (line 2) where it was masked; then each admitted running controller on it switched on; a line whose every controller refused the switch masked again and given up |

The seam worker's pass ran after the boot wait, when the shell admitted polls.

### 14.3 The interrupt call (question 15)

Not a fifth entry of the image, as section 5.8 drafted it, but the timer entry with the argument `RDCU_TA_IRQ` (9) and the line in bits 8 to 11, answered with `RDCU_TR_CLAIMED` (32) when a controller on the line claimed (`rdcutest.h`; `rdcu_usb_timer`, `rdcu_irq_call`): the image's header, its count of entries and the shell's check of them stay as they are (record 0002, section 4.38). The call asks every running controller on the line that is switched on, each acknowledging its own causes, counts each claim for that controller, and when one claimed makes one deferred run (`UsbTick`) with the HID core's part of a timer call (`rdcu_hid_timer`), so that a key the run found goes towards the keyboard controller in the same call; the worker, the log's drain and the figures are left for the next timer call (question 6 (a)). With no claim the call counts one more unclaimed call in a row for the line.

### 14.4 The poll path, and the rules for giving up (questions 16 and 18)

- **The former seam poll path** (section 5.3, superseded by section 17): before every deferred run, the timer call's and a waiting worker's (`rdcu_irq_prepoll`, from `irq_prepoll`), the interrupt entry is called for each running controller that is switched on and whose line is not being delivered now: held, given up and not yet moved, handed over, or not yet unmasked. A controller on a delivered line is left to its stub. That is what rdc-usb-core's sentence allows (section 10.1, ask 3), where section 5.3 called it for every controller started with interrupts on.
- **Not delivered, and the storm:** rdc-usb-core's watchdog, `UsbIrqWatch`, called for each controller switched on at every pass of the worker (every 100 ms or sooner) with the count of that controller's claims in interrupt calls; claims the poll path makes are not counted, as its record 0052, section 7.1, requires. A controller it moves to polling is logged; when no controller on the line is still switched on, the line is given up. Section 5.9's rule "8 polls in a row, the poll path claimed while the line was delivered and its request bit clear" is withdrawn: the poll path no longer calls the entry on a delivered line, and the watchdog reads what is pending without acknowledging it (record 0052, section 7.2).
- **Kept, as this host's own:** 2,000 unclaimed interrupt calls in a row give the line up (record 0052, section 7.2, item 3, leaves unclaimed interrupts to the host); and the allowance of section 5.9, 14 ms of interrupt calls a BIOS tick by the counter or 4 calls a tick without one, a budget of its own beside the faster poll's.
- **Given up** (question 18): the line masked at once, in the call that decides it, so that a line nobody quiets stops nothing; its state "given up", after which the stub only chains; its controllers still switched on moved to polling by `UsbControllerPolled` at the worker's next pass, since that entry is work context; the poll path serves them meanwhile. Nothing returns a line to interrupts before the next loading, and a given-up line stays given up across a stop.

### 14.5 The stub (questions 17 and 19)

`rdcuirqs.inc`, written new (question 17): WINUSB 1.2's stubs and `irq_common` (`winstor.asm` 2253-2361) were read for its steps and are not carried as text, since every decision but the stack switch differs (section 5.13 is changed so). One stub a line, `irqs0` to `irqs15`, and `irq_common`, with interrupts off from the first instruction:

1. A spurious interrupt on line 7 or 15 (the in-service bit read by OCW3 `0Bh`): counted; line 15 ended at the first PIC alone, line 7 not at all.
2. A line not delivered by this driver (not "live"): chained to the vector as found.
3. A request loop of this driver between its calls (`req_dos` or `req_i13` not 0), DOS not safe (`dos_safe`), or the allowance spent: held.
4. The call, on the IRQ stack as `do_poll` makes it, through `rdcu_timed`; then the keyboard controller's queue, as after `do_poll` (`kq_drain` keeps interrupts off). The pointing device's packets (`c2_run`) are left to the next ordinary poll, since their delivery can turn interrupts on and call a program's handler before the stub's end of interrupt. Refused (the image busy, the IRQ stack in use, `callcore` or the gate refusing): held, never chained.
5. Claimed: the end of interrupt, to the second PIC first for lines 8 to 15. Not claimed: chained, no end of interrupt.

**Held** (question 19): the line masked, the end of interrupt sent, the reason's bit and the BIOS tick written in the line's record. The image unmasks a held line after the poll path and the deferred run of its next timer call from a hook or from INIT's boot loop (`rdcu_irq_unhold`), never in a call of a request loop, which so holds the line to its end and to the next poll from a hook (within a BIOS tick; at DOS's prompt at once, from INT 28h); a line held for the allowance only once the BIOS tick has moved. Section 5.7 had the request loop unmask the line at its end, which needs a line of shell code in `rdcu_req_run`; that is not done.

**The block** the stub and the image share (`irq_blk`; `struct rdcu_irq_block` in `rdcuirq.h`): a mark, the lines wanted, whether the image opened the cascade, then 32 bytes a line: its state (off, wanted, hooked, live, given up, handed over), its held bits, its admitted controllers, whether the vector is the stub's, the vector as found, and the counts of interrupts taken, spurious, chained, held and refused, and the tick of the last hold. The image writes the states but "hooked", which the shell writes; the stub writes the counts and the held bits; each with interrupts off, and on this host the two never run at once.

### 14.6 The lifecycle (question 21)

In the former seam stop and restart sequence, superseded by section 17: every line hooked or delivered masked as found and handed over (`rdcu_irq_letgo`), the cascade masked again where the image opened it, so that the flush and the stop run polled; the cores' stops then clear the controllers' enables (record 0052, section 6.3). After the start (`apm_start`), each line handed over whose vector is still the stub's is hooked again (`rdcu_irq_retake`), and the next pass unmasks it and switches its controllers on: the vector first, then the cores started, then the lines unmasked, as section 5.10 orders it. A restart the shell sees (Ctrl+Alt+Del, INT 19h) is the shell's: `rdcu_irq_shletgo` masks each line hooked or delivered and hands it over (a line given up or handed over keeps its state), puts back every vector the stub was put on where it is still the stub's, and masks the cascade again where the image opened it; the controllers' enables are task 1.3's stop. Both restart calls come with section 14.9's change.

### 14.7 The host tests

`tests/dos-host/irqmodel.c` grows a model of the two PICs' masks and ends of interrupt, the BIOS tick, and rdc-usb-core's entries for up to four controllers (each on a line, admitted or not, switched on unless it refuses, with a cause it claims only while switched on, the watchdog's answer scripted), every PIC write and entry logged in order. Its cases: the plan without the switch, without a block, and with a controller the table does not admit; a wanted line not yet hooked; the line unmasked before its controller is switched on; a clean interrupt and its two ends of interrupt in order; not ours, chained; the poll path leaving a delivered line alone; a hold at each of the four reasons, the line masked and ended, the controller still asserting behind the mask, served by the poll path and unmasked after, the allowance's hold kept to the next tick; spurious interrupts on lines 7 and 15; 2,000 unclaimed in a row, given up, chained, the controller moved at the next pass and never switched on again; a refused switch; two controllers of one type, one admitted and one not; two on one line with one not admitted and with one refusing; two pending in one call; the watchdog's claims and its moves of one and of both; the stop and the start, with and without the vector; the cascade; a line of the first PIC. 315 checks, 0 failures, with Open Watcom 2 as the build runs it and with GCC 15.2 (`-m32`) under WSL; 252 before this stage.

`tests/dos-host/irqalter.py` writes 21 altered copies of `rdcuirq.c`, each undoing one rule of this section (the order of the unmask and the switch, the poll path on a delivered line, a refused call chained, the two ends of interrupt's order, each spurious rule, the unclaimed count's bound, a line given up or let go left unmasked, the move at the next pass, the allowance's tick, the watchdog's claims, the admission, the cascade, the hold's mask, the call asking only controllers switched on, the watchdog's give-up with a controller still on), and each fails `irqmodel.c`. It was run by hand at first (GCC under WSL); since the change of section 14.9, `scripts\build.ps1` and `build.sh` run it after `irqmodel.c`, with Open Watcom 2.

### 14.8 The test build `RDCU_TEST_IRQ` (question 20)

A reading's own build, which `scripts\build.ps1` never makes (as `RDCU_TEST_DMAKEPT`, record 0002, section 4.13): the image plans on a block of its own with no shell's stub, as if `/IRQ` were given; at the worker's first pass after the boot wait it marks the first wanted line delivered and held for good, and switches its controllers on behind the line, which stays masked as found; before each poll path's call it reads the line's request bit (OCW3 `0Ah`), and after it again, for 20 s; then it moves the controllers to polling and reads the bit for the rest of the run. So it reads, on each emulated controller and without the shell's stubs, the controller asserting its line once switched on (the request bit set), the poll path's interrupt entry quieting it (the bit clear after), the core's switch off quieting it for good, and what the core's watchdog does with no claim on a masked line that the poll path serves. It is not a reading of the stub, of the PIC's delivery, or of a key's latency.

### 14.9 What comes with the switch `/IRQ`

Built, task 1.3's branch having landed in the shell's files:

- **The switch.** `rdcuinit.inc` (`rdcu_switches`) reads `/IRQ` (a draft name), ended by a space, a control byte or the next switch, into `SW_IRQ` (4) of `p_own`, the image's `RDCU_SW_IRQ`. With it, `rdcu_params` hands `irq_blk`'s linear address to the image in `p_irq_lin` (`irq_lin` of `struct rdcu_params`, at +84, after `hcsw_lin`; the record said "after `api_lin`", written before `hcsw_lin` was there).
- **The stubs in the driver, kept only with `/IRQ`** (question 22). `rdcudos.asm` includes `rdcuirqs.inc` as the last part of the resident part, from the label `irq_part` to `resident_end`. Without `/IRQ` the driver gives DOS `irq_part` as its end (`res_end`), so the stubs, `irq_common` and the block are not kept: the resident part ends at `0x431E` without `/IRQ` and at `0x4939` with it, 1,563 bytes more (`0x430A` at `dev`; NASM's listing of each). The image reads the block only with `RDCU_SW_IRQ` (`irq_plan`, `rdcuusb.c`), and `rdcu_irq_plan` leaves `on` 0 without it, so no letting go or taking again touches it.
- **Former INIT order, superseded by section 17.** After every other hook (INT 16h last), with `/IRQ`, `irq_kept` is set and `rdcu_irq_hook` points each wanted line's vector at its stub, the line still masked as found; the worker's next pass unmasks it (section 14.2, step 4).
- **Former restart order, superseded by section 17.** `rdcu_restart_watch` (Ctrl+Alt+Del in the BIOS's keyboard intercept) and `rdcu_int19` call `rdcu_irq_end` after `rdcu_rtc_end` and before the stop (`rdcu_rst_stop`): where `irq_kept` is set it calls `rdcu_irq_shletgo` (section 14.6), so the lines are masked and their vectors put back before the controllers are stopped, and the stop runs polled.
- **The shell's two stacks' high-water marks** (section 5.12). `rdcu_stk_fill`, from `rdcu_params` before INT 08h is hooked, fills the IRQ stack with `53535353h` (`RDCU_STK_FILL`), and the request stack only below SP, since INIT runs on it (`interrupt`, `rdcudos.asm`): what lies above SP then counts as used. The shell's block gives the request stack's linear address (`st_stacks`, +148 of `st_block`; `stacks_lin` of `struct rdcu_shell`), the IRQ stack after it, each 1,024 bytes; the image's figures write a line with both ("the shell's request stack used ... of 1024 bytes, its IRQ stack used ..."), with or without `/IRQ`.
- **The rest.** `docs/using/dos-driver-switches.md` has the switch's row; `scripts/settings/host-answered.txt` gives `/IRQ` as the source of `RdcUsbUseInterrupts`, and `not-written.txt` lists `/IRQ` as a switch the installer writes only as the user gives it; `irqalter.py` is run by `scripts\build.ps1` and `build.sh` after `irqmodel.c`; `scripts/arrival/dos-ranges.json` has the six edits of `rdcudos.asm` (the bit, the include, the hook at INIT's end, the end given to DOS, `res_end`, `p_irq_lin`).

What was checked of it is in `docs/testing/dos-host-irq-switch.md` (section 14.11).

### 14.10 What was read in QEMU

`docs/testing/dos-host-irq-stage4.md` has the rows and the method (emulator readings, each single), on MS-DOS 6.22 and FreeDOS 1.4 over UHCI, OHCI, EHCI and xHCI. The release image of this branch, `/IRQ` not given: the DOS tool's reading (`toolrun.py --mode main`) with 0 failures on all eight, the log saying that no line is hooked. The test build of section 14.8: on all eight, the controller switched on (`USB_OK`), the DOS tool's reading with 0 failures while it was, the line's request bit read set before the poll path's interrupt entry 200 to 384 times a run and clear after it every time, never set in the reads after the switch off, and no move by the core's watchdog.

### 14.11 What was checked of the switch, and what is still to be read

`docs/testing/dos-host-irq-switch.md`: on the build host, the build of `scripts\build.ps1 -Target src` with the model test, its altered copies (now run by the build) and every other host test, the range and arrival checks, the settings, text and lists checks. **Not read yet in a guest with `/IRQ`:** section 8's readings for stage 4 (the baseline's script with `/IRQ` on MS-DOS 6.22 and FreeDOS 1.4 over UHCI, OHCI, EHCI and xHCI, `info irq` and `info pic`, a restart by Ctrl+Alt+Del with the switch, the stop's ways with `/RTC /IRQ`) are written as jobs for the next guest round. Until they are read nothing of the stub, of the PIC's delivery or of a key's latency with `/IRQ` is known from a guest, and task 1.4 is not ticked.

## 15. Stage 6 - A PCI line shared with a foreign function

Stage 6 uses a level-triggered PCI line shared with a foreign function
under /IRQ. Keep the admission checks for the line, the pin, MSI, IDE and
the saved vector. Admit a shared line only where it was open at the PIC as
found, so that the foreign function has a handler; a shared line masked
as found keeps polling, since unmasking it would hand the foreign
function's interrupts to the BIOS's handler for an unexpected interrupt
and leave the line open at a stop, a restart and Windows' start against
section 5.10. Admit RDC controllers there only if they keep command bit
10 and it was clear as found. Discover foreign functions, including functions left by the
ownership rules, by reading their configuration space. Polling remains
the default.

The resident stub uses the live RDC functions' PCI interrupt-status and
INTx-disable bits to recognize an assertion. Save and restore CF8h and
change only the 16-bit command register when quieting a function. Chain
foreign-only interrupts with the original interrupt frame and no EOI
from RDC. Service RDC claims as in stage 4. A simultaneous foreign
assertion remains level-active and is delivered after the RDC EOI.

The built stage 6 gives up RDC delivery on the line if an RDC assertion
arrives while the request, DOS, allowance or core entry forbids service.
It disables INTx on its live RDC functions, sends a specific EOI and returns.
On a slave IRQ, end the slave input first and then master input 2. A foreign assertion
still present is delivered again by the level-triggered PIC and then
chains. Each handler acknowledges its own delivery, which avoids a
second EOI clearing an unrelated in-service input. An RDC assertion
that the core does not claim also gets a specific EOI and returns,
so a pending assertion can reach the unclaimed bound. On reaching
that bound the image quiets RDC and the stub ends the interrupt.
A watchdog move runs in the worker and owes no EOI. Foreign-only
interrupts do not spend the allowance or advance the bound.

Section 16 replaces the unsafe-assertion give-up with a temporary hold
under `/IRQ` when built. Permanent give-up on that path then follows
expiry or refusal to rearm by every eligible core. The live-delivery
watchdog and unclaimed limit still apply.

Leave the shared PIC line and cascade open on give-up. The worker
logs the request, DOS, allowance or entry refusal that ended delivery
and switches the cores to polling. The shared path uses the core's
polling entry only after that switch. Calling its interrupt entry
from a deferred poll would count as a handler claim. Exclusive
delivery keeps its own cascade restoration obligation if it later
finds the cascade masked and reopens it. The RTC stop does not mask
the cascade after shared slave delivery, including after give-up
and handoff. The shell consults this record only while the IRQ block
is resident. A given-up line remains given up across suspend and
resume. At a stop or restart leave any
activated shared line open and quiet RDC before handing off. Switch
shared controllers to polling before flushing disks. Restore the
saved vector on restart where RDC still owns it. Preserve the exclusive
line behavior. A limit: a driver loaded after this one that hooks the
shared line's vector and does not chain leaves RDC's assertion unserved
behind it; RDC's delivery then depends on the core's watchdog moving
the line to polling.

At the DOS prompt, COMMAND.COM waits for input inside DOS. The
stage 6 guest readings start PEERCTL from AUTOEXEC to avoid the
built behavior above when a USB keystroke arrives during that wait
under `/IRQ`. Task 1.21 adds section 16's bounded hold and a reading
that types at the DOS prompt with the shared line active.

The worker and resident stub quiet all admitted RDC functions when
they give up a shared line, including controllers that refused the
switch to interrupts. The resident block has an admitted-slot bitmap
for each line. The stub uses the switched-on bitmap to identify RDC
assertions. Quieting leaves a function whose configuration space reads
all ones alone, with no PCI Command write or new gate record. A gate
already recorded for that function survives an absent read. In the
built stage 6 a later retake can restore the command bit the host set.
Section 16 specifies which owner's gates retake clears when task 1.21
is built. The worker's quieting
loop skips an all-ones read through the INTx Disable bit test, which
also skips a present function that is already disabled. Reopening
checks for an all-ones read before clearing a gate record.

Planning replaces the admission data if called again before the shell
hooks the vectors. The worker plans during initialization. Suspend and
resume use handoff and retake, which preserve the runtime gate records.

### 15.1 How it is tested

The host model covers admission, the PCI command writes, and the polling
and handoff paths. The shell test exercises assembled stubs with a modeled
PIC, PCI configuration space and a previous handler that acknowledges
its own assertions. The host cases include
specific EOI order, peer redelivery after give-up, give-up causes,
quieting after all switch-on refusals, quieting a refused controller
during resident give-up, absent configuration reads during quieting
and reopening, and an absent first slot followed by a present slot
that asserts and is quieted. The shell model traces the explicit
absent-function branch in ownership and quieting, since the bit tests
would also reject an all-ones read. The altered shell copy removes
that branch. Host cases also cover replacement of an unhooked plan,
later exclusive cascade restoration, and restart with interrupts
enabled on entry. A guest reading pairs a USB controller and PCI
serial device on one line, reads each source alone
and both together, then verifies serial delivery and USB polling after
RDC gives up the line. Read the PIC masks and the assertion before and
after INTx disable. Use the exclusive and polling-only runs as controls.
The active and handoff readings start PEERCTL from AUTOEXEC and send
USB input while it runs. Typing at the DOS prompt is owed in task 1.21.
The [single emulator readings](../testing/dos-host-irq-shared-line.md)
cover the shared-line fixture and handoff on both DOS systems.

### 15.2 Shared IRQ guest fixture

The shared guest leg pins the xHCI function at 00:03.0 and a PCI
16550 at 00:07.0 on the PC machine. Read both pins and interrupt
lines, the PIIX PIRQ route and ELCR before scoring a trial. IRQ 11,
INTA and level triggering are required. The passive case uses a
probe-only build of PEERIRQ.SYS and checks that the polling-only
driver installed no INT 73h stub.

New NASM test assembly, written here for this reading:

- PEERIRQ.SYS validates the PCI serial function, its I/O BAR and
  Command register. It installs a handler at INT 73h, opens IRQ 11
  and the cascade, and enables receive interrupts. It consumes
  incoming bytes and acknowledges its own delivery, slave first.
  It chains with the original frame when the UART has no receive
  cause. Its mailbox gives the installed and saved vectors, the
  I/O base and receive counts.
- PEERCTL.COM uses a foreground mailbox to hold interrupts off briefly
  while awaiting selected PCI assertions. It records Command and
  Status and returns to its idle loop after restoring the flags.
  It also makes the 1605h and 1606h broadcasts and the restart calls
  used by the handoff case. The BIOS restart is observed before the
  shell chains to its predecessor.

AUTOEXEC starts PEERCTL in the active and handoff cases (commit
`5125c60b`), so no USB keystroke is needed at the DOS prompt to
launch it. The rig sends USB input after the foreground fixture
is ready.

The active case reads each source alone and both pending together.
At the IRQ 11 request comparison, a hardware breakpoint lets the
host set the resident request state for one invocation. At IRET,
restore the exact dword before allowing any further guest execution.
Read the gate, PIC masks, serial pending state and eventual RX
completion, then check HID and byte-exact copies in polling. The
handoff case starts from a fresh IRQ state and checks peer delivery
and the masks at release, retake and restart. Preserve a later DOS
vector wrapper when the restart handler no longer owns the IVT slot.
These broadcasts simulate enhanced-mode start and exit.

Use shell-symbol offsets from a NASM listing whose SYS matches the
staged driver byte for byte. The JSON has the staged SYS's SHA-256
under `sha256` and five offsets as integers or 0x-prefixed strings.
Use `irq_blk`, `req_dos` and `pd_phys` as named in the listing.
Use `irq11_req_cmp` for the comparison with `req_dos` after
the ownership test and `irq11_iret` for the IRET in the IRQ 11
stub. The rig checks the staged and live instructions and verifies
the breakpoint addresses and interrupt state. It reads live taken
and chained counts from the shell block and claimed from the
matching IRQ state in the loaded core. Record what the emulator
reports, including when its routing or IRQ reflection prevents a
reading. Run `irqbase.py --selfcheck --nasm EXE` to validate the CLI,
sample symbol JSON and both NASM helpers without a guest.

## 16. Stage 7 - A temporary hold on a shared line (task 1.21)

Under `/IRQ`, keep section 15's admission and ownership tests. When a
live RDC function asserts and the request, DOS, the interrupt allowance
or the core entry prevents service, the stub gates every admitted RDC
function on that line, including one that refused switch-on. Use a
16-bit Command write and verify bit 10 set in its readback before EOI,
preserving CF8h as in section 15. A gate the stub closes for the hold
has HOLD ownership if it had no owner. Record a present, already
disabled function with no owner as HOST. Preserve an existing owner,
including when reapplying a HOST gate. An absent function gets no write.

With interrupts off the stub records the reason, hold count and IRQ0
tick. Send one specific EOI sequence: on a slave line end that input,
read the slave ISR, then end master input 2 if that ISR is empty.
Restore the slave's IRR selection after reading its ISR. On a master
line end that input alone. Publish HELD after the writes, readbacks,
gate records and EOI. The shared input and cascade stay open. A peer-only
delivery chains with its original frame and no RDC EOI, including
while HELD or DOS is busy. If an admitted RDC pin is observed enabled
and asserting while HELD, gate it again and send the specific EOI
without changing the hold count, reason, deadline or allowance.

If a gate write fails verification during the first hold or a renewed
delivery, publish GIVEN UP with a gate-failure marker in the shared
block and chain with the original frame. Use the new block magic UIR5
for this marker. The stub issues no specific EOI on this path and
makes no further gate attempts on this line. Leave the PIC open for
the peer. At the next image entry record polling owed, and at the
next work-context pass make one best-effort quieting pass and switch
the live cores to polling. A stop services that same owed work before
flush. Use permanent give-up also if rollback cannot verify a
re-closed gate. These paths keep successful closures as HOST gates.
A failed PCI gate can leave a level pending until the core is moved
to polling.

The maintainers set the hold bound at 18 IRQ0 ticks from the first
hold, about one second at the BIOS timer rate (roadmap question 1129).
Use the shell's free-running 32-bit IRQ0 counter `st_irq0`, incremented
first in `int08` before chaining, and unsigned elapsed subtraction
across wrap. The BIOS count at `0040:006C` resets at midnight. The hold
uses `st_irq0` with or without the RTC or a time stamp counter.

On every worker entry, including a timer entry from a request loop
and an entry from INT 28h or `poll16`, check each HELD line's age
before checking service permission, the retry throttle or any drain
or rearm. The worker reads HELD and the gate records only under
`cli` and keeps interrupts off through each bounded drain and rearm
step. This serializes the stub's publication, the worker and the
handoff paths on this host. No hold state is carried across steps
without reading it again under `cli`. At age 18 or more, commit GIVEN
UP with the original reason and keep the gates closed. Apply section
15's permanent give-up to gate all admitted RDC functions and move
any remaining live cores to polling at the next work-context pass.
If core entry is unavailable, the pins stay quiet and the first
worker entry that succeeds still checks expiry first. A given-up line
stays given up for the session.

For an unexpired hold, the INT 08h and RTC paths require `dos_safe`.
INT 28h and `poll16` can authorize a synchronous drain and rearm while
InDOS is set, provided no BIOS disk call or critical error is active.
In all cases require `req_dos` and `req_i13` clear, a free image and
IRQ stack, an unspent interrupt allowance (`irq_spent`), and a
successful entry through `do_poll` and `rdcu_timed`. The permission
lasts for that hook call. A request, IRQ or lifecycle call cannot
release a hold. Take a permitted pass without waiting for the normal
100 ms interval if work context is available and no controller work
sequence is parked. The asynchronous stub uses `dos_safe` on the next
RDC assertion.

A hold for the allowance waits for at least one IRQ0 tick after it
starts. For every reason, require at least one `st_irq0` tick of
advance between attempts on the same hold. Record the tick as soon
as a permitted attempt begins and compare by unsigned elapsed
subtraction. INT 28h can run repeatedly in the same tick while
COMMAND.COM waits. Those entries still check age, and only one can
start an attempt in that tick.

With the pins still gated, the worker temporarily selects
`RDCU_IRQ_NONE` on the held line's still-running live cores and polls
them once in the order `RdcuCtlInterrupt`, then `RdcuCtlDeferred`.
The existing HID timer and keyboard queue deliver the resulting input.
The work-context switch lets the poll acknowledge without counting a
handler claim (rdc-usb-core at
`e2e4f52fcf99290d12f3ad2d38a35b806e154bd8`, `src/include/rdcuhost.h`,
`RdcuCtlInterrupt` and `RdcuCtlDelivery`, records 0049 section 5.3
and 0057 step 4b).

Switch delivery back on behind the gates for the cores still eligible
to resume. If every eligible core refuses, apply section 15's
switch-on refusal give-up. If some refuse, return those that switched
on to polling and leave the entire line HELD with all gates in place
and the original deadline. Only when every eligible core has
switched on may the worker consider release. If a function about to
reopen still asserts while gated, return the switched cores to
polling and keep the hold and the original deadline. Each attempt
has one bounded drain and rearm step with no retry loop.

To release, clear Command bit 10 only on present, still-live slots
with HOLD gates whose cores switched back on. Confirm each clear by
reading Command and Interrupt Status. On a failed read or a gate
that remains closed, re-close the gates already opened, return the
switched cores to polling and retain the original deadline. After
a successful release convert any remaining HOLD records to HOST.
This includes watchdog exclusions, absent slots and slots never
rearmed. Publish LIVE before restoring interrupts. An assertion
after clearing a gate, including after the final status read, is
delivered normally once LIVE is published.

Design detail 16.2 bounds repeated recovery. Allow at most seven
releases without an intervening successful RDC interrupt claim.
On the eighth consecutive hold, give up permanently before draining
or rearming. Count hold generations since the last genuine claim
using unsigned subtraction. Peer delivery, polling, passage of time
and stop/start do not reset the count. The 18-IRQ0-tick per-hold
bound of question 1129 still applies. Keep the existing 2,000
unclaimed call limit. Record a watchdog move before rearm, close
that function's gate as HOST and remove it from the rearm set.
If every live core moves, apply permanent watchdog give-up.
Permanent give-up keeps the shared input open, commits the
admitted gate records as HOST, and clears the active set.
Exclusive delivery stays as in section 14.

A stop takes priority over rearm. The image and resident restart
path mark HELD handed over and abandon its deadline. The image
selected polling before flush and stop in the sequence superseded
by section 17. The former restart path restored
the saved vector only while it owns the slot. With the controllers
proven stopped, clear the temporary HOLD gates of the rearm set
before firmware hand-back. Keep other gates as HOST. Treat the stop
as unproven if the host fenced it or kept a controller. Retain a gate
as HOST if it cannot be read or safely cleared.

Before starting controllers on retake, read the hardware Command
register. A previously relinquished gate now found set belongs to
the current host and becomes HOST. Reapply recorded HOST gates and
gate the other present admitted functions temporarily behind HOLD
while controllers start. Preserve Command bit 10 during configuration
restore and start on those shared functions. After start, read and
reconcile Command again. A GIVEN UP line reapplies HOST gates without
rearming. A handed line with the stub still hooked tries switch-on
behind its gates. Before switch-on it drains each restarted controller
once in polling mode where Command still shows its HOLD gate, because
startup can leave a cause pending with delivery disabled. Retake logs
LIVE once, when the line first reaches LIVE after the hand-back,
including after a bounded retry. A partial refusal, pending level or
failed reopen enters HELD as a new generation with a new 18-tick
deadline and uses the normal bounded recovery path. If all eligible
cores refuse, give up immediately.
Leave the shared PIC input and cascade open, including for RTC stop.

New assembly: the shared IRQ stub gates admitted pins, reads Command
back, handles a renewed RDC level without refreshing the hold and
ends PIC service before publishing HELD. The resident restart path
hands HELD over. The existing poll entry checks the request slots,
BIOS disk activity, critical error and IRQ allowance before granting
permission for one hook call.

### 16.1 How it is tested

- Extend `tests/dos-host/irqmodel.c` for all four reasons, peer-only and
  simultaneous assertions, active versus admitted slots, a pre-disabled
  slot, and absent configuration reads. Check gate ownership, write
  width and CF8h restoration, specific EOI order and open PIC masks.
  Run the worker with and without a safe hook, a parked work sequence
  and a spent allowance. Check switch to polling, one interrupt and
  deferred poll in order, then switch-on and conditional reopen, with
  no handler claim. Verify that if either core still has pending status
  after the poll, neither gate opens. Also
  inject an assertion between clearing bit 10 and the final status
  check. Check LIVE, open gates and normal delivery of that level.
  With a persistent level, call INT 28h rapidly and check only one
  attempt in a tick and another after an IRQ0 tick advances. Cover
  tick wrap, age 17, expiry at 18, and an idle-hook release attempt
  after tick 18 with no intervening timer worker entry. The last two
  expiry cases must give up before any drain or release. Cover the
  watchdog and unclaimed bounds, handoff from HELD at APM suspend
  and standby, and RTC stop. On retake check that rearmed HOLD gates reopen,
  HOST gates stay closed and a GIVEN UP line reapplies its gates. Have
  one of two eligible cores refuse rearm and check that both pins
  stay gated, the line stays HELD and the original bound still applies.
- Extend `tests/dos-host/irqshmodel.py` to run the assembled stub for all
  four reasons and check HELD, the reason, timestamp, admitted-slot gating,
  and gate owners, including for a function that refused switch-on.
  Check HELD is published after the gate writes, readbacks, ownership
  records and specific EOI. A pending peer must chain without a second RDC EOI
  or a refresh of the hold, including while `dos_safe` refuses service. Cover pre-disabled and absent slots,
  including an absent first slot, and restart from HELD with the PIC
  inputs open and the existing vector-ownership checks.
- Extend `tests/dos-host/irqalter.py` with copies that give up at first
  refusal, omit an inactive admitted slot on hold, mask the shared
  input or omit its specific EOI, reopen before the drain, put the
  final status check before reopen, re-gate on the final status check,
  reopen a HOST gate, retry in the same IRQ0 tick, skip expiry on an
  idle entry, release after partial switch-on refusal, or let HELD
  survive handoff. Require the corresponding model check to fail and retain
  the stage 6 permanent give-up and exclusive-path checks.
- On MS-DOS 6.22 and FreeDOS 1.4, extend the shared-line fixture in
  `tests/dos-host/irqbase.py` with its IRQ 11 xHCI and PCI serial peer
  (section 15.2). In the prompt leg, AUTOEXEC puts `C:\RDCU` before
  the normal DOS path and leaves COMMAND.COM at the prompt. PEERIRQ
  must have hooked the vector and enabled receive at its UART. With
  the line LIVE and `/IRQ` active, send `p` to the `usb-kbd` with the
  QEMU monitor's `sendkey`. Verify the xHCI cause
  and the keyboard make in RDC's injection trace. Inject serial bytes
  during HELD and again after rearm. Require exactly one new receive
  and the selected byte on each side, open IRQ 11 and cascade, and
  one recovery attempt before LIVE. Send Return. P.BAT on C:\RDCU runs
  PEERCTL. Verify p at the DOS prompt on the screen and the PEERCTL
  segment announcement on port E9h. Keep the typing within two USB keys
  so the seven-release budget holds, and check the hold attempts before
  the trial that requires a subsequent RDC IRQ claim outside the DOS
  idle wait. Read the state at the stub return and worker release.
  Use `--share-case prompt` for this reading.
- On each system run a separate runaway leg on the same fixture.
  Force a persistent unsafe request condition for the hold using the
  fixture's debugger, with timer entry and worker passes still
  possible. Keep the condition through expiry, then restore the exact
  request value. Check that the line stays HELD before the bound,
  becomes GIVEN UP at expiry, and stays gated and polled when a safe
  hook runs again. Verify peer receive throughout and USB input by
  polling after fallback, with no further RDC IRQ claims. Repeat the
  handoff checks starting from HELD with `/RTC`, using the simulated
  Windows broadcasts and restart checks of section 15.2. Use
  `--share-case runaway` with the shell listing's `st_irq0` offset and
  `--share-case handoff` with `/RTC` on the stage 7 build. The fixture
  observes the writes of the held line's state before interrupts return.

### 16.2 Repeated holds and retake checks

The eighth hold without a handler claim gives up permanently. Check
successive holds at different ticks, expiry without another timer
worker entry, and a handler claim resetting the count. Check that a
peer delivery, a poll and elapsed time leave the budget intact. Try an RDC
assertion while HELD and check that the original deadline survives.
Inject a level before reopen, on reopen and after the final sample.
Check hardware gates on watchdog exclusion, a failed reopen after
an earlier gate opened, and a partial retake. Simulate Command
rewrites both between handoff and retake and across controller start.
On the first retake pass, drain a restarted controller once before
switch-on only when its Command register has INTx Disable set,
verifying the HOLD gate. The drain preserves the controller's interrupt mode.
Startup can leave an interrupt pending even with delivery disabled.
If an interrupt is still pending after switch-on, use the bounded
rollback and retry described above. Log delivery when retake reaches
LIVE, including after a retry. Check both cases after a handoff from
HELD with the shared PIC input and cascade open.
Reject a close that leaves Command bit 10 clear or reads all ones
during the first hold and on a renewed delivery. Verify the chain,
the PIC masks, the absence of an RDC EOI and of another stub gate
attempt, and the worker's transition to polling. Use altered copies
for the corresponding failure paths.

## 17. Interrupt start and stop on contract 0.41

INIT yields to the shell after planning, so the shell can install the
wanted stubs before any LINE start. The image masks each exclusive
PIC input and closes each shared controller's PCI gate before starting.
A shared controller whose gate cannot be proved starts polled. The
LINE start and the first switch to NONE run under that containment.
The worker resumes only after the vectors are installed. Its regular
IRQ pass opens delivery after the initial mask proof.
INIT failure checks every connected vector before restoring any of them.
If INIT cannot remove its vectors, it retains the shell and image.

A failed start disconnects its interrupt under the core contract. The host
logs a legacy controller's residual where the core could not establish
source-mask proof. The residual refuses that controller's BIOS hand-back
only.

The stop flushes disks, masks the interrupt line during the work drain,
and asks for NONE after stopping the controller. A live EHCI drain can
reach the core's IAA deadline while delivery is masked. The host retries
an owed mask at each subsequent NONE and each stop request. The worker
also retries about once per BIOS tick through the 2 s retry window.
If proof is still owed at the final retry, the host contains the source
by masking the PIC input or closing the PCI gate. It logs containment
once, answers the stop, and refuses that controller's BIOS hand-back.
A controller fenced with delivery quieted already counts as contained.
A later successful NONE can release it if the stop completed. If a start
is owed, the worker can start a released controller on a subsequent pass.

RDCU_IE_OWED records that the handler is kept while mask proof is owed.
If an owed shared or open exclusive source cannot be served, including when the
image enters and does not claim it, the stub chains without its own EOI.
The stub masks the input at the hold bound using the shell's IRQ0 count.
An exclusive line owed its first mask proof outside a stop is opened for
service. At the 36-tick retry deadline the worker tries NONE once more.
Proof returns the line to HOOKED. Failure contains the source and ends
background retries. Live debt outside a routed line gets a final worker
retry after 2 s. A later stop can still retry a contained source. When handing over a
shared slave input, opening that input does not reopen IRQ2. The cascade
is restored as required by the lines the host still owns.

The poll path calls the core's interrupt entry after a successful
NONE or the core's polled notice, or for a controller started in
NONE. The live handler alone accounts for interrupt claims. The
exclusive PIC input is reopened from the boot loop or an IRQ-safe
hook, since DOS's idle hook can run while InDOS is set. If an exclusive
input stays held in an unsafe hook, the worker switches its controllers
to NONE while the PIC input stays masked. On successful mask proof
the worker leaves the input masked and the controller polled until an
IRQ-safe hook can rearm it. A failed mask follows the existing owed-mask path. This keeps
the watchdog from timing out during an intentional DOS hold and keeps
poll calls out of the live interrupt path. Exercise the startup, stop,
retry and vector orders in the host models, with
altered copies, and read available startup and hand-back cells in QEMU.

### 17.1. Failed INIT, the stop bound and restart

INIT obtains the DOS safety pointer before installing any timer or hardware
IRQ hook, so the flags are available even when INIT retains the shell.
The stop-bound fence quiets delivery at the host
before cutting off DMA. It masks exclusive PIC inputs and closes admitted
shared PCI gates. This path does not enter controller work or change core
delivery.

For a restart, a failed stop retry contains the source immediately.
During the boot wait, the stop checks owed sources only, tries NONE where
the controller work sequence allows it, and contains remaining sources
at the stop bound or immediately for a restart. It clears the request
after answering and leaves healthy controllers running.

Ctrl+Alt+Del consumes Delete while the stop is in progress. At the bound
the shell tries the image's fence and passes Delete to the BIOS for POST.
If the image cannot be entered, the fence logs that DMA was not fenced
and the shell still permits the restart. INT 19h tries the same image
fence on a late stop, masks unproved PIC inputs, restores vectors still
pointing at the driver, and chains to the previous INT 19h handler.
Neither hook reports a successful stop when its wait reaches the bound.
A hardware IRQ admitted by the gate enters only the image's IRQ dispatch.
An owed start waits for the next ordinary image call, beyond the stub's
EOI or chain.

The image logs the controller for an unproved mask or a failed start
residual and includes the IRQ only for routed delivery. It logs a failed
start residual once. The shell can show the pending report during INIT cleanup
or an APM 5307h suspend or standby. Restart hooks and the Windows
broadcast leave it pending and do not call the video BIOS.

Exercise the first retained timer tick, both restart hooks, and the IRQ
entry after a Windows stop refusal in the assembled models. Exercise the
stop fence, the polled residual and a masked live EHCI drain in the C
model. Use altered copies to check the restart and stop paths.

The maintainers approved the wording of the nine screen and log lines of this section and of section 17.1 (the kept handler, the unproven mask, the contained controller, the withheld BIOS hand-back, the kept XMS block, the restart line and the others of that set) and the pool's upper bound of 7104 KB for `/POOL:n`. The lines are no longer drafts; the markers that held them are removed from the source.

## 18. Interrupts by default, and the faster poll taken by itself

Decided by the maintainers for release 1: a controller's interrupt is used by default, as section 5.11 and
question 2 (c) left open; polling stays the fallback. This section replaces the rules of sections 5 and 17 where
they differ.

### 18.1 Why

A program that halts the processor inside DOS (FreeDOS 1.4's `FDAPM APMDOS`, loaded by its own start files)
leaves the timer's poll unmade (InDOS) and lets the idle polls run only as often as the processor wakes. Read on
QEMU: keys lost and stuck, the pointer of a full-screen editor not moving; the same with WINUSB when its interrupts
and its real-time clock polls are both turned off, and not with either on. So a controller needs a source of
wake-ups: its own interrupt, or the real-time clock's. Section 4 measured the prompt without such a program.

### 18.2 The order

1. The controller's interrupt, on a line section 5.4 and section 15 admit.
2. For every started controller that is left without one (no usable line, `/POLL`, a line given up, a switch on
   refused, a controller plugged in later): the faster poll of section 5.2, taken by the driver itself.
3. The polls of INT 08h, INT 28h and INT 16h, always; alone only where the clock may not be taken.

### 18.3 The switches

The image and the shell read two bits: interrupts wanted (`SW_IRQ`; set unless `/POLL` or `RdcUsbUseInterrupts=0`),
and no clock by itself (`SW_NORTC`: `/NORTC`, or `RdcUsbDosRtc=0` written in the settings file). `/RTC`, `/RTC:A`
and `/RTC:C` keep their meaning: the faster poll from the load on, never released by these rules. `/NORTCCHK`
also keeps the driver from taking the clock by itself.

### 18.4 The clock's ownership at run time

The image writes into the shell's block whether the clock is wanted: any started controller is polled, or a line
was held within the last 1.5 seconds (section 18.5). The shell acts on it after each
poll, with interrupts off, INT 70h having been hooked at INIT where the clock may be taken.

- Taken only when register B's periodic, alarm and update interrupts are off and no BIOS wait runs (40:A0h bit 0); else left alone and
  asked again after about a second.
- Released, the chip put back as found (section 5.10), when no started controller is polled any more. Where the
  periodic interrupt was turned off by another meanwhile, nothing is written: the clock is that program's. During a
  BIOS wait only the faster poll stops and the rest is put back after the wait, at the latest before a restart or
  Windows' start. The cascade is not masked again while a line of the second PIC is open, and is then left open:
  with its lines masked it delivers nothing.
- A program that takes the clock while the driver has it keeps it (question 10): an interrupt, or a poll, that finds
  the periodic interrupt off with no BIOS wait running writes nothing and gives the clock up, to be asked for again about a second
  later, as after any refusal. With `/RTC` it is turned on again, as before.
- Windows in 386 enhanced mode: put back at its start; after its end the rules above are applied anew. A rate and masks
  still owed from a BIOS wait are then dropped, not written over what Windows left: with the periodic interrupt off they
  only leave line 8 and the cascade open.
- INT 19h detaches INT 70h only where the vector is still the driver's, as for its other hooks. Read on MS-DOS 6.22
  with its stacks on (restart record, record 0019's readings): DOS's handlers chain to the driver's and the start INT 19h
  makes does not reach DOS; with `STACKS=0,0` it does. FreeDOS 1.4 does not come back from INT 19h even without the
  driver. This stays the documented limit of INT 19h (`dos-driver-limits.md`); INT 70h under DOS's stacks was not read
  after INT 19h.
- A program that takes Delete at INT 15h `4Fh` stops the restart under MS-DOS 6.22 and FreeDOS 1.4 with HIMEMX alone.
  With JEMMEX (FreeDOS's default start menu) the computer restarts all the same from a USB keyboard, and the driver's
  intercept is not reached; the control on the PS/2 keyboard without the driver did not restart but lost the keyboard,
  so it does not compare. Read once each in QEMU; why JEMMEX restarts was not traced.
- Ctrl+Alt+Del seen: the clock put back and no vector unhooked, the controllers stopped and their lines masked by the
  stop as before. Where no restart follows within 18 ticks the controllers start as after a suspend, their lines are
  taken again and the clock by these rules (`/RTC` given by the user is not taken again: question 11). A restart
  rebuilds the vectors at its POST; INT 19h, which does not, puts them back as before and ends the automatic clock.
- It follows the state of the controllers: one stopped for a suspend is not counted as polled.

### 18.5 A held line

An interrupt at an unsafe moment is held as section 5.7 has it, and no longer turns an exclusive line's controllers
to polling. At the next poll from any hook, idle hooks with InDOS set included, the image first serves each live
controller on the line (its interrupt entry, then its deferred run: once over the line's controllers), then reads
each one's PCI interrupt status and the line's request at its PIC (a function before PCI 2.3 keeps no status bit):
the line is opened only when neither shows it asserted, else it stays held for the next poll, and is given up when
services over 18 IRQ0 ticks from the first leave it asserted (one a tick while it does). The request, critical error and allowance gates apply to the release as to the service. rdc-usb-core's
watchdog counts for itself (rdcuhcc.c): the interrupt entry called for a held line is its claim, a held line's
controllers are not passed to it, and a move it has already decided is taken before the line is opened. A storage request's poll opens nothing, as before; the tick's allowance holds as before.

While an exclusive line is held, for whatever reason, each poll path run also calls the interrupt entry of its live
controllers before their deferred run: the causes are acknowledged for the handler that cannot run. Without it the
core's watchdog sees causes pending and no claim, and moves the controller to polling for good (read in a guest: a
copy to a stick while keys were typed).

A hold also makes the next INT 16h poll at once, whatever the tick (that hook otherwise polls once a tick): a program
that waits for a key in a loop that halts, as FDAPM's does, is woken by the interrupt and served at its next call.

A hold also has the clock taken (section 18.4), until 1.5 seconds after the last one. The interrupt alone, its
service left to the next safe poll, lost keys in a guest under FDAPM at 20 characters a second; the clock's
interrupts bring that moment. Every hold counts, whatever its reason.

A shared line keeps section 16's gate at the function and section 16.2's limits (18 IRQ0 ticks, 8 holds without a
handler's claim); its retake is admitted from idle hooks too. A claim made by the service above starts the count of
holds anew, as a claim in the handler does; a retake that fails does not move the deadline.

### 18.6 Both sources together

The interrupt's allowance and the faster poll's are 14 ms a tick each (section 5.9): each is the figure at which no
further call is admitted, not a bound, since a call is charged after it ran. Both run where one controller is polled
and another is not; the log's figures give both.

### 18.7 Memory

The interrupt's part of the resident driver (section 14.9) is kept whenever interrupts are wanted: about 1.6 KB
more of conventional memory than a polled load; the clock's part above is resident in every load. Both ends of the
resident part are read from the build, and the image's size is checked against its next page at each build.

### 18.8 What a release asks

In a guest: keys whole under `FDAPM`, interrupt claims counted by this driver's handler, no controller left polled,
before, during and after Windows 3.0 and 3.1. No machine has run this; all of it is emulator reading.

## How its counts were taken

- WINUSB's line numbers: `git -C <clone> show 931b07f:src/dos/winstor.asm`, `src/dos/platdos.c`, `src/core/usb.c`, `src/core/pci.c`, with a line-numbering reader; the ranges of section 1's second table by reading `scripts/arrival/dos-ranges.json` as it stood at `f1057e7` for every range of `winstor.asm` and `platdos.c` that overlaps the cited lines; the map as it stands now has 1104-1203 and 4316-4322 as class A.
- rdc-usb-core's line numbers: its files at `fdc97bdcba3fe4500d354361dd5d56aad4db9045`; in sections 10.1 and 14, at `7b54ca02d135c7948bfaebc1867ae0c9457986a1`.
- This repository's: `src/dos` at `dev`, commit `003d405`, for sections 1 to 4; this branch for what stages 1 and 2 built.
- The model test's count: its own last line in the build's output.
- The baseline's and stage 2's figures: `docs/testing/dos-host-irq-baseline.md`, `docs/testing/dos-host-faster-poll.md`.
