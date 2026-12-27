/* rdcumkbs.c - the sector and the order of writes of RDCUMKB.EXE (design record 0017, sections 9
   and 10.7): the BPB read and refused or taken, the RDCUBOOT sector merged around the disk's
   BPB, the primary partition found in a BIOS disk's sector 0, and the runs of the maker and of
   its undo over struct mkb_ops. No DOS call: the host test runs it over a fake disk.

   Written new in rdc-usb-dos. */
#include <string.h>
#include "rdcumkbs.h"

static unsigned le16(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static unsigned long le32(const unsigned char *p)
{
    return (unsigned long)le16(p) | ((unsigned long)le16(p + 2) << 16);
}

/* the extended BPB's signature: 29h whole, 28h the short form of DOS 4 (no label, no type) */
static int ebpb(const unsigned char *sec)
{
    return sec[0x26] == 0x29 || sec[0x26] == 0x28;
}

unsigned long mkb_total(const unsigned char *sec)
{
    unsigned t = le16(sec + 0x13);
    return t ? (unsigned long)t : le32(sec + 0x20);
}

unsigned long mkb_hidden(const unsigned char *sec)
{
    return le32(sec + 0x1C);
}

int mkb_fat(const unsigned char *sec, unsigned long *clusters)
{
    unsigned spc = sec[0x0D], rsvd = le16(sec + 0x0E), nfats = sec[0x10];
    unsigned roots = le16(sec + 0x11), spf = le16(sec + 0x16);
    unsigned long total = mkb_total(sec), meta, n, need;
    int fat;

    if (le16(sec + 0x0B) != MKB_SEC)
        return -MKB_E_BPS;
    if (sec[510] != 0x55 || sec[511] != 0xAA)
        return -MKB_E_SIG;
    /* FAT32 has no sectors a FAT in the old field and no root directory entries */
    if (spf == 0 || roots == 0)
        return -MKB_E_FAT32;
    if (spc == 0 || (spc & (spc - 1)) != 0 || rsvd == 0 || nfats == 0)
        return -MKB_E_LAYOUT;
    /* the boot sector rounds the root directory up in 16 bits (add cx, 15): a count that is
       not a multiple of 16 is refused, so that 65,520 is the most it takes */
    if (roots % 16 != 0)
        return -MKB_E_LAYOUT;
    meta = (unsigned long)rsvd + (unsigned long)nfats * spf + ((unsigned long)roots * 32 + MKB_SEC - 1) / MKB_SEC;
    if (total <= meta)
        return -MKB_E_LAYOUT;
    n = (total - meta) / spc;
    if (n == 0)
        return -MKB_E_LAYOUT;
    /* the counts that tell FAT12 from FAT16 from FAT32 (Microsoft's FAT specification) */
    if (n < 4085UL)
        fat = 12;
    else if (n < 65525UL)
        fat = 16;
    else
        return -MKB_E_FAT32;
    /* a FAT too small for its clusters: the chain of a file near the end would be read past it */
    need = fat == 12 ? ((n + 2) * 3 + 1) / 2 : (n + 2) * 2;
    if (need > (unsigned long)spf * MKB_SEC)
        return -MKB_E_LAYOUT;
    if (clusters)
        *clusters = n;
    return fat;
}

int mkb_ours(const unsigned char *sec)
{
    static const char name[] = "RDCUBOOTBIN";
    unsigned i;
    if (sec[0] != 0xEB || sec[1] != MKB_CODE_AT - 2 || sec[2] != 0x90)
        return 0;
    for (i = MKB_CODE_AT; i + 11 <= 510; i++)
        if (!memcmp(sec + i, name, 11))
            return 1;
    return 0;
}

void mkb_merge(unsigned char *out, const unsigned char *disk, const unsigned char *code, int fat, int floppy)
{
    memcpy(out, disk, MKB_SEC);
    memcpy(out, code, 3);
    if (disk[0x26] != 0x29) {
        if (disk[0x26] != 0x28) {
            /* a BPB of DOS 3: from 24h on its own boot code. DOS 3.0 to 3.2 end the BPB at
               the hidden sectors' low word, so that 1Eh to 23h are code too: a count of 16
               bits needs no 32-bit one, and a floppy has no hidden sectors (B20) */
            out[0x24] = floppy ? 0x00 : 0x80;
            out[0x25] = 0;
            memset(out + 0x27, 0, 4);
            if (le16(disk + 0x13) != 0)
                memset(out + 0x20, 0, 4);
            if (floppy)
                memset(out + 0x1E, 0, 2);
        }
        out[0x26] = 0x29;
        memcpy(out + 0x2B, "NO NAME    ", 11);
    }
    /* the boot sector tells FAT16 from FAT12 by this label (record 0017, question 679) */
    memcpy(out + 0x36, fat == 16 ? "FAT16   " : "FAT12   ", 8);
    memcpy(out + MKB_CODE_AT, code + MKB_CODE_AT, MKB_SEC - MKB_CODE_AT);
}

int mkb_fat_type(int type)
{
    return type == 0x01 || type == 0x04 || type == 0x06 || type == 0x0E;
}

int mkb_mbr_find(const unsigned char *mbr, unsigned long lba, unsigned long total, int *type)
{
    int i, n = 0;
    if (mbr[510] != 0x55 || mbr[511] != 0xAA)
        return 0;
    /* a boot sector of a disk with no partition table has no such status bytes */
    for (i = 0; i < 4; i++)
        if (mbr[0x1BE + 16 * i] != 0x00 && mbr[0x1BE + 16 * i] != 0x80)
            return 0;
    for (i = 0; i < 4; i++) {
        const unsigned char *e = mbr + 0x1BE + 16 * i;
        if (!mkb_fat_type(e[4]) || lba == 0 || le32(e + 8) != lba || le32(e + 12) < total)
            continue;
        n++;
        if (type)
            *type = e[4];
    }
    return n;
}

int mkb_check(const struct mkb_drive *d, const unsigned char *sec, int nprimary, int *fat)
{
    int f;
    if (d->remote)
        return MKB_E_REMOTE;
    if (d->served)
        return MKB_E_SERVED;
    if (!d->floppy && d->boot)
        return MKB_E_BOOT;
    f = mkb_fat(sec, NULL);
    if (f < 0)
        return -f;
    if (d->floppy) {
        if (f != 12)
            return MKB_E_FLOPPYFS;
        if (mkb_total(sec) < MKB_FLOPPY_MIN)
            return MKB_E_SMALL;
        if (ebpb(sec) ? mkb_hidden(sec) != 0 : le16(sec + 0x1C) != 0)
            return MKB_E_HIDDEN;
    } else if (nprimary == 0) {
        return MKB_E_PRIMARY;
    } else if (nprimary > 1) {
        return MKB_E_AMBIG;
    }
    if (fat)
        *fat = f;
    return MKB_OK;
}

static const char *why(int r)
{
    switch (r) {
    case MKB_E_REMOTE:   return "%s is not a local DOS drive: nothing changed";
    case MKB_E_SERVED:   return "%s is served by RDCUDOS.SYS or RDCUBOOT: nothing changed";
    case MKB_E_BOOT:     return "%s is the drive DOS started from: nothing changed";
    case MKB_E_BPS:      return "%s is not of 512-byte sectors: nothing changed";
    case MKB_E_SIG:      return "%s has no boot signature: nothing changed";
    case MKB_E_FAT32:    return "%s is FAT32, which RDCUBOOT does not read: nothing changed";
    case MKB_E_LAYOUT:   return "The BPB of %s is not one of FAT12 or FAT16: nothing changed";
    case MKB_E_FLOPPYFS: return "%s is a floppy of FAT16; RDCUBOOT takes FAT12 floppies: nothing changed";
    case MKB_E_SMALL:    return "%s is smaller than 720 KB: nothing changed";
    case MKB_E_HIDDEN:   return "The BPB of %s counts hidden sectors, which a floppy has none of: nothing changed";
    case MKB_E_PRIMARY:  return "%s is not a primary FAT12 or FAT16 partition of a BIOS hard disk: nothing changed";
    case MKB_E_AMBIG:    return "%s matches more than one primary partition: nothing changed";
    }
    return "%s: nothing changed";
}

static const char *const files[3] = { MKB_LOADER, MKB_CORE, MKB_CFG };

int mkb_make(const struct mkb_ops *op, void *c, const struct mkb_drive *d, const unsigned char *code, int yes)
{
    static unsigned char sec[MKB_SEC], old[MKB_SEC], nw[MKB_SEC], chk[MKB_SEC];
    char dl[3];
    int fat = 0, np = 0, type = 0, ours, sv, cfg, nf, i, r;

    dl[0] = (char)('A' + d->letter);
    dl[1] = ':';
    dl[2] = 0;
    if (d->remote) {
        op->say(c, why(MKB_E_REMOTE), dl);
        return MKB_E_REMOTE;
    }
    if (op->read(c, sec)) {
        op->say(c, "Cannot read the boot sector of %s: nothing changed", dl);
        return MKB_E_READ;
    }
    /* only a partition the refusals before it leave is looked for in the BIOS's disks */
    if (!d->floppy && !d->served && !d->boot && mkb_fat(sec, NULL) > 0)
        np = op->primary(c, sec, &type);
    r = mkb_check(d, sec, np, &fat);
    if (r) {
        op->say(c, why(r), dl);
        return r;
    }
    for (i = 0; i < 2; i++) {
        if (!op->have(c, files[i])) {
            op->say(c, "%s is not beside RDCUMKB.EXE: nothing changed", files[i]);
            return MKB_E_FILE;
        }
    }
    cfg = op->have(c, MKB_CFG);
    nf = cfg ? 3 : 2;
    ours = mkb_ours(sec);
    sv = op->saved(c, old);
    if (ours && sv < 0) {
        op->say(c, "RDCUBOOT.SAV on %s cannot be read: nothing changed", dl);
        return MKB_E_BADSAVE;
    }
    mkb_merge(nw, sec, code, fat, d->floppy);

    /* what will be done, then the question (section 9: every write asked for first) */
    op->say(c, d->floppy ? "%s, a floppy of FAT12, is to be made a start floppy for RDCUBOOT:"
                         : fat == 16 ? "%s, a primary partition of FAT16, is to be made a start partition for RDCUBOOT:"
                                     : "%s, a primary partition of FAT12, is to be made a start partition for RDCUBOOT:", dl);
    for (i = 0; i < nf; i++)
        op->say(c, d->samedir ? "  %s compared (RDCUMKB.EXE runs from that root)" : "  %s copied to its root and compared", files[i]);
    if (!ours)
        op->say(c, sv == 0 ? "  its boot sector saved as %s, in place of the one there" : "  its boot sector saved as %s", MKB_SAVE);
    else if (sv == 0)
        op->say(c, "  %s kept: the boot sector is RDCUBOOT's already, and that file holds the one before", MKB_SAVE);
    else
        op->say(c, "  no %s: the boot sector is RDCUBOOT's already and cannot be undone", MKB_SAVE);
    op->say(c, "  the RDCUBOOT boot sector written around its BPB and read back", NULL);
    /* record 0017, section 11: the warning some BIOSes give when a boot sector is written */
    op->say(c, "A BIOS that guards boot sectors may ask whether this write is wanted: it is.", NULL);
    if (!yes && !op->ask(c)) {
        op->say(c, "Nothing changed.", NULL);
        return MKB_E_NO;
    }

    /* 1. the files, so that a sector written never names a loader that is not there */
    for (i = 0; i < nf; i++) {
        if (!d->samedir && op->copy(c, files[i])) {
            op->say(c, "Cannot copy %s: the boot sector is not changed", files[i]);
            return MKB_E_COPY;
        }
        if (op->compare(c, files[i]) != 0) {
            op->say(c, "%s on the drive is not the one beside RDCUMKB.EXE: the boot sector is not changed", files[i]);
            return MKB_E_COPY;
        }
    }
    /* 2. the old sector, kept from the first run where the sector is ours already */
    if (!ours && op->save(c, sec)) {
        op->say(c, "Cannot write %s: the boot sector is not changed", MKB_SAVE);
        return MKB_E_SAVE;
    }
    /* 3. the new sector, read back */
    if (op->write(c, nw) || op->read(c, chk) || memcmp(chk, nw, MKB_SEC)) {
        op->say(c, ours ? "The boot sector of %s was not written as it should be"
                        : "The boot sector of %s was not written as it should be; RDCUBOOT.SAV holds the one before", dl);
        return MKB_E_WRITE;
    }
    op->say(c, d->floppy ? "Done. Start the computer from %s with the USB disk plugged in."
                         : "Done. %s starts RDCUBOOT once its partition is the one the computer starts: make it active with FDISK, or choose it in a boot manager.", dl);
    return MKB_OK;
}

int mkb_undo(const struct mkb_ops *op, void *c, const struct mkb_drive *d, int yes)
{
    static unsigned char sec[MKB_SEC], old[MKB_SEC], chk[MKB_SEC];
    char dl[3];
    int sv, cmp = -1, i, f;

    dl[0] = (char)('A' + d->letter);
    dl[1] = ':';
    dl[2] = 0;
    if (d->remote || d->served) {
        op->say(c, why(d->remote ? MKB_E_REMOTE : MKB_E_SERVED), dl);
        return d->remote ? MKB_E_REMOTE : MKB_E_SERVED;
    }
    if (op->read(c, sec)) {
        op->say(c, "Cannot read the boot sector of %s: nothing changed", dl);
        return MKB_E_READ;
    }
    if (!mkb_ours(sec)) {
        op->say(c, "The boot sector of %s is not RDCUBOOT's: nothing changed", dl);
        return MKB_E_NOTOURS;
    }
    sv = op->saved(c, old);
    if (sv > 0) {
        op->say(c, "No RDCUBOOT.SAV on %s: the boot sector cannot be put back", dl);
        return MKB_E_NOSAVE;
    }
    /* the saved sector must be one this file system's sector was made from: merged around the
       code there, its BPB from 0Bh to 23h is that sector's (B20's bytes made as the maker made them);
       a label changed since is not a reason to refuse */
    f = sv == 0 ? mkb_fat(old, NULL) : -1;
    memset(chk, 0, MKB_SEC);
    if (f > 0)
        mkb_merge(chk, old, sec, f, d->floppy);
    if (sv < 0 || mkb_ours(old) || f < 0 || memcmp(chk + 0x0B, sec + 0x0B, 0x24 - 0x0B)) {
        op->say(c, "RDCUBOOT.SAV on %s is not the boot sector this file system had: nothing changed", dl);
        return MKB_E_BADSAVE;
    }
    if (!d->samedir)
        cmp = op->compare(c, MKB_CFG);
    op->say(c, "%s is to have its own boot sector again:", dl);
    op->say(c, "  the boot sector saved in %s written back and read back", MKB_SAVE);
    if (d->samedir) {
        op->say(c, "  the files kept: RDCUMKB.EXE runs from that root", NULL);
    } else {
        op->say(c, "  %s deleted", MKB_LOADER);
        op->say(c, "  %s deleted", MKB_CORE);
        if (cmp == 0)
            op->say(c, "  %s deleted", MKB_CFG);
        else if (cmp > 0)
            op->say(c, "  %s kept: it is not the one beside RDCUMKB.EXE", MKB_CFG);
    }
    op->say(c, "  %s deleted", MKB_SAVE);
    if (!yes && !op->ask(c)) {
        op->say(c, "Nothing changed.", NULL);
        return MKB_E_NO;
    }
    if (op->write(c, old) || op->read(c, chk) || memcmp(chk, old, MKB_SEC)) {
        op->say(c, "The boot sector of %s could not be put back; RDCUBOOT.SAV is kept", dl);
        return MKB_E_WRITE;
    }
    /* the files, then RDCUBOOT.SAV, once the sector is back */
    for (i = 0; !d->samedir && i < 3; i++) {
        if (i == 2 && cmp != 0)
            break;
        if (op->remove(c, files[i]) < 0)
            op->say(c, "Cannot delete %s", files[i]);
    }
    if (op->remove(c, MKB_SAVE) < 0)
        op->say(c, "Cannot delete %s", MKB_SAVE);
    op->say(c, "Done. %s has its own boot sector again.", dl);
    return MKB_OK;
}
