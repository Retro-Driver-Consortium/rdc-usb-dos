/* svcmodel.c - src/dos/rdcutsv.c, the services of rdc-usb-core's host
   contract for the handles of its rdcutbt.h, and src/dos/rdcuctx.c, their
   work contexts, against a model of the DOS host's rdcuplt.h (design record
   0034, sections 3.1 and 3.2, lane D2; questions 819, 821 and 873 to 880).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with rdc-usb-core's src/include on the include path and
   not src/dos, as the image's units on the contract are, and linked with
   rdcuswt.asm assembled for the build host, so that the contexts' stacks are
   switched by the image's own switch. Each case sets the model up, calls the
   services and checks what they did; a failed check prints FAILED and the
   run exits 1.

   The model: a clock in microseconds that only stalls move, the time base's
   ticks set by the case, the heap from the C library, DMA pages from an
   aligned arena, 32 functions of configuration space of 256 bytes, a register
   window of 64 dwords, the log's lines kept, and the call's budget spent once
   the clock has moved budget_us past the call's start. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/dos/rdcutsv.h"

static int fails, checks;
static const char *cas = "";
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAILED %s: %s (line %d)\n", cas, what, __LINE__); } } while (0)

/* ---- the model of rdcuplt.h ---- */

#if !defined(__WATCOMC__) && !defined(__cdecl)
#define __cdecl
#endif

/* rdcuswt.asm's thunk of the seam worker's stack, linked and never entered here */
void __cdecl rdcu_work_body(void);
void __cdecl rdcu_work_body(void)
{
    printf("FAILED: the seam worker's body entered\n");
    exit(1);
}

static unsigned long now_us;            /* the clock */
static unsigned long ticks_val, khz_val = 1000;
static unsigned long stalls, stall_us;
static unsigned long call_t0, budget_us = 0xFFFFFFFFUL;
static unsigned long deferred_runs, deferred_bad;
static struct rdcu_ctx *deferred_on;    /* the context a deferred run ran on */
static int deferred_nested_refused;
static void (*deferred_hook)(void);
static long heap_live;
static unsigned long kept_calls;
static int log_take = 1;
static char log_last[200];
static unsigned long log_lines;

void *rdcu_plt_alloc(unsigned long size)
{
    void *p = calloc(1, size + 16);
    if (p) heap_live++;
    return p;
}
void rdcu_plt_free(void *p)
{
    if (p) heap_live--;
    free(p);
}

static unsigned char arena[65536 * 4];
static unsigned long arena_next, dma_align_asked, dma_frees;
void *rdcu_plt_dma_alloc(unsigned long size, unsigned long align, unsigned long *phys)
{
    unsigned long off;
    dma_align_asked = align;
    off = (arena_next + align - 1) & ~(align - 1);      /* the arena's physical address is 100000h */
    if (off + size > sizeof(arena)) return 0;
    arena_next = off + size;
    *phys = 0x100000UL + off;
    return arena + off;
}
void rdcu_plt_dma_free(void *p, unsigned long size)
{
    (void)p; (void)size;
    dma_frees++;
}
void rdcu_plt_dma_keep(void) { kept_calls++; }

unsigned long rdcu_plt_ms(void) { return now_us / 1000UL; }
unsigned long rdcu_plt_ticks(void) { return ticks_val; }
unsigned long rdcu_plt_khz(void) { return khz_val; }
void rdcu_plt_stall(unsigned long us)
{
    stalls++;
    stall_us += us;
    now_us += us;
}

int rdcu_plt_log(const char *line)
{
    if (!log_take) return 0;
    strncpy(log_last, line, sizeof(log_last) - 1);
    log_lines++;
    return 1;
}

#define NFN 32
static struct { unsigned long loc; unsigned char cfg[256]; } fns[NFN];
static int nfns;
static unsigned long cfg_writes, cfg_bad, pci_last = 255;
static int find(unsigned long loc)
{
    int i;
    for (i = 0; i < nfns; i++) if (fns[i].loc == loc) return i;
    return -1;
}
static void fn_add(unsigned long loc)
{
    memset(fns[nfns].cfg, 0, 256);
    fns[nfns++].loc = loc;
}
static void put32(unsigned long loc, unsigned off, unsigned long v)
{
    int i = find(loc), k;
    for (k = 0; k < 4; k++) fns[i].cfg[off + k] = (unsigned char)(v >> (8 * k));
}
static unsigned long get32(unsigned long loc, unsigned off)
{
    int i = find(loc), k;
    unsigned long v = 0;
    for (k = 0; k < 4; k++) v |= (unsigned long)fns[i].cfg[off + k] << (8 * k);
    return v;
}
unsigned long rdcu_plt_cfg_read(unsigned long loc, unsigned long off, unsigned long len)
{
    int i = find(loc);
    unsigned long v = 0, k;
    if ((len != 1 && len != 2 && len != 4) || (off & (len - 1)) || off + len > 256) cfg_bad++;
    if (i < 0) return len == 4 ? 0xFFFFFFFFUL : (1UL << (8 * len)) - 1;
    for (k = 0; k < len; k++) v |= (unsigned long)fns[i].cfg[off + k] << (8 * k);
    return v;
}
void rdcu_plt_cfg_write(unsigned long loc, unsigned long off, unsigned long len, unsigned long val)
{
    int i = find(loc);
    unsigned long k;
    if ((len != 1 && len != 2 && len != 4) || (off & (len - 1)) || off + len > 256) cfg_bad++;
    cfg_writes++;
    if (i < 0) return;
    for (k = 0; k < len; k++) fns[i].cfg[off + k] = (unsigned char)(val >> (8 * k));
}
unsigned long rdcu_plt_pci_last(void) { return pci_last; }
void rdcu_plt_pci_raise(unsigned long bus) { if (bus > pci_last) pci_last = bus; }

static unsigned long regs[64];
volatile void *rdcu_plt_map(unsigned long phys, unsigned long len)
{
    (void)phys; (void)len;
    return regs;
}
unsigned long rdcu_plt_rd32(volatile void *base, unsigned long off)
{
    return ((volatile unsigned long *)base)[off / 4];
}
void rdcu_plt_wr32(volatile void *base, unsigned long off, unsigned long val)
{
    ((volatile unsigned long *)base)[off / 4] = val;
}

static unsigned long other_ran;
static unsigned long other_fn(void *a) { (void)a; other_ran++; return 0; }
static struct rdcu_ctx *other_ctx;

void rdcu_plt_deferred(void)
{
    unsigned long r;
    deferred_runs++;
    deferred_on = rdcu_ctx_current();
    /* a handle's entry from inside the deferred run: refused */
    if (other_ctx != 0 && rdcu_ctx_run(other_ctx, other_fn, 0, &r) == RDCU_CTX_REFUSED) deferred_nested_refused++;
    if (deferred_hook) deferred_hook();
}
static unsigned long budget_calls;
int rdcu_plt_budget_spent(void)
{
    /* a wait that loops with no time passing ends the run */
    if (++budget_calls > 10000000UL) {
        printf("FAILED: a wait loops with no time passing\n");
        exit(1);
    }
    return now_us - call_t0 >= budget_us;
}

/* ---- helpers ---- */

static void reset(void)
{
    now_us = 5000000UL;
    stalls = stall_us = deferred_runs = deferred_bad = 0;
    deferred_on = 0;
    deferred_nested_refused = 0;
    deferred_hook = 0;
    call_t0 = now_us;
    budget_us = 0xFFFFFFFFUL;
    nfns = 0;
    cfg_writes = cfg_bad = 0;
    pci_last = 255;
    log_take = 1;
    other_ctx = 0;
    other_ran = 0;
}

static RDCU_TSV_HOST H;
static struct rdcu_ctx *C;

struct sleep_arg {
    RDCU_HOST *h;
    unsigned long ms;
    unsigned long r;
    unsigned long t0, t1;
};
static unsigned long sleep_fn(void *a)
{
    struct sleep_arg *s = (struct sleep_arg *)a;
    volatile unsigned long local = 0x1234ABCDUL;
    s->t0 = now_us;
    s->r = RdcuSvcSleep(s->h, s->ms);
    s->t1 = now_us;
    return local == 0x1234ABCDUL ? 7UL : 99UL;  /* a local kept across a park */
}

/* ---- the cases ---- */

static void t_xchg(void)
{
    volatile RDCU_U32 w = 5;
    cas = "the exchange";
    CHECK(RdcuSvcAtomicXchg(&w, 9) == 5 && w == 9, "returns the old value and stores the new");
    CHECK(RdcuSvcAtomicXchg(&w, 0xFFFFFFFFUL) == 9 && w == 0xFFFFFFFFUL, "all ones stored");
    CHECK(RdcuSvcAtomicXchg(&w, 0) == 0xFFFFFFFFUL && w == 0, "zero stored");
}

static void t_clock(void)
{
    struct rdcu_tsv_fine f = { 0, 0 };
    RDCU_U32 lo, hi, cpu = 77, l2, h2;
    cas = "the clock";
    reset();
    CHECK(RdcuSvcClockMs() == 5000, "the milliseconds are the host's");
    rdcu_tsv_fine(&f, 0xFFFFFFF0UL, &lo, &hi);
    CHECK(lo == 0xFFFFFFF0UL && hi == 0, "below the wrap");
    rdcu_tsv_fine(&f, 0xFFFFFFF0UL, &lo, &hi);
    CHECK(hi == 0, "the same reading counts no wrap");
    rdcu_tsv_fine(&f, 0x10, &lo, &hi);
    CHECK(lo == 0x10 && hi == 1, "across the wrap: the high word up by one");
    rdcu_tsv_fine(&f, 0x20, &lo, &hi);
    CHECK(hi == 1, "after it, kept");
    rdcu_tsv_fine(&f, 0x05, &lo, &hi);
    CHECK(hi == 2, "a second wrap");
    /* the service over the time base */
    ticks_val = 0xFFFFFF00UL;
    RdcuSvcClockFine(&lo, &hi, &cpu);
    h2 = hi;
    ticks_val = 0x100;
    RdcuSvcClockFine(&l2, &hi, &cpu);
    CHECK(l2 == 0x100 && hi == h2 + 1 && cpu == 0, "RdcuSvcClockFine across the time base's wrap, processor 0");
    ticks_val = 0x200;
    RdcuSvcClockFine(&l2, &hi, RDCU_NULL);
    CHECK(hi == h2 + 1 && l2 == 0x200, "no processor asked");
    khz_val = 1193;
    CHECK(rdcu_tsv_fine_rate() == 1194, "the rate rounded up: never fast");
    khz_val = 1000;
    CHECK(rdcu_tsv_fine_rate() == 1001, "a whole rate one more");
    RdcuSvcStall(30);
    CHECK(stalls == 1 && stall_us == 30, "the stall is the host's");
}

static void t_ctx(void)
{
    struct rdcu_ctx *a, *b;
    struct sleep_arg sa, sb;
    struct rdcu_ctx_stats st;
    unsigned long r = 0;
    cas = "the contexts";
    reset();
    a = rdcu_ctx_new(8192);
    b = rdcu_ctx_new(100);
    CHECK(a != 0 && b != 0, "made from the heap");
    rdcu_ctx_stats(b, &st);
    CHECK(st.bytes == RDCU_CTX_STACK_MIN, "a stack below the least made the least");
    CHECK(rdcu_ctx_free(b) == 1, "an idle context given back");
    b = rdcu_ctx_new(8192);
    CHECK(rdcu_ctx_run(a, 0, 0, &r) == RDCU_CTX_REFUSED, "no function, nothing run");
    CHECK(rdcu_ctx_run(a, other_fn, 0, &r) == RDCU_CTX_DONE && other_ran == 1 && r == 0, "a call run to its end");
    CHECK(rdcu_ctx_current() == 0, "no context after the run");
    /* two contexts parked at once, each resumed on its own stack */
    rdcu_tsv_init(RDCU_TSV_H(&H), RDCU_TSV_CM, 0, a);
    {
        static RDCU_TSV_HOST H2;
        rdcu_tsv_init(RDCU_TSV_H(&H2), RDCU_TSV_CM, 0, b);
        sa.h = RDCU_TSV_H(&H); sa.ms = 5;
        sb.h = RDCU_TSV_H(&H2); sb.ms = 2;
        budget_us = 0;                  /* spent: every wait parks */
        CHECK(rdcu_ctx_run(a, sleep_fn, &sa, &r) == RDCU_CTX_PARKED, "the first parks");
        CHECK(rdcu_ctx_run(b, sleep_fn, &sb, &r) == RDCU_CTX_PARKED, "the second parks");
        CHECK(rdcu_ctx_parked(a) && rdcu_ctx_parked(b), "both parked");
        CHECK(rdcu_ctx_not_before(a) == 5000 + 5 + 1 && rdcu_ctx_not_before(b) == 5000 + 2 + 1,
              "each parked until its end, one step past");
        CHECK(rdcu_ctx_free(a) == 0, "a parked context is not freed");
        now_us = 5003000UL;
        CHECK(rdcu_ctx_run(b, 0, 0, &r) == RDCU_CTX_DONE && r == 7 && sb.r == RDCU_WAIT_ELAPSED,
              "the second resumed first, its local kept");
        CHECK(rdcu_ctx_parked(a), "the first still parked");
        CHECK(rdcu_ctx_run(a, 0, 0, &r) == RDCU_CTX_PARKED, "resumed early, it parks again");
        now_us = 5006000UL;
        CHECK(rdcu_ctx_run(a, other_fn, 0, &r) == RDCU_CTX_DONE && r == 7 && sa.r == RDCU_WAIT_ELAPSED,
              "resumed when due, the function named ignored");
        CHECK(sa.t1 - sa.t0 >= 5000 && sb.t1 - sb.t0 >= 2000, "neither ended early");
        CHECK(H.Parks >= 2 && H2.Parks >= 1, "the parks counted");
    }
    rdcu_ctx_stats(a, &st);
    CHECK(st.used > 0 && st.used < st.bytes && st.canary_bad == 0, "the stack's use measured, its bottom untouched");
    CHECK(st.runs == 2 && st.resumes == 2 && st.parks == 2, "runs, resumes and parks counted");
    CHECK(rdcu_ctx_park(1) == 0, "no park off every context");
    CHECK(rdcu_ctx_free(a) == 1 && rdcu_ctx_free(b) == 1 && heap_live == 0, "given back");
}

/* a function that writes into its context's bottom 64 bytes: the canary sees it */
static unsigned long deep_fn(void *a)
{
    volatile unsigned long *lo = (volatile unsigned long *)a;
    lo[3] = 0;
    return 5;
}
static void t_canary(void)
{
    struct rdcu_ctx_stats st;
    struct rdcu_ctx *c;
    unsigned long r;
    cas = "the canary";
    reset();
    c = rdcu_ctx_new(4096);
    rdcu_ctx_stats(c, &st);
    CHECK(rdcu_ctx_run(c, deep_fn, (void *)st.lo, &r) == RDCU_CTX_DONE && r == 5, "run");
    rdcu_ctx_stats(c, &st);
    CHECK(st.canary_bad == 1, "the bottom's write seen after the run");
    CHECK(st.used == st.bytes - 12, "its use measured from the lowest dword written");
    rdcu_ctx_free(c);
}

static unsigned long wait_cancel_at, nested_seen;
static void cancel_hook(void)
{
    if (wait_cancel_at && now_us >= wait_cancel_at) RdcuSvcWaitCancel(RDCU_TSV_H(&H), RDCU_CANCEL_GONE);
}

static void t_sleep(void)
{
    struct sleep_arg s;
    unsigned long r = 0, d0;
    cas = "the sleep";
    reset();
    C = rdcu_ctx_new(8192);
    other_ctx = rdcu_ctx_new(4096);
    rdcu_tsv_init(RDCU_TSV_H(&H), RDCU_TSV_CM, 0x0800, C);
    /* the cancel word set: at once, no stall, never parked */
    budget_us = 0;
    H.Cancel = RDCU_CANCEL_STOPPING;
    s.h = RDCU_TSV_H(&H); s.ms = 10;
    CHECK(rdcu_ctx_run(C, sleep_fn, &s, &r) == RDCU_CTX_DONE && s.r == RDCU_WAIT_CANCELLED && stalls == 0,
          "stopping: cancelled at once, not parked");
    H.Cancel = 0;
    /* no time asked */
    s.ms = 0;
    CHECK(rdcu_ctx_run(C, sleep_fn, &s, &r) == RDCU_CTX_DONE && s.r == RDCU_WAIT_ELAPSED && stalls == 0,
          "0 ms: elapsed at once");
    /* within the budget: stalls with the deferred run between them, on the handle's stack */
    budget_us = 0xFFFFFFFFUL;
    now_us = 5000900UL;                 /* 0.9 ms into the millisecond: the end one step past */
    s.ms = 1;
    CHECK(rdcu_ctx_run(C, sleep_fn, &s, &r) == RDCU_CTX_DONE && s.r == RDCU_WAIT_ELAPSED, "elapsed inline");
    CHECK(s.t1 - s.t0 >= 1000, "never early, from inside a millisecond");
    CHECK(deferred_runs > 0 && deferred_runs == stalls, "the deferred run between every two stalls");
    CHECK(deferred_on == C, "the deferred run on the handle's own stack");
    CHECK(deferred_nested_refused == (int)deferred_runs && other_ran == 0, "no handle's entry from inside it");
    CHECK(H.Parks == 0 && H.OffContext == 0, "not parked, on its context");
    /* past the budget: parked, resumed when due */
    d0 = deferred_runs;
    call_t0 = now_us;
    budget_us = 200;
    s.ms = 3;
    CHECK(rdcu_ctx_run(C, sleep_fn, &s, &r) == RDCU_CTX_PARKED, "parked past the budget");
    CHECK(now_us - call_t0 >= 200 && now_us - call_t0 < 300, "after the budget, not before");
    CHECK(deferred_runs > d0, "the deferred run within the budget");
    call_t0 = now_us;
    CHECK(rdcu_ctx_run(C, 0, 0, &r) == RDCU_CTX_PARKED, "a later call before the end parks again");
    now_us = rdcu_ctx_not_before(C) * 1000UL;
    call_t0 = now_us;
    CHECK(rdcu_ctx_run(C, 0, 0, &r) == RDCU_CTX_DONE && s.r == RDCU_WAIT_ELAPSED && r == 7, "ended when due");
    CHECK(s.t1 - s.t0 >= 3000, "at least the time asked");
    /* the cancel word while parked: woken, cancelled */
    call_t0 = now_us;
    s.ms = 50;
    CHECK(rdcu_ctx_run(C, sleep_fn, &s, &r) == RDCU_CTX_PARKED, "parked");
    H.Wake = 0;
    RdcuSvcWaitCancel(RDCU_TSV_H(&H), RDCU_CANCEL_GONE);
    CHECK(H.Wake == 1 && H.Cancel == RDCU_CANCEL_GONE, "the cancel word wakes the handle");
    CHECK(rdcu_ctx_run(C, 0, 0, &r) == RDCU_CTX_DONE && s.r == RDCU_WAIT_CANCELLED, "resumed, cancelled before its end");
    /* the cancel word set inside a deferred run of an inline wait */
    H.Cancel = 0;
    budget_us = 0xFFFFFFFFUL;
    wait_cancel_at = now_us + 1500;
    deferred_hook = cancel_hook;
    s.ms = 20;
    CHECK(rdcu_ctx_run(C, sleep_fn, &s, &r) == RDCU_CTX_DONE && s.r == RDCU_WAIT_CANCELLED &&
          s.t1 - s.t0 < 2000, "cancelled from a deferred run: ended at once");
    deferred_hook = 0;
    H.Cancel = 0;
    /* off its context: stalls to the end, never parks */
    budget_us = 0;
    s.ms = 2;
    (void)sleep_fn(&s);
    CHECK(s.r == RDCU_WAIT_ELAPSED && s.t1 - s.t0 >= 2000 && H.OffContext == 1, "off its context: stalled, counted");
    /* another handle's context: not its own */
    {
        static RDCU_TSV_HOST H3;
        rdcu_tsv_init(RDCU_TSV_H(&H3), RDCU_TSV_CM, 0, other_ctx);
        s.h = RDCU_TSV_H(&H3);
        s.ms = 1;
        other_ctx = 0;
        CHECK(rdcu_ctx_run(C, sleep_fn, &s, &r) == RDCU_CTX_DONE && H3.OffContext == 1 && H3.Parks == 0,
              "on another handle's context: never parked");
        other_ctx = H3.Ctx;
    }
#if !defined(RDCU_ON_CONTRACT)
    /* on the contract a call with no handle is the host's one set's, not this unit's */
    CHECK(RdcuSvcSleep(RDCU_NULL, 5) == RDCU_WAIT_CANCELLED, "no handle: cancelled");
#endif
    rdcu_ctx_free(C);
    rdcu_ctx_free(other_ctx);
    other_ctx = 0;
    (void)nested_seen;
}

static void t_cancel(void)
{
    cas = "the cancel word";
    reset();
    rdcu_tsv_init(RDCU_TSV_H(&H), RDCU_TSV_CM, 0, 0);
    CHECK(RdcuSvcWaitCancelled(RDCU_TSV_H(&H)) == RDCU_CANCEL_NONE, "none at first");
    RdcuSvcWaitCancel(RDCU_TSV_H(&H), RDCU_CANCEL_STOPPING);
    CHECK(RdcuSvcWaitCancelled(RDCU_TSV_H(&H)) == RDCU_CANCEL_STOPPING, "stopping");
    RdcuSvcWaitCancel(RDCU_TSV_H(&H), RDCU_CANCEL_GONE);
    CHECK(RdcuSvcWaitCancelled(RDCU_TSV_H(&H)) == RDCU_CANCEL_GONE, "gone replaces stopping");
    RdcuSvcWaitCancel(RDCU_TSV_H(&H), RDCU_CANCEL_STOPPING);
    CHECK(RdcuSvcWaitCancelled(RDCU_TSV_H(&H)) == RDCU_CANCEL_GONE, "stopping never replaces gone");
    RdcuSvcWaitCancel(RDCU_TSV_H(&H), 7);
    CHECK(RdcuSvcWaitCancelled(RDCU_TSV_H(&H)) == RDCU_CANCEL_GONE, "no other reason taken");
    rdcu_tsv_init(RDCU_TSV_H(&H), RDCU_TSV_CM, 0, 0);
    RdcuSvcWaitCancel(RDCU_TSV_H(&H), 7);
    CHECK(RdcuSvcWaitCancelled(RDCU_TSV_H(&H)) == RDCU_CANCEL_NONE, "no other reason taken, from none");
    H.Wake = 0;
    RdcuSvcWakeWork(RDCU_TSV_H(&H));
    CHECK(H.Wake == 1, "the wake recorded");
#if !defined(RDCU_ON_CONTRACT)
    /* on the contract a call with no handle is the host's one set's, not this unit's */
    CHECK(RdcuSvcWaitCancelled(RDCU_NULL) == RDCU_CANCEL_GONE, "no handle reads gone");
#endif
}

static void t_cfg(void)
{
    RDCU_U8 b[16];
    RDCU_U32 mv, ports[17], i;
    unsigned long port = RDCU_PLT_LOC(0, 0x1C, 0), below = RDCU_PLT_LOC(5, 0, 0), deep = RDCU_PLT_LOC(7, 1, 0);
    unsigned long out8 = RDCU_PLT_LOC(8, 0, 0), out4 = RDCU_PLT_LOC(4, 0, 0), nhi = RDCU_PLT_LOC(0x0A, 0, 0);
    static RDCU_TSV_HOST HP;
    cas = "configuration space";
    reset();
    fn_add(nhi);
    put32(nhi, 0, 0x15EB8086UL);
    put32(nhi, 0x10, 0xE0000000UL);
    fn_add(port);
    put32(port, 0x18, 0x00070500UL);    /* secondary 5, subordinate 7 */
    fn_add(below);
    put32(below, 0, 0x12345678UL);
    fn_add(deep);
    fn_add(out8);
    fn_add(out4);
    /* the connection manager's own function */
    rdcu_tsv_init(RDCU_TSV_H(&H), RDCU_TSV_CM, nhi, 0);
    memset(b, 0xEE, sizeof(b));
    CHECK(RdcuSvcPciRead(RDCU_TSV_H(&H), 0, b, 4, &mv) == RDCU_OK && mv == 4 && b[0] == 0x86 && b[3] == 0x15, "a dword of its own");
    CHECK(RdcuSvcPciRead(RDCU_TSV_H(&H), 1, b, 6, &mv) == RDCU_OK && mv == 6 && b[0] == 0x80 && b[1] == 0xEB && b[2] == 0x15,
          "an unaligned run of bytes");
    CHECK(cfg_bad == 0, "every access aligned to its width");
    memset(b, 0xEE, sizeof(b));
    CHECK(RdcuSvcPciRead(RDCU_TSV_H(&H), 0xFE, b, 4, &mv) == RDCU_E_PARAM && mv == 0 && b[0] == 0 && b[3] == 0,
          "past FFh: refused, the buffer zeroed");
    b[0] = 0x46; b[1] = 0x01;
    CHECK(RdcuSvcPciWrite(RDCU_TSV_H(&H), 4, b, 2, &mv) == RDCU_OK && mv == 2 && (get32(nhi, 4) & 0xFFFF) == 0x0146, "a word written");
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&H), 5, 0, 0, 0, b, 4, &mv) == RDCU_E_NOT_SUPPLIED && mv == 0, "no route to another function");
    CHECK(RdcuSvcPciWriteAt(RDCU_TSV_H(&H), 0, 0, 0, 0, RDCU_NULL, 0, &mv) == RDCU_E_NOT_SUPPLIED, "no route, the call of no length");
    H.Cancel = RDCU_CANCEL_GONE;
    CHECK(RdcuSvcPciRead(RDCU_TSV_H(&H), 0, b, 4, &mv) == RDCU_E_GONE && b[0] == 0, "gone: nothing read");
    cfg_writes = 0;
    CHECK(RdcuSvcPciWrite(RDCU_TSV_H(&H), 4, b, 2, &mv) == RDCU_E_GONE && cfg_writes == 0, "gone: nothing written");
    /* the hot plug's grant and its reach */
    rdcu_tsv_init(RDCU_TSV_H(&HP), RDCU_TSV_HP, 0, 0);
    for (i = 0; i < 17; i++) ports[i] = i;
    CHECK(rdcu_tsv_grant(RDCU_TSV_H(&HP), ports, 17) == RDCU_E_PARAM && HP.PortCount == 0, "17 ports refused");
    CHECK(rdcu_tsv_grant(RDCU_TSV_H(&H), ports, 1) == RDCU_E_PARAM, "no grant to a connection manager's handle");
    CHECK(RdcuSvcPciWriteAt(RDCU_TSV_H(&HP), 0, 0, 0, 0, RDCU_NULL, 0, &mv) == RDCU_OK, "the route answered with no port granted");
    ports[0] = port;
    CHECK(rdcu_tsv_grant(RDCU_TSV_H(&HP), ports, 1) == RDCU_OK, "one port granted");
    CHECK(RdcuSvcPciRead(RDCU_TSV_H(&HP), 0, b, 4, &mv) == RDCU_E_NOT_SUPPLIED, "no function of its own");
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 5, 0, 0, 0, b, 4, &mv) == RDCU_OK && mv == 4 && b[0] == 0x78, "the secondary bus read");
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 7, 1, 0, 0, b, 4, &mv) == RDCU_OK, "the subordinate bus read");
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 0, 0x1C, 0, 0x18, b, 4, &mv) == RDCU_OK && b[1] == 5, "the port itself read");
    memset(b, 0xEE, sizeof(b));
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 8, 0, 0, 0, b, 4, &mv) == RDCU_E_PARAM && mv == 0 && b[0] == 0, "past the subordinate: refused, zeroed");
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 4, 0, 0, 0, b, 4, &mv) == RDCU_E_PARAM, "below the secondary: refused");
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 0, 0x0A, 0, 0, b, 4, &mv) == RDCU_E_PARAM, "a function beside the port: refused");
    cfg_writes = 0;
    b[0] = 0x55;
    CHECK(RdcuSvcPciWriteAt(RDCU_TSV_H(&HP), 8, 0, 0, 0x3C, b, 1, &mv) == RDCU_E_PARAM && cfg_writes == 0, "no write outside the reach");
    CHECK(RdcuSvcPciWriteAt(RDCU_TSV_H(&HP), 5, 0, 0, 0x3C, b, 1, &mv) == RDCU_OK && mv == 1 && fns[find(below)].cfg[0x3C] == 0x55,
          "a byte written below the port");
    CHECK(RdcuSvcPciWriteAt(RDCU_TSV_H(&HP), 5, 0, 0, 0x3C, b, 3, &mv) == RDCU_E_PARAM, "a length of 3 refused");
    CHECK(RdcuSvcPciWriteAt(RDCU_TSV_H(&HP), 5, 0, 0, 0x3E, b, 4, &mv) == RDCU_E_PARAM, "an unaligned dword refused");
    CHECK(RdcuSvcPciWriteAt(RDCU_TSV_H(&HP), 5, 0x20, 0, 0, b, 4, &mv) == RDCU_E_PARAM, "a device past 31 refused");
    /* a dock below an empty port: its buses lie past the PCI BIOS's last */
    pci_last = 0;
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 6, 0, 0, 0, b, 4, &mv) == RDCU_OK && pci_last == 0,
          "a bus past the PCI BIOS's last: reached, nothing there, the last bus kept");
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 5, 0, 0, 0, b, 4, &mv) == RDCU_OK && b[0] == 0x78 && pci_last == 5,
          "a function past the PCI BIOS's last: read, the last bus raised to it");
    pci_last = 0;
    b[0] = 0x66;
    CHECK(RdcuSvcPciWriteAt(RDCU_TSV_H(&HP), 5, 0, 0, 0x3C, b, 1, &mv) == RDCU_OK && pci_last == 5,
          "and written, the last bus raised");
    pci_last = 0;
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 8, 0, 0, 0, b, 4, &mv) == RDCU_E_PARAM && pci_last == 0,
          "past the port's subordinate: still refused");
    pci_last = 255;
    /* the port's bus numbers read as they stand */
    put32(port, 0x18, 0x00080500UL);
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 8, 0, 0, 0, b, 4, &mv) == RDCU_OK, "the subordinate raised: reached");
    put32(port, 0x18, 0x00080000UL);
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 5, 0, 0, 0, b, 4, &mv) == RDCU_E_PARAM, "no secondary bus: nothing below");
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 0, 0x1C, 0, 0, b, 4, &mv) == RDCU_OK, "the port still reached");
    /* a granted port that reads all ones (gone): nothing below it */
    ports[1] = RDCU_PLT_LOC(0, 0x1D, 0);
    CHECK(rdcu_tsv_grant(RDCU_TSV_H(&HP), ports, 2) == RDCU_OK, "a second port granted");
    CHECK(RdcuSvcPciReadAt(RDCU_TSV_H(&HP), 0xFF, 0, 0, 0, b, 4, &mv) == RDCU_E_PARAM, "nothing below a port that reads all ones");
    CHECK(HP.Refused >= 8, "the refusals counted");
    CHECK(cfg_bad == 0, "every access the model saw aligned");
}

static void t_mem(void)
{
    RDCU_DEVADDR d = 1;
    void *p;
    static RDCU_TSV_HOST HD;
    cas = "memory";
    reset();
    p = RdcuSvcMemAlloc(100);
    CHECK(p != 0 && heap_live == 1, "from the heap");
    RdcuSvcMemFree(p);
    RdcuSvcMemFree(RDCU_NULL);
    CHECK(heap_live == 0, "given back, NULL ignored");
    CHECK(rdcu_tsv_dma_align(100, 16, 0x10000UL) == 4096, "a small block: a page");
    CHECK(rdcu_tsv_dma_align(4096, 16, 0x10000UL) == 4096, "a page: a page");
    CHECK(rdcu_tsv_dma_align(4097, 16, 0x10000UL) == 8192, "past a page: aligned to two");
    CHECK(rdcu_tsv_dma_align(20000, 16, 0x10000UL) == 32768, "20,000 bytes: aligned to 32 KB, inside 64 KB");
    CHECK(rdcu_tsv_dma_align(0x10000UL, 16, 0x10000UL) == 0x10000UL, "the boundary's own size");
    CHECK(rdcu_tsv_dma_align(0x10001UL, 16, 0x10000UL) == 0, "past the boundary: none");
    CHECK(rdcu_tsv_dma_align(100, 8192, 0) == 8192, "a larger align kept");
    CHECK(rdcu_tsv_dma_align(100, 24, 0) == 0 && rdcu_tsv_dma_align(100, 16, 0x3000) == 0, "not a power of two: none");
    CHECK(rdcu_tsv_dma_align(0, 16, 0) == 0, "no bytes: none");
    rdcu_tsv_init(RDCU_TSV_H(&HD), RDCU_TSV_CM, 0, 0);
    p = RdcuSvcDmaAlloc(RDCU_TSV_H(&HD), 20000, 16, 0x10000UL, &d);
    CHECK(p != 0 && dma_align_asked == 32768 && (d & 32767) == 0 && d != 1, "a block aligned to 32 KB, its address given");
    CHECK((d & ~0xFFFFUL) == ((d + 20000 - 1) & ~0xFFFFUL), "inside one 64 KB span");
    CHECK(RdcuSvcDmaAlloc(RDCU_TSV_H(&HD), 0x20000UL, 16, 0x10000UL, &d) == 0 && d == 0, "larger than the boundary: none");
    dma_frees = 0;
    RdcuSvcDmaFree(RDCU_TSV_H(&HD), p, 20000);
    CHECK(dma_frees == 1, "given back");
    kept_calls = 0;
    RdcuSvcDmaKeep(RDCU_TSV_H(&HD));
    CHECK(kept_calls == 1 && HD.DmaKept == 1, "kept: the host told");
    RdcuSvcDmaFree(RDCU_TSV_H(&HD), p, 20000);
    CHECK(dma_frees == 1, "a kept handle's block never given back");
    CHECK(RdcuSvcDmaAlloc(RDCU_TSV_H(&HD), 100, 16, 0, &d) == 0, "nothing more for a kept handle");
}

static void t_reg_log(void)
{
    volatile void *w;
    cas = "registers and the log";
    reset();
    w = rdcu_plt_map(0xE0000000UL, 0x40000UL);
    RdcuSvcRegWrite32(w, 8, 0xA5A5A5A5UL);
    CHECK(regs[2] == 0xA5A5A5A5UL && RdcuSvcRegRead32(w, 8) == 0xA5A5A5A5UL, "the window's dword at its offset");
    log_lines = 0;
    CHECK(RdcuSvcLogLine("cm: start 00000001") == RDCU_TRUE && log_lines == 1 &&
          strcmp(log_last, "cm: start 00000001") == 0, "a line taken whole");
    log_take = 0;
    CHECK(RdcuSvcLogLine("cm: x") == RDCU_FALSE, "a line dropped answered so");
    CHECK(RdcuSvcLogLine(RDCU_NULL) == RDCU_FALSE, "no line");
}

/* Built on the contract with tsvfwd.c (question 919): a handle of this kind
   reaches rdcutsv.c's own names, a controller's does not, and a handle is
   told by its first four bytes alone */
static void t_one_set(void)
{
    static RDCU_TSV_HOST HF;
    unsigned char b[8];
    cas = "one service set";
    CHECK(rdcu_tsv_is(RDCU_NULL) == 0, "no handle is none of these");
    rdcu_tsv_init(RDCU_TSV_H(&HF), RDCU_TSV_CM, 0x0100UL, 0);
    CHECK(rdcu_tsv_is(RDCU_TSV_H(&HF)) == 1, "a handle of this host's kind told");
    memset(b, 0, sizeof(b));
    b[0] = 0x52; b[1] = 0x54; b[2] = 0x53;
    CHECK(rdcu_tsv_is((RDCU_HOST *)(void *)b) == 0, "three bytes of the magic are not it");
    b[3] = 0x56;
    CHECK(rdcu_tsv_is((RDCU_HOST *)(void *)b) == 1, "the four bytes are");
#if defined(RDCU_ON_CONTRACT)
    {
        extern unsigned long tsvfwd_ctl;
        extern struct RdcuHost tsvfwd_ctl_host;
        RDCU_HOST *ctl = &tsvfwd_ctl_host;
        unsigned long n = tsvfwd_ctl;
        CHECK(rdcu_tsv_is(ctl) == 0, "a controller's record is not one of these");
        RdcuSvcWakeWork(ctl);
        (void)RdcuSvcSleep(ctl, 1);
        (void)RdcuSvcWaitCancelled(ctl);
        CHECK(tsvfwd_ctl == n + 3 && HF.Wake == 0, "a controller's calls go to its own path");
        RdcuSvcWakeWork(RDCU_TSV_H(&HF));
        CHECK(tsvfwd_ctl == n + 3 && HF.Wake == 1, "this kind's call reaches rdcutsv.c");
    }
#endif
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    t_one_set();
    t_xchg();
    t_clock();
    t_ctx();
    t_canary();
    t_sleep();
    t_cancel();
    t_cfg();
    t_mem();
    t_reg_log();
    printf("svcmodel: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
