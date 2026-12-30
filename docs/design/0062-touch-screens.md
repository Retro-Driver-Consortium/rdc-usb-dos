# 0062 - Touch screens, I2C and serial, on DOS and Windows 3.x, and their calibration

**Status:** built: T1, T2 and T3. The design was agreed by an independent review with the changes written in; what the build changed is in sections 3, 4, 5 and 8. Slice S9 of design record 0058, whose rules hold here (the PC's own keyboard in every failure, sections 6 and 9; no C runtime in a driver). Task 17.4. All names and user-visible texts are drafts.

Read: this repository at `41213748f`; rdc-winhid at its pin `c8b4a9f0` (`src/core/touch`, `src/core/calib`, `src/core/i2chid/dos9x`), and its unmerged branches at `1a382c68`, `f00678f4` and `b06d7e0a` with their records 0038, 0042 and 0044.

## 1. The parts

Each merges and is useful alone.

| Part | What | Where the code goes |
|---|---|---|
| T1 | I2C touch screens and pens in DOS and Windows 3.x real and standard mode: position, tap, drag, hold, two fingers | `RDCULAPI.MOD` |
| T2 | Calibration: `RDCULAPC.EXE`, the file `RDCULAP.INI`, a fit put in force at once and at each start | the program, the module, the loader's INIT |
| T3 | Serial touch screens, with T2's calibration | `RDCULAP.SYS` and `RDCULAP.BIN` |

**Not in this slice:** a touch screen in 386 enhanced mode. An I2C screen there is slice S6's (section 7 says what it finds). A serial screen there needs the port taken through Windows' own arbitration in `RDCULAP.386` (rdc-winhid's `src/vxd/ser386*` at `b06d7e0a`, about 1,300 lines, never run in a guest): it is proposed for a later version. Until then the port is given back when enhanced mode starts, and the screen does nothing there.

## 2. What is there today

The module's build answers "no touch engine" (`TouchHostEnabled` in `rdculapic.c`), so a digitizer goes through the plain pointer code: the touch is the left button at once, nothing gives a right click, a second finger is ignored. The position is absolute from the module to the end: the event ring, `pointer_absolute` in `RDCULAP.BIN`, a report of record 0049 with its absolute bit, `RDCUDOS.SYS`'s mailbox (`mb_absx`, `mb_absy`), and there INT 33h or `RDCUMOUS.DRV`. A client of the BIOS's pointing calls gets the change of position as motion, 64 units a count, as a USB touch screen's.

## 3. T1: the same gestures as a USB touch screen

`RDCUDOS.SYS`'s HID core gives a USB touch screen a tap as a left click when the finger lifts, a finger that moves as a drag, and a finger held still for 0.9 seconds as a right click. rdc-winhid's touch engine (`src/core/touch`: `twgest.c`, `twhid.c`, `twcfg.c`, `touchhost.c`) has the same three, with the same 900 ms, and is what rdc-winhid uses for the same I2C screens on Windows. The module links it from the pin. The path behind it is the one there is; nothing in `RDCULAP.BIN` or `RDCUDOS.SYS` changes.

- One finger as above, two fingers: a short tap is a right click, moved together they turn the wheel. A pen: its tip is the left button, with its barrel button the right one; it moves the pointer while it hovers.
- **No key is typed.** The engine's zoom and its gestures of three and four fingers are key strokes; they are switched off (three and four fingers then do nothing), and a key event that came all the same is dropped, as today (`plat_key` in `rdculapic.c`).
- No setting. The hold time stays 0.9 seconds.
- A screen the engine does not take (no way to switch its mode, and a mouse collection beside it) goes through the plain pointer code as today and cannot be calibrated.
- **Uncalibrated, a screen works:** its descriptor gives the range of its positions, and the edges of the glass are the edges of the screen. Calibration is for a panel that is turned, mirrored or off.

`twgest.c`, `twcfg.c` and `twhid.c` are GPL-2.0-only by their headers. The module joins the list of images that carry such code (record 0058, section 2; `README.md`, "Licence").

Size: conventional memory none. The module's image grows; its budget goes from 56 to 80 KB, which costs no memory, since the platform's window for it is 1 MB whole (record 0058, section 4). A screen's state comes out of the module's 16 KB of its own pool; the figure is measured, and the pool raised if two screens and a pad do not fit.

## 4. T2: where the parts of calibration stand

rdc-winhid's branches carry a protocol of eight calls on INT 2Fh with leases and tokens, a store of `RDCHID.INI` with gates for writers on several systems, and a serial and an I2C provider in the DOS core: about 4,000 lines, for one design that also served Windows 9x and NT. Here one program writes one file, on DOS, while nothing else runs. So:

- **The module finds the screens, takes the raw positions and applies the fit.** It has the touch engine, whose gate sees every contact before it is mapped (`TouchHostSetGate`) and which applies a fit before the gestures are told apart (`TouchHostSetFit`).
- **The program does the rest:** the targets, the arithmetic (`rdch_cal_fit_affine` of the pin's `src/core/calib`) and the file.
- **They meet in the peer block** (`rdchpeer.h`), 2,334 bytes of conventional memory that `RDCULAP.SYS` keeps for the module already: 504 bytes of its settings are unused, and its four calibration places of 64 bytes are empty. No call is added.
- From the branches come only the ideas of `twport.c` and its code (T3), the BIOS clock and the keyboard reading of `cfgdos.c`. `calwire`, `calunit`, `calser`, `calini`, `calrun` and `rdchi2cs` do not arrive.

**How the program finds the block.** `RDCULAP.SYS`'s INT 2Fh answer gives its segment. Its device header gets one more word, at offset 28 after `LP01`, the entry and the size: the offset of the peer block. The program checks the name, the mark and the block's signature, version and size. **Resident: 2 bytes.**

**In the settings payload** (offsets from its first byte; the first six stay the options):

| At | Written by | What |
|---|---|---|
| 8 | `RDCULAP.SYS` at INIT, then the program | the names of the four fits, 12 bytes each, zeros for none; the fits themselves are the block's calibration places. Under `settings_seq`, as the options |
| 56 | the program | the screen it wants to read: 0 none, 1 to 4 an I2C screen, 5 the serial one, 255 whichever is touched |
| 57 | the program | a beat: changed at least once a second while it reads. Written before the screen's number |
| 58 | the module | a count, odd while it writes, then the names of the screens that are there, 12 bytes each |
| 108 | the module | the sample: x, y, flags (bit 0 touched, bit 1 more than one finger, bits 4 to 6 the screen's number, 1 to 4), and a count written last |
| 114 | `RDCULAP.BIN` (T3) | the serial screen: its state, its name and its sample; with 255 at 56 it is taken from the pointer as the I2C screens are |
| 136 | `RDCULAP.SYS` at INIT | its own path as `CONFIG.SYS` names it, up to 80 bytes: the folder of `RDCULAP.INI` |

The program writes names and fits with interrupts off and leaves `settings_seq` even by rule (`(n | 1) + 1`), so that no end of the program can leave it odd: the module starts no device while it is. The module writes with interrupts off, after it has seen that the platform's slot is still of the same generation, as it does with its evidence.

**A name** is 12 bytes: a kind (1 I2C, 2 serial), then for I2C the bus address, vendor, product, two bytes kept free and a CRC-32 of the controller's ACPI path; for serial the port, the controller's number and the rate. A device that was found by a probe has no path; its controller's PCI place goes into the CRC in its stead.

**The module knows its screens without a change in rdc-winhid.** `i2c.c` calls this repository's own functions at each step: `TouchHostInit` when it starts an engine (the module gives its own by that name, which calls the engine's and notes the state), `hid_snap_i2c_new` when the device is set up, with its path, address and descriptor, and `kfree` when the engine's state goes. The module joins the three; `hid_snap_i2c_new` is called for refusals too, so it joins only while a state is waiting for its name. rdc-winhid's `1a382c68` marks the same points inside `i2c.c`; that change is not asked for.

**While the program reads a screen** the module's gate takes every contact, so no pointer moves and no button is pressed from it; held buttons are let go first. It ends with the program's word, or by itself **three seconds** after the beat stopped (BIOS ticks, so also on a PC whose counter's rate is assumed). After it nothing is given until the finger has lifted once, by the rule of the pin's `calibfeed.c`. The other pointing devices and every keyboard go on.

**A fit** is taken where its name is the screen's, its record is one of a screen (rdc-winhid's `rdch_cal_decode`, mode 2) and its check is right: the low half of a CRC-32 over name and record, in the two free bytes of the fit's name. A record that is not is left out and one line of evidence says so, as today. It is applied at the next poll after `settings_seq` moved, no restart needed. The module's old way, a fit by the number of the slot, goes: nothing ever filled it.

## 5. The file, `RDCULAP.INI`

In `RDCULAP.SYS`'s folder, a text file (D36):

```
; Touch screens calibrated by RDCULAPC.EXE
[RDCULAP]
Fit=<24 hexadecimal digits: the name>,<128: the record>
```

- **INIT reads it** (or `RDCULAP.NEW`, where it is missing: a save that power cut short) after its check of the package and before a port is touched, at most 2 KB, closed at once. A missing file is no error and says nothing. A line that is not exactly this is skipped; the first four good ones count. Whether a fit is whole the module decides, by its check. The code is INIT's: it leaves memory with it.
- **The program writes it:** the four fits in force, with the new one in the place of the same name, else in a free one, else of a screen that is not there now. It writes `RDCULAP.NEW`, closes it, has the disk cache written out (INT 21h function 0Dh, as after each step here), reads it back, deletes the old file and renames. Whatever cuts it short, one of the two is there whole. Only then does the fit go into force. Where a step fails, the program says that nothing was changed, and that is so.
- `RDCULAPC /RESET` takes a screen's fit out of both.

## 6. The program, `RDCULAPC.EXE`

A DOS program in text mode, real mode, for DOS and a DOS box of Windows' standard mode. In 386 enhanced mode it says to leave Windows and stops: the DOS driver has no screen there.

1. No driver, or no screen: one line, and what to do.
2. More than one screen: "touch the screen to calibrate", and the one that is touched is taken.
3. Four targets, one tenth from the corners, one after the other. A target is taken when one finger has rested on it for half a second, by the mean of the samples; the next comes when the finger has lifted.
4. A fifth target in the middle, read with the new fit: it has to land within a twentieth of the screen, or the program says so and offers to begin again. So a wrong touch is never saved, and nobody has to press a key to accept.
5. Saved, in force, done.

**It leaves on Esc at any point, and by itself after 60 seconds without a touch**, with the old fit kept; Ctrl+C and Ctrl+Break do the same. It gives the text screen back. Its only interrupts are 23h (Ctrl+C) and 24h (a disk that does not answer: the call fails), which DOS puts back at every end of a program. It is never a trap: the keyboard is the PC's own throughout, and where the program itself is killed, the module takes the pointer back after three seconds.

**A limit:** the targets are drawn on the area text mode has. Where the panel shows text mode smaller than a graphics mode (borders at the sides), the fit holds for the text mode's area.

## 7. What others find here

- **S6 (`RDCULAP.386`):** the names and fits in the peer block as DOS had them at 1605h. The same name is made there by section 4's rule. A calibration in Windows is not offered.
- **Setup (S4), not built here:**
  - `RDCULAPC.EXE` is a file of the part, in `RDCULAP.SYS`'s folder. It has to run from there.
  - `RDCULAP.INI` is the user's: an update keeps it, a removal deletes it, with `RDCULAP.NEW`.
  - The serial screen's question: the port, COM1 to COM4 as the BIOS's table at 40:00h has them, and the controller, one of nine names, the rate where it is not the controller's own (section 8). It becomes `/SERIAL:` on the line; an update keeps it. Not offered: a port that `/COM1`, `/COMM` or a serial mouse's line uses.
  - What it says at the end where it found an I2C touch screen: DRAFT "If touches land beside your finger, run RDCULAPC in DOS." With a serial one: DRAFT "Run RDCULAPC in DOS once: a serial touch screen has to be calibrated."

## 8. T3: serial touch screens

**The switch:** `/SERIAL:COMn,controller[,rate][,IRQn]`, the controller one of `twser.c`'s nine names (`elo`, `elo4b`, `elo3b`, `elo6b`, `mtouch`, `penmount`, `penmount6000`, `penmount3000`, `egalax`), the rate at most 38,400, the line one of 3, 4, 5, 9, 10 and 11. Nothing is looked for: a probe can disturb a modem or a mouse.

**The port** is taken at the start, by rdc-winhid's `twport.c` (record 0038 there, section 3), which arrives here with its test: read only until the port is seen to be free (the BIOS's table names it, no address shared, no interrupt enabled, the line masked, the transmitter idle), then a 16550A proven, the interrupt proven to arrive within 50 ms, the rate set. A step that fails puts everything back and the start goes on without the screen, with one line that names the port. **Nothing is ever sent to the screen, and nothing of it touches the keyboard controller, IRQ 1 or IRQ 12.** The rest of the driver does not depend on it.

**The interrupt handler** is the driver's last resident piece: it moves the port's bytes to a ring of 512, notes a line error in a flag (the core then drops what the ring holds), and ends the interrupt; it enters nothing. Without `/SERIAL`, or where the port is refused, it is cut off with INIT. **Resident with a serial screen: 962 bytes; without: 32** (both against the driver before this slice, by its listing). The device header's size word and both of INIT's answers to DOS follow the cut. The ring holds 0.13 seconds at 38,400 and half a second at 9,600: DOS may keep the core out for longer during disk work, and a drag then breaks, with its button let go. `RDCULAP.BIN` reads the ring at its polls, puts the bytes through `twser.c`, applies the fit and hands the pointer on as one more source of the ring reader. Its budget had 16 KB free; T3 took 7.9 of them and 8.4 are left.

- A touch is the left button until it lifts; there is no right click. The pointer goes to the touch first and the button follows two timer ticks (0.1 seconds) later: in Windows 3.1 a tap whose press came with the motion, or one tick after it, opened no menu, one whose press came two ticks after it did. The engine of T1 would cost the core about 12 KB, which is left to slice S8.
- **A silent screen** costs nothing: no interrupt comes. **A garbled one:** a report that stops half way, a line error or a full ring lets the button go and three whole reports are waited for. Where bytes come for ten seconds and no whole report in them, the screen is dropped until the next start: its interrupt off, the port given back.
- **A line that never falls silent** (a wrong device that streams, or an interrupt that stays asserted): more than 2,000 interrupts in a second (38,400 baud makes 960) drop it in the handler itself, without the core: the port's interrupt enable register is cleared and the line masked at the interrupt controller, as it was found, since the port need not be what holds it.
- **Uncalibrated** the pointer moves by the controller's full range, which is seldom the glass: the start says DRAFT "RDCULAP: touch screen on COM2. To calibrate it, run RDCULAPC." until there is a fit.
- **A finger that never lifts** (a cable pulled out): after ten seconds without a byte the button is let go.
- **Another program that takes the port** is seen by the port's registers at the next tick: the driver stops reading. It writes one thing more to it at most: where that program left this driver's interrupts on and the first of them still arrives here, they are turned off and the line is masked. Two programs on one serial port stay a limit: a driver that takes the screen's port, sets the same interrupts and still passes them on loses them there, and one that passes on an interrupt it has ended already can have another ended for it.
- **The other port of the line** (COM1 with COM3, COM2 with COM4): where its interrupts are on, the start refuses the screen. A program that opens it later shares the line with the screen, which an ISA line does not carry: a limit. An interrupt that is not the screen's goes to the program that had the line before, where there was one.

**Beside `RDCUDOS.SYS`'s USB serial ports.** Taking the port clears its word in the BIOS's table, so that `MODE`, INT 14h and a serial mouse driver do not find it. `RDCUDOS.SYS`, loaded after, numbers its bridges by the free words of that table and would give the screen's number to one. Its calls are INT 14h only, so nothing of either reaches the other: a program that asks for the port by INT 14h gets the bridge, one that goes to `2F8h` itself finds the screen's port in use. `/COM:n` gives the bridges other numbers. The word stays cleared until the PC restarts, also while Windows runs and after the screen was dropped, so that no number changes under a program; the driver keeps the address itself for taking the port again. INT 19h, which clears no memory, puts the word back where it is still 0. Windows' own serial driver has fixed addresses for ports the table does not name, so a Windows program that opens that port can take it: the next line's case.

**Windows and the restart.** Real and standard mode: as in DOS. At the start of enhanced mode (1605h, once the chain below has agreed; without the platform driver before it is asked, so that a refused start lets a drag go) the port's interrupt is turned off, the line masked and the vector put back; at 1606h the port is taken again as at the start, by the address it had. At INT 19h the same is done before memory goes to the next system. `/COM1`'s log on the same port refuses the screen.

## 9. The first rule, checked against each part

| Failure | What happens | Keyboard |
|---|---|---|
| An I2C screen silent, wedged or gone | as every I2C device of record 0058, section 9 | not touched |
| The program ends without giving the screen back | the pointer is back after three seconds | the PC's own, throughout |
| The screen dead during calibration | the program leaves on Esc, and by itself after a minute | the same |
| `RDCULAP.INI` damaged, of another PC, or 1 MB long | bad lines and names left out; 2 KB read | not touched |
| The serial port wrong, in use, silent, garbled or streaming | section 8 | not touched; no wait with interrupts off is longer than a register's |
| A fit that puts every touch in a corner | the screen's pointer alone is wrong; `RDCULAPC` reads raw positions and still works, by keyboard; or delete `RDCULAP.INI` | the same |

## 10. Tests

- **Host.** The module with the pin's engine and `i2c.c`'s calls (`tests/builtin-i2c`): tap, drag, hold, no key; the names; a fit by name, by a wrong name, broken; the gate, its end by word and by the beat, the finger still down after it; a screen that goes while it is read; a second one. INIT's reader on the interpreter of real mode: no file, a short, a long, a bad line, five lines. The program's logic on a model of the block, the clock and the keyboard: each way out, the minute, a wrong touch, a file that cannot be written. T3: `twport`'s own test, the handler on a model of the port, two interrupts at once, the storm. Each rule with an altered copy that has to fail.
- **Guest** (emulator, the I2C touch model as a touch screen; a serial line fed from the host): MS-DOS 6.22 and FreeDOS 1.4: the uncalibrated pointer by INT 33h at the four corners and the middle, a tap, a hold, a drag; the program from start to end with a model whose axes are swapped, then the corners again, also after a restart; Esc; the minute; the keyboard typed at throughout. Windows 3.1 standard mode with `RDCUMOUS.DRV`. A serial screen in the same rows, a silent one and one that sends noise.

## 11. Decisions taken here

- The engine in place of plain touch: one behaviour for USB and I2C screens.
- The fit in the module, not in `RDCULAP.BIN` (rdc-winhid record 0044 had it in the core): new I2C code goes into the module, and the core's 16 KB are kept for S8 and T3.
- No protocol on INT 2Fh, no leases, no backup file.
- The file is read by INIT, not by the 32-bit image: no conventional memory, no code in the core.
- Serial in enhanced mode: not in 0.1.1.0.

## 12. Faults found, not of this slice

After Windows 3.1 in 386 enhanced mode was left, an I2C device gives nothing in DOS until the PC restarts, with the images before this slice too. Its cause is in the platform driver's part for enhanced mode, which `RDCUDOS.SYS`'s answer makes turn the I2C part off for DOS as well, and it is put right there: with the platform's correction an I2C screen comes back. A serial screen always did.

A program's INT 19h restarts MS-DOS 6.22 with `RDCULAP.SYS` and its serial screen alone, and the port is taken again. With `PLATDRV.SYS` alone the next start stops at "Starting MS-DOS", with this slice and before it.
