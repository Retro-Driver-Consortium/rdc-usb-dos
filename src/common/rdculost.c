/* rdculost.c - what may not be on a disk (design record 0002, section 4.55): the marks, by
   the disk's identity, sector count and sector size, never by its slot.

   Written new in rdc-usb-dos; not from WINUSB. Compiled as part of rdcublk.c, which
   includes it; and by the host models of the slots' code (tests/dos-host/bmmodel.c). */

/* the marks, one an identity, sector count and sector size; a size not known (count 0)
   makes and takes none. One is free with no range and not unflushed. A failed write's sectors [from, to) are
   kept, joined with what they overlap or touch, until writes made cover them from their
   ends or a removal has told of them. With no place left no mark is given up: unnamed
   holds a bit for the losses past the table, by a sum of the disk's identity and size,
   which refuses one removal of a disk of that sum */
static struct mark {
    u32 key, key2;
    u64 sectors;
    u32 ssize;
    u64 from[BLK_LOST], to[BLK_LOST];
    u8 unflushed;
    u8 flushed;                 /* a flush has told it */
    u8 said;                    /* a removal's answer has told it: no mark, unless nobody got that answer */
} marks[BLK_MARKS];
static u32 unnamed, unnamed_said;

void (*blk_lost_sync)(void);

static void lost_sync(void)
{
    static u8 busy;
    if (blk_lost_sync == NULL || busy) return;
    busy = 1;
    blk_lost_sync();
    busy = 0;
}

static int marked(const struct mark *m)
{
    int i, lost = m->unflushed;
    if (m->said) return 0;
    for (i = 0; i < BLK_LOST; i++)
        if (m->to[i]) lost = 1;
    return lost;
}

static int mark_is(const struct mark *m, u32 key, u32 key2, u64 sectors, u32 ssize)
{
    return m->key == key && m->key2 == key2 && m->sectors == sectors && m->ssize == ssize;
}

/* a disk's bit of unnamed */
static u32 unnamed_bit(u32 key, u32 key2, u64 sectors, u32 ssize)
{
    u32 h = key;
    h = h * 31 + key2;
    h = h * 31 + (u32)sectors;
    h = h * 31 + ssize;
    h ^= h >> 16;
    h ^= h >> 8;
    return 1UL << ((h & 0xFF) % BLK_UNNAMED);
}

/* the mark of exactly this disk; with make, a free one where it has none */
static struct mark *mark_of(u32 key, u32 key2, u64 sectors, u32 ssize, int make)
{
    struct mark *m, *spare = NULL;
    for (m = marks; m < marks + BLK_MARKS; m++) {
        if (!marked(m)) {
            if (spare == NULL || (spare->said && !m->said)) spare = m;      /* one told goes last */
        } else if (mark_is(m, key, key2, sectors, ssize)) return m;
    }
    if (!make || !sectors) return NULL;
    if (spare == NULL) {
        unnamed |= unnamed_bit(key, key2, sectors, ssize);
        return NULL;
    }
    memset(spare, 0, sizeof(*spare));
    spare->key = key;
    spare->key2 = key2;
    spare->sectors = sectors;
    spare->ssize = ssize;
    return spare;
}

void blk_lost_set(u32 key, u32 key2, u64 sectors, u32 ssize)
{
    struct mark *m;
    lost_sync();
    m = mark_of(key, key2, sectors, ssize, 1);
    if (m != NULL) {
        m->unflushed = 1;
        m->flushed = 0;
    }
}

void blk_lost_note(struct blkdev *d, u64 from, u64 to, int failed)
{
    struct mark *m;
    int i, at = -1;
    if (d->kind == DK_NVME) return;     /* its own marks (rdcunvb.c): no removal asks these of it */
    lost_sync();
    m = mark_of(d->key, d->key2, d->sectors, d->ssize, failed);
    if (m == NULL) return;
    for (i = 0; i < BLK_LOST; i++) {
        u64 f = m->from[i], t = m->to[i];
        if (t && failed && from <= t && to >= f) {
            if (f < from) from = f;
            if (t > to) to = t;
            t = 0;
        } else if (t && !failed) {
            if (from <= f && to > f) f = to;
            if (to >= t && from < t) t = from;
            if (f >= t) t = 0;
        }
        m->from[i] = f;
        m->to[i] = t;
        if (!t && at < 0) at = i;
    }
    if (!failed) return;
    m->flushed = 0;
    if (at < 0) {
        at = BLK_LOST - 1;
        if (m->from[at] < from) from = m->from[at];
        if (m->to[at] > to) to = m->to[at];
    }
    m->from[at] = from;
    m->to[at] = to;
}

int blk_lost_flush(u32 key, u32 key2, u64 sectors, u32 ssize)
{
    struct mark *m;
    lost_sync();
    m = mark_of(key, key2, sectors, ssize, 0);
    if (m == NULL || m->flushed) return 0;
    m->flushed = 1;
    return 1;
}

/* the mark of this disk, forgotten with take; and its bit of the losses past the table */
static int lost_find(u32 key, u32 key2, u64 sectors, u32 ssize, int take)
{
    struct mark *m;
    u32 bit = unnamed_bit(key, key2, sectors, ssize);
    int lost = 0;
    lost_sync();
    for (m = marks; m < marks + BLK_MARKS; m++) {
        if (!marked(m) || !mark_is(m, key, key2, sectors, ssize)) continue;
        lost = 1;
        if (take) m->said = 1;
    }
    if (unnamed & bit) {
        lost = 1;
        if (take) {
            unnamed &= ~bit;
            unnamed_said |= bit;
        }
    }
    return lost;
}

int blk_lost_has(u32 key, u32 key2, u64 sectors, u32 ssize)
{
    return lost_find(key, key2, sectors, ssize, 0);
}

int blk_lost_take(u32 key, u32 key2, u64 sectors, u32 ssize)
{
    return lost_find(key, key2, sectors, ssize, 1);
}

/* a removal begins: what the one before told is told. And: its answer reached nobody, so
   that what it told is owed again, by the disks' names, whatever the slots hold now */
void blk_lost_heard(void)
{
    struct mark *m;
    for (m = marks; m < marks + BLK_MARKS; m++)
        if (m->said) memset(m, 0, sizeof(*m));
    unnamed_said = 0;
}

void blk_lost_unheard(void)
{
    struct mark *m;
    for (m = marks; m < marks + BLK_MARKS; m++) m->said = 0;
    unnamed |= unnamed_said;
    unnamed_said = 0;
}

/* for a hand-over (rdculho.h): the marks one by one, and all of them as another side had them */
int blk_lost_row(unsigned n, u32 *key, u32 *key2, u64 *sectors, u32 *ssize)
{
    const struct mark *m = &marks[n];
    if (!marked(m)) return 0;
    *key = m->key;
    *key2 = m->key2;
    *sectors = m->sectors;
    *ssize = m->ssize;
    return 1;
}

int blk_lost_flushed(unsigned n)
{
    return marks[n].flushed;
}

u32 blk_lost_unnamed(void)
{
    return unnamed;
}

void blk_lost_reset(u32 unnamed_bits)
{
    memset(marks, 0, sizeof(marks));
    unnamed = unnamed_bits;
    unnamed_said = 0;
}
