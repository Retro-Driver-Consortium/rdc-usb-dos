# 0015 - A byte of a PS/2 mouse or touchpad read away while a USB keyboard types

**State:** changed (design record 0003, section 6.10), held by a host test with altered copies; open until it is read on a machine with a PS/2 touchpad and a USB keyboard. WINUSB's lines as they arrived, unchanged in WINUSB 1.4-pre. Found by reading the code after `https://github.com/ages2001/WINUSB/issues/8` (an HP Mini 5103's touchpad and keyboard); whether that report's fault is this one is not known, and WINUSB 1.4-pre's fix for it is in its PS/2 touchpad code, which is not here (D4).

## What the code did

`kq_drain` (`src/dos/rdcukq.c`) sends a USB keyboard's bytes through the keyboard controller. Where a byte of the auxiliary device waits in the controller, it times it, and after 300 ms reads it away as one nobody reads. Four things made it take a byte the PC was about to read:

- The time was not dropped when the queue emptied. A byte seen waiting at one key press, and read by the PC at once, left its time behind; the next key press, minutes later, that met a byte waiting found 300 ms long past and read that byte away at the first look.
- Nor was it dropped when the shell's own drain sent a byte between two looks, which it does only with the controller free.
- A look cannot tell a byte nobody reads from one that IRQ 12 is about to fetch: the image runs with interrupts off, from the timer's interrupt, and while a PS/2 device moves, a byte can wait at each look.
- The stamp was the clock's reading with its low bit set (`| 1`, apparently to keep a time of 0 from meaning not timed; inferred from the sentinel check). At an even millisecond that put the stamp one millisecond ahead of the clock, and a second look in the same millisecond took the wait as 4,294,967,295 ms (the difference of unsigned numbers) and read the byte away at once. Read in the source and by the host test's model, not seen in QEMU.

One byte lost, the packets of three or four bytes are read one byte out of step until the mouse driver notices: the pointer jumps and the buttons do not work. With no USB keyboard in use the queue is empty and nothing is read; with `/NOKBC` or `/NOHID` nothing is queued at all. A USB mouse whose packets go through the keyboard controller (a DOS mouse driver loaded before `RDCUDOS.SYS`) uses the same queue.

## On what

Read in the source, not seen on a machine or in QEMU.

## What would close it

The host test is `tests/dos-host/kqmodel.c`, with `kqalter.py`'s twelve altered copies. On a machine: a PS/2 touchpad or mouse moved without pause while keys are typed on a USB keyboard, CuteMouse loaded, for some minutes, with the build before as the measure.
