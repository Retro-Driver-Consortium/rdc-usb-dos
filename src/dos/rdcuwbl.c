/* rdcuwbl.c - RDCUCORE.BIN: the rules of the DOS side of the link to the Windows
   9x boot VxD (design record 0051, section 6, with the quiesce of its section 5.1
   as section 6 restricts it), apart from what they act on: the boot group chosen
   and checked, the link block filled, the quiesce's steps in their order, and the
   take-back's rule for each function.

   Written new in rdc-usb-dos; not from WINUSB. Compiled as part of rdcuwbc.c
   (rdcuusbc.c includes it), which gives it the controllers, the disks and the
   steps; and by tests/dos-host/wbmodel.c, which gives it fakes of them. It reads
   only what it is given: u8 and u32 (rdcucpu.h) and the link block's C text
   (src/include/rdcubhl.h) are the includer's. */

#define WBL_FUNCS       8u      /* RDCU_MSBV_DOSCLAIM_FUNCS */
#define WBL_DISKS       8u      /* RDCU_MSBV_DOSCLAIM_DISKS */
#define WBL_FW          56u     /* RDCU_MSBV_DOSCLAIM_FWBYTES */
#define WBL_CRC_MAX     4u      /* the sectors a match reads (record 0002, section 4.5) */

/* the plan's answers */
#define WBL_READY       0u
#define WBL_NONE        1u      /* no BIOS disk 80h served, or one on a controller not running */
#define WBL_LIMIT       2u      /* more than 8 functions or 8 disks, or a path deeper than 8 */

/* the quiesce's answers */
#define WBL_Q_OK        0u
#define WBL_Q_BOUND     1u      /* past its bound, or given up by the shell */
#define WBL_Q_LIVE      2u      /* a function of the group still delivered by its interrupt */
#define WBL_Q_DISK      3u      /* a served disk's sectors not read */
#define WBL_Q_RECORD    4u      /* a running function's firmware record not given */

/* the take-back's rule for a function */
#define WBL_KEEP        0u      /* still DOS's, running as the quiesce left it: nothing started twice */
#define WBL_OFF         1u      /* left off, a line says so */
#define WBL_START       2u      /* started afresh by the owed start */

/* a controller as the image has it */
struct wbl_hc {
    u32 bdf;                    /* bus << 8 | device << 3 | function */
    u32 kind;                   /* RDCU_MSBV_KIND_* */
    u32 running;                /* started now */
    u32 vendor, product;
};

/* a BIOS disk the image serves, as the storage side and the device layer give it */
struct wbl_disk {
    u32 bios;                   /* 80h + k */
    u32 hc;                     /* its controller's index in the wbl_hc table */
    u32 lun;
    u8 path[8];                 /* root port, then each hub port; 0 ends */
    u32 depth;                  /* the path's length: more than 8 is refused */
    u32 sectors_lo, sectors_hi; /* the device's blocks */
    u32 bps;                    /* bytes in a block */
    u32 cyl, heads, spt;        /* INT 13h 08h's and 48h's CHS */
    u32 identity;               /* the storage core's identity */
    u32 nmatch;                 /* the sectors its match read, 1 to 4 */
};

/* the boot group and the disks, as the plan chose them */
struct wbl_plan {
    u32 nf, f[WBL_FUNCS];       /* the group's functions, indices in the wbl_hc table, in its order */
    u32 nd;
    struct wbl_disk d[WBL_DISKS];
    u32 dfunc[WBL_DISKS];       /* each disk's function, an index in f */
};

/* what the quiesce reads in work context for the block */
struct wbl_got {
    u32 fw_ok[WBL_FUNCS];
    u8 fw[WBL_FUNCS][WBL_FW];
    u32 crc[WBL_DISKS];
    u32 ncrc[WBL_DISKS];
};

/* the group of a controller: an EHCI and its companions are the functions of one
   PCI device (record 0051, sections 5.3 and 6; question 1304 (b)) */
static u32 wbl_group(u32 bdf)
{
    return (bdf >> 3) + 1;
}

/* Chooses the boot group: the controllers of every served BIOS disk with the other
   functions of their PCI devices. A disk on a controller not running, or no disk
   80h, is no group; the counts and a path past 8 are the record's limits, on which
   the refusal stands (section 6.1). Nothing is written but *p. */
static u32 wbl_plan(const struct wbl_hc *hc, u32 nhc, const struct wbl_disk *d, u32 nd, struct wbl_plan *p)
{
    u32 i, j, k, boot = 0;
    p->nf = 0;
    p->nd = 0;
    if (nd == 0) return WBL_NONE;
    if (nd > WBL_DISKS) return WBL_LIMIT;
    for (k = 0; k < nd; k++) {
        if (d[k].hc >= nhc || !hc[d[k].hc].running) return WBL_NONE;
        if (d[k].bios == 0x80) boot++;
        if (d[k].depth == 0 || d[k].depth > 8) return WBL_LIMIT;
        if (d[k].nmatch == 0 || d[k].nmatch > WBL_CRC_MAX) return WBL_NONE;
    }
    if (boot != 1) return WBL_NONE;
    for (i = 0; i < nhc; i++) {
        for (k = 0; k < nd; k++)
            if (wbl_group(hc[d[k].hc].bdf) == wbl_group(hc[i].bdf)) break;
        if (k == nd) continue;
        if (p->nf == WBL_FUNCS) return WBL_LIMIT;
        p->f[p->nf++] = i;
    }
    for (k = 0; k < nd; k++) {
        p->d[k] = d[k];
        for (j = 0; j < p->nf && p->f[j] != d[k].hc; j++)
            ;
        p->dfunc[k] = j;
    }
    p->nd = nd;
    return WBL_READY;
}

/* the steps the quiesce is made of, the host's (rdcuwbc.c) or a model's */
struct wbl_qops {
    void (*drain)(void);                /* the requests in flight ended, transfers of the interface stopped */
    void (*flush)(void);                /* every disk's cache (record 0002, section 4.28) */
    void (*units_off)(void);            /* the DOS units given no disk, none given one until the take-back */
    void (*quiet)(void);                /* the lines of interrupt delivery held */
    void (*stop_others)(const struct wbl_plan *p);  /* the controllers outside the group: the existing stop */
    void (*to_poll)(void);              /* the lines let go: delivery moved to polling by the core's call */
    int (*polled)(u32 hc);              /* 1 where the controller is polled now; moves one still live */
    int (*record)(u32 hc, u8 *out);     /* RdcuCtlBiosRecord's bytes; 0 where it gave none, or none that holds */
    int (*crc)(const struct wbl_disk *d, u32 *crc);     /* the matched sectors' CRC-32; 0 not read */
    int (*late)(void);                  /* 1 past the bound, or given up */
};

/* The quiesce of section 5.1 as section 6 has it, in its order: admission is closed
   before this is called (the shell's boot gate); the requests drained, the caches
   flushed, the units emptied; then the delivery moved to polling and the other
   controllers stopped, as the stop holds the lines around its order; the group's
   polling, and each running function's firmware record, without which the VxD could give
   no controller back, are the condition for the offer. What the block needs from the image is
   read last, while the group still runs. Each step is asked after the bound: a late
   quiesce ends there, and the shell makes the existing stop. */
static u32 wbl_quiesce(const struct wbl_qops *o, const struct wbl_plan *p, const struct wbl_hc *hc,
                       struct wbl_got *g)
{
    u32 i;
    o->drain();
    if (o->late()) return WBL_Q_BOUND;
    o->flush();
    if (o->late()) return WBL_Q_BOUND;
    o->units_off();
    o->quiet();
    o->stop_others(p);
    o->to_poll();
    if (o->late()) return WBL_Q_BOUND;
    for (i = 0; i < p->nf; i++)
        if (!o->polled(p->f[i])) return WBL_Q_LIVE;
    for (i = 0; i < p->nf; i++) {
        g->fw_ok[i] = (u32)o->record(p->f[i], g->fw[i]);
        if (!g->fw_ok[i] && hc[p->f[i]].running) return WBL_Q_RECORD;
    }
    for (i = 0; i < p->nd; i++) {
        g->ncrc[i] = p->d[i].nmatch;
        if (!o->crc(&p->d[i], &g->crc[i])) return WBL_Q_DISK;
        if (o->late()) return WBL_Q_BOUND;
    }
    return WBL_Q_OK;
}

static void wbl_zero(void *v, u32 n)
{
    u8 *b = (u8 *)v;
    while (n--) *b++ = 0;
}

/* Fills the block's body (section 6.1) from the plan and what the quiesce read; the
   header's signature, version and size are the shell's, and so are the state and
   the session, which it writes once this has returned. 0 where the block is not
   the shell's (its signature, version or size). */
static int wbl_fill(RDCU_MSBV_DOSCLAIM *b, const struct wbl_plan *p, const struct wbl_hc *hc,
                    const struct wbl_got *g, u32 contract)
{
    u32 i, k;
    if (b->Signature != RDCU_MSBV_DOSCLAIM_SIGNATURE || b->Version != RDCU_MSBV_VERSION3 ||
        b->Size != sizeof(RDCU_MSBV_DOSCLAIM))
        return 0;
    wbl_zero(&b->Generation, sizeof(*b) - 20);
    b->Contract = contract;
    b->FuncCount = p->nf;
    b->DiskCount = p->nd;
    for (i = 0; i < p->nf; i++) {
        const struct wbl_hc *h = &hc[p->f[i]];
        RDCU_MSBV_DOSFUNC *f = &b->Funcs[i];
        u32 j;
        f->Id.Bus = (UCHAR)(h->bdf >> 8);
        f->Id.Device = (UCHAR)((h->bdf >> 3) & 31);
        f->Id.Function = (UCHAR)(h->bdf & 7);
        f->Id.Vendor = (USHORT)h->vendor;
        f->Id.Product = (USHORT)h->product;
        f->Kind = h->kind;
        f->Group = wbl_group(h->bdf);
        f->State = h->running ? RDCU_MSBV_DOSCTL_RUNNING : RDCU_MSBV_DOSCTL_HALTED;
        if (g->fw_ok[i]) {
            f->Flags |= RDCU_MSBV_DOSF_FIRMWARE;
            for (j = 0; j < WBL_FW; j++) f->Firmware[j] = g->fw[i][j];
        }
        for (k = 0; k < p->nd; k++)
            if (p->dfunc[k] == i) f->Flags |= RDCU_MSBV_DOSF_BOOTPATH;
        if (h->kind == RDCU_MSBV_KIND_UHCI || h->kind == RDCU_MSBV_KIND_OHCI)
            for (j = 0; j < p->nf; j++)
                if (hc[p->f[j]].kind == RDCU_MSBV_KIND_EHCI && wbl_group(hc[p->f[j]].bdf) == f->Group)
                    f->Flags |= RDCU_MSBV_DOSF_COMPANION;
    }
    for (k = 0; k < p->nd; k++) {
        const struct wbl_disk *d = &p->d[k];
        RDCU_MSBV_DOSDISK *o = &b->Disks[k];
        o->Bios = d->bios;
        o->Func = p->dfunc[k];
        o->Flags = d->bios == 0x80 ? RDCU_MSBV_DOSD_BOOT : 0;
        o->Lun = d->lun;
        for (i = 0; i < 8; i++) o->Path[i] = i < d->depth ? d->path[i] : 0;
        o->SectorsLow = d->sectors_lo;
        o->SectorsHigh = d->sectors_hi;
        o->BytesPerSector = d->bps;
        o->Cylinders = d->cyl;
        o->Heads = d->heads;
        o->SectorsPerTrack = d->spt;
        o->Identity = d->identity;
        o->MatchCrc = g->crc[k];
        o->MatchSectors = g->ncrc[k];
    }
    return 1;
}

/* What the block tells of the function at index i after Windows, against what DOS
   wrote: offered, which only the block as DOS left it says (its header, its session, no
   generation, the function's identity DOS's own); anything else is taken, and the
   function is read. */
static u32 wbl_state_of(const RDCU_MSBV_DOSCLAIM *b, u32 session, u32 i, const struct wbl_hc *h)
{
    const RDCU_MSBV_DOSFUNC *f = &b->Funcs[i];
    if (b->Signature != RDCU_MSBV_DOSCLAIM_SIGNATURE || b->Version != RDCU_MSBV_VERSION3 ||
        b->Size != sizeof(RDCU_MSBV_DOSCLAIM) || b->Session != session || i >= b->FuncCount ||
        b->FuncCount > WBL_FUNCS || f->Id.Bus != (UCHAR)(h->bdf >> 8) ||
        f->Id.Device != (UCHAR)((h->bdf >> 3) & 31) || f->Id.Function != (UCHAR)(h->bdf & 7))
        return RDCU_MSBV_DOS_TAKEN;
    if (b->State == RDCU_MSBV_DOS_OFFERED && b->Generation == 0) return RDCU_MSBV_DOS_OFFERED;
    return RDCU_MSBV_DOS_TAKEN;
}

/* The take-back's rule for one function (section 6): a group the VxD never took is
   running as the quiesce left it and is kept. A group it took is started afresh by the
   owed start only where every function of its PCI device reads free (wbl_free): the VxD
   gives no answer of its own, so the registers are the only proof that it does not
   drive the controller any more. Else the function is left off. */
static u32 wbl_rule(u32 state, u32 group_free)
{
    if (state == RDCU_MSBV_DOS_OFFERED) return WBL_KEEP;
    return group_free ? WBL_START : WBL_OFF;
}

/* 1 where the registers prove that no driver runs the controller (section 6): it is
   halted, or it is the firmware's again, which the owed start takes it from as at the
   first start. Whatever proves neither, a register that reads all ones or a controller
   with no semaphore to tell an owner by, is not free.
     xHCI   USBSTS.HCHalted (xHCI 1.2, section 5.4.2, bit 0), or in USBLEGSUP the BIOS
            semaphore set and the OS one clear (section 7.1.1, bits 16 and 24)
     EHCI   USBSTS.HCHalted (EHCI 1.0, section 2.3.2, bit 12), or USBLEGSUP the same way
            (section 2.1.7)
     UHCI   USBCMD.Run/Stop clear and USBSTS.HCHalted set (UHCI 1.1, sections 2.1.1 and
            2.1.2, bits 0 and 5; status holds USBSTS above USBCMD), or in LEGSUP the SMI
            on USB interrupts enabled (section 5.2.1, bit 4), which the core's take-over clears
     OHCI   any state but operational (OHCI 1.0a, section 7.1.2, HCFS, bits 7 and 6), or
            InterruptRouting set (bit 8): its interrupts are the firmware's SMI */
static u32 wbl_free(u32 kind, u32 status, u32 leg)
{
    u32 bios = leg != 0xFFFFFFFFUL && (leg & 0x01010000UL) == 0x00010000UL;
    if (status == 0xFFFFFFFFUL) return 0;
    switch (kind) {
    case RDCU_MSBV_KIND_XHCI:
        return (status & 1u) != 0 || bios;
    case RDCU_MSBV_KIND_EHCI:
        return (status & 0x1000u) != 0 || bios;
    case RDCU_MSBV_KIND_UHCI:
        return (status & 0x00200001UL) == 0x00200000UL || ((leg & 0xFFFFu) != 0xFFFFu && (leg & 0x10u) != 0);
    case RDCU_MSBV_KIND_OHCI:
        return (status & 0xC0u) != 0x80u || (status & 0x100u) != 0;
    }
    return 0;
}

/* the steps the take-back is made of */
struct wbl_bops {
    u32 (*read)(u32 hc);                /* wbl_free of the controller as read now */
    void (*off)(u32 hc);                /* left off for the run, its devices gone, no register of it touched */
    void (*stop)(u32 hc);               /* the existing stop of the function, before its fresh start */
    void (*refind)(const struct wbl_disk *d);         /* the disk found again by identity */
    void (*units_on)(void);             /* the DOS units given their disks again */
    void (*start)(void);                /* the owed start: every controller stopped started afresh */
};

/* The take-back after Windows (section 6): each function of the group by its rule,
   the disks behind a function started afresh to be found again by identity, then
   the units and the owed start, which also starts the controllers the quiesce
   stopped and starts nothing kept. The rules' answers are written to rule. */
static void wbl_back(const struct wbl_bops *o, const RDCU_MSBV_DOSCLAIM *b, u32 session,
                     const struct wbl_plan *p, const struct wbl_hc *hc, u32 *rule)
{
    u32 i, j, k, state[WBL_FUNCS], ok[WBL_FUNCS], all;
    for (i = 0; i < p->nf; i++) {
        state[i] = wbl_state_of(b, session, i, &hc[p->f[i]]);
        ok[i] = state[i] == RDCU_MSBV_DOS_OFFERED || o->read(p->f[i]);
    }
    for (i = 0; i < p->nf; i++) {
        all = 1;
        for (j = 0; j < p->nf; j++)
            if (!ok[j] && wbl_group(hc[p->f[j]].bdf) == wbl_group(hc[p->f[i]].bdf)) all = 0;
        rule[i] = wbl_rule(state[i], all);
    }
    for (i = 0; i < p->nf; i++) {
        if (rule[i] == WBL_OFF) o->off(p->f[i]);
        if (rule[i] != WBL_START) continue;
        for (k = 0; k < p->nd; k++)
            if (p->dfunc[k] == i) o->refind(&p->d[k]);
        o->stop(p->f[i]);
    }
    o->units_on();
    o->start();
}
