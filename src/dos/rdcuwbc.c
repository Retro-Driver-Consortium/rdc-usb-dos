/* rdcuwbc.c - RDCUCORE.BIN: the controllers' side of the link to the Windows 9x
   boot VxD (design record 0051, section 6, with the quiesce of its section 5.1):
   the timer entry's calls RDCU_TA_WB_PLAN, _QUIESCE, _FILL and _BACK, and the
   worker's quiesce and take-back on the rules of rdcuwbl.c.

   Written new in rdc-usb-dos; not from WINUSB. Compiled as part of rdcuusbc.c,
   which includes it before its worker body: it reads that file's worker, stop
   and interrupt state (k4, rdcu_irq, contain_new_masks,
   report_owed_masks, regs_all, hand_block) and the storage side's calls of
   rdcuwbs.c. The shell's half is src/dos/rdcuwbsh.inc. */

#include "rdcubhl.h"
#include "rdcuwbl.c"

#define WB_QUIESCE_MS   3000u   /* the quiesce's bound, the stop's (section 5.1) */

typedef char wb_fw_size[sizeof(RDCU_BIOS_RECORD) == WBL_FW ? 1 : -1];

static struct {
    u32 nhc;
    struct wbl_hc hc[RDCU_HCC_MAX];
    struct wbl_plan plan;       /* the group the last plan chose */
    struct wbl_got got;         /* what the quiesce read for the block */
    u32 planned;                /* plan holds a group */
    u32 req, t0, given_up;      /* the quiesce asked, when, the shell's bound passed */
    u32 quiet, failed;          /* its answer: made (until the take-back: the worker serves INT 13h alone), or not */
    u32 polled;                 /* its delivery steps were made */
    u32 offered;                /* the block filled: the group is offered */
    u32 session;                /* the block's session at the fill */
    u32 block_lin;              /* the block, from the fill */
    u32 back_req, back_done;
    u32 rule[WBL_FUNCS];
} wb;

/* the controllers as rdcuwbl.c reads them */
static void wb_table(void)
{
    u32 i;
    wb.nhc = rdcu_hcc_n < RDCU_HCC_MAX ? rdcu_hcc_n : RDCU_HCC_MAX;
    for (i = 0; i < wb.nhc; i++) {
        const struct RdcuHost *h = &rdcu_hcc[i];
        wb.hc[i].bdf = h->bdf;
        wb.hc[i].kind = h->type + RDCU_MSBV_KIND_UHCI;     /* HCC_UHCI to HCC_XHCI are 0 to 3 */
        wb.hc[i].running = h->state == HCC_STARTED && !h->off && !h->vacant && !h->retired;
        wb.hc[i].vendor = h->id.Vendor;
        wb.hc[i].product = h->id.Device;
    }
}

/* a device's ports from the root down: its depth, more than 8 where the walk goes on */
static u32 wb_path(RDCU_DEV *d, u8 *path)
{
    u8 rev[9];
    u32 n = 0, i;
    RDCU_DEV_INFO di;
    while (d != RDCU_NULL) {
        if (n == 9 || RdcuDevInfo(d, &di) != RDCU_OK) return 9;
        rev[n++] = (u8)di.Port;
        d = di.Parent;
    }
    for (i = 0; i < n && i < 8; i++) path[i] = rev[n - 1 - i];
    return n;
}

/* RDCU_TA_WB_PLAN, in the timer entry: the boot group chosen and checked, nothing
   touched (section 6.1's limits, and section 9: a boot from RDCUBOOT.BIN keeps the
   refusal) */
static u32 wb_plan(void)
{
    struct wbl_disk d[WBL_DISKS];
    u32 k, nd = 0;
    wb.planned = 0;
    if (refused || usb_none || !booted || uprm.mode != RDCU_MODE_DOS) return RDCU_TR_WB_NONE;
    if (hand_block() != NULL) return RDCU_TR_WB_LOADER;
    wb_table();
    for (k = 0; k < WBL_DISKS; k++) {
        struct rdcu_wb_bdisk b;
        u32 i;
        struct wbl_disk *o = &d[nd];
        if (!rdcu_wb_disk(k, &b)) continue;
        o->bios = 0x80 + k;
        o->hc = wb.nhc;
        if (b.dev != 0 && b.dev <= RDCU_HCC_DEVS && rdcu_hcc_devs[b.dev - 1].dev != RDCU_NULL)
            for (i = 0; i < wb.nhc; i++)
                if (rdcu_hcc_devs[b.dev - 1].host == &rdcu_hcc[i]) o->hc = i;
        o->depth = o->hc < wb.nhc ? wb_path(rdcu_hcc_devs[b.dev - 1].dev, o->path) : 0;
        o->lun = b.lun;
        o->identity = b.identity;
        o->sectors_lo = b.sectors_lo;
        o->sectors_hi = b.sectors_hi;
        o->bps = b.bps;
        o->cyl = b.cyl;
        o->heads = b.heads;
        o->spt = b.spt;
        o->nmatch = b.nmatch;
        nd++;
    }
    switch (wbl_plan(wb.hc, wb.nhc, d, nd, &wb.plan)) {
    case WBL_READY:
        wb.planned = 1;
        return RDCU_TR_WB_READY;
    case WBL_LIMIT:
        return RDCU_TR_WB_LIMIT;
    }
    return RDCU_TR_WB_NONE;
}

/* ---- the quiesce's steps (section 5.1), in work context ---- */
static void wbq_drain(void)
{
#ifdef RDCU_DOS_AUDIO
    rdcu_audio_quiesce();
    rdcu_audio_unbind();
#endif
    rdcu_hcc_xfer_stop();
}
static void wbq_flush(void) { rdcu_stor_flush("before the boot group is offered to Windows"); }
static void wbq_units_off(void) { rdcu_wb_units_off(); }
static void wbq_quiet(void) { rdcu_irq_quiet(&rdcu_irq, &k4); }
static void wbq_stop_others(const struct wbl_plan *p) { rdcu_hcc_stop_but(p->f, p->nf); rdcu_stopped_hand_over(); }
static void wbq_to_poll(void)
{
    rdcu_irq_letgo(&rdcu_irq, &k4);
    rdcu_irq_stopped(&rdcu_irq, &k4, !rdcu_hcc_kept() && !rdcu_hcc_fenced);
    contain_new_masks();
    report_owed_masks();
    wb.polled = 1;
    /* the controllers stopped are handed back as the stop's are (record 0002, section 4.35) */
    if (!rdcu_hcc_mask_pending()) rdcu_hcc_bios_all();
}
static int wbq_polled(u32 i)
{
    struct RdcuHost *h = &rdcu_hcc[i];
    if (h->state != HCC_STARTED) return 1;  /* a companion not started: not delivered at all */
    if (h->live) (void)rdcu_hcc_irq_off(i);   /* RdcuCtlDelivery to RDCU_IRQ_NONE, the core's call */
    return !h->live && !h->mask_owed;
}
static int wbq_record(u32 i, u8 *out)
{
    RDCU_BIOS_RECORD r;
    u32 j;
    if (rdcu_hcc[i].ctl == RDCU_NULL || RdcuCtlBiosRecord(rdcu_hcc[i].ctl, &r) != RDCU_OK) return 0;
    if (r.Size != sizeof(r) || r.Id.Vendor != rdcu_hcc[i].id.Vendor || r.Id.Device != rdcu_hcc[i].id.Device) return 0;
    for (j = 0; j < WBL_FW; j++) out[j] = ((const u8 *)&r)[j];
    return 1;
}
static int wbq_crc(const struct wbl_disk *d, u32 *crc) { return rdcu_wb_disk_crc(d->bios - 0x80, d->nmatch, crc); }
static int wbq_late(void) { return wb.given_up || rdcu_ms() - wb.t0 >= WB_QUIESCE_MS; }

static const struct wbl_qops wb_qops = {
    wbq_drain, wbq_flush, wbq_units_off, wbq_quiet, wbq_stop_others, wbq_to_poll, wbq_polled, wbq_record,
    wbq_crc, wbq_late
};

static void wb_quiesce(void)
{
    static const char *const why[] = { "", "its bound passed", "a controller of the group still delivered by "
                                       "its interrupt", "a served disk's sectors not read",
                                       "a controller's firmware record not given" };
    u32 r, t = rdcu_ms();
    hp_veto_stops();                    /* a button stop queued is refused, as by a suspend */
    wb.req = 0;
    r = wbl_quiesce(&wb_qops, &wb.plan, wb.hc, &wb.got);
    if (r == WBL_Q_OK && !wb.given_up) {
        wb.quiet = 1;
        rdcu_log("dos: winboot: the boot group quiesced for the Windows 9x boot VxD in ");
        rdcu_logu(rdcu_ms() - t);
        rdcu_log(" ms: ");
        rdcu_logu(wb.plan.nf);
        rdcu_log(" function(s), ");
        rdcu_logu(wb.plan.nd);
        rdcu_log(" disk(s)\n");
        regs_all("after the quiesce");
        return;
    }
    wb.failed = 1;                      /* the shell's take-back follows (rdcuwbsh.inc) */
    rdcu_log("dos: winboot: the quiesce not made: ");
    rdcu_log(why[r < 5 && r != WBL_Q_OK ? r : WBL_Q_BOUND]);
    rdcu_log("; the controllers stay with DOS and Windows is refused\n");
}

/* RDCU_TA_WB_QUIESCE, with RDCU_TA_NEWSTOP on the first call the shell's loop makes
   (rdcuwbsh.inc, wb_run; rdcures.inc, apm_stop_body): RDCU_TR_STOPPED once the quiesce
   has ended, made or not (RDCU_TA_WB_FILL tells which), 0 meanwhile; past the bound,
   ended, and the worker stops at its next step */
static u32 wb_qcall(u32 first)
{
    if (first) {
        wb.quiet = wb.failed = wb.given_up = wb.offered = wb.polled = 0;
        if (!wb.planned) {
            wb.failed = 1;
            return RDCU_TR_STOPPED;
        }
        /* design record 0052, section 13, point 4: an NVMe controller is in no
           link block, so it is stopped by section 11's stop, as for a suspend,
           and the take-back starts it again */
        if (usb_inited && !usb_none) rdcu_nv_down(RDCU_TB_SUSPEND);
        wb.req = 1;
        wb.t0 = rdcu_ms();
        rdcu_work_wake = 1;
        rdcu_log("dos: winboot: the quiesce asked\n");
        return 0;
    }
    /* not answered, and so no block filled, while a stop has no outcome; each
       has its own bound, past which its controller is fenced. What the outcome is
       does not count: one not proven stopped is left off with its memory kept */
    if (!rdcu_nv_down_done()) return 0;
    /* nor before the worker has taken their disks out, so that the shell's
       cds_sync finds their letters' units empty */
    if (wb.quiet && !rdcu_nv_out()) {
        rdcu_work_wake = 1;
        return 0;
    }
    if (wb.quiet || wb.failed) return RDCU_TR_STOPPED;
    if (rdcu_ms() - wb.t0 >= WB_QUIESCE_MS) {
        wb.given_up = 1;
        return RDCU_TR_STOPPED;
    }
    return 0;
}

/* The block is the resident shell's, in conventional memory or an upper memory block:
   below 1 MB, at the linear address DOS sees it at, as the shell's request blocks are */
static u32 wb_fill(u32 lin)
{
    RDCU_MSBV_DOSCLAIM *b = (RDCU_MSBV_DOSCLAIM *)lin;
    if (!wb.quiet || wb.given_up || lin < 0x500UL || lin > 0x100000UL - sizeof(*b) ||
        !wbl_fill(b, &wb.plan, wb.hc, &wb.got, RDCU_CONTRACT_VERSION)) {
        wb.quiet = 0;                   /* the shell's take-back follows (rdcuwbsh.inc) */
        return RDCU_TR_WB_FAILED;
    }
    wb.session = b->Session;
    wb.block_lin = lin;
    wb.offered = 1;
    return RDCU_TR_WB_FILLED;
}

/* ---- the take-back's steps (section 6), in work context ---- */
static u32 wbb_read(u32 i)
{
    const struct RdcuHost *h = &rdcu_hcc[i];
    u32 status = 0xFFFFFFFFUL, leg = 0;
    if (h->bar == 0) return h->state != HCC_STARTED;    /* no register window: no driver runs it */
    if (h->type == HCC_UHCI) {
        u32 cmd = inw((u16)h->bar), sts = inw((u16)(h->bar + 2));
        if (cmd != 0xFFFF || sts != 0xFFFF) status = cmd | (sts << 16);
        leg = rdcu_pci_found(h->bdf, 0xC0) & 0xFFFF;
    } else if (h->type == HCC_OHCI) {
        volatile u32 *r = (volatile u32 *)plat_mmio(h->bar, 0x1000);
        if (r != NULL) status = r[1];  /* HcControl */
    } else if (h->type == HCC_EHCI) {
        volatile u32 *r = (volatile u32 *)plat_mmio(h->bar, 0x1000);
        u32 at, k;
        if (r != NULL) {
            status = ((volatile u32 *)((u32)r + (r[0] & 0xFF)))[1];
            for (k = 0, at = (r[2] >> 8) & 0xFF; at >= 0x40 && k < 48; k++) {
                u32 c = rdcu_pci_found(h->bdf, at & 0xFC);
                if ((c & 0xFF) == 1) {
                    leg = c;
                    break;
                }
                at = (c >> 8) & 0xFF;
            }
        }
    } else {
        volatile u8 *r = (volatile u8 *)plat_mmio(h->bar, 0x10000);
        u32 off, guard = 0;
        if (r != NULL) {
            status = ((volatile u32 *)(r + r[0]))[1];
            for (off = (*(volatile u32 *)(r + 0x10) >> 16) << 2; off != 0 && off < 0x10000 && guard++ < 64;) {
                u32 c = *(volatile u32 *)(r + off);
                if ((c & 0xFF) == 1) {
                    leg = c;
                    break;
                }
                if (((c >> 8) & 0xFF) == 0) break;
                off += ((c >> 8) & 0xFF) << 2;
            }
        }
    }
    return wbl_free(h->type + RDCU_MSBV_KIND_UHCI, status, leg);
}
/* from here the function is decided, and its core's calls are the step's own */
static void wbb_off(u32 i) { rdcu_hcc[i].windows = 0; rdcu_hcc_abandon(i, "the Windows 9x boot VxD may still drive it"); }
static void wbb_stop(u32 i) { rdcu_hcc[i].windows = 0; rdcu_hcc_stop_index(i); rdcu_stopped_hand_over(); }
static void wbb_refind(const struct wbl_disk *d) { rdcu_wb_refind(d->bios - 0x80); }

/* Is the device where BIOS disk k's was at 1605h: on the same controller and the same ports
   from the root? A disk's speed, and so whether an EHCI or its companion has it, does not
   change over Windows, and a companion numbers its ports otherwise. A copy of the
   disk elsewhere, of the same identity and sectors, is not it. 1 where it is. */
int rdcu_wb_same_place(u32 k, u32 dev)
{
    u32 i, j, n;
    u8 path[8];
    if (dev == 0 || dev > RDCU_HCC_DEVS || rdcu_hcc_devs[dev - 1].dev == RDCU_NULL ||
        rdcu_hcc_devs[dev - 1].host == RDCU_NULL)
        return 0;
    for (i = 0; i < wb.plan.nd; i++) {
        const struct wbl_disk *d = &wb.plan.d[i];
        if (d->bios != 0x80 + k) continue;
        n = wb_path(rdcu_hcc_devs[dev - 1].dev, path);
        if (n != d->depth || rdcu_hcc_devs[dev - 1].host->bdf != wb.hc[d->hc].bdf) return 0;
        for (j = 0; j < n; j++)
            if (path[j] != d->path[j]) return 0;
        return 1;
    }
    return 0;
}
static void wbb_units_on(void) { rdcu_wb_units_on(); }
static void wbb_start(void)
{
    u32 n;
    rdcu_irq_before_start(&rdcu_irq, &k4);
    n = rdcu_hcc_start_all();
    rdcu_irq_retake(&rdcu_irq, &k4);
    rdcu_log("dos: winboot: the owed start: ");
    rdcu_logu(n);
    rdcu_log(" controller(s) running\n");
}

static const struct wbl_bops wb_bops = {
    wbb_read, wbb_off, wbb_stop, wbb_refind, wbb_units_on, wbb_start
};

static void wb_back(void)
{
    u32 t0 = rdcu_ms(), i;
    wb.back_req = 0;
    /* a disk to be found again holds its INT 13h calls up to its bound (question 1306
       (a); rdcuwbs.c), so that the take-back ends with the start asked */
    if (wb.offered) {
        wbl_back(&wb_bops, (const RDCU_MSBV_DOSCLAIM *)wb.block_lin, wb.session, &wb.plan, wb.hc, wb.rule);
        for (i = 0; i < wb.plan.nf; i++) {
            rdcu_log("dos: winboot: ");
            rdcu_logx(wb.hc[wb.plan.f[i]].bdf);
            rdcu_log(wb.rule[i] == WBL_KEEP ? ": not taken by the VxD, running as left\n" :
                     wb.rule[i] == WBL_OFF ? ": left off: the VxD may still drive it\n" :
                     ": started afresh after Windows\n");
        }
        regs_all("after the take-back");
    } else {
        /* a quiesce that was not made: the boot group was never stopped and stays as it
           runs; the lines let go first where the quiesce had not come to them, as the
           start expects them (rdcuirq.c), and what it stopped started again */
        if (!wb.polled) {
            wbq_quiet();
            wbq_to_poll();
        }
        wbb_units_on();
        wbb_start();
    }
    hp_veto_stops();                    /* one queued meanwhile: the disks may not all be back */
    wb.offered = 0;
    wb.planned = 0;
    wb.quiet = 0;                       /* the worker's whole pass again */
    wb.back_done = 1;
    rdcu_log("dos: winboot: taken back in ");
    rdcu_logu(rdcu_ms() - t0);
    rdcu_log(" ms\n");
}

/* a controller Windows has had is not decided yet: the class side is not run either, whose
   timers (a keyboard's lights, say) would reach it */
static int wb_undecided(void)
{
    u32 i;
    for (i = 0; i < rdcu_hcc_n; i++)
        if (rdcu_hcc[i].windows) return 1;
    return 0;
}

/* RDCU_TA_WB_BACK, with RDCU_TA_NEWSTOP on the first call of the shell's loop, as the
   quiesce's: the take-back asked, then RDCU_TR_STOPPED once it is made. The first is the
   first call the gate admits after the VxD's take, and is answered before anything is
   polled: a controller Windows has had is left alone from here until the worker has read
   whose it is (wbl_back), since it may run for the firmware by now. */
static u32 wb_bcall(u32 first)
{
    if (first) {
        u32 i;
        for (i = 0; wb.offered && i < wb.plan.nf; i++)
            rdcu_hcc[wb.plan.f[i]].windows =
                wbl_state_of((const RDCU_MSBV_DOSCLAIM *)wb.block_lin, wb.session, i, &wb.hc[wb.plan.f[i]]) !=
                RDCU_MSBV_DOS_OFFERED;
        rdcu_nv_taken_back();
        rdcu_nv_up();                   /* the NVMe controllers the quiesce stopped */
        wb.back_done = 0;
        wb.back_req = 1;
        rdcu_work_wake = 1;
        rdcu_log("dos: winboot: the take-back asked\n");
        return 0;
    }
    return wb.back_done ? RDCU_TR_STOPPED : 0;
}
