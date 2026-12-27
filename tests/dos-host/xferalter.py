#!/usr/bin/env python3
"""Build altered DOS transfer code for the ticket model or the UHCI fixture."""

import argparse
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import altpar


ALTERATIONS = (
    ('allow a second benchmark', 'if (head != NULL) return busy(r, head->consumed ? 2 : 3);',
     'if (0 && head != NULL) return busy(r, head->consumed ? 2 : 3);'),
    ('ignore benchmark after collection during drain', 'if (head != NULL) return busy(r, head->consumed ? 2 : 3);',
     'if (head != NULL && !head->consumed) return busy(r, 3);'),
    ('fallback cancels software-only reads',
     'if (t->pipe != p || t->kind == BENCH || !t->active || t->ready) continue;',
     'if (t->pipe != p || t->kind == BENCH || t->ready) continue;\n'
     '        if (!t->active) { publish(t, RDCU_E_XFERCANCEL, 0); continue; }'),
    ('collateral deadline overrides its cancellation', 'publish(t, t->forced, 0);', 'publish(t, status, 0);'),
    ('submit while fallback drains', 'while (t != NULL && !p->draining && !p->kept',
     'while (t != NULL && !p->kept'),
    ('benchmark overtaken by quota reports IO', 'if (t->kind == BENCH) bench_complete(p, RDCU_E_BUSY, 0);',
     'if (t->kind == BENCH) bench_complete(p, RDCU_E_IO, 0);'),
    ('last detached read leaves handle callable', '        o->state = DRAINING;\n        if (ops->withdraw_complete == NULL) {',
     '        return status;\n        if (ops->withdraw_complete == NULL) {'),
    ('last detached read delays freeing the slot',
     '            o->state = FREE;\n        }', '        }'),
    ('detached slot delays release until a live callback',
     '                if (left->owner != o) continue;',
     '                if (left->owner != o) continue;\n                if (left->active) return status;'),
    ('orphan DMA and slot never reclaimed',
     '        if (t->owner == NULL && t->pages && !t->kept) release(t);',
     '        if (t->owner == NULL && t->pages && t->kept) release(t);'),
    ('detached live DMA released early',
     '                release(left);',
     '                left->active = 0;\n                release(left);'),
    ('wrap comparison', '(now - o->deadline) < RDCU_USB_HANDLE_BIT', 'now >= o->deadline'),
    ('deadline equality', '(now - o->deadline) < RDCU_USB_HANDLE_BIT', '(now - o->deadline) != 0 && (now - o->deadline) < RDCU_USB_HANDLE_BIT'),
    ('IDENT size query', 'if (r->buflen < RDCU_USBIDENT_BYTES)', 'if (r->buflen < RDCU_USBIDENT_BYTES && buf != NULL)'),
    ('IDENT exact capacity', 'if (r->buflen < RDCU_USBIDENT_BYTES)', 'if (r->buflen <= RDCU_USBIDENT_BYTES)'),
    ('IDENT small length', '        r->retlen = RDCU_USBIDENT_BYTES;', '        r->retlen = r->buflen;'),
    ('IDENT transfer limit', 'info.max_transfer > RDCU_USB_DATA_MAX', '0'),
    ('IDENT control limit', 'info.max_control > RDCU_USB_CONTROL_MAX', '0'),
    ('IDENT queue flag', 'if (info.queue_ok) out->flags', 'if (!info.queue_ok) out->flags'),
    ('IDENT owner flag', '    if (o != NULL) out->flags |= RDCU_USB_IDENT_OWNED;', ''),
    ('IDENT exhausted eligible', 'info.eligible && info.generation && o == NULL', 'info.eligible && o == NULL'),
    ('lease minimum', 'lease < RDCU_USB_LEASE_MIN', 'lease < 1'),
    ('lease maximum', 'lease > RDCU_USB_LEASE_MAX', 'lease > 65535UL'),
    ('OPEN flags', '(r->arg2 & RDCU_USB_OPEN_FLAGS_MASK) ||', '0 ||'),
    ('OPEN stale generation', '!info.present || r->arg1 != info.generation', '!info.present'),
    ('OPEN generation exhaustion', '    if (!info.generation) return busy(r, 3);', ''),
    ('OPEN ineligible', '    if (!info.eligible) return RDCU_E_DENIED;', ''),
    ('OPEN expired owner', '        expire(o, now);\n        return busy', '        return busy'),
    ('OPEN drain reason', 'o->state == DRAINING ? 2 : 1', '1'),
    ('OPEN table capacity', 'i == RDCU_XFER_OPENS || last_handle', 'i == RDCU_XFER_OPENS - 1 || last_handle'),
    ('handle exhaustion', 'last_handle == RDCU_USB_HANDLE_BIT - 1UL', '0'),
    ('handle marker', 'RDCU_USB_HANDLE_BIT | ++last_handle', '++last_handle'),
    ('default lease', 'lease ? lease : RDCU_USB_LEASE_DEFAULT', 'lease ? lease : 59'),
    ('renewal', '    if (!r->arg1) {\n        o->deadline = ops->now_ms() + o->lease_ms;',
     '    if (!r->arg1) {\n        o->deadline += 1;'),
    ('CLOSE revocation', '    o->state = DRAINING;\n    return RDCU_E_OK;', '    return RDCU_E_OK;'),
    ('CLOSE immediate drain', '    o->state = DRAINING;\n    return RDCU_E_OK;', '    o->state = DRAINING;\n    (void)retire(o);\n    return RDCU_E_OK;'),
    ('absence revocation', 'if (o->state == OWNED) o->state = DETACHED;', 'if (o->state == OWNED) o->state = OWNED;'),
    ('absence drain', 'o->state == DRAINING || o->state == DETACHED', 'o->state == DRAINING'),
    ('stop revocation', 'if (owners[i].state == OWNED || owners[i].state == DETACHED) owners[i].state = DRAINING;', '(void)i;'),
    ('refunction revocation', '    o->state = DRAINING;\n    /* The upcall', '    return 1;\n    /* The upcall'),
    ('refunction waits', '    return retire(o);', '    (void)retire(o);\n    return 1;'),
    ('stale owner generation', '!info.present || info.generation != o->generation', '!info.present'),
    ('drain proof', 'ops->withdraw_complete != NULL && !ops->withdraw_complete(o->id, o->generation)', '0'),
    ('drain presentation', '!ops->withdraw_complete(o->id, o->generation)', '!ops->withdraw_complete(o->id, o->generation + 1)'),
    ('active alternate', 'p[3] == 0;', 'p[3] <= 1;'),
    ('endpoint match', 'p[2] == number) {', '1) {'),
    ('isochronous restriction', 'attributes == 0 || attributes == 1', 'attributes == 0'),
    ('bulk and periodic domain', 'p->domain == domain) count++;', '1) count++;'),
    ('bulk limit', '#define BULK_LIMIT 4', '#define BULK_LIMIT 5'),
    ('standard status length', 'r->buflen == 2 && index', 'index'),
    ('standard status value', 'ok = !value && r->buflen == 2', 'ok = r->buflen == 2'),
    ('standard status index width', '== 2 && index <= 255 &&\n             (kind || !index) && recipient(c, kind, index)', '== 2 &&\n             (kind || !index) && recipient(c, kind, index & 255)'),
    ('configuration descriptor index', 'case 2: ok = ordinal < c->configurations && !index;', 'case 2: ok = !index;'),
    ('configuration descriptor wIndex', 'case 2: ok = ordinal < c->configurations && !index;', 'case 2: ok = ordinal < c->configurations;'),
    ('device descriptor index', 'case 1: ok = !ordinal && !index;', 'case 1: ok = !index;'),
    ('device descriptor wIndex', 'case 1: ok = !ordinal && !index;', 'case 1: ok = !ordinal;'),
    ('string language index', 'ordinal ? index != 0 : index == 0', 'ordinal ? 1 : index == 0'),
    ('string zero index', 'ordinal ? index != 0 : index == 0', 'ordinal ? index != 0 : 1'),
    ('qualifier index', 'case 6: ok = c->qualifier && !ordinal && !index;', 'case 6: ok = c->qualifier && !index;'),
    ('other speed index', 'case 7: ok = c->qualifier && ordinal < *c->other_configurations && !index;', 'case 7: ok = c->qualifier && !index;'),
    ('get configuration wIndex', 'ok = !kind && !value && !index && r->buflen == 1;', 'ok = !kind && !value && r->buflen == 1;'),
    ('get configuration value', 'ok = !kind && !value && !index && r->buflen == 1;', 'ok = !kind && !index && r->buflen == 1;'),
    ('get configuration recipient', 'ok = !kind && !value && !index && r->buflen == 1;', 'ok = !value && r->buflen == 1;'),
    ('get interface index', 'kind == 1 && !value && index <= 255 && r->buflen == 1 && recipient(c, kind, index)', 'kind == 1 && !value && r->buflen == 1 && recipient(c, kind, index & 255)'),
    ('standard direction', 'return (type & 128) && ok ?', 'return ok ?'),
    ('standard policy', '        return RDCU_E_DENIED;\n    }\n    return (type', '        return RDCU_E_OK;\n    }\n    return (type'),
    ('short completion suppressed', 'if (!t->ready) return RDCU_E_PENDING;', 'if (!t->ready || t->actual < t->length) return RDCU_E_PENDING;'),
    ('SMALL equality', 'r->buflen < t->actual', 'r->buflen <= t->actual'),
    ('SMALL required length', 'r->retlen = t->actual;\n            return RDCU_E_SMALL;', 'r->retlen = r->buflen;\n            return RDCU_E_SMALL;'),
    ('bound 512 inclusive', 't->actual > 512', 't->actual >= 512'),
    ('unapproved copy', '(bounded || !(r->arg2 & RDCU_USB_POLL_LARGE))', 'bounded'),
    ('copy while held', '(bounded || !(r->arg2 & RDCU_USB_POLL_LARGE))', '!(r->arg2 & RDCU_USB_POLL_LARGE)'),
    ('forget to copy OUT', 'if (!in && r->buflen) copy_bytes(bounce(t), buf, r->buflen);', ''),
    ('forget to copy IN', 'if (t->actual) copy_bytes(buf, bounce(t), t->actual);', ''),
    ('single outstanding', 'if (first != NULL && (kind != READQ || first->kind != READQ)) return busy(r, 3);', ''),
    ('halt enforcement', 'if (p->halted && kind != RESET) return p->halt_status;', ''),
    ('queued IO leaves the pipe running', 'status == RDCU_E_USBSTALL || queue_error',
     'status == RDCU_E_USBSTALL'),
    ('IO halts a one-active pipe', 't->kind == READQ && p->queue_ok && !t->kept && status == RDCU_E_IO',
     't->kind == READQ && !t->kept && status == RDCU_E_IO'),
    ('SINGLE completion IO halts a queued pipe',
     'queue_error = t->kind == READQ && p->queue_ok',
     'queue_error = (t->kind == READQ || t->kind == SINGLE) && p->queue_ok'),
    ('queued completion IO needs active successors',
     'queue_error = t->kind == READQ && p->queue_ok',
     'queue_error = t->kind == READQ && p->active && p->queue_ok'),
    ('failed reset clears halt', 'if (status == RDCU_E_OK) p->halted = p->halt_status = 0;',
     'p->halted = p->halt_status = 0;'),
    ('submit refusal IO halts a queued pipe',
     'if (status == RDCU_E_USBSTALL && p->ep) halt_pipe(t, status);',
     'if ((status == RDCU_E_USBSTALL || (status == RDCU_E_IO && t->kind == READQ && p->queue_ok)) && p->ep) halt_pipe(t, status);'),
    ('read refusal forgets the halt status', 'return p->halt_status;', 'return RDCU_E_USBSTALL;'),
    ('later IO overwrites an earlier halt status', '        p->halt_status = status;\n    }',
     '    }\n    p->halt_status = status;'),
    ('older IO does not move the halt boundary', 'p->stall_after = stalled->number;',
     'if (!p->halted) p->stall_after = stalled->number;'),
    ('forced status masks a raw queue IO', '!t->kept && status == RDCU_E_IO;',
     '!t->kept && !t->forced && status == RDCU_E_IO;'),
    ('OK overcount halts the queue',
     '    queue_error = t->kind == READQ && p->queue_ok && !t->kept && status == RDCU_E_IO;\n'
     '    if (t->kept || actual > t->length) status = RDCU_E_IO;',
     '    if (t->kept || actual > t->length) status = RDCU_E_IO;\n'
     '    queue_error = t->kind == READQ && p->queue_ok && !t->kept && status == RDCU_E_IO;'),
    ('halt drain skips other pipes', '            drain_halted_pipe(p);\n            continue;',
     '            drain_halted_pipe(p);\n            return;'),
    ('halt not cleared', 'if (status == RDCU_E_OK) p->halted = p->halt_status = 0;', ''),
    ('draining pipe released', 'p->kept || (p->draining && p->active)', 'p->kept'),
    ('short OUT count dropped', 'if (status == RDCU_E_OK || status == RDCU_E_BUSY) r->retlen = t->actual;', 'if (status == RDCU_E_OK && t->in) r->retlen = t->actual;'),
    ('deadline default shrunk', 'timeout ? timeout : 5000UL', 'timeout ? timeout : 4999UL'),
    ('deadline equality lost', 'if ((now - t->deadline) < RDCU_USB_HANDLE_BIT) cancel_ticket',
     'if ((now - t->deadline - 1) < RDCU_USB_HANDLE_BIT) cancel_ticket'),
    ('core busy published', '} else if (status != RDCU_E_BUSY) {', '} else {'),
    ('cancel fallback skipped', 'if (!io->cancel_one(t->pipe->core, (unsigned)(t - tickets))) stop_pipe(t->pipe);',
     '(void)io->cancel_one(t->pipe->core, (unsigned)(t - tickets));'),
    ('ordinary completion overrides cancellation', 't->forced && !t->kept ? t->forced : status', 'status'),
    ('detach retains OUT', 't->in && t->kind != BENCH && t->ready', 't->kind != BENCH && t->ready'),
    ('detach loses IN', 'preserve && detached_result(t)', '0 && detached_result(t)'),
    ('detached lease renewed', 'if (!r->arg1) return RDCU_E_NODEV;', 'if (!r->arg1) return RDCU_E_OK;'),
    ('kept result success', 'if (t->kept || actual > t->length)', 'if (actual > t->length)'),
    ('unsubmitted read waits on a kept pipe', '                publish(waiting, RDCU_E_IO, 0);',
     '                (void)waiting;'),
    ('kept pipe fails unsubmitted reads on other pipes', 'waiting->pipe == p && waiting->kind == READQ',
     'waiting->kind == READQ'),
    ('only the marked read is kept', 'if (kept) keep(t);',
     'if (kept && (t->kind != READQ || t->cancel_sent)) keep(t);'),
    ('kept pipe reopened', 'p->kept || (p->draining && p->active)', 'p->draining && p->active'),
    ('kept buffer returned', 'if (t->kept) return;', ''),
    ('one page minimum dropped', 'length + RDCU_XFER_OVERHEAD + PAGE_BYTES - 1', 'length + PAGE_BYTES - 1'),
    ('release unread buffer', 'if (!t->consumed || t->active) return;', 'if (t->active) return;'),
    ('64 KB boundary removed', 'if (length > 0x10000UL - (dma & 0xFFFFUL)) continue;', ''),
    ('open wait bypasses postcheck', '        } else if (!ready_to_issue(t, ops->now_ms())) return;', '        }'),
    ('open wait uses stale time', '        } else if (!ready_to_issue(t, ops->now_ms())) return;',
     '        } else if (!ready_to_issue(t, now)) return;'),
    ('reset wait uses stale time', 'if (!ready_to_issue(t, ops->now_ms()) || status == RDCU_E_BUSY)',
     'if (!ready_to_issue(t, now) || status == RDCU_E_BUSY)'),
    ('owners share a stale clock', '        now = ops->now_ms();\n        expire(o, now);\n        if (o->state == DETACHED',
     '        if (i == 0) now = ops->now_ms();\n        expire(o, now);\n        if (o->state == DETACHED'),
    ('reset keeps stale handles', 'for (i = 0; i < PIPE_COUNT; i++) o->pipes[i].core = NULL;\n}\n\nvoid rdcu_xfer_stop',
     '(void)i;\n}\n\nvoid rdcu_xfer_stop'),
    ('stuck ticket still owns its pipe and owner', 'if (o->gone && t->active && t->kept)', 'if (0)'),
    ('worker skips quota recheck', 'if (p->limit && !p->charged && !pipe_room(p->domain, p->limit))', 'if (0)'),
    ('software pipe consumes quota', 'p->charged && p->limit == limit && p->domain == domain',
     'p->used && p->limit == limit && p->domain == domain'),
    ('kept leaves ready TIMEOUT', 'if (t->ready && !t->consumed) {', 'if (t->ready && t->status == RDCU_E_OK) {'),
    ('malformed qualifier populates cache', 'd[0] == 10 && d[1] == 6 ? d[8] : 0', 'd[8]'),
    ('short qualifier populates cache', '&& actual >= 10)', '&& actual >= 9)'),
    ('other speed uses current-speed count', 'ordinal < *c->other_configurations', 'ordinal < c->configurations'),
    ('reservation ignored', 'reason = 4;\n            break;', 'reason = 3;\n            break;'),

    ('periodic cap raised', '#define PERIODIC_LIMIT 2', '#define PERIODIC_LIMIT 3'),
    ('unsubmitted page charges kept', 't->pages && t->domain == domain && t->submitted',
     't->pages && t->domain == domain'),
    ('released slots still look submitted', '    t->submitted = 0;', ''),
    ('only active DMA kept', 't->pages && t->domain == domain && t->submitted',
     't->active && t->domain == domain'),
    ('copy accepts a replacement handle', 'o->state != OWNED || o->handle != r->arg0', 'o->state != OWNED'),
    ('a halt forces older accepted transfers', 't->number <= stalled->number ||', ''),
    ('halt cancels the whole pipe before older notices', '            drain_halted_pipe(p);', '            stop_pipe(p);'),
    ('benchmark leaks internal bandwidth status', 'bench_complete(t->pipe, status == RDCU_XFER_NOBW ? RDCU_E_BUSY : status, 0)',
     'bench_complete(t->pipe, status, 0)'),
    ('periodic bandwidth refusal lost', 'else if (status == RDCU_XFER_NOBW) publish(t, RDCU_E_BUSY, 6);',
     'else if (status == RDCU_XFER_NOBW) publish(t, RDCU_E_IO, 0);'),
    ('periodic drain does not hold charge', 'p->charged && p->limit == limit && p->domain == domain',
     'p->charged && !p->draining && p->limit == limit && p->domain == domain'),
    ('READQ accepts OUT', 'if (!in) return RDCU_E_BADARG;', 'if (0) return RDCU_E_BADARG;'),
    ('READQ reduced capacity', 'return count < QUEUE_DEPTH;', 'return count < QUEUE_DEPTH - 1;'),
    ('READQ unlimited capacity', 'return count < QUEUE_DEPTH;', 'return count <= QUEUE_DEPTH;'),
    ('ready reads excluded from occupancy', 'tickets[i].owner == o && tickets[i].kind == READQ',
     'tickets[i].owner == o && !tickets[i].ready && tickets[i].kind == READQ'),
    ('out-of-order poll consumes ready result', 'if (first != t) {', 'if (first != t && !t->ready) {'),
    ('out-of-order reply loses oldest', 'r->retlen = first->number;', 'r->retlen = t->number;'),
    ('READQ reverse order', 't->number < first->number', 't->number > first->number'),
    ('READQ one-active ignored', '(!p->active || p->queue_ok)', '1'),
    ('READQ hardware queue disabled', '(!p->active || p->queue_ok)', '(!p->active)'),
    ('READQ retry gives up after BUSY', '} else if (status != RDCU_E_BUSY) {',
     '} else if (status != RDCU_E_BUSY || t->kind == READQ) {'),
    ('READQ timeout overrides halt cancellation', ' && !(t->kind == READQ && t->pipe->halted && t->number > t->pipe->stall_after)', ''),
    ('READQ late result beats halt', 'if (t->active) t->forced = RDCU_E_XFERCANCEL;',
     'if (t->active) t->forced = RDCU_E_OK;'),
    ('READQ software survives stall', 'else publish(t, RDCU_E_XFERCANCEL, 0);',
     'else publish(t, RDCU_E_IO, 0);'),
    ('bench wrong endpoint', 'if (attributes != 2 || buf == NULL)', 'if (buf == NULL)'),
    ('bench zero length', 'if (!length || length > RDCU_USB_DATA_MAX', 'if (length > RDCU_USB_DATA_MAX'),
    ('bench oversized length', 'length > RDCU_USB_DATA_MAX || !bench.count', 'length > RDCU_USB_DATA_MAX + 1UL || !bench.count'),
    ('bench zero count', '|| !bench.count ||', '||'),
    ('bench oversized count', 'bench.count > 65535UL', 'bench.count > 65536UL'),
    ('bench oversized depth', 'bench.depth > QUEUE_DEPTH', 'bench.depth >= QUEUE_DEPTH - 5'),
    ('bench reserved field', '|| bench.reserved)', ')'),
    ('bench timeout ceiling', 'bench.timeout_ms > RDCU_USB_TIMEOUT_MAX', 'bench.timeout_ms > RDCU_USB_TIMEOUT_MAX + 1UL'),
    ('bench default deadline', 'bench.timeout_ms : 30000UL;', 'bench.timeout_ms : 29999UL;'),
    ('bench reserves less than depth', 'depth = bench.depth;', 'depth = 1;'),
    ('bench reserves only up to count', 'depth = bench.depth;',
     'depth = bench.depth < bench.count ? bench.depth : (unsigned)bench.count;'),
    ('bench leaked partial reservation', 'while (n) {\n        struct ticket *t = slots[--n];',
     'while (n > 1) {\n        struct ticket *t = slots[--n];'),
    ('bench OUT uninitialized', 'if (!in) zero_slots(slots, depth, length);', 'if (in) zero_slots(slots, depth, length);'),
    ('bench SMALL off by one', 'r->buflen < RDCU_USBBENCH_RESULT_BYTES', 'r->buflen <= RDCU_USBBENCH_RESULT_BYTES'),
    ('bench SMALL ignored', 'r->buflen < RDCU_USBBENCH_RESULT_BYTES', 'r->buflen + 1 < RDCU_USBBENCH_RESULT_BYTES'),
    ('bench wrong POLL result extent', 'r->retlen = RDCU_USBBENCH_RESULT_BYTES;', 'r->retlen = 0;'),
    ('bench last callback skipped', 'if (b->remaining || p->active) return;', 'if (b->remaining) return;'),
    ('bench short successes inflated', 'b->result.bytes_moved += actual;', 'b->result.bytes_moved += b->head->length;'),
    ('bench completion count forgotten', 'b->result.completed++;', ''),
    ('bench peak not tracked', 'b->result.peak_active = p->active;', 'b->result.peak_active = 1;'),
    ('bench unaccepted attempt decrements count', 'b->remaining--;', 'b->remaining -= 2;'),
    ('bench includes wait before first submit', 'b->started = ops->now_ms();', 'b->started = t->deadline - 30000UL;'),
    ('bench timeout uses late tick sample', 'RDCU_E_XFERTIMEOUT, head->deadline);', 'RDCU_E_XFERTIMEOUT, now);'),
    ('bench reuses stale pipe cancellation', 'if (!p->active) p->draining = p->cancel_all = 0;',
     'if (!p->active && p->bench.head == NULL) p->draining = p->cancel_all = 0;'),
    ('bench ignores cancellation', 'else if (head->cancel_requested)', 'else if (0)'),
    ('bench discard parked slot on terminal error', 'if (b->head->ready || b->head->consumed) return;\n    b->result.status',
     'if (b->head->ready || b->head->consumed || status == RDCU_E_IO) return;\n    b->result.status'),
    ('bench ignores one-active core', '(p->active && !p->queue_ok) || !bench_ready(p, now)',
     '!bench_ready(p, now)'),
    ('bench ignores terminal submit refusal', '        submit_error(t, status);\n        if (status == RDCU_E_USBSTALL',
     '        if (status == RDCU_E_USBSTALL'),

)


UHCI_ALTERATIONS = (
    ('UHCI submit PARAM maps to IO',
     'case RDCU_E_PARAM: return RDCU_E_BADARG;',
     'case RDCU_E_PARAM: return RDCU_E_IO;'),
    ('UHCI completion reports the requested length',
     'reply(x->Status), (u32)x->Actual, 0);',
     'reply(x->Status), (u32)x->Length, 0);'),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    altpar.add_arguments(parser)
    parser.add_argument("--min-copies", type=int, default=120)
    parser.add_argument("--uhci", action="store_true", help="test altered rdcuxfd.c with uhcixfer")
    parser.add_argument("--src", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("cmd", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    alterations = UHCI_ALTERATIONS if args.uhci else ALTERATIONS
    program = "uhcixfer" if args.uhci else "xfermodel"
    if not args.uhci and len(alterations) < args.min_copies:
        parser.error("expected at least %d altered copies" % args.min_copies)
    command = args.cmd[1:] if args.cmd[:1] == ["--"] else args.cmd
    if not command:
        parser.error("a compile command is required")
    work = args.work.resolve()
    original = args.src.read_text(encoding="ascii")

    def one(item):
        number, (label, old, new) = item
        if original.count(old) != 1:
            print("xferalter: expected one source match for " + label)
            return 1
        directory = work / ("%02d" % number)
        directory.mkdir(parents=True, exist_ok=True)
        src = directory / args.src.name
        exe = directory / (program + (".exe" if os.name == "nt" else ""))
        src.write_bytes(original.replace(old, new).encode("ascii"))
        cmd = [part.format(src=src, exe=exe, dir=directory) for part in command]
        built = altpar.run(cmd, cwd=directory, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if built.returncode:
            print("xferalter: %s failed to build\n%s" % (label, built.stdout.decode("ascii", "replace")))
            return 1
        run = altpar.run([str(exe)], cwd=directory, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        prefix = (program + ": FAIL ").encode("ascii")
        failure = next((line for line in run.stdout.splitlines() if line.startswith(prefix)), None)
        if run.returncode != 1 or failure is None:
            print("xferalter: %s did not fail a check (exit %d)" % (label, run.returncode))
            return 1
        if args.uhci:
            print("xferalter: %s caught: %s" % (label, failure.decode("ascii", "replace")))
        return 0

    results = altpar.run_ordered(one, list(enumerate(alterations, 1)), altpar.jobs_from(args))
    if results is None:
        return 130
    bad = sum(bool(result) for result in results)
    print("xferalter: %d altered copies, %d missed" % (len(alterations), bad))
    return int(bool(bad))


if __name__ == "__main__":
    sys.exit(main())
