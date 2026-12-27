/* rdcutbd.c - RDCUCORE.BIN: the Thunderbolt and USB4 host interfaces and the
   PCI Express hot plug ports found in the scan of PCI, and the hot plug's
   grant (design record 0034, sections 2 and 5; roadmap tasks 10.1 and 10.8).

   Written new in rdc-usb-dos; not from WINUSB. WINUSB 1.2's tbt_start and
   pcihp_init (src/core/tbt.c 972-995, src/core/pcihp.c) were read for the
   rule of the grant and are not copied here. Which function is a host
   interface is rdc-usb-core's tier A's to say (TbtHwMatch, src/usb4/tbt_hw.c);
   this file keeps no list of its own.

   Pure: nothing is written, the configuration space is read through the
   caller's function. Compiled with rdc-usb-core's src/include and src/usb4
   and not with src/dos (record 0034, section 3.1); built also for the build
   host against tests/dos-host/tbdmodel.c. */
#include "tbt_hw.h"
#include "rdcutbd.h"

/* PCI Express Base Specification, section 7.5.3: the capability's id, the
   PCI Express Capabilities register (cap + 2) and Slot Capabilities
   (cap + 14h). */
#define PCI_CAP_ID_EXP      0x10UL
#define EXP_TYPE(caps)      (((caps) >> 4) & 0xFUL)     /* Device/Port Type */
#define EXP_TYPE_ROOT       4UL
#define EXP_TYPE_DOWN       6UL
#define EXP_SLOT_IMPL       0x0100UL                    /* Slot Implemented */
#define SLOT_HP_CAPABLE     0x0040UL                    /* Hot-Plug Capable */
#define CAPS_MAX            48u                         /* (100h - 40h) / 4: a list that loops ends */

static unsigned long hdr_type(rdcu_tbd_read rd, void *ctx, unsigned long loc)
{
    return (rd(ctx, loc, 0x0C) >> 16) & 0x7FUL;
}

/* The offset of the PCI Express capability, or 0. */
static unsigned exp_cap(rdcu_tbd_read rd, void *ctx, unsigned long loc)
{
    unsigned long v;
    unsigned at, k;

    if (!(rd(ctx, loc, 0x04) & 0x00100000UL)) {
        return 0;                       /* Status: no capabilities list */
    }
    at = (unsigned)(rd(ctx, loc, 0x34) & 0xFCUL);
    for (k = 0; k < CAPS_MAX && at >= 0x40; k++) {
        v = rd(ctx, loc, at);
        if (v == 0xFFFFFFFFUL) {
            return 0;
        }
        if ((v & 0xFFUL) == PCI_CAP_ID_EXP) {
            return at;
        }
        at = (unsigned)((v >> 8) & 0xFCUL);
    }
    return 0;
}

static void take_host(struct rdcu_tbd *t, unsigned long loc, unsigned long id,
                      unsigned long cls, rdcu_tbd_read rd, void *ctx,
                      const TBT_HW_PROFILE *hw)
{
    struct rdcu_tbd_host *h;
    unsigned long b0;

    t->seen_hosts++;
    if (t->nhosts >= RDCU_TBD_HOSTS_MAX) {
        return;
    }
    h = &t->host[t->nhosts++];
    h->loc = loc;
    h->id = id;
    h->cls = cls;
    h->subsys = rd(ctx, loc, 0x2C);
    h->name = hw->Name;
    b0 = rd(ctx, loc, 0x10);
    h->bar0 = b0 & ~0xFUL;
    if ((b0 & 1UL) == 0 && (b0 & 6UL) == 4UL && rd(ctx, loc, 0x14) != 0) {
        h->why = RDCU_TBD_BAR_ABOVE;    /* a 64-bit BAR with a nonzero upper half */
        return;
    }
    if ((b0 & 1UL) != 0 || (b0 & 6UL) == 2UL || (b0 & 6UL) == 6UL || h->bar0 == 0) {
        h->why = RDCU_TBD_BAR_NONE;     /* an I/O BAR, a reserved type, or no address */
        return;
    }
    h->why = RDCU_TBD_OK;
    t->served++;
}

void rdcu_tbd_scan(struct rdcu_tbd *t, const unsigned long *locs, unsigned n,
                   rdcu_tbd_read rd, void *ctx)
{
    unsigned i, cap;
    unsigned long loc, id, cls, type, exp, slot;
    const TBT_HW_PROFILE *hw;

    t->nhosts = t->seen_hosts = t->served = 0;
    t->nports = t->seen_ports = 0;
    for (i = 0; i < n; i++) {
        loc = locs[i];
        id = rd(ctx, loc, 0x00);
        if ((id & 0xFFFFUL) == 0xFFFFUL) {
            continue;
        }
        type = hdr_type(rd, ctx, loc);
        cls = rd(ctx, loc, 0x08) >> 8;
        if (type == 0) {
            hw = TbtHwMatch(id & 0xFFFFUL, id >> 16, cls, FALSE);
            if (hw != NULL) {
                take_host(t, loc, id, cls, rd, ctx, hw);
            }
            continue;
        }
        if (type != 1) {
            continue;
        }
        cap = exp_cap(rd, ctx, loc);
        if (cap == 0) {
            continue;
        }
        if (cap > 0xE8u) {
            continue;                   /* Slot Capabilities would lie past FCh */
        }
        exp = rd(ctx, loc, cap) >> 16;
        slot = rd(ctx, loc, cap + 0x14);
        if ((EXP_TYPE(exp) != EXP_TYPE_ROOT && EXP_TYPE(exp) != EXP_TYPE_DOWN) ||
            !(exp & EXP_SLOT_IMPL) || slot == 0xFFFFFFFFUL || !(slot & SLOT_HP_CAPABLE)) {
            continue;
        }
        t->seen_ports++;
        if (t->nports < RDCU_TBD_PORTS_MAX) {
            t->port[t->nports++] = loc;
        }
    }
}

unsigned rdcu_tbd_grant(const struct rdcu_tbd *t, int pcihp, int notb, unsigned long *out)
{
    unsigned i;

    if (!pcihp && (notb || t->served == 0)) {
        return 0;
    }
    for (i = 0; i < t->nports; i++) {
        out[i] = t->port[i];
    }
    return t->nports;
}
