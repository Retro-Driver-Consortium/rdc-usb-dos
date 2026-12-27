#!/usr/bin/env python3
"""bmalter.py - altered copies of src/dos/rdcubm.c that tests/dos-host/bmmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0002, section 4.34; roadmap
question 300). Each alteration undoes one rule of the match of a BIOS disk with
no boot signature, or of the match of a signed disk, or of a disk
that was away (design record 0015) or of MS-DOS's drives (issue 0013), or of the disk of
RDCUBOOT.BIN's drive 80h chosen or served again, or of the BIOS's own disks taken out of its
numbers (design record 0017, sections 10.3, 10.4.1 and 10.5); the copy is written into a
folder of its own, bmmodel.c is built with that folder first on the include path
and run, and it must fail. A model that passes an altered copy proves nothing
about that rule. Each alteration's text must occur exactly once in rdcubm.c, so
that an edit of the file that moves the text stops this script rather than
leaving the alteration a no-op.

    python bmalter.py --src rdcubm.c --work DIR -- <the compile command>

In the compile command, {inc} stands for the altered copy's folder (given as an
include path ahead of src/dos) and {exe} for the program to build; the command
is run with the environment as given, then {exe} is run. An altered copy may
leave code unreachable, so the command should not make warnings errors.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    # design record 0051, sections 4.1, 4.2 and 4.4
    ("an ATA path held", "            map->held[in->drive] = (u8)!k->other;", "            map->held[in->drive] = 1;"),
    ("a USB disk passed", "            map->held[in->drive] = (u8)!k->other;", "            map->held[in->drive] = (u8)!k->usb;"),
    ("the 48h CHS kept from a refused answer", "            if (le16(in->edd) >= 26 && (le16(in->edd + 2) & 2)) {", "            if (le16(in->edd + 2) & 2) {"),
    ("the 48h heads from the cylinders' field", "                map->p48h[in->drive] = (u16)le32(in->edd + 8);", "                map->p48h[in->drive] = (u16)le32(in->edd + 4);"),
    ("the hold's fields written in mode 2", "        if (rdcu_mode == RDCU_MODE_DOS && i13map != NULL) {", "        if (i13map != NULL) {"),
    ("two candidates not held", "            amb |= 1UL << k;", "            ;"),
    ("one disk for two numbers served", "        if (hits == 1 && !tied) {", "        if (hits == 1) {"),
    ("every other number taken as tied", "            if (j != k && (cand[j] & cand[k])) tied = 1;", "            if (j != k) tied = 1;"),
    ("a disk the BIOS still reads matched", "    if (map != NULL && rdcu_mode == RDCU_MODE_DOS && !map->held[k]) {", "    if (0) {"),
    ("the shell's marks lost at a late match", "        map->none |= (u8)none;", "        map->none = (u8)none;"),
    ("a number served kept marked lost", "            if (bd[k].state == BS_SERVED) map->none &= (u8)~(1u << k);", "            ;"),
    ("the 48h CHS kept though the BIOS says it is not valid", "            if (le16(in->edd) >= 26 && (le16(in->edd + 2) & 2)) {", "            if (le16(in->edd) >= 26) {"),
    ("the path rejects nothing", "            if (other_controller(&bd[k], &sd[i])) {", "            if (0) {"),
    ("a companion rejected", "    return ((b - 1) >> 3) != ((k->pci - 1) >> 3);", "    return b != k->pci;"),
    ("a controller not known rejects", "    if (k->pci == 0 || b == 0) return 0;", "    if (k->pci == 0) return 0;"),
    ("a USB disk unmatched not failed", "        none |= 1UL << k;", "        ;"),
    ("a controller left to the BIOS failed", "    return k->pci == 0 || rdcu_hc_runs(k->pci - 1);", "    return 1;"),
    ("a USB path with no PCI controller not failed", "    return k->pci == 0 || rdcu_hc_runs(k->pci - 1);", "    return k->pci != 0 && rdcu_hc_runs(k->pci - 1);"),
    ("an unknown number unmatched failed", "        if (!bd[k].usb || bd[k].state == BS_SERVED || !taken_here(&bd[k])) continue;",
     "        if (bd[k].state == BS_SERVED || !taken_here(&bd[k])) continue;"),
    ("a served number failed as unmatched", "        if (!bd[k].usb || bd[k].state == BS_SERVED || !taken_here(&bd[k])) continue;",
     "        if (!bd[k].usb || !taken_here(&bd[k])) continue;"),
    ("an ambiguous number of a controller taken here not marked lost",
     "        if (!bd[k].usb || bd[k].state == BS_SERVED || !taken_here(&bd[k])) continue;",
     "        if (!bd[k].usb || bd[k].state != BS_NONE || !taken_here(&bd[k])) continue;"),
    ("an ambiguous number said to be unmatched too", "        if (bd[k].state != BS_NONE) continue;   /* its line is written */", "        ;"),
    ("a disk given up not marked", "        if (bd[k].state == BS_AWAY) amb |= 1UL << k;", "        ;"),
    ("the match's end not said", "        map->done = 1;", "        ;"),
    ("a blank BIOS disk not recorded as matchable (the old rule: no signature, not matched)",
     "if (b[510] != 0x55 || b[511] != 0xAA) k->nosig = 1;",
     "if (b[510] != 0x55 || b[511] != 0xAA) k->bad = 1;"),
    ("no check of the other BIOS disks' counts",
     "    else if (count_shared(bd, nbd, k))",
     "    else if (0)"),
    ("the other BIOS disks' counts checked for a signed disk too",
     "    if (!bd[k].nosig) return 1;",
     "    if (!bd[k].nosig) return !count_shared(bd, nbd, k);"),
    ("a BIOS disk with no 48h count taken as another count",
     "        } else if (t[k].secs_hi != 0 || t[j].chs <= t[k].secs_lo) {",
     "        } else if (0) {"),
    ("a blank BIOS disk with no 48h count matched",
     "    else if (!bd[k].secs_lo && !bd[k].secs_hi)",
     "    else if (0)"),
    ("two disks matching a blank BIOS disk: the first served",
     "        if (hits == 1 && !tied) {",
     "        if (hits == 1 || (hits > 1 && bd[k].nosig)) {"),
    ("two disks matching a blank BIOS disk taken as ambiguous",
     "        } else if (bd[k].nosig) {",
     "        } else if (0) {"),
    ("a BIOS disk the BIOS failed left out of the counts",
     "        if (j == k) continue;",
     "        if (j == k || t[j].bad) continue;"),
    ("the count not compared",
     "        if (lo32(n) != k->secs_lo || hi32(n) != k->secs_hi) return 0;",
     "        ;"),
    ("the sectors' CRC-32 not compared",
     "        if (crc32(0, buf, 512) != k->crc[i]) return 0;",
     "        ;"),
    ("no check that the BIOS says the blank disk is USB",
     "    if (!bd[k].usb)\r\n",
     "    if (0)\r\n"),
    ("the device path's key not checked",
     "    if (le16(e + 0x1E) != 0xBEDD) return 0;",
     "    ;"),
    ("the device path's length not checked",
     "    if (e[0x20] != 0x24) return 0;",
     "    ;"),
    ("the returned size not checked",
     "    if (le16(e) < 0x1E) return 0;",
     "    ;"),
    ("a returned size of 30 refused (EDD 3.0's own size)",
     "    if (le16(e) < 0x1E) return 0;",
     "    if (le16(e) < 0x42) return 0;"),
    ("the device path's checksum not checked",
     "    if (sum != 0) return 0;",
     "    ;"),
    ("the interface type not compared with USB",
     "    if (e[0x28] != 'U' || e[0x29] != 'S' || e[0x2A] != 'B') return 0;",
     "    ;"),
    ("the interface type's padding not checked",
     "        if (e[i] != ' ' && e[i] != 0) return 0;",
     "        ;"),
    # design record 0015 and issue 0013
    ("a disk that was away not told",
     "        bd[s->bios].state = BS_AWAY;",
     "        ;"),
    ("a disk that was away served again by its identity (the old rule)",
     "        if (bd[k].state == BS_AWAY && bd[k].key == d->key)",
     "        if (bd[k].state == BS_AWAY && bd[k].key == d->key) {\r\n            serve_bios(k, s);\r\n            return;\r\n        }\r\n        if (bd[k].state == BS_AWAY && bd[k].key == d->key)"),
    ("any disk said to be one that was away",
     "        if (bd[k].state == BS_AWAY && bd[k].key == d->key)",
     "        if (bd[k].state == BS_AWAY)"),
    ("a disk away before the match served",
     "    if (departed != 0 || medium_moved()) match_undo();",
     "    ;"),
    ("the departures not counted at the match",
     "    if (departed != 0 || medium_moved()) match_undo();",
     "    if (medium_moved()) match_undo();"),
    ("the media's generations not looked at",
     "    if (departed != 0 || medium_moved()) match_undo();",
     "    if (departed != 0) match_undo();"),
    ("the matched slot's own generation alone",
     "    if (departed != 0 || medium_moved()) match_undo();",
     "    for (k = 0; k < nbd; k++)\r\n        if (departed != 0 || (bd[k].s != NULL && bd[k].s->gen != 1)) match_undo();"),
    ("a CD drive's generation counted",
     "si.DeviceType == 0 && si.MediaGen > 1",
     "si.MediaGen > 1"),
    ("the watch's lost medium not counted",
     "            departed++;                 /* its medium left, where its device did not */",
     "            ;"),
    ("a disk given up kept its number",
     "        bd[k].state = BS_AWAY;\r\n        bd[k].s = NULL;\r\n        s->bios = -1;",
     "        bd[k].s = NULL;\r\n        s->bios = -1;"),
    ("a disk given up kept as a BIOS disk",
     "        s->b.shared = 0;\r\n",
     ""),
    ("a departure not counted",
     "    departed++;\r\n}",
     "}"),
    ("a disk that went and came between two looks taken for the same",
     "(!want || si.MediaGen != s->gen || si.Identity != s->b.key || s->lost)",
     "(!want || si.Identity != s->b.key || s->lost)"),
    ("a disk gone not told to the BIOS disk",
     "            bios_gone(s);\r\n            s->reg = 0;",
     "            s->reg = 0;"),
    ("a disk that serves none taken for one",
     "    if (s->bios >= 0 && (u32)s->bios < CB_MAXBIOS && bd[s->bios].s == s) {",
     "    if (bd[1].state) {\r\n        s->bios = 0;"),
    ("MS-DOS's drives not put right",
     "    dos_drives(k, s);\r\n",
     "    ;\r\n"),
    ("a list that is not whole taken",
     "    if (cb->bds_whole && cb->nmounted",
     "    if (cb->nmounted"),
    ("more than 16 drives taken",
     " && cb->nmounted <= 16 && dos_drives_at",
     " && dos_drives_at"),
    ("a drive at no volume passed over",
     "        if (vols != drives) return 0;",
     "        if (vols != drives) continue;"),
    ("a volume that may be a drive's left",
     "            if (!dv[j].mine && cb->mounted[i].biosdrv",
     "            if (0 && cb->mounted[i].biosdrv"),
    ("a logical drive's place not put right",
     "        cb->mounted[i].start = dv[j].at;",
     "        ;"),
    ("the disk's own sectors not first",
     "            if (cb->mounted[i].start == dv[j].at) cb",
     "            if (0) cb"),
    ("two drives at one volume",
     "        dv[j].mine = 1;\r\n        cb",
     "        cb"),
    ("another BIOS disk's drives taken",
     "    for (i = n = 0; i < cb->nmounted; i++) n += cb->mounted[i].biosdrv == 0x80 + no;",
     "    n = 1;"),
    ("no list taken for a list",
     "    if (cb->nmounted == 0xFF) return;",
     "    ;"),
    ("the disk's size of block not looked at",
     "    if (s->b.ssize != 512 ||",
     "    if ("),
    ("sector 0 that was not read passed over",
     " || blk_read_abs(&s->b, 0, 1, x)) return 0;",
     " || (blk_read_abs(&s->b, 0, 1, x), 0)) return 0;"),
    ("a logical drive's table not read passed over",
     " || blk_read_abs(&s->b, cur, 1, x) ||",
     " || (blk_read_abs(&s->b, cur, 1, x), 0) ||"),
    ("a table with no signature passed over",
     " || x[510] != 0x55 || x[511] != 0xAA) return 0;\r\n        for",
     ") return 0;\r\n        for"),
    ("two extended partitions passed over",
     "            if (ext != 0 || !entry_at",
     "            if (!entry_at"),
    ("two links passed over",
     "                if (next != 0 || !entry_at",
     "                if (!entry_at"),
    ("a link back taken",
     " || next <= cur) return 0;",
     ") return 0;"),
    ("two drives in a table passed over",
     "                if (nvol++) return 0;",
     "                nvol++;"),
    ("a partition past the end taken",
     " && le32(e + 12) <= count - *start;",
     ";"),
    ("a FAT32 partition a drive of every DOS's",
     "    if (t == 0x0B || t == 0x0C) return cb->dosver >= 0x070A;",
     "    if (t == 0x0B || t == 0x0C) return 1;"),
    # design record 0017, section 10.3: RDCUBOOT.BIN's mode 2, boot_pick
    ("mode 2: the boot signature not asked of the first disk",
     "        if (want == 0 && (buf[510] != 0x55 || buf[511] != 0xAA)) continue;",
     "        ;"),
    ("mode 2: the block size not looked at",
     "        if (!s->reg || s->lost || s->b.ssize != 512) continue;",
     "        if (!s->reg || s->lost) continue;"),
    ("mode 2: a disk lost by its own command taken",
     "        if (!s->reg || s->lost || s->b.ssize != 512) continue;",
     "        if (!s->reg || s->b.ssize != 512) continue;"),
    ("mode 2: the n-th disk not counted",
     "        if (want != 0 && n != want) continue;",
     "        ;"),
    ("mode 2: a disk counted only once its sector 0 is read",
     "        n++;\r\n        if (want != 0 && n != want) continue;\r\n        if (blk_read_abs(&s->b, 0, 1, buf)) continue;",
     "        if (blk_read_abs(&s->b, 0, 1, buf)) continue;\r\n        n++;\r\n        if (want != 0 && n != want) continue;"),
    ("mode 2: sector 0 not read taken",
     "        if (blk_read_abs(&s->b, 0, 1, buf)) continue;\r\n        if (want == 0",
     "        blk_read_abs(&s->b, 0, 1, buf);\r\n        if (want == 0"),
    ("mode 2: the INT 13h map not written",
     "        if (i13map) i13map[0] = 1;",
     "        ;"),
    ("mode 2: the disk not told which BIOS disk it serves",
     "        s->bios = 0;\r\n        s->b.shared = 1;",
     "        s->b.shared = 1;"),
    ("mode 2: a disk taken twice",
     "    if (bd[0].state == BS_SERVED) return 1;",
     "    ;"),
    # design record 0017, section 10.5: the disk of drive 80h back by its identity (boot_again)
    ("mode 2: the disk of drive 80h not served again",
     "            if (rdcu_mode == RDCU_MODE_BOOT) boot_again(s);",
     "            ;"),
    ("mode 2: a BIOS disk away served again in mode 1 too",
     "            if (rdcu_mode == RDCU_MODE_BOOT) boot_again(s);",
     "            boot_again(s);"),
    ("mode 2: a disk of another identity served in its place",
     "        s->b.key != bd[0].key)",
     "        0)"),
    ("mode 2: a disk of 4,096-byte blocks served again",
     "s->lost || s->b.ssize != 512 ||",
     "s->lost ||"),
    ("mode 2: a disk taken while drive 80h is served",
     "    if (bd[0].state != BS_AWAY || s->bios >= 0",
     "    if (s->bios >= 0"),
    # design record 0017, section 10.4.1: the BIOS's own hard disks taken out in mode 2 (boot_takeout)
    ("mode 2: the BIOS's disks read into bd",
     "    if (rdcu_mode == RDCU_MODE_BOOT) {\r\n        t = tb;",
     "    if (0) {\r\n        t = tb;"),
    ("mode 2: a path of another interface not kept",
     "        k->other = (u32)(edd3_valid(in->edd) && !k->usb);",
     "        k->other = 0;"),
    ("mode 2: the path's PCI location not read",
     "        k->pci = k->usb ? edd3_pci(in->edd) : 0;",
     "        k->pci = 0;"),
    ("mode 2: the PCI location's bus and device turned round",
     "    return (((u32)e[0x30] << 8) | ((u32)e[0x31] << 3) | e[0x32]) + 1;",
     "    return (((u32)e[0x31] << 8) | ((u32)e[0x30] << 3) | e[0x32]) + 1;"),
    ("mode 2: the host bus not asked to be PCI",
     "    if (e[0x24] != 'P' || e[0x25] != 'C' || e[0x26] != 'I' || (e[0x27] != ' ' && e[0x27] != 0)) return 0;",
     "    ;"),
    ("mode 2: a path's controller taken out whether run here or not",
     "            if (rdcu_hc_runs(b)) t->to = RDCU_TO_OUT;",
     "            t->to = RDCU_TO_OUT;"),
    ("mode 2: a disk tied to two BIOS disks taken out",
     "        } else if (hits[k] == 1 && ties[hit[k]] == 1) {",
     "        } else if (hits[k] == 1) {"),
    ("mode 2: an ambiguous disk taken out",
     "            t->to = RDCU_TO_NOTREADY;",
     "            t->to = RDCU_TO_OUT;"),
    ("mode 2: an ambiguous disk kept and served by the BIOS",
     "            t->to = RDCU_TO_NOTREADY;",
     "            ;"),
    ("mode 2: section 4.34's conditions not asked of a disk with no signature",
     "        if (t->nosig && (!t->usb || (!t->secs_lo && !t->secs_hi) || count_shared(tb, ntb, k))) continue;",
     "        ;"),
    ("mode 2: a disk with no signature that two disks match answered not ready",
     "        } else if (hits[k] != 0 && !t->nosig) {",
     "        } else if (hits[k] != 0) {"),
    ("mode 2: a disk lost by its own command matched",
     "            if (!sd[i].reg || sd[i].lost) continue;",
     "            if (!sd[i].reg) continue;"),
    ("mode 2: the disk chosen not told",
     "            t->own = (u32)(&sd[hit[k]] == bd[0].s);",
     "            t->own = 0;"),
    ("mode 2: the outcome not handed to the loader",
     "        to[k] = (u8)t->to;",
     "        ;"),
    ("mode 2: the BIOS's own 80h not said",
     "        if (t->to == RDCU_TO_OUT && t->own && k == 0)",
     "        if (0)"),
    ("mode 2: a USB disk with no controller named not said",
     "        else if (t->usb && !t->pci)",
     "        else if (0)"),
    ("after Windows: the kept bit ignored", "        if (!(kept & (1UL << k))) {", "        if (0) {", "rdcuwbs.c"),
    ("after Windows: any disk kept will do", "        if (!(kept & (1UL << k))) {", "        if (!kept) {", "rdcuwbs.c"),
    ("after Windows: the port ignored", "                port != wbd[k].port || route != wbd[k].route)", "                route != wbd[k].route)", "rdcuwbs.c"),
    ("after Windows: the route ignored", "                port != wbd[k].port || route != wbd[k].route)", "                port != wbd[k].port)", "rdcuwbs.c"),
    ("found again: the identity ignored", "s->b.key != wbd[k].key || s->b.key2", "0 || s->b.key2", "rdcuwbs.c"),
    ("found again: the logical unit ignored", "s->b.key2 != wbd[k].lun ||", "0 ||", "rdcuwbs.c"),
    ("found again: the size ignored", "s->b.sectors != wbd[k].sectors || s->b.ssize", "0 || s->b.ssize", "rdcuwbs.c"),
    ("found again: the sectors ignored", "!win_mark(s, &c) || c != wbd[k].mark ||", "!win_mark(s, &c) ||", "rdcuwbs.c"),
    ("after Windows: the reads' bound not asked at the end", "if (OsTimeMs() - win_t0 >= win_ms) return 0;     /* the last", "/* the last", "rdcuwbs.c"),
    ("after Windows: no wait while the sectors are read", "if (!wbd[k].win) wbd[k].armed = 0;", "wbd[k].armed = 0;", "rdcuwbs.c"),
    ("after Windows: a partition table taken for one volume", "le32(e + 12) != 0) return 0;", "le32(e + 12) != 0) continue;", "rdcuwbs.c"),
    ("after Windows: the bytes DAh to DFh left out", "c = crc32(c, buf + 0xDA, 6);", ";", "rdcuwbs.c"),
    ("after Windows: a stop while the disk is read not heeded", "if (wbd[k].win && !wbd[k].armed) return 0;", ";", "rdcuwbs.c"),
    ("after Windows: a partition's sector read past the marks' time", "(walk_late != NULL && walk_late()) || blk_read_abs(&s->b, (u64)at[i]", "blk_read_abs(&s->b, (u64)at[i]", "rdcuwbs.c"),
    ("after Windows: sector 0 read again past the marks' time", "    if (marks_late() || blk_read_abs(&s->b, 0, 1, buf)) return 0;\r\n    c = crc32(c, buf + 0xDA", "    if (blk_read_abs(&s->b, 0, 1, buf)) return 0;\r\n    c = crc32(c, buf + 0xDA", "rdcuwbs.c"),
    ("after Windows: a whole-disk volume's table walked", "if (!fat_bs(buf, (u32)s->b.sectors)) {", "if (1) {", "rdcuwbs.c"),
    ("after Windows: the walk of the tables reads past its time", "(walk_late != NULL && walk_late()) || ", ""),
    ("after Windows: the extended boot records not read", "if (!ebr_mark(s, &c)) return 0;", ";", "rdcuwbs.c"),
    ("after Windows: the logical drives not read", "        for (i = 0; i < ndv; i++) {", "        for (i = 0; i < 0; i++) {", "rdcuwbs.c"),
    ("after Windows: another stop keeps what was armed", "if (wbd[k].win) wbd[k].armed = 0;", ";", "rdcuwbs.c"),
    ("kept: a lost disk counted", "!s->reg || s->lost || s->bios != (int)k", "!s->reg || s->bios != (int)k"),
    ("kept: the presence flag ignored", "if (si.Present && si.MediaReady && si.MediaGen == s->gen && si.Identity == s->b.key) kept", "if (si.MediaReady && si.MediaGen == s->gen && si.Identity == s->b.key) kept"),
    ("kept: the media ignored", "if (si.Present && si.MediaReady && si.MediaGen == s->gen && si.Identity == s->b.key) kept", "if (si.Present && si.MediaGen == s->gen && si.Identity == s->b.key) kept"),
    ("kept: the media generation ignored", "si.MediaGen == s->gen && si.Identity == s->b.key) kept", "si.Identity == s->b.key) kept"),
    ("kept: the slot's identity ignored", " && si.Identity == s->b.key) kept", ") kept"),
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
        sys.exit("bmalter: no compile command")
    def one(item):
        n, (what, old, new, *other) = item
        # an alteration of another file of --src's folder that bmmodel.c includes names it
        name = other[0] if other else os.path.basename(a.src)
        with open(os.path.join(os.path.dirname(os.path.abspath(a.src)), name), "rb") as f:
            text = f.read().decode("ascii")
        if text.count(old) != 1:
            print("bmalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), name))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, name), "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "bmmodel.exe" if os.name == "nt" else "bmmodel")
        c = [x.replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("bmalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("bmalter: %d (%s): bmmodel passed the altered copy" % (n, what))
            return 1
        else:
            print("bmalter: %d (%s): failed as it must, %s" % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("bmalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
