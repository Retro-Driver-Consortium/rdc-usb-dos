#!/usr/bin/env python3
"""kqalter.py - altered copies of src/dos/rdcukq.c that tests/dos-host/kqmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0003, section 6.10; issue 0015).
Each alteration undoes a rule of the controller drain or pointer publication;
the copy is written into a folder of its own, kqmodel.c is built with that folder first on
the include path and run, and it must fail. Each alteration's text must occur exactly once
in rdcukq.c.

    python kqalter.py --src rdcukq.c --work DIR -- <the compile command>

In the compile command, {inc} stands for the altered copy's folder and {exe} for the
program to build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

TIMEOUT = "    if (i == 10000) return;\r\n"
ADVANCE = "    cb->kq_tail = (u8)((cb->kq_tail + 1) % WIN_KQLEN);\r\n"
DATA = "    outb(0x60, (u8)e);\r\n"
COMMAND = "    outb(0x64, (u8)(e >> 8));\r\n"
RETRY = [
    ("tail advances on timeout", TIMEOUT,
     "    if (i == 10000) {\r\n    " + ADVANCE + "        return;\r\n    }\r\n"),
    ("data written on timeout", TIMEOUT,
     "    if (i == 10000) {\r\n    " + DATA + "        return;\r\n    }\r\n"),
    ("retry skips the command", COMMAND,
     "    if (!retry) " + COMMAND.lstrip()),
    ("retry writes the data twice", TIMEOUT + DATA,
     TIMEOUT + DATA + "    if (retry) " + DATA.lstrip()),
]

ALTERATIONS = [
    ("/NOKBC drops a USB mouse",
     "    if (cb == NULL) return;\r\n    rdcu_kqst.mouse++;",
     "    if (cb == NULL || (rdcu_opts & OPT_NOKBC)) return;\r\n    rdcu_kqst.mouse++;"),
    ("/NOKBC drops a tablet",
     "    if (cb == NULL) return;             /* /NOKBC: as in plat_mouse */",
     "    if (cb == NULL || (rdcu_opts & OPT_NOKBC)) return;"),
    ("/NOKBC sends PS/2 packets from the pointer block",
     "    if (rdcu_opts & OPT_NOKBC) {        /* no PS/2 mouse data, by either way */",
     "    if (0) {"),
    ("/NOKBC sends PS/2 packets on record 0003's path",
     "    if ((rdcu_opts & OPT_NOKBC) || !(cb->flags & (CBF_AUXWIN | CBF_AUXBIOS))) {",
     "    if (!(cb->flags & (CBF_AUXWIN | CBF_AUXBIOS))) {"),
    ("/NOKBC still types the side buttons",
     "    if (!(pressed & 0x18) || (rdcu_opts & OPT_NOKBC))",
     "    if (!(pressed & 0x18))"),
    ("the tail moved before the data write",
     DATA + 'advance:\r\n' + ADVANCE,
     ADVANCE + DATA + '    return;\r\nadvance:\r\n' + ADVANCE),
    ("data written and tail moved while IBF is still set",
     "    if (i == 10000) return;\r\n",
     ""),
    ("the time left running when the queue empties (WINUSB's line)",
     "    if (cb->kq_head == cb->kq_tail) {\r\n        aux_timed = 0;\r\n        return;",
     "    if (cb->kq_head == cb->kq_tail) {\r\n        return;"),
    ("the time left running while the BIOS talks to the pointing device",
     "pointing device */\r\n        aux_timed = 0;\r\n        return;",
     "pointing device */\r\n        return;"),
    ("the queue's tail not compared",
     " || aux_tail != cb->kq_tail",
     ""),
    ("the tail not kept",
     "            aux_tail = cb->kq_tail;",
     "            ;"),
    ("IRQ 12 not looked at",
     " || aux_owed()",
     ""),
    ("the masks not looked at",
     "    if ((inb(0x21) & 0x04) || (inb(0xA1) & 0x10)) return 0;",
     "    if (0) return 0;"),
    ("the in-service register not looked at",
     "    v = inb(0xA0);\r\n    outb(0xA0, 0x0A);",
     "    v = 0;\r\n    outb(0xA0, 0x0A);"),
    ("the request register not looked at",
     "    v |= inb(0xA0);",
     "    ;"),
    ("the in-service register left to be read",
     "    outb(0xA0, 0x0A);\r\n    v |= inb(0xA0);",
     "    v |= inb(0xA0);"),
    ("the time stamped 1 ms ahead at an even millisecond (WINUSB's | 1)",
     "            aux_since = rdcu_ms();",
     "            aux_since = rdcu_ms() | 1;"),
    ("the flag not set",
     "            aux_timed = 1;",
     "            ;"),
    ("every line of the second 8259",
     "    return (v & 0x10) != 0;",
     "    return v != 0;"),
]


# Record 0049, section 7.1.
ALTERATIONS += [
    ('no status read next to the command',
     '    st = inb(0x64);\r\n    if (st & 0x03) {\r\n        kq_prefix_back(st);\r\n        return;\r\n    }\r\n    e = cb->kq',
     '    e = cb->kq'),
    ('pointer block ignored',
     '    publish_winhid(reader, &pad_wheel);',
     '    if (0) publish_winhid(reader, &pad_wheel);'),
    ('retry counts as invalid',
     '!have_report || i != sizeof(report)',
     '1'),
    ('changed retry accepted as identical',
     '!have_report || i != sizeof(report)',
     '!have_report'),
    ('half-range jump allowed',
     'delta >= 0x80000000UL',
     'delta > 0x80000000UL'),
    ('first forward gap rejected',
     'if (delta >= 0x80000000UL)',
     'if (delta >= 0x80000000UL || (!have_report && delta != 1))'),
    ('gap not counted',
     'if (delta != 1) ptr->gaps++;',
     'if (delta != 1) ptr->gaps += 0;'),
    ('producer overrun ignored',
     'if (report.flags & PTR_OVERRUN) ptr->overruns++;',
     'if (report.flags & PTR_OVERRUN) ptr->overruns += 0;'),
    ('ring gap dropped before acceptance',
     'if (!token) return;',
     'if (!token) return;\r\n    ptr->ring_overrun = 0;'),
    ('poll consumes only three reports',
     'n < 4 && ptr->count',
     'n < 3 && ptr->count'),
    ('held-only reports deliver motion',
     '        if (!held_only) {',
     '        if (1) {'),
    ('USB tablet does not rebase on a generation change',
     'generation != route_generation || route != last_route',
     'route != last_route'),
    ('USB packet remainder survives a format change',
     '        packet_dx = packet_dy = 0;\r\n        packet_dirty = (old != packet_buttons);',
     '        packet_dirty = (old != packet_buttons);'),
    ('USB tablet keeps baseline across formats',
     'usb_abs_have = absolute;',
     'if (absolute) usb_abs_have = 1;'),
    ('USB tablet uses raw rather than 1024-step scale',
     '(x >> 6) - usb_abs_x',
     'x - usb_abs_x'),
    ('last sequence retained across tokens',
     '    if (token != report_token) {\r\n        last_report.seq = 0;',
     '    if (token != report_token) {\r\n        last_report.seq = 1;'),
    ('USB held mask ignored',
     'ptr->usb_held | ptr->winhid_held | ptr->bios_held',
     'ptr->winhid_held | ptr->bios_held'),
    ('winhid held mask ignored',
     'ptr->usb_held | ptr->winhid_held | ptr->bios_held',
     'ptr->usb_held | ptr->bios_held'),
    ('BIOS held mask ignored',
     'ptr->usb_held | ptr->winhid_held | ptr->bios_held',
     'ptr->usb_held | ptr->winhid_held'),
    ('retirement does not repair mailbox',
     'if (cb->mb_btn != pointer_held()) publish_buttons(reader);',
     'if (0) publish_buttons(reader);'),
    ('press latch lost',
     'u8 pressed = (u8)(held & ~cb->mb_btn);',
     'u8 pressed = 0;'),
    ('mailbox sequence not advanced',
     '    cb->mb_btn = held;\r\n    cb->mb_seq++;',
     '    cb->mb_btn = held;'),
    ('absolute sample leaves old relative motion',
     '        cb->mb_dx = cb->mb_dy = 0;\r\n        cb->mb_absx',
     '        cb->mb_absx'),
    ('relative sample bypasses absolute position',
     '} else if (cb->mb_flags & 1) {',
     '} else if (0) {'),
    ('absolute adjustment wraps below zero',
     '    if (next < 0) return 0;',
     '    if (next < 0) return (u16)next;'),
    ('USB wheel sampled at report time',
     '    usb_wheel = clamp(usb_wheel + dz, 32000);',
     '    if (!(cb->wheel_ctl & 1)) { wheel_to_keys(dz); dz = 0; }\r\n    usb_wheel = clamp(usb_wheel + dz, 32000);'),
    ('wheel routed without mailbox reader',
     'if (reader && wheel) {',
     'if (wheel) {'),
    ('unread wheel lost on key policy',
     '        wheel_to_keys(clamp(wheel, 4));',
     '        cb->mb_dz = 0;\r\n        wheel_to_keys(clamp(wheel, 4));'),
    ('NOKBC blocks winhid software wheel',
     '    if (software_wheel) {',
     '    if (software_wheel && !(rdcu_opts & OPT_NOKBC)) {'),
    ('NOKBC wheel conversion still entered',
     '    } else if (!(rdcu_opts & OPT_NOKBC)) {\r\n        wheel_to_keys(clamp(wheel, 4));',
     '    } else {\r\n        u32 opts = rdcu_opts;\r\n        rdcu_opts &= ~OPT_NOKBC;\r\n        wheel_to_keys(clamp(wheel, 4));\r\n        rdcu_opts = opts;'),
    ('wheel groups consume the key-release reserve',
     'kq_space() < 4 + KQ_RESERVE',
     'kq_space() < 4'),
    ('relay fails to fence DOS mailbox',
     '           last_route != RDCU_PTR_ROUTE_RELAY_LIVE;',
     '           1;'),
    ('Windows mailbox loses precedence',
     '    if (cb->flags & CBF_WINMBOX) return 1;',
     '    if ((cb->flags & CBF_WINMBOX) && last_route != RDCU_PTR_ROUTE_RELAY_LIVE) return 1;'),
]

# Record 0049, sections 5.3 and 5.3.1.
ALTERATIONS += [
    ('relay skips the C2 ring',
     '    int direct = relay || c2_direct();',
     '    int direct = c2_direct();'),
    ('combined software still sends standalone packets',
     'return last_route == RDCU_PTR_ROUTE_STANDALONE && !peer_owns_aux() &&',
     'return (last_route == RDCU_PTR_ROUTE_STANDALONE ||\r\n'
     '            last_route == RDCU_PTR_ROUTE_COMBINED_SOFTWARE) &&'),
    ('BIOS claim publishes a relay packet',
     '    if (standalone || last_route == RDCU_PTR_ROUTE_RELAY_LIVE) {',
     '    if (standalone || last_route == RDCU_PTR_ROUTE_RELAY_LIVE ||\r\n'
     '        last_route == RDCU_PTR_ROUTE_COMBINED_BIOS_CLAIMED) {\r\n'
     '        if (last_route == RDCU_PTR_ROUTE_COMBINED_BIOS_CLAIMED) c2_put(8, (u8)dx, (u8)dy);'),
    ('relay publishes at report entry',
     '        if (standalone && (edge || c2_direct() || !(cb->flags & CBF_WHEEL4)))\r\n'
     '            flush_packets(0);',
     '        flush_packets(!standalone);'),
    ('winhid motion enters the relay',
     '        ptr->winhid_held = report.buttons;',
     '        ptr->winhid_held = report.buttons;\r\n'
     '        if (last_route == RDCU_PTR_ROUTE_RELAY_LIVE) c2_put(8, (u8)report.dx, (u8)report.dy);'),
    ('all eight C2 slots used',
     'return C2QLEN - 1 - (int)',
     'return C2QLEN - (int)'),
    ('relay drops motion left when the queue fills',
     '        packet_dirty = (packet_dx || packet_dy);\r\n    }',
     '        packet_dirty = (packet_dx || packet_dy);\r\n    }\r\n'
     '    if (relay) packet_dirty = 0;'),
    ('serial change retains packet remainder',
     '        packet_dx = packet_dy = usb_wheel = 0;',
     '        if (serial == relay_serial) packet_dx = packet_dy = usb_wheel = 0;'),
    ('serial change retains tablet baseline',
     '        usb_abs_have = packet_dirty = packet_rebase = 0;',
     '        packet_dirty = packet_rebase = 0;\r\n        if (serial == relay_serial) usb_abs_have = 0;'),
    ('image repeats shell initial held sample',
     '        relay_serial = serial;',
     '        if (route == RDCU_PTR_ROUTE_RELAY_LIVE && serial != relay_serial) packet_dirty = 1;\r\n'
     '        relay_serial = serial;'),
    ('relay sends aggregate held state',
     'u8 b0 = (u8)(0x08 | (usb_buttons & 7));',
     'u8 b0 = (u8)(0x08 | ((relay ? pointer_held() : usb_buttons) & 7));'),
    ('relay omits button-only changes',
     'if (dx || dy || usb_buttons != packet_buttons) packet_dirty = 1;',
     'if (dx || dy || (standalone && usb_buttons != packet_buttons)) packet_dirty = 1;'),
    ('relay drops PS/2 sign bits',
     '        u8 b0 = (u8)(0x08 | (usb_buttons & 7));\r\n'
     '        if (dx < 0) b0 |= 0x10;\r\n        if (dy < 0) b0 |= 0x20;',
     '        u8 b0 = (u8)(0x08 | (usb_buttons & 7));\r\n'
     '        if (!relay && dx < 0) b0 |= 0x10;\r\n        if (!relay && dy < 0) b0 |= 0x20;'),
    ('relay sets overflow bits on split motion',
     '        if (direct) {\r\n            c2_put',
     '        if (relay && (packet_dx != dx || packet_dy != -dy)) b0 |= 0xC0;\r\n'
     '        if (direct) {\r\n            c2_put'),
    ('relay sends a wheel byte',
     '    cb->c2q[h][3] = 0;',
     '    cb->c2q[h][3] = (cb->flags & CBF_WHEEL4) ? 1 : 0;'),
    ('relay packet leaves its fourth field unwritten',
     '    cb->c2q[h][3] = 0;',
     ''),
]


# Record 0049, sections 3, 5.1 and 6, and record 0003, section 6.4.
ALTERATIONS += [
    ('NOHID also suppresses external publication',
     '    publish_winhid(reader, &pad_wheel);',
     '    if (!(rdcu_opts & OPT_NOHID)) publish_winhid(reader, &pad_wheel);'),
    ('old reader held snapshots still latch presses',
     '        publish_buttons(reader && !held_only);',
     '        publish_buttons(reader);'),
    ('peer AUX byte discarded by the timeout',
     '        if (peer_aux) {\r\n            aux_timed = 0;\r\n            return;\r\n        }\r\n',
     ''),
    ('queued D3h sent with committed AUX ownership',
     'if (peer_aux && (ent >> 8) == 0xD3)',
     'if (0)'),
    ('committed AUX ownership blocks D2h service',
     '    peer_aux = peer_owns_aux();',
     '    peer_aux = peer_owns_aux();\r\n    if (peer_aux) return;'),
    ('four-byte AUX sink excluded from wheel choice',
     '    if (aux_wheel && !(software_wheel && reader)) {',
     '    if (0) {'),
    ('wheel-only reports do not queue packets',
     'while ((packet_rebase || packet_dirty || (wheel_byte && packet_wheel)) &&',
     'while ((packet_rebase || packet_dirty) &&'),
    ('four-byte AUX wheel byte is zero',
     '                kq_put(0xD3, (u8)dz);',
     '                kq_put(0xD3, 0);'),
    ('unsent AUX wheel lost when queue fills',
     '    else if (standalone) flush_packets(0);',
     '    else if (standalone) {\r\n        flush_packets(0);\r\n        packet_wheel = 0;\r\n    }'),
]


ALTERATIONS += [
    ('four-byte AUX defers button edges',
     'int edge = old != next;',
     'int edge = 0;'),
    ('pending AUX motion takes the next button state',
     'edge && (packet_dirty || packet_rebase)',
     '0'),
    ('relay edge does not flush motion staged under the old buttons',
     '        else if (last_route == RDCU_PTR_ROUTE_RELAY_LIVE) flush_packets(1);\r\n    }\r\n    reader',
     '    }\r\n    reader'),
    ('relay edge waits for the poll',
     '        if (edge && last_route == RDCU_PTR_ROUTE_RELAY_LIVE) flush_packets(1);\r\n',
     ''),
    ('packet rebase discards an unsent release',
     '            packet_rebase = 1;',
     '            packet_buttons = 0;'),
    ('packet rebase mixes in fresh motion',
     'int dx = packet_rebase ? 0 : clamp(packet_dx, 255);',
     'int dx = clamp(packet_dx, 255);'),
    ('a pad scroll types arrow keys',
     '    publish_winhid(reader, &pad_wheel);',
     '    publish_winhid(reader, &wheel);'),
    ('external wheel enters physical AUX',
     '        packet_wheel = clamp(packet_wheel + usb_wheel, 32000);',
     '        packet_wheel = clamp(packet_wheel + usb_wheel + pad_wheel, 32000);\r\n'
     '        pad_wheel = 0;'),
    ('comparison profile routes wheel only to keys',
     ' + m_dz - b_dz, 127)',
     ', 127)'),
    ('comparison profile uses aggregate press edges',
     '            cb->mb_btn = (u8)((m_buttons | cb->ps2_btn) & 0x1F);',
     '            m_mb_last |= cb->ps2_btn;\r\n'
     '            cb->mb_btn = (u8)((m_buttons | cb->ps2_btn) & 0x1F);'),
    ('comparison profile loses the per-report wheel key cap',
     '    if (dz > 4) dz = 4;',
     '    if (ptr && dz > 4) dz = 4;'),
]


# Record 0003, section 6.11.
ALTERATIONS += [
    ('a held Alt is released by a side button',
     '        alt = (u8)(kb_held & 0x03);',
     '        alt = 0;'),
    ('right Alt not seen as held',
     'kb_held & 0x03)',
     'kb_held & 0x01)'),
    ('a held arrow is released by a side button',
     '        if (kb_held & (0x0C << (2 * n)))\r\n',
     '        if (0)\r\n'),
    ('the keypad arrow not seen as held',
     '0x0C << (2 * n)',
     '0x08 << (2 * n)'),
    ("the BIOS's Alt not looked at",
     '(RDCU_BIOS_KBFLAGS & 0x08)',
     '(0)'),
    ("the BIOS's flag trusted with bytes on their way",
     '                    return;\r\n                alt = 1;',
     '                    alt = 1;\r\n                alt = 1;'),
    ("an unread byte of the PC's keyboard not waited for",
     '(st & 0x21) == 0x01',
     '(st & 0x21) == 0x41'),
    ('a click without room is forgotten',
     '        if (kq_space() < n + KQ_RESERVE)\r\n            return;',
     '        if (kq_space() < n + KQ_RESERVE) {\r\n            side_n = 0;\r\n            return;\r\n        }'),
    ('a waiting click not tried again',
     '    if (side_n) side_send();\r\n',
     ''),
    ('half the room kept for releases', '#define KQ_RESERVE      32 ', '#define KQ_RESERVE      16 '),
    ('a click takes the key-release reserve',
     'kq_space() < n + KQ_RESERVE',
     'kq_space() < n'),
    ('only one waiting click kept',
     'side_n < 32',
     'side_n < 1'),
    ('waiting clicks typed newest first',
     '        n = (int)(side_q & 1);',
     '        n = (int)((side_q >> (side_n - 1)) & 1);'),
    ('a waiting click outlives a wheel reader',
     '        side_n = 0;\r\n        side_q = 0;\r\n        return;',
     '        return;'),
    ('a refused press counted as held',
     '        kb_note(sc, n, 0);',
     '        kb_note(sc, n, 1);'),
    ('a refused release forgotten',
     '        kb_owed |= (u8)(kb_held & bit);',
     '        kb_held &= (u8)~bit;'),
    ('an owed release not tried again',
     '    if (kb_owed) kb_repay();\r\n',
     ''),
    ('a new press leaves the release owed',
     '        kb_owed &= (u8)~bit;',
     '        if (sc[n - 1] & 0x80) kb_owed &= (u8)~bit;'),
    ("what is on its way to the BIOS's buffer not counted", '    if (cb != NULL)\r\n        held +=', '    if (0)\r\n        held +='),
    ('one key too many for the buffer', 'held >= size - 1 ? 0 : size - 1 - held', 'held >= size ? 0 : size - held'),
    ('an owed release after E0h given without it',
     '        if (i & 1) b[n++] = 0xE0;\r\n',
     ''),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("kqalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        retry_case = n > len(ALTERATIONS)
        if text.count(old) != 1:
            print("kqalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, "rdcukq.c"), "wb") as f:
            copy = text.replace(old, new)
            if retry_case and old in (COMMAND, TIMEOUT + DATA):
                copy = copy.replace("static void kq_drain(void)\r\n{\r\n",
                                    "static void kq_drain(void)\r\n{\r\n    static int retry;\r\n")
                copy = copy.replace(TIMEOUT, "    if (i == 10000) { retry = 1; return; }\r\n")
                copy = copy.replace(ADVANCE, "    retry = 0;\r\n" + ADVANCE)
            f.write(copy.encode("ascii"))
        exe = os.path.join(d, "kqmodel.exe" if os.name == "nt" else "kqmodel")
        c = [x.replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("kqalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("kqmodel: FAIL")]
        if r.returncode == 0:
            print("kqalter: %d (%s): kqmodel passed the altered copy" % (n, what))
            return 1
        if retry_case and not all(any(case in line for line in fails)
                                  for case in ("mixed queue: D3h", "mixed queue: D2h")):
            print("kqalter: %d (%s): expected failures in both mixed queues" % (n, what))
            return 1
        print("kqalter: %d (%s): failed as it must, %s" % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    cases = ALTERATIONS + RETRY
    rcs = altpar.run_ordered(one, list(enumerate(cases, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("kqalter: %d altered copies, %d not failed as they must" % (len(cases), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
