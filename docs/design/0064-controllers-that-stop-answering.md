# 0064 - A controller that stops answering, or does not stop, is cut off from memory

Status: written. No text on the screen: the lines are in the log alone. It
adds to what design record 0002, sections 4.13 and 4.15, say of bus mastering at a stop.

## 1. Why

A USB controller reads and writes the computer's memory by itself (bus
mastering). A driver that gives that memory back, or leaves, while the
controller can still write there risks what is put there next. Two cases left
it on:

1. **A controller that stops answering.** The UHCI, OHCI and EHCI cores call a
   controller gone when its status register reads all ones, keep its memory and
   touch it no more. RdcuSvcBusMasterOff took the word "gone" for a controller
   pulled out with its dock and wrote nothing. In enhanced mode only
   controllers of a dock, or ones whose place in configuration space was empty,
   were handled; one built in was left as it was. The xHCI core declares such a
   controller failed and tries to recover it, and nothing followed when that
   did not succeed.
2. **A controller whose halt was not proven.** At a stop or a failed start the
   driver kept the memory, but cleared bus mastering only where the interrupt
   mask was not proven either.

## 2. What the driver does

"Gone" now has two sources that are kept apart. *Pulled*: the hot plug says
that the function left (RdcuHost.pulled). Its place may by then be another
function's, so nothing is written. *Silent*: the core's word, from registers.
The place in configuration space is read, and where the same vendor and device
identifier still answers, Bus Master Enable is cleared and read back, up to
three times. A place that reads all ones may do so for a moment only: it counts
as cut off once it answers with the bit clear, and is looked at again until then.

DOS (rdcuhcc.c, watch_dead; from the poll of each started controller, so at the
prompt, in programs and in Windows' standard mode alike):

| State | When |
|---|---|
| The core calls it gone | At the next poll |
| Its memory is kept because a halt was not proven (xHCI: and the core's last write of the Command register turned bus mastering off, or its first register reads all ones; it keeps its memory for one page of a controller that runs on, too) | At the next poll |
| Failed, and its first register reads all ones | After 5 s of that. The xHCI core's tries to recover it wait up to 1 s each and need the bit set |

A stop with an unproven halt, a stop whose work entry does not end, and a failed
start with an unproven halt clear it at once; where that does not take, the poll
tries again although the controller no longer runs. A driver that goes because no
controller started tries for 20 ms before it goes. From then on, until it
starts again, no write of its core turns the bit on: the xHCI core's recovery
would. A controller that starts again
gets bus mastering back by its start, as each start does.

Enhanced mode (rdcuvstp.c, rdcu_stop_watch): a controller whose core calls it
gone, of a dock or of the computer itself, is taken out alone, as a dock's lost
one is: its access to memory ends first and is read back, then it is stopped as
gone and its memory kept. The disks on the other controllers go on. Only where
its access cannot be ended does the driver stop USB as a whole, as before for a
controller that failed. An xHCI controller of the computer that fails still
stops USB as a whole: its core has then tried to recover it. One whose core keeps
its memory after a write that turned bus mastering off counts as failed.

## 3. Limits

- Clearing the bit is a request to the function. One that keeps it set is
  tried again at each poll and named once in the log ("NOT cut off from
  memory"). The driver has no other means, and the caller is answered all the
  same, so that a program or a restart does not wait for ever. The memory stays
  kept in every such case.
- A device on such a controller answers "not ready" as after a removal.
- A place that answers nothing in two looks 2 ms apart is taken as empty where
  the core asks whether its transfers' memory may be used again. A controller
  that comes back later with the bit set is found by the poll, but that memory
  may be in use by then. In enhanced mode such a controller is taken out and not looked at again.
- A controller that answers with other wrong values than all ones is not
  recognised here.

## 4. Tests

ctmodel.c runs each type through registers of all ones, a halt that is not
proven and a bit that does not clear, once and three times, and a place taken by
another function; ctalter.py's altered copies each fail. stopmod.c has the
enhanced mode's two cases (core-gone, dock-core-gone) with their altered copies.

Guest rows: a controller of each type whose registers read all ones, at the
prompt, in standard mode and in enhanced mode; a stop whose halt is not proven.
