/* rdcurw.c - RDCUCORE.BIN: one READ(10) or WRITE(10) of a disk of the block layer,
   and the INT 13h transfers of a BIOS disk the take-over serves (design record 0002,
   sections 4.5 and 4.29; design record 0015).

   Written new in rdc-usb-dos; not from WINUSB. Moved out of rdcustor.c, which
   includes it after rdcubm.c, so that tests/dos-host/rwmodel.c builds it with
   rdcubm.c and the block layer (src/common/rdcublk.c) and sends what the block
   layer asks through it. What it reads of rdcustor.c: struct sdisk, sreq, sreq_ev,
   sreq_done, slot_gen, secs512, st, plat_rm; of rdcubm.c: bd, BS_SERVED, departed,
   bios_gone.

   A disk lost (record 0015): a command of the disk's that meets a departure, the
   medium gone (2/3Ah, or 6/3Ah, "no medium" said as a unit attention), another medium
   (6/28h past the disk's first command), the device gone, ends the disk there. The
   storage core moves the slot's medium generation for some of these only at its next
   pass, and for 6/3Ah not at all, so a command sent once more, by the block layer's
   retry or by the next request, could be answered by another medium under the same
   generation, and served through the BIOS disk's old number. So nothing more is sent
   for the disk, the BIOS disk it served, if any, is away until a restart, as the
   maintainers' answer to question 407 has it, and the slots' watch (rdcubm.c) takes
   the disk out and puts in its place what the slot holds once the storage core has
   read another medium. No other slot's disk, and no other BIOS disk, is touched. */

#include "rdcuscmd.h"

/* the disk lost by its own command: -2, which the block layer does not send again */
static int sd_lost(struct sdisk *s)
{
    if (!s->lost) kprintf("slot %d: the disk is lost: nothing more is sent for it\n", s->slot);
    s->lost = 1;
    departed++;                 /* before the match, none is served (record 0015) */
    bios_gone(s);
    return -2;
}

/* one READ(10) or WRITE(10), or past block FFFFFFFFh one READ(16) or WRITE(16), of at most
   64 KB, cnt blocks of the device's size: 0, -2 the medium or device gone, -3 write protected, -1 another error (WINUSB's rw results).
   Record 0002, section 4.29: a disk whose slot has read another medium, or none, is gone
   until rdcu_stor_watch registers what is there, so that nothing meant for one card is
   written to the next; a unit attention for a medium change (06h/28h) answering the
   disk's first command is the one the storage core keeps for the medium the disk was
   registered for (its poll's, or its attach's), and the command is sent once more; met
   later it is a change the core has not read yet, and the disk is lost (above) */
static int sd_rw(struct blkdev *d, u64 lba, u32 cnt, void *buf, int wr)
{
    struct sdisk *s = (struct sdisk *)d->priv;
    SCSI_REQ *r = &sreq;
    u32 l = lo32(lba);
    RDCU_SCMD_SENSE sense;
    int tries = 0, first = !s->used, uncertain = 0, wide;
    if (s->lost) return -2;
    if (!UsbScsiSlotPresent(s->slot) || slot_gen(s->slot) != s->gen) return sd_lost(s);
    /* none past the disk's last block, and none by READ(10) or WRITE(10) past block FFFFFFFFh,
       where a device's own count may start again at 0 (design record 0063, section 2.2) */
    if (cnt == 0 || cnt > d->maxxfer || lba >= d->sectors || cnt > d->sectors - lba) return -1;
    wide = hi32(lba + (cnt - 1)) != 0;
again:
    UsbMemSet(r, 0, sizeof(*r));
    r->Target = (UCHAR)s->slot;
    r->CdbLength = (UCHAR)RdcuScmdReadWrite(r->Cdb, wr ? RDCU_SCMD_WRITE : RDCU_SCMD_READ, wide ? 16 : 10,
                                            hi32(lba), l, cnt);
    r->Direction = (UCHAR)(wr ? SCSI_DIR_OUT : SCSI_DIR_IN);
    r->Data = buf;
    r->DataLength = cnt * d->ssize;
    r->Complete = sreq_done;
    OsEventInit(&sreq_ev);
    if (wr) st.writes++;
    else st.reads++;
    s->used = 1;                /* the first command is the first sent, whatever it meets */
    if (!(wr ? MscExecuteWrite(r, &uncertain) : UsbScsiExecute(r))) {
        /* The pinned slot layer finishes both native and bridged calls inline. */
        if (!OsEventWait(&sreq_ev, 60000)) return -1;
    }
    if ((r->SrbStatus & 0x3F) == SRBST_SUCCESS && r->Transferred >= r->DataLength && !uncertain) return 0;
    (void)RdcuScmdSense(r->Sense, (r->SrbStatus & SRBST_AUTOSENSE_VALID) ? r->SenseLength : 0, &sense);
    if (!uncertain && sense.Key == 6 && sense.Asc == 0x28) {
        st.attentions++;
        if (first && tries++ == 0 && UsbScsiSlotPresent(s->slot) && slot_gen(s->slot) == s->gen) {
            departed++;                 /* a medium changed: before the match, none is served (record 0015) */
            kprintf("slot %d: a medium change answered the disk's first command: sent once more\n", s->slot);
            goto again;
        }
        kprintf("slot %d: the medium changed under the disk\n", s->slot);
        return sd_lost(s);
    }
    st.rw_errors++;
    if (hi32(lba) != 0) kprintf("slot %d: past block FFFFFFFFh, by %lx00000000h:\n", s->slot, hi32(lba));
    kprintf("slot %d: %s of %u at %lu: SRB status %02x, SCSI status %02x, sense %x/%02x/%02x, %lu moved\n",
            s->slot, wr ? "write" : "read", cnt, l, r->SrbStatus, r->ScsiStatus,
            sense.Key, sense.Asc, sense.Ascq, r->Transferred);
    if ((r->SrbStatus & 0x3F) == SRBST_SELECTION_TIMEOUT || (r->SrbStatus & 0x3F) == SRBST_NO_DEVICE ||
        !UsbScsiSlotPresent(s->slot) ||
        (!uncertain && (sense.Key == 2 || sense.Key == 6) && sense.Asc == 0x3A))
        return sd_lost(s);
    if (wr && (uncertain || (r->SrbStatus & 0x3F) == SRBST_TIMEOUT)) {
        if (slot_gen(s->slot) != s->gen) return sd_lost(s);
        if (sense.Key == 7 && sense.Asc == 0x27) return -3;
        return BLK_WRITE_UNCERTAIN;
    }
    if (sense.Key == 7) return -3;
    return -1;
}

/* WINUSB's INT 13h request block (rdcui13.inc, i13req), as its i13xfer fills it */
struct i13req {
    u16 fn;                     /* +0 */
    u16 status;                 /* +2 0FFFFh asked; 0 done; else a BIOS status */
    u32 disk;                   /* +4 the BIOS disk (i13disk's value less one); bit 31 a write */
    u32 lba_lo, lba_hi;         /* +8 */
    u32 buflen;                 /* +16 bytes */
    u32 done;                   /* +20 bytes */
    u32 buf;                    /* +24 segment:offset */
};

/* the status of a BIOS disk that is not there: 80h, a timeout, which MS-DOS 6.22 and
   FreeDOS 1.4 both show as "not ready", and AAh as "general failure" (record 0015,
   section 5; question 391) */
#define I13_GONE    0x80

static void serve_i13(struct i13req *q)
{
    u32 k = q->disk & 0x7FFFFFFFUL, n = q->buflen / 512;
    int wr = (q->disk & 0x80000000UL) != 0, r;
    struct sdisk *s;
    u64 t;
    st.i13_reqs++;
    q->done = 0;
    if (k >= CB_MAXBIOS || bd[k].state != BS_SERVED || (s = bd[k].s) == NULL || !s->reg) {
        q->status = I13_GONE;
        st.i13_errors++;
        return;
    }
    t = secs512(s);
    /* what a number reaches (design record 0063): never its last 32-bit sector, so that a caller that
       takes a request in pieces cannot step from one to sector 0 */
    if (hi32(t) != 0) t = 0xFFFFFFFFUL;
    if (n == 0 || q->lba_hi != 0 || (u64)q->lba_lo + n > t) {
        q->status = 0x04;
        st.i13_errors++;
        return;
    }
    r = wr ? blk_write_abs(&s->b, q->lba_lo, n, plat_rm(q->buf)) : blk_read_abs(&s->b, q->lba_lo, n, plat_rm(q->buf));
    if (r) {
        /* blk.c gives -1 for a failed read or write whatever its disk said, but -3 for a
           write protected disk (BIOS status 03h): the disk lost on the way has left the
           BIOS disk away */
        q->status = (u16)(r == -2 || bd[k].state != BS_SERVED ? I13_GONE : !wr ? 0x04 : r == -3 ? 0x03 : 0xCC);
        st.i13_errors++;
        return;
    }
    q->done = n * 512;
    q->status = 0;
}
