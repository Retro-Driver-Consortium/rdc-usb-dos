# DOS host Intel xHCI port routing

Roadmap task 1.5. DOS design records 0002, section 4.47.6, and 0008,
section 3.2. The host readings used core pin
`9c68cc6703351c5ff441a60b318c4f353a262884` (contract 0.39, core design
records 0106 and 0107). The shared IRQ restart readings used core pin
`1c173c31e7c5fee3aa92710a62c7cb8628fa65b7` (contract 0.40, core design
record 0108).

## Host readings

The DOS contract model uses the pinned core's routing helper with fake
PCI configuration mechanism 1. The model drives the core's phase
callbacks at takeover, halt, stop and disappearance. The trace checks
D8h before D0h, the readback of each write, and restoration before
release and BIOS hand-back. It also checks that differing readback
outside the mask fails Apply and rolls back both registers. Startup
tests run the DOS shell and boot loader parsers in a 386 instruction
model. The contract model passed 336 checks under 32-bit GCC and
Open Watcom. The pinned core's own routing helper and xHCI adapter
suites passed, with 2,215 checks reported by the adapter. The shell
model passed five routing option cases and rejected three altered
parsers. The loader model passed 123 cases, including the mixed-case
switch in the startup option word.

The Open Watcom size probe at the new pin measured 434,920 bytes for
the xHCI core and 192 for its controller adapter with the image's
packing. The pool model still fits the default, minimum and maximum
pool sizes with the existing split.

## Shared IRQ restart reading on contract 0.40

The shared xHCI IRQ handoff was read at DOS commit
`c4b41e5f8ec994274fc346c6fc70283a18090da4` with rdc-usb-core at
`1c173c31e7c5fee3aa92710a62c7cb8628fa65b7` (contract 0.40).
`irqbase.py` ran on MS-DOS 6.22 and FreeDOS 1.4 overlays in
QEMU 11.1.0. These are single emulator readings per configuration
per system. Each queue job exited 0, and each reading reported
`exit 0, passed=True`.

| System | Queue job | `handoff` (`/IRQ /RTC`) | `handoff-noroute` (`/IRQ /RTC /NOROUTE`) |
| --- | --- | --- | --- |
| MS-DOS 6.22 | `q-dosnext-f8-irqho-msdos622-r5` | 72 of 72 checks passed | 72 of 72 checks passed |
| FreeDOS 1.4 | `q-dosnext-f8-irqho-fd14-r5` | 72 of 72 checks passed | 72 of 72 checks passed |

| Staged file | SHA-256 |
| --- | --- |
| `RDCUDOS.SYS` | `961f66cbde54188e231ab031861982685034156f7a4b9364b268cbf8893aaccf` |
| `RDCUCORE.BIN` | `b6a9e162e4619396b4094e74a172fc9631b169903e0440efa55f22d5e8605647` |

After 1606h, the serial peer and USB keyboard delivered interrupts
on the retaken IRQ 11. The rig waits for the keyboard to bind again
before sending the post-restart key. It starts PEERCTL from AUTOEXEC,
so these readings leave typing at the DOS prompt to task 1.21.
The emulator's xHCI was 1B36:000D, which is ineligible for Intel
routing.

## Guest readings pending

Run each leg on an MS-DOS 6.22 overlay and a FreeDOS 1.4 overlay. Every
leg needs a matched `RDCUDOS.SYS` and `RDCUCORE.BIN` at the current
core contract,
a `CONFIG.SYS` for its switch set, and the driver log. The Intel legs
need a routing-capable emulator model with separate EHCI and xHCI
functions, configurable D4h/DCh masks and D0h/D8h routes, and an ordered
PCI, controller and firmware trace. Use the `psw.*` core log markers
where emitted.

| Leg | Additional inputs and expected evidence |
| --- | --- |
| Eligible Intel xHCI, default routing | USB device on a switched connector and a baseline that forces both writes. Verified takeover (or absence of the legacy capability) and halt precede the D8h then D0h writes. Each write reads back exactly. Apply precedes reset, Run and xHCI enumeration. |
| Eligible Intel xHCI with `/NOROUTE` | Use the same topology as the default leg. Start and enumeration succeed. The trace has no routing accesses at start, stop, BIOS hand-back or terminal shutdown. |
| Ownership and eligibility | Give the xHCI to DOS and leave the EHCI with `/NOEHCI`. Only the xHCI function's route registers are accessed. Repeat with `/NOXHCI` and with a PCI location exclusion. Neither excluded xHCI is bound or accessed for routing. Repeat with subsystem `104D:90A8` and an ineligible controller ID. Both can start with no routing writes. |
| Stop and BIOS hand-back | Use `RTCSTOP.COM` (or a restart trigger in the rig) and modify unrelated route bits after start. The trace shows halt or a verified fence, restoration of just the saved masked bits in D8h then D0h order if both need writes, and BIOS hand-back. |
| APM stop and fresh start | Use `APMFAKE.SYS` and `APMCALL.COM` and change the route baseline while stopped. The next start takes a fresh snapshot and its stop restores that intervening baseline. Read PCI Command and BAR restoration separately. |
| Failed write or lost function | Use model injection for a short or mismatched D0h write after D8h, and for loss. Verify rollback with start returning IO or retained restoration with BIOS hand-back refused until restoration succeeds. After proof of loss, there are no further routing writes and hand-back is refused. |
| Terminal shutdown with routing active | Trigger a terminal DOS stop and trace a single restoration under halt or fence proof. For the optional core shutdown entry, the rig needs a caller for `RdcuCtlShutdown`. Check that routing is restored once without later route zeroing and check the independent reset policy in the trace. |
| Plain QEMU xHCI regression | Use QEMU's ordinary xHCI and a USB storage image. Check enumeration and DOS file I/O with default routing and `/NOROUTE`. Neither case produces Intel route writes. |

To read the loader option in a guest as well, use a matched
`RDCUBOOT.BIN` and `RDCUCORE.BIN` on a start volume, with
`/NOROUTE` in `RDCUBOOT.CFG` and a bootable USB disk. Match this
option in the DOS shell line if the shell takes over from the loader.
