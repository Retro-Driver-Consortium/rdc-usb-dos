/* rdcuhcc.c - RDCUCORE.BIN on rdc-usb-core's host contract: the controllers
   this host takes, each made, started, polled, worked, stopped, given back to
   the BIOS and freed through the contract's entries (RdcuCtl*), one work
   stack serving them in turn (design record 0002, section 4.47; rdc-usb-core
   record 0056, step 10, and its record 0006, the stop order of choice 8).

   Written new in rdc-usb-dos. What the seam's lifecycle (UsbInit, UsbTick,
   UsbWorkerIteration, UsbShutdown, UsbBiosReturnAll) did inside the core is
   the host's here: the scan's result (record 0008's table, rdcuos.c), the
   windows and the Command register (question 816), the order of the types,
   the poll path (question 814), the passes (question 813); and since
   section 4.47.4 PCI Express hot plug's controllers in the same table
   (question 1012). */

#include "rdcuhost.h"
#include "rdcuxhc.h"
#include "rdcupsw.h"
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuirq.h"
#include "rdcuhcc.h"
#include "rdcuxfer.h"
#include "rdcusrg.h"

/* the cores this image links (rdc-usb-core's front reads the list; question
   818: the interim xHCI core on the contract, its step 7x) */
const RDCU_CORE *const RdcuCoreList[] = { &RdcuCoreUhci, &RdcuCoreOhci, &RdcuCoreEhci, &RdcuCoreXhci, RDCU_NULL };

struct RdcuHost rdcu_hcc[RDCU_HCC_MAX];
u32 rdcu_hcc_n;
struct rdcu_hcc_dev rdcu_hcc_devs[RDCU_HCC_DEVS];
u32 rdcu_hcc_presents;

/* Parallel to rdcu_hcc. A binding survives release and BIOS hand-back. */
static struct rdcu_hcc_psw {
    RDCU_PSW_STATE state;
    RDCU_PSW_IO io;
    RDCU_BOOL retired;
} hcc_psw[RDCU_HCC_MAX];

#if RDCU_CONTRACT_MAJOR != 0 || RDCU_CONTRACT_MINOR < 46
#error DOS isochronous queue settings require core contract 0.46 or later
#endif

static const char *const hcc_names[4] = { "UHCI", "OHCI", "EHCI", "xHCI" };

/* the order of the types at a start (EHCI before its companions, as the seam's
   UsbInit started them; question 816) and, read backwards, at a stop */
static const u32 start_order[4] = { HCC_EHCI, HCC_UHCI, HCC_OHCI, HCC_XHCI };
/* at the hand-back, as the seam's UsbBiosReturnAll gave them back */
static const u32 bios_order[4] = { HCC_OHCI, HCC_UHCI, HCC_EHCI, HCC_XHCI };

static void say_hc(const struct RdcuHost *h, const char *what)
{
    rdcu_log("dos: ");
    rdcu_log(hcc_names[h->type & 3]);
    rdcu_log(" at ");
    rdcu_logx(h->bdf);
    rdcu_log(": ");
    rdcu_log(what);
}

/* ---- the table (question 816): every controller record 0008's table took,
   less the types the switches leave, in the scan's order ---- */

/* one controller's record from its configuration space as found: its identity,
   its line and its register window, refused where the window cannot be served */
static void hcc_take(struct RdcuHost *h, u32 bdf, u32 type)
{
    struct rdcu_hcc_psw *psw = &hcc_psw[h - rdcu_hcc];
    u32 bar, hi = 0, w0, w2, i;
    for (i = 0; i < sizeof(*psw); i++) ((u8 *)psw)[i] = 0;
    h->magic = RDCU_HCC_MAGIC;
    h->bdf = bdf;
    h->type = type;
    w0 = rdcu_pci_found(h->bdf, 0);
    w2 = rdcu_pci_found(h->bdf, 8);
    h->id.Vendor = w0 & 0xFFFF;
    h->id.Device = w0 >> 16;
    h->id.Class = w2 >> 8;
    h->id.Revision = w2 & 0xFF;
    h->line = rdcu_pci_found(h->bdf, 0x3C) & 0xFF;
    h->state = HCC_FOUND;
    if (h->type == HCC_UHCI) {
        bar = rdcu_pci_found(h->bdf, 0x20);
        h->bar = bar & 0xFFE0;
        if (!(bar & 1) || h->bar == 0) h->state = HCC_REFUSED;
    } else {
        bar = rdcu_pci_found(h->bdf, 0x10);
        if (((bar >> 1) & 3) == 2) hi = rdcu_pci_found(h->bdf, 0x14);
        h->bar = bar & ~0xFUL;
        h->bar_len = h->type == HCC_XHCI ? 0x10000UL : 0x1000UL;
        /* a register window above 4 GB is named and left alone (record 0002, section 4.7) */
        if ((bar & 1) || h->bar == 0 || hi != 0) h->state = HCC_REFUSED;
    }
    if (h->state == HCC_REFUSED) say_hc(h, "its register window cannot be served: left alone\n");
}

u32 rdcu_hcc_found(void)
{
    u32 i, leave = rdcu_hc_leave(rdcu_opts);
    rdcu_hcc_n = 0;
    for (i = 0; i < rdcu_hide.n && rdcu_hcc_n < RDCU_HCC_MAX; i++) {
        const struct rdcu_hide_hc *t = &rdcu_hide.hc[i];
        if (t->why != RDCU_HW_TAKEN || rdcu_hc_left(leave, t->type)) continue;
        hcc_take(&rdcu_hcc[rdcu_hcc_n++], t->bdf, (u32)t->type >> 4);
    }
    return rdcu_hcc_n;
}

/* ---- the registers kept across a stop (record 0002, sections 4.15 and 4.18;
   question 899): at the stop's ask each started controller's Command register
   and base address registers; at a start afresh, where the resume changed them,
   the base address registers written back with the decoding and bus mastering
   off, so that none decodes half written, the Command register last, with bus
   mastering off: the core's start turns it on once the controller is halted
   and reset ---- */
static u32 hcfg_off(u32 j) { return j == 0 ? 4 : 0x10 + 4 * (j - 1); }
static u32 hcfg_rd(const struct RdcuHost *h, u32 j)
{
    return j == 0 ? rdcu_pci_found(h->bdf, 4) & 0xFFFF : rdcu_pci_found(h->bdf, hcfg_off(j));
}

void rdcu_hcc_cfg_save_one(struct RdcuHost *h)
{
    u32 j;
    if (h->state != HCC_STARTED || h->cancel == RDCU_CANCEL_GONE) return;
    for (j = 0; j < HCC_NCFG; j++) h->cfg[j] = hcfg_rd(h, j);
    h->cfg_kept = 1;
}

void rdcu_hcc_cfg_save(void)
{
    u32 i;
    for (i = 0; i < rdcu_hcc_n; i++) rdcu_hcc_cfg_save_one(&rdcu_hcc[i]);
}

static void cfg_back(struct RdcuHost *h)
{
    u32 want = h->cfg[0] & ~4UL, j, c0;
    if (rdcu_irq_shared_slot(&rdcu_irq, h->line, h->bdf))
        want = (want & ~0x0400UL) | (hcfg_rd(h, 0) & 0x0400UL);
    for (j = 0; j < HCC_NCFG; j++)
        if (hcfg_rd(h, j) != (j ? h->cfg[j] : want)) break;
    if (j == HCC_NCFG) return;
    c0 = hcfg_rd(h, 0);
    rdcu_pci_put(h->bdf, 4, c0 & ~7UL, 2);
    for (j = 1; j < HCC_NCFG; j++)
        if (hcfg_rd(h, j) != h->cfg[j]) rdcu_pci_put(h->bdf, hcfg_off(j), h->cfg[j], 4);
    rdcu_pci_put(h->bdf, 4, want, 2);
    say_hc(h, "its PCI registers written back after the resume, the Command register last: ");
    rdcu_logx(c0);
    rdcu_log(" to ");
    rdcu_logx(hcfg_rd(h, 0));
    rdcu_log("\n");
}

/* The configuration mechanism transfers a DWORD. The helper verifies
   dispatch by exact readback and recognizes loss from the identity read. */
static RDCU_STATUS psw_read(void *context, RDCU_U32 offset,
                            RDCU_U32 *value, RDCU_U32 *moved)
{
    struct RdcuHost *h = context;
    *value = rdcu_pci_found(h->bdf, offset);
    *moved = 4;
    return RDCU_OK;
}

static RDCU_STATUS psw_write(void *context, RDCU_U32 offset,
                             RDCU_U32 value, RDCU_U32 *moved)
{
    struct RdcuHost *h = context;
    rdcu_pci_put(h->bdf, offset, value, 4);
    *moved = 4;
    return RDCU_OK;
}

static void psw_retire(struct RdcuHost *h, struct rdcu_hcc_psw *psw)
{
    u32 i;
    for (i = 0; i < sizeof(psw->state); i++) ((u8 *)&psw->state)[i] = 0;
    psw->retired = RDCU_TRUE;
    RdcuSvcWaitCancel(h, RDCU_CANCEL_GONE);
}

/* The core supplies serialized work context and the halt or fence proof. */
static RDCU_STATUS psw_hook(void *context, RDCU_U32 phase)
{
    struct RdcuHost *h = context;
    struct rdcu_hcc_psw *psw = &hcc_psw[h - rdcu_hcc];
    RDCU_STATUS status;
    RDCU_U32 reason = 0;

    if (phase == RDCU_XHCI_PSW_GONE) {
        psw_retire(h, psw);
        return RDCU_OK;
    }
    if (psw->retired) return RDCU_E_GONE;
    if (h->cancel == RDCU_CANCEL_GONE) {
        psw_retire(h, psw);
        return RDCU_E_GONE;
    }
    /* A retained orderly stop can only finish restoring its own routes. */
    if (h->retired && (phase != RDCU_XHCI_PSW_RESTORE || !psw->state.Pending))
        return RDCU_E_FAILED;
    switch (phase) {
    case RDCU_XHCI_PSW_APPLY:
        status = RdcuPswApply(&psw->io, &psw->state, &reason);
        say_hc(h, psw->state.Active ? "port routing active\n" : "port routing declined\n");
        break;
    case RDCU_XHCI_PSW_REAPPLY:
        status = RdcuPswReapply(&psw->io, &psw->state, &reason);
        break;
    case RDCU_XHCI_PSW_RESTORE:
        psw->io.HaltedOrFenced = RDCU_TRUE;
        status = RdcuPswRestore(&psw->io, &psw->state, &reason);
        psw->io.HaltedOrFenced = RDCU_FALSE;
        break;
    default:
        return RDCU_E_PARAM;
    }
    if (status == RDCU_E_GONE) psw_retire(h, psw);
    if (status != RDCU_OK || (phase == RDCU_XHCI_PSW_APPLY && !psw->state.Active)) {
        say_hc(h, "port routing reason ");
        rdcu_logx(reason);
        rdcu_log("\n");
    }
    return status;
}

static void psw_bind(struct RdcuHost *h)
{
    struct rdcu_hcc_psw *psw = &hcc_psw[h - rdcu_hcc];
    RDCU_PSW_ID id;

    if (rdcu_opts & OPT_NOROUTE) {
        say_hc(h, "port routing declined (/NOROUTE)\n");
        return;
    }
    id.VendorDevice = (h->id.Device << 16) | h->id.Vendor;
    id.Class = h->id.Class;
    id.Subsystem = rdcu_pci_found(h->bdf, 0x2C);
    if (!RdcuPswEligible(&id)) {
        say_hc(h, "port routing declined (ineligible)\n");
        return;
    }
    psw->io.Context = h;
    psw->io.Read = psw_read;
    psw->io.Write = psw_write;
    if (RdcuXhciPswBind(h->ctl, psw_hook, h) != RDCU_OK)
        say_hc(h, "port routing declined (binding refused)\n");
}

/* ---- a controller's access to memory ended (design record 0064) ---- */
u32 rdcu_hcc_there(const struct RdcuHost *h)
{
    return rdcu_pci_found(h->bdf, 0) == (((u32)h->id.Device << 16) | h->id.Vendor);
}

/* 1: it answers now, with Bus Master Enable clear */
static u32 bus_off(const struct RdcuHost *h)
{
    u32 cmd = rdcu_hcc_there(h) ? rdcu_pci_found(h->bdf, 4) & 0xFFFF : 0xFFFF;
    return cmd != 0xFFFF && !(cmd & 4);
}

static void cut_off(struct RdcuHost *h, const char *why)
{
    if (h->cut || (h->cut_why != RDCU_NULL && !rdcu_hcc_there(h))) return;
    h->cut_why = why;
    if (RdcuSvcBusMasterOff(h) == RDCU_OK) {
        /* nothing answers at its place: pulled, which is the hot plug's to say, or a moment of
           all ones, after which it could still master the bus: looked at again */
        if (h->pulled || !bus_off(h)) return;
        h->cut = 1;
    } else if (h->cut_said) {
        return;
    }
    h->cut_said = 1;
    say_hc(h, why);
    rdcu_log(h->cut ? ": cut off from memory\n" : ": NOT cut off from memory, bus mastering read back set\n");
}

static u32 regs_dead(const struct RdcuHost *h)
{
    if (h->type == HCC_UHCI) return inw((u16)h->bar) == 0xFFFF && inw((u16)(h->bar + 2)) == 0xFFFF;
    return h->regs != RDCU_NULL && *(volatile u32 *)h->regs == 0xFFFFFFFFUL;     /* no core's first register can read so */
}

#define DEAD_MS     5000    /* a failed controller's registers read all ones that long: past the core's tries to recover it,
                               which wait for up to 1,000 ms and need its bus mastering */

/* before a driver with no controller goes: those still to be cut off tried again, for ms at most */
void rdcu_hcc_cut_owed(u32 ms)
{
    u32 i, k, owed, t0 = rdcu_ms();
    for (k = 0; k <= ms; k++) {         /* counted too: with interrupts off a clock may stand still */
        for (i = owed = 0; i < rdcu_hcc_n; i++) {
            struct RdcuHost *h = &rdcu_hcc[i];
            if (h->cut_why == RDCU_NULL || h->cut || h->pulled) continue;
            cut_off(h, h->cut_why);
            if (!h->cut) owed++;
        }
        if (!owed || rdcu_ms() - t0 >= ms) return;
        RdcuSvcStall(1000);
    }
}

/* Each poll path of a started controller. The UHCI, OHCI and EHCI cores call one gone whose
   status register reads all ones and never touch it again; the xHCI core declares it failed and
   tries to recover it. A core that could not prove a halt has kept the memory; but the xHCI core
   keeps it for one page of a controller that runs on too, so its word counts only where the core
   wanted bus mastering off and has not turned it on again, or its registers read all ones. */
static void watch_dead(struct RdcuHost *h, u32 now)
{
    if (h->cut || h->pulled) return;
    if (h->cut_why != RDCU_NULL) {
        cut_off(h, h->cut_why);         /* whatever became of it since */
    } else if (h->state != HCC_STARTED) {
        return;
    } else if (h->cancel == RDCU_CANCEL_GONE) {
        cut_off(h, "it no longer answers");
    } else if (h->dma_kept && (h->type == HCC_XHCI ? (h->bme_off || regs_dead(h)) && h->work_last != RDCU_WORK_PARKED : h->failed)) {
        cut_off(h, "it failed and its halt was not proven");
    } else if (h->failed && regs_dead(h)) {
        if (!h->dead_set) {
            h->dead_set = 1;
            h->dead_at = now;
        } else if (now - h->dead_at >= DEAD_MS) {
            cut_off(h, "it no longer answers");
        }
    } else {
        h->dead_set = 0;
    }
}

/* ---- the start (questions 815 and 816) ---- */
u32 rdcu_hcc_handover;

static void start_one(struct RdcuHost *h)
{
    RDCU_START st;
    RDCU_SETTING set[RDCU_SET_COUNT];
    u32 cmd, i;
    struct rdcu_hcc_psw *psw = &hcc_psw[h - rdcu_hcc];

    /* A hot-plug loss can be recorded before its queued removal is served. */
    if (h->cancel == RDCU_CANCEL_GONE) return;
    /* A controller whose halt was not proven is left off for the run
       (record 0002, section 4.15). A saved route still owed also bars start. */
    if (h->state == HCC_MASK_OWED) h->restart_owed = 1;
    if (h->mask_owed || psw->state.Pending) return;
    if (h->dma_kept || h->off || h->retired || psw->retired) {
#if RDCU_API_V09
        rdcu_ser_restarted(h, 0);
#endif
        return;
    }
    /* A dock or card pulled while Windows ran or the PC slept (record 0034,
       section 4.5): nothing written to what no longer answers as itself; the
       hot plug's event takes its own out. After Windows that is asked of every
       controller, a dock the firmware placed among them. */
    if ((h->hp || rdcu_hcc_handover) && h->state == HCC_STOPPED &&
        (!rdcu_hcc_there(h) ||
         /* Windows moves no address register: one that differs was reset */
         (h->hp && rdcu_hcc_handover && h->cfg_kept && h->type != HCC_UHCI && rdcu_pci_found(h->bdf, 0x10) != h->cfg[1]))) {
        say_hc(h, "no longer there: not started\n");
        return;
    }

    if (h->state == HCC_FOUND) {
        if (h->type != HCC_UHCI) {
            h->regs = plat_mmio(h->bar, h->bar_len);
            if (h->regs == RDCU_NULL) {
                h->state = HCC_REFUSED;
                say_hc(h, "its register window could not be mapped: left alone\n");
                return;
            }
        }
        /* the Command register as the firmware left it, for the hand-back */
        h->pci_cmd = rdcu_pci_found(h->bdf, 4) & 0xFFFF;
        if (h->pci_cmd != 0xFFFF && rdcu_irq_start_gate(&rdcu_irq, h->line, h->bdf))
            h->pci_cmd &= ~0x0400UL;
        h->status = RdcuCtlCreate(h, &h->id, &h->ctl);
        if (h->status != RDCU_OK) {
            h->state = HCC_REFUSED;
            say_hc(h, "no core made it: left alone\n");
            return;
        }
        rdcu_cls_ctl(h, h->ctl);
        h->state = HCC_CREATED;
        if (h->type == HCC_XHCI) psw_bind(h);
    }
    if (h->state != HCC_CREATED && h->state != HCC_STOPPED) return;
    if (h->state == HCC_STOPPED && h->cfg_kept) cfg_back(h);
    /* The shared IRQ owner has already sampled Command on retake.
       Keep its gate in place through the core's start. */
    cmd = rdcu_pci_found(h->bdf, 4) & 0xFFFF;
    if (cmd != 0xFFFF) {
        if (!rdcu_irq_shared_slot(&rdcu_irq, h->line, h->bdf)) cmd &= ~0x0400UL;
        rdcu_pci_put(h->bdf, 4, cmd | (h->type == HCC_UHCI ? 1u : 2u), 2);
    }
    for (i = 0; i < sizeof(st); i++) ((u8 *)&st)[i] = 0;
    rdcu_svc_settings(set);
    st.Version = RDCU_CONTRACT_VERSION;
    st.Size = sizeof(st);
    st.Firmware = RDCU_NULL;
    st.Id = h->id;
    if (h->type == HCC_UHCI) {
        st.Windows[0].Kind = RDCU_WINDOW_IO;
        st.Windows[0].Port = h->bar;
        st.Windows[0].Length = 32;
    } else {
        st.Windows[0].Kind = RDCU_WINDOW_MEMORY;
        st.Windows[0].Base = h->regs;
        st.Windows[0].Length = h->bar_len;
    }
    st.Settings = set;
    st.SettingCount = RDCU_SET_COUNT;
    st.SettingsVersion = RDCU_SET_TABLE_VERSION;
    /* The core enables LINE inside Start. The installed handler and host
       mask or gate must already be in place (record 0004, section 17). */
    cmd = rdcu_pci_found(h->bdf, 4) & 0xFFFF;
    st.IrqMode = h->irq_want && rdcu_irq_start_line(&rdcu_irq, h->line, h->bdf) &&
                 (!rdcu_irq_shared_slot(&rdcu_irq, h->line, h->bdf) ||
                  (cmd != 0xFFFF && (cmd & 0x0400UL))) ?
                 RDCU_IRQ_LINE : RDCU_IRQ_NONE;
    h->irq_mode = st.IrqMode;
    st.ClockResolutionMs = 1;
    st.TickMs = 1;
    st.FineRate = 0;
    /* The shared-line protocol owns PCI Command Interrupt Disable (record
       0004), so DOS does not grant RDCU_CAP_INTX_OWNED. */
    /* The DOS wait service stalls only for its per-call budget and then
       parks. The core must not add its own stall budget. */
    st.Caps = RDCU_CAP_SEGMENT_BOUNDED;
    /* cfg_back leaves BME clear so old DMA cannot run while BARs change,
       and the hot plug places a function with BME off (rdc-usb-core's
       rdcutbt.h, the ownership); the xHCI core sets it after its reset
       where granted and refuses the start otherwise (core record 0108,
       contract 0.40). EHCI and OHCI set it themselves. */
    if (h->type == HCC_XHCI && (h->hp || (h->state == HCC_STOPPED && h->cfg_kept)))
        st.Caps |= RDCU_CAP_XHCI_RESTORE_BME;
    st.PciCommand = h->pci_cmd;
    st.PciCommandValid = h->pci_cmd != 0xFFFF ? RDCU_TRUE : RDCU_FALSE;
    h->cancel = RDCU_CANCEL_NONE;
    h->cut = h->cut_said = h->dead_set = h->bme_off = 0;
    h->cut_why = RDCU_NULL;
    h->restart_owed = 0;
    h->kick = h->wake = h->defer_set = 0;
    h->work_last = RDCU_WORK_IDLE;
    h->live = 0;
    h->polled_seen = h->polled_told;
    h->bios_outcome = 0;                        /* a new start takes on its own hand-back */
#ifdef RDCU_TEST_BUILD
    rdcu_frame_reset(h);
#endif
    h->status = RdcuCtlStart(h->ctl, &st, &h->started);
    if (h->status == RDCU_OK) {
        h->state = HCC_STARTED;
#if RDCU_API_V09
        if (!rdcu_hcc_fenced) rdcu_ser_restarted(h, 1);
#endif
        h->wake = 1;
        if (h->irq_mode != RDCU_IRQ_NONE) {
            /* Keep the entry eligible if NONE cannot prove the mask. */
            h->live = 1;
            (void)rdcu_hcc_irq_off((u32)(h - rdcu_hcc));
        }
        say_hc(h, h->mask_owed ?
               "started for its line; its move to polling did not prove the interrupt mask: handler kept\n" :
               "started, polled\n");
        return;
    }
    /* A failed start has no interrupt or later legal NONE call. The
       legacy cores do not return a separate source-mask proof. */
    if (h->type != HCC_XHCI && h->status != RDCU_E_GONE && h->status != RDCU_E_PARAM) {
        h->start_residual = 1;
        h->residual_logged = 0;
    }
    if (h->dma_kept) cut_off(h, "its failed start's halt was not proven");
    RdcuCtlClose(h->ctl);
    RdcuCtlRelease(h->ctl);
    h->state = HCC_FAILED;
#if RDCU_API_V09
    if (!rdcu_hcc_fenced) rdcu_ser_restarted(h, 0);
#endif
    say_hc(h, "its start failed\n");
}

/* a stop asked meanwhile that passed its bound (rdcu_hcc_fenced) gives the start
   up: no controller more is started or given bus mastering (question 897) */
u32 rdcu_hcc_start_all(void)
{
    u32 k, i, n = 0;
    for (k = 0; k < 4; k++)
        for (i = 0; i < rdcu_hcc_n && !rdcu_hcc_fenced; i++)
            if (rdcu_hcc[i].type == start_order[k]) start_one(&rdcu_hcc[i]);
    for (i = 0; i < rdcu_hcc_n; i++)
        if (rdcu_hcc[i].state == HCC_STARTED) n++;
    return n;
}

/* ---- the poll path (question 814): RdcuCtlInterrupt then RdcuCtlDeferred, in
   that order, of each started controller, as rdcuhost.h allows a host that
   started it RDCU_IRQ_NONE; never nested (the caller's in_poll). A
   controller whose delivery is live is told polled no longer: its
   interrupt entry is the handler's alone (record 0004, section 17) ---- */
void rdcu_hcc_poll(u32 i, u32 now)
{
    struct RdcuHost *h = &rdcu_hcc[i];
    if (h->windows) return;
    if (h->state != HCC_STARTED) {
        watch_dead(h, now);             /* one whose access did not end at its stop or its failed start */
        return;
    }
    h->interrupts++;
    if (!h->contained && (!h->live || h->polled_told != h->polled_seen) &&
        RdcuCtlInterrupt(h->ctl)) h->claims++;
    h->kick = 0;
    if (h->defer_set && (s32)(now - h->defer_due) >= 0) h->defer_set = 0;
    h->defers++;
    RdcuCtlDeferred(h->ctl);
    watch_dead(h, now);
}

/* ---- the work (question 813): one pass calls the work entry of each started
   controller in the table's order whose time has come: woken, its
   not_before passed, or its WorkPeriodMs past since it answered idle. A wait
   inside one parks the one work stack, the others' work waiting with it as
   it did on the seam; their deferred runs go on from the timer. ---- */
static int due(struct RdcuHost *h, u32 now)
{
    if (h->wake) return 1;
    if (h->work_last == RDCU_WORK_IDLE)
        return (s32)(now - h->work_at - (h->started.WorkPeriodMs ? h->started.WorkPeriodMs : 100)) >= 0;
    return (s32)(now - h->not_before) >= 0;
}

u32 rdcu_hcc_pass(void)
{
    u32 i, again = 0;
    for (i = 0; i < rdcu_hcc_n; i++) {
        struct RdcuHost *h = &rdcu_hcc[i];
        RDCU_U32 nb = 0;
        if (h->state != HCC_STARTED || h->windows || !due(h, rdcu_ms())) continue;
        h->wake = 0;
        h->works++;
#if RDCU_API_V09
        h->in_work = 1;
#endif
        h->work_last = RdcuCtlWork(h->ctl, &nb);
#if RDCU_API_V09
        h->in_work = 0;
#endif
        h->work_at = rdcu_ms();
        h->not_before = nb;
        if (h->work_last != RDCU_WORK_IDLE && (s32)(h->work_at - nb) >= 0) again = 1;
    }
    return again;
}

void rdcu_hcc_cancel(u32 reason)
{
    u32 i;
    for (i = 0; i < rdcu_hcc_n; i++)
        if (rdcu_hcc[i].state == HCC_STARTED) RdcuSvcWaitCancel(&rdcu_hcc[i], reason);
}

/* APM, restart and hot plug can park the work unwind. Unload has no
   work stack, so it can only probe once before taking the keep path.
   Mask proof still gates release in either case (core records 0006 and 0109). */
#define STOP_WORK_MS    2000    /* the work entry's unwind, bounded by the core (record 0056, section 4) */

static void contain_mask(struct RdcuHost *h)
{
    if (!h->contained)
        say_hc(h, "its interrupt mask is still not proven: contained at the host, no BIOS hand-back\n");
    h->mask_owed = 1;
    h->contained = 1;
    h->live = 0;
}

void rdcu_hcc_contain_mask(u32 i)
{
    contain_mask(&rdcu_hcc[i]);
}

void rdcu_hcc_retry_mask(u32 i, u32 final)
{
    struct RdcuHost *h = &rdcu_hcc[i];
    int r = rdcu_hcc_irq_off(i);
    h->mask_retry_last = rdcu_ms();
    if (r != RDCU_OK && r != RDCU_E_GONE && final)
        contain_mask(h);
}

static void release_stopped(struct RdcuHost *h)
{
    h->live = h->mask_owed = h->contained = h->contained_logged = 0;
    RdcuCtlClose(h->ctl);
    RdcuCtlRelease(h->ctl);
    h->state = HCC_STOPPED;
}

static void stop_one(struct RdcuHost *h, u32 gone, u32 restart, u32 unload)
{
    u32 t0 = rdcu_ms(), told = gone;    /* the caller's word: no register of its is touched */
    RDCU_U32 nb;
    RDCU_BOOL halted;
    int r;
    h->restart_owed = 0;
    if (h->state == HCC_MASK_OWED) {
        if (gone || h->cancel == RDCU_CANCEL_GONE) release_stopped(h);
        else rdcu_hcc_retry_mask((u32)(h - rdcu_hcc), restart || t0 - h->mask_retry_at >= MASK_RETRY_LIMIT);
        return;
    }
    if (h->state != HCC_STARTED) return;
    RdcuSvcWaitCancel(h, gone ? RDCU_CANCEL_GONE : RDCU_CANCEL_STOPPING);
    for (;;) {
        nb = 0;
#if RDCU_API_V09
        h->in_work = 1;
#endif
        h->work_last = RdcuCtlWork(h->ctl, &nb);
#if RDCU_API_V09
        h->in_work = 0;
#endif
        if (h->work_last == RDCU_WORK_IDLE || unload || rdcu_ms() - t0 >= STOP_WORK_MS) break;
        /* The delay lets deferred work run and can park before another retry. */
        (void)rdcu_wait_until(rdcu_ms() + 1, RDCU_NULL, RDCU_NULL);
    }
    gone = h->cancel == RDCU_CANCEL_GONE;
    if (h->work_last != RDCU_WORK_IDLE) {
#if RDCU_API_V09
        u32 i;

        /* No RdcuCtlStop means no absence upcalls for these devices. */
        for (i = 0; i < RDCU_HCC_DEVS; i++) {
            if (rdcu_hcc_devs[i].dev == RDCU_NULL || rdcu_hcc_devs[i].host != h) continue;
            rdcu_hcc_devs[i].xfer_state = HCC_XFER_UNPROVED;
            rdcu_xfer_absent(i + 1);
        }
#endif
        rdcu_ser_lost_host(h);
        /* RdcuCtlStop needs the idle answer, and RdcuCtlDestroy no sequence
           parked: neither is made. The controller is halted (RdcuCtlHalt, which
           a host may call while another entry is mid-sequence), its bus
           mastering cleared, and its state and memory kept for the run */
        say_hc(h, unload ? "exceptional unload: cancelled work replied non-idle, halted, fenced and kept\n" :
                           "its work entry did not end within the stop's bound: halted, fenced and kept\n");
        if (!gone) RdcuCtlHalt(h->ctl);
        if (!told) cut_off(h, "its work entry did not end");
        h->dma_kept = 1;
#if RDCU_API_V09
        rdcu_xfer_keep_domain(h);
#endif
        if (gone) h->live = h->mask_owed = h->contained = h->contained_logged = 0;
        else if (h->live || h->mask_owed) contain_mask(h);
        h->bios_outcome = RDCU_BIOS_REFUSED;
        h->state = HCC_STUCK;
        return;
    }
    if (!gone && h->type == HCC_XHCI && h->live)
        (void)rdcu_hcc_irq_off((u32)(h - rdcu_hcc));
#if RDCU_API_V09
    rdcu_ser_stopping(h, gone != 0);
#endif
    halted = RdcuCtlStop(h->ctl, gone ? RDCU_TRUE : RDCU_FALSE);
    if (!halted) {
        say_hc(h, "its halt was not proven: its memory kept\n");
        if (!told) cut_off(h, "its halt was not proven");
    }
    if (!gone && h->type != HCC_XHCI) {
        u32 i = (u32)(h - rdcu_hcc);
        r = rdcu_hcc_irq_off(i);
        if (r == RDCU_E_FAILED || (restart && r != RDCU_OK && r != RDCU_E_GONE))
            r = rdcu_hcc_irq_off(i);
        if (r != RDCU_OK && r != RDCU_E_GONE) {
            h->mask_owed = 1;
            h->mask_retry_at = h->mask_retry_last = rdcu_ms();
            h->state = HCC_MASK_OWED;
            if (restart) contain_mask(h);
            say_hc(h, h->irq_mode != RDCU_IRQ_NONE ?
                   "its interrupt mask was not proven: handler kept\n" :
                   "its interrupt mask was not proven: controller kept\n");
            return;
        }
    }
#ifdef RDCU_TEST_HO19
    /* The halt leg uses /NOXHCI to select this fixture. Stop real hardware
       first, then simulate loss of the EHCI halt proof and retain its DMA. */
    if (halted && !gone && (rdcu_own & RDCU_SW_TEST_HO19_HALT) && h->type == HCC_EHCI) {
        RdcuSvcBusMasterOff(h);
        h->dma_kept = 1;
        h->off = 1;
        h->live = 0;
        h->state = HCC_STOPPED;
        rdcu_log("HO19 simulated EHCI halt proof loss\n");
        return;
    }
#endif
    if (!gone && !halted && h->mask_owed) {
        h->dma_kept = 1;
        contain_mask(h);
        h->state = HCC_STUCK;
        return;
    }
    release_stopped(h);
}

void rdcu_hcc_xfer_stop(void)
{
#if RDCU_API_V09
    u32 i;
    rdcu_xfer_stop();
    for (i = 0; i < RDCU_HCC_DEVS; i++) rdcu_hcc_devs[i].xfer_state = HCC_XFER_UNPROVED;
#endif
}

static void stop_all(u32 gone, u32 restart, u32 unload)
{
    u32 k, i;
    rdcu_hcc_xfer_stop();
    for (k = 4; k-- > 0;)
        for (i = rdcu_hcc_n; i-- > 0;)
            if (rdcu_hcc[i].type == start_order[k]) stop_one(&rdcu_hcc[i], gone, restart, unload);
}

/* Record 0051, section 5.1: the boot group left running, every other controller
   given the stop order as stop_all gives it */
void rdcu_hcc_stop_but(const u32 *keep, u32 n)
{
    u32 k, i, j;
    for (k = 4; k > 0; k--)
        for (i = rdcu_hcc_n; i-- > 0;) {
            for (j = 0; j < n && keep[j] != i; j++)
                ;
            if (j == n && rdcu_hcc[i].type == start_order[k - 1]) stop_one(&rdcu_hcc[i], 0, 0, 0);
        }
}

/* Record 0051, section 6: the take-back's stop of one function, before its fresh start */
void rdcu_hcc_stop_index(u32 i)
{
    if (i < rdcu_hcc_n) stop_one(&rdcu_hcc[i], 0, 0, 0);
}

u32 rdcu_hcc_stop_all(u32 gone, u32 restart)
{
    stop_all(gone, restart, 0);
    return rdcu_hcc_kept();
}

void rdcu_hcc_unload(void)
{
    stop_all(0, 0, 1);
}

/* a controller left off for the run, or another function of its PCI device:
   never offered to the firmware (record 0002, section 4.35, as the seam form's
   apm_hand_back passes them over; question 898) */
static u32 off_device(const struct RdcuHost *h)
{
    u32 j;
    for (j = 0; j < rdcu_hcc_n; j++)
        if (rdcu_hcc[j].off && (rdcu_hcc[j].bdf >> 3) == (h->bdf >> 3)) return 1;
    return 0;
}

/* ---- the hand-back to the BIOS at the unload (rdc-usb-core record 0043): after
   the release, the windows still mapped, by the seam's order of types ---- */
u32 rdcu_hcc_bios_all(void)
{
    u32 k, i, bad = 0;
    for (k = 0; k < 4; k++)
        for (i = 0; i < rdcu_hcc_n; i++) {
            struct RdcuHost *h = &rdcu_hcc[i];
            RDCU_U32 out = 0;
            RDCU_STATUS r;
            if (h->type != bios_order[k]) continue;
            if (h->mask_owed || h->start_residual) {
                if (!h->contained)
                    say_hc(h, h->start_residual ? "not handed back to the BIOS: its interrupt mask may be owed after a failed start\n"
                                                : "not handed back to the BIOS: its interrupt mask is owed\n");
                h->bios_outcome = RDCU_BIOS_REFUSED;
                bad++;
                continue;
            }
            if (h->state != HCC_STOPPED && h->state != HCC_FAILED) continue;
            if (h->retired && !hcc_psw[i].state.Pending) continue;
            if (h->cancel == RDCU_CANCEL_GONE) {
                h->bios_outcome = RDCU_BIOS_REFUSED;
                bad++;
                continue;
            }
            if (off_device(h)) {
                say_hc(h, "not handed back: it, or a function beside it, is left off\n");
                continue;
            }
            r = RdcuCtlBiosReturn(h->ctl, &out);
            h->bios_outcome = out;
            if (r != RDCU_OK) {
                bad++;
                say_hc(h, "the BIOS hand-back was not made\n");
            }
        }
    return bad;
}

/* freed where nothing of the controller is kept; a kept one keeps its state
   for the run (rdcuhost.h, RdcuCtlDestroy) */
void rdcu_hcc_destroy_all(void)
{
    u32 i;
    for (i = 0; i < rdcu_hcc_n; i++) {
        struct RdcuHost *h = &rdcu_hcc[i];
        if ((h->state == HCC_STOPPED || h->state == HCC_FAILED) &&
            !h->dma_kept && !hcc_psw[i].state.Pending) {
            rdcu_cls_ctl(h, RDCU_NULL);
            RdcuCtlDestroy(h->ctl);
            h->ctl = RDCU_NULL;
            h->state = HCC_FREED;
            if (h->retired) {
                h->hp = 0;
                h->vacant = 1;
            }
        }
    }
}

u32 rdcu_hcc_started(void)
{
    u32 i, n = 0;
    for (i = 0; i < rdcu_hcc_n; i++)
        if (rdcu_hcc[i].state == HCC_STARTED) n++;
    return n;
}

u32 rdcu_hcc_kept(void)
{
    u32 i, n = 0;
    for (i = 0; i < rdcu_hcc_n; i++)
        if (rdcu_hcc[i].dma_kept || rdcu_hcc[i].mask_owed || hcc_psw[i].state.Pending) n++;
    return n;
}

/* a started controller's work sequence between its calls: its last answer
   RDCU_WORK_PARKED, so that the host holds its power gate and may make no
   other work entry of it, RdcuCtlDelivery included (rdcuhost.h, RdcuCtlWork
   and RdcuCtlDelivery; question 893) */
u32 rdcu_hcc_parked(void)
{
    u32 i;
    for (i = 0; i < rdcu_hcc_n; i++)
        if (rdcu_hcc[i].state == HCC_STARTED && rdcu_hcc[i].work_last == RDCU_WORK_PARKED) return 1;
    return 0;
}

u32 rdcu_hcc_signalled(void)
{
    u32 i, now = rdcu_ms();
    for (i = 0; i < rdcu_hcc_n; i++) {
        const struct RdcuHost *h = &rdcu_hcc[i];
        if (h->state == HCC_STARTED &&
            (h->kick || h->wake || (h->defer_set && (s32)(now - h->defer_due) >= 0)))
            return 1;
    }
    return 0;
}

/* ---- the fence at the stop's bound (record 0002, sections 4.15 and 4.28;
   question 897): every controller this image made cut off from memory, its
   Bus Master Enable cleared (RdcuSvcBusMasterOff, as the seam form's
   bm_clear); the cancel word of each started one set, so that a wait parked
   inside its work entry, a flush's included, ends and the core retries and
   sends nothing more (rdcuhost.h, RdcuCtlWork), in place of the seam form's
   Failed mark during the flush (question 896). The one being started keeps
   its word clear: its start ends by itself, and the start gives up after it.
   The stop order is still made by the worker when it comes to it. ---- */
u32 rdcu_hcc_fenced;

u32 rdcu_hcc_fence(void)
{
    u32 i, n = 0;
    rdcu_hcc_fenced = 1;
    rdcu_hcc_xfer_stop();
    for (i = 0; i < rdcu_hcc_n; i++) {
        struct RdcuHost *h = &rdcu_hcc[i];
        if (h->ctl == RDCU_NULL) continue;      /* never made, or freed: not this image's */
        if (h->live || h->mask_owed) contain_mask(h);
        if (RdcuSvcBusMasterOff(h) != RDCU_OK) {
            say_hc(h, "fenced: bus mastering read back set\n");
            h->cut_why = "the stop passed its bound";
        } else {
            h->cut = bus_off(h);
            say_hc(h, h->cut ? "fenced: bus mastering cleared\n" : "fenced: it does not answer\n");
            if (!h->cut) h->cut_why = "the stop passed its bound";
        }
        n++;
    }
    rdcu_hcc_cancel(RDCU_CANCEL_STOPPING);
    return n;
}

/* ---- stage 4 (record 0004, section 14) on RdcuCtlDelivery (questions 893 to
   895): rdcuirq.c's rules call these through rdcuusbc.c's table ---- */
void rdcu_hcc_irq_plan(const u32 *adm, u32 nadm)
{
    u32 i, k;
    for (i = 0; i < rdcu_hcc_n; i++) {
        rdcu_hcc[i].irq_want = 0;
        for (k = 0; k < nadm; k++)
            if (adm[k] == rdcu_hcc[i].bdf) rdcu_hcc[i].irq_want = 1;
    }
}

/* a started controller DOS keeps that has no interrupt of its own: the shell
   takes the faster poll for it (design record 0004, section 18.4) */
u32 rdcu_hcc_any_polled(void)
{
    u32 i;
    for (i = 0; i < rdcu_hcc_n; i++)
        if (rdcu_hcc[i].state == HCC_STARTED && !rdcu_hcc[i].windows && !rdcu_hcc[i].failed && !rdcu_hcc[i].live)
            return 1;
    return 0;
}

u32 rdcu_hcc_irq_running(u32 i)
{
    return i < rdcu_hcc_n && rdcu_hcc[i].state == HCC_STARTED && !rdcu_hcc[i].failed;
}

u32 rdcu_hcc_irq_isr(u32 i)
{
    struct RdcuHost *h = &rdcu_hcc[i];
    if (i >= rdcu_hcc_n || h->contained || (!h->live && !h->mask_owed) ||
        (h->state != HCC_STARTED && h->state != HCC_MASK_OWED && h->state != HCC_STUCK)) return 0;
    h->isr_calls++;
    if (!RdcuCtlInterrupt(h->ctl)) return 0;
    h->isr_claims++;
    return 1;
}

/* the switch on, the host's handler (the shell's stub) on the vector and the
   line unmasked first (rdcuirq.c, rdcu_irq_pass); 0 switched on, else the
   contract's status. A controller started RDCU_IRQ_NONE is refused here, as
   the core would refuse it */
int rdcu_hcc_irq_on(u32 i)
{
    struct RdcuHost *h = &rdcu_hcc[i];
    RDCU_STATUS r;
    if (i >= rdcu_hcc_n || h->state != HCC_STARTED) return (int)RDCU_E_BUSY;
    if (h->irq_mode == RDCU_IRQ_NONE) return (int)RDCU_E_PARAM;
    r = RdcuCtlDelivery(h->ctl, h->irq_mode);
    h->mask_owed = r == RDCU_E_FAILED;
    if (h->mask_owed) h->mask_retry_at = h->mask_retry_last = rdcu_ms();
    h->live = r == RDCU_OK || h->mask_owed;
    h->polled_seen = h->polled_told;
    return (int)r;
}

/* Keep the interrupt entry eligible until the source masks are proven. */
int rdcu_hcc_irq_off(u32 i)
{
    struct RdcuHost *h = &rdcu_hcc[i];
    RDCU_STATUS r;
    if (i >= rdcu_hcc_n || h->ctl == RDCU_NULL ||
        (h->state != HCC_STARTED && h->state != HCC_MASK_OWED) ||
        h->work_last == RDCU_WORK_PARKED) return (int)RDCU_E_BUSY;
    r = RdcuCtlDelivery(h->ctl, RDCU_IRQ_NONE);
    if (r == RDCU_OK || r == RDCU_E_GONE) {
        h->live = h->mask_owed = h->contained = h->contained_logged = 0;
        h->polled_seen = h->polled_told;
        if (h->state == HCC_MASK_OWED) release_stopped(h);
    } else if (r == RDCU_E_FAILED || h->live) {
        if (!h->mask_owed) h->mask_retry_at = h->mask_retry_last = rdcu_ms();
        h->mask_owed = 1;
    }
    return (int)r;
}

u32 rdcu_hcc_irq_live(void)
{
    u32 i;
    for (i = 0; i < rdcu_hcc_n; i++)
        if (rdcu_hcc[i].live) return 1;
    return 0;
}

u32 rdcu_hcc_mask_pending(void)
{
    u32 i;
    for (i = 0; i < rdcu_hcc_n; i++) {
        const struct RdcuHost *h = &rdcu_hcc[i];
        if (h->mask_owed && !h->contained) return 1;
    }
    return 0;
}

void rdcu_hcc_retry_masks(void)
{
    u32 i, now = rdcu_ms();
    for (i = 0; i < rdcu_hcc_n; i++) {
        struct RdcuHost *h = &rdcu_hcc[i];
        if (h->state != HCC_MASK_OWED || h->contained ||
            (now - h->mask_retry_last < MASK_RETRY_MS && now - h->mask_retry_at < MASK_RETRY_LIMIT)) continue;
        rdcu_hcc_retry_mask(i, now - h->mask_retry_at >= MASK_RETRY_LIMIT);
    }
}

u32 rdcu_hcc_start_pending(void)
{
    u32 i, tried = 0;
    for (i = 0; i < rdcu_hcc_n && !rdcu_hcc_fenced; i++) {
        struct RdcuHost *h = &rdcu_hcc[i];
        if (!h->restart_owed || h->state != HCC_STOPPED) continue;
        h->restart_owed = 0;
        start_one(h);
        tried = 1;
    }
    return tried;
}

/* the seam's UsbIrqWatch took this host's claims; on the contract the core's
   watchdog counts the handler's claims itself and tells its own move by
   RdcuSvcDeliveryPolled: 1 where it has since delivery was last switched */
int rdcu_hcc_irq_watch(u32 i)
{
    struct RdcuHost *h = &rdcu_hcc[i];
    if (i >= rdcu_hcc_n || !h->live || h->polled_told == h->polled_seen) return 0;
    return 1;
}

/* ---- the loader's hand-over block (record 0017, section 10.5; question 898) ---- */
void rdcu_hcc_leave_off(struct RdcuHost *h, const char *why)
{
    if (h->off) return;
    h->off = 1;
    say_hc(h, "left off for the run: ");
    rdcu_log(why);
    rdcu_log(RdcuSvcBusMasterOff(h) == RDCU_OK ? "; bus mastering cleared\n" : "; bus mastering read back set\n");
}

/* Record 0051, section 6: a function the Windows 9x boot VxD may still drive, left off for
   the run: its bus mastering cleared, then the core's stop made as of a controller that is
   gone, which touches no register of it and tells its devices absent, so that nothing of
   DOS's is sent to it any more; its memory kept for the run */
void rdcu_hcc_abandon(u32 i, const char *why)
{
    struct RdcuHost *h = &rdcu_hcc[i];
    if (i >= rdcu_hcc_n || h->state != HCC_STARTED) return;
    rdcu_hcc_leave_off(h, why);
    h->dma_kept = 1;
    stop_one(h, 1, 0, 0);
}

u32 rdcu_hcc_hand_take(const u16 *in, u32 n)
{
    u32 k, i, m = 0;
    for (k = 0; k < n && k < RDCU_HAND_MAX; k++)
        for (i = 0; i < rdcu_hcc_n; i++) {
            struct RdcuHost *h = &rdcu_hcc[i];
            if (h->bdf != in[k] || h->off || h->vacant || h->retired || h->cancel == RDCU_CANCEL_GONE || h->state == HCC_FOUND || h->state == HCC_REFUSED) continue;
            rdcu_hcc_leave_off(h, "the hand-over's stop not proven");
            m++;
        }
    return m;
}

/* every controller this image made, freed ones included: one it never made
   (not reached, or refused) was never touched and is not handed on. A
   retained hot-plug stop is handed on only while it still owes routes
   on the original function (sections 4.47.4 and 4.47.6). */
u32 rdcu_hcc_hand_list(struct rdcu_hand_hc *hcs, u32 max)
{
    u32 i, n = 0;
    for (i = 0; i < rdcu_hcc_n && n < max; i++) {
        const struct RdcuHost *h = &rdcu_hcc[i];
        if (h->vacant || (h->retired && !hcc_psw[i].state.Pending) ||
            h->cancel == RDCU_CANCEL_GONE || h->state == HCC_FOUND || h->state == HCC_REFUSED) continue;
        hcs[n].bdf = (u16)h->bdf;
        hcs[n].off = (u8)(h->off != 0);
        hcs[n].kept = (u8)(h->dma_kept || h->mask_owed || h->start_residual || hcc_psw[i].state.Pending);
        n++;
    }
    return n;
}

/* ---- PCI Express hot plug's controllers (design record 0034, sections 5 and
   11.4; record 0002, section 4.47.4; question 1012): what the seam form made
   with UsbAddController and UsbRemoveController, here in the host's table.
   An addition takes a slot a removal freed, else the table's next, and is
   read and started as a controller of the scan is, polled. A removal makes
   the stop order of that controller alone, its gone form where the
   function went, and frees its state, which frees the slot; a controller
   whose memory is kept, or whose work entry did not answer idle, stays in
   its slot for the run, never started again, as the core keeps it. A stop
   that is not a departure leaves the function as the hot plug placed it,
   Memory Space, I/O Space and Bus Master off (rdc-usb-core's rdcutbt.h, the
   ownership), so that a later handle keeps it placed. Work context, from
   the worker between its passes: each entry made here is one of that
   controller alone. */
struct RdcuHost *rdcu_hcc_add(u32 bdf, u32 gen)
{
    struct RdcuHost *h = RDCU_NULL;
    u32 i, cls = rdcu_pci_found(bdf, 8) >> 8, type;
    type = cls == 0x0C0300UL ? HCC_UHCI : cls == 0x0C0310UL ? HCC_OHCI : cls == 0x0C0320UL ? HCC_EHCI :
           cls == 0x0C0330UL ? HCC_XHCI : 4u;
    /* admitted as the seam's UsbAddController admitted it: not a function
       record 0008's table leaves, nor a type the switches leave (rdcu_hc_why;
       record 0002, section 4.27); the AMD-8111's EHCI the EHCI core's create
       refuses itself, as its UsbAddController did */
    if (type > HCC_XHCI ||
        rdcu_hc_why(bdf, cls & 0xFF) != RDCU_HW_TAKEN) return RDCU_NULL;
    for (i = 0; i < rdcu_hcc_n && h == RDCU_NULL; i++)
        if (rdcu_hcc[i].vacant) h = &rdcu_hcc[i];
    if (h == RDCU_NULL) {
        if (rdcu_hcc_n >= RDCU_HCC_MAX) return RDCU_NULL;
        h = &rdcu_hcc[rdcu_hcc_n++];
    }
    for (i = 0; i < rdcu_hcc_n; i++)
        if (rdcu_hcc[i].bdf == bdf) rdcu_hcc[i].pulled = 1;     /* a kept record of what stood there */
    /* nothing of the slot's last holder kept */
    for (i = 0; i < sizeof(*h); i++) ((u8 *)h)[i] = 0;
    hcc_take(h, bdf, type);
    h->hp = 1;
    h->hp_gen = gen;
    if (h->state == HCC_FOUND) start_one(h);
    return h;
}

struct RdcuHost *rdcu_hcc_hp_find(u32 bdf, u32 gen)
{
    u32 i;
    for (i = 0; i < rdcu_hcc_n; i++)
        if (rdcu_hcc[i].hp && rdcu_hcc[i].bdf == bdf && (gen == 0 || rdcu_hcc[i].hp_gen == gen)) return &rdcu_hcc[i];
    return RDCU_NULL;
}

u32 rdcu_hcc_take_out(struct RdcuHost *h, u32 gone)
{
    /* a function never started (its window refused, or its core's create
       refused it) was never written, and is left as it is */
    struct rdcu_hcc_psw *psw = &hcc_psw[h - rdcu_hcc];
    u32 cmd, kept, touched = h->state != HCC_FOUND && h->state != HCC_REFUSED;
    if (gone) {
        h->pulled = 1;
        RdcuSvcWaitCancel(h, RDCU_CANCEL_GONE);
#if RDCU_API_V09
        rdcu_ser_stopping(h, 1);
#endif
    }
    if (h->state == HCC_STARTED || h->state == HCC_MASK_OWED) stop_one(h, gone, 0, 0);
    else if (h->cancel != RDCU_CANCEL_GONE && psw->state.Pending &&
             h->state == HCC_STOPPED && !h->dma_kept)
        (void)RdcuCtlStop(h->ctl, RDCU_FALSE);  /* retry with the core's saved halt proof */
    if (h->cancel == RDCU_CANCEL_GONE) psw_retire(h, psw);
    if (psw->state.Pending) {
        /* Keep this generation until restore or loss. The hot-plug worker
           must not acknowledge a stop or admit a replacement yet. */
        h->retired = 1;
        return 1;
    }
    h->hp = 0;
    kept = h->dma_kept || h->mask_owed || h->state == HCC_STUCK;
    if (!kept) {
        if (h->ctl != RDCU_NULL) {
            rdcu_cls_ctl(h, RDCU_NULL);
            RdcuCtlDestroy(h->ctl);
        }
        h->ctl = RDCU_NULL;
        h->state = HCC_FREED;
        h->vacant = 1;
    } else {
        h->retired = 1;
    }
    if (!psw->retired && touched) {
        cmd = rdcu_pci_found(h->bdf, 4) & 0xFFFF;
        if (cmd != 0xFFFF) rdcu_pci_put(h->bdf, 4, cmd & ~7UL, 2);
    }
    /* what comes to its place is another record's (rdcu_hcc_add); until then one still to be cut
       off is tried again */
    if (gone || bus_off(h)) h->pulled = 1;
    return kept;
}

