/* nvdtest.c - the DOS driver's NVMe host (src/dos/rdcunvd.c) and block glue
   (src/nvme/rdcunvb.c) over the command core (src/nvme/rdcunvc.c, rdcunvs.c)
   on the controller model of nvmodel.c (design record 0052, section 15).

   Written new in rdc-usb-dos; test code, not a driver of this project. The
   test stands for rdcuplt.h (the pool from each model's arena, the clock in
   microseconds, configuration space as a table of functions, BAR0 mapped to
   a model), for the worker's stack (a work context of rdcuctx.c on which the
   requests and rdcu_nv_serve run, its park rdcu_park), for the block layer's
   registration, the BIOS disks' paths and the host interfaces. The timer
   entry is tick(): a millisecond passes, the worker runs or is resumed, then
   each controller's stack (rdcu_nv_run). A failed check prints FAILED and
   the run exits 1; tests/nvme/nvdalter.py's altered copies must each fail. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuplt.h"
#include "rdcunvg.h"
#include "nvmodel.h"

/* rdcublk.h names the image's own; here the C library's */
#undef memcpy
#undef memset
#undef memcmp
void *rdcu_memcpy(void *d, const void *s, u32 n) { return memcpy(d, s, n); }
void *rdcu_memset(void *d, int c, u32 n) { return memset(d, c, n); }
int rdcu_memcmp(const void *a, const void *b, u32 n) { return memcmp(a, b, n); }

#if !defined(__WATCOMC__) && !defined(__cdecl)
#define __cdecl
#endif

static unsigned checks, failures;
static const char *cas = "";
#define CHECK(c, what) do { checks++; if (!(c)) { failures++; printf("FAILED %s: %s (line %d)\n", cas, what, __LINE__); } } while (0)

void __cdecl rdcu_work_body(void);
void __cdecl rdcu_work_body(void)
{
    printf("FAILED: the seam worker's body entered\n");
    exit(1);
}

const struct rdcu_nv_side *rdcu_nv_side;     /* rdcuhp.c's in the image */
void rdcu_hp_nv(const struct rdcu_nv_side *side) { rdcu_nv_side = side; }
static void nv_reset_named(void) { rdcu_nv_init(0); }

static void sf_tick(void);              /* nvdsafe.h */
static void sf_pages_freed(void *p);
static void sf_returned(void);

/* ---- the log ---- */
static u32 now_us, call_us, call_max, read_us, call_long, bm_en, bm_dis, slow_zero, map_most, late_wr, en_wr, hide_at_aqa;
static char logbuf[65536];
static unsigned loglen, mark;
static int verbose;

static void logs(const char *s)
{
    size_t n = strlen(s);
    if (verbose) printf("  %lu ms: %s", (unsigned long)(now_us / 1000UL), s);
    if (loglen + n + 1 < sizeof(logbuf)) {
        memcpy(logbuf + loglen, s, n + 1);
        loglen += (unsigned)n;
    }
}
static int said(const char *s) { return strstr(logbuf + mark, s) != NULL; }

int rdcu_plt_log(const char *line)
{
    logs(line);
    return 1;
}
void kprintf(const char *fmt, ...)
{
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(b, fmt, ap);
    va_end(ap);
    logs(b);
}

/* ---- time and the budget ---- */
unsigned long rdcu_plt_ms(void) { return now_us / 1000UL; }
u32 rdcu_ms(void) { return now_us / 1000UL; }
unsigned long rdcu_plt_ticks(void) { return read_us != 0 ? ++now_us : now_us; }
unsigned long rdcu_plt_khz(void) { return 1000UL; }
void rdcu_plt_stall(unsigned long us)
{
    now_us += (u32)us;
    call_us += (u32)us;
    if (call_us > call_max) call_max = call_us;
}
#define BUDGET_US 1975UL                /* not a multiple of the stalls' steps */
int rdcu_plt_budget_spent(void) { return call_us >= BUDGET_US; }
u32 rdcu_budget_left(void) { return call_us >= BUDGET_US ? 0 : BUDGET_US - call_us; }
void rdcu_plt_budget_start(void) { call_us = 0; }

/* ---- the heap ---- */
static long heap_live;
static unsigned long heap_none;         /* no block of this size or larger; 0 every one */
void *rdcu_plt_alloc(unsigned long size)
{
    void *p = heap_none != 0 && size >= heap_none ? NULL : calloc(1, size + 16);
    if (p) heap_live++;
    return p;
}
void rdcu_plt_free(void *p)
{
    if (p) heap_live--;
    free(p);
}

/* ---- the models: two controllers, BAR0 at BARPA + 1 MB each ---- */
#define NM 3
#define BARPA 0xE0000000UL
static struct nvm M[NM];
static u32 arena_used[NM];
static int curm;                        /* the model last mapped: the pool's pages come from its arena */
static long pool_left = 0x7FFFFFFFL;
static long dma_live;

static int master_on(void);             /* the function at NV0 masters the bus */
static int decodes(struct nvm *m);      /* its function has Memory Space on */
static int bm_at_read;
static void stick_bm(void);             /* NV0's Bus Master on, whatever is written */
static struct nvm *model_of(volatile void *base)
{
    int i;
    for (i = 0; i < NM; i++)
        if (base == (volatile void *)&M[i]) return &M[i];
    return NULL;
}

volatile void *rdcu_plt_map(unsigned long phys, unsigned long len)
{
    int i = (int)((phys - BARPA) >> 20);
    if (len > map_most) map_most = (u32)len;
    if (phys < BARPA || i >= NM) return NULL;
    curm = i;
    return (volatile void *)&M[i];
}
unsigned long rdcu_plt_rd32(volatile void *base, unsigned long off)
{
    struct nvm *m = model_of(base);
    if (m == NULL || !decodes(m)) return 0xFFFFFFFFUL;
    if (bm_at_read && off == 0) stick_bm();    /* CAP: the attach, after the command register was seen */
    now_us += read_us;                  /* a register read's own time, no stall */
    call_us += read_us;
    if (read_us != 0 && call_us > call_long) call_long = call_us;
    m->now_ms = now_us / 1000UL;
    return nvm_svc.rd32(m, (u32)off);
}
void rdcu_plt_wr32(volatile void *base, unsigned long off, unsigned long val)
{
    struct nvm *m = model_of(base);
    if (m == NULL || !decodes(m)) return;
    m->now_ms = now_us / 1000UL;
    if (m == &M[0] && off == 0x14 && (val & 1)) en_wr++;
    if (m == &M[0] && off == 0x14 && (m->cc & 1) && !(val & 1) && master_on()) bm_dis++;
    nvm_svc.wr32(m, (u32)off, (u32)val);
    if (hide_at_aqa == 1 && off == 0x34) hide_at_aqa = 2;       /* ACQ's upper half: the enable is next */
}
void *rdcu_plt_dma_alloc(unsigned long size, unsigned long align, unsigned long *phys)
{
    struct nvm *m = &M[curm];
    u32 at;
    if (dma_live == 0) arena_used[curm] = 0;   /* everything given back: the arena again from its start */
    at = (arena_used[curm] + (u32)align - 1) & ~((u32)align - 1);
    if ((long)size > pool_left || at + size > NVM_ARENA) return NULL;
    pool_left -= (long)size;
    dma_live += (long)size;
    arena_used[curm] = at + (u32)size;
    if (slow_zero) {                    /* the zeroing takes the whole of a call */
        now_us += 5000;
        call_us += 5000;
    }
    memset(m->arena + at, 0, size);
    *phys = nvm_pa(m, m->arena + at);
    return m->arena + at;
}
void rdcu_plt_dma_free(void *p, unsigned long size)
{
    sf_pages_freed(p);
    dma_live -= (long)size;
    pool_left += (long)size;
}

/* ---- configuration space: a table of functions ---- */
struct fn {
    u32 loc, bar0size, used;
    u32 stuck_mem;                      /* Memory Space reads on whatever is written */
    u32 stuck_bm;                       /* Bus Master reads on whatever is written */
    u8 c[256];
};
#define NF 80
static struct fn F[NF];

static struct fn *fn_at(u32 loc)
{
    int i;
    for (i = 0; i < NF; i++)
        if (F[i].used && F[i].loc == loc) return &F[i];
    return NULL;
}
unsigned long rdcu_plt_cfg_read(unsigned long loc, unsigned long off, unsigned long len)
{
    struct fn *f = fn_at((u32)loc);
    u32 v = 0, i;
    if (hide_at_aqa == 2 && loc == 0x0100UL) f = NULL;
    if (f == NULL) return len == 1 ? 0xFFUL : len == 2 ? 0xFFFFUL : 0xFFFFFFFFUL;
    for (i = 0; i < len; i++) v |= (u32)f->c[off + i] << (8 * i);
    return v;
}
void rdcu_plt_cfg_write(unsigned long loc, unsigned long off, unsigned long len, unsigned long val)
{
    struct fn *f = fn_at((u32)loc);
    u32 i;
    if (f == NULL) return;
    if (off == 0x10 && len == 4 && val == 0xFFFFFFFFUL && f->bar0size)
        val = (~(f->bar0size - 1) & ~0xFUL) | (f->c[0x10] & 0xF);
    if (off == 4 && f->stuck_bm) val |= 4;
    if (off == 4 && f->stuck_mem) val |= 2;
    if (off == 4 && (val & 4) && !(f->c[4] & 4) && loc == 0x0100UL && (M[0].cc & 1)) bm_en++;
    if (loc == 0x0200UL && call_us >= BUDGET_US) late_wr++;
    for (i = 0; i < len; i++) f->c[off + i] = (u8)(val >> (8 * i));
}
/* a function with Memory Space off decodes no register access: a read of it is all ones,
   a write to it is dropped */
static int decodes(struct nvm *m)
{
    u32 at = BARPA + ((u32)(m - M) << 20);
    int i;
    for (i = 0; i < NF; i++)
        if (F[i].used && !F[i].c[0x0E] && (((u32)F[i].c[0x12] << 16 | (u32)F[i].c[0x13] << 24) == at))
            return (F[i].c[4] & 2) != 0;
    return 1;
}

static void stick_bm(void)
{
    struct fn *f = fn_at(0x0100UL);
    bm_at_read = 0;
    if (f == NULL) return;
    f->stuck_bm = 1;
    f->c[4] |= 4;
}
static void put(struct fn *f, u32 off, u32 len, u32 v)
{
    u32 i;
    for (i = 0; i < len; i++) f->c[off + i] = (u8)(v >> (8 * i));
}
static u32 get(struct fn *f, u32 off, u32 len)
{
    return (u32)rdcu_plt_cfg_read(f->loc, off, len);
}
static struct fn *fn_new(u32 loc, u32 id, u32 cls, int bridge)
{
    int i;
    for (i = 0; i < NF && F[i].used; i++)
        ;
    if (i == NF) {
        printf("FAILED: the model's function table full\n");
        exit(1);
    }
    memset(&F[i], 0, sizeof(F[i]));
    F[i].used = 1;
    F[i].loc = loc;
    put(&F[i], 0, 4, id);
    put(&F[i], 8, 4, cls << 8);
    F[i].c[0x0E] = (u8)(bridge ? 1 : 0);
    return &F[i];
}
/* a port with its bus range, a memory window over the BARs, and a slot */
static struct fn *port_new(u32 loc, u32 sec, u32 sub, int present)
{
    struct fn *p = fn_new(loc, 0x15D38086UL, 0x060400UL, 1);
    put(p, 0x18, 4, (sub << 16) | (sec << 8) | ((loc >> 8) & 0xFF));
    put(p, 0x20, 2, (BARPA >> 16) & 0xFFF0UL);
    put(p, 0x22, 2, ((BARPA + 0x3FFFFFUL) >> 16) & 0xFFF0UL);
    put(p, 0x24, 2, 0xFFF0UL);         /* no prefetchable window */
    put(p, 0x26, 2, 0);
    put(p, 4, 2, 0x0006);              /* Memory Space and Bus Master: forwarding */
    put(p, 6, 2, 0x10);
    p->c[0x34] = 0x60;
    p->c[0x60] = 0x10;
    put(p, 0x60 + 0x02, 2, 0x0162);     /* a root port with a slot */
    put(p, 0x60 + 0x0C, 4, 0x00100000UL);       /* Link Active reported */
    put(p, 0x60 + 0x1A, 2, present ? 0x40 : 0);
    return p;
}
/* an NVMe function of model i: Memory Space on as the firmware left it, MSI and MSI-X enabled */
static struct fn *nvme_new(u32 loc, int i)
{
    struct fn *f = fn_new(loc, 0xA8041234UL, 0x010802UL, 0);
    put(f, 0x10, 4, BARPA + ((u32)i << 20));
    f->bar0size = 0x4000;
    put(f, 4, 2, 0x0002);
    put(f, 6, 2, 0x10);
    f->c[0x34] = 0x40;
    f->c[0x40] = 0x05;
    f->c[0x41] = 0x50;
    put(f, 0x42, 2, 0x0081);
    f->c[0x50] = 0x11;
    f->c[0x51] = 0;
    put(f, 0x52, 2, 0x8000);
    return f;
}

/* ---- the BIOS disks, the host interfaces ---- */
static u32 bda_n, bios_seen[CB_MAXBIOS], bios_pci[CB_MAXBIOS];
static u32 bda_fn(void) { return bda_n; }
static u32 n08, n08_ok;
int rdcu_bios_count(u32 *n)
{
    if (!n08_ok) return 0;
    *n = n08;
    return 1;
}
int rdcu_bios_path(u32 k, u32 *pci)
{
    if (k >= CB_MAXBIOS || !bios_seen[k]) return 0;
    *pci = bios_pci[k];
    return 1;
}
static u32 hosts[4] = { 0xFFFFFFFFUL, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 0xFFFFFFFFUL };
unsigned long rdcu_tb_host_loc(unsigned i) { return i < 4 ? hosts[i] : 0xFFFFFFFFUL; }
static int tb_up_ended = 1;
int rdcu_tb_up_done(void) { return tb_up_ended; }

/* ---- what Windows' driver wrote back into DOS's rows of the offer ---- */
static u32 ho_marked;                   /* bit i: row i */
int rdcu_ho_nv_unsafe(unsigned i) { return (ho_marked >> i) & 1; }

/* ---- the block layer's registration ---- */
static u8 cbmem[WIN_CBTOTAL + 64];
struct wincb *cb;
u8 *bounce;
static struct blkdev *reg[8];
static int nreg, fail_register;
static u8 sec0[4096];
static int reg_rc;
int blk_register(struct blkdev *d)
{
    int i;
    if (fail_register) return -1;
    for (i = 0; i < nreg; i++)
        if (reg[i] == d) return i;
    if (nreg >= 8) return -1;
    reg[nreg] = d;
    /* slot_attach's read of the partition table, from the request slot */
    reg_rc = d->ops->rw(d, 0, 1, sec0, 0);
    return nreg++;
}
void blk_unregister(struct blkdev *d)
{
    int i;
    for (i = 0; i < nreg; i++)
        if (reg[i] == d) {
            reg[i] = reg[--nreg];
            return;
        }
}

/* ---- the worker's stack: rdcu_nv_serve, then the request asked ---- */
static struct rdcu_ctx *wk;
int rdcu_on_work_stack(void) { return wk != 0 && rdcu_ctx_current() == wk; }
void rdcu_park(u32 not_before, void *ev)
{
    (void)ev;
    (void)rdcu_ctx_park(not_before);
}
int rdcu_budget_spent(void) { return rdcu_plt_budget_spent(); }

static struct blkdev *rq_d;
static u64 rq_lba;
static u32 rq_cnt;
static int rq_write, rq_owed, rq_rc, rq_flush;
static u8 rq_buf[65536];

static unsigned long w_body(void *a)
{
    (void)a;
    rdcu_nv_serve();
    if (rq_owed) {
        rq_rc = rq_flush ? rq_d->ops->flush(rq_d) : rq_d->ops->rw(rq_d, rq_lba, rq_cnt, rq_buf, rq_write);
        sf_returned();
        rq_owed = 0;
    }
    return 0;
}

static void tick(void)
{
    unsigned long r;
    now_us += 1000;
    call_us = 0;
    sf_tick();
    if (rdcu_ctx_parked(wk)) {
        if ((s32)(rdcu_ms() - (u32)rdcu_ctx_not_before(wk)) >= 0) (void)rdcu_ctx_run(wk, 0, 0, &r);
    } else {
        (void)rdcu_ctx_run(wk, w_body, 0, &r);
    }
    rdcu_nv_run();
}
static void run_ms(u32 ms)
{
    while (ms--) tick();
}
/* a request on the worker's stack, run to its end by the timer's calls */
static int request(struct blkdev *d, u64 lba, u32 cnt, int write, int flush)
{
    u32 t;
    rq_d = d;
    rq_lba = lba;
    rq_cnt = cnt;
    rq_write = write;
    rq_flush = flush;
    rq_owed = 1;
    for (t = 0; t < 60000 && (rq_owed || rdcu_ctx_parked(wk)); t++) tick();
    return rq_owed ? -99 : rq_rc;
}

/* ---- the cases' frame ---- */
#define PORT 0x0008UL                   /* 00:01.0 */
#define NV0  0x0100UL                   /* 01:00.0 */
#define NV1  0x0200UL                   /* 02:00.0 */
#define NV2  0x0300UL

static void fresh(const char *name)
{
    int i, j;
    cas = name;
    mark = loglen = 0;                  /* each case its own log: the buffer never fills over the run */
    logbuf[0] = 0;
    if (verbose) printf("case: %s\n", name);
    for (i = 0; i < NM; i++) {
        for (j = 0; j < M[i].nns; j++) {
            free(M[i].ns[j].data);
            free(M[i].ns[j].dur);
        }
        nvm_init(&M[i]);
        arena_used[i] = 0;
        sprintf(M[i].sn, "SN%04d              ", i + 1);
    }
    memset(F, 0, sizeof(F));
    pool_left = 0x7FFFFFFFL;
    dma_live = 0;
    nreg = fail_register = 0;
    ho_marked = 0;
    bda_n = 1;
    memset(bios_seen, 0, sizeof(bios_seen));
    bios_seen[0] = 1;
    bios_pci[0] = 0x00FA + 1;           /* 00:1f.2, a SATA controller */
    hosts[0] = hosts[1] = 0xFFFFFFFFUL;
    tb_up_ended = 1;
    rdcu_nv_survey_reads = 1024;
    memset(cbmem, 0, sizeof(cbmem));
    cb = (struct wincb *)cbmem;
    cb->nbios = 1;
    n08 = 1;
    n08_ok = 1;
    rdcu_nv_bda = bda_fn;
    rdcu_nv_init(0);
    (void)rdcu_nv_side->survey(NULL, 0, NULL, 0, 1);    /* the scan of a machine with no port: the BIOS's count taken */
    rdcu_nv_side->named(0, PORT);          /* a connection manager's action named it: a tunnel's port */
}

static struct rdcu_nvc *slot_of(u32 loc)
{
    u32 i;
    for (i = 0; i < RDCU_NV_MAXCTL; i++)
        if (rdcu_nvc[i].state != RDCU_NV_FREE && rdcu_nvc[i].loc == loc) return &rdcu_nvc[i];
    return NULL;
}


/* a controller placed behind an empty port and started, its disk registered */
static struct rdcu_nvc *up_one(u32 loc, int i, u32 gen)
{
    unsigned long ports[1] = { PORT };
    unsigned long locs[1] = { PORT };
    struct rdcu_nvc *c;
    u32 t;
    if (fn_at(PORT) == NULL) port_new(PORT, 0, 0, 0);
    if (rdcu_nv_side->survey(locs, 1, ports, 1, 1) != 1) return NULL;
    if (M[i].nns == 0) nvm_add_ns(&M[i], 1, 9);
    if (fn_at(loc) == NULL) nvme_new(loc, i);
    put(fn_at(loc), 4, 2, 0);           /* the hot plug leaves it not decoding */
    rdcu_nv_side->placed(loc, gen, PORT, 0xA8041234UL);
    for (t = 0; t < 3000 && rdcu_nv_starting(); t++) tick();
    run_ms(5);
    c = slot_of(loc);
    return c;
}

static int master_on(void) { return fn_at(NV0) != NULL && (get(fn_at(NV0), 4, 2) & 4) != 0; }

/* ---- the cases ---- */

static void c_survey(void)
{
    unsigned long locs[8], ports[4];
    unsigned n;
    struct fn *u;
    fresh("the survey before the grant");
    port_new(PORT, 1, 1, 1);
    nvme_new(NV0, 0);
    M[0].cc = 0;
    locs[0] = PORT;
    ports[0] = PORT;
    n = rdcu_nv_side->survey(locs, 1, ports, 1, 1);
    CHECK(n == 1 && ports[0] == PORT, "an NVMe endpoint with CC.EN 0 and every BIOS disk accounted for: granted");
    CHECK(fn_at(NV0)->c[4] == 0x02 && M[0].last_wr_cc == 0, "nothing written: the command register and CC as found");
    M[0].cc = 1;
    n = rdcu_nv_side->survey(locs, 1, ports, 1, 1);
    CHECK(n == 0 && said("CC.EN 1: may not be taken"), "CC.EN 1: the port kept out of the grant");
    M[0].cc = 0;
    put(fn_at(NV0), 4, 2, 0);
    ports[0] = PORT;
    n = rdcu_nv_side->survey(locs, 1, ports, 1, 1);
    CHECK(n == 0 && said("register window not readable"), "Memory Space off: unknown, kept out, nothing read through it");
    put(fn_at(NV0), 4, 2, 2);
    bios_pci[0] = 0;
    ports[0] = PORT;
    n = rdcu_nv_side->survey(locs, 1, ports, 1, 1);
    CHECK(n == 0 && said("no valid EDD 3.0 path"), "a BIOS disk with no valid path: kept out");
    bios_pci[0] = NV0 + 1;
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0, "a BIOS disk's path naming it: kept out");
    bios_pci[0] = 0x00FA + 1;
    bda_n = 2;
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0 && said("counts of hard disks differ"),
          "the BIOS data area's count and 08h's differ: not accounted for, kept out");
    bda_n = 1;
    bios_seen[0] = 0;
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0, "a BIOS disk not read: kept out");
    bios_seen[0] = 1;
    /* a switch: its upstream port 00:02.0 over buses 2 to 4, two ports below it,
       an NVMe enabled behind the first, the host interface on bus 2 */
    memset(F, 0, sizeof(F));
    port_new(PORT, 1, 1, 0);
    put(fn_at(PORT), 0x18, 4, 0);       /* no bus below, no card: empty */
    u = port_new(0x0010UL, 2, 4, 0);
    port_new(0x0200UL, 3, 3, 1);
    port_new(0x0208UL, 4, 4, 0);
    nvme_new(0x0300UL, 0);
    M[0].cc = 1;
    hosts[0] = 0x0210UL;
    hosts[1] = 0x0018UL;                /* another host interface, on bus 0 */
    locs[0] = PORT;
    locs[1] = 0x0010UL;
    locs[2] = 0x0200UL;
    locs[3] = 0x0208UL;
    ports[0] = PORT;
    ports[1] = 0x0200UL;
    ports[2] = 0x0208UL;
    (void)u;
    n = rdcu_nv_side->survey(locs, 4, ports, 3, 1);
    CHECK(n == 1 && ports[0] == PORT, "the enabled NVMe's port and its sibling kept out; the empty root port granted");
    CHECK(said("shares a bridge with a port kept out"), "the sibling's reason logged");
    CHECK(rdcu_nv_side->cm_off(0x0210UL) && !rdcu_nv_side->cm_off(0x0018UL),
          "the host interface sharing the kept path gets no handle, the other does");
    /* a kept root port with no host interface below a bridge it shares: none gets a handle */
    memset(F, 0, sizeof(F));
    port_new(PORT, 1, 1, 1);
    nvme_new(NV0, 0);
    M[0].cc = 1;
    locs[0] = PORT;
    ports[0] = PORT;
    n = rdcu_nv_side->survey(locs, 1, ports, 1, 1);
    CHECK(n == 0 && rdcu_nv_side->cm_off(0x0210UL) && rdcu_nv_side->cm_off(0x0018UL),
          "a kept path no host interface is found above: no handle for any");
    /* a port with a card and no bus below it: unknown */
    memset(F, 0, sizeof(F));
    port_new(PORT, 0, 0, 1);
    put(fn_at(PORT), 0x18, 4, 0);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0, "a card present with no bus below: kept out");
    put(fn_at(PORT), 0x60 + 0x1A, 2, 0);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 1, "no card and no bus below: empty, granted");
}

static void c_start(void)
{
    struct rdcu_nvc *c;
    struct blkdev *d;
    struct fn *f;
    u32 i, t;
    int ok;
    fresh("a placement started and its disk served");
    port_new(PORT, 0, 0, 0);
    {
        unsigned long ports[1] = { PORT }, locs[1] = { PORT };
        (void)rdcu_nv_side->survey(locs, 1, ports, 1, 1);
    }
    nvm_add_ns(&M[0], 1, 9);
    f = nvme_new(NV0, 0);
    put(f, 4, 2, 0);
    rdcu_nv_side->placed(NV0, 7, PORT, 0xA8041234UL);
    CHECK(rdcu_nv_starting(), "the boot wait goes on for it");
    for (t = 0; t < 3000 && rdcu_nv_starting(); t++) tick();
    c = slot_of(NV0);
    CHECK(c != NULL && c->state == RDCU_NV_LIVE && c->gen == 7, "started, live, its generation kept");
    CHECK(!rdcu_nv_starting() && nreg == 1 && reg_rc == 0, "its disk registered by the worker, its sector 0 read");
    d = nreg ? reg[0] : NULL;
    CHECK(d != NULL && d->kind == DK_NVME && d->removable == 1 && d->present && d->ssize == 512 &&
          d->sectors == NVM_DISK_SECTORS && d->maxxfer == 128 && d->key != 0,
          "a DK_NVME disk: removable, its size, a transfer limit of the bounce, its identity");
    CHECK((get(f, 4, 2) & 0x0406) == 0x0406, "Bus Master, Memory Space and INTx Disable on");
    CHECK(!(get(f, 0x42, 2) & 1) && !(get(f, 0x52, 2) & 0x8000), "MSI and MSI-X off");
    CHECK(get(f, 0x10, 4) == BARPA, "BAR0 written back after its sizing");
    CHECK(dma_live == 0x6000 + 0x10000, "88 KB of pages from the pool");
    CHECK(M[0].intms == 0xFFFFFFFFUL, "every interrupt masked");
    if (d == NULL) return;
    for (i = 0; i < 8 * 512; i++) rq_buf[i] = (u8)(i * 13 + 1);
    CHECK(request(d, 10, 8, 1, 0) == 0, "a write of eight sectors");
    CHECK(memcmp(M[0].ns[0].data + 10 * 512, rq_buf, 8 * 512) == 0, "on the namespace, through the bounce buffer");
    memset(rq_buf, 0, sizeof(rq_buf));
    ok = request(d, 10, 8, 0, 0) == 0;
    for (i = 0; ok && i < 8 * 512; i++) ok = rq_buf[i] == (u8)(i * 13 + 1);
    CHECK(ok, "read back the same");
    CHECK(request(d, 0, 129, 0, 0) == -1, "past the transfer limit refused");
    CHECK(request(d, 0, 0, 1, 1) == 0 && M[0].flushes >= 1, "a flush made: a volatile write cache present");
    CHECK(heap_live >= 2, "its state and its work stack from the heap");
}

static void c_wprot(void)
{
    struct rdcu_nvc *c;
    fresh("a write-protected namespace");
    nvm_add_ns(&M[0], 1, 9);
    M[0].ns[0].nsattr = 1;
    c = up_one(NV0, 0, 3);
    CHECK(c != NULL && nreg == 1 && reg[0]->wprot == 1, "the disk write-protected, from NSATTR");
    if (c == NULL || nreg == 0) return;
    CHECK(request(reg[0], 1, 1, 1, 0) == -3 && M[0].writes == 0, "a write refused as write-protected, none sent");
    M[0].ns[0].nsattr = 0;
    M[0].ns[0].wps = 1;
    reg[0]->wprot = 0;
    c->core->Ns[0].wprot = 0;
    CHECK(request(reg[0], 1, 1, 1, 0) == -3 && reg[0]->wprot == 1,
          "the status Namespace is Write Protected: a write-protect error, the disk write-protected");
}

static void c_limits(void)
{
    u32 n = 0, i;
    fresh("the limit of two controllers");
    CHECK(up_one(NV0, 0, 1) != NULL, "the first");
    CHECK(up_one(NV1, 1, 2) != NULL, "the second");
    nvm_add_ns(&M[2], 1, 9);
    nvme_new(NV2, 2);
    rdcu_nv_side->placed(NV2, 3, PORT, 0xA8041234UL);
    run_ms(50);
    for (i = 0; i < RDCU_NV_MAXCTL; i++) n += rdcu_nvc[i].state == RDCU_NV_LIVE;
    CHECK(n == 2 && slot_of(NV2) == NULL && said("past the limit of 2 controllers: left"), "the third left, logged");
    CHECK(M[2].last_wr_cc == 0, "nothing written to the third");
    fresh("the limit of four namespaces");
    for (i = 1; i <= 6; i++) nvm_add_ns(&M[0], i, 9);
    M[0].vs = 0x00010000;               /* NVMe 1.0: NSID 1 to NN */
    up_one(NV0, 0, 1);
    CHECK(nreg == 4, "four disks of six namespaces");
}

static void c_pool(void)
{
    struct rdcu_nvc *c;
    fresh("a pool too full");
    pool_left = 0x6000 + 0x8000;
    c = up_one(NV0, 0, 1);
    CHECK(c == NULL || c->state != RDCU_NV_LIVE, "not served");
    CHECK(said("the pool too full") && dma_live == 0 && !rdcu_nv_shutdown(), "what it had given back, nothing kept");
    CHECK((get(fn_at(NV0), 4, 2) & 4) == 0, "Bus Master never turned on");
    {
        unsigned long loc, gen;
        int clean = 0;
        CHECK(rdcu_nv_side->stop(NV0, 1) && rdcu_nv_side->answer(&loc, &gen, &clean) && clean,
              "a stop asked of it: nothing of it started, clean");
    }
}

/* no heap for the controller's work stack: never started */
static void c_nostack(void)
{
    unsigned long loc, gen;
    int clean = 0;
    u32 i;
    fresh("no heap for a work stack");
    for (i = 0; i < RDCU_NV_MAXCTL; i++) rdcu_nvc[i].ctx = 0;
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    heap_none = RDCU_NV_STACK_BYTES;
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(5);
    heap_none = 0;
    CHECK(said("no heap for its work stack") && M[0].last_wr_cc == 0, "not served, not written");
    CHECK(rdcu_nv_side->stop(NV0, 1) && rdcu_nv_side->answer(&loc, &gen, &clean) && clean, "a stop asked of it clean");
}

static void c_register_fails(void)
{
    struct rdcu_nvc *c;
    u32 t;
    fresh("a disk the block layer refuses");
    nvm_add_ns(&M[0], 1, 9);
    nvm_add_ns(&M[0], 2, 9);
    fail_register = 1;
    c = up_one(NV0, 0, 1);
    for (t = 0; t < 3000 && slot_of(NV0) != NULL; t++) tick();
    CHECK(said("a disk not taken by the block layer: the controller stopped"), "logged");
    CHECK(slot_of(NV0) == NULL && nreg == 0, "every namespace of it taken away, the controller gone from its slot");
    CHECK(dma_live == 0 && !rdcu_nv_shutdown(), "stopped cleanly: its pages given back on the proof");
    CHECK(!(M[0].cc & 1) && (get(fn_at(NV0), 4, 2) & 6) == 2, "disabled, Bus Master off, Memory Space left on");
    (void)c;
}

static void c_stop(void)
{
    struct rdcu_nvc *c;
    u32 t, f0, now0;
    int done0;
    fresh("the stop before the connection managers'");
    nvm_add_ns(&M[0], 1, 9);
    M[0].shst_delay_ms = 40;            /* past one call's budget: the stop parks */
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    f0 = M[0].flushes;
    now0 = rdcu_ms();
    rdcu_nv_down(RDCU_TB_STOP);
    CHECK(request(reg[0], 0, 1, 0, 0) == -2 && !c->has_outcome && rdcu_ms() - now0 <= 10,
          "a request refused at once: admission closed");
    done0 = rdcu_nv_down_done();
    CHECK(!done0 && c->closed, "not done in a call of its first");
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(rdcu_nv_down_done() && c->has_outcome && c->outcome == RDCUNV_OUT_CLEAN, "every stop has its outcome: clean");
    CHECK(M[0].flushes == f0 + 1, "its namespace flushed");
    CHECK((M[0].last_wr_cc & 1) == 0 && (M[0].csts & 1) == 0, "disabled, CSTS.RDY 0");
    CHECK((get(fn_at(NV0), 4, 2) & 6) == 2 && dma_live == 0, "fenced, its pages given back");
    run_ms(5);
    CHECK(nreg == 0, "its disk out of the block layer");
    rdcu_nv_side->drop();
    CHECK(rdcu_nv_side->dropped(), "the hot plug's drop: nothing left");
}

static void c_stop_bound(void)
{
    struct rdcu_nvc *c;
    u32 t, t0;
    fresh("a stop past its bound");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    M[0].shst_delay_ms = 0xFFFFFFFFUL;
    M[0].dis_delay_ms = 100000;
    t0 = rdcu_ms();
    rdcu_nv_down(RDCU_TB_STOP);
    for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(rdcu_ms() - t0 <= 3100, "the outcome within the stop's bound");
    CHECK(c->has_outcome && c->outcome == RDCUNV_OUT_NOTCONF, "not confirmed");
    CHECK((M[0].last_wr_cc & 1) == 0 && (get(fn_at(NV0), 4, 2) & 4) == 0, "CC.EN still written 0, Bus Master off");
    CHECK(dma_live != 0 && rdcu_nv_shutdown() == 1, "no proof: its pages kept, the XMS block kept at the unload");
    /* a stack parked in its start when the stop comes: abandoned at the bound */
    fresh("a stop during a start");
    nvm_add_ns(&M[0], 1, 9);
    M[0].to = 40;                       /* 20 s */
    M[0].rdy_delay_ms = 15000;
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    put(fn_at(NV0), 4, 2, 0);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(200);
    c = slot_of(NV0);
    CHECK(c != NULL && c->state == RDCU_NV_STARTING && rdcu_ctx_parked(c->ctx), "its stack parked in the start");
    if (c == NULL) return;
    t0 = rdcu_ms();
    rdcu_nv_down(RDCU_TB_STOP);
    for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(rdcu_ms() - t0 >= 3000 && rdcu_ms() - t0 <= 3100, "answered at the bound");
    CHECK(c->abandoned && said("its stack abandoned"), "the stack abandoned");
    CHECK((M[0].last_wr_cc & 1) == 0 && (get(fn_at(NV0), 4, 2) & 4) == 0, "fenced directly: CC.EN 0, Bus Master off");
    CHECK(c->outcome == RDCUNV_OUT_NOTCONF && rdcu_nv_shutdown() == 1, "not confirmed, its pages kept");
    {
        u32 r0 = c->ctx != 0 ? 1 : 0, w0 = M[0].last_wr_cc;
        run_ms(20000);
        CHECK(r0 && rdcu_ctx_parked(c->ctx) && M[0].last_wr_cc == w0, "never resumed");
    }
}

/* a stop asked while a request's command is in flight: its share of the
   bound waited for, then the controller fenced as not confirmed */
static void c_inflight(void)
{
    struct rdcu_nvc *c;
    u32 t;
    fresh("a stop with a request in flight");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL || nreg == 0) return;
    M[0].lose_next = 1;
    rq_d = reg[0];
    rq_lba = 3;
    rq_cnt = 1;
    rq_write = 1;
    rq_flush = 0;
    rq_owed = 1;
    run_ms(100);
    CHECK(rq_owed && c->owner == RDCU_NV_OWN_REQ, "the write in flight owns the controller");
    rdcu_nv_down(RDCU_TB_STOP);
    for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(said("the request in flight not ended within half the stop's bound"), "its share of the bound waited for");
    CHECK(c->outcome == RDCUNV_OUT_NOTCONF && (get(fn_at(NV0), 4, 2) & 4) == 0, "not confirmed, fenced");
    for (t = 0; t < 20000 && rq_owed; t++) tick();
    CHECK(!rq_owed && rq_rc == BLK_WRITE_UNCERTAIN, "the write ended uncertain");
}

/* A restart's stop and Windows' start without an offer destroy the hot plug's
   handle; the one made after surveys the port again, the drive as the stop left it */
static void c_survey_after_stop(void)
{
    unsigned long locs[1] = { PORT }, ports[1] = { PORT };
    struct rdcu_nvc *c;
    u32 t;
    fresh("a survey of the port after a clean stop");
    port_new(PORT, 1, 1, 0);
    c = up_one(NV0, 0, 1);
    CHECK(c != NULL && c->state == RDCU_NV_LIVE, "served");
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_STOP);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(c->outcome == RDCUNV_OUT_CLEAN, "stopped clean");
    run_ms(5);
    rdcu_nv_side->drop();
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 1 && ports[0] == PORT,
          "its registers read, CC.EN 0: the port granted again");
}

/* The hot plug's handle destroyed after Windows: the pages kept for Windows' run
   are given back only where the controller reads disabled now, not on the DOS
   stop's reading from before Windows */
static void c_drop_after_windows(void)
{
    struct rdcu_nvc *c;
    u32 t, k;
    for (k = 0; k < 2; k++) {
        fresh(k ? "a handle destroyed after Windows, the controller left enabled"
                : "a handle destroyed after Windows, the controller left disabled");
        c = up_one(NV0, 0, 1);
        CHECK(c != NULL && c->state == RDCU_NV_LIVE, "served");
        if (c == NULL) return;
        rdcu_nv_down(RDCU_TB_HANDOVER);
        for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
        CHECK(c->outcome == RDCUNV_OUT_CLEAN && dma_live != 0, "stopped clean, its pages kept for Windows");
        run_ms(5);
        if (k) M[0].cc = M[0].csts = 1;
        rdcu_nv_side->drop();
        run_ms(20);
        if (k) CHECK(dma_live != 0 && rdcu_nv_shutdown() != 0, "its pages never handed out again");
        else CHECK(dma_live == 0 && !rdcu_nv_shutdown(), "its pages given back, the XMS block not held");
        M[0].cc = M[0].csts = 0;
    }
}

/* a start after Windows had the controller finds it enabled: another driver's, not written */
static void c_enabled_after_stop(void)
{
    struct rdcu_nvc *c;
    u32 t, k, w;
    for (w = 0; w < 2; w++) {
    fresh(w ? "left enabled by Windows 9x before the take-back" : "left enabled by Windows before its end");
    c = up_one(NV0, 0, 1);
    CHECK(c != NULL && c->state == RDCU_NV_LIVE, "served");
    if (c == NULL) return;
    rdcu_nv_down(w ? RDCU_TB_SUSPEND : RDCU_TB_HANDOVER);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    M[0].cc = M[0].csts = 1;
    put(fn_at(NV0), 4, 2, get(fn_at(NV0), 4, 2) | 4);   /* the other driver's Bus Master */
    k = get(fn_at(NV0), 4, 2);
    M[0].last_wr_cc = 0x5A5AUL;
    if (w) rdcu_nv_taken_back();
    rdcu_nv_up();
    for (t = 0; t < 500; t++) tick();
    CHECK(said("found enabled: left as found") && M[0].cc == 1 && M[0].last_wr_cc == 0x5A5AUL &&
          get(fn_at(NV0), 4, 2) == k, "nothing written to it");
    rdcu_nv_fence_now();
    CHECK((rdcu_nv_shutdown() != 0) == !w && M[0].last_wr_cc == 0x5A5AUL && get(fn_at(NV0), 4, 2) == k,
          "nor by the restart's fence or the unload; pages kept for Windows stay kept");
    M[0].cc = M[0].csts = 0;
    }
}

static void c_removal(void)
{
    struct rdcu_nvc *c;
    unsigned long loc, gen;
    int clean = -1;
    u32 t;
    fresh("a safe removal");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 4);
    if (c == NULL) return;
    rdcu_nv_side->stop(NV0, 3);
    CHECK(rdcu_nv_side->answer(&loc, &gen, &clean) && gen == 3 && clean == 0 && c->state == RDCU_NV_LIVE,
          "a stop of an older generation never driven here answered for it alone, not clean, the controller untouched");
    rdcu_nv_side->stop(NV0, 4);
    for (t = 0; t < 5000 && !rdcu_nv_side->answer(&loc, &gen, &clean); t++) tick();
    CHECK(loc == NV0 && gen == 4 && clean == 1, "clean: answered positive");
    run_ms(5);
    CHECK(nreg == 0 && slot_of(NV0) == NULL && dma_live == 0, "its disks gone, its slot and pages given back");
    fresh("a safe removal whose flush fails");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 4);
    if (c == NULL) return;
    M[0].fail_flush = 1;
    clean = -1;
    rdcu_nv_side->stop(NV0, 4);
    for (t = 0; t < 5000 && !rdcu_nv_side->answer(&loc, &gen, &clean); t++) tick();
    CHECK(clean == 0 && c->outcome == RDCUNV_OUT_NOTCONF, "not confirmed: never answered positive");
    fresh("a safe removal whose shutdown does not complete");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 4);
    if (c == NULL) return;
    M[0].shst_delay_ms = 0xFFFFFFFFUL;
    clean = -1;
    rdcu_nv_side->stop(NV0, 4);
    for (t = 0; t < 40000 && !rdcu_nv_side->answer(&loc, &gen, &clean); t++) tick();
    CHECK(clean == 0, "the shutdown not completed: not answered positive");
    fresh("a safe removal whose fence does not read back");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 4);
    if (c == NULL) return;
    fn_at(NV0)->stuck_bm = 1;
    clean = -1;
    rdcu_nv_side->stop(NV0, 4);
    for (t = 0; t < 5000 && !rdcu_nv_side->answer(&loc, &gen, &clean); t++) tick();
    CHECK(clean == 0 && c->outcome == RDCUNV_OUT_NOTFENCED, "Bus Master still on: not fenced, never answered safe");
    CHECK(rdcu_nv_shutdown() == 1, "its pages kept");
    run_ms(50);
    CHECK(c->state == RDCU_NV_DEAD, "its entry kept while Bus Master reads on");
    fn_at(NV0)->stuck_bm = 0;
    rdcu_nv_fence_now();
    CHECK((get(fn_at(NV0), 4, 2) & 4) == 0, "the restart's fence made to it");
    run_ms(5);
    CHECK(c->state == RDCU_NV_FREE, "its entry given back once fenced");
}

/* a stop asked while the system's stop has the controllers is never answered
   clean, and one marked after its clean outcome is not (design record 0059) */
static void c_stop_in_systems_stop(void)
{
    struct rdcu_nvc *c;
    unsigned long loc, gen;
    int clean, how;
    u32 t;
    for (how = 0; how < 2; how++) {
        fresh(how ? "a button's stop as a suspend takes the controllers" : "a button's stop as Windows' start takes the controllers");
        nvm_add_ns(&M[0], 1, 9);
        c = up_one(NV0, 0, 4);
        if (c == NULL) return;
        rdcu_nv_down(how ? RDCU_TB_SUSPEND : RDCU_TB_HANDOVER);
        clean = -1;
        CHECK(rdcu_nv_side->stop(NV0, 4) && rdcu_nv_side->answer(&loc, &gen, &clean) && gen == 4 && clean == 0,
              "refused at once, before the system's stop has ended");
        for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
        CHECK(!rdcu_nv_side->answer(&loc, &gen, &clean), "its clean end answers no request");
        clean = -1;
        CHECK(rdcu_nv_side->stop(NV0, 4) && rdcu_nv_side->answer(&loc, &gen, &clean) && clean == 0,
              "nor one asked after it");
    }
    fresh("a button's stop between Windows' end and the drive's start");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 4);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_HANDOVER);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    rdcu_nv_up();
    clean = -1;
    CHECK(c->up_wait && rdcu_nv_side->stop(NV0, 4) && rdcu_nv_side->answer(&loc, &gen, &clean) && clean == 0,
          "its start owed: refused");
    fresh("a drive marked between its clean stop and the answer");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 4);
    if (c == NULL) return;
    rdcu_nv_side->stop(NV0, 4);
    for (t = 0; t < 5000 && !c->has_outcome; t++) tick();
    CHECK(c->has_outcome && c->outcome == RDCUNV_OUT_CLEAN, "stopped clean");
    rdcu_nvb_unsafe(c);
    clean = -1;
    CHECK(rdcu_nv_side->answer(&loc, &gen, &clean) && clean == 0, "not answered clean");
}

static void c_gone(void)
{
    u32 most;
    struct rdcu_nvc *c;
    u32 w;
    fresh("a surprise removal");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 2);
    if (c == NULL) return;
    rdcu_nv_side->gone(NV0, 1);
    CHECK(c->state == RDCU_NV_LIVE, "a departure of another generation changes nothing");
    w = M[0].last_wr_cc;
    M[0].gone = 1;
    rdcu_nv_side->gone(NV0, 2);
    CHECK(c->gone && reg[0]->present == 0, "its disk not present at once");
    run_ms(5);
    CHECK(nreg == 0 && M[0].writes_after_gone == 0 && M[0].last_wr_cc == w, "taken out, nothing written to it");
    CHECK(rdcu_nv_shutdown() == 1, "all ones proves nothing: its pages kept");
    fresh("all ones on the request slot");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 2);
    if (c == NULL) return;
    M[0].gone = 1;
    CHECK(request(reg[0], 0, 1, 0, 0) == -2 && c->gone, "a departure, not a hang: not ready, the disk gone");
    CHECK(c->resets == 0, "no reset");
    fresh("all ones found by a write");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 2);
    if (c == NULL) return;
    M[0].gone = 1;
    CHECK(request(reg[0], 0, 1, 1, 0) == -2 && c->gone && said("a write in flight may not have reached the disk"),
          "the departure told with its write");
    fresh("another function at the place before the first start");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    put(fn_at(NV0), 0, 4, 0x12348086UL);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(200);
    CHECK(said("not the function placed: taken as gone") && nreg == 0 && get(fn_at(NV0), 4, 2) == 2 &&
          get(fn_at(NV0), 0x10, 4) == BARPA && M[0].last_wr_cc == 0, "nothing written to it");
    fresh("a list of namespaces read by a core that answers at once");
    {
        int i;
        for (i = 1; i <= 47; i++) {
            nvm_add_ns(&M[0], (u32)i, 9);
            M[0].ns[i - 1].ms = i == 47 ? 0 : 8;
        }
    }
    most = call_max;
    read_us = 100;
    call_long = 0;
    c = up_one(NV0, 0, 1);
    read_us = 0;
    CHECK(c != NULL && c->state == RDCU_NV_LIVE && c->nd == 1, "the last one served");
    CHECK(call_long <= BUDGET_US + 1500UL, "each call ended within its budget and one command");
    call_max = most;                    /* the stalls' own figure without the reads' */
}

static void c_generation(void)
{
    struct rdcu_nvc *c;
    u32 t;
    fresh("a placement again with a new generation");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_side->placed(NV0, 2, PORT, 0xA8041234UL);
    for (t = 0; t < 3000 && rdcu_nv_starting(); t++) tick();
    run_ms(5);
    c = slot_of(NV0);
    CHECK(c != NULL && c->gen == 2 && c->state == RDCU_NV_LIVE && nreg == 1, "the old one gone, the new one served");
}

static void c_hang(void)
{
    struct rdcu_nvc *c;
    struct blkdev *d;
    u32 writes;
    fresh("a command that hangs");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL || nreg == 0) return;
    d = reg[0];
    memset(M[0].ns[0].data + 5 * 512, 0x77, 512);
    M[0].lose_next = 1;
    CHECK(request(d, 5, 1, 0, 0) == 0 && rq_buf[0] == 0x77 && c->resets == 1, "a read: one reset, given once more");
    writes = M[0].writes;
    CHECK(request(d, 5, 1, 1, 0) != 0 && M[0].writes == writes, "after a reset: no write reaches the drive");
    CHECK(request(d, 0, 0, 1, 1) != 0, "and a flush answers an error");
    fresh("a write that hangs");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL || nreg == 0) return;
    d = reg[0];
    M[0].lose_next = 1;
    CHECK(request(d, 5, 1, 1, 0) == BLK_WRITE_UNCERTAIN && c->resets == 1, "a write in flight: uncertain");
    CHECK(c->state == RDCU_NV_LIVE && reg[0]->present, "the same disk after the reset");
    writes = M[0].writes;
    rq_buf[0] = 0x11;
    CHECK(request(d, 5, 1, 1, 0) != 0 && M[0].writes == writes, "DOS's own retry of it refused");
    CHECK(request(d, 5, 1, 0, 0) == 0, "read");
    fresh("a second hang within 60 s");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL || nreg == 0) return;
    d = reg[0];
    M[0].lose_next = 1;
    (void)request(d, 5, 1, 0, 0);
    M[0].lose_next = 1;
    CHECK(request(d, 5, 1, 0, 0) == -2 && c->resets == 1, "the second within 60 s: no reset, not ready");
    run_ms(5);
    CHECK(nreg == 0 && said("a second hang within 60 s"), "its disks taken away as removed");
    CHECK((M[0].last_wr_cc & 1) == 0, "the controller left disabled");
    fresh("a reset that finds another disk");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL || nreg == 0) return;
    d = reg[0];
    M[0].ns[0].nsze = 2048;
    M[0].lose_next = 1;
    CHECK(request(d, 5, 1, 0, 0) == -2, "the namespace's size differs after the reset: not ready");
    run_ms(5);
    CHECK(nreg == 0 && said("differs"), "its disks taken away");
}

static void c_switch(void)
{
    fresh("NVMe not asked for");
    rdcu_nv_init(1);
    CHECK(rdcu_nv_side != NULL && !rdcu_nv_starting() && rdcu_nv_down_done() && !rdcu_nv_shutdown(),
          "the survey's side still set, nothing to stop");
    rdcu_nv_init(0);
    CHECK(rdcu_nv_side != NULL, "on without it");
}

static void c_fence(void)
{
    struct rdcu_nvc *c;
    u32 k;
    fresh("the restart's fence");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_fence_now();
    CHECK((M[0].last_wr_cc & 1) == 0 && (get(fn_at(NV0), 4, 2) & 6) == 2, "CC.EN 0, Bus Master off, Memory Space left on");
    CHECK(c->closed, "admission closed");
    fresh("the restart's fence beside a controller that has ended");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    c->state = RDCU_NV_DEAD;            /* ended, the worker not yet run; its place taken anew */
    rdcu_nv_side->gone(NV0, 1);
    put(fn_at(NV0), 4, 2, 6);
    rdcu_nv_fence_now();
    CHECK(get(fn_at(NV0), 4, 2) == 6, "its departure told: the function there now not touched");
    c->gone = 0;
    rdcu_nv_side->placed(NV0, 2, PORT, 0xA8041234UL);
    rdcu_nv_fence_now();
    CHECK(get(fn_at(NV0), 4, 2) == 6, "a newer placement there: not touched");
    fresh("the restart's fence with another function at the place");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    put(fn_at(NV0), 0, 4, 0x12348086UL);
    k = M[0].last_wr_cc;
    rdcu_nv_fence_now();
    CHECK((get(fn_at(NV0), 4, 2) & 6) == 6 && M[0].last_wr_cc == k, "not touched");
    rdcu_nv_side->drop();
    CHECK((get(fn_at(NV0), 4, 2) & 6) == 6 && M[0].last_wr_cc == k && c->outcome == RDCUNV_OUT_NOTFENCED,
          "nor by the other direct fences");
    put(fn_at(NV0), 0, 4, 0xFFFFFFFFUL);
    run_ms(5);
    CHECK(c->state == RDCU_NV_DEAD, "its entry kept while the place does not read");
    put(fn_at(NV0), 0, 4, 0x12348086UL);
    run_ms(5);
    CHECK(c->state == RDCU_NV_FREE, "given back once another is seen there");
    fresh("INIT's rollback with a start not begun");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    put(fn_at(NV0), 4, 2, 6);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    c = slot_of(NV0);
    rdcu_nv_rollback();
    CHECK(c != NULL && c->state == RDCU_NV_DEAD && c->outcome == RDCUNV_OUT_CLEAN && get(fn_at(NV0), 4, 2) == 6,
          "ended, nothing written");
}

static void c_suspend(void)
{
    struct rdcu_nvc *c;
    u32 k, t, most;
    fresh("a suspend and the start after it");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL || nreg == 0) return;
    k = reg[0]->key;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    CHECK(c->state == RDCU_NV_STOPPED && c->outcome == RDCUNV_OUT_CLEAN && nreg == 0, "stopped clean, its disk out");
    tb_up_ended = 0;
    rdcu_nv_up();
    run_ms(200);
    CHECK(c->state == RDCU_NV_PLACED && c->starts == 1, "its start waits while the connection managers resume");
    tb_up_ended = 1;
    for (t = 0; t < 3000 && c->state != RDCU_NV_LIVE; t++) tick();
    run_ms(5);
    CHECK(c->state == RDCU_NV_LIVE && nreg == 1 && reg[0]->key == k, "started again, its disk found by identity");
    for (k = 0; k < 2; k++) {
        u32 cmd, cc;
        rdcu_nv_down(RDCU_TB_SUSPEND);
        for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
        run_ms(5);
        if (k == 0) put(fn_at(NV0), 0, 4, 0x5A5A1234UL);        /* another function at the location */
        else put(fn_at(NV0), 0x10, 4, BARPA + 0x200000UL);      /* its BAR0 moved */
        cmd = get(fn_at(NV0), 4, 2);
        cc = M[0].last_wr_cc;
        mark = loglen;
        rdcu_nv_up();
        run_ms(50);
        CHECK(slot_of(NV0) == NULL && said("not the function placed, or its BAR0 moved") &&
              get(fn_at(NV0), 4, 2) == cmd && M[0].last_wr_cc == cc,
              k == 0 ? "another function after the suspend: taken as gone, nothing written"
                     : "its BAR0 moved after the suspend: taken as gone, nothing written");
        if (k == 0) {
            put(fn_at(NV0), 0, 4, 0xA8041234UL);
            c = up_one(NV0, 0, 2);
            if (c == NULL) return;
        }
    }
    fresh("a start after a suspend whose stop was not confirmed");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    M[0].shst_delay_ms = 0xFFFFFFFFUL;
    M[0].dis_delay_ms = 0xFFFFFFFUL;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    CHECK(c->outcome == RDCUNV_OUT_NOTCONF && c->kept, "not confirmed, its pages kept");
    tb_up_ended = 0;
    rdcu_nv_up();
    run_ms(5);
    {
        unsigned long l, g;
        int clean = -1;
        rdcu_nv_side->stop(NV0, 1);
        for (t = 0; t < 100 && !rdcu_nv_side->answer(&l, &g, &clean); t++) tick();
        CHECK(clean == 0, "a stop asked before its start: never answered clean");
    }
    tb_up_ended = 1;
    fresh("a start after a suspend of one left enabled");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    M[0].cc |= 1;
    M[0].csts |= 1;
    put(fn_at(NV0), 4, 2, get(fn_at(NV0), 4, 2) | 4);
    bm_en = bm_dis = 0;
    rdcu_nv_up();
    for (t = 0; t < 3000 && c->state != RDCU_NV_LIVE; t++) tick();
    CHECK(c->state == RDCU_NV_LIVE && bm_en == 0 && bm_dis == 0, "disabled with Bus Master off, turned on after");
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    k = get(fn_at(NV0), 8, 4);
    put(fn_at(NV0), 8, 4, 0xFFFFFFFFUL);
    rdcu_nv_up();
    run_ms(5);
    put(fn_at(NV0), 8, 4, k);
    for (t = 0; t < 3000 && c->state != RDCU_NV_LIVE; t++) tick();
    CHECK(c->state == RDCU_NV_LIVE, "not readable for a moment after the suspend: waited for");
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    put(fn_at(NV0), 8, 4, 0xFFFFFFFFUL);
    rdcu_nv_up();
    run_ms(1500);
    CHECK(said("its configuration space does not read: not served") && !c->gone, "not readable for a second: left, not gone");
    fresh("a start after a suspend with Bus Master stuck on");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    k = M[0].last_wr_cc;
    fn_at(NV0)->stuck_bm = 1;
    rdcu_nv_up();
    run_ms(50);
    CHECK(said("its command register does not read as written") && M[0].last_wr_cc == k, "no register of it written");
    {
        unsigned long l, g;
        int clean = -1;
        rdcu_nv_side->stop(NV0, 1);
        for (t = 0; t < 100 && !rdcu_nv_side->answer(&l, &g, &clean); t++) tick();
        CHECK(clean == 0, "a stop asked of it after: never answered clean");
    }
    fresh("a read that fails after the reset it met");
    nvm_add_ns(&M[0], 1, 9);
    M[0].ns[0].nsze = 2 * NVM_DISK_SECTORS;     /* past the medium: LBA out of range */
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    M[0].lose_next = 1;
    CHECK(request(reg[0], NVM_DISK_SECTORS, 1, 0, 0) == -2 && c->resets == 1, "given once more, then no retry asked");
    CHECK(request(reg[0], NVM_DISK_SECTORS, 1, 0, 0) == -1, "one with no reset: an error the block layer may retry");
    fresh("a place not readable for longer than a write waits");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    k = get(fn_at(NV0), 8, 4);
    put(fn_at(NV0), 8, 4, 0xFFFFFFFFUL);
    most = M[0].io_cmds;
    CHECK(request(reg[0], 0, 1, 1, 0) == -2 && c->gone && M[0].io_cmds == most, "taken as gone, no doorbell written");
    CHECK((get(fn_at(NV0), 4, 2) & 4) != 0, "nothing written while it does not read");
    put(fn_at(NV0), 8, 4, k);
    run_ms(5);
    CHECK((get(fn_at(NV0), 4, 2) & 4) == 0, "fenced once it reads again as the one placed");
    fresh("a place not readable for a moment at the first start");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    k = get(fn_at(NV0), 0x10, 4);
    put(fn_at(NV0), 0x10, 4, 0xFFFFFFFFUL);
    CHECK(rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL) == 0, "its BAR0 not readable at the placement: to be given again");
    put(fn_at(NV0), 0x10, 4, k);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    k = get(fn_at(NV0), 8, 4);
    put(fn_at(NV0), 8, 4, 0xFFFFFFFFUL);
    run_ms(5);
    rdcu_nv_side->unnamed(0, PORT);
    put(fn_at(NV0), 8, 4, k);
    run_ms(100);
    CHECK(slot_of(NV0) != NULL && slot_of(NV0)->state == RDCU_NV_PLACED && get(fn_at(NV0), 4, 2) == 2,
          "its port's name taken back in the wait: nothing written");
    rdcu_nv_side->named(0, PORT);
    run_ms(2000);
    CHECK(slot_of(NV0) != NULL && slot_of(NV0)->state == RDCU_NV_LIVE, "waited for, then started");
    fresh("a rollback in a first start before the core is attached");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    call_us = 0;
    slow_zero = 1;
    rdcu_nv_run();
    slow_zero = 0;
    c = slot_of(NV0);
    CHECK(c != NULL && c->state == RDCU_NV_STARTING && c->core != NULL && c->core->svc == NULL, "parked with no services yet");
    rdcu_nv_rollback();
    CHECK(c != NULL && c->state == RDCU_NV_DEAD && !(get(fn_at(NV0), 4, 2) & 4), "fenced by its command register");
    fresh("a name taken back while the controller starts");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    M[0].rdy_delay_ms = 100;
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(20);
    rdcu_nv_side->unnamed(0, PORT);
    run_ms(3000);
    CHECK(nreg == 0 && slot_of(NV0) != NULL && slot_of(NV0)->state == RDCU_NV_STARTING, "no disk of it made");
    rdcu_nv_side->named(0, PORT);
    run_ms(50);
    CHECK(nreg == 1 && slot_of(NV0)->state == RDCU_NV_LIVE, "made once the port is named again");
    fresh("a name taken back while it starts and not given back");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    M[0].rdy_delay_ms = 100;
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(20);
    rdcu_nv_side->unnamed(0, PORT);
    run_ms(31000);
    CHECK(slot_of(NV0) == NULL && nreg == 0 && said("not named again within 30 s") && !(M[0].last_wr_cc & 1) &&
          !(get(fn_at(NV0), 4, 2) & 4), "left disabled, its entry given back");
    fresh("a removal's flushes shortened by the system's stop");
    nvm_add_ns(&M[0], 1, 9);
    nvm_add_ns(&M[0], 2, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    M[0].lose_next = 1;
    rdcu_nv_side->stop(NV0, 1);
    run_ms(10);
    rdcu_nv_down(RDCU_TB_STOP);
    now_us += 1600000;                  /* past half of the new bound, the first flush still out */
    k = M[0].flushes;
    for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(M[0].flushes == k && c->outcome == RDCUNV_OUT_NOTCONF && !c->abandoned, "no second flush begun");
    fresh("a removal's shutdown shortened by the system's stop");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    M[0].shst_delay_ms = 0xFFFFFFFFUL;
    M[0].dis_delay_ms = 100;
    rdcu_nv_side->stop(NV0, 1);
    run_ms(100);
    rdcu_nv_down(RDCU_TB_STOP);
    k = now_us / 1000;
    for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(now_us / 1000 - k < 3000 && !c->abandoned && !c->kept && c->outcome == RDCUNV_OUT_NOTCONF,
          "its shares taken anew: disabled in its own wait, its pages given back");
    fresh("the same, in the millisecond the disable begins");
    nvm_add_ns(&M[0], 1, 9);
    M[0].to = 20;
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    M[0].dis_delay_ms = 0xFFFFFFFUL;
    rdcu_nv_side->stop(NV0, 1);
    for (t = 0; t < 2000 && (M[0].last_wr_cc & 1); t++) tick();
    c->core->StopT0 = now_us / 1000;    /* the same time the shorter bound is given at */
    rdcu_nv_down(RDCU_TB_STOP);
    k = now_us / 1000;
    for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(now_us / 1000 - k < 1000 && !c->abandoned, "its share of the new bound");
    fresh("a command's bound passed while its doorbell waits");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    k = get(fn_at(NV0), 8, 4);
    put(fn_at(NV0), 8, 4, 0xFFFFFFFFUL);
    c->core->HasDeadline = 1;
    c->core->DeadlineMs = now_us / 1000 + 20;
    rq_d = reg[0];
    rq_lba = 3;
    rq_cnt = 1;
    rq_write = 1;
    rq_flush = 0;
    rq_owed = 1;
    most = M[0].io_cmds;
    run_ms(3);
    now_us += 50000;
    put(fn_at(NV0), 8, 4, k);
    run_ms(20);
    CHECK(M[0].io_cmds == most && !c->gone, "not submitted");
    fresh("a removal's disable shortened by the system's stop");
    nvm_add_ns(&M[0], 1, 9);
    M[0].to = 20;                       /* 10 s */
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    M[0].dis_delay_ms = 0xFFFFFFFUL;
    rdcu_nv_side->stop(NV0, 1);
    run_ms(500);
    rdcu_nv_down(RDCU_TB_STOP);
    k = now_us / 1000;
    for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(now_us / 1000 - k >= 740 && now_us / 1000 - k < 1000 && !c->abandoned && c->outcome == RDCUNV_OUT_NOTCONF,
          "its share of the new bound, from then");
    fresh("a name taken back while it starts, its BAR0 moved meanwhile");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    M[0].rdy_delay_ms = 100;
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(20);
    rdcu_nv_side->unnamed(0, PORT);
    run_ms(500);
    put(fn_at(NV0), 0x10, 4, BARPA + 0x100000UL);
    rdcu_nv_side->named(0, PORT);
    run_ms(50);
    CHECK(nreg == 0 && said("no longer the function placed"), "no disk of it made");
    fresh("a name taken back while it starts, its place not readable for a moment");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    M[0].rdy_delay_ms = 100;
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(20);
    rdcu_nv_side->unnamed(0, PORT);
    run_ms(500);
    k = get(fn_at(NV0), 8, 4);
    put(fn_at(NV0), 8, 4, 0xFFFFFFFFUL);
    rdcu_nv_side->named(0, PORT);
    run_ms(20);
    put(fn_at(NV0), 8, 4, k);
    run_ms(50);
    CHECK(nreg == 1, "waited for, its disk made");
    fresh("a name taken back in the wait for the function");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    M[0].rdy_delay_ms = 100;
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(20);
    rdcu_nv_side->unnamed(0, PORT);
    run_ms(500);
    k = get(fn_at(NV0), 8, 4);
    put(fn_at(NV0), 8, 4, 0xFFFFFFFFUL);
    rdcu_nv_side->named(0, PORT);
    run_ms(20);
    rdcu_nv_side->unnamed(0, PORT);
    put(fn_at(NV0), 8, 4, k);
    run_ms(500);
    CHECK(nreg == 0, "no disk made while it is not named");
    c = slot_of(NV0);
    if (c == NULL) return;
    rdcu_nv_side->named(0, PORT);
    run_ms(50);
    CHECK(nreg == 1, "made once it is again");
    c->closed = 1;
    CHECK(request(reg[0], 0, 0, 0, 1) == -1, "a flush while a stop holds it: an error, not a disk not there");
    fresh("the system's stop's first call as a start's disable ends");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    M[0].cc |= 1;
    M[0].csts |= 1;
    M[0].dis_delay_ms = 300;
    rdcu_nv_up();
    run_ms(20);
    CHECK(c->state == RDCU_NV_STARTING, "parked in it");
    now_us += 400000;                   /* the disable ended when the call comes */
    en_wr = 0;
    rdcu_nv_close();
    rdcu_nv_run();
    CHECK(en_wr == 0, "no enable made");
    rdcu_nv_down(RDCU_TB_STOP);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(c->state == RDCU_NV_STOPPED && !(get(fn_at(NV0), 4, 2) & 4), "stopped");
    fresh("the system's stop's first call as a start's enable ends");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    M[0].rdy_delay_ms = 300;
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(20);
    c = slot_of(NV0);
    if (c == NULL) return;
    now_us += 400000;
    rdcu_nv_close();
    rdcu_nv_run();
    CHECK(c->state == RDCU_NV_STARTING && M[0].admin_cmds == 0, "no command given it");
    rdcu_nv_down(RDCU_TB_STOP);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(c->state == RDCU_NV_STOPPED && c->outcome == RDCUNV_OUT_CLEAN && M[0].admin_cmds == 0, "shut down, clean");
    fresh("one placed while the connection managers resume");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    rdcu_nv_down(RDCU_TB_SUSPEND);
    tb_up_ended = 0;
    rdcu_nv_up();
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(100);
    CHECK(slot_of(NV0) != NULL && slot_of(NV0)->state == RDCU_NV_PLACED && get(fn_at(NV0), 4, 2) == 2, "waits, nothing written");
    tb_up_ended = 1;
    run_ms(100);
    CHECK(slot_of(NV0)->state == RDCU_NV_LIVE, "started once they have");
    fresh("a safe removal asked in a stop whose flush hangs");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    M[0].lose_next = 1;
    rdcu_nv_down(RDCU_TB_STOP);
    run_ms(5);
    rdcu_nv_side->stop(NV0, 1);
    k = now_us / 1000;
    for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(now_us / 1000 - k < 2500 && !c->abandoned && c->outcome == RDCUNV_OUT_NOTCONF, "the stop's own bound kept");
    fresh("a stop asked while a resumed start waits for its place to read");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    k = get(fn_at(NV0), 8, 4);
    put(fn_at(NV0), 8, 4, 0xFFFFFFFFUL);
    rdcu_nv_up();
    run_ms(10);
    CHECK(c->state == RDCU_NV_STARTING, "parked in it");
    put(fn_at(NV0), 8, 4, k);
    put(fn_at(NV0), 0x42, 2, 0x0081);
    rdcu_nv_close();
    now_us += 5000;
    rdcu_nv_run();
    CHECK(c->state == RDCU_NV_PLACED && !(get(fn_at(NV0), 4, 2) & 4) && (get(fn_at(NV0), 0x42, 2) & 1), "nothing written");
    rdcu_nv_down(RDCU_TB_STOP);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(c->state == RDCU_NV_STOPPED && c->outcome == RDCUNV_OUT_CLEAN, "stopped as it was");
    fresh("the system's stop's first call as a reset's disable ends");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    M[0].lose_next = 1;
    M[0].dis_delay_ms = 300;
    rq_d = reg[0];
    rq_lba = 3;
    rq_cnt = 1;
    rq_write = 0;
    rq_flush = 0;
    rq_owed = 1;
    for (t = 0; t < 15000 && c->resets == 0; t++) tick();
    run_ms(10);
    now_us += 400000;
    en_wr = 0;
    rdcu_nv_close();
    rdcu_nv_run();
    rdcu_nv_down(RDCU_TB_STOP);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(c->resets == 1 && en_wr == 0 && c->state == RDCU_NV_STOPPED && !(get(fn_at(NV0), 4, 2) & 4) && !c->abandoned,
          "no enable made, stopped");
    fresh("the enable's own wait met by a stop");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    hide_at_aqa = 1;                    /* its place not readable from the last write before the enable */
    rdcu_nv_up();
    run_ms(10);
    en_wr = 0;
    CHECK(c->state == RDCU_NV_STARTING && hide_at_aqa == 2, "parked in it");
    hide_at_aqa = 0;
    rdcu_nv_close();
    rdcu_nv_run();
    CHECK(en_wr == 0, "the enable withheld");
    rdcu_nv_down(RDCU_TB_STOP);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(c->state == RDCU_NV_STOPPED && !c->gone && !(get(fn_at(NV0), 4, 2) & 4), "stopped");
    fresh("a stop asked while a start waits for the disable");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    {
        unsigned long l[1] = { PORT }, p[1] = { PORT };
        (void)rdcu_nv_side->survey(l, 1, p, 1, 1);
    }
    nvme_new(NV0, 0);
    M[0].cc = M[0].csts = 1;
    M[0].dis_delay_ms = 200;
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(50);
    c = slot_of(NV0);
    if (c == NULL) return;
    CHECK(c->state == RDCU_NV_STARTING, "parked in it");
    en_wr = 0;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(c->state == RDCU_NV_STOPPED && !c->abandoned && en_wr == 0 && !(get(fn_at(NV0), 4, 2) & 4),
          "stopped with no enable made first");
    fresh("departures in a start");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    for (k = 1; k <= 3; k++) {
        M[0].gone = 0;
        M[0].rdy_delay_ms = 1000;
        rdcu_nv_side->placed(NV0, k, PORT, 0xA8041234UL);
        run_ms(50);
        M[0].gone = 1;
        rdcu_nv_side->gone(NV0, k);
        run_ms(20);
        M[0].en_pending = M[0].dis_pending = M[0].shn_pending = 0;
        M[0].cc = M[0].csts = 0;        /* plugged in again: its power cycled */
        put(fn_at(NV0), 4, 2, 2);
    }
    M[0].gone = 0;
    M[0].rdy_delay_ms = 0;
    rdcu_nv_side->placed(NV0, 4, PORT, 0xA8041234UL);
    run_ms(100);
    CHECK(slot_of(NV0) != NULL && slot_of(NV0)->state == RDCU_NV_LIVE && nreg == 1, "each stack run to its end: the next one starts");
    fresh("a flush the controller is lost in");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    M[0].gone = 1;
    CHECK(request(reg[0], 0, 0, 0, 1) == -1, "an error, not a disk that was not there");
    fresh("a name taken back while it starts, then a stop");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    M[0].rdy_delay_ms = 100;
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(20);
    rdcu_nv_side->unnamed(0, PORT);
    run_ms(500);
    c = slot_of(NV0);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_STOP);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(c->state == RDCU_NV_STOPPED && c->outcome == RDCUNV_OUT_CLEAN && !(get(fn_at(NV0), 4, 2) & 4), "stopped clean");
    fresh("a controller refused whose fence does not read back");
    nvm_add_ns(&M[0], 1, 9);
    M[0].mpsmin = 1;
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    bm_at_read = 1;                     /* Bus Master comes on, and stays, as its registers are read */
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(50);
    {
        unsigned long l, g;
        int clean = -1;
        rdcu_nv_side->stop(NV0, 1);
        for (t = 0; t < 100 && !rdcu_nv_side->answer(&l, &g, &clean); t++) tick();
        CHECK(said("a controller this driver does not serve") && clean == 0, "never answered clean");
    }
    fresh("a clean suspend, a start, then lost in a reset");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    rdcu_nv_up();
    for (t = 0; t < 3000 && c->state != RDCU_NV_LIVE; t++) tick();
    run_ms(5);
    M[0].lose_next = 1;
    M[0].rdy_delay_ms = 100000;
    rq_d = reg[0];
    rq_lba = 3;
    rq_cnt = 1;
    rq_write = 1;
    rq_flush = 0;
    rq_owed = 1;
    for (t = 0; t < 15000 && c->resets == 0; t++) tick();
    run_ms(20);
    mark = loglen;
    M[0].gone = 1;
    run_ms(50);
    CHECK(c->resets == 1 && !rq_owed && c->gone && said("a write in flight may not have reached the disk"),
          "the departure in the reset told with its write");
    {
        unsigned long l, g;
        int clean = -1;
        rdcu_nv_side->stop(NV0, 1);
        for (t = 0; t < 100 && !rdcu_nv_side->answer(&l, &g, &clean); t++) tick();
        CHECK(clean == 0, "the suspend's clean end not answered for it");
    }
    fresh("no namespace served with a stop asked meanwhile");
    nvm_add_ns(&M[0], 1, 9);
    M[0].ns[0].ms = 8;
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    M[0].rdy_delay_ms = 100;
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(20);
    c = slot_of(NV0);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    k = c->stop_t0;
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(c->stop_t0 == k && c->how == RDCU_TB_SUSPEND && c->state == RDCU_NV_STOPPED, "its own bound and kind kept");
    fresh("a controller the attach refuses");
    nvm_add_ns(&M[0], 1, 9);
    M[0].mpsmin = 1;
    c = up_one(NV0, 0, 1);
    CHECK(said("a controller this driver does not serve") && M[0].last_wr_cc == 0 && rdcu_nv_shutdown() == 0 &&
          !(get(fn_at(NV0), 4, 2) & 4), "no register written, its pages given back");
    fresh("BAR0 moved between the placement and the first start");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    put(fn_at(NV0), 0x10, 4, BARPA + 0x100000UL);
    run_ms(200);
    CHECK(said("not the function placed: taken as gone") && get(fn_at(NV0), 4, 2) == 2, "nothing written to it");
    fresh("another function at the place found by a request");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    put(fn_at(NV0), 0, 4, 0x12348086UL);
    k = M[0].io_cmds;
    CHECK(request(reg[0], 0, 1, 1, 0) == -2 && c->gone && M[0].io_cmds == k, "no doorbell written, the disk gone");
    for (k = 0; k < 6; k++) {
        /* the other's first turn in a call the first one spends, and in one it begins */
        fresh("two controllers in one call's budget");
        nvm_add_ns(&M[1], 1, 9);
        for (t = 1; t <= 47; t++) {
            nvm_add_ns(&M[0], t, 9);
            M[0].ns[t - 1].ms = t == 47 ? 0 : 8;
        }
        port_new(PORT, 0, 0, 0);
        nvme_new(NV0, 0);
        nvme_new(NV1, 1);
        most = call_max;
        rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
        read_us = 100;
        run_ms(1 + k);
        late_wr = 0;
        rdcu_nv_side->placed(NV1, 1, PORT, 0xA8041234UL);
        run_ms(400);
        read_us = 0;
        call_max = most;
        CHECK(late_wr == 0 && slot_of(NV0) != NULL && slot_of(NV0)->state == RDCU_NV_LIVE && slot_of(NV1) != NULL &&
              slot_of(NV1)->state == RDCU_NV_LIVE, "both started, no turn begun with the budget spent");
    }
    fresh("a wide doorbell stride");
    nvm_add_ns(&M[0], 1, 9);
    M[0].dstrd = 13;
    M[0].barlen = 0x40000;
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0)->bar0size = 0x40000;
    map_most = 0;
    c = up_one(NV0, 0, 1);
    CHECK(c != NULL && c->state == RDCU_NV_LIVE && map_most == 0x1000UL + 3 * 0x8000UL + 4, "mapped to its last doorbell");
    fresh("a suspend and its tunnel gone");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 3);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    k = get(fn_at(NV0), 4, 2);
    mark = loglen;
    rdcu_nv_side->unnamed(0, 0xFFFFFFFFUL);
    rdcu_nv_up();
    run_ms(50);
    CHECK(slot_of(NV0) == NULL && said("its port no longer a tunnel's") && get(fn_at(NV0), 4, 2) == k,
          "its tunnel gone during the suspend: taken as gone, nothing written");
}

static void c_occupied(void)
{
    unsigned long ports[1] = { PORT }, locs[1] = { PORT };
    u8 was[0x60];
    u32 t;
    fresh("a placement behind a port found occupied");
    port_new(PORT, 1, 1, 1);
    nvme_new(0x0108UL, 1);              /* an NVMe the survey judges */
    M[1].cc = 0;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 1, "granted: its NVMe may be taken");
    bios_pci[0] = 0;
    nvm_add_ns(&M[0], 1, 9);
    nvme_new(NV0, 0);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(50);
    CHECK(slot_of(NV0) == NULL && said("behind a port occupied at the start"), "judged as at the start: left");
    bios_pci[0] = 0x00FA + 1;
    n08 = 77;                           /* the shell's INIT area given to a program, the BIOS's count changed */
    n08_ok = 0;
    bda_n = 5;
    M[0].cc = 1;
    M[0].csts = 1;
    put(fn_at(NV0), 4, 2, 0x0004);
    memcpy(was, fn_at(NV0)->c, sizeof(was));
    rdcu_nv_side->placed(NV0, 2, PORT, 0xA8041234UL);
    run_ms(50);
    CHECK(said("found enabled behind a port occupied") && M[0].last_wr_cc == 0, "found enabled: left, CC not written");
    CHECK(memcmp(was, fn_at(NV0)->c, sizeof(was)) == 0, "its configuration space as it was");
    rdcu_nv_side->drop();
    run_ms(5);
    mark = loglen;
    rdcu_nv_side->placed(NV0, 3, PORT, 0xA8041234UL);
    run_ms(50);
    CHECK(said("found enabled behind a port occupied") && M[0].last_wr_cc == 0,
          "never started here: judged so after the hot plug's handle is made anew too");
    M[0].cc = M[0].csts = 0;
    rdcu_nv_side->placed(NV0, 4, PORT, 0xA8041234UL);
    for (t = 0; t < 3000 && rdcu_nv_starting(); t++) tick();
    CHECK(slot_of(NV0) != NULL && slot_of(NV0)->state == RDCU_NV_LIVE, "found disabled: started");
    rdcu_nv_side->drop();
    run_ms(5);
    M[0].cc = M[0].csts = 1;
    put(fn_at(NV0), 0, 4, 0xA8051234UL);
    rdcu_nv_side->placed(NV0, 6, PORT, 0xA8051234UL);
    run_ms(50);
    CHECK(slot_of(NV0) == NULL && M[0].last_wr_cc != 1, "another controller on the port: judged so still");
    put(fn_at(NV0), 0, 4, 0xA8041234UL);
    M[0].cc = M[0].csts = 0;
    rdcu_nv_side->placed(NV0, 5, PORT, 0xA8041234UL);
    for (t = 0; t < 3000 && rdcu_nv_starting(); t++) tick();
    CHECK(slot_of(NV0) != NULL && slot_of(NV0)->state == RDCU_NV_LIVE,
          "after the hot plug's handle is made anew (Windows' exit): started afresh");
}


/* question 1116 (b) and 1318: served only behind a tunnel's port */
static void c_tunnel(void)
{
    unsigned long locs[4], ports[2];
    struct rdcu_nvc *c;
    u32 t;
    fresh("behind a tunnel only");
    nv_reset_named();
    port_new(PORT, 1, 1, 0);
    put(fn_at(PORT), 0x18, 4, 0);
    port_new(0x0010UL, 2, 4, 0);        /* a switch's upstream port, the host interface below it */
    port_new(0x0208UL, 4, 4, 0);
    put(fn_at(0x0208UL), 0x18, 4, 0);
    hosts[0] = 0x0210UL;
    fn_new(0x0210UL, 0x15EB8086UL, 0x0C0340UL, 0);     /* the host interface, its switch's vendor */
    locs[0] = PORT;
    locs[1] = 0x0010UL;
    locs[2] = 0x0208UL;
    ports[0] = PORT;
    ports[1] = 0x0208UL;
    CHECK(rdcu_nv_side->survey(locs, 3, ports, 2, 1) == 2, "both granted");
    nvm_add_ns(&M[0], 1, 9);
    nvme_new(NV0, 0);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(20);
    CHECK(slot_of(NV0) == NULL && said("not a Thunderbolt or USB4 tunnel's: left") && M[0].last_wr_cc == 0,
          "a generic hot plug port's NVMe left as a directly attached one, nothing written");
    mark = loglen;
    rdcu_nv_side->placed(NV0, 2, 0x0208UL, 0xA8041234UL);
    for (t = 0; t < 3000 && rdcu_nv_starting(); t++) tick();
    c = slot_of(NV0);
    CHECK(c == NULL && said("not a Thunderbolt or USB4 tunnel's: left"),
          "under the host interface's hierarchy, named by no connection manager: left");
    fresh("a port a connection manager named");
    port_new(PORT, 0, 0, 0);
    CHECK(up_one(NV0, 0, 1) != NULL && slot_of(NV0)->state == RDCU_NV_LIVE, "named by an action: served");
}

/* the survey whatever the switches; without /NVME no controller is admitted */
static void c_noadmit(void)
{
    unsigned long locs[1] = { PORT }, ports[1] = { PORT };
    fresh("no /NVME, with the survey");
    rdcu_nv_init(1);
    rdcu_nv_side->named(0, PORT);
    port_new(PORT, 1, 1, 1);
    nvme_new(NV0, 0);
    M[0].cc = 1;
    CHECK(rdcu_nv_side != NULL && rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0,
          "an enabled NVMe's port kept out of the grant without /NVME too");
    M[0].cc = 0;
    nvm_add_ns(&M[0], 1, 9);
    {
        u32 cmd = get(fn_at(NV0), 4, 2);
        ports[0] = PORT;
        CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 1,
              "one that may be taken: its port granted as ever without /NVME");
        CHECK(get(fn_at(NV0), 4, 2) == cmd && M[0].last_wr_cc == 0, "nothing of it written");
    }
    CHECK(rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL) == 2, "a placement answered as left");
    run_ms(20);
    CHECK(slot_of(NV0) == NULL && said("left alone (no /NVME") && M[0].last_wr_cc == 0, "not admitted");
    /* a /PCIHP slot with a card and no bus number yet, and no NVMe: as before there was NVMe */
    memset(F, 0, sizeof(F));
    port_new(PORT, 0, 0, 1);
    put(fn_at(PORT), 0x18, 4, 0);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 1 && !rdcu_nv_side->cm_off(0x0210UL),
          "without /NVME such a slot is granted");
    hosts[0] = 0x0210UL;
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 0) == 1 && !rdcu_nv_side->cm_off(0x0210UL),
          "and so is every port where more are listed than are read");
}

static void c_evidence(void)
{
    unsigned long locs[1] = { PORT }, ports[1] = { PORT };
    struct fn *b;
    fresh("the BIOS's count and the path's forwarding");
    port_new(PORT, 1, 1, 1);
    nvme_new(NV0, 0);
    n08_ok = 0;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0 && said("08h not read"), "a failed 08h: kept out");
    n08_ok = 1;
    n08 = 9;
    bda_n = 9;
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0, "nine disks agreeing, past the eight read: kept out");
    n08 = bda_n = 1;
    /* a bridge between the port and the endpoint */
    memset(F, 0, sizeof(F));
    port_new(PORT, 1, 2, 1);
    b = port_new(NV0, 2, 2, 1);
    nvme_new(0x0200UL, 0);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 1, "every bridge forwarding its BAR: granted");
    put(b, 4, 2, 0);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0 && said("does not forward its BAR"),
          "a bridge on the path with Memory Space off: unknown, kept out");
    put(b, 4, 2, 6);
    put(b, 0x20, 2, 0xF000);
    put(b, 0x22, 2, 0xF000);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0, "a bridge whose window misses the BAR: kept out");
}

/* the stop's flushes held to half its bound */
static void c_flush_bound(void)
{
    struct rdcu_nvc *c;
    u32 t, t0;
    fresh("a flush past half the stop's bound");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    M[0].lose_next = 1;
    t0 = rdcu_ms();
    rdcu_nv_down(RDCU_TB_STOP);
    for (t = 0; t < 12000 && !rdcu_nv_down_done(); t++) tick();
    CHECK(rdcu_ms() - t0 <= 3100 && c->has_outcome && c->outcome == RDCUNV_OUT_NOTCONF,
          "the flush given up at the halfway point: not confirmed within the bound");
    CHECK(!c->abandoned, "the ordered stop ended by itself, its stack not abandoned");
    CHECK(call_max <= BUDGET_US, "no call past its budget");
}

/* a safe removal while the start is parked: abandoned at its 30 s */
static void c_remove_starting(void)
{
    struct rdcu_nvc *c;
    unsigned long loc, gen;
    int clean = -1;
    u32 t, t0;
    fresh("a safe removal during a start");
    nvm_add_ns(&M[0], 1, 9);
    M[0].to = 255;
    M[0].rdy_delay_ms = 100000;
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    put(fn_at(NV0), 4, 2, 0);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(200);
    c = slot_of(NV0);
    CHECK(c != NULL && c->state == RDCU_NV_STARTING, "parked in its start");
    if (c == NULL) return;
    t0 = rdcu_ms();
    rdcu_nv_side->stop(NV0, 1);
    for (t = 0; t < 40000 && !rdcu_nv_side->answer(&loc, &gen, &clean); t++) tick();
    CHECK(rdcu_ms() - t0 >= 30000 && rdcu_ms() - t0 <= 30100 && clean == 0, "abandoned at the removal's bound: never answered clean");
    CHECK(c->abandoned || slot_of(NV0) == NULL, "its stack abandoned");
    CHECK((M[0].last_wr_cc & 1) == 0 && (get(fn_at(NV0), 4, 2) & 4) == 0, "fenced directly");
    run_ms(5);
    CHECK(slot_of(NV0) == NULL, "its slot given back, the stack kept for the run");
    M[0].rdy_delay_ms = 3;
    M[0].to = 4;
    rdcu_nv_side->placed(NV0, 2, PORT, 0xA8041234UL);
    for (t = 0; t < 3000 && rdcu_nv_starting(); t++) tick();
    CHECK(slot_of(NV0) != NULL && slot_of(NV0)->state == RDCU_NV_LIVE, "the slot used again");
    rdcu_nv_side->stop(NV0, 1);
    CHECK(rdcu_nv_side->answer(&loc, &gen, &clean) && gen == 1 && clean == 0,
          "a later stop of the abandoned generation answered as it ended, not clean");
    fresh("a safe removal during a start that fails");
    nvm_add_ns(&M[0], 1, 9);
    M[0].to = 20;                       /* 10 s: the start ends before the removal's bound */
    M[0].rdy_delay_ms = 100000;
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    put(fn_at(NV0), 4, 2, 0);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(200);
    clean = -1;
    t0 = rdcu_ms();
    rdcu_nv_side->stop(NV0, 1);
    for (t = 0; t < 40000 && !rdcu_nv_side->answer(&loc, &gen, &clean); t++) tick();
    CHECK(rdcu_ms() - t0 < 15000 && clean == 0, "the start failed: answered at its end, not clean");
}

/* stale events while the stack resets; a namespace served anew after it */
static void c_reset_events(void)
{
    struct rdcu_nvc *c;
    unsigned long loc, gen;
    int clean = -1, seen = 0;
    u32 t;
    fresh("events of another generation during a reset");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 5);
    if (c == NULL || nreg == 0) return;
    nvm_add_ns(&M[0], 2, 9);
    M[0].dis_delay_ms = 50;             /* the reset's disable parks */
    M[0].lose_next = 1;
    rq_d = reg[0];
    rq_lba = 0;
    rq_cnt = 1;
    rq_write = 0;
    rq_flush = 0;
    rq_owed = 1;
    for (t = 0; t < 20000 && (rq_owed || rdcu_ctx_parked(wk)); t++) {
        tick();
        if (!seen && c->owner == RDCU_NV_OWN_STACK && c->resets == 1 && rdcu_ctx_parked(c->ctx)) {
            seen = 1;
            rdcu_nv_side->gone(NV0, 4);
            rdcu_nv_side->stop(NV0, 4);
            CHECK(rdcu_nv_side->answer(&loc, &gen, &clean) && gen == 4 && clean == 0 && c->state == RDCU_NV_LIVE,
                  "an older generation's departure and stop answered for it alone");
        }
    }
    CHECK(seen && rq_rc == 0 && c->state == RDCU_NV_LIVE, "the reset ended, the read given once more");
    run_ms(5);
    CHECK(nreg == 2, "the namespace served after the reset registered");
}


/* a sibling branch of a switch further out than the host interface's own is
   not a tunnel's; an NVMe that will not be served keeps its port out */
static void c_hierarchy(void)
{
    unsigned long locs[8], ports[2];
    u32 t;
    struct rdcu_nvc *c;
    fresh("the host interface's own switch");
    nv_reset_named();
    port_new(0x0010UL, 2, 8, 0);        /* a root port */
    port_new(0x0200UL, 3, 8, 0);        /* an outer switch's upstream port */
    port_new(0x0300UL, 4, 7, 0);        /* its downstream port toward the host interface */
    port_new(0x0308UL, 8, 8, 0);        /* its other downstream port: a generic slot */
    put(fn_at(0x0308UL), 0x18, 4, 0);
    port_new(0x0400UL, 5, 7, 0);        /* the host interface's switch: its upstream port */
    port_new(0x0500UL, 6, 6, 0);        /* the bridge directly above the host interface */
    port_new(0x0508UL, 7, 7, 0);        /* a downstream adapter's port */
    put(fn_at(0x0508UL), 0x18, 4, 0);
    hosts[0] = 0x0600UL;
    fn_new(0x0600UL, 0x15EB8086UL, 0x0C0340UL, 0);
    locs[0] = 0x0010UL;
    locs[1] = 0x0200UL;
    locs[2] = 0x0300UL;
    locs[3] = 0x0308UL;
    locs[4] = 0x0400UL;
    locs[5] = 0x0500UL;
    locs[6] = 0x0508UL;
    ports[0] = 0x0308UL;
    ports[1] = 0x0508UL;
    CHECK(rdcu_nv_side->survey(locs, 7, ports, 2, 1) == 2, "both empty: granted");
    nvm_add_ns(&M[0], 1, 9);
    nvme_new(0x0800UL, 0);
    rdcu_nv_side->placed(0x0800UL, 1, 0x0308UL, 0xA8041234UL);
    run_ms(20);
    CHECK(slot_of(0x0800UL) == NULL && said("not a Thunderbolt or USB4 tunnel's"),
          "a sibling branch of the outer switch: left");
    nvme_new(0x0700UL, 0);
    rdcu_nv_side->named(0, 0x0508UL);
    rdcu_nv_side->placed(0x0700UL, 2, 0x0508UL, 0xA8041234UL);
    for (t = 0; t < 3000 && rdcu_nv_starting(); t++) tick();
    c = slot_of(0x0700UL);
    CHECK(c != NULL && c->state == RDCU_NV_LIVE, "below the host interface's switch, named: served");
    fresh("an NVMe endpoint on a port no connection manager named");
    port_new(0x0010UL, 2, 8, 0);
    port_new(0x0400UL, 5, 7, 0);
    port_new(0x0500UL, 6, 6, 0);
    port_new(0x0508UL, 7, 7, 1);
    hosts[0] = 0x0600UL;
    fn_new(0x0600UL, 0x15EB8086UL, 0x0C0340UL, 0);
    nvme_new(0x0700UL, 0);
    M[0].cc = 0;
    locs[0] = 0x0010UL;
    locs[1] = 0x0400UL;
    locs[2] = 0x0500UL;
    locs[3] = 0x0508UL;
    ports[0] = 0x0508UL;
    CHECK(rdcu_nv_side->survey(locs, 4, ports, 1, 1) == 0 && said("not served (not a tunnel's port)") &&
          rdcu_nv_side->cm_off(0x0600UL), "kept out of the grant, its tunnel's host interface given no handle");
}

/* a withheld port's exclusion reaches every port sharing its path; a
   bridge table that overflows withholds every port */
static void c_share(void)
{
    unsigned long locs[80], ports[2];
    u32 i;
    fresh("a port sharing a switch with one kept for its NVMe endpoint");
    nv_reset_named();
    port_new(0x0010UL, 1, 3, 0);        /* a root port */
    port_new(0x0100UL, 2, 3, 0);        /* a switch's upstream port */
    port_new(0x0200UL, 3, 3, 1);        /* a downstream port: an NVMe there, named by none */
    port_new(0x0208UL, 0, 0, 0);        /* its sibling, empty */
    put(fn_at(0x0208UL), 0x18, 4, 0);
    nvme_new(0x0300UL, 0);
    M[0].cc = 0;
    locs[0] = 0x0010UL;
    locs[1] = 0x0100UL;
    locs[2] = 0x0200UL;
    locs[3] = 0x0208UL;
    ports[0] = 0x0200UL;
    ports[1] = 0x0208UL;
    CHECK(rdcu_nv_side->survey(locs, 4, ports, 2, 1) == 0 && said("shares a bridge with a port kept out"),
          "the sibling kept with it: nothing granted reaches the withheld path");
    fresh("more bridges than the table holds");
    hosts[0] = 0x0010UL;
    for (i = 0; i < 65; i++) {
        locs[i] = (0x10UL + i) << 8;
        port_new((u32)locs[i], 0x80 + i, 0x80 + i, 0);
    }
    ports[0] = locs[0];
    CHECK(rdcu_nv_side->survey(locs, 65, ports, 1, 1) == 0 && said("more bridges than are followed") &&
          rdcu_nv_side->cm_off(0x0010UL), "no port granted, every connection manager held back");
    fresh("ports or functions past the scan's");
    hosts[0] = 0x0010UL;
    port_new(PORT, 0, 0, 0);
    ports[0] = locs[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 0) == 0 && said("more functions or hot plug ports than are read") &&
          rdcu_nv_side->cm_off(0x0010UL), "no port granted, every connection manager held back");
}

/* a controller that ended, its disk still with the worker, beside its
   successor at the same place; and a placement while the system stops */
static void c_successor(void)
{
    struct rdcu_nvc *c;
    unsigned long loc, gen;
    int clean;
    u32 t;
    fresh("a successor beside one that has ended");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_side->gone(NV0, 1);
    CHECK(rdcu_nvc[0].state == RDCU_NV_DEAD && rdcu_nv_side->placed(NV0, 2, PORT, 0xA8041234UL) == 1 &&
          rdcu_nvc[1].state == RDCU_NV_PLACED && rdcu_nvc[1].gen == 2, "placed beside the one that has ended");
    rdcu_nv_side->gone(NV0, 2);
    CHECK(rdcu_nvc[1].state == RDCU_NV_DEAD, "its own departure taken by it");
    fresh("a placement while the system stops");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    rdcu_nv_down(RDCU_TB_SUSPEND);
    CHECK(rdcu_nv_down_done() && rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL) == 0 && slot_of(NV0) == NULL,
          "not taken: to be given again");
    rdcu_nv_up();
    CHECK(rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL) == 1 && slot_of(NV0) != NULL, "taken after the start");
    fresh("a stop asked before a placement's start is begun");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    rdcu_nv_close();
    rdcu_nv_run();
    c = slot_of(NV0);
    CHECK(c != NULL && c->state == RDCU_NV_PLACED && M[0].last_wr_cc == 0, "its start not begun");
    rdcu_nv_down(RDCU_TB_SUSPEND);
    rdcu_nv_run();
    CHECK(rdcu_nv_down_done() && M[0].last_wr_cc == 0, "its stop ends it, nothing written");
    fresh("a stop asked while the start after a suspend is owed");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    rdcu_nv_up();
    CHECK(!rdcu_nv_down_done(), "the start owed: the stop not ended");
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) {
        rdcu_nv_close();
        tick();
    }
    rdcu_nv_close();
    rdcu_nv_run();
    CHECK(c->state == RDCU_NV_STOPPED && c->starts == 1, "not started again by the stop's first call");
    rdcu_nv_down(RDCU_TB_STOP);
    CHECK(rdcu_nv_down_done() && c->starts == 1, "stopped still");
    fresh("a stop asked while the start after a suspend waits for the tunnels");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
    rdcu_nv_up();
    CHECK(c->up_wait == 1, "the start waits");
    rdcu_nv_close();
    rdcu_nv_run();
    CHECK(c->up_wait == 1 && c->jobs == 0, "not asked by the stop's first call");
    rdcu_nv_down(RDCU_TB_STOP);
    CHECK(rdcu_nv_down_done() && c->state == RDCU_NV_STOPPED && c->starts == 1, "stopped as it was");
    fresh("a new handle's generations beside the old one's");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_side->stop(NV0, 1);
    rdcu_nv_side->drop();
    CHECK(rdcu_nv_side->answer(&loc, &gen, &clean) == 0, "no answer of the old handle's left");
    CHECK(rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL) == 1 && rdcu_nvc[1].state == RDCU_NV_PLACED,
          "a placement of the same number taken");
    fresh("the start asked while the stop before it goes on");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    rdcu_nv_down(RDCU_TB_SUSPEND);
    rdcu_nv_up();
    CHECK(!rdcu_nv_down_done() && rdcu_nv_side->placed(NV0 + 8, 1, PORT, 0xA8041234UL) == 0, "no controller taken before the stop ends");
    run_ms(4000);
    CHECK(slot_of(NV0) != NULL && slot_of(NV0)->state == RDCU_NV_LIVE && slot_of(NV0)->starts == 2 && nreg == 1,
          "stopped, then started again");
}

/* a tunnel-down action takes its port out of the named set */
static void c_unnamed(void)
{
    u32 t;
    fresh("a tunnel gone down: its port no longer a tunnel's");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    {
        unsigned long locs[1] = { PORT }, ports[1] = { PORT };
        CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 1, "granted, named");
    }
    rdcu_nv_side->unnamed(0, PORT);
    nvme_new(NV0, 0);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    for (t = 0; t < 300 && rdcu_nv_starting(); t++) tick();
    CHECK(slot_of(NV0) == NULL && said("not a Thunderbolt or USB4 tunnel's: left"), "a placement there after it: left");
    rdcu_nv_side->named(0, PORT);
    rdcu_nv_side->unnamed(1, 0xFFFFFFFFUL);
    CHECK(rdcu_nv_side->placed(NV0, 7, PORT, 0xA8041234UL) == 1, "another host interface's taken out: this one's kept");
    rdcu_nv_side->gone(NV0, 7);
    run_ms(5);
    rdcu_nv_side->unnamed(0, 0xFFFFFFFFUL);
    mark = loglen;
    rdcu_nv_side->placed(NV0, 2, PORT, 0xA8041234UL);
    for (t = 0; t < 300 && rdcu_nv_starting(); t++) tick();
    CHECK(slot_of(NV0) == NULL && said("not a Thunderbolt or USB4 tunnel's: left"), "every one taken out: left");
    fresh("a name taken back between the placement and its start");
    nvm_add_ns(&M[0], 1, 9);
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    CHECK(rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL) == 1, "placed");
    rdcu_nv_side->unnamed(0, PORT);
    run_ms(200);
    CHECK(slot_of(NV0) != NULL && slot_of(NV0)->state == RDCU_NV_PLACED && slot_of(NV0)->starts == 0 &&
          M[0].last_wr_cc == 0, "its start waits, nothing written");
    rdcu_nv_side->named(0, PORT);
    run_ms(2000);
    CHECK(slot_of(NV0) != NULL && slot_of(NV0)->state == RDCU_NV_LIVE, "started once the port is named again");
}

/* a host interface behind an ordinary PCI Express switch: that switch's
   other branches are not a tunnel's */
static void c_plainswitch(void)
{
    unsigned long locs[4], ports[1];
    fresh("a host interface behind an ordinary switch");
    nv_reset_named();
    port_new(0x0010UL, 2, 5, 0);        /* a root port */
    port_new(0x0200UL, 3, 5, 0);        /* an ordinary switch's upstream port */
    put(fn_at(0x0200UL), 0, 4, 0x874710B5UL);
    port_new(0x0300UL, 4, 4, 0);        /* its downstream port to the host interface */
    put(fn_at(0x0300UL), 0, 4, 0x874710B5UL);
    port_new(0x0308UL, 5, 5, 1);        /* its downstream port to a slot: a direct NVMe there */
    put(fn_at(0x0308UL), 0, 4, 0x874710B5UL);
    hosts[0] = 0x0400UL;
    fn_new(0x0400UL, 0x15EB8086UL, 0x0C0340UL, 0);
    nvme_new(0x0500UL, 0);
    M[0].cc = 0;
    locs[0] = 0x0010UL;
    locs[1] = 0x0200UL;
    locs[2] = 0x0300UL;
    locs[3] = 0x0308UL;
    ports[0] = 0x0308UL;
    CHECK(rdcu_nv_side->survey(locs, 4, ports, 1, 1) == 0 && said("not served (not a tunnel's port)"),
          "the ordinary switch's sibling branch: not a tunnel's, its NVMe kept out of the grant");
    CHECK(get(fn_at(0x0500UL), 4, 2) == 2 && M[0].last_wr_cc == 0 && rdcu_nv_side->cm_off(0x0400UL),
          "left as found, the host interface sharing its switch held back");
}

/* INIT's rollback: one still starting fenced directly and never resumed */
static void c_rollback(void)
{
    struct rdcu_nvc *a, *b;
    u32 t, wr;
    fresh("INIT's rollback with a controller still starting");
    nvm_add_ns(&M[1], 1, 9);
    a = up_one(NV1, 1, 1);
    CHECK(a != NULL && a->state == RDCU_NV_LIVE, "one started");
    nvm_add_ns(&M[0], 1, 9);
    M[0].to = 255;
    M[0].rdy_delay_ms = 100000;
    nvme_new(NV0, 0);
    put(fn_at(NV0), 4, 2, 0);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    run_ms(200);
    b = slot_of(NV0);
    CHECK(b != NULL && b->state == RDCU_NV_STARTING, "the other parked in its start");
    if (a == NULL || b == NULL) return;
    rdcu_nv_rollback();
    CHECK(b->state == RDCU_NV_DEAD && b->abandoned && b->has_outcome && b->outcome != RDCUNV_OUT_CLEAN &&
          (get(fn_at(NV0), 4, 2) & 4) == 0 && (M[0].last_wr_cc & 1) == 0,
          "the one starting abandoned and fenced at once, not clean");
    wr = M[0].last_wr_cc;
    for (t = 0; t < 5000 && !rdcu_nv_down_done(); t++) {
        tick();
        rdcu_nv_rollback();
    }
    CHECK(rdcu_nv_down_done() && a->has_outcome && a->outcome == RDCUNV_OUT_CLEAN, "the started one stopped in order, clean");
    run_ms(50);
    CHECK(slot_of(NV0) == NULL && M[0].last_wr_cc == wr && (get(fn_at(NV0), 4, 2) & 4) == 0, "the start never resumed");
}

static void c_notserved(void)
{
    unsigned long locs[1] = { PORT }, ports[1] = { PORT };
    fresh("an NVMe that will not be served keeps its port out");
    nv_reset_named();
    port_new(PORT, 1, 1, 1);
    nvme_new(NV0, 0);
    M[0].cc = 0;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0 && said("not served (not a tunnel's port)"),
          "a directly attached NVMe in a generic hot plug slot: its port kept out of the grant");
    CHECK(get(fn_at(NV0), 4, 2) == 2 && M[0].last_wr_cc == 0, "left as found");
    fresh("an NVMe that will not be served, no host interface above its port");
    nv_reset_named();
    port_new(PORT, 1, 1, 1);
    nvme_new(NV0, 0);
    ports[0] = PORT;
    hosts[0] = 0x0900UL;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0 && said("not served (not a tunnel's port)"), "kept out of the grant");
    CHECK(rdcu_nv_side->cm_off(0x0900UL) && said("every connection manager held back for the run"),
          "no host interface found above it: every one held back");
    fresh("a card whose functions do not answer");
    port_new(PORT, 1, 1, 1);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0 && said("functions do not answer"),
          "valid bus numbers, a card present, nothing read: unknown, kept out");
    put(fn_at(PORT), 0x60 + 0x1A, 2, 0);
    put(fn_at(PORT), 0x60 + 0x12, 2, 0x2000);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0, "the link active says so too");
    put(fn_at(PORT), 0x60 + 0x12, 2, 0);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 1, "no card, no link: empty");
    put(fn_at(PORT), 0x60 + 0x0C, 4, 0xFFFFFFFFUL);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0, "a capability not readable: unknown, kept out");
    put(fn_at(PORT), 0x60 + 0x02, 2, 0x0062);
    put(fn_at(PORT), 0x60 + 0x0C, 4, 0);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0, "no slot and no link reporting: unknown, kept out");
    fresh("a function whose class does not read");
    port_new(PORT, 1, 1, 1);
    put(fn_new(NV0, 0xA8041234UL, 0, 0), 8, 4, 0xFFFFFFFFUL);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0 && said("its class not readable"),
          "it answered, its class did not: unknown, kept out");
    put(fn_at(NV0), 8, 4, 0x0C0300UL << 8);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 1, "its class read: granted");
    fresh("a bridge below a port with no bus below it");
    port_new(PORT, 1, 1, 1);
    port_new(NV0, 0, 0, 1);
    put(fn_at(NV0), 0x18, 4, 0);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0 && said("no bus below it, its link occupied"),
          "a card in its slot: unknown, kept out");
    put(fn_at(NV0), 0x60 + 0x1A, 2, 0);
    put(fn_at(NV0), 0x60 + 0x12, 2, 0x2000);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0, "its link active: kept out too");
    put(fn_at(NV0), 0x60 + 0x12, 2, 0);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 1, "nothing there: granted");
    fresh("a directly attached controller");
    port_new(PORT, 1, 1, 0);
    nvme_new(0x0300UL, 1);
    {
        unsigned long l2[2] = { PORT, 0x0300UL };
        ports[0] = PORT;
        CHECK(rdcu_nv_side->survey(l2, 2, ports, 1, 1) == 1 && said("not behind a hot plug port: left alone") &&
              get(fn_at(0x0300UL), 4, 2) == 2, "named in the log, not touched");
    }
    fresh("a BIOS disk's controller that does not read");
    port_new(PORT, 1, 1, 0);
    bios_pci[0] = NV0 + 1;
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0 && said("a BIOS hard disk's controller below it did not read"),
          "its port kept out");
    bios_pci[0] = 0x00FA + 1;
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 1, "the BIOS's disks elsewhere: granted");
    fresh("a bridge whose range leaves its parent's");
    port_new(PORT, 1, 4, 1);
    port_new(NV0, 2, 2, 1);
    port_new(0x0200UL, 3, 3, 0);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0 && said("its bus numbers do not lead below it"), "unknown, kept out");
    fresh("a port whose bus numbers do not read");
    port_new(PORT, 1, 1, 0);
    put(fn_at(PORT), 0x18, 4, 0xFFFFFFFFUL);
    ports[0] = PORT;
    locs[0] = 0x0010UL;
    port_new(0x0010UL, 1, 1, 0);
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0 && said("its configuration space not readable"), "unknown, kept out");
    locs[0] = PORT;
    fresh("a branch whose link is occupied with nothing answering below it");
    port_new(PORT, 1, 2, 1);
    port_new(NV0, 2, 2, 1);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 0 && said("its link occupied, nothing answering below it"),
          "the bridge answering is not its occupant: unknown, kept out");
    put(fn_at(NV0), 0x60 + 0x1A, 2, 0);
    ports[0] = PORT;
    CHECK(rdcu_nv_side->survey(locs, 1, ports, 1, 1) == 1, "its slot empty: granted");
    {
        unsigned long l2[2] = { PORT, 0x0010UL }, p2[2] = { PORT, 0x0010UL };
        fresh("the survey's reads bounded");
        port_new(PORT, 1, 1, 0);
        port_new(0x0010UL, 2, 2, 0);
        rdcu_nv_survey_reads = 40;
        CHECK(rdcu_nv_side->survey(l2, 2, p2, 2, 1) == 1 && p2[0] == PORT && said("past the survey's 40 reads"),
              "a port past the reads: unknown, kept out, logged");
        rdcu_nv_survey_reads = 1024;
        p2[0] = PORT;
        p2[1] = 0x0010UL;
        CHECK(rdcu_nv_side->survey(l2, 2, p2, 2, 1) == 2, "within them: both granted");
    }
}

/* clean outcomes kept by generation, never one turned clean by eviction */
static void c_outcomes(void)
{
    unsigned long loc, gen;
    int clean = -1;
    u32 g, t;
    fresh("the outcomes kept by generation");
    nvm_add_ns(&M[0], 1, 9);
    for (g = 1; g <= 18; g++) {
        up_one(NV0, 0, g);
        if (g == 1) M[0].fail_flush = 1;
        rdcu_nv_side->stop(NV0, g);
        for (t = 0; t < 5000 && !rdcu_nv_side->answer(&loc, &gen, &clean); t++) tick();
        CHECK(gen == g && clean == (g == 1 ? 0 : 1), "each removal answered as it ended");
        M[0].fail_flush = 0;
        if (g == 1) rdcu_nv_side->gone(NV0, 1);     /* taken out: the next start is a new one */
        run_ms(5);
    }
    rdcu_nv_side->stop(NV0, 1);
    CHECK(rdcu_nv_side->answer(&loc, &gen, &clean) && gen == 1 && clean == 0, "the unconfirmed one never clean");
    rdcu_nv_side->stop(NV0, 2);
    CHECK(rdcu_nv_side->answer(&loc, &gen, &clean) && gen == 2 && clean == 0, "an evicted clean one: not clean");
    rdcu_nv_side->stop(NV0, 18);
    CHECK(rdcu_nv_side->answer(&loc, &gen, &clean) && gen == 18 && clean == 1, "a kept clean one: clean");
}

/* past two abandoned stacks no more starts */
static void c_stacks(void)
{
    u32 k, t;
    unsigned long loc, gen;
    int clean;
    fresh("abandoned stacks bounded");
    nvm_add_ns(&M[0], 1, 9);
    M[0].to = 255;
    M[0].rdy_delay_ms = 1000000;
    port_new(PORT, 0, 0, 0);
    nvme_new(NV0, 0);
    for (k = 1; k <= 2; k++) {
        rdcu_nv_side->placed(NV0, k, PORT, 0xA8041234UL);
        run_ms(200);
        if (k == 2) {
            /* one more, its start waiting for its port's name */
            rdcu_nv_side->unnamed(0, PORT);
            nvme_new(NV1, 1);
            rdcu_nv_side->named(0, PORT);
            rdcu_nv_side->placed(NV1, 1, PORT, 0xA8041234UL);
            rdcu_nv_side->unnamed(0, PORT);
        }
        rdcu_nv_side->stop(NV0, k);
        for (t = 0; t < 40000 && !rdcu_nv_side->answer(&loc, &gen, &clean); t++) tick();
        run_ms(5);
    }
    rdcu_nv_side->named(0, PORT);
    run_ms(20);
    CHECK(slot_of(NV1) == NULL && said("its start not made: 2 work stacks abandoned"), "nor the start of one placed before");
    rdcu_nv_side->placed(NV0, 3, PORT, 0xA8041234UL);
    run_ms(20);
    CHECK(slot_of(NV0) == NULL && said("NVMe left: 2 work stacks abandoned this run"), "a third start refused, logged");
}

/* the quiesce's stop (section 13, point 4), a suspend's: answered whatever the
   outcome, the disks out by the worker's next pass, and the start after it */
static void c_handoff(void)
{
    struct rdcu_nvc *c;
    struct rdcu_ctx *old;
    u32 t, k, seen, early;
    for (k = 0; k < 3; k++) {
        fresh(k == 0 ? "the quiesce's stop, clean" : k == 1 ? "the quiesce's stop, a flush failed"
                                                           : "the quiesce's stop, Bus Master stuck on");
        nvm_add_ns(&M[0], 1, 9);
        c = up_one(NV0, 0, 1);
        CHECK(c != NULL && nreg == 1 && !rdcu_nv_out(), "served, its disk in the block layer");
        if (c == NULL) return;
        if (k == 1) M[0].fail_flush = 1;
        if (k == 2) fn_at(NV0)->stuck_bm = 1;
        rdcu_nv_down(RDCU_TB_SUSPEND);
        for (t = seen = early = 0; t < 4000 && !(rdcu_nv_down_done() && rdcu_nv_out()); t++) {
            tick();
            if (c->disk[0].out) {
                seen = 1;
                early |= (u32)rdcu_nv_out();
            }
        }
        CHECK(rdcu_nv_down_done() && c->outcome == (k == 0 ? RDCUNV_OUT_CLEAN : k == 1 ? RDCUNV_OUT_NOTCONF
                                                                                       : RDCUNV_OUT_NOTFENCED),
              "ended with its outcome");
        CHECK(seen && !early, "its disk not told out before the worker's pass");
        CHECK(rdcu_nv_out() && nreg == 0, "out after it");
        if (k == 2) CHECK(c->kept && dma_live != 0, "not fenced: its pages kept");
        M[0].fail_flush = 0;
        fn_at(NV0)->stuck_bm = 0;
        rdcu_nv_up();
        for (t = 0; t < 3000 && c->state != RDCU_NV_LIVE; t++) tick();
        run_ms(5);
        CHECK(c->state == RDCU_NV_LIVE && nreg == 1, "started again, its disk back");
    }
    fresh("a start after a suspend whose stop abandoned the stack");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL) return;
    for (k = 1; k <= 2; k++) {
        rdcu_nv_down(RDCU_TB_SUSPEND);
        for (t = 0; t < 4000 && !rdcu_nv_down_done(); t++) tick();
        run_ms(5);
        M[0].to = 40;                   /* 20 s */
        M[0].rdy_delay_ms = 15000;
        rdcu_nv_up();
        run_ms(200);
        CHECK(c->state == RDCU_NV_STARTING && rdcu_ctx_parked(c->ctx), "its stack parked in the start");
        old = c->ctx;
        rdcu_nv_down(RDCU_TB_SUSPEND);
        for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
        CHECK(c->abandoned && c->state == RDCU_NV_STOPPED && c->outcome == RDCUNV_OUT_NOTCONF, "its stack abandoned");
        M[0].rdy_delay_ms = 0;
        rdcu_nv_up();
        for (t = 0; t < 3000 && c->state != RDCU_NV_LIVE && c->state != RDCU_NV_FREE; t++) tick();
        run_ms(5);
        if (k == 1)
            CHECK(c->state == RDCU_NV_LIVE && c->ctx != old && !c->abandoned && nreg == 1 && rdcu_ctx_parked(old),
                  "started again on a new stack, the old one never resumed");
        else
            CHECK(slot_of(NV0) == NULL && said("its start not made: 2 work stacks abandoned"),
                  "at the limit of abandoned stacks: not started");
    }
}

/* The hand-over to Windows' enhanced mode (record 0010, section 25): a row
   only for a controller whose own stop came out clean, and the disk back in
   DOS after Windows. */
static void c_windows(void)
{
    struct rdcu_nv_offered r;
    struct rdcu_nvc *c;
    u32 t, k;

    fresh("Windows' start and end: the controller offered, then DOS's again");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    CHECK(c != NULL && nreg == 1, "served");
    if (c == NULL || nreg == 0) return;
    k = reg[0]->key;
    CHECK(!rdcu_nv_offered(0, &r) && !rdcu_nv_offered(1, &r), "nothing offered while DOS serves it");
    rdcu_nv_down(RDCU_TB_HANDOVER);
    for (t = 0; t < 4000 && !(rdcu_nv_down_done() && rdcu_nv_out()); t++) tick();
    run_ms(5);
    CHECK(rdcu_nv_offered(0, &r), "offered after a clean stop");
    CHECK(!(M[0].last_wr_cc & 1) && !master_on(), "offered disabled, Bus Master off");
    CHECK(r.bdf == NV0 && r.vendor == 0x1234 && r.device == 0xA804 && (r.class_rev >> 8) == 0x010802UL &&
          r.bar0 == BARPA && r.barlen >= 0x2000, "its function, class, BAR0 and length");
    CHECK(c->pages != NULL && c->bnc != NULL && r.pages_pa == c->mem.asq_pa && r.bounce_pa == c->mem.bounce_pa &&
          dma_live != 0, "its queue pages and bounce buffer, kept allocated for Windows");
    CHECK(!rdcu_nv_offered(1, &r) && !rdcu_nv_offered(RDCU_NV_MAXCTL, &r), "no other row");
    c->outcome = RDCUNV_OUT_NOTCONF;
    CHECK(!rdcu_nv_offered(0, &r), "not offered where its stop did not come out clean");
    c->outcome = RDCUNV_OUT_CLEAN;
    c->how = RDCU_TB_SUSPEND;
    CHECK(!rdcu_nv_offered(0, &r), "not offered for a suspend's stop");
    c->how = RDCU_TB_HANDOVER;
    put(fn_at(NV0), 4, 2, get(fn_at(NV0), 4, 2) | 4);
    CHECK(!rdcu_nv_offered(0, &r), "not offered with Bus Master on again");
    put(fn_at(NV0), 4, 2, get(fn_at(NV0), 4, 2) & ~4UL);
    put(fn_at(NV0), 0, 4, 0x5A5A1234UL);
    CHECK(!rdcu_nv_offered(0, &r), "not offered where another function has its place");
    put(fn_at(NV0), 0, 4, 0xA8041234UL);
    rdcu_nv_up();
    for (t = 0; t < 3000 && c->state != RDCU_NV_LIVE; t++) tick();
    run_ms(5);
    CHECK(c->state == RDCU_NV_LIVE && nreg == 1 && reg[0]->key == k, "after Windows: started again, its disk back");

    fresh("after Windows: the port's name not yet taken again");
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    if (c == NULL || nreg == 0) return;
    rdcu_nv_down(RDCU_TB_HANDOVER);
    for (t = 0; t < 4000 && !(rdcu_nv_down_done() && rdcu_nv_out()); t++) tick();
    run_ms(5);
    rdcu_nv_side->unnamed(0, PORT);
    rdcu_nv_up();
    run_ms(2000);
    CHECK(slot_of(NV0) != NULL && !c->gone && nreg == 0, "waited for, not taken as gone");
    rdcu_nv_side->named(0, PORT);
    for (t = 0; t < 3000 && c->state != RDCU_NV_LIVE; t++) tick();
    run_ms(5);
    CHECK(c->state == RDCU_NV_LIVE && nreg == 1, "started once a connection manager names it");

    for (k = 0; k < 3; k++) {
        fresh(k == 0 ? "Windows' start, a flush failed: not offered" :
              k == 1 ? "Windows' start, Bus Master stuck on: not offered" : "a suspend's stop: not offered");
        nvm_add_ns(&M[0], 1, 9);
        c = up_one(NV0, 0, 1);
        if (c == NULL || nreg == 0) return;
        if (k == 0) M[0].fail_flush = 1;
        if (k == 1) fn_at(NV0)->stuck_bm = 1;
        rdcu_nv_down(k == 2 ? RDCU_TB_SUSPEND : RDCU_TB_HANDOVER);
        for (t = 0; t < 4000 && !(rdcu_nv_down_done() && rdcu_nv_out()); t++) tick();
        run_ms(5);
        CHECK(!rdcu_nv_offered(0, &r), "no row");
        M[0].fail_flush = 0;
        if (fn_at(NV0) != NULL) fn_at(NV0)->stuck_bm = 0;
    }

    fresh("a controller never placed by the hot plug: no row");
    nvm_add_ns(&M[0], 1, 9);
    nvme_new(NV0, 0);                   /* the computer's own: nothing places it */
    rdcu_nv_down(RDCU_TB_HANDOVER);
    for (t = 0; t < 100; t++) tick();
    CHECK(!rdcu_nv_offered(0, &r) && !rdcu_nv_offered(1, &r), "no row");
}

#include "nvdsafe.h"

int main(int argc, char **argv)
{
    verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
    setvbuf(stdout, 0, _IONBF, 0);
    wk = rdcu_ctx_new(32768);
    bounce = (u8 *)malloc(BOUNCE_SIZE + 8192);
    c_survey();
    c_start();
    c_wprot();
    c_limits();
    c_pool();
    c_nostack();
    c_register_fails();
    c_stop();
    c_stop_bound();
    c_inflight();
    c_survey_after_stop();
    c_drop_after_windows();
    c_enabled_after_stop();
    c_removal();
    c_stop_in_systems_stop();
    c_gone();
    c_generation();
    c_hang();
    c_switch();
    c_fence();
    c_suspend();
    c_occupied();
    c_tunnel();
    c_noadmit();
    c_evidence();
    c_flush_bound();
    c_remove_starting();
    c_reset_events();
    c_hierarchy();
    c_plainswitch();
    c_share();
    c_unnamed();
    c_successor();
    c_rollback();
    c_notserved();
    c_outcomes();
    c_stacks();
    c_handoff();
    c_windows();
    c_safety();
    c_safety_two();
    c_safety_owed();
    CHECK(call_max <= BUDGET_US, "no stall past a call's budget");
    printf("nvdtest: %u checks, %u failed\n", checks, failures);
    return failures != 0 ? 1 : 0;
}
