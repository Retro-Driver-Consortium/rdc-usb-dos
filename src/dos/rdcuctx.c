/* rdcuctx.c - RDCUCORE.BIN: the work contexts on which the handles of
   rdc-usb-core's rdcutbt.h run, a stack each (design record 0034, section
   3.2; question 821, and question 875 as built).

   Written new in rdc-usb-dos; not from WINUSB. rdcuusb.c's work stack of the
   seam worker was the model (record 0002, sections 4.2 and 4.3): the same
   switch, rdcuswt.asm's rdcu_switch, and the same frame for a fresh stack;
   here one record per context instead of one static stack, and a body that
   runs the function each run names. Plain C over rdcuplt.h: compiled with
   src/dos for the image, and for the build host against
   tests/dos-host/svcmodel.c with the switch assembled from rdcuswt.asm. */
#include "rdcuplt.h"

#if !defined(__WATCOMC__) && !defined(__cdecl)
#define __cdecl                         /* a host test's compiler: its one convention */
#endif

void __cdecl rdcu_switch(unsigned long *save, unsigned long sp);   /* rdcuswt.asm */
void __cdecl rdcu_ctx_start(void);                                 /* rdcuswt.asm: a fresh context's thunk */
void __cdecl rdcu_ctx_body(struct rdcu_ctx *c);                    /* called by it */

#define CTX_MAGIC   0x58544352UL        /* 'RCTX' */
#define CTX_FILL    0x5A5A5A5AUL
#define CTX_CANARY  16                  /* the bottom 64 bytes, looked at after each run */

enum { C_NEW, C_IDLE, C_RUNNING, C_PARKED };

struct rdcu_ctx {
    unsigned long magic;
    unsigned long state;
    unsigned long sp;                   /* the context's ESP while idle or parked */
    unsigned long caller_sp;            /* its run's caller's ESP while it runs */
    unsigned long not_before;           /* the parked wait's end, ms */
    rdcu_ctx_fn fn;
    void *arg;
    unsigned long ret;
    unsigned long *stack;               /* its lowest dword */
    unsigned long words;
    void *block;                        /* what rdcu_plt_alloc gave */
    unsigned long runs, resumes, parks, canary_bad;
};

static struct rdcu_ctx *cur;            /* the context whose call runs now */


struct rdcu_ctx *rdcu_ctx_new(unsigned long stack_bytes)
{
    struct rdcu_ctx *c;
    unsigned long words, i, a;
    void *b;
    if (stack_bytes < RDCU_CTX_STACK_MIN) stack_bytes = RDCU_CTX_STACK_MIN;
    if (stack_bytes > 0x100000UL) return 0;
    words = (stack_bytes + 15UL) / 16UL * 4UL;
    b = rdcu_plt_alloc(sizeof(struct rdcu_ctx) + words * 4UL + 16UL);
    if (b == 0) return 0;
    c = (struct rdcu_ctx *)b;
    c->block = b;
    a = ((unsigned long)(c + 1) + 15UL) & ~15UL;
    c->stack = (unsigned long *)a;
    c->words = words;
    for (i = 0; i < words; i++) c->stack[i] = CTX_FILL;
    c->state = C_NEW;
    c->magic = CTX_MAGIC;
    return c;
}

int rdcu_ctx_free(struct rdcu_ctx *c)
{
    if (c == 0 || c->magic != CTX_MAGIC || c->state == C_RUNNING || c->state == C_PARKED) return 0;
    c->magic = 0;
    rdcu_plt_free(c->block);
    return 1;
}

static void canary(struct rdcu_ctx *c)
{
    int i;
    for (i = 0; i < CTX_CANARY; i++)
        if (c->stack[i] != CTX_FILL) {
            c->canary_bad++;
            return;
        }
}

/* The body of every context: each run's function, then back to the run's
   caller with the context idle, where the next run takes it up again. */
void __cdecl rdcu_ctx_body(struct rdcu_ctx *c)
{
    for (;;) {
        c->ret = c->fn(c->arg);
        c->state = C_IDLE;
        rdcu_switch(&c->sp, c->caller_sp);
    }
}

/* A fresh stack: the frame rdcu_switch pops (EFLAGS, EDI, ESI, EBX, EBP)
   with the context in EBX, and the thunk as its return address, placed so
   that the body is entered as a call from a stack aligned to 16 */
static void fresh(struct rdcu_ctx *c)
{
    unsigned long *p = c->stack + c->words;
    *--p = 0;
    *--p = 0;
    *--p = 0;                           /* above the return address: nothing */
    *--p = (unsigned long)rdcu_ctx_start;
    *--p = 0;                           /* EBP */
    *--p = (unsigned long)c;            /* EBX: the thunk's argument */
    *--p = 0;                           /* ESI */
    *--p = 0;                           /* EDI */
    *--p = 2;                           /* EFLAGS: IF and DF clear */
    c->sp = (unsigned long)p;
}

int rdcu_ctx_run(struct rdcu_ctx *c, rdcu_ctx_fn fn, void *arg, unsigned long *ret)
{
    if (c == 0 || c->magic != CTX_MAGIC || cur != 0 || c->state == C_RUNNING) return RDCU_CTX_REFUSED;
    if (c->state == C_PARKED) {
        c->resumes++;
    } else {
        if (fn == 0) return RDCU_CTX_REFUSED;
        c->fn = fn;
        c->arg = arg;
        if (c->state == C_NEW) fresh(c);
        c->runs++;
    }
    c->state = C_RUNNING;
    cur = c;
    rdcu_switch(&c->caller_sp, c->sp);
    /* back on the caller's stack: the call ended or parked */
    cur = 0;
    canary(c);
    if (c->state == C_PARKED) return RDCU_CTX_PARKED;
    if (ret != 0) *ret = c->ret;
    return RDCU_CTX_DONE;
}

struct rdcu_ctx *rdcu_ctx_current(void)
{
    return cur;
}

int rdcu_ctx_park(unsigned long not_before)
{
    struct rdcu_ctx *c = cur;
    if (c == 0) return 0;
    c->not_before = not_before;
    c->state = C_PARKED;
    c->parks++;
    rdcu_switch(&c->sp, c->caller_sp);
    /* resumed by a later run, which set cur and the state */
    return 1;
}

int rdcu_ctx_parked(const struct rdcu_ctx *c)
{
    return c != 0 && c->magic == CTX_MAGIC && c->state == C_PARKED;
}

unsigned long rdcu_ctx_not_before(const struct rdcu_ctx *c)
{
    return c != 0 ? c->not_before : 0;
}

void rdcu_ctx_stats(const struct rdcu_ctx *c, struct rdcu_ctx_stats *s)
{
    unsigned long i;
    s->bytes = c->words * 4UL;
    s->lo = (unsigned long)c->stack;
    for (i = 0; i < c->words && c->stack[i] == CTX_FILL; i++)
        ;
    s->used = (c->words - i) * 4UL;
    s->runs = c->runs;
    s->resumes = c->resumes;
    s->parks = c->parks;
    s->canary_bad = c->canary_bad;
}

/* ---- the exchange: the 386's XCHG with a memory operand, locked by the
   processor itself, which orders the stores before it and the loads after
   it (Intel's 386 manual, XCHG; rdcuhost.h's full barrier) ---- */

#if defined(__WATCOMC__)
/* inline by the pragma; a call through it is not moved across by the
   compiler, which takes memory as changed by an auxiliary function that
   does not say otherwise */
unsigned long tsv_xchg_op(volatile unsigned long *p, unsigned long v);
#pragma aux tsv_xchg_op = "xchg [edx],eax" parm [edx] [eax] value [eax] modify exact [eax];
#elif defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
static unsigned long tsv_xchg_op(volatile unsigned long *p, unsigned long v)
{
    __asm__ __volatile__("xchgl %0, %1" : "+r"(v), "+m"(*p) : : "memory");
    return v;
}
#else
#error rdcuctx.c: no exchange for this compiler
#endif

/* the exchange for a unit outside this one (question 919; record 0055: in the base,
   which serves the controllers with the Thunderbolt part left out) */
unsigned long rdcu_tsv_xchg(volatile unsigned long *p, unsigned long v)
{
    return tsv_xchg_op(p, v);
}

/* the fine count of RdcuSvcClockFine (rdcutsv.h) */
void rdcu_tsv_fine(struct rdcu_tsv_fine *f, unsigned long ticks, unsigned long *lo, unsigned long *hi)
{
    if (ticks < f->last) f->hi++;
    f->last = ticks;
    *lo = ticks;
    *hi = f->hi;
}
