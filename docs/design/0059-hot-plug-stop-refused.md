# 0059 - The hot-plug button's stop refused

Status: proposed. The core's side is rdc-usb-core's record 0124 (contract
0.50).

## Why

The attention button of a PCI Express or Thunderbolt hot-plug slot made the
driver stop the disks behind it and then answer the stop whatever had
happened: the slot was powered off with a failed flush or a refused removal,
and data not written was lost.

## What the driver does

At a stop the button asked (rdcuusbc.c, hp_stop_one):

1. Every storage device on the controller is asked first
   (rdcu_stor_may_stop: a BIOS disk, the flush of every unit, a write or a
   flush that failed before). Where one cannot be stopped, the stop is
   refused and nothing has changed.
2. Then each is stopped (rdcu_stor_eject_unlisted). One that fails here
   refuses the stop, and the controller is taken out and started again, which
   gives back the units already stopped.
3. Then the controller is stopped and taken out, and the stop answered.

Refused, the core keeps the slot powered and its indicator goes from blinking
to on. A port with several functions is decided once all have answered; a
function stopped before another refused is started again on the core's KEPT
event (rdcuhp.c). Its disks are kept in no list of stopped devices, so they
come back. A device the user stopped with the eject command before the press
stays stopped.

A write or a flush that failed before is told once (design record 0002,
section 4.55): that press is refused, the next one goes through unless the
flush fails again.

## The five seconds

The core asks for the stop five seconds after the press
(TBT_PCIHP_WINDOW_MS). A write cache has that time too to write what it
holds; the five seconds are not to be shortened, and hpmodel holds them.

Read: MS-DOS 6.22 with SMARTDRV 5.01, write caching on for the stick's letter,
three guests on the 0.1.1.0 button (as it was, with /N, and with DOS busy
copying on C:): the 128 KB copied were in the stick's image at the press and
after the power-off. Not read: other disk caches, a cache that holds a write
longer, a real computer. A call into DOS to write first, at the press, was
tried and left out: it gained nothing that was read and could not close open
files.

## Every stop is answered

The reason is "data not written" (the first pass failed), "a disk in use" (a
BIOS disk) or "not stopped" (anything else). "Not stopped" also answers:

- a stop the worker takes up once a suspend or Windows' start has asked for
  the controllers: that stop goes on past a failed flush and takes the disks
  out of service, so none is left to ask;
- a removal that does not end within 30 seconds (routing still owed);
- a stop the worker has not answered within 60 seconds, its queue full all
  that time or the worker held: the queued stop is taken back; if the worker
  had begun it and stops the controller after that, the controller is started
  again;
- a stop while a suspend's hold on a disk still runs (the disk not found
  again, its bound not passed);
- a request open when the hot plug's handle is stopped (Windows' start, a
  restart, the loader's hand-over), before the handle is destroyed.

A card pulled during a request is told gone as before; nothing is refused for
it.

## Limits

- A controller started again after a refusal is started once: where its
  function cannot be read or its start fails, the slot stays on and it stays
  stopped.
- A stop the worker has begun is not broken off at the 60 seconds: a
  removable medium may still be ejected after the slot has been kept on.
- A press within five seconds of a suspend, a hand-over or the start after one
  is refused: the disks may not all be found again.
- The press does not see what is above the driver: open files, and what DOS's
  buffers or a disk cache still hold, are not written and do not refuse. The
  eject tool asks DOS and the cache to write first; the worker cannot call
  DOS. As before this record. In Windows' 386 enhanced mode no press is
  served: the driver gives up the ports' handle at Windows' start, A press latched
  in a port's Slot Status while nothing ran is cleared when the start is asked
  at Windows' end (the handle itself is made again at Windows' start, when
  Windows has not yet taken the computer), so that it is not carried out after
  Windows; the same at the start after a suspend. A card taken out meanwhile
  is seen by Presence Detect.
- Only the functions the driver starts are asked. A disk behind a function it
  leaves off (an NVMe disk, used by the BIOS or another program) is not
  flushed and does not refuse.
- The core tells that a slot stays on only once the slot's indicator command
  has held: while it does not, a controller stopped before the refusal is not
  started again and a later press is not taken.
- The core's limits are in its record 0124, a card exchanged between its last
  look and the write of the power among them.

## A function lost during a request

The core refuses the request and the button takes no power off that card again
(rdc-usb-core record 0124): the indicator stays on, the log says so, and the
card comes out or the computer is restarted first. A stop the core ends while
the worker still has it leaves that controller to be started again when its
answer comes.

## What a refusal does not give back

- A removable medium the drive has already ejected (the second pass, before a
  later unit or function refused) has to be inserted again.
- A controller whose routing restore is still owed at the 30 seconds stays
  stopped until the card is pulled. Only a controller behind Intel's port
  switch has such a restore; a card in a slot has none.
- At the handle's stop the refusal is given in its last call: the indicator
  may be left blinking where that call cannot set it (a press whose five
  seconds had not run out, or ran out in that call, or a command not
  completed).
- A slot without a power indicator shows none.

## What the user sees

The slot stays on and its indicator, where it has one, stops blinking; the log says "dos: pcihp:
stop refused" with the reason, and "dos: pcihp: the slot stays on". Where the
refusal comes before anything is stopped the disks keep their letters; where
a controller is started again its disks come back as after a new start. Nothing is printed on the screen: the driver has no place
to print from at that time. The USB tree shows the devices still there.

## Tests

tests/dos-host/hpmodel.c (the answers, two functions, the bounds, a suspend,
Windows' start, a card pulled) with the altered copies of hpalter.py;
ejmodel.c (the two steps); ctmodel.c (the worker's side).
