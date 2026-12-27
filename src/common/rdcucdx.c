/* rdcucdx.c - the MSCDEX half: the requests of the DOS CD-ROM device driver
   interface that MSCDEX and SHSUCDX send to the CD device (RDCUCD.SYS), served
   on rdc-usb-function-drivers' CD core (design record 0011, section 4).

   Arrived from WINUSB 1.2, src/core/cdrom.c at
   https://github.com/ages2001/WINUSB, commit 931b07fed072d1234be0c9c70c0760d43a746722
   (lines 7, 9-34, 53-57, 182-264, 306-324, 424-668 and 675-694; the file names its
   maker nowhere and carries no notice), held to it by
   scripts/arrival/dos-ranges.json, whose edits, each pinned with its reason, are
   the only changes of the code: the CD core's entries in place of WINUSB's own
   commands and the unit record of rdcucdx.h (R1), READ LONG into the caller's
   buffer with no bounce (R2), the play state set by the core (R3), READ TOC from
   the track asked (R4), eject and close-tray failures reported (R7). The drive's
   unit, its state and its slot are the link's (rdcucdl.c, R6); WINUSB's MMC
   commands are the CD core's, built from its checkout.

   Shared by every host: it calls no operating system, only the block layer
   (rdcublk.h) and the CD core; the request header and its buffers are reached by
   their linear addresses (plat_rm). */
#include "rdcucdx.h"

#define MAXCD       8

/* DOS request header */
#define RH_UNIT     1
#define RH_CMD      2
#define RH_STATUS   3
#define ST_ERR      0x8000
#define ST_BUSY     0x0200
#define ST_DONE     0x0100
#define E_UNIT      0x01
#define E_NOTREADY  0x02
#define E_BADCMD    0x03
#define E_SEEK      0x06
#define E_MEDIA     0x07
#define E_NOTFOUND  0x08
#define E_READ      0x0B
#define E_GENERAL   0x0C
#define E_BADCHG    0x0F

/* device status (IOCTL input 6) */
#define DS_DOOROPEN 0x0001
#define DS_UNLOCKED 0x0002
#define DS_RAW      0x0004
#define DS_AUDIO    0x0010      /* data read and audio tracks: Windows' MCI CD audio asks for it */
#define DS_REDBOOK  0x0200
#define DS_NODISC   0x0800
#define DS_PLAYING  0x0400      /* audio play in progress (as DOSBox reports it) */

/* slot i is DOS unit i of the CD-ROM device: a slot keeps its number while the other
   drives come and go (USB), a new drive takes the lowest free slot */
static struct cdrom *cds[MAXCD];
static int ncd;                 /* slots up to the highest one in use */

/* the block device's read: cooked sectors through the CD core, which checks the
   medium first and tries a read three times (WINUSB's cd_rw, now RdcuCdReadBlocks) */
static int cd_rw(struct blkdev *d, u64 lba, u32 cnt, void *buf, int wr)
{
    if (wr) return -3;
    return RdcuCdReadBlocks((RDCU_CD *)d->priv, (u32)lba, cnt, buf);
}

/* RdcuCdReady, asked once more where a unit attention left it with no medium. A disc
   put into a drive that had none is told twice: by the drive, and, once the drive
   answers ready, by the storage core's own watch in answer to the next command, which
   is the READ CAPACITY of RdcuCdReady. That answer says "changed", not "no medium", and
   MSCDEX's next request would meet it kept for half a second. The change stays marked
   (cd->changed). */
static int cd_ready(RDCU_CD *cd, int force)
{
    int r = RdcuCdReady(cd, force);
    if (r && !cd->media && cd->key == 0x06) r = RdcuCdReady(cd, 1);
    return r;
}

static int cd_flush(struct blkdev *d)
{
    (void)d;
    return 0;
}

static int cd_ready_op(struct blkdev *d)
{
    return cd_ready(d->priv, 1);
}

static struct blkops cd_ops = { cd_rw, cd_flush, cd_ready_op };

/* a drive of a CD slot taken as DOS unit slot: the link (rdcucdl.c) chose the unit
   by the drive's identity (record 0011, R6), set the drive's state by RdcuCdInit
   (the medium read, a change marked for a drive plugged in later) and filled the
   block device's identity, model and serial; here the block device is registered
   with no drive letter, for the interface's list of disks, as WINUSB's was */
int cd_register(struct cdrom *cd, int slot)
{
    if (slot < 0 || slot >= MAXCD || cds[slot]) return -1;
    cd->bd.ops = &cd_ops;
    cd->bd.priv = cd;
    cd->bd.kind = DK_USB;
    cd->bd.cdrom = 1;
    cd->bd.ssize = 2048;
    cd->bd.maxxfer = BOUNCE_SIZE / 2048;
    cd->bd.wprot = 1;
    cds[slot] = cd;
    if (slot >= ncd) ncd = slot + 1;
    kprintf("cd%d: %s%s\n", slot, cd->bd.model, cd->c.media ? "" : ", no medium");
    blk_register(&cd->bd);
    return slot;
}

/* the drive is gone (USB unplug); its memory is the link's */
void cd_unregister(struct blkdev *d)
{
    int i;
    for (i = 0; i < ncd; i++) {
        struct cdrom *cd = cds[i];
        if (!cd || &cd->bd != d) continue;
        kprintf("cd%d: %s removed\n", i, cd->bd.model);
        cd->bd.present = 0;
        blk_unregister(&cd->bd);
        cds[i] = NULL;
        while (ncd && !cds[ncd - 1]) ncd--;
        return;
    }
}

int cd_count(void)
{
    return ncd;
}

/* the drive of DOS unit u, NULL when none is plugged in */
struct blkdev *cd_unit(int u)
{
    return u < MAXCD && cds[u] ? &cds[u]->bd : NULL;
}


/* ---------------------------------------------------------------- DOS requests */

static void setst(u8 *pkt, u16 st)
{
    *(u16 *)(pkt + RH_STATUS) = st;
}

static u16 sense_error(RDCU_CD *cd)
{
    switch (cd->key) {
    case 0x02: return cd->asc == 0x3A ? E_NOTREADY : E_NOTREADY;
    case 0x03: return cd->asc == 0x30 ? E_MEDIA : E_READ;
    case 0x05: return E_NOTFOUND;
    case 0x06: return E_BADCHG;
    }
    return E_GENERAL;
}

/* an eject or a close tray the drive failed (record 0011, R7): a lock still held
   (ASC 53h) or the drive not ready, "not ready"; a unit attention, "invalid disk
   change"; a transport failure or any other sense, "general failure" */
static u16 eject_error(RDCU_CD *cd, int r)
{
    if (r != 1) return E_GENERAL;
    if (cd->asc == 0x53 || cd->key == 0x02) return E_NOTREADY;
    if (cd->key == 0x06) return E_BADCHG;
    return E_GENERAL;
}

static int ioctl_in(RDCU_CD *cd, u8 *pkt)
{
    u8 *c = plat_rm(*(u32 *)(pkt + 14));
    int n;
    switch (c[0]) {
    case 1:                     /* location of head */
        *(u32 *)(c + 2) = c[1] ? RdcuCdLbaToMsf(CD_UNIT(cd)->head) : CD_UNIT(cd)->head;
        return ST_DONE;
    case 4:                     /* audio channel info */
        c[1] = 0; c[2] = 0xFF; c[3] = 1; c[4] = 0xFF; c[5] = 2; c[6] = 0; c[7] = 3; c[8] = 0;
        return ST_DONE;
    case 6:                     /* device status */
    {
        u32 st = DS_RAW | DS_AUDIO | DS_REDBOOK;
        cd_ready(cd, 0);
        if (!cd->locked) st |= DS_UNLOCKED;
        if (RdcuCdAudioBusy(cd)) st |= DS_PLAYING;
        if (!cd->media) {
            st |= DS_NODISC;
            if (cd->key == 0x02 && cd->asc == 0x3A && cd->ascq == 0x02) st |= DS_DOOROPEN;
        }
        *(u32 *)(c + 1) = st;
        return ST_DONE;
    }
    case 7:                     /* sector size */
        *(u16 *)(c + 2) = c[1] ? RDCU_CD_RAWSECT : 2048;
        return ST_DONE;
    case 8:                     /* volume size */
        if (cd_ready(cd, 0)) return ST_ERR | ST_DONE | E_NOTREADY;
        *(u32 *)(c + 1) = cd->blocks;
        return ST_DONE;
    case 9:                     /* media changed */
        cd_ready(cd, 1);
        c[1] = cd->changed ? 0xFF : 1;
        cd->changed = 0;
        return ST_DONE;
    case 10:                    /* audio disc info: first and last track, lead-out */
        /* READ TOC from the lead-out: the header (first and last track) and the
           lead-out's descriptor alone, 12 bytes (record 0011, R4) */
        if (cd_ready(cd, 0) || (n = RdcuCdReadToc(cd, RDCU_CD_TOC_TOC, 1, RDCU_CD_LEADOUT, cd->small, 12)) < 12)
            return ST_ERR | ST_DONE | E_NOTREADY;
        c[1] = cd->small[2];
        c[2] = cd->small[3];
        {
            int i;
            u32 lo = 0;
            for (i = 4; i + 8 <= n; i += 8)
                if (cd->small[i + 2] == 0xAA) lo = RdcuCdMsf(cd->small + i + 4);
            *(u32 *)(c + 3) = lo;
        }
        return ST_DONE;
    case 11:                    /* audio track info: start and control of track c[1] */
    {
        int i;
        /* READ TOC from the track asked: its descriptor and the next, 20 bytes, so
           that every track of a disc of up to 99 is found (record 0011, R4); a
           track the drive does not have is refused by it as an invalid field
           (question 211). The sense key is cleared first, so that only this
           command's check condition is read, not an older one */
        if (c[1] == 0 || c[1] > 99) return ST_ERR | ST_DONE | E_NOTFOUND;
        if (cd_ready(cd, 0)) return ST_ERR | ST_DONE | E_NOTREADY;
        cd->key = 0;
        n = RdcuCdReadToc(cd, RDCU_CD_TOC_TOC, 1, c[1], cd->small, 20);
        if (n < 12) return ST_ERR | ST_DONE | (n < 0 && cd->key == 0x05 ? E_NOTFOUND : E_NOTREADY);
        for (i = 4; i + 8 <= n; i += 8)
            if (cd->small[i + 2] == c[1]) {
                *(u32 *)(c + 2) = RdcuCdMsf(cd->small + i + 4);
                c[6] = (u8)((cd->small[i + 1] & 0x0F) << 4 | (cd->small[i + 1] >> 4));
                return ST_DONE;
            }
        return ST_ERR | ST_DONE | E_NOTFOUND;
    }
    case 12:                    /* audio Q-channel: track, index, times */
        if (cd_ready(cd, 0) || RdcuCdSubQ(cd, 1) < 0) return ST_ERR | ST_DONE | E_NOTREADY;
        c[1] = (u8)((cd->small[5] << 4) | (cd->small[5] >> 4));     /* CONTROL and ADR */
        c[2] = cd->small[6];
        c[3] = cd->small[7];
        c[4] = cd->small[13];   /* running time in the track */
        c[5] = cd->small[14];
        c[6] = cd->small[15];
        c[7] = 0;
        c[8] = cd->small[9];    /* on the disc */
        c[9] = cd->small[10];
        c[10] = cd->small[11];
        return ST_DONE;
    case 14:                    /* UPC / EAN (media catalog number) */
        if (cd_ready(cd, 0) || RdcuCdSubQ(cd, 2) < 0) return ST_ERR | ST_DONE | E_NOTREADY;
        c[1] = (u8)((cd->small[5] << 4) | (cd->small[5] >> 4));
        if (!(cd->small[8] & 0x80)) return ST_ERR | ST_DONE | E_NOTFOUND;
        {
            /* 13 ASCII digits -> 7 bytes of BCD */
            int i;
            for (i = 0; i < 7; i++) {
                u8 hi = cd->small[9 + 2 * i], lo = i < 6 ? cd->small[10 + 2 * i] : '0';
                c[2 + i] = (u8)(((hi - '0') << 4) | ((lo - '0') & 15));
            }
        }
        c[9] = 0;
        c[10] = 0;
        return ST_DONE;
    case 15:                    /* audio status: paused, the range of the last play */
        memset(c + 1, 0, 10);
        c[1] = cd->paused;
        *(u32 *)(c + 3) = RdcuCdLbaToMsf(cd->pstart);
        *(u32 *)(c + 7) = RdcuCdLbaToMsf(cd->pend);
        return ST_DONE;
    case 5:                     /* drive bytes */
        c[1] = 0;
        return ST_DONE;
    }
    return ST_ERR | ST_DONE | E_BADCMD;
}

static int ioctl_out(RDCU_CD *cd, u8 *pkt)
{
    u8 *c = plat_rm(*(u32 *)(pkt + 14));
    int r;
    switch (c[0]) {
    case 0:                     /* eject */
        if (cd->locked) return ST_ERR | ST_DONE | E_NOTREADY;
        /* a failed eject reported, the front end's state left as it was; what the
           core did itself on a unit attention stays (record 0011, R7) */
        r = RdcuCdStartStop(cd, 2);
        if (r) return ST_ERR | ST_DONE | eject_error(cd, r);
        cd->media = 0;
        CD_UNIT(cd)->bd.present = 0;
        cd->changed = 1;
        return ST_DONE;
    case 1:                     /* lock / unlock door */
        return RdcuCdLockDoor(cd, c[1] != 0) ? (ST_ERR | ST_DONE | E_GENERAL) : ST_DONE;
    case 2:                     /* reset drive */
        cd->media = 0;
        cd_ready(cd, 1);
        return ST_DONE;
    case 3:                     /* audio channel control */
    case 4:                     /* device control string */
        return ST_DONE;
    case 5:                     /* close tray */
        r = RdcuCdStartStop(cd, 3);
        if (r) return ST_ERR | ST_DONE | eject_error(cd, r);
        return ST_DONE;
    }
    return ST_ERR | ST_DONE | E_BADCMD;
}

static int read_long(RDCU_CD *cd, u8 *pkt)
{
    u16 n = *(u16 *)(pkt + 18);
    u32 start = *(u32 *)(pkt + 20), done = 0;
    int raw = pkt[24] != 0, r;
    u32 ss = raw ? RDCU_CD_RAWSECT : 2048, per = BOUNCE_SIZE / ss;
    u8 *dst = plat_rm(*(u32 *)(pkt + 14));
    if (pkt[13] == 1) start = RdcuCdMsfToLba(start);
    if (pkt[13] > 1 || pkt[24] > 1) return ST_ERR | ST_DONE | E_BADCMD;
    if (cd_ready(cd, 0)) return ST_ERR | ST_DONE | (cd->changed ? E_BADCHG : E_NOTREADY);
    if (start + n > cd->blocks) return ST_ERR | ST_DONE | E_NOTFOUND;
    while (done < n) {
        u32 k = MIN(per, (u32)n - done);
        /* into the caller's buffer itself: the storage core copies through its own
           buffer (record 0011, R2) */
        r = RdcuCdReadSectors(cd, start + done, k, dst + done * ss, raw);
        if (r == 1 && cd->key == 0x06) r = RdcuCdReadSectors(cd, start + done, k, dst + done * ss, raw);
        if (r) {
            *(u16 *)(pkt + 18) = (u16)done;
            return ST_ERR | ST_DONE | (r == 1 ? sense_error(cd) : E_READ);
        }
        done += k;
        CD_UNIT(cd)->bd.reads += k;
    }
    CD_UNIT(cd)->head = start + n;
    return ST_DONE;
}

int cd_dos_request(u8 *pkt)
{
    u8 unit = pkt[RH_UNIT];
    RDCU_CD *cd;
    if (unit >= MAXCD) {
        setst(pkt, ST_ERR | ST_DONE | E_UNIT);
        return 0;
    }
    cd = cds[unit] ? &cds[unit]->c : NULL;
    if (!cd) {
        /* a USB drive that is not plugged in (now) */
        switch (pkt[RH_CMD]) {
        case 3:
        {
            u8 *cb = plat_rm(*(u32 *)(pkt + 14));
            if (cb[0] == 6) {               /* device status: no disc, door open */
                *(u32 *)(cb + 1) = DS_DOOROPEN | DS_UNLOCKED | DS_RAW | DS_AUDIO | DS_NODISC;
                setst(pkt, ST_DONE);
                return 0;
            }
            if (cb[0] == 9) {               /* media changed: yes */
                cb[1] = 0xFF;
                setst(pkt, ST_DONE);
                return 0;
            }
            break;
        }
        case 7: case 11: case 13: case 14:
            setst(pkt, ST_DONE);
            return 0;
        }
        setst(pkt, ST_ERR | ST_DONE | E_NOTREADY);
        return 0;
    }
    switch (pkt[RH_CMD]) {
    case 3:                     /* IOCTL input */
    {
        u16 st = (u16)ioctl_in(cd, pkt);
        if (cd->pend && !cd->paused && RdcuCdAudioBusy(cd)) st |= ST_BUSY;
        setst(pkt, st);
        return 0;
    }
    case 12:                    /* IOCTL output */
        setst(pkt, (u16)ioctl_out(cd, pkt));
        return 0;
    case 7:                     /* input flush */
    case 11:                    /* output flush */
    case 13:                    /* device open */
    case 14:                    /* device close */
    case 130:                   /* read long prefetch */
        setst(pkt, ST_DONE);
        return 0;
    case 131:                   /* seek */
        CD_UNIT(cd)->head = pkt[13] == 1 ? RdcuCdMsfToLba(*(u32 *)(pkt + 20)) : *(u32 *)(pkt + 20);
        setst(pkt, ST_DONE);
        return 0;
    case 128:                   /* read long */
        setst(pkt, (u16)read_long(cd, pkt));
        return 0;
    case 132:                   /* play audio */
    {
        u32 st = *(u32 *)(pkt + 14), n = *(u32 *)(pkt + 18);
        if (pkt[13] == 1) st = RdcuCdMsfToLba(st);
        if (pkt[13] > 1) {
            setst(pkt, ST_ERR | ST_DONE | E_BADCMD);
            return 0;
        }
        if (cd_ready(cd, 0)) {
            setst(pkt, ST_ERR | ST_DONE | (cd->changed ? E_BADCHG : E_NOTREADY));
            return 0;
        }
        if (!n) {               /* nothing to play: only the position */
            CD_UNIT(cd)->head = st;
            setst(pkt, ST_DONE);
            return 0;
        }
        if (st + n > cd->blocks) n = st < cd->blocks ? cd->blocks - st : 0;
        if (RdcuCdPlay(cd, st, n)) {
            setst(pkt, ST_ERR | ST_DONE | sense_error(cd));
            return 0;
        }
        CD_UNIT(cd)->head = st;
        setst(pkt, ST_DONE | ST_BUSY);
        return 0;
    }
    case 133:                   /* stop audio: pause it, a second stop ends the play */
        if (cd->paused || !RdcuCdAudioBusy(cd)) {
            RdcuCdStopPlay(cd);     /* the play state cleared by the core (record 0011, R3) */
        } else {
            RdcuCdPauseResume(cd, 0);
        }
        setst(pkt, ST_DONE);
        return 0;
    case 136:                   /* resume audio */
        if (!cd->paused) {
            setst(pkt, ST_ERR | ST_DONE | E_GENERAL);
            return 0;
        }
        RdcuCdPauseResume(cd, 1);
        setst(pkt, ST_DONE | ST_BUSY);
        return 0;
    }
    /* the write commands are not supported */
    setst(pkt, ST_ERR | ST_DONE | E_BADCMD);
    return 0;
}
