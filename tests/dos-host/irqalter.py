#!/usr/bin/env python3
"""irqalter.py - altered copies of the DOS IRQ code that the host models must fail.

Written new in rdc-usb-dos; test code (design record 0004, sections 14.7, 15.1 and 16.1).
Each altered copy of rdcuirq.c is built with irqmodel.c and run. The altered copy
of rdcuirqs.inc is assembled and run by irqshmodel.py. Each alteration's text
must occur exactly once in its source file.

    python irqalter.py --src rdcuirq.c --nasm NASM --work DIR -- <the compile command>

In the compile command, {src} stands for the altered copy and {exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402
ALTERATIONS = [
    ("the offered line ignores a later vector owner",
     "        (now >> 16) != segment ||",
     "", "a vector another owner took after DOS is not offered"),
    ("DOS's stacks hide the shell's handler",
     "    return low_word(entry + 2) | low_word(entry + 4) << 16;", "    return vector;",
     "a line under DOS's own stacks is offered"),
    ("any block of DOS's is taken for its stacks",
     "head[0] != 'S' || ", "", "a device driver's handler is not DOS's stacks"),
    ("a paragraph is taken for a block unasked",
     " || low_word(head + 1) != seg ||", " ||", "a paragraph that does not name the handler's segment is no block of DOS's"),
    ("a handler past the block is taken for the stacks'",
     "        off + 18 > low_word(head + 3) << 4 || ", "        ", "a handler past the end of the block is not DOS's stacks"),
    ("a handler without its mark is followed",
     " || low_word(entry + 6) != 0x424B)", ")", "a handler without the shared handler's mark names no other"),
    ("the offered line ignores a handler found below ours",
     "    if (vector < 0xF0000UL || vector > 0xFFFFFUL) return 0;\r\n", "",
     "a line a program's handler was found on is not offered"),
    ("the offered line takes an option ROM's handler for the BIOS's",
     "vector < 0xF0000UL", "vector < 0xC0000UL", "a line a program's handler was found on is not offered"),
    ("the offered line ignores the PIC",
     " ||\r\n        !((c->in8(line < 8 ? 0x21 : 0xA1) >> (line & 7)) & 1)) return 0;",
     ") return 0;", "a line the PIC reads unmasked is not offered"),
    ("the offered line ignores a foreign PCI function",
     " || line == 8 || shared(s->b, line)) return 0;", " || line == 8) return 0;",
     "a line with a foreign PCI function is not offered"),
    ("the offered line ignores an unadmitted controller beside it",
     "t->hc[i].line == line && t->hc[i].why != RDCU_IRQ_USED) return 0;",
     "t->hc[i].line == line && 0) return 0;",
     "a line with a controller of the table stage 4 did not admit is not offered"),
    ("the offered line ignores the stop's hand-over",
     "    if (s->b->line[line].state != RDCU_IS_HANDED || !s->b->line[line].vec ||",
     "    if (!s->b->line[line].vec ||", "a line not handed over is not offered"),
    ("the offered line ignores unlisted controllers",
     "    if (!s->on || !s->b || t->more) return 0;", "    if (!s->on || !s->b) return 0;",
     "a table with unlisted controllers offers no line"),
    ("exclusive startup OWED stays masked",
     "    } else if (!s->handing[line] && !s->why[line] && !L->held) {",
     "    } else if (0) {",
     "failed startup NONE opens the exclusive input for service"),
    ("the image refuses an exclusive OWED interrupt",
     "        if (!shared(s->b, line) && s->b->line[line].held != RDCU_IH_OWED_OPEN) return 0;",
     "        if (!shared(s->b, line)) return 0;",
     "an exclusive startup OWED delivery serves the controller"),
    ("an exclusive startup proof leaves the line given up",
     "            L->state = RDCU_IS_HOOKED;\r\n            if (L->held == RDCU_IH_OWED_OPEN",
     "            L->state = shared(b, line) ? RDCU_IS_HOOKED : RDCU_IS_GIVENUP;\r\n"
     "            if (L->held == RDCU_IH_OWED_OPEN",
     "exclusive startup proof returns OWED to HOOKED"),
    ("a shared startup proof leaves the HOLD gates closed",
     "            if (shared(b, line) && b->hold_gates[line]) {",
     "            if (0) {",
     "shared startup proof rearms LINE and reopens the HOLD gate"),
    ("the exclusive startup retry window never contains the input",
     "            now - s->mask_since[line] >= RDCU_IRQ_MASK_TICKS) {",
     "            0) {",
     "exclusive startup expiry masks and logs"),
    ("the exclusive startup window skips its final retry",
     "s->mask_tick[line] - s->mask_since[line] < RDCU_IRQ_MASK_TICKS);",
     "now - s->mask_since[line] < RDCU_IRQ_MASK_TICKS);",
     "exclusive startup expiry contains the source after one final NONE"),
    ("a shared stop proof reopens the cascade",
     "            if (s->handing[line]) pic_unmask_line(c, line);",
     "            if (s->handing[line]) pic_unmask(s, c, line);",
     "a successful stop proof keeps IRQ2 masked"),
    ("an exclusive line is opened unserved",
     "        if (!shared(s->b, line) && !served(s, c, line)) {",
     "        if (0) {",
     "a held exclusive line is served before it is opened"),
    ("a source still asserted is opened",
     "    return !asserting(s->b, c->pci, s->b->admitted_slots[line]) && !requested(c, line);",
     "    return !requested(c, line);",
     "a source still asserted keeps the line masked"),
    ("a request at the PIC is not looked at",
     " && !requested(c, line);",
     ";",
     "a request at the PIC keeps the line masked"),
    ("a move not yet taken is opened over",
     "c->live(i) && c->watch(i, s->claims[i])) return 0;",
     "c->live(i) && 0) return 0;",
     "a move not yet taken keeps the line masked"),
    ("a hold is timed by the BIOS's count",
     "if (c->irq0() - s->busy_since[line] >= RDCU_IRQ_HOLD_TICKS)",
     "if (((c->tick() - L->htick) & 0xFFFF) >= RDCU_IRQ_HOLD_TICKS)",
     "midnight does not end a hold"),
    ("a shared claim is asked only of a core told polled",
     "                found |= c->isr(i);\r\n",
     "",
     "the live entry's claim counts before delivery is switched off"),
    ("a source never quieted is held for good",
     "                give_up(s, c, line, RDCU_GU_DOS, 0);",
     "                ;",
     "a source no service quiets is given up"),
    ("retry a source mask more than once in one IRQ0 tick",
     " && now != s->mask_tick[line]",
     "",
     "owed mask retries at most once per IRQ0 tick"),
    ("APM allows a vector with a mask owed to be disconnected",
     "            if (!to_poll(s, c, line)) continue;",
     "            if (!to_poll(s, c, line)) {\r\n                b->stopped |= 1u << line;\r\n                continue;\r\n            }",
     "APM with a mask owed keeps the shared gate closed and the vector connected"),
    ("a refused PCI gate prevents the retained stub from claiming its source",
     "        (shared(b, line) ? asserting(b, c->pci, b->admitted_slots[line]) :",
     "        (shared(b, line) ? 0 :",
     "the retained handler can still acknowledge a controller behind a refused PCI gate"),
    ("first hold sends an EOI even when gating fails",
     "        if (quiet(b, c->pci, line, b->admitted_slots[line], 1)) goto gate_failed;\r\n        L->held = (u8)why;",
     "        (void)quiet(b, c->pci, line, b->admitted_slots[line], 1);\r\n        L->held = (u8)why;",
     "failed first gate chains without an RDC EOI"),
    ("renewed delivery sends an EOI even when gating fails",
     "        if (quiet(b, c->pci, line, b->admitted_slots[line], 1)) goto gate_failed;\r\n        pic_eoi_shared(c, line);",
     "        (void)quiet(b, c->pci, line, b->admitted_slots[line], 1);\r\n        pic_eoi_shared(c, line);",
     "failed re-gate chains without an RDC EOI"),
    ("an absent readback confirms a gate",
     "            if (v == 0xFFFFFFFFUL || !(v & 0x0400)) {",
     "            if (!(v & 0x0400)) {",
     "failed first gate chains without an RDC EOI"),
    ("a gate failure is lost before the worker can switch to polling",
     "            s->why[line] = RDCU_GU_GATE;\r\n            s->owed[line] = RDCU_IRQ_OWE_QUIET;",
     "            ;",
     "gate failure schedules polling without a safe hook"),
    ("rollback retries a hold with a gate that failed to close",
     "    if (gate_failed) {\r\n        give_up(s, c, line, RDCU_GU_GATE, 1);",
     "    if (0) {\r\n        give_up(s, c, line, RDCU_GU_GATE, 1);",
     "a failed rollback gate gives up without another rearm"),
    ("release checks pending status only on the first core",
     "        if (!(v & 0x0400) || (v & 0x00080000UL)) pending = 1;",
     "        if (!(v & 0x0400) || (i == 0 && (v & 0x00080000UL))) pending = 1;",
     "pending status on the second core prevents opening either gate after both drains"),
    ("a peer delivery renews the hold budget",
     "    if (L->state != RDCU_IS_LIVE) {\r\n        L->chained++;",
     "    if (L->state != RDCU_IS_LIVE) {\r\n        L->holds = 0;\r\n        L->chained++;",
     "peer delivery preserves the hold budget"),
    ("polling renews the hold budget",
     "        s->hold_attempts[line]++;",
     "        s->hold_attempts[line]++;\r\n        s->last_claim_hold[line] = L->holds;",
     "polling preserves the hold budget"),
    ("elapsed time between holds renews the hold budget",
     "        if (L->state != RDCU_IS_HELD) continue;\r\n        if (now - L->htick",
     "        if (L->state != RDCU_IS_HELD && now - L->htick >= 100) s->last_claim_hold[line] = L->holds;\r\n"
     "        if (L->state != RDCU_IS_HELD) continue;\r\n        if (now - L->htick",
     "elapsed time preserves the hold budget"),
    ("the line not unmasked when it is hooked",
     "            pic_unmask(s, c, line);\r\n            if (shared",
     "            if (shared",
     "hooked: the line unmasked, then its controller switched on"),
    ("a refused call chained",
     "        /* refused: the controller may be asserting, so never the chain */\r\n        why = RDCU_IH_REFUSED;",
     "        return RDCU_IA_CHAIN;",
     'held, the call refused: the line masked, ended (second PIC first), the cause kept'),
    ("the first PIC ended before the second",
     "    if (line >= 8) c->out8(0xA0, 0x20);\r\n    c->out8(0x20, 0x20);\r\n}",
     "    c->out8(0x20, 0x20);\r\n    if (line >= 8) c->out8(0xA0, 0x20);\r\n}",
     'its end of interrupt: the second PIC, then the first'),
    ("no spurious test on line 7",
     "    if (sp == 1) {",
     "    if (0) {",
     'line 7, in-service bit clear: no end of interrupt, not taken'),
    ("a spurious interrupt on line 15 ended at both PICs",
     "        c->out8(0x20, 0x20);\r\n        return RDCU_IA_EOI1;",
     "        pic_eoi(c, line);\r\n        return RDCU_IA_EOI1;",
     'line 15, in-service bit clear: the end of interrupt to the first PIC only'),
    ("given up one unclaimed call late",
     "    if (++s->unclaimed[line] >= RDCU_IRQ_UNCLAIMED)",
     "    if (++s->unclaimed[line] > RDCU_IRQ_UNCLAIMED)",
     '2,000 unclaimed in a row: given up, masked, logged'),
    ("a line given up left unmasked",
     "    else pic_mask(c, line);\r\n    s->b->active[line] = 0;\r\n    L->state = RDCU_IS_GIVENUP;",
     "    s->b->active[line] = 0;\r\n    L->state = RDCU_IS_GIVENUP;",
     '2,000 unclaimed in a row: given up, masked, logged'),
    ("a given-up line's controllers not moved to polling",
     "    s->owed[line] = 1;",
     "    ;",
     'the pass: UsbControllerPolled, logged'),
    ("a line held for the allowance unmasked in the same tick",
     "        if ((L->held & RDCU_IH_ALLOW) && ((c->tick() ^ L->htick) & 0xFFFF) == 0) continue;",
     "        ;",
     'held for the allowance: still masked in the same tick'),
    ("the first exclusive start leaves the PIC input open",
     "        if (!shared(b, line)) {\r\n            pic_mask(c, line);",
     "        if (!shared(b, line)) {",
     "the first exclusive start keeps the connected PIC input masked"),
    ("a shared LINE start accepts an unproved gate",
     "(!shared(b, line) || (b->gated[line] & (1u << irq_slot(s, bdf))))",
     "1",
     "first shared start requires the proved PCI gate"),
    ("an uncontained shared source never reaches the PIC give-up bound",
     "            /* Neither the device mask nor its PCI gate contains the pin. */\r\n"
     "            pic_mask(c, line);",
     "            /* Neither the device mask nor its PCI gate contains the pin. */\r\n"
     "            pic_unmask(s, c, line);",
     "an uncontained shared source masks the PIC at the bound"),
    ("every controller of the table planned, admitted or not",
     "        if (h->why != RDCU_IRQ_USED || h->line >= RDCU_IRQ_NLINE) continue;",
     "        if (h->line >= RDCU_IRQ_NLINE) continue;",
     'a controller the table does not admit: no line'),
    ("a controller switched on that the table did not admit",
     "                if (slot >= s->nadm) continue;",
     "                ;",
     'a controller on an admitted line that the table does not admit: not switched on'),
    ("a line whose every controller refused the switch left unmasked",
     "            else if (k == 0) give_up(s, c, line, RDCU_GU_REFUSED, m);",
     "            else if (k == 0) ;",
     'the switch on refused: the line masked again, given up'),
    ("a line let go left unmasked",
     "            if (L->state == RDCU_IS_LIVE || L->state == RDCU_IS_HELD)\r\n"
     "                quiet(s->b, c->pci, line, s->b->admitted_slots[line], 1);\r\n"
     "        } else {\r\n            pic_mask(c, line);",
     "            if (L->state == RDCU_IS_LIVE || L->state == RDCU_IS_HELD)\r\n"
     "                quiet(s->b, c->pci, line, s->b->admitted_slots[line], 1);\r\n"
     "        } else {",
     "the stop: the line masked as found, handed over"),
    ("a line taken again whose vector is no longer the stub's",
     "        L->state = L->vec ? RDCU_IS_HOOKED : RDCU_IS_OFF;",
     "        L->state = RDCU_IS_HOOKED;",
     "a vector no longer the stub's: the line not taken again"),
    ("the cascade not opened for a line of the second PIC",
     "    if (line >= 8 && (c->in8(0x21) & 0x04)) {",
     "    if (0) {",
     'line 11 with the cascade masked: both unmasked'),
    ("a held line not masked",
     "    pic_mask(c, line);\r\n    pic_eoi(c, line);\r\n    L->held |= (u8)why;",
     "    pic_eoi(c, line);\r\n    L->held |= (u8)why;",
     'held, a request loop between its calls: the line masked, ended (second PIC first), the cause kept'),
    ("the interrupt call asks controllers not switched on",
     "((c->running(i) && c->live(i)) ||",
     "(c->running(i) ||",
     'the interrupt call asks live controllers only'),
    ("a line given up when the watchdog moved one of its controllers, another still live",
     "        if (!still) give_up(s, c, line, RDCU_GU_WATCH, (u32)r);",
     "        give_up(s, c, line, RDCU_GU_WATCH, (u32)r);",
     'the watchdog moved one of two: the line still delivered for the other'),
    ("the shared fallback touches the PIC mask",
     "    if (shared(s->b, line)) quiet(s->b, c->pci, line, s->b->admitted_slots[line], 0);",
     "    if (shared(s->b, line)) pic_mask(c, line);",
     'give-up lasts across handoff and the foreign interrupt still chains'),
    ("switch-on refusals leave admitted pins enabled",
     "    if (shared(s->b, line)) quiet(s->b, c->pci, line, s->b->admitted_slots[line], 0);",
     "    if (shared(s->b, line)) quiet(s->b, c->pci, line, s->b->active[line], 0);",
     "all switch-on refusals quiet admitted pins and leave the foreign path open"),
    ("retake leaves reset pins enabled on a given-up line",
     "            quiet(s->b, c->pci, line, s->b->admitted_slots[line], 0);",
     "            quiet(s->b, c->pci, line, s->b->active[line], 0);",
     "retake quiets reset pins even when none switched on and preserves the cascade"),
    ("a failed final read is treated as open",
     "        if (v & 0x0400) goto rollback;  /* includes a failed configuration read */",
     "        if (v != 0xFFFFFFFFUL && (v & 0x0400)) goto rollback;",
     "failed final read rolls back the earlier open gate"),
    ("shared history loses the exclusive cascade restoration",
     "        s->b->casc = 1;",
     "        if (!s->b->keep_cascade) s->b->casc = 1;",
     'later exclusive delivery records reopening the cascade'),
    ("the hold bit is logged as the event count",
     "        give_up(s, c, line, why, 1);",
     "        give_up(s, c, line, why, s->b->line[line].held);",
     'worker logs the actual stub give-up cause and one event'),
    ("all stub give-ups are logged as a request loop",
     "        give_up(s, c, line, why, 1);",
     "        give_up(s, c, line, RDCU_GU_REQ, 1);",
     'worker logs the actual stub give-up cause and one event'),
    ("shared hold omits the specific EOI",
     "        pic_eoi_shared(c, line);\r\n        L->state = RDCU_IS_HELD;",
     "        L->state = RDCU_IS_HELD;",
     "unsafe RDC assertion holds the line and ends the specific PIC inputs"),
    ("an unclaimed RDC interrupt leaves PIC service active",
     "                pic_eoi_shared(c, line);",
     "                ;",
     'unclaimed RDC interrupt can be presented again while still live'),
    ("foreign interrupts enter the image",
     "    if (shared(b, line) && !asserting(b, c->pci, b->active[line])) {",
     "    if (0) {",
     'foreign-only interrupts chain even in a request and do not spend the unclaimed limit'),
    ("the switch on before the line's unmask",
     "                r = c->on(i);\r\n                c->say",
     "                pic_mask(c, line);\r\n                r = c->on(i);\r\n                pic_unmask(s, c, line);\r\n                c->say",
     "hooked: the line unmasked, then its controller switched on"),
    ("quieting writes an absent function",
     "        if (v == 0xFFFFFFFFUL) continue;\r\n        if (!(v & 0x0400)) {",
     "        if (v == 0xFFFFFFFFUL || !(v & 0x0400)) {",
     "hold skips the absent first slot and gates the present slot"),
    ("the hold omits an inactive admitted slot",
     "        if (quiet(b, c->pci, line, b->admitted_slots[line], 1)) goto gate_failed;\r\n        L->held = (u8)why;",
     "        if (quiet(b, c->pci, line, b->active[line], 1)) goto gate_failed;\r\n        L->held = (u8)why;",
     "stub hold gates even the refused admitted slot"),
    ("the hold gives up on first refusal",
     "        L->state = RDCU_IS_HELD;\r\n        return RDCU_IA_HOLD;",
     "        L->state = RDCU_IS_GIVENUP;\r\n        return RDCU_IA_HOLD;",
     "unsafe RDC assertion holds the line and ends the specific PIC inputs"),
    ("the hold masks the shared PIC input",
     "        if (quiet(b, c->pci, line, b->admitted_slots[line], 1)) goto gate_failed;\r\n        L->held = (u8)why;",
     "        pic_mask(c, line);\r\n        if (quiet(b, c->pci, line, b->admitted_slots[line], 1)) goto gate_failed;\r\n        L->held = (u8)why;",
     "only RDC INTx is disabled while both PIC lines stay unmasked"),
    ("the hold reopens before draining",
     "            found |= c->drain(i);\r\n        } else if (v & 0x0400) {",
     "            (void)open_gate(c->pci, b->bdf[slot]);\r\n            found |= c->drain(i);\r\n        } else if (v & 0x0400) {",
     "the drain runs in polling mode behind the gate"),
    ("the final status is read before clearing the gate",
     "    if (v & 0x0400) write_command(o, bdf, v & ~0x0400u);\r\n    return irq_command(o, bdf);",
     "    if (v & 0x0400) write_command(o, bdf, v & ~0x0400u);\r\n    return v & ~0x0400u;",
     "PCI Interrupt Status is read after gate reopen"),
    ("the final status causes a new gate write",
     "        reasserted += (v & 0x00080000UL) != 0;",
     "        if (v & 0x00080000UL) write_command(c->pci, b->bdf[slot], v | 0x0400u);\r\n"
     "        reasserted += (v & 0x00080000UL) != 0;",
     "a level at reopen leaves the pin open and LIVE"),
    ("retake reopens a HOST gate",
     "                s->b->active[line] = s->b->hold_gates[line];",
     "                s->b->hold_gates[line] = s->b->gated[line];\r\n"
     "                s->b->active[line] = s->b->hold_gates[line];",
     "retake reopens HOLD and keeps HOST gated and outside live delivery"),
    ("release ignores a level pending before reopen",
     "    if (switched != eligible || pending) goto rollback;",
     "    if (switched != eligible) goto rollback;",
     "rapid INT 28h entries attempt once per tick with persistent status"),
    ("HELD chains an RDC assertion",
     "    if (L->state == RDCU_IS_HELD && asserting(b, c->pci, b->admitted_slots[line])) {",
     "    if (0) {",
     "an RDC pin reasserting during HELD is gated without renewing the hold"),
    ("a late level is gated instead of delivered",
     "    b->gated[line] &= (u8)~active;",
     "    if (asserting(b, c->pci, active) && !reasserted) goto rollback;\r\n"
     "    b->gated[line] &= (u8)~active;",
     "an assertion after the final sample delivers normally"),
    ("hold expiry ignores the cumulative bound",
     "            L->holds - s->last_claim_hold[line] < RDCU_IRQ_HOLD_LIMIT) continue;",
     "            1) continue;",
     "eight consecutive holds give up before another drain"),
    ("the cumulative bound gives up on the seventh hold",
     "            L->holds - s->last_claim_hold[line] < RDCU_IRQ_HOLD_LIMIT) continue;",
     "            L->holds - s->last_claim_hold[line] < RDCU_IRQ_HOLD_LIMIT - 1) continue;",
     "the first seven consecutive holds can reopen"),
    ("retake resets the hold budget",
     "        L->state = L->vec ? RDCU_IS_HOOKED : RDCU_IS_OFF;\r\n        s->unclaimed[line] = 0;",
     "        L->state = L->vec ? RDCU_IS_HOOKED : RDCU_IS_OFF;\r\n        s->unclaimed[line] = 0;\r\n"
     "        s->last_claim_hold[line] = L->holds;",
     "retake does not renew the cumulative hold budget"),
    ("an unproven stop reopens gates",
     "        for (k = 0; proven && k < RDCU_IRQ_MAXHC; k++) {",
     "        for (k = 0; k < RDCU_IRQ_MAXHC; k++) {",
     "an unproven stop leaves both gates closed as HOST"),
    ("a genuine claim does not reset the consecutive hold count",
     "        s->last_claim_hold[line] = s->b->line[line].holds;",
     "        ;",
     "an IRQ claim resets the cumulative hold bound"),
    ("watchdog exclusion leaves the slot eligible and HOLD owned",
     "            quiet(s->b, c->pci, line, s->b->admitted_slots[line] & bit, 0);\r\n"
     "            s->b->active[line] &= (u8)~bit;",
     "            ;",
     "a held core's watchdog move is recorded and excluded from rearm"),
    ("retake ignores Command before controller start",
     "        else if (b->line[line].state == RDCU_IS_HANDED) quiet(b, c->pci, line, b->admitted_slots[line], 1);",
     "        ;",
     "retake recognizes an external gate and reapplies it after start"),
    ("retake ignores a Command rewrite during controller start",
     "                quiet(s->b, c->pci, line, s->b->admitted_slots[line], 1);\r\n"
     "                s->b->active[line] = s->b->hold_gates[line];",
     "                s->b->active[line] = s->b->hold_gates[line];",
     "retake recognizes an external gate and reapplies it after start"),
    ("handoff keeps temporary ownership across the external owner",
     "        for (k = 0; proven && k < RDCU_IRQ_MAXHC; k++) {",
     "        for (k = 0; 0 && k < RDCU_IRQ_MAXHC; k++) {",
     "retake recognizes an external gate and reapplies it after start"),
    ("retake switches on without draining startup status",
     "        } else if (v & 0x0400) {\r\n"
     "            /* Startup can leave a cause pending with delivery disabled. */\r\n"
     "            (void)c->drain(i);",
     "",
     "first retake drains startup status behind its gate before switch-on"),
    ("retake reports delivery only on the first attempt",
     "    if (s->retaking & (1u << line)) {\r\n"
     "        s->retaking &= ~(1u << line);",
     "    if (retake) {\r\n        s->retaking &= ~(1u << line);",
     "retake logs delivery after a bounded retry"),
    ("partial retake has no bounded HELD state",
     "        L->htick = now;\r\n        L->holds++;\r\n        L->state = RDCU_IS_HELD;",
     "        L->state = RDCU_IS_LIVE;",
     "partial retake stays gated with a fresh deadline"),
    ("partial retake ignores its deadline",
     "        L->htick = now;\r\n        L->holds++;\r\n        L->state = RDCU_IS_HELD;",
     "        L->htick = now + 1;\r\n        L->holds++;\r\n        L->state = RDCU_IS_HELD;",
     "partial retake expires before a late drain"),
    ("a held line retries in the same IRQ0 tick",
     "    return s->tried_hold[line] != L->holds || now - s->tried_tick[line] != 0;",
     "    return 1;",
     "rapid INT 28h entries attempt once per tick with persistent status"),
    ("an idle worker entry skips expiry",
     "    rdcu_irq_expire(s, c);",
     "    if (!permit) rdcu_irq_expire(s, c);",
     "idle entry after expiry gives up before drain or rearm"),
    ("partial refusal releases the held line",
     "    if (switched != eligible || pending) goto rollback;",
     "    if (pending) goto rollback;",
     "partial refusal rolls back both cores and keeps the original deadline"),
    ("handoff leaves the line HELD",
     "        if (L->state == RDCU_IS_HELD) L->htick = 0;",
     "        if (L->state == RDCU_IS_HELD) continue;",
     "APM suspend hands HELD over before polling or reopen"),
    ("a second plan retains the previous resident admission data",
     "    b->wanted = b->stopped = 0;\r\n    b->shared = 0;\r\n"
     "    for (i = 0; i < RDCU_IRQ_MAXHC; i++) b->bdf[i] = 0;\r\n"
     "    for (i = 0; i < RDCU_IRQ_NLINE; i++) {\r\n"
     "        b->admitted_slots[i] = 0;\r\n        b->line[i].ctl = 0;\r\n"
     "        b->line[i].state = RDCU_IS_OFF;\r\n    }",
     "    ;",
     'planning twice before hook replaces the old resident admission data'),
    ("a shared line masked as found is admitted",
     "        else if (h->sharer != 0xFFFF && h->masked) h->why = RDCU_IRQ_SHMASKED;\r\n",
     "",
     'a foreign function on a masked level line: one controller, reason 12 (the shared line was masked as found: the other function has no handler)'),
]


SHELL_ALTERATIONS = [
    ("the resident stub chains an exclusive unclaimed OWED input without its bounded mask",
     b"        test eax, RDCU_TR_CLAIMED\r\n        jnz .claimed\r\n"
     b"        cmp byte [cs:si+IL_STATE], IS_OWED\r\n        je .owed_chain\r\n"
     b"        bt [cs:irq_blk+IB_SHARED], bx\r\n        jnc .notours",
     b"        test eax, RDCU_TR_CLAIMED\r\n        jnz .claimed\r\n"
     b"        bt [cs:irq_blk+IB_SHARED], bx\r\n        jnc .notours\r\n"
     b"        cmp byte [cs:si+IL_STATE], IS_OWED\r\n        je .owed_chain",
     "exclusive unclaimed OWED did not mask at the hold bound"),
    ("the resident stub chains an open exclusive OWED input",
     b".owed_excl:\r\n        cmp byte [cs:si+IL_HELD], IH_OWED_OPEN\r\n        je .admit",
     b".owed_excl:\r\n        jmp .notours",
     "exclusive startup OWED did not enter the image and end service"),
    ("the resident stub admits a stopped exclusive OWED input",
     b".owed_excl:\r\n        cmp byte [cs:si+IL_HELD], IH_OWED_OPEN\r\n        je .admit",
     b".owed_excl:\r\n        jmp .admit",
     "exclusive stop OWED entered the image"),
    ("the resident stub ignores the shared startup PCI gate",
     b"        call irq_pci\r\n        jnc .notours\r\n        jmp .admit\r\n.owed_excl:",
     b"        jmp .admit\r\n.owed_excl:",
     "gated shared startup OWED entered the image"),
    ("the resident release reopens the stopped slave cascade",
     b"        mov byte [cs:si+IL_VEC], 0\r\n.n:",
     b"        mov byte [cs:si+IL_VEC], 0\r\n"
     b"        in al, 21h\r\n        test al, 4\r\n        jz .n\r\n"
     b"        and al, 0FBh\r\n        out 21h, al\r\n.n:",
     "shell release reopened the stopped slave cascade"),
    ("the hardware IRQ dispatch runs the owed start",
     b"        cmp bl, RDCU_TA_IRQ\r\n"
     b"        je .go1                         ; service the source before any worker call (section 17.1)\r\n",
     b"",
     "owed start ran on the IRQ stack before EOI or chain", "rdcures.inc"),
    ("the resident stub does not publish a HOLD gate record",
     b"        or [cs:irq_blk+IB_HOLD_GATES+bp], ch",
     b"", "HELD published before gate ownership records"),
    ("the resident stub EOIs after a failed first gate",
     b"        jc .gate_failed\r\n        mov [cs:si+IL_HELD], dl",
     b"        mov [cs:si+IL_HELD], dl", "failed first gate did not chain without an RDC EOI"),
    ("the resident stub EOIs after a failed renewed gate",
     b"        jc .gate_failed\r\n        call irq_eoi_shared",
     b"        call irq_eoi_shared", "failed re-gate did not chain without an RDC EOI"),
    ("the resident stub accepts an absent readback",
     b"        cmp eax, -1\r\n        je .failed\r\n",
     b"", "failed first gate did not chain without an RDC EOI"),
    ("the resident PCI loop does not skip an absent read explicitly",
     b"        cmp eax, -1                    ; an absent function has no pin to gate\r\n        je .advance\r\n",
     b"", "absent slot reached PCI Command/Status tests"),
    ("the resident stub publishes HELD before ending the interrupt",
     b"        call irq_eoi_shared            ; a peer still asserting is delivered again\r\n"
     b"        mov byte [cs:si+IL_STATE], IS_HELD",
     b"        mov byte [cs:si+IL_STATE], IS_HELD\r\n        call irq_eoi_shared",
     "HELD published before gates or EOI"),
    ("the resident restart skips the veto",
     b"        bt [cs:irq_blk+IB_STOPPED], bx\r\n        jc .next\r\n        test di, di\r\n        jz .busy\r\n        call irq_mask",
     b"", "restart changed a vector before checking the veto"),
    ("the resident stub EOIs without a claim while image entry is blocked",
     b".owed_chain:\r\n",
     b".owed_chain:\r\n        call irq_eoi_shared\r\n        jmp .ret\r\n",
     "unserviceable owed assertion did not chain without an RDC EOI"),
    ("the resident stub never masks an owed pin with image entry blocked",
     b"        cmp eax, IRQ_HOLD_TICKS\r\n        jb .notours",
     b"        jmp .notours",
     "owed interrupt did not mask its PIC input at the bound with image entry blocked"),
    ("the resident stub does not read Command after disabling INTx",
     b"        in eax, dx                     ; complete the Command write before EOI\r\n",
     b"", "EOI preceded the Command readback"),
    ("the resident stub also ends the outer slave cascade",
     b"        jnz .done\r\n        mov al, 62h",
     b"        mov al, 62h", "outer slave lost cascade service"),
    ("the resident stub chains all HELD assertions",
     b"        cmp byte [cs:si+IL_STATE], IS_HELD\r\n        jne .notours",
     b"        jmp .notours", "HELD chained an RDC assertion"),
    ("the resident stub holds active slots only",
     b"        mov cl, [cs:irq_blk+IB_ADMITTED+bp]",
     b"        mov cl, [cs:irq_blk+IB_ACTIVE+bp]", "hold missed an inactive admitted slot"),

]


def shell_alteration(src, work, nasm, n, alteration):
    what, guard, replacement, reason, *file = alteration
    dos = Path(src).parent
    source = dos / (file[0] if file else "rdcuirqs.inc")
    text = source.read_bytes()
    if text.count(guard) != 1:
        print("irqalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(guard), source))
        return 1
    folder = Path(work) / ("a%02d" % n)
    folder.mkdir(parents=True, exist_ok=True)
    (folder / source.name).write_bytes(text.replace(guard, replacement))
    if source.name == "rdcures.inc":
        (folder / "rdcuirqs.inc").write_bytes((dos / "rdcuirqs.inc").read_bytes())
    model = Path(__file__).resolve().with_name("irqshmodel.py")
    if os.path.dirname(nasm):
        nasm = os.path.abspath(nasm)
    r = altpar.run([sys.executable, "-B", str(model), "--nasm", nasm,
                    "--include-dir", str(folder), "--work", str(folder)],
                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=str(folder))
    out = r.stdout.decode("ascii", "replace")
    expected = "AssertionError: " + reason
    if r.returncode == 1 and expected in out.splitlines():
        print("irqalter: %d (%s): failed as it must, exit %d: %s" % (n, what, r.returncode, expected))
        return 0
    print("irqalter: %d (%s): expected the model assertion, got exit %d:\n%s" % (n, what, r.returncode, out))
    return 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("irqalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new, expected) = item
        if text.count(old) != 1:
            print("irqalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcuirq.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "irqmodel.exe" if os.name == "nt" else "irqmodel")
        c = [x.replace("{src}", src).replace("{exe}", exe).replace("{dir}", d) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("irqalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln.strip() for ln in out.splitlines() if "FAILED" in ln]
        if r.returncode != 1 or not fails or not any(ln.startswith("irqmodel: FAILED: " + expected) for ln in fails):
            print("irqalter: %d (%s): unexpected result, exit %d:\n%s" % (n, what, r.returncode, out))
            return 1
        print("irqalter: %d (%s): failed as it must: %s" % (n, what, expected))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs) + sum(shell_alteration(a.src, a.work, a.nasm, n, alteration)
                         for n, alteration in enumerate(SHELL_ALTERATIONS, len(ALTERATIONS) + 1))
    total = len(ALTERATIONS) + len(SHELL_ALTERATIONS)
    print("irqalter: %d altered copies, %d not failed as they must" % (total, bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
