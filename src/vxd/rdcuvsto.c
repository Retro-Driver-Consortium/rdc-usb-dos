/* rdcuvsto.c - the block layer's disks inside Windows (design record 0010,
   section 9): the last part of src/dos/rdcustor.c in the enhanced mode VxD, in
   place of the DOS image's.

   The control block, its units and the BPBs DOS has pointers to stay in the
   resident part of RDCUDOS.SYS. The DOS driver let its disks go before Windows
   started, and each unit and each BIOS disk that held one is waited for here.
   A disk of a unit's identity, first sector included, at the place DOS had it
   (rdcuplac.h) whose partition and volume are the ones DOS had goes on under its
   letter with nothing to say to DOS, as soon as it is there. Any other medium,
   a copy of that disk at another place included, is a changed one: it gets a
   letter once nothing is waited for, and the block layer writes nothing to it
   until DOS has asked. A BIOS disk is served to the disk of its identity, size
   and place alone, since DOS never asks whether that one changed.

   A CD drive has the unit of the CD device DOS had it as, by its identity and its
   place, and is waited for in the same way. The CD link marks its medium changed. */
#include "rdcucdx.h"
#include "rdcuvnvm.h"
#include "rdculho.h"

void rdcu_cls_settings(void);               /* rdcuvcls.c */

static struct {
    volatile RDHO_BLOCK *offer;
    u32 opened, stirred, seen;  /* the wait's start, the last arrival or departure, the last pass; ms */
    u32 changes;                /* the disks and slots counted at stirred */
    u32 waiting;                /* the units and BIOS disks are not decided yet */
    u32 units, bios, cds;       /* waited for, a bit each */
    u32 late;                   /* BIOS disks matched too long after the wait's start to be kept */
    u8 kept;                    /* the BIOS disks there at the flush before the stop (record 0015) */
    u32 looked[SCSI_MAX_SLOTS]; /* the medium generation looked at, plus one */
    u32 attached;               /* the slots whose disk has its letters, a bit each */
    u32 nv_attached;            /* the NVMe disks that have theirs, a bit each */
    struct winunit was[WIN_MAXUNITS];   /* the units as DOS had them */
} back;
static void *request_data;

/* every request has one buffer, the VxD's */
void *plat_rm(u32 segoff)
{
    (void)segoff;
    return request_data;
}

/* The storage slot a disk of the block layer is of, -1 none (record 0010,
   section 24: the tree's letters and safe removal). */
int rdcu_disk_slot(const struct blkdev *d)
{
    u32 i;
    for (i = 0; i < SCSI_MAX_SLOTS; i++)
        if (sd[i].reg && &sd[i].b == d) return sd[i].slot;
    return -1;
}

static int adoptable(const struct wincb *c, const volatile RDHO_BLOCK *block, u32 linear)
{
    return c->cb_lin == linear && c->drvseg == block->resident_segment &&
           linear - ((u32)c->drvseg << 4) + WIN_CBTOTAL <= block->resident_bytes &&
           c->nunits == block->header.unit_count &&
           (!c->nunits || c->firstdrive == rdcu_offered.units[0].letter);
}

/* Device_Init, with the heap in place: the resident control block at control,
   its address in DOS's memory linear. 0: no disk is served. */
int rdcu_vsto_adopt(volatile RDHO_BLOCK *block, void *control, RDCU_U32 linear)
{
    OS_ASSERT(RdcuCbUnits, (u32)&((struct wincb *)0)->units == 212);
    OS_ASSERT(RdcuUnitSize, sizeof(struct winunit) == 64);
    OS_ASSERT(RdcuUnitRows, WIN_MAXUNITS == RDHO_UNIT_MAX && CB_MAXBIOS == RDHO_BIOS_MAX);
    cb = NULL;
    if (!adoptable((struct wincb *)control, block, linear)) return 0;
    blk_init();
    if (bounce == NULL) return 0;
    cb = (struct wincb *)control;
    back.offer = block;
    rdcu_cls_settings();                /* RdcUsbStorageMaxDisks, read at the set-up */
    UsbScsiInit();
    UsbScsiPollMs = STOR_POLL_MS;
    blk_adopt_units();
    return 1;
}

/* a request of DOS's given up before it was begun (record 0002, section 4.55): a write
   is kept on its unit's disk */
void rdcu_vsto_dropped(const u8 *packet)
{
    if (stor_on) (void)blk_dos_dropped(packet);
}

/* Init_Complete. A unit waited for keeps its letter, and no disk gets a unit yet. */
void rdcu_vsto_open(void)
{
    u32 i;
    back.opened = back.stirred = back.seen = OsTimeMs();
    lost_from_tables(&rdcu_offered.lost);   /* section 4.55: DOS's losses */
    for (i = 0; i < cb->nunits; i++) {
        struct winunit *u = &cb->units[i];
        const RDHO_UNIT *row = &rdcu_offered.units[i];
        if (row->type != UT_SLOT || !(row->state & US_PRESENT)) continue;
        back.was[i] = *u;
        back.units |= 1UL << i;
        u->state = row->state;
        u->disk = 0xFF;
    }
    for (i = 0; i < back.offer->header.bios_count; i++)
        back.bios |= 1UL << (rdcu_offered.bios[i].drive - RDHO_BIOS_FIRST);
    for (i = 0; i < RDHO_CD_MAX; i++)
        if (rdcu_offered.cds[i].present) back.cds |= 1UL << i;
    back.waiting = back.units != 0 || back.bios != 0 || back.cds != 0;
    blk_dosunits = !back.waiting;
    stor_on = 1;
}

/* blk.c's match_bios: the BIOS disks are matched all together (decide) */
void rdcu_bios_match(struct blkdev *d)
{
    (void)d;
}

/* a disk DOS could not place (port 0) may be the one anywhere */
static int at_place(RDCU_U32 port, RDCU_U32 route, RDCU_U32 p, RDCU_U32 r)
{
    return !port || (port == p && route == r);
}

/* Record 0046, section 9.8: a disk DOS had at this place and did not serve over
   UAS stays on Bulk-Only, for as long as Windows runs. The place alone: the
   device is not read yet, and another drive plugged in there later only goes
   slower. */
int rdcu_vsto_hold_bot(RDCU_U32 port, RDCU_U32 route)
{
    u32 i;

    if (back.offer == NULL || cb == NULL) return 0;
    for (i = 0; i < cb->nunits; i++) {
        const RDHO_UNIT *row = &rdcu_offered.units[i];
        if ((row->state & US_PRESENT) && row->transport != RDHO_UNIT_UAS &&
            at_place(row->port, row->route, port, route)) return 1;
    }
    for (i = 0; i < back.offer->header.bios_count; i++) {
        const RDHO_BIOS *row = &rdcu_offered.bios[i];
        if (!(row->state & RDHO_BIOS_UAS) && at_place(row->port, row->route, port, route)) return 1;
    }
    for (i = 0; i < RDHO_CD_MAX; i++) {
        const RDHO_CD *row = &rdcu_offered.cds[i];
        if (row->present && row->transport != RDHO_UNIT_UAS &&
            at_place(row->port, row->route, port, route)) return 1;
    }
    return 0;
}

static int same_unit(const RDHO_UNIT *a, const RDHO_UNIT *b)
{
    return a->key == b->key && a->key2 == b->key2 && a->crc == b->crc && a->partition == b->partition &&
           a->port == b->port && a->route == b->route;
}

static int same_bios(const RDHO_BIOS *a, const RDHO_BIOS *b)
{
    return a->key == b->key && a->key2 == b->key2 && a->crc == b->crc && a->port == b->port &&
           a->route == b->route && a->capacity.low == b->capacity.low && a->capacity.high == b->capacity.high;
}

/* Rows equal in everything DOS wrote down have no disk that is known to be theirs. */
static int unit_alone(u32 i)
{
    u32 k;
    for (k = 0; k < cb->nunits; k++)
        if (k != i && (rdcu_offered.units[k].state & US_PRESENT) &&
            same_unit(&rdcu_offered.units[i], &rdcu_offered.units[k])) return 0;
    return 1;
}

static int bios_alone(u32 i)
{
    u32 k;
    for (k = 0; k < back.offer->header.bios_count; k++)
        if (k != i && same_bios(&rdcu_offered.bios[i], &rdcu_offered.bios[k])) return 0;
    return 1;
}

static void unit_empty(u32 i);

static void not_back(u32 i)
{
    back.units &= ~(1UL << i);
    unit_empty(i);
    kprintf("%c: its disk did not come back\n", 'A' + cb->firstdrive + i);
}

static void give(struct blkdev *d, u32 units);

/* An NVMe disk that has come, its number i of the part's (rdcuvnvm.h): DOS
   knows it by identity and first sector alone, with no place. */
void rdcu_vsto_nvme(struct blkdev *d, unsigned i)
{
    u32 k, units = 0;
    if (!stor_on || !back.waiting) return;      /* blk_register gave it its units */
    (void)blk_read_abs(d, 0, 1, bounce + BOUNCE_SIZE);
    if (d->crc0 == 0) return;
    for (k = 0; k < cb->nunits; k++) {
        const RDHO_UNIT *row = &rdcu_offered.units[k];
        if ((back.units & (1UL << k)) && row->crc == d->crc0 && row->key == d->key && row->key2 == d->key2 &&
            !row->port && !row->route && unit_alone(k)) units |= 1UL << k;
    }
    if (units == 0) return;
    give(d, units);
    back.nv_attached |= 1UL << i;
}

/* the count of sectors DOS had of a BIOS disk is this disk's, or stops at 2^32 where the disk is
   larger, as RDCUBOOT's does (rdcubm.c, count_cut; record 0063) */
static int count_is(u32 low, u32 high, struct sdisk *s)
{
    u64 n = secs512(s);
    return (low == lo32(n) && high == hi32(n)) ||
           (n > rdcu_shl64(1, 32) && (high == 0 ? low == 0xFFFFFFFFUL : high == 1 && low == 0));
}

/* A disk that has come: what DOS had of it goes on, if it is the one. */
static void look(u32 slot)
{
    struct sdisk *s = &sd[slot];
    struct blkdev *d = &s->b;
    u32 i, k, port, route, units = 0;
    (void)blk_read_abs(d, 0, 1, bounce + BOUNCE_SIZE);  /* blk.c's 8 KB past its bounce: free while no request runs */
    if (d->crc0 == 0 || s->lost || !rdcu_stor_place(s->slot, s->gen, &port, &route)) return;
    for (i = 0; i < back.offer->header.bios_count; i++) {
        const RDHO_BIOS *row = &rdcu_offered.bios[i];
        k = row->drive - RDHO_BIOS_FIRST;
        if (!(back.bios & (1UL << k)) || row->key != d->key || row->key2 != d->key2 || row->crc != d->crc0 ||
            row->port != port || row->route != route || !count_is(row->capacity.low, row->capacity.high, s) || !bios_alone(i)) continue;
        back.bios &= ~(1UL << k);
        if (OsTimeMs() - back.opened >= RDCU_KEEP_MS) back.late |= 1UL << k;
        bd[k].state = BS_SERVED;
        bd[k].s = s;
        bd[k].key = row->key;
        s->bios = (int)k;
        d->shared = (u8)(k + 1);
        kprintf("BIOS disk %02xh is slot %d (%s)\n", 0x80 + k, s->slot, d->model);
    }
    for (i = 0; i < cb->nunits; i++) {
        const RDHO_UNIT *row = &rdcu_offered.units[i];
        if ((back.units & (1UL << i)) && row->key == d->key && row->key2 == d->key2 && row->crc == d->crc0 &&
            row->port == port && row->route == route && unit_alone(i)) units |= 1UL << i;
    }
    if (units == 0) return;
    give(d, units);
    back.attached |= 1UL << slot;
}

/* The disk has its units: what DOS had of them goes on, the others are lost. */
static void give(struct blkdev *d, u32 units)
{
    u32 i;
    /* the other units waited for are not free meanwhile */
    for (i = 0; i < cb->nunits; i++)
        if (units & (1UL << i)) cb->units[i].state &= ~US_PRESENT;
    blk_dosunits = 1;
    blk_attach(d);
    blk_dosunits = 0;
    /* section 4.55: the units have their disk, and a like one that comes later takes nothing */
    for (i = 0; i < cb->nunits; i++)
        if (units & (1UL << i)) rdcu_offered.units[i].reserved[0] = 0;
    for (i = 0; i < cb->nunits; i++)
        if (units & back.units & (1UL << i)) not_back(i);
}

int rdcu_vsto_cd_unit(int slot, u32 generation, u32 key, u32 key2)
{
    u32 i, port, route;
    if (!back.waiting) return -1;
    if (rdcu_stor_place(slot, generation, &port, &route))
        for (i = 0; i < RDHO_CD_MAX; i++) {
            const RDHO_CD *row = &rdcu_offered.cds[i];
            if (!(back.cds & (1UL << i)) || row->key != key || row->key2 != key2 || row->port != port ||
                row->route != route) continue;
            back.cds &= ~(1UL << i);
            return (int)i;
        }
    return RDCU_CD_LATER;
}

/* Nothing is waited for any more: what did not come back is not served in this
   session, and every other disk gets its letters. */
static void settle(void)
{
    u32 i;
    for (i = 0; i < CB_MAXBIOS; i++)
        if (back.bios & (1UL << i)) kprintf("BIOS disk %02xh did not come back: not served\n", 0x80 + i);
    back.bios = 0;
    for (i = 0; i < cb->nunits; i++)
        if (back.units & (1UL << i)) not_back(i);
    back.cds = 0;
    back.waiting = 0;
    blk_dosunits = 1;
    for (i = 0; i < SCSI_MAX_SLOTS; i++)
        if (sd[i].reg && !(back.attached & (1UL << i))) blk_attach(&sd[i].b);
    for (i = 0; rdcu_vnvm && i < RDCU_VNVM_DISKS; i++) {
        struct blkdev *d = rdcu_vnvm->disk(i);
        if (d && !(back.nv_attached & (1UL << i))) blk_attach(d);
    }
}

/* the volume the unit had, by every byte DOS keeps of it */
static int same_volume(const struct winunit *a, const struct winunit *b)
{
    return a->key == b->key && a->key2 == b->key2 && a->part == b->part && a->lba == b->lba &&
           a->lba_hi == b->lba_hi && a->sectors == b->sectors && a->serial == b->serial && a->media == b->media &&
           !memcmp(a->bpb, b->bpb, sizeof(a->bpb)) && !memcmp(a->label, b->label, sizeof(a->label));
}

void plat_unit_changed(int unit)
{
    struct winunit *u = &cb->units[unit];
    const u8 mark = US_CHANGED | US_DROPW | US_ASKED;
    st.unit_changes++;
    if (!(back.units & (1UL << unit)) || !(u->state & US_PRESENT)) return;
    back.units &= ~(1UL << unit);       /* its own disk: look gave it no other */
    if (!same_volume(u, &back.was[unit])) return;
    u->state = (u8)((u->state & ~mark) | (rdcu_offered.units[unit].state & mark));
    u->gen = rdcu_offered.units[unit].media_generation;
}

static void unit_empty(u32 i)
{
    struct winunit *u = &cb->units[i];
    u->state = US_CHANGED;
    u->disk = 0xFF;
    u->gen++;
}

/* what the slots have seen come and go */
static u32 slot_changes(void)
{
    u32 i, n = UsbScsiSlotCount;
    for (i = 0; i < UsbScsiSlotCount && i < SCSI_MAX_SLOTS; i++) {
        SCSI_SLOT_INFO si;
        UsbScsiGetSlot((int)i, &si);
        n = n * 31 + si.MediaGen * 4 + (si.Present ? 2 : 0) + (si.MediaReady ? 1 : 0);
    }
    return n;
}

/* The worker's pass. The devices have settled once nothing came or went for
   RDCU_SETTLE_MS of passes with no long wait of a device between them. */
void rdcu_vsto_watch(void)
{
    u32 now, n, i;
    if (!stor_on) return;
    rdcu_stor_watch();
    if (rdcu_vnvm) rdcu_vnvm->service();
    if (!back.waiting) return;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        if (!sd[i].reg || back.looked[i] == sd[i].gen + 1) continue;
        back.looked[i] = sd[i].gen + 1;
        back.attached &= ~(1UL << i);
        look(i);
    }
    now = OsTimeMs();
    n = slot_changes();
    if (n != back.changes || now - back.seen > RDCU_SETTLE_GAP_MS || (rdcu_vnvm && rdcu_vnvm->busy()))
        back.stirred = now;
    back.changes = n;
    back.seen = now;
    if ((back.units == 0 && back.bios == 0 && back.cds == 0) || now - back.stirred >= RDCU_SETTLE_MS ||
        now - back.opened >= RDCU_RETURN_MS) settle();
}

int rdcu_vsto_awaited(int bios, unsigned index)
{
    return back.waiting && index < 32 && ((bios ? back.bios : back.units) & (1UL << index)) != 0;
}

int rdcu_vsto_cd_awaited(unsigned unit)
{
    return back.waiting && unit < RDHO_CD_MAX && (back.cds & (1UL << unit)) != 0;
}

void rdcu_vsto_dos(RDCU_U8 *packet, void *data)
{
    request_data = data;
    st.dos_reqs++;
    /* Each write not made is an error here: the block layer's "done" for the
       second and later writes to a changed unit is not given. */
    if ((packet[2] == 0x08 || packet[2] == 0x09) && packet[1] < cb->nunits)
        cb->units[packet[1]].state &= ~US_DROPW;
    blk_dos_request(packet);
}

unsigned rdcu_vsto_bios(unsigned disk, int write, RDCU_U32 lba, RDCU_U32 sectors, void *data)
{
    struct i13req q;
    UsbMemSet(&q, 0, sizeof(q));
    q.disk = disk | (write ? 0x80000000UL : 0);
    q.lba_lo = lba;
    q.buflen = sectors * 512;
    request_data = data;
    serve_i13(&q);
    return q.status;
}

unsigned rdcu_vsto_bios_count(void)
{
    return cb->nbios;
}

/* A read is refused once for each medium change that was not answered to IOCTL input 9
   first, so that no sector of another disc is taken for the one asked for. The MSCDEX
   half reads such a sector: its read goes on after a unit attention, and the CD core
   finds a new disc ready. */
void rdcu_vsto_cd(RDCU_U8 *packet, void *data, int untold)
{
    struct blkdev *drive = cd_unit(packet[1]);
    struct cdrom *cd = drive != NULL ? (struct cdrom *)drive->priv : NULL;
    request_data = data;
    if (cd != NULL && untold) cd->c.changed = 1;
    cd_dos_request(packet);
    if (cd == NULL || packet[2] != 128 || !cd->c.changed || cd->refused == cd->c.gen + 1UL) return;
    cd->refused = cd->c.gen + 1UL;
    packet[3] = 0x0F;                   /* invalid disk change */
    packet[4] = 0x81;
}

/* 1: every disk wrote its cache, none gone before it was asked; 2: what was
   missed was on disks that are gone, and no other; 0 else */
int rdcu_vsto_flush(void)
{
    u32 failed = fl.failed + fl.passed, absent = fl.absent;
    blk_flush_all();
    /* the slots are not looked at for this request (rdcuvdsk.c): a disk pulled just before
       it, or while its flush ran, is marked here */
    rdcu_stor_losses();
    if (rdcu_lost_told != NULL) {       /* section 4.55: the marks as they are now */
        lost_to_tables(rdcu_lost_told);
        rdcu_lost_told->word = RDHO_LOST_KNOWN;
    }
    /* asked here: the controllers' stop, which follows, takes every disk away */
    back.kept = (u8)(rdcu_bios_kept() & ~back.late);
    kprintf("before the stop: %lu disk(s) asked for their cache\n", fl.flushes);
    if (fl.failed + fl.passed != failed) return 0;
    return fl.absent != absent ? 2 : 1;
}

/* The units as the DOS image left them for Windows: no disk, marked changed. */
void rdcu_vsto_close(void)
{
    u32 i;
    if (!stor_on) return;
    back.offer->header.reserved1 = back.kept;       /* record 0015, section 2.1 */
    stor_on = 0;
    back.units = back.bios = back.cds = back.waiting = 0;
    for (i = 0; i < cb->nunits; i++)
        if (cb->units[i].state & US_PRESENT) unit_empty(i);
}
