/* rdcunvd.c - RDCUCORE.BIN: the DOS host of the NVMe command core (design
   record 0052, sections 4, 8, 9, 10, 11 and 13; questions 1318 to 1325, each
   answered (a)): the read-only survey of the hot plug's ports before their
   grant, the NVMe functions the hot plug places with their generations,
   BAR0, MSI and MSI-X off and INTx Disable, the pool pages, one work stack
   for each controller, its calls from the timer entry, the requests'
   ownership of a controller, the hang's reset, the stops with their
   outcomes and the fence, the safe removal and the departure, and /NVME.

   Written new in rdc-usb-dos from the record and the specifications cited
   at each place: the NVM Express Base Specification (revision 1.4: 3.1.5,
   CC; 3.1.6, CSTS; 7.6.1 and 7.6.2, the start and the shutdown), the PCI
   Local Bus Specification 3.0 (6.2.2, the command register; 6.2.5.1, a
   BAR's size; 6.7 and 6.8, the capabilities list, MSI and MSI-X) and the
   PCI Express Base Specification (7.5.3.9 to 7.5.3.11, Slot Capabilities,
   Control and Status); not from rdc-nvmewin, whose bring-up order is its
   ScsiPort miniport's, and not from WINUSB. The core (src/nvme/rdcunvs.c,
   rdcunvc.c) makes the commands and the register sequences; the block glue
   (src/nvme/rdcunvb.c) makes the disks. The hot plug's handle (rdcuhp.c)
   and the connection managers (rdcutb.c) reach this file through
   rdcuplt.h's struct rdcu_nv_side.

   Every function runs inside a call into the image: 32-bit, flat,
   interrupts off. No wait is made here: every wait of the core goes through
   the stall below, which parks the controller's work stack, or the request
   slot, past the call's budget (D34; question 1322 (a)).

   Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include <stdarg.h>
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuplt.h"
#include "rdcunvg.h"

#define CLS_NVME        0x010802UL      /* mass storage, non-volatile memory, NVM Express */
#define STOP_MS         3000UL          /* a restart's, 1605h's and a suspend's stop (section 11) */
#define REMOVE_MS       30000UL         /* a safe removal's */
#define ANSWERS_MAX     8u
#define SURVEY_MAX      16u             /* rdcutbd.h's RDCU_TBD_PORTS_MAX, the core's RDCU_PCIHP_PORTS_MAX */
#define HOSTS_MAX       4u
#define HIST_MAX        16u             /* the stops' outcomes kept by generation */
#define NAMED_MAX       16u             /* ports the connection managers named as a tunnel's path */
#define PATH_MAX_BR     64u             /* bridges below one port: no fewer than are followed in all (BRIDGES_MAX) */
#define NOT_WRITTEN     0xFFFFFFFFUL    /* an answer: refused, data not written before (rdcu_nvb_owed) */
#define NAME_MS         30000UL         /* a start's wait for its port's name taken back while it goes on */
#define CTX_KEPT_MAX    2u              /* abandoned work stacks after which no more starts */

/* the PCI command register (PCI Local Bus Specification 3.0, 6.2.2) */
#define CMD_MEM         0x0002UL
#define CMD_BM          0x0004UL
#define CMD_INTX_OFF    0x0400UL

struct rdcu_nvc rdcu_nvc[RDCU_NV_MAXCTL];

static struct {
    int on;                             /* the survey and the hot plug's side set */
    int admit;                          /* NVMe functions served: /NVME, and not /NOTB, /NOTBPCIE nor mode 2 */
    u32 ctx_kept;                       /* abandoned work stacks kept for the run, never resumed */
    u32 kept;                           /* a controller's pages kept: the XMS block kept at the unload */
    u32 limit_said;
    struct { u32 port, occupied; } sv[SURVEY_MAX];      /* the ports granted, as the survey found them */
    struct { u32 port, host; } named[NAMED_MAX];    /* ports a host interface's connection manager named (rdcuhp.c) */
    u32 nnamed;
    struct { u32 loc, gen, clean; } hist[HIST_MAX];     /* the last outcome of each generation driven */
    u32 nhist;
    u32 nsv;
    u32 remade;                         /* a hot plug handle was taken down: a placement after it may be of a
                                           drive another system left enabled */
    u32 withheld[HOSTS_MAX];            /* host interfaces given no connection manager handle */
    u32 nwithheld;
    struct { u32 loc, gen, clean; } ans[ANSWERS_MAX];   /* the stops' answers owed to the hot plug */
    u32 nans;
    u32 closing;                        /* the system's stop asked: no controller taken until the start after it */
    u32 resuming;                       /* the connection managers' resume not ended yet */
    u32 turn;                           /* the controller whose stack runs first in the call */
    u32 up_owed;                        /* the start after a suspend came while a stop had not ended */
    u32 n08, n08_ok, bda;               /* the BIOS's two counts of hard disks, taken at the survey: the shell gives
                                           the first one's place back to DOS after INIT */
} nv;

/* ---- the log: one whole line each, "dos: nvme: " first ---- */

static u32 fmt_num(char *o, u32 at, u32 max, u32 v, u32 base, u32 width, char pad, int neg)
{
    char d[12];
    u32 k = 0;
    do {
        d[k++] = "0123456789abcdef"[v % base];
        v /= base;
    } while (v != 0 && k < sizeof(d));
    if (neg && at + 1 < max) o[at++] = '-';
    while (width > k && at + 1 < max) {
        o[at++] = pad;
        width--;
    }
    while (k && at + 1 < max) o[at++] = d[--k];
    return at;
}

/* %s %c %d %u %x with a width, an l ignored: what the core's and this file's lines use */
static void vfmt(char *o, u32 max, const char *f, va_list ap)
{
    u32 at = 0, width;
    char pad;
    while (*f && at + 1 < max) {
        if (*f != '%') {
            o[at++] = *f++;
            continue;
        }
        f++;
        pad = ' ';
        width = 0;
        if (*f == '0') pad = '0';
        while (*f >= '0' && *f <= '9') width = width * 10 + (u32)(*f++ - '0');
        while (*f == 'l') f++;
        switch (*f) {
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (s == NULL) s = "?";
            while (*s && at + 1 < max) o[at++] = *s++;
            break;
        }
        case 'c':
            o[at++] = (char)va_arg(ap, int);
            break;
        case 'd': {
            s32 v = va_arg(ap, s32);
            at = fmt_num(o, at, max, v < 0 ? (u32)-v : (u32)v, 10, width, pad, v < 0);
            break;
        }
        case 'u':
            at = fmt_num(o, at, max, va_arg(ap, u32), 10, width, pad, 0);
            break;
        case 'x':
            at = fmt_num(o, at, max, va_arg(ap, u32), 16, width, pad, 0);
            break;
        case 0:
            o[at] = 0;
            return;
        default:
            o[at++] = *f;
            break;
        }
        f++;
    }
    o[at] = 0;
}

static void say(const char *fmt, ...)
{
    char line[200];
    va_list ap;
    const char *p = "dos: nvme: ";
    u32 n = 0;
    while (*p) line[n++] = *p++;
    va_start(ap, fmt);
    vfmt(line + n, sizeof(line) - n, fmt, ap);
    va_end(ap);
    (void)rdcu_plt_log(line);
}

static void loc_text(char *b, u32 loc)
{
    static const char hex[] = "0123456789abcdef";
    b[0] = hex[(loc >> 12) & 15];
    b[1] = hex[(loc >> 8) & 15];
    b[2] = ':';
    b[3] = hex[((loc >> 3) & 31) >> 4];
    b[4] = hex[(loc >> 3) & 15];
    b[5] = '.';
    b[6] = (char)('0' + (loc & 7));
    b[7] = 0;
}

static void csay(const struct rdcu_nvc *c, const char *what)
{
    char l[8];
    loc_text(l, c->loc);
    say("%s (generation %lu): %s\n", l, c->gen, what);
}

/* ---- the core's services (rdcunvh.h, struct rdcunv_svc) ---- */

static int fn_is(const struct rdcu_nvc *c);
static void sv_stall(void *h, u32 us);

static u32 sv_rd32(void *h, u32 off)
{
    struct rdcu_nvc *c = (struct rdcu_nvc *)h;
    if (c->gone || c->other || c->bar == NULL) return 0xFFFFFFFFUL;
    return (u32)rdcu_plt_rd32(c->bar, off);
}

/* the system's stop asked, from its first call, or this one's */
static int sv_halt(void *h)
{
    return nv.closing || (((struct rdcu_nvc *)h)->jobs & RDCU_NV_J_STOP) != 0;
}

/* the bound the host set over the core's commands is past */
static int cmd_past(const struct rdcu_nvc *c)
{
    return c->core->HasDeadline && (s32)((u32)rdcu_plt_ms() - c->core->DeadlineMs) >= 0;
}

static void sv_wr32(void *h, u32 off, u32 val)
{
    struct rdcu_nvc *c = (struct rdcu_nvc *)h;
    /* nothing is written to a controller that has gone (section 11) */
    int is, adm = off == 0x1000 || (c->core != NULL && off == 0x1000 + c->core->DoorbellStride);
    int sq = off == 0x1000 || (c->core != NULL && off == 0x1000 + 2 * c->core->DoorbellStride);
    if (c->gone || c->other || c->bar == NULL) return;
    /* nor to another function that has its place before the hot plug tells the
       departure: from then every read is all ones, and the core takes it as
       gone. Not readable now, it is waited for on a stack that can park; past
       that it is taken so too, so that no step follows one not made. */
    is = fn_is(c);
    if (is < 0 && ((c->ctx != 0 && rdcu_ctx_current() == c->ctx) || rdcu_on_work_stack())) {
        u32 w0 = (u32)rdcu_plt_ms();
        while ((is = fn_is(c)) < 0 && !c->gone && !(adm && sv_halt(h)) && !(sq && cmd_past(c)) &&
               (u32)rdcu_plt_ms() - w0 < 100UL)
            sv_stall(c, 1000);
        if (c->gone) return;
    }
    if (sq && cmd_past(c)) return;      /* the bound over the command passed: not submitted, its wait ends (rdcunv_cmd) */
    /* a stop asked: no admin command's doorbell, nor one for its completion
       (rdcunv_cmd): the stop's disable ends the admin queue */
    if (adm && sv_halt(h)) return;
    if (is != 1) {
        c->other = 1;
        c->unread = is < 0;
        return;
    }
    /* a stop asked meanwhile: no enable (bring_up); the shutdown notification
       (CC.SHN not 0) is the stop's own */
    if (off == 0x14 && (val & 0xC001UL) == 1 && sv_halt(h)) return;
    rdcu_plt_wr32(c->bar, off, val);
}

/* The time asked passes: stalled within the call's budget, and past it the
   caller parked, on the controller's own stack or on the request slot, to be
   resumed by a later timer call (section 9). Off both (never on the paths
   the core waits on) only a stall. */
static void sv_stall(void *h, u32 us)
{
    struct rdcu_nvc *c = (struct rdcu_nvc *)h;
    u32 khz = (u32)rdcu_plt_khz(), t0 = (u32)rdcu_plt_ticks();
    u32 need = (us / 1000UL) * khz + (us % 1000UL) * khz / 1000UL, done, chunk, us_left;
    int own = c->ctx != 0 && rdcu_ctx_current() == c->ctx;
    int req = !own && rdcu_on_work_stack();
    for (;;) {
        /* the budget before the time: a core whose commands complete at once
           ends the call's turn here too, however short the stall */
        if ((own || req) && rdcu_budget_left() == 0) {
            c->parks++;
            if (own) (void)rdcu_ctx_park(rdcu_plt_ms());
            else rdcu_park(rdcu_ms(), NULL);
        }
        done = (u32)rdcu_plt_ticks() - t0;
        if (done >= need) return;
        chunk = need - done;
        if (chunk > 50UL * khz / 1000UL) chunk = 50UL * khz / 1000UL;
        if (own || req) {
            /* D34: never past the call's budget, the last stall clipped to it */
            u32 room = rdcu_budget_left();
            if (room == 0) {
                c->parks++;
                if (own) (void)rdcu_ctx_park(rdcu_plt_ms());
                else rdcu_park(rdcu_ms(), NULL);
                continue;
            }
            if (chunk > room) chunk = room;
        }
        us_left = chunk * 1000UL / khz;
        if (us_left == 0 && (own || req)) {
            c->parks++;
            if (own) (void)rdcu_ctx_park(rdcu_plt_ms());
            else rdcu_park(rdcu_ms(), NULL);
            continue;
        }
        rdcu_plt_stall(us_left != 0 ? us_left : 1);
    }
}

static u32 sv_ms(void *h)
{
    (void)h;
    return (u32)rdcu_plt_ms();
}

/* the core's lines, each "nvme: " first, after the controller's location */
static void sv_log(void *h, const char *fmt, ...)
{
    struct rdcu_nvc *c = (struct rdcu_nvc *)h;
    char line[200];
    va_list ap;
    u32 n = 5;
    line[0] = 'd';
    line[1] = 'o';
    line[2] = 's';
    line[3] = ':';
    line[4] = ' ';
    loc_text(line + n, c->loc);
    n += 7;
    line[n++] = ' ';
    va_start(ap, fmt);
    vfmt(line + n, sizeof(line) - n, fmt, ap);
    va_end(ap);
    (void)rdcu_plt_log(line);
}

static const struct rdcunv_svc svc = { sv_rd32, sv_wr32, sv_stall, sv_ms, sv_log, sv_halt };

/* ---- configuration space ---- */

static u32 cfg(u32 loc, u32 off, u32 len)
{
    return (u32)rdcu_plt_cfg_read(loc, off, len);
}

static void cfgw(u32 loc, u32 off, u32 len, u32 v)
{
    rdcu_plt_cfg_write(loc, off, len, v);
}

/* the function at the saved location: 1 still the one placed, its BAR0
   unchanged; 0 another (a replacement, a new assignment); -1 not readable
   now. A replacement of the same identity and class at the same BAR0 is not
   told apart until the hot plug tells its departure (section 11). */
static int fn_is(const struct rdcu_nvc *c)
{
    u32 b0 = cfg(c->loc, 0x10, 4), id = cfg(c->loc, 0, 4), cls = cfg(c->loc, 8, 4);
    if (id == 0xFFFFFFFFUL || cls == 0xFFFFFFFFUL || b0 == 0xFFFFFFFFUL) return -1;
    if (id != c->fid || (cls >> 8) != c->fcls || b0 != c->bar_at) return 0;
    if (((b0 >> 1) & 3) != 2) return 1;
    b0 = cfg(c->loc, 0x14, 4);
    return b0 == 0xFFFFFFFFUL ? -1 : b0 == 0;
}

/* Bus Master off, INTx Disable kept set, and read back (section 11): 1 where
   the read-back shows Bus Master off, 0 where it shows it on or the function
   no longer answers. Memory Space stays as it is: without Bus Master the
   controller starts no transfer, and its registers must still read, for the
   request still waiting on it and for the survey of a hot plug handle made
   anew, which takes a controller it cannot read as one still enabled. */
static int fence_cmd(struct rdcu_nvc *c)
{
    u32 cmd, rb;
    if ((c->gone && !c->unread) || (c->bar != NULL && fn_is(c) != 1)) return 0;    /* never another function's */
    cmd = cfg(c->loc, 4, 2);
    if (cmd == 0xFFFFUL) return 0;
    cfgw(c->loc, 4, 2, (cmd & ~CMD_BM) | CMD_INTX_OFF);
    rb = cfg(c->loc, 4, 2);
    return rb != 0xFFFFUL && !(rb & CMD_BM);
}

/* MSI and MSI-X off where present (PCI Local Bus Specification 3.0, 6.7 and
   6.8), polling only (question 1323 (a)) */
static void msi_off(u32 loc)
{
    u32 p, id, mc, guard = 48;
    if (!(cfg(loc, 6, 2) & 0x10)) return;
    p = cfg(loc, 0x34, 1) & 0xFC;
    while (p >= 0x40 && guard--) {
        id = cfg(loc, p, 1);
        mc = cfg(loc, p + 2, 2);
        if (id == 0x05 && (mc & 1)) cfgw(loc, p + 2, 2, mc & ~1UL);
        if (id == 0x11 && (mc & 0x8000UL)) cfgw(loc, p + 2, 2, mc & ~0x8000UL);
        p = cfg(loc, p + 1, 1) & 0xFC;
    }
}

/* BAR0's size (PCI Local Bus Specification 3.0, 6.2.5.1) with Memory Space
   off, the address written back: 0 where it holds no 32-bit memory address
   below 4 GB */
static u32 bar0(u32 loc, u32 *size)
{
    u32 b0 = cfg(loc, 0x10, 4), b1 = 0, rb, cmd;
    *size = 0;
    if (b0 == 0xFFFFFFFFUL || (b0 & 1)) return 0;
    if (((b0 >> 1) & 3) == 2) b1 = cfg(loc, 0x14, 4);
    if (b1 != 0 || (b0 & ~0xFUL) == 0) return 0;     /* above 4 GB stays a limit (task 1.6) */
    cmd = cfg(loc, 4, 2);
    cfgw(loc, 4, 2, cmd & ~CMD_MEM);
    cfgw(loc, 0x10, 4, 0xFFFFFFFFUL);
    rb = cfg(loc, 0x10, 4);
    cfgw(loc, 0x10, 4, b0);
    cfgw(loc, 4, 2, cmd);
    rb &= ~0xFUL;
    if (rb == 0) return 0;
    *size = ~rb + 1;
    return b0 & ~0xFUL;
}

/* ---- the survey before the grant (section 4; questions 1318 and 1319) ---- */

static u32 bda_disks(void)
{
    return *(volatile u8 *)0x475UL;     /* the BIOS data area's count of hard disks */
}
u32 (*rdcu_nv_bda)(void) = bda_disks;  /* a host test sets its own */

/* Question 1319 (a): every BIOS hard disk accounted for, none of them the
   NVMe function at nvme. The inventory is complete only where INT 13h
   08h's count was read (its call did not fail; the shell's count before
   its clamp, rdcu_bios_count), agrees with the BIOS data area's, is within
   what the reader covers, and every disk of the count had its EDD answer
   read; each disk then needs a valid EDD 3.0 path naming another PCI
   function. */
static int bios_clear(u32 nvme, const char **why)
{
    u32 n, k, pci;
    if (cb == NULL || !nv.n08_ok) {
        *why = "no BIOS disk inventory (INT 13h 08h not read)";
        return 0;
    }
    n = nv.bda;
    if (n != nv.n08 || n > CB_MAXBIOS) {
        *why = "the BIOS's counts of hard disks differ, or pass what is read";
        return 0;
    }
    for (k = 0; k < n; k++) {
        if (!rdcu_bios_path(k, &pci)) {
            *why = "a BIOS hard disk's EDD answer not read";
            return 0;
        }
        if (pci == 0) {
            *why = "a BIOS hard disk with no valid EDD 3.0 path";
            return 0;
        }
        if (pci - 1 == nvme) {
            *why = "a BIOS hard disk's EDD 3.0 path names it";
            return 0;
        }
    }
    return 1;
}

/* the bridges below a port as its walk finds them, for the path's checks */
struct path {
    u32 n;
    u32 loc[PATH_MAX_BR + 1], sec[PATH_MAX_BR + 1], sub[PATH_MAX_BR + 1];
};

/* Whether bridge loc forwards memory at addr to its side below: Memory
   Space on in its command register, and addr in its memory window or its
   prefetchable one (PCI-to-PCI Bridge Architecture 1.2, 3.2.2 and 3.2.5.8
   to 3.2.5.10) */
static int forwards(u32 loc, u32 addr)
{
    u32 mb, ml, pb, pl;
    if (!(cfg(loc, 4, 2) & CMD_MEM)) return 0;
    mb = (cfg(loc, 0x20, 2) & 0xFFF0UL) << 16;
    ml = ((cfg(loc, 0x22, 2) & 0xFFF0UL) << 16) | 0xFFFFFUL;
    if (mb <= ml && addr >= mb && addr <= ml) return 1;
    if ((cfg(loc, 0x24, 2) & 0xF) == 1 && (cfg(loc, 0x28, 4) != 0 || cfg(loc, 0x2C, 4) != 0)) return 0;
    pb = (cfg(loc, 0x24, 2) & 0xFFF0UL) << 16;
    pl = ((cfg(loc, 0x26, 2) & 0xFFF0UL) << 16) | 0xFFFFFUL;
    return pb <= pl && addr >= pb && addr <= pl;
}

/* An NVMe endpoint found below a port at the start: 1 where it may be
   taken. Read only: CC read once through the BAR the firmware assigned,
   where Memory Space is on, BAR0 below 4 GB and every bridge from the port
   down to its bus forwards that address; nothing sized or enabled;
   anything not readable is unknown, taken as enabled. */
static int nvme_takeable(u32 loc, const struct path *pt)
{
    u32 cmd = cfg(loc, 4, 2), b0, addr, i, bus = (loc >> 8) & 0xFF;
    volatile void *m;
    u32 cc;
    const char *why;
    char l[8];
    loc_text(l, loc);
    b0 = cfg(loc, 0x10, 4);
    addr = b0 & ~0xFUL;
    if (cmd == 0xFFFFUL || !(cmd & CMD_MEM) || (b0 & 1) || addr == 0 ||
        (((b0 >> 1) & 3) == 2 && cfg(loc, 0x14, 4) != 0)) {
        say("%s: NVMe, its register window not readable: taken as enabled\n", l);
        return 0;
    }
    for (i = 0; i < pt->n; i++) {
        if (bus < pt->sec[i] || bus > pt->sub[i]) continue;
        if (!forwards(pt->loc[i], addr)) {
            say("%s: NVMe, a bridge on its path does not forward its BAR: taken as enabled\n", l);
            return 0;
        }
    }
    m = rdcu_plt_map(addr, 0x1000);
    cc = m != NULL ? (u32)rdcu_plt_rd32(m, 0x14) : 0xFFFFFFFFUL;
    if (cc == 0xFFFFFFFFUL || (cc & 1)) {
        say("%s: NVMe, CC.EN %s: may not be taken\n", l, cc == 0xFFFFFFFFUL ? "unknown" : "1");
        return 0;
    }
    if (!bios_clear(loc, &why)) {
        say("%s: NVMe, CC.EN 0, but %s: may not be taken\n", l, why);
        return 0;
    }
    return 1;
}

/* One port judged: 1 where it may be granted, *occupied where a function
   was below it. An unknown port is one with an endpoint that may not be
   taken. */
/* Whether a card is in the slot behind port, by its Slot Status (Presence
   Detect State, where the port implements a slot) or its Link Status (Data
   Link Layer Link Active, where the port reports it) (PCI Express Base
   Specification 7.5.3.2, 7.5.3.6, 7.5.3.8 and 7.5.3.11); 1 also where they
   cannot be read or the port has neither */
static int card_in(u32 port)
{
    u32 cap = cfg(port, 0x34, 1) & 0xFC, guard = 48, ls, ss, slot, dll;
    while (cap >= 0x40 && cfg(port, cap, 1) != 0x10 && guard--) cap = cfg(port, cap + 1, 1) & 0xFC;
    if (cap < 0x40 || cfg(port, cap, 1) != 0x10) return 1;
    ss = cfg(port, cap + 0x1A, 2);
    ls = cfg(port, cap + 0x12, 2);
    if (ss == 0xFFFFUL || ls == 0xFFFFUL) return 1;
    slot = cfg(port, cap + 2, 2);
    dll = cfg(port, cap + 0x0C, 4);
    if (slot == 0xFFFFUL || dll == 0xFFFFFFFFUL) return 1;
    slot &= 0x100;
    dll &= 0x100000UL;
    if (!slot && !dll) return 1;
    return (slot && (ss & 0x40)) || (dll && (ls & 0x2000));
}

/* The survey's configuration reads within its one call, interrupts off:
   at most rdcu_nv_survey_reads function probes in all (a function's
   identity read; each that answers adds a few more), a port past them
   unknown, kept out and logged */
#define SV_READS_MAX 1024u
unsigned long rdcu_nv_survey_reads = SV_READS_MAX;
static u32 sv_left;

static int port_ok(u32 port, u32 *occupied, u32 *nvme)
{
    u32 b, sec, sub, bus, dev, fn, loc, id, cls, hdr, i, k, ans, bseen = 0;      /* bseen: the BIOS disks whose controllers the walk read */
    static struct path pt;              /* too large for the boot loop's stack; one walk at a time */
    char l[8];
    *occupied = 0;
    *nvme = 0;
    loc_text(l, port);
    b = cfg(port, 0x18, 4);
    if (cfg(port, 0, 4) == 0xFFFFFFFFUL || b == 0xFFFFFFFFUL) {
        say("port %s: its configuration space not readable: kept out of the grant\n", l);
        return 0;
    }
    sec = (b >> 8) & 0xFF;
    sub = (b >> 16) & 0xFF;
    if (sec == 0 || sub < sec || sec <= ((port >> 8) & 0xFF)) {
        /* no bus below: empty where no card is present (Slot Status, Presence
           Detect State, PCI Express Base Specification 7.5.3.11) */
        if (!card_in(port)) return 1;
        say("port %s: a card present with no bus below it: kept out of the grant\n", l);
        return 0;
    }
    /* the port is the path's first bridge; those found below it follow, each
       before the buses it leads to. Each bridge's own secondary bus is read,
       and only that: a function lies on the secondary bus of the bridge it
       is reached through, never elsewhere in a reserved range. */
    pt.n = 1;
    pt.loc[0] = port;
    pt.sec[0] = sec;
    pt.sub[0] = sub;
    for (k = 0; k < pt.n; k++) {
        bus = pt.sec[k];
        ans = 0;
        for (dev = 0; dev < 32; dev++)
            for (fn = 0; fn < 8; fn++) {
                loc = RDCU_PLT_LOC(bus, dev, fn);
                if (sv_left == 0) {
                    loc_text(l, port);
                    say("port %s: past the survey's %lu reads: kept out of the grant\n", l, rdcu_nv_survey_reads);
                    return 0;
                }
                sv_left--;
                id = cfg(loc, 0, 4);
                if (id == 0xFFFFFFFFUL || id == 0) {
                    if (fn == 0) break;
                    continue;
                }
                *occupied = 1;
                ans = 1;
                for (i = 0; cb != NULL && i < nv.bda && i < CB_MAXBIOS; i++)
                    if (rdcu_bios_path(i, &hdr) && hdr == loc + 1) bseen |= 1UL << i;
                cls = cfg(loc, 8, 4);   /* each read once, and judged by that read */
                hdr = cfg(loc, 0x0C, 4);
                if (cls == 0xFFFFFFFFUL || hdr == 0xFFFFFFFFUL) {
                    /* it answered, but its class or header did not: unknown, not a
                       function of another kind */
                    loc_text(l, loc);
                    say("%s below a port: its class not readable: the port kept out\n", l);
                    return 0;
                }
                hdr = (hdr >> 16) & 0xFF;
                if ((hdr & 0x7F) == 1) {
                    u32 bb = cfg(loc, 0x18, 4), s2 = (bb >> 8) & 0xFF, u2 = (bb >> 16) & 0xFF;
                    if (s2 == 0 && card_in(loc)) {
                        /* no bus below it, but a card or a link there: unknown */
                        loc_text(l, loc);
                        say("bridge %s below a port: no bus below it, its link occupied: the port kept out\n", l);
                        return 0;
                    }
                    /* its range within that of the bridge it is reached through;
                       one that does not read is no range either */
                    if (bb == 0xFFFFFFFFUL || (s2 != 0 && (s2 <= bus || u2 < s2 || u2 > pt.sub[k]))) {
                        loc_text(l, loc);
                        say("bridge %s below a port: its bus numbers do not lead below it: the port kept out\n", l);
                        return 0;
                    }
                    if (s2 != 0) {
                        if (pt.n > PATH_MAX_BR) {
                            say("port %s: more bridges below it than are followed: kept out of the grant\n", l);
                            return 0;
                        }
                        pt.loc[pt.n] = loc;
                        pt.sec[pt.n] = s2;
                        pt.sub[pt.n] = u2;
                        pt.n++;
                    }
                } else if ((cls >> 8) == CLS_NVME) {
                    *nvme = 1;
                    if (!nvme_takeable(loc, &pt)) return 0;
                }
                if (fn == 0 && !(hdr & 0x80)) break;
            }
        /* each branch judged for itself: a card or a link below a bridge
           with nothing answering on its bus is unknown, not empty, whatever
           answered elsewhere (the bridge itself is not its occupant) */
        if (!ans && card_in(pt.loc[k])) {
            loc_text(l, pt.loc[k]);
            if (k == 0) say("port %s: a card present whose functions do not answer: kept out of the grant\n", l);
            else say("bridge %s below a port: its link occupied, nothing answering below it: the port kept out\n", l);
            return 0;
        }
    }
    /* a BIOS disk's own controller on one of its buses that did not read in
       the walk is there all the same: its EDD path is the evidence, not the
       empty read, whatever it reads by now */
    if (cb != NULL)
        for (k = 0; k < nv.bda && k < CB_MAXBIOS; k++) {
            if (!rdcu_bios_path(k, &id) || id == 0) continue;
            loc = id - 1;
            if (((loc >> 8) & 0xFF) < sec || ((loc >> 8) & 0xFF) > sub || (bseen & (1UL << k))) continue;
            loc_text(l, port);
            say("port %s: a BIOS hard disk's controller below it did not read: kept out of the grant\n", l);
            return 0;
        }
    return 1;
}

/* the bridges among the scan's functions, their bus ranges read once */
#define BRIDGES_MAX 64u
static struct { u32 loc, sec, sub; } br[BRIDGES_MAX];
static u32 nbr;

/* 0 where there are more bridges than the table holds, or one does not
   read: the sharing then not known */
static int bridges(const unsigned long *locs, unsigned n)
{
    unsigned i;
    u32 r, sec, sub;
    nbr = 0;
    for (i = 0; i < n; i++) {
        r = cfg((u32)locs[i], 0x0C, 4);
        if (r != 0xFFFFFFFFUL && ((r >> 16) & 0x7F) != 1) continue;
        if (r != 0xFFFFFFFFUL) r = cfg((u32)locs[i], 0x18, 4);
        if (r == 0xFFFFFFFFUL) return 0;        /* what it leads to not known */
        sec = (r >> 8) & 0xFF;
        sub = (r >> 16) & 0xFF;
        if (sec == 0 || sub < sec) continue;
        if (nbr == BRIDGES_MAX) return 0;
        br[nbr].loc = (u32)locs[i];
        br[nbr].sec = sec;
        br[nbr].sub = sub;
        nbr++;
    }
    return 1;
}

/* whether two functions share a bridge, or one is below the other */
static int share(u32 a, u32 b)
{
    u32 i, ab = (a >> 8) & 0xFF, bb = (b >> 8) & 0xFF;
    for (i = 0; i < nbr; i++) {
        if (br[i].loc == a && bb >= br[i].sec && bb <= br[i].sub) return 1;
        if (br[i].loc == b && ab >= br[i].sec && ab <= br[i].sub) return 1;
        if (ab >= br[i].sec && ab <= br[i].sub && bb >= br[i].sec && bb <= br[i].sub) return 1;
    }
    return 0;
}

/* a port a connection manager's action named as its tunnel's path */
static int named_port(u32 port)
{
    u32 i;
    for (i = 0; i < nv.nnamed; i++)
        if (nv.named[i].port == port) return 1;
    return 0;
}

static unsigned nv_survey(const unsigned long *locs, unsigned n, unsigned long *ports, unsigned np, int whole)
{
    u32 keep[SURVEY_MAX], occ[SURVEY_MAX], nvm[SURVEY_MAX], tun[SURVEY_MAX], hits;
    unsigned i, j, k, kept = 0;
    unsigned long hl;
    char l[8];
    nv.nsv = 0;
    nv.nwithheld = 0;
    nv.n08_ok = (u32)rdcu_bios_count(&nv.n08);
    nv.bda = rdcu_nv_bda();
    if (np > SURVEY_MAX) {
        np = SURVEY_MAX;
        whole = 0;
    }
    for (i = 0; i < n; i++) {
        /* one directly attached: named in the log, nothing written (section 2) */
        if ((cfg((u32)locs[i], 8, 4) >> 8) != CLS_NVME) continue;
        for (j = 0; j < np; j++) {
            hl = cfg((u32)ports[j], 0x18, 4);
            if (((locs[i] >> 8) & 0xFF) >= ((hl >> 8) & 0xFF) && ((locs[i] >> 8) & 0xFF) <= ((hl >> 16) & 0xFF) &&
                ((hl >> 8) & 0xFF) != 0)
                break;
        }
        if (j < np) continue;
        loc_text(l, (u32)locs[i]);
        say("%s: an NVMe controller not behind a hot plug port: left alone\n", l);
    }
    if (np == 0 && rdcu_tb_host_loc(0) == 0xFFFFFFFFUL) return 0;      /* nothing to grant or to hold back */
    if (!whole || !bridges(locs, n)) {
        /* without /NVME the ports are granted as before where nothing was
           looked at: there is no NVMe drive known to protect */
        if (!nv.admit) return np;
        /* a disk of the BIOS's may be on a port not told, or which ports
           share a path cannot be told: none granted, every host interface's
           managers held back, as /NOTB */
        say("%s: no port granted, every connection manager held back for the run\n",
            whole ? "more bridges than are followed, or one that does not read" : "more functions or hot plug ports than are read");
        for (k = 0; (hl = rdcu_tb_host_loc(k)) != 0xFFFFFFFFUL && k < HOSTS_MAX; k++)
            if (nv.nwithheld < HOSTS_MAX) nv.withheld[nv.nwithheld++] = (u32)hl;
        return 0;
    }
    sv_left = (u32)rdcu_nv_survey_reads;
    for (i = 0; i < np; i++) {
        keep[i] = !port_ok((u32)ports[i], &occ[i], &nvm[i]);
        /* without /NVME a port is kept out only for an NVMe endpoint that may
           not be taken: a slot that is merely not to be read is granted as it
           was before there was NVMe (a card with no bus number yet, say) */
        if (keep[i] && !nv.admit && !nvm[i]) {
            keep[i] = 0;
            occ[i] = 1;
        }
    }
    /* Where NVMe drives were asked for, a port with an NVMe endpoint that will
       not be served stays out of the grant too (a port no connection manager
       names: question
       1318, taken strictly, so that a tunnel a firmware or pre-OS manager
       made and none here names is not served), so that the core's hot
       plug never writes its Command register or its BARs: a directly attached
       one is left untouched (section 4). A limit: an NVMe function that
       arrives later behind a granted port that is not a tunnel's is placed
       by the core's hot plug, which writes its BARs and Command register,
       before this side declines it. */
    for (i = 0; i < np; i++) {
        tun[i] = (u32)named_port((u32)ports[i]);
        /* where NVMe was not asked for at all (no /NVME), a port whose
           controller may be taken is granted as before: its other devices are
           served, and the controller is left (nv_placed) */
        if (keep[i] || !nvm[i] || !nv.admit || tun[i]) continue;
        keep[i] = 3;
        loc_text(l, (u32)ports[i]);
        say("port %s: an NVMe endpoint below it not served (not a tunnel's port): kept out of the grant, left as found\n", l);
    }
    /* Every port withheld is marked before this: a port sharing a bridge with
       one (an ancestor's, a sibling's or one below it) is kept with it, so
       that nothing done to a granted port reaches the withheld path */
    for (i = 0; i < np; i++) {
        if (keep[i] == 0 || keep[i] == 2) continue;
        for (j = 0; j < np; j++)
            if (!keep[j] && share((u32)ports[i], (u32)ports[j])) {
                keep[j] = 2;
                loc_text(l, (u32)ports[j]);
                say("port %s: shares a bridge with a port kept out: kept out too\n", l);
            }
    }
    for (i = 0; i < np; i++)
        if (keep[i]) kept++;
    /* the connection managers cannot be told to leave one tunnel standing
       through their stop, suspend and teardown: the host interface above a
       kept port gets no handle for the run, as /NOTB leaves one; where none is
       found above it, none gets one. A port kept for its NVMe endpoint alone
       (one not a tunnel's included) is held so too: its tunnel, if it is one, left as
       found. */
    for (i = 0; i < np && kept != 0; i++) {
        if (!keep[i]) continue;
        hits = 0;
        for (k = 0; (hl = rdcu_tb_host_loc(k)) != 0xFFFFFFFFUL && k < HOSTS_MAX; k++)
            if (share((u32)ports[i], (u32)hl)) {
                hits++;
                for (j = 0; j < nv.nwithheld && nv.withheld[j] != (u32)hl; j++)
                    ;
                if (j == nv.nwithheld && nv.nwithheld < HOSTS_MAX) nv.withheld[nv.nwithheld++] = (u32)hl;
            }
        if (hits == 0 && rdcu_tb_host_loc(0) != 0xFFFFFFFFUL) {
            loc_text(l, (u32)ports[i]);
            say("port %s: no host interface found above it: every connection manager held back for the run\n", l);
            for (k = 0; (hl = rdcu_tb_host_loc(k)) != 0xFFFFFFFFUL && k < HOSTS_MAX; k++) {
                for (j = 0; j < nv.nwithheld && nv.withheld[j] != (u32)hl; j++)
                    ;
                if (j == nv.nwithheld && nv.nwithheld < HOSTS_MAX) nv.withheld[nv.nwithheld++] = (u32)hl;
            }
        }
    }
    for (i = k = 0; i < np; i++) {
        if (keep[i]) continue;
        nv.sv[nv.nsv].port = (u32)ports[i];
        nv.sv[nv.nsv].occupied = occ[i];
        nv.nsv++;
        ports[k++] = ports[i];
    }
    if (kept) say("%u port(s) kept out of the hot plug's grant, left as found\n", kept);
    return k;
}

/* a port the connection manager of host interface host named as its tunnel's
   path (rdcuhp.c) */
static void nv_named(unsigned host, unsigned long port)
{
    u32 j;
    for (j = 0; j < nv.nnamed && nv.named[j].port != (u32)port; j++)
        ;
    if (j == NAMED_MAX) return;
    if (j == nv.nnamed) nv.nnamed++;
    nv.named[j].port = (u32)port;
    nv.named[j].host = (u32)host;
}

/* a port, or every one (0xFFFFFFFF), of one host interface, or of each
   (0xFFFFFFFF): no longer named */
static void nv_unnamed(unsigned host, unsigned long port)
{
    u32 j, k;
    for (j = k = 0; j < nv.nnamed; j++)
        if ((host != 0xFFFFFFFFU && nv.named[j].host != (u32)host) ||
            (port != 0xFFFFFFFFUL && nv.named[j].port != (u32)port))
            nv.named[k++] = nv.named[j];
    nv.nnamed = k;
}

static int nv_cm_off(unsigned long host)
{
    u32 j;
    for (j = 0; j < nv.nwithheld; j++)
        if (nv.withheld[j] == (u32)host) return 1;
    return 0;
}

/* A port found occupied stays judged so for the run, for every placement
   behind it: one this driver served before the hot plug's handle was made
   anew (Windows' exit) was left disabled by its stop and passes the same
   checks again; one found enabled is left */
static int port_occupied(u32 port)
{
    u32 i;
    for (i = 0; i < nv.nsv; i++)
        if (nv.sv[i].port == port) return (int)nv.sv[i].occupied;
    return 1;                           /* a port not surveyed: judged as one found occupied */
}

/* ---- pages, proof, the fence ---- */

static void pages_free(struct rdcu_nvc *c)
{
    if (c->pages) rdcu_plt_dma_free(c->pages, RDCU_NV_PAGES * RDCU_NV_PAGE_BYTES);
    if (c->bnc) rdcu_plt_dma_free(c->bnc, RDCU_NV_BOUNCE_BYTES);
    c->pages = c->bnc = NULL;
}

/* Section 8: the pages given back only on the proof (CSTS.RDY read 0 after
   CC.EN 0, and the command register read back with Bus Master off), else
   kept for the run, never handed out again, and the XMS block with them */
static void pages_settle(struct rdcu_nvc *c, int fenced)
{
    if (c->pages == NULL && c->bnc == NULL) return;
    if (!c->gone && fenced && c->core != NULL && rdcunv_disabled(c->core)) {
        pages_free(c);
        return;
    }
    c->pages = c->bnc = NULL;
    c->kept = 1;
    if (!nv.kept) say("a controller's pages kept: the XMS block is kept at the unload\n");
    nv.kept = 1;
}

static int pages_take(struct rdcu_nvc *c)
{
    unsigned long pa = 0, ba = 0;
    u8 *p;
    u32 k;
    if (c->pages == NULL) c->pages = rdcu_plt_dma_alloc(RDCU_NV_PAGES * RDCU_NV_PAGE_BYTES, 4096, &pa);
    else pa = c->mem.asq_pa;
    if (c->pages == NULL) return 0;
    if (c->bnc == NULL) c->bnc = rdcu_plt_dma_alloc(RDCU_NV_BOUNCE_BYTES, 4096, &ba);
    else ba = c->mem.bounce_pa;
    if (c->bnc == NULL) {
        pages_free(c);
        return 0;
    }
    p = (u8 *)c->pages;
    /* the queues zeroed before each start: a stale phase bit never looks new
       (section 8); the call's budget looked at at each page */
    for (k = 0; k < RDCU_NV_PAGES; k++) {
        sv_stall(c, 1);
        rdcunv_zero(p + k * RDCU_NV_PAGE_BYTES, RDCU_NV_PAGE_BYTES);
    }
    c->mem.asq = p;
    c->mem.acq = p + 0x1000;
    c->mem.iosq = p + 0x2000;
    c->mem.iocq = p + 0x3000;
    c->mem.prp = p + 0x4000;
    c->mem.id = p + 0x5000;
    c->mem.asq_pa = (u32)pa;
    c->mem.acq_pa = (u32)pa + 0x1000;
    c->mem.iosq_pa = (u32)pa + 0x2000;
    c->mem.iocq_pa = (u32)pa + 0x3000;
    c->mem.prp_pa = (u32)pa + 0x4000;
    c->mem.id_pa = (u32)pa + 0x5000;
    c->mem.bounce = c->bnc;
    c->mem.bounce_pa = (u32)ba;
    return 1;
}

/* The direct fence of an abandoned stack, a restart's fence and the unload:
   CC.EN 0 and the command register's Bus Master off,
   writes with no wait (sections 9 and 11). 1 where the read-back shows Bus
   Master off. */
static int fence_now(struct rdcu_nvc *c)
{
    if ((c->gone && !c->unread) || c->bar == NULL || fn_is(c) != 1) return 0;
    /* none of the core's registers where it is not attached yet, or where its
       window was given up as not readable (sv_wr32): Bus Master off then stops
       what it may still write */
    if (c->core != NULL && c->core->svc != NULL && !c->unread) rdcunv_fence_now(c->core);
    return fence_cmd(c);
}

/* the outcome of one whose start is not begun: clean where it never was
   started, else that of the stop before (a suspend's), never better */
static u32 unbegun(const struct rdcu_nvc *c)
{
    if (c->starts != 0 && c->bar != NULL && c->outcome != RDCUNV_OUT_CLEAN) return c->outcome;
    return c->kept ? RDCUNV_OUT_NOTCONF : RDCUNV_OUT_CLEAN;
}

/* the outcome of a stop that has no ordered end: not confirmed where the
   read-back shows Bus Master off, not fenced where it does not, gone; one
   whose start is not begun has nothing to fence, and nothing is written to
   it (the state is the one before the stop) */
static u32 hard_outcome(struct rdcu_nvc *c)
{
    int f;
    if (c->gone) return RDCUNV_OUT_GONE;
    if (c->bar == NULL || c->state == RDCU_NV_PLACED) return unbegun(c);
    f = fence_now(c);
    /* written with no wait: CSTS.RDY read now proves nothing, the pages kept */
    pages_settle(c, 0);
    return f ? RDCUNV_OUT_NOTCONF : RDCUNV_OUT_NOTFENCED;
}

static void answer(struct rdcu_nvc *c, u32 clean)
{
    if (!c->hp_stop) return;
    c->hp_stop = 0;
    if (nv.nans < ANSWERS_MAX) {
        nv.ans[nv.nans].loc = c->loc;
        nv.ans[nv.nans].gen = c->gen;
        nv.ans[nv.nans].clean = clean;
        nv.nans++;
    }
}

/* The generations whose stop ended clean, kept past their slot's reuse, so
   that a STOP of one that comes later is answered as it ended. Only clean
   outcomes are kept: a generation not found (never driven here, ended any
   other way, or evicted, the oldest first) is answered not clean (section
   10, stale events), so an eviction never turns an outcome clean. */
static void hist_put(u32 loc, u32 gen, u32 clean)
{
    u32 i, k;
    for (i = 0; i < nv.nhist; i++)
        if (nv.hist[i].loc == loc && nv.hist[i].gen == gen) break;
    if (!clean) {
        if (i < nv.nhist) {
            for (k = i + 1; k < nv.nhist; k++) nv.hist[k - 1] = nv.hist[k];
            nv.nhist--;
        }
        return;
    }
    if (i == nv.nhist) {
        if (nv.nhist == HIST_MAX) {
            for (k = 1; k < HIST_MAX; k++) nv.hist[k - 1] = nv.hist[k];
            i = HIST_MAX - 1;
        } else {
            nv.nhist++;
        }
    }
    nv.hist[i].loc = loc;
    nv.hist[i].gen = gen;
    nv.hist[i].clean = 1;
}

/* 1 where generation gen at loc ended clean here */
static int hist_clean(u32 loc, u32 gen)
{
    u32 i;
    for (i = 0; i < nv.nhist; i++)
        if (nv.hist[i].loc == loc && nv.hist[i].gen == gen) return 1;
    return 0;
}

static void set_outcome(struct rdcu_nvc *c, u32 out)
{
    static const char *const name[4] = { "clean", "not confirmed", "not fenced", "gone" };
    /* a stop that did not end clean marks the drive, and no stop of a marked
       one is clean (record 0052, section 11) */
    if (out != RDCUNV_OUT_CLEAN) rdcu_nvb_unsafe(c);
    else if (rdcu_nvb_is_unsafe(c)) out = RDCUNV_OUT_NOTCONF;
    c->outcome = out;
    c->has_outcome = 1;
    c->jobs &= ~(RDCU_NV_J_STOP | RDCU_NV_J_RESET | RDCU_NV_J_RETIRE | RDCU_NV_J_START);
    c->stops++;
    csay(c, name[out & 3]);
    hist_put(c->loc, c->gen, out == RDCUNV_OUT_CLEAN && !c->kept);
    answer(c, out == RDCUNV_OUT_CLEAN);
}

/* ---- the jobs, on the controller's work stack ---- */

/* The time left of the stop's bound */
static u32 left(const struct rdcu_nvc *c)
{
    u32 used = (u32)rdcu_plt_ms() - c->stop_t0;
    return used < c->stop_bound ? c->stop_bound - used : 0;
}

/* the drain's and the flushes' share of the stop's bound as it is now: a
   removal's may be shortened by the system's stop while it goes on */
#define HALF(c)         ((c)->stop_bound / 2)

/* a request in flight finished, or its share of the bound spent */
static int wait_owner(struct rdcu_nvc *c)
{
    while (c->owner == RDCU_NV_OWN_REQ) {
        if ((u32)rdcu_plt_ms() - c->stop_t0 >= HALF(c)) return 0;
        sv_stall(c, 1000);
    }
    c->owner = RDCU_NV_OWN_STACK;
    return 1;
}

static void job_stop(struct rdcu_nvc *c)
{
    u32 k;
    int rc, out = RDCUNV_OUT_GONE, f;
    c->closed = 1;
    if (c->state == RDCU_NV_PLACED || c->core == NULL || c->bar == NULL) {
        /* nothing of it started: nothing to stop */
        c->state = c->how == 0 ? RDCU_NV_DEAD : RDCU_NV_STOPPED;
        set_outcome(c, unbegun(c));
        return;
    }
    if (!wait_owner(c)) {
        csay(c, "the request in flight not ended within half the stop's bound");
        c->state = c->how == 0 ? RDCU_NV_DEAD : RDCU_NV_STOPPED;
        rdcu_nvb_away(c, "stopped");
        set_outcome(c, hard_outcome(c));
        return;
    }
    /* the flushes held to half the bound, a command in flight included: the
       core gives each up at the earlier of its own timeout and this */
    if ((u32)rdcu_plt_ms() - c->stop_t0 < HALF(c))
        rdcunv_deadline(c->core, HALF(c) - ((u32)rdcu_plt_ms() - c->stop_t0));
    for (k = 0; k < c->nd; k++) {
        if (!c->disk[k].used) continue;
        if ((u32)rdcu_plt_ms() - c->stop_t0 >= HALF(c)) {
            rdcu_nvb_unsafe(c);         /* past half the bound: not made, not confirmed */
            continue;
        }
        rc = rdcunv_flush(c->core, c->disk[k].nsid);
        if (rc != RDCUNV_OK) {
            rdcu_nvb_unsafe(c);         /* marked at once: a flush of all asked meanwhile counts it */
            say("namespace %lu: its flush failed (%d)\n", c->disk[k].nsid, rc);
            if (rc == RDCUNV_E_GONE) break;
        } else {
            c->disk[k].dirty = 0;
        }
    }
    rdcunv_deadline(c->core, 0);
    rdcu_nvb_away(c, "stopped");
    /* the disable's share from the calling stop's whole bound, what is left
       of it for the shutdown (section 11) */
    if (!c->core->Gone) (void)rdcunv_stop_in(c->core, c->stop_bound, left(c), &out);
    if (c->core->Gone) c->gone = 1;
    f = fence_cmd(c);
    if (c->gone) {
        out = RDCUNV_OUT_GONE;
    } else if (!f) {
        out = RDCUNV_OUT_NOTFENCED;
    }
    if (out == RDCUNV_OUT_CLEAN && (u32)rdcu_plt_ms() - c->stop_t0 > c->stop_bound) out = RDCUNV_OUT_NOTCONF;
    /* at Windows' start a clean stop keeps the pages: Windows' driver runs the
       controller in them, DOS's own memory (record 0010, section 25) */
    if (c->how != RDCU_TB_HANDOVER || out != RDCUNV_OUT_CLEAN) pages_settle(c, f);
    c->owner = RDCU_NV_OWN_NONE;
    /* a removal (the safe removal, a disk the block layer refused) takes the
       controller away; the stops of the system keep it for the start after */
    c->state = c->how == 0 || c->gone ? RDCU_NV_DEAD : RDCU_NV_STOPPED;
    set_outcome(c, (u32)out);
}

/* section 10: the disks taken away as removed and the controller left
   disabled until the hot plug places it again */
static void job_retire(struct rdcu_nvc *c, const char *why)
{
    u32 t0 = (u32)rdcu_plt_ms();
    int f;
    c->closed = 1;
    c->owner = RDCU_NV_OWN_STACK;
    csay(c, why);
    rdcu_nvb_away(c, "removed");
    if (!c->gone && c->core != NULL && fn_is(c) == 1) {
        rdcunv_fence_now(c->core);
        while (!rdcunv_disabled(c->core) && !c->core->Gone && (u32)rdcu_plt_ms() - t0 < c->core->ReadyMs)
            sv_stall(c, 1000);
        if (c->core->Gone) c->gone = 1;
    }
    f = fence_cmd(c);
    pages_settle(c, f);
    hist_put(c->loc, c->gen, 0);        /* removed, not stopped: never a clean answer */
    c->owner = RDCU_NV_OWN_NONE;
    c->state = RDCU_NV_DEAD;
    c->jobs &= RDCU_NV_J_STOP;          /* a stop asked meanwhile answered by body() */
}

static void job_reset(struct rdcu_nvc *c)
{
    int rc;
    c->owner = RDCU_NV_OWN_STACK;
    c->resets++;
    csay(c, "a command hung: the controller reset");
    rc = rdcunv_reset(c->core);
    if (c->gone) rc = RDCUNV_E_GONE;
    c->reset_rc = (u32)rc;
    c->owner = RDCU_NV_OWN_NONE;
    if (rc == RDCUNV_OK) {
        /* the namespaces as the core serves them now: one served anew gets its
           disk, one no longer served is taken away (the worker's) */
        rdcu_nvb_resync(c);
        return;
    }
    if (rc == RDCUNV_E_HALT) {
        c->closed = 1;                  /* left disabled, its disks the stop's to take out */
        return;
    }
    if (rc == RDCUNV_E_GONE) {
        c->closed = 1;
        if (c->writing && !c->gone) csay(c, "a write in flight may not have reached the disk");
        c->gone = 1;
        rdcu_nvb_away(c, "gone");
        pages_settle(c, 0);
        c->state = RDCU_NV_DEAD;
        return;
    }
    job_retire(c, rc == RDCUNV_E_CHANGED ? "after the reset a namespace or the controller differs"
                                         : "the reset failed");
}

/* an abandoned stack is never resumed and cannot be given back
   (rdcu_ctx_free refuses a parked one): kept for the run and counted, the
   entry free to take a new one */
static void ctx_retire(struct rdcu_nvc *c)
{
    if (nv.ctx_kept++ == 0) say("an abandoned work stack kept for the run\n");
    c->ctx = 0;
    c->abandoned = 0;
}

/* the work stacks abandoned this run, those whose entry is not given back yet
   among them */
static u32 stacks_lost(void)
{
    u32 i, n = nv.ctx_kept;
    for (i = 0; i < RDCU_NV_MAXCTL; i++)
        if (rdcu_nvc[i].state != RDCU_NV_FREE && rdcu_nvc[i].abandoned) n++;
    return n;
}

/* An NVMe function on a port found occupied, before anything of it is changed
   (section 4): its CC.EN read through the BAR it has, Memory Space on for that
   alone and put back; 1 where it reads 0. One with no BAR to read through is
   bar0()'s to refuse, which writes nothing to it. */
static int found_off(struct rdcu_nvc *c)
{
    u32 b0 = cfg(c->loc, 0x10, 4), was = cfg(c->loc, 4, 2), cc, cs;
    volatile void *m;
    if ((b0 & 1) || (b0 & ~0xFUL) == 0 || (((b0 >> 1) & 3) == 2 && cfg(c->loc, 0x14, 4) != 0)) return 1;
    m = rdcu_plt_map(b0 & ~0xFUL, 0x1000);
    if (m == NULL || was == 0xFFFFUL) return 0;
    if (!(was & CMD_MEM)) cfgw(c->loc, 4, 2, was | CMD_MEM);
    cc = (u32)rdcu_plt_rd32(m, 0x14);
    cs = (u32)rdcu_plt_rd32(m, 0x1C);
    if (!(was & CMD_MEM)) cfgw(c->loc, 4, 2, was);
    /* disabled: CC.EN 0 and CSTS.RDY 0 (all ones has both bits set) */
    return cc != 0xFFFFFFFFUL && !(cc & 1) && !(cs & 1);
}

/* A start that ends before the core has it: the command register fenced, and
   where that does not read back, no clean end of it, its entry kept for the
   fence to be made again */
static void unserve(struct rdcu_nvc *c)
{
    if (fence_cmd(c)) return;
    c->outcome = RDCUNV_OUT_NOTFENCED;
    c->kept = nv.kept = 1;
}

/* Its port's name taken back while it starts (a resync): waited for, for
   NAME_MS at most (3), nothing more done to it, until a connection manager names the
   port again, a stop is asked or the function is gone (0) */
static int name_back(struct rdcu_nvc *c)
{
    u32 t0 = (u32)rdcu_plt_ms();
    for (;;) {
        /* a stop asked comes first, named or not, the system's from its first call */
        if (c->gone || nv.closing || (c->jobs & RDCU_NV_J_STOP)) return 0;
        if (named_port(c->port)) return 1;
        if ((u32)rdcu_plt_ms() - t0 >= NAME_MS) return 3;
        sv_stall(c, 1000);
    }
}

/* fn_is(), waited for while the place does not read, for up to a second */
static int fn_wait(struct rdcu_nvc *c)
{
    u32 t0 = (u32)rdcu_plt_ms();
    int is;
    while ((is = fn_is(c)) < 0 && !c->gone && (u32)rdcu_plt_ms() - t0 < 1000UL) sv_stall(c, 1000);
    return is;
}

/* 1 its port named and the function there still the one placed, both seen in
   the same call; 0 another, -1 not readable, 2 a stop asked or it is gone,
   3 its port not named again in time */
static const char no_name[] = "its port not named again within 30 s: left disabled";
static int still_it(struct rdcu_nvc *c)
{
    int is;
    for (;;) {
        is = name_back(c);
        if (is != 1) return is == 0 ? 2 : 3;
        is = fn_wait(c);
        if (c->gone) return 2;
        if (is != 1 || (named_port(c->port) && !nv.closing && !(c->jobs & RDCU_NV_J_STOP))) return is;    /* either may change in the wait */
    }
}

/* a start given up before anything is written: owed still, as it was placed */
static void start_later(struct rdcu_nvc *c)
{
    c->starts--;
    c->owner = RDCU_NV_OWN_NONE;
    c->state = RDCU_NV_PLACED;
}

static void job_start(struct rdcu_nvc *c)
{
    u32 size = 0, need, pa, len, cc, t0, k, busy = 0;
    int rc, is;
    c->owner = RDCU_NV_OWN_STACK;
    if (stacks_lost() >= CTX_KEPT_MAX) {
        /* the limit met since its placement, or while it was suspended */
        say("its start not made: %u work stacks abandoned this run\n", stacks_lost());
        goto dead;
    }
    c->starts++;
    c->state = RDCU_NV_STARTING;
    hist_put(c->loc, c->gen, 0);        /* a stop's clean end holds only until the start after it */
    if (c->core == NULL) c->core = (struct rdcunv_ctl *)rdcu_plt_alloc(rdcunv_ctl_size());
    if (c->core == NULL) {
        csay(c, "no heap for its state: not served");
        goto dead;
    }
    if (c->bar == NULL) rdcunv_zero(c->core, rdcunv_ctl_size());        /* not attached yet: no services */
    if (c->bar != NULL) {
        /* the start after a suspend: nothing written until the function is
           seen to be the one placed; another is taken as gone, the hot plug's
           placement of it awaited */
        is = fn_wait(c);
        if (c->gone) goto dead;
        /* after Windows the connection managers are made anew and name their
           ports again: waited for, as at a first start */
        if (c->how == RDCU_TB_HANDOVER && !named_port(c->port)) {
            is = name_back(c);
            if (is == 3) {
                job_retire(c, no_name);
                return;
            }
            if (c->gone) goto dead;
            if (is == 0) {
                start_later(c);
                return;
            }
            is = fn_wait(c);
            if (c->gone) goto dead;
        }
        if (!named_port(c->port)) {
            /* the tunnel went down, or its connection manager was torn down
               after a resume that failed: no longer one to serve (section 4);
               looked at after the wait, in which it may go */
            csay(c, "after the suspend: its port no longer a tunnel's: taken as gone, nothing written");
            c->gone = 1;
            pages_settle(c, 0);
            goto dead;
        }
        if (sv_halt(c)) {               /* the stop asked ends it as it was */
            start_later(c);
            return;
        }
        if (is < 0) {
            /* neither the one placed nor gone: nothing written, and what is
               known of its last stop kept, for the restart's fence */
            csay(c, "after the suspend: its configuration space does not read: not served");
            goto dead;
        }
        if (is == 0) {
            csay(c, "after the suspend: not the function placed, or its BAR0 moved: taken as gone, nothing written");
            c->gone = 1;
            pages_settle(c, 0);
            goto dead;
        }
        if (c->how == RDCU_TB_HANDOVER && !found_off(c)) {
            /* after Windows had it (design record 0052, section 13, point 4): DOS's stop
               wrote CC.EN 0, so one enabled now is still another driver's: nothing written.
               After a suspend the firmware may have enabled it, and it is disabled below */
            csay(c, "after the stop: found enabled: left as found");
            /* another's now: nothing more is ever written to it, as to one that
               has gone, and the pages of this driver's queues are kept */
            c->gone = 1;
            pages_settle(c, 0);
            c->closed = 1;
            c->owner = RDCU_NV_OWN_NONE;
            c->state = RDCU_NV_DEAD;
            return;
        }
    }
    /* before the first write (section 4): the window sized and mapped, MSI
       and MSI-X off, INTx Disable set; then Memory Space and Bus Master on,
       which the hot plug leaves off for the host's start */
    if (c->bar == NULL) {
        /* nothing written until the function there is the one told (a
           replacement whose departure is not reported yet is not) */
        u32 w0 = (u32)rdcu_plt_ms();
        while ((cfg(c->loc, 0, 4) == 0xFFFFFFFFUL || cfg(c->loc, 8, 4) == 0xFFFFFFFFUL ||
                cfg(c->loc, 0x10, 4) == 0xFFFFFFFFUL) && !c->gone && (u32)rdcu_plt_ms() - w0 < 1000UL)
            sv_stall(c, 1000);
        if (c->gone) goto dead;         /* gone in the wait: nothing written at its place */
        if (!named_port(c->port) || sv_halt(c)) {
            /* its port's name taken back since the placement or in the wait
               (the start waits until a connection manager names the port again
               or the function is gone, section 4), or a stop asked in it */
            start_later(c);
            return;
        }
        if (cfg(c->loc, 0, 4) == 0xFFFFFFFFUL || cfg(c->loc, 8, 4) == 0xFFFFFFFFUL ||
            cfg(c->loc, 0x10, 4) == 0xFFFFFFFFUL) {
            csay(c, "its configuration space does not read: not served, nothing written");
            goto dead;
        }
        if (cfg(c->loc, 0, 4) != c->id || (cfg(c->loc, 8, 4) >> 8) != 0x010802UL ||
            cfg(c->loc, 0x10, 4) != c->bar_at) {
            csay(c, "not the function placed: taken as gone, nothing written");
            c->gone = 1;
            goto dead;
        }
        if ((port_occupied(c->port) || nv.remade) && c->starts == 1 && !found_off(c)) {
            csay(c, "found enabled behind a port occupied at the start: left as found");
            c->closed = 1;
            c->owner = RDCU_NV_OWN_NONE;
            c->state = RDCU_NV_DEAD;
            return;
        }
        pa = bar0(c->loc, &size);
        if (pa == 0) {
            csay(c, "BAR0 above 4 GB or empty: not served");
            goto dead;
        }
        len = size < 0x10000UL ? size : 0x10000UL;
        c->bar = rdcu_plt_map(pa, len);     /* more for a wide doorbell stride, below */
        if (c->bar == NULL) {
            csay(c, "no room in the register window: not served");
            goto dead;
        }
        c->bar_pa = pa;
        c->barlen = len;
        c->fid = cfg(c->loc, 0, 4);
        c->fcls = cfg(c->loc, 8, 4) >> 8;
    }
    msi_off(c->loc);
    /* Bus Master off too, left on by a stop not fenced or by the firmware's
       resume: nothing fetched from its earlier queues before it is disabled */
    cfgw(c->loc, 4, 2, (cfg(c->loc, 4, 2) & ~(1UL | CMD_BM)) | CMD_INTX_OFF);
    cc = cfg(c->loc, 4, 2);
    if (cc != 0xFFFFUL && !(cc & CMD_BM)) {
        cfgw(c->loc, 4, 2, cc | CMD_MEM);
        cc = cfg(c->loc, 4, 2);
    }
    if (cc == 0xFFFFUL || (cc & CMD_BM) || !(cc & CMD_MEM)) {
        /* no register of it written while it may master the bus */
        csay(c, "its command register does not read as written: not served");
        unserve(c);
        goto dead;
    }
    /* the last doorbell used past what is mapped (a stride of 16 KB or more):
       mapped so far where BAR0 reaches it (section 4); what it does not reach
       the attach refuses */
    need = 0x1000UL + 3 * (4UL << (rdcu_plt_rd32(c->bar, 4) & 0xF)) + 4;
    if (need > c->barlen && need <= size) {
        volatile void *m = rdcu_plt_map(c->bar_pa, need);
        if (m != NULL) {
            c->bar = m;
            c->barlen = need;
        }
    }
    if (!pages_take(c)) {
        csay(c, "the pool too full for its 88 KB of pages: not served");
        unserve(c);
        goto dead;
    }
    if (c->gone) {                      /* in the pages' own looks at the budget */
        pages_free(c);                  /* never told to it */
        goto dead;
    }
    /* disabled first, its earlier queues' addresses with it, and only then
       let master the bus */
    rc = rdcunv_attach(c->core, &svc, c, c->barlen, &c->mem);
    if (rc == RDCUNV_E_UNSUP) {
        /* refused by what its registers say: none was written, and no address
           of the pages given to it */
        csay(c, "a controller this driver does not serve");
        pages_free(c);
        unserve(c);
        goto dead;
    }
    if (rc == RDCUNV_OK) rc = rdcunv_quiet(c->core);
    if (rc == RDCUNV_OK) {
        is = still_it(c);
        if (is == 2 && !c->gone) {
            c->owner = RDCU_NV_OWN_NONE;        /* the stop asked is body()'s next */
            return;
        }
        if (is == 3) {
            job_retire(c, no_name);
            return;
        }
        if (is != 1) rc = is < 0 ? RDCUNV_E_FATAL : RDCUNV_E_GONE;
    }
    if (rc == RDCUNV_OK) {
        cfgw(c->loc, 4, 2, cfg(c->loc, 4, 2) | CMD_BM);
        rc = rdcunv_start(c->core);
    }
    if (rc == RDCUNV_E_HALT && !c->gone) {
        c->owner = RDCU_NV_OWN_NONE;    /* the stop asked ends it */
        return;
    }
    if (rc != RDCUNV_OK || c->core->Gone || c->gone) {
        if (rc == RDCUNV_E_GONE || c->core->Gone || c->gone) {
            c->gone = 1;
            pages_settle(c, 0);
            csay(c, "gone during its start");
            goto dead;
        }
        say("its start failed (%d): not served\n", rc);
        job_retire(c, "left disabled");
        return;
    }
    /* the disks of an earlier start out of the block layer first (the worker's) */
    for (t0 = (u32)rdcu_plt_ms(); (u32)rdcu_plt_ms() - t0 < 5000UL;) {
        for (k = busy = 0; k < RDCUNV_MAXNS; k++) busy |= c->disk[k].reg | c->disk[k].out;
        if (!busy) break;
        sv_stall(c, 1000);
    }
    if (busy) {
        csay(c, "its earlier disks still in the block layer: not served");
        job_retire(c, "left disabled");
        return;
    }
    is = still_it(c);                   /* no disk of it made before its port is a tunnel's again */
    if (is == 2 && !c->gone) {
        c->owner = RDCU_NV_OWN_NONE;
        return;
    }
    if (c->gone) {
        pages_settle(c, 0);
        goto dead;
    }
    if (is == 3) {
        job_retire(c, no_name);
        return;
    }
    if (is != 1) {                      /* and it is still the one that was started */
        job_retire(c, "no longer the function placed, or its BAR0 moved: not served");
        return;
    }
    if (rdcu_nvb_make(c) == 0) {
        csay(c, "no namespace served: stopped");
        c->stop_t0 = (u32)rdcu_plt_ms();        /* no stop is asked: still_it() found none in this call */
        c->stop_bound = STOP_MS;
        c->how = 0;
        c->owner = RDCU_NV_OWN_NONE;
        job_stop(c);
        return;
    }
    c->closed = 0;
    c->owner = RDCU_NV_OWN_NONE;
    c->state = RDCU_NV_LIVE;
    say("%s %s: %lu disk(s), the disks' letters made by the worker\n", c->disk[0].d.model, c->disk[0].d.serial,
        c->nd);
    return;
dead:
    /* never started: no command of it can write, and a stop asked of it later
       is answered so */
    hist_put(c->loc, c->gen, !c->gone && unbegun(c) == RDCUNV_OUT_CLEAN && !rdcu_nvb_is_unsafe(c));
    c->closed = 1;
    c->owner = RDCU_NV_OWN_NONE;
    c->state = RDCU_NV_DEAD;
}

/* each job's bit cleared once it has ended, so that a request waiting on
   its outcome (rdcu_nv_hung, rdcu_nv_own) sees it under way while parked */
static unsigned long body(void *a)
{
    struct rdcu_nvc *c = (struct rdcu_nvc *)a;
    for (;;) {
        if (c->jobs & RDCU_NV_J_STOP) {
            c->jobs &= ~(RDCU_NV_J_START | RDCU_NV_J_RESET | RDCU_NV_J_RETIRE);
            job_stop(c);
            c->jobs &= ~RDCU_NV_J_STOP;
        } else if (c->jobs & RDCU_NV_J_RETIRE) {
            job_retire(c, "a second hang within 60 s");
            c->jobs &= ~(RDCU_NV_J_RETIRE | RDCU_NV_J_RESET);
        } else if (c->jobs & RDCU_NV_J_RESET) {
            if (c->state == RDCU_NV_LIVE) job_reset(c);
            c->jobs &= ~RDCU_NV_J_RESET;
        } else if (c->jobs & RDCU_NV_J_START) {
            job_start(c);
            if (c->state == RDCU_NV_PLACED && !(c->jobs & RDCU_NV_J_STOP)) return 0;   /* owed still */
            c->jobs &= ~RDCU_NV_J_START;
        } else {
            return 0;
        }
        /* left without a stop's outcome (a start or a reset that failed, a
           departure): a safe removal asked meanwhile is never answered clean */
        if (c->state == RDCU_NV_DEAD && (c->jobs & RDCU_NV_J_STOP) && !c->has_outcome)
            set_outcome(c, c->gone ? RDCUNV_OUT_GONE : RDCUNV_OUT_NOTCONF);
    }
}

/* ---- the timer entry: each controller's stack run once, after the seam's
   worker and the Thunderbolt handles, a budget of its own ---- */

/* A stop whose bound has passed (the calling stop's, or a safe removal's
   30,000 ms) with its stack still at a start, a reset or the stop itself:
   the stack abandoned, never resumed, the controller fenced directly and
   its outcome read from the fence (section 11) */
static void expire(struct rdcu_nvc *c)
{
    u32 out;
    if (!(c->jobs & RDCU_NV_J_STOP) || c->abandoned) return;
    if ((u32)rdcu_plt_ms() - c->stop_t0 < c->stop_bound) return;
    csay(c, "its stop not ended within its bound: its stack abandoned, the controller fenced directly");
    if (c->ctx != 0 && rdcu_ctx_parked(c->ctx)) c->abandoned = 1;
    rdcu_nvb_away(c, "stopped");
    c->owner = RDCU_NV_OWN_NONE;
    out = hard_outcome(c);
    c->state = c->how == 0 ? RDCU_NV_DEAD : RDCU_NV_STOPPED;
    set_outcome(c, out);
}

/* 1 where its stack ran. began: another's has run in this call, and this one
   is entered only with a quarter of a millisecond of the budget left (the
   work a start does between two looks at it); it comes first in the next
   call. The expiry's fence is made whatever is left: a stop's bound counts
   more than one call's length. */
static int run_one(struct rdcu_nvc *c, int began)
{
    unsigned long r;
    expire(c);
    if (c->state == RDCU_NV_FREE || c->abandoned) return 0;
    if (began && rdcu_budget_left() < (u32)rdcu_plt_khz() / 4) return 0;
    if (c->ctx != 0 && rdcu_ctx_parked(c->ctx)) {
        if ((s32)((u32)rdcu_plt_ms() - (u32)rdcu_ctx_not_before(c->ctx)) < 0) return 0;
    } else if (c->jobs == 0) {
        return 0;
    }
    if (c->ctx == 0) c->ctx = rdcu_ctx_new(RDCU_NV_STACK_BYTES);
    if (c->ctx == 0) {
        csay(c, "no heap for its work stack: not served");
        c->state = RDCU_NV_DEAD;
        set_outcome(c, RDCUNV_OUT_CLEAN);   /* never started: a stop asked, or asked later, answered so */
        c->jobs = 0;
        return 0;
    }
    (void)rdcu_ctx_run(c->ctx, body, c, &r);
    return 1;
}

void rdcu_nv_run(void)
{
    u32 i;
    int began = 0;
    if (!nv.on) return;
    if (nv.up_owed && rdcu_nv_down_done()) rdcu_nv_up();
    rdcu_plt_budget_start();
    /* no start, of a controller stopped for the suspend or of one placed since,
       meets a tunnel still being restored */
    if (nv.resuming && !nv.closing && rdcu_tb_up_done()) nv.resuming = 0;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        struct rdcu_nvc *c = &rdcu_nvc[i];
        if (!c->up_wait || c->state != RDCU_NV_PLACED) continue;
        if (nv.resuming) break;
        c->up_wait = 0;
        c->jobs |= RDCU_NV_J_START;
        csay(c, "started again after the suspend");
    }
    nv.turn = (nv.turn + 1) % RDCU_NV_MAXCTL;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        struct rdcu_nvc *c = &rdcu_nvc[(nv.turn + i) % RDCU_NV_MAXCTL];
        /* a stop of the system asked: a start not begun is not begun now, its
           stop (rdcu_nv_down) ends it */
        if ((nv.closing || nv.resuming) && c->state == RDCU_NV_PLACED && !(c->jobs & RDCU_NV_J_STOP)) continue;
        if (run_one(c, began)) began = 1;
    }
}

/* the system's stop asked: said before the stacks' run of its first call,
   which comes before rdcu_nv_down's; a start owed after an earlier suspend
   is not made in between */
void rdcu_nv_close(void)
{
    nv.closing = 1;
    nv.up_owed = 0;
}

/* ---- the worker: the disks into the block layer and out of it, where no
   request is in progress (rdcuusbc.c's loops call it) ---- */

void rdcu_nv_serve(void)
{
    u32 i, k, busy;
    struct rdcu_nvc *c;
    if (!nv.on) return;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        c = &rdcu_nvc[i];
        if (c->state == RDCU_NV_FREE) continue;
        for (k = 0; k < c->nd; k++) {
            struct rdcu_nvd *n = &c->disk[k];
            if (n->out) {
                if (n->reg) blk_unregister(&n->d);
                n->reg = n->out = n->used = 0;
            } else if (n->used && !n->reg && c->state == RDCU_NV_LIVE && !c->closed) {
                if (bounce == NULL || blk_register(&n->d) < 0) {
                    /* section 8: the controller's other namespaces taken away, and it stopped */
                    csay(c, "a disk not taken by the block layer: the controller stopped");
                    rdcu_nvb_away(c, "not served");
                    c->closed = 1;
                    if (!(c->jobs & RDCU_NV_J_STOP)) {
                        c->stop_t0 = (u32)rdcu_plt_ms();
                        c->stop_bound = STOP_MS;
                        c->how = 0;
                        c->jobs |= RDCU_NV_J_STOP;
                    }
                    break;
                }
                n->reg = 1;
                rdcu_nvb_served(c);
            }
        }
        /* one whose Bus Master still reads on, or that is not readable now, is
           fenced again as soon as it can be, and keeps its entry, for the
           restart's fence, until that is made or it is gone */
        if ((c->state == RDCU_NV_DEAD || c->state == RDCU_NV_STOPPED) && c->kept && (!c->gone || c->unread) &&
            c->bar != NULL) {
            int is = fn_is(c);
            if (is < 0 || (is == 1 && (cfg(c->loc, 4, 2) & CMD_BM) && !fence_cmd(c))) continue;
        }
        if (c->state == RDCU_NV_DEAD || (c->state == RDCU_NV_STOPPED && c->how == RDCU_TB_STOP)) {
            for (k = busy = 0; k < c->nd; k++) busy |= c->disk[k].reg | c->disk[k].out;
            if (!busy && c->state == RDCU_NV_DEAD &&
                (c->abandoned || (c->jobs == 0 && !(c->ctx != 0 && rdcu_ctx_parked(c->ctx))))) {
                if (c->abandoned) ctx_retire(c);        /* its slot free for a new controller */
                if (c->pages != NULL) {
                    /* kept for Windows' run, the handle destroyed since: given
                       back only on the proof read now, not the one of DOS's stop
                       before Windows had the controller */
                    int f = !c->gone && c->core != NULL && c->core->svc != NULL && fence_cmd(c);
                    if (c->core != NULL) c->core->Disabled = 0;
                    pages_settle(c, f);
                }
                c->jobs = 0;
                c->state = RDCU_NV_FREE;
            }
        }
    }
}

/* ---- the request slot's side (rdcunvg.h) ---- */

int rdcu_nv_own(struct rdcu_nvc *c)
{
    if (c->ctx != 0 && rdcu_ctx_current() == c->ctx) return 1;     /* the stack's own call */
    for (;;) {
        if (c->closed || c->gone || c->state != RDCU_NV_LIVE) return 0;
        if (c->owner == RDCU_NV_OWN_NONE && c->jobs == 0) {
            c->owner = RDCU_NV_OWN_REQ;
            return 1;
        }
        if (c->owner == RDCU_NV_OWN_REQ || !rdcu_on_work_stack()) return 0;
        rdcu_park(rdcu_ms(), NULL);    /* the stack at work: its outcome waited for */
    }
}

void rdcu_nv_release(struct rdcu_nvc *c)
{
    if (c->owner == RDCU_NV_OWN_REQ) c->owner = RDCU_NV_OWN_NONE;
}

/* The request is about to be told that its command failed, with no reset made
   that ended it: disabled and cut off first, so that it cannot execute after */
static int dead_first(struct rdcu_nvc *c)
{
    if (!c->gone) {
        u32 t0 = (u32)rdcu_plt_ms();
        (void)fence_now(c);
        /* a controller that goes on to read disabled has given the command up whole */
        while (rdcu_on_work_stack() && !c->gone && c->core != NULL && c->core->svc != NULL && !c->core->Gone &&
               !rdcunv_disabled(c->core) && (u32)rdcu_plt_ms() - t0 < c->core->ReadyMs)
            sv_stall(c, 1000);
    }
    if (c->owner == RDCU_NV_OWN_REQ) c->owner = RDCU_NV_OWN_NONE;
    return 0;
}

int rdcu_nv_given_up(void)
{
    return 0;                           /* a request of DOS's runs to its end */
}

int rdcu_nv_hung(struct rdcu_nvc *c)
{
    int r;
    if (c->core->Gone) {
        if (c->owner == RDCU_NV_OWN_REQ) c->owner = RDCU_NV_OWN_NONE;
        rdcu_nv_lost(c);
        return 0;
    }
    if (c->closed || c->state != RDCU_NV_LIVE) return dead_first(c);
    if (c->owner == RDCU_NV_OWN_REQ) c->owner = RDCU_NV_OWN_NONE;
    r = rdcunv_hang(c->core);
    c->reset_rc = (u32)RDCUNV_E_FATAL;
    c->jobs |= r == RDCUNV_OK ? RDCU_NV_J_RESET : RDCU_NV_J_RETIRE;
    while ((c->jobs & (RDCU_NV_J_RESET | RDCU_NV_J_RETIRE)) && !c->abandoned && !c->gone) {
        if (!rdcu_on_work_stack()) return dead_first(c);
        rdcu_park(rdcu_ms(), NULL);
    }
    if (c->state == RDCU_NV_LIVE && !c->closed && !c->gone && c->reset_rc == (u32)RDCUNV_OK) return 1;
    return dead_first(c);
}

void rdcu_nv_lost(struct rdcu_nvc *c)
{
    if (c->gone) return;
    if (c->state == RDCU_NV_LIVE) rdcu_nvb_unsafe(c);   /* gone with no stop of it */
    /* the registers read all ones; where configuration space still answers as
       the one placed, it is cut off all the same before anything is told */
    (void)fence_cmd(c);
    c->gone = 1;
    c->closed = 1;
    if (c->writing) csay(c, "a write in flight may not have reached the disk");
    rdcu_nvb_away(c, "gone");
    /* all ones shows the window gone, not that DMA has stopped: the pages kept */
    pages_settle(c, 0);
    hist_put(c->loc, c->gen, 0);
    if (c->hp_stop) answer(c, 0);
    if (c->owner == RDCU_NV_OWN_REQ) c->owner = RDCU_NV_OWN_NONE;
    /* a work stack parked in a job of it is run on to that job's end: every
       register reads all ones and nothing is written, so it ends by itself
       and serves again (run_one) */
    c->jobs = 0;
    c->state = RDCU_NV_DEAD;
}

/* ---- the hot plug's side (rdcuplt.h, struct rdcu_nv_side) ---- */

/* the controller of one generation at loc. One that has ended may still wait
   for the worker beside its successor at the same place: never looked for by
   the place alone. */
static struct rdcu_nvc *find_gen(u32 loc, u32 gen)
{
    u32 i;
    for (i = 0; i < RDCU_NV_MAXCTL; i++)
        if (rdcu_nvc[i].state != RDCU_NV_FREE && rdcu_nvc[i].loc == loc && rdcu_nvc[i].gen == gen) return &rdcu_nvc[i];
    return NULL;
}

/* the one at loc that has not ended */
static struct rdcu_nvc *find_live(u32 loc)
{
    u32 i;
    for (i = 0; i < RDCU_NV_MAXCTL; i++)
        if (rdcu_nvc[i].state != RDCU_NV_FREE && rdcu_nvc[i].state != RDCU_NV_DEAD && rdcu_nvc[i].loc == loc)
            return &rdcu_nvc[i];
    return NULL;
}

/* A start's or a reset's commands held to a stop's bound, so that one in
   progress ends within it (a core attached only) */
static void bound_core(struct rdcu_nvc *c, u32 ms)
{
    if (c->core != NULL && c->core->svc != NULL && !c->gone) rdcunv_deadline(c->core, ms);
}

static void gone_one(struct rdcu_nvc *c)
{
    csay(c, "gone: its disks taken away, nothing written to it");
    rdcu_nv_lost(c);
}

static int nv_placed(unsigned long loc, unsigned long gen, unsigned long port, unsigned long id)
{
    struct rdcu_nvc *c;
    const char *why;
    char l[8];
    u32 i, k, b0;
    loc_text(l, (u32)loc);
    /* a stop of the system under way: nothing started that it would not stop,
       the hot plug gives the placement again */
    if (nv.closing) return 0;
    /* nor one whose BAR0, by which it is known from then on, does not read now */
    b0 = cfg((u32)loc, 0x10, 4);
    if (b0 == 0xFFFFFFFFUL) return 0;
    if (find_gen((u32)loc, (u32)gen) != NULL) return 1;
    c = find_live((u32)loc);
    if (c != NULL) {                    /* an older generation: gone before the new one */
        gone_one(c);
        rdcu_nvb_taken((u32)loc, c->gen);
    }
    for (i = 0; i < RDCU_NV_MAXCTL; i++)
        if (rdcu_nvc[i].state == RDCU_NV_DEAD && rdcu_nvc[i].loc == (u32)loc) {
            rdcu_nvc[i].gone = 1;
            rdcu_nvc[i].unread = 0;
        }
    if (!nv.admit) {
        say("%s: NVMe left alone (no /NVME, or /NOTB, /NOTBPCIE, /WIN or mode 2)\n", l);
        return 2;
    }
    if (stacks_lost() >= CTX_KEPT_MAX) {
        /* abandoned stacks are never given back: past two, no more starts,
           so that repeated parked removals cannot exhaust the heap */
        say("%s: NVMe left: %u work stacks abandoned this run\n", l, stacks_lost());
        return 2;
    }
    if (!named_port((u32)port)) {
        /* question 1116 (b): behind a tunnel only; a generic hot plug port's
           function is left as a directly attached one is */
        say("%s: NVMe behind a port that is not a Thunderbolt or USB4 tunnel's: left\n", l);
        return 2;
    }
    if (port_occupied((u32)port) && !bios_clear((u32)loc, &why)) {
        say("%s: NVMe placed behind a port occupied at the start, but %s: left\n", l, why);
        return 2;
    }
    for (i = 0; i < RDCU_NV_MAXCTL && rdcu_nvc[i].state != RDCU_NV_FREE; i++)
        ;
    /* one that has ended still gives its entry back soon: asked again */
    if (i == RDCU_NV_MAXCTL)
        for (k = 0; k < RDCU_NV_MAXCTL; k++)
            if (rdcu_nvc[k].state == RDCU_NV_DEAD) return 0;
    if (i == RDCU_NV_MAXCTL) {
        say("%s: NVMe past the limit of %u controllers: left\n", l, RDCU_NV_MAXCTL);
        return 2;
    }
    c = &rdcu_nvc[i];
    if (c->ctx != 0 && (c->abandoned || rdcu_ctx_parked(c->ctx))) ctx_retire(c);
    {
        struct rdcunv_ctl *core = c->core;
        struct rdcu_ctx *ctx = c->ctx;
        rdcunv_zero(c, sizeof(*c));
        c->core = core;
        c->ctx = ctx;
    }
    c->loc = (u32)loc;
    c->gen = (u32)gen;
    c->port = (u32)port;
    c->id = (u32)id;
    c->bar_at = b0;
    c->state = RDCU_NV_PLACED;
    c->jobs = RDCU_NV_J_START;
    c->closed = 1;
    csay(c, "placed: its start asked");
    return 1;
}

static int nv_stop(unsigned long loc, unsigned long gen)
{
    struct rdcu_nvc *c = find_gen((u32)loc, (u32)gen);
    /* The system's stop has the controllers (a restart, a suspend, Windows'
       start), or a start after it is owed: never answered "stopped", which
       would power the slot off after the drive has been written again (design
       record 0052, section 11). */
    if (nv.closing || (c != NULL && c->up_wait)) {
        if (nv.nans >= ANSWERS_MAX) return 0;
        nv.ans[nv.nans].loc = (u32)loc;
        nv.ans[nv.nans].gen = (u32)gen;
        nv.ans[nv.nans].clean = 0;
        nv.nans++;
        return 1;
    }
    if (c == NULL || c->state == RDCU_NV_DEAD || c->state == RDCU_NV_STOPPED) {
        /* none of this generation driven here: nothing of it may still write,
           unless its pages were kept */
        /* a generation that ended clean here is answered so; any other,
           never driven here or not found, is never answered clean */
        u32 clean = (u32)hist_clean((u32)loc, (u32)gen);
        if (nv.nans < ANSWERS_MAX) {
            nv.ans[nv.nans].loc = (u32)loc;
            nv.ans[nv.nans].gen = (u32)gen;
            nv.ans[nv.nans].clean = clean;
            nv.nans++;
            return 1;
        }
        return 0;
    }
    if (rdcu_nvb_owed(c)) {
        /* it was taken out before with data not safe, and nobody was told: nothing
           stopped, the drive serves on, and the next removal goes on (section 10.1) */
        if (nv.nans >= ANSWERS_MAX) return 0;
        nv.ans[nv.nans].loc = (u32)loc;
        nv.ans[nv.nans].gen = (u32)gen;
        nv.ans[nv.nans].clean = NOT_WRITTEN;
        nv.nans++;
        csay(c, "its safe removal refused once: taken out before with data not written");
        return 1;
    }
    if (c->jobs & RDCU_NV_J_STOP) {     /* the stop under way answers it, within its own bound */
        c->hp_stop = 1;
        return 1;
    }
    bound_core(c, REMOVE_MS);
    c->hp_stop = 1;
    c->how = 0;
    c->closed = 1;
    c->has_outcome = 0;
    c->stop_t0 = (u32)rdcu_plt_ms();
    c->stop_bound = REMOVE_MS;
    c->jobs |= RDCU_NV_J_STOP;
    csay(c, "its safe removal asked");
    return 1;
}

static int nv_gone(unsigned long loc, unsigned long gen)
{
    struct rdcu_nvc *c = find_gen((u32)loc, (u32)gen);
    if (c != NULL) c->unread = 0;       /* told, not only not read */
    if (c != NULL && c->state != RDCU_NV_DEAD) gone_one(c);
    else if (c != NULL) c->gone = 1;    /* ended before: nothing more written at its place */
    rdcu_nvb_taken((u32)loc, (u32)gen); /* taken away: its next start is a new one */
    return 1;
}

/* Only a clean outcome is the positive answer that lets the hot plug power
   the slot off; any other is refused (section 11; rdcutbt.h,
   RdcuPciHpStopRefused). A drive marked since its outcome is not clean.
   *clean -1: refused for a loss before, nothing stopped. */
static int nv_answer(unsigned long *loc, unsigned long *gen, int *clean)
{
    u32 k;
    struct rdcu_nvc *c;
    if (nv.nans == 0) return 0;
    c = find_gen(nv.ans[0].loc, nv.ans[0].gen);
    if (c != NULL && nv.ans[0].clean != NOT_WRITTEN && rdcu_nvb_is_unsafe(c)) nv.ans[0].clean = 0;
    /* one that has gone meanwhile hears nothing of it: still owed */
    if (c != NULL && !c->gone && (nv.ans[0].clean == NOT_WRITTEN || rdcu_nvb_is_unsafe(c))) rdcu_nvb_told(c);
    *loc = nv.ans[0].loc;
    *gen = nv.ans[0].gen;
    *clean = (int)nv.ans[0].clean;
    for (k = 1; k < nv.nans; k++) nv.ans[k - 1] = nv.ans[k];
    nv.nans--;
    return 1;
}

static void nv_drop(void)
{
    u32 i;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        struct rdcu_nvc *c = &rdcu_nvc[i];
        if (c->state == RDCU_NV_FREE || c->state == RDCU_NV_DEAD) continue;
        if (c->state == RDCU_NV_STOPPED || c->abandoned) {
            c->state = RDCU_NV_DEAD;
            continue;
        }
        /* not stopped by rdcu_nv_down before the hot plug's stop: the direct fence */
        rdcu_nvb_away(c, "stopped");
        c->closed = 1;
        if (c->ctx != 0 && rdcu_ctx_parked(c->ctx)) c->abandoned = 1;
        c->owner = RDCU_NV_OWN_NONE;
        set_outcome(c, hard_outcome(c));
        c->state = RDCU_NV_DEAD;
    }
    /* the next handle counts its generations from the first again: nothing
       kept by one of these may name a placement of its own */
    nv.nans = nv.nhist = 0;
    nv.remade = 1;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        rdcu_nvc[i].gen = 0;
        rdcu_nvc[i].hp_stop = 0;
    }
}

static int nv_dropped(void)
{
    u32 i;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        const struct rdcu_nvc *c = &rdcu_nvc[i];
        if (c->state != RDCU_NV_FREE && c->state != RDCU_NV_DEAD) return 0;
        if (c->jobs != 0 && !c->abandoned) return 0;
    }
    return 1;
}

static const struct rdcu_nv_side side = {
    nv_survey, nv_cm_off, nv_placed, nv_stop, nv_gone, nv_answer, nv_drop, nv_dropped, nv_named, nv_unnamed
};

/* ---- the init entry, the stops, the start after them and the unload ---- */

void rdcu_nv_init(int off)
{
    unsigned char *z = (unsigned char *)rdcu_nvc;
    u32 k;
    for (k = 0; k < (u32)sizeof(rdcu_nvc); k++) z[k] = 0;
    z = (unsigned char *)&nv;
    for (k = 0; k < (u32)sizeof(nv); k++) z[k] = 0;
    /* the survey runs whenever the hot plug does, so that a port holding an
       NVMe endpoint that may not be taken is kept out of the grant whatever
       the switches; off turns admission off alone (question 1325 (a)) */
    nv.on = 1;
    nv.admit = !off;
    rdcu_nvb_forget();
    rdcu_hp_nv(&side);
}

int rdcu_nv_starting(void)
{
    u32 i, k;
    if (!nv.on) return 0;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        const struct rdcu_nvc *c = &rdcu_nvc[i];
        if (c->state == RDCU_NV_PLACED || c->state == RDCU_NV_STARTING) return 1;
        if (c->state == RDCU_NV_LIVE)
            for (k = 0; k < c->nd; k++)
                if (c->disk[k].used && !c->disk[k].reg) return 1;
    }
    return 0;
}

/* Every controller's ordered stop asked, before the connection managers'
   (section 11): a restart, 1605h and a suspend, how being rdcu_tb_down's */
void rdcu_nv_down(int how)
{
    u32 i, now = (u32)rdcu_plt_ms();
    if (!nv.on) return;
    nv.closing = 1;
    nv.up_owed = 0;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        struct rdcu_nvc *c = &rdcu_nvc[i];
        if (c->state != RDCU_NV_PLACED && c->state != RDCU_NV_STARTING && c->state != RDCU_NV_LIVE) continue;
        if (c->up_wait && !(c->jobs & RDCU_NV_J_STOP)) {
            /* its start after a suspend not asked yet: still stopped as it was */
            c->up_wait = 0;
            c->state = RDCU_NV_STOPPED;
            c->how = (u32)how;
            c->has_outcome = 1;
            continue;
        }
        if (c->jobs & RDCU_NV_J_STOP) {
            /* a safe removal under way: held to this stop's bound */
            c->up_wait = 0;
            if (left(c) > STOP_MS) {
                c->stop_t0 = now;
                c->stop_bound = STOP_MS;
                bound_core(c, STOP_MS / 2);
                if (c->core != NULL && c->core->svc != NULL && c->core->StopBound != 0)
                    rdcunv_stop_bound(c->core, STOP_MS, STOP_MS);       /* its shutdown under way: the shares anew */
            }
            continue;
        }
        bound_core(c, STOP_MS);
        c->how = (u32)how;
        c->closed = 1;
        c->has_outcome = 0;
        c->stop_t0 = now;
        c->stop_bound = STOP_MS;
        c->jobs |= RDCU_NV_J_STOP;
    }
}

/* INIT's rollback (RDCU_TA_NVSTOP; section 13, point 3): a controller
   still starting, or placed with its start owed, is never resumed: its
   stack abandoned, it fenced directly and its outcome read from the fence;
   only a started one gets the ordered stop */
void rdcu_nv_rollback(void)
{
    u32 i, out;
    if (!nv.on) return;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        struct rdcu_nvc *c = &rdcu_nvc[i];
        if (c->state != RDCU_NV_PLACED && c->state != RDCU_NV_STARTING) continue;
        csay(c, "still starting at INIT's rollback: its stack abandoned, the controller fenced directly");
        if (c->ctx != 0 && rdcu_ctx_parked(c->ctx)) c->abandoned = 1;
        rdcu_nvb_away(c, "stopped");
        c->closed = 1;
        c->owner = RDCU_NV_OWN_NONE;
        out = hard_outcome(c);
        c->state = RDCU_NV_DEAD;
        set_outcome(c, out);
    }
    rdcu_nv_down(RDCU_TB_STOP);
}

/* 1 once every stop asked has its outcome. The stacks are not run here: the
   timer entry runs them once a call, with the call's budget, before the
   stop's result is computed (rdcuusbc.c); a stack still parked past its
   bound is abandoned, never resumed, and its controller fenced directly,
   before the tunnels' teardown may begin (section 11). */
int rdcu_nv_down_done(void)
{
    u32 i, pending = 0;
    if (!nv.on) return 1;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        struct rdcu_nvc *c = &rdcu_nvc[i];
        expire(c);
        if ((c->jobs & RDCU_NV_J_STOP) && !c->abandoned) pending++;
    }
    return pending == 0;
}

/* 1 once the worker has taken every disk a stop put out from the block layer
   (rdcu_nv_serve): the units that had one are empty. Asked after
   rdcu_nv_down_done, and only where the worker runs: INIT's rollback, which
   has none, does not ask it. */
int rdcu_nv_out(void)
{
    u32 i, k;
    if (!nv.on) return 1;
    for (i = 0; i < RDCU_NV_MAXCTL; i++)
        for (k = 0; k < rdcu_nvc[i].nd; k++)
            if (rdcu_nvc[i].disk[k].reg || rdcu_nvc[i].disk[k].out) return 0;
    return 1;
}

/* ---- the hand-over to Windows' enhanced mode (record 0010, section 25) ---- */

/* A row only for a controller this side served and whose stop for Windows'
   start came out clean, its registers and configuration space agreeing now.
   Nothing else reaches Windows: a controller of the computer's own is never
   in the table above (nv_placed takes one only behind a tunnel's port). */
int rdcu_nv_offered(unsigned i, struct rdcu_nv_offered *out)
{
    struct rdcu_nvc *c;
    u32 cmd;
    if (!nv.on || i >= RDCU_NV_MAXCTL) return 0;
    c = &rdcu_nvc[i];
    if (c->state != RDCU_NV_STOPPED || c->how != RDCU_TB_HANDOVER || !c->has_outcome ||
        c->outcome != RDCUNV_OUT_CLEAN || c->gone || c->kept || c->abandoned || c->bar == NULL || c->core == NULL ||
        rdcu_nvb_is_unsafe(c))
        return 0;
    if (c->pages == NULL || c->bnc == NULL) return 0;
    if (fn_is(c) != 1 || !rdcunv_disabled(c->core)) return 0;
    cmd = cfg(c->loc, 4, 2);
    if (cmd == 0xFFFFUL || (cmd & CMD_BM)) return 0;
    out->bdf = (unsigned short)c->loc;
    out->vendor = (unsigned short)c->fid;
    out->device = (unsigned short)(c->fid >> 16);
    out->class_rev = cfg(c->loc, 8, 4);
    out->bar0 = c->bar_pa;
    out->barlen = c->barlen;
    out->pages_pa = c->mem.asq_pa;
    out->bounce_pa = c->mem.bounce_pa;
    return 1;
}

/* the start after a suspend's stop, or after Windows: each controller stopped
   for it started
   afresh, its disks found again by identity in the block layer's slots. One
   whose stack was abandoned at the stop's bound is started on a new stack:
   the stack is never resumed, the controller is; job_start holds it to the
   limit of abandoned stacks. */
/* the take-back after a Windows 9x boot: the quiesce stopped the controllers as a
   suspend does, and Windows has had the machine since */
void rdcu_nv_taken_back(void)
{
    u32 i;
    if (!nv.on) return;
    for (i = 0; i < RDCU_NV_MAXCTL; i++)
        if (rdcu_nvc[i].state == RDCU_NV_STOPPED && rdcu_nvc[i].how == RDCU_TB_SUSPEND)
            rdcu_nvc[i].how = RDCU_TB_HANDOVER;
}

void rdcu_nv_up(void)
{
    u32 i;
    if (!nv.on) return;
    /* a stop asked before it not ended yet: made at its end (rdcu_nv_run) */
    nv.up_owed = !rdcu_nv_down_done();
    if (nv.up_owed) return;
    nv.closing = 0;
    nv.resuming = 1;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        struct rdcu_nvc *c = &rdcu_nvc[i];
        if (c->state != RDCU_NV_STOPPED || c->gone ||
            (c->how != RDCU_TB_SUSPEND && c->how != RDCU_TB_HANDOVER)) continue;
        /* what Windows' driver found of it */
        if (c->how == RDCU_TB_HANDOVER && rdcu_ho_nv_unsafe(i)) rdcu_nvb_unsafe(c);
        if (c->how == RDCU_TB_HANDOVER && rdcu_ho_nv_unsafe(i) != 0) rdcu_nvb_lost(c);
        if (c->abandoned) {
            ctx_retire(c);
            bound_core(c, 0);           /* the bound its stop set over the core's commands */
        }
        c->state = RDCU_NV_PLACED;
        c->has_outcome = 0;
        c->stop_bound = 0;
        c->jobs = 0;
        c->up_wait = 1;                 /* rdcu_nv_run asks it once the tunnels are back */
        csay(c, "its start after the suspend owed once the connection managers' resume has ended");
    }
}

/* the restart's fence (RDCU_TA_RSTFENCE): register writes, no wait. Only a
   controller that may still write (it holds its pages, or they were kept
   for want of the proof), and only where the function at its place is still
   it: one never started, left as found or proven stopped is not touched. */
void rdcu_nv_fence_now(void)
{
    u32 i;
    if (!nv.on) return;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        struct rdcu_nvc *c = &rdcu_nvc[i];
        if (c->state == RDCU_NV_FREE || c->bar == NULL || (c->gone && !c->unread)) continue;
        if (c->pages == NULL && !c->kept) continue;    /* its place's function judged by fence_now */
        c->closed = 1;
        (void)fence_now(c);
    }
}

/* The unload and INIT's rollback (rdcu_fail): the shut down entry makes no
   wait, so a controller not stopped already is fenced directly, its stack
   abandoned, and its pages given back only on the proof read now. 1 where
   any controller's pages are kept: the XMS block is then kept, locked. */
int rdcu_nv_shutdown(void)
{
    u32 i;
    if (!nv.on) return 0;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        struct rdcu_nvc *c = &rdcu_nvc[i];
        if (c->state == RDCU_NV_FREE || (c->pages == NULL && c->bnc == NULL && !c->kept)) continue;
        if (c->ctx != 0 && rdcu_ctx_parked(c->ctx)) c->abandoned = 1;
        c->closed = 1;
        (void)fence_now(c);
        pages_settle(c, 0);
    }
    return (int)nv.kept;
}

void rdcu_nv_figures(void)
{
    u32 i;
    struct rdcu_ctx_stats s;
    for (i = 0; i < RDCU_NV_MAXCTL; i++) {
        const struct rdcu_nvc *c = &rdcu_nvc[i];
        if (c->state == RDCU_NV_FREE && c->starts == 0) continue;
        s.used = s.bytes = 0;
        if (c->ctx != 0) rdcu_ctx_stats(c->ctx, &s);
        say("controller %lu: state %lu, starts %lu, resets %lu, stops %lu, parks %lu, stack %lu of %lu bytes\n",
            i, c->state, c->starts, c->resets, c->stops, c->parks, s.used, s.bytes);
    }
}
