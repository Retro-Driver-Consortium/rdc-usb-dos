/* rdcuvnvm.c - the NVMe host of the enhanced mode VxD (record 0010, section 25;
   record 0052, sections 9 to 11). The command core (src/nvme/rdcunvs.c,
   rdcunvc.c) and the block glue (src/nvme/rdcunvb.c) are the DOS driver's; this
   file is what src/dos/rdcunvd.c is to them there.

   Only a controller the DOS driver offers is touched: one it served behind a
   Thunderbolt or USB4 tunnel and stopped clean for Windows' start. It is checked
   again here, and the computer's own drive is refused whatever the offer says
   (admitted() below). Its queues and bounce buffer are DOS's own memory, never
   Windows': a controller that cannot be cut off writes nothing of Windows'.

   Everything runs on the work stack, one thing at a time, but fence(), which
   writes and returns.

   Written new in rdc-usb-dos from record 0052, the NVM Express Base
   Specification and the PCI Express Base Specification (7.5.3.2 and 7.5.3.9,
   the capability's Slot Implemented and Hot-Plug Capable bits); not from
   rdc-nvmewin or USBWIN.

   Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include "rdcuvnvm.h"
#include "rdcuvdsk.h"
#include "rdcuvexe.h"
#include "rdcunvg.h"

#define CLS_NVME        0x010802UL
#define CMD_MEM         0x0002UL
#define CMD_BM          0x0004UL
#define CMD_INTX_OFF    0x0400UL
#define STOP_MS         3000UL
#define SPIN_US         2000UL  /* a wait's busy stalls before the stack parks */
/* A start runs on the work stack, which DOS's disk requests wait for (60 s):
   the controller's own times are held to these, so that two starts end well
   within that and a USB disk's request is not given up for them. A drive that
   takes longer is not served in Windows. */
#define RDY_OFF_MS      4000UL
#define RDY_ON_MS       8000UL
#define ADMIN_MS        15000UL
#define BAR_MOST        0x100000UL

extern RDCU_U32 __cdecl vmm_map_phys(RDCU_U32 phys, RDCU_U32 len);

#ifndef RDCU_VNVM_RD            /* a host test reaches its model here */
#define RDCU_VNVM_RD(bar, off)      (*(volatile u32 *)((volatile u8 *)(bar) + (off)))
#define RDCU_VNVM_WR(bar, off, v)   (*(volatile u32 *)((volatile u8 *)(bar) + (off)) = (v))
#endif

struct rdcu_nvc rdcu_nvc[RDCU_NV_MAXCTL];

static struct {
    u32 n;                      /* controllers taken */
    u32 spun;
    u8 row[RDCU_NV_MAXCTL];     /* its row of the offer */
    u8 cut[RDCU_NV_MAXCTL];     /* read back cut off, or its place seen without it:
                                   not written again, whatever stands there */
} vn;

static u32 cfg(u32 loc, u32 off)
{
    return rdcv_pci_raw(loc >> 8, (loc >> 3) & 31, loc & 7, off);
}

static void cfg_cmd(u32 loc, u32 value)
{
    rdcv_pci_write((u8)(loc >> 8), (u8)((loc >> 3) & 31), (u8)(loc & 7), 4, value, 2);
}

/* the function placed, still there: identity and BAR0. Its place seen without
   it, wherever that is seen, ends every write there: what comes there later is
   not this one. */
static int same_fn(const struct rdcu_nvc *c)
{
    if (vn.cut[c - rdcu_nvc]) return 0;         /* for good, a parked start's too */
    /* one read that differs is not taken for good: looked at again */
    if (cfg(c->loc, 0) != c->fid && (rdcv_udelay(2000), cfg(c->loc, 0) != c->fid)) {
        vn.cut[c - rdcu_nvc] = 1;
        return 0;
    }
    return cfg(c->loc, 0x10) == c->bar_at && (!(c->bar_at & 4) || !cfg(c->loc, 0x14));
}

/* Bus Master off, read back: 1 where Bus Master reads off. Memory Space stays,
   as DOS leaves it (src/dos/rdcunvd.c, fence_cmd). Never another function's. */
static int fence_cmd(struct rdcu_nvc *c)
{
    u32 cmd;
    if (vn.cut[c - rdcu_nvc]) return 1;
    /* never another function's: one of the same model put in its place has its
       registers elsewhere, or none yet */
    if (!same_fn(c)) return 0;
    cmd = cfg(c->loc, 4) & 0xFFFFUL;
    cfg_cmd(c->loc, (cmd & ~CMD_BM) | CMD_INTX_OFF);
    cmd = cfg(c->loc, 4) & 0xFFFFUL;
    if (cmd == 0xFFFFUL || (cmd & CMD_BM)) return 0;
    vn.cut[c - rdcu_nvc] = 1;
    return 1;
}

/* one of its identity there, its window where it was or not, and nothing
   proven cut off: it may still write, and the exit is not told safe */
static int may_write(const struct rdcu_nvc *c)
{
    return !vn.cut[c - rdcu_nvc] && cfg(c->loc, 0) == c->fid;
}

/* Its link turned off at the port above (PCI Express Base Specification
   7.5.3.7, Link Disable), where Bus Master does not read off: only the slot of
   this one controller goes. 1 where the bit reads back and the function stops
   answering, looked at twice. */
static int link_off(struct rdcu_nvc *c)
{
    u32 bus = c->loc >> 8, loc, cap, guard, ctl, type;

    if (!same_fn(c)) return 0;
    for (loc = 0; loc < bus << 8; loc++) {
        if (((cfg(loc, 0x0C) >> 16) & 0x7F) != 1 || cfg(loc, 0) == 0xFFFFFFFFUL ||
            ((cfg(loc, 0x18) >> 8) & 0xFF) != bus)
            continue;
        cap = cfg(loc, 0x34) & 0xFC;
        for (guard = 48; cap >= 0x40 && guard && (cfg(loc, cap) & 0xFF) != 0x10; guard--)
            cap = (cfg(loc, cap) >> 8) & 0xFC;
        if (cap < 0x40 || (cfg(loc, cap) & 0xFF) != 0x10) return 0;
        type = (cfg(loc, cap) >> 20) & 0xF;
        if (type != 4 && type != 6) return 0;   /* a root port or a switch's downstream port */
        ctl = cfg(loc, cap + 0x10) & 0xFFFFUL;
        rdcv_pci_write((u8)(loc >> 8), (u8)((loc >> 3) & 31), (u8)(loc & 7), cap + 0x10, ctl | 0x10, 2);
        if (!(cfg(loc, cap + 0x10) & 0x10) || cfg(c->loc, 0) != 0xFFFFFFFFUL) return 0;
        rdcv_udelay(1000);
        if (cfg(c->loc, 0) != 0xFFFFFFFFUL) return 0;
        vn.cut[c - rdcu_nvc] = 1;
        return 1;
    }
    return 0;
}

/* The command of a request about to be told failed, or told so: disabled and
   cut off, so that it cannot execute after */
static void dead_now(struct rdcu_nvc *c)
{
    if (c->gone || !c->core->svc || !same_fn(c)) return;
    rdcunv_fence_now(c->core);
    (void)fence_cmd(c);
}

int rdcu_nv_given_up(void)
{
    return rdcu_vdisk_given_up();
}

/* ---- the core's services (rdcunvh.h) ---- */

static u32 sv_rd32(void *h, u32 off)
{
    struct rdcu_nvc *c = (struct rdcu_nvc *)h;
    /* a window moved is not read: another may have it by then */
    if (c->gone || !same_fn(c)) return 0xFFFFFFFFUL;
    return RDCU_VNVM_RD(c->bar, off);
}

static void sv_wr32(void *h, u32 off, u32 val)
{
    struct rdcu_nvc *c = (struct rdcu_nvc *)h;
    if (c->gone || !same_fn(c)) return;
    RDCU_VNVM_WR(c->bar, off, val);
}

static void sv_stall(void *h, u32 us)
{
    (void)h;
    if (us < 1000UL) {
        rdcv_udelay(us);
        vn.spun += us;
        if (vn.spun < SPIN_US) return;
        us = 1000UL;
    }
    vn.spun = 0;
    (void)rdcu_exec_wait(NULL, 0, us / 1000UL, NULL);
}

static u32 sv_ms(void *h)
{
    (void)h;
    return rdcv_ms();
}

static void sv_log(void *h, const char *fmt, ...)
{
    (void)h;
    rdcv_log(fmt);
}

static const struct rdcunv_svc svc = { sv_rd32, sv_wr32, sv_stall, sv_ms, sv_log, NULL };

/* ---- admission ---- */

/* Whether a bridge above bus is a port whose slot takes a card while the
   computer runs (PCI Express Base Specification 7.5.3.2, Slot Implemented;
   7.5.3.9, Hot-Plug Capable), as a tunnel's port is. */
static int behind_hot_plug(u32 bus)
{
    u32 depth, up, dev, fn, loc, hdr, cap, guard;

    for (depth = 0; bus != 0 && depth < 32; depth++) {
        for (up = 0; up < bus; up++)
            for (dev = 0; dev < 32; dev++)
                for (fn = 0; fn < 8; fn++) {
                    loc = up << 8 | dev << 3 | fn;
                    if (cfg(loc, 0) == 0xFFFFFFFFUL) {
                        if (fn == 0) break;
                        continue;
                    }
                    hdr = (cfg(loc, 0x0C) >> 16) & 0xFF;
                    if ((hdr & 0x7F) == 1 && ((cfg(loc, 0x18) >> 8) & 0xFF) == bus) goto found;
                    if (fn == 0 && !(hdr & 0x80)) break;
                }
        return 0;
found:
        if ((cfg(loc, 4) >> 16) & 0x10) {
            cap = cfg(loc, 0x34) & 0xFC;
            for (guard = 48; cap >= 0x40 && guard; guard--) {
                if ((cfg(loc, cap) & 0xFF) == 0x10) {
                    if ((cfg(loc, cap) & 0x01000000UL) && (cfg(loc, cap + 0x14) & 0x40)) return 1;
                    break;
                }
                cap = (cfg(loc, cap) >> 8) & 0xFC;
            }
        }
        bus = loc >> 8;
    }
    return 0;
}

/* The offered row against the machine: 0 and a reason where it is not to be
   touched. Read only. */
static const char *refused(const RDHO_NVME *r, u32 generation)
{
    u32 loc = r->bdf, b0, cmd;

    if (r->flags || r->generation != generation) return "not this offer's row";
    if (!r->bar0 || (r->bar0 & 0xFFFUL) || r->barlen < 0x1000UL || r->barlen > BAR_MOST ||
        r->bar0 > 0xFFFFFFFFUL - r->barlen)
        return "no register window";
    if (!r->pages_pa || !r->bounce_pa || ((r->pages_pa | r->bounce_pa) & 0xFFFUL)) return "no memory for it";
    if ((loc >> 8) == 0) return "on the computer's own bus: its own drive is never taken";
    if (cfg(loc, 0) != ((u32)r->device << 16 | r->vendor) || cfg(loc, 8) != r->class_rev ||
        (r->class_rev >> 8) != CLS_NVME)
        return "not the function offered";
    b0 = cfg(loc, 0x10);
    if ((b0 & 1) || (b0 & ~0xFUL) != r->bar0 || ((b0 & 6) == 4 && cfg(loc, 0x14))) return "its BAR0 differs";
    if (!behind_hot_plug(loc >> 8)) return "behind no hot plug port: taken as the computer's own drive";
    cmd = cfg(loc, 4) & 0xFFFFUL;
    if (cmd == 0xFFFFUL || (cmd & CMD_BM)) return "Bus Master is on: not stopped";
    return NULL;
}

static void prepare(const volatile RDHO_BLOCK *block)
{
    u32 i, cmd, bar, pages, bounce_at, cc;
    const char *why;

    vn.n = vn.spun = 0;
    rdcu_nvb_forget();
    rdcunv_zero(vn.cut, sizeof(vn.cut));
    rdcunv_zero(rdcu_nvc, sizeof(rdcu_nvc));
    for (i = 0; i < RDHO_NVME_MAX && vn.n < RDCU_NV_MAXCTL; i++) {
        const RDHO_NVME r = rdcu_offered.nvme[i];
        struct rdcu_nvc *c = &rdcu_nvc[vn.n];
        u8 *p;

        if (r.bdf == RDHO_NVME_NONE) continue;
        if (i != 0 && r.bdf == rdcu_offered.nvme[0].bdf) continue;
        why = refused(&r, block->header.generation);
        if (why != NULL) {
            kprintf("nvme: a controller not served: %s\n", why);
            continue;
        }
        bar = vmm_map_phys(r.bar0, r.barlen);
        pages = vmm_map_phys(r.pages_pa, RDCU_NV_PAGES * RDCU_NV_PAGE_BYTES);
        bounce_at = vmm_map_phys(r.bounce_pa, RDCU_NV_BOUNCE_BYTES);
        c->core = (struct rdcunv_ctl *)kmalloc_align(rdcunv_ctl_size(), 8);
        if (bar == 0xFFFFFFFFUL || pages == 0xFFFFFFFFUL || bounce_at == 0xFFFFFFFFUL || c->core == NULL) {
            kprintf("nvme: a controller not served: no room for it\n");
            continue;
        }
        rdcunv_zero(c->core, rdcunv_ctl_size());        /* no services before the attach */
        c->loc = r.bdf;
        c->fid = (u32)r.device << 16 | r.vendor;
        /* the address mapped, so that a BAR moved since is seen (same_fn) */
        c->bar_at = r.bar0 | (cfg(r.bdf, 0x10) & 0xFUL);
        c->bar = (volatile void *)bar;
        c->barlen = r.barlen;
        p = (u8 *)pages;
        c->mem.asq = p;
        c->mem.acq = p + 0x1000;
        c->mem.iosq = p + 0x2000;
        c->mem.iocq = p + 0x3000;
        c->mem.prp = p + 0x4000;
        c->mem.id = p + 0x5000;
        c->mem.asq_pa = r.pages_pa;
        c->mem.acq_pa = r.pages_pa + 0x1000;
        c->mem.iosq_pa = r.pages_pa + 0x2000;
        c->mem.iocq_pa = r.pages_pa + 0x3000;
        c->mem.prp_pa = r.pages_pa + 0x4000;
        c->mem.id_pa = r.pages_pa + 0x5000;
        c->mem.bounce = (void *)bounce_at;
        c->mem.bounce_pa = r.bounce_pa;
        /* Memory Space on to read CC: DOS left it disabled, else it is not stopped */
        if (!same_fn(c)) continue;      /* replaced since it was judged: not written */
        cmd = cfg(c->loc, 4) & 0xFFFFUL;
        cfg_cmd(c->loc, cmd | CMD_MEM | CMD_INTX_OFF);
        cc = same_fn(c) ? RDCU_VNVM_RD(c->bar, 0x14) : 0xFFFFFFFFUL;
        if (cc == 0xFFFFFFFFUL || (cc & 1)) {
            if (same_fn(c)) cfg_cmd(c->loc, cmd);      /* put back only where it was read */
            kprintf("nvme: a controller not served: still enabled\n");
            continue;
        }
        c->closed = 1;
        c->state = RDCU_NV_PLACED;
        vn.row[vn.n] = (u8)i;
        vn.n++;
    }
}

/* ---- the block glue's side (rdcunvg.h) ---- */

int rdcu_nv_own(struct rdcu_nvc *c)
{
    if (c->closed || c->gone || c->state != RDCU_NV_LIVE) return 0;
    c->owner = RDCU_NV_OWN_REQ;
    return 1;
}

void rdcu_nv_release(struct rdcu_nvc *c)
{
    c->owner = RDCU_NV_OWN_NONE;
}

/* Disabled and cut off, its disks to be taken out: nothing of its memory is
   used again. */
static void retire(struct rdcu_nvc *c, const char *why)
{
    c->closed = 1;
    c->state = RDCU_NV_DEAD;
    c->owner = RDCU_NV_OWN_NONE;
    rdcu_nvb_away(c, why);
    /* the core is not attached where the start failed before it */
    if (!c->gone && c->core->svc && same_fn(c)) rdcunv_fence_now(c->core);
    /* configuration space may answer where the registers do not: cut off too */
    if (!fence_cmd(c) && !c->gone) kprintf("nvme: a controller NOT cut off from memory\n");
}

void rdcu_nv_lost(struct rdcu_nvc *c)
{
    if (c->gone) return;
    if (c->state == RDCU_NV_LIVE) rdcu_nvb_unsafe(c);   /* gone with no stop of it */
    if (c->writing) kprintf("nvme: a write in flight may not have reached the disk\n");
    if (same_fn(c)) (void)fence_cmd(c);         /* there still, only silent */
    c->gone = 1;
    retire(c, "gone");
}

int rdcu_nv_hung(struct rdcu_nvc *c)
{
    c->owner = RDCU_NV_OWN_NONE;
    if (c->core->Gone) {
        rdcu_nv_lost(c);
        return 0;
    }
    if (c->closed || c->state != RDCU_NV_LIVE) {
        dead_now(c);
        return 0;
    }
    if (c->writing) kprintf("nvme: a write in flight may not have reached the disk\n");
    /* the reset disables the controller before its queues are used again; a
       second hang within 60 s gets none */
    if (rdcunv_hang(c->core) == RDCUNV_OK && rdcunv_reset(c->core) == RDCUNV_OK) {
        kprintf("nvme: a command hung: the controller reset\n");
        rdcu_nvb_resync(c);
        return 1;
    }
    if (c->core->Gone) rdcu_nv_lost(c);
    else retire(c, "removed");
    return 0;
}

/* ---- the part ---- */

static struct blkdev *disk(unsigned i)
{
    struct rdcu_nvd *n;
    if (i >= RDCU_VNVM_DISKS) return NULL;
    n = &rdcu_nvc[i / RDCUNV_MAXNS].disk[i % RDCUNV_MAXNS];
    return n->reg && !n->out ? &n->d : NULL;
}

/* the disks a retired controller or a resync put out, and those a resync made */
static void settle_disks(struct rdcu_nvc *c)
{
    u32 k;
    for (k = 0; k < c->nd; k++) {
        struct rdcu_nvd *n = &c->disk[k];
        if (n->out) {
            if (n->reg) blk_unregister(&n->d);
            n->reg = n->out = n->used = 0;
        } else if (n->used && !n->reg && c->state == RDCU_NV_LIVE) {
            if (blk_register(&n->d) < 0) {
                retire(c, "not served");
                return;
            }
            n->reg = 1;
            rdcu_nvb_served(c);
            rdcu_vsto_nvme(&n->d, (u32)(c - rdcu_nvc) * RDCUNV_MAXNS + k);
        }
    }
}

static void start(struct rdcu_nvc *c)
{
    u32 cmd;
    int rc;

    c->state = RDCU_NV_STARTING;
    if (!same_fn(c)) {
        c->gone = 1;
        c->state = RDCU_NV_DEAD;
        return;
    }
    cmd = cfg(c->loc, 4) & 0xFFFFUL;
    cfg_cmd(c->loc, (cmd & ~CMD_BM) | CMD_MEM | CMD_INTX_OFF);
    cmd = cfg(c->loc, 4) & 0xFFFFUL;
    if (cmd == 0xFFFFUL || (cmd & CMD_BM) || !(cmd & CMD_MEM)) {
        retire(c, "not served");
        return;
    }
    rc = rdcunv_attach(c->core, &svc, c, c->barlen, &c->mem);
    if (rc == RDCUNV_OK) {
        if (c->core->ReadyMs > RDY_OFF_MS) c->core->ReadyMs = RDY_OFF_MS;
        if (c->core->EnableMs > RDY_ON_MS) c->core->EnableMs = RDY_ON_MS;
        rdcunv_deadline(c->core, ADMIN_MS);
        rc = rdcunv_quiet(c->core);
    }
    if (rc == RDCUNV_OK) {
        /* disabled first, and only then let master the bus: the function
           looked at again, the calls above may have parked */
        if (!same_fn(c)) {
            retire(c, "not served");
            return;
        }
        cfg_cmd(c->loc, (cfg(c->loc, 4) & 0xFFFFUL) | CMD_BM);
        rc = rdcunv_start(c->core);
    }
    rdcunv_deadline(c->core, 0);
    if (rc != RDCUNV_OK || c->core->Gone) {
        kprintf("nvme: a controller did not start (%d)\n", rc);
        if (c->core->Gone) c->gone = 1;
        retire(c, "not served");
        return;
    }
    if (rdcu_nvb_make(c) == 0) {
        retire(c, "not served");
        return;
    }
    c->closed = 0;
    c->state = RDCU_NV_LIVE;
    settle_disks(c);
}

static void service(void)
{
    u32 i;
    for (i = 0; i < vn.n; i++) {
        struct rdcu_nvc *c = &rdcu_nvc[i];
        if (c->state == RDCU_NV_PLACED) start(c);
        if (c->state == RDCU_NV_LIVE) {
            (void)same_fn(c);
            if (vn.cut[i]) rdcu_nv_lost(c);     /* departed */
        }
        settle_disks(c);
    }
}

static int busy(void)
{
    u32 i;
    for (i = 0; i < vn.n; i++)
        if (rdcu_nvc[i].state == RDCU_NV_PLACED) return 1;
    return 0;
}

/* Windows' exit: each disk's cache written, the controller shut down and cut
   off. DOS starts it again from disabled. A drive whose data may be lost is
   marked in DOS's row of it, and the exit goes on: USB comes back to DOS.
   0 only where a controller is not proven stopped, so that it may still write
   to memory: not disabled, Bus Master not read off and its link not turned
   off. */
static int stop(void)
{
    u32 i, k;
    int safe = 1;
    for (i = 0; i < vn.n; i++) {
        struct rdcu_nvc *c = &rdcu_nvc[i];
        int out = RDCUNV_OUT_GONE, stopped = 0;

        if (c->state == RDCU_NV_PLACED) continue;       /* never let master the bus */
        if (c->state == RDCU_NV_LIVE) {
            rdcunv_deadline(c->core, STOP_MS / 2);
            for (k = 0; k < c->nd; k++)
                if (c->disk[k].used && !c->disk[k].out && rdcunv_flush(c->core, c->disk[k].nsid) != RDCUNV_OK) {
                    kprintf("nvme: a disk's cache was not written\n");
                    rdcu_nvb_unsafe(c);
                }
            rdcunv_deadline(c->core, 0);
            c->closed = 1;
            c->state = RDCU_NV_STOPPED;
            if (!c->core->Gone) (void)rdcunv_stop(c->core, STOP_MS, &out);
            if (out == RDCUNV_OUT_NOTCONF && same_fn(c)) rdcunv_fence_now(c->core);
            if (out != RDCUNV_OUT_CLEAN) rdcu_nvb_unsafe(c);    /* a shutdown not confirmed */
        }
        if (c->core->svc && !c->gone && same_fn(c)) stopped = rdcunv_disabled(c->core);
        if (!fence_cmd(c) && may_write(c) && !stopped && !link_off(c)) {
            kprintf("nvme: a controller NOT cut off from memory\n");
            safe = 0;                   /* still mastering */
        }
        if (rdcu_nvb_is_unsafe(c)) rdcu_nvme_rows[vn.row[i]].flags |= RDHO_NVME_UNSAFE;
    }
    return safe;
}

/* the forwarder gave a request up and has told DOS so: the command of it still
   out is not let execute */
static void given_up(void)
{
    u32 i;
    for (i = 0; i < vn.n; i++)
        if (rdcu_nvc[i].owner == RDCU_NV_OWN_REQ) {
            if (rdcu_nvc[i].writing) rdcu_nvb_unsafe(&rdcu_nvc[i]);
            dead_now(&rdcu_nvc[i]);
        }
}

static void fence(void)
{
    u32 i;
    for (i = 0; i < vn.n; i++) {
        struct rdcu_nvc *c = &rdcu_nvc[i];
        /* one not started was left disabled by DOS: only Memory Space is on */
        if (c->state == RDCU_NV_FREE || vn.cut[i] || !same_fn(c)) continue;
        c->closed = 1;
        if (c->state != RDCU_NV_PLACED && c->core->svc && same_fn(c)) rdcunv_fence_now(c->core);
        (void)fence_cmd(c);
    }
}

static const struct rdcu_vnvm_part part = { prepare, service, busy, disk, stop, fence, given_up };

const struct rdcu_vnvm_part *rdcu_vnvm_get(void)
{
    return &part;
}
