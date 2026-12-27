#!/usr/bin/env python3
"""Alter the COMM sources and require a dispatch assertion for each copy.

Written new in rdc-usb-dos (design record 0016, step 7e).
The compile command puts {inc} first on the include path and writes {exe}.
"""
import argparse
import os
import subprocess
import sys

sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

CLOSED_ESCAPE_GATE = (
    '    if (d->host.win31 && ops != &comd_lpt &&\n'
    '        fcn >= RDCU_COMD_GETMAXLPT && fcn <= 11) {'
)

CLOSE_EVENT_SNAPSHOT = (
    '    comd_events(p);\n'
    '    comd_dcb(&d->settings, &p->cq.dcb, p->cq.dcb.Id);'
)

CLOSED_FLUSH = (
    '    /* $FLUSH answers a port that is not open with its error word. */\n'
    '    if (p)\n'
    '        return (int)p->cq.err;'
)

CLOSED_BREAK = (
    '       word. Their LCR write there is not copied. */\n'
    '    if (p)\n'
    '        return (int)p->cq.err;'
)

ALTERATIONS = [
    ('accept an older API for USB discovery',
     '            (r->dx >> 8) == RDCU_API_MAJOR && r->dx >= RDCU_API_VERSION_12)',
     '            (r->dx >> 8) == RDCU_API_MAJOR)'),
    ('accept zero staging',
     'if (!comd_usb_interrupt(d) || !comd_usb_signature(r) || !r->dx)',
     'if (!comd_usb_interrupt(d) || !comd_usb_signature(r))'),
    ('omit the PORTS row bound',
     'if (length > COMD_USB_PORT_BYTES || length % RDCU_SERPORT_BYTES)',
     'if (length % RDCU_SERPORT_BYTES)'),
    ('map a 64 KiB selector',
     'RDCU_SERXFER_STAGE_BYTES - 1))',
     '0xffffUL))'),
    ('retain the selector after a failed first USB open',
     '    if (!usb_has_tokens(d))\n        comd_usb_unmap(d, failed);',
     '    (void)d;'),
    ('omit release on failed USB open',
     '    if (acquired)\n        (void)usb_release_pending(d, p, usb_time(d));',
     '    (void)usb_release;'),
    ('skip USB open expiry',
     '        if (!usb_before(d, start, COMD_USB_OPEN_MS))\n            return usb_init_refusal(d, ended, \'O\');',
     ''),
    ('omit the USB root PSP',
     '    x->root_psp = (unsigned short)d->usb.root_psp;',
     '    x->root_psp = 0;'),
    ('do not wrap the USB caller count',
     '    p->usb_count = (p->usb_count + 1u) & 0xffffu;\n    p->cq.external_flow = 1;\n\n    while',
     '    p->usb_count++;\n    p->cq.external_flow = 1;\n\n    while'),
    ('treat AX-only XFER BUSY as success',
     '        if (status == RDCU_E_BUSY)\n            d->usb.ax_busy = 1;',
     '        if (status == RDCU_E_BUSY)\n            return RDCU_E_OK;'),
    ('hold the queue lock across USB open XFER',
     '    comd_leave(d, flags);\n\n    if (result) {\n'
     '        if (result != RDCU_CQ_IE_HARDWARE)',
     '    (void)flags;\n\n    if (result) {\n'
     '        if (result != RDCU_CQ_IE_HARDWARE)'),
    ('map the USB stop code from parity',
     '    x->stop_code = dcb->StopBits;',
     '    x->stop_code = dcb->Parity;'),
    ('reuse a selector after an installation change',
     '        comd_usb_unmap(d, 0);\n        usb->assignments = 0;',
     '        usb->assignments = 0;'),
    ('match the COM number to the row index',
     'if (com == id + 1)',
     'if (index == id)'),
    ('accept a stopped installation as serving',
     '    return p[RDCU_PB_STATE] == RDCU_ST_SERVING ? 0 : COMD_USB_STOPPED;',
     '    return 0;'),
    ('forget known USB precedence after a PORTS failure',
     '         (d->usb.assignments & (1u << (id + 1))) ||\n',
     ''),
    ('ignore the high PORTS status byte',
     'if (req[RDCU_REQ_STATUS] || req[RDCU_REQ_STATUS + 1])',
     'if (req[RDCU_REQ_STATUS])'),
    ('keep old assignments when installation identity changes',
     '        usb->assignments = 0;',
     ''),
    ('retain stale assignments after a validated PORTS reply',
     '    usb->assignments = coms;',
     '    usb->assignments |= coms;'),
    ('reject a wide USER ID instead of using its low byte',
     '    return id <= 0x7FFFu ? id & 0xFFu : id;',
     '    return id;'),
    ('mask negative USER IDs down to a byte',
     '    return id <= 0x7FFFu ? id & 0xFFu : id;',
     '    return id & 0xFFu;'),
    ('hide the resident event block after close',
     '        return ops == &comd_lpt ? 0 : &p->events;',
     '        return 0;'),
    ('alias Win16 negative IDs through FFFFh',
     '    return id <= 0x7FFFu ? id & 0xFFu : id;',
     '    return id <= 0xFFFFu ? id & 0xFFu : id;'),
    ('alias Win16 negative IDs through 80FFh',
     '    return id <= 0x7FFFu ? id & 0xFFu : id;',
     '    return id <= 0x80FFu ? id & 0xFFu : id;'),
    ('answer only a closed UART record as a closed port',
     '    else if (id < RDCU_COMD_UARTS)\n        p = &d->uart[id];',
     '    else if (id < RDCU_COMD_UARTS && ops == &comd_uart && d->uart[id].closed)\n'
     '        p = &d->uart[id];'),
    ('answer COM5 as a closed record',
     '    else\n        return 0;\n    /* A USB record',
     '    else\n        p = usb_record(d, id);\n    /* A USB record'),
    ('clear the closed modem shadow',
     CLOSE_EVENT_SNAPSHOT,
     CLOSE_EVENT_SNAPSHOT.replace('    comd_events(p);',
                                  '    comd_events(p);\n    p->events.modem = 0;')),
    ('force the closed modem shadow to B0h',
     CLOSE_EVENT_SNAPSHOT,
     CLOSE_EVENT_SNAPSHOT.replace('    comd_events(p);',
                                  '    comd_events(p);\n    p->events.modem = 0xB0;')),
    ('clear the closed event word',
     CLOSE_EVENT_SNAPSHOT,
     CLOSE_EVENT_SNAPSHOT.replace('    comd_events(p);',
                                  '    comd_events(p);\n    p->events.word = 0;')),
    ('mark the UART closed before taking the event snapshot',
     CLOSE_EVENT_SNAPSHOT,
     '    p->closed = 1;\n' + CLOSE_EVENT_SNAPSHOT),
    ('overwrite the resident event block while closed',
     '    if (p->closed)\n        return;\n    p->events.word',
     '    p->events.word'),
    ('start the closed Windows 3.1 escape gate at 7',
     CLOSED_ESCAPE_GATE,
     CLOSED_ESCAPE_GATE.replace('fcn >= RDCU_COMD_GETMAXLPT', 'fcn >= 7')),
    ('drop the lower bound of the closed Windows 3.1 escape gate',
     CLOSED_ESCAPE_GATE,
     CLOSED_ESCAPE_GATE.replace('fcn >= RDCU_COMD_GETMAXLPT && ', '')),
    ('skip the closed flush shortcut on Windows 3.1',
     CLOSED_FLUSH,
     CLOSED_FLUSH.replace('    if (p)\n', '    if (p && !d->host.win31)\n')),
    ('zero the Windows 3.1 queries on an expired ID',
     CLOSED_ESCAPE_GATE,
     '    if (0) {'),
    ('report an invalid escape on an expired ID',
     '    p = comd_idle(d, ops, id);\n    if (p)\n        return p->cq.err;',
     '    p = comd_idle(d, ops, id);\n    if (p)\n        return RDCU_COMD_INVALID;'),
    ('report an invalid status-only read on an expired ID',
     '    /* $STACOM answers a port that is not open from its DEB. */\n    if (p) {',
     '    /* $STACOM answers a port that is not open from its DEB. */\n    if (p && status) {'),
    ('report an invalid closed status with a COMSTAT',
     '    /* $STACOM answers a port that is not open from its DEB. */\n    if (p) {',
     '    /* $STACOM answers a port that is not open from its DEB. */\n    if (p && !status) {'),
    ('answer the error word for a character a failed printer cannot queue',
     '        return 0x4000;                          /* not queued; stacom has CE_MODE */',
     '        return RDCU_CQ_CE_MODE;'),
    ('lose the closed immediate slot',
     '        result = ops == &comd_lpt ? 0x4000 : rdcu_cq_ctx(&p->cq, byte);',
     '        result = ops == &comd_lpt ? 0x4000 : 0;'),
    ('carry stale immediate output into a new open',
     '        p->cq.txim = 0;\n        p->closed = 0;',
     '        p->closed = 0;'),
    ('report invalid flush on an expired ID',
     CLOSED_FLUSH,
     CLOSED_FLUSH.replace('return (int)p->cq.err;', 'return (int)RDCU_COMD_INVALID;')),
    ('report invalid break on an expired ID',
     CLOSED_BREAK,
     CLOSED_BREAK.replace('return (int)p->cq.err;', 'return (int)RDCU_COMD_INVALID;')),
    ('skip the closed clear-break shortcut on Windows 3.1',
     CLOSED_BREAK,
     CLOSED_BREAK.replace('    if (p)\n', '    if (p && (on || !d->host.win31))\n')),
    ("forget the Windows 3.0 version when opening a UART",
     'p->ur.win30 = !d->host.win31;', 'p->ur.win30 = 0;'),
    ("inject an overrun on Windows 3.0 reactivation",
     '            if (d->host.win31)\n                rdcu_cq_rx_status',
     '            if (1)\n                rdcu_cq_rx_status'),
    ("give Windows 3.1 query results on Windows 3.0",
     CLOSED_ESCAPE_GATE,
     CLOSED_ESCAPE_GATE.replace('d->host.win31 && ', '')),
    ("use INI even with a BIOS base",
     'if (!base && comd_setting(d, base_key[id]))',
     'if (comd_setting(d, base_key[id]))'),
    ("skip the base setting",
     'if (!base && comd_setting(d, base_key[id]))',
     'if (!base && 0 && comd_setting(d, base_key[id]))'),
    ("give the COM3 fallback to COM4 instead",
     'if (!base && id == 2)',
     'if (!base && id == 3)'),
    ("ignore the IRQ override",
     'if (comd_setting(d, irq_key[id]))',
     'if (comd_setting(d, irq_key[id]) && 0)'),
    ("ignore the COM1 BIOS IRQ adjustment",
     'id == 0 && bios == 0x2F8',
     'id == 0 && bios == 0x3F8'),
    ("ignore the PS/2 IRQ adjustment",
     'id == 2 && d->host.ps2',
     'id == 3 && d->host.ps2'),
    ("allow IRQ zero", '|| !irq || irq > 15', '|| irq > 15'),
    ("allow IRQ 16", '|| !irq || irq > 15', '|| !irq || irq > 16'),
    ("ignore COMnFIFO",
     '|| d->setting != 0;',
     '|| d->setting == 0;'),
    ("read COMnFIFO on Windows 3.0",
     'return !d->host.win31 || !comd_setting',
     'return !comd_setting'),
    ("probe with the PIC unmasked",
     '(unsigned char)(mask | bit)', '(unsigned char)(mask & ~bit)'),
    ("lose the saved PIC mask after probe",
     'ur->io.outb(ur->io.ctx, pic, mask);',
     'ur->io.outb(ur->io.ctx, pic, (unsigned char)(mask & ~bit));'),
    ("ignore the serial-mouse owner",
     'if (d->host.uart_available &&\n',
     'if (0 && d->host.uart_available &&\n'),
    ("probe a UART already driving its IRQ output",
     'if (!rdcu_ur_idle(ur) || rdcu_ur_probe',
     'if (rdcu_ur_probe'),
    ("accept a second owner of the same register window",
     'd->uart[i].open && d->uart[i].ur.base == (unsigned short)address',
     'd->uart[i].open && d->uart[i].ur.base != (unsigned short)address'),
    ("ignore vector install rejection",
     '             comd_vector(d, p, 1, (unsigned)probe_mask);',
     '             (comd_vector(d, p, 1, (unsigned)probe_mask) || 1);'),
    ("install a vector before rejecting a bad DCB",
     '    if (result)\n'
     '        return result;\n'
     '    fifo',
     '    if (result && 0)\n'
     '        return result;\n'
     '    fifo'),
    ("collapse invalid ID to hardware error",
     '        return RDCU_CQ_IE_BADID;\n    }\n    result = ops == &comd_usb',
     '        return RDCU_CQ_IE_HARDWARE;\n    }\n    result = ops == &comd_usb'),
    ("turn double open into hardware error",
     'if (p->open)\n        return RDCU_CQ_IE_OPEN;',
     'if (p->open)\n        return RDCU_CQ_IE_HARDWARE;'),
    ("turn missing queues into hardware error",
     'if (!p->cq.rx || !p->cq.tx || !p->cq.rxsize || !p->cq.txsize)\n        return RDCU_CQ_IE_MEMORY;',
     'if (!p->cq.rx || !p->cq.tx || !p->cq.rxsize || !p->cq.txsize)\n        return RDCU_CQ_IE_HARDWARE;'),
    ("hide the byte-size answer",
     'result = rdcu_ur_dcbcheck(&p->ur, &d->settings);',
     'result = rdcu_ur_dcbcheck(&p->ur, &d->settings);\n'
     '    if (result == RDCU_CQ_IE_BYTESIZE)\n'
     '        result = RDCU_CQ_IE_DEFAULT;'),
    ("hide the baud-rate answer",
     'result = rdcu_ur_dcbcheck(&p->ur, &d->settings);',
     'result = rdcu_ur_dcbcheck(&p->ur, &d->settings);\n'
     '    if (result == RDCU_CQ_IE_BAUDRATE)\n'
     '        result = RDCU_CQ_IE_DEFAULT;'),
    ("hide the framing answer",
     'result = rdcu_ur_dcbcheck(&p->ur, &d->settings);',
     'result = rdcu_ur_dcbcheck(&p->ur, &d->settings);\n'
     '    if (result == RDCU_CQ_IE_DEFAULT)\n'
     '        result = RDCU_CQ_IE_HARDWARE;'),
    ("skip applying setcom to the UART",
     'return rdcu_ur_setdcb(&p->ur, dcb, comd_now(d));',
     'return rdcu_cq_setdcb(&p->cq, dcb, comd_now(d), p->ur.win30);'),
    ("leave the old queues on an open port",
     '    result = rdcu_cq_setque(&p->cq, queues->rx',
     '    result = p->open ? 0 : rdcu_cq_setque(&p->cq, queues->rx'),
    ("replace queues with interrupts enabled",
     '    else\n'
     '        result = rdcu_cq_setque(&p->cq, queues->rx, queues->rxsize,\n'
     '                               queues->tx, queues->txsize);',
     '    else {\n'
     '        if (ops == &comd_uart) comd_leave(d, flags);\n'
     '        result = rdcu_cq_setque(&p->cq, queues->rx, queues->rxsize,\n'
     '                               queues->tx, queues->txsize);\n'
     '        if (ops == &comd_uart) flags = comd_enter(d);\n'
     '    }'),
    ("collapse reccom no-data and error",
     'result = result == 1 ? d->byte : (result ? -1 : -2);',
     'result = result == 1 ? d->byte : (result ? -1 : -1);'),
    ("queue the wrong byte in sndcom",
     'result = rdcu_cq_tx(&p->cq, byte);',
     'result = rdcu_cq_tx(&p->cq, (unsigned char)(byte ^ 1));'),
    ("queue the immediate byte at the end",
     '    else\n        result = rdcu_cq_ctx(&p->cq, byte);',
     '    else\n        result = rdcu_cq_tx(&p->cq, byte);'),
    ("skip the physical transmitter when closing",
     '!pending && (!owned || rdcu_ur_tx_empty(&p->ur))',
     '!pending'),
    ("skip the DCB timeout at close",
     'if (!owned || !(flags & 0x200) || p->cq.timed ||',
     'if (!owned || !(flags & 0x200) ||'),
    ("do not restart the close timer on progress",
     '        if (pending < previous)\n            progressed = now;',
     '        if (pending < previous)\n            (void)now;'),
    ("stop waiting for a stalled shifter too soon",
     '#define COMD_STALLED_MS 30000UL', '#define COMD_STALLED_MS 1000UL'),
    ("leave a vector installed on close",
     'if (!quiet || (p->hooked && !comd_vector(d, p, 0, 0))) {',
     'if (!quiet) {'),
    ("forget to unregister the first port on a shared IRQ",
     'if (!quiet || (p->hooked && !comd_vector(d, p, 0, 0))) {',
     'if (!quiet || (p->hooked &&\n'
     '        !(p == &d->uart[0] && p->ur.irq == 4 && d->uart[2].open &&\n'
     '          d->uart[2].hooked && d->uart[2].ur.irq == 4) &&\n'
     '        !comd_vector(d, p, 0, 0))) {'),
    ("drop port ownership on a rejected close",
     '        p->closing = 0;\n        comd_leave(d, flags);',
     '        p->open = p->closing = 0;\n        comd_leave(d, flags);'),
    ("restore registers on a DOS-owned suspended port",
     '    if (owned)\n'
     '        rdcu_ur_close_drop',
     '    if (owned || p->ur.opened)\n'
     '        rdcu_ur_close_drop'),
    ("retain USER buffers after close",
     '    rdcu_cq_init(&p->cq);\n    comd_dcb(&p->cq.dcb, &d->settings, d->settings.Id);',
     '    comd_dcb(&p->cq.dcb, &d->settings, d->settings.Id);'),
    ("do not drop the handshake lines at close",
     '    if (owned)\n        rdcu_ur_close_drop(&p->ur);',
     '    if (owned)\n        rdcu_ur_close(&p->ur);'),
    ("leave errors pending after stacom",
     '    result = rdcu_cq_status(&p->cq, status ? &d->status : 0);',
     '    result = rdcu_cq_status(&p->cq, status ? &d->status : 0);\n'
     '    p->cq.err = result;'),
    ("return queue counts in the wrong fields",
     '    out->cbInQue = lpt ? 0 : in->cbInQue;',
     '    out->cbInQue = lpt ? 0 : in->cbOutQue;'),
    ("make both global query results counts",
     'return RDCU_COMD_LPT_LAST;', 'return RDCU_COMD_LPT_LAST + 1;'),
    ("report a COM count instead of maximum id",
     'COMD_USB_MAX_COM - 1 : RDCU_COMD_UARTS - 1;',
     'COMD_USB_MAX_COM : RDCU_COMD_UARTS;'),
    ("omit the IRQ word from GETBASEIRQ",
     'return ops == &comd_uart ? comd_baseirq(d, id) : 0;',
     'return ops == &comd_uart ? (unsigned short)comd_baseirq(d, id) : 0;'),
    ("return an IRQ for USB",
     'return ops == &comd_uart ? comd_baseirq(d, id) : 0;',
     'return ops == &comd_uart ? comd_baseirq(d, id) : 0x30000UL;'),
    ("turn RESETDEV into CLRRTS",
     'if (fcn == RDCU_COMD_RESETDEV)\n        return (int)p->cq.err;\n    return rdcu_ur_ext',
     'if (fcn == RDCU_COMD_RESETDEV)\n        fcn = RDCU_CQ_CLRRTS;\n    return rdcu_ur_ext'),
    ("flush the opposite queue",
     'int result = rdcu_cq_flush(&p->cq, queue);',
     'int result = rdcu_cq_flush(&p->cq, !queue);'),
    ("publish an empty event word",
     'p->events.word = (unsigned short)p->cq.evt;', 'p->events.word = 0;'),
    ("omit the modem status shadow",
     'p->events.modem = p->ur.modem;', 'p->events.modem = 0;'),
    ("return only cleared events",
     '        result = p->cq.evt;\n        (void)rdcu_cq_cevtget(&p->cq, mask);',
     '        result = rdcu_cq_cevtget(&p->cq, mask);'),
    ("ignore cevt's mask",
     'rdcu_cq_cevt(&p->cq, mask);', 'rdcu_cq_cevt(&p->cq, mask | 0xFFFFu);'),
    ("never set break", 'return comd_break(d, id, 1);', 'return comd_break(d, id, 0);'),
    ("never clear break", 'return comd_break(d, id, 0);', 'return comd_break(d, id, 1);'),
    ("return a stale DCB pointer",
     'struct rdcu_cq_dcb RDCU_CQ_FAR *rdcu_comd_getdcb(struct rdcu_comd *d, unsigned id)\n'
     '{\n'
     '    const struct comd_ops *ops = comd_kind(d, id);\n'
     '    struct rdcu_comd_port *p = ops ? ops->port(d, id) : 0;\n\n'
     '    if (!p)\n        return 0;\n    return &p->cq.dcb;',
     'struct rdcu_cq_dcb RDCU_CQ_FAR *rdcu_comd_getdcb(struct rdcu_comd *d, unsigned id)\n'
     '{\n'
     '    static struct rdcu_cq_dcb stale[RDCU_COMD_UARTS];\n'
     '    const struct comd_ops *ops = comd_kind(d, id);\n'
     '    struct rdcu_comd_port *p = ops ? ops->port(d, id) : 0;\n\n'
     '    if (!p)\n        return 0;\n'
     '    if (!stale[id].BaudRate)\n        stale[id] = p->cq.dcb;\n'
     '    return &stale[id];'),
    ("report the requested block length instead of bytes written",
     '    return done;\n}\n\nunsigned rdcu_comd_read',
     '    return count;\n}\n\nunsigned rdcu_comd_read'),
    ("return synthetic EOF from the block read",
     '    limit = p->cq.err && !p->usb_ended ? 0 : p->cq.rxcount;\n    if (limit > count)',
     '    limit = p->cq.err && !p->usb_ended ? 0 : p->cq.rxcount;\n'
     '    if (!limit && p->cq.eof && rdcu_cq_rec(&p->cq, &d->byte) == 1)\n'
     '        bytes[done++] = (char)d->byte;\n'
     '    if (limit > count)'),
    ("transfer a zero-length write through the UART",
     '    if (!count)\n'
     '        return 0;\n'
     '    ops = comd_kind(d, id);\n'
     '    flags = comd_enter(d);\n'
     '    p = comd_access(d, ops, id, flags);\n'
     '    if (!p)\n'
     '        return 0;\n'
     '    if (ops == &comd_usb) {\n'
     '        done = usb_transfer',
     '    ops = comd_kind(d, id);\n'
     '    flags = comd_enter(d);\n'
     '    p = comd_access(d, ops, id, flags);\n'
     '    if (!p)\n'
     '        return 0;\n'
     '    if (ops == &comd_usb) {\n'
     '        done = usb_transfer'),
    ("post to the wrong window", 'p->window = window;', 'p->window = window ? id : 0;'),
    ("deliver notification before restoring interrupt state",
     '    cause |= comd_collect(d, p);\n    comd_leave(d, flags);\n    if (cause) {',
     '    cause |= comd_collect(d, p);\n'
     '    if (cause)\n        (void)d->host.notify(d->host.io.ctx, id, window, cause);\n'
     '    comd_leave(d, flags);\n    if (0) {'),
    ("ignore the UART timer",
     '            rdcu_ur_tick(&p->ur, comd_now(d));\n            comd_events(p);',
     '            (void)p;'),
    ("choose the real vector path in standard mode",
     'd->host.mode == RDCU_COMD_STANDARD, &p->ur',
     'd->host.mode == RDCU_COMD_REAL, &p->ur'),
    ("let real-mode suspend detach a port",
     '    lpt_retire(d);\n    if (d->host.mode == RDCU_COMD_STANDARD) {',
     '    lpt_retire(d);\n    if (1) {'),
    ("remove a vector without gating its UART",
     '    rdcu_ur_pause(&p->ur, drop);',
     '    (void)drop;'),
    ("keep the vector at suspend",
     '            if (result && comd_vector(d, p, 0, 0)) {',
     '            if (result) {'),
    ("forget to temporarily turn off the DOS IER during retake",
     '            p->dos_ier = rdcu_ur_swap_ier(&p->ur, 0);',
     '            p->dos_ier = 0;'),
    ("skip the restore of UART registers after retaking its vector",
     '            rdcu_ur_resume(&p->ur, comd_now(d));',
     '            (void)p;'),
    ("drop the suspend-gap overrun",
     '                rdcu_cq_rx_status(&p->cq, RDCU_CQ_CE_OVERRUN);',
     '                rdcu_cq_rx_status(&p->cq, 0);'),
    ("forget to roll back vectors on a failed reactivation",
     '    (void)comd_rollback_retake(d);',
     '    if (0) (void)comd_rollback_retake(d);'),
    ("treat a named but absent USB port as unknown",
     '    if (d->host.usb_id && d->host.usb_id(d->host.io.ctx, id))\n        return &comd_usb;',
     '    if (d->host.usb_id && d->host.usb_id(d->host.io.ctx, id))\n        return 0;'),
    ("treat LPT1 as outside the printer range",
     'return id <= RDCU_COMD_LPT_LAST ? &comd_lpt : 0;',
     'return id == RDCU_COMD_LPT_LAST ? &comd_lpt : 0;'),
    ("allow UARTs to take assigned low USB numbers",
     'if (d->host.usb_id && d->host.usb_id(d->host.io.ctx, id))',
     'if (id >= RDCU_COMD_UARTS && d->host.usb_id && d->host.usb_id(d->host.io.ctx, id))'),
    ("ignore the host line decision",
     '    if (!d->host.line_ok)\n        return 1;',
     '    if (1)\n        return 1;'),
    ("defer the unmasked IRQ check until after the probe",
     '    if (line_unmasked) {\n'
     '        comd_leave(d, flags);\n'
     '        if (!comd_line_ok(d, p->ur.irq))\n'
     '            return RDCU_CQ_IE_HARDWARE;\n'
     '        flags = comd_enter(d);\n'
     '    }\n',
     '    line_unmasked = 0;\n'),
    ("restore the probe mask before vector installation",
     '    probe_mask = uart_probe(&p->ur, pic, bit);\n    comd_leave(d, flags);',
     '    probe_mask = uart_probe(&p->ur, pic, bit);\n'
     '    if (probe_mask >= 0) p->ur.io.outb(p->ur.io.ctx, pic, (unsigned char)probe_mask);\n'
     '    comd_leave(d, flags);'),
    ("release the successful probe mask after restoring IF",
     '    p->ur.io.outb(p->ur.io.ctx, pic, mask);\n    if (!result) {',
     '    if (result) {\n'
     '        comd_leave(d, flags);\n'
     '        flags = comd_enter(d);\n'
     '    }\n'
     '    p->ur.io.outb(p->ur.io.ctx, pic, mask);\n    if (!result) {'),
    ("read the master PIC mask when checking for an unmasked IRQ",
     '    pic = p->ur.irq < 8 ? 0x21 : 0xA1;',
     '    pic = 0x21;'),
    ("ignore the host line decision on reactivate",
     '    if (!comd_line_ok(d, p->ur.irq) || !comd_vector(d, p, 1, 0)) {',
     '    if (!comd_vector(d, p, 1, 0)) {'),
    ("ignore a pending OUT2 edge",
     '    while (comd_pending(d, p->ur.irq)) {', '    while (0 && comd_pending(d, p->ur.irq)) {'),
    ("skip suspend hardware TX drain",
     '                !rdcu_ur_tx_empty(&d->uart[i].ur))',
     '                !rdcu_ur_tx_empty(&d->uart[i].ur) && 0)'),
    ("forget a live slot on failed open rollback",
     '    if (result && comd_vector(d, p, 0, 0)) {\n        flags =',
     '    if (result && (comd_vector(d, p, 0, 0) || 1)) {\n        flags ='),
    ("forget a live slot on failed retake rollback",
     'if (p->retaken && comd_vector(d, p, 0, 0)) {',
     'if (p->retaken && (comd_vector(d, p, 0, 0) || 1)) {'),
    ("queue ordinary input during close",
     '    p->cq.discard_rx = 1;', '    p->cq.discard_rx = 0;'),
    ("exclude interrupts for a full block write",
     'stop = limit - done > COMD_CHUNK ? done + COMD_CHUNK : limit;', 'stop = limit;'),
    ("exclude interrupts for a full block read",
     'chunk = limit - done > COMD_CHUNK ? COMD_CHUNK : limit - done;', 'chunk = limit - done;'),
    ("abort reactivation on a retained slot",
     '        if (p->open && !p->hooked && !p->usb_opened) {',
     '        if (p->retaken) return 0;\n        if (p->open && !p->hooked && !p->usb_opened) {'),
    ("refuse a repeated suspend without retrying rollback",
     '        retakes_released = comd_rollback_retake(d);',
     '        retakes_released = 0;'),
    ("skip still-active UARTs on suspend retry",
     '        retakes_released = comd_rollback_retake(d);',
     '        return comd_rollback_retake(d);'),
    ("ignore the error pending at block read entry",
     '    limit = p->cq.err && !p->usb_ended ? 0 : p->cq.rxcount;',
     '    limit = p->cq.rxcount;'),
    ("stop a block read on an error between chunks",
     'copied = rdcu_cq_read_queued(&p->cq, bytes + done, chunk);',
     'copied = p->cq.err ? 0 : rdcu_cq_read_queued(&p->cq, bytes + done, chunk);'),
    ("restart the suspend deadline after TX drain",
     '    for (i = 0; result && i < RDCU_COMD_UARTS; i++) {',
     '    started = comd_now(d);\n    for (i = 0; result && i < RDCU_COMD_UARTS; i++) {'),
    ("restart the suspend deadline on each handoff",
     'result = uart_gate(d, p, 0, flags, started);',
     'result = uart_gate(d, p, 0, flags, ((void)started, comd_now(d)));'),
    ("restart the close deadline at IRQ handoff",
     'result ? now - COMD_STALLED_MS : progressed',
     'comd_now(d)'),
    ("skip the final transmit progress before IRQ handoff",
     '        if (pending < previous)\n'
     '            progressed = now;\n'
     '        previous = pending;\n'
     '        if (!pending && (!owned || rdcu_ur_tx_empty(&p->ur)))\n'
     '            break;',
     '        if (!pending && (!owned || rdcu_ur_tx_empty(&p->ur)))\n'
     '            break;\n'
     '        if (pending < previous)\n'
     '            progressed = now;\n'
     '        previous = pending;'),

    ("return only TXFULL on a full queue",
     '    if (result)\n        result = (int)p->cq.err;\n    ops->kick',
     '    ops->kick'),
    ("post a notification directly from the timer",
     '            comd_events(p);\n        }\n        comd_leave(d, flags);\n    }\n}',
     '            comd_finish(d, p, id, flags, 0);\n        } else {\n            comd_leave(d, flags);\n        }\n    }\n}'),
    ("skip unload vector restoration",
     '    d->host.detach_uarts(d->host.io.ctx);',
     '    (void)d->host.detach_uarts;'),
    ("leave live UARTs enabled while detaching",
     '        if (p->open && p->hooked && !p->paused)\n            rdcu_ur_pause(&p->ur, 1);',
     '        if (p->open && p->hooked && !p->paused)\n            (void)p;'),
    ("leave the quiet retake DOS IER disabled",
     '        if (p->retaken)\n            (void)rdcu_ur_swap_ier(&p->ur, p->dos_ier);\n        else if (p->hooked)',
     '        if (p->retaken)\n            (void)p;\n        else if (p->hooked)'),
    ("leave the notification window registered at unload",
     '        p->window = 0;\n        if (p->open',
     '        if (p->open'),

    ("lose a pending transmit cause at byte enqueue",
     '    cause = comd_collect(d, p);\n    result = rdcu_cq_tx',
     '    cause = 0;\n    result = rdcu_cq_tx'),
    ("lose a pending receive cause at byte read",
     '    cause = comd_collect(d, p);\n    if (p->usb_ended)',
     '    cause = 0;\n    if (p->usb_ended)'),
    ("drop new causes when a task already collected one",
     '    cause |= comd_collect(d, p);\n    comd_leave(d, flags);',
     '    cause |= cause ? 0 : comd_collect(d, p);\n    comd_leave(d, flags);'),
    ("post a cause without consuming it",
     '    cause |= comd_collect(d, p);\n    comd_leave(d, flags);',
     '    cause |= comd_collect(d, p);\n'
     '    p->cq.due |= (unsigned char)cause;\n    comd_leave(d, flags);'),
    ("freeze modem timeout comparisons on close",
     '            rdcu_ur_tick(&p->ur, now);',
     '            rdcu_ur_tick(&p->ur, progressed);'),
    ("ignore BIOS midnight rollover",
     '        elapsed = COMD_BIOS_DAY_TICKS - last + tick;',
     '        elapsed = 0;'),
    ("count a backward clock correction as midnight",
     '        return 0;  /* The caller rebases without advancing deadlines. */',
     '        elapsed = COMD_BIOS_DAY_TICKS - last + tick;'),
    ("skip restoring receive flow on rejected close",
     '            rdcu_cq_rx_restore(&p->cq, &d->receive_flow);',
     '            (void)d;'),
    ("forget the corrected BIOS tick",
     '    clock->tick = tick;',
     '    if (tick >= clock->tick || elapsed)\n        clock->tick = tick;'),
    ("flush receive before handing off the IRQ on close",
     '    previous = (unsigned long)p->cq.txcount + (p->cq.txim != 0) + (p->cq.flow != 0);\n'
     '    for (;;)',
     '    previous = (unsigned long)p->cq.txcount + (p->cq.txim != 0) + (p->cq.flow != 0);\n'
     '    (void)rdcu_cq_flush(&p->cq, 1);\n'
     '    for (;;)'),
    ("record a Windows 3.0 rate by Windows 3.1's limits at open",
     "    (void)rdcu_cq_setdcb(&p->cq, &d->usb.settings, comd_now(d), !d->host.win31);\n    p->cq.txim",
     "    (void)rdcu_cq_setdcb(&p->cq, &d->usb.settings, comd_now(d), 0);\n    p->cq.txim"),
    ("record a Windows 3.0 rate by Windows 3.1's limits at SetCommState",
     "comd_now(d), !d->host.win31);\n        p->cq.dtr", "comd_now(d), 0);\n        p->cq.dtr"),
    ("skip collecting the cause between block write chunks",
     '            cause |= comd_collect(d, p);\n        }\n    }\n    if (done < count && !p->printer_failed &&',
     '        }\n    }\n    if (done < count && !p->printer_failed &&'),
    ("skip collecting the cause between block read chunks",
     '            cause |= comd_collect(d, p);\n        }\n    }\n    ops->kick',
     '        }\n    }\n    ops->kick'),

]

OPEN_READY = (
    '        if (staged && x->settings_applied == published &&\n'
    '            x->tx_purge_applied == tx && x->rx_purge_applied == rx &&\n'
    '            (x->gates & RDCU_SERXFER_GATE_INITIAL_RELEASED))'
)
CONTROL_DONE = '            done = staged && published == x->settings_applied;'
OPEN_LIMIT = '        if (!usb_before(d, start, COMD_USB_OPEN_MS))\n            return usb_init_refusal(d, ended, \'O\');'
OPEN_RATE = '        result = rdcu_cq_dcbcheck(&d->usb.settings, !d->host.win31);'
SETCOM_RATE = ('    int result = rdcu_cq_dcbcheck(dcb, !d->host.win31);\n\n'
               '    if (result)\n        return result;')
TIMER = '    comd_uart.timer(d);\n    if (comd_usb.timer)'

USB_ALTERATIONS = [
    ("skip USB settings acknowledgement", OPEN_READY,
     OPEN_READY.replace('x->settings_applied == published &&', ''),
     "open awaits the applied settings count"),
    ("skip USB TX purge acknowledgement", OPEN_READY,
     OPEN_READY.replace('x->tx_purge_applied == tx && ', ''),
     "open awaits the applied TX purge count"),
    ("skip USB RX purge acknowledgement", OPEN_READY,
     OPEN_READY.replace(' && x->rx_purge_applied == rx', ''),
     "open awaits the applied RX purge count"),
    ("skip USB initial gate acknowledgement", OPEN_READY,
     OPEN_READY.replace(' &&\n            (x->gates & RDCU_SERXFER_GATE_INITIAL_RELEASED)', ''),
     "open awaits the released initial gates"),
    ("reject a BIOS midnight interval outside 32 ticks",
     '             COMD_BIOS_DAY_TICKS - last + tick <= COMD_BIOS_WRAP_TICKS)',
     '             last >= COMD_BIOS_DAY_TICKS - 32 && tick < 32)',
     "late BIOS midnight acknowledgement expires open"),
    ("truncate the BIOS rollover interval to 64 ticks",
     '             COMD_BIOS_DAY_TICKS - last + tick <= COMD_BIOS_WRAP_TICKS)',
     '             COMD_BIOS_DAY_TICKS - last + tick <= 64)',
     "long BIOS midnight call expires open"),
    ("expire open early at BIOS midnight",
     '        elapsed = COMD_BIOS_DAY_TICKS - last + tick;',
     '        elapsed = COMD_BIOS_WRAP_TICKS;',
     "timely BIOS midnight acknowledgement opens"),
    ("ignore the open deadline after millisecond wrap", OPEN_LIMIT,
     OPEN_LIMIT.replace('if (!usb_before', 'if (usb_time(d) >= start && !usb_before'),
     "late millisecond wrap acknowledgement expires open"),
    ("expire open early at millisecond wrap", OPEN_LIMIT,
     OPEN_LIMIT.replace('if (!usb_before', 'if (usb_time(d) < start || !usb_before'),
     "timely millisecond wrap acknowledgement opens"),
    ("refuse XonLim above the USER capacity on open", OPEN_RATE,
     OPEN_RATE + '\n        if (!result && d->usb.settings.XonLim > p->cq.rxsize)\n'
     '            result = RDCU_CQ_IE_DEFAULT;',
     "1/1 USB queues open with limits above the capacity and close"),
    ("refuse XoffLim above the USER capacity on open", OPEN_RATE,
     OPEN_RATE + '\n        if (!result && d->usb.settings.XoffLim > p->cq.rxsize)\n'
     '            result = RDCU_CQ_IE_DEFAULT;',
     "1/1 USB queues open with limits above the capacity and close"),
    ("refuse XonLim above the USER capacity on SETCOM", SETCOM_RATE,
     SETCOM_RATE + '\n    if (dcb->XonLim > p->cq.rxsize)\n        return RDCU_CQ_IE_DEFAULT;',
     "SETCOM sends XonLim above replacement capacity unchanged"),
    ("refuse XoffLim above the USER capacity on SETCOM", SETCOM_RATE,
     SETCOM_RATE + '\n    if (dcb->XoffLim > p->cq.rxsize)\n        return RDCU_CQ_IE_DEFAULT;',
     "SETCOM sends XoffLim above replacement capacity unchanged"),
    ("refuse DCB watermarks at the USER capacity", SETCOM_RATE,
     SETCOM_RATE + '\n    if (dcb->XonLim >= p->cq.rxsize)\n        return RDCU_CQ_IE_DEFAULT;',
     "SETCOM preserves watermarks at the USER capacity on the wire"),
    ("use the Windows 3.1 rate rules for a Windows 3.0 USB open", OPEN_RATE,
     OPEN_RATE.replace('!d->host.win31', '0'),
     "Windows 3.0 refuses a CBR index before TAKE"),
    ("use the Windows 3.1 rate rules for Windows 3.0 USB SETCOM", SETCOM_RATE,
     SETCOM_RATE.replace('!d->host.win31', '0'),
     "Windows 3.0 SETCOM refuses 57600 before staging"),
    ("accept SETCOM publication without application", CONTROL_DONE,
     '            done = staged && (kind == USB_DCB || published == x->settings_applied);',
     "SETCOM waits for application without restaging and keeps break"),
    ("accept SETXOFF publication without application", CONTROL_DONE,
     '            done = staged && ((kind == USB_MANUAL && arg == RDCU_CQ_SETXOFF) ||\n'
     '                              published == x->settings_applied);',
     "SETXOFF waits for application without restaging and keeps break"),
    ("accept SETDTR publication without application", CONTROL_DONE,
     '            done = staged && ((kind == USB_MANUAL && arg == RDCU_CQ_SETDTR) ||\n'
     '                              published == x->settings_applied);',
     "SETDTR waits for application without restaging and keeps break"),
    ("accept SETBREAK publication without application", CONTROL_DONE,
     '            done = staged && ((kind == USB_BREAK && on) || published == x->settings_applied);',
     "set break waits for application with the break bit set"),
    ("accept CLRBREAK publication without application", CONTROL_DONE,
     '            done = staged && ((kind == USB_BREAK && !on) || published == x->settings_applied);',
     "clear break waits for application with the break bit clear"),
    ("touch live USB staging from the timer", TIMER,
     TIMER.replace('    if (comd_usb.timer)',
                   '    if (d->uart[0].usb_opened && !d->usb.busy)\n'
                   '        (void)d->host.usb_memory(d->host.io.ctx,\n'
                   '                    d->usb.selector ? d->usb.selector : d->usb.segment);\n'
                   '    if (comd_usb.timer)'),
     "timer leaves the live USB transport, frame and selector alone"),
    ("touch the live selector from the timer", TIMER,
     TIMER.replace('    if (comd_usb.timer)',
                   '    if (d->uart[0].usb_opened && !d->usb.busy && d->usb.selector)\n'
                   '        (void)d->host.usb_descriptor(d->host.io.ctx, 2,\n'
                   '                                    (unsigned)(d->usb.installation >> 16), 0);\n'
                   '    if (comd_usb.timer)'),
     "timer leaves the live USB transport, frame and selector alone"),
    ("reuse the reserved XFER frame in the timer", TIMER,
     TIMER.replace('    if (comd_usb.timer)',
                   '    if (d->uart[0].usb_opened && d->usb.busy)\n'
                   '        (void)comd_usb_regs(d, 0);\n    if (comd_usb.timer)'),
     "timer leaves the reserved USB transport, frame and selector alone"),
    ("discard the short TAKE token",
     'p->usb_token = token ? token : ended;', 'p->usb_token = ended;',
     "short committed TAKE releases its attested token"),
    ("trust a TAKE token despite contradictory status",
     'req[RDCU_REQ_STATUS + 1] || req[RDCU_REQ_RETLEN + 1] ||',
     'req[RDCU_REQ_RETLEN + 1] ||',
     "untrusted fresh TAKE defers to resident session end or expiry"),
    ("trust a TAKE token past the reported identity length",
     '        req[RDCU_REQ_RETLEN] <= RDCU_SERXFER_LIFECYCLE ||\n', '',
     "TAKE shorter than its identity cannot attest ownership"),
    ("trust an AX-only TAKE token",
     'unsigned long token = status == COMD_USB_INVALID ? usb_short_take_token(d, x) : 0;',
     'unsigned long token = status == COMD_USB_REFUSED ? x->out_token : usb_short_take_token(d, x);',
     "AX-only fresh TAKE cannot attest ownership"),
    ("discard the conditional TAKE request token on a malformed result",
     'p->usb_token = token ? token : ended;', 'p->usb_token = token;',
     "untrusted conditional TAKE cleans up only the request token"),
    ("discard the conditional TAKE request token on a generation mismatch",
     "        p->usb_token = ended;\n        return usb_init_refusal(d, ended, 'J');",
     "        return usb_init_refusal(d, ended, 'J');",
     "TAKE with mismatched generation cleans up only the request token"),
]

USB_ALTERATIONS += [
    ("replay the accepted TX prefix",
     '        if (taken)\n            rdcu_cq_tx_commit(q, taken);',
     '        if (taken) {\n            pos = q->txget;\n            rdcu_cq_tx_commit(q, taken);\n            q->txget = pos;\n        }',
     "the next XFER starts after the accepted prefix"),
    ("commit queue counts before the DOS call consumes the bytes",
     '    status = usb_exchange(d, x);\n    (void)comd_enter(d);\n'
     '    if (usb_reply_matches(status, x, p->usb_token, tx_count, room))',
     '    if (q->txcount)\n        q->txcount--;\n'
     '    status = usb_exchange(d, x);\n    (void)comd_enter(d);\n'
     '    if (usb_reply_matches(status, x, p->usb_token, tx_count, room))',
     "only returned TX counts commit after the unlocked call"),
    ("lose the immediate byte on partial TX",
     '        if (taken && pending) {\n            q->txim = 0;',
     '        if (pending)\n            q->txim = 0;\n'
     '        if (taken && pending) {\n            q->txim = 0;',
     "zero acceptance retains the priority byte and queues the new bytes"),
    ("drop the associated RX status",
     'rdcu_cq_rx_pair(q, rx[0], rx[1]);',
     'rdcu_cq_rx_pair(q, rx[0], 0);',
     "RX attribution replaces parity data without replaying the line event"),
    ("latch an error a second time after STATUS clears it",
     '        if ((events & mask) &&\n'
     '            (!(p->usb_seen & mask) || p->usb_channels[i] != channels[i]))',
     '        if (events & mask)',
     "a STATUS reread cannot latch a cleared error twice"),
    ("accept a different serial with the same generation",
     ' && x->out_token == token', '',
     "a foreign reply cannot commit counts"),
    ("omit the movement generation check",
     '           x->generation == (unsigned char)token &&\n', '',
     "a wrong generation cannot commit counts"),
    ("omit the RX movement bound",
     ' && x->rx_returned <= rx', '',
     "RX beyond the reserved room commits neither count"),
    ("omit the TX movement bound",
     '           x->tx_taken <= tx && x->rx_returned <= rx;', '           x->rx_returned <= rx;',
     "TX beyond the offer commits neither count"),
    ("keep the session live after ambiguous movement",
     '    } else if (status != COMD_USB_REFUSED || !d->usb.ax_busy) {',
     '    } else if (usb_reply_ended(status, x)) {',
     "ambiguous movement retires the session after DOS committed"),
    ("zero the initialization channel baseline",
     'p->usb_channels[i] = channels[i];\n    if ((x->gates',
     'p->usb_channels[i] = 0;\n    if ((x->gates',
     "initialization acknowledges only received channels after latching events"),
    ("skip initialization snapshots",
     '            usb_snapshot(p, x, comd_now(d));\n            comd_leave(d, held);\n        }\n        if (staged && x->settings_applied == published',
     '            comd_leave(d, held);\n        }\n        if (staged && x->settings_applied == published',
     "initialization acknowledges only received channels after latching events"),
    ("abandon a purge on BUSY after acceptance",
     'if (kind == USB_FLUSH && status == COMD_USB_REFUSED && d->usb.ax_busy)',
     'if (kind == USB_FLUSH && !staged && status == COMD_USB_REFUSED && d->usb.ax_busy)',
     "purge retries BUSY before and after acceptance without resubmission"),
    ("resubmit a purge after accepting it",
     '            wire |= purge_flag;\n        }',
     '        }\n        wire |= purge_flag;',
     "purge retries BUSY before and after acceptance without resubmission"),
    ("hide an accepted purge behind a settings failure",
     '        if (p->usb_break_pending && x->settings_applied == p->usb_break_count) {\n'
     '            p->usb_break_applied = p->cq.brk;',
     '        if (x->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED)\n            break;\n'
     '        if (p->usb_break_pending && x->settings_applied == p->usb_break_count) {\n'
     '            p->usb_break_applied = p->cq.brk;',
     "settings failure cannot hide a committed purge and its applied count"),
    ("honor a settings failure gate before its snapshot completes",
     '        if (p->usb_break_pending && x->settings_applied == p->usb_break_count) {\n'
     '            p->usb_break_applied = p->cq.brk;',
     '        if (kind != USB_FLUSH && (x->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED))\n'
     '            break;\n'
     '        if (p->usb_break_pending && x->settings_applied == p->usb_break_count) {\n'
     '            p->usb_break_applied = p->cq.brk;',
     "the gate left by the refusal does not refuse the next settings"),
    ("ignore the settings failure gate",
     '            failed = done && (x->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED);',
     '            failed = 0;',
     "the device's refusal fails SETCOM and keeps the staged DCB"),
    ("treat either accepted purge as acknowledgement of TX",
     'if (!staged && (x->gates & purge_gate))',
     'if (!staged && (x->gates & (purge_gate | RDCU_SERXFER_GATE_RX_PURGED)))',
     "TX purge commits only its own accepted boundary, awaits its applied count and keeps the immediate byte"),
    ("treat either accepted purge as acknowledgement of RX",
     'if (!staged && (x->gates & purge_gate))',
     'if (!staged && (x->gates & (purge_gate | RDCU_SERXFER_GATE_TX_PURGED)))',
     "RX purge commits only its own accepted boundary and awaits its applied count"),
    ("leave USER TX queued after ABSENT",
     '    } else if (usb_reply_ended(status, x))\n        usb_observe_end(p, status);\n'
     '    d->usb.busy = 0;\n    return empty;',
     '    } else if (status == RDCU_E_NODEV) {\n'
     '        p->usb_ended = COMD_USB_FAILED;\n        p->cq.err |= RDCU_CQ_CE_MODE;\n'
     '    } else if (usb_reply_ended(status, x))\n        usb_observe_end(p, status);\n'
     '    d->usb.busy = 0;\n    return empty;',
     "ABSENT clears USER output and retains USER input"),
]

for state, on in (("clear", "!on"), ("set", "on")):
    for reason, lost in (("timeout", "status == RDCU_E_OK"),
                         ("failed acknowledgement", "status != RDCU_E_OK")):
        USB_ALTERATIONS.append((
            "return early on retried " + state + " break after " + reason,
            '        p->usb_break_pending = !done;',
            '        p->usb_break_pending = !done;\n'
            '        if (' + on + ' && (' + lost + ')) {\n'
            '            p->usb_break_pending = 0;\n'
            '            p->usb_break_applied = (unsigned char)on;\n'
            '        }',
            "retried " + state + " break waits after " + reason,
        ))

for name, before, after, expected in USB_ALTERATIONS:
    ALTERATIONS.append((name, before, after))


# Exercise each line or flow-control action as a separate altered copy.
for function in ("SETXOFF", "SETXON", "SETRTS", "CLRRTS", "SETDTR", "CLRDTR"):
    ALTERATIONS.append((
        "ignore " + function,
        "    return rdcu_ur_ext(&p->ur, fcn, comd_now(d));",
        "    if (fcn == RDCU_CQ_" + function + ")\n"
        "        return 0;\n"
        "    return rdcu_ur_ext(&p->ur, fcn, comd_now(d));",
    ))


QUEUE_ALTERATIONS = [
    ("skip releasing receive flow before close drains",
     '    saved->xoff_char = cq->xoff_char;\n    rdcu_cq_rx_release(cq);',
     '    saved->xoff_char = cq->xoff_char;\n    if (0) rdcu_cq_rx_release(cq);'),
    ("leave the unsent close XON queued at rollback",
     '        if (cq->flow == RDCU_CQ_FLOW_XON) {\n            cq->flow = 0;',
     '        if (cq->flow == RDCU_CQ_FLOW_XON) {\n            (void)cq;'),
    ("lose a still-queued XOFF at close",
     '    saved->xoff_char = cq->xoff_char;',
     '    saved->xoff_char = cq->flow == RDCU_CQ_FLOW_XOFF ? 0 : cq->xoff_char;'),
    ("resend XOFF from the changed DCB at rollback",
     '            cq->flowc = cq->xoff_byte;',
     '            cq->flowc = (unsigned char)cq->dcb.XoffChar;'),
]

UART_ALTERATIONS = [
    ("lose the original MCR when restoring OUT2 after probe",
     '    if (mcr & UR_MCR_OUT2)\n        ur_out(ur, UR_MCR, mcr);',
     '    if (mcr & UR_MCR_OUT2)\n        ur_out(ur, UR_MCR, UR_MCR_OUT2);'),
    ("restore OUT2 with the drain MCR",
     '    ur->mcr = ur_queue_mcr(ur);\n    ur_out(ur, UR_MCR, ur->mcr);',
     '    ur_out(ur, UR_MCR, ur->mcr);'),
    ("restore OUT2 with stale DTR",
     '    ur->mcr = ur_queue_mcr(ur);\n    ur_out(ur, UR_MCR, ur->mcr);',
     '    ur->mcr = (unsigned char)((ur_queue_mcr(ur) & ~UR_MCR_DTR) |\n'
     '                             (ur->mcr & UR_MCR_DTR));\n'
     '    ur_out(ur, UR_MCR, ur->mcr);'),
]

REQUIRED_FAILURES = {
    'omit release on failed USB open': 'failed open releases its acquired token',
    'skip USB open expiry': 'open expires at two seconds',
    'omit the USB root PSP': 'fresh take supplies the Windows root PSP',
    'do not wrap the USB caller count': 'caller settings count wraps modulo 65536',
    'treat AX-only XFER BUSY as success': 'AX-only BUSY fails open and uses token-only cleanup',
    'hold the queue lock across USB open XFER': 'XFER runs with the queue lock released, including a refused call',
    'map the USB stop code from parity': 'USB DCB fields map to the wire',
    'accept an older API for USB discovery': 'API 0.8 cannot discover staging',
    'accept zero staging': 'zero staging segment prevents PORTS',
    'omit the PORTS row bound': 'PORTS parser read past the protected row boundary',
    'accept a stopped installation as serving': 'stopped installation cannot access staging',
    'forget known USB precedence after a PORTS failure': 'AX-only BUSY retains the known USB assignment',
    'ignore the high PORTS status byte': 'PORTS rejects high-byte-only request status',
    'keep old assignments when installation identity changes':
        'replaced list or installation clears old assignment and permits UART',
    'retain stale assignments after a validated PORTS reply':
        'replaced list or installation clears old assignment and permits UART',
    'map a 64 KiB selector': 'selector limit is exactly 0FFFh',
    'retain the selector after a failed first USB open': 'failed first USB open frees its selector',
    'reuse a selector after an installation change': 'installation change invalidates the cached mapping',
    'match the COM number to the row index': 'assigned empty COM1 uses the row index for USB',
    'reject a wide USER ID instead of using its low byte':
        'closed ports have distinct resident event blocks',
    'mask negative USER IDs down to a byte':
        'negative and invalid low-byte IDs remain invalid',
    'hide the resident event block after close':
        'stale ID returns the resident event word',
    'alias Win16 negative IDs through FFFFh':
        'Win16 negative event ID does not alias closed COM1',
    'alias Win16 negative IDs through 80FFh':
        'Win16 negative escape ID does not alias closed COM1',
    'answer only a closed UART record as a closed port':
        'a closed USB mapping of COM1 answers from the same COM1 record',
    'answer COM5 as a closed record':
        'cevt absent USB',
    'report an invalid closed status with a COMSTAT':
        'closed status with a COMSTAT answers from the record as $STACOM does',
    'force the closed modem shadow to B0h':
        'stale ID returns the last modem status',
    'clear the closed event word':
        'stale ID returns the resident event word',
    'mark the UART closed before taking the event snapshot':
        'closed event block retains TXEMPTY from the close drain',
    'overwrite the resident event block while closed':
        'setque preserves the closed event word and modem status',
    'start the closed Windows 3.1 escape gate at 7':
        'closed Windows 3.1 UART returns zero for escapes outside 8 through 11',
    'drop the lower bound of the closed Windows 3.1 escape gate':
        'closed Windows 3.1 UART returns zero for escapes outside 8 through 11',
    'skip the closed flush shortcut on Windows 3.1':
        'closed Windows 3.1 UART returns zero for either flush',
    'zero the Windows 3.1 queries on an expired ID':
        'closed Windows 3.1 UART keeps escape queries on direct and aliased IDs',
    'clear the closed modem shadow':
        'closed ports have distinct resident event blocks',
    'report an invalid escape on an expired ID':
        'stale ID returns zero for every escape',
    'report an invalid status-only read on an expired ID':
        'stale ID status-only read returns zero',
    'lose the closed immediate slot':
        'a second stale immediate byte returns busy',
    'carry stale immediate output into a new open':
        'reopen discards stale immediate output and keeps the event address',
    'report invalid flush on an expired ID':
        'stale ID flush returns zero for every queue',
    'report invalid break on an expired ID':
        'stale ID break calls return zero',
    'skip the closed clear-break shortcut on Windows 3.1':
        'closed Windows 3.1 UART returns zero for clear-break',
    "defer the unmasked IRQ check until after the probe": "host refusal precedes the probe's OUT2 edge",
    "restore the probe mask before vector installation": "probe IRQ is still masked at IF restore before vector install",
    "release the successful probe mask after restoring IF": "first IF restore after install delivers the idle request to the installed vector",
    "read the master PIC mask when checking for an unmasked IRQ": "host refusal on IRQ 10 precedes the probe's OUT2 edge",
    "ignore the host line decision on reactivate": "host refusal on reactivate leaves the UART suspended and restores DOS IER",
    "lose the original MCR when restoring OUT2 after probe": "idle probe gates OUT2 while masked and restores the original MCR",
    "leave the unsent close XON queued at rollback": "CTS recovery sends no close-generated XON before the read",
    "resend XOFF from the changed DCB at rollback": "rollback resends the original XOFF after the close XON",
    "lose a still-queued XOFF at close": "CTS recovery sends the original queued XOFF after rejected close",
    "restore OUT2 with the drain MCR": "rejected close raises OUT2 with DTR and RTS low and IER disabled",
    "restore OUT2 with stale DTR": "rejected close raises OUT2 with DTR and RTS low and IER disabled",
    "lose a pending transmit cause at byte enqueue": "busy sndcom preserves the pending transmit cause",
    "lose a pending receive cause at byte read": "last-byte reccom preserves the pending receive cause",
    "drop new causes when a task already collected one": "reccom combines preserved and newly raised causes",
    "post a cause without consuming it": "notification is one shot until rearmed",
    "freeze modem timeout comparisons on close": "finite CTS timeout expires with the SYSTEM clock frozen",
    "ignore BIOS midnight rollover": "BIOS tick conversion advances across midnight",
    "count a backward clock correction as midnight": "backward BIOS clock correction does not expire an active CTS hold",
    "skip releasing receive flow before close drains": "successful close drains the owed XON before dropping OUT2",
    "skip restoring receive flow on rejected close": "rejected close restores software and DTR/RTS backpressure",
    "forget the corrected BIOS tick": "forward BIOS ticks resume from the corrected count",
    "flush receive before handing off the IRQ on close": "rejected close preserves input and pending receive cause",
    "record a Windows 3.0 rate by Windows 3.1's limits at open": "an open at Windows 3.0's lowest rate is in the DCB",
    "record a Windows 3.0 rate by Windows 3.1's limits at SetCommState": "a rate the device refuses is in the DCB, as any other",
    "skip collecting the cause between block write chunks": "block write preserves the transmit cause across chunks",
    "skip collecting the cause between block read chunks": "block read preserves the receive cause across chunks",
    "return only TXFULL on a full queue": "full sndcom returns accumulated errors",
    "post a notification directly from the timer": "timer keeps pending notification out of interrupt context",
    "skip unload vector restoration": "shutdown restores the shared vector and mask",
    "replace queues with interrupts enabled": "replacement queue receives the boundary IRQ",
    "leave live UARTs enabled while detaching": "exclusion balanced, PIC probe masked, vectors and notification in task context",
    "leave the quiet retake DOS IER disabled": "shutdown restores the quiet retake DOS IER",
    "leave the notification window registered at unload": "shutdown suppresses a pending notification",
    "return a stale DCB pointer": "getdcb reflects successful setcom",
    "forget to unregister the first port on a shared IRQ": "first close keeps shared vector",
    "abort reactivation on a retained slot": "failed retry releases the retained hook and restores DOS IER",
    "refuse a repeated suspend without retrying rollback": "repeated suspend releases the retained hook and restores DOS IER",
    "ignore the error pending at block read entry": "block read on pending error",
    "stop a block read on an error between chunks": "same-UART parity IRQ leaves the block read snapshot intact",
    "restart the suspend deadline after TX drain": "suspend shares the deadline across TX drain and both UART handoffs",
    "restart the suspend deadline on each handoff": "suspend shares the deadline across TX drain and both UART handoffs",
    "restart the close deadline at IRQ handoff": "close uses the expired TX deadline for IRQ handoff",
    "skip still-active UARTs on suspend retry": "suspend retries the live UART while its detached peer stays with DOS",
    "skip the final transmit progress before IRQ handoff": "final transmit progress renews the close IRQ deadline",
}


QUEUE_ALTERATIONS += [
    ("filter USB line parity through the DCB",
     'if (!cq->external_flow && !cq->dcb.fParity)', 'if (!cq->dcb.fParity)'),
    ("retain a zero USB parity substitute",
     '        if (cq->external_flow && b == 0 && cq->dcb.fNull)\n            return 0;\n', ''),
]

REQUIRED_FAILURES.update({
    "filter USB line parity through the DCB": "USB standalone parity is latched independently of fParity",
    "retain a zero USB parity substitute": "USB null filtering follows attributed parity substitution",
})
REQUIRED_FAILURES.update((name, expected) for name, _, _, expected in USB_ALTERATIONS)


TASK_ALTERATIONS = [
    ("spend the USB close call reserve",
     "!p->cq.timed && comd_now(d) - start < COMD_USB_OPEN_MS - COMD_USB_CALL_MS",
     "!p->cq.timed && comd_now(d) - start < COMD_USB_OPEN_MS",
     "rollover close releases before another drain call"),
    ("keep a registration lost during CHECK",
     "(!d->host.task_check(d->host.io.ctx, window, serial) ||\n"
     "         !rdcu_comd_task_live(d, window, serial))",
     "!d->host.task_check(d->host.io.ctx, window, serial)",
     "LOST during CHECK forces a fresh helper claim"),
    ("reserve the printer across the helper claim",
     "            comd_leave(d, flags);\n            service = comd_task_start(d);\n"
     "            flags = comd_enter(d);",
     "            lpt_reserve(d, p);\n            comd_leave(d, flags);\n"
     "            service = comd_task_start(d);\n            flags = comd_enter(d);\n"
     "            lpt_release(d, p);",
     "second printer opens while the first yields after its claim"),
    ("restart the turn budget for each printer",
     "        until = turn_start + COMD_LPT_TURN_MS;",
     "        until = comd_now(d) + COMD_LPT_TURN_MS;",
     "three ready printers share two BIOS ticks per helper turn"),
    ("start printer readiness at the shared turn start",
     "        since = comd_now(d);\n        if (rdcu_comd_printer_expired(since, until))",
     "        since = turn_start;\n        if (rdcu_comd_printer_expired(comd_now(d), until))",
     "each ready printer reports no CE_PTO after USB crosses a tick"),
    ("start the printer budget before USB service",
     "    if (mask >> COMD_USB_MAX_COM)\n        start = comd_now(d);\n    comd_leave(d, flags);",
     "    comd_leave(d, flags);",
     "each ready printer writes on the wake after USB crosses a tick"),
    ("omit printers from the shared wake",
     "                mask |= COMD_LPT_TASK_BIT(id);", "                mask |= 0;",
     "mixed service drains ready printer queues and leaves busy bytes for a later wake"),
    ("stop the helper while a printer is open",
     "            if (p->open && !p->printer_failed)\n                return;",
     "            (void)p;",
     "last USB close keeps the printer registration"),
    ("retire the helper during printer open",
     "    if (d->printer_opening)\n        return;\n",
     "",
     "an opening printer keeps the helper through the last USB close"),
    ("drop a printer kick with a pending USB wake",
     "        d->task_mask |= d->task_printer_kick;",
     "        (void)d;",
     "WriteComm adds both busy printers to the pending USB wake"),
    ("call the printer during SYSTEM service",
     "        comd_task_wake(d);\n    if (d->host.task_notify)",
     "        comd_task_wake(d);\n"
     "    if (d->host.task_printer)\n"
     "        (void)rdcu_comd_task_turn(d, d->task_window, d->task_serial, d->task_wake);\n"
     "    if (d->host.task_notify)",
     "SYSTEM timer never runs the printer BIOS"),
    ("run the exchange from the SYSTEM callback",
     "        comd_task_wake(d);\n    if (d->host.task_notify)",
     "        comd_task_wake(d);\n"
     "    (void)rdcu_comd_task_turn(d, d->task_window, d->task_serial, d->task_wake);\n"
     "    if (d->host.task_notify)",
     "SYSTEM timer never runs the USB exchange"),
    ("retain the latch after a failed wake post",
     "        (void)rdcu_comd_task_ack(d, window, serial, wake);",
     "        (void)wake;",
     "failed service post releases its wake latch"),
    ("leave replacement in the delayed wake",
     "        d->task_mask &= (unsigned)~(1u << id);",
     "        d->task_mask |= (unsigned)(1u << id);",
     "delayed service skips replaced USER queues"),
    ("always start at the first port",
     "    id = d->task_cursor;",
     "    id = 0;",
     "USB service rotates the first port on successive turns"),
    ("ignore resident output when arming the transmit trigger",
     "    tx_level = (unsigned long)q->txcount + q->txim + p->usb_remote_tx;",
     "    tx_level = (unsigned long)q->txcount + q->txim;",
     "USB transmit wait includes ring-only and in-flight bytes at the trigger"),
    ("narrow the remote transmit subtotal",
     "(unsigned long)x->tx_core + x->tx_inflight + x->tx_ring;",
     "(unsigned short)(x->tx_core + x->tx_inflight + x->tx_ring);",
     "remote transmit subtotal preserves the 16-bit carry"),
    ("stop after the first USB close",
     "        if (p->usb_opened || p->usb_token)\n            return;",
     "        (void)p;",
     "first opener exit leaves the other port's service registered"),
    ("accept a stale service in the driver",
     "if (!comd_task_pending(d, window, serial, wake) || d->task_running)",
     "if (!comd_task_pending(d, window, d->task_serial, wake) || d->task_running)",
     "stale service is refused by both helper and driver after reload"),
    ("accept a late wake number",
     "           d->task_wake == wake;",
     "           wake != 0;",
     "late wake cannot consume the successor's latch"),
    ("leave an unacknowledged wake latched forever",
     "d->task_posted && ++d->task_age >= RDCU_CSV_WAKE_AGE",
     "d->task_posted && !d->task_posted",
     "timer expires an unacknowledged wake with a fresh wake number"),
    ("refuse a competing opener",
     "        d->host.task_yield(d->host.io.ctx);",
     "        return 0;",
     "competing opener waits for the first claim beyond 32 yields"),
    ("ignore an unposted last-close STOP",
     "        stop == RDCU_CSV_STOP_CLOSE && d->host.task_retire)",
     "        stop == RDCU_CSV_STOP_NONE && d->host.task_retire)",
     "last close retires its matching claim when STOP cannot be queued"),
    ("use the synchronous last-close path during ordinary unload",
     "system_exit ? RDCU_CSV_STOP_NONE : RDCU_CSV_STOP_UNLOAD",
     "system_exit ? RDCU_CSV_STOP_NONE : RDCU_CSV_STOP_CLOSE",
     "WEP never calls synchronous stop and system exit skips USER"),
    ("notify USER during system exit",
     "system_exit ? RDCU_CSV_STOP_NONE : RDCU_CSV_STOP_UNLOAD",
     "system_exit ? RDCU_CSV_STOP_UNLOAD : RDCU_CSV_STOP_UNLOAD",
     "WEP never calls synchronous stop and system exit skips USER"),
    ("keep accepting printer output after endpoint loss",
     "p->printer_failed = 1;", "p->printer_failed = 0;",
     "all output entries refuse the failed printer without consuming queued data"),
]
ENDPOINT_ALTERATIONS = [
    ("exit the helper when timer creation fails",
     "    while (broker && !ending && get_message(",
     "    while (timer && broker && !ending && get_message(",
     "helper with no timer serves a wake and ends on true WM_ENDSESSION"),
    ("commit shutdown on the session query",
     "    case WM_QUERYENDSESSION:\n        return 1;",
     "    case WM_QUERYENDSESSION:\n        service_end(window);\n        return 1;",
     "a canceled end-session keeps the existing registration available"),
    ("accept a stale stop at the helper",
     "if (!id || id != posted)", "if (!id || (id != posted && !stop))",
     "stale stop cannot destroy the new registration"),
    ("drop the reference before service",
     "    if (!service_turn(window, module, id, wake, ref))\n"
     "        service_ack(window, module, id, wake);\n    free_module(ref);",
     "    free_module(ref);\n"
     "    if (!service_turn(window, module, id, wake, ref))\n"
     "        service_ack(window, module, id, wake);",
     "service runs with a transient module reference"),
    ("share the reference across nested dispatch",
     "    if (!service_turn(window, module, id, wake, ref))\n"
     "        service_ack(window, module, id, wake);\n    free_module(ref);",
     "    {\n        static HINSTANCE held;\n\n        held = ref;\n"
     "        if (!service_turn(window, module, id, wake, held))\n"
     "            service_ack(window, module, id, wake);\n"
     "        free_module(held);\n        held = 0;\n    }",
     "helper releases the acquired instance handle"),
    ("lose the acknowledgement for a failed acquisition",
     "    if (!ref) {\n        service_ack(window, module, id, wake);",
     "    if (!ref) {",
     "failed acquisition acknowledges a consumed wake"),
    ("lose the acknowledgement for a missing turn entry",
     "    if (!service_turn(window, module, id, wake, ref))\n        service_ack(window, module, id, wake);",
     "    (void)service_turn(window, module, id, wake, ref);",
     "missing turn acknowledges the consumed wake and frees its instance"),
    ("leave the driver registered on endpoint destruction",
     "        if (window == endpoint)\n            service_lost();",
     "        if (window == endpoint)\n            endpoint = 0;",
     "endpoint destruction invalidates its pending wake and retains opens"),
    ("leave the driver registered when the message loop exits",
     "        service_lost();\n        destroy(old_window);",
     "        endpoint = 0;\n        destroy(old_window);",
     "GetMessage exit invalidates a pending registration and destroys the broker"),
    ("skip the bounded yield",
     "            yield();",
     "            (void)yield;",
     "a continuously ready message queue yields within its burst bound"),
]
NOTIFY_ALTERATIONS = [
    ("drop a rejected notification",
     "    if (!posted) {\n        cq->sent &= (unsigned char)~cq->posting;",
     "    if (posted) {\n        cq->sent &= (unsigned char)~cq->posting;",
     "failed WM_COMMNOTIFY keeps its causes armed"),
    ("preserve failed receive after drain",
     "        cq->due &= (unsigned char)~RDCU_CQ_CN_RECEIVE;\n"
     "        cq->posting &= (unsigned char)~RDCU_CQ_CN_RECEIVE;",
     "        cq->posting &= (unsigned char)~RDCU_CQ_CN_RECEIVE;",
     "drained receive cancels its failed notification"),
    ("preserve failed transmit after rearm",
     "        cq->due &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;\n"
     "        cq->posting &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;\n        return;",
     "        cq->posting &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;\n        return;",
     "transmit rearm cancels its failed notification"),
    ("preserve failed event after reading it",
     "    cq->event_due &= ~v;\n    cq->event_posting &= ~v;",
     "    cq->event_posting &= ~v;",
     "cleared events cancel their failed notification"),
    ("carry a failed post to a replacement registration",
     "    cq->due = cq->posting = 0;\n    cq->event_due = cq->event_posting = 0;",
     "    cq->posting = 0;\n    cq->event_posting = 0;",
     "new registration discards the old failed notification"),
]
ALTERATIONS.extend((name, old, new) for name, old, new, _ in TASK_ALTERATIONS)
QUEUE_ALTERATIONS.extend((name, old, new) for name, old, new, _ in NOTIFY_ALTERATIONS)
REQUIRED_FAILURES.update((name, expected) for name, _, _, expected
                         in TASK_ALTERATIONS + ENDPOINT_ALTERATIONS + NOTIFY_ALTERATIONS)

LIFECYCLE_ALTERATIONS = [
    ("skip hold retries",
     "turn < COMD_USB_LEASE_TURNS", "turn < 1",
     "a refused hold retries before DOS handoff"),
    ("add a hold retry",
     "turn < COMD_USB_LEASE_TURNS", "turn < COMD_USB_LEASE_TURNS + !renew",
     "hold stops after three calls to the refusing slot"),
    ("ignore the hold deadline",
     "if (!usb_before(d, start, COMD_USB_LEASE_MS - COMD_USB_CALL_MS))",
     "if (0)",
     "hold deadline prevents another refused call"),
    ("leave acknowledged holds on switch refusal",
     "    reason = usb_switch_leases(d, RDCU_SERXFER_LEASE_RENEW);",
     "    reason = COMD_SWITCH_OK;",
     "hold turn exhaustion rolls back the acknowledged port only"),
    ("issue re-take without readiness",
     "|| !(x->work & RDCU_SERXFER_WORK_READY)", "",
     "AWAY waits for a ready reply"),
    ("replay break",
     "(p->cq.rts ? RDCU_SERXFER_F_RTS : 0);",
     "(p->cq.rts ? RDCU_SERXFER_F_RTS : 0) | (p->cq.brk ? RDCU_SERXFER_F_BREAK : 0);",
     "re-take does not replay break"),
    ("omit saved RTS",
     "(p->cq.rts ? RDCU_SERXFER_F_RTS : 0);", "0;",
     "re-take replays the saved modem levels"),
    ("refuse a SETQUE capacity below the receive limits",
     "        p->queue_version++;\n        d->task_mask &= (unsigned)~(1u << id);",
     "        if (p->open && queues->rxsize < p->cq.dcb.XoffLim) {\n"
     "            comd_leave(d, flags);\n            return RDCU_CQ_IE_DEFAULT;\n        }\n"
     "        p->queue_version++;\n        d->task_mask &= (unsigned)~(1u << id);",
     "SETQUE adopts a capacity below the saved receive limits, as $SETQUE does"),
    ("keep retired work after close",
     "    p->closing = 1;\n    d->task_mask &= (unsigned)~(1u << p->cq.dcb.Id);",
     "    p->closing = 1;",
     "retired open wake cannot consume a cleanup token"),
    ("commit all re-takes despite a conflicting port",
     "            if (retake_failed) {", "            if (0) {",
     "a conflicting second re-take rolls back the first live token"),
    ("ignore the close deadline before a refusal retry",
     "if (!released && d->usb.ax_busy && usb_before(d, start, COMD_USB_OPEN_MS - COMD_USB_CALL_MS))",
     "if (!released && d->usb.ax_busy)",
     "rollover release retries only before the reserve boundary"),
    ("re-take without the ended token",
     "opened = usb_initialize(d, p, &p->cq.dcb, start, ended);",
     "opened = usb_initialize(d, p, &p->cq.dcb, start, 0);",
     "conditional take supplies the root and ended token"),
    ("ignore the cleanup turn cap",
     "p->usb_retries = p->closing ? COMD_USB_LEASE_TURNS : 0;",
     "p->usb_retries = p->closing ? COMD_USB_LEASE_TURNS + 1 : 0;",
     "cleanup stops after three refused task turns"),
    ("ignore the cleanup deadline",
     "if (p->usb_retries && now - p->usb_retry_start < COMD_USB_OPEN_MS - COMD_USB_CALL_MS)",
     "if (p->usb_retries)",
     "cleanup stops at its two-second deadline"),
    ("let expired cleanup reopen after rollover",
     "        usb_expire_retry(p, now);",
     "        if (p->closing && now - p->usb_retry_start >= COMD_USB_OPEN_MS - COMD_USB_CALL_MS)\n"
     "            return 0;\n"
     "        usb_expire_retry(p, now);",
     "expired cleanup stays disarmed after a full clock cycle"),
    ("ignore the bridge on close",
     "empty = usb_tx_empty(&p->cq, x);",
     "empty = !p->cq.txcount && !p->cq.txim && !p->usb_remote_tx;",
     "close sends USER output and waits for the ring and bridge"),
    ("ignore the DCB timeout on USB close",
     "!p->cq.timed && comd_now(d) - start",
     "comd_now(d) - start",
     "DCB expiry releases the undrained token and returns close timeout"),
    ("forget a hold with an invalid reply",
     "p->usb_held = COMD_USB_HOLD_UNCERTAIN;",
     "p->usb_held = 0;",
     "lost hold acknowledgement rolls back the committed hold"),
    ("leave the mapping after the last uncertain hold release",
     "                if (usb_release(d, p))\n"
     "                    usb_drop_mapping(d, 1);\n"
     "                else\n"
     "                    complete = 0;",
     "                if (!usb_release(d, p))\n                    complete = 0;",
     "last uncertain hold release frees the mapping before closing the failed handle"),
    ("leave an exhausted renewal held",
     "if (p->open && !p->usb_ended && p->usb_held) {",
     "if (0) {",
     "exhausted renewal fails the handle but preserves readable USER input"),
    ("roll back a sibling on transient TAKE refusal",
     "            usb_arm_retry(p, start);\n        }\n        return 0;",
     "            usb_arm_retry(p, start);\n        }\n        return -1;",
     "transient conditional TAKE preserves another slot's completed replay"),
    ("leave a refused WEP token held",
     "if (!usb_release(d, p) && p->usb_held)",
     "if (!usb_release(d, p) && 0)",
     "system exit visits every token and renews a refused held release without USER"),
]
LIFECYCLE_ALTERATIONS.extend([
    ("use a replacement USB queue during the old open",
     "    if (p->open || p->queue_version != queue_version || d->suspended ||",
     "    if (p->open || ((void)queue_version, d->suspended) ||",
     "a refused USB open preserves queues replaced during helper startup"),
    ("keep borrowed queues after refusal before TAKE",
     "    if (acquired)\n        (void)usb_release_pending(d, p, usb_time(d));\n"
     "    usb_drop_mapping(d, 1);\n    flags = comd_enter(d);\n    usb_retire(d, p);",
     "    if (acquired)\n        (void)usb_release_pending(d, p, usb_time(d));\n"
     "    usb_drop_mapping(d, 1);\n    flags = comd_enter(d);\n"
     "    if (acquired)\n        usb_retire(d, p);\n    else\n        p->closing = 0;",
     "invalid DCB prevents TAKE and detaches both USER queues"),
    ("remove the failed-open release retry budget",
     "    } while (--tries && d->usb.ax_busy &&",
     "    } while ((void)tries, d->usb.ax_busy &&",
     "failed open with a frozen clock bounds BUSY retries and retires the token"),
    ("keep USER queues on early USB refusal",
     "        if (!p->open && !p->usb_token && p->queue_version == queue_version)\n"
     "            rdcu_cq_setque(&p->cq, 0, 0, 0, 0);\n",
     "",
     "early USB refusal detaches both USER queues"),
    ("remove the failed-open release deadline",
     "    } while (--tries && d->usb.ax_busy &&\n"
     "             usb_before(d, start, COMD_USB_OPEN_MS - COMD_USB_CALL_MS));",
     "    } while ((void)start, --tries && d->usb.ax_busy);",
     "failed open stops release despite unused retries when its deadline expires"),
    ("allow reactivation during the outer transition",
     "    if (!comd_switch_begin(d))\n        return 0;\n    result = comd_reactivate(d);",
     "    (void)comd_switch_begin(d);\n    result = comd_reactivate(d);",
     "reactivate inside HOLD refuses and preserves IF and the pending lease"),
    ("release only once after a failed open",
     "(void)usb_release_pending(d, p, usb_time(d));", "(void)usb_release(d, p);",
     "refusal after TAKE waits for the pending release"),
    ("retire a pending token with the old close retry",
     "if (p->usb_token && !usb_finish_release(d, p))",
     "if (p->usb_token && usb_close(d, p))",
     "inicom waits for a prior retirement before attempting a fresh open"),
    ("attempt DPMI in Windows 3.0 standard mode",
     "host->mode == RDCU_COMD_STANDARD && !host->win31", "0",
     "withheld mode skips USB discovery"),
    ("withhold USB in Windows 3.0 real mode",
     "    return RDCU_COMD_USB_AVAILABLE;",
     "    if (host->mode == RDCU_COMD_REAL && !host->win31)\n"
     "        return RDCU_COMD_USB_NO_DPMI;\n"
     "    return RDCU_COMD_USB_AVAILABLE;",
     "Windows 3.0 real mode discovers USB"),
    ("read only status on Windows 3.0",
     "        if ((!d->host.win31 && status && p->cq.rxcount < p->cq.rxsize) ||",
     "        if (0 ||",
     "stacom alone pulls RX for the Windows 3.0 ReadComm queue count"),
    ("read only status on a full USB queue without input flow control",
     "            (usb_rx_unpaced(&p->cq) && p->cq.rxcount >= p->cq.rxsize))",
     "            0)",
     "a full queue's status takes the device's bytes and the excess overflows"),
    ("bound the USB receive room by the free queue space",
     "usb_rx_unpaced(q) ? 1024 : q->rxsize - q->rxcount;",
     "q->rxsize - q->rxcount;",
     "an unpaced port asks for every byte the device holds"),
    ("offer held USB output", "held = q->xoff_held != 0,", "held = 0,",
     "a held output offers nothing and queues in USER's buffer"),
    ("offer a held immediate byte", "pending = q->txim && !held;", "pending = q->txim;",
     "a held immediate byte is never offered while the hold lasts"),
    ("drop an untaken sndcom byte",
     "        else if (rdcu_cq_tx(&p->cq, byte))\n            /* $SNDCOM",
     "        else if (p->cq.err |= RDCU_CQ_CE_TXFULL)\n            /* $SNDCOM",
     "a held output offers nothing and queues in USER's buffer"),
    ("drop untaken write bytes",
     "        while (done < count && !p->usb_ended &&",
     "        while (0 &&",
     "zero acceptance retains the priority byte and queues the new bytes"),
    ("refuse an untaken immediate byte",
     "            result = rdcu_cq_ctx(&p->cq, byte);\n        comd_finish(d, p, id, flags, 0);",
     "            result = 0x4000;\n        comd_finish(d, p, id, flags, 0);",
     "a new immediate byte the device refuses waits in the immediate slot"),
    ("clear the immediate byte on a USB TX purge",
     "                (void)rdcu_cq_flush(&p->cq, arg);\n                staged = 1;",
     "                (void)rdcu_cq_flush(&p->cq, arg);\n                if (!arg)\n"
     "                    p->cq.txim = 0;\n                staged = 1;",
     "TX flush keeps the waiting immediate byte"),
    ("leave held output for the next tick after SETXON",
     "    if (fcn == RDCU_CQ_SETXON && !p->cq.xoff_held",
     "    if (0 && fcn == RDCU_CQ_SETXON && !p->cq.xoff_held",
     "SETXON offers the waiting immediate byte at once"),
    ("count the immediate byte in the USB cbOutQue",
     "(p->cq.txcount + p->usb_remote_tx)",
     "(p->cq.txcount + p->cq.txim + p->usb_remote_tx)",
     "status reports the overflow and counts the queue without the immediate byte"),
    ("refuse notification on a closed port",
     "        return comd_idle(d, ops, id) != 0;",
     "        return 0;",
     "a closed port answers notification with 1 and registers nothing"),
    ("answer zero for an invalid Windows 3.1 escape",
     "    if (!ops)\n        return RDCU_COMD_INVALID;\n    /* Windows 3.1's $EXTCOM",
     "    if (!ops)\n        return d->host.win31 && id <= 0xFFu ? 0 : RDCU_COMD_INVALID;\n"
     "    /* Windows 3.1's $EXTCOM",
     "Windows 3.1 escapes on an invalid byte ID answer GetDEB's 8000h"),
    ("answer zero for an invalid Windows 3.0 escape",
     "    if (!ops)\n        return RDCU_COMD_INVALID;\n    /* Windows 3.1's $EXTCOM",
     "    if (!ops)\n        return !d->host.win31 && id <= 0xFFu ? 0 : RDCU_COMD_INVALID;\n"
     "    /* Windows 3.1's $EXTCOM",
     "Windows 3.0 escapes on an invalid ID answer GetDEB's 8000h"),
    ("let SETQUE overwrite a closed USB event block",
     "    /* Keep the event block readable at its close values, as a UART's. */\n"
     "    p->closed = 1;",
     "",
     "a closed USB port keeps its event block through SETQUE"),
    ("refuse lease reservation under CLI",
     "if (!usb_reserve(d, flags | COMD_IF))", "if (!usb_reserve(d, flags))",
     "IF-clear suspend obtains the DOS hold despite nested reactivate"),
    ("leave the driver suspended after an empty switch",
     "    uart_ok = comd_reactivate_uarts(d);\n"
     "    if (!uart_ok)",
     "    uart_ok = comd_reactivate_uarts(d);\n"
     "    if (!usb_has_tokens(d))\n"
     "        d->suspended = 1;\n"
     "    if (!uart_ok)",
     "16/16 USB queues open after the empty switch"),
    ("discard the sent settings snapshot",
     "                    d->host.settings_trace(&sent);",
     "                    (void)sent;",
     "only SETTINGS_FAILED emits one numeric settings line"),
    ("omit the open refusal trace",
     "        d->host.switch_trace('o', reason);", "        (void)reason;",
     "open emits trace H"),
    ("hide a stage remap",
     "        usb_open_trace(d, 'm');", "",
     "open emits trace m"),
    ("trace the first stage mapping",
     "    if (usb->failed_mapping) {", "    if (usb->segment) {",
     "ordinary USB open emits no remap trace"),
    ("collapse the refresh outcomes",
     '    static const char refresh_trace[] = "bcadefghi";',
     '    static const char refresh_trace[] = "SSSSSSSSS";',
     "open emits trace a"),
    ("collapse the frame reservation outcomes",
     "p->open ? 'G' : !(flags & COMD_IF) ? 'j' :\n"
     "                           d->usb.busy ? 'k' : 'l');",
     "p->open ? 'G' : 'D');",
     "open emits trace j"),
    ("trace a bad ID as a hardware refusal",
     "        usb_open_trace(d, 'o');", "        usb_open_trace(d, 'S');",
     "open emits trace o"),
    ("omit the switch rollback trace",
     "        comd_switch_trace(d, 'B', reason);", "",
     "switch trace reports the refused HOLD and rollback result"),
])
ALTERATIONS.extend((name, old, new) for name, old, new, _ in LIFECYCLE_ALTERATIONS)
REQUIRED_FAILURES.update((name, expected) for name, _, _, expected in LIFECYCLE_ALTERATIONS)

# $SNDIMM tests the immediate slot on entry; $EVTGET reads and clears a
# COM port's resident event word whether or not the port is open.
STOCK_ENTRY_ALTERATIONS = [
    ("offer a USB immediate byte before testing the slot",
     "        if (p->cq.txim) {\n"
     "            comd_finish(d, p, id, flags, 0);\n"
     "            return 0x4000;\n"
     "        }\n", "",
     "a second immediate byte answers 4000h on entry while the slot is occupied"),
    ("refuse cevtget on a port that is not open",
     "    struct rdcu_comd_port *p = comd_idle(d, ops, id);\n\n"
     "    /* $EVTGET reads",
     "    struct rdcu_comd_port *p = 0;\n\n"
     "    /* $EVTGET reads",
     "stale ID reads the resident event word and keeps unrequested bits"),
    ("read a closed event word as zero",
     "            result = p->events.word;\n", "            result = 0;\n",
     "a closed USB port's cevtget reads and clears the word $EVT gave"),
    ("keep the requested bits of a closed event word",
     "            p->events.word = (unsigned short)(result & ~mask);\n",
     "            (void)mask;\n",
     "closed cevtget clears the requested bits of the resident word, as $EVTGET"),
    ("clear every bit of a closed event word",
     "(unsigned short)(result & ~mask)", "0",
     "stale ID reads the resident event word and keeps unrequested bits"),
]
ALTERATIONS.extend((name, old, new) for name, old, new, _ in STOCK_ENTRY_ALTERATIONS)
REQUIRED_FAILURES.update((name, expected) for name, _, _, expected in STOCK_ENTRY_ALTERATIONS)

QUEUE_ALTERATIONS.append((
    "keep the old transmit post after SETQUE",
    "    cq->due &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;\n"
    "    cq->posting &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;\n"
    "    cq->sent |= RDCU_CQ_CN_TRANSMIT;\n    cq->rx = rx;",
    "    cq->rx = rx;",
))
REQUIRED_FAILURES["keep the old transmit post after SETQUE"] = (
    "replacement retires failed transmit while retaining the independent event"
)
ISOLATED_FAILURES = {
    "keep USER queues on early USB refusal",
    "exit the helper when timer creation fails",
    "add a hold retry",
    "issue re-take without readiness",
    "replay break",
    "omit saved RTS",
    "ignore the cleanup turn cap",
    "ignore the bridge on close",
    "ignore the DCB timeout on USB close",
    "forget a hold with an invalid reply",
    "leave the mapping after the last uncertain hold release",
    "leave an exhausted renewal held",
    "roll back a sibling on transient TAKE refusal",
    "keep the old transmit post after SETQUE",
}


ALTERATIONS.append((
    "accept stale settings failure before staging",
    "if (!matches || ((x->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED) &&\n"
    "                         x->settings_applied == (staged ? published : x->settings_published))) {",
    "if (!matches || (x->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED)) {",
))
REQUIRED_FAILURES["accept stale settings failure before staging"] = (
    "open retries past stale settings failure"
)
ALTERATIONS.append((
    "accept a settings failure before the staged count is applied",
    "if (!matches || ((x->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED) &&\n"
    "                         x->settings_applied == (staged ? published : x->settings_published))) {",
    "if (!matches || ((x->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED) &&\n"
    "                         (staged || x->settings_applied == x->settings_published))) {",
))
REQUIRED_FAILURES["accept a settings failure before the staged count is applied"] = (
    "open retries past stale settings failure"
)

ALTERATIONS.append((
    "wait for staging after a hard class-open refusal",
    "if (!matches || ((x->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED) &&\n"
    "                         x->settings_applied == (staged ? published : x->settings_published))) {",
    "if (!matches || (staged && x->settings_applied == published &&\n"
    "                         (x->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED))) {",
))
REQUIRED_FAILURES["wait for staging after a hard class-open refusal"] = (
    "hard class-open refusal traces N before settings are staged"
)

ALTERATIONS.append((
    "drop the interface status from the settings refusal trace",
    "detail = d->usb.regs.ax <= RDCU_E_UNSUPPORTED ? d->usb.regs.ax : 0x0f;",
    "detail = 0x0f;",
))
REQUIRED_FAILURES["drop the interface status from the settings refusal trace"] = (
    "settings trace identifies the refusal and interface status"
)


OPEN_ALTERATIONS = [
    ("omit the zero helper claim trace",
     "            host_switch_trace('o', 'n');", "",
     "open emits trace nG"),
    ("abandon the claim when SERIAL returns zero",
     "            if (*serial)\n                return (unsigned)window;",
     "            if (*serial)\n                return (unsigned)window;\n            return 0;",
     "a zero SERIAL after CLAIM retries with a new broker"),
    ("start the helper only before retrying",
     "    start = task_now();\n"
     "    for (tries = 0; tries < RDCU_CSV_YIELDS && task_now() - start < RDCU_CSV_WAIT_MS; tries++) {\n"
     "        broker = service_find(RDCU_CSV_BROKER, 0);\n"
     "        /* A broker that refused a claim can exit during Yield. */\n"
     "        if (!broker && !start_helper(driver, kernel))\n"
     "            return 0;",
     "    if (!service_find(RDCU_CSV_BROKER, 0) && !start_helper(driver, kernel))\n"
     "        return 0;\n"
     "    start = task_now();\n"
     "    for (tries = 0; tries < RDCU_CSV_YIELDS && task_now() - start < RDCU_CSV_WAIT_MS; tries++) {\n"
     "        broker = service_find(RDCU_CSV_BROKER, 0);",
     "a rejected claim succeeds after restarting the exiting helper"),
]
REQUIRED_FAILURES.update((name, expected) for name, _, _, expected in OPEN_ALTERATIONS)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    args = ap.parse_args()
    work = os.path.abspath(args.work)
    cmd = args.cmd[1:] if args.cmd and args.cmd[0] == "--" else args.cmd
    if not cmd:
        sys.exit("comdalter: no compile command")
    dispatch = os.path.abspath(args.src)
    source_dir = os.path.dirname(dispatch)
    groups = [
        ("rdcucomd.c", dispatch, ALTERATIONS),
        ("rdcucomq.c", os.path.join(source_dir, "rdcucomq.c"), QUEUE_ALTERATIONS),
        ("rdcucomu.c", os.path.join(source_dir, "rdcucomu.c"), UART_ALTERATIONS),
        ("rdcucsv.c", os.path.join(source_dir, "rdcucsv.c"),
         [(name, old, new) for name, old, new, _ in ENDPOINT_ALTERATIONS]),
        ("rdcucomm.c", os.path.join(source_dir, "rdcucomm.c"),
         [(name, old, new) for name, old, new, _ in OPEN_ALTERATIONS]),
    ]
    cases = []
    for filename, path, alternatives in groups:
        with open(path, encoding="ascii", newline=None) as file:
            source = file.read()
        cases.extend((filename, source, alteration)
                     for alteration in alternatives)

    def one(item):
        number, (filename, source, (what, old, new)) = item
        label = "comdalter: %d (%s)" % (number, what)
        count = source.count(old)
        if count != 1:
            print("%s: alteration text occurs %d times" % (label, count))
            return 1
        folder = os.path.join(work, filename[:-2], "a%02d" % number)
        os.makedirs(folder, exist_ok=True)
        with open(os.path.join(folder, filename), "w", encoding="ascii", newline="\r\n") as file:
            file.write(source.replace(old, new))
        exe = os.path.join(folder, "comdmodel.exe" if os.name == "nt" else "comdmodel")
        try:
            os.unlink(exe)
        except FileNotFoundError:
            pass
        compile_cmd = [arg.replace("{inc}", folder).replace("{exe}", exe) for arg in cmd]
        result = altpar.run(compile_cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            cwd=folder, env=altpar.copy_env(folder))
        if result.returncode != 0 or not os.path.isfile(exe):
            print("%s: expected a fresh executable:\n%s" %
                  (label, result.stdout.decode("ascii", "replace")))
            return 1
        result = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=10)
        output = result.stdout.decode("ascii", "replace")
        fails = [line for line in output.splitlines() if line.startswith("comdmodel: FAIL ")]
        if result.returncode != 1 or not fails:
            print("%s: expected a test assertion failure, got exit %d\n%s" %
                  (label, result.returncode, output))
            return 1
        if what == "omit the PORTS row bound" and "comdmodel: FAIL PORTS row count is bounded" not in fails:
            print("%s: expected the isolated row-count assertion too\n%s" % (label, output))
            return 1
        expected = REQUIRED_FAILURES.get(what)
        if expected:
            assertion = "comdmodel: FAIL " + expected
            required = {assertion}
            if what == "remove the failed-open release retry budget":
                required.add("comdmodel: FAIL SETQUE with a frozen clock bounds BUSY retries and leaves the token retired")
            if not required.issubset(fails) or (what in ISOLATED_FAILURES and set(fails) != required):
                print("%s: expected %s\n%s" % (label, assertion, output))
                return 1
            fails = [assertion]
        print("%s: failed as it must, %s" % (label, fails[0]))
        return 0

    results = altpar.run_ordered(one, list(enumerate(cases, 1)), altpar.jobs_from(args))
    if results is None:
        sys.exit(130)
    bad = sum(1 for result in results if result)
    print("comdalter: %d altered copies, %d not failed as they must" % (len(cases), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
