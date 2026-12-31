/* rdcubm.c - RDCUCORE.BIN: the BIOS disks' sectors read at INIT before the
   take-over, and the take-over's match of a disk to a BIOS disk (design record
   0002, sections 4.5 and 4.34); a disk that was away not served again (design
   record 0015); and the drives MS-DOS has of it put to its volumes (issue 0013).

   Written new in rdc-usb-dos; not from WINUSB. Moved out of rdcustor.c, which
   includes it, so that tests/dos-host/bmmodel.c builds it alone, giving it the
   disks, their sectors and kprintf. What it reads of rdcustor.c: struct sdisk
   and sd[], secs512, bios_in, i13map, bounce (blk.c's), blk_read_abs, crc32,
   kprintf, cb; for the slots' watch stor_on, st, sd_ops, copy_text, size_served;
   of rdcuusb.c, rdcu_hc_runs and rdcu_dev_bdf; of rdcutest.c,
   rdcu_mode.

   In mode 2 (RDCUBOOT.BIN, design record 0017) the disk the loader starts is chosen
   (boot_pick) and found again by its identity (boot_again), and the hard disks of the
   BIOS the loader read are taken out of the numbers where this image took their
   controller (boot_takeout; record 0017, section 6).

   A disk that has been away does not serve its BIOS disk again (the maintainers'
   answer to question 407; record 0015): DOS takes a BIOS disk for a fixed one and
   asks nothing, so what it keeps of the disk would be written over what another
   computer wrote there, or over another disk of the same model, and nothing short of
   the whole disk shows that nothing was changed. Away is every time the storage core
   lost the disk or its medium, whatever the reason; the BIOS disk answers "not ready"
   until a restart, and a disk that comes is the block layer's as any other.
   Lost is also a departure a command of the disk's met (rdcurw.c's sd_rw): the disk
   ends there, its BIOS disk latched away at once, and the slots' watch puts nothing in
   its place until the storage core has read another medium.

   A BIOS disk matches a disk when the sector count and the CRC-32 of each
   sector the BIOS read at boot are equal (section 4.5). A BIOS disk whose
   sector 0 has no boot signature (a new, all-zero stick) has only that sector
   as evidence, so it is served only when the BIOS says by EDD 3.0's device
   path that it is a USB disk, the BIOS gave its sector count, exactly one disk
   matches the count and the sector, and no other BIOS disk, of any kind, has the
   same count or a count that cannot be told from it (section 4.34; roadmap
   questions 300 and 340); otherwise it is not matched, and its calls are answered
   "not ready" where its controller was taken here (record 0051, section 4.2).

   The enhanced mode VxD (RDCU_POLL_CLASSES) has the slots' watch and the rule of a
   disk that was away from here; its match is by the hand-over's rows (src/vxd/rdcuvsto.c,
   design record 0010, section 9). */

#define BD_SECS     4

static struct biosdisk {
    u32 secs_lo, secs_hi;       /* the BIOS's sector count (48h), 0 unknown */
    u32 chs;                    /* cylinders times heads times sectors (08h) */
    u32 n;                      /* sectors recorded */
    u32 lba[BD_SECS];
    u32 crc[BD_SECS];
    u32 plan[BD_SECS], np, pi;  /* the sectors still to read after sector 0 */
    u32 part;                   /* the first partition's first sector, 0 none */
    u32 bad;                    /* a sector the BIOS failed */
    u32 nosig;                  /* sector 0 read without its boot signature (section 4.34) */
    u32 usb;                    /* the BIOS's EDD 3.0 device path says USB (section 4.34) */
    u32 state;                  /* BS_ */
    u32 key;                    /* the identity of the disk that serves it */
    struct sdisk *s;            /* that disk while it is present */
    u32 other;                  /* a valid EDD 3.0 device path of another interface than USB */
    u32 pci;                    /* a USB path's PCI location, bus << 8 | dev << 3 | fn, plus 1; 0 none */
    u32 to;                     /* mode 2: RDCU_TO_, boot_takeout's outcome */
    u32 own;                    /* mode 2: taken out as the disk chosen itself */
    u32 path;                   /* any valid EDD 3.0 path's PCI location, plus 1; 0 none (record 0052, 13) */
    u32 seen;                   /* its EDD answer read (the call made and not refused) */
} bd[CB_MAXBIOS];
#ifndef RDCU_POLL_CLASSES
static u32 nbd;
/* record 0051, sections 5.1 and 6 (rdcuwbs.c, which sets them): the DOS units given no
   disk while the boot group is offered, and a BIOS disk found again after Windows */
static u32 wb_units_off;
static int (*wb_refind)(struct sdisk *s);
#endif
enum { BS_NONE, BS_SERVED, BS_AMBIGUOUS, BS_AWAY };    /* away: for good (record 0015) */

/* record 0015: the storage devices that left, and the media seen to leave or change,
   since the driver's start of the controllers, whichever slot they had, or none: where
   one did before the match's end, no disk there can be told to be one that never left,
   since what comes may take another slot, or another reader, and its slot another disk;
   so none is served */
static u32 departed;

#ifndef RDCU_POLL_CLASSES

/* Mode 2 (design record 0017, sections 6 and 10.4.1): the hard disks of the BIOS as the loader
   read them before the controllers were taken, by the BIOS's own numbers; bd's 0 is the disk
   chosen there, drive 80h of the loader's map */
static struct biosdisk tb[CB_MAXBIOS];
static u32 ntb;

static u32 le32(const u8 *p)
{
    return p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static u32 le16(const u8 *p)
{
    return p[0] | ((u32)p[1] << 8);
}

/* a FAT boot sector's BPB: the first FAT's and the root directory's (or data
   area's) sectors, relative to the volume; 0 if it is not one */
static int fat_places(const u8 *b, u32 *fat, u32 *root)
{
    u32 rsv = le16(b + 14), nfat = b[16], sz = le16(b + 22);
    if (le16(b + 11) != 512 || b[13] == 0 || (b[13] & (b[13] - 1)) || rsv == 0 || nfat == 0 || nfat > 2) return 0;
    if (sz == 0) sz = le32(b + 36);
    if (sz == 0) return 0;
    *fat = rsv;
    *root = rsv + nfat * sz;
    return 1;
}

static int is_ext(u8 t)
{
    return t == 0x05 || t == 0x0F || t == 0x85;
}

/* the next sector to read after the one given, as the image names them: 0, the
   first partition's first sector, its first FAT sector, its root directory (or
   data area); FFFFFFFFh when there is none. The plan grows as each sector is read. */
static u32 next_sector(struct biosdisk *k, u32 lba, const u8 *b)
{
    u32 fat, root;
    if (k->n == 1) {
        /* sector 0: a volume with no table, or the first partition of the MBR */
        int i;
        if (b[510] != 0x55 || b[511] != 0xAA) return 0xFFFFFFFFUL;
        if ((b[0] == 0xEB || b[0] == 0xE9) && fat_places(b, &fat, &root)) {
            k->plan[k->np++] = fat;
            k->plan[k->np++] = root;
        } else {
            for (i = 0; i < 4; i++) {
                const u8 *e = b + 446 + i * 16;
                if (e[4] && !is_ext(e[4]) && le32(e + 12)) {
                    k->part = le32(e + 8);
                    k->plan[k->np++] = k->part;
                    break;
                }
            }
        }
    } else if (k->part != 0 && lba == k->part && fat_places(b, &fat, &root) && k->np + 2 <= BD_SECS) {
        k->plan[k->np++] = k->part + fat;
        k->plan[k->np++] = k->part + root;
    }
    return k->pi < k->np ? k->plan[k->pi++] : 0xFFFFFFFFUL;
}

/* section 4.34: does the BIOS's answer to INT 13h 48h, asked for 66 bytes, carry a
   valid EDD 3.0 device path whose interface type is USB? Phoenix's Enhanced Disk
   Drive Specification 3.0, the table of INT 13h 48h's result buffer: the size the
   BIOS returns at least 1Eh (the specification returns 1Eh even when the caller gave
   42h, the device path fields still defined up to byte 41h; the shell clears the
   buffer before the call, so fields the BIOS did not write fail the checks below),
   the key BEDDh at 1Eh, the length of the device path information at 20h (24h, the
   key included), the host bus type at 24h, the interface type at 28h ("USB" padded
   with spaces), and the checksum at 41h, the bytes from 1Eh to 41h summing to 0.
   Anything else is no identification. */
static int edd3_valid(const u8 *e)
{
    u32 i;
    u8 sum = 0;
    if (le16(e) < 0x1E) return 0;
    if (le16(e + 0x1E) != 0xBEDD) return 0;
    if (e[0x20] != 0x24) return 0;
    for (i = 0x1E; i <= 0x41; i++) sum = (u8)(sum + e[i]);
    if (sum != 0) return 0;
    return 1;
}

static int edd3_usb(const u8 *e)
{
    u32 i;
    if (!edd3_valid(e)) return 0;
    if (e[0x28] != 'U' || e[0x29] != 'S' || e[0x2A] != 'B') return 0;
    for (i = 0x2B; i < 0x30; i++)
        if (e[i] != ' ' && e[i] != 0) return 0;
    return 1;
}

/* design record 0017, section 10.4.1: the PCI location a valid EDD 3.0 path gives, bus << 8
   | dev << 3 | fn, plus 1; 0 where its host bus type is not PCI. The same table: the host bus
   type at 24h ("PCI" padded with a space), and for PCI the interface path at 30h, the bus,
   then the slot and the function. */
static u32 edd3_pci(const u8 *e)
{
    if (e[0x24] != 'P' || e[0x25] != 'C' || e[0x26] != 'I' || (e[0x27] != ' ' && e[0x27] != 0)) return 0;
    if (e[0x31] > 31 || e[0x32] > 7) return 0;
    return (((u32)e[0x30] << 8) | ((u32)e[0x31] << 3) | e[0x32]) + 1;
}

/* the timer entry with RDCU_TA_BIOS, in INIT before the boot loop: one sector of
   BIOS disk bios_in->drive, read by the shell through the BIOS; in mode 2 by the
   loader, into tb (design record 0017, section 10.4.1) */
void rdcu_stor_bios(void)
{
    struct rdcu_biosin *in = bios_in;
    struct biosdisk *k, *t = bd;
    u32 *nt = &nbd;
    if (in == NULL) return;
    in->next = 0xFFFFFFFFUL;
    if (in->drive >= CB_MAXBIOS) return;
    if (rdcu_mode == RDCU_MODE_BOOT) {
        t = tb;
        nt = &ntb;
    }
    k = &t[in->drive];
    if (in->lba == 0 && k->n == 0) {
        UsbMemSet(k, 0, sizeof(*k));
        k->secs_lo = in->secs_lo;
        k->secs_hi = in->secs_hi;
        k->chs = in->chs;
        k->usb = (u32)edd3_usb(in->edd);
        k->other = (u32)(edd3_valid(in->edd) && !k->usb);
        k->pci = k->usb ? edd3_pci(in->edd) : 0;
        k->path = edd3_valid(in->edd) ? edd3_pci(in->edd) : 0;
        k->seen = le16(in->edd) != 0;
        if (in->drive + 1 > *nt) *nt = in->drive + 1;
        if (rdcu_mode == RDCU_MODE_DOS && i13map != NULL) {
            /* design record 0051: the shell's hold answers "not ready" for a USB disk, or
               one not told from it, until the match (section 4.1 (1)); a valid path of
               another interface passes. The BIOS's own CHS fields of its 48h answer
               (+4, +8, +12, in an answer of 26 bytes or more whose information flags,
               +2, say by bit 1 that they are valid) for the service's 48h (section 4.4) */
            struct rdcu_i13disks *map = (struct rdcu_i13disks *)i13map;
            map->held[in->drive] = (u8)!k->other;
            if (le16(in->edd) >= 26 && (le16(in->edd + 2) & 2)) {
                map->p48c[in->drive] = le32(in->edd + 4);
                map->p48h[in->drive] = (u16)le32(in->edd + 8);
                map->p48s[in->drive] = (u16)le32(in->edd + 12);
            }
        }
        if (k->usb) {
            kprintf("BIOS disk %02xh: the BIOS's EDD 3.0 device path: a USB disk\n", 0x80 + in->drive);
        } else if (le16(in->edd + 0x1E) == 0xBEDD) {
            kprintf("BIOS disk %02xh: the BIOS's EDD 3.0 device path: interface %02x %02x %02x %02x, "
                    "size %lu, not a valid USB one\n", 0x80 + in->drive, in->edd[0x28], in->edd[0x29],
                    in->edd[0x2A], in->edd[0x2B], le16(in->edd));
        } else {
            kprintf("BIOS disk %02xh: no EDD 3.0 device path from the BIOS (size %lu)\n", 0x80 + in->drive,
                    le16(in->edd));
        }
    }
    if (k->n >= BD_SECS) return;
    if (!in->ok || (k->n == 0 && in->lba != 0)) {
        k->bad = 1;
        kprintf("BIOS disk %02xh: the BIOS did not read sector %lu\n", 0x80 + in->drive, in->lba);
        return;
    }
    if (k->n == 0) {
        const u8 *b = (const u8 *)in->buf;
        if (b[510] != 0x55 || b[511] != 0xAA) k->nosig = 1;
    }
    k->lba[k->n] = in->lba;
    k->crc[k->n] = crc32(0, (const void *)in->buf, 512);
    k->n++;
    in->next = next_sector(k, in->lba, (const u8 *)in->buf);
    kprintf("BIOS disk %02xh: sector %lu, CRC-32 %08lx%s\n", 0x80 + in->drive, in->lba, k->crc[k->n - 1],
            k->nosig ? ", no boot signature" : "");
}

/* a BIOS whose count of a disk ends at 32 bits, and a disk larger than that: it may be this one, and
   has to count as a match where another of just that count is there too (design record 0063). Not in
   the loader, where a match takes the BIOS's disk out of its numbers */
static int count_cut(u32 lo, u32 hi, struct sdisk *s)
{
    return rdcu_mode != RDCU_MODE_BOOT && secs512(s) > rdcu_shl64(1, 32) &&
           (hi == 0 ? lo == 0xFFFFFFFFUL : hi == 1 && lo == 0);
}

/* does disk s hold what BIOS disk k held at boot? the sector count, then each sector */
static int same_disk(struct biosdisk *k, struct sdisk *s)
{
    u32 i;
    u8 *buf = bounce + BOUNCE_SIZE;     /* blk.c's 8 KB past its bounce: free while no request runs */
    u64 n = secs512(s);
    if (k->bad || k->n == 0) return 0;
    if (k->secs_lo || k->secs_hi) {
        if (!count_cut(k->secs_lo, k->secs_hi, s) && (lo32(n) != k->secs_lo || hi32(n) != k->secs_hi)) return 0;
    } else if (hi32(n) == 0 && k->chs > lo32(n)) {
        return 0;
    }
    for (i = 0; i < k->n; i++) {
        if (blk_read_abs(&s->b, k->lba[i], 1, buf)) return 0;
        if (crc32(0, buf, 512) != k->crc[i]) return 0;
    }
    return 1;
}

/* section 4.34: another BIOS disk of t's n, of any kind, whose sector count is BIOS
   disk k's or cannot be told from it (no 48h count, and its cylinders, heads and
   sectors fit within k's count); k's count is known */
static int count_shared(const struct biosdisk *t, u32 n, u32 k)
{
    u32 j;
    for (j = 0; j < n; j++) {
        if (j == k) continue;
        if (t[j].secs_lo || t[j].secs_hi) {
            if (t[j].secs_lo == t[k].secs_lo && t[j].secs_hi == t[k].secs_hi) return 1;
        } else if (t[k].secs_hi != 0 || t[j].chs <= t[k].secs_lo) {
            return 1;
        }
    }
    return 0;
}

static void dos_drives(u32 no, struct sdisk *s);

/* On the contract (record 0002, section 4.47.3): rdcuclb.c's storage row notes a
   device offered a storage interface and, at its absence, tells this; a device
   whose configuration is not known is never presented on the contract */
void rdcu_stor_departed(void)
{
    departed++;
}

/* a disk slot whose medium generation is past its first attach's: its medium left, came
   or changed, whether or not a disk was registered for it then (1 at a slot's first
   attach; a slot used twice had a device that left). A CD drive's is no disk of a BIOS's */
static int medium_moved(void)
{
    u32 i;
    for (i = 0; i < UsbScsiSlotCount && i < SCSI_MAX_SLOTS; i++) {
        SCSI_SLOT_INFO si;
        UsbScsiGetSlot((int)i, &si);
        if (si.DeviceType == 0 && si.MediaGen > 1) return 1;
    }
    return 0;
}

static void match_undo(void);

static void serve_bios(u32 k, struct sdisk *s)
{
    bd[k].state = BS_SERVED;
    bd[k].s = s;
    bd[k].key = s->b.key;
    s->bios = (int)k;
    s->b.shared = (u8)(k + 1);
    if (i13map) i13map[k] = (u8)(k + 1);
    kprintf("BIOS disk %02xh is slot %d (%s): its INT 13h calls are served here\n", 0x80 + k, s->slot, s->b.model);
    dos_drives(k, s);
}

/* Mode 2, RDCUBOOT.BIN (design record 0017, sections 3 and 10.3; roadmap question 749):
   the disk the loader starts, as WINUSB 1.4-pre's find_disk chooses it. The disks
   registered, in the storage core's order of slots, of 512-byte sectors (none other is
   started: section 9 and the limits of task 15.8), are counted; want 0 takes the first
   whose sector 0 is read with the boot signature, want n the n-th counted whose sector 0
   is read. It is served as BIOS disk 0, drive 80h of the INT 13h map; no BIOS disk is
   read in this mode and no unit is made. 1 once a disk is taken. */
int boot_pick(u32 want)
{
    u32 i, n = 0;
    u8 *buf = bounce + BOUNCE_SIZE;     /* as same_disk */
    if (bd[0].state == BS_SERVED) return 1;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        struct sdisk *s = &sd[i];
        if (!s->reg || s->lost || s->b.ssize != 512) continue;
        n++;
        if (want != 0 && n != want) continue;
        if (blk_read_abs(&s->b, 0, 1, buf)) continue;
        if (want == 0 && (buf[510] != 0x55 || buf[511] != 0xAA)) continue;
        UsbMemSet(&bd[0], 0, sizeof(bd[0]));
        if (nbd == 0) nbd = 1;
        bd[0].state = BS_SERVED;
        bd[0].s = s;
        bd[0].key = s->b.key;
        s->bios = 0;
        s->b.shared = 1;
        if (i13map) i13map[0] = 1;
        kprintf("mode 2: slot %d (%s), the %lu-th disk of 512-byte sectors, is drive 80h\n", s->slot,
                s->b.model, n);
        return 1;
    }
    return 0;
}

/* Mode 2 (design record 0017, section 10.5; question 791): the disk of drive 80h, gone
   (bios_gone: its device or its medium away, or the controllers stopped and started again
   by the loader for RDCUDOS.SYS), served again where a disk of its identity, of 512-byte
   sectors, registers; no other disk is taken in its place. 1 once served again. */
int boot_again(struct sdisk *s)
{
    if (bd[0].state != BS_AWAY || s->bios >= 0 || !s->reg || s->lost || s->b.ssize != 512 ||
        s->b.key != bd[0].key)
        return 0;
    bd[0].state = BS_SERVED;
    bd[0].s = s;
    s->b.shared = 1;
    s->bios = 0;                        /* its map's entry stays: bios_gone leaves it */
    kprintf("mode 2: slot %d (%s), of drive 80h's identity, is drive 80h again\n", s->slot, s->b.model);
    return 1;
}

/* Mode 2, at the boot wait's end with a disk chosen (design record 0017, sections 6 and 10.4.1;
   questions 422 and 797 to 799): each hard disk of the BIOS the loader read (tb) kept under a
   number of its own, taken out of the numbers, or kept and answered "not ready"; its outcome
   in to, the count read returned. The loader numbers those kept (rdcuboot.asm).
   The device path the BIOS gave decides first (question 798): a valid one of another
   interface keeps the disk; a USB one with a PCI location takes it out where this image runs
   that controller, since the BIOS no longer reaches it, and keeps it where it does not. With
   no path, or a USB one whose host bus is not PCI, section 4.5's match decides, with section
   4.34's conditions for a disk whose sector 0 has no boot signature: tied to exactly one disk
   registered, which is tied to no other of the BIOS's disks, the disk is taken out; tied to
   more than one, or its disk tied to another as well, a signed one is kept and answered "not
   ready" and one with no signature kept (question 799); tied to none, kept. Every disk
   registered is on a controller this image runs. A disk whose medium came or went since the
   start is matched all the same: the take-out asks only whether the BIOS still reaches the
   disk, not whether it holds what it held (record 0015). */
u32 boot_takeout(u8 *to)
{
    u32 k, i, hits[CB_MAXBIOS], ties[SCSI_MAX_SLOTS];
    int hit[CB_MAXBIOS];
    for (i = 0; i < SCSI_MAX_SLOTS; i++) ties[i] = 0;
    for (k = 0; k < ntb; k++) {
        struct biosdisk *t = &tb[k];
        hits[k] = 0;
        hit[k] = -1;
        if (t->other || t->pci || t->n == 0 || t->bad) continue;
        if (t->nosig && (!t->usb || (!t->secs_lo && !t->secs_hi) || count_shared(tb, ntb, k))) continue;
        for (i = 0; i < SCSI_MAX_SLOTS; i++) {
            if (!sd[i].reg || sd[i].lost) continue;
            if (same_disk(t, &sd[i])) {
                hits[k]++;
                hit[k] = (int)i;
                ties[i]++;
            }
        }
    }
    for (k = 0; k < ntb; k++) {
        struct biosdisk *t = &tb[k];
        t->to = RDCU_TO_KEPT;
        t->own = 0;
        if (t->other) {
            kprintf("BIOS disk %02xh: its device path names another interface than USB: kept\n", 0x80 + k);
        } else if (t->pci) {
            u32 b = t->pci - 1;
            if (rdcu_hc_runs(b)) t->to = RDCU_TO_OUT;
            kprintf("BIOS disk %02xh: a USB disk of the controller at %02lx:%02lx.%lu, %s\n", 0x80 + k, b >> 8,
                    (b >> 3) & 31, b & 7, t->to == RDCU_TO_OUT ? "taken here: taken out of the numbers"
                                                                : "left to the BIOS: kept");
        } else if (hits[k] == 1 && ties[hit[k]] == 1) {
            t->to = RDCU_TO_OUT;
            t->own = (u32)(&sd[hit[k]] == bd[0].s);
            kprintf("BIOS disk %02xh is slot %d (%s)%s: taken out of the numbers\n", 0x80 + k, hit[k],
                    sd[hit[k]].b.model, t->own ? ", the disk chosen" : "");
        } else if (hits[k] != 0 && !t->nosig) {
            t->to = RDCU_TO_NOTREADY;
            kprintf("BIOS disk %02xh: %lu disk(s) match it, or its disk matches another BIOS disk too: ambiguous, "
                    "kept, answered \"not ready\"\n", 0x80 + k, hits[k]);
        } else {
            kprintf("BIOS disk %02xh: %s: kept\n", 0x80 + k, hits[k] ? "no boot signature and not one disk alone" :
                    t->n == 0 || t->bad ? "not read by the BIOS" : "no disk matches it");
        }
        to[k] = (u8)t->to;
    }
    return ntb;
}

/* the lines of boot_takeout's outcomes (drafts, question 425) */
void boot_takeout_say(void (*say)(const char *fmt, ...))
{
    u32 k;
    for (k = 0; k < ntb; k++) {
        struct biosdisk *t = &tb[k];
        if (t->to == RDCU_TO_OUT && t->own && k == 0)
            say("RDCUBOOT: the USB disk is the BIOS's own drive 80h: the computer can start it without RDCUBOOT\n");
        else if (t->to == RDCU_TO_OUT)
            say("RDCUBOOT: the BIOS's drive %02xh is a USB disk of a controller taken here: it has no number now\n",
                0x80 + k);
        else if (t->to == RDCU_TO_NOTREADY)
            say("RDCUBOOT: the BIOS's drive %02xh cannot be told from a USB disk: answered \"not ready\"\n",
                0x80 + k);
        else if (t->usb && !t->pci)
            say("RDCUBOOT: the BIOS's drive %02xh is a USB disk whose controller the BIOS does not name: kept; "
                "the BIOS fails it where its controller is taken here\n", 0x80 + k);
    }
}

/* The pre-stop offer needs live media and the capacity the DOS shell reports. */
const struct blkdev *rdcu_stor_bios_disk(unsigned index, u32 *low, u32 *high)
{
    const struct rdcu_i13disks *map = (const struct rdcu_i13disks *)i13map;
    const struct sdisk *s;

    if (rdcu_mode != RDCU_MODE_DOS || map == NULL || index >= CB_MAXBIOS ||
        !map->disk[index] || bd[index].state != BS_SERVED)
        return NULL;
    s = bd[index].s;
    if (s == NULL || !s->reg || !s->b.present)
        return NULL;
    *low = map->sectors[index];
    *high = map->sectors_hi[index];
    return &s->b;
}

/* design record 0051, section 4.2: the BIOS's EDD 3.0 device path names a controller, not
   a disk; it only rejects a disk on another one. An EHCI and its companions are functions
   of one PCI device (EHCI specification, section 4.2), and a disk the EHCI's port gave to
   a companion is on another function: so a device apart, not a function, is another
   controller. A disk whose controller is not known, or a path with no PCI location,
   rejects nothing. */
static int other_controller(const struct biosdisk *k, const struct sdisk *s)
{
    u32 b = rdcu_dev_bdf(s->b.owner);
    if (k->pci == 0 || b == 0) return 0;
    return ((b - 1) >> 3) != ((k->pci - 1) >> 3);
}

/* design record 0051, section 4.2: a USB disk by the BIOS's path whose controller this
   image runs, or whose controller the path does not name; a controller left to the BIOS
   (section 4.12, record 0008, section 10.10) leaves its disk to the BIOS, matched or not */
static int taken_here(const struct biosdisk *k)
{
    return k->pci == 0 || rdcu_hc_runs(k->pci - 1);
}

/* may BIOS disk k be matched at all? Not one the BIOS's EDD 3.0 device path puts on
   another interface than USB, whatever a copy of it on a USB disk holds (record 0051,
   section 4.2, as boot_takeout has it); one with no boot signature by section 4.34 */
static int matchable(u32 k)
{
    const struct rdcu_i13disks *map = (const struct rdcu_i13disks *)i13map;
    if (bd[k].n == 0 || bd[k].bad) return 0;
    if (map != NULL && rdcu_mode == RDCU_MODE_DOS && !map->held[k]) {
        /* the second: a match made after INIT asked the BIOS (rdcuinit.inc, bh_match) */
        kprintf(bd[k].other ? "BIOS disk %02xh: its device path names another interface than USB: left to the BIOS\n" :
                              "BIOS disk %02xh: the BIOS reads it with the controllers taken: left to the BIOS\n",
                0x80 + k);
        return 0;
    }
    if (!bd[k].nosig) return 1;
    if (!bd[k].usb)
        kprintf("BIOS disk %02xh: no boot signature, and the BIOS does not say it is a USB disk: "
                "not matched, left to the BIOS\n", 0x80 + k);
    else if (!bd[k].secs_lo && !bd[k].secs_hi)
        kprintf("BIOS disk %02xh: no boot signature and no sector count from the BIOS: not matched\n", 0x80 + k);
    else if (count_shared(bd, nbd, k))
        kprintf("BIOS disk %02xh: no boot signature, and another BIOS disk may have its sector count: "
                "not matched\n", 0x80 + k);
    else
        return 1;
    return 0;
}

/* at the boot wait's end: every disk against every BIOS disk, all together. The whole
   table of candidates is made first, so that the answer does not depend on the order of
   the BIOS's numbers (record 0051, section 4.2): a BIOS disk is served by the one disk
   that matches it, where that disk matches no other BIOS disk; else it is bound to no
   guess, as boot_takeout has it. */
static void match_all(void)
{
    u32 k, j, i, hits, hit, tied, amb = 0, none = 0;
    u32 cand[CB_MAXBIOS];               /* bit i: slot i matches */
    struct rdcu_i13disks *map = (struct rdcu_i13disks *)i13map;
    for (k = 0; k < nbd; k++) {
        cand[k] = 0;
        if (!matchable(k)) continue;
        for (i = 0; i < SCSI_MAX_SLOTS; i++) {
            if (!sd[i].reg || sd[i].bios >= 0) continue;
            if (other_controller(&bd[k], &sd[i])) {
                kprintf("BIOS disk %02xh: slot %lu is on another controller than its EDD 3.0 device path "
                        "names: not a candidate\n", 0x80 + k, i);
                continue;
            }
            if (same_disk(&bd[k], &sd[i])) cand[k] |= 1UL << i;
        }
    }
    for (k = 0; k < nbd; k++) {
        if (cand[k] == 0) continue;
        hits = hit = tied = 0;
        for (i = 0; i < SCSI_MAX_SLOTS; i++)
            if (cand[k] & (1UL << i)) {
                hits++;
                hit = i;
            }
        for (j = 0; j < nbd; j++)
            if (j != k && (cand[j] & cand[k])) tied = 1;
        if (hits == 1 && !tied) {
            /* its number is served as far as INT 13h's transfers reach here: the disk whole, or the part
               of a larger one the BIOS (RDCUBOOT, which DOS may have started from it with) counts */
            if (count_cut(bd[k].secs_lo, bd[k].secs_hi, &sd[hit]) ? sd[hit].b.ssize == 512 : sd[hit].b.sectors <= rdcu_shl64(1, 32)) {
                serve_bios(k, &sd[hit]);
                continue;
            }
            /* design record 0063, section 2.2: counted as a match, so that no smaller disk is taken
               for it, and not served: its volumes get letters here */
            bd[k].state = BS_AWAY;
            none |= 1UL << k;           /* it is known: the shell does not ask the BIOS of it and let it go */
            if (i13map) i13map[k] = (u8)(k + 1);
            kprintf("BIOS disk %02xh is slot %lu, larger than 2^32 blocks: its INT 13h calls are answered \"not ready\", "
                    "its partitions get drive letters of their own\n", 0x80 + k, hit);
        } else if (bd[k].nosig) {
            kprintf("BIOS disk %02xh: no boot signature, and %lu disks match it: not matched, "
                    "the disks get drive letters of their own\n", 0x80 + k, hits);
        } else {
            amb |= 1UL << k;
            bd[k].state = BS_AMBIGUOUS;
            if (i13map) i13map[k] = (u8)(k + 1);
            if (hits > 1)
                kprintf("BIOS disk %02xh matches %lu disks: ambiguous, its INT 13h calls are answered "
                        "\"not ready\" and the disks get drive letters of their own\n", 0x80 + k, hits);
            else
                kprintf("BIOS disk %02xh matches slot %lu, which another BIOS disk matches too: ambiguous, its "
                        "INT 13h calls are answered \"not ready\"\n", 0x80 + k, hit);
        }
    }
    /* asked last, so that what the match's own reads showed counts too */
    if (departed != 0 || medium_moved()) match_undo();
    /* record 0051, section 4.1 (4): a USB disk whose controller was taken and that nothing
       matched would be left to a BIOS that no longer reaches it: the shell's hold keeps
       answering its calls */
    for (k = 0; k < nbd; k++) {
        /* a disk given up (match_undo) is not served either: DOS that runs from it is
           better off with INIT failed and the disk the BIOS's again */
        if (bd[k].state == BS_AWAY) amb |= 1UL << k;
        if (!bd[k].usb || bd[k].state == BS_SERVED || !taken_here(&bd[k])) continue;
        none |= 1UL << k;               /* the shell does not ask the BIOS of it */
        if (bd[k].state != BS_NONE) continue;   /* its line is written */
        kprintf("BIOS disk %02xh: a USB disk by its EDD 3.0 device path, its controller taken here, and not "
                "matched: its INT 13h calls are answered \"not ready\"\n", 0x80 + k);
    }
    if (map != NULL && rdcu_mode == RDCU_MODE_DOS) {
        /* the shell's own bits (a disk the BIOS reads no more, found so before a late
           match) stay, but for a number served after all */
        for (k = 0; k < nbd; k++)
            if (bd[k].state == BS_SERVED) map->none &= (u8)~(1u << k);
        map->amb = (u8)amb;
        map->none |= (u8)none;
        map->done = 1;
    }
}

/* the disks matched given up, before the block layer has asked of any: their numbers
   answered "not ready" until a restart, the disks with letters of their own */
static void match_undo(void)
{
    u32 k;
    for (k = 0; k < nbd; k++) {
        struct sdisk *s = bd[k].s;
        if (bd[k].state != BS_SERVED || s == NULL) continue;
        kprintf("BIOS disk %02xh: slot %d is not served: %lu departure(s) of a storage device or a medium seen since "
                "the driver's start: its INT 13h calls are answered \"not ready\" until a restart\n", 0x80 + k,
                s->slot, departed);
        bd[k].state = BS_AWAY;
        bd[k].s = NULL;
        s->bios = -1;
        s->b.shared = 0;
    }
}

/* a FAT volume DOS can have of a disk: its first sector, and for a logical drive its
   first sector from its own table's, as MS-DOS's drive data tables have it */
#define DV_LOGICAL  24
static struct dvol {
    u32 at, rel, mine;
} dv[4 + DV_LOGICAL];
static u32 ndv;

static void dvol_add(u32 at, u32 rel)
{
    dv[ndv].at = at;
    dv[ndv].rel = rel;
    dv[ndv].mine = 0;
    ndv++;
}

/* the types of a partition this DOS makes a drive of */
static int dos_type(u8 t)
{
    if (t == 0x0B || t == 0x0C) return cb->dosver >= 0x070A;
    return t == 0x01 || t == 0x04 || t == 0x06 || t == 0x0E;
}

/* an entry of a partition table, from base: its place within the disk, 0 where it is not */
static int entry_at(const u8 *e, u32 base, u32 count, u32 *start)
{
    *start = base + le32(e + 8);
    return *start > base && *start < count && le32(e + 12) != 0 && le32(e + 12) <= count - *start;
}

static int (*walk_late)(void);  /* set: a walk of the tables has a time; 1 once it is up */

/* the volumes DOS can have on s, by the partition tables, into dv. 1, or 0: not all known */
static int dos_volumes(struct sdisk *s)
{
    u8 *x = bounce + BOUNCE_SIZE;       /* as same_disk */
    u32 count = hi32(secs512(s)) != 0 ? 0xFFFFFFFFUL : lo32(secs512(s)), st, ext = 0, cur, i, n, nvol, next;
    ndv = 0;
    if (s->b.ssize != 512 || blk_read_abs(&s->b, 0, 1, x)) return 0;
    if (x[510] != 0x55 || x[511] != 0xAA) return 0;
    for (i = 0; i < 4; i++) {
        u8 *p = x + 446 + i * 16;
        if (is_ext(p[4])) {
            if (ext != 0 || !entry_at(p, 0, count, &ext)) return 0;
        } else if (dos_type(p[4])) {
            if (!entry_at(p, 0, count, &st)) return 0;
            dvol_add(st, st);
        }
    }
    for (cur = ext, n = 0; cur != 0; cur = next, n++) {
        next = 0;
        if (n == DV_LOGICAL || (walk_late != NULL && walk_late()) || blk_read_abs(&s->b, cur, 1, x) || x[510] != 0x55 || x[511] != 0xAA) return 0;
        for (i = nvol = 0; i < 4; i++) {
            u8 *p = x + 446 + i * 16;
            if (p[4] == 0) continue;
            if (is_ext(p[4])) {
                if (next != 0 || !entry_at(p, ext, count, &next) || next <= cur) return 0;
            } else {
                if (nvol++) return 0;
                if (!dos_type(p[4])) continue;
                if (!entry_at(p, cur, count, &st)) return 0;
                dvol_add(st, st - cur);
            }
        }
    }
    return 1;
}

/* the drives MS-DOS says it has of BIOS disk no, each put to a volume of its own. MS-DOS
   6.22 gives a logical drive's first sector from its own table's (63 for each): put
   right in mounted[], by which the block layer gives a volume DOS has no letter of this
   driver's (bios_mounted; issue 0013). 0: not every one is known */
static int dos_drives_at(u32 no, struct sdisk *s)
{
    u32 i, j, n, drives, vols;
    for (i = n = 0; i < cb->nmounted; i++) n += cb->mounted[i].biosdrv == 0x80 + no;
    if (n == 0) return 1;                               /* none, and the list is whole */
    if (!dos_volumes(s)) return 0;
    /* by the sector of the disk first, so that 63 is the primary's that starts there */
    for (j = 0; j < ndv; j++) {
        for (i = 0; i < cb->nmounted; i++) {
            if (cb->mounted[i].biosdrv != 0x80 + no || cb->mounted[i].pad[1] || dv[j].mine) continue;
            if (cb->mounted[i].start == dv[j].at) cb->mounted[i].pad[1] = (u8)(dv[j].mine = 1);
        }
    }
    /* then by the table's: as many drives as volumes of each such sector, so that no
       volume of it is left whose drive is another's */
    for (i = 0; i < cb->nmounted; i++) {
        u32 r = cb->mounted[i].start;
        if (cb->mounted[i].biosdrv != 0x80 + no || cb->mounted[i].pad[1]) continue;
        for (drives = 0, j = i; j < cb->nmounted; j++)
            drives += cb->mounted[j].biosdrv == 0x80 + no && !cb->mounted[j].pad[1] && cb->mounted[j].start == r;
        for (vols = 0, j = 0; j < ndv; j++) vols += !dv[j].mine && dv[j].rel == r;
        if (vols != drives) return 0;
        for (j = 0; dv[j].mine || dv[j].rel != r; j++) ;
        dv[j].mine = 1;
        cb->mounted[i].start = dv[j].at;
        cb->mounted[i].pad[1] = 1;
    }
    /* a volume left with no drive, whose table's sector is that of a drive put to another */
    for (j = 0; j < ndv; j++)
        for (i = 0; i < cb->nmounted; i++)
            if (!dv[j].mine && cb->mounted[i].biosdrv == 0x80 + no && cb->mounted[i].start == dv[j].rel) return 0;
    return 1;
}

/* before the units are made: where DOS's list is not whole (more than 16 drives) or a
   drive of it finds no volume, a partition that DOS may have gets no letter: every FAT
   partition of a BIOS disk is taken as DOS's, as on FreeDOS, which gives no list */
static void dos_drives(u32 no, struct sdisk *s)
{
    if (cb->nmounted == 0xFF) return;
    if (cb->bds_whole && cb->nmounted <= 16 && dos_drives_at(no, s)) return;
    cb->nmounted = 0xFF;
    kprintf("BIOS disk %02xh: the drives DOS has of it are not all known: no partition of a BIOS disk "
            "gets a letter here\n", 0x80 + no);
}

/* design record 0052, section 13, point 0: the NVMe survey's evidence, read
   before any match (rdcublk.h) */
int rdcu_bios_path(u32 k, u32 *pci)
{
    if (k >= CB_MAXBIOS || k >= nbd || !bd[k].seen) return 0;
    *pci = bd[k].path;
    return 1;
}

int rdcu_bios_count(u32 *n)
{
    if (bios_in == NULL || rdcu_mode == RDCU_MODE_BOOT || !bios_in->n08_ok) return 0;
    *n = bios_in->n08;
    return 1;
}

/* blk.c's match_bios, in slot_attach: at boot the match is made already; later none is
   made, and the disk of a BIOS disk that was away is said to be one (record 0015) */
void rdcu_bios_match(struct blkdev *d)
{
    struct sdisk *s = (struct sdisk *)d->priv;
    u32 k;
    if (s == NULL || s->bios >= 0) return;
    if (wb_refind != NULL && wb_refind(s)) return;
    for (k = 0; k < nbd; k++)
        if (bd[k].state == BS_AWAY && bd[k].key == d->key)
            kprintf("BIOS disk %02xh: slot %d has its disk's identity, but it was away: not served again "
                    "until a restart, letters of its own\n", 0x80 + k, s->slot);
}

#endif /* RDCU_POLL_CLASSES */

/* The BIOS disks served whose disk is there still, the same medium as when it was
   matched, bit k for 80h + k. The Windows driver asks at its close (rdcuvsto.c): a
   served disk that left at any time since is BS_AWAY by then, or its slot says so now.
   Only such a disk may get its number back from the DOS driver (record 0015). */
u8 rdcu_bios_kept(void)
{
    u32 k;
    u8 kept = 0;
    for (k = 0; k < CB_MAXBIOS; k++) {
        struct sdisk *s = bd[k].s;
        SCSI_SLOT_INFO si;
        if (bd[k].state != BS_SERVED || s == NULL || !s->reg || s->lost || s->bios != (int)k) continue;
        UsbScsiGetSlot(s->slot, &si);
        if (si.Present && si.MediaReady && si.MediaGen == s->gen && si.Identity == s->b.key) kept |= (u8)(1u << k);
    }
    return kept;
}

static void bios_gone(struct sdisk *s)
{
    if (s->bios >= 0 && (u32)s->bios < CB_MAXBIOS && bd[s->bios].s == s) {
        bd[s->bios].s = NULL;
        bd[s->bios].state = BS_AWAY;
        kprintf("BIOS disk %02xh: its disk is gone; its calls are answered \"not ready\" until a restart\n",
                0x80 + s->bios);
    }
    s->bios = -1;
}

/* the slot's count of blocks, by the storage core's full last block (design record 0063, section
   2.2): 2^32 where a disk that large does not give its size, and none past 512 TB, the end of what
   the units' 40-bit sector numbers reach */
static u64 slot_sectors(const SCSI_SLOT_INFO *si)
{
    u64 last = rdcu_shl64(si->LastLbaHigh, 32) | si->LastLbaLow;
    u32 f = si->BlockSize / 512;
    u64 max = rdcu_shl64(256 / (f != 0 && f <= 8 ? f : 1), 32);
    return last < max ? last + 1 : max;
}

/* section 4.55: the identity and size of the disk that is in the slot now; with no medium
   read, the size the slot's last disk had, which the watch forgets once it has seen the
   slot with no device. 0: none known, and no mark is made or taken */
static u64 slot_disk(int slot, u32 *key, u32 *key2, u32 *ssize)
{
    SCSI_SLOT_INFO si;
    UsbScsiGetSlot(slot, &si);
    *key = si.Identity;
    *key2 = si.Lun;
    if (si.MediaReady && si.LastLba != 0) {
        *ssize = si.BlockSize;
        return slot_sectors(&si);
    }
    *ssize = sd[slot].b.ssize;
    return sd[slot].b.key == si.Identity && sd[slot].b.key2 == si.Lun ? sd[slot].b.sectors : 0;
}

/* section 4.55: what the storage core knows was lost of the disk registered in the slot,
   and has told nobody, into the marks, which alone tell it. Nothing is sent. leaving: the
   disk is served no more, so its writes not flushed are lost too. The core keeps a loss
   until it is taken, whatever has come to the slot since, and only a registered disk is
   written to: so it is this disk's */
static void slot_owed(int slot, int leaving)
{
    struct sdisk *s = &sd[slot];
    if (s->reg && UsbScsiTakeLost(slot, leaving))
        blk_lost_set(s->b.key, s->b.key2, s->b.sectors, s->b.ssize);
}

/* the same of every disk, before the marks go to the other side of a hand-over: asked
   where the controllers have stopped or stop next */
void rdcu_stor_losses(void)
{
    int i;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) slot_owed(i, 1);
}

/* a removal failed on the slot's disk: what it has lost by now, its flush that failed
   included, is marked at once, since the slot may hold another disk, or none, before the
   caller is answered. The answer that data was not written tells that disk's mark; where
   none is given it stays for the disk's next removal */
static struct {
    u32 key, key2;
    u64 sectors;
    u32 ssize;
} failed_disk;

void rdcu_slot_failed(int slot)
{
    const struct blkdev *d = &sd[slot].b;
    (void)UsbScsiTakeLost(slot, 1);
    failed_disk.key = d->key;
    failed_disk.key2 = d->key2;
    failed_disk.sectors = d->sectors;
    failed_disk.ssize = d->ssize;
    if (d->sectors) blk_lost_set(d->key, d->key2, d->sectors, d->ssize);
}

void rdcu_slot_told(void)
{
    if (failed_disk.sectors)
        (void)blk_lost_take(failed_disk.key, failed_disk.key2, failed_disk.sectors, failed_disk.ssize);
}

int rdcu_slot_lost(int slot)
{
    u32 key, key2, ssize;
    u64 sectors;
    if (slot < 0 || slot >= SCSI_MAX_SLOTS) return 0;
    slot_owed(slot, 0);
    sectors = slot_disk(slot, &key, &key2, &ssize);
    if (!sectors) return 0;             /* no disk known: no mark */
    if (!blk_lost_take(key, key2, sectors, ssize)) return 0;
    /* this answer is for all that was written until now: writes not flushed after it are
       new ones (rdcu_slot_spent) */
    (void)UsbScsiTakeLost(slot, 1);
    sd[slot].spent = 1;
    return 1;
}

/* 1: a removal was refused for a kept loss of the slot's disk, and nothing was written to
   it since, by any way: its next flush that fails tells nothing new */
int rdcu_slot_spent(int slot)
{
    return sd[slot].reg && sd[slot].spent && !RdcuMsSlotUnflushed(slot);
}

/* the slots against the disks registered: after each worker pass, in work context */
void rdcu_stor_watch(void)
{
    u32 i;
    if (!stor_on) return;
    for (i = 0; i < UsbScsiSlotCount && i < SCSI_MAX_SLOTS; i++) {
        SCSI_SLOT_INFO si;
        struct sdisk *s = &sd[i];
        int want;
        UsbScsiGetSlot((int)i, &si);
        want = si.Present && si.DeviceType == 0 && si.MediaReady && size_served(si.BlockSize) && si.LastLba != 0;
#ifdef RDCU_STOP_KEEP
        /* a device stopped on the other side of a hand-over (record 0010, section 24.4) */
        if (si.DevIndex != 0xFF && stopped_hold((int)i, si.Present && si.MediaReady)) want = 0;
#endif
        if (si.Present && si.DeviceType == 0 && si.MediaReady && si.LastLba != 0 && !size_served(si.BlockSize) &&
            s->said != si.MediaGen + 1) {
            kprintf("slot %u: blocks of %lu bytes: not served\n", i, si.BlockSize);
            s->said = si.MediaGen + 1;
        }
        slot_owed((int)i, 0);           /* a loss known by now, a disk held included */
        /* a disk held across a suspend (record 0002, section 4.42, rdcuhold.c): passed
           over while held, or once served again; taken out below once its hold ended */
        if (s->reg && hold_slot(s, &si)) continue;
        if (s->reg && (!want || si.MediaGen != s->gen || si.Identity != s->b.key || s->lost)) {
            kprintf("slot %u: the disk is gone\n", i);
            slot_owed((int)i, 1);
            blk_unregister(&s->b);
            bios_gone(s);
            s->reg = 0;
            /* a disk lost by its own command (rdcurw.c): what the slot holds under the same
               generation may be another medium the core has not read: nothing is put in
               its place until the core has read one */
            s->lostgen = s->lost && si.MediaGen == s->gen ? s->gen + 1 : 0;
            s->lost = 0;
            departed++;                 /* its medium left, where its device did not */
            st.unregistered++;
        }
        if (s->lostgen != 0 && si.MediaGen + 1 != s->lostgen) s->lostgen = 0;
        /* section 4.55: the device went; a unit stopped for its removal is still its device's */
        if (!s->reg && si.DevIndex == 0xFF) s->b.sectors = 0;
#ifndef RDCU_POLL_CLASSES
        if (wb_units_off) continue;    /* record 0051, section 6: no unit given a disk while offered */
#endif
        if (!s->reg && want && s->lostgen == 0) {
            char v[9], m[17];
            UsbMemSet(&s->b, 0, sizeof(s->b));
            s->slot = (int)i;
            s->gen = si.MediaGen;
            s->bios = -1;
            s->b.ops = &sd_ops;
            s->b.priv = s;
            s->b.key = si.Identity;
            s->b.key2 = si.Lun;
            s->b.sectors = slot_sectors(&si);
            s->b.ssize = si.BlockSize;
            s->b.maxxfer = BOUNCE_SIZE / si.BlockSize;     /* 64 KB a command, as with 512 */
            s->b.kind = DK_USB;
            s->b.removable = 1;
            s->b.present = 1;
            s->b.wprot = si.WriteProtect;
            s->used = 0;
            s->spent = 0;
            s->b.owner = (u16)(si.DevIndex != 0xFF ? si.DevIndex + 1 : 0);    /* its id in RDCU_FN_USBTREE */
            copy_text(v, si.Inquiry + 8, 8);
            copy_text(m, si.Inquiry + 16, 16);
            UsbFormat(s->b.model, sizeof(s->b.model), "%s %s", v, m);
            /* a last block of FFFFFFFFh is one more than 32 bits count, and may be a disk that does not give its size */
            if (s->b.sectors > rdcu_shl64(1, 32))
                kprintf("slot %u: a disk, %s, %lx%08lxh sectors of %lu bytes%s, identity %08lx\n", i, s->b.model,
                        hi32(s->b.sectors), lo32(s->b.sectors), si.BlockSize, si.WriteProtect ? ", write protected" : "", si.Identity);
            else
                kprintf("slot %u: a disk, %s, %lu sectors%s of %lu bytes%s, identity %08lx\n", i, s->b.model,
                        si.LastLba == 0xFFFFFFFFUL ? si.LastLba : si.LastLba + 1,
                        si.LastLba == 0xFFFFFFFFUL ? " or more" : "", si.BlockSize, si.WriteProtect ? ", write protected" : "", si.Identity);
            s->reg = 1;
            st.registered++;
            blk_register(&s->b);
#ifndef RDCU_POLL_CLASSES
            if (rdcu_mode == RDCU_MODE_BOOT) boot_again(s);     /* design record 0017, section 10.5 */
#endif
        }
    }
#ifdef RDCU_STOP_KEEP
    stopped_left();
#endif
    rdcu_cd_watch();                    /* the CD slots, beside the disks (record 0011, section 3) */
}
