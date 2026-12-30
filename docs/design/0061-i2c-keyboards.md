# 0061 - I2C keyboards in DOS and Windows 1 to 3 (slice S8)

**Status:** design of slice S8 of record 0058, whose section 9 ("An I2C keyboard may be the PC's own") it carries out. Names and user-visible texts are drafts. 386 enhanced mode is record 0060's; what it takes from here is section 9.

**The rule above all** is record 0058's: the PC's own keyboard never dies. An I2C keyboard may be that keyboard, so it holds twice here: a keyboard the firmware types is not disturbed, and one this driver types goes on typing.

Read: rdc-winhid at `c8b4a9f0` (the pin), `src/core/i2chid/dos9x` and `src/core/hid/hidkeyboard.c`; rdc-platform-drivers at `5e165991`, `src/host/9x/dos/winstor.asm` and `src/host/9x/core/evring.c`; this repository's `41213748`.

## 1. What is there

The device code has the whole keyboard already, for Windows 9x: `i2c-kbd.inc` parses the report descriptor, turns reports into whole set 1 key groups (E0 codes, Print Screen, SysRq, Pause and Ctrl+Pause among them), repeats the last key, writes the lock lights and lets every key go when a device leaves. It asks its host for three things: to take a key group, the lights' state, and to know that a keyboard is there. The DOS module is compiled without it. The platform's event ring has a key entry and a service that writes it; the ring's reader in `RDCULAP.BIN` drops such entries.

**A fault found on the way, in S3 as it stands.** The module sets every HID over I2C device up before it knows what it is: power on, RESET, the report descriptor; one that is neither a pad nor a pointer is then sent to SLEEP. A keyboard the firmware types would be reset and switched off by it, without `/I2CKBD` and without anyone having asked. Section 3 closes that.

**What the ACPI tables cannot say.** They name a HID over I2C device (`PNP0C50`), not that it is a keyboard. So "not addressed at all" (record 0058) cannot be kept to the letter where such a device is present and I2C is loaded for a pad: the device has to be asked what it is. Section 3 has the least that does.

## 2. The switch

`/I2CKBD` on `RDCULAP.SYS`'s line: the driver takes an I2C keyboard. Absent: it leaves every one alone. `/I2CKBD:hhhh` is the same with the BIOS's mark, four hexadecimal digits, which Setup writes.

It is not in force, and is said so in one line at the start, where the driver's `/NOKBC` is given (no controller command at all, record 0058, section 6), where port 64h reads FFh (no keyboard controller: section 4), or where the platform driver did not answer (its line is missing or stands below). With `/NOHIDI` the module reads no I2C device.

**The mark of the BIOS.** A 16-bit word, 0 at first; for each byte it is turned left by one bit and the byte is added. The bytes are the eight at `F000:FFF5` (the date); then, where an SMBIOS entry point `_SM_` with a right checksum lies on a paragraph of `F000` and its table lies wholly below 1 MB, the first structure of type 0 (its formatted part and its strings, up to and with the double zero). Where the digits differ from the mark at the start, one line says to run Setup again and the switch stays in force. The code is INIT's and takes no resident memory.

**What Setup does** (slice S4's code; record 0058, section 8, has it whole): where the tables name a HID over I2C device and the part is chosen, `RDCUINS.EXE` asks for the K key of the built-in keyboard and no other. It arrives through `INT 16h` within 15 seconds: the firmware types it, no switch. It does not: `/I2CKBD:hhhh`. In Windows, where a driver may type it, the question is not asked and an existing answer stays. The device header of `RDCULAP.SYS` has one word more, after `peer_block`: the place of the byte that is not 0 where this driver types an I2C keyboard now, which Setup reads so as not to take the driver's typing for the firmware's.

## 3. The device: what is asked, and what is left alone

Changes to the device code, in rdc-winhid under a build option of the DOS module, so that nothing changes for Windows 9x (the pin moves to them):

1. **The module gets the keyboard part.** `HID_I2C_KBD` for the DOS module.
2. **Before power or reset the device is asked what it is.** The HID descriptor and the report descriptor are read, two register reads that change no state of the device. What is neither a pad nor a pointer is left there: no SET_POWER, no RESET, no SLEEP, no input report read. Its controller, path and address are remembered until the next start of the PC. The parser of a pad or pointer is made in this step, so that nothing of it can fail after the RESET.
3. **A device that can send letters is left alone without `/I2CKBD`, pad and all** (key usages 04h to 1Dh in an input item, as an array, a list or bits). A report read by this driver is one the firmware does not get, so a pad on the device of the PC's keyboard cannot be served beside it. Other keys do not matter: most pads with a printed number block have them, and they are ignored as before. A descriptor that is refused, or that the walker cannot read whole, counts as one with letters. **With `/I2CKBD` such a pad works, and its keys too.** The start log names the device ("left alone: it has letter keys"), since its pad seems dead to the user otherwise.
4. **Without the switch a device whose report descriptor cannot be read before its RESET is powered and reset once, and then judged by the same rule** (decided, with its limit below). A pad may sleep at the start and answer nothing; refusing it would lose pads that work today. It gets no SLEEP until it has turned out to be ours, and one that has not is left powered on and not tried again before the PC starts anew. A device that tells another descriptor after its RESET than before is judged once more by the second. A device let go in section 6's case gets no SLEEP either.
5. **One that stops answering is set up again, in place** (record 0058, section 9). With a key held it is read at least every fourth tick of DOS's timer (220 ms), also where its interrupt line is at rest. Three failed reads running let every key go; then, at once and every second until it answers, the device is sent SET_POWER on and RESET, two short transfers, and later polls look for the reset's end, as the device code already does for a reset at run time. Only that end, or a second without it, ends the state: a report does not, since one may have waited in the device from before. Nothing waits: a call into the platform driver's core runs with interrupts off, so the one-second wait of the first set-up must not be made again and again. After it the lights and a pad's modes are written again; a mode the pad refuses is tried once a second, with no further RESET.
6. **After an APM resume** the same set-up is made for the devices; **not for their controller** (limit below): the loader sees the end of a suspend (record 0058, section 9) and counts it in the peer block. A device back in its power-on state may answer every read with "no report", so failed reads alone would not show it.
7. **With `/I2CKBD` no failure is final but the user's let-go** (decided: this keyboard may be the PC's only one). A set-up that fails in any step (the controller does not open, no answer or a blank one to either descriptor, SET_POWER or RESET refused, no memory, no free place among the module's four devices, a report descriptor that is no whole one) is made again about once a second, without end and with no SLEEP. One whose descriptor makes no sense and reads the same nine times running is asked every eight seconds from then on: it may be a device this parser does not know, and it is not reset. Only the first one waits for the RESET's end; every other goes in steps, a few short transfers in a poll, as in point 5. (With no memory left in the module for the device's place in the list, the set-up is made again as the first one, every two seconds.) A RESET is given time: a device that does not answer after it, or with blanks, is asked again every second and gets the next RESET only after five seconds; the same where a device that has typed is set up again. Six seconds after every RESET, the first one too, the lights and a pad's modes are written once more, since a device still at it may have lost them. One at a usual address of a PC without a table of its I2C devices is looked for every two seconds, with no RESET until it has shown a HID descriptor; but only an address that answered when the platform driver looked once, at its controller's start: a keyboard silent in that moment, on such a PC, is not found until the PC starts again (limit, in the platform driver). What has been read and is not ours is left as in point 2. Where a transfer ends by the platform's time-out (20 ms) and not by a refusal, a poll makes at most two such, but where the usual addresses are looked through one for each address; a device that hangs is read once a second and not at every poll, and one that takes its RESET but no read five times a second for the five seconds after it. When the keyboard is let go the device is left without a word more, and so is every device whose set-up has not succeeded by then, a pad too: it may be the keyboard. A pad beside it is tried on in the same way, one that does not tell the end of its RESET as well.

**Limit 1, accepted, without the switch.** Firmware that types a keyboard whose report descriptor cannot be read (three tries) meets one SET_POWER, one RESET and the reads that wait for its end, once in a PC start. A key may be lost then; the keyboard is not switched off. No such device is known.

**A device that is one thing before its RESET and another after it** is judged by the second read, of the length its HID descriptor gave at first; a stop that falls between the RESET and that read puts it to sleep as the pad it was. No such device is known, and reading its HID descriptor once more could upset pads that work.

**Without the switch a bus in use for longer than 0.2 seconds** in the middle of the one try ends it. In use means a transfer the platform driver itself has under way or an address another of its clients holds; a second master on the wires, the firmware with a controller of its own among them, shows as a plain error (lost arbitration, a time-out), which ends the try at once: such a device is left until the PC starts again. **More than sixteen I2C devices left alone** in one PC push the first out of the list. Both accepted.

**A pad after a resume, without the switch,** is read in the poll that sent its RESET, and its modes are written once: nothing of point 7 holds there (decided: without the switch the pads' part stays as it was). A pad that answers "no report" before it begins its RESET, and has no interrupt line or one at which it waits, could take the modes, lose them by the RESET and stay in mouse mode until the next resume or start. Read from the code; that a pad does so is supposed, none is known.

**A pad that hangs for good** is read at every poll, with the switch and without: up to 20 ms each time where a read ends by a time-out. This is older than this slice.

**A keyboard that does not tell the end of its RESET** is taken all the same with `/I2CKBD`; a pad that does not is refused as before without the switch. When such a keyboard is set up again, whatever is down goes up after a second; a key pressed within that second has to be pressed again, and a report older than the RESET that is read only after it counts as a new one.

**A controller the platform has given up.** Its driver marks a controller that cannot be switched off or does not come to rest as unavailable, and only its own next start of that controller (its load, the end of Windows' enhanced mode) ends that. Its interface has no call that starts it again: taking and giving back a reference only counts. So the tries of point 7 go on and all fail until then, and a keyboard behind it is dead as long. It also ends a transfer that failed only where the bus's speed had been changed for it. Both would be small changes in the platform driver; none is made here.

**A controller that loses its registers in an APM suspend** is not set up again: the platform driver has no part in APM under DOS and trusts the address and timing it wrote last. Where the PC's firmware does not put them back, all I2C devices, keyboard and pads, stay dead until the PC starts again; point 6 does not help there. Read from the code, on no PC seen. The cure is a call in the platform driver that starts its controllers again; the loader, which sees the resume, could make it.

**Limit 2.** Not disturbed is the device, not its controller: the platform driver sets the I2C controller itself up (mode, timing, its interrupt mask) as soon as it is loaded for a pad. Whether firmware that types through the same controller goes on is to be read on a PC; the platform's line is then what has to go. Read from the platform's code: it resets the controller's block, sets its remap, the clock counts, the data hold time, the control word, the FIFO marks and an empty interrupt mask, turns PCI decoding on and INTx off, and brings the function to D0. The values found there could be put back when nothing is taken, about forty lines in the platform driver; it does not do so.

## 4. How a key reaches DOS

Module, event ring, `RDCULAP.BIN`, a queue in the shell, the keyboard controller. The last step is `D2h` (write the keyboard's output buffer), as for a USB keyboard (record 0003, section 3): IRQ 1 follows, so `INT 15h AH=4Fh`, the BIOS's buffer and shift flags, Ctrl+Alt+Del, Ctrl+Break, Pause, and programs that take INT 09h and read port 60h all get it as from a keyboard. On a PC without a keyboard controller nothing is typed, as with a USB keyboard there (record 0003, section 5): the switch is not in force.

**The ring entry.** `key` is the set 1 code, the flags say release and E0. Pause is one entry, `key` E11Dh. The module and the image are of one build (record 0058, section 3), so the entry's meaning is theirs. The service that writes it cannot refuse; an entry lost to a full ring is followed by the ring's word that all keys are up. The reader takes keys ahead of pointer entries that wait for their own reader, by a place of its own in the ring, and where waiting pointer entries fill half of the ring it lets them go, with the buttons up.

**The image** (`rdculapy.c`) keeps which keys it has sent down, one bit each:

- a make is dropped whole where it would leave more than 12 bytes waiting in the queue; the user presses again. A release is never dropped: without room it is owed and is given at the first poll that has room. So the release of a key reaches the reader within 14 bytes, under 0.8 seconds where only one byte goes at each tick; several keys let go at once follow one another;
- a release of a key it has not sent down is not sent;
- the ring's word that all keys are up (it overflowed), a lost ring, Windows' start, a restart and the let-go of section 6 release every key that is down. A stand-down of the PS/2 pad does not end the keyboard: the image reads the ring on, for its keys alone, and keeps the lights' state up to date.

**The queue's drain** (`rdculapy.inc`, resident) is one of the keyboard's own. The one of the arrived code stops where another program has IRQ 12, which has nothing to do with keys. A byte is written only where: Windows' enhanced mode does not have the PC, no BIOS pointing call runs (every `C2h` call is counted here, one that the pad's part passes on among them), IRQ 1 is open, both buffers are empty (record 0058, section 6's rule of one pass, `kbk_write`), and:

- **a new key is not begun inside another's.** IRQ 1 is not in service, and the last byte seen by `INT 15h AH=4Fh` was no E0 or E1 whose rest is still to come. The second is given up after three ticks, so that a keyboard which stopped inside a sequence stops nobody.;
- a key already begun goes on as soon as the BIOS has shown its last byte. Only E0h and E1h of this keyboard's own entries begin one (the entry's command says whose a byte is): F13 to F24 and some Japanese and Brazilian keys have releases of E4h and above, and bytes of the PS/2 keyboard put back by the core may be parts;
- **Pause goes only from the timer's burst, and only while the ticks can poll:** DOS is in no call, no call into the core or on the interrupt stack is under way, and no byte has had to be handed to INT 09h (below), where ticks would lie between its bytes. The BIOS waits inside its INT 09h for the key that ends it. While DOS is in a call nothing reads the device then, so no key could end it. Where DOS is in a call as one of its first three bytes is due, what is left of Pause is dropped (at the prompt it does nothing; to stop a listing, Ctrl+S); so is a Pause pressed again while the BIOS waits, and one still waiting as Windows starts. Else the timer polls on, and the key that ends Pause passes, since that BIOS waits after its end of interrupt. The burst below lets a tick within it drain.

It is called from the timer, INT 09h (after the BIOS's handler), INT 16h and after each poll. At a timer tick up to six bytes go, interrupts let in between for IRQ 1, one millisecond at most for each: a program with a handler of its own for INT 09h, and Windows' standard mode, get whole keys in one tick.

**A byte nobody takes.** Where the controller's own interrupt for the keyboard is off, a byte written this way would lie there for good and stop the PC's keyboard with it. One of ours that lies there for two ticks is handed to the live INT 09h by a software interrupt, which reads it as at an IRQ 1. Only where the status shows a byte that is not the pad's, IRQ 1 is open and not requested (a virtual machine held up gives missed ticks before it), and no interrupt of the first controller is in service, since the BIOS's handler ends one. The command byte is not changed.

**Two writers.** Record 0058, section 6 said that the USB driver's two drains are the only writers of keyboard bytes. With this slice there is a third, under the same rule for a pass: command and data with interrupts off, both buffers looked at before. What a third writer adds is a sequence of two bytes cut by another writer's:

- *theirs by ours:* closed by the first condition above, but for a program that has INT 09h for itself and does not ask INT 15h: there a key of ours may fall into theirs, as a USB keyboard's may into the PC's today;
- *ours by the PC's own keyboard:* a byte that waits in the controller may follow our E0h into the buffer before the drain behind the BIOS's handler has written the second. The key is then a wrong one; where that byte is the release of a Shift it is read as part of E0h, and Shift stays down until it is pressed again. It takes a key of each keyboard within the same instant, and no program can keep the controller from it but by holding the keyboard's line for each such key, which is not done. Accepted;
- *ours by theirs:* the built-in driver is loaded first, so on INT 08h and INT 09h its drain, which waits for the input buffer first, runs before the USB driver's and fills the empty buffer with its own second byte. What is left is the USB driver's drain from an interrupt of its controller (`/IRQ`, `/RTC`) in the time the BIOS's handler takes for the first byte, some tenths of a millisecond, with a key of each keyboard pressed at once. The result is a wrong key; where the USB byte is the release of a Shift it is read as part of E0h, and Shift stays down until it is pressed again. Accepted: the way through the USB driver's queue would cost the shell memory, tie the keyboard to a version of that driver, and be needed beside this one all the same, since the built-in driver also runs alone.

**A Pause cut after its first byte** (DOS entered in that moment, or the first one on a PC whose controller interrupt is off) leaves the BIOS a lone E1h, and a BIOS that remembers it loses the next byte. Accepted.

**A key held on two keyboards** is as with the PC's and a USB keyboard: the release of either may release it; when both have let go, no key is down.

## 5. When the keyboard is read

`PLATDRV.SYS` polls the module at a timer tick outside DOS and at INT 28h. A pad needs no more. A keyboard does: DOS does not issue INT 28h while it waits for a key at "Abort, Retry, Fail?" or in a read of `CON` through a handle, and the timer does not poll inside DOS. The PC's only keyboard would be dead there. So with the switch the driver takes INT 16h, as `RDCUDOS.SYS` does (functions 00h, 01h, 10h, 11h; a blocking read becomes a loop of status calls with a halt between): once a tick it calls the platform driver's INT 28h handler, then polls the image. The handler is known where the vector pointed into the platform driver's segment when this driver hooked INT 28h, which Setup's order gives (the platform's line just before ours). Another driver between them: this way is not used, and the start says so in a line. Not while a BIOS disk call runs. A program that takes INT 08h and passes nothing on stops the count of ticks and the polls with it, as it does for a USB keyboard.

`AX=0305h` there gives the repeat's delay and rate to the module, as a USB keyboard follows them (record 0003, section 3.2); until then 500 ms and 30 a second. The poll limits the rate to 18 a second at the timer alone.

The lock lights follow the BIOS's flags at `0040:0017`, which the image writes into the peer block already (`rdch_peer_lock`). Another keyboard's Caps Lock therefore lights this one's too.

## 6. The watch against double typing

A wrong `/I2CKBD` on a PC whose firmware types the keyboard. The resident part keeps the last sixteen bytes `INT 15h AH=4Fh` showed that were not its own: its drain notes the byte it wrote, and the next byte shown that equals it is that one, also where section 4 hands it to INT 09h, and also when a program shows it once more in the same INT 09h; the same byte by an interrupt of its own is another keyboard's. The image compares: a make of its own report and a foreign make of the same key within 250 ms of each other, before or after, repeats left out, are a double. **Two doubles running, with no key of its own in between that had none,** and the driver lets the keyboard go for this start: every key up, section 3's leaving, one line at DOS's next idle call, and, once the releases are out, the byte that says it types (section 2, Setup) is cleared. A user who presses the same key on two keyboards within a quarter of a second, twice running and nothing else between, is taken for it too; the line says what to do.

Not seen: firmware that reads the device in competition, so that each report reaches one of the two readers. The user finds keys missing; without the switch they are back.

## 7. Stops

| Stop | Keys |
|---|---|
| Windows' enhanced mode is about to start and nothing there would type the keyboard | the start is refused with a line, in text mode: `RDCULAP.386` of this build does not type it (`KY_VXD`), or it is not there or not wanted (`/NOVXD`). Not where a letter, a digit, Enter, Space or Esc of another keyboard has gone down since this driver started (an answer of the port's, and a laptop's keys for sound, light or power, show no keyboard to type on), not where the keyboard was let go, and not for Windows 95 and later, which have drivers of their own |
| Windows' enhanced mode starts (1605h) | released into the queue and drained once the start is accepted, a quarter of a second at most; if bytes are left then (IRQ 1 closed, a controller that does not answer, more releases than the queue holds) they are dropped and the BIOS's Shift, Ctrl and Alt flags are cleared, so that none stays down for Windows. If all have gone the flags stay as they are: another keyboard's Shift may be held |
| Windows' standard mode, real mode | nothing stops: the ticks go on, IRQ 1 is Windows' |
| Ctrl+Alt+Del | the BIOS restarts and clears its flags; nothing is sent after it |
| INT 19h | the BIOS keeps its flags, and a Shift among them would have the next system skip CONFIG.SYS: those of this keyboard's keys that are down, or whose release still waits, are cleared, what waits is dropped, the rest of a key begun with it, another keyboard's flags stay |
| APM suspend | a key held into it is let go and the device set up again after the resume (section 3); a suspend no program reports is not seen |
| the device gone, its controller, or the platform driver | let go by the device code, or by the image where the ring is lost |

## 8. Memory

The resident part of this slice is last in the driver's memory, behind the serial touch screen's (record 0062). Without the switch DOS gets it back. What calls it is **filled in by INIT with the switch only**: seven places of three bytes for a call, one of two for a jump, a jump two bytes longer than before, and a row of the vectors' table, all empty as assembled. So without the switch nothing in memory names the part, and the driver is 32 bytes larger than before, two of which are the switch's state and the count of resumes the pads use too. With the switch it is 1,534 bytes larger than before, and 930 more for the serial screen's part, which then lies below it whether used or not: the code is assembled for its place. The larger of the two is last, so that a PC with a serial screen alone does not pay for it. The module and the image grow in extended memory; the module's budget is 96 KB with both slices, in a window of 1 MB (record 0058, section 4).

## 9. What the enhanced mode driver takes from here

`CB_FLAGS` byte 3, bit 08h (`CBF_I2CKBD`): the switch is in force and the keyboard has not been let go. The VxD serves an I2C keyboard only with it; without it section 3's rules hold there too (the same option of the device code). Its keys go through VKD, by record 0060.

## 10. Tests

Host, each rule with an altered copy that must fail:

- `tests/builtin-i2c/keys.c`: the image's file behind the ring's reader and the platform's ring;
- `tests/builtin-i2c/modkeys.c`: the module's side, keys, lights and the repeat's setting;
- `tests/builtin-dos/keys.py`: the start with its refusals and the BIOS's mark; the resident part, assembled as it ships, on the interpreter: the empty places, each condition of the drain, a prefix, Pause, the byte nobody takes, the INT 16h loop, the double log, the flush before Windows;
- rdc-winhid's `src/core/i2chid/dos9x/test/askfirst.sh` and `modkbd.sh`: what a device sees before it is known, with and without the switch, loss and return, a resume, the let-go.

Guest (emulator, an I2C keyboard model): section 11.

## 11. Measured

Sizes, bytes: resident end 20,241 before this slice, 20,273 without the switch, 21,775 with it; together with the touch screens of record 0062 20,536 with neither switch, 21,466 with `/SERIAL`, 22,968 with `/I2CKBD`. `RDCULAPI.MOD` is 86,773 bytes as an image with both.

In the emulator, one run each, the I2C keyboard being a model of our own:

| Row | Seen |
|---|---|
| typing: Shift, Caps Lock and its light, Left and Delete, the PS/2 keyboard beside it | MS-DOS 6.22 alone, beside `RDCUDOS.SYS`, with a memory manager and upper memory, beside a mouse driver; FreeDOS 1.4; with `/NOPS2` |
| a USB keyboard beside it | both type; Shift on one, the letter on the other; no key repeats on after both have let go; Ctrl+Alt+Del from the USB keyboard; low and high |
| Ctrl+Alt+Del from the I2C keyboard | the PC starts again and the keyboard types; low and high |
| a program with INT 09h of its own that reads port 60h | plain keys, Up, Ctrl+F1, Print Screen and Pause, every byte in order |
| "Abort, Retry, Fail?" and a read of `CON` by handle | answered from the I2C keyboard; low, high, beside `RDCUDOS.SYS` |
| a keyboard that answers nothing while DOS starts, and later does | taken within a second of its first answer, types, the PS/2 keyboard works all the time; low, high, beside `RDCUDOS.SYS` |
| a program that shows each byte twice through INT 15h, function 4Fh | the keyboard types on and is not let go |
| a held key | it repeats and stops at the release; when the device goes silent the repeat ends and Shift goes up; when it answers again it is set up again within a second |
| the firmware types it too (keys injected) | two keys are doubled, then the line is said and the device is left: no report read, not switched off, the PS/2 keyboard types |
| with `/SERIAL` too, its port there and no screen on it | both parts in memory, the keyboard types, alone and beside `RDCUDOS.SYS` |
| without the switch; with `/NOKBC` | no power command, no RESET, no report read |
| Windows 3.1 and 3.0 in standard mode | Notepad's text, its menus, and the way out are typed; it types on in DOS |
| Windows 3.1 in 386 enhanced mode, started with Shift held on the I2C keyboard | Shift is not down in Windows; after Windows the I2C keyboard types in DOS. **In enhanced mode itself it does not type with this slice alone:** that is record 0060's |
| Windows 3.1 in 386 enhanced mode, asked for from the I2C keyboard alone | refused with the line, and DOS goes on typing; after a key of the PS/2 keyboard it starts |

Not seen in a run: Pause stopping a program (the key's bytes arrive in order; the emulator's BIOS has no pause state, for the PS/2 keyboard's Pause neither), APM suspend and resume (host test only), a real PC, firmware that types through the same controller.


## 12. Drafts

Every text is a draft for the maintainers:

- "RDCULAP: the built-in keyboard is typed by the PC itself and is left to it. Take /I2CKBD out of CONFIG.SYS."
- "RDCULAP: the BIOS of this PC has changed. Run Setup again to test the built-in keyboard."
- "RDCULAP: put PLATDRV.SYS directly above RDCULAP.SYS in CONFIG.SYS, or the built-in keyboard does not answer at some of DOS's questions."
- in the log of the start: "RDCULAPI: I2C device left alone: it has letter keys; /I2CKBD takes it"
- "RDCULAP: /I2CKBD is not used: this PC has no keyboard controller."
- "RDCULAP: /I2CKBD is not used together with /NOKBC."
- "RDCULAP: the built-in keyboard would not type in 386 enhanced mode. Start Windows with WIN /S, or press a key on another keyboard first."
- "RDCULAP: /I2CKBD is not used: put PLATDRV.SYS above RDCULAP.SYS in CONFIG.SYS."
