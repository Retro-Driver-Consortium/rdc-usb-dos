/* rdcuwbs.c - RDCUCORE.BIN: the storage side of the link to the Windows 9x boot
   VxD (design record 0051, sections 5.1 and 6): the BIOS disks served, as the
   link block names them; the DOS units given no disk while the boot group is
   offered; and, at the take-back, a BIOS disk found again by its identity on a
   controller started afresh.

   Written new in rdc-usb-dos; not from WINUSB. Compiled as part of rdcustor.c,
   which includes it after rdcubm.c: it reads struct sdisk and sd[], bd[] and
   its states, cb, bounce, blk_read_abs, blk_unregister, slot_owed, crc32 and kprintf, and
   sets rdcubm.c's two hooks, wb_refind and wb_units_off. Work context where it
   reads a disk: the reads park. */

#define WB_REFIND_MS    10000u  /* the held call's wait after the take-back (question 1306 (a)) */

#define WIN_NOTE_MS     1500u   /* Windows 3.x's marks: what is not read by then is not noted */

static u32 wbd_t0;              /* when the take-back armed the disks */
static u32 win_t0, win_ms;      /* when the marks' reads began, and how long they may take */
static struct {
    u32 armed;                  /* found again at the take-back */
    u32 key, lun;               /* its identity and logical unit */
    u64 sectors;
    u32 ssize, mark;            /* its mark at 1605h (wb_mark; Windows 3.x's: win_mark) */
    u32 win;                    /* Windows 3.x's: the place by port and route, within the bound only */
    u32 noted, port, route;     /* noted before Windows 3.x's stop, to be armed at its end */
} wbd[CB_MAXBIOS];

/* The served BIOS disk k: 0 where k is not served; else 1 and *o its disk as the link
   block names it: the device it is on as RDCU_FN_USBTREE numbers it (0 not known), its
   identity, logical unit and size, its match's sector count, and its CHS as INT 13h
   08h and 48h answer it */
int rdcu_wb_disk(u32 k, struct rdcu_wb_bdisk *o)
{
    u32 low, high;
    const struct blkdev *b = rdcu_stor_bios_disk(k, &low, &high);
    const u8 *g;
    if (b == NULL || k >= nbd) return 0;
    g = cb->biosgeom[k];
    o->dev = b->owner;
    o->identity = b->key;
    o->lun = b->key2;
    o->sectors_lo = (u32)b->sectors;
    o->sectors_hi = (u32)(b->sectors >> 32);
    o->bps = b->ssize;
    o->nmatch = bd[k].n < BD_SECS ? bd[k].n : BD_SECS;
    o->cyl = g[0] | ((u32)g[1] << 8);
    o->spt = g[3];
    o->heads = g[2] == 0 && g[3] != 0 ? 256 : g[2];     /* as the shell's i13geom (section 4.4) */
    return 1;
}

/* What tells a disk from another of the same make in its place and does not change as
   files are written to it, since Windows writes to the boot disk: the CRC-32 of sector 0,
   less bytes DAh to DFh, where Windows 9x keeps a drive number and a time in a master
   boot record, and of the first sector of each partition its table names, whose volume
   serial number each format makes anew, of every one, since any can be the volume DOS and
   Windows start from; a FAT boot sector in sector 0 itself names no partition. 0 where one
   was not read. */
static int wb_mark(struct sdisk *s, u32 *out)
{
    u8 *buf = bounce + BOUNCE_SIZE;     /* as rdcu_wb_disk_crc */
    u32 i, c, at[4];
    int whole;
    if (blk_read_abs(&s->b, 0, 1, buf)) return 0;
    whole = buf[11] == 0 && buf[12] == 2 && (buf[16] == 1 || buf[16] == 2);     /* a BPB: 512 bytes a sector, its FATs */
    for (i = 0; i < 4; i++) {
        const u8 *e = buf + 446 + i * 16;
        at[i] = e[8] | ((u32)e[9] << 8) | ((u32)e[10] << 16) | ((u32)e[11] << 24);
        if (whole || (e[0] & 0x7F) != 0 || e[4] == 0 || at[i] >= s->b.sectors) at[i] = 0;
    }
    c = crc32(0, buf, 0xDA);
    c = crc32(c, buf + 0xE0, 512 - 0xE0);
    for (i = 0; i < 4; i++) {
        if (at[i] == 0) continue;
        if ((walk_late != NULL && walk_late()) || blk_read_abs(&s->b, (u64)at[i], 1, buf)) return 0;
        c = crc32(c, buf, 512);
    }
    *out = c;
    return 1;
}

/* the CRC-32 of the disk's sectors 0 to n - 1, 512 bytes each, as the link block's
   MatchCrc: read now, from sector 0 on, as the block has it, not the sectors the match
   at INIT read (the volume's boot sector, its FAT and its root directory); 0 where one
   was not read. The disk's mark is kept with it, for the take-back. */
int rdcu_wb_disk_crc(u32 k, u32 n, u32 *out)
{
    u8 *buf = bounce + BOUNCE_SIZE;     /* blk.c's 8 KB past its bounce: free while no request runs */
    u32 c = 0, i;
    if (k >= nbd || bd[k].state != BS_SERVED || bd[k].s == NULL || n == 0 || n > BD_SECS) return 0;
    for (i = 0; i < n; i++) {
        if (blk_read_abs(&bd[k].s->b, (u64)i, 1, buf)) return 0;
        c = crc32(c, buf, 512);
    }
    *out = c;
    return wb_mark(bd[k].s, &wbd[k].mark);
}

/* Record 0051, section 5.1: the DOS units given no disk, every registered disk that
   serves no BIOS disk taken out, and none registered until rdcu_wb_units_on, so
   that the shell's cds_sync finds every letter of this driver's invalid before
   Windows reads them. What the storage core knows was lost of each goes into the marks
   first (record 0002, section 4.55): the slot may hold another disk when it is next asked */
void rdcu_wb_units_off(void)
{
    u32 i;
    if (!stor_on) return;
    wb_units_off = 1;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        struct sdisk *s = &sd[i];
        if (!s->reg || s->bios >= 0) continue;
        kprintf("slot %lu: its disk given up while the boot group is offered to Windows\n", i);
        slot_owed((int)i, 1);
        blk_unregister(&s->b);
        s->reg = 0;
        st.unregistered++;
    }
}

void rdcu_wb_units_on(void)
{
    wb_units_off = 0;
}

static int marks_late(void) { return OsTimeMs() - win_t0 >= win_ms; }

/* every extended boot record of the chain from sector 0's extended partition into *c:
   where each logical drive lies and how large it is. dos_volumes has followed the chain,
   which ends. 0 where one is not read. */
static int ebr_mark(struct sdisk *s, u32 *c)
{
    u8 *buf = bounce + BOUNCE_SIZE;
    u32 i, n, ext = 0, cur, next;
    if (marks_late() || blk_read_abs(&s->b, 0, 1, buf)) return 0;
    for (i = 0; i < 4; i++) {
        const u8 *e = buf + 446 + i * 16;
        if (is_ext(e[4])) ext = le32(e + 8);
    }
    for (cur = ext, n = 0; cur != 0 && n < DV_LOGICAL; cur = next, n++) {
        if (OsTimeMs() - win_t0 >= win_ms || blk_read_abs(&s->b, (u64)cur, 1, buf)) return 0;
        *c = crc32(*c, buf, 512);
        next = 0;
        for (i = 0; i < 4; i++) {
            const u8 *e = buf + 446 + i * 16;
            if (is_ext(e[4])) next = ext + le32(e + 8);
        }
        if (next <= cur) next = 0;
    }
    return 1;
}

/* a FAT boot sector that can only be that: a jump, a BPB of 512-byte sectors in clusters
   of a power of two, reserved sectors, one or two FATs, a media byte, a count of sectors,
   and nothing where a partition table would name a partition */
static int fat_bs(const u8 *b, u32 sectors)
{
    u32 c = b[13], i;
    for (i = 0; i < 4; i++) {
        const u8 *e = b + 446 + i * 16;
        if ((e[0] & 0x7F) == 0 && e[4] != 0 && le32(e + 8) != 0 && le32(e + 8) < sectors && le32(e + 12) != 0) return 0;
    }
    if (!(b[19] | b[20] | b[32] | b[33] | b[34] | b[35])) return 0;
    return (b[0] == 0xEB || b[0] == 0xE9) && b[11] == 0 && b[12] == 2 && c != 0 && (c & (c - 1)) == 0 &&
           (b[14] | b[15]) != 0 && (b[16] == 1 || b[16] == 2) && b[21] >= 0xF0;       /* 55 AA or not, as the block layer takes it */
}

/* Windows 3.x's mark: wb_mark's and all of sector 0, the extended chain, where each volume
   DOS can have of the disk starts and that volume's first sector, the logical drives
   included, by which DOS wrote down what it keeps. A disk that is one FAT volume is marked by sector 0 alone; another only where its
   tables are all known. 0 where one is not read or the time is up. */
static int win_read(struct sdisk *s, u32 *out)
{
    u8 *buf = bounce + BOUNCE_SIZE;
    u32 c, i;
    if (s->b.ssize != 512 || marks_late() || !wb_mark(s, &c)) return 0;
    if (marks_late() || blk_read_abs(&s->b, 0, 1, buf)) return 0;
    c = crc32(c, buf + 0xDA, 6);        /* Windows 3.x keeps nothing there: compared too */
    /* a whole-disk volume is all it is: its code's bytes name no partition */
    if (!fat_bs(buf, hi32(s->b.sectors) != 0 ? 0xFFFFFFFFUL : lo32(s->b.sectors))) {
        /* a disk past 2^32 sectors is not marked: its number is not given back */
        if (marks_late() || hi32(secs512(s)) != 0 || !dos_volumes(s)) return 0;
        c = crc32(c, dv, ndv * sizeof(dv[0]));     /* where each starts */
        if (!ebr_mark(s, &c)) return 0;
        for (i = 0; i < ndv; i++) {
            if (OsTimeMs() - win_t0 >= win_ms || blk_read_abs(&s->b, (u64)dv[i].at, 1, buf)) return 0;
            c = crc32(c, buf, 512);
        }
    }
    if (OsTimeMs() - win_t0 >= win_ms) return 0;     /* the last read included */
    *out = c;
    return 1;
}

/* every read of win_read's, wb_mark's and the walk's among them, within the marks' time */
static int win_mark(struct sdisk *s, u32 *out)
{
    int ok;
    walk_late = marks_late;
    ok = win_read(s, out);
    walk_late = NULL;
    return ok;
}

/* Called by rdcu_bios_match for a disk that comes: the BIOS disk the take-back
   armed is served again where this is its disk, by the storage core's identity,
   its logical unit, its size and block size, the controller and port it was on, and its
   mark as read at 1605h; 1 then, before any unit is given a
   partition of it */
static int wb_refind_one(struct sdisk *s)
{
    u32 k, c;
    for (k = 0; k < nbd; k++) {
        if (!wbd[k].armed || bd[k].state != BS_AWAY || s->b.key != wbd[k].key || s->b.key2 != wbd[k].lun ||
            s->b.sectors != wbd[k].sectors || s->b.ssize != wbd[k].ssize)
            continue;
        if (!wbd[k].win) {
            if (!rdcu_wb_same_place(k, s->b.owner)) continue;
        } else {
            u32 port, route;
            /* a disk that comes later is one plugged in again: letters of its own */
            if (OsTimeMs() - wbd_t0 >= WB_REFIND_MS || !rdcu_slot_place(s->slot, &port, &route) ||
                port != wbd[k].port || route != wbd[k].route)
                continue;
        }
        if (!wbd[k].win) wbd[k].armed = 0;       /* Windows 3.x's: armed while its mark is read */
        win_t0 = wbd_t0;
        win_ms = WB_REFIND_MS;
        /* the reads park: the bound is asked again after them */
        if (wbd[k].win ? !win_mark(s, &c) || c != wbd[k].mark || OsTimeMs() - wbd_t0 >= WB_REFIND_MS
                       : !wb_mark(s, &c) || c != wbd[k].mark) {
            wbd[k].armed = 0;
            kprintf("BIOS disk %02xh: slot %d has its disk's identity, but not its sectors: not served\n",
                    0x80 + k, s->slot);
            return 0;
        }
        if (wbd[k].win && !wbd[k].armed) return 0;     /* another stop came while it was read */
        wbd[k].armed = 0;
        bd[k].state = BS_SERVED;
        bd[k].s = s;
        bd[k].key = s->b.key;
        s->bios = (int)k;
        s->b.shared = (u8)(k + 1);
        kprintf("BIOS disk %02xh is slot %d again after Windows: its INT 13h calls are served here\n",
                0x80 + k, s->slot);
        return 1;
    }
    return 0;
}

/* the take-back: BIOS disk k to be found again once its controller has started
   afresh, by what was read at 1605h */
void rdcu_wb_refind(u32 k)
{
    const struct blkdev *b;
    if (k >= nbd || bd[k].state != BS_SERVED || bd[k].s == NULL) return;
    b = &bd[k].s->b;
    wbd[k].armed = 1;
    wbd[k].win = 0;
    wbd[k].key = b->key;
    wbd[k].lun = b->key2;
    wbd[k].sectors = b->sectors;
    wbd[k].ssize = b->ssize;
    wbd_t0 = OsTimeMs();
    wb_refind = wb_refind_one;
}

/* Another stop than Windows 3.x's: nothing noted or armed for it is found again. */
void rdcu_wb_win_forget(void)
{
    u32 k;
    for (k = 0; k < nbd; k++) {
        wbd[k].noted = 0;
        if (wbd[k].win) wbd[k].armed = 0;
    }
}

/* Windows 3.x in 386 enhanced mode (record 0015, as the maintainers decided for it):
   before its stop, in work context, each served BIOS disk is noted by what the take-back
   reads of it: identity, logical unit, size, block size, port and route, and the mark of
   its boot sectors. A file written in Windows leaves all of them as they were. */
void rdcu_wb_win_note(void)
{
    u32 k;
    win_t0 = OsTimeMs();
    win_ms = WIN_NOTE_MS;
    for (k = 0; k < nbd; k++) {
        struct sdisk *s = bd[k].s;
        wbd[k].noted = 0;
        wbd[k].armed = 0;
        if (bd[k].state != BS_SERVED || s == NULL || !rdcu_slot_place(s->slot, &wbd[k].port, &wbd[k].route) ||
            !win_mark(s, &wbd[k].mark))
            continue;
        wbd[k].noted = 1;
        wbd[k].key = s->b.key;
        wbd[k].lun = s->b.key2;
        wbd[k].sectors = s->b.sectors;
        wbd[k].ssize = s->b.ssize;
    }
}

/* After Windows, as the start is asked: a noted disk is to be found again only where
   Windows' driver saw it there the whole time (kept, rdcu_bios_kept in the VxD). None
   where Windows ran without that driver. */
void rdcu_wb_win_back(u32 kept)
{
    u32 k;
    for (k = 0; k < nbd; k++) {
        if (!wbd[k].noted) continue;
        wbd[k].noted = 0;
        if (!(kept & (1UL << k))) {
            kprintf("BIOS disk %02xh: not kept by Windows' driver: not served again\n", 0x80 + k);
            continue;
        }
        wbd[k].armed = 1;
        wbd[k].win = 1;
        wbd_t0 = OsTimeMs();
        wb_refind = wb_refind_one;
    }
}

/* rdcu_stor_serve, an INT 13h call taken: 1 while it is to wait for its BIOS disk to be
   found again, the shell's back-to-back calls running the worker meanwhile; past the
   bound each disk still to be found is given up as away, its calls answered "not
   ready" until a restart, as a BIOS disk that left (record 0015) */
int rdcu_wb_i13_wait(u32 k)
{
    if (k >= nbd || !wbd[k].armed) return 0;
    if (OsTimeMs() - wbd_t0 < WB_REFIND_MS) return 1;
    for (k = 0; k < nbd; k++) {
        if (!wbd[k].armed) continue;
        wbd[k].armed = 0;
        kprintf("BIOS disk %02xh: not found again after Windows within the bound: its calls are answered "
                "\"not ready\" until a restart\n", 0x80 + k);
    }
    return 0;
}
