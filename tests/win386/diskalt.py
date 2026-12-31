"""Run the forwarded disk request model (diskmod.c), and its altered copies.

Design record 0010, sections 9 and 21. The model links the request path, the
block layer with its storage side, the start and the stop as the image has
them. Each altered copy must fail the check named beside it.
"""

import argparse
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests"))
import altpar  # noqa: E402

MODEL = Path(__file__).with_name("diskmod.c")
FAKE = MODEL.with_name("stopfake.h")
VXD = ("rdcuvexe.c", "rdcuvstp.c", "rdcuvirq.c", "rdcuvsvc.c", "rdcuvsyn.c", "rdcuvrun.c", "rdcuvpol.c",
       "rdcuvdsk.c", "rdcuvfwd.c", "rdcuvpart.c",
       "rdcuvsft.c")
SHARED = (ROOT / "src/dos/rdcustor.c", *(ROOT / "src/common" / name for name in ("rdcublk.c", "rdcucdl.c", "rdcucdx.c")))
CLASS = ("src/common/rdcuclut.c", "src/common/rdcuscmd.c", "src/basic/storage/rdcumssv.c",
         "src/basic/cdrom/rdcucdco.c", "src/basic/cdrom/rdcucdmc.c")
DRIVE = "tests/host/rdcucdtf.c"         # the fake MMC drive of the CD scenarios (diskcd.h)
SCENARIOS = ("reads-and-writes", "refusals", "missed", "restless", "restless-missed", "other-first",
             "likeness-first", "twins", "late-twin", "moved", "no-place", "equal-rows", "unread", "likeness", "changed",
             "pulled", "hung", "vm-ends", "nested", "write-lost", "write-dropped", "handed", "handed-twin", "bios", "bios-twin", "bios-moved", "bios-other", "flush-fails", "gone-at-the-stop", "stop-after-hung", "one-limit", "late-flush", "core-dies",
             "cd-reads", "cd-audio", "cd-refusals", "cd-change", "cd-lost-answer", "cd-hung", "cd-units", "cd-stranger",
             "cd-missed", "cd-beside-a-disk", "no-buffer",
             "api-none", "api-refused", "api-left-out", "api-part", "api-ring", "api-machines", "api-tree", "uas-hold",
             "nvme", "nvme-other")

# name: (file, text, replacement, the check that must fail, scenario). A fragment
# of rdcustor.c is altered beside it.
ALTERATIONS = {
    "an-nvme-disk-not-given-its-unit": ("rdcuvsto.c", "    give(d, units);\n    back.nv_attached |= 1UL << i;", "    (void)i;",
                                        "unit(0)[U_STATE] == 1", "nvme"),
    "no-wait-for-an-nvme-start": ("rdcuvsto.c", " || (rdcu_vnvm && rdcu_vnvm->busy()))", ")", "unit(0)[U_STATE] == 1", "nvme"),
    "an-nvme-disk-left-without-a-letter": ("rdcuvsto.c", "        if (d && !(back.nv_attached & (1UL << i))) blk_attach(d);",
                                           "        (void)d;", "unit(1)[U_STATE] & 1", "nvme-other"),
    "serve-without-the-buffer": ("rdcuvdsk.c", "    return data != NULL;", "    return 1;", "!rdcu_vdisk_prepare", "no-buffer"),
    "a-page-short": ("rdcuvdsk.c", "(RDCU_FWD_PAYLOAD_MAX / 4096)", "(RDCU_FWD_PAYLOAD_MAX / 4096 - 1)", "pages * 4096", "reads-and-writes"),
    "one-sector-off": ("rdcurw.c", "hi32(lba), l, cnt);", "hi32(lba), l + 1, cnt);",
                       "", "reads-and-writes"),
    "success-for-a-failed-write": ("rdcuvdsk.c", "                status = given_up_status(packet[2]);",
                                   "                status = 0x0100;", "== 0x810A", "hung"),
    "no-limit": ("rdcuvdsk.c", "run(KIND_DOS, RDCU_DISK_MS)", "run(KIND_DOS, 10 * RDCU_DISK_MS)",
                 "fake_us - before", "hung"),
    "retry-after-giving-up": ("rdcustor.c", "return rdcu_vdisk_given_up() ? -2 : sd_rw", "return 0 ? -2 : sd_rw",
                              "sticks[0].commands == before + 2", "hung"),
    "read-into-the-driver": ("rdcuvfwd.c", "    if ((access & RDCU_FWD_OUT) && bytes &&", "    if (0 &&",
                             "RESIDENT * 16", "refusals"),
    "past-the-address-space": ("rdcuvfwd.c", "bytes > V86_END - linear", "0", "", "refusals"),
    "more-than-the-buffer": ("rdcuvfwd.c", "    if (bytes > RDCU_FWD_PAYLOAD_MAX)", "    if (0)", "", "refusals"),
    "serve-a-track-read": ("rdcuvfwd.c", "    default:\n        return RDCU_E_UNSUPPORTED;\n    }\n    if (s[2]",
                           "    default:\n        bytes = 0;\n        break;\n    }\n    if (s[2]", "p[3] == 3", "refusals"),
    "forget-the-count": ("rdcuvdsk.c", "        not_moved(packet);", "", "packet_count() == 0", "refusals"),
    "answer-before-the-disk-is-back": ("rdcuvdsk.c", "request.state != REQUEST_POSTED || awaited()", "request.state != REQUEST_POSTED",
                                       "", "other-first"),
    "changed-for-the-same-disk": ("rdcuvsto.c", "    u->state = (u8)((u->state & ~mark) |", "    if (0) u->state = (u8)((u->state & ~mark) |",
                                  "unit(0)[U_STATE] == 1", "reads-and-writes"),
    "same-for-another-volume": ("rdcuvsto.c", "    if (!same_volume(u, &back.was[unit])) return;", "",
                                "(unit(0)[U_STATE] & 3) == 3", "changed"),
    "drop-a-write-as-done": ("rdcuvsto.c", "        cb->units[packet[1]].state &= ~US_DROPW;", "        ;",
                             "== 0x810F", "changed"),
    "carry-left-clear": ("rdcuvdsk.c", "    low = (u8)((low & ~1u) | carry);", "    low = (u8)(low & ~1u);",
                         "(flags[0] & 1U)", "bios"),
    "a-head-past-the-geometry": ("rdcuvdsk.c", " || (client[CLIENT_EDX] >> 8 & 0xFF) >= heads", "",
                                 "bios(0x03, 1, 1, 16, BUFFER) == 1", "bios"),
    "a-sector-past-the-track": ("rdcuvdsk.c", "(cx & 0x3F) > sectors ||", "", "bios(0x03, 1, 18, 0, BUFFER) == 1", "bios"),
    "second-piece-at-the-first": ("rdcuvdsk.c", "        lba += piece;", "", "", "bios"),
    "flush-with-the-entry-open": ("rdcuvdsk.c", "    offer->result.v86_entry.offset = 0;\n    offer->result.v86_entry.segment = 0;\n    if",
                                  "    if", "!block.result.v86_entry.segment", "flush-fails"),
    "flush-beside-a-command": ("rdcuvdsk.c", "    if (request.state != REQUEST_IDLE) {\n        drained = 0;", "    if (0) {\n        drained = 0;",
                               "", "stop-after-hung"),
    "a-limit-each-for-the-command-and-the-caches": ("rdcuvdsk.c", "run(KIND_FLUSH, limit - spent)", "run(KIND_FLUSH, limit)",
                                                    "RDHO_EXIT_SAFE : RDHO_EXIT_RETAIN", "one-limit"),
    "a-period-caught-up-takes-the-caches'-time": ("rdcuvdsk.c", "limit = rdcu_clock_span(RDCU_FLUSH_MS)", "limit = RDCU_FLUSH_MS",
                                                  "RDHO_EXIT_SAFE : RDHO_EXIT_RETAIN", "late-flush"),
    "reuse-an-abandoned-buffer": ("rdcuvdsk.c", "owner || request.state != REQUEST_IDLE || !open", "owner || !open",
                                  "fake_us - before < 1000UL", "hung"),
    "take-a-buffer-in-use": ("rdcuvdsk.c", "    if (owner || request.state", "    if (request.state", "", "nested"),
    "keep-a-lost-call's-buffer": ("rdcuvdsk.c", "    if (owner && owner_vm == vm)\n        owner = 0;", "    (void)vm;",
                                  "== 0x0100", "vm-ends"),
    "give-any-vm's-buffer-away": ("rdcuvdsk.c", "    if (owner && owner_vm == vm)", "    if (owner)",
                                  "== 0x8102", "vm-ends"),
    "copy-to-a-vm-that-is-gone": ("rdcuvdsk.c", "    if (runs(c->vm)) {\n        if (!status", "    {\n        if (!status",
                                  "!vm_gone", "vm-ends"),
    "enter-without-looking": ("rdcuvdsk.c", "    if (runs(vm)) {\n        c.vm", "    if (1) {\n        c.vm", "!vm_gone", "vm-ends"),
    "a-vm-no-longer-executeable": ("rdcuvdsk.c", "    return rdcu_vmm_vm_valid(vm) &&\n           !(", "    return rdcu_vmm_vm_valid(vm) || 0 && !(",
                                   "!copies && !runs_on", "vm-ends"),
    "return-to-a-vm-that-is-gone": ("rdcuvdsk.c", "    on = runs(vm);", "    on = 1;", "!runs_on", "vm-ends"),
    "copy-under-the-guard": ("rdcuvdsk.c", "            for (i = 0; i < sizeof(packet); ++i)\n                request.packet[i] = packet[i];",
                             "            (void)rdcv_sync_begin();\n            (void)get(c, request.packet, at, length);\n            (void)rdcv_sync_end();",
                             "critical && !sync_held", "reads-and-writes"),
    "leave-the-critical-section": ("rdcuvdsk.c", "    rdcu_vmm_end_critical();\n    return on;", "    return on;",
                                   "critical == depth", "reads-and-writes"),
    "data-with-an-error": ("rdcuvdsk.c", "(plan.access & RDCU_FWD_OUT) && !(packet[4] & 0x80))\n",
                           "(plan.access & RDCU_FWD_OUT))\n", "all_bytes", "refusals"),
    "read-past-the-packet": ("rdcuvdsk.c", "packet[0] < sizeof(packet) ? packet[0] : sizeof(packet)", "sizeof(packet)",
                             "p[3] == 0x0C", "refusals"),
    "answer-into-the-driver": ("rdcuvdsk.c", "rdcu_fwd_span(&c->limits, at, length, RDCU_FWD_OUT) != RDCU_E_OK ||", "0 ||\n       ",
                               "!sticks[0].writes", "refusals"),
    "edd-into-the-driver": ("rdcuvdsk.c", "    if (rdcu_fwd_span(&c->limits, linear, bytes, RDCU_FWD_OUT) != RDCU_E_OK)\n        return 0;", "",
                            "p[4] == 0", "bios"),
    "short-edd-packet": ("rdcuvdsk.c", " || block[0] < 16", "", "== 1 && same_images", "bios"),
    "decide-at-once": ("rdcuvsto.c", "now - back.stirred >= RDCU_SETTLE_MS ||", "n != 0 ||", "", "missed"),
    "wait-for-ever": ("rdcuvsto.c", "        now - back.opened >= RDCU_RETURN_MS) settle();", "        0) settle();", "", "restless-missed"),
    "wait-when-all-are-back": ("rdcuvsto.c", "(back.units == 0 && back.bios == 0 && back.cds == 0) ||", "", "(unit(1)[U_STATE] & 3) == 3",
                               "other-first"),
    "serve-once-settled": ("rdcuvsto.c", "        look(i);\n    }\n    now = OsTimeMs();",
                           "        if (OsTimeMs() - back.stirred < RDCU_SETTLE_MS) back.looked[i] = 0; else look(i);\n    }\n    now = OsTimeMs();",
                           "", "restless"),
    "serve-another-bios-disk": ("rdcuvsto.c", "row->key != d->key || row->key2 != d->key2 || ", "",
                                  "== 0x80", "bios-other"),
    "letter-to-its-likeness": ("rdcuvsto.c", "row->key2 == d->key2 && row->crc == d->crc0 &&", "row->key2 == d->key2 &&",
                               "== answer", "likeness"),
    "letter-at-any-port": ("rdcuvsto.c", "            row->port == port && row->route == route && unit_alone", "            row->route == route && unit_alone",
                           "", "twins"),
    "letter-at-any-hub-port": ("rdcuvsto.c", "            row->port == port && row->route == route && unit_alone", "            row->port == port && unit_alone",
                               "== answer", "moved"),
    "letter-without-a-place": ("rdcuvsto.c", "d->crc0 == 0 || s->lost || !rdcu_stor_place(s->slot, s->gen, &port, &route)",
                               "!rdcu_stor_place(s->slot, s->gen, &port, &route) && 0", "== answer", "no-place"),
    "a-letter-each-for-equal-rows": ("rdcuvsto.c", " && unit_alone(i)", "", "== answer", "equal-rows"),
    "letters-before-the-look": ("rdcuvsto.c", "    blk_dosunits = !back.waiting;", "    blk_dosunits = 1;", "U_STATE] & 1)", "reads-and-writes"),
    "serve-a-bios-twin": ("rdcuvsto.c", "            row->port != port || row->route", "            row->route", "", "bios-twin"),
    "serve-a-bios-disk-moved": ("rdcuvsto.c", "row->port != port || row->route != route ||", "row->port != port ||",
                                "== 0x80", "bios-moved"),
    "late-call-into-the-driver": ("rdcuvdsk.c", "        c.limits.resident_bytes = resident_bytes;", "        c.limits.resident_bytes = offer ? resident_bytes : 0;",
                                  "0x3003", "reads-and-writes"),
    "a-failed-flush-not-kept": ("rdcustor.c", '    if (r == -1 && fl.failed != failed) blk_lost_set(d->key, d->key2, d->sectors, d->ssize);\n', '',
        'slot_lost()', 'flush-fails'),
    "a-failure-nobody-got-forgotten": ("rdcuvdsk.c", "        rdcu_vapi_unheard();", "        ;",
                                       "ft.unheard == 1", "api-tree"),
    "a-dropped-write-not-kept": ("rdcuvdsk.c", "        rdcu_vsto_dropped(packet);", "        ;", "slot_lost()",
                                 "write-dropped"),
    "the-offer's-lost-data-not-taken": ("rdcuvsto.c", "    lost_from_tables(&rdcu_offered.lost);   /* section 4.55: DOS's losses */\n", '',
        'told_lost()', 'handed'),
    "a-lost-letter's-loss-not-told-back": ("rdcuvsto.c", '        lost_to_tables(rdcu_lost_told);\n', '',
        'told_lost()', 'write-lost'),
    "a-pull-at-the-end-not-told-back": ("rdcuvsto.c", "    rdcu_stor_losses();\n", "", "told_lost()", "gone-at-the-stop"),
    "lost-data-not-told-back": ("rdcuvsto.c", '        rdcu_lost_told->word = RDHO_LOST_KNOWN;\n', '',
        'told_lost()', 'flush-fails'),
    "another-drive-takes-the-loss": ("rdcubm.c", '    *key = si.Identity;\n', '    *key = sd[slot].b.key;\n',
        '!slot_lost()', 'write-lost'),
    "lost-data-never-asked": ("rdcubm.c", '    if (!blk_lost_take(key, key2, sectors, ssize)) return 0;', '    return 0;',
        'slot_lost()', 'write-lost'),
    "lost-data-forgotten-with-the-letter": ("rdcubm.c", '    sectors = slot_disk(slot, &key, &key2, &ssize);\n    if (!sectors)', '    if (!sd[slot].reg) return 0;\n    sectors = slot_disk(slot, &key, &key2, &ssize);\n    if (!sectors)',
        'slot_lost()', 'write-lost'),
    "forget-a-failed-flush": ("rdcuvsto.c", "    if (fl.failed + fl.passed != failed) return 0;\n", "    (void)failed;\n",
                              "RDHO_EXIT_SAFE : RDHO_EXIT_RETAIN", "flush-fails"),
    "leave-the-units": ("rdcuvstp.c", "    rdcu_vdisk_close();", "", "", "reads-and-writes"),
    # the CD drives (diskcd.h)
    "cd-read-of-another-disc": ("rdcuvsto.c", "    if (cd == NULL || packet[2] != 128 || !cd->c.changed ||", "    if (1 ||",
                                "== 0x810F", "cd-change"),
    "cd-refuse-every-read": ("rdcuvsto.c", "    cd->refused = cd->c.gen + 1UL;", "", "cd_same(0, s, 1, 16", "cd-change"),
    "cd-forget-a-lost-answer": ("rdcuvsto.c", "    if (cd != NULL && untold) cd->c.changed = 1;", "    (void)untold;",
                                "cd_changed(1, 0) == 0xFF", "cd-lost-answer"),
    "cd-ask-again-for-ever": ("rdcuvdsk.c", "            cd_untold &= ~(1UL << packet[1]);", "            ;",
                              "cd_changed(1, 0) == 1", "cd-reads"),
    "cd-answer-before-the-drive-is-back": ("rdcuvsto.c", "    return back.waiting && unit < RDHO_CD_MAX && (back.cds", "    return 0 && (back.cds",
                                           "before >= 600000UL", "cd-reads"),
    "cd-first-come-first-unit": ("rdcuvsto.c", "    if (!back.waiting) return -1;\n    if (rdcu_stor_place(slot", "    return -1;\n    if (rdcu_stor_place(slot",
                                 "", "cd-units"),
    "cd-unit-at-any-port": ("rdcuvsto.c", " || row->port != port ||\n                row->route != route) continue;", ") continue;",
                            "rdcv_ms() < 800", "cd-units"),
    "cd-stranger-at-once": ("rdcuvsto.c", "    return RDCU_CD_LATER;", "    return -1;", "", "cd-stranger"),
    "cd-wait-for-ever": ("rdcuvsto.c", "    back.cds = 0;\n    back.waiting = 0;", "    if (back.cds) return;\n    back.waiting = 0;",
                         "== 0x8102", "cd-missed"),
    "cd-second-piece-at-the-first": ("rdcuvdsk.c", "        start += piece;\n", "", "cd_same", "cd-reads"),
    "cd-second-piece-in-minutes": ("rdcuvdsk.c", "        packet[13] = 0;\n", "", "", "cd-reads"),
    "cd-raw-as-cooked": ("rdcuvdsk.c", "        bytes = piece * sector;", "        bytes = piece * RDCU_CD_SECTOR;", "cd_same", "cd-reads"),
    "cd-count-of-what-was-asked": ("rdcuvdsk.c", "        put16(packet + 18, moved);", "", "PACKET + 18]", "cd-refusals"),
    "cd-read-into-the-driver": ("rdcuvdsk.c", "        if (rdcu_fwd_span(&c->limits, linear, bytes, RDCU_FWD_OUT) != RDCU_E_OK)\n            return rdcu_fwd_dos_status(RDCU_E_DENIED);\n        if (!current",
                                "        if (!current", "", "cd-refusals"),
    "cd-block-into-the-driver": ("rdcuvdsk.c", "answers ? RDCU_FWD_OUT : RDCU_FWD_IN) != RDCU_E_OK", "RDCU_FWD_IN) != RDCU_E_OK",
                                 "0x3001", "cd-refusals"),
    "cd-answer-into-the-driver": ("rdcuvdsk.c", " ||\n        rdcu_fwd_span(&c->limits, at, bytes, RDCU_FWD_OUT) != RDCU_E_OK)", ")",
                                  "cds[0].commands == n", "cd-refusals"),
    "cd-more-than-the-caller's-block": ("rdcuvdsk.c", "        if (get16(packet + 18) < bytes)\n            return rdcu_fwd_dos_status(RDCU_E_BADARG);\n", "",
                                        "== 0x810C", "cd-refusals"),
    "cd-count-not-read": ("rdcuvfwd.c", "        return 20u;", "        return 18u;", "== 0x0100", "cd-reads"),
    "cd-done-without-an-answer": ("rdcuvdsk.c", "answer = RDCU_E_DENIED;", "answer = RDCU_E_OK;",
                                  "cd_told == RDCU_E_DENIED", "cd-refusals"),
    "cd-fields-past-the-caller's-length": ("rdcuvdsk.c", "    if (length < bytes) {\n        *need = bytes;\n        return RDCU_E_SMALL;\n    }\n", "",
                                           "cd_told == RDCU_E_SMALL", "cd-refusals"),
    "cd-read-past-its-own-header": ("rdcuvdsk.c", "    if (packet[0] < bytes)", "    if (packet[0] < RDCU_CDREQ_MIN)",
                                    "all_bytes(0, BUFFER, 2048, 0xEE)", "cd-refusals"),
    "cd-ioctl-past-its-own-header": ("rdcuvdsk.c", "    if (packet[0] < bytes)",
                                     "    if (packet[0] < (packet[2] == RDCU_FWD_CD_READ ? bytes : RDCU_CDREQ_MIN))",
                                     "all_bytes(0, CONTROL_BLOCK + 1, 31, 0xEE)", "cd-refusals"),
    "cd-no-buffer-taken-as-a-header": ("rdcuvdsk.c", "length < RDCU_CDREQ_MIN || !at", "length < RDCU_CDREQ_MIN",
                                       "cd_told == RDCU_E_SMALL", "cd-refusals"),
    "cd-header-past-the-caller's-length": ("rdcuvdsk.c", "    if (length < RDCU_CDREQ_MIN || !at)\n", "    if (!at)\n",
                                           "cd_told == RDCU_E_SMALL", "cd-refusals"),
    "cd-arguments-not-looked-at": ("rdcuvdsk.c", "(call.arg0 | call.arg1 | call.arg2 | call.rsv) ? RDCU_E_BADARG :",
                                   "0 ? RDCU_E_BADARG :", "cd_told == RDCU_E_BADARG", "cd-refusals"),
    "cd-the-needed-size-not-said": ("rdcuvdsk.c", "call.retlen = call.status == RDCU_E_SMALL ? need : 0;",
                                    "call.retlen = 0;", "cd_retlen == RDCU_CDREQ_MIN", "cd-refusals"),
    "cd-any-function-served": ("rdcuvdsk.c", "call.fn != RDCU_FN_CDREQ ? RDCU_E_BADFN :", "0 ? RDCU_E_BADFN :",
                               "cd_told == RDCU_E_BADFN", "cd-refusals"),
    "cd-short-block": ("rdcuvfwd.c", "{ 1, 6, 1, 1, 9, 2, 5, 4, 5, 2, 7, 7, 11, 1, 11, 11 }", "{ 1, 6, 1, 1, 9, 2, 5, 4, 1, 2, 7, 7, 11, 1, 11, 11 }",
                       "== 30000", "cd-reads"),
    "cd-long-block": ("rdcuvfwd.c", "{ 1, 6, 1, 1, 9, 2, 5, 4, 5, 2, 7, 7, 11, 1, 11, 11 }", "{ 1, 6, 1, 1, 9, 2, 5, 4, 8, 2, 7, 7, 11, 1, 11, 11 }",
                      "== 0x0100", "cd-refusals"),
    "cd-write-an-output-block": ("rdcuvdsk.c", "    if (answers && !(status & 0x8000) && runs(c->vm))\n        rdcu_vm_copy(c->memory + linear, block, bytes);",
                                 "    if (runs(c->vm) && bytes)\n        rdcu_vm_copy(c->memory + linear, \"\\0\\0\\0\\0\\0\\0\\0\\0\\0\\0\", bytes);",
                                 "", "cd-reads"),
    "cd-copy-to-a-vm-that-is-gone": ("rdcuvdsk.c", "        if (!runs(c->vm))\n            return MEDIA_NOT_READY;\n        rdcu_vm_copy(c->memory + linear, data, bytes);",
                                     "        rdcu_vm_copy(c->memory + linear, data, bytes);", "!vm_gone", "cd-lost-answer"),
    "cd-a-limit-for-each-piece": ("rdcuvdsk.c", "cd_run(packet, 0, limit - spent)", "cd_run(packet, 0, 2 * RDCU_DISK_MS)",
                                  "== 32", "cd-hung"),
    "cd-go-on-once-given-up": ("rdcucdl.c", "    if (rdcu_vdisk_given_up()) return -1;", "", "s->commands == n + 2", "cd-hung"),
    "part-writes-past-the-buffer": ("rdcuvdsk.c", "wrote = ring ? 0 : wrote < call.buflen ? wrote : call.buflen;",
                                    "wrote = ring ? 0 : wrote;", "API_BUF + 16", "api-part"),
    "eject-with-a-file-open": ("rdcuvdsk.c", "    if (!files_closed(c, request.drives, reason))", "    if (0)",
                               "== RDCU_EJECT_FILES", "api-tree"),
    "eject-looking-at-one-machine": ("rdcuvdsk.c", "        vm = rdcu_vmm_next_vm(vm);\n", "",
                                     "== RDCU_EJECT_FILES", "api-tree"),
    "eject-past-unreadable-tables": ("rdcuvdsk.c", "            if (found != RDCU_SFT_NONE) {", "            if (found == RDCU_SFT_OPEN) {",
                                     "== RDCU_EJECT_UNKNOWN", "api-tree"),
    "eject-past-the-fcb-table": ("rdcuvsft.c", "    fcbs = table(read, context, lol + 0x1A, drives);", "    fcbs = RDCU_SFT_NONE;",
                                 "== RDCU_EJECT_FILES", "api-tree"),
    "eject-windows'-drive": ("rdcuvdsk.c", "    if (request.drives & rdcu_win_drives) {", "    if (0) {",
                              "== RDCU_EJECT_WINDOWS", "api-tree"),
    "eject-while-dos-writes": ("rdcuvdsk.c", "    if (rdcu_vmm_dos_flush_here()) {", "    if (rdcu_vmm_dos_flush_here() && 0) {",
                               "== RDCU_EJECT_BUSY", "api-tree"),
    "eject-another-device-than-looked-at": ("rdcuvdsk.c", "                    request.api.arg2 = generation;", "                    ;",
                                            "ft.arg2 == 77", "api-tree"),
    "status-over-the-kept-one": ("rdcuvdsk.c", "(rdcu_vapi_info(&call) && status != RDCU_E_OK)", "0",
                                 "== RDCU_E_AWAY", "api-tree"),
    "part-value-cut-to-the-buffer": ("rdcuvdsk.c", "&told, sizeof(told)", "&wrote, sizeof(wrote)", "api_retlen() == 1000",
                                     "api-part"),
    "part-buffer-into-the-driver": ("rdcuvdsk.c", "RDCU_FWD_IN | RDCU_FWD_OUT) == RDCU_E_OK))", "RDCU_FWD_IN) == RDCU_E_OK))",
                                    "fp.calls == 3", "api-part"),
    "ring-left-locked": ("rdcuvdsk.c", "                rdcu_vmm_lin_unlock(first, pages);", "                ;",
                         "!locked_pages", "api-ring"),
    "ring-copied-back": ("rdcuvdsk.c", "wrote = ring ? 0 : wrote", "wrote = wrote", "all_bytes(0, API_BUF", "api-ring"),
    "ring-of-an-ended-machine": ("rdcuvpart.c", "        if (maps[i].linear && maps[i].vm == vm)\n            unlock(i);", "        ;",
                                 "!locked_pages", "api-ring"),
    "ring-without-a-length": ("rdcuvdsk.c", "call.buflen = 0x10000UL - (call.buf & 0xFFFF);", ";", "", "api-ring"),
    "open-for-an-ended-machine": ("rdcuvdsk.c", "        if (request.caller_gone || !runs(request.caller.vm)) {\n            request.status = RDCU_E_AWAY;\n            break;\n        }\n", "",
                                  "!fp.die", "api-ring"),
    "open-under-a-reused-handle": ("rdcuvdsk.c", "request.caller_gone || !runs", "!runs", "!fp.reuse", "api-ring"),
    "part-started-though-left-out": ("rdcuvpart.c", "    if (rdcu_offered.settings.ownership & left_out[id])", "    if (0)", "!rdcu_vpart_add", "api-left-out"),
    "part-kept-though-refused": ("rdcuvpart.c", "    if (refused) {", "    if (0) {", "!rdcu_vpart_add", "api-refused"),
    "uas-disk-held": ("rdcuvsto.c", "US_PRESENT) && row->transport != RDHO_UNIT_UAS &&", "US_PRESENT) &&",
                      "!rdcu_vsto_hold_bot", "uas-hold"),
    "bot-disk-not-held": ("rdcuvsto.c", "at_place(row->port, row->route, port, route)) return 1;\n    }\n    for (i = 0; i < back.offer",
                          "at_place(row->port, row->route, port, route)) return 0;\n    }\n    for (i = 0; i < back.offer",
                          "rdcu_vsto_hold_bot", "uas-hold"),
    "hold-at-any-port": ("rdcuvsto.c", "return !port || (port == p && route == r);", "return (void)port, (void)p, route == r;",
                         "!rdcu_vsto_hold_bot", "uas-hold"),
    "hold-at-any-hub-port": ("rdcuvsto.c", "return !port || (port == p && route == r);", "return (void)route, (void)r, port == p;",
                             "!rdcu_vsto_hold_bot", "uas-hold"),
    "no-place-not-held": ("rdcuvsto.c", "return !port || (port == p && route == r);", "return port == p && route == r;",
                          "rdcu_vsto_hold_bot", "uas-hold"),
    "fixed-disk-not-held": ("rdcuvsto.c", "if ((row->state & US_PRESENT) && row->transport", "if (row->type == UT_SLOT && (row->state & US_PRESENT) && row->transport",
                            "rdcu_vsto_hold_bot", "uas-hold"),
    "bios-disk-not-held": ("rdcuvsto.c", "if (!(row->state & RDHO_BIOS_UAS) &&", "if (0 &&",
                           "rdcu_vsto_hold_bot", "uas-hold"),
    "cd-drive-not-held": ("rdcuvsto.c", "if (row->present && row->transport != RDHO_UNIT_UAS &&", "if (0 &&",
                          "rdcu_vsto_hold_bot", "uas-hold"),
    "part-untracked-machine-taken": ("rdcuvpart.c", "    if (at == USERS_MAX)                /* nothing is opened that could not be closed */\n        return 0;",
                                     "    if (at == USERS_MAX)\n        return 1;", "mn.told == taken", "api-machines"),
    "part-handle-taken-before-told": ("rdcuvpart.c", "        return !users[i].ended;", "        return 1;",
                                      "mn_open(0x3000) == RDCU_E_BUSY", "api-machines"),
    "ring-of-an-ended-machine-not-yet-mapped": ("rdcuvdsk.c", "    rdcu_vpart_ring_drop(vm);", "    ;", "!locked_pages", "api-ring"),
    "gone-waits-for-any-machine": ("rdcuvdsk.c", "    if (rdcu_vpart_vm_gone(vm) && open", "    if ((rdcu_vpart_vm_gone(vm), 1) && open",
                                   "fp.services == passes", "api-part"),
    "gone-not-waited-for-a-caller": ("rdcuvdsk.c", "    if (rdcu_vpart_vm_gone(vm) && open", "    if (rdcu_vpart_vm_gone(vm) && 0",
                                     "fp.services > passes", "api-part"),
    "gone-waits-a-disks-time": ("rdcuvdsk.c", "run(KIND_GONE, RDCU_GONE_MS)", "run(KIND_GONE, RDCU_DISK_MS)",
                                "fake_us - before < 6000000UL", "api-part"),
    "part-machine-never-freed": ("rdcuvpart.c", "        users[j].vm = 0;                /* marked", "        ;                               /* marked", "mn.told == taken", "api-machines"),
    "parts-not-told-of-a-fatal-exit": ("rdcuvdsk.c", "    rdcu_vpart_lost();", "    ;", "mn.stops == 1", "api-machines"),
    "eject-with-a-disc-in": ("rdcuvdsk.c", "    if (request.drives & RDCU_VAPI_UNTOLD) {", "    if (0) {",
                             "api_retlen() == RDCU_EJECT_UNKNOWN", "api-tree"),
    "too-small-buffer-written": ("rdcuvdsk.c", "    if (core && status == RDCU_E_SMALL)", "    if (0)", "all_bytes(0, API_BUF, 64, 0x10)", "api-tree"),
    "eject-flushes-before-refusing-its-words": ("rdcuvdsk.c", "(call.arg1 || call.arg2 || call.rsv)", "call.arg2",
                                                 "eject() == RDCU_E_BADARG && !ft.calls && !ft.flushes", "api-tree"),
    "core-call-takes-a-part-place": ("rdcuvdsk.c", "runs(c->vm) && part && !rdcu_vpart_user(c->vm)", "runs(c->vm) && !rdcu_vpart_user(c->vm)",
                                     "api(RDCU_FN_USBTREE, 32, API_BUF) != RDCU_E_BUSY", "api-machines"),
    "cd-beside-another-request": ("rdcuvdsk.c", "    if ((mine = claim(c->vm)) == 0)\n        status = MEDIA_NOT_READY;\n    else if (packet[2] == RDCU_FWD_CD_READ)",
                                  "    if ((mine = claim(c->vm)) == 0 && (mine = owner) == 0)\n        status = MEDIA_NOT_READY;\n    else if (packet[2] == RDCU_FWD_CD_READ)",
                                  "nested_status == 0x8102", "cd-beside-a-disk"),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wcl", required=True)
    parser.add_argument("--host", required=True, choices=("nt", "linux"))
    parser.add_argument("--core", type=Path, required=True)
    parser.add_argument("--class-tree", type=Path, required=True)
    parser.add_argument("--switch", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    altpar.add_arguments(parser, default=1)
    parser.add_argument("names", nargs="*", help="only these altered copies")
    args = parser.parse_args()
    base = args.work.resolve()
    suffix = ".exe" if args.host == "nt" else ""
    wcc = Path(args.wcl).with_name("wcc386" + Path(args.wcl).suffix)
    folders = [ROOT / "src/vxd", ROOT / "src/include", args.core / "src/include", args.core / "hostlib/vxd",
               args.core / "tests/host", *(ROOT / "src" / name for name in ("adapt", "common", "dos", "win386")),
               *(args.class_tree / name for name in
                 ("src/include", "src/common", "src/basic/hid", "src/basic/storage", "src/basic/cdrom", "tests/host"))]
    options = ["-q", "-bt=" + args.host, "-dRDCU_POLL_CLASSES", "-dRDCUMS_TAKE_LOST",
               "-dRDCU_WIN386_INPUT", "-dRDCU_VMM_TARGET=0x030A"]
    includes = ["-i=" + str(folder) for folder in folders]
    base.mkdir(parents=True, exist_ok=True)

    def compile_unit(source, out, warnings=("-we", "-wx"), first=()):
        vxd = source.name in VXD
        subprocess.run([str(wcc), *options, *("-i=" + str(folder) for folder in first), *includes, "-s", *warnings,
                        *(("-dRDCV_WIN3", "-fi=" + str(FAKE)) if vxd else ()),
                        "-fo=" + str(out), str(source)], cwd=out.parent, check=True, timeout=60)

    # one of the build's places for the program without alterations; each copy takes its own
    with altpar.shared_place():
        # The model keeps the core's fakes out of the warnings of this repository's rules.
        subprocess.run([str(wcc), *options, *includes, *(["-s"] if args.host == "linux" else []), "-od",
                        "-fo=" + str(base / "diskmod.obj"), str(MODEL)], cwd=base, check=True, timeout=60,
                       stdout=subprocess.DEVNULL)
        subprocess.run([str(wcc), *options, *includes, *(["-s"] if args.host == "linux" else []),
                        "-fo=" + str(base / "rdcucdtf.obj"), str(args.class_tree / DRIVE)], cwd=base, check=True, timeout=60)
        sources = [*(ROOT / "src/vxd" / name for name in VXD), *SHARED, *(args.class_tree / name for name in CLASS)]
        objects = {}
        for source in sources:
            objects[source.name] = base / (source.stem + ".obj")
            compile_unit(source, objects[source.name])

        def link(folder, altered=None):
            exe = folder / ("diskmod" + suffix)
            used = dict(objects, **(altered or {}))
            subprocess.run([str(args.wcl), "-q", "-bt=" + args.host, "-l=" + args.host, "-fe=" + str(exe),
                            str(base / "diskmod.obj"), str(base / "rdcucdtf.obj"), *map(str, used.values()), str(args.switch.resolve())],
                           cwd=folder, check=True, timeout=60)
            return exe

        exe = link(base)

    def scenario_passes(scenario):
        result = subprocess.run([str(exe), scenario], capture_output=True, text=True, timeout=120)
        if result.returncode:
            print(f"{scenario}: exit {result.returncode} {result.stderr}", flush=True)
        return result.returncode != 0

    where = {source.name: source for source in sources}
    where.update({name: ROOT / place / name for name, place in
                  (("rdcurw.c", "src/dos"), ("rdcubm.c", "src/dos"), ("rdcufl.c", "src/dos"), ("rdcuvsto.c", "src/vxd"))})

    def rejected(name):
        unit, old, new, expected, scenario = ALTERATIONS[name]
        folder = base / name.replace("'", "")
        folder.mkdir(exist_ok=True)
        text = where[unit].read_text(encoding="ascii")
        if text.count(old) != 1:
            print(f"{name}: expected one place to alter in {unit}, found {text.count(old)}", flush=True)
            return 1
        (folder / unit).write_text(text.replace(old, new), encoding="ascii")
        built = where[unit]
        if unit not in objects:                 # a fragment: rdcustor.c copied beside it
            built = where["rdcustor.c"]
            (folder / built.name).write_text(built.read_text(encoding="ascii"), encoding="ascii")
        out = folder / (built.stem + ".obj")
        compile_unit(folder / built.name, out, ("-w0",), (folder,))
        copy = link(folder, {built.name: out})
        result = subprocess.run([str(copy), scenario], capture_output=True, text=True, timeout=120)
        good = result.returncode == 1 and expected in result.stderr
        print(f"{name}: rejected by {result.stderr.strip()}" if good else
              f"{name}: expected {expected}: exit {result.returncode} {result.stderr}", flush=True)
        return not good

    names = args.names or list(ALTERATIONS)
    jobs = altpar.jobs_from(args)
    failed = altpar.run_ordered(scenario_passes, SCENARIOS, jobs, suite="disk request scenarios") or [1]
    altered = altpar.run_ordered(rejected, names, jobs, suite="disk request copies") or [1]
    if any(failed) or any(altered):
        raise SystemExit("disk request model: a scenario failed or an altered copy was accepted")
    print(f"disk request model: {len(SCENARIOS)} scenarios passed, {len(names)} altered copies rejected", flush=True)


if __name__ == "__main__":
    main()
