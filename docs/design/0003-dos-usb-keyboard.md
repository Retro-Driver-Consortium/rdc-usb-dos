# 0003 - USB keyboards in DOS: the HID core on the DOS host

**Status: Proposed, for the maintainers. Its choices are adopted for the work, open to the maintainers; the work proceeds on them and stops where a maintainer's answer changes one.**

## What this record is

Roadmap tasks 2.1 and 2.2, on the DOS host: a USB keyboard typed at in DOS. rdc-usb-class-drivers' HID core (its design record 0005, from WINUSB 1.4 (its NT line, as it stood at 1.3)) is built into `RDCUCORE.BIN` beside the storage core, and what WINUSB 1.2 has between its own keyboard code and DOS (the set-1 scan code table, the queue of bytes for the keyboard controller, its drain in the 16-bit driver, the INT 09h and INT 16h hooks, the lock keys' lights) arrives from WINUSB into this repository's host side by the arrival method of record 0002, section 4.1. It says how WINUSB presents a USB keyboard to DOS, what of that had arrived before, what arrives now and what the DOS side supplies, what it costs in memory, what happens where the BIOS already serves the keyboard, and how it is tested.

It was first the keyboard alone; section 6 adds WINUSB's DOS mouse path as a second step. It is not the switches (`/NOKBC`, `/SPEED`, the wheel's), the programming interface, or Windows 1 to 3.

## What it rests on

Decided by the maintainers: the device-kind logic is rdc-usb-class-drivers' (D7), built into the one body (D8); WINUSB's platform layers start from WINUSB's code (D28) and arrive on the author's grant as recorded (D3, D23); WINUSB is read at version 1.2, commit `931b07fed072d1234be0c9c70c0760d43a746722` (D1); what is not USB is left out (D4), and a PS/2 keyboard on the same keyboard controller is left working, not driven; long waits are not made with interrupts off (D34); new assembly needs a section of a design record (D43).

Adopted for the work, open to the maintainers, and followed here: roadmap question 18 (the scan code table here, in `src/common`; the HID core emits usages); rdc-usb-class-drivers' record 0005 (the HID core, proposed there; its question H1, WINUSB 1.4's code as the base); record 0002, sections 4.3 to 4.6 (the interim seam, polling only, the worker and the deferred run from the timer entry).

Records it builds on: record 0002 (the DOS driver), record 0001 (WINUSB's placement: `core/hid.c` to rdc-usb-class-drivers, with the table's place its question 2); rdc-usb-class-drivers' record 0005, section 4 (the seam a host gives the HID core).

### What was read

WINUSB at `931b07f`: `src/core/hid.c` 1-135, 155-192 (for section 6.1) and 595-622; `src/core/kbc.c` whole; `src/dos/platdos.c` 194-312, 529-627, 865-939; `src/dos/winstor.asm` 266-277, 783-858, 1105-1138 by its comments, 1207-1210, 1288 and 1406 by their comments, 1658-1704, 2047-2099, 2125-2135, 4318-4363; `src/inc/winapi.h` 11, 70-73, 108, 191-211; for section 6.1, `src/dos/winstor.asm` 936-941 and 1206-1426 whole (`m33_pull` and `int33`), `src/win/winmouse.asm` 1078-1090 and 1105-1165, `src/vxd/platvxd.c` 231-249 and `MANUAL.md` 503-507. rdc-usb-class-drivers at `3aaa208`: its record 0005 whole, `src/hid/usbinput.h` whole, `src/hid/usbhid.c` 699-840. WINUSB 1.4 (its NT line, as it stood at 1.3) at `bf571d2`: `src/usbhid.c` 55-200 (the set-1 special cases that stayed behind). Not read: `int74`'s body, `ptp.c`; the rest of `winmouse.asm`.

## 1. How WINUSB presents a USB keyboard to DOS

WINUSB does not write the BIOS's keyboard buffer and does not call INT 09h. It makes the keyboard controller say the bytes a PS/2 keyboard would have sent, and the BIOS's own INT 09h handler does the rest (the buffer at 40:1Eh, the shift flags, Ctrl+Alt+Del, Pause, Print Screen, INT 15h `4Fh` for the programs that watch it). So every program that reads keys through the BIOS, through DOS, or by its own INT 09h handler reading port 60h sees the USB keyboard as it sees a PS/2 one.

| Step | Where | What it does |
|---|---|---|
| Usage to set 1 | `hid.c` `usage2sc`, `mod2sc`, `usage_sc` (5-34), `emit` (73-95) | The usage of a key to its set-1 code, with `E0` for the extended keys; Print Screen as `E0 2A E0 37` and its release `E0 B7 E0 AA`; Pause as `E1 1D 45 E1 9D C5` at its press and nothing at its release |
| Key state | `hid.c` `kbd_report` (107-135) | Presses and releases from the difference of two reports; a modifier counted across keyboards (`modcount`) |
| Typematic | `hid.c` `hid_tick` (600-620) | 500 ms, then every 33 ms, at the rate the core is polled |
| The queue | `platdos.c` `plat_key`, `kq_put`, `kq_move`, `kq_space` (198-274) | Each byte with the controller's command `D2h` (write the keyboard's output buffer) into a queue of 20 entries in the control block, which the 16-bit driver reads, and behind it a queue of 256 in the core, so that no release is lost in a burst |
| The drain, from the core | `platdos.c` `kq_drain` (238-263) | If the controller's output and input buffers are empty: the command to port 64h, the byte to port 60h; a mouse byte nobody reads is thrown away after 300 ms so that it cannot block the keyboard |
| The drain, in real mode | `winstor.asm` `kq_drain` (785-815) | The same from the 16-bit driver, with no switch to 32-bit code: after every poll (2088), after every device request (466), and from the INT 09h hook |
| INT 09h | `winstor.asm` `int09` (2125-2130) | Chains first (the BIOS reads port 60h), then puts the next queued byte into the controller: one byte for each interrupt |
| INT 16h | `winstor.asm` `int16`, `poll16` (1659-1701) | A program waiting for a key (functions `00h`, `01h`, `10h`, `11h`) gets the core polled, at most once a timer tick: the timer hook does not poll while DOS is inside a function, as it is at `COPY CON` or a handle read of `CON`, so without this a USB keyboard would never answer there |
| The lights | `platdos.c` `plat_kbd_leds` (934-939), `hid.c` `hid_tick` (613-618) | The lock keys' state as the BIOS keeps it at 40:17h, bits 4 to 6, compared at each tick and sent to every USB keyboard as its output report |
| Off | `/NOKBC` (`OPT_NOKBC`, `winapi.h` 108; `plat_key` 267) | Nothing is put into the controller |

What of this had arrived before this record: nothing. The range map of record 0002 placed all of it as left out for Phase 2 (`platdos.c` 196-312, `winstor.asm` 270-272, 783-859, 2125-2130) or for record 0002's step 4 (`winstor.asm` 275-277, 1658-1704, 4328-4349, 4358-4370); `hid.c` was not a source of the map.

## 2. What arrives, and from where

**The parent's method is kept:** bytes through the keyboard controller, the BIOS's INT 09h handler unchanged, the INT 16h poll, the lights from 40:17h. The departures are listed in section 3, each with its reason.

| Arrives as | From | What |
|---|---|---|
| `src/common/rdcukey.c` | WINUSB `src/core/hid.c` 5-34, 73-95 | The usage to set-1 table and `emit`; the rest of `hid.c` is left out of the map as replaced by rdc-usb-class-drivers' HID core (D7; its record 0005, section 1, compares the two) |
| `src/dos/rdcukq.c` | WINUSB `src/dos/platdos.c` 198-274, 934-939 | The queue, its drain from the image, `plat_key`, `plat_kbd_leds` |
| `src/dos/rdcudos.asm` | WINUSB `src/dos/winstor.asm` 270, 275-276, 466, 783-815, 1659-1701, 2088, 2125-2130, 4329-4332, 4359-4362 | `kq_drain`, `int09`, `int16`, `poll16`, their old vectors and the tick, the drain after a poll and after a device request, the two hooks at INIT |
| Built from rdc-usb-class-drivers at the commit `src/dos/class.commit` names | its `src/basic/hid/rdcuhdco.c`, `rdcuhdrp.c`, `rdcuhdin.h` (WINUSB 1.4's `usbhid.c`, `hidparse.c`, `usbinput.h`, renamed there) | The HID core, unmodified; the build's check of the pin covers `src/basic/hid` beside `src/basic/storage` |

**Written new, the DOS side:**

- `src/dos/rdcuhid.c`: the HID core's host side. It registers `HidClassDriver` before `UsbInit`; implements `OsKbdInput` (each event to `rdcu_key_event`, counted) and `OsMouseInput` (counted and dropped, section 6); at each timer call reads the lock state (`plat_kbd_leds`), and when it has changed gives it to the core (`HidSetLeds`, the bits put in the core's order: scroll 1, num 2, caps 4), then moves the queue (`rdcu_kq_poll`); its figures line.
- `src/common/rdcukey.h`: what `rdcukey.c` asks of its host (`plat_key`) and gives it (`rdcu_key_event`).
- In `rdcukey.c`, `rdcu_key_event(usage, release)`: the modifiers (usages `E0h` to `E7h`) through WINUSB's `mod2sc` with WINUSB's count across keyboards, written new after `kbd_report`'s rule, since the HID core keeps each keyboard's state its own; every other key through `usage_sc` and `emit`.
- In `rdcures.inc`: the queue's block in the shell's resident part (head, tail, 20 words), named so that WINUSB's `kq_drain` reads it unchanged (`CB_KQHEAD`, `CB_KQTAIL`, `CB_KQ` as offsets from `cb`, `KQLEN`); its linear address is a new field of the init entry's parameters (`kq_lin`).

**What the HID core does that WINUSB's `hid.c` did** is rdc-usb-class-drivers' record 0005, section 1: boot and report protocol keyboards, the key state, typematic (500 ms, 30 a second by default), the output report for the lights with its report id, release of every key held at an unplug.

**The contexts.** `OsKbdInput` is called in the deferred run (the transfer's completion and `HidTick`, both under `UsbTick` in the timer entry) and from the worker (`HidDetach`); both run inside one call of the image with interrupts off, so the queue needs no lock of its own. The lights go out from the worker (`HidService`), which `HidSetLeds` wakes.

**How often a key is seen.** Polling only, as record 0002, section 4.4: a report is read when the timer entry runs, which is every INT 08h while DOS is outside a function (18.2 a second), every INT 28h (DOS's own wait for a key, as at the prompt), and through the INT 16h hook once a tick while a program waits in the keyboard BIOS. So a key is seen at most 55 ms late, and the repeat, which the core gives one a deferred run, is at most the core's 30 a second at the prompt and about 18 a second elsewhere. WINUSB spaces its polls 40 ms apart (`ent_poll`, `platdos.c` 873-890) and repeats every 33 ms, so it is the same there. INT 16h function `03h` (set the typematic rate) is not passed to the core, as in WINUSB (question K4). Changed since: it is (section 3.2).

## 3. The changes on arrival, one by one

Each is an edit of `scripts/arrival/dos-ranges.json`, pinned and with its reason.

1. **`cb` in `rdcukq.c` is the queue's block,** not WINUSB's control block (D28): a pointer to the shell's head, tail and 20 words, so `kq_hw_space`, `kq_move`, `kq_put` and `kq_drain` arrive unedited.
2. **`/NOKBC` is not carried yet** (the switches are a later step): `plat_key`'s test of it becomes a test that the queue's block was given.
3. **The message of a full queue** goes to this image's log (`rdcu_log` for WINUSB's `kprintf`), and is counted.
4. **WINUSB's debug line in `emit`** (`DBG2`) is deleted.
5. **Ctrl+Pause is Break.** WINUSB sends Pause's `E1` sequence whatever is held, and the BIOS, seeing code `45h` with Ctrl down, pauses; an enhanced keyboard sends `E0 46 E0 C6` for Pause with Ctrl held, which the BIOS takes as Ctrl+Break (INT 1Bh, DOS's `^C`). WINUSB 1.4 does the same (`usbhid.c` 181-185). Adopted: with either Ctrl counted down, usage `48h` is sent as `E0 46 E0 C6`. This and change 8 are the departures of behaviour from the parent (questions K3 and K7). **Taken out since** (the roadmap's question 84, D53: as WINUSB): usage `48h` goes to WINUSB's `emit` whatever is held, so Ctrl+Pause is Pause's `E1` sequence between Ctrl's make and break, and does not interrupt a program from a USB keyboard; the range map's edit no longer holds the lines. Read (`docs/testing/dos-host-ctrl-pause.md`). Change 8 is then the one departure of behaviour of this section.
6. **The `%ifdef PKG_USB` lines** around `int16` and the hooks are not carried: this driver is one package.
7. **The hooks' place.** INT 09h and INT 16h are hooked at INIT's end where WINUSB hooks them, after the boot loop; nothing else changes in INIT.
8. **The key events are paced,** in the host side (`rdcuhid.c`, written new), not in WINUSB's lines. This host is polled, and one call of the image can read two reports of a keyboard (on QEMU's OHCI and xHCI more often than on its UHCI: the calls are longer there); their bytes then reach the BIOS about a millisecond apart, each drained at the interrupt of the one before, which no keyboard does. Read in QEMU: on MS-DOS 6.22, EDIT opened its File menu at Alt and F and then took no key for many seconds, in four of eleven readings before this change (three of five on OHCI, one of five on xHCI, none of one on UHCI) (`docs/testing/dos-host-usb-keyboard.md`); the keyboard controller's trace of two of them shows every byte written once and read once by the BIOS, in order, and in the one with times the codes of Alt and of F were 1 ms apart, where the readings that passed had them a poll apart (54 ms). Adopted: a key event is handed to the translation at once only when 8 ms have passed since the one before; otherwise it waits in a ring of 64 events in the image, and one waiting event is handed on at a timer call once the gap has passed; a full ring is handed on whole, so nothing is dropped. The cost: where only the timer tick polls (a program that reads the keyboard BIOS), at most one event a tick once events wait, about 18 a second, which is nine key strokes a second with their releases. WINUSB hands every event on at once (`hid.c` `kbd_report`); it spaces its polls 40 ms apart, and whether it reads two reports in one poll was not read (question K7).
9. **A burst is handed on at its own speed.** A barcode scanner sends some 60 keys a second, 120 events, more than change 8 hands on (one a timer call, 8 ms apart at best), and its full ring of 64 was handed on whole, 32 keys at once into the BIOS's buffer of 15: of 100 keys 66 to 92 arrived. Now, from 16 waiting events on, which no chord of a hand makes, and until none waits: one event for each 3 ms since the last, at most 8 a timer call, and no more than the BIOS's buffer has room for, 5 places kept free (`rdcu_kq_room`; the bytes still on their way to it count as taken); a release takes none and is not held. A chord typed behind 16 waiting events goes at the burst's speed too. Below 16 waiting events, and for the last 15 of a burst, the pace is change 8's, so single keys and chords are delivered as before. The ring holds 256 events; full, it hands on its oldest for each new one, beside the burst's pace and not in place of it. A program that has not taken a key from the buffer for 500 ms does not read: the burst then goes on at change 8's pace, so that Ctrl+Alt+Del behind it comes, and keys past the 15 are lost, as from a PS/2 keyboard. A program with a keyboard handler of its own leaves the buffer empty and is not held up; where it began with more than nine keys unread there, or the buffer was made to hold no more than five, a burst goes at change 8's pace. A sender that stays just under change 8's pace to a program that reads slower still loses keys, as over PS/2.

Kept as WINUSB has them: `kq_drain`'s wait of up to 4,000 (16-bit) or 10,000 (image) reads of port 64h for the controller to take the command, with interrupts off; the 300 ms rule for a mouse byte nobody reads; Print Screen with Alt not sent as SysRq (`54h`), which WINUSB 1.4 sends (changed since: section 3.1).

**New assembly** (D43): none beyond the queue's block and its four equates in `rdcures.inc`, and one field of `params` with the lines of `rdcu_params` that fill it; `kq_drain`, `int09`, `int16` and `poll16` are WINUSB's lines.

### 3.1 Alt+Print Screen sent as SysRq (decided)

Decided by the maintainers (the roadmap's question 64, answering question K3 as to Alt+Print Screen): sent as SysRq, as WINUSB 1.4 sends it; a change from what is built and a departure from WINUSB. Roadmap task 2.9. The details below are adopted for the work, open to the maintainers.

**What an enhanced keyboard sends.** Print Screen with either Alt held is the System Request key: in scan code set 1 its make is `54h` and its break `D4h`, with no `E0h` before them, and held it repeats `54h` (the IBM 101/102-key keyboard's scan code set 1 table, key 124 with Alt). The BIOS's INT 09h handler takes `54h` for itself: it passes the code to INT 15h function `4Fh` as any code, and then calls INT 15h function `85h`, AL `00h` at the make and `01h` at the break, so that a program that hooks INT 15h learns of the key; it puts nothing in the keyboard buffer (the IBM PC AT BIOS interface, INT 15h function `85h`, "system request key pressed"). Without Alt the key is Print Screen as before.

**What WINUSB and WINUSB 1.4 do.** WINUSB sends Print Screen's `E0 2A E0 37` and `E0 B7 E0 AA` whatever is held (`hid.c` 77-82, as it arrived in `emit`). WINUSB 1.4 sends `54h` for usage `46h` when its report's modifier byte holds either Alt (`usbhid.c` 192-194 at the press, 166-168 at the release), and its repeat sends the code its press sent (`RepCode`, 201 and 819-820).

**What changes.** In `rdcu_key_event` (`src/common/rdcukey.c`, written new; WINUSB's `emit` is not edited): usage `46h` with either Alt counted down (`modcount` of usage `E2h` or `E6h`, across keyboards, as the modifiers are counted) is sent as `54h` at its press and at each repeat, and as `D4h` at its release. **The release follows the press:** which of the two the key is, SysRq or Print Screen, is fixed at its press and kept until its release, so that a user who lets Alt go before Print Screen gets `D4h`, the break of what the BIOS saw pressed, and a user who presses Alt while Print Screen is already held gets Print Screen's repeats and its own break. WINUSB 1.4 reads Alt again at the release, which in the first case sends Print Screen's break after SysRq's make; a BIOS that keeps SysRq's state (the AT BIOS keeps it at `40:18h`, bit 2) would then keep SysRq down. This is the one departure from WINUSB 1.4 here.

**What stays:** Print Screen without Alt, WINUSB's bytes, and INT 05h from it; Ctrl and Shift with Print Screen (WINUSB sends the same four bytes, an enhanced keyboard drops the leading `E0 2A` with Shift or Ctrl held: not changed by this section); the pacing of section 3, change 8, through which the event passes as any other.

**Two keyboards.** One state for Print Screen across all keyboards, as for the modifiers: the first press fixes it, and the first release ends it. A Print Screen held on two keyboards at once is not followed further.

**The range map:** the text of the insert after WINUSB's `hid.c` line 95 (`rdcu_key_event`) grows by the lines of this section; no line of WINUSB's changes.

**New assembly** (D43): none.

**How it is tested:** a model test on the build host (`tests/dos-host/keymodel.c`, run by `scripts\build.ps1 -Target src`, a failure stops the build): the bytes of Alt+Print Screen pressed, repeated and released with each Alt, of Print Screen alone, of Alt let go first and of Alt pressed late. And `tests/dos-host/readrun.py --scenario sysrq`, emulator readings, MS-DOS 6.22 and FreeDOS 1.4 on `piix3-usb-uhci`: a program of this repository (`tests/dos-host/sysrq.asm`, `SYSR.COM`) hooks INT 15h and counts functions `4Fh` with `54h` and `D4h` and functions `85h` with AL `00h` and `01h`, while Alt+Print Screen is pressed, held past the repeat's delay and released on the USB keyboard and then on the PS/2 keyboard of the same machine; the bytes written as from the keyboard taken from QEMU's trace; Print Screen alone still calls INT 05h. The build before is the measure. Read so in QEMU (`docs/testing/dos-host-sysrq-typematic.md`), emulator readings, each once: with either Alt, `54h` at the press and at each repeat and `D4h` at the release, which SeaBIOS passes to INT 15h function `4Fh` and reports by function `85h` (at every `54h`, a repeat's too: SeaBIOS keeps no SysRq state), as for the PS/2 keyboard's chord; with the build before, Alt+Print Screen called INT 05h, once for each repeat while held.

### 3.2 The typematic rate followed (decided)

Decided by the maintainers (the roadmap's question 65, answering question K4): the repeat of a USB keyboard starts at 500 ms and 30 a second and follows the rate a program sets through INT 16h function `03h`, so that DOS's `MODE CON RATE= DELAY=` works. Roadmap task 2.10. The details below are adopted for the work, open to the maintainers.

**The call.** INT 16h `AX = 0305h` (set the typematic rate and delay): BH the delay, `0` to `3`, and BL the rate, `00h` to `1Fh`, as the AT keyboard's command `F3h` takes them (the IBM PC AT BIOS interface, INT 16h function `03h`, subfunction `05h`; the PC AT Technical Reference, keyboard command `F3h`, "Set Typematic Rate/Delay"). The delay is (BH + 1) x 250 ms. The period between repeats is (8 + A) x 2^B x 4.17 ms, A the low three bits of BL and B the next two: `00h` is 33.4 ms, 30.0 a second, and `1Fh` 500.4 ms, 2.0 a second. MS-DOS's and FreeDOS's `MODE CON RATE=r DELAY=d` make this call, `r` 1 to 32 and `d` 1 to 4. The other subfunctions (`00h` to `04h`, the PCjr's, and `06h`, which some BIOSes answer with the setting) are not taken here.

**Where it is read.** The BIOS keeps no record of the setting that a driver could read: the AT BIOS sends it to the keyboard and keeps nothing (there is no field for it in the BIOS data area), and SeaBIOS, read in QEMU, sends the PS/2 keyboard no command `F3h` after it (`docs/testing/dos-host-sysrq-typematic.md`). So the driver takes the call on its way to the BIOS. **Adopted:** the shell's INT 16h hook, before WINUSB's lines, keeps BX of each `AX = 0305h` call in the shell's block and counts the call in a byte (`typ16`, `rdcures.inc`, written new: three bytes after `c2_btn`, the count last so that a poll in between reads the earlier pair or the whole new one), and passes the call on to the BIOS unchanged, so that a PS/2 keyboard on the same controller is set as before. At each timer call the image compares the count with the one it last took; when it has changed it converts BX (`rdcu_typematic`, `src/common/rdcukey.c`, written new) and gives the delay and the rate to the HID core (`HidSetTypematic`), and logs both. A BX out of range (BH above 3 or BL above `1Fh`) is logged and changes nothing. The other way, carrying the rate in the image as the BIOS would have to keep it, was not open: there is nothing to carry it from.

**The rate the core takes.** `HidSetTypematic` takes whole repeats a second, 2 to 50, and the delay in milliseconds, 100 to 2,000 (rdc-usb-class-drivers' `src/hid/usbhid.c` 769-777), and repeats every 1000 / rate ms (`HidTick`, 753). So the AT period is rounded to the nearest whole rate: `00h` gives 30 (33 ms), `1Fh` 2 (500 ms), and between them a period is off by at most half a repeat a second, the most at the slow end (`1Eh`, 466.6 ms, given as 2 a second, 500 ms). Carrying the period in milliseconds exactly would need a change of the HID core's seam in rdc-usb-class-drivers, which this section does not make.

**At the start** nothing is given to the core until a program makes the call, so the core's own default holds: 500 ms and 30 a second, as the maintainers' answer has it. A restart of the machine starts the driver again with the default.

**What stays:** the repeat is still given at the rate the driver is polled (section 2, "How often a key is seen"): at most the rate set at the prompt, and at most about 18 a second where only the timer tick polls (a program that reads the keyboard BIOS), unless `/RTC` polls faster (record 0004). Every keyboard gets the same setting (the core keeps one). The pacing of section 3, change 8, is unchanged.

**The range map:** in `rdcudos.asm` one line inserted after WINUSB's `winstor.asm` line 1662 (`int16:`): `call typ16`. In `rdcukq.c` the texts of the two inserts that hold the file's head (the block's three new fields in `struct rdcu_kq`) and `rdcu_kq_poll` (`rdcu_kq_typematic`, which reads them).

**New assembly** (D43), resident: `typ16` (a compare, a word written, a byte counted) and its three bytes in the block, in `rdcuc2.inc` after `c2_btn`, where the block the image reads ends; and the call in `int16`.

**How it is tested:** the model test (`keymodel.c`) checks `rdcu_typematic` for all 128 values of BH 0 to 3 and BL 0 to `1Fh` against the AT formula, and that a value out of range is refused. And `readrun.py --scenario typematic`, emulator readings, MS-DOS 6.22 and FreeDOS 1.4 on `piix3-usb-uhci`: a key held on the USB keyboard at the prompt for a fixed time, before any call, after `MODE CON RATE=1 DELAY=4` and after `MODE CON RATE=32 DELAY=1`; for each, the BX the driver logged, and from QEMU's trace of the keyboard controller, with its times, the delay from the key's make to its first repeat and the mean period of the repeats after it, and the characters on the screen. The build before is the measure: its repeat does not change. Read so in QEMU (`docs/testing/dos-host-sysrq-typematic.md`), emulator readings, each once: both systems' `MODE` make the call (BX `031Fh` and `0000h`), and the repeat at the prompt follows it, 1,000 ms then 500 ms, and 250 ms then 33 ms, against 500 ms then 33 ms before any call and with the build before.

**What sections 3.1 and 3.2 cost:** the resident part of `RDCUDOS.SYS` 11,843 bytes before, 11,867 after, 24 more; the image `RDCUCORE.BIN` 126,720 bytes before, 127,308 after.


### 3.3 Keyboard input in the log

Keyboard input is never logged, at any level, in any build. A pointer or touch
report may be logged when the device is known to be a non-keyboard. Where its
kind is unknown, only the report length may be logged.

The DOS image makes one attempt per image load to write the DRAFT line
`dos: hid: a key event arrived from a keyboard`. The first event consumes the
attempt even when the log level suppresses INFO. The figures give aggregate
counts at their existing points. The lock-state notice retains the event and
omits the bitmap. The typematic lines describe the program's repeat setting.
The restart notice describes the stop without identifying the input that
triggered it. The host model checks the first-event attempt and the absence of
further notices.

`scripts/check-keylog.py` guards the shipped sources against accidentally
bringing back a log of key data. It is not a proof against code written to evade it. It scans
C and assembly under `src/`. The `src` and `all` builds also scan the linked
class source folders.
It checks output formats, restricts output operands in C files that handle
keyboard input, follows sink aliases, and checks direct output against an
inventory of writers.

A retired keyboard assertion without replacement evidence is a failed check
in the rig's result and makes the run exit nonzero. The result records the
DRAFT diagnostic under `failed_to_run`:

> keyboard check not run: the image no longer logs key events; read a typed key from the screen

A guest screen can show the exact text received from input sent to a
display-bound USB keyboard. An ECHO command must show its output on a separate
line after the command, followed by the returned DOS prompt. In readings that
compare PS/2 with USB or BIOS handling with driver handling, the screen alone
cannot identify the input path. The lock-state notice can still be counted.
Ordered LED comparisons need an independent expected sequence and the output
reports.

Parts 6 and 7 keep QEMU's per-device USB keyboard capture in the host's run
directory. This file is evidence from the host rig. The driver writes no
key log. QMP sends each key to only one keyboard, so a key in this capture
did not also go to PS/2. For each checked input, the rig compares all the
make and release events from the interrupt IN boot reports in that input's
capture window with the keys sent by the rig, in order and with their
modifiers. Each stroke needs its own modifier makes and releases. These
can share an ordinary key's report or appear in separate reports. The
rig waits for the release evidence for up to two seconds after the input
and screen check finish. A held key must make and release once. An absent, extra or
out-of-order event fails even if the screen was right. An unreadable or
unusable capture leaves the check failed to run, with its reason. The
screen checks still read what DOS received.

For Ctrl+Alt+Del, part 6 requires the Delete make with Ctrl and Alt in the
USB capture before QEMU's reset timestamp. Reset can cut off the release
reports, so only releases seen before that timestamp are checked. The rig
clears its held-key state at reset. The next driver banner and the USB
typing after the restart are separate checks.

apmrun.py and rstrun.py read the same USB capture evidence for the commands
under test after QEMU closes the capture. A restart chord ends at the first
QEMU reset after its window opens. Every reset clears held keys and modifiers
when reading these captures. An interrupted window is recorded as incomplete.
A command that triggers a USB stop or a restart must match through the final
Enter make. Its verdict ends at that make. The decoder clears held keys and
modifiers at the end of the window, so a later Enter release cannot carry over
into the next command. Other commands need their releases. The batch retry's
existing wait also covers its key release.
The USB checks are left out for --core, while a mask-owed stop leaves USB
down, and for rstrun.py --ps2. After a restart, a new loading and keyboard
attachment end the mask-owed exclusion.

Host fixtures use synthetic reports to exercise late and missing Enter
releases, typing again after INT 19h without a QEMU reset and a release
during APM recovery. They also exercise interrupted commands, multiple resets
and batch retries. Altered copies check that bypassing a window or changing
its verdict fails these fixtures. The part 6 windows keep their existing rules.

For the ordered LED check, the first keyboard's output reports must show
SeaBIOS's initial state (all clear) and then one change per Caps Lock,
Num Lock and Scroll Lock press, in the order the rig sent them. The rig
derives this sequence from the presses and the initial state, independently
of the output reports. QEMU writes URB ID zero for every control request.
On each keyboard's capture, endpoint-zero OUT submissions and completions
are paired in order as the ID is reused. Only a successful completion of a
one-byte output SET_REPORT counts. Other control traffic supplies no state.

The HID core's own trace lines, at level 4 and reachable via the interface's
log-level option, follow the same rule from the commit `src/dos/class.commit`
names: a report's length and time, and a repeat's time, with no byte of the
report and no usage. The static check reads them in the class checkout, lists
the two lines by their exact text, and reports missing class source.

#### Open question for the maintainers: generic transfers with /NOHID

In interface 0.9 builds, `xfer_config` in `src/dos/rdcusvc.c` classifies hubs
and storage. A keyboard skipped by `/NOHID` can remain unclaimed and reach
`HCC_XFER_READY`. The eligibility check in `src/dos/rdcuapid.c` then exposes
it to the open gate in `src/common/rdcuxfer.c`. `RDCUXFER`
(`src/dostools/rdcuxfr.c`) can print or save bytes returned by interrupt IN
and class control transfers on that path.
Should the transfer eligibility check refuse interfaces of class 3, subclass
1, protocol 1 (boot keyboards)? Refusing those interfaces is the
recommendation. A keyboard that uses the report protocol (subclass 0 or
protocol 0, or a composite device whose keyboard interface is not a boot
interface) would pass that test. This question leaves the eligibility check
unchanged.

#### Guest rig readings

The table lists the capture readings for parts 6 and 7 and the readings still owed by the other rigs. Runs not listed read their typed command from the screen as before. Systems are the ones each rig already runs (MS-DOS 6.22 and FreeDOS 1.4; Windows 3.x and 9x boxes where the rig names them).

| Rig and leg | System | What must be seen |
|---|---|---|
| hostrun.py --part 6 (root port, --hub) | MS-DOS 6.22, FreeDOS 1.4 | Typed lines at the prompt, with Caps Lock, after replug and after restart, COPY CON, EDIT, the held key, Ctrl+Break (usage 48h) and Ctrl+Alt+Del before reset in the USB capture, with the screen checks and ordered lock lights |
| hostrun.py --part 7 (mouse, tablet) | both | MREAD and CuteMouse commands in the USB capture, with their echoes and answers on the screen |
| readrun.py ps2 (both keyboards), kbd2 | both | Each keyboard's typed line and Caps Lock separately (one keyboard's input isolated), LED order on both USB keyboards |
| readrun.py nokbc, nohid, hctype (UHCI taken and left) | both | USB line absent from the screen and PS/2 line present; USB delivery and PS/2 attribution proved by another means |
| readrun.py dosmode, dosmode --batch, c2fix dmakept | MS-DOS 7/8 under Windows | PS/2 typed VECS, C2T P and MEM read with USB isolated; CHOICE reads X typed on USB |
| readrun.py v86guard standing aside | FreeDOS 1.4 with JEMM386 | The standing-aside token stays off the screen; the image's non-consumption shown another way |
| apmrun.py (suspend, --fake, --timed, --power, --cycles, --late, --mask-owed, FDAPM) | both | Commands typed on USB before and after each suspend or simulated event, echoed and answered |
| rstrun.py (default, --mask-owed, --resume-restart) | both | The same USB-typed commands around the restart; stop and reload read from the log |

What counts as a command having run is one rule for these rigs (`tests/dos-host/hostrun.py`, `command_output` and `command_matches`; host cases in `keylogtest.py`, its altered copies in `keylogalter.py`): the last echo on the screen is the exact typed text, the prompt is back below it, and only the rows between the two are the command's output. A program not found fails it. A check that asks for COPY's words asks that the copy was made: MS-DOS's count above 0, or FreeDOS's lines of two names with nothing else. That is what DOS reports, not proof of the data: where a copy's data matters the host compares the file. In a run with `/S` a line of the log at the prompt, in the typed text or after the text that ECHO gives is left out first; such a run takes no command that holds `usbnt: `, `dos: ` or `shell: ` itself, which the check refuses with an error. The guard's refused read wants DOS's general failure on a read of that drive, below the COPY's echo. The timed suspend wants the batch's own last answer and, in that batch's part of the log, `APMFAKE.SYS`'s two lines for a suspend made from the timer and its return without carry, the driver's stop and the BIOS's return, with the same answer, between them and the driver's start after. Not covered: a log line whose 80th column is a space, or that lands inside the text ECHO gives or inside the prompt itself, which can make a good `/S` run fail; a worker's line that lands just before the carry digit of the BIOS's answer, which can make a good timed suspend fail; a batch whose echo its own critical errors have scrolled off, which fails; and whether the timed suspend came before the copy had ended, which the log's order shows and no check reads.

The old per-key log line is gone, so "typed on USB rather than PS/2" is not provable from the screen: a leg that must tell the two apart needs the other keyboard disabled or absent during the reading.

## 4. What it costs in memory

Conventional or upper memory, the resident part of `RDCUDOS.SYS` (the offset of `resident_end`): **8,185 bytes before, 8,395 after, 210 more** (`kq_drain`, `int09`, `int16` and `poll16`, two old vectors and the tick, the queue's 42 bytes); DOS's `MEM /C` gives the driver 8,416 bytes on FreeDOS 1.4 and 8,512 on MS-DOS 6.22. The image, in the XMS block: `RDCUCORE.BIN` 104,372 bytes before, 117,668 after, 13,296 more, of which the HID core's two files are the greater part; its BSS grows by the 512-byte second queue and the HID core's tables; each attached HID device takes heap of the pool and one DMA page for its report buffer (the core's `UsbDmaAlloc`). The pool, 1 MB, is unchanged. How the figures were taken is at the end.

## 5. Where the BIOS already serves a USB keyboard

Three cases, by what the BIOS does before the driver loads:

- **The BIOS emulates a PS/2 keyboard from a USB one** (legacy emulation, in SMM or by its own driver; SeaBIOS writes the keys of a USB keyboard into the BIOS buffer itself). This ends at the take-over of the keyboard's controller, as record 0002, sections 4.3, 4.4 and 4.6, describe each controller's: from then until the HID core has attached the keyboard, inside INIT's boot loop, no key is seen; after it, keys come through the keyboard controller as section 1. Two keyboards are never served at once for one device, since the BIOS has lost the controller before the core starts it.
- **A key held across the take-over.** The BIOS never sees its release from the device. The shift flags at 40:17h then keep a modifier that was down; the HID core's first report after attach carries the true state, and a modifier still held is sent as pressed again, one let go meanwhile is not sent as released (the core knows no earlier state). Not read; a limit as built (question K5).
- **A keyboard on a controller the driver does not take** stays the BIOS's.

**The keyboard controller must take command `D2h`.** The method needs a keyboard controller, real or emulated in the chipset, that puts the byte of `D2h` into its output buffer and raises IRQ 1. A machine with no keyboard controller at all, or one whose controller exists only as the BIOS's emulation over the same USB controllers and goes away with the take-over, shows no key from this driver; so does a controller that ignores `D2h` (WINUSB's manual names none; not read on a machine). This is WINUSB's limit, kept (question K1).

Built since, for a machine with no keyboard controller at all (maintainers'
decision: in the first release, take no controller there). INIT, before it
loads the image or writes to any controller, looks for an ACPI 2.0 or later
FADT (the tables read below 1 MB directly, else through `INT 15h` `AH=87h`)
and its `IAPC_BOOT_ARCH`, bit 1, "8042" (`src/dos/rdcukbc.inc`). Where the
bit is set the driver loads. Where it is clear the driver does not load,
whatever port `64h` answers: a BIOS may emulate the port over the very USB
controllers the driver would take. Where no such table is read (ACPI 1.0 has
only reserved bits there; a short table or a wrong checksum is no table),
port `64h` is read 32 times with about a millisecond between the reads, and
the driver does not load where every read is `FFh`. It says so and leaves USB
to the BIOS, so that the BIOS keeps the keyboard it serves. A PC that has a
keyboard controller and a FADT with the bit clear is refused too.
Limits, accepted: a FADT that cannot be read leaves port `64h` deciding; a
FADT past the 64th entry of an XSDT (the 128th of an RSDT) is not seen; and a
root table above 4096 bytes or a FADT above 1024 is not read at all.
`/HC:`, naming the controllers to serve, loads it all the same;
`/NOHC:` alone does not. It applies under `/WIN` too: USB would be off
again when Windows ends, and the keyboard with it. Where no table says, a
controller that only the BIOS emulates answers
other than `FFh` and is left to the case above. Where DOS was started from a
USB disk by `RDCUBOOT.BIN`, the loader has taken the controllers before this
and goes on serving the disk; the driver's refusal does not give the
keyboard back. Host test `tests/dos-host/kbcmodel.py`; guest readings owed.

**The PS/2 keyboard** on the same controller is left working: its bytes and the queue's take turns in the one output buffer, the queue waiting while the buffer is full (`kq_drain` tests bits 0 and 1 of port 64h).

**The lights.** The BIOS changes the lock state at 40:17h in its INT 09h handler and sends it to the PS/2 keyboard itself; the driver copies the same state to every USB keyboard. Where there is no PS/2 keyboard the BIOS's own command to it times out in the BIOS, at each lock key; how long is the BIOS's. Not read on a machine.

**Ctrl+Alt+Del** from a USB keyboard reaches the BIOS as from a PS/2 one, and the BIOS restarts; the controllers are not handed back first (task 1.3, record 0002, section 7.3, not built).

## 6. The mouse: WINUSB's DOS path, arrived as a second step

Adopted for the work, open to the maintainers (question K6, option (a)): WINUSB's DOS mouse path arrives by the same method, after the keyboard. Roadmap tasks 2.3 and 2.4, on the DOS host.

**How WINUSB presents a USB mouse to DOS** (`platdos.c` 276-311 and 529-627; `winstor.asm` 308-333, 818-858, 1206-1426, 2245-2249):

| Path | Where | What it does |
|---|---|---|
| A DOS mouse driver for a PS/2 mouse | `ps2_flush` (530-584), the INT 15h hook `int15` (820-858), `int74` (2245-2249) | The motion and buttons as PS/2 packets of three bytes (four with the wheel, where the flag `CBF_WHEEL4` is set, which only WINUSB's Windows mouse driver sets), each byte with the keyboard controller's command `D3h` (write the auxiliary output buffer) through the keyboard's queue, so the BIOS's own IRQ 12 handler gives them to the driver that enabled the BIOS's pointing device. Sent only while that device is enabled, which the INT 15h hook reads from function `C2h` (`00h` with BH nonzero: enabled; `01h`, `05h`, or `00h` with BH zero: not), flag `CBF_AUXBIOS`; otherwise the motion is dropped, so that bytes nobody reads cannot fill the controller. INT 74h is hooked to put the next queued byte in after the BIOS has read one, as INT 09h |
| WINUSB's own INT 33h provider | `int33`, `m33_pull` (1212-1426), its state (308-333) | Functions `00h` to `08h`, `0Bh`, `0Ch` (the handler is stored and never called), `11h` (the wheel, CuteMouse's call) and `24h`, in the 16-bit driver. It keeps a position within the limits set (640 by 200 at reset) from a mailbox the core fills (`mb_dx`, `mb_dy`, `mb_dz`, `mb_btn`), read at each call. The first reset (`00h`) of a client sets `CBF_MBOX`, from which the core fills the mailbox and sends no packet. A DOS mouse driver loaded later hooks INT 33h ahead of it, so the provider is never reset and the packets go to that driver |
| The wheel as cursor keys | `wheel_to_keys` (292-311) | Each notch as three Up or Down key strokes (`E0 48`, `E0 50`) through the keyboard's queue, at most four notches a report, unless a client took the wheel by INT 33h `11h` |
| A tablet | `plat_mouse_abs` (604-627) | With the mailbox, the position as it is (`mb_absx`, `mb_absy`, which the INT 33h provider does not read: it is WINUSB's Windows mouse driver's); otherwise relative motion made from the change of position, 1,024 steps across |

**What arrives:** all four, as WINUSB's lines: into `src/dos/rdcukq.c` `clamp`, `wheel_to_keys`, `ps2_flush`, `plat_mouse`, `plat_mouse_abs` and their state (`platdos.c` 21-23, 276-311, 529-627); into `rdcudos.asm` the INT 33h provider and its state, `int15`, `int74` and the three hooks at INIT (`winstor.asm` 271-272, 308-333, 818-858, 1206-1426, 2245-2249, 4333-4348). The changes, each an edit of the range map with its reason:

1. **The mailbox and the flags are this repository's block,** beside the keyboard's queue in `rdcures.inc` (the flags word, the wheel word, `mb_dx` to `mb_absy`), not WINUSB's control block (D28): in the image `cb` already is that block (section 3, change 1), so the C lines arrive unedited; in the provider the eight lines that name the mailbox by its offset in WINUSB's control block (`cb+300`, `cb+304` to `cb+309`) name this block's fields. `CB_FLAGS` is the flags word's offset from `cb`, as the queue's names are.
2. **The PS/2 touchpad's lines are left out** (D4): in `int15` (823-832, 846-857), in `ps2_flush` (552-558), and the INT 74h hook that queues a touchpad's bytes (2132-2243), of which only the plain hook (2245-2249) arrives.
3. **`/SPEED` and `/NOKBC` are not carried yet** (tasks 2.6, 2.7): the call of `mouse_speed` is deleted, and the two tests of `/NOKBC` become tests that the block was given, as in `plat_key`. Since carried: `/SPEED` by section 6.2, `/NOKBC` by section 6.3.
4. **Written new,** in `rdcuhid.c`: `OsMouseInput` keeps the buttons from the HID core's transitions (left 1, right 2, middle 4, fourth 8, fifth 16, WINUSB's order) and calls `plat_mouse` or, for an absolute pointer, `plat_mouse_abs`, with the wheel in notches, positive away from the user, as both sides have it.

Kept as WINUSB has them, and to be read: the provider's event handler of function `0Ch` never called; the provider's two-button answer; the mailbox read and cleared by the provider in two steps, between which a poll can add motion that is then lost; no pacing of the mouse's bytes (section 3, change 8, is the keyboard's). A tablet's lines were kept as WINUSB has them too (its Y made relative as `abs_y - y`, its position unread by the provider) until they were read; section 6.1 changes them.

**New assembly** (D43): the block's fields and equates in `rdcures.inc` (`CBF_WHEEL4`, `CBF_AUXWIN`, `CBF_AUXBIOS`, `CBF_MBOX` with WINUSB's values, `winapi.h` 70-73); nothing else.

**What it costs:** the resident part of `RDCUDOS.SYS` 8,395 bytes before, 9,195 after, 800 more (the INT 33h provider and its state, `int15`, `int74`, the flags and the mailbox); `RDCUCORE.BIN` 117,668 bytes before, 119,088 after, 1,420 more.

**Found while it was read, and what was done:**

- **The HID core needs plain `char` signed.** Open Watcom's plain `char` is unsigned; the HID core, written for compilers where it is signed, then read a mouse's motion to the left and up as large motion to the right and down (QEMU's mouse, in report protocol: -5 arrived as 251; the boot protocol path casts through `CHAR` as well). The build now compiles the HID core's two files with `-j` (plain `char` signed); nothing of rdc-usb-class-drivers is changed. That its code depends on this is a finding for that repository (question K8); rdc-usb-core's files and the storage core are compiled as before and were not looked at for it. Since then rdc-usb-class-drivers' HID core no longer depends on it (its commit `ada271b`: `MouseReport` and `SignExtend` cast through `signed char`; its record 0005, section 9), `src/dos/class.commit` names that commit and the build compiles the two files with the options of the others, without `-j`: the image is the same, byte for byte, as the one built with `-j` from the commit before, and the mouse was read once more (`docs/testing/dos-host-usb-mouse.md`, "After the HID core's change").
- **A USB mouse that the BIOS found at boot, with a DOS mouse driver.** SeaBIOS, finding a USB mouse at boot, serves its pointing device calls (INT 15h `C2h`) from its own USB driver, and its IRQ 12 handler throws away what comes from the keyboard controller's auxiliary port while its own record of the controller's command byte has the auxiliary interrupt off. After the take-over its USB mouse is gone, the DOS mouse driver's enabling call still succeeds, WINUSB's packets are written and read, and the driver gets none: read in QEMU (the trace shows each byte of each packet read once; the DOS mouse driver's position did not move). With the mouse plugged in after the prompt, so that SeaBIOS found none, the same driver got the packets. This is the BIOS's, and WINUSB's method has the same limit there (not read on WINUSB); the driver's own INT 33h provider is not affected. A limit as built (question K9).
- **A tablet, read later** (`docs/testing/dos-host-hid-reread.md`; QEMU's `usb-tablet`, emulator readings). With the driver's INT 33h provider its motion reaches no program: the position goes to `mb_absx` and `mb_absy`, which the provider does not read, and a wheel notch is not made into cursor keys in that branch; the buttons arrive. With a DOS mouse driver (the tablet plugged in after the prompt) the motion arrives as relative motion with the vertical direction reversed (`abs_y - y` handed to `plat_mouse`, which takes motion down as positive). Both are WINUSB's lines as they arrived, named above as to be read; WINUSB itself was not read with a tablet. Whether they stay is the roadmap's question 71; section 6.1 reads WINUSB itself and changes both, adopted for the work. The limit with a USB mouse the BIOS found at boot was read again on the later build, on MS-DOS 6.22 and FreeDOS 1.4, and stands (question K9).

### 6.1 A tablet under DOS

**Adopted for the work, open to the maintainers** (question K10, the roadmap's question 71, its option (b)); the options are at the end of this record. Roadmap task 2.4, on the DOS host. It follows the readings of `docs/testing/dos-host-hid-reread.md`, in which a tablet moved nothing with the driver's INT 33h provider and moved the wrong way vertically with a DOS mouse driver.

**What WINUSB 1.2 does with a tablet in DOS,** by its source at `931b07f` and by a reading of WINUSB itself (`docs/testing/dos-host-tablet.md`):

| Path | Where | What WINUSB does |
|---|---|---|
| The position, from the HID report | `hid.c` `mouse_report` (178-189) | Each axis less its logical minimum, made 0 to 65,535 across; no axis is turned round, so Y grows downwards as the device reports it. Handed to `plat_mouse_abs` |
| With the mailbox (`CBF_MBOX`) | `platdos.c` `plat_mouse_abs` (607-616) | The position into `mb_absx` and `mb_absy`, bit 0 of `mb_flags` set, the wheel counted into the mailbox, the buttons kept. No relative motion is made, and the wheel is not made into cursor keys here (`plat_mouse`, 591-592, makes them for a mouse) |
| Who reads `mb_absx` and `mb_absy` | `win/winmouse.asm` 1141-1146 | WINUSB's Windows mouse driver alone, in its timer hook for standard mode, which then moves the Windows pointer to the position. It sets `CBF_MBOX` through the driver's interface (`winstor.asm` 936-941). `winapi.h` 198, 210-211 name the fields |
| WINUSB's own INT 33h provider | `winstor.asm` `m33_pull` (1212-1286), `int33` | Reads `mb_dx`, `mb_dy`, `mb_dz` and `mb_btn` only. Its reset sets the same `CBF_MBOX` (1328), so from the first reset of a DOS program a tablet's position goes where the provider never looks |
| Without the mailbox | `plat_mouse_abs` (617-626) | Each axis divided by 64 (1,024 steps across), the change since the report before handed to `plat_mouse` as `x - abs_x` and `abs_y - y`. `plat_mouse` takes motion down as positive (`hid.c` 190 hands it a mouse's Y as reported; `ps2_flush`, 568, negates it for the PS/2 packet, whose Y is positive upwards), so a tablet moved down is sent as motion up |
| WINUSB's manual | `MANUAL.md`, "Tablets / touch screens" | "In DOS the absolute position becomes relative PS/2 motion" |

So neither behaviour is a consumer that failed to arrive, and neither is an edit made here: `mb_absx` and `mb_absy` have one reader in WINUSB, its Windows mouse driver (roadmap task 6.2, not arrived, and not a DOS program's path), and the sign is WINUSB's line, which arrived unedited (the range map's row for `platdos.c` 529-627 had no edit of line 624). WINUSB 1.2 itself, read in QEMU with its `usb-tablet`, does both: no motion and no wheel keys with its provider, and with CuteMouse motion right as right and motion down as up, where a `usb-mouse` in the same reading moved down as down. The baseline had read the first already (`docs/testing/winusb-1.2-baseline.md`, finding 6).

**What a tablet does here.**

- **With the driver's INT 33h provider:** the position is the pointer's position. The provider maps each axis of the tablet onto the limits a client set (function `07h` and `08h`; 0 to 639 and 0 to 199 after a reset): position = minimum + (maximum - minimum) x tablet / 65,536, rounded to the nearest step, so the tablet's corners are the limits' corners. The change of the provider's position is added to the motion counters of function `0Bh`, in the same units as the position, as the provider counts a mouse (one count a step). The position is taken at the provider's next call after a report, as a mouse's motion is.
- **With a DOS mouse driver** (the BIOS's pointing device enabled, the packets' path): relative motion made from the change of position, 1,024 steps across each axis as WINUSB makes it, with motion down as motion down.
- **The wheel:** as for a mouse on both paths: three Up or Down key strokes a notch through the keyboard's queue, unless a client took the wheel by INT 33h function `11h`, which then reads it from the provider.
- **The buttons:** as before, the mouse's.

**The changes, each a departure from the parent made after arrival,** each an edit of `scripts/arrival/dos-ranges.json` with its reason:

- **T1. The provider reads the position** (`rdcudos.asm`, `m33_pull`, after the mouse's motion is folded in and before the buttons; inserted after WINUSB's line 1248). When bit 0 of `mb_flags` is set it is cleared, and then, for each axis whose maximum is not below its minimum, `mb_absx` or `mb_absy` is multiplied by the width of the limits, rounded, and added to the minimum; the difference from the old position goes to the counter. The bit is cleared before the words are read, so a position the image writes meanwhile is read at the next call. Why: without it the provider, which is how a DOS program gets a pointer when no DOS mouse driver is loaded, shows a tablet as a mouse that never moves; WINUSB's manual promises motion in DOS.
- **T2. A tablet's wheel notch becomes cursor keys in the mailbox branch** (`rdcukq.c`, `plat_mouse_abs`, inserted after WINUSB's line 610: the test and call `plat_mouse` has). Why: the branch returns before `plat_mouse`, so the wheel of a tablet did nothing with the provider unless a client had taken the wheel.
- **T3. The vertical sign** (`rdcukq.c`, `plat_mouse_abs`, WINUSB's line 624): `y - abs_y` in place of `abs_y - y`. Why: `plat_mouse` takes motion down as positive.

What stays WINUSB's: the mailbox's fields and their meaning (the Windows mouse driver of task 6.2 will read the same `mb_absx`, `mb_absy` and bit 0, and whichever of it and the provider has set `CBF_MBOX` reads them; the two are not clients at once, since Windows 3.x's driver takes the mailbox by the interface and the provider serves Windows 1 and 2 and DOS programs); the 1,024 steps of the packets' path; the provider's other functions.

**Limits, as built:**

- With a DOS mouse driver the pointer is that driver's and only follows the changes: where the driver stops its pointer at an edge, or applies its own speed curve, the pointer and the tablet drift apart, as with any relative path. The provider has no such drift. A tablet present at boot with a DOS mouse driver has the limit of question K9 as a mouse has.
- After function `00h` (reset) the provider's position is the middle, and after function `04h` the position the client set, until the tablet next reports; a tablet that is not touched does not report.
- With a mouse and a tablet both attached and the provider, the mouse moves the position and the tablet's next report replaces it.
- A tablet finer than the limits loses nothing in position; the counters of function `0Bh` count steps of the limits, so a program that integrates them itself sees the tablet's motion at the limits' resolution, not the tablet's.

**New assembly** (D43): T1's lines in `m33_pull`, 27 instructions and two labels (`.ay`, `.na`): a test and a clear of `mb_flags`, and for each axis two loads, a compare and branch, `sub`, `mul` by the mailbox word, `add ax, 8000h` and `adc dx, cx` for the rounding and the minimum, and the counter's and the position's update. They use the registers `m33_pull` already saves, read the block's fields by name as change 1 of this section has the mailbox, and call nothing. Nothing else is new assembly.

**What it costs:** the resident part of `RDCUDOS.SYS` 9,195 bytes before, 9,295 after, 100 more; `RDCUCORE.BIN` 119,344 bytes before, 119,376 after, 32 more.

**How it is tested:** `tests/dos-host/hostrun.py --part 7 --usb tablet`, QEMU's `usb-tablet`, with the provider and with CuteMouse (the tablet plugged in after the prompt), on UHCI and xHCI, MS-DOS 6.22 and FreeDOS 1.4: with the provider the position against the tablet's own scaled to 0 to 639 and 0 to 199, the counters against the change of position, the tablet's two corners, the middle and the corners again within limits the reader sets (`MREAD L`: 100 to 299 and 50 to 149), the wheel's key strokes; with CuteMouse both axes following the motion and the wheel's key strokes; and a `usb-mouse` on each path, since T1 is in the provider's path of every pointer and T2 and T3 are beside the mouse's lines. WINUSB 1.2 itself is read once with `--winusb` for the parent's behaviour. Recorded in `docs/testing/dos-host-tablet.md`.

### 6.2 The pointer speed: WINUSB's `/SPEED:n`

Adopted for the work, open to the maintainers (the switch's name is decided: question K11, the roadmap's question 80). Roadmap task 2.6. WINUSB's lines were left out when the mouse arrived (section 6, change 3); they arrive now by the same method.

**What WINUSB has** (`winstor.asm` 4626-4659 and 4743-4769; `winlib.c` 247-265; `platdos.c` 590):

| Part | Where | What it does |
|---|---|---|
| The switches' loop | `parse_cmdline`, 4626-4659 | After the driver's path, each `/` or `-` starts a switch; its text up to the next blank or `/`, at most 31 characters, in capitals, is the token |
| `/SPEED:n` | 4743-4769 | `n` read as a decimal number, held to 25 to 400, halved and kept in a byte of its control block (`struct windos`, `mspeed`; 0 means 100 percent) |
| The scaling | `mouse_speed`, `winlib.c` 247-265 | The relative motion of a report multiplied by the percentage and divided by 100, the remainders of both axes kept for the next report, so that slow motion is not lost; nothing done at 0 or 100 |
| Where it is applied | `plat_mouse`, `platdos.c` 590 | Before the motion is added up: so both the PS/2 packets for a DOS mouse driver and the mailbox of the driver's own INT 33h provider carry the scaled motion, and a tablet's motion made relative for a DOS mouse driver passes through it too |

A tablet's position given to the INT 33h provider (section 6.1) is a position and is not scaled; the wheel and the buttons are not scaled. WINUSB can also set the speed while it runs, through its programming interface (`usb.c` 1074-1079, its option 5), with which USBTREE saves it: that comes with the programming interface (task 1.9), not here.

**What arrives,** each a range or an edit of `scripts/arrival/dos-ranges.json`:

1. **The loop and `/SPEED:n`** into `parse_cmdline` of `rdcudos.asm`, where they were left out. One line changed: the byte goes to the init entry's parameters (`p_mspeed`, a new parameter after `p_kq_lin`), not to WINUSB's control block (D28). One line added: after `/SPEED:n` the loop takes the next token, where WINUSB goes on to `/Q`, `/R:n` and its table; `/R:n` stays with `rdcuinit.inc`'s own lines (record 0002, section 4.5), and the table arrives with its first switch (section 6.3).
2. **`mouse_speed`** into a new file of the body, `src/common/rdcuspd.c` (record 0001, question 2, option (a): the pointer speed is a PC and driver matter, here in `src/common`), with `rdcuspd.h` written new. `winlib.c` becomes the map's seventh source; its other lines are left out, replaced by rdc-usb-core's formatter, log and pool (D28). Two edits: WINUSB's `WIN_USB` conditional and its other branch deleted, and the percentage read from the file's own variable `rdcu_mspeed`, which the host sets from the parameter.
3. **The call in `plat_mouse`** (`platdos.c` 590) comes back: the edit that deleted it is removed from the map.

**Written new:** `rdcu_hid_init` sets `rdcu_mspeed` from the parameter; `rdcu_hid_register` logs `dos: hid: /SPEED: pointer speed n percent` when it is set. No new assembly beyond the parameter's one line.

**What a user sees:** `DEVICE=RDCUDOS.SYS /SPEED:50` halves the pointer's motion, `/SPEED:200` doubles it; a value below 25 is taken as 25 and one above 400 as 400, and a value that is no number as 25 (WINUSB's lines read no digit as 0 and hold it to 25). The byte keeps half the percentage, so an odd percentage is one less: the least speed is 24 percent. Nothing is printed for a value out of range.

**How it is tested:** `tests/dos-host/readrun.py --scenario speed`: QEMU's `usb-mouse` moved by the same amount with the switch absent and at several percentages, the ends and a value beyond each among them, the motion counters of INT 33h function `0Bh` read by `MREAD` with the driver's provider and with CuteMouse (the mouse plugged in after the prompt, question K9); MS-DOS 6.22 and FreeDOS 1.4; `docs/testing/dos-host-switches.md`.

### 6.3 Two switches that leave input alone: WINUSB's `/NOHID` and `/NOKBC`

Adopted for the work, open to the maintainers; the names are decided (question K11, the roadmap's question 80), and what "left alone" means is decided as WINUSB has it for now, to be taken up again with the design record of task 1.11 (question K12, the roadmap's question 81). Under amended D12, Setup refuses WINUSB. The DOS driver selects its controllers as record 0008, section 11 describes. Roadmap task 2.7. WINUSB's lines were left out at arrival (section 3, change 2; section 6, change 3); they arrive now.

**What WINUSB has** (`winstor.asm` 66, 69, 4795-4830, 4922-4931, 4995; `hid.c` 432; `platdos.c` 267, 589, 606; `winapi.h` 105, 108):

| Switch | Where | What it does |
|---|---|---|
| The table of switches | `parse_cmdline`, 4795-4830; `optab`, 4922 to 4995 | A token that is no switch with a value is looked up in a table of names, each with a bit of the options word `OPT_`; a token found in neither of its two tables is passed over without a message |
| `/NOHID` (`OPT_NOHID`, `0080h`) | `hid_probe`, `hid.c` 432 | The HID driver refuses every device: no USB keyboard, mouse, tablet or touchpad is bound. The controllers are started and taken from the BIOS all the same, so a USB keyboard the BIOS served stops typing when the driver loads |
| `/NOKBC` (`OPT_NOKBC`, `0400h`) | `plat_key`, `plat_mouse`, `plat_mouse_abs`, `platdos.c` 267, 589, 606 | The three return at once: no byte is written to the keyboard controller, and, since `plat_mouse` is also what fills the mailbox, nothing reaches the driver's INT 33h provider either. The devices are still bound and polled, and the lock keys' lights still follow the BIOS's state |

So neither switch leaves a device with the BIOS: once the driver has a controller, the BIOS's own USB keyboard and mouse on it are gone (section 5), with or without the switch. WINUSB's manual has them as "no keyboard / mouse" and "no 8042 injection in DOS" (`MANUAL.md` 468-469, "Options"), and names `/NOKBC` among the things to try where a BIOS's own keyboard emulation keeps running after the take-over and disturbs a notebook's PS/2 keyboard (its lines 963-966).

Amended: with `/NOKBC`, USB mouse movement and buttons still reach the mailbox, so programs using the driver's INT 33h mouse get them, as the manuals say; no PS/2 packet and no keystroke is written to the keyboard controller. The table above records the earlier returns.

**What arrives,** each a range or an edit of the map:

1. **The table's walk** into `parse_cmdline` after `/SPEED:n`, where section 6.2 had the loop take the next token: that added line goes. WINUSB's second options word and its second table (`OPT2_`: its touchpad, relocation and audio switches) are not carried, so the walk has one table: five lines deleted, the five that go on to the second table replaced by one (at the table's end the loop takes the next token), and the bit is set in the init entry's parameters (`p_opts`, a new parameter) in place of WINUSB's control block (D28).
2. **The table,** after the token's buffer: its label, the rows `NOHID` and `NOKBC`, and its end; and the two equates `OPT_NOHID` and `OPT_NOKBC` with WINUSB's values. WINUSB's other rows stay left out, each with its task.
3. **The three tests of `/NOKBC`** in `rdcukq.c` come back: they had become tests that the queue's block was given; they now test that and the image's options word, `rdcu_opts`, set from the parameters in the init entry.

**Written new:** in `rdcutest.h` the parameter `opts`, the two values (WINUSB's, `winapi.h` 105 and 108) and `rdcu_opts`; in `rdcuhid.c`, `rdcu_hid_register` does not register the HID core's class row with `/NOHID`, which is where WINUSB's `hid_probe` refuses (the HID core is rdc-usb-class-drivers', unmodified, and has no such test), and logs `dos: hid: /NOHID: USB keyboards and mice are not driven` or `dos: hid: /NOKBC: nothing is written to the keyboard controller`. Nothing is printed on the screen for either switch. No new assembly beyond the parameter's line.

**Kept as WINUSB has them, and read:** the hooks of INT 09h, 15h, 16h, 33h and 74h are installed whatever the switches say, so with either switch the driver's INT 33h provider still answers a reset with "mouse installed" and then never moves; a switch the driver does not know is passed over silently.

**What it costs:** in section 7's test record.

**How it is tested:** `tests/dos-host/readrun.py --scenario nohid` and `--scenario nokbc`, MS-DOS 6.22 and FreeDOS 1.4, QEMU's UHCI and xHCI: with `/NOHID` no keyboard or mouse bound, a line typed on the USB keyboard not seen, the PS/2 keyboard typing, a stick still given its letter; with `/NOKBC` the devices bound and their events counted, no `D2h` and no `D3h` byte in QEMU's trace of the keyboard controller, the PS/2 keyboard typing and a PS/2 mouse moving with CuteMouse, the USB keyboard's lights still following Caps Lock; `docs/testing/dos-host-switches.md`.

### 6.4 The packets beside the mailbox while the BIOS's pointing device is enabled

**Adopted for the work, open to the maintainers** (question K13, the roadmap's question 74, its option (b)); built as an experiment, whose readings held (`docs/testing/dos-host-packets-beside-mailbox.md`). Roadmap tasks 5.2 and 2.3. It follows issue 0003: Windows 2.03's pointer does not follow a USB mouse.

**What WINUSB's lines do** (`platdos.c` `ps2_flush`, 530-584, as they arrived): the mailbox comes first. Once any client has reset the driver's INT 33h provider (`CBF_MBOX`, set by `winstor.asm` 1328 and never cleared in the DOS path) every report's motion goes into the mailbox and the function returns (534-551); the test of whether the BIOS's pointing device is enabled (`CBF_AUXBIOS`, 559) and the packets (567-582) are never reached again.

**Who is caught by that,** read with a resident test program that logs the calls (`docs/testing/dos-host-win2-xhci-trace.md`): Windows 2.03's own mouse driver, as Setup installs it, makes INT 33h `14h` and `00h` (to quiet a DOS mouse driver) and then takes the mouse from the BIOS's pointing device: INT 15h `C205h`, `C201h`, `C203h`, `C207h` (its handler), `C200h` (enable), `C206h`, `C202h`. It never calls INT 33h again. The reset sets the mailbox's flag before the enabling call, so the driver fills a mailbox nobody reads and the handler Windows set gets no packet. The same order catches a DOS mouse driver loaded after any program has reset the provider: the flag stays, and that driver gets nothing.

**What changes:** while the BIOS's pointing device is enabled, a report's motion and buttons are written as PS/2 packets as well as put into the mailbox. With the device not enabled the mailbox alone is filled, as WINUSB's lines have it; without the mailbox's flag nothing changes.

| The provider reset (`CBF_MBOX`) | The BIOS's pointing device enabled (`CBF_AUXBIOS`) | WINUSB 1.2 and before | With this section |
|---|---|---|---|
| no | no | the motion dropped | the same |
| no | yes | packets | the same |
| yes | no | the mailbox | the same |
| yes | yes | the mailbox | the mailbox and packets |

**No motion is counted twice,** because no reader has both: a program reads the pointer either from a DOS mouse driver, whose INT 33h is ahead of the provider's and which gets the packets, or from the provider, which reads the mailbox. Windows 2.03 takes the packets through its handler; a DOS program started from it calls INT 33h and gets the provider and the mailbox. The mailbox takes each report's motion once: where the keyboard controller's queue has no room and part of the motion waits for the next report's packets, that part is not added to the mailbox again.

**The changes, each a departure from the parent made after arrival,** each an edit of `scripts/arrival/dos-ranges.json` with its reason, all in `ps2_flush` of `src/dos/rdcukq.c`:

- **M1. The mailbox's branch ends only where the pointing device is not enabled** (inserted after WINUSB's lines 545 and 550: the lines that clear the motion and return, 546-550, inside a test of `CBF_AUXBIOS`). With the device enabled the function goes on to the packets' loop, which the test at 559 lets through.
- **M2. The mailbox takes what it has not yet taken** (WINUSB's lines 537-539: each sum less the part of the waiting motion already put into the mailbox, kept in three new variables that are set after the packets' loop, inserted after 582, and are zero in the mailbox's branch otherwise).

What stays WINUSB's: the test of `CBF_AUXWIN`, which only its Windows 3.x mouse driver sets; the packets' form and their path through the queue; the wheel, which a packet carries only with `CBF_WHEEL4` and which becomes cursor keys as before; the provider. A tablet is not part of this: with the mailbox it gives its position to the provider and its buttons and wheel to `ps2_flush` (section 6.1), so under Windows 2.03 a tablet's buttons would reach Windows and its motion would not.

**Limits, as built:** a USB mouse the BIOS found at boot is not helped (question K9): SeaBIOS then throws away what the auxiliary port gives, packets included. The packets fill the keyboard controller's queue only while somebody has enabled the pointing device, as before.

**No new assembly.**

**How it is tested:** `tests/dos-host/readrun.py --scenario win` with the mouse plugged in at the prompt, on Windows 2.03 and 1.04: the pointer's picture after the USB mouse moved, a click (a menu opened by the left button), the bytes written with `D3h` in QEMU's trace; a DOS program started from Windows 2.03 reading INT 33h, its counters the motion made, once. And that nothing else moved: the mouse's readings of `hostrun.py --part 7` with the provider and with CuteMouse, and `readrun.py --scenario speed`, whose counters must be exactly the motion (a motion counted twice would double them), on MS-DOS 6.22 and FreeDOS 1.4; a DOS mouse driver loaded after a program has reset the provider. If a reading fails, the change is taken out again and the record says why.

**What it costs:** `RDCUCORE.BIN` 120,408 bytes before, 120,520 after, 112 more; nothing in `RDCUDOS.SYS`.

**Read in QEMU** (`docs/testing/dos-host-packets-beside-mailbox.md`; emulator readings, each configuration once): Windows 2.03's pointer follows a USB mouse plugged in at the prompt on UHCI, OHCI and xHCI, to the place the PS/2 mouse takes it for the same motion, and a click of the left button opens a menu; a DOS program started from Windows reads the same motions from INT 33h, each once; CuteMouse loaded after a reset of the provider gets the mouse, where on the build before it got nothing; the earlier mouse and tablet readings in DOS are as they were. A mouse present at boot and Windows 1.04 are as before.

### 6.5 A reset gives the wheel back to the cursor keys

**Adopted for the work, open to the maintainers** (question K14, the roadmap's question 72, its option (b)). Roadmap task 2.3. It follows issue 0001.

**What WINUSB's lines do** (`winstor.asm` 1327-1341 and 1405-1413, as they arrived): function `11h` sets the provider's wheel mode (`m33_wmode`) and bit 0 of the wheel word the image reads, after which the image makes no cursor keys of a notch; the reset, function `00h`, sets the position, the limits, the buttons, the show count and the handler, and neither of those. Nothing else clears them. WINUSB's comment at function `11h` says the cursor keys stop "for this client"; as its lines stand they stop for every later client until the machine restarts.

**What changes:** function `00h` clears the wheel mode and bit 0 of the wheel word. Every mouse program resets the provider when it starts, so each program starts with the wheel as cursor keys and takes the wheel by its own call of function `11h`, as CuteMouse's interface has it.

- **W1.** Two instructions in `.reset` of `rdcudos.asm` (inserted after WINUSB's line 1338): `mov byte [m33_wmode], 0` and `and word [cs:mq_wheelctl], 0FFFEh`. A departure from the parent after arrival, an edit of the range map with its reason.

What stays WINUSB's: the wheel's count for a client that took it (function `03h`, BH), which is not cleared by the reset or by function `11h`, so a client that takes the wheel reads at its first call the notches made since the last such reading; function `21h` (the software reset), which the provider does not have.

**New assembly** (D43): W1's two instructions, in the provider's own data segment and block, calling nothing.

**How it is tested:** `tests/dos-host/readrun.py --scenario wheel`: `MREAD R` and a notch (three key strokes), `MREAD W` and two notches (the count in BH, no key stroke), then `MREAD R` again and a notch: three key strokes again, where issue 0001 read none; then `MREAD W` once more, the wheel taken again. MS-DOS 6.22 on UHCI and FreeDOS 1.4 on xHCI, as the issue was read.

**What it costs:** the resident part of `RDCUDOS.SYS` 9,295 bytes before, 9,303 after, 8 more; the file 22,160 bytes as before.

**Read in QEMU** (`docs/testing/dos-host-wheel-reset.md`; emulator readings, each once): after a program's wheel call a reset and a notch give three Up strokes again, and the wheel call made once more takes the wheel again, on both; 39 of 39 checks each.

### 6.6 The BIOS's pointing device calls answered by the driver (decided)

Decided by the maintainers (the roadmap's question 83, D52, answering question K9, the roadmap's question 70): the driver answers the BIOS's pointing device calls itself, INT 15h `C2h` served after the take-over, so that a DOS mouse driver gets a USB mouse that was present at boot; a departure from WINUSB. Roadmap task 2.3.

**What WINUSB's hook does** (`winstor.asm` `int15`, 818-858, as it arrived): it watches function `00h` (enable or disable), `01h` and `05h` (reset and initialise leave the device disabled) and keeps one flag, `CBF_AUXBIOS`, then passes every call to the BIOS. While the flag is set the image writes each report as a PS/2 packet to the keyboard controller's auxiliary port (command `D3h`); the BIOS's own IRQ 12 handler collects the bytes and calls the handler the client gave it by function `07h`. For its PS/2 touchpad WINUSB does more (lines 823-832 and 846-857, and `aux_deliver`, 2209-2243, called after each poll, 2095-2097; all left out here, D4): it keeps the handler of function `07h` and gives the touchpad's packets to it by a far call of its own. Its USB mouse path has no such part.

**Where that fails** (section 6, "A USB mouse that the BIOS found at boot"): the packets reach the client only through the BIOS's IRQ 12 handler. SeaBIOS, having found a USB mouse at boot, serves the calls from its own USB driver, never turns the auxiliary interrupt on, and throws away what the auxiliary port gives; after the take-over its USB mouse is gone and the client gets nothing. A BIOS with no pointing device at all fails the calls, and a DOS mouse driver then finds no mouse (not read: QEMU's machine always has one).

**What changes:** the driver keeps the client's handler and has it called itself, and answers the calls the BIOS fails.

- **Which calls.** All of AH = `C2h` go through `c2_serve` (`rdcuc2.inc`, written new) after WINUSB's lines have kept their flag. Function `07h`: the handler's address (ES:BX) is kept, a null address forgets it. Every call is then passed to the BIOS, so that a pointing device the BIOS serves through the keyboard controller, a PS/2 mouse, is set up as before. Where the BIOS answers without an error its answer is returned. Where it answers with an error, the call is answered here for functions `00h` to `07h` with valid arguments: `00h` enable (refused with AH `05h` while no handler is kept, as the BIOS has it) and disable; `01h` reset (BH `00h`, BL `AAh`); `02h` the sample rate and `03h` the resolution, kept; `04h` the device type (BH `00h`); `05h` initialise, for packages of three bytes; `06h` the status (BL bit 5 enabled, bit 4 the scaling; CL the resolution, DL the rate) and the scaling; `07h`. An argument out of range, and any other function, keeps the BIOS's error.
- **How the handler is called.** As the BIOS calls it (the convention of the IBM PS/2 BIOS's pointing device interface, which SeaBIOS's `invoke_mouse_handler` follows): a far call with four words pushed, the status (the first byte of a PS/2 packet: the buttons in bits 0 to 2, bit 3 set, the signs in bits 4 and 5), X, Y (positive upwards) and 0, the high bytes 0; the caller takes the four words off the stack; the handler returns far. Every register is saved round the call, and interrupts are enabled in it, as the BIOS has them.
- **Inside an INT 74h.** The BIOS calls the handler from its handler of IRQ 12, INT 74h, and a mouse driver may count on that. Microsoft's do (read in `MOUSE.COM` 8.20 of Windows 3.1 as it runs; Windows 2.03's own mouse driver behaves the same): the handler they give the BIOS takes the buttons and only notes the motion, and their own hook of INT 74h, after the BIOS's handler has returned to it, adds the motion to the position and the counters. Called outside an INT 74h they showed the buttons and no motion, as the first build of this section did. So for each packet the driver makes an INT 74h by software (`c2_run`): it runs through every hook of the vector down to this driver's own (`int74`, WINUSB's, hooked at INIT), which, finding the interrupt to be its own (`c2_sim`), calls the handler with the packet (`c2_irq`) and returns; the BIOS's handler is not called, no port is read and no end of interrupt is sent, since no interrupt was raised. Any other INT 74h goes to the BIOS as before.
- **From where.** The image cannot call real-mode code. Where the driver keeps a handler and the pointing device is enabled, `ps2_flush` puts the packet (the same three bytes WINUSB's lines make) into a queue of eight in the shell's block and writes nothing of it to the keyboard controller; after each poll, back on the stack of whatever the poll interrupted, `c2_run` takes the queue's packets one by one. A poll that comes meanwhile leaves the queue to the call in progress. This is the place of WINUSB's `aux_deliver` for its touchpad; `c2_run` was written new, and those lines of WINUSB, which call the handler directly, did not arrive and were read after it was first written.
- **No motion twice, and none through the keyboard controller.** A report goes to the handler by this path or to the auxiliary port, never both: with a handler kept, the driver writes no mouse byte to the keyboard controller, so the BIOS's IRQ 12 handler has only a PS/2 mouse's own bytes to deliver, and a USB mouse's and a PS/2 mouse's bytes can no longer interleave in one packet. With the pointing device enabled and no handler kept (a client that set its handler before the driver loaded), the bytes go to the auxiliary port as WINUSB sends them.

| A handler kept (`CBF_C2H`) | The pointing device enabled (`CBF_AUXBIOS`) | WINUSB 1.2 | With this section |
|---|---|---|---|
| no | no | the motion dropped, or the mailbox | the same |
| no | yes | packets to the auxiliary port | the same |
| yes | no | the motion dropped, or the mailbox | the same |
| yes | yes | packets to the auxiliary port | packets to the handler, by an INT 74h the driver makes |

**Beside a PS/2 mouse.** Its calls are passed to the BIOS first, so the BIOS enables it and delivers its packets to the same handler as before; the USB mouse's packets come to that handler from the driver. Where SeaBIOS found a USB mouse at boot it serves no PS/2 mouse, with the driver or without it: that is the BIOS's.

**Beside the driver's own INT 33h provider.** Unchanged: the provider reads the mailbox; a DOS mouse driver's INT 33h is ahead of it; section 6.4's rule (the packets as well as the mailbox while the pointing device is enabled) holds for either way the packets go, so Windows 2.03's own mouse driver, which sets its handler and enables the device, now gets its packets by this path.

**The switches.** With `/NOHID` or `/NOKBC` the calls go to the BIOS as they came and nothing is answered here (`c2_on`, set at INIT): no USB mouse moves in DOS with either, as the user page says.

**The range map,** each edit with its reason: in `rdcudos.asm` one line before WINUSB's line 858 (`jmp c2_serve`), one after its line 2094 (`call c2_run`, where WINUSB has `call aux_deliver`) and two after its line 2245 (`int74`: the test of `c2_sim` and the jump to `c2_irq`); in `src/dos/rdcukq.c` the loop's test of room (567) and the four lines that queue a packet's bytes (572-575) replaced, the queue's three functions inserted before `ps2_flush`, and the block's fields and `CBF_C2H` (`8000h`, not WINUSB's) in the file's head.

**New assembly** (D43): `rdcuc2.inc`, resident: `c2_serve`, `c2_run`, `c2_irq`, the queue (`C2QLEN` 8, four bytes a packet) directly after the mailbox in the shell's block, and their state; `rdcures.inc` includes it; four instructions in `rdcuinit.inc` set `c2_on`. It calls the BIOS's INT 15h handler, makes INT 74h and calls the client's handler, nothing of DOS, and does not wait.

**What it costs:** the resident part of `RDCUDOS.SYS` 9,707 bytes before, 10,231 after, 524 more.

**Limits, as built:**

- A client that set its handler before the driver loaded (a mouse driver loaded from `CONFIG.SYS` above the driver's line) is not known to the driver and gets the auxiliary port's bytes, with the limit this section removes for the others.
- A hook of INT 74h above the driver's that does not pass the interrupt on keeps the packet from the handler; one that reads the keyboard controller before passing it on reads what happens to be there. None was met.
- Should a PS/2 mouse's IRQ 12 arrive inside the driver's INT 74h, between a hook that enables interrupts and the driver's own, it is taken for the driver's and the BIOS answers it at the driver's INT 74h that follows. Not seen. (Gone since section 6.8: IRQ 12 is masked for the driver's INT 74h.)
- The handler is called once for each packet, at the rate the driver is polled. A tablet is as section 6.1 has it.
- The answers for a BIOS that fails the calls were not read: QEMU's machine has a PS/2 mouse port and SeaBIOS fails none of them.

**How it is tested:** `tests/dos-host/hostrun.py --part 7 --ctmouse`, the USB mouse present at boot and plugged in later (`--late`), CuteMouse 2.1 and Microsoft's `MOUSE.COM` 8.20 as Windows 3.1's Setup disks hold it, QEMU's UHCI, OHCI and xHCI (the xHCI guests without system management mode), MS-DOS 6.22 and FreeDOS 1.4: the motion and the buttons by INT 33h; `readrun.py --scenario c2log`, the calls such a driver makes, logged by `MLOG.COM`; `--scenario win`, Windows 2.03's pointer with the mouse present at boot; `--scenario ps2 --ctmouse`, a PS/2 mouse beside; parts 6 and 7 without a DOS mouse driver made again.

**For the maintainers:** (a) as built: the handler called by the driver wherever one is kept; (b) only where a USB mouse was present when the driver loaded, the auxiliary port otherwise as WINUSB, so that less changes from WINUSB; it keeps the two mice's bytes interleaving and leaves a BIOS that fails the calls unanswered; (c) (a), and the handler and the enabled state of a client loaded before the driver read from the BIOS's data area (offsets `22h` to `27h` of the extended BIOS data area), an internal of the BIOS. Recommended: (a).

### 6.7 Five defects a code review found in the keyboard's and the mouse's paths

A code review (a reading of `dev` at `a28dba4`, not a run) found five defects in the lines of this record, four of them in WINUSB's lines as they arrived and one in this record's own. Each was checked against the code; all five hold, and each is fixed here, a departure from WINUSB with its reason in the range map. What was read is in `docs/testing/dos-host-input-defects.md`.

1. **The clock of the keyboard controller's drain** (`rdcukq.c`, `kq_drain`; WINUSB's `platdos.c` 249-250). When a byte waits in the controller's output buffer from the auxiliary device and nobody reads it, the drain times 300 ms before it reads the byte away, with WINUSB's `plat_ms`, which reads the time stamp counter whatever the processor. On a 386 or 486 without one, `RDTSC` is an invalid opcode, and the image's exception path stops the machine. D9 and D35 carry such processors. **Change:** the image's own clock, `rdcu_ms`, which is the counter where there is one and the PIT clock (record 0002, section 4.4) where there is none.
2. **The shell's drain is not atomic** (`rdcudos.asm`, `kq_drain`; WINUSB's `winstor.asm` 785-815). It reads the queue's tail, writes the command and the byte to the controller and then moves the tail. It is called from INT 09h, INT 74h and the poll with interrupts off, and from the end of a device request with interrupts on (`interrupt`, `.body` enables them). An interrupt between the read of the tail and its move that drains as well sends the same byte twice, or one byte is skipped: a key's release lost, an extended code's two bytes split. **Change:** the drain saves the flags and clears the interrupt flag on entry and gives the flags back on leaving, so that one byte is taken, sent and its tail moved as one step from every caller. The image's own drain (`rdcukq.c`) runs only inside the poll, with interrupts off, and so is not concurrent with the shell's.
3. **A full queue drops a key's release** (`rdcukq.c`, `plat_key`; WINUSB's `platdos.c` 268). Where the two queues together have no room for a key event's bytes, the event is dropped whole. `rdcu_key_event` (`rdcukey.c`) has already counted a modifier's release by then, so the BIOS keeps Ctrl, Alt or Shift down. That contradicts section 1's account of the queue, "so that no release is lost in a burst". **Change:** a press (an event whose last byte is below `80h`) is taken only where `KQ_RESERVE` (32) bytes stay free after it. A release needs only its own bytes, so up to 16 releases of two bytes find room behind any number of refused presses. A press dropped costs a key the user sees missing, not one the BIOS keeps down.
4. **Motion and buttons kept for want of room wait for the next report** (`rdcukq.c`, `ps2_flush`; WINUSB's `platdos.c` 567-582). Where the queue (or, by section 6.6, the handler's queue) has no room, `ps2_flush` keeps what it could not send for the next call. It is called only when the mouse reports, and the HID core sends no report while the mouse's state does not change. A button's release kept this way stays unsent, and a DOS mouse driver stays in a drag. **Change:** `ps2_pending`, written new, called from each timer call (`rdcu_kq_poll`), sends what waits as room comes.
5. **The INT 33h provider does not take the latched presses** (`rdcudos.asm`, `m33_pull`; WINUSB's `winstor.asm` 1250-1277). The image latches each press in the mailbox (`mb_flags`, bits 4 to 6 for the three buttons) "so that a click shorter than a timer tick is not lost". The provider compares only the buttons now with those of its last call and never reads the latch. So a press and its release between two INT 33h calls are counted as neither by functions 05h and 06h, and a program that asks for clicks misses them. **Change:** the provider takes the latch with the buttons, and clears it, with interrupts off between. For a latched button that is up now and was up before, it counts a press and a release. For one that was down before, it counts a release and a press, and a release again if the button is up now. The image latches against the buttons it last latched (`m_mb_last`), not against the last packet's, so that a mailbox written again while packets wait does not latch a held button twice.

**What stays:** the queues' sizes; the order of the bytes; the provider's other functions. The review found these sound, and they are not changed: the Ctrl+Pause translation as now built (section 3), the modifier counting, the lock keys' bits, a tablet's scaling and vertical direction, the wheel's reset (section 6.5), the switches' parsing, the hiding of empty drive letters (record 0002, section 4.9), the log's output to port `E9h` or COM1, and the removal of the driver's own xHCI halt.

**The range map:** in `rdcukq.c` four edits (the clock, 249-250; the room for releases, 268; the latch, 542-543; `ps2_pending` inserted before 586) and the texts of the two inserts that hold the file's head and `rdcu_kq_poll`. In `rdcudos.asm` two lines inserted round WINUSB's `kq_drain` (after 785, before 815), and lines 1250-1277 of `m33_pull` replaced.

**New assembly** (D43), in the resident part: `pushf`, `cli` and `popf` in `kq_drain`; in `m33_pull` the latch read and cleared with interrupts off, and the counting of a latched button (a macro, `m33_count`, for one count and its place). The resident part grows from 10,231 to 10,419 bytes.

**How it is tested:** `hostrun.py --part 7` with a new check, a click of the left button between two INT 33h calls read by functions 05h and 06h (`MREAD P`), with a mouse and with a tablet, the build before as the measure (5); `--part 7 --cpu 486`, a processor without a time stamp counter, the USB mouse present at boot with CuteMouse and the keyboard typed at, the build before WINUSB's pointing device calls were answered as the measure (1); parts 5, 6 and 7, `readrun.py`'s `brk`, `ps2`, `wheel`, `win` and `unplugw` made again (2 to 4, which the emulator does not provoke).

### 6.8 Five faults a code review found in section 6.6's answer and in the queue's reserve

A code review (a reading of `dev` at `07a10a0`, not a run) found six faults in the lines of sections 6.6 and 6.7 and of record 0002, section 4.12. Each was checked against the code and all six hold; five are here, the sixth, the boot disk's guard, is record 0002, section 4.12, "Where the BIOS does not say". Each is fixed; what was read is in `docs/testing/dos-host-c2-review.md`. The review found these sound, and they are not changed: the changed unit's C1 to C4 (record 0002, section 4.11), Ctrl+Pause (section 3), `kq_drain` in both its forms, `rdcu_ms`, `ps2_pending`, `m33_pull`, and `c2_irq`'s balance of the stack and the registers.

1. **The handler entered again from within itself.** `c2_irq` enables interrupts before it calls the client's handler, as the BIOS does, but the BIOS calls it from its IRQ 12 handler with IRQ 12 still in service (SeaBIOS sends the end of interrupt after the call), so that no second IRQ 12 comes until it has returned. The INT 74h `c2_run` makes is raised by no interrupt and leaves IRQ 12 open: a PS/2 mouse's interrupt then entered the BIOS's handler, which called the same client's handler, inside the driver's call of it. `c2_busy` guards `c2_run` only. Reading the code for the fix found the same the other way round: a poll that comes while the BIOS's handler is calling the client (the timer's IRQ 0 outranks IRQ 12) ran `c2_run`, which called the client's handler again. **Change:** `c2_run` masks IRQ 12 at the second PIC (port `A1h`, bit 4) for each INT 74h it makes and gives the bit back as it was, so that a PS/2 mouse's interrupt waits in the PIC until the driver's INT 74h has returned; and it gives nothing while IRQ 12 is in service (the second PIC's in-service register, read by OCW3 `0Bh`, the request register put back for reading by `0Ah` after), leaving the queue to a later poll. The first of section 6.6's limits, an IRQ 12 inside the driver's INT 74h taken for the driver's, goes with it. Read with CuteMouse and Microsoft's `MOUSE.COM` 8.20: with the build before, an IRQ 12 made inside the driver's call had SeaBIOS call the same handler inside it, with both; with the fix it waited until the call had returned, and both drivers went on following both mice. The other direction was not provoked in the emulator.
2. **A call made while a call is answered changes its answer.** `c2_serve` kept AL and BH in two bytes of its own (`c2_al`, `c2_bh`) before passing the call to the BIOS, and read them after for its own answer. A BIOS that enables interrupts in the call lets the timer poll, the poll calls the handler, and a handler that calls INT 15h `C2h` itself overwrote both: the first call was then answered as the second. **Change:** the two are pushed on the call's own stack and read through BP; the two bytes are gone.
3. **The mouse's bytes took the room kept for releases.** Section 6.7 keeps `KQ_RESERVE` (32) bytes of the keyboard controller's queue free for key releases, but held only key presses to it. `ps2_flush` put a mouse's packets for the auxiliary port into the same queues while three or four bytes were free, and a wheel notch's cursor keys (`wheel_to_keys`) go in as one event ending in a release, which `plat_key` lets into the reserve. A burst of motion, with the queue held up by a byte nobody reads (section 6.7, defect 1), filled it to the last byte, and the releases that came after were refused. **Change:** a packet for the keyboard controller, and a wheel notch's keys, leave `KQ_RESERVE` bytes free, as a press does. The motion waits in the image and `ps2_pending` sends it as room comes; a notch's keys beyond the room are dropped, as before.
4. **A refused enable enabled.** WINUSB's lines in `int15` mark the pointing device enabled (`CBF_AUXBIOS`) for any BH but 0 before the call is answered. Function `C200h` takes BH 0 (disable) and 1 (enable) only (the IBM PS/2 and Phoenix BIOS references for INT 15h `C2h`); the BIOS and `c2_serve` refuse another value, and the mark stayed: the handler was then called with packets after a refused call. **Change:** BH is checked first; a value above 1 changes nothing and the call goes on to be refused. A departure from WINUSB's line 841, in the range map with its reason.
5. **Function `06h`'s status as answered here.** Where the BIOS fails it, `c2_serve` built BL from the enabled bit and the scaling only, with no button, and it kept the rate, the resolution and the scaling only for the calls it answered itself: a setting the BIOS took (the BIOS answering, later failing) was not reported. **Change:** the image writes the buttons now into a byte after the packet queue (`c2_btn`, a packet's bits: 0 left, 1 right) at each report, and the status has bit 2 for the left button and bit 0 for the right, as the IBM and Phoenix references give it (bit 1 is reserved there; a middle button is not reported), with bit 4 the scaling, bit 5 enabled and bit 6 clear (stream mode); CL the resolution, DL the rate. `c2_keep` keeps the settings of functions `01h`, `02h`, `03h`, `05h` and `06h` (BH 1 and 2) from the call's arguments whoever answered it, an argument out of range keeping nothing.

**The range map:** in `rdcudos.asm` WINUSB's line 841 replaced by three (the check of BH); in `rdcukq.c` line 567's replacement and the file's head insert changed (the reserve in the room test; `c2_btn` in the block's structure and the head comment), line 305 replaced (the wheel's room), and one line inserted after line 533 (`c2_btn` written). `rdcuc2.inc` is written new.

**New assembly** (D43), resident, in `rdcuc2.inc`: `c2_serve`'s frame on the call's stack and its two exits; `c2_keep`; the status's buttons; in `c2_run` the read of the in-service register and the mask of IRQ 12 round each INT 74h; in `rdcudos.asm` two instructions in `int15`. The resident part grows from 11,727 to 11,843 bytes.

**How it is tested:** `readrun.py --scenario c2fix`, one `--check` a run, the build before as the measure: `irq12`, a PS/2 mouse and a USB mouse moved in turn, quickly, with CuteMouse and with `MOUSE.COM`, the handler wrapped by `MLOG W`, which widens each call by a spin with interrupts enabled and logs a handler entered again from within itself, and, with `--inject`, `MLOG W P`, which also writes a packet as from the auxiliary device inside each call the driver makes, so that IRQ 12 comes while it runs (1); `nest`, with `FAILBIOS.SYS C` below the driver (`tests/dos-host/failbios.asm`: the BIOS fails the calls after a wait of a tick or two with interrupts enabled), `C2T N` (`tests/dos-host/c2test.asm`) sets the resolution and reads it back while its handler, called meanwhile, calls `C204h` (2); `flood`, with `FAILBIOS.SYS H`, a handler the driver does not know, four modifiers held on the USB keyboard while the USB mouse is moved far and fast and the queue is held up, then let go (3); `bh2`, `C2T X`: `C200h` BH 2 after a disable, and the handler's calls counted (4); `status`, `C2T S`: the settings taken by the BIOS, then the BIOS failing, the status with the left button held (5). And a short regression: `hostrun.py --part 5` and `--part 7`, FreeDOS 1.4 started from a USB disk with the driver loaded high, `--part 7 --cpu 486` with CuteMouse.

### 6.9 A USB touchpad: how its gestures reach INT 33h and the PS/2 path (design, task 2.5)

**Proposed, for the maintainers; a design only, no code yet.** Roadmap task 2.5. It rests on rdc-usb-class-drivers' record 0005, section 10 (proposed there): WINUSB 1.2's precision touchpad code (`src/core/ptp.c`) arrived in that repository's HID core as `src/hid/rdcuhdtp.c`, its gestures in the core, at its commit `5925345` (branch `wt/hid-parity`, not yet merged there). The gestures' own tests are that repository's (the roadmap's question 28, decided: its `tests/host/rdcuhdtg.c`); what is here is how their events reach DOS, and its integration readings.

**What the core gives.** A touchpad whose report descriptor has a Touch Pad collection is switched to touchpad mode at attach, and its contacts become the core's ordinary pointer events (`USB_MOUSE_EVENT`, relative, never `Absolute`), given to `OsMouseInput` as a mouse's are: one finger moves the pointer (8 counts a millimetre); a tap is the left button down and, 180 ms later, up (a touch within that time drags instead); two fingers tap the right button and three the middle, each up 50 ms later; a double tap is down, up, down, up; two fingers moving up or down turn the wheel (a notch every 2.5 mm, positive away from the user) and sideways the pan; three fingers swiping sideways press button 4 (to the right, back) or 5 (to the left, forward) for 50 ms; the pad's button is the left button, or the right with two fingers on the pad; contacts the touchpad marks as no finger (palms) are ignored. A click's end comes from the core's tick (`HidTick`, through `UsbClassTick` after each poll, `rdcuusb.c`), as a mouse's typematic does for a keyboard. This is WINUSB's behaviour, which gave the same events to `plat_mouse`; the one difference, the pad's button let go reaching the host at once while the finger rests, is that record's.

**What reaches DOS, by WINUSB's lines as they arrived** (section 6; `rdcuhid.c` `OsMouseInput`, `rdcukq.c` `plat_mouse` and `ps2_flush`), with nothing added for a touchpad:

| Gesture | The core's event | A DOS mouse driver (PS/2 packets) | The driver's INT 33h provider (the mailbox) | The Windows 3.x mouse driver (the mailbox, record 0006) |
|---|---|---|---|---|
| One finger | Relative motion | Motion, scaled by `/SPEED` | Motion, scaled by `/SPEED` | Motion |
| Taps of one, two, three fingers; the pad's button | Left, right, middle down and up | Bits 0 to 2 of the packets, a packet at each change | The buttons of functions `03h`, `05h`, `06h`; a click shorter than the time between two calls counted by the latch of section 6.7 | Left, right, middle |
| Double tap | Down, up, down, up, the middle two in one report | Two packets where the queue has room; where it has not, `ps2_flush` keeps the motion and only the buttons as they are last, so the release between can be lost (to be read) | Both presses counted by the latch | Both clicks where the button was up at each read; the mailbox keeps the button state and a press bit, not an ordered queue (`rdcumous.asm`, the timer read of `MB_FLAGS` and `MB_BTN`), so a release followed at once by a press between two reads is lost when the button was already down (to be read) |
| Tap and drag | The left button held while the finger moves | As a mouse dragged | As a mouse dragged | As a mouse dragged |
| Two fingers up and down | The wheel | Not in a three-byte packet (the fourth byte only while `CBF_WHEEL4` is set, by WINUSB's Windows driver); three Up or Down key strokes a notch through the keyboard's queue (`wheel_to_keys`) unless a client took the wheel | The wheel to a client of function `11h`; otherwise the key strokes | The wheel, to the helper (`RDCUWHL.EXE`) |
| Two fingers sideways | The pan | Nothing: `plat_mouse` drops it (`(void)dw`, WINUSB's line) | Nothing | Nothing in real and standard mode (the mailbox has no pan) |
| Three fingers sideways | Button 4 or 5 for 50 ms | Nothing: a packet carries three buttons | Nothing: the provider answers three buttons | Alt+Left or Alt+Right (`rdcumous.asm`, `RdcUsbXButtons`) |
| A palm | Nothing | Nothing | Nothing | Nothing |

So in DOS a touchpad is a three-button mouse with a wheel that scrolls by cursor keys, as on WINUSB; the swipes reach only Windows 3.x's mouse driver, and only there; horizontal scrolling is not available through this mailbox, which carries no pan (`rdcukq.c`, `plat_mouse`, drops it). Whether DOS should get the swipes or the pan is questions K15 and K16.

**What the DOS host needs, then.**

1. **The core's new file in the build:** `scripts/build.ps1` (its line 277) and `scripts/build.sh` (188) compile `rdcuhdco` and `rdcuhdrp` of the HID core; `rdcuhdco.c` now calls the touchpad entries, so `rdcuhdtp` joins the list, with the same options, when `src/dos/class.commit` moves to a commit that has it (done: the pin on rdc-usb-class-drivers' `172b494`, record 0002, section 4.21). Nothing else of the host changes: `OsMouseInput` already keeps buttons 1 to 5 from their transitions and hands the wheel and the pan on (section 6, change 4).
2. **No new assembly,** no new switch, no new setting.
3. **What it costs:** to be stated by the build when the pin moves (the core's table of six touchpads and the gestures' code, in `RDCUCORE.BIN`; nothing in the resident part of `RDCUDOS.SYS`). As built at `172b494` (record 0002, section 4.21): `RDCUCORE.BIN` 158,928 bytes, 149,412 before, a figure that includes the core's other parity changes of that commit; the table of six touchpads in the BSS; `RDCUDOS.SYS` unchanged.

**How often the touchpad is read** (question K17). The core keeps one interrupt transfer a device, resubmitted from its completion; WINUSB queued eight for a touchpad so that DOS, polled slowly, reads several reports a poll (its `hid.c` 532). Here, with the timer's poll alone (18.2 a second), a touchpad's reports reach the core at most once a poll: the pointer moves in steps of 55 ms, and a touchpad that sends a frame of three fingers in two reports (hybrid reporting) gives it in two polls. The taps' timing is the touchpad's own scan time where it reports one, so a tap is still a tap; a click ends at the first poll after its time. With `/RTC` (record 0004) the poll is faster and the steps smaller. rdc-usb-class-drivers asks the same as its question T2 (several transfers for a touchpad); the readings here are what that question waits on.

**How it is read** (the integration readings of question 28, here): QEMU has no USB touchpad. Two ways, either recorded in `docs/testing/` with what was read:

- a precision touchpad on a machine, or passed to a QEMU guest from the host (`usb-host`), with the provider and with CuteMouse (plugged in after the prompt, question K9), with and without `/RTC`: the pointer, each tap, the double tap, tap and drag, the wheel's key strokes and function `11h`, the swipes giving nothing in DOS, a palm, and in Windows 3.x a double tap given as two clicks, to see whether a release and a press between two timer reads of the mailbox are lost when the button was already down;
- a touchpad presented to QEMU by a USB redirection script (`usb-redir`, as WINUSB's `tests/qemu/uredir.py`, which arrived in `candidate/winusb/tests/qemu`), sending the reports of the descriptor rdc-usb-class-drivers' test constructs, so that every gesture is read on every controller as the mouse's readings are.

**Not changed:** section 6's paths and their departures (6.1 to 6.8); the scan-code table, which stays here (`src/common/rdcukey.c`; the roadmap's questions 18 and 63, decided): a touchpad gives no key of its own, and the wheel's key strokes are `wheel_to_keys`'s, here.

### 6.10 When an auxiliary byte is one nobody reads

**Proposed, built.** Issue 0015; task 2.8 (a PS/2 mouse beside a USB keyboard left working). Section 6.7's first point changed the clock of this wait; the wait itself was WINUSB's, and WINUSB 1.4-pre's `platdos.c` (247-255; SHA-256 in record 0013, section 8) has it unchanged.

**What changes,** in `kq_drain` (`src/dos/rdcukq.c`), the image's drain alone:

- The time a byte has waited is dropped when the queue is empty, and while the shell makes the BIOS's pointing device calls (`kbc_hold`).
- The time is kept as the clock read it, with a flag beside it that says it is set: WINUSB's `| 1` (apparently to keep a time of 0 from meaning not timed; inferred from the sentinel check) put the time a millisecond ahead at an even one, and a second look in the same millisecond then took the wait for 4,294,967,295 ms and read the byte away at once.
- It is begun again when the queue's tail has moved since: the shell sent a byte, which it does only with the controller's output buffer empty.
- It is begun again when the byte is IRQ 12's to fetch (`aux_owed`): the cascade and IRQ 12 open in the two mask registers, and IRQ 12 requested or in service in the second 8259 (its data sheet, OCW3, the read of IRR and ISR). The register left to be read is the request register, as `rdcupit.c` leaves the first 8259's. The ports are read only when an auxiliary byte is waiting at a look.

**What stays.** A byte that waits 300 ms with IRQ 12 masked, or neither requested nor in service (the controller's own auxiliary interrupt off), is still read away, so that it cannot hold up the keyboard for good. The shell's drain sends nothing while a byte waits and reads none away; it is not changed. A program that masks IRQ 12 and polls the device for more than 300 ms with a USB key waiting still loses a byte: record 0013's D4 (the masks looked at before a byte is sent) is the neighbouring entry and is not built by this.

**No new assembly, no new switch.** The driver changes the PS/2 device's mode nowhere but where the Windows 3.x mouse driver asks (record 0006, change M7), and there by the BIOS's calls; what it writes to the keyboard controller is the queue's bytes, and `/NOKBC` leaves those out (section 6.3).

**The range map:** an insert before line 237, line 240 deleted, lines 245 and 249-250 replaced (the stamp's line and the flag's among them), lines 252 and 256 replaced (each `aux_since = 0;` becomes `aux_timed = 0;`), and the insert after 245 (`kbc_hold`) changed.

**How it is tested:** `tests/dos-host/kqmodel.c`, 35 checks on a model of the controller's status, the masks and the second 8259, and `kqalter.py`, twelve altered copies, each of which it must fail; run by both build scripts. In QEMU the readings of a PS/2 mouse beside a USB keyboard were made on the earlier revision (`docs/testing/dos-host-ps2-byte.md`); the final revision's evidence is host-only, and the fault does not show itself in a guest.

### 6.11 Back and forward in DOS and in Windows 1.x and 2.x (maintainers)

The maintainers added back and forward and autoscroll on Windows 1.x and 2.x, with no Windows file changed. The mouse calls and packets there carry three buttons, so buttons 4 and 5 are typed: on the press the driver sends Alt+Left or Alt+Right through the keyboard controller's queue, as the wheel's cursor keys go. This replaces the choice of K15 for buttons 4 and 5, a touchpad's three-finger swipe included: it now types in DOS too. The driver cannot tell Windows 1.x or 2.x from a DOS program, so the keys are typed in both. Nothing is typed while the Windows 3.x mouse driver reads the mailbox (it types its own), for a program that reads the wheel through INT 33h, or with `/NOKBC`. Nothing the user holds is released. With an Alt key down, left or right, the arrow is sent alone. With the arrow of that direction down, grey or on the keypad, the click waits until it is up. Ctrl and Shift are not sent, so they reach the program with the keys. The arrows are sent with `E0h` and without the Shift bytes an enhanced keyboard adds under NumLock, as the wheel's are. What a USB keyboard holds is known from the events DOS was given: a press the full queue refused is not held. A release of Alt, Left or Right that the queue refused (section 6.7) would leave DOS with the key down: it is owed, the key stays held, and the release is given at a timer call as room comes. An Alt key down on the PC's own keyboard is read from the BIOS's flag (`0040:0017h`, bit 3). Where no USB Alt is held, the click first waits while a byte of the keyboard is in the controller, unread, since it may be Alt; and a set flag is believed only when no byte of the driver's is on its way. An arrow held on the PC's own keyboard cannot be known.

A click's bytes go into the queue all together, leaving the room kept for releases (section 6.7), or not at all. A click not typed is kept and tried again at each timer call. Clicks are typed in the order made, up to 32 waiting, so one that waits holds back those after it, a click waiting for its arrow's release included. They are dropped if the Windows 3.x mouse driver or a wheel reader takes over meanwhile. `tests/dos-host/kqmodel.c` reads the held keys, the room to the byte and the retry, and `kqalter.py` alters each rule.

The maintainers left autoscroll for a future release: it needs a program that runs inside Windows to know the window under the pointer and to change the cursor, and Windows 1.x and 2.x start such a program only by hand or by a line in `WIN.INI`.

### 6.12 The PC's own keyboard beside the injected bytes

The queue's bytes for a USB keyboard or wheel reach the BIOS as the PC's own do, one at a time, and the BIOS holds an `E0h` as a flag (`40:96h` bit 1) until the next byte. A byte of the PC's keyboard between the two took the flag: a release read so left its key, Shift, Ctrl or Alt among them, down.

- The data byte of the last keyboard byte written (command `D2h`) is kept in the queue's block (`kq_e0`). Where the BIOS holds our `E0h` and a byte of the keyboard waits, not an auxiliary one, the flag is cleared and the tail goes back one entry, so the `E0h` is written again after that byte. Both drains do it, and the INT 09h hook does it before the BIOS reads, for a pair left open by an IBF time-out or by the pointing device's calls.
- The shell's block keeps one entry more free for the tail going back, and the software ring is one entry longer for it.
- No byte of the queue goes while an `E0h` of the PC's own is held. So that a second byte that never comes does not stop the queue, the image's drain drops such a flag once it has come to it with a byte to send and the controller free for half a second, without a gap over 400 ms.
- A USB Pause key goes as its six bytes, `E1h` among them, as before, and nothing guards them. Ctrl+Num Lock in their place was tried and given up: on QEMU with SeaBIOS it toggled Num Lock, and MS-DOS 6.22's `KEYB US` did not pause on it.

Possible losses that stay, none of them seen:

- **A byte overwritten in the controller.** A byte of the PC's keyboard that arrives after the drain's read of the status and before the controller takes command `D2h` is lost on a controller that holds one output byte and replaces it. A lost release leaves its key down until it is pressed again. The image's drain reads the status once more directly before the command, so that the window is no wider than without this section's changes, which have it too. QEMU keeps both bytes, so no guest shows it, and no real controller was tried. **Estimate,** with a window of 5 to 20 microseconds (supposed, not measured), a wheel turned at 30 notches a second (120 injected bytes a second) and 10 keys a second typed on the PC's keyboard: about one byte lost in 20 seconds or more of doing both at once, half of them releases. A real PC could show it: type on the PC's keyboard while a USB wheel turns, and watch for a character missed or a Shift, Ctrl or Alt that stays down. Closing it would take the keyboard's interface off (`ADh`) around each write and on again (`AEh`), in both drains: about 14 resident bytes, and a new way to leave the PC's keyboard off. It is not done.
- A byte of the PC's keyboard between the bytes of a USB Pause, or a byte of the queue inside the PC's own Pause.
- The half second is timed by the flag, not by the prefix: a new `E0h` of the PC's own seen where an older one was still being timed can be dropped with it.
- A drain that interrupts an INT 09h handler after it has read the PC's `E0h` from port `60h` and before it has set the flag sees no `E0h`, and can write into the PC's pair. The drain without these changes can too.
- A program that takes a USB `E0h` away before the BIOS records it (the keyboard intercept, a scan code filter) leaves `kq_e0` saying `E0h`. Where the second byte is then held back and an `E0h` of the PC's own arrives, the hook can clear that one.
- A release refused by a full queue is tried again for Alt and the Left and Right arrows only.

**Tests:** `tests/dos-host/e0split.py` (the shell's drain and INT 09h hook, a byte of the PC's keyboard at each step; a second byte held back; an auxiliary byte) and the prefix cases of `tests/dos-host/kqmodel.c`.

## 7. How it is tested

`tests/dos-host/hostrun.py --part 6`, on QEMU, each configuration an emulator reading: MS-DOS 6.22 and FreeDOS 1.4; `piix3-usb-uhci`, `pci-ohci`, `usb-ehci` alone (QEMU's keyboard there at high speed on a root port, since EHCI alone does not take QEMU's hub, a full-speed device), ICH9's EHCI with its UHCI companions (QEMU's keyboard stays on the EHCI itself there, at high speed), `qemu-xhci`, and the keyboard behind a `usb-hub` on UHCI and xHCI; QEMU's `usb-kbd` with its packets captured by QEMU (its `pcap` property). QEMU routes the keys sent by QMP (`send-key`) to the USB keyboard once the guest has set it up, so every command of the reading is typed on the USB keyboard:

- the keyboard attached by the HID core (the log), and a line typed at the prompt, with shifted characters, shown by DOS and its output on the screen;
- the same inside a program that reads the keyboard BIOS, and at `COPY CON` (the INT 16h hook: DOS inside a function);
- a key held: count repeats on the screen. The log count is retired. The
  maintainers may add a test hook later for event counts.
- Caps Lock, Num Lock and Scroll Lock: the output report in the packet capture, with the value the BIOS's flags give, and typed letters in capitals;
- Ctrl+Pause at a prompt that waits (`PAUSE`): no `^C` since question 84, the prompt at the next key; and Pause;
- unplug and plug again through QMP (`device_del`, `device_add`), a line typed after it;
- the keyboard's figures line at the end: events, bytes queued, the queue's most, full count 0.

**The mouse's readings** are of `tests/dos-host/hostrun.py --part 7`: QEMU's `usb-mouse` (`usb-tablet` with `--usb tablet`, read later: `docs/testing/dos-host-hid-reread.md`, and after section 6.1 `docs/testing/dos-host-tablet.md`) moved and clicked through QMP, read in the guest by a small program of this repository (`tests/dos-host/m33read.asm`, INT 33h functions `00h`, `03h` and `0Bh`), once with a DOS mouse driver loaded (CuteMouse, the packets' path, the mouse plugged in after the prompt: section 6's second finding) and once without (the provider), with the USB keyboard typing the commands.

Recorded in `docs/testing/` with what was and was not read. Not read by this record: a machine; a keyboard in report protocol only (QEMU's is a boot keyboard); two USB keyboards at once; a machine without a keyboard controller.

**Read in QEMU** (`docs/testing/dos-host-usb-keyboard.md`): each configuration once, emulator readings; the readings before change 8 of section 3, in which MS-DOS's EDIT stopped taking keys, and the readings after it, are both there.

## 8. Open points and questions for the maintainers

Open points: the keys held across the take-over (section 5); the waits inside `kq_drain` with interrupts off (bounded by a count, not by time; record 0002, open point 10); the HID core's own open points (its record 0005, section 8), which this host inherits; `/NOKBC`, since carried (section 6.3).

Questions (K1 to K10, numbered in this record so as not to take roadmap numbers another open record might take first; with the record merged they are the roadmap's questions 62 to 71: K1 is 62, K2 63, K3 64, K4 65, K5 66, K6 67, K7 68, K8 69, K9 70 and K10 71):

- **K1. How keys reach DOS:** (a) through the keyboard controller's command `D2h` and the BIOS's INT 09h handler, as WINUSB, and as built; (b) written into the BIOS's buffer by the driver (INT 16h `05h`, or the buffer itself), which needs no keyboard controller but shows nothing to a program with its own INT 09h handler, and makes the driver keep the shift state, Ctrl+Alt+Del and Pause; (c) (a), and (b) where no controller answers. Recommended: (a) now, (c) when a machine without a keyboard controller is read. Answered: "KBC D2h + INT 09h (Recommended)" (maintainers; the roadmap's question 62, with the question as put): (a).
- **K2. Where the scan code table lives** (roadmap question 18): (a) here, `src/common/rdcukey.c`, from WINUSB, as built; (b) in rdc-usb-class-drivers, one table for the NT side and this one. Recommended: (a) until the NT upper side is written there, then one table. Answered: "Confirm all (Recommended)" (maintainers; the roadmap's question 63, put with others as one): (a), as built.
- **K3. Ctrl+Pause:** (a) sent as Break, `E0 46 E0 C6`, as an enhanced keyboard and WINUSB 1.4 do, as built; (b) WINUSB's, Pause's sequence whatever is held, so Ctrl+Break does not interrupt a DOS program from a USB keyboard. Recommended: (a). And Alt+Print Screen as SysRq (`54h`): (a) not sent, as WINUSB and as built; (b) sent, as WINUSB 1.4. Recommended: (a) for DOS. Decided since as to Ctrl+Pause (the roadmap's question 84, D53): (b), as WINUSB; the departure is taken out (section 3, change 5). Answered as to Alt+Print Screen: "Send it (Recommended)" (maintainers; the roadmap's question 64, with the question as put): (b), sent as SysRq, as WINUSB 1.4; a change from what is built (roadmap task 2.9).
- **K4. The typematic rate:** (a) the core's default, 500 ms and 30 a second, delivered at the rate the driver is polled, INT 16h `03h` not followed, as WINUSB and as built; (b) INT 16h `03h` hooked and passed to `HidSetTypematic`. Recommended: (b) as a small later change, since DOS's `MODE CON RATE=` uses it. Answered: "Follow INT 16h 03h (Recommended)" (maintainers; the roadmap's question 65, with the question as put): (b), starting at 500 ms and 30 a second (roadmap task 2.10).
- **K5. Keys held across the take-over:** (a) left as built, a limit; (b) at the first report of a keyboard the driver clears the BIOS's shift flags that no key holds. Recommended: (a) until it is read on a machine. Answered: "Keep as a limit (Recommended)" (maintainers; the roadmap's question 66, with the question as put): (a).
- **K7. Key events paced:** (a) at least 8 ms between two key events handed to the BIOS, the rest waiting in the image, as built, for the reading of section 3, change 8; (b) as WINUSB, every event at once; (c) paced only after a modifier key. Recommended: (a), with the figure open until it is read on a machine and the cause in EDIT is understood (it is a correlation of the readings so far, not an explanation). Answered: "Confirm all four (Recommended)" (maintainers; the roadmap's question 68, put with questions 71, 74 and 78 as one): (a), as built.
- **K8. Plain `char` in the HID core:** (a) the build's `-j` for the core's two files, as built; (b) rdc-usb-class-drivers' code made independent of it (its `CHAR` a signed type, or explicit casts), by a recorded change there, and `-j` dropped. Recommended: (b), with (a) until then. Resolved as (b) by rdc-usb-class-drivers' commit `ada271b`, adopted for the work, open to the maintainers: the pin moved to it and `-j` dropped (section 6). Answered: "Confirm all (Recommended)" (maintainers; the roadmap's question 69, put with others as one): (b), as adopted.
- **K9. A USB mouse the BIOS serves at boot, with a DOS mouse driver:** (a) a documented limit, as built: use the driver's INT 33h provider (load no DOS mouse driver), or plug the mouse in after loading; (b) the driver answers INT 15h `C2h` itself once it has taken the BIOS's USB mouse (WINUSB does so only for its PS/2 touchpad); (c) the provider made to take over from a DOS mouse driver that gets nothing. Recommended: (a) now, (b) to be designed when it is read on a machine's BIOS. Decided since (the roadmap's question 83, D52): (b), the driver answers INT 15h `C2h` itself; section 6.6.
- **K6. The mouse:** (a) next, as its own step by this record's method (the `D3h` path for a DOS mouse driver, then INT 33h); (b) INT 33h only; (c) after the switches and the hand-back. Recommended: (a). Answered: "Confirm all (Recommended)" (maintainers; the roadmap's question 67, put with others as one): (a), as built.
- **K11. The names of the switches** (the roadmap's question 1 for every switch): (a) WINUSB's names, `/SPEED:n`, `/NOHID`, `/NOKBC`, `/NOMSC`, as `/R:n` before them, as built, so that a user of WINUSB finds them; (b) names of this project's own, chosen with question 1. Recommended: (a) until question 1 is answered; the names are drafts either way. Decided since (the roadmap's question 80, D49): (a), WINUSB's names kept; they are no longer drafts.
- **K12. What `/NOHID` and `/NOKBC` leave alone** (section 6.3): (a) as WINUSB and as built: the devices are not bound, or bound and nothing written to the keyboard controller, the controllers taken from the BIOS all the same, so that a keyboard the BIOS served is then served by nobody; (b) with `/NOHID` the driver also leaves to the BIOS a controller on which the BIOS serves a keyboard or a mouse, so that "left alone" keeps them working: a per-controller take-over (tasks 1.3 and 1.11); (c) (a), and a line on the screen at loading that says the switch is set. Recommended: (a) now, (b) weighed with task 1.11's record. Decided since (the roadmap's question 81, D50): (a), as WINUSB for now; whether a switch also leaves a controller to the BIOS is taken up again with the design record of task 1.11.
- **K10. A tablet in DOS** (the roadmap's question 71; section 6.1): (a) kept as WINUSB 1.2 has it and does it, limits as built: no motion with the driver's INT 33h provider, and the vertical direction reversed with a DOS mouse driver; (b) the provider reads the position, scaled to its limits, a tablet's wheel is made into cursor keys there, and the vertical sign is corrected: three departures from WINUSB after arrival, each in the range map with its reason, as built; (c) (b) for the provider only, the packets' path left as WINUSB's. Recommended: (b); adopted for the work, open to the maintainers. Answered: "Confirm all four (Recommended)" (maintainers; the roadmap's question 71, put with questions 68, 74 and 78 as one): (b), as built.
- **K13. The packets beside the mailbox** (the roadmap's question 74; section 6.4): (a) as WINUSB: once the provider has been reset, the mailbox only, so that Windows 2.03's pointer, and a DOS mouse driver loaded after a program has reset the provider, get nothing from a USB mouse; (b) while the BIOS's pointing device is enabled, the packets as well as the mailbox: two departures from WINUSB after arrival, in the range map with their reasons; (c) the provider calls the event handler of function `0Ch`: read since as no help to Windows 2.03, whose mouse driver sets none. Recommended: (b); its readings held, and it is adopted for the work, open to the maintainers. Answered: "Confirm all four (Recommended)" (maintainers; the roadmap's question 74, put with questions 68, 71 and 78 as one): (b), as built.
- **K14. The wheel after a reset** (the roadmap's question 72; section 6.5): (a) as WINUSB: after one program's wheel call no later program gets cursor keys from the wheel; (b) function `00h` gives the wheel back to the cursor keys, two instructions, a departure from WINUSB after arrival; (c) (b), and WINUSB's author told of it, since the parent has the same lines. Recommended: (c); (b) adopted for the work, the telling being the maintainers'. Decided since as to (c) (the roadmap's question 86, D55): WINUSB's author is not told; the finding stays in this repository's records, as do those of K10 and K13.

K15 to K17 are the roadmap's questions 162 to 164 (K15 is 162, K16 163, K17 164), the numbers 113 to 161 being taken on other branches.

- **K15. The three-finger swipe in DOS** (section 6.9): (a) as WINUSB: buttons 4 and 5 reach only the Windows 3.x mouse driver, which types Alt+Left and Alt+Right; in DOS the swipe does nothing; (b) in DOS as well, the swipe typed as Alt+Left and Alt+Right through the keyboard's queue, as the wheel's key strokes are, unless a client reads the buttons itself; (c) (a) now, (b) weighed when a program that wants them is named. Recommended: (a): DOS programs have no back and forward, and Alt+Left means something else in many of them. Answered: (maintainers: "(a) Nothing (Recommended)"; the roadmap's question 162), put to them as (the section sign of the question as put is written "section" here, the rest verbatim): "DOS K15 (touchpad in DOS, record 0003 section 6.9): the three-finger swipe in plain DOS. (a) Nothing, as WINUSB. (b) Alt+Left/Right typed through the keyboard queue. (c) Later. Which?": (a), nothing, as WINUSB (in Windows 3.x the swipes still become Alt+Left and Alt+Right); the other options were Alt+Left and Alt+Right typed through the keyboard queue, and later.
- **K16. Sideways scrolling in DOS** (section 6.9): (a) as WINUSB: the pan dropped by `plat_mouse`; (b) the pan as Left and Right cursor key strokes, as the wheel's Up and Down; (c) (b) only while the wheel gives key strokes, never to a client of function `11h`. Recommended: (a), for the same reason as K15 and since WINUSB's line drops it for a mouse's tilt wheel too. Answered: (maintainers: "(a) Dropped (Recommended)"; the roadmap's question 163), put to them as: "DOS K16: sideways (two-finger horizontal) scrolling in DOS. (a) Dropped, as WINUSB. (b) Left/Right cursor keys. (c) Keys only while the wheel gives keys. Which?": (a), dropped, as WINUSB; the other options were Left and Right cursor keys, and keys only while the wheel gives keys.
- **K17. How often a touchpad is read in DOS** (section 6.9; rdc-usb-class-drivers' question T2): (a) as built, the poll of the timer or of `/RTC`, a touchpad's motion in steps of a poll, a documented limit; (b) the driver turns on the RTC's poll by itself while a touchpad is attached; (c) decided after the readings of section 6.9, with and without `/RTC`, together with T2 there. Recommended: (c). Answered: (maintainers: "(c) Decide after readings (Recommended)"; the roadmap's question 164), put to them as: "DOS K17: how often the touchpad is read in DOS. (a) The current poll, written as a limit. (b) Turn on the RTC poll automatically while a touchpad is attached. (c) Decide after the readings, together with class T2. Which?": (c), decided after the readings of section 6.9, with and without `/RTC`, together with rdc-usb-class-drivers' question T2 (its roadmap question 44); the poll as built until then; the other options were the current poll written as a limit, and the RTC's poll turned on automatically while a touchpad is attached.

## 9. The keyboard controller's command byte

The source audit for roadmap task 2.12 followed both direct port operands and
the port passed through DX or an I/O helper in the C, assembly and headers
under `src/`. The direct accesses to ports `60h` and `64h` are:

| File and routine | Access and its purpose |
|---|---|
| `src/dos/rdcukq.c`, `kq_put` and `kq_drain`, callers in `plat_key` and `ps2_flush` | The initial read of `64h` samples status. The only read of `60h` discards an auxiliary byte with OBF and AUX both set (`21h`), subject to section 6.10's timeout and pending IRQ checks. The drain is held during BIOS pointing-device calls and waits for both buffers to be free before writing `D2h` (keyboard output buffer) or `D3h` (auxiliary output buffer) to `64h`. It polls IBF up to 10,000 times and writes the queued data byte to `60h` only after IBF clears. |
| `src/dos/rdcudos.asm`, `kq_drain` | The shell drains the same queue with interrupts off and defers during BIOS pointing-device calls. It reads `64h` and defers if either buffer is busy. It writes the entry's `D2h` or `D3h` to `64h`, polls IBF up to 4,000 times, and writes the entry's data to `60h` only after IBF clears. It never reads `60h`. |
| `src/installer/rdcusetu.c`, the uninstaller's `main` (2310-2332) | After a successful uninstall with `/REBOOT` and a keypress, it flushes disks, sets the BIOS warm-start word and writes `FEh` to `64h` to pulse the reset line. If execution continues it calls the BIOS reset entry. This pulse needs no data-port access and does not read or rewrite the command byte or output-port latch. |

If IBF stays set for the whole wait, both drains return without writing to
`60h` or advancing the queue tail. Sending the data while IBF is set can
deliver it to the keyboard or mouse as a device command and lose the queued
entry. A later drain starts by checking that IBF and OBF are clear and sends
the queued command again. Each write to `64h` is a controller command and
replaces a pending command. Section 8 tracks the count-based wait with
interrupts off.

The controller may accept a late `D2h` or `D3h` after the timeout. If the BIOS
writes to `60h` before the next drain, the controller would then read that
byte as a scan code.

**New assembly** (D43): in `kq_drain`, a branch after `loopnz` uses the
last IBF test's zero flag. If IBF is still set, the branch takes the existing
exit that restores the saved registers and flags, leaving the queued byte
for the next drain.

The host tests `kqmodel.c` and `shellvec.py` run the image and shell drains
respectively with IBF held set through the wait and cleared before a later
drain. They check the wait count, the retried command, one data write after
IBF clears and one tail advance. Each test must fail on a copy with the
old unconditional data write.

The boot loader and DOS shell use port `92h` for A20. The shell also writes the
output port (`D1h`, `DDh`, `FFh`) to put A20 back off (record 0066, section 3);
the guard names these three writes. The loader's BIOS
fallback (`src/boot/rdcuboot.asm`, 2865-2887) and the shell's XMS fallback
(`src/dos/rdcudos.asm`, 419-439) call services outside the source audit. The DOS
pointing-device hooks delegate to the BIOS where applicable and hold the queue
during those calls. `src/mouse/rdcumous.asm` uses the driver's mailbox. The
Windows enhanced-mode and Windows 95 sources, the common VxD code and the DOS
tools have no keyboard-controller port accesses. The indirect PCI, host
controller and UART I/O uses addresses supplied for those devices. In
particular, an invalid BIOS COM base or `COMnBase` that overlaps `60h` or
`64h` can misdirect UART I/O in `src/comm/`. That is a port-address collision,
outside the keyboard-controller protocol.

WINUSB 1.2 at `931b07f` carries the command-byte transactions in
`candidate/winusb/win/winmouse.asm` (`kbc_getcmd` and `kbc_setcmd`,
501-516) and calls the command-byte helpers `kbc_begin` and `kbc_end` in
`candidate/winusb/dos/platdos.c` (396-459). These portions remain unadapted
and outside the RDC driver build. The candidate target builds the reference
separately.

The *IBM Personal Computer AT Technical Reference*, System Board, Keyboard
Controller, describes the AT command byte and the controller ports. The
*IBM Personal System/2 Hardware Interface Technical Reference*, Keyboard and
Auxiliary Device Controller, describes the auxiliary interface and the PS/2
extensions to that byte. On the PS/2 interface used here the bits are:

| Bit | Meaning |
|---|---|
| 0 | Enable the keyboard output-buffer interrupt (IRQ 1). |
| 1 | Enable the auxiliary output-buffer interrupt (IRQ 12). |
| 2 | System flag, set by firmware after initialization. |
| 3 | Reserved on PS/2. The AT describes a keyboard-inhibit override here. |
| 4 | Disable the keyboard interface. |
| 5 | Disable the auxiliary interface. |
| 6 | Translate keyboard scan codes to set 1. |
| 7 | Reserved. |

Status at `64h` reports OBF in bit 0, IBF in bit 1 and, on PS/2, an
auxiliary output byte in bit 5 when OBF is set. The command byte and the
output port are distinct. The output port controls system reset (bit 0,
active low) and A20 (bit 1), among other controller outputs.

Any code under `src/` that issues `20h` or `60h` (read or write the
command byte), `D0h` or `D1h` (read or write the output port), `A7h` or
`A8h` (disable or enable the auxiliary interface), `ADh` or `AEh`
(disable or enable the keyboard interface), or another command that reads
or changes those registers needs a design record section and a source check.

A command-byte change needs exclusive access to the transaction. Start with
IBF and OBF clear, with no device data or other controller reply pending that
could be mistaken for the answer. Issue `20h` at `64h` and read `60h`
only when OBF is set, AUX is clear and the byte can be attributed to that
command. A timeout or an ambiguous reply ends the transaction without a
write. Change only the intended bits of that byte, preserving the reserved
bits and every unrelated bit as read. With IBF clear, send `60h` to
`64h`. Wait for IBF to clear again and write the modified byte to `60h`.

Both builds run `scripts/check-kbc.py` before compiling as a guard against
accidental regressions in `src/`. It scans named C port-write calls, including
in inactive preprocessor branches, and assembly output instructions. It
checks literals, simple constant expressions and supported local constants,
and rejects unresolved ports at checked call sites except for specific
audited PCI, PIC, UART and other device I/O sites. The `C_INDIRECT` list
allows one call each to `outb`, `outw` and `outl` with arguments
`(u16)port, value` in each of `src/dos/rdcusvc.c` and
`src/vxd/rdcuvsvc.c`. In both hosts, `RdcuSvcIoOut8`, `RdcuSvcIoOut16`
and `RdcuSvcIoOut32` forward the caller's controller I/O port and value.
The self-test checks that repeating any of the three VxD calls or
changing either argument trips the guard. The guard checks the commands
passed to `kq_put`, the queue element stores in `rdcukq.c` and the sequence
at each drain's command and data writes. The data write must follow the
IBF check. The UART callback forwards its port address unchanged, with
its address source audited separately as described above. C macros that
alias checked port-write functions are rejected. The
self-test checks both accepted forms and the locations and reasons for
rejections.

The guard also rejects inline assembly output in C except for the audited
port primitives. It checks the bytes emitted by numeric assembly directives,
including signed operands, words and repeats. Unaccounted byte-emitting
directives in the shell and speaker assembly fail the check. The
Windows 3.0 sound driver's `speaker_beep` inline assembly blocks are
allowed only when every IN and OUT uses the literal PIT or speaker-gate
port `42h`, `43h` or `61h`. The self-test accepts the speaker accesses
and checks the line and diagnostic for an added OUT to `64h`. Elsewhere
the guard does not check reads of `60h`, computed ports beyond the forms
it evaluates, or sources in the
sibling rdc-usb-core and rdc-usb-function-drivers repositories. A separate
source search found no direct accesses to those ports in either sibling.
The source of the drained queue entry remains a manual invariant. Each
drained word must come from `kq_put`, directly or through the software
queue, and neither drain may send an entry with a command byte supplied
by another path.

Task 2.12 closes on the source audit, guard and drain host tests. The RDC
build has no command-byte transaction to read in a guest. The QEMU keyboard
readings in
`docs/testing/dos-host-usb-keyboard.md` and
`docs/testing/dos-host-hid-reread.md` are prior evidence for older builds.

## How its counts were taken

Line numbers are WINUSB's at `931b07f`, read with `git cat-file blob <commit>:<path>` in rdc-usb-core's mirror. The resident part: the offset of `resident_end` in NASM's listing of `rdcudos.asm` (`nasm -f bin -l`), at this branch's parent and at its head. The image: the size of `out\dos\RDCUCORE.BIN` as `scripts\build.ps1 -Target src` prints it.
