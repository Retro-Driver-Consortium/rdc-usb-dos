#!/usr/bin/env python3
"""fsalter.py - altered copies of src/common/rdcublk.c that tests/dos-host/blkmodel.c must fail.

Each alteration undoes one rule of the file systems named (design record 0002, section
4.37; roadmap task 3.9), of the generic IOCTL's query (section 4.39) or of the first
sector's CRC (record 0010, section 9): the copy must build, and blkmodel must fail on it. Run by both
builds after blkmodel. The compile command's {inc} is the copy's folder and {exe} the program;
it compiles {inc}/rdcublk.c. Test code, not a driver of this project; bmalter.py's frame.

    python fsalter.py --src rdcublk.c --work DIR -- <the compile command>
"""

import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("a failed write not kept", "    if ((r != -3 || !d->wprot) && cnt512) blk_lost_note(", "    if (0) blk_lost_note("),
    ("a write to a protected disk kept", "    if ((r != -3 || !d->wprot) && cnt512) blk_lost_note(", "    if (cnt512) blk_lost_note("),
    ("a protection refusal of an unprotected disk not kept", "    if ((r != -3 || !d->wprot) && cnt512) blk_lost_note(", "    if (r != -3 && cnt512) blk_lost_note("),
    ("a write made forgets nothing", "        } else if (t && !failed) {", "        } else if (0) {", "rdculost.c"),
    ("any write touching it forgets a failed one", "            if (from <= f && to > f) f = to;", "            if (from < t && to > f) f = t;", "rdculost.c"),
    ("lost data told again and again", "        if (take) m->said = 1;", "        ;", "rdculost.c"),
    ("a failure past the places dropped", "    if (at < 0) {\r\n        at = BLK_LOST - 1;", "    if (at < 0) return;\r\n    if (0) {\r\n        at = BLK_LOST - 1;", "rdculost.c"),
    ("a dropped write not kept", "    blk_lost_note(d, unit_lba(u) + start, unit_lba(u) + start + cnt, 1);\r\n    return 1;", "    return 1;"),
    ("a dropped write past the volume kept", " || cnt > u->sectors - start) return 0;", ") return 0;"),
    ("a dropped write to a protected unit kept", "(US_CHANGED | US_WPROT | US_FOREIGN)", "(US_CHANGED | US_FOREIGN)"),
    ("a dropped write to a disk now protected kept", "US_FOREIGN)) || d->wprot) return 0;", "US_FOREIGN))) return 0;"),
    ("an NVMe disk's failed or dropped write marked here", "    if (d->kind == DK_NVME) return;     /* its own", "    if (0) return;     /* its own", "rdculost.c"),
    ("a dropped write to a placeholder kept", "(US_CHANGED | US_WPROT | US_FOREIGN)", "(US_CHANGED | US_WPROT)"),
    ("no BIOS match with no unit", "    match_bios(d);                   /* a BIOS disk is served by its number with no letter of ours too */\r\n    if (!cb->nunits) return 0;",
     "    if (!cb->nunits) return 0;\r\n    match_bios(d);"),
    ("the first sector's CRC not kept", "        if (r == 0) d->crc0 = crc32(0, buf, 512);\r\n        else if (wr)", "        if (wr && r)"),
    ("the CRC of any sector kept", "    if (lba == 0 && cnt) {", "    if (cnt) {"),
    ("the slots kept until after the request's poll", "    kept_units = 0;\r\n    if ((cmd == 0x01 || cmd == 0x02) && blk_poll_hook) blk_poll_hook();\r\n", "    if ((cmd == 0x01 || cmd == 0x02) && blk_poll_hook) blk_poll_hook();\r\n    kept_units = 0;\r\n"),
    ("a DOS request leaves the slots kept", "    kept_units = 0;\r\n    if ((cmd", "    if ((cmd"),
    ("a kept slot taken as any other", "if (i >= 32 || !(kept_units >> i & 1)) { pick = i; break; }", "{ pick = i; break; }"),
    ("a failed write's sector taken as known", "        else if (wr) d->crc0 = 0;\r\n", ""),
    ("an NVMe disk offered to the BIOS match", "    if (d->kind == DK_NVME) return;\r\n", ""),
    ("the volume's end not heeded", "    if (size && n >= size) return -1;", "    ;"),
    ("the volume's end taken one sector late", "    if (size && n >= size) return -1;", "    if (size && n > size) return -1;"),
    ("the disk's end not heeded", "    if (end && start + n >= end) return -1;", "    ;"),
    ("the disk's end taken one sector late", "    if (end && start + n >= end) return -1;", "    if (end && start + n > end) return -1;"),
    ("XFS not looked for", "    { FS_XFS,    0,   4,  0,   \"XFSB\" },\r\n", ""),
    ("LUKS not looked for", "    { FS_LUKS,   0,   6,  0,   \"LUKS\\xBA\\xBE\" },\r\n", ""),
    ("APFS at offset 0", "{ FS_APFS,   0,   4,  32,", "{ FS_APFS,   0,   4,  0,"),
    ("ext's magic in the other order", "\"\\x53\\xEF\"", "\"\\xEF\\x53\""),
    ("ext's magic by its first byte", "{ FS_EXT,    2,   2,", "{ FS_EXT,    2,   1,"),
    ("F2FS's magic in the other order", "\\x10\\x20\\xF5\\xF2", "\\xF2\\xF5\\x20\\x10"),
    ("HFSX not looked for", "    { FS_HFS,    2,   2,  0,   \"HX\" },\r\n", ""),
    ("HFS labelled as HFS+", "{ FS_HFSCL,  2,", "{ FS_HFS,    2,"),
    ("swap's signature two bytes early", "{ FS_SWAP,   7,   10, 502, \"SWAPSPACE2\" }", "{ FS_SWAP,   7,   10, 500, \"SWAPSPACE2\" }"),
    ("the old swap signature not looked for", "    { FS_SWAP,   7,   10, 502, \"SWAP-SPACE\" },\r\n", ""),
    ("HPFS at sector 17", "{ FS_HPFS,   16,", "{ FS_HPFS,   17,"),
    ("UFS1 by three bytes", "{ FS_UFS,    18,  4,  348, \"\\x54", "{ FS_UFS,    18,  3,  348, \"\\x54"),
    ("UFS1 at sector 16", "{ FS_UFS,    18,  4,  348, \"\\x54", "{ FS_UFS,    16,  4,  348, \"\\x54"),
    ("UFS2 at 8 KB not looked for", "{ FS_UFS,    18,  4,  348, \"\\x19", "{ FS_UFS,    19,  4,  348, \"\\x19"),
    ("JFS not looked for", "    { FS_JFS,    64,  4,  0,   \"JFS1\" },\r\n", ""),
    ("Btrfs at offset 0", "{ FS_BTRFS,  128, 8,  64,", "{ FS_BTRFS,  128, 8,  0,"),
    ("ReiserFS before Btrfs", "    { FS_BTRFS,  128, 8,  64,  \"_BHRfS_M\" },\r\n    { FS_REISER, 128, 8,  52,  \"ReIsErFs\" },",
     "    { FS_REISER, 128, 8,  52,  \"ReIsErFs\" },\r\n    { FS_BTRFS,  128, 8,  64,  \"_BHRfS_M\" },"),
    ("ReiserFS at offset 64", "{ FS_REISER, 128, 8,  52,", "{ FS_REISER, 128, 8,  64,"),
    ("UFS2 not looked for", "{ FS_UFS,    130, 4,  348,", "{ FS_UFS,    131, 4,  348,"),
    ("the recognition sequence not walked", "            if (v) return v;", "            ;"),
    ("descriptors each 512 bytes, as WINUSB 1.4-pre", "n += 4) {", "n++) {"),
    ("eighteen descriptors read", "n < 128 && !vol_read", "n < 136 && !vol_read"),
    ("NSR taken with no extended area", "        else if (bea && (!memcmp", "        else if ((!memcmp"),
    ("NSR03 not known", " || !memcmp(secbuf + 1, \"NSR03\", 5)", ""),
    ("the sequence not ended by another sector", "memcmp(secbuf + 1, \"TEA01\", 5)) break;", "memcmp(secbuf + 1, \"TEA01\", 5)) continue;"),
    ("BOOT2 ends the sequence", "memcmp(secbuf + 1, \"BOOT2\", 5) && ", ""),
    ("ISO 9660 not remembered", "    if (iso) return FS_ISO;", "    ;"),
    ("an extended area alone not UDF", "    return bea ? FS_UDF : 0;", "    return 0;"),
    ("a sector read once for every signature of the disk", "        if (g->sector != at) {", "        if (g->sector > at + 200) {"),
    ("a sector that failed compared all the same", "        if (have && !memcmp(secbuf + g->off", "        if (!memcmp(secbuf + g->off"),
    ("a table's block past the disk asked for", "    if (d->sectors && lba >= d->sectors) return -1;", "    ;"),
    ("a table's block at the disk's end asked for", "    if (d->sectors && lba >= d->sectors) return -1;\r\n    return vol_read(d, rdcu_mul64(lba, f), 0, n);",
     "    if (d->sectors && lba > d->sectors) return -1;\r\n    return blk_read_abs(d, rdcu_mul64(lba, f) + n, 1, secbuf);"),
    ("a table's last block refused", "lba >= d->sectors) return -1;", "lba + 1 >= d->sectors) return -1;"),
    ("a GPT's header not bounded", "        if (tab_read(d, 1, 0)) return n;", "        if (blk_read_abs(d, d->ssize / 512, 1, secbuf)) return n;"),
    ("a GPT's entries not bounded", "tab_read(d, entlba, (k * esz) / 512)", "blk_read_abs(d, rdcu_mul64(entlba, d->ssize / 512) + (k * esz) / 512, 1, secbuf)"),
    ("a chain's sum taken in 32 bits", "                u64 nx = (u64)ext + ", "                u64 nx = ext + "),
    ("a logical drive's start taken in 32 bits", "                u64 first = cur + *", "                u64 first = (u32)cur + *"),
    ("a partition with nothing known gets no letter", "    return FS_UNKNOWN;", "    return FS_NONE;"),
    ("the reserved partition gets a letter", "    return !memcmp(e, msr, 16) || ", "    return "),
    ("the BIOS boot partition gets a letter", " || !memcmp(e, bios, 16);", ";"),
    ("the GPT types not asked", "            novol = gpt_novol(e);", "            novol = 0;"),
    ("novol not heeded", "        if (pe[i].fs == FS_UNKNOWN && pe[i].novol) continue;", "        ;"),
    ("a file system in an entry of the reserved type left out", "if (pe[i].fs == FS_UNKNOWN && pe[i].novol) continue;", "if (pe[i].novol) continue;"),
    ("the status bytes not checked", "        if (m[446 + i * 16] & 0x7F) return 0;", "        ;"),
    ("the status byte 80h refused", "m[446 + i * 16] & 0x7F", "m[446 + i * 16] & 0xFF"),
    ("the status bytes of three entries checked", "    for (i = 0; i < 4; i++)\r\n        if (m[", "    for (i = 0; i < 3; i++)\r\n        if (m["),
    ("a GPT's protective entry gets a letter", "e[4] == 0xEE || ", ""),
    ("ReFS's name by four bytes", "memcmp(b + 3, \"ReFS\\0\\0\\0\", 8)", "memcmp(b + 3, \"ReFS\", 4)"),
    ("ReFS by its name alone", "return memcmp(b + 16, \"FSRS\", 4) ? FS_NONE : FS_REFS;", "return FS_REFS;"),
    ("exFAT by its name alone", "return zeros(b + 11, 53) ? FS_EXFAT : FS_NONE;", "return FS_EXFAT;"),
    ("exFAT's zeros short by one", "zeros(b + 11, 53)", "zeros(b + 11, 52)"),
    ("NTFS and BitLocker by name alone", "    if (b[11] || !b[12] || b[12] > 16 || (b[12] & (b[12] - 1)) || !zeros(b + 14, 5)) return FS_NONE;", "    ;"),
    ("the sector size's low byte not checked", "    if (b[11] || !b[12]", "    if (!b[12]"),
    ("a sector size of 0 taken", "b[11] || !b[12] || ", "b[11] || "),
    ("a sector size of 8,192 taken", "b[12] > 16", "b[12] > 32"),
    ("a sector size of 4,096 refused", "b[12] > 16", "b[12] >= 16"),
    ("a sector size of no power of two taken", " || (b[12] & (b[12] - 1))", ""),
    ("the FATs not checked", "!zeros(b + 14, 5)", "!zeros(b + 14, 2)"),
    ("the root entries not checked whole", "!zeros(b + 14, 5)", "!zeros(b + 14, 4)"),
    ("BitLocker not looked for", "    if (!memcmp(b + 3, \"-FVE-FS-\", 8)) return FS_BITLK;", "    ;"),
    ("a whole disk of NTFS, exFAT, ReFS or BitLocker read as a table", "    if (boot_fs(mbr) ||", "    if ("),
    ("ReiserFS by its six letters", "{ FS_REISER, 128, 8,  52,  \"ReIsErFs\" }", "{ FS_REISER, 128, 6,  52,  \"ReIsErFs\" }"),
    ("ReiserFS by seven letters", "{ FS_REISER, 128, 8,  52,  \"ReIsErFs\" }", "{ FS_REISER, 128, 7,  52,  \"ReIsErFs\" }"),
    ("ReiserFS 3.6 by eight letters", "{ FS_REISER, 128, 9,  52,  \"ReIsEr2Fs\" }", "{ FS_REISER, 128, 8,  52,  \"ReIsEr2Fs\" }"),
    ("ReiserFS 3.6 not looked for", "    { FS_REISER, 128, 9,  52,  \"ReIsEr2Fs\" },\r\n", ""),
    ("ReiserFS's third name by eight letters", "{ FS_REISER, 128, 9,  52,  \"ReIsEr3Fs\" }", "{ FS_REISER, 128, 8,  52,  \"ReIsEr3Fs\" }"),
    ("ReiserFS's third name not looked for", "    { FS_REISER, 128, 9,  52,  \"ReIsEr3Fs\" },\r\n", ""),
    ("the signatures before FAT", "    if (bpb_valid(secbuf)) return FS_FAT;\r\n    return fs_signature(d, start, size);",
     "    {\r\n        int v = fs_signature(d, start, size);\r\n        if (v != FS_UNKNOWN) return v;\r\n    }\r\n"
     "    if (vol_read(d, start, size, 0)) return FS_NONE;\r\n    if (bpb_valid(secbuf)) return FS_FAT;\r\n    return FS_UNKNOWN;"),
    ("a placeholder with an unreadable first sector made writable", "    if (!found && fs == FS_NONE && (u->state & US_FOREIGN)) return 0;", "    ;"),
    ("a FAT unit made UNKNOWN when its boot sector goes", "    if (!found && fs == FS_UNKNOWN && !(u->state & US_FOREIGN)) fs = FS_NONE;", "    ;"),
    ("the scan's finding read again at the attach", "    int fs = found ? found : classify(", "    int fs = classify("),
    ("the query without category 48h", "if (cat != 0x08 && (cat != 0x48 || !fat32_dos())) return 0;", "if (cat != 0x08) return 0;"),
    ("the query's 48h on a DOS without FAT32", "(cat != 0x48 || !fat32_dos())", "cat != 0x48"),
    ("the query for every category", "    if (cat != 0x08 && (cat != 0x48 || !fat32_dos())) return 0;", "    ;"),
    ("the query without 47h", "0x46, 0x47, 0x60,", "0x46, 0x60,"),
    ("the query with 48h's minor code 68h", "0x66, 0x67 };", "0x66, 0x67, 0x68 };"),
    ("a write protection cleared after the mount not followed", "(u->state & US_WPROT) && (d->kind != DK_NVME || d->wprot))", "(u->state & US_WPROT))"),
    ("a USB disk's write protection followed as an NVMe disk's", "(d->kind != DK_NVME || d->wprot)", "d->wprot"),
    ("a track's address wrapping past 32 bits", "track > (0xFFFFFFFFUL - sec) / spt || ", ""),
    ("a partition past the disk's end taken", "        if (first > last || !volume_fits(d, start)) {", "        if (first > last) {"),
    ("a partition that ends at the disk's last block taken as past it", "    if (last >= d->sectors) {", "    if (last + 1 >= d->sectors) {"),
    ("a partition that ends one block past the disk taken as on it", "    if (last >= d->sectors) {", "    if (last > d->sectors) {"),
    ("a volume one sector longer than the disk taken", "    return n && n <= dev_sectors512(d) - start;", "    return n && n <= dev_sectors512(d) - start + 1;"),
    ("a volume that ends with the disk refused", "    return n && n <= dev_sectors512(d) - start;", "    return n && n < dev_sectors512(d) - start;"),
    ("a unit that runs past the disk", "        last = d->sectors - 1;\r\n        *read = first <= last;\r\n        if (first > last ||", "        *read = first < d->sectors;\r\n        if (first >= d->sectors ||"),
    ("the count of partitions past the end not begun again", "    d->past = 0;\r\n", ""),
    ("partitions past the end not counted", "    if (d->past < 0xFF) d->past++;\r\n", ""),
    ("a volume's end taken in the table's blocks", "n <= dev_sectors512(d) - start;", "n <= d->sectors - start;"),
    ("a start's bits past 32 dropped in a unit", "            u->lba_hi = (u8)rdcu_shr64(pe[j].start, 32);", "            u->lba_hi = 0;"),
    ("a unit's sector added in 32 bits", "    return u->lba | rdcu_shl64(u->lba_hi, 32);", "    return u->lba;"),
    ("a partition of 2^32 blocks and more left out", "    return (u32)MIN(last - first, 0xFFFFFFFEUL) + 1;", "    return last - first >= 0xFFFFFFFFUL ? 0 : (u32)(last - first) + 1;"),
    ("a partition's size of 2^32 blocks and more wrapped", "(u32)MIN(last - first, 0xFFFFFFFEUL) + 1;", "(u32)(last - first) + 1;"),
    ("a far volume's hidden sectors kept", "    if (u->lba_hi || u->lba / (", "    if (0 && u->lba / ("),
    ("an entry with no volume takes a place", "if (fs == FS_NONE || fs == FS_UNKNOWN) continue;", ";"),
    ("the partition's end taken as the volume's for its tracks", "    if (!n || n > u->sectors) n = u->sectors;", "    n = u->sectors;"),
    ("a cylinder cut to 16 bits taken in the volume", "(d->kind == DK_NVME || past_cylinders(u, spt, heads))", "(d->kind == DK_NVME)"),
    ("a far volume with no geometry keeps its hidden sectors", "(spt ? spt : 63) * (heads ? heads : 255)", "(spt * heads ? spt * heads : 0xFFFFFFFFUL)"),
    ("a table's sector not read again after a volume's", "(off == 0 || again)", "(off == 0)"),
    ("the far extended partition not counted", "                if (mbr_table(mbr)) no_letter(", "                if (0) no_letter("),
    ("a track written before the volume made at the volume's own", " || ((d->kind == DK_NVME || past_cylinders(u, spt, heads)) && abs < hidden)) {", ") {"),
    ("a USB disk's track held to an NVMe disk's rule", " || ((d->kind == DK_NVME || past_cylinders(u, spt, heads)) && abs < hidden)) {", " || abs < hidden) {"),
    ("writes to a placeholder let through", "        if (wr || start >= SYN_SECTORS", "        if (start >= SYN_SECTORS"),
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
        sys.exit("fsalter: no compile command")
    def read(name):
        with open(os.path.join(os.path.dirname(os.path.abspath(a.src)), name), "rb") as f:
            return f.read().decode("ascii")
    def one(item):
        n, (what, old, new, *other) = item
        # an alteration of the file rdcublk.c includes names it
        name = other[0] if other else os.path.basename(a.src)
        text = read(name)
        if text.count(old) != 1:
            print("fsalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), name))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        for part, body in (("rdcublk.c", read("rdcublk.c")), (name, text.replace(old, new))):
            with open(os.path.join(d, part), "wb") as f:
                f.write(body.encode("ascii"))
        exe = os.path.join(d, "blkmodel.exe" if os.name == "nt" else "blkmodel")
        c = [x.replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("fsalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if "FAIL" in ln]
        if r.returncode == 0:
            print("fsalter: %d (%s): blkmodel passed the altered copy" % (n, what))
            return 1
        else:
            print("fsalter: %d (%s): failed as it must, %s" % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("fsalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
