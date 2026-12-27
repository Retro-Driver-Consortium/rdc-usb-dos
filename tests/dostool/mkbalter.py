#!/usr/bin/env python3
"""mkbalter.py - altered copies of src/dostools/rdcumkbs.c that tests/dostool/mkbtest.c must fail.

Written new in rdc-usb-dos; test code (design record 0017, section 10.7). Each
alteration undoes one rule of RDCUMKB.EXE's sector, its refusals or its order of
writes; the copy is written into a folder of its own, mkbtest.c is built with it
and run, and it must fail. A test that passes an altered copy proves nothing
about that rule. Each alteration's text must occur exactly once in rdcumkbs.c,
so that an edit of the file that moves the text stops this script rather than
leaving the alteration a no-op.

    python mkbalter.py --src rdcumkbs.c --work DIR -- <the compile command>

In the compile command, {src} stands for the altered copy, {inc} for its folder
and {exe} for the program to build; the command is run with the environment as
given, then {exe} is run. An altered copy may leave code unreachable or a
variable unused, so the command should not make warnings errors.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

N = "\r\n"

ALTERATIONS = [
    # the BPB
    ("sectors of other than 512 bytes taken",
     "    if (le16(sec + 0x0B) != MKB_SEC)" + N + "        return -MKB_E_BPS;", ""),
    ("no boot signature taken",
     "    if (sec[510] != 0x55 || sec[511] != 0xAA)" + N + "        return -MKB_E_SIG;", ""),
    ("a BPB with no root directory entries taken for FAT12 or FAT16",
     "if (spf == 0 || roots == 0)", "if (spf == 0)"),
    ("a cluster size not a power of two taken",
     "(spc & (spc - 1)) != 0 || ", ""),
    ("no reserved sector taken",
     " || rsvd == 0", ""),
    ("no FAT taken",
     " || nfats == 0", ""),
    ("a count that ends before the data area taken",
     "    if (total <= meta)" + N + "        return -MKB_E_LAYOUT;", ""),
    ("no cluster taken",
     "    if (n == 0)" + N + "        return -MKB_E_LAYOUT;", ""),
    ("FAT12 up to 4,085 clusters",
     "if (n < 4085UL)", "if (n < 4086UL)"),
    ("FAT16 up to 65,525 clusters",
     "else if (n < 65525UL)", "else if (n < 65526UL)"),
    ("a FAT too small for its clusters taken",
     "    if (need > (unsigned long)spf * MKB_SEC)" + N + "        return -MKB_E_LAYOUT;", ""),
    ("the FAT's size of the other FAT",
     "need = fat == 12 ?", "need = fat == 16 ?"),
    # this package's sector
    ("any jump taken as this package's",
     "    if (sec[0] != 0xEB || sec[1] != MKB_CODE_AT - 2 || sec[2] != 0x90)" + N + "        return 0;", ""),
    ("the loader's name looked for in the BPB too",
     "for (i = MKB_CODE_AT; i + 11 <= 510; i++)", "for (i = 0; i + 11 <= 510; i++)"),
    # the merge
    ("a whole extended BPB rewritten",
     "    if (disk[0x26] != 0x29) {", "    if (1) {"),
    ("DOS 4's short form taken for DOS 3",
     "        if (disk[0x26] != 0x28) {", "        if (1) {"),
    ("a DOS 3.0 floppy's code left as its hidden sectors' high word (B20)",
     "            if (floppy)" + N + "                memset(out + 0x1E, 0, 2);" + N, ""),
    ("a DOS 3.0 BPB's code left as its 32-bit count (B20)",
     "            if (le16(disk + 0x13) != 0)" + N + "                memset(out + 0x20, 0, 4);" + N, ""),
    ("drive 00h written for a partition",
     "out[0x24] = floppy ? 0x00 : 0x80;", "out[0x24] = 0x00;"),
    ("the label kept from the disk",
     "        memcpy(out + 0x2B, \"NO NAME    \", 11);" + N, ""),
    ("FAT12 written for every disk",
     "fat == 16 ? \"FAT16   \" : \"FAT12   \"", "\"FAT12   \""),
    ("the disk's boot code kept",
     "    memcpy(out + MKB_CODE_AT, code + MKB_CODE_AT, MKB_SEC - MKB_CODE_AT);", ""),
    ("the disk's jump kept",
     "    memcpy(out, code, 3);", ""),
    # the partition table
    ("a sector 0 with no signature read as a partition table",
     "    if (mbr[510] != 0x55 || mbr[511] != 0xAA)" + N + "        return 0;" + N + "    /* a boot", "    /* a boot"),
    ("status bytes not checked",
     "        if (mbr[0x1BE + 16 * i] != 0x00 && mbr[0x1BE + 16 * i] != 0x80)" + N + "            return 0;", "        ;"),
    ("a partition shorter than its file system taken",
     " || le32(e + 12) < total", ""),
    ("an entry at sector 0 taken",
     " || lba == 0 ||", " ||"),
    ("FAT16 LBA not taken",
     " || type == 0x0E;", ";"),
    # the refusals
    ("the drive DOS started from taken",
     "    if (!d->floppy && d->boot)" + N + "        return MKB_E_BOOT;", ""),
    ("a floppy DOS started from refused",
     "    if (!d->floppy && d->boot)", "    if (d->boot)"),
    ("a drive of the driver taken",
     "    if (d->served)" + N + "        return MKB_E_SERVED;", ""),
    ("a floppy below 720 KB taken",
     "        if (mkb_total(sec) < MKB_FLOPPY_MIN)" + N + "            return MKB_E_SMALL;", ""),
    ("a floppy of FAT16 taken",
     "        if (f != 12)" + N + "            return MKB_E_FLOPPYFS;", ""),
    ("a DOS 3.0 floppy's hidden sectors read in 32 bits",
     "ebpb(sec) ? mkb_hidden(sec) != 0 : le16(sec + 0x1C) != 0", "mkb_hidden(sec) != 0"),
    ("two primary entries taken",
     "    } else if (nprimary > 1) {" + N + "        return MKB_E_AMBIG;" + N, ""),
    # the maker's order
    ("a remote drive read",
     "    if (d->remote) {" + N + "        op->say(c, why(MKB_E_REMOTE), dl);", "    if (0) {" + N + "        op->say(c, why(MKB_E_REMOTE), dl);"),
    ("a partition looked for for a floppy",
     "    if (!d->floppy && !d->served && !d->boot", "    if (!d->served && !d->boot"),
    ("RDCUCORE.BIN not required beside the program",
     "    for (i = 0; i < 2; i++) {" + N + "        if (!op->have(c, files[i])) {", "    for (i = 0; i < 1; i++) {" + N + "        if (!op->have(c, files[i])) {"),
    ("an unreadable RDCUBOOT.SAV beside a sector of ours ignored",
     "    if (ours && sv < 0) {", "    if (0) {"),
    ("the maker not asking",
     "        return MKB_E_NO;" + N + "    }" + N + N + "    /* 1. the files", "    }" + N + N + "    /* 1. the files"),
    ("a copy not compared",
     "        if (op->compare(c, files[i]) != 0) {", "        if (0) {"),
    ("a copy that failed ignored",
     "        if (!d->samedir && op->copy(c, files[i])) {", "        if (!d->samedir && (op->copy(c, files[i]), 0)) {"),
    ("RDCUBOOT.SAV written over on a second run",
     "    if (!ours && op->save(c, sec)) {", "    if (op->save(c, sec)) {"),
    ("a failed save ignored",
     "    if (!ours && op->save(c, sec)) {", "    if (!ours && (op->save(c, sec), 0)) {"),
    ("the new sector not read back",
     "    if (op->write(c, nw) || op->read(c, chk) || memcmp(chk, nw, MKB_SEC)) {", "    if (op->write(c, nw)) {"),
    # the undo
    ("a sector not ours undone",
     "    if (!mkb_ours(sec)) {", "    if (0) {"),
    ("RDCUBOOT.SAV of another file system put back",
     " || memcmp(chk + 0x0B, sec + 0x0B, 0x24 - 0x0B)) {", ") {"),
    ("RDCUBOOT.SAV compared to 1Dh alone",
     "0x24 - 0x0B", "0x1E - 0x0B"),
    ("RDCUBOOT.SAV compared as made for a partition always",
     "mkb_merge(chk, old, sec, f, d->floppy);", "mkb_merge(chk, old, sec, f, 0);"),
    ("a root directory count not a multiple of 16 taken",
     "    if (roots % 16 != 0)"+N+"        return -MKB_E_LAYOUT;", ""),
    ("RDCUBOOT.SAV that is ours put back",
     " || mkb_ours(old)", ""),
    ("the undo not asking",
     "        return MKB_E_NO;" + N + "    }" + N + "    if (op->write(c, old)", "    }" + N + "    if (op->write(c, old)"),
    ("the undo's write not checked",
     "    if (op->write(c, old) || op->read(c, chk) || memcmp(chk, old, MKB_SEC)) {", "    if ((op->write(c, old), 0)) {"),
    ("RDCUBOOT.CFG deleted though changed",
     "        if (i == 2 && cmp != 0)", "        if (0)"),
    ("the files deleted where the program runs from that root",
     "    for (i = 0; !d->samedir && i < 3; i++) {", "    for (i = 0; i < 3; i++) {"),
    ("RDCUBOOT.SAV kept after the undo",
     "    if (op->remove(c, MKB_SAVE) < 0)", "    if (0)"),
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
        sys.exit("mkbalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("mkbalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcumkbs.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "mkbtest.exe" if os.name == "nt" else "mkbtest")
        c = [x.replace("{src}", src).replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("mkbalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("mkbalter: %d (%s): mkbtest passed the altered copy" % (n, what))
            return 1
        else:
            print("mkbalter: %d (%s): failed as it must, %s" % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("mkbalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
