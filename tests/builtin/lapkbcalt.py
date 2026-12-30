#!/usr/bin/env python3
"""lapkbcalt.py - named cases of lapkbc.py's model, one for each rule of design record 0058
(sections 6 and 9), and altered copies of src/builtin/dos/rdculapk.inc and rdculapj.inc,
one rule undone in each. The code as it is passes every case; each altered copy must fail
the case named for it.

    python3 lapkbcalt.py --nasm EXE --winhid DIR --work DIR

Linux or WSL, as lapkbc.py. Test code, not a driver of this project; written new in
rdc-usb-dos."""

import argparse
import shutil
import sys
from pathlib import Path

import lapkbc as L

MS = L.MS


class Case(L.Model):
    """The model with a hook on the driver's writes."""
    when = None

    def port_out(self, port, v):
        super().port_out(port, v)
        if self.when and self.when[0](self, port, v):
            act, self.when = self.when[1], None
            act(self)


def model(image, lib):
    md = L.current = Case(image, lib)
    md.image = image
    lib.host_reset()
    return md


def end(md, ms=1200):
    md.typing = False
    md.idle(ms)
    L.judge(md)


def stall(ms, led=False):
    """The controller takes what it was just given only after ms."""
    def act(md):
        md.stuck_until = md.excuse = md.t + ms * MS
        if led:
            md.bios_due = 'led'
    return act


def command(n, from_start=True):
    return lambda md, port, v: port == 0x64 and v == n


def on_wire(md):
    md.key()
    md.kbd_start()


def wrote(md):
    """What rdculapo.h does for each write of kbc.c."""
    (L.ctypes.c_ubyte * 6).in_dll(md.lib, 'host_shared')[5] = 1


def program(md, v):
    """A write of a program's to port 64h, made whatever the input buffer holds, and taken
    after 0.1 ms."""
    md.ibf = [0x64, v, md.t + MS // 10]


# ---- the cases

def cut_d4(md):
    """A D4h whose data byte cannot follow is cancelled before anyone's next byte."""
    L.sc_start(md)
    md.stream = False
    md.idle(20)
    md.imr2 |= 0x10
    md.when = (command(0xD4), stall(10, led=True))
    md.m.iflag = 0
    md.idle(0)
    md.typing = False
    md.idle(50)
    md.typing = True
    while md.obf or md.ibf:
        md.idle(1)
    md.call('kbk_write', iflag=0, ax=0xD4F4)
    md.idle(200)
    end(md)


def cut_60(md):
    """A 60h whose data byte cannot follow is cancelled the same way."""
    md.when = (command(0x60), stall(10, led=True))
    L.sc_start(md)
    end(md)


def late_reply(md):
    """A reply to 20h after 50 ms, in the rule: the keyboard is held off until it is
    read."""
    md.reply_delay = 50 * MS
    L.sc_start(md)
    end(md)


def wire_key(md):
    """A byte already on the wire when ADh is sent, the reply to 20h slow."""
    md.typing = False
    md.reply_delay = 3 * MS
    md.when = (command(0xAD), on_wire)
    L.sc_start(md)
    end(md)


def waiting_key(md):
    """A keyboard byte that IRQ 1 does not take (masked) is never read by a transaction."""
    md.typing = False
    md.imr1 |= 2
    md.key(now=True)
    md.call('kbk_open', iflag=1, bx=1)
    md.imr1 &= ~2
    md.idle(50)
    end(md)


def failed_streaming(md):
    """A start that fails on a pad that ignores its reset and streams: the port stays off and
    the driver stays with its timer hook."""
    md.pad_mode = 'ignore'
    md.stream = md.stubborn = True
    kept = []
    call = md.call

    def spy(name, *a, **k):
        r = call(name, *a, **k)
        if name == 'kbi_end':
            kept.append(r[0])
        return r
    md.call = spy
    L.start(md)
    md.idle(600)
    end(md)
    if not md.ccb & 0x20:
        md.bad.append('the port is left on')
    if kept != [1]:
        md.bad.append('the driver does not stay: %r' % kept)


def failed_silent(md):
    """A failed start whose pad has answered its reset and is silent hands the port back:
    the core says so by kbk_pad_silent."""
    md.call('kbi_start')
    md.call('kbk_open', bx=1)
    L.core_begin(md)
    if L.command(md, 0xFF):
        md.bad.append('the reset is not answered')
    md.imr2 &= ~0x10            # the reset's answer is read
    md.idle(100)
    md.core(md.lib.kbk_pad_silent)
    md.call('kbk_close', cx=0)
    md.call('kbi_end', ax=1)
    end(md)
    if md.ccb & 0x20:
        md.bad.append('the silent pad\'s port is left off')


def long_call(md):
    """No reply to 20h: interrupts are off for no more than 100 ms and a little."""
    md.reply_delay = None
    md.max_off = 0
    md.call('kbk_open', iflag=1, bx=1)
    if md.max_off > 120 * MS:
        md.bad.append('interrupts off for %d ms' % (md.max_off // MS))
    end(md)


def busy_reader(md):
    """A pad that always has its next byte and a reader that takes each: the count moves, so
    no trip."""
    L.start(md)
    md.stream = True
    md.variant.add('full')
    for _ in range(40):
        md.idle(50)
        if md.flag(1):
            md.bad.append('the watch tripped on a reader at work (state %02X)' % md.flag(1))
            break
    md.stream = False
    end(md)


def lost_eoi(md):
    """IRQ 12 left in service while the pad streams: one deadline, which nothing renews."""
    L.start(md)
    md.stuck12 = md.isr12 = md.isr2 = True
    md.stream = md.stubborn = True
    md.idle(1500)
    end(md)


def quick_trip(md):
    """IRQ 12 masked and nobody at work: the port is off at the second tick."""
    L.start(md)
    md.imr2 |= 0x10
    md.stream = md.stubborn = True
    t = md.t
    while not md.ccb & 0x20 and md.t < t + 1000 * MS:
        md.idle(5)
    if md.t - t > 180 * MS:
        md.bad.append('the port was turned off after %d ms' % ((md.t - t) // MS))
    end(md)


def late_irq12(md):
    """Ticks one after another while IRQ 12 waits for its turn, as in a virtual machine that
    was held up: the byte is left to its reader."""
    L.start(md)
    md.stream = False
    md.idle(100)
    for _ in range(3):
        md.hold12 = True
        md.pq.append((md.t, 0x08))
        md.idle(3 * L.TICK // MS + 1)
        if md.flag(1) or md.ccb & 0x20 or not md.obf or md.obf[1] != 'aux':
            md.bad.append('the watch did not leave the byte to IRQ 12 (state %02X)' % md.flag(1))
        md.hold12 = False
        md.idle(20)
        if md.pq or md.obf and md.obf[1] == 'aux':
            md.bad.append('the byte was not read')
    end(md)


def masked_request(md, mask):
    """IRQ 12 asked for and masked in one of the controllers: the second tick, as ever."""
    L.start(md)
    if mask == 1:
        md.imr1 |= 4
    else:
        md.imr2 |= 0x10
    md.hold12 = md.stream = md.stubborn = True
    t = md.t
    while not md.ccb & 0x20 and md.t < t + 1000 * MS:
        md.idle(5)
    if md.t - t > 180 * MS:
        md.bad.append('the port was turned off after %d ms' % ((md.t - t) // MS))
    end(md)


def masked_first(md):
    masked_request(md, 1)


def masked_second(md):
    masked_request(md, 2)


def never_given(md):
    """IRQ 12 asked for, open and never given while the pad streams: the deadline, no more."""
    L.start(md)
    md.hold12 = md.stream = md.stubborn = True
    t = md.t
    while not md.ccb & 0x20 and md.t < t + 2000 * MS:
        md.idle(5)
    if not 7 * L.TICK < md.t - t < 11 * L.TICK:
        md.bad.append('the port was turned off after %d ms' % ((md.t - t) // MS))
    end(md)


def back_on(md):
    """One trip: the port is on again after a second."""
    L.start(md)
    md.stream = False
    md.imr2 |= 0x10
    md.pq.append((md.t, 0x55))
    md.idle(400)
    off = md.ccb & 0x20
    md.idle(1200)
    if not off or md.ccb & 0x20:
        md.bad.append('the port was not turned off and on again')
    end(md)


def third_trip(md):
    """The third trip within a minute stands the driver down, and the port stays off."""
    L.start(md)
    md.imr2 |= 0x10
    md.stream = md.stubborn = True
    md.idle(5000)
    end(md)
    if not md.flag(1) & 1 or not md.ccb & 0x20:
        md.bad.append('not stood down: state %02X' % md.flag(1))


def drains(md):
    """The stand-down reads the pad's byte that is left before anything is passed on."""
    L.start(md)
    md.imr2 |= 0x10
    md.pq.append((md.t, 0x55))
    md.idle(2)
    md.call('kbk_standdown')
    if md.obf and md.obf[1] == 'aux':
        md.bad.append('a pad byte is left after the stand-down')
    end(md)


def stale_irq12(md):
    """An IRQ 12 left pending after the stand-down, a keyboard byte waiting: the BIOS's
    handler is not reached."""
    L.start(md)
    md.call('kbk_standdown')
    md.typing = False
    md.idle(20)
    md.imr1 |= 2
    md.imr2 &= ~0x10
    md.key(now=True)
    md.irr12 = True
    md.idle(20)
    md.imr1 &= ~2
    md.idle(20)
    end(md)


def down_stays_off(md):
    """After the stand-down a queued pad command does not put the port on."""
    L.start(md)
    md.call('kbk_standdown')
    md.typing = False
    md.idle(50)
    md.call('kbk_write', iflag=0, ax=0xD4F4)
    md.idle(100)
    end(md)
    if not md.ccb & 0x20:
        md.bad.append('the port is on again')


def core_after_down(md):
    """A core that sends A8h after the stand-down: kbw_leave turns the port off again."""
    L.start(md)
    md.call('kbk_standdown')

    def rude():
        wrote(md)
        md.port_out(0x64, 0xA8)
        md.t += 10
        md.update()
    md.core(rude)
    md.bad = [b for b in md.bad if 'after the stand-down' not in b]
    end(md)
    if not md.ccb & 0x20:
        md.bad.append('the port is on again')


def core_leaves_ad(md):
    """A core that returns with ADh not undone: kbw_leave sends AEh."""
    L.start(md)

    def bad_core():
        wrote(md)
        md.port_out(0x64, 0xAD)
        md.t += 10
        md.update()
    md.core(bad_core)
    end(md)


def owed_ae(md):
    """A controller busy past every wait when AEh is due: sent at a later tick."""
    md.when = (command(0xAD), stall(150))
    L.sc_start(md)
    end(md)


def owed_at_end(md):
    """An AEh still owed when a start ends: the driver stays and says so."""
    md.outside = 'the controller takes no command'
    md.when = (command(0xAD), stall(10 ** 9))
    r = md.call('kbi_start')
    md.call('kbk_open', bx=1)
    md.call('kbk_close', cx=0)
    cf = md.call('kbi_end', ax=1)[0]
    if not cf or not md.printed:
        md.bad.append('the driver unloads with an AEh owed (CF %d, printed %r)' % (cf, md.printed))


def budget(md):
    """Ten seconds into a start nothing more is taken."""
    md.call('kbi_start')
    md.idle(10100)
    if not md.call('kbk_open', bx=1)[0]:
        md.bad.append('the port is taken after the budget')
    md.call('kbi_end', ax=1)
    end(md)


def wrong_reply(md):
    """A reply to 20h that is not a PC's command byte: nothing is written or taken."""
    md.reply_bad = 0x30
    if not md.call('kbk_open', bx=1)[0]:
        md.bad.append('the port is taken on a wrong reply')
    end(md)


def stale_in_trip(md):
    """The watch read the pad's byte and left its IRQ 12 pending: the handler ends it."""
    L.start(md)
    md.stream = False
    md.idle(20)
    md.imr2 |= 0x10
    md.pq.append((md.t, 0x55))
    md.idle(200)
    md.typing = False
    md.idle(20)
    md.imr1 |= 2
    md.imr2 &= ~0x10
    md.key(now=True)
    md.irr12 = True
    if not md.call('kbw_irq12', iflag=0)[0]:
        md.bad.append('an IRQ 12 with no byte of the pad goes on to the BIOS')
    md.irr12 = False
    md.imr1 &= ~2
    md.idle(20)
    end(md)


def slow_off(md):
    """A controller that takes A7h after 3 ms while the pad has a second byte: that byte is
    read too, at the next tick."""
    L.start(md)
    md.stream = False
    md.idle(20)
    md.imr2 |= 0x10
    md.pq += [(md.t, 0x55), (md.t, 0x56)]
    md.slow = 3 * MS
    t = md.t
    while not md.ccb & 0x20 and md.t < t + 1000 * MS:
        md.idle(2)
    md.typing = False
    md.idle(70)
    if md.obf and md.obf[1] == 'aux':
        md.bad.append('a byte of the pad is left after the port went off')
    md.slow = 4
    end(md)


def not_ours(md):
    """A start that stops before the controller is touched writes it nothing."""
    before = md.accesses
    md.call('kbi_start')
    md.accesses = before
    n = len(md.sigs)
    md.call('kbk_close', cx=0)
    md.call('kbw_leave', iflag=0)
    md.call('kbi_end', ax=1)
    if any(s[1] for s in md.sigs[n:]):
        md.bad.append('the controller is written to')
    end(md)


def spent_in_txn(md):
    """The budget ends while a transaction lets interrupts in: it takes nothing more."""
    md.call('kbi_start')
    md.when = None
    md.m.mem[L.CODE * 16 + md.at['kbk_shared'] + 2] = 0
    md.typing = False
    md.imr1 |= 2
    md.key(now=True)
    spent = md.t + 20 * MS
    old = md.update

    def update():
        old()
        if md.t > spent:
            md.m.mem[L.CODE * 16 + md.at['kbk_shared'] + 2] = 1
            md.imr1 &= ~2
    md.update = update
    if not md.call('kbk_open', iflag=1, bx=1)[0]:
        md.bad.append('the port is taken after the budget')
    md.update = old
    md.call('kbi_end', ax=1)
    end(md)


def drain_key(md):
    """A key that comes after the drain looked: the pass writes nothing."""
    L.start(md)
    md.typing = False
    md.idle(20)
    md.imr1 |= 2
    md.key(now=True)
    if not md.call('kbk_write', iflag=0, ax=0xD24C)[0]:
        md.bad.append('a byte is injected over a waiting key')
    md.imr1 &= ~2
    md.idle(20)
    end(md)


def failed_call(md):
    """A pointing call that enables nothing gives no client the port."""
    L.start(md)
    md.call('kbk_standdown')
    md.call('kbw_pass', ax=0xC205, bx=0x0300)

    def rude():
        wrote(md)
        md.port_out(0x64, 0xA8)
        md.t += 10
        md.update()
    md.core(rude)
    md.bad = [b for b in md.bad if 'after the stand-down' not in b]
    end(md)
    if not md.ccb & 0x20:
        md.bad.append('the port is on again')


def silent_forgotten(md):
    """A pad said silent and then taken up again: its port is not left on at a hand-back."""
    md.call('kbi_start')
    md.call('kbk_open', bx=1)
    L.core_begin(md)
    md.core(md.lib.kbk_pad_silent)
    L.command(md, 0xF4)
    md.call('kbk_close', cx=0)
    md.call('kbi_end', ax=1)
    md.stream = False
    end(md)
    if not md.ccb & 0x20:
        md.bad.append('the port is left on')


def close_retried(md):
    """One wrong reply at a hand-back: the aux interrupt bit is put back all the same."""
    L.start(md)
    md.stream = False
    md.idle(20)
    md.reply_bad = 0x30
    md.call('kbk_close', cx=0)
    end(md)
    if (md.ccb ^ md.ccb0) & 2:
        md.bad.append('the aux interrupt bit is left changed')


def uncounted_reader(md):
    """A reader that does not call kbw_taken, as the BIOS's: a byte that waits at two
    ticks running, a new one each time, is not one nobody takes."""
    L.start(md)
    md.stream = False
    md.idle(100)
    a = L.CODE * 16 + md.at['reader']
    k = next(k for k in range(a, a + 16) if md.m.mem[k] == 0xE8)
    md.m.mem[k:k + 3] = bytes((0x90, 0x90, 0x90))
    md.pq += [(md.next_tick + n * L.TICK, 0x08) for n in range(12)]
    md.idle(900)
    if md.flag(1) & 3:
        md.bad.append('the watch tripped on a reader that is not counted (state %02X)'
                      % md.flag(1))
    end(md)


def quiet(md):
    """Started, nothing typed, the pad silent."""
    L.start(md)
    md.stream = False
    md.typing = False
    md.idle(100)


def works(md):
    """A key typed now reaches the BIOS."""
    md.typing = True
    md.key()
    md.next_key = md.t + 43 * MS
    end(md)


def bios_gave_up(md):
    """The controller stands still for 102 ms with a key's ADh in it, from just after a
    tick: the BIOS gives its AEh up, and the controller is back before the next tick looks."""
    md.variant.add('biosgive')
    md.biosad = True
    quiet(md)
    while md.next_tick - md.t < 50 * MS:
        md.idle(1)
    md.kq.append((0x1E, md.t, 'key'))
    md.sent.append(0x1E)
    md.idle(1)
    md.stuck_until = md.excuse = md.t + 102 * MS
    md.idle(300)
    works(md)


def lost_unseen(md):
    """A program's AEh lost in a controller that stands still, no key and no call of ours
    near: the tick sees it and owes the AEh."""
    quiet(md)
    program(md, 0xAD)
    md.stuck_until = md.excuse = md.t + 200 * MS
    md.idle(400)
    if md.ccb & 0x10:
        md.bad.append('the keyboard is off 200 ms after the controller is back')
    works(md)


def a7_written_over(md):
    """A stand-down's A7h written over by the BIOS before the controller took it."""
    quiet(md)
    md.stuck_until = md.excuse = md.t + 300 * MS
    md.call('kbk_standdown')
    md.idle(120)
    md.ibf = [0x64, 0xAE, md.t + 4]
    md.idle(400)
    if not md.ccb & 0x20:
        md.bad.append('the pad\'s port is on after the stand-down')
    works(md)


def held_on_purpose(md):
    """A program holds the keyboard off for 150 ms, its ADh written just before a tick, on a
    controller that loses nothing, and the core is polled at every tick meanwhile: no AEh of
    ours comes between."""
    quiet(md)
    md.idle((md.next_tick - md.t - 2) // MS)
    while md.t < md.next_tick - 3:
        md.t += 1
        md.update()
    program(md, 0xAD)
    md.update()
    n = len(md.sigs)
    for _ in range(3):
        md.idle(50)
        md.core(lambda: None)
    if [s for s in md.sigs[n:] if s[0] == 0x64 and s[1]]:
        md.bad.append('the driver writes while a program holds the keyboard off')
    if not md.ccb & 0x10:
        md.bad.append('the keyboard is on again before the program\'s AEh')
    program(md, 0xAE)
    md.idle(5)
    works(md)


def busy_start(md):
    """A controller busy at the very start, a key's ADh in it: the driver stays with its
    timer hook, says so once, and the keyboard is on after the controller is back."""
    said = []
    dos = md.dos_print
    md.m.traps[0xF0000 + 0x200] = lambda m: (said.append(1), dos(m))[1]
    md.typing = False
    program(md, 0xAD)
    md.stuck_until = md.excuse = md.t + 400 * MS
    if not md.call('kbi_start')[0]:
        md.bad.append('the start goes on')
    md.call('kbk_close', cx=0)
    if not md.call('kbi_end', ax=1)[0]:
        md.bad.append('the driver unloads with an AEh owed')
    if len(said) != 1:
        md.bad.append('the line is printed %d times' % len(said))
    md.idle(600)
    if md.ccb & 0x10:
        md.bad.append('the keyboard is off after the controller is back')
    works(md)


def masked_start(md):
    """The same start with IRQ 0 masked throughout: no tick sees the controller busy, and
    the AEh is owed all the same."""
    md.imr1 |= 1
    md.typing = False
    program(md, 0xAD)
    md.stuck_until = md.excuse = md.t + 400 * MS
    if not md.call('kbi_start')[0]:
        md.bad.append('the start goes on')
    md.call('kbk_close', cx=0)
    if not md.call('kbi_end', ax=1)[0]:
        md.bad.append('the driver unloads with an AEh owed')
    md.idle(600)
    md.imr1 &= ~1
    md.idle(100)
    if md.ccb & 0x10:
        md.bad.append('the keyboard is off after the controller is back')
    works(md)


def no_controller(md):
    """Port 64h reads FFh: nothing is owed, and the driver unloads."""
    answer = md.answer
    md.answer = lambda port: 0xFF if port == 0x64 else answer(port)
    md.typing = False
    md.call('kbi_start')
    md.call('kbk_close', cx=0)
    if md.call('kbi_end', ax=1)[0]:
        md.bad.append('the driver stays without a keyboard controller')


def swept(scenario, variant, place, fault):
    """One run of lapkbc.py's sweep as a case: what the model lets pass has to fail with the
    rule undone.  place: the share of the run's accesses at which the fault is put in."""
    def case(md):
        n = L.run(md.image, md.lib, scenario, None, variant).accesses
        for k in range(20):
            at = int(n * (place + k / 100))
            md.bad += L.run(md.image, md.lib, scenario, (at, fault), variant).bad[:1]
    case.__name__ = 'swept %s %r %s' % (scenario, variant, fault)
    return case


# The model's three allowances: a key sent in a run's last moment has another second, the
# BIOS waits for the input buffer, and its byte may be the data of a command that waited
# for more than 20 ms.
LAST_KEY = swept('windows', (), 0.8, 'key')
PATIENT = swept('start', ('bioswait',), 0.0, 'stuck30')
def guest(md, status):
    """Windows in 386 enhanced mode: the ports are the virtual machine's. What is written is
    thrown away and noted."""
    md.enhanced = True
    md.lost = []
    md.port_in = md.m.port_in = lambda port: status if port == 0x64 else 0x08 if port == 0x60 else 0xFF
    md.m.port_out = lambda port, v: md.lost.append((port, v)) if port in (0x60, 0x64) else None


def host(md):
    del md.port_in
    md.m.port_in, md.m.port_out = md.port_in, md.port_out
    md.enhanced = False


def slow_box(md):
    """A byte of the pad that a virtual machine does not take for seconds is not this
    driver's: nothing is written, no trip counted, and 1606h gets the pad."""
    L.sc_start(md)
    md.stream = False
    md.call('kbk_close', cx=0, iflag=0)
    md.typing = False
    md.idle(50)
    guest(md, 0x21)
    for _ in range(100):
        md.m.interrupt(8)
        while not (md.m.ip == L.RET and md.m.s[L.i86.CS] == L.CODE):
            md.one()
    if md.lost:
        md.bad.append('written to the virtual controller: %r' % md.lost[:4])
    if not md.asked:
        md.bad.append('Windows was not asked about')
    host(md)
    md.typing = True
    if md.call('kbk_open', bx=1, iflag=0)[0]:
        md.bad.append('the pad is not taken back')
    end(md)


def kept_debt(md):
    """An AEh and an A7h owed as Windows starts are kept, and paid after it."""
    L.sc_start(md)
    md.stream = False
    md.stuck_until = md.excuse = md.t + 400 * MS
    md.call('kbk_close', cx=0, iflag=0)
    md.typing = False
    guest(md, 0x18)
    for _ in range(5):
        md.m.interrupt(8)
        while not (md.m.ip == L.RET and md.m.s[L.i86.CS] == L.CODE):
            md.one()
    base = L.CODE * 16
    owed = md.m.mem[base + md.at['kb_ae']], md.m.mem[base + md.at['kb_a7']]
    if md.lost or not all(owed):
        md.bad.append('a debt was paid to the virtual controller: %r, owed %r' % (md.lost[:4], owed))
    host(md)
    md.typing = True
    md.idle(700)
    if not md.ccb & 0x20 or md.ccb & 0x10:
        md.bad.append('the debt was not paid after Windows')
    end(md)


def no_enhanced(md):
    """Given back and no Windows there: the watch acts as ever."""
    L.sc_start(md)
    md.call('kbk_close', cx=0, iflag=0)
    md.imr2 |= 0x10
    md.ccb &= ~0x20
    md.stream = md.stubborn = True
    md.idle(900)
    if not md.asked or not md.ccb & 0x20:
        md.bad.append('the port was not turned off')
    end(md)


LED_DATA = swept('drain', ('led',), 0.3, 'stuck300')

CASES = (slow_box, kept_debt, no_enhanced, bios_gave_up, lost_unseen, a7_written_over, held_on_purpose,
         busy_start, masked_start,
         no_controller, LAST_KEY, PATIENT, LED_DATA, uncounted_reader, silent_forgotten, close_retried, wrong_reply, stale_in_trip, slow_off, not_ours, spent_in_txn, drain_key, failed_call,
         cut_d4, cut_60, late_reply, wire_key, waiting_key, failed_streaming, failed_silent,
         long_call, busy_reader, lost_eoi, quick_trip, late_irq12, masked_first, masked_second,
         never_given, back_on, third_trip, drains,
         stale_irq12, down_stays_off, core_after_down, core_leaves_ad, owed_ae, owed_at_end,
         budget)

K, J = 'rdculapk.inc', 'rdculapj.inc'
LEFT_OFF = ('        mov ah, 0AEh\n        jmp kb_step\n', '        mov ah, 0ADh\n        jmp kb_step\n')
ALTERED = (
    ('the watch acts on the virtual controller', K, '.act:   call kb_guest\n        jc .none\n', '.act:\n', slow_box),
    ('a debt is paid to the virtual controller', K, '        call kb_guest                   ; a debt is kept while Windows has the controller\n        jc .done\n', '', kept_debt),
    ('any answer is Windows', K, '        jz .no\n.yes:   stc', '.yes:   stc', no_enhanced),
    # name, file, the text, what replaces it, the case that must fail
    ('a cut command is left open', K, '.cut:   call kb_ae_now ', '.cut:   ', cut_d4),
    ('a failed transaction sends no AEh', K, '.fail:  call kb_ae_now                  ; every',
     '.fail:                                  ; every', cut_60),
    ('20h waited for 4 ms', K, 'cmp dx, KB_50MS', 'cmp dx, KB_2MS', late_reply),
    ('no wait for a byte on the wire', K, '        call kb_delay\n', '', wire_key),
    ('a waiting keyboard byte is read', K, '        sti                             ; a keyboard byte',
     '        jmp .aux\n        sti                             ; a keyboard byte', waiting_key),
    ('a failed start turns the port on', K, '        cmp cl, 1\n        jne .shut\n', '',
     failed_streaming),
    ('the driver unloads with the port off', J, '        jz .go\n.stay:', '        jmp short .go\n.stay:',
     failed_streaming),
    ('a silent pad\'s port is left off', K, '        cmp cl, 1\n        jne .shut\n',
     '        jmp .shut\n', failed_silent),
    ('the reply is waited for 400 ms', K, 'mov bl, 2                       ; up to 100 ms',
     'mov bl, 8                       ; ', long_call),
    ('no count of progress', K, '        je .same\n.first:', '        jmp short .same\n.first:',
     busy_reader),
    ('a reader at work renews the deadline', K, '.busy:  mov byte [cs:kb_idle], 0',
     '.busy:  mov byte [cs:kb_idle], 0\n        mov byte [cs:kb_left], KB_DEADLINE', lost_eoi),
    ('no act before the deadline', K, 'cmp byte [cs:kb_idle], 2        ; nobody',
     'cmp byte [cs:kb_idle], 200      ; nobody', quick_trip),
    ('a request for IRQ 12 is not looked at', K, '        jz .idle                        ; held',
     '        jmp short .idle                 ; held', late_irq12),
    ('the first controller\'s mask is not looked at', K, '        test al, 04h\n        jz .busy\n',
     '        jmp short .busy\n', masked_first),
    ('the second controller\'s mask is not looked at', K, '        test al, 10h\n        jnz .idle\n', '',
     masked_second),
    ('a request renews the deadline', K, '        test al, 04h\n        jz .busy\n',
     '        test al, 04h\n        jnz .idle\n        mov byte [cs:kb_left], KB_DEADLINE\n'
     '        jmp short .busy\n', never_given),
    ('the port is not put on again', K, '.on:    mov al, 0A8h', '.on:    mov al, 0A7h', back_on),
    ('no stand-down at the third trip', K, '        jb kb_down              ; the third',
     '        ; ', third_trip),
    ('the stand-down leaves the byte', K,
     '        call kb_a7_now\n        call kb_drop\n        jmp kb_drained',
     '        call kb_a7_now\n        jmp kb_drained', drains),
    ('a queued pad byte is written after a stand-down', K,
     '        jnz .ok\n.go:', '.go:', down_stays_off),
    ('kbw_leave sends no A7h', K, '.off:   call kb_a7_now\n', '.off:\n', core_after_down),
    ('kbw_leave sends no AEh', K, 'mov byte [cs:kb_wrote], 0\n        call kb_ae_now\n',
     'mov byte [cs:kb_wrote], 0\n',
     core_leaves_ad),
    ('an owed AEh is sent once', K,
     '.free:  mov si, kb_ae\n        mov ah, 0AEh\n        call kb_step\n', '.free:\n', owed_ae),
    ('an owed AEh is not told', J, '        cmp byte [cs:kb_ae], 0\n        je .port\n',
     '        jmp short .port\n', owed_at_end),
    ('any reply without reserved bits is written', K, '        jne .fail\n        cmp byte [cs:kb_want]',
     '        cmp byte [cs:kb_want]', wrong_reply),
    ('an IRQ 12 with no byte goes on', K, '        jne .end\n        inc byte',
     '        jne .mine\n        inc byte', stale_in_trip),
    ('IRQ 12 does not count the byte', K,
     '        inc byte [cs:kb_taken_n]        ; every byte', '        ; every byte',
     uncounted_reader),
    ('no second read after a slow A7h', K, '        call kb_drop                    ; a byte sent before', '        ; ', slow_off),
    ('a controller never touched is written', K, '        jz .done                        ; never begun', '        ; ', not_ours),
    ('the transaction ignores the budget', K, '        jne .fail\n        sti\n', '        sti\n', spent_in_txn),
    ('the drain does not look again', K, '        test al, 03h\n        jnz .busy\n', '', drain_key),
    ('any pointing call gives the client the port', K,
     '        cmp ax, 0C200h\n        jne .yes\n        cmp bh, 1\n        jne .yes\n', '',
     failed_call),
    ('the hand-back tries once', K, '        jnc .state\n        call kb_txn', '        jmp short .state\n        call kb_txn',
     close_retried),
    ('the BIOS\'s time-out makes no debt', K, '        call kb_ibf\n        jnc .taken\n        call kb_owe\n',
     '        call kb_ibf\n', bios_gave_up),
    ('a tick makes no debt', K, '        jnc .pay\n        call kb_owe\n', '', lost_unseen),
    ('an A7h written over is done with', K, '        mov byte [cs:kb_a7], 1\n.done:  ret',
     '.done:  ret', a7_written_over),
    ('AEh after every call', K, '        cmp byte [cs:kb_wrote], 0\n        je .done\n', '',
     held_on_purpose),
    ('a tick owes at the first look', K,
     '        call kb_ibf\n        jnc .pay\n', '        in al, 64h\n        test al, 02h\n        jz .pay\n',
     held_on_purpose),
    ('ticks before the first transaction look at nothing', K,
     '.owed:  cmp byte [cs:kb_flags], 0\n        je .done\n',
     '.owed:  test byte [cs:kb_flags], KBF_TOUCHED\n        jz .done\n', busy_start),
    ('a busy start leaves the debt to a tick', J, '        call kb_owe\n', '', masked_start),
    ('the line is said again', J, '        jnz .said\n', '', busy_start),
    ('a missing controller is owed', K, '        cmp al, 0FFh\n        je .done\n', '', no_controller),
    # the model's allowances: each with a fault of the driver it must not cover
    ('the keyboard left off, a key in the last moment', K, *LEFT_OFF, LAST_KEY),
    ('the keyboard left off, a BIOS that waits', K, *LEFT_OFF, PATIENT),
    ('the keyboard left off, a BIOS byte taken as data', K, *LEFT_OFF, LED_DATA),
    ('no budget', K, '        mov byte [cs:kb_spent], 1\n', '', budget),
)


def run(image, lib, case):
    md = model(image, lib)
    try:
        case(md)
    except (L.Stop, L.i86.Unsupported) as e:
        md.bad.append(str(e))
    return md.bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--nasm', default='nasm')
    ap.add_argument('--winhid', required=True)
    ap.add_argument('--work', required=True)
    args = ap.parse_args()
    work = Path(args.work)
    src = L.REPO / 'src' / 'builtin' / 'dos'
    image, lib = L.build(args, src)
    fails = 0
    for case in CASES:
        bad = run(image, lib, case)
        if bad:
            fails += 1
            print('FAIL case %s: %s' % (case.__name__, '; '.join(bad[:3])))
    for i, (name, file, old, new, case) in enumerate(ALTERED):
        d = work / ('alt%d' % i)
        shutil.rmtree(d, ignore_errors=True)
        shutil.copytree(src, d / 'src')
        text = (d / 'src' / file).read_text()
        if text.count(old) != 1:
            fails += 1
            print('FAIL altered "%s": its text is found %d times' % (name, text.count(old)))
            continue
        (d / 'src' / file).write_text(text.replace(old, new))
        a = argparse.Namespace(nasm=args.nasm, winhid=args.winhid, work=str(d))
        aimage, alib = L.build(a, d / 'src')
        bad = run(aimage, alib, case)
        if not bad:
            fails += 1
            print('FAIL altered "%s" passes %s' % (name, case.__name__))
    print('%d cases, %d altered copies, %d failures' % (len(CASES), len(ALTERED), fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
