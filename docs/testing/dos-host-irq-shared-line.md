# DOS host shared PCI interrupt line

Design record 0004, sections 15.1 and 15.2, and roadmap task 1.20.
These are single emulator readings, one of each named reading per system.

## Build and setup

The DOS build is from `c4b41e5f8ec994274fc346c6fc70283a18090da4`,
with rdc-usb-core at `1c173c31e7c5fee3aa92710a62c7cb8628fa65b7`
(host contract 0.40). The staged files had these SHA-256 hashes.

| Product | SHA-256 |
|---|---|
| `RDCUDOS.SYS` | `961f66cbde54188e231ab031861982685034156f7a4b9364b268cbf8893aaccf` |
| `RDCUCORE.BIN` | `b6a9e162e4619396b4094e74a172fc9631b169903e0440efa55f22d5e8605647` |

`tests/dos-host/irqbase.py` ran on QEMU 11.1.0, PC machine, with
qcow2 overlays for MS-DOS 6.22 and FreeDOS 1.4. The shared-line
fixture used QEMU's xHCI controller (PCI `1B36:000D` at `00:03.0`)
and a PCI 16550 serial peer at `00:07.0`. Both functions used INTA on
IRQ 11. The fixture checked PIRQ C routing and level triggering (ELCR
bit 11 set). The exclusive control used xHCI alone.

| System | Interrupt and polling job | Handoff job |
|---|---|---|
| MS-DOS 6.22 | `q-dosnext-f8-irq-msdos622-r5` | `q-dosnext-f8-irqho-msdos622-r5` |
| FreeDOS 1.4 | `q-dosnext-f8-irq-fd14-r5` | `q-dosnext-f8-irqho-fd14-r5` |

All four jobs finished with exit 0. The pass lines below appeared on
both systems. Counts are passed checks over total checks.

| Reading | DOS memory mode | Driver switches | MS-DOS 6.22 | FreeDOS 1.4 | Pass line on both systems |
|---|---|---|---:|---:|---|
| `exclusive` | Raw | `/IRQ` | 11/11 | 11/11 | `Reading exclusive exit 0, passed=True` |
| `poll` | Raw | None | 13/13 | 13/13 | `Reading poll exit 0, passed=True` |
| `shared` | Raw | `/IRQ` | 72/72 | 72/72 | `Reading shared exit 0, passed=True` |
| `shared-vcpi` | VCPI | `/IRQ` | 72/72 | 72/72 | `Reading shared-vcpi exit 0, passed=True` |
| `handoff` | Raw | `/IRQ /RTC` | 72/72 | 72/72 | `Reading handoff exit 0, passed=True` |
| `handoff-noroute` | Raw | `/IRQ /RTC /NOROUTE` | 72/72 | 72/72 | `Reading handoff-noroute exit 0, passed=True` |

## Observations

- In the exclusive control, the PIC counted interrupts, the RDC stub
  took them and the core claimed them during the keyboard workload.
  The line was open at the first prompt and stayed in interrupt mode.
  In the polling control, the passive peer saved the predecessor
  without hooking INT 73h. RDC installed no INT 73h stub and keyboard
  input arrived by polling.
- In both active shared readings, the peer-only assertion chained to
  the serial handler with its byte pending and no RDC claim. The
  USB-only assertion was claimed by RDC at the first return and the
  peer receive count stayed unchanged. With both assertions pending,
  RDC claimed the USB interrupt and returned with the peer byte still
  pending. The PIC delivered the peer next. The peer received exactly
  the expected byte and the line deasserted after service. IRQ 11 and
  the IRQ 2 cascade stayed unmasked.
- With both sources pending and the resident request state forced to
  prevent RDC service, the stub gave up RDC delivery and set xHCI's
  PCI Command INTx Disable bit by its first return. The peer's Command
  register stayed unchanged and both PIC inputs stayed unmasked.
  The peer received its pending byte on the next delivery and another
  byte after fallback, with xHCI still gated. The worker logged the
  give-up and move to polling. USB keyboard input and stick copies
  continued without another RDC claim. Reads from the stick to NUL
  and to the DOS disk and a write back to the stick passed, with the
  two copied files checked for byte equality.
- Both handoff readings used simulated Windows enhanced-mode
  broadcasts. At 1605h the handoff was accepted, xHCI INTx was disabled
  and IRQ 11 and its cascade stayed open. The peer received its byte
  and the BIOS event wait completed with carry clear. After 1606h,
  the log showed the retake and IRQ 11 delivery in order. The serial
  peer still received its byte and USB interrupt service resumed
  after the keyboard was bound again.
- The keyboard restart intercept closed the xHCI gate, respected
  interrupt vector ownership and preserved the peer chain. With both
  PIC inputs still open, the peer received another byte. A fresh DOS
  boot then exercised INT 19h. At the chain to the BIOS, RDC had stopped
  with xHCI gated, both PIC inputs open, the peer chain preserved and
  the preceding peer byte still recorded. The check ended at that
  chain point.

## Limits

For the active shared and handoff cases, AUTOEXEC starts PEERCTL
before the DOS prompt, and the rig sends USB input while PEERCTL is
running. By design (record 0004, section 15), an RDC assertion while
DOS could not be entered at the prompt with the stage 6 driver, so an
RDC assertion there would have ended RDC delivery for the session.
The stage 7 build now holds RDC delivery temporarily in that case
(record 0004, section 16), read below under task 1.21; task 1.20 is ticked on these readings with task 1.21's (D56).
The broadcasts exercised the handoff without a Windows boot. No
real machine was read.

## Task 1.21 readings (stage 7 build)

Single emulator readings of the stage 7 build (record 0004, sections 16
and 16.1) on QEMU 11.1.0, the same fixture as above (xHCI and the PCI
16550 peer on IRQ 11, `/IRQ`, 32 MB), on MS-DOS 6.22 and FreeDOS 1.4.
Jobs `q-dosnext12-s121-runaway-<system>-r1` and
`q-dosnext12-s121-handoff-<system>-r1`.

| Reading | DOS memory mode | Driver switches | MS-DOS 6.22 | FreeDOS 1.4 | Pass line on both systems |
|---|---|---|---:|---:|---|
| `runaway` | Raw | `/IRQ` | 28/28 | 28/28 | `Reading runaway exit 0, passed=True` |
| `handoff` (from HELD) | Raw | `/IRQ /RTC` | 78/78 | 78/78 | `Reading handoff exit 0, passed=True` |

- Runaway: a stub return left RDC delivery HELD with its gate closed
  and the PIC open. A serial byte during the hold reached the peer
  handler while the hold stayed in force. The hold stayed in force
  before IRQ0 age 18 and expired at age 18 with RDC gated and the peer
  open. The exact request was restored, a serial byte after expiry was
  delivered exactly once, and the safe hooks left the line given up,
  gated and polled.
- Handoff from HELD: the 1605h broadcast from HELD, the keyboard
  restart intercept from HELD and INT 19h from HELD each started with a
  clear request, published HELD with the gate closed and the PIC open,
  kept the peer chain and the peer's pending byte, and the INT 19h
  case stopped before the BIOS restart.
- Prompt typing and hold release at the DOS prompt, jobs
  `q-dosnext13-s121-prompt-<system>-r2` (the first attempts failed in
  the rig: the prompt case did not start QEMU's remote debugging stub
  its checks use, so the connection was refused; fixed and rerun).
  Both `prompt` (Raw) and `prompt-vcpi` (VCPI) passed on both systems
  with 37/37 checks and `Reading prompt exit 0, passed=True` and
  `Reading prompt-vcpi exit 0, passed=True`. The USB keyboard's key
  raised xHCI INTx at the DOS prompt; the stub returned with RDC
  delivery HELD, its gate closed and the PIC open; a serial byte
  during the hold reached the peer handler; the worker returned the
  line to LIVE after one recovery attempt without an RDC claim, and a
  serial byte after the rearm was delivered exactly once. Typing at
  the prompt stayed within the budget of seven releases, and the RDC
  claim after leaving the prompt was exact.
