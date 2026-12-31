# 0066 - A20 at the timer interrupt

Status: written. `src/dos/rdcudos.asm`, `int08`, `a20_tick`, `a20_shut` and `a20_restore`.

## 1. The fault

DOS stopped for good at some starts, right after the driver had loaded, on an
emulator with an xHCI controller and a USB keyboard, HIMEM loaded and its A20
handler the keyboard controller's. The processor was in the BIOS's 32-bit code,
reached from INT 08h, with A20 off.

That BIOS (SeaBIOS) keeps its USB data above 1 MB and polls its USB keyboard at
each timer interrupt. Before its 32-bit code it reads port `92h`: with bit 1 set
it takes A20 to be on and does not write. The BIOS leaves the bit set at the
start. HIMEM closes A20 through the keyboard controller, which does not change
the bit. A timer interrupt in that time runs the 32-bit code with A20 off: each
address with bit 20 set is read 1 MB lower. What lies there decides. With zeros
the poll ends; with other data its event loop can run for ever.

Read with a program that closes A20 as HIMEM does for 20 ticks:

- No driver of this project, free XMS memory as the start left it: it ends.
- The same, free XMS memory filled with 80h: stopped, at the same place.
- This driver with an xHCI controller: stopped. Its memory block lies where the
  BIOS then reads, and holds the pattern of the driver's own test.

The controller's take-over has no part in it, nor has the core.

On a PC whose two gates are joined, A20 is on while either is on, so the state
"bit set and A20 off" does not arise.

## 2. What was considered

- **Clear bit 1 of port `92h` before the BIOS is called,** so that the BIOS opens
  A20 and closes it again. Not taken: the bit then stays clear. When HIMEM opens
  A20 through the keyboard controller later, the BIOS finds the bit clear at the
  next tick, opens A20, and closes it after its poll, although it was on. Read
  with a second program and no driver: A20 on, five ticks, A20 off. With DOS in
  the high memory area that is a stopped PC. Setting the bit again opens A20.
- **Open A20 and leave it on.** That is what `a20_restore` did in this state,
  since it wrote back a byte with bit 1 set. A program that needs A20 off can
  fail.
- **Other contents for the driver's block.** Any program's data can lie there.
- **Not calling the BIOS's timer.** The time of day would lose ticks.

## 3. What is done

`int08` calls `a20_tick` before the older handler. It does nothing in V86 mode
(a memory manager, 386 enhanced mode), where A20 is on by the memory test, where
port `92h` reads FFh, and where bit 1 is clear. Else it writes the byte back with
bit 0 clear, which opens A20. After the older handler `a20_shut` closes it by the
keyboard controller, with the writes HIMEM makes (D1h, DDh, FFh) and port `92h`'s
bit left as it was. It leaves A20 on where the controller's input buffer does not
become empty within 4,000 reads, or within 65,536 after the command, and writes
nothing where A20 is off already. The commands have no answer, so no key is lost.

`a20_restore` goes the same way where it opened A20 with bit 1 set already.

The memory test (`a20_check`, WINUSB's) compares the word at 0000:0500 with
FFFF:0510. Only where the two are the same does it write, the word inverted and
back, with interrupts off. It is safe in HIMEM's own code: it calls nobody.

What stays: a program broken into between a command to the keyboard controller
and that command's data byte (a mouse command, D4h) loses the command, since D1h
takes its place. It takes the state of section 1 at that moment, and HIMEM makes
its own writes with interrupts off. Where the write to port `92h` opens nothing,
the BIOS runs as it did without the driver.
A controller that takes D1h and then nothing for 65,536 reads keeps waiting for
the data byte, and A20 stays on. DDh is the whole output port, as HIMEM had
written it to reach this state. A stack in the first 64 KB above 1 MB reached by
wrapping, with A20 off, moves when A20 opens; `a20_enable` has the same limit.
A resident program that asks HIMEM for A20 inside the older timer handler and
keeps it finds it closed after that tick. `/NOKBC` does not change this: it
stops keys and mouse data, and these three writes are neither.

The driver's state is not used: the answer is a branch, so a timer interrupt
inside the older handler has its own.

## 4. How it is tested

- Host: `tests/dos-host/shellvec.py`, `a20_timer`: the port's bit, A20, a port
  that opens nothing, a keyboard controller that stays busy, V86 mode, a BIOS
  that closes A20; what the BIOS finds, what is left afterwards and every write.
  Altered copies must fail.
- Guest: `tests/dos-host/a20run.py` with `a20off.asm`: A20 closed at each of
  20 ticks with the driver loaded, on each kind of controller, and the ticks that
  left it closed. Where the driver calls DOS from a tick, DOS opens A20 for
  itself through HIMEM, as for any resident program; restarts one after another with the driver's lines read at
  each.
