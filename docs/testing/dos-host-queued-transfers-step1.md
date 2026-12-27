# DOS host queued transfers, task 1.19 step 1

Source and document reading of rdc-usb-dos at
`6272994891621e7d31912fba66c8c84f6f865926` and its rdc-usb-core pin
`9c407d0c776d7a483cfdfa2f4e32b4aed5f8dd01` (contract 0.41,
`src/dos/core.commit`). Core paths below refer to that pin. Read design
record 0045, sections 5 and 6, and
[the WINUSB parity record](winusb-feature-parity.md), section 1.1 for the
comparison and section 7 for the form of a request to another core.
This step made no build, controller or guest runs.

## A second bulk or interrupt transfer on the same pipe

The core contract says, at `src/include/rdcuhost.h:2325-2330`:

> Queues a transfer (the transfer description above). RDCU_OK: accepted,
> its callback runs exactly once, or it is told kept once
> (RdcuSvcXferKept), never both. Any other status: refused, no callback;
> after admission is closed (stop order, step 1) RDCU_E_REFUSED.
> Context: deferred, work, request (0.18); lock not held. Never waits.

The depth rule is under the device limits at
`src/include/rdcuhost.h:804-805`: "QueueOk RDCU_FALSE: a pipe takes one
transfer at a time and a second submit is refused RDCU_E_BUSY."
The contract gives no fixed depth for QueueOk true.

`RdcuXferSubmit` dispatches through the controller table
(`src/common/rdcufront.c:164-167`). The UHCI, OHCI and EHCI tables name
`UsbDlXferSubmit` (`src/uhci/hcuhci.c:2265`,
`src/ohci/hcohci.c:2774`, `src/ehci/hcehci.c:4481`). These controllers
zero their state at creation and leave QueueOk clear
(`src/uhci/hcuhci.c:1971`, `src/ohci/hcohci.c:2497`,
`src/ehci/hcehci.c:4073`; `src/common/rdcudev.c:1379-1381` reports
the capability). On normal admission, `UsbDlAdmit` returns
`USB_ERR_BUSY` for a second data transfer when `Cur` or `HeldHead`
is set and QueueOk is clear (`src/common/rdcudev.c:202-225`).
`UsbSubmit` returns that status before admitting the request
(`src/common/usbxfer.c:988-1004`). The contract wrapper returns
`RDCU_E_BUSY` (`src/common/rdcudev.c:1130-1155`,
`src/common/rdcuctl.c:1025-1030`). This is the normal bulk and interrupt
path with the cancel gate open. The shared layer has separate rules for
control, isochronous transfers and requests held during cancellation.

| Controller | Normal depth on one bulk or interrupt pipe | Controller code |
|---|---|---|
| UHCI | One. Second refused. | `UhciSubmit` fills the pipe's TDs starting at index zero (`src/uhci/hcuhci.c:1140-1176`). |
| OHCI | One. Second refused. | `OhciSubmit` hands the request to `QueueTds` on the pipe's ED (`src/ohci/hcohci.c:1606-1622`). |
| EHCI | One. Second refused. | `EhciSubmit` also has its own guard before touching the pipe's qTDs: `if (q->Qh[6] & TOK_ACTIVE) { return USB_ERR_BUSY; }` (`src/ehci/hcehci.c:2374-2392`). The shared admission rule ordinarily refuses the second request before it reaches this guard. |
| xHCI | More than one. Second accepted on an open pipe with resources available. | Reports QueueOk true (`src/xhci/xhci_adapt_dev.c:410-414`). Submit links each accepted request into Outstanding and returns OK (`src/xhci/xhci_adapt.c:630-672`). Placement claims a free transfer record or appends to the waiting list (`src/xhci/xhci_adapt.c:546-563`, `src/xhci/xhci_xferio.c:640-672`). Accepted depth can therefore exceed the number of active hardware records. |

## Interrupt moderation

The WINUSB values below come from the newer-release comparison in the DOS
parity record, section 1.1. The pin's
`docs/legal-provenance.md`, row W3, independently records those values
for WINUSB 1.4-pre and gives the source ranges in its `src/core/ehci.c`
and `src/core/xhci.c`. This reading verified the pin's programming in
source and used those records for the WINUSB side.

| Controller | Pinned programming |
|---|---|
| xHCI | 4,000 units of 250 ns, or 1 ms, versus the newer WINUSB release's 160 units, or 40 microseconds. The constants and units are at `src/xhci/xhci.h:667-694`. The contract adapter supplies failure status and a zero request (`src/xhci/xhci_adapt_off.c:302-303`), so the selector takes the default. Interrupter 0 receives that value in IMOD and the core reads it back (`src/xhci/xhci_init.c:1371-1417`). The selector can take 160 when supplied a valid override, and the restore path writes the saved value (`src/xhci/xhci_init.c:3781-3788`). |
| EHCI | One microframe (125 microseconds), the same as the newer WINUSB release. `CMD_ITC_1UF` is `0x00010000` (`src/ehci/hcehci.c:48`). The core sets it in USBCMD at start and at resume (`src/ehci/hcehci.c:1336-1337, 3515`). |
| UHCI | No controller moderation interval is programmed. The core sets interrupt-on-completion in the TD and programs the cause enables in USBINTR (`src/uhci/hcuhci.c:1189-1193, 1819-1820`). |
| OHCI | No controller moderation interval is programmed. General TDs use DelayInterrupt 0, with done-queue writeback at the next frame (`src/ohci/hcohci.c:1451-1461)). The interrupt-enable write selects causes (`src/ohci/hcohci.c:2357`). |

## DOS read-ahead and DMA buffers

`RDCUXFER /QUEUE` submits READQ with a length and no user buffer
(`src/dostools/rdcuxfr.c:339`). The API sends the request to the generic
transfer layer (`src/common/rdcuapi.c:521-529`). That layer allocates in
the separate DMA bounce pool (`src/common/rdcuxfer.c:309-344, 586-643`,
`src/dos/rdcuapid.c:188-189`; record 0045, section 5.1), and copies the
result to the caller at POLL (`src/common/rdcuxfer.c:739-745`). The worker
passes the bounce address, DMA base and length to its submit operation
(`src/common/rdcuxfer.c:1060-1076`). READQ can hold up to eight
uncollected tickets per open. With QueueOk clear, the worker sends one
transfer at a time. With QueueOk set, it can send several and retry a
refused BUSY request. BENCH uses the same submit operation and reports
peak accepted depth (`src/common/rdcuxfer.c:489-495, 607-609,
1064-1074, 1087, 1128`; record 0045, sections 5.3 and 6).

`xfd_submit` sets DevAddr and, for nonempty data within SgMax on EHCI
and xHCI, also sets Pages and PageCount. It fills the list with 4 KiB
DMA addresses from the bounce allocation, then calls `RdcuXferSubmit`
(`src/dos/rdcuxfd.c:34-46, 173-193, 206-214`). The caller's pages are
never given to the controller. EHCI takes Pages through
`src/common/rdcudev.c:1097-1104` and resolves the qTD buffer pointers
through `UsbXferPhys` (`src/common/usbxfer.c:126-149`,
`src/ehci/hcehci.c:2335-2344`). xHCI builds its scatter/gather
description with `XhciPagesToSg` (`src/xhci/xhci_xferio.c:679-720`).
UHCI and OHCI have SgMax zero and use the contiguous DMA address
(`src/include/rdcuhost.h:800-803`, `src/uhci/hcuhci.c:1173`,
`src/ohci/hcohci.c:1547-1560`). The DOS path also uses that form if a
transfer exceeds the page-list limit. This is controller-facing page-list
support on EHCI and xHCI, with a contiguous bounce buffer behind each list.

## Throughput evidence

[The generic-transfer reading](dos-host-generic-transfers.md), "Emulator
readings", reports single polling runs with controller interrupts off.
For 200 transfers of 1,024 bytes it records about 25 s on UHCI, 22 s on
OHCI and EHCI, and on xHCI about 21 s at depth 1 and 2.7 s at depth 8.
The record attributes the elapsed times to emulator frame pacing and
draws no driver throughput figure. Its later "Interface 0.9 as the
default build" section names this core pin and reports pass totals,
without new BENCH timings. The parity record gives no comparable WINUSB
BENCH figures. A throughput gap against the newer release cannot be
quantified, and these polling times give no evidence for changing IMOD.

## Request to rdc-usb-core

Please let an open UHCI, OHCI or EHCI bulk or interrupt pipe accept and
schedule several transfers in order while an earlier transfer is still
active. Report that support through the existing QueueOk field. In the
contract, state that a queue-capable data pipe can accept a second
request while its first is active when space is available. Use
RDCU_E_BUSY for an unaccepted request when the queue is full, with no
callback. Preserve the single-transfer case when QueueOk is false.
Each accepted transfer gets exactly one callback or one kept notice.
Keep per-transfer cancellation and correct ordering, short-packet, halt
and stop handling when several requests are pending. Exercise bulk and
interrupt submission while the first request is active, including the
active EHCI queue head, and cover queue backpressure, a short packet,
single cancellation, STALL and stop on each changed controller.

- xHCI queueing. No change needed. The pin already accepts several
  outstanding requests per pipe.
- Page lists. No change needed for this DOS path. EHCI and xHCI already
  take the bounce pages through the contract, and the UHCI and OHCI
  paths have contiguous DMA buffers. The readings give no reason to add
  page-list support to those two paths.
- Moderation. No change needed on current evidence. EHCI already matches,
  and UHCI and OHCI program no comparable interval. For xHCI the
  1 ms versus 40 microseconds difference is real. DOS can use controller
  interrupts with /IRQ (`src/dos/rdcuhcc.c:321-324, 785-794`), but
  the available BENCH readings use polling. They cannot establish a need
  for a different DOS interval or for a contract input to select it.

What remains in task 1.19 is to carry the changed core through the DOS
contract path and exercise it with a host case. The case should check
that READQ and BENCH reach a core-accepted depth above one on the changed
controllers and that DOS preserves FIFO collection and retries only
unaccepted submissions.
