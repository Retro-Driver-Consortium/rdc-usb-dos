#!/usr/bin/env python3
"""Build fresh printer dispatch copies and require model assertion failures."""
import argparse
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import altpar


ALTERATIONS = (
    ("leave the failed printer open's queue attached",
     "    if (result && !p->open && !p->printer_busy && !p->closing &&\n"
     "        p->queue_version == queue_version)",
     "    if ((void)queue_version, 0)"),
    ("detach a replacement queue at printer open failure",
     "        p->queue_version == queue_version)",
     "        ((void)queue_version, 1))"),
    ("accept a printer queue crossing a segment",
     "if (queues->tx && queues->txsize && !queue_span(queues->tx, queues->txsize))",
     "if (0)"),
    ("require a USER transmit queue at open",
     "        if (!p->cq.tx)\n            (void)lpt_setque(d, p, id, 0, 0);",
     "        if (!p->cq.tx)\n            (void)0;"),
    ("share the resident printer queues",
     "tx = d->lpt_tx[id - RDCU_COMD_LPT_FIRST];", "tx = d->lpt_tx[0];"),
    ("require an LPT receive queue",
     "if (!queues || (ops != &comd_lpt &&",
     "if (!queues || ((ops != &comd_lpt || !queues->rx) &&"),
    ("busy polarity", "int ready = !skipped && (status & 0x80);",
     "int ready = !skipped && !(status & 0x80);"),
    ("timeout mapping", "errors |= COMD_CE_PTO;", "errors |= COMD_CE_IOE;"),
    ("I/O error mapping", "errors |= COMD_CE_IOE;", "errors |= COMD_CE_DNS;"),
    ("select polarity", "if (!(status & 0x10))", "if (status & 0x10)"),
    ("paper mapping", "errors |= COMD_CE_OOP;", "errors |= COMD_CE_DNS;"),
    ("timeout resends the byte", "if (!errors || (errors & COMD_CE_PTO))",
     "if (!errors)"),
    ("faulted write drops the byte", "if (!errors || (errors & COMD_CE_PTO))",
     "if (status >= 0)"),
    ("extra foreground write",
     "    result = lpt_turn(d, p, &deadline, 0, 0);\n    if (rdcu_comd_printer_expired(usb_time", "    result = lpt_turn(d, p, &deadline, 0, 0) | lpt_turn(d, p, &deadline, 0, 0);\n    if (rdcu_comd_printer_expired(usb_time"),
    ("write only one byte per task turn", "task_bit ? COMD_LPT_TURN_BYTES : 1", "1"),
    ("keep writing while busy",
     "int ready = !skipped && (status & 0x80);",
     "int ready = !skipped && (advanced || (status & 0x80));"),
    ("keep writing after timeout",
     "while ((flags & COMD_IF) && !errors && !p->printer_failed &&",
     "while ((flags & COMD_IF) && !(errors & ~COMD_CE_PTO) && !p->printer_failed &&"),
    ("keep writing after I/O error",
     "while ((flags & COMD_IF) && !errors && !p->printer_failed &&",
     "while ((flags & COMD_IF) && !(errors & ~COMD_CE_IOE) && !p->printer_failed &&"),
    ("exceed the byte budget", "task_bit ? COMD_LPT_TURN_BYTES : 1",
     "task_bit ? COMD_LPT_TURN_BYTES + 1 : 1"),
    ("shorten the tick budget", "#define COMD_LPT_TURN_MS (2 *", "#define COMD_LPT_TURN_MS (1 *"),
    ("exceed the tick budget", "#define COMD_LPT_TURN_MS (2 *", "#define COMD_LPT_TURN_MS (3 *"),
    ("wait for the timer after a bounded batch", "return (more & COMD_LPT_MORE) != 0;", "return 0;"),
    ("reject short timeouts",
     "ready_until = since + timeout + COMD_LPT_RETRY_MS - 1;",
     "ready_until = since + timeout;"),
    ("latch timeout on productive short batches",
     "            if (advanced && (ready || skipped) && (turn_expired || !left)) {",
     "            if (advanced && timeout && timeout <= COMD_LPT_TURN_MS &&\n"
     "                rdcu_comd_printer_expired(now, turn_start +\n"
     "                    (timeout < COMD_LPT_RETRY_MS ? COMD_LPT_RETRY_MS : timeout))) {\n"
     "                rdcu_cq_printer_error(&p->cq, COMD_CE_PTO);\n"
     "                break;\n"
     "            }\n"
     "            if (advanced && (ready || skipped) && (turn_expired || !left)) {"),
    ("omit pending printer kick", "d->task_mask |= d->task_printer_kick;", "(void)d;"),
    ("omit running printer kick", "more |= d->task_printer_kick != 0;", "(void)more;"),
    ("wait for the timer after WriteComm",
     "    if (wake)\n        comd_task_wake(d);\n", ""),
    ("ignore finite deadline",
     "    budget = p->cq.dcb.CtsTimeout;\n    if (!budget",
     "    budget = COMD_LPT_DRAIN_MS;\n    if (!budget"),
    ("long infinite drain", "#define COMD_LPT_DRAIN_MS 2000UL",
     "#define COMD_LPT_DRAIN_MS 2500UL"),
    ("omit write entry deadline", "lpt_bios(d, id, 0, byte, write_deadline)",
     "lpt_bios(d, id, 0, byte, 0)"),
    ("omit poll entry deadline", "lpt_bios(d, id, 2, 0, deadline)",
     "lpt_bios(d, id, 2, 0, 0)"),
    ("reset inside queue lock",
     "    comd_leave(d, flags);\n    errors = lpt_errors(lpt_bios(d, id, 1, 0, 0));",
     "    errors = lpt_errors(lpt_bios(d, id, 1, 0, 0));\n    comd_leave(d, flags);"),
    ("reset uses status function", "lpt_bios(d, id, 1, 0, 0)", "lpt_bios(d, id, 2, 0, 0)"),
    ("allow enhanced-mode printer", "!d->host.printer_bios || d->host.mode == RDCU_COMD_ENHANCED",
     "!d->host.printer_bios"),
    ("permit IF-clear open", "else if (!(flags & COMD_IF) || d->suspended || d->printer_active)",
     "else if (d->suspended || d->printer_active)"),
    ("permit IF-clear reset", "if (!(flags & COMD_IF) || d->printer_active) {",
     "if (d->printer_active) {"),
    ("permit IF-clear foreground output",
     "if (!(flags & COMD_IF) || !p->open || d->suspended || d->printer_active ||",
     "if ((task_bit && !(flags & COMD_IF)) || !p->open || d->suspended || d->printer_active ||"),
    ("drain on IF-clear close",
     "p->printer_failed || !(flags & COMD_IF) || d->suspended ||", "p->printer_failed || d->suspended ||"),
    ("leave WriteComm's bytes to the helper",
     "            flags = lpt_drain(d, 1u << (p - d->lpt), flags, deadline, &stopped);\n", ""),
    ("fill the printer queue once in WriteComm",
     "        } while (p->open && !p->printer_failed && !left && !stopped);", "        } while (0);"),
    ("wait again for each refill of a stopped printer's queue",
     "        } while (p->open && !p->printer_failed && !left && !stopped);",
     "        } while (p->open && !p->printer_failed && left != p->cq.txsize && !stopped);"),
    ("drop the printer's full queue answer",
     "        if (done < count && p->open && !p->printer_failed)\n            p->cq.err |= RDCU_CQ_CE_TXFULL;\n", ""),
    ("wait for a busy printer to the deadline in WriteComm", "if (stopped && idle++)", "if (0)"),
    ("retry a printer that is off in WriteComm", "if (stopped && (result & COMD_LPT_ERROR)) {", "if (0) {"),
    ("print on after a timed-out write in WriteComm", "if (stopped && (result & COMD_LPT_ERROR)) {",
     "if (stopped && result == COMD_LPT_ERROR) {"),
    ("give up a busy printer at once in WriteComm", "if (stopped && idle++)", "if (stopped)"),
    ("exit with the printer queue unprinted",
     "        flags = lpt_drain(d, ports, flags, comd_now(d) + COMD_LPT_DRAIN_MS, 0);\n", "        ;\n"),
    ("give up a busy printer at exit",
     "        flags = lpt_drain(d, ports, flags, comd_now(d) + COMD_LPT_DRAIN_MS, 0);\n",
     "        { int once; flags = lpt_drain(d, ports, flags, comd_now(d) + COMD_LPT_DRAIN_MS, &once); }\n"),
    ("say nothing of a call that outlasts WriteComm's time", "                rdcu_cq_printer_error(&p->cq, COMD_CE_PTO);\n                result |=", "                result |="),
    ("give each byte of a run its own time", "    unsigned long until = p->printer_start + COMD_LPT_DRAIN_MS;", "    unsigned long until = comd_now(d) + COMD_LPT_DRAIN_MS;"),
    ("say nothing of a run that outlasts its time",
     "        rdcu_cq_printer_error(&p->cq, COMD_CE_PTO);\n        comd_leave", "        comd_leave"),
    ("print after a status that outlasted the run", "    result = lpt_turn(d, p, &deadline, 0, 0);\n    if (rdcu_comd_printer_expired(usb_time", "    (void)deadline;\n    result = lpt_turn(d, p, 0, 0, 0);\n    if (rdcu_comd_printer_expired(usb_time"),
    ("give a printer back half its own time at exit",
     "                if (k != i)\n                    due[k] += spent;\n",
     "                due[k] += k != i ? spent : spent / 2;\n"),
    ("print on in a run after a printer error", "    if (stopped || p->cq.txcount)\n        p->printer_ended", "    if (p->cq.txcount && !stopped)\n        p->printer_ended"),
    ("keep an ended run past the helper's turn", "    if (task_bit)\n        lpt_new_run(d, p);\n", ""),
    ("keep an ended run past a helper's turn with nothing queued", "        if (task_bit)\n            lpt_new_run(d, p);\n", ""),
    ("keep an ended run past SETQUE", "    lpt_new_run(d, p);\n    return rdcu_cq_setque", "    return rdcu_cq_setque"),
    ("keep an ended run past a flush", "    (void)flags;\n    lpt_new_run(d, p);\n", "    (void)flags;\n"),
    ("keep an ended run past TransmitCommChar", "    lpt_new_run(d, p);\n    cause = comd_collect(d, p);\n    /* $SNDIMM", "    cause = comd_collect(d, p);\n    /* $SNDIMM"),
    ("keep an ended run past WriteComm's string", "    lpt_new_run(d, p);\n    cause = comd_collect(d, p);\n    /* IBMCOM", "    cause = comd_collect(d, p);\n    /* IBMCOM"),
    ("keep an ended run past a printer reset", "        lpt_new_run(d, p);\n        return (unsigned short)lpt_reset", "        return (unsigned short)lpt_reset"),
    ("keep an ended run past GetCommError", "    lpt_new_run(d, p);\n    if (p->printer_failed)", "    if (p->printer_failed)"),
    ("leave a run's rest to the timer", "        lpt_rest(d, p, id, flags);\n    }\n    return result;", "        comd_leave(d, flags);\n    }\n    return result;"),
    ("report the time-out only past the time a call is admitted in",
     "if (rdcu_comd_printer_expired(usb_time(d), deadline)) {", "if (usb_time(d) - start >= COMD_LPT_DRAIN_MS) {"),
    ("accept an immediate byte behind one that used up the time", "        if (late == 2 && p->open && !p->cq.txcount) {", "        if (late == 2 && p->open) {"),
    ("say nothing of what WriteComm's last tick left", "        if (p->open && p->cq.txcount && rdcu_comd_printer_expired(comd_now(d), deadline))\n            rdcu_cq_printer_error(&p->cq, COMD_CE_PTO);\n", ""),
    ("accept an immediate byte a slow status kept back", "        return result && !(result & COMD_LPT_ERROR) ? 2 : 1;\n", ""),
    ("say nothing of a run whose time ran out between calls",
     "        rdcu_comd_printer_expired(comd_now(d), until))\n        rdcu_cq_printer_error(&p->cq, COMD_CE_PTO);", "        rdcu_comd_printer_expired(comd_now(d), until))\n        ;"),
    ("ask a busy printer once for a byte", "        flags = lpt_run(d, p, comd_enter(d));\n", "        comd_leave(d, comd_enter(d)); (void)lpt_foreground(d, p, id, p->printer_start); flags = comd_enter(d);\n"),
    ("start a run at one tick between two calls", "p->printer_end >= COMD_LPT_TURN_MS)", "p->printer_end >= COMD_LPT_RETRY_MS)"),
    ("refuse a byte before asking the printer for room", "        if (p->cq.txcount >= p->cq.txsize)\n            flags = lpt_run", "        if (0)\n            flags = lpt_run"),
    ("never end a run at a full queue", " - (result ? COMD_LPT_TURN_MS : 0);", ";"),
    ("refill the queue after a timed-out write in WriteComm", " && !left && !stopped);", " && !left);"),
    ("lose the queue at the close of a printer whose helper ended first",
     "    p->printer_failed = 0;\n    flags = lpt_drain", "    flags = lpt_drain"),
    ("keep the exit drain to the first printer with bytes", "            waits = 1;\n",
     "            waits = 1;\n            ports = 1u << i;\n"),
    ("charge one printer's stall to the others at exit", "                    due[k] += spent;\n", "                    ;\n"),
    ("lose the printer queue of a helper that ended first", "            d->lpt[i].printer_failed = 0;\n", ""),
    ("keep reservation live on suspend",
     "    lpt_retire(d);\n    if (d->host.mode == RDCU_COMD_STANDARD) {",
     "    if (d->host.mode == RDCU_COMD_STANDARD) {"),
    ("keep reservation live on shutdown",
     "    if (d->printer_active)\n        d->printer_active = COMD_PRINTER_RETIRED;",
     "    if (d->printer_active && !d->suspended)\n        d->printer_active = COMD_PRINTER_RETIRED;"),
    ("admit a retired reservation", " && rdcu_comd_printer_reserved(d, dx)", ""),
    ("ignore clock phase", "remaining < COMD_LPT_RETRY_MS || remaining > COMD_LPT_DRAIN_MS",
     "!remaining || remaining > COMD_LPT_DRAIN_MS"),
    ("omit the first printer from the posted turn",
     "        if (!(ports & (1u << (id - RDCU_COMD_LPT_FIRST))))",
     "        if (id == RDCU_COMD_LPT_FIRST || !(ports & (1u << (id - RDCU_COMD_LPT_FIRST))))"),
    ("use a retired printer bit",
     "p->printer_failed || (task_bit && !(d->task_mask & task_bit)) ||",
     "p->printer_failed ||"),
    ("post printer notifications from the timer",
     "        comd_timer_notify_port(d, usb_record(d, id), id);\n}",
     "        comd_timer_notify_port(d, usb_record(d, id), id);\n"
     "    for (id = RDCU_COMD_LPT_FIRST; id <= RDCU_COMD_LPT_LAST; id++)\n"
     "        comd_timer_notify_port(d, lpt_port(d, id), id);\n}"),
    ("post printer notifications from the printer turn",
     "        more |= lpt_turn(d, p, 0, d->task_running ? COMD_LPT_TASK_BIT(id) : 0, start);\n",
     "        more |= lpt_turn(d, p, 0, d->task_running ? COMD_LPT_TASK_BIT(id) : 0, start);\n"
     "        if (!d->host.task_notify && p->open && p->window && d->host.notify) {\n"
     "            unsigned cause = (unsigned)rdcu_cq_notify(&p->cq);\n"
     "            if (cause)\n"
     "                (void)d->host.notify(d->host.io.ctx, id, p->window, cause);\n"
     "        }\n"),
    ("report success from a retired write",
     "errors = lpt_reserved(d, p) ? lpt_errors(status) : COMD_CE_PTO;",
     "errors = lpt_errors(status);"),
)


EXPECTED = {
    "leave WriteComm's bytes to the helper": ("writes[0] == 2 && used == scripted && status(LPT, 0) == 0",),
    "fill the printer queue once in WriteComm": ("rdcu_comd_write(&driver, LPT, text, 10) == taken",),
    "wait again for each refill of a stopped printer's queue":
        ("wall - at < 110 && calls - before == size + 2",),
    "say nothing of a call that outlasts WriteComm's time": ("status(LPT, 0) == PTO",),
    "give each byte of a run its own time": ("writes[0] == prints && q->txcount == 8 && used == scripted && calls - before == scripted - before",
         "(q->err & PTO) && (rdcu_comd_sndcom(&driver, LPT, 'Z') & TXFULL)"),
    "say nothing of a run that outlasts its time":
        ("status(LPT, 0) == PTO && writes[0] == 1 && used == scripted",
         "rdcu_comd_ctx(&driver, LPT, 'I') == 0x4000 && status(LPT, 0) == PTO",
         "rdcu_comd_ctx(&driver, LPT, 'I') == 0 && status(LPT, 0) == PTO"),
    "print after a status that outlasted the run":
        ("rdcu_comd_ctx(&driver, LPT, 'I') == 0x4000 && status(LPT, 0) == PTO", "!writes[0] && used == scripted",
         "fn == 2 && dx == 0"),
    "give a printer back half its own time at exit":
        ("wall - at > 1500 && wall - at <= (slow ? ports : 1) * (2000UL + slow) + 110",),
    "print on in a run after a printer error": ("q->txcount == 8 && writes[0] == 1 && used == scripted && calls == scripted",),
    "report the time-out only past the time a call is admitted in":
        ("rdcu_comd_ctx(&driver, LPT, 'I') == 0x4000 && status(LPT, 0) == PTO",),
    "accept an immediate byte behind one that used up the time": ("rdcu_comd_ctx(&driver, LPT, 'I') == 0x4000 && !q->txcount",),
    "say nothing of what WriteComm's last tick left": ("status(LPT, polled ? 3 : 2) == PTO",),
    "accept an immediate byte a slow status kept back":
        ("rdcu_comd_ctx(&driver, LPT, 'I') == 0x4000 && status(LPT, 0) == PTO",),
    "say nothing of a run whose time ran out between calls": ("status(LPT, 1) == (PTO | unread)",),
    "keep an ended run past the helper's turn": ("rdcu_comd_sndcom(&driver, LPT, 'B') == 0 && used == scripted", "!driver.lpt[0].cq.txcount"),
    "keep an ended run past a helper's turn with nothing queued":
        ("rdcu_comd_sndcom(&driver, LPT, 'C') == 0 && used == scripted", "writes[0] == 3 && !driver.lpt[0].cq.txcount"),
    "keep an ended run past SETQUE":
        ("rdcu_comd_sndcom(&driver, LPT, 'C') == 0 && used == scripted", "writes[0] == 3 && !driver.lpt[0].cq.txcount"),
    "keep an ended run past a flush": ("rdcu_comd_sndcom(&driver, LPT, 'B') == 0 && used == scripted", "!driver.lpt[0].cq.txcount"),
    "keep an ended run past TransmitCommChar": ("rdcu_comd_sndcom(&driver, LPT, 'B') == 0 && used == scripted", "!driver.lpt[0].cq.txcount"),
    "keep an ended run past WriteComm's string": ("rdcu_comd_sndcom(&driver, LPT, 'B') == 0 && used == scripted", "!driver.lpt[0].cq.txcount"),
    "keep an ended run past a printer reset": ("rdcu_comd_sndcom(&driver, LPT, 'B') == 0 && used == scripted", "!driver.lpt[0].cq.txcount"),
    "keep an ended run past GetCommError": ("rdcu_comd_sndcom(&driver, LPT, 'B') == 0 && used == scripted", "!driver.lpt[0].cq.txcount"),
    "leave a run's rest to the timer": ("rdcu_comd_sndcom(&driver, LPT, 'A') == 0 && wake && used == scripted",),
    "ask a busy printer once for a byte": ("rdcu_comd_sndcom(&driver, LPT, 'A') == 0 && used == scripted",),
    "start a run at one tick between two calls": (
        "writes[0] == prints && q->txcount == 8 && used == scripted && calls - before == scripted - before",
        "(q->err & PTO) && (rdcu_comd_sndcom(&driver, LPT, 'Z') & TXFULL)"),
    "refuse a byte before asking the printer for room":
        ("rdcu_comd_sndcom(&driver, LPT, 'Z') == 0 && writes[0] == prints + 9",),
    "never end a run at a full queue": ("rdcu_comd_sndcom(&driver, LPT, 'Z') == 0 && writes[0] == prints + 9",),
    "refill the queue after a timed-out write in WriteComm": ("calls == before + 2 && wall < 55 && writes[0] == 1",),
    "lose the queue at the close of a printer whose helper ended first": ("writes[0] == 2 && used == scripted",),
    "print on after a timed-out write in WriteComm": ("calls == before + 2 && wall < 55 && writes[0] == 1",),
    "drop the printer's full queue answer":
        ("status(LPT, taken - printed) == (printed < 10 ? OOP | TXFULL : 0)",),
    "wait for a busy printer to the deadline in WriteComm": ("busy_writes == 0 && wall < 200",),
    "retry a printer that is off in WriteComm": ("calls == before + 1 && wall < 55 && !writes[0]",),
    "give up a busy printer at once in WriteComm": ("calls - before - busy_writes == 2",),
    "exit with the printer queue unprinted": (
        "writes[0] == (off ? 0 : 3) && writes[1] == (off == 1 ? 0 : 2) && used == scripted",),
    "charge one printer's stall to the others at exit": ("writes[0] == (unsigned)write && writes[1] == 2 && used == scripted",),
    "keep the exit drain to the first printer with bytes": (
        "writes[0] == (off ? 0 : 3) && writes[1] == (off == 1 ? 0 : 2) && used == scripted",),
    "lose the printer queue of a helper that ended first": (
        "writes[0] == (off ? 0 : 3) && writes[1] == (off == 1 ? 0 : 2) && used == scripted",),
    "give up a busy printer at exit": ("wall - at < 2000 + 110 && (!off || wall - at > 1500)",),
    "leave the failed printer open's queue attached":
        ("!p->open && p->cq.tx == (failure == 2 ? tx[1] : NULL)",),
    "detach a replacement queue at printer open failure":
        ("!p->open && p->cq.tx == (failure == 2 ? tx[1] : NULL)",),
    "accept a printer queue crossing a segment":
        ("rdcu_comd_setque(&driver, LPT, &queues) == RDCU_CQ_IE_MEMORY",),
    "require a USER transmit queue at open":
        ("!rdcu_comd_inicom(&driver, LPT + i, &dcb)",),
    "share the resident printer queues":
        ("driver.lpt[0].cq.tx && driver.lpt[1].cq.tx == tx[1] && driver.lpt[2].cq.tx && driver.lpt[0].cq.tx != driver.lpt[2].cq.tx",),
    "require an LPT receive queue":
        ("!rdcu_comd_setque(&driver, LPT + i, &queues)",),
    "busy polarity": ("busy_writes == 0 && wall < 200",
                      "busy_queued == 2 && driver.lpt[0].cq.txget == 0 && tx[0][0] == 'A'"),
    "timeout mapping": ("status(LPT, 2) == errors[i]", "chain_errors == PTO"),
    "I/O error mapping": ("status(LPT, 2) == errors[i]",),
    "select polarity": ("status(LPT, 2) == errors[i]",),
    "paper mapping": ("status(LPT, 2) == errors[i]",),
    "timeout resends the byte": ("driver.lpt[id - LPT].cq.txcount == queued",),
    "faulted write drops the byte": ("driver.lpt[id - LPT].cq.txcount == queued",),
    "extra foreground write": ("used == scripted && calls == scripted",),
    "write only one byte per task turn":
        ("writes[0] == count && !driver.lpt[0].cq.txcount && used == scripted",),
    "keep writing while busy":
        ("writes[0] == takes && driver.lpt[0].cq.txcount == count - takes && !wake",),
    "keep writing after timeout": ("writes[0] == takes && status(LPT, count - takes) == PTO && !wake",),
    "keep writing after I/O error":
        ("writes[0] == takes && status(LPT, count - takes + 1) == IOE && !wake",),
    "exceed the byte budget": ("writes[0] == 256 && driver.lpt[0].cq.txcount == count - 256 && wake",),
    "shorten the tick budget": ("writes[0] == 2 && driver.lpt[0].cq.txcount == 1 && wake",),
    "exceed the tick budget": ("writes[0] == 2 && driver.lpt[0].cq.txcount == 1 && wake",),
    "wait for the timer after a bounded batch":
        ("wake_posts == 2 && !wake && writes[0] == count && used == scripted",),
    "reject short timeouts": ("writes[0] == 1 && !driver.lpt[0].cq.txcount", "used == scripted && !wake"),
    "latch timeout on productive short batches": ("wake && !(driver.lpt[0].cq.err & PTO)",),
    "omit pending printer kick": ("writes[1] == 1 && !wake && used == scripted",),
    "omit running printer kick": ("!queue_during_turn && wake && wake_posts == 2",),
    "wait for the timer after WriteComm": ("wake_posts == 1 && !writes[0] && seam_calls == was",),
    "ignore finite deadline": ("calls > before && calls - before <= (budget + 54) / 55",
                               "task_close_writes == 1 && wall > 100 && calls == before + 2"),
    "long infinite drain": ("last_admission - admitted_at < budget",),
    "omit write entry deadline": ("writes_after_poll == 0", "writes_after_unlock == 0",
                                  "task_close_writes == 0 && handoff_at == 0",
                                  "!handoff_at && writes[0] == 1 && driver.lpt[0].cq.txcount == 1 && wake"),
    "omit poll entry deadline": ("polls_after_unlock == 0",),
    "reset inside queue lock": ("!locked && !in_timer",),
    "reset uses status function": ("fn == r->fn && byte == r->byte && dx == r->dx",),
    "allow enhanced-mode printer": ("enhanced_setque == RDCU_CQ_IE_HARDWARE",
                                    "enhanced_open == RDCU_CQ_IE_HARDWARE"),
    "permit IF-clear open": ("open_calls == 0 && irq_enabled == 0",),
    "permit IF-clear reset": ("reset_calls == 0 && irq_enabled == 0",),
    "permit IF-clear foreground output": ("output_calls == 0 && irq_enabled == 0",),
    "drain on IF-clear close": ("close_calls == 0 && irq_off_clock_reads == 1 && irq_enabled == 0",),
    "keep reservation live on suspend": ("calls == before + before_write", "writes[0] == 0",
                                         "retired_errors == PTO && writes[0] == 1"),
    "keep reservation live on shutdown": ("rdcu_comd_inicom(&driver, LPT, &dcb) == RDCU_CQ_IE_HARDWARE",),
    "admit a retired reservation": ("calls == before + before_write", "writes[0] == 0"),
    "ignore clock phase": ("writes_after_poll == 0",),
    "omit the first printer from the posted turn": ("common_writes == 1",),
    "use a retired printer bit": ("!replace_queue && seam_calls == before + 2",),
    "post printer notifications from the timer": ("notices == 0 && writes[0] == 1",),
    "post printer notifications from the printer turn":
        ("notices == 0 && writes[0] == 1 && (driver.lpt[0].cq.err & PTO)",),
    "report success from a retired write": ("retired_errors == PTO && writes[0] == 1",),
}

# IBMCOM.ASM's answers for an LPT port (lpt_stock_answers, immediate_behind_queue).
STOCK_ALTERATIONS = (
    ("answer break on an LPT port with 8000h",
     "    /* $CLRBRK (IBMCOM.ASM) ignores break for an LPT port: the error word. */\n"
     "    return (int)p->cq.err;",
     "    return (int)RDCU_COMD_INVALID;",
     "rdcu_comd_csetbrk(&driver, LPT) == 0 && rdcu_comd_cclrbrk(&driver, LPT) == 0"),
    ("answer GetCommEventMask's mask on an LPT port",
     "    result = 0;\n    if (ops != &comd_lpt) {",
     "    result = mask;\n    if (ops != &comd_lpt) {",
     "rdcu_comd_cevtget(&driver, LPT, RDCU_CQ_EV_PERR) == 0 && !driver.lpt[0].cq.evt"),
    ("give an open LPT port its event block",
     "    return ops == &comd_lpt ? 0 : &p->events;\n}\n\nunsigned rdcu_comd_cevtget",
     "    return &p->events;\n}\n\nunsigned rdcu_comd_cevtget",
     "!rdcu_comd_cevt(&driver, LPT, 0xFFFF) && !rdcu_comd_cevtget(&driver, LPT, 0xFFFF)"),
    ("keep the printer event mask",
     "    if (ops != &comd_lpt)\n        rdcu_cq_cevt(&p->cq, mask);",
     "    rdcu_cq_cevt(&p->cq, mask);",
     "!rdcu_comd_cevt(&driver, LPT, RDCU_CQ_EV_PERR) && !driver.lpt[0].cq.evtmask"),
    ("hide the printer's bytes from cbOutQue",
     "    out->cbOutQue = in->cbOutQue;",
     "    out->cbOutQue = lpt ? 0 : in->cbOutQue;",
     "!stats.status && stats.cbOutQue == queued && !stats.cbInQue"),
    ("put an LPT immediate byte before the queue",
     "        result = rdcu_cq_tx(&p->cq, byte) ? 0x4000 : 0;",
     "        result = rdcu_cq_ctx(&p->cq, byte);",
     "fn == r->fn && byte == r->byte && dx == r->dx"),
    ("answer a refused LPT immediate byte with the error word",
     "        result = rdcu_cq_tx(&p->cq, byte) ? 0x4000 : 0;",
     "        result = rdcu_cq_tx(&p->cq, byte) ? (int)p->cq.err : 0;",
     "rdcu_comd_ctx(&driver, LPT, 'X') == 0x4000 && !q->txim && q->txcount == sizeof(tx[0])"),
    ("take a closed LPT immediate byte",
     "        result = ops == &comd_lpt ? 0x4000 : rdcu_cq_ctx(&p->cq, byte);",
     "        result = rdcu_cq_ctx(&p->cq, byte);",
     "rdcu_comd_ctx(&driver, LPT, 'X') == 0x4000 && !driver.lpt[0].cq.txcount"),
    ("serve the port count escapes on an LPT port",
     "    if (d->host.win31 && ops != &comd_lpt &&",
     "    if (d->host.win31 &&",
     "rdcu_comd_cextfcn(&driver, LPT, (int)i) == 0"),
    ("reset a closed printer",
     "    p = comd_idle(d, ops, id);\n    if (p)\n        return p->cq.err;",
     "    p = comd_idle(d, ops, id);\n    if (p && fcn != RDCU_COMD_RESETDEV)\n        return p->cq.err;",
     "rdcu_comd_cflush(&driver, LPT, 0) == 0 && rdcu_comd_csetbrk(&driver, LPT) == 0 && "
     "rdcu_comd_cextfcn(&driver, LPT, RDCU_COMD_RESETDEV) == 0 && "
     "rdcu_comd_cextfcn(&driver, LPT, RDCU_CQ_SETXOFF) == 0"),
    # $SNDIMM maps DoLPT's error to 4000h (immediate_printer_error).
    ("answer an LPT immediate byte the printer refuses with the enqueue result",
     "    if (late) {\n        /* What is refused", "    if (late && 0) {\n        /* What is refused",
     "rdcu_comd_ctx(&driver, LPT, 'E') == 0x4000"),
    ("print a refused immediate byte later", "            p->cq.txcount--;\n", "",
     "!q->txcount && !q->txput && (q->err & IOE) && writes[0] == 1"),
    ("refuse an LPT immediate byte for an error latched earlier",
     "    if (late) {\n        /* What is refused", "    if (late || p->cq.err) {\n        /* What is refused",
     "rdcu_comd_ctx(&driver, LPT, 'F') == 0"),
    ("leave the status query's error out of the turn's result",
     "    rdcu_cq_printer_error(&p->cq, errors);\n    if (errors)\n        advanced |= COMD_LPT_ERROR;\n",
     "    rdcu_cq_printer_error(&p->cq, errors);\n",
     "rdcu_comd_ctx(&driver, LPT, 'P') == 0x4000"),
    ("leave the write's error out of the turn's result",
     "        rdcu_cq_printer_error(&p->cq, errors);\n        if (errors)\n"
     "            advanced |= COMD_LPT_ERROR;\n",
     "        rdcu_cq_printer_error(&p->cq, errors);\n",
     "rdcu_comd_ctx(&driver, LPT, 'E') == 0x4000"),
    ("count a turn that only latched an error as progress at close",
     "            if (result & ~COMD_LPT_ERROR)\n",
     "            if (result)\n",
     "close_polls >= 2 && close_polls <= 220 / 55 + 1"),
)
ALTERATIONS += tuple((name, old, new) for name, old, new, _ in STOCK_ALTERATIONS)
EXPECTED.update((name, (expected,)) for name, _, _, expected in STOCK_ALTERATIONS)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--src", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    altpar.add_arguments(parser)
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    command = args.command[1:] if args.command[:1] == ["--"] else args.command
    if not command:
        parser.error("missing compile command")
    source = args.src.read_text(encoding="ascii")
    work = args.work.resolve()

    def run(item):
        number, (name, old, new) = item
        label = "complalter: %d (%s)" % (number, name)
        if source.count(old) != 1:
            print(label + ": expected one source match")
            return 1
        folder = work / ("a%02d" % number)
        folder.mkdir(parents=True, exist_ok=True)
        (folder / args.src.name).write_bytes(
            source.replace(old, new).replace("\n", "\r\n").encode("ascii"))
        exe = folder / ("complmodel.exe" if os.name == "nt" else "complmodel")
        if exe.exists():
            exe.unlink()
        cmd = [arg.replace("{inc}", str(folder)).replace("{exe}", str(exe))
               for arg in command]
        built = altpar.run(cmd, cwd=str(folder), env=altpar.copy_env(str(folder)),
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if built.returncode or not exe.is_file():
            print(label + ": build failure\n" + built.stdout.decode("ascii", "replace"))
            return 1
        result = altpar.run([str(exe)], timeout=10, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT)
        output = result.stdout.decode("ascii", "replace")
        fails = [line for line in output.splitlines() if line.startswith("complmodel: FAIL ")]
        expected = EXPECTED[name]
        actual = {line.rsplit(" (", 1)[0].removeprefix("complmodel: FAIL ") for line in fails}
        if result.returncode != 1 or not set(expected).issubset(actual):
            print("%s: expected %s, got exit %s\n%s" %
                  (label, expected, result.returncode, output))
            return 1
        print("%s: %s" % (label, "; ".join(expected)))
        return 0

    results = altpar.run_ordered(run, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(args))
    if results is None:
        return 130
    failures = sum(results)
    print("complalter: %d altered copies, %d not failed as they must" %
          (len(ALTERATIONS), failures))
    return int(bool(failures))


if __name__ == "__main__":
    sys.exit(main())
