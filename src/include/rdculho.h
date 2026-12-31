/* rdculho.h - the marks of what disks may lack (rdculost.c) into a hand-over's tables and
   out of them (design record 0002, section 4.55). Written new in rdc-usb-dos; not from
   WINUSB. For rdcuapid.c and rdcuvsto.c, after rdcuho.h and rdcublk.h. */
typedef char rdho_lost_rows[RDHO_LOST_MAX == BLK_MARKS ? 1 : -1];

static void lost_to_tables(RDHO_LOST *t)
{
    unsigned n;
    u32 key, key2, ssize;
    u64 sectors;
    memset(t, 0, sizeof(*t));
    for (n = 0; n < BLK_MARKS; n++) {
        if (!blk_lost_row(n, &key, &key2, &sectors, &ssize)) continue;
        t->marks[n].key = key;
        t->marks[n].key2 = key2;
        t->marks[n].last = (u32)(sectors - 1);
        t->marks[n].ssize = ssize | ((u32)rdcu_shr64(sectors - 1, 32) & 0xFF) << RDHO_MARK_HIGH | (blk_lost_flushed(n) ? RDHO_MARK_FLUSHED : 0);
    }
    for (n = 0; n < sizeof(t->unnamed); n++) t->unnamed[n] = (u8)(blk_lost_unnamed() >> (8 * n));
}

/* the tables' marks in place of this side's */
static void lost_from_tables(const RDHO_LOST *t)
{
    unsigned n;
    blk_lost_reset(t->unnamed[0] | (u32)t->unnamed[1] << 8 | (u32)t->unnamed[2] << 16);
    for (n = 0; n < RDHO_LOST_MAX; n++)
        if (t->marks[n].ssize) {
            u32 ssize = t->marks[n].ssize & 0xFFFF;
            u64 sectors = (rdcu_shl64(t->marks[n].ssize >> RDHO_MARK_HIGH & 0xFF, 32) | t->marks[n].last) + 1;
            blk_lost_set(t->marks[n].key, t->marks[n].key2, sectors, ssize);
            if (t->marks[n].ssize & RDHO_MARK_FLUSHED)
                (void)blk_lost_flush(t->marks[n].key, t->marks[n].key2, sectors, ssize);
        }
}
