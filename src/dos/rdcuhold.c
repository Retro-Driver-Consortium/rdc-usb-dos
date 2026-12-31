/* rdcuhold.c - RDCUCORE.BIN: the disks held across an APM suspend or standby
   the driver stops the controllers for (design record 0002, section 4.42; issue
   0016).

   Written new in rdc-usb-dos; not from WINUSB. Compiled as part of rdcustor.c,
   which includes it before rdcubm.c, whose slots' watch asks hold_slot of each
   registered disk; and with rdcubm.c by tests/dos-host/holdmodel.c, which gives
   both the storage core's slots, the disks' sectors, the clock, crc32, kprintf
   and the stop's bound. What it reads of rdcustor.c: struct sdisk and sd[],
   stor_on, cb, bounce (blk.c's), blk_read_abs, crc32, kprintf.

   The stop before a suspend detaches every device (rdcuusb.c, apm_stop), and
   the disks would go with them: each unit then holds no disk, the drive letter
   is hidden from DOS at the next tick (cds_sync), a request is answered "not
   ready", and the disk found again after the start is a disk that came, whose
   first write is refused and the next dropped (section 4.11). A file DOS was
   writing across the suspend was lost so (issue 0016). Here, at the stop of a
   suspend (RDCU_TA_STOPAPM), each disk that is present, not lost and serving no
   BIOS disk is held: its sector 0 and the first sector of each of its units are
   read, their CRC-32 kept with the disk, and the disk stays registered, its units
   present and not marked changed. Once its slot shows a ready medium again, the
   disk is served as before when that medium is the same device and unit (the
   storage core's identity and LUN), of the same size, block size and write
   protection, and those sectors read again give the same CRC-32; any other
   medium, or the bound passed, and the disk goes as it would have gone at the
   stop, the slots' watch taking it out and putting in what is there. While a
   disk is held, a DOS request waits, taken and not served (rdcustor.c,
   rdcu_stor_serve): the shell's back-to-back calls run the worker meanwhile, so
   that the start and the devices' arrival are made inside the request. The
   bound, HOLD_MS, runs from the later of the start's end and the arrival of the
   request that waits, so that a request is held at most that long, and a start
   the worker could not make while DOS was busy elsewhere does not use it up.

   Only the stop of a suspend or standby holds: a stop for Windows' start in 386
   enhanced mode (section 4.16) or for a resume event this driver did not see
   (RDCU_TA_STOP, RDCU_TA_STOPNH) ends every hold first, since Windows may write
   the disk through its own driver, and after a suspend not seen the medium read
   now tells nothing of the one before it. A disk that serves a BIOS disk is not
   held: it is away after any loss (the maintainers' answer to question 407,
   design record 0015). Work context: the reads park. */

#define HOLD_MS     5000        /* the bound of a hold, from the start's end or a waiting request */

static struct {
    u32 n;                      /* disks held now */
    u32 started;                /* the start after the stop has been made: the bound runs */
    u32 t;                      /* the bound's start, OsTimeMs */
    u32 waiting;                /* a DOS request is waiting: said once */
    u32 held, back, gone, waits;    /* the figures */
} hold;

static u64 slot_sectors(const SCSI_SLOT_INFO *si);      /* rdcubm.c */

/* sector 0 and the first sector of each unit of the disk, their CRC-32 in turn;
   -1 a sector not read */
static int hold_crc(struct sdisk *s, u32 *out)
{
    u8 *buf = bounce + BOUNCE_SIZE;     /* blk.c's 8 KB past its bounce: free while no request runs */
    u32 c, k;
    if (blk_read_abs(&s->b, 0, 1, buf)) return -1;
    c = crc32(0, buf, 512);
    for (k = 0; k < cb->nunits; k++) {
        struct winunit *u = &cb->units[k];
        if (u->disk != s->b.index || !(u->state & US_PRESENT)) continue;
        if (blk_read_abs(&s->b, u->lba | rdcu_shl64(u->lba_hi, 32), 1, buf)) return -1;
        c = crc32(c, buf, 512);
    }
    *out = c;
    return 0;
}

/* every hold ended: the disks go at the slots' watch, as at the stop, even where
   the slot shows the same medium generation again */
static void hold_release(const char *why)
{
    u32 i;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        if (!sd[i].held) continue;
        sd[i].held = 0;
        sd[i].hgone = 1;                /* the slots' watch takes it out, whatever the slot holds */
        hold.gone++;
        kprintf("slot %lu: no longer held: %s\n", i, why);
    }
    hold.n = 0;
    hold.started = 0;
    hold.waiting = 0;
}

/* 1 when the bound has passed: every hold then ended */
static int hold_over(void)
{
    if (hold.n == 0 || !hold.started || OsTimeMs() - hold.t < HOLD_MS) return 0;
    hold_release("its medium not back within the bound of 5,000 ms");
    return 1;
}

/* apm_stop: the stop of a suspend, after the disks' flush and before the devices
   are detached, the controllers still running. A disk held already, whose slot is
   empty, stays held with what was read before */
void rdcu_stor_hold(void)
{
    u32 i, c;
    if (!stor_on) return;
    hold.started = 0;
    hold.waiting = 0;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        struct sdisk *s = &sd[i];
        if (!s->reg || s->held || s->lost || !s->b.present) continue;
        if (s->bios >= 0) {
            kprintf("slot %lu: not held across the suspend: it serves BIOS disk %02xh\n", i, 0x80 + s->bios);
            continue;
        }
        if (rdcu_stop_fenced()) {
            kprintf("slot %lu: not held across the suspend: the stop's bound has passed\n", i);
            continue;
        }
        if (hold_crc(s, &c)) {
            kprintf("slot %lu: not held across the suspend: its sectors were not read\n", i);
            continue;
        }
        s->held = 1;
        s->hcrc = c;
        hold.n++;
        hold.held++;
        kprintf("slot %lu: held across the suspend, its sectors' CRC-32 %08lx\n", i, c);
    }
}

/* apm_stop: a stop that is not a suspend's ends every hold */
void rdcu_stor_hold_end(const char *why)
{
    if (hold.n) hold_release(why);
}

/* apm_start's end: the bound runs from here */
void rdcu_stor_hold_started(void)
{
    if (hold.n == 0) return;
    hold.started = 1;
    hold.t = OsTimeMs();
}

/* rdcu_stor_take: a DOS request taken; where it is to wait, its bound runs from now */
static void hold_arrival(void)
{
    if (hold.n && hold.started && !hold.waiting) hold.t = OsTimeMs();
}

void rdcu_stor_watch(void);     /* rdcubm.c */

/* rdcu_stor_serve: 1 while the DOS request is to wait. At the bound every hold ends,
   and the slots' watch takes the disks out before the request is served, so that it is
   answered as before this section (the unit holding no disk) */
static int hold_wait(void)
{
    u32 i;
    if (hold.n) hold_over();
    if (hold.n == 0) {
        for (i = 0; i < SCSI_MAX_SLOTS; i++)
            if (sd[i].hgone) break;
        if (i < SCSI_MAX_SLOTS) rdcu_stor_watch();      /* a hold ended: the disk out first */
        hold.waiting = 0;
        return 0;
    }
    if (!hold.waiting) {
        hold.waiting = 1;
        hold.waits++;
        kprintf("a request waits for %lu disk(s) held across the suspend\n", hold.n);
    }
    return 1;
}

/* rdcuusb.c: a disk held, or a hold ended that the slots' watch has still to act on */
u32 rdcu_stor_held(void)
{
    u32 i, n = hold.n;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) n += sd[i].hgone;
    return n;
}

/* the disk's hold ended: its generation made other than the slot's, so that the
   slots' watch takes it out at once, whatever the slot holds; not for a disk its own
   command found lost, which the watch takes out by its own rule (record 0015) */
static int hold_out(struct sdisk *s, const SCSI_SLOT_INFO *si)
{
    s->hgone = 0;
    if (!s->lost) s->gen = si->MediaGen + 1;
    return 0;
}

/* one held disk's hold ended here */
static int hold_gone(struct sdisk *s, const SCSI_SLOT_INFO *si, const char *why)
{
    s->held = 0;
    hold.n--;
    if (hold.n == 0) hold.waiting = 0;
    hold.gone++;
    kprintf("slot %d: no longer held: %s\n", s->slot, why);
    return hold_out(s, si);
}

/* the slots' watch (rdcubm.c), for each registered disk: 1 the disk is held still,
   or is served again, and the watch passes over it; 0 the watch goes on with it as
   before, the disk taken out where its hold has ended. The sectors' reads on its
   return are commands of their own, each with the storage core's timeout: the bound
   is asked again after them, so that a disk they outlast it with is taken out */
static int hold_slot(struct sdisk *s, const SCSI_SLOT_INFO *si)
{
    u32 c;
    if (s->hgone) return hold_out(s, si);
    if (!s->held) return 0;
    if (hold_over()) return hold_out(s, si);
    if (!si->Present || si->DeviceType != 0 || !si->MediaReady || si->LastLba == 0) return 1;
    if (si->Identity != s->b.key || si->Lun != s->b.key2 || slot_sectors(si) != s->b.sectors ||
        si->BlockSize != s->b.ssize || si->WriteProtect != s->b.wprot)
        return hold_gone(s, si, "another medium, or another size");
    s->gen = si->MediaGen;              /* the disk's commands go to the medium now there */
    s->used = 0;                        /* its first command may meet the new medium's unit attention */
    if (hold_crc(s, &c) || c != s->hcrc) return hold_gone(s, si, "its sectors are not those read at the stop");
    if (hold_over()) return hold_out(s, si);    /* the bound passed during the reads: every hold ended */
    s->held = 0;
    hold.n--;
    if (hold.n == 0) hold.waiting = 0;
    s->b.owner = (u16)(si->DevIndex != 0xFF ? si->DevIndex + 1 : 0);   /* its id in RDCU_FN_USBTREE, as registered */
    hold.back++;
    kprintf("slot %d: the disk held across the suspend is back: served as before\n", s->slot);
    return 1;
}

static void hold_figures(const char *when)
{
    UsbLog(LOG_INFO, "dos: figures %s: storage: disks held across a suspend %u, back %u, gone %u; requests "
           "that waited %u\n", when, hold.held, hold.back, hold.gone, hold.waits);
}
