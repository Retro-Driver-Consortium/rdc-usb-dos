/* vnvmmod.c - the enhanced mode NVMe host (src/vxd/rdcuvnvm.c) over the DOS
   driver's command core and block glue, on the controller model of
   tests/nvme/nvmodel.c (record 0010, section 25).

   Written new in rdc-usb-dos; test code.

   Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "rdcuvnvm.h"
#include "rdcunvg.h"
#include "nvmodel.h"

static struct nvm M;
static u32 now_us;
static void cap_read(u32 off);
static u32 bar_rd(u32 off) { u32 v; M.now_ms = now_us / 1000UL; v = nvm_svc.rd32(&M, off); cap_read(off); return v; }
static void bar_wr(u32 off, u32 v) { M.now_ms = now_us / 1000UL; nvm_svc.wr32(&M, off, v); }
#define RDCU_VNVM_RD(bar, off)      bar_rd(off)
#define RDCU_VNVM_WR(bar, off, v)   bar_wr(off, v)
#define BARPA 0xE0000000UL

#include "rdcuvnvm.c"
#undef memset
#undef memcpy

static unsigned checks, failures;
static const char *cas;
#define CHECK(x, what) do { checks++; if (!(x)) { failures++; \
    printf("FAILED %s: %s (line %d)\n", cas, what, __LINE__); } } while (0)

/* ---- what the VxD host calls ---- */
RDHO_TABLES rdcu_offered;
static RDHO_NVME dos_rows[RDHO_NVME_MAX];   /* DOS's own rows, where a drive not safe is marked */
RDHO_NVME *rdcu_nvme_rows = dos_rows;
#define MARKED ((dos_rows[0].flags & 1) != 0)
u32 rdcv_ms(void) { return now_us / 1000UL; }
/* the forwarder's request given up (rdcuvdsk.c): from give_at, the part told as it is */
static int given;
static u32 give_at;
static void give_up_now(void);
int rdcu_vdisk_given_up(void) { return given; }
void rdcv_udelay(u32 us) { now_us += us; }
void rdcv_log(const char *s) { (void)s; }
u32 rdcu_exec_wait(RDCV_EVENT *event, int consume, u32 ms, const volatile u32 *cancel)
{
    (void)event; (void)consume; (void)cancel;
    now_us += (ms ? ms : 1) * 1000UL;
    if (M.held) {
        M.now_ms = now_us / 1000UL;
        nvm_tick(&M);
    }
    if (give_at != 0 && now_us >= give_at) {
        give_at = 0;
        given = 1;
        give_up_now();
    }
    return 0;
}
static const char *said = "";          /* the last reason logged */
void kprintf(const char *fmt, ...)
{
    va_list ap;
    if (strstr(fmt, "not served: %s") == NULL) return;
    va_start(ap, fmt);
    said = va_arg(ap, const char *);
    va_end(ap);
}
void *kmalloc_align(u32 size, u32 align) { (void)align; return calloc(1, size); }
u32 __cdecl vmm_map_phys(u32 phys, u32 len);
static struct blkdev *reg[16];
static unsigned nreg, told;
static int refuse_register;
int blk_register(struct blkdev *d)
{
    if (refuse_register) return -1;
    reg[nreg] = d;
    return (int)nreg++;
}
void blk_unregister(struct blkdev *d)
{
    unsigned i;
    for (i = 0; i < nreg; i++)
        if (reg[i] == d) { reg[i] = reg[--nreg]; return; }
}
void rdcu_vsto_nvme(struct blkdev *d, unsigned i) { (void)d; (void)i; told++; }

/* ---- configuration space ---- */
struct fn { u32 loc; int used; u32 stuck_off, stuck_on; u8 c[256]; };  /* command bits */
static struct fn F[8];
static u32 cfg_writes;
static int move_at_cap;                 /* BAR0 elsewhere once CSTS has been read */
static int move_at_mem;                 /* BAR0 elsewhere from Memory Space on: replaced */
static int gone_once_master;            /* the registers read all ones from Bus Master on */
static int link_cuts;                   /* Link Disable at the port above takes the function away */

static struct fn *fn_at(u32 loc)
{
    unsigned i;
    for (i = 0; i < 8; i++)
        if (F[i].used && F[i].loc == loc) return &F[i];
    return NULL;
}
static void put(struct fn *f, u32 off, u32 len, u32 v)
{
    u32 i;
    for (i = 0; i < len; i++) f->c[off + i] = (u8)(v >> (8 * i));
}
static u32 get(struct fn *f, u32 off, u32 len)
{
    u32 v = 0, i;
    for (i = 0; i < len; i++) v |= (u32)f->c[off + i] << (8 * i);
    return v;
}
u32 rdcv_pci_raw(u32 bus, u32 dev, u32 fun, u32 off)
{
    struct fn *f = fn_at(bus << 8 | dev << 3 | fun);
    return f ? get(f, off, 4) : 0xFFFFFFFFUL;
}
void rdcv_pci_write(u8 bus, u8 dev, u8 fun, u32 off, u32 val, int size)
{
    struct fn *f = fn_at((u32)bus << 8 | (u32)dev << 3 | fun);
    cfg_writes++;
    if (f == NULL) return;
    if (off == 4) val = (val & ~f->stuck_off) | f->stuck_on;
    put(f, off, (u32)size, val);
    if (off == 0x70 && (val & 0x10) && link_cuts && fn_at(0x0100UL) != NULL) put(fn_at(0x0100UL), 0, 4, 0xFFFFFFFFUL);
    if (off == 4 && (val & CMD_BM) && gone_once_master) M.gone = 1;
    if (off == 4 && (val & CMD_MEM) && move_at_mem) put(f, 0x10, 4, BARPA + 0x100000UL);
}
static struct fn *fn_new(u32 loc, u32 id, u32 cls, int bridge)
{
    unsigned i;
    for (i = 0; i < 8 && F[i].used; i++)
        ;
    memset(&F[i], 0, sizeof(F[i]));
    F[i].used = 1;
    F[i].loc = loc;
    put(&F[i], 0, 4, id);
    put(&F[i], 8, 4, cls << 8);
    F[i].c[0x0E] = (u8)(bridge ? 1 : 0);
    return &F[i];
}
static int move_at_map;                 /* BAR0 elsewhere once its window is mapped */
u32 __cdecl vmm_map_phys(u32 phys, u32 len)
{
    (void)len;
    if (phys == BARPA) {
        if (move_at_map) put(fn_at(0x0100UL), 0x10, 4, BARPA + 0x100000UL);
        return (u32)&M;                         /* only the macros above read it */
    }
    return (u32)nvm_ptr(&M, phys);
}

static void cap_read(u32 off)
{
    if (off == 0x1C && move_at_cap) put(fn_at(0x0100UL), 0x10, 4, BARPA + 0x100000UL);
}
/* a PCI Express port above bus sec; hot: its slot takes a card while running */
static void port_new(u32 loc, u32 sec, int hot)
{
    struct fn *p = fn_new(loc, 0x15D38086UL, 0x060400UL, 1);
    put(p, 0x19, 1, sec);
    put(p, 0x1A, 1, sec);
    put(p, 6, 2, 0x10);
    p->c[0x34] = 0x60;
    p->c[0x60] = 0x10;
    put(p, 0x62, 2, 0x0142);                    /* a root port with a slot */
    put(p, 0x74, 4, hot ? 0x40 : 0);            /* Slot Capabilities: Hot-Plug Capable */
}

#define ID      0xA8041234UL
#define LOC     0x0100UL
static RDHO_BLOCK block;

/* A controller behind port 00:01.0, stopped by DOS, and its offer row */
static RDHO_NVME *setup(const char *name, u32 loc, int hot)
{
    struct fn *f;
    RDHO_NVME *r;
    cas = name;
    given = 0;
    give_at = 0;
    memset(F, 0, sizeof(F));
    nvm_init(&M);
    nvm_add_ns(&M, 1, 9);
    nreg = told = 0;
    refuse_register = 0;
    cfg_writes = 0;
    gone_once_master = 0;
    link_cuts = 0;
    memset(dos_rows, 0, sizeof(dos_rows));
    move_at_mem = 0;
    move_at_cap = 0;
    move_at_map = 0;
    if (loc >> 8) port_new(0x0008UL, loc >> 8, hot);
    f = fn_new(loc, ID, 0x010802UL, 0);
    put(f, 0x10, 4, BARPA);
    put(f, 4, 2, CMD_INTX_OFF);                 /* as DOS's stop leaves it */
    block.header.generation = 7;
    memset(&rdcu_offered, 0, sizeof(rdcu_offered));
    rdcu_offered.nvme[0].bdf = rdcu_offered.nvme[1].bdf = RDHO_NVME_NONE;
    r = &rdcu_offered.nvme[0];
    r->bdf = (u16)loc;
    r->vendor = (u16)ID;
    r->device = (u16)(ID >> 16);
    r->class_rev = 0x01080200UL;
    r->bar0 = BARPA;
    r->barlen = 0x4000;
    r->generation = 7;
    r->pages_pa = nvm_pa(&M, M.arena);
    r->bounce_pa = nvm_pa(&M, M.arena + 0x10000);
    return r;
}

static const struct rdcu_vnvm_part *p;
static void give_up_now(void)
{
#ifndef RDCU_OLD                /* the head before the fixes has no such call */
    p->given_up();
#endif
}

static u32 cmd_reg(u32 loc) { return get(fn_at(loc), 4, 2); }

static void untouched(u32 loc, const char *why)
{
    p->prepare(&block);
    p->service();
    CHECK(!p->busy() && nreg == 0 && p->disk(0) == NULL, why);
    CHECK(M.cmds == 0 && M.last_wr_cc == 0 && cmd_reg(loc) == CMD_INTX_OFF && cfg_writes == 0, "nothing of it written");
}

static void admission(void)
{
    RDHO_NVME *r;
    setup("the computer's own drive, on bus 0", 0x0010UL, 0);
    untouched(0x0010UL, "refused");
    setup("a drive behind a port that takes no card while running", LOC, 0);
    untouched(LOC, "refused");
    r = setup("another identity than offered", LOC, 1);
    r->device ^= 1;
    untouched(LOC, "refused");
    CHECK(!strcmp(said, "not the function offered"), "judged by its identity");
    r = setup("BAR0 other than offered", LOC, 1);
    r->bar0 = BARPA + 0x100000UL;
    untouched(LOC, "refused");
    CHECK(!strcmp(said, "its BAR0 differs"), "judged by its BAR0");
    r = setup("another offer's generation", LOC, 1);
    r->generation = 6;
    untouched(LOC, "refused");
    r = setup("an empty row", LOC, 1);
    r->bdf = RDHO_NVME_NONE;
    untouched(LOC, "none");
    setup("Bus Master left on", LOC, 1);
    put(fn_at(LOC), 4, 2, CMD_INTX_OFF | CMD_BM);
    p->prepare(&block);
    p->service();
    CHECK(nreg == 0 && M.cmds == 0 && cmd_reg(LOC) == (CMD_INTX_OFF | CMD_BM), "refused, nothing written");
    setup("still enabled", LOC, 1);
    M.cc = 1;
    p->prepare(&block);
    p->service();
    CHECK(nreg == 0 && M.cmds == 0 && M.cc == 1 && cmd_reg(LOC) == CMD_INTX_OFF,
          "refused, Memory Space put back");
}

static u8 buf[0x10000];

static struct blkdev *up(const char *name)
{
    setup(name, LOC, 1);
    p->prepare(&block);
    CHECK(p->busy() && nreg == 0, "owed its start, nothing registered at Device_Init");
    CHECK(!(cmd_reg(LOC) & CMD_BM) && M.cmds == 0, "no Bus Master and no command before the start");
    p->service();
    CHECK(!p->busy() && nreg == 1 && told == 1 && p->disk(0) == reg[0], "started, its disk registered and told");
    CHECK((cmd_reg(LOC) & (CMD_BM | CMD_MEM)) == (CMD_BM | CMD_MEM), "masters the bus");
    return nreg ? reg[0] : NULL;
}

static void disks(void)
{
    struct blkdev *d = up("read and write");
    u32 i;
    if (d == NULL) return;
    for (i = 0; i < 512; i++) buf[i] = (u8)(i * 7 + 1);
    CHECK(d->ops->rw(d, 5, 1, buf, 1) == 0, "written");
    memset(buf, 0, 512);
    CHECK(d->ops->rw(d, 5, 1, buf, 0) == 0 && buf[1] == 8 && buf[511] == (u8)(511 * 7 + 1), "read back");
    CHECK(d->ops->flush(d) == 0 && M.flushes == 1, "flushed");
    p->stop();
    CHECK(M.flushes == 2, "the stop writes the disk's cache first");
    CHECK(!(M.cc & 1) && (M.cc & 0xC000UL), "shut down and disabled");
    CHECK((cmd_reg(LOC) & (CMD_BM | CMD_MEM)) == CMD_MEM, "cut off from memory, Memory Space left on");
    CHECK(d->ops->rw(d, 5, 1, buf, 0) != 0, "no request after the stop");

    d = up("the fatal exit's fence");
    if (d == NULL) return;
    i = now_us;
    p->fence();
    CHECK((cmd_reg(LOC) & (CMD_BM | CMD_MEM)) == CMD_MEM && !(M.cc & 1) && now_us == i, "disabled and cut off, no wait");
    CHECK(d->ops->rw(d, 0, 1, buf, 0) != 0, "no request after it");

    d = up("a read that hangs");
    if (d == NULL) return;
    M.lose_next = 1;
    CHECK(d->ops->rw(d, 0, 1, buf, 0) == 0, "reset, and given once more");
    M.lose_next = 1;
    CHECK(d->ops->rw(d, 0, 1, buf, 0) != 0, "a second hang within 60 s: its disk goes");
    CHECK(!d->present && !(cmd_reg(LOC) & CMD_BM) && !(M.cc & 1), "disabled and cut off");
    p->service();
    CHECK(nreg == 0 && p->disk(0) == NULL, "out of the block layer");

    d = up("a write that hangs");
    if (d == NULL) return;
    M.lose_next = 1;
    CHECK(d->ops->rw(d, 0, 1, buf, 1) == BLK_WRITE_UNCERTAIN, "told as uncertain");

    d = up("another function at its place before the departure is seen");
    if (d == NULL) return;
    put(fn_at(LOC), 0, 4, 0x5A5A1234UL);
    i = M.cmds;
    CHECK(d->ops->rw(d, 0, 1, buf, 1) != 0 && M.cmds == i, "nothing written to it");

    d = up("a write after its place was taken, its read made before");
    if (d == NULL) return;
    put(fn_at(LOC), 0, 4, 0x5A5A1234UL);
    i = M.cc;
    sv_wr32(&rdcu_nvc[0], 0x14, 0);
    CHECK(M.cc == i, "the register not written");

    d = up("pulled");
    if (d == NULL) return;
    put(fn_at(LOC), 0, 4, 0xFFFFFFFFUL);
    M.gone = 1;
    cfg_writes = 0;
    p->service();
    CHECK(nreg == 0 && !d->present && cfg_writes == 0, "its disk out, nothing written where it was");

    setup("a disk the block layer refuses", LOC, 1);
    refuse_register = 1;
    p->prepare(&block);
    p->service();
    CHECK(nreg == 0 && !(cmd_reg(LOC) & CMD_BM) && !(M.cc & 1), "the controller stopped and cut off");
}

/* failures of a start and of a stop */
static void faults(void)
{
    struct blkdev *d;
    u32 cmds;

    setup("Memory Space does not stick at the start", LOC, 1);
    p->prepare(&block);
    fn_at(LOC)->stuck_off = CMD_MEM;
    p->service();                       /* nothing of the core is attached yet */
    CHECK(nreg == 0 && !(cmd_reg(LOC) & CMD_BM) && M.cmds == 0, "not served");

    setup("registers all ones once it masters the bus", LOC, 1);
    p->prepare(&block);
    gone_once_master = 1;
    p->service();
    CHECK(M.gone, "it mastered the bus first");
    CHECK(nreg == 0 && !(cmd_reg(LOC) & CMD_BM), "cut off all the same");

    d = up("a clean exit");
    if (d == NULL) return;
    CHECK(p->stop() == 1, "safe");

    d = up("the flush fails, the shutdown completes");
    if (d == NULL) return;
    M.fail_flush = 1;
    CHECK(p->stop() == 1 && MARKED, "USB comes back; the drive marked, its flush not confirmed");

    d = up("the flush fails and the shutdown does not complete");
    if (d == NULL) return;
    M.fail_flush = 1;
    M.shst_delay_ms = ~0UL;
    CHECK(p->stop() == 1 && MARKED && !(M.cc & 1), "disabled: USB comes back, the drive marked");

    d = up("Bus Master does not read off at the exit");
    if (d == NULL) return;
    fn_at(LOC)->stuck_on = CMD_BM;
    CHECK(p->stop() == 1 && !(M.cc & 1), "Bus Master stuck on, the controller read disabled: stopped");

    d = up("Bus Master stuck on and the disable never ends");
    if (d == NULL) return;
    fn_at(LOC)->stuck_on = CMD_BM;
    M.dis_delay_ms = 0xFFFFFFFUL;
    CHECK(p->stop() == 0 && MARKED, "not proven stopped: USB is not given back");

    d = up("Bus Master stuck on, its link turned off");
    if (d == NULL) return;
    fn_at(LOC)->stuck_on = CMD_BM;
    M.dis_delay_ms = 0xFFFFFFFUL;
    link_cuts = 1;
    CHECK(p->stop() == 1 && MARKED && (get(fn_at(0x0008UL), 0x70, 2) & 0x10), "cut off at the port: USB comes back");

    d = up("BAR0 moved while it masters the bus, then Windows' exit");
    if (d == NULL) return;
    put(fn_at(LOC), 0x10, 4, BARPA + 0x100000UL);
    cfg_writes = 0;
    CHECK(p->stop() == 0 && cfg_writes == 0, "not written, and USB not given back");

    d = up("one of the same model put in its place, then a fatal exit");
    if (d == NULL) return;
    put(fn_at(LOC), 0x10, 4, 0);
    cfg_writes = 0;
    p->fence();
    CHECK(cfg_writes == 0, "nothing written to it");

    setup("replaced between the judging and the first write", LOC, 1);
    move_at_map = 1;
    p->prepare(&block);
    CHECK(cfg_writes == 0, "not written at all");

    setup("replaced while its start waits", LOC, 1);
    p->prepare(&block);
    move_at_cap = 1;
    p->service();
    CHECK(nreg == 0 && !(cmd_reg(LOC) & CMD_BM), "not let master the bus");

    setup("absent at its start, then one of the same model at its place", LOC, 1);
    p->prepare(&block);
    put(fn_at(LOC), 0, 4, 0xFFFFFFFFUL);
    p->service();
    put(fn_at(LOC), 0, 4, ID);
    put(fn_at(LOC), 4, 2, CMD_BM | CMD_MEM);    /* another driver's */
    cfg_writes = 0;
    CHECK(p->stop() == 1 && cfg_writes == 0, "not written at the exit");

    setup("seen absent while its start waits, then one of the same model", LOC, 1);
    p->prepare(&block);
    put(fn_at(LOC), 0, 4, 0xFFFFFFFFUL);
    p->fence();
    put(fn_at(LOC), 0, 4, ID);
    p->service();
    CHECK(M.cmds == 0 && M.last_wr_cc == 0 && !(cmd_reg(LOC) & CMD_BM), "nothing written to it");

    d = up("departed, then one of the same model at its place");
    if (d == NULL) return;
    put(fn_at(LOC), 0, 4, 0xFFFFFFFFUL);
    p->service();
    CHECK(nreg == 0, "its departure seen");
    CHECK(p->stop() == 1 && MARKED, "pulled with no stop: marked, USB comes back");
    put(fn_at(LOC), 0, 4, ID);
    put(fn_at(LOC), 4, 2, CMD_BM | CMD_MEM);    /* another driver's */
    cfg_writes = 0;
    CHECK(p->stop() == 1 && cfg_writes == 0, "not written at the exit");
    p->fence();
    CHECK(cfg_writes == 0, "nor at a fatal one");

    setup("replaced while it is judged", LOC, 1);
    move_at_mem = 1;
    p->prepare(&block);
    CHECK(cfg_writes == 1, "not written back to");
    p->service();
    CHECK(nreg == 0, "not served");

    d = up("one cut off is not written again");
    if (d == NULL) return;
    M.lose_next = 1;
    CHECK(d->ops->rw(d, 0, 1, buf, 0) == 0, "reset");
    M.lose_next = 1;
    CHECK(d->ops->rw(d, 0, 1, buf, 0) != 0, "retired");
    put(fn_at(LOC), 4, 2, CMD_BM | CMD_MEM);     /* another driver's, at its place */
    cfg_writes = 0;
    CHECK(p->stop() == 1 && cfg_writes == 0, "left to it at the exit");
    p->fence();
    CHECK(cfg_writes == 0 && (cmd_reg(LOC) & CMD_BM), "and at a fatal one");

    d = up("BAR0's upper half changed");
    if (d == NULL) return;
    rdcu_nvc[0].bar_at |= 4;            /* a 64-bit register, its upper half now set */
    put(fn_at(LOC), 0x10, 4, BARPA | 4);
    put(fn_at(LOC), 0x14, 4, 1);
    cmds = M.cmds;
    CHECK(d->ops->rw(d, 0, 1, buf, 1) != 0 && M.cmds == cmds, "nothing written to it");
}

/* ---- the data rules of record 0052 under Windows: the model with a volatile
   write cache; "written" (a flush) and "safe" (the exit) only with every write
   told done on the medium, never after a fault ---- */

static int dma_on(struct nvm *m) { (void)m; return (cmd_reg(LOC) & CMD_BM) != 0; }

static u32 on_lba[4], non;
static u8 on_seed[4];

static void pattern(u8 seed)
{
    u32 i;
    for (i = 0; i < 512; i++) buf[i] = (u8)(seed + i * 7);
}

static void told_safe(const char *how, int bad)
{
    u32 i, k;
    int lost = 0;
    for (k = 0; k < non; k++)
        for (i = 0; i < 512; i++)
            if (M.ns[0].dur[on_lba[k] * 512 + i] != (u8)(on_seed[k] + i * 7)) lost = 1;
    CHECK(!lost, how);
    CHECK(!bad, "not told written or safe after a fault");
}

enum { V_NONE, V_WERR, V_WLATE, V_WNEVER, V_FERR, V_FLATE, V_FNEVER, V_RNEVER, V_PULL, V_SHUT, V_GIVEN, V_N };

static struct blkdev *up_tracked(const char *name)
{
    setup(name, LOC, 1);
    M.track = M.reset_loses = 1;
    M.ns[0].dur = (u8 *)calloc(NVM_DISK_SECTORS, 512);
    M.dma_ok = dma_on;
    non = 0;
    p->prepare(&block);
    p->service();
    CHECK(nreg == 1, "served");
    return nreg ? reg[0] : NULL;
}

static void wr(struct blkdev *d, u32 lba, u8 seed, int *bad)
{
    int rc;
    pattern(seed);
    rc = d->ops->rw(d, lba, 1, buf, 1);
    CHECK(rc == 0 || !(M.held && (M.cc & 1) && (cmd_reg(LOC) & CMD_BM)),
          "told failed only once the command cannot execute any more");
    if (rc == 0) {
        on_lba[non] = lba;
        on_seed[non++] = seed;
    } else {
        *bad = 1;
    }
}

static void fl(struct blkdev *d, int *bad)
{
    if (d->ops->flush(d) == 0) told_safe("told written and it is on the medium", *bad);
    else *bad = 1;
}

static void sweep(void)
{
    static const char *const name[V_N] = {
        "data: no fault", "data: a write fails", "data: a write past its time-out", "data: a write never done",
        "data: a flush fails", "data: a flush past its time-out", "data: a flush never done",
        "data: a read never done", "data: pulled", "data: the shutdown never completes",
        "data: the request given up" };
    int k;
    for (k = 0; k < V_N; k++) {
        struct blkdev *d = up_tracked(name[k]);
        int bad = 0;
        u32 writes, late;
        if (d == NULL) continue;
        wr(d, 10, 1, &bad);
        fl(d, &bad);
        CHECK(!bad, "no fault yet");
        if (k == V_WERR) M.fail_op = 2;
        if (k == V_WLATE) { M.hold_op = 2; M.hold_ms = 15000; }
        if (k == V_GIVEN) { M.hold_op = 2; M.hold_ms = 5000; }     /* within the command's own time-out */
        if (k == V_WNEVER) M.hold_op = 2;
        if (k == V_GIVEN) give_at = now_us + 1000000UL;
        late = M.late_ran;
        wr(d, 20, 2, &bad);
        if (k == V_RNEVER) {
            M.hold_op = 3;
            (void)d->ops->rw(d, 10, 1, buf, 0);
            bad = 1;                    /* the controller was reset */
        }
        if (k == V_PULL) {
            nvm_cut(&M);
            put(fn_at(LOC), 0, 4, 0xFFFFFFFFUL);
            p->service();
            bad = 1;
        }
        if (k == V_FERR) M.fail_op = 1;
        if (k == V_FLATE) { M.hold_op = 1; M.hold_ms = 15000; }
        if (k == V_FNEVER) M.hold_op = 1;
        if (d->present) {
            if (k == V_FERR || k == V_FLATE || k == V_FNEVER) {
                fl(d, &bad);
                bad = 1;
            }
            fl(d, &bad);
        }
        if (k == V_SHUT) { M.shst_delay_ms = 0xFFFFFFFFUL; M.dis_delay_ms = 2; bad = 1; }
        given = 0;
        if (bad && d->present && k != V_SHUT) {
            writes = M.writes;
            pattern(9);
            CHECK(d->ops->rw(d, 30, 1, buf, 1) != 0 && M.writes == writes, "no later write reaches the drive");
            CHECK(d->ops->flush(d) != 0, "a later flush answers an error");
        }
        /* after every run USB is back, the controller being proven stopped */
        CHECK(p->stop() == 1, "USB comes back to DOS");
        if (!MARKED) told_safe("told safe at the exit and it is on the medium", bad);
        CHECK(!bad || MARKED || k == V_NONE, "the drive marked in DOS's row");
        now_us += 20000000UL;
        M.now_ms = now_us / 1000UL;
        nvm_tick(&M);
        if (k == V_WLATE || k == V_WNEVER || k == V_GIVEN)
            CHECK(M.late_ran == late, "a command told failed never executes later");
    }
}

/* a drive slow to be ready: its start does not hold the disks' requests past
   their 60 s */
static void slow_start(void)
{
    u32 began;
    setup("data: a slow drive's start", LOC, 1);
    M.to = 255;
    M.rdy_delay_ms = 100000000UL;
    p->prepare(&block);
    began = now_us;
    p->service();
    CHECK((now_us - began) / 1000UL < 25000UL && nreg == 0, "given up well within a request's time");
    CHECK(!(cmd_reg(LOC) & CMD_BM), "cut off");
}

/* the forwarder gave the request up: no further command of it */
static void given_up_case(void)
{
    struct blkdev *d = up_tracked("data: no new command for a request given up");
    u32 writes;
    if (d == NULL) return;
    given = 1;
    writes = M.writes;
    pattern(3);
    CHECK(d->ops->rw(d, 1, 1, buf, 1) != 0 && M.writes == writes, "not sent");
    given = 0;
}

int main(void)
{
    p = rdcu_vnvm_get();
    admission();
    disks();
    faults();
    sweep();
    given_up_case();
    slow_start();
    printf("vnvmmod: %u checks, %u failed\n", checks, failures);
    return failures != 0 ? 1 : 0;
}
