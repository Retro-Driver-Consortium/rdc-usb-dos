#!/usr/bin/env python3
"""Build and run sermodel, then require each deliberately broken copy to fail."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time
import rdcukit

PORT_FIELDS = """
COM com FE fe SEQ seq BAUD baud DATA data PARITY parity STOP stop
MCR mcr BRK brk FLOW flow PURGETX purge_tx PURGERX purge_rx
TXWR tx_wr RXRD rx_rd LSRACK lsr_ack MSRACK msr_ack TXPURGE_END tx_purge_end LINEGEN line_gen PRESENT present
GEN gen DONESEQ done_seq TXRD tx_rd RXWR rx_wr TXBUSY tx_busy MSR msr
LSRCNT lsr_count LINEACK line_ack RXOFF rx_off TXOFF tx_off MSRCNT msr_count
RESET reset RESETACK reset_ack TAKENTX taken_tx TAKENRX taken_rx APPLIEDTX applied_tx APPLIEDRX applied_rx
"""
AREA_FIELDS = "MAGIC magic NPORTS nports FLAGS flags FIRST first BYTES bytes RXSIZE rx_size TXSIZE tx_size PORTS ports"

REQUEST_FIELDS = "OP op STATUS status PORT port RESERVED reserved AREA area"
OWNER_FIELDS = "LIVE live ENDED ended ROOT root RESERVED reserved GEN gen REASON reason BITS lease READY ready MIRROR mirror LAST last CHANNELS channels TXCORE tx_core TXFLIGHT tx_flight TXEND tx_end FLOW flow GATES gates RESETTAKEN reset_taken CONTROL control MANUAL manual DCB dcb_flow ROOM user_capacity CONTEST_AT contest_at REMOVAL removal PLANNED planned CURSOR arena_cursor"

DECLINE = (
    '    if (slot < 0) {\n'
    '        rdcu_logf(2, "dos: serial: CDC ACM %04x:%04x port %u\\n",\n'
    '                  info.Vendor, info.Product, info.Interface);\n'
    '        return RDCUCL_CB_DECLINED;\n'
    '    }\n'
)
BIND = (
    '    status = ser_config(&di, iface, &view);\n'
    '    if (status != RDCUCL_OK) return status;\n'
    '    cfg = view ? view : di.Config;\n'
    '    n = AcFindFunctions(cfg, di.ConfigLength, 0, funcs, AC_MAX_FUNCS);\n'
    '    for (i = 0; i < n && funcs[i].CommIf != iface[2]; i++)\n'
    '        ;\n'
    '    if (i == n || n < 0 ||\n'
    '        (funcs[i].DataIf != funcs[i].CommIf &&\n'
    '         !ser_companion(&funcs[i], cfg, cfg + di.ConfigLength))) {\n'
    '        RdcuClMemFree(view);\n'
    '        return RDCUCL_E_NOT_SUPPLIED;\n'
    '    }\n'
    '    if (funcs[i].DataIf != funcs[i].CommIf)\n'
    '        flags = RDCUCL_AC_CLAIMS_COMPANION(funcs[i].DataIf);\n'
    '    status = RdcuClChAttachView(&RdcuSrClass, flags, host, dev, iface, end, view, &bound);\n'
    '    if (status != RDCUCL_OK) return status;\n'
)

BRIDGE_DECLINE = (
    '    if (slot < 0) {\n'
    '        rdcu_logf(2, "dos: serial: %s %04x:%04x port %u\\n",\n'
    '                  names[family], info.Vendor, info.Product, info.Interface);\n'
    '        return RDCUCL_CB_DECLINED;\n'
    '    }\n'
)

BRIDGE_RETRY = (
    '    if (status == RDCUCL_AC_COMPANION_OWNED)\n'
    '        status = RdcuClChAttachView(&RdcuSrClass, 0, host, dev, iface, end, NULL, &bound);\n'
)

BRIDGE_BIND = (
    '    flags = ser_notify_claim(&funcs[i], iface, di.Config, di.Config + di.ConfigLength);\n'
    '    if (flags) flags |= RDCUCL_AC_TRY_COMPANION;\n'
    '    status = RdcuClChAttachView(&RdcuSrClass, flags, host, dev, iface, end, NULL, &bound);\n'
    + BRIDGE_RETRY
    + '    if (status != RDCUCL_OK) {\n'
    '        rdcu_logf(2, "dos: serial: %s %04x:%04x port %u attach failed\\n",\n'
    '                  names[family], info.Vendor, info.Product, info.Interface);\n'
    '        return status;\n'
    '    }\n'
)

# An early pointer write leaves the same final count but exposes bytes
# while the opposite side still owns them.
ALTERS = (
    ("busy-open-reports-failure",
     "if (status == RDCUSR_E_BUSY || status == RDCUCL_E_BUSY)",
     "if (status == RDCUCL_E_BUSY)", "busy owned re-open leaves owner gates clear"),
    ("stale-purge-on-attach",
     "    s->purge_tx = b->purge_tx;\n    s->purge_rx = b->purge_rx;\n",
     "", "restart first pass issues neither purge"),
    ("lost-generation", "        ser_absent(s);\n        s->lost = 1;",
     "        block(s)->present = 0;\n        block(s)->msr = 0;\n        s->lost = 1;",
     "lost device moves each generation once"),
    ("lost-pass", "if (s->lost || s->close_owed || !s->port || !s->dev || !b->present) return 0;",
     "if (!s->lost && (s->close_owed || !s->port || !s->dev || !b->present)) return 0;",
     "lost slot gets no pass"),
    ("refused-line-kept", "s->line_refused = result != RDCUCL_OK;", "s->line_refused = 0;",
     "refused settings asked again without a reset are refused again"),
    ("restart-line-coding", "            result = RdcuSrSetState(s->port, &v->dcb,",
     "            result = b->gen >= 3 ? RDCUCL_OK : RdcuSrSetState(s->port, &v->dcb,",
     "restart applies each configured line target"),
    ("bridge-ignores-family", "    if (family == AC_FAM_CDC) return RDCUCL_CB_DECLINED;\n",
     "", "bridge has the expected number of claims"),
    ("cdc-ignores-bridge",
     "    if (AcChipFamily(info.Vendor, info.Product) != AC_FAM_CDC)\n        return RDCUCL_CB_DECLINED;\n",
     "", "CDC row declines a bridge's ACM interface"),
    ("bridge-skips-port-check", "    if (i >= n) return RDCUCL_CB_DECLINED;",
     "    if (i >= n) { funcs[0].NotifyEp = 0; i = 0; }", "non-port declines silently before slot admission"),
    ("bridge-no-companion",
     "    flags = ser_notify_claim(&funcs[i], iface, di.Config, di.Config + di.ConfigLength);",
     "    flags = ser_notify_claim(&funcs[i], iface, di.Config, di.Config + di.ConfigLength) & 0;",
     "PL2303 claims its notification companion"),
    ("bridge-no-companion-retry", BRIDGE_RETRY, "",
     "second PL2303 binds with the notification companion owned"),
    ("bridge-bind-before-admission", BRIDGE_DECLINE + BRIDGE_BIND, BRIDGE_BIND + BRIDGE_DECLINE,
     "bridge without a DOS slot declines before opening a pipe"),
    ("bridge-with-noser", "    if (disabled) return;",
     "    if (disabled) { RdcuClCbRegister(&bridge_row); return; }", "disabled bridge has no class row"),
    ("bridge-empty-modules", "    &RdcuSrFtdi, &RdcuSrPl2303, &RdcuSrCp210x, &RdcuSrCh34x, NULL",
     "    NULL", "FT232 binds its port"),
    ("bind-before-admission", DECLINE + BIND, BIND + DECLINE,
     "declining serial never opens a pipe"),
    ("unproved-decline",
     DECLINE, DECLINE.replace("RDCUCL_CB_DECLINED", "RDCUCL_E_NOT_SUPPLIED"),
     "no serial area leaves ownership positively unclaimed"),
    ("tx-count-at-pull",
     "        s->tx_in_flight = (u16)(before - count);",
     "        b->tx_rd = (u16)(rd + before - count);",
     "TX keeps the read count while wrapped bytes are in flight"),
    ("count-flow-as-payload",
     "        b->tx_rd = (u16)(b->tx_rd + sent);",
     "        b->tx_rd = (u16)(b->tx_rd + sent + s->flow_in_flight);",
     "completion counts only payload after its flow byte"),
    ("purge-keeps-old-payload",
     "        s->tx_in_flight = 0;\n        if ((u16)(v->tx_purge_end",
     "        if ((u16)(v->tx_purge_end",
     "purged completion does not retire the later byte"),
    ("resend-unchanged-controls",
     "        if (s->configured && *last == value) continue;\n",
     "", "FOSSIL exit sends only the end of break"),
    ("unfiltered-companion",
     "        (*view)[d - cfg + hide] = 0xFF;",
     "        if (hide != 1) (*view)[d - cfg + hide] = 0xFF;",
     "combined ACM binds beside storage"),
    ("late-tx-purge-boundary",
     "            b->tx_rd = v->tx_purge_end;\n        s->purge_tx = v->purge_tx;",
     "            b->tx_rd = b->tx_wr;\n        s->purge_tx = v->purge_tx;",
     "delayed TX purge preserves the byte accepted after the request"),
    ("no-companion-adjacency",
     "    return data == comm + 1;",
     "    return data != comm;", "nonadjacent CDC Data needs a Union"),
    ("nonadjacent-parser-companion",
     "(!(flags & RESERVED) && ser_adjacent(iface[2], d[2]))",
     "!(flags & RESERVED)",
     "combined ACM falls back when Call Management names nonadjacent CDC Data"),
    ("complete-purge-early",
     "                rdcu_work_wake = 1;\n                return;",
     "                rq->status = 0;",
     "nonblocking write immediately after a full-ring purge succeeds"),
    ("reuse-open-block", "        if (s->remembered && (area->ports[i].fe & RDCU_SER_OPEN)) continue;\n",
     "", "unrelated ACM cannot take an open DOS session"),
    ("reserve-unseen-port", "s->remembered && (area->ports[i].fe & RDCU_SER_OPEN)",
     "area->ports[i].fe & RDCU_SER_OPEN", "first ACM gets the first block after both numbers are probed"),
    ("no-tick-rx-wake",
     "            (u16)(b->rx_wr - b->rx_rd) < RDCU_SER_RX) {\n"
     "            rdcu_work_wake = 1;\n            break;",
     "            (u16)(b->rx_wr - b->rx_rd) < RDCU_SER_RX) {\n            break;",
     "room in blocked RX wakes the worker without a request"),
    ("ownership-late-rx-gate", "    if (b->reset != b->reset_ack) return 0;\n",
     "", "ownership reset gates old RX before snapshot"),
    ("drop-flow-on-cancel",
     "        s->flow.FlowChar = (u8)(s->flow.Status & AC_fXoffSent ? s->dcb.XoffChar : s->dcb.XonChar);\n"
     "        s->flow.FlowPending = 1;",
     "        s->flow.FlowPending = 0;", "TX purge retries undelivered XON"),
    ("use-truncated-prefix", "        if (n > di->SerialLength) n = 0;",
     "        if (n > di->SerialLength) n = di->SerialLength;",
     "matching truncated prefixes use distinct routes"),
    ("same-serial-index", "        if (a->text[i] != b->text[i]) return 0;",
     "        if (a->length != b->length) return 0;", "remembered identity wins"),
    ("span-wrong-occurrence",
     "    rdcu_ser_model_span(occurrence_id, span_offset, len);",
     "    rdcu_ser_model_span(occurrence_id + 1, span_offset, len);",
     "span callback gets exact occurrence, offset and length"),
    ("span-wrong-offset",
     "    rdcu_ser_model_span(occurrence_id, span_offset, len);",
     "    rdcu_ser_model_span(occurrence_id, span_offset + 1, len);",
     "span callback gets exact occurrence, offset and length"),
    ("reset-leaves-sideband",
     "        kick |= UCK_PURGE_RX;\n        ser_rx_discard(s, b);",
     "        kick |= UCK_PURGE_RX;\n        if (v->reset == b->reset_ack) ser_rx_discard(s, b);",
     "open ownership reset clears attribution and drops its suffix"),
    ("close-leaves-sideband",
     "    if (ser_rx_status(s)) ser_rx_discard(s, block(s));",
     "    if (ser_rx_status(s)) block(s)->rx_wr = block(s)->rx_rd;",
     "ordinary close clears attribution with a suffix pending"),
    ("early-rxwr",
     (("    b->rx_wr = (u16)(wr + (count - before));\n    SER_RX_PUBLISHED(wr, b->rx_wr);\n", ""),
      ("#ifdef SER_ASSOCIATED\n    {\n        volatile u8 *slots = ser_rx_status(s);",
       "    b->rx_wr = (u16)(wr + (count - before));\n    SER_RX_PUBLISHED(wr, b->rx_wr);\n"
       "#ifdef SER_ASSOCIATED\n    {\n        volatile u8 *slots = ser_rx_status(s);")),
     None, "RXWR publishes after the data and status pair"),
    ("drop-attribution",
     "slots[i & (RDCU_SER_RX - 1)] = status;",
     "slots[i & (RDCU_SER_RX - 1)] = status & 0x7f;",
     "partial FTDI admission publishes attributed data at wrap"),
    ("omit-associated-event",
     "if (occurrence_id && b->present && b->reset == b->reset_ack)",
     "if (occurrence_id == 0 && b->present && b->reset == b->reset_ack)",
     "associated state latches before any payload admission"),
    ("stale-sideband",
     "for (i = 0; i < RDCU_SER_RX; i++) status[i] = 0;",
     "for (i = 0; i < RDCU_SER_RX; i++) status[i] &= 0xff;",
     "purge clears all sideband slots for this port"),
    ("unread-on-removal", "    ser_rx_discard(s, b);\n    s->tx_in_flight = s->flow_in_flight = 0;",
     "    s->tx_in_flight = s->flow_in_flight = 0;", "INT 14h 02h sees an empty RX ring after unplug"),
    ("truncated-port-path", "        key->path[i] = (u8)di->Port;",
     "        key->path[i] = (u8)(di->Port > 15 ? 15 : di->Port);",
     "ports sharing a route nibble claim different blocks"),
    ("unbounded-user-xoff",
     "else s->rx_throttle = free <= xoff;",
     "else s->rx_throttle = free <= s->dcb.XoffLim;",
     "small empty USER queue does not send XOFF"),
    ("skip-user-xoff",
     "else s->rx_throttle = free <= xoff;",
     "else s->rx_throttle = !free;",
     "small USER queue throttles when its bounded free limit is reached"),
    ("unbounded-user-xon",
     "s->rx_throttle = !capacity || capacity - free > xon;",
     "s->rx_throttle = !capacity || capacity - free > s->dcb.XonLim;",
     "small USER queue stays throttled above the bounded release limit"),
    ("skip-user-xon",
     "s->rx_throttle = !capacity || capacity - free > xon;",
     "s->rx_throttle = 1;",
     "draining the small USER queue sends XON"),
    ("setxon-keeps-peer-hold",
     "            s->flow.Status &= ~AC_fXoffHold;\n        }\n", "        }\n",
     "SETXON releases a peer XOFF"),
    ("tx-purge-flow-reset", "        kick |= UCK_PURGE_TX;",
     "        kick |= UCK_PURGE_TX;\n        s->flow.Status = s->flow.FlowPending = 0;",
     "TX purge preserves receive throttle"),
    ("rx-purge-flow-reset", "        kick |= UCK_PURGE_RX;",
     "        kick |= UCK_PURGE_RX;\n        s->flow.Status = s->flow.FlowPending = 0;",
     "RX purge sends XON"),
    ("no-zero-area-guard", "if ((!area && !failed) || !request) return 0;",
     "if (!request) return 0;", "zero area leaves the request NEW"),
    ("pending-channel", "if (*channel == ack) ++*channel;",
     "(void)ack; ++*channel;", "256 events stay pending"),
    ("rx-count-first", "    SER_COPY(0);",
     "    b->rx_wr = wr + 1;\n    SER_COPY(0);", "RX write count follows bytes"),
    ("tx-count-first", "    SER_COPY(1);",
     "    b->tx_rd = rd + 1;\n    SER_COPY(1);", "TX read count follows bytes"),
    ("first-free", "            return i;",
     "            return free_slot;", "remembered identity wins"),
    ("close-in-gone", "    s->close_owed = 1;",
     "    RdcuSrClose(s->port, RDCUSR_RUN_NONE);", "wait cannot complete"),
    ("no-rx-resume", "\n        kick |= UCK_RX;",
     "\n        kick |= 0;", "room kicks RX"),
    ("tx-before-modem-control",
     "    if (!b->present || s->tx_gated || s->stage",
     "    if (!b->present || s->stage",
     "refused initialization sends no TX"),
    ("gate-only-first-open",
     "    s->tx_gated = s->stage = 1;", "    if (!v->seq || !b->done_seq) s->tx_gated = 1;\n    s->stage = 1;",
     "ended stalled line coding opens the TX gate"),
    ("drop-hold-with-break",
     "    if (v->flow & 1) s->dcb.BitMask |= AC_fOutX;",
     "    if (v->flow & 1) {\n"
     "        if (!v->brk) s->flow.Status &= ~AC_fXoffHold;\n"
     "        s->dcb.BitMask |= AC_fOutX;\n"
     "    }",
     "FOSSIL exit preserves peer transmit hold"),
    ("complete-late-request",
     "    if (serving_request) {\n        struct rdcu_req *served = serving_request;",
     "    if (request && request->state == RDCU_RQ_TAKEN) {\n"
     "        struct rdcu_req *served = request;",
     "request taken during class service is still pending"),
    ("complete-reused-request",
     "        serving_request = NULL;\n        request->state = RDCU_RQ_DONE;",
     "        request->state = RDCU_RQ_DONE;",
     "a refused request cannot complete the next use of its slot"),
    ("no-union-reservation",
     "(!(flags & RESERVED) && ser_adjacent(iface[2], d[2]))",
     "ser_adjacent(iface[2], d[2])",
     "Union reservation binds both ACMs with the combined ACM first"),
    ("acm-only-union-reservation",
     "if (d[5] == CDC_CLASS_COMM && !(interfaces[d[2]] & SEEN))",
     "if (d[5] == CDC_CLASS_COMM && d[6] == CDC_SUBCLASS_ACM && !(interfaces[d[2]] & SEEN))",
     "other CDC subclass keeps its Union target with the ACM first"),
    ("first-union-subordinate-only",
     "                for (i = 3; i < d[0]; i++) interfaces[d[i]] |= RESERVED;",
     "                i = d[3] == comm ? d[4] : d[3];\n"
     "                interfaces[i] |= RESERVED;",
     "other CDC subclass keeps its Union target with the ACM first"),
    ("no-initial-cts",
     "    s->state = 0;\n    b->msr = AC_MSR_CTS;",
     "    s->state = AC_SS_NOCTS;",
     "INT 14h status exposes CTS without a notification or an artificial delta"),
    ("keep-time-through-hold",
     "    if ((s->flow.Status & AC_fXoffHold) || (actions & AC_RX_KICK_TX))\n"
     "        s->tx_watching = 0;\n",
     "", "a hold between passes restarts the interval"),
    ("watch-in-flight", " || (b->tx_busy & RDCU_SER_TX_BUSY)", "",
     "OUT in flight for a minute never stops TX"),
    ("core-defaults", "    if (RdcuClCbRoom() < 2 || RdcuClCbRegister(&row) != RDCUCL_OK ||",
     "    RdcuClChConfig(NULL);\n    if (RdcuClCbRoom() < 2 || RdcuClCbRegister(&row) != RDCUCL_OK ||",
     "core gets two 1024-byte transfers"),
)


def layout(source):
    equ = {name: int(value[:-1], 16) if value.lower().endswith("h") else int(value)
           for name, value in re.findall(r"^(\w+)[ \t]+equ[ \t]+([0-9][0-9a-f]*h|[0-9]+)[ \t]*(?:;[^\n]*)?$",
                                         source.read_text(encoding="ascii"), re.M | re.I)}
    checks = []
    for prefix, typename, fields in (("SP_", "block", PORT_FIELDS), ("SA_", "area", AREA_FIELDS),
                                     ("SRQ_", "rq", REQUEST_FIELDS)):
        keys = fields.split()
        for key, field in zip(keys[::2], keys[1::2]):
            checks.append((prefix + key, "offsetof(struct rdcu_ser_%s, %s)" % (typename, field)))
    checks.extend((("SER_PB", "sizeof(struct rdcu_ser_block)"),
                   ("SRQ_SIZE", "sizeof(struct rdcu_ser_rq)"),
                   ("SER_N", "RDCU_SER_PORTS"), ("SER_RX", "RDCU_SER_RX"),
                   ("SER_TX", "RDCU_SER_TX"), ("RDCU_TA_SER", "RDCU_TA_SER"),
                   ("SPF_OPEN", "RDCU_SER_OPEN"), ("SRQ_PASS", "RDCU_SER_PASS"),
                   ("SPT_BUSY", "RDCU_SER_TX_BUSY"), ("SPT_HALTED", "RDCU_SER_TX_HALTED")))
    for key, _ in checks:
        if key not in equ:
            raise ValueError(key + ": expected a numeric equate operand")
    common = ["RDCU_C_ASSERT(Ser_%s, %s == %d);" % (key, expr, equ[key])
              for key, expr in checks]
    keys = OWNER_FIELDS.split()
    owner = ["RDCU_C_ASSERT(Ser_SO_%s, offsetof(struct rdcu_ser_owner, %s) == %d);" %
             (key, field, equ["SO_" + key]) for key, field in zip(keys[::2], keys[1::2])]
    base = "16 + RDCU_SER_PORTS * (64 + RDCU_SER_RX + RDCU_SER_TX)"
    return "\n".join(common + ["#if RDCU_API_V09"] + owner + [
        "RDCU_C_ASSERT(Ser_SO_BYTES, sizeof(struct rdcu_ser_owner) == %d);" % equ["SO_BYTES"],
        "RDCU_C_ASSERT(SerOwnerOffset, offsetof(struct rdcu_ser_area, owners) == %s);" % base,
        "RDCU_C_ASSERT(SerAreaSize, sizeof(struct rdcu_ser_area) == %s + RDCU_SER_PORTS * (%d + 4));" %
        (base, equ["SO_BYTES"]),
        "#else",
        "RDCU_C_ASSERT(SerAreaSize, sizeof(struct rdcu_ser_area) == %s);" % base,
        "#endif",
        "",
    ])


# The limit of one compile or run is a hang guard, not a speed claim. It is
# never below SERALTER_TIMEOUT seconds (default 600), and it follows the
# slowest step measured so far in this run at twenty times, so that a host
# under load, whose steps all slow down together, does not fail the build.
# DOSJ_TIMEOUT_SCALE multiplies the result.
TIMEOUT_FLOOR = float(os.environ.get("SERALTER_TIMEOUT", "600"))
TIMEOUT_MARGIN = 20.0
slowest_step = 0.0


def run(cmd, cwd):
    global slowest_step
    scale = float(os.environ.get("DOSJ_TIMEOUT_SCALE", "1"))
    limit = max(TIMEOUT_FLOOR, TIMEOUT_MARGIN * slowest_step) * scale
    started = time.monotonic()
    result = subprocess.run(cmd, cwd=cwd, timeout=limit, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, errors="replace")
    slowest_step = max(slowest_step, time.monotonic() - started)
    return result


def check_modem_status(nasm, work, source, output):
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "arith"))
    import ser14test as i14

    rows = re.findall(r"^PL2303 MSR (\d+) (\d+) (\d+) (\d+) (\d+)$", output, re.M)
    if len(rows) != 4:
        raise ValueError("expected PL2303 status from four notification pipes")
    binary, header = i14.assemble(nasm, work, source.read_text(encoding="ascii"), "bridge-int14")
    for row in rows:
        rig = i14.Rig(binary, header)
        port = rig.setup((0x3F8, 0, 0, 0), 0)[0] - 1
        rig.attach(0)
        state, *pending = map(int, row)
        rig.setb(0, i14.MSR, state)
        for i, count in enumerate(pending):
            rig.setb(0, i14.MSRCNT + i, count)
        if rig.call(0x03, dx=port)["ax"] & 0xFF != 0xBA:
            raise ValueError("INT 14h 03h did not return the PL2303 modem state and deltas")
        if rig.call(0x03, dx=port)["ax"] & 0xFF != 0xB0:
            raise ValueError("INT 14h 03h did not acknowledge the PL2303 modem deltas")
    print("sermodel: %d PL2303 notifications reached INT 14h 03h AL" % len(rows))


def check_image_entry(command, work, image, suffix):
    # Compile the actual dispatcher and slot layout with only their external
    # dependencies replaced by host probes. The rest of the image is not linked.
    source = image.read_text(encoding="ascii")
    layout = source[source.index("struct rdcu_apish {"):source.index("/* Match rdcucall.inc")]
    first = source.index("static int legacy_status_overlap")
    last = source.index("/* the worker after each pass", first)
    # usb_address opens inside an RDCU_API_V09 block that ends after it.
    entry = "#if RDCU_API_V09\n" + source[first:last]
    refusal = re.search(r"^    if \(r->fn >= RDCU_SER_RESERVED_KICK.*?^    }\n", entry, re.M | re.S)
    if not refusal:
        raise ValueError("expected the native serial refusal")
    fixture = Path(__file__).with_name("serentry.c").resolve()
    flags = command[:next(i for i, arg in enumerate(command) if arg.endswith("sermodel.c"))]
    refused = "0083 direct: status=1 retlen=0 state=3 translations=1 dispatches=1"
    staged = (
        ("stage-only walk admitted", "} else if (legacy_status_overlap(sh, r)) {",
         "} else if (legacy_status_overlap(sh, r) && sh->shell_hi != 0xC9000UL) {",
         "native image entry: legacy payload walk without sideband"),
        ("walk with sideband admitted", "} else if (legacy_status_overlap(sh, r)) {",
         "} else if (legacy_status_overlap(sh, r) && sh->shell_hi != 0xC9400UL) {",
         "native image entry: legacy payload walk with sideband"),
        ("CODE admitted to legacy callers", "} else if (legacy_status_overlap(sh, r)) {",
         "} else if (legacy_status_overlap(sh, r) && sh->shell_hi != 0xC97E0UL) {",
         "native image entry: legacy payload starts at CODE"),
        ("staged PORTS refused", "            return RDCU_API_ADDRESS_UMB;\n", "",
         "native image entry: staged PORTS extents"),
        ("staged PORTS from any caller", " && slot->caller == far_stage &&", " &&",
         "native image entry: staged PORTS request alias"),
    )
    for profile in (0, 1):
        for label, old, new, expected in (("original", None, None, "native image entry: 28 refusals"),
                                          ("altered", refusal[0], "", refused)) + (staged if profile else ()):
            altered = old is not None
            if altered and entry.count(old) != 1:
                raise ValueError("native image entry %s: expected one matching fragment" % label)
            directory = work / ("image-%d-%s" % (profile, label.replace(" ", "-")))
            directory.mkdir(parents=True, exist_ok=True)
            selected = entry.replace(old, new) if altered else entry
            (directory / "serentry.inc").write_text(layout + selected, encoding="ascii")
            exe = directory / ("serentry" + suffix)
            values = dict(dir=directory, exe=exe)
            built = run([arg.replace("-DRDCU_API_V09=1", "-DRDCU_API_V09=%d" % profile).format(**values)
                         for arg in flags] + [str(fixture)], directory)
            if built.returncode:
                raise ValueError("native image entry fixture could not build\n" + built.stdout)
            result = run([exe], directory)
            if result.returncode != int(altered) or result.stdout.strip() != expected:
                raise ValueError("native image entry profile %d, %s:\n%s" %
                                 (profile, label, result.stdout))
            print("native image entry profile %d: %s" %
                  (profile, label + " detected (" + expected + ")" if altered else expected))


def check_callback_headers(command, work, glue, offsets, suffix):
    pinned = Path(next(arg for arg in command if Path(arg).name == "rdcusrpt.c")).parent
    header = (pinned / "rdcusrif.h").read_text(encoding="ascii")
    end = "} UCIF_CALLBACKS;"
    assert header.count(end) == 1
    event = "    void (*RxAssociatedState)(void *, unsigned long, unsigned long, unsigned short);\n"
    span = ("    unsigned long (*RxDataSpan)(void *, unsigned long, const unsigned char *,\n"
            "                                unsigned long, unsigned long, unsigned long, unsigned short);\n")
    size = "\n#include <stddef.h>\n#define UCIF_CALLBACKS_BASE_SIZE offsetof(UCIF_CALLBACKS, RxAssociatedState)\n"
    variants = (
        ("base", "", ""),
        ("extended", event + span, size),
        ("partial", event, size),
        ("unmarked", span, ""),
        ("wrong-shape", event + span.replace("const unsigned char", "unsigned char"), size),
        ("wrong-order", span + event, size),
        ("header-error", "", "\n#error callback header unavailable\n"),
    )
    flags = command[:next(i for i, arg in enumerate(command) if arg.endswith("sermodel.c"))]
    for label, fields, marker in variants:
        directory = work / ("callbacks-" + label)
        headers = directory / "serial"
        headers.mkdir(parents=True, exist_ok=True)
        for include in pinned.glob("*.h"):
            shutil.copyfile(include, headers / include.name)
        (headers / "rdcusrif.h").write_text(header.replace(end, fields + end + marker), encoding="ascii")

        def local_args(args, abi):
            values = dict(dir=directory, exe=directory / ("callbacks" + suffix), glue=glue)
            return [("-I" + str(headers)) if arg.startswith("-I") and Path(arg[2:]) == pinned else
                    arg.replace("-DRDCU_API_V09=1", "-DRDCU_API_V09=%d" % abi).format(**values)
                    for arg in args]

        for profile in (0, 1):
            # Compile the full image glue with the same fatal type diagnostics as
            # the image build. A compiler failure cannot opt into another table.
            compile_flags = [arg for arg in flags if arg != "-DRDCU_SER_MODEL"]
            built = run(local_args(compile_flags, profile) + ["-c", str(glue)], directory)
            if (built.returncode == 0) != (label in ("base", "extended")):
                raise ValueError("callback header %s, profile %d:\n%s" % (label, profile, built.stdout))
        print("callback header %s: %s" % (label, "accepted" if label in ("base", "extended") else "rejected"))

        if label == "extended":
            (directory / "serlayout.h").write_text(offsets, encoding="ascii")
            # The pinned producer still has the base callback contract. Its
            # accept-size check is the only change needed to drive extended
            # DOS opens with the full zero-initialized allocation.
            pinned_units = [Path(arg) for arg in command if Path(arg).parent == pinned]
            for source in pinned_units:
                body = source.read_text(encoding="ascii")
                if source.name == "rdcusrpt.c":
                    old = "cb->Size < sizeof(UCIF_CALLBACKS)"
                    assert body.count(old) == 1
                    body = body.replace(old, "cb->Size < UCIF_CALLBACKS_BASE_SIZE")
                (headers / source.name).write_text(body, encoding="ascii")
            args = [str(headers / Path(arg).name) if Path(arg).parent == pinned else arg
                    for arg in command]
            built = run(local_args(args, 1), directory)
            if built.returncode:
                raise ValueError("extended callback open did not build\n" + built.stdout)
            result = run([directory / ("callbacks" + suffix)], directory)
            if result.returncode:
                raise ValueError("extended callback open failed\n" + result.stdout)
            print("extended callback open: base size with an absent sideband, full size with a reserved sideband")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--nasm", default=None)
    ap.add_argument("--asm", type=Path, required=True)
    ap.add_argument("--glue", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--baseline-only", action="store_true")
    ap.add_argument("command", nargs=argparse.REMAINDER)
    args = ap.parse_args()
    command = args.command
    if command and command[0] == "--":
        command = command[1:]
    if not command:
        ap.error("expected a compile and link command")
    source = args.glue.resolve()
    offsets = layout(args.asm)
    work = args.work.resolve()
    suffix = ".exe" if os.name == "nt" else ""

    def build(name, altered=None, asm_label=None, unit=None, asm_value="3", reject_operand=False):
        directory = work / name
        directory.mkdir(parents=True, exist_ok=True)
        offsets_to_check = offsets
        if asm_label:
            # A different number must fail the C assertion. An expression
            # must fail before it can be mistaken for a numeric operand.
            asm = args.asm.read_text(encoding="ascii")
            asm, replacements = re.subn(r"^(%s[ \t]+equ[ \t]+)\w+" % asm_label,
                                         lambda m: m[1] + asm_value, asm, flags=re.M)
            if replacements != 1:
                raise ValueError(name + ": expected one matching equate")
            copy = directory / args.asm.name
            copy.write_text(asm, encoding="ascii")
            try:
                offsets_to_check = layout(copy)
            except ValueError as exc:
                if not reject_operand or str(exc) != asm_label + ": expected a numeric equate operand":
                    raise
                print(name + ": rejected (" + str(exc) + ")")
                return
            if reject_operand:
                raise ValueError(name + ": expected layout to reject the expression")
        (directory / "serlayout.h").write_text(offsets_to_check, encoding="ascii")
        original = Path(unit) if unit else source
        selected = original
        if altered:
            edits = altered if isinstance(altered[0], tuple) else (altered,)
            orig = original.read_text(encoding="ascii")
            for old, new in edits:
                if orig.count(old) != 1:
                    raise ValueError(name + ": expected one matching fragment")
                orig = orig.replace(old, new)
            selected = directory / original.name
            selected.write_text(orig, encoding="ascii")
        exe = directory / ("sermodel" + suffix)
        values = dict(glue=source if unit else selected, dir=directory, exe=exe)
        built = run([str(selected) if arg == unit else arg.format(**values)
                     for arg in command], directory)
        if asm_label:
            assertion = "RDCU_C_ASSERT(Ser_%s," % asm_label
            line = next((i for i, text in enumerate(offsets_to_check.splitlines(), 1)
                         if text.startswith(assertion)), None)
            if not built.returncode or not line or not re.search(
                    r"serlayout\.h(?:\(%d\)|:%d:)" % (line, line), built.stdout):
                raise ValueError(name + ": expected a layout assertion failure\n" + built.stdout)
            print(name + ": rejected (" + asm_label + " differs from C)")
        elif built.returncode:
            raise ValueError(name + ": compile or link failed\n" + built.stdout)
        return exe, directory

    check_image_entry(command, work, args.asm.with_name("rdcuapid.c"), suffix)
    check_callback_headers(command, work, source, offsets, suffix)
    exe, directory = build("original")
    for options in ([], ["--disabled"]):
        result = run([exe, *options], directory)
        print(result.stdout, end="")
        if result.returncode:
            return 1
        if not options:
            check_modem_status(args.nasm or rdcukit.nasm(), work, args.asm, result.stdout)
    if args.baseline_only:
        return 0

    parser = next(arg for arg in command if Path(arg).name == "rdcusrac.c")
    call_first = ("call-management-first",
                  "if (haveUnion && !(quirks & AC_Q_NO_UNION_NORMAL)) {",
                  "if (haveUnion && !(quirks & AC_Q_NO_UNION_NORMAL) && "
                  "!(haveCm && cmData != c->If.Number)) {",
                  "Union beats Call Management naming storage")
    adapter = next(arg for arg in command if Path(arg).name == "rdcuclad.c")
    view_pointer = ("untranslated-endpoint",
                    "        endpoint = u->Config + offset;\n", "",
                    "alternate 1 selects before opening both original bulk descriptors")
    heap_only_free = ("heap-only-view-free",
                      "RdcuClMemFree(dev->ConfigView);", "RdcuSvcMemFree(dev->ConfigView);",
                      "unbind returns the page-backed configuration view")
    serial_class = next(arg for arg in command if Path(arg).name == "rdcusrcl.c")
    leaked_instance = ("leaked-class-instance",
                       "    UcStopPorts(inst);\n    UcReleaseInst(inst);",
                       "    UcStopPorts(inst);",
                       "all class allocations released without an inline wait")
    twin = next(arg for arg in command if Path(arg).name == "rdcuclch.c")
    quiesced_work = ("quiesced-work",
                     "h->Quiesced || h->InWork || h->Entered != 0 || ChCancelled(h)",
                     "h->InWork || h->Entered != 0 || ChCancelled(h)",
                     "quiesced instance skips Work with cancel clear")
    quiesced_deferred = ("quiesced-deferred", "!h->Quiesced && h->TimerPending", "h->TimerPending",
                         "quiesced instance skips Deferred with a timer due")
    units = {call_first[0]: parser, view_pointer[0]: adapter, heap_only_free[0]: adapter,
             leaked_instance[0]: serial_class, quiesced_work[0]: twin, quiesced_deferred[0]: twin}
    serial_api_alters = (
        ("serial-first-read", "    RdcuClChHoldBulkIn(s->bound, TRUE);\n"
         "    s->rx_gated = s->tx_gated = 1;", "    s->rx_gated = s->tx_gated = 1;",
         "first CDC bulk IN starts after the 115200 line request completes"),
        ("serial-fossil-cancels", "    v->dcb.BaudRate = ser_target(s, b);",
         "    if (b->fe & RDCU_SER_FOSSIL) s->rate_override = 0;\n    v->dcb.BaudRate = ser_target(s, b);",
         "FOSSIL initialization preserves the override"),
        ("serial-flow-cancels", "    v->flow = b->flow;",
         "    v->flow = b->flow;\n    if (v->flow && v->flow != s->last_flow) s->rate_override = 0;",
         "flow change preserves the override"),
        ("serial-purge-cancels", "    if (s->purge_rx != v->purge_rx) {",
         "    if (s->purge_rx != v->purge_rx) {\n        if (v->flow) s->rate_override = 0;",
         "purge preserves the override"),
        ("serial-stale-generation", "        s->rate_gen = b->line_gen;",
         "        s->rate_gen = b->line_ack;",
         "RATE accepts a published line generation before worker acknowledgement"),
        ("g-rate-no-ack", "        b->line_ack = s->rate_gen;\n", "",
         "a line set after RATE cancels the override before the worker"),
        ("serial-stop-cancels", "    ser_rx_discard(s, b);\n    s->tx_in_flight",
         "    ser_rx_discard(s, b);\n    s->rate_override = 0;\n    s->tx_in_flight",
         "stop preserves the configured override"),
        ("serial-restart-ignores", "    v->dcb.BaudRate = ser_target(s, b);",
         "    v->dcb.BaudRate = b->gen > 1 && !s->configured ? b->baud : ser_target(s, b);",
         "restart applies each configured line target"),
        ("serial-partial", "if (n && (!buf || r->buflen < n)) {",
         "if (n && (!buf || r->buflen < n)) { if (buf) out[0] = 0;",
         "PORTS SMALL names the size and writes no bytes"),
        ("serial-seq-cancels", "s->rate_gen == b->line_gen", "s->rate_gen == b->seq",
         "modem changes preserve the override"),
        ("serial-no-wake", "s->rate_due = 1;\n        rdcu_work_wake = 1;", "s->rate_due = 1;",
         "RATE wakes without writing handler fields"),
        ("serial-drops-newer", "            if (ser_pending(s, b)) {",
         "            s->rate_due = 0;\n            if (ser_pending(s, b)) {",
         "newer rate survives a parked settings pass"),
        ("serial-truncated-slot", "        if (r->arg0 >= 2", "        r->arg0 &= 0xFFFF;\n        if (r->arg0 >= 2",
         "RATE validates the complete dword slot"),
    )
    release_open = "    if (status != RDCUCL_OK) {\n        ser_release_rx(s);\n        s->tx_gated = 0;"
    hold_alters = tuple(
        ("open-" + name.lower() + "-hold", release_open,
         "    if (status != RDCUCL_OK) {\n        if (status == " + status + ") return 0;\n"
         "        ser_release_rx(s);\n        s->tx_gated = 0;",
         name + " open clears both gates and the adapter hold")
        for name, status in (("BUSY", "RDCUSR_E_BUSY"), ("GONE", "RDCUCL_E_GONE"),
                             ("PARAM", "RDCUCL_E_PARAM"))
    ) + (
        ("close-holds-rx", "    RdcuSrClose(s->port, RDCUSR_RUN_NONE);\n    ser_release_rx(s);",
         "    RdcuSrClose(s->port, RDCUSR_RUN_NONE);\n    if (!s->bound) ser_release_rx(s);",
         "close before settings release clears both gates and the adapter hold"),
        ("detach-holds-rx", "    RdcuSrClose(s->port, RDCUSR_RUN_NONE);\n    ser_release_rx(s);",
         "    RdcuSrClose(s->port, RDCUSR_RUN_NONE);\n    if (s->bound) ser_release_rx(s);",
         "removal while held clears the local gates"),
        ("quiesce-holds-rx", "        RdcuClChQuiesce(s->bound);\n        ser_release_rx(s);",
         "        RdcuClChQuiesce(s->bound);",
         "quiesce clears both gates and the holds on the retained bindings"),
        ("reset-drops-hold", "            s = f->ResetOps->Restore(f->ResetCtx);",
         "            RdcuClAcHoldBulkIn(f, FALSE);\n            s = f->ResetOps->Restore(f->ResetCtx);",
         "reset keeps bulk IN held until settings finish"),
        ("initial-ep0-short-timeout", "    start = RdcuSvcClockMs();\n    for (;;) {",
         "    timeout_ms /= 2;\n    start = RdcuSvcClockMs();\n    for (;;) {",
         "first line request reaches its EP0 timeout and is cancelled"),
    )
    # Keep the hold when expiry meets a cancellation from the host.
    hold_alters += (
        ("initial-timeout-holds-rx",
         (("    } else if (timed) {\n        s = RDCUCL_E_TIMEOUT;",
           "    } else if (timed) {\n        if (word && dev->HoldBulkIn) dev->HoldBulkIn = 2;\n"
           "        s = RDCUCL_E_TIMEOUT;"),
          ("    dev->HoldBulkIn = hold;", "    if (dev->HoldBulkIn != 2) dev->HoldBulkIn = hold;")),
         None, "initial control timeout releases both gates and retries bulk IN"),
    )
    for name in ("reset-drops-hold", "initial-ep0-short-timeout", "initial-timeout-holds-rx"):
        units[name] = adapter
    units["serial-truncated-slot"] = next(arg for arg in command if Path(arg).name == "rdcuapi.c")
    units["late-session-input"] = adapter
    units["class-keeps-purged-rx"] = next(arg for arg in command if Path(arg).name == "rdcusrpt.c")
    ownership_alters = (
        ("restart-reopens-ended-owner",
         "    if (area->owners[s - ports].live && area->owners[s - ports].gen != b->gen) return 0;\n",
         "", "worker cannot reopen an ended COMM attachment"),
        ("restart-without-identity",
         "        owner->ready = s->vendor == info->Vendor && s->product == info->Product &&\n"
         "            s->iface == info->Interface && ser_same_identity(&s->identity, key);",
         "        owner->ready = 1;", "restart with a changed serial marks loss of identity"),
        ("planned-stop-marks-removal", "        else owner->removal = 1;",
         "        owner->removal = 1;",
         "ordinary stop neither establishes readiness nor marks physical removal"),
        ("planned-stop-edge-omitted", "        if (s->stopping) owner->planned = 1;",
         "        if (s->stopping) (void)owner;",
         "actual detach publishes planned stop evidence before final reply"),
        ("discovery-deadline-extended", "now - ports[i].discovery_since >= window_ms",
         "now - ports[i].discovery_since > window_ms",
         "discovery deadline invalidates an unconfirmed identity"),
        ("rx-before-purge",
         "    if (b->purge_rx != b->applied_rx) {\n        s->rx_blocked = 1;\n        return 0;\n    }\n",
         "", "callback resumed before RX purge snapshot publishes no bytes"),
        ("wake-with-full-modem-queue",
         "                serviced = 0;\n", "",
         "full control queue preserves the deferred modem wake"),
        ("echo-wake-without-pass",
         "    if (poll && (*poll & 0x00FF0000UL)) rdcu_work_wake = 1;",
         "    if (poll) *poll |= *poll << 8;",
         "a tick without a serial pass preserves both wakes"),
        ("held-poll-ticks-serial",
         "    if (ser_poll && (*ser_poll & RDCU_SER_POLL_HELD)) return;\n#endif\n    RdcuClChTick(",
         "#endif\n    RdcuClChTick(",
         "a held poll's tick does no serial work"),
        ("held-poll-serves-serial",
         "    if (ser_poll && (*ser_poll & RDCU_SER_POLL_HELD)) return;\n    serving = 1;",
         "    serving = 1;",
         "a held poll runs no serial pass and echoes nothing"),
        ("echo-wake-for-all-ports",
         "        *ser_poll |= ((u32)passed << 24) & (*ser_poll << 8);",
         "        *ser_poll |= *ser_poll << 8;",
         "the poll echoes the attached port whose serial pass ran"),
        ("keep-wake-after-removal",
         "            if (!b->present)\n                passed |= 1u << i;",
         "            if (!b->present)\n                passed &= ~(1u << i);",
         "removal between mark and pass retires the wake"),
        ("late-session-input", "        p->Own.Owner->StaleInput = 1;\n",
         "",
         "old IN completion cannot enter the new RX ring"),
        ("closed-release-applies-latest",
         "            b->done_seq = s->next.seq;\n            b->reset_ack = s->next.reset;",
         "            b->done_seq = b->seq;\n            b->reset_ack = b->reset;",
         "closed release retires exactly its captured boundary"),
        ("open-reset-applies-latest",
         "            b->done_seq = s->next.seq;\n            if (s->reset_wait) b->reset_ack = s->next.reset;",
         "            b->done_seq = b->seq;\n            if (s->reset_wait) b->reset_ack = b->reset;",
         "parked open reset retires exactly its captured boundary"),
        ("closed-release-drops-resume", "            if (!ser_resume_peer(s)) return 0;\n            ser_close(s);",
         "            ser_close(s);", "closed release sends the owed XON before closing"),
        ("open-reset-keeps-halt", "    b->tx_busy &= ~RDCU_SER_TX_HALTED;\n}",
         "    (void)b;\n}", "open reset clears the old TX halt"),
        ("unlimited-settings-refusal-log",
         "    if (logged && now - last < 1000) return;",
         "    (void)logged; (void)last;",
         "another settings refusal within a second leaves the log count unchanged"),
        ("hard-open-refusal-stays-pending",
         "            b->done_seq = b->seq;\n            b->reset_ack = b->reset;",
         "            (void)b;", "hard class-open refusal settles the reset with the failure gate"),
        ("retry-hard-open-refusal",
         "            b->done_seq = b->seq;\n            return 0;\n        }\n#endif\n        if (!ser_open(s))",
         "        }\n#endif\n        if (!ser_open(s))",
         "a hard failure stays latched until a new reset"),
        ("failed-initialization-releases", "            && !s->settings_failed\n", "",
         "refused initialization completes with the failure bit and keeps the gates"),
        ("closed-release-keeps-tx-state",
         "        owner->tx_core = owner->tx_flight = owner->tx_end = 0;\n        owner->flow = 0;\n",
         "", "closed release clears the old TX counts and flow at the reset snapshot"),
        ("gates-at-snapshot", "        owner->gates = 0;",
         "        owner->gates = RDCU_SERXFER_GATE_INITIAL_RELEASED;",
         "open reset waits for the resume and clears the old TX halt"),
    )
    class_purge = (
        "class-keeps-purged-rx",
        "    if (flags & UCK_PURGE_RX) {",
        "    if ((flags & UCK_PURGE_RX) && p->Chip.Family != AC_FAM_FTDI) {",
        "class purge drops the deferred suffix",
    )
    alterations = (class_purge, *serial_api_alters, *hold_alters, *ownership_alters, *ALTERS, call_first, view_pointer,
                   heap_only_free, leaked_instance, quiesced_work, quiesced_deferred)
    for name, old, new, expected in alterations:
        exe, directory = build(name, old if new is None else (old, new), unit=units.get(name))
        result = run([exe, *(["--disabled"] if name == "bridge-with-noser" else [])], directory)
        if not result.returncode or "FAIL " + expected not in result.stdout:
            raise ValueError(name + ": expected a model failure for " + expected + "\n" + result.stdout)
        print(name + ": rejected (" + expected + ")")
    # The shared code takes the controller's location from each side's own answer: a host's
    # fields are not to be seen there, since the DOS and the Windows driver lay them out apart.
    try:
        build("shared-code-reads-a-host-field",
              ("key->controller = rdcu_ser_bdf(host);", "key->controller = host->bdf;"))
    except ValueError as exc:
        said = [x for x in str(exc).splitlines() if "rdcusrg.c" in x and "bdf" in x]
        if "compile or link failed" not in str(exc) or not said:
            raise
        print("shared-code-reads-a-host-field: rejected (does not compile)")
    else:
        raise ValueError("shared-code-reads-a-host-field: the copy was built")
    asm_alters = (("different-open-bit", "SPF_OPEN"), ("different-pass-op", "SRQ_PASS"),
                  ("different-request-status", "SRQ_STATUS"))
    for name, label in asm_alters:
        build(name, asm_label=label)
    build("request-size-expression", asm_label="SRQ_SIZE", asm_value="12 + 1", reject_operand=True)
    total = len(alterations) + len(asm_alters) + 1
    print("seralter: %d/%d altered copies rejected" % (total, total))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.TimeoutExpired) as exc:
        sys.exit("seralter: " + str(exc))
