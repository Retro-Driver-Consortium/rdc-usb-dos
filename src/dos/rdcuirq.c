/* rdcuirq.c - RDCUCORE.BIN: which controller's interrupt line could be used
   (design record 0004, section 5.2), and the interrupt stub's decisions in C.

   Written new in rdc-usb-dos; not from WINUSB. WINUSB 1.2 decides the same
   question in its core (usb.c, usb_irq_setup, irq_level, irq_shared), which
   was read for the rules and is not copied here.

   Stage 1 of record 0004: the table is built and logged, and no line is
   hooked. Every function here runs inside a call into the image, interrupts
   off. Built also for the build host with RDCU_IRQ_MODEL defined, against a
   model of the configuration ports, the PICs and the edge/level registers
   (tests/dos-host/irqmodel.c). */
#ifdef RDCU_IRQ_MODEL
#include "irqmodel.h"
#else
#include "rdcucpu.h"
#endif
#include "rdcuirq.h"

/* Configuration mechanism #1. The address register is saved and put back
   around every access: the interrupted code may be between its own write of
   CF8h and its access of CFCh. A write is as wide as it is asked, so that a
   write of the command register (offset 4, 16 bits) never reaches the status
   register above it, whose bits clear when 1 is written. */
static u32 cfg_rd(const struct rdcu_irq_ops *o, u32 bus, u32 dev, u32 fn, u32 off, u32 size)
{
    u32 save = o->in32(0xCF8), v;
    o->out32(0xCF8, 0x80000000UL | (bus << 16) | (dev << 11) | (fn << 8) | (off & 0xFC));
    v = o->in32(0xCFC) >> ((off & 3) * 8);
    o->out32(0xCF8, save);
    if (size == 1) v &= 0xFF;
    else if (size == 2) v &= 0xFFFF;
    return v;
}

static void cfg_wr16(const struct rdcu_irq_ops *o, u32 bus, u32 dev, u32 fn, u32 off, u32 v)
{
    u32 save = o->in32(0xCF8);
    o->out32(0xCF8, 0x80000000UL | (bus << 16) | (dev << 11) | (fn << 8) | (off & 0xFC));
    o->out16(0xCFC + (off & 2), v & 0xFFFF);
    o->out32(0xCF8, save);
}

/* calls each function present on buses 0 to last_bus; stops when f returns non-zero */
typedef u32 (*fn_visit)(const struct rdcu_irq_ops *o, void *ctx, u32 bus, u32 dev, u32 fn);

static void each_fn(const struct rdcu_irq_ops *o, u32 last_bus, fn_visit f, void *ctx)
{
    u32 bus, dev, fn;
    for (bus = 0; bus <= last_bus && bus < 256; bus++)
        for (dev = 0; dev < 32; dev++)
            for (fn = 0; fn < 8; fn++) {
                u32 id = cfg_rd(o, bus, dev, fn, 0, 4);
                if (id == 0xFFFFFFFFUL || id == 0) {
                    if (fn == 0) break;
                    continue;
                }
                if (f(o, ctx, bus, dev, fn)) return;
                if (fn == 0 && !(cfg_rd(o, bus, dev, 0, 0x0E, 1) & 0x80)) break;
            }
}

struct scan {
    struct rdcu_irq_table *t;
    u32 leave;
    struct rdcu_irq_hc *h;              /* the controller whose sharers are looked for */
};

/* MSI and MSI-X enabled, from the capability list: bit 0 and bit 1 */
static u32 msi_state(const struct rdcu_irq_ops *o, u32 bus, u32 dev, u32 fn)
{
    u32 off, guard = 48, r = 0;
    if (!(cfg_rd(o, bus, dev, fn, 6, 2) & 0x10)) return 0;
    off = cfg_rd(o, bus, dev, fn, 0x34, 1) & 0xFC;
    while (off >= 0x40 && guard--) {
        u32 id = cfg_rd(o, bus, dev, fn, off, 1);
        if (id == 0x05 && (cfg_rd(o, bus, dev, fn, off + 2, 2) & 1)) r |= 1;
        if (id == 0x11 && (cfg_rd(o, bus, dev, fn, off + 2, 2) & 0x8000)) r |= 2;
        off = cfg_rd(o, bus, dev, fn, off + 1, 1) & 0xFC;
    }
    return r;
}

static u32 is_usb(const struct rdcu_irq_ops *o, u32 bus, u32 dev, u32 fn, u32 leave, u32 *pi)
{
    u32 cls = cfg_rd(o, bus, dev, fn, 8, 4) >> 8;
    *pi = cls & 0xFF;
    if ((cls >> 8) != 0x0C03) return 0;
    return (*pi == 0x00 || *pi == 0x10 || *pi == 0x20 || *pi == 0x30) && !rdcu_hc_left(leave, *pi);
}

u32 rdcu_hc_leave(u32 opts)
{
    return ((opts & OPT_NOUHCI) ? 1u : 0u) | ((opts & OPT_NOOHCI) ? 2u : 0u) |
           ((opts & OPT_NOEHCI) ? 4u : 0u) | ((opts & OPT_NOXHCI) ? 8u : 0u);
}

u32 rdcu_hc_left(u32 leave, u32 type)
{
    return (type & 0x0F) == 0 && type <= 0x30 && (leave & (1u << (type >> 4))) != 0;
}

const char *rdcu_hc_switch(u32 type)
{
    static const char *const sw[4] = { "/NOUHCI", "/NOOHCI", "/NOEHCI", "/NOXHCI" };
    return (type & 0x0F) == 0 && type <= 0x30 ? sw[type >> 4] : "?";
}

static u32 add_hc(const struct rdcu_irq_ops *o, void *ctx, u32 bus, u32 dev, u32 fn)
{
    struct scan *s = (struct scan *)ctx;
    struct rdcu_irq_table *t = s->t;
    struct rdcu_irq_hc *h;
    u32 pi, cmd;
    if (!is_usb(o, bus, dev, fn, s->leave, &pi)) return 0;
    if (t->nhc >= RDCU_IRQ_MAXHC) {
        t->more++;
        return 0;
    }
    h = &t->hc[t->nhc++];
    h->bus = (u8)bus;
    h->dev = (u8)dev;
    h->fn = (u8)fn;
    h->type = (u8)pi;
    h->pin = (u8)cfg_rd(o, bus, dev, fn, 0x3D, 1);
    h->line = (u8)cfg_rd(o, bus, dev, fn, 0x3C, 1);
    h->msi = (u8)msi_state(o, bus, dev, fn);
    /* INTx disable: written, read back, and the register put back as found */
    cmd = cfg_rd(o, bus, dev, fn, 4, 2);
    h->command = (u16)cmd;
    cfg_wr16(o, bus, dev, fn, 4, cmd | 0x0400);
    h->keeps_intx = (u8)((cfg_rd(o, bus, dev, fn, 4, 2) & 0x0400) ? 1 : 0);
    cfg_wr16(o, bus, dev, fn, 4, cmd);
    return 0;
}

static u32 find_sharer(const struct rdcu_irq_ops *o, void *ctx, u32 bus, u32 dev, u32 fn)
{
    struct scan *s = (struct scan *)ctx;
    struct rdcu_irq_hc *h = s->h;
    u32 i;
    if (bus == h->bus && dev == h->dev && fn == h->fn) return 0;
    if (cfg_rd(o, bus, dev, fn, 0x3D, 1) == 0) return 0;
    if (cfg_rd(o, bus, dev, fn, 0x3C, 1) != h->line) return 0;
    for (i = 0; i < s->t->nhc; i++) {
        const struct rdcu_irq_hc *g = &s->t->hc[i];
        if (g->bus == bus && g->dev == dev && g->fn == fn) {
            h->ours++;
            return 0;
        }
    }
    if (h->sharer == 0xFFFF) h->sharer = (u16)((bus << 8) | (dev << 3) | fn);
    return 0;
}

void rdcu_irq_scan(const struct rdcu_irq_ops *ops, struct rdcu_irq_table *t, u32 last_bus, u32 poll_only, u32 leave)
{
    struct scan s;
    u32 i;
    t->nhc = 0;
    t->more = 0;
    t->elcr = ops->in8(0x4D0) | (ops->in8(0x4D1) << 8);
    t->elcr_ok = (t->elcr & 0x2107) == 0;       /* lines 0, 1, 2, 8 and 13 can only be edge */
    t->imr = ops->in8(0x21) | (ops->in8(0xA1) << 8);
    s.t = t;
    s.leave = leave;
    s.h = 0;
    each_fn(ops, last_bus, add_hc, &s);
    t->all = t->nhc != 0 && t->more == 0;
    for (i = 0; i < t->nhc; i++) {
        struct rdcu_irq_hc *h = &t->hc[i];
        u32 line = h->line;
        h->sharer = 0xFFFF;
        h->ours = 0;
        h->masked = 0;
        h->level = 0;
        h->vector = 0;
        if (line <= 15) {
            h->masked = (u8)((t->imr >> line) & 1);
            h->level = (u8)((t->elcr >> line) & 1);
            h->vector = ops->vector(line < 8 ? 0x08 + line : 0x70 + line - 8);
            s.h = h;
            each_fn(ops, last_bus, find_sharer, &s);
        }
        if (poll_only) h->why = RDCU_IRQ_SWITCH;
        else if (h->pin == 0) h->why = RDCU_IRQ_NOPIN;
        else if (line < 3 || line > 15 || line == 8 || line == 13) h->why = RDCU_IRQ_NOLINE;
        else if (!t->elcr_ok) h->why = RDCU_IRQ_NOELCR;
        else if (!h->level) h->why = RDCU_IRQ_EDGE;
        else if (h->msi) h->why = RDCU_IRQ_MSI;
        else if (h->sharer != 0xFFFF && !h->keeps_intx) h->why = RDCU_IRQ_SHARED;
        else if (h->sharer != 0xFFFF && (h->command & 0x0400)) h->why = RDCU_IRQ_DISABLED;
        else if (h->sharer != 0xFFFF && h->masked) h->why = RDCU_IRQ_SHMASKED;
        else if (line == 14 || line == 15) h->why = RDCU_IRQ_IDE;
        else if (!h->masked && h->sharer == 0xFFFF) h->why = RDCU_IRQ_INUSE;
        else if (h->vector == 0) h->why = RDCU_IRQ_NOVECTOR;
        else h->why = RDCU_IRQ_USED;
        if (h->why != RDCU_IRQ_USED) t->all = 0;
    }
}

const char *rdcu_irq_why(u32 why)
{
    static const char *const text[RDCU_IRQ_NWHY] = {
        "could be used",
        "the switch for polling only",
        "the function has no interrupt pin",
        "no line assigned",
        "the edge/level registers do not read as such",
        "the line is edge triggered",
        "MSI or MSI-X is enabled",
        "the controller cannot disable INTx on the shared line",
        "line 14 or 15, the IDE lines",
        "the line was unmasked as found: in use",
        "the line's vector is null",
        "INTx was disabled as found on the shared line",
        "the shared line was masked as found: the other function has no handler",
    };
    return why < RDCU_IRQ_NWHY ? text[why] : "?";
}

u32 rdcu_irq_owned(u32 command, u32 status)
{
    return (status & 0x0008) && !(command & 0x0400);
}

u32 rdcu_irq_spurious(u32 line, u32 isr1, u32 isr2)
{
    if (line == 7 && !(isr1 & 0x80)) return 1;
    if (line == 15 && !(isr2 & 0x80)) return 2;
    return 0;
}

/* ---- Stage 4 (record 0004, sections 5.3 to 5.10 and 14) ----

   Every function below runs inside a call into the image, interrupts off, or
   for rdcu_irq_stub in the model test as the stub runs. The PIC's ports are
   reached through c, so that the model sees each write and its order. An
   exclusive line was masked as found. Section 15 covers shared lines. */

struct rdcu_irq_state rdcu_irq;

static void pic_mask(const struct rdcu_irq_core *c, u32 line)
{
    u32 port = line < 8 ? 0x21 : 0xA1;
    c->out8(port, c->in8(port) | (1u << (line & 7)));
}

static void pic_unmask_line(const struct rdcu_irq_core *c, u32 line)
{
    u32 port = line < 8 ? 0x21 : 0xA1;
    c->out8(port, c->in8(port) & ~(1u << (line & 7)) & 0xFF);
}

/* the line unmasked, and the cascade (line 2 of the first PIC) where it is
   masked, as it must be open for a line of the second PIC to arrive */
static void pic_unmask(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 line)
{
    pic_unmask_line(c, line);
    if (line >= 8 && (c->in8(0x21) & 0x04)) {
        c->out8(0x21, c->in8(0x21) & ~0x04u & 0xFF);
        s->b->casc = 1;
        s->casc_imr = c->in8(0xA1) & 0xFF;      /* what was masked behind it then */
    }
}

/* OCW2 specific EOI names the input. A peer still asserting after
   this write can be delivered again and chained on that new delivery. */
static void pic_eoi_shared(const struct rdcu_irq_core *c, u32 line)
{
    if (line >= 8) {
        u32 isr;
        c->out8(0xA0, 0x60 | (line & 7));
        c->out8(0xA0, 0x0B);
        isr = c->in8(0xA0);
        c->out8(0xA0, 0x0A);
        if (isr) return;
    }
    c->out8(0x20, 0x60 | (line >= 8 ? 2 : line));
}

/* the end of interrupt: for a line of the second PIC to it first, then to
   the first PIC for the cascade */
static void pic_eoi(const struct rdcu_irq_core *c, u32 line)
{
    if (line >= 8) c->out8(0xA0, 0x20);
    c->out8(0x20, 0x20);
}

static u32 irq_slot(const struct rdcu_irq_state *s, u32 bdf)
{
    u32 k;
    for (k = 0; k < s->nadm; k++)
        if (s->adm[k] == bdf) break;
    return k;
}

static u32 ctl_n(const struct rdcu_irq_core *c)
{
    u32 n = c->count();
    return n < RDCU_IRQ_MAXCTL ? n : RDCU_IRQ_MAXCTL;
}

static u32 shared(const struct rdcu_irq_block *b, u32 line)
{
    return b->shared & (1u << line);
}

static u32 irq_command(const struct rdcu_irq_ops *o, u32 bdf)
{
    return cfg_rd(o, bdf >> 8, (bdf >> 3) & 31, bdf & 7, 4, 4);
}

static void write_command(const struct rdcu_irq_ops *o, u32 bdf, u32 command)
{
    cfg_wr16(o, bdf >> 8, (bdf >> 3) & 31, bdf & 7, 4, command);
}

/* Report a write that could not be confirmed. Already closed gates keep their owner. */
static u32 quiet(struct rdcu_irq_block *b, const struct rdcu_irq_ops *o, u32 line, u32 slots, u32 hold)
{
    u32 k, failed = 0;
    for (k = 0; k < RDCU_IRQ_MAXHC; k++) {
        u32 v, bit = 1u << k;
        if (!(slots & bit)) continue;
        v = irq_command(o, b->bdf[k]);
        if (v == 0xFFFFFFFFUL) continue;
        if (!(v & 0x0400)) {
            write_command(o, b->bdf[k], v | 0x0400);
            v = irq_command(o, b->bdf[k]);
            if (v == 0xFFFFFFFFUL || !(v & 0x0400)) {
                failed = 1;
                continue;
            }
            if (!(b->gated[line] & bit) && hold) b->hold_gates[line] |= (u8)bit;
        }
        b->gated[line] |= (u8)bit;
    }
    if (!hold) b->hold_gates[line] &= (u8)~slots;
    return failed;
}

/* The caller commits the owner records only once every gate opened. */
static u32 open_gate(const struct rdcu_irq_ops *o, u32 bdf)
{
    u32 v = irq_command(o, bdf);
    if (v == 0xFFFFFFFFUL) return v;
    if (v & 0x0400) write_command(o, bdf, v & ~0x0400u);
    return irq_command(o, bdf);
}

static u32 asserting(const struct rdcu_irq_block *b, const struct rdcu_irq_ops *o, u32 slots)
{
    u32 k;
    for (k = 0; k < RDCU_IRQ_MAXHC; k++) {
        u32 v;
        if (!(slots & (1u << k))) continue;
        v = irq_command(o, b->bdf[k]);
        if (rdcu_irq_owned(v, v >> 16)) return 1;
    }
    return 0;
}

/* given up: masked at once on an exclusive line, so that a line nobody quiets stops nothing; its
   live controllers are moved to polling at the worker's next pass, which is
   work context, as UsbControllerPolled asks */
static void give_up(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 line, u32 why, u32 n)
{
    struct rdcu_irq_line *L = &s->b->line[line];
    if (shared(s->b, line)) quiet(s->b, c->pci, line, s->b->admitted_slots[line], 0);
    else pic_mask(c, line);
    s->b->active[line] = 0;
    L->state = RDCU_IS_GIVENUP;
    L->held = 0;
    s->why[line] = (u8)why;
    s->owed[line] = 1;
    s->retaking &= ~(1u << line);
    c->say(RDCU_IE_GIVENUP, line, why, n);
}

void rdcu_irq_plan(struct rdcu_irq_state *s, struct rdcu_irq_block *b, const struct rdcu_irq_table *t, u32 on,
                   const struct rdcu_irq_core *c)
{
    u8 *p = (u8 *)s;
    u32 i;
    for (i = 0; i < sizeof *s; i++) p[i] = 0;
    s->b = b;
    s->on = on && b != 0;
    if (!b) return;
    /* Only INIT plans, before the shell owns any vector or the host gates pins. */
    b->wanted = b->stopped = 0;
    b->shared = 0;
    for (i = 0; i < RDCU_IRQ_MAXHC; i++) b->bdf[i] = 0;
    for (i = 0; i < RDCU_IRQ_NLINE; i++) {
        b->admitted_slots[i] = 0;
        b->line[i].ctl = 0;
        b->line[i].state = RDCU_IS_OFF;
    }
    if (!s->on) return;
    for (i = 0; i < t->nhc && i < RDCU_IRQ_MAXHC; i++) {
        const struct rdcu_irq_hc *h = &t->hc[i];
        struct rdcu_irq_line *L;
        if (h->why != RDCU_IRQ_USED || h->line >= RDCU_IRQ_NLINE) continue;
        s->adm[s->nadm] = ((u32)h->bus << 8) | ((u32)h->dev << 3) | h->fn;
        b->bdf[s->nadm] = (u16)s->adm[s->nadm];
        b->admitted_slots[h->line] |= (u8)(1u << s->nadm);
        s->nadm++;
        if (h->sharer != 0xFFFF) b->shared |= 1u << h->line;
        L = &b->line[h->line];
        L->state = RDCU_IS_WANTED;
        L->ctl++;
        b->wanted |= 1u << h->line;
    }
    for (i = 0; i < RDCU_IRQ_NLINE; i++)
        if (b->wanted & (1u << i)) c->say(RDCU_IE_PLAN, i, b->line[i].ctl, 0);
}

u32 rdcu_irq_built(const struct rdcu_irq_state *s)
{
    return s->on && s->b->wanted != 0;
}

u32 rdcu_irq_call(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 line)
{
    u32 i, n, got = 0;
    if (!s->on || line >= RDCU_IRQ_NLINE) return 0;
    if (s->b->line[line].state == RDCU_IS_OWED) {
        if (!shared(s->b, line) && s->b->line[line].held != RDCU_IH_OWED_OPEN) return 0;
        n = ctl_n(c);
        for (i = 0; i < n; i++)
            if (c->line(i) == line && irq_slot(s, c->bdf(i)) < s->nadm &&
                (c->live(i) || c->mask_owed(i))) got |= c->isr(i);
        return got;
    }
    if (s->b->line[line].state != RDCU_IS_LIVE) return 0;
    s->calls[line]++;
    n = ctl_n(c);
    /* every live controller on the line asked, each acknowledging only its own causes */
    for (i = 0; i < n; i++)
        if (c->line(i) == line && ((c->running(i) && c->live(i)) ||
            (irq_slot(s, c->bdf(i)) < s->nadm && c->mask_owed(i))) && c->isr(i)) {
            s->claims[i]++;
            got = 1;
        }
    if (got) {
        s->claimed[line]++;
        s->unclaimed[line] = 0;
        s->last_claim_hold[line] = s->b->line[line].holds;
        c->poll();
        return 1;
    }
    if (++s->unclaimed[line] >= RDCU_IRQ_UNCLAIMED) give_up(s, c, line, RDCU_GU_UNCLAIMED, s->unclaimed[line]);
    return 0;
}

/* the line's request at its PIC (level triggered: it follows the line, masked
   or not). A function before PCI 2.3 keeps no interrupt status bit */
static u32 requested(const struct rdcu_irq_core *c, u32 line)
{
    if (line >= 8) {
        c->out8(0xA0, 0x0A);            /* OCW3: the request register read next */
        return c->in8(0xA0) & (1u << (line & 7));
    }
    c->out8(0x20, 0x0A);
    return c->in8(0x20) & (1u << line);
}

/* a held exclusive line's causes taken before it is opened: each live
   controller's interrupt entry and then its deferred run, once. 1 when no
   controller on the line asserts it any longer (record 0004, section 18.5) */
static u32 served(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 line)
{
    u32 i, n = ctl_n(c), got = 0;
    for (i = 0; i < n; i++)
        if (c->line(i) == line && c->running(i) && c->live(i)) {
            /* the deferred run whether or not the entry claims: a request's
               poll may have acknowledged the cause already */
            if (c->isr(i)) {
                s->claims[i]++;
                got = 1;
            }
            (void)c->drain(i);
        }
    if (got) {
        s->claimed[line]++;
        s->unclaimed[line] = 0;
        s->last_claim_hold[line] = (s->b->line + line)->holds;
    }
    /* a move to polling the core's watchdog has made is the worker's first:
       the line stays shut until its pass has taken it */
    for (i = 0; i < n; i++)
        if (c->line(i) == line && c->live(i) && c->watch(i, s->claims[i])) return 0;
    return !asserting(s->b, c->pci, s->b->admitted_slots[line]) && !requested(c, line);
}

void rdcu_irq_unhold(struct rdcu_irq_state *s, const struct rdcu_irq_core *c)
{
    u32 line;
    if (!s->on) return;
    for (line = 0; line < RDCU_IRQ_NLINE; line++) {
        struct rdcu_irq_line *L = &s->b->line[line];
        if (L->state != RDCU_IS_LIVE || !L->held) continue;
        if ((L->held & RDCU_IH_ALLOW) && ((c->tick() ^ L->htick) & 0xFFFF) == 0) continue;
        if (!shared(s->b, line) && !served(s, c, line)) {
            /* still asserted: held on, and given up where no service quiets it
               (by IRQ0s: the BIOS's count starts again at midnight) */
            if (s->busy_hold[line] != L->holds) {
                s->busy_hold[line] = L->holds;
                s->busy_since[line] = c->irq0();
            }
            if (c->irq0() - s->busy_since[line] >= RDCU_IRQ_HOLD_TICKS)
                give_up(s, c, line, RDCU_GU_DOS, 0);
            /* served once a tick while it asserts, as a held allowance waits */
            L->held |= RDCU_IH_ALLOW;
            L->htick = c->tick();
            continue;
        }
        L->held = 0;
        pic_unmask(s, c, line);
        s->unholds++;
    }
}

#define RDCU_IRQ_OWE_QUIET 2u

#define RDCU_IRQ_MASK_TICKS 36u        /* about two seconds at the BIOS timer rate */

static u32 line_mask_owed(const struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 line)
{
    u32 i, n = ctl_n(c);
    for (i = 0; i < n; i++)
        if (c->line(i) == line && irq_slot(s, c->bdf(i)) < s->nadm && c->mask_owed(i)) return 1;
    return 0;
}

static u32 hold_mask(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 line)
{
    struct rdcu_irq_line *L = &s->b->line[line];
    u32 refused = 0, peer = shared(s->b, line);
    if (peer) {
        refused = quiet(s->b, c->pci, line, s->b->admitted_slots[line], 1);
    } else if (!s->handing[line] && !s->why[line] && !L->held) {
        /* A LINE start may still need its handler before NONE is proved. */
        pic_unmask(s, c, line);
        L->held = RDCU_IH_OWED_OPEN;
    } else if (s->handing[line] || L->held != RDCU_IH_OWED_OPEN) {
        pic_mask(c, line);
        if (L->held == RDCU_IH_OWED_OPEN) L->held = 0;
    }
    s->b->stopped &= ~(1u << line);
    s->mask_tick[line] = c->irq0();
    if (L->state != RDCU_IS_OWED) {
        s->mask_since[line] = s->mask_tick[line];
        L->htick = s->mask_tick[line];
        if (peer) L->held = 0;
        c->say(RDCU_IE_OWED, line, refused, 0);
    }
    s->retaking &= ~(1u << line);
    L->state = RDCU_IS_OWED;
    return refused;
}

void rdcu_irq_contain(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 line, u32 bdf)
{
    struct rdcu_irq_line *L;
    u32 slot;
    if (!s->on || line >= RDCU_IRQ_NLINE) return;
    L = &s->b->line[line];
    slot = irq_slot(s, bdf);
    if (!L->vec || slot >= s->nadm || !(s->b->admitted_slots[line] & (1u << slot))) return;
    s->handing[line] = 2;
    if (hold_mask(s, c, line)) {
        pic_mask(c, line);
        L->held = RDCU_IH_OWED_MASKED;
    } else if (!shared(s->b, line)) {
        L->held = RDCU_IH_OWED_MASKED;
    }
}

static u32 mask_due(const struct rdcu_irq_state *s, u32 line, u32 now)
{
    return s->b->line[line].state == RDCU_IS_OWED && now != s->mask_tick[line] &&
           (s->handing[line] ? now - s->mask_since[line] <= RDCU_IRQ_MASK_TICKS :
            s->mask_tick[line] - s->mask_since[line] < RDCU_IRQ_MASK_TICKS);
}

static u32 to_poll(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 line)
{
    u32 i, n = ctl_n(c), failed = 0;
    if (s->b->line[line].held == RDCU_IH_GATE_FAILED) {
        give_up(s, c, line, RDCU_GU_GATE, 1);
    } else if (s->owed[line] == RDCU_IRQ_OWE_QUIET) {
        u32 why = s->why[line];
        give_up(s, c, line, why, 1);
    }
    s->owed[line] = 0;
    for (i = 0; i < n; i++) {
        int r;
        if (c->line(i) != line || irq_slot(s, c->bdf(i)) >= s->nadm ||
            (!c->live(i) && !c->mask_owed(i))) continue;
        r = c->off(i);
        s->offs++;
        c->say(RDCU_IE_OFF, i, line, (u32)r);
        if (r != 0 && c->mask_owed(i)) {
            failed = 1;
            if (!s->handing[line] && s->b->line[line].state == RDCU_IS_OWED &&
                c->irq0() - s->mask_since[line] >= RDCU_IRQ_MASK_TICKS)
                c->mask_expired(i);
        }
    }
    if (failed) {
        hold_mask(s, c, line);
    } else if (s->b->line[line].state == RDCU_IS_OWED) {
        struct rdcu_irq_block *b = s->b;
        struct rdcu_irq_line *L = &b->line[line];
        if (L->held == RDCU_IH_OWED_MASKED && shared(b, line)) {
            /* The stop owns IRQ2; restore only the peer's input. */
            if (s->handing[line]) pic_unmask_line(c, line);
            else pic_unmask(s, c, line);
        }
        if (s->handing[line]) {
            L->state = RDCU_IS_HANDED;
            L->held = 0;
            if (s->handing[line] == 2) b->stopped |= 1u << line;
        } else if (s->why[line]) {
            L->state = RDCU_IS_GIVENUP;
            L->held = 0;
        } else {
            L->state = RDCU_IS_HOOKED;
            if (L->held == RDCU_IH_OWED_OPEN || L->held == RDCU_IH_OWED_MASKED) L->held = 0;
            if (shared(b, line) && b->hold_gates[line]) {
                b->active[line] = b->hold_gates[line];
                s->retaking |= 1u << line;
            }
        }
    }
    return !failed;
}

static u32 retry_due(const struct rdcu_irq_state *s, u32 line, u32 now)
{
    const struct rdcu_irq_line *L = &s->b->line[line];
    if (L->held == RDCU_IH_ALLOW && now - L->htick == 0) return 0;
    return s->tried_hold[line] != L->holds || now - s->tried_tick[line] != 0;
}

void rdcu_irq_expire(struct rdcu_irq_state *s, const struct rdcu_irq_core *c)
{
    u32 line, now;
    if (!s->on) return;
    now = c->irq0();
    for (line = 0; line < RDCU_IRQ_NLINE; line++) {
        struct rdcu_irq_line *L = &s->b->line[line];
        u32 why;
        if (L->state == RDCU_IS_OWED && L->held == RDCU_IH_OWED_OPEN &&
            now - s->mask_since[line] >= RDCU_IRQ_MASK_TICKS) {
            pic_mask(c, line);
            L->held = RDCU_IH_OWED_MASKED;
            c->say(RDCU_IE_OWED, line, 0, 0);
        }
        if (L->state == RDCU_IS_OWED && shared(s->b, line) &&
            now - s->mask_since[line] >= RDCU_IRQ_HOLD_TICKS &&
            L->held != RDCU_IH_OWED_MASKED &&
            quiet(s->b, c->pci, line, s->b->admitted_slots[line], 1)) {
            /* Neither the device mask nor its PCI gate contains the pin. */
            pic_mask(c, line);
            L->held = RDCU_IH_OWED_MASKED;
            c->say(RDCU_IE_OWED, line, 1, 0);
        }
        if (L->held == RDCU_IH_GATE_FAILED) {
            L->held = 0;
            s->why[line] = RDCU_GU_GATE;
            s->owed[line] = RDCU_IRQ_OWE_QUIET;
            continue;
        }
        if (L->state != RDCU_IS_HELD) continue;
        if (now - L->htick < RDCU_IRQ_HOLD_TICKS &&
            L->holds - s->last_claim_hold[line] < RDCU_IRQ_HOLD_LIMIT) continue;
        switch (L->held) {
        case RDCU_IH_REQ: why = RDCU_GU_REQ; break;
        case RDCU_IH_DOS: why = RDCU_GU_DOS; break;
        case RDCU_IH_ALLOW: why = RDCU_GU_ALLOW; break;
        default: why = RDCU_GU_ENTRY; break;
        }
        s->why[line] = (u8)why;
        s->owed[line] = RDCU_IRQ_OWE_QUIET;
        L->state = RDCU_IS_GIVENUP;
    }
}

u32 rdcu_irq_due(const struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 permit)
{
    u32 line, now;
    if (!s->on) return 0;
    now = c->irq0();
    for (line = 0; line < RDCU_IRQ_NLINE; line++) {
        if (s->owed[line] || mask_due(s, line, now)) return 1;
        if (!shared(s->b, line)) continue;
        if (s->b->line[line].held == RDCU_IH_GATE_FAILED) return 1;
        if ((permit & RDCU_IRQ_REARM_SHARED) && s->b->line[line].state == RDCU_IS_HELD &&
            retry_due(s, line, now)) return 1;
    }
    return 0;
}

u32 rdcu_irq_held_slot(const struct rdcu_irq_state *s, u32 line, u32 bdf)
{
    return s->on && line < RDCU_IRQ_NLINE && s->b->line[line].state == RDCU_IS_HELD &&
           (s->b->active[line] & s->b->hold_gates[line] & (1u << irq_slot(s, bdf)));
}

static void recover(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 line, u32 now, u32 retake)
{
    struct rdcu_irq_block *b = s->b;
    struct rdcu_irq_line *L = &b->line[line];
    u32 i, slot, n = ctl_n(c), eligible = 0, count = 0, switched = 0, pending = 0, active = 0, reasserted = 0;
    u32 gate_failed, found = 0;
    if (!retake) {
        s->tried_hold[line] = L->holds;
        s->tried_tick[line] = now;
        s->hold_attempts[line]++;
    }
    for (i = 0; i < n; i++) {
        u32 v, bit;
        if (c->line(i) != line || !c->running(i)) continue;
        slot = irq_slot(s, c->bdf(i));
        bit = 1u << slot;
        if (!(b->active[line] & b->hold_gates[line] & bit)) continue;
        v = irq_command(c->pci, c->bdf(i));
        if (v == 0xFFFFFFFFUL) continue;
        eligible |= 1u << i;
        count++;
        if (!retake) {
            /* the handler's own entry first, while delivery is live: a core
               told polled may answer no claim (UHCI, xHCI) */
            if (c->live(i)) {
                found |= c->isr(i);
                if (c->off(i) != 0) {
                    hold_mask(s, c, line);
                    return;
                }
            }
            found |= c->drain(i);
        } else if (v & 0x0400) {
            /* Startup can leave a cause pending with delivery disabled. */
            (void)c->drain(i);
        }
    }
    if (found) {
        /* the drain's entry claimed an interrupt of ours: it counts as the handler's claim does, so that holds served
           at idle polls do not end the line, whether or not the line can be opened now (record 0004, section 18.5) */
        s->claimed[line]++;
        s->last_claim_hold[line] = L->holds;
    }
    for (i = 0; i < n; i++) {
        int r;
        if (!(eligible & (1u << i))) continue;
        r = c->on(i);
        if (retake) {
            c->say(RDCU_IE_ON, i, line, (u32)r);
            if (r == 0) s->ons++;
            else s->on_refused++;
        }
        if (r == 0) switched |= 1u << i;
    }
    if (!switched && line_mask_owed(s, c, line)) {
        hold_mask(s, c, line);
        return;
    }
    if (!switched) {
        give_up(s, c, line, RDCU_GU_REFUSED, count);
        return;
    }
    for (i = 0; i < n; i++) {
        u32 v;
        if (!(switched & (1u << i))) continue;
        v = irq_command(c->pci, c->bdf(i));
        if (!(v & 0x0400) || (v & 0x00080000UL)) pending = 1;
    }
    if (switched != eligible || pending) goto rollback;
    /* IF stays clear through the readbacks and LIVE publication. */
    for (i = 0; i < n; i++) {
        u32 v;
        if (!(switched & (1u << i))) continue;
        slot = irq_slot(s, c->bdf(i));
        v = open_gate(c->pci, b->bdf[slot]);
        if (v & 0x0400) goto rollback;  /* includes a failed configuration read */
        reasserted += (v & 0x00080000UL) != 0;
        active |= 1u << slot;
    }
    b->gated[line] &= (u8)~active;
    b->hold_gates[line] = 0;
    b->active[line] = (u8)active;
    L->held = 0;
    L->state = RDCU_IS_LIVE;
    s->reasserted += reasserted;
    if (!retake) s->unholds++;
    if (s->retaking & (1u << line)) {
        s->retaking &= ~(1u << line);
        c->say(RDCU_IE_LIVE, line, count, 0);
    }
    return;

rollback:
    gate_failed = quiet(b, c->pci, line, b->admitted_slots[line], 1);
    for (i = 0; i < n; i++)
        if ((switched & (1u << i)) && c->off(i) != 0) {
            hold_mask(s, c, line);
            return;
        }
    if (line_mask_owed(s, c, line)) {
        hold_mask(s, c, line);
        return;
    }
    if (gate_failed) {
        give_up(s, c, line, RDCU_GU_GATE, 1);
        return;
    }
    if (retake) {
        L->held = RDCU_IH_REFUSED;
        L->htick = now;
        L->holds++;
        L->state = RDCU_IS_HELD;
        s->tried_hold[line] = L->holds;
        s->tried_tick[line] = now;
    }
}

void rdcu_irq_pass(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 permit)
{
    u32 i, n, line;
    rdcu_irq_expire(s, c);
    if (!s->on) return;
    n = ctl_n(c);
    for (line = 0; line < RDCU_IRQ_NLINE; line++) {
        struct rdcu_irq_line *L = &s->b->line[line];
        if (L->state == RDCU_IS_HOOKED) {
            u32 m = 0, k = 0;
            if (line_mask_owed(s, c, line)) {
                hold_mask(s, c, line);
                continue;
            }
            /* the stub on the vector first (the shell), then the line unmasked,
               then each controller switched on (rdc-usb-core record 0052,
               section 9.4): no cause reaches the line before its handler */
            pic_unmask(s, c, line);
            if (shared(s->b, line) && line >= 8) {
                s->b->casc = 0;
                s->b->keep_cascade = 1;
            }
            if (s->retaking & (1u << line)) {
                recover(s, c, line, c->irq0(), 1);
                if (s->owed[line]) to_poll(s, c, line);
                continue;
            }
            L->state = RDCU_IS_LIVE;
            L->held = 0;
            for (i = 0; i < n; i++) {
                int r;
                u32 slot;
                if (c->line(i) != line || !c->running(i)) continue;
                slot = irq_slot(s, c->bdf(i));
                if (slot >= s->nadm) continue;
                if (shared(s->b, line)) {
                    u32 v = irq_command(c->pci, c->bdf(i));
                    if (v == 0xFFFFFFFFUL) continue;
                    if (v & 0x0400) {
                        s->b->gated[line] |= (u8)(1u << slot);
                        continue;
                    }
                }
                m++;
                r = c->on(i);
                c->say(RDCU_IE_ON, i, line, (u32)r);
                if (r == 0) {
                    k++;
                    s->ons++;
                    if (shared(s->b, line)) s->b->active[line] |= (u8)(1u << slot);
                } else {
                    s->on_refused++;
                }
            }
            if (line_mask_owed(s, c, line)) hold_mask(s, c, line);
            else if (k == 0) give_up(s, c, line, RDCU_GU_REFUSED, m);
            else c->say(RDCU_IE_LIVE, line, k, 0);
        }
        if (s->owed[line] || mask_due(s, line, c->irq0())) to_poll(s, c, line);
    }
    /* rdc-usb-core's watchdog (its record 0052, section 7) with the claims the
       interrupt calls counted; the poll path's claims are not counted */
    for (i = 0; i < n; i++) {
        int r;
        u32 j, still = 0;
        if (!c->live(i)) continue;
        line = c->line(i);
        if (line >= RDCU_IRQ_NLINE || s->b->line[line].state == RDCU_IS_OWED) continue;
        r = c->watch(i, s->claims[i]);
        if (r == 0) continue;
        s->moves++;
        c->say(RDCU_IE_MOVED, i, line, (u32)r);
        if (c->live(i) && c->off(i) != 0) {
            hold_mask(s, c, line);
            continue;
        }
        if (shared(s->b, line)) {
            u32 bit = 1u << irq_slot(s, c->bdf(i));
            quiet(s->b, c->pci, line, s->b->admitted_slots[line] & bit, 0);
            s->b->active[line] &= (u8)~bit;
            if (s->b->line[line].state == RDCU_IS_HELD && !s->b->active[line])
                give_up(s, c, line, RDCU_GU_WATCH, (u32)r);
        }
        if (s->b->line[line].state != RDCU_IS_LIVE) continue;
        for (j = 0; j < n; j++)
            if (c->line(j) == line && c->live(j)) still++;
        if (!still) give_up(s, c, line, RDCU_GU_WATCH, (u32)r);
    }
    if ((permit & RDCU_IRQ_REARM_SHARED) && s->b->shared) {
        u32 now = c->irq0();
        for (line = 0; line < RDCU_IRQ_NLINE; line++)
            if (s->b->line[line].state == RDCU_IS_HELD && retry_due(s, line, now))
                recover(s, c, line, now, 0);
    }
}

void rdcu_irq_quiet(struct rdcu_irq_state *s, const struct rdcu_irq_core *c)
{
    u32 line;
    if (!s->on) return;
    for (line = 0; line < RDCU_IRQ_NLINE; line++) {
        if (!s->b->line[line].vec) continue;
        s->handing[line] = 1;
        if (shared(s->b, line)) quiet(s->b, c->pci, line, s->b->admitted_slots[line], 1);
        else {
            pic_mask(c, line);
            if (s->b->line[line].held == RDCU_IH_OWED_OPEN) s->b->line[line].held = 0;
        }
    }
}

void rdcu_irq_letgo(struct rdcu_irq_state *s, const struct rdcu_irq_core *c)
{
    u32 line, bits = 0;
    if (!s->on) return;
    s->b->stopped = 0;
    for (line = 0; line < RDCU_IRQ_NLINE; line++) {
        struct rdcu_irq_line *L = &s->b->line[line];
        if (L->state != RDCU_IS_HOOKED && L->state != RDCU_IS_LIVE && L->state != RDCU_IS_HELD &&
            L->state != RDCU_IS_OWED && L->state != RDCU_IS_GIVENUP && L->state != RDCU_IS_HANDED) continue;
        s->handing[line] = 1;
        if (shared(s->b, line)) {
            if (L->state == RDCU_IS_LIVE || L->state == RDCU_IS_HELD)
                quiet(s->b, c->pci, line, s->b->admitted_slots[line], 1);
        } else {
            pic_mask(c, line);
            if (L->held == RDCU_IH_OWED_OPEN) L->held = 0;
        }
        if (!to_poll(s, c, line)) continue;
        if (L->state == RDCU_IS_GIVENUP || L->state == RDCU_IS_HANDED) continue;
        if (L->state == RDCU_IS_HELD) L->htick = 0;
        L->state = RDCU_IS_HANDED;
        L->held = 0;
        s->owed[line] = 0;
        s->retaking &= ~(1u << line);
        bits |= 1u << line;
    }
    if (s->b->casc) {
        /* not while a line of the second PIC has been opened since: the clock, a BIOS wait or another's device
           needs the way in (our own lines are masked again above); nor while line 8 is open, however it came so */
        if (!(~c->in8(0xA1) & s->casc_imr & 0xFF) && (c->in8(0xA1) & 0x01)) c->out8(0x21, c->in8(0x21) | 0x04);
        s->b->casc = 0;
    }
    if (bits) c->say(RDCU_IE_LETGO, bits, 0, 0);
}

void rdcu_irq_stopped(struct rdcu_irq_state *s, const struct rdcu_irq_core *c, u32 proven)
{
    struct rdcu_irq_block *b = s->b;
    u32 line, k;
    if (!s->on) return;
    for (line = 0; line < RDCU_IRQ_NLINE; line++) {
        if (b->line[line].state == RDCU_IS_OWED || line_mask_owed(s, c, line)) {
            s->handing[line] = 2;
            if (!to_poll(s, c, line)) continue;
        }
        if (b->line[line].state == RDCU_IS_GIVENUP && !s->owed[line])
            b->stopped |= 1u << line;
        if (b->line[line].state != RDCU_IS_HANDED) continue;
        b->stopped |= 1u << line;
        for (k = 0; proven && k < RDCU_IRQ_MAXHC; k++) {
            u32 bit = 1u << k;
            if (!(b->hold_gates[line] & b->active[line] & bit)) continue;
            if (!(open_gate(c->pci, b->bdf[k]) & 0x0400)) b->gated[line] &= (u8)~bit;
        }
        b->hold_gates[line] = 0;
    }
}

/* Sample before startup has a chance to write Command. Any set bit with no
   DOS owner was set while the controllers were handed over. */
void rdcu_irq_before_start(struct rdcu_irq_state *s, const struct rdcu_irq_core *c)
{
    struct rdcu_irq_block *b = s->b;
    u32 line;
    if (!s->on) return;
    b->stopped = 0;
    for (line = 0; line < RDCU_IRQ_NLINE; line++) {
        if (!b->line[line].vec) continue;
        if (!shared(b, line)) {
            pic_mask(c, line);
            continue;
        }
        if (b->line[line].state == RDCU_IS_HOOKED) {
            quiet(b, c->pci, line, b->admitted_slots[line], 1);
            b->active[line] = b->hold_gates[line];
            s->retaking |= 1u << line;
        }
        if (b->line[line].state == RDCU_IS_GIVENUP) quiet(b, c->pci, line, b->admitted_slots[line], 0);
        else if (b->line[line].state == RDCU_IS_HANDED) quiet(b, c->pci, line, b->admitted_slots[line], 1);
    }
}

u32 rdcu_irq_shared_slot(const struct rdcu_irq_state *s, u32 line, u32 bdf)
{
    return s->on && line < RDCU_IRQ_NLINE && shared(s->b, line) &&
           (s->b->admitted_slots[line] & (1u << irq_slot(s, bdf)));
}

u32 rdcu_irq_start_line(const struct rdcu_irq_state *s, u32 line, u32 bdf)
{
    const struct rdcu_irq_block *b = s->b;
    return s->on && line < RDCU_IRQ_NLINE && b->line[line].vec &&
           (b->line[line].state == RDCU_IS_HOOKED || b->line[line].state == RDCU_IS_HANDED) &&
           (b->admitted_slots[line] & (1u << irq_slot(s, bdf))) &&
           (!shared(b, line) || (b->gated[line] & (1u << irq_slot(s, bdf))));
}

u32 rdcu_irq_start_gate(const struct rdcu_irq_state *s, u32 line, u32 bdf)
{
    return rdcu_irq_shared_slot(s, line, bdf) &&
           (s->b->hold_gates[line] & (1u << irq_slot(s, bdf)));
}

void rdcu_irq_retake(struct rdcu_irq_state *s, const struct rdcu_irq_core *c)
{
    u32 line, bits = 0;
    if (!s->on) return;
    for (line = 0; line < RDCU_IRQ_NLINE; line++) {
        struct rdcu_irq_line *L = &s->b->line[line];
        if (L->state == RDCU_IS_GIVENUP && shared(s->b, line))
            quiet(s->b, c->pci, line, s->b->admitted_slots[line], 0);
        if (L->state != RDCU_IS_HANDED) continue;
        /* only where the stub is still on the vector's chain: the next pass
           unmasks the line and switches its controllers on again */
        s->handing[line] = 0;
        L->state = L->vec ? RDCU_IS_HOOKED : RDCU_IS_OFF;
        s->unclaimed[line] = 0;
        if (L->vec) {
            bits |= 1u << line;
            if (shared(s->b, line)) {
                quiet(s->b, c->pci, line, s->b->admitted_slots[line], 1);
                s->b->active[line] = s->b->hold_gates[line];
                s->retaking |= 1u << line;
            }
        }
    }
    if (bits) c->say(RDCU_IE_RETAKE, bits, 0, 0);
}

static u32 low_word(const volatile u8 *p)
{
    return p[0] | (u32)p[1] << 8;
}

u32 rdcu_irq_below_stacks(const volatile u8 *low, u32 vector)
{
    u32 seg = vector >> 16, off = vector & 0xFFFF;
    const volatile u8 *head = low + ((seg - 1) << 4), *entry = low + (seg << 4) + off;

    if (seg < 0x51 || head[0] != 'S' || low_word(head + 1) != seg ||
        off + 18 > low_word(head + 3) << 4 || entry[0] != 0xEB || low_word(entry + 6) != 0x424B)
        return vector;
    return low_word(entry + 2) | low_word(entry + 4) << 16;
}

u32 rdcu_irq_offer_line(const struct rdcu_irq_state *s, const struct rdcu_irq_table *t,
                        const struct rdcu_irq_core *c, u32 bdf, u32 segment, u32 now)
{
    u32 i, line = RDCU_IRQ_NLINE, vector = 0, admitted = 0;
    if (!s->on || !s->b || t->more) return 0;
    for (i = 0; i < t->nhc && i < RDCU_IRQ_MAXHC; i++) {
        const struct rdcu_irq_hc *h = &t->hc[i];
        if ((((u32)h->bus << 8) | ((u32)h->dev << 3) | h->fn) == bdf && h->why == RDCU_IRQ_USED) {
            line = h->line;
            vector = h->vector;
        }
    }
    for (i = 0; i < s->nadm; i++)
        if (s->adm[i] == bdf) admitted = 1;
    if (!admitted || line < 3 || line > 12 || line == 8 || shared(s->b, line)) return 0;
    /* As found the line had the BIOS's handler, below ours now, and not one of a program
       that may use the line again: Windows takes it for one owner. */
    vector = ((vector >> 16) << 4) + (vector & 0xFFFF);
    if (vector < 0xF0000UL || vector > 0xFFFFFUL) return 0;
    /* A controller of the table on the line that stage 4 did not admit is
       not the VxD's to virtualize beside it. */
    for (i = 0; i < t->nhc && i < RDCU_IRQ_MAXHC; i++)
        if (t->hc[i].pin && t->hc[i].line == line && t->hc[i].why != RDCU_IRQ_USED) return 0;
    if (s->b->line[line].state != RDCU_IS_HANDED || !s->b->line[line].vec ||
        (now >> 16) != segment ||
        !((c->in8(line < 8 ? 0x21 : 0xA1) >> (line & 7)) & 1)) return 0;
    return line;
}

u32 rdcu_irq_stub(struct rdcu_irq_block *b, const struct rdcu_irq_core *c, u32 line, const struct rdcu_irq_stubin *in)
{
    struct rdcu_irq_line *L = &b->line[line];
    u32 sp = rdcu_irq_spurious(line, in->isr1, in->isr2), why = 0;
    if (sp == 1) {
        L->spurious++;
        return RDCU_IA_IRET;
    }
    if (sp == 2) {
        L->spurious++;
        c->out8(0x20, 0x20);
        return RDCU_IA_EOI1;
    }
    if (L->state == RDCU_IS_OWED &&
        (shared(b, line) ? asserting(b, c->pci, b->admitted_slots[line]) :
         L->held == RDCU_IH_OWED_OPEN)) {
        if (in->req || in->unsafe || in->spent || in->call(in->ctx, line) != RDCU_IC_CLAIMED) {
            if (L->held != RDCU_IH_OWED_MASKED && c->irq0() - L->htick >= RDCU_IRQ_HOLD_TICKS) {
                pic_mask(c, line);
                L->held = RDCU_IH_OWED_MASKED;
            }
            L->chained++;
            return RDCU_IA_CHAIN;
        }
        pic_eoi(c, line);
        return RDCU_IA_END;
    }
    if (L->state == RDCU_IS_HELD && asserting(b, c->pci, b->admitted_slots[line])) {
        if (quiet(b, c->pci, line, b->admitted_slots[line], 1)) goto gate_failed;
        pic_eoi_shared(c, line);
        return RDCU_IA_END;
    }
    if (L->state != RDCU_IS_LIVE) {
        L->chained++;
        return RDCU_IA_CHAIN;
    }
    L->taken++;
    if (shared(b, line) && !asserting(b, c->pci, b->active[line])) {
        L->chained++;
        return RDCU_IA_CHAIN;
    }
    if (in->req) why = RDCU_IH_REQ;
    else if (in->unsafe) why = RDCU_IH_DOS;
    else if (in->spent) why = RDCU_IH_ALLOW;
    if (!why) {
        u32 r = in->call(in->ctx, line);
        if (r == RDCU_IC_CLAIMED) {
            pic_eoi(c, line);
            return RDCU_IA_END;
        }
        if (r == RDCU_IC_NOTOURS) {
            if (shared(b, line)) {
                pic_eoi_shared(c, line);
                return RDCU_IA_END;
            }
            L->chained++;
            return RDCU_IA_CHAIN;
        }
        /* refused: the controller may be asserting, so never the chain */
        why = RDCU_IH_REFUSED;
        L->refused++;
    }
    if (shared(b, line)) {
        if (quiet(b, c->pci, line, b->admitted_slots[line], 1)) goto gate_failed;
        L->held = (u8)why;
        L->holds++;
        L->htick = c->irq0();
        pic_eoi_shared(c, line);
        L->state = RDCU_IS_HELD;
        return RDCU_IA_HOLD;
    }
    pic_mask(c, line);
    pic_eoi(c, line);
    L->held |= (u8)why;
    L->holds++;
    L->htick = c->tick() & 0xFFFF;
    return RDCU_IA_HOLD;

gate_failed:
    L->held = RDCU_IH_GATE_FAILED;
    L->state = RDCU_IS_GIVENUP;
    L->chained++;
    return RDCU_IA_CHAIN;
}
