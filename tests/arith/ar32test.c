/* ar32test.c - the host test of the 64-bit arithmetic helpers (src/common/rdcuar32.asm)
   and of the image's own 64-bit arithmetic (src/dos/rdcuq64.c, rdcuqdiv.c), against
   the reference results tests/arith/arvec.py writes (design record 0005, section 4).

   Written new in rdc-usb-dos; test code, not a driver of this project.

   Built for the build host by Open Watcom 2's wcl386 (-bt=nt on Windows, -bt=linux on
   Linux) with rdcuar32.obj and ar32reg.obj linked before the host's C library, so that
   every 64-bit multiply, divide and shift the compiler calls here is answered by
   rdcuar32.asm, not by the library's helpers; the build reads the test's map to show
   that no module of the library's i8 family was linked. Each vector is checked twice:
   by the C operators, as wcc386 calls the helpers, and by ar32reg.asm's register-level
   call, which also shows that every register but the results is kept. Exit 0 when
   every check passes, 1 otherwise. */
#include <stdio.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef unsigned long long u64;
typedef long long s64;

#include "rdcuq64.c"
#include "rdcuqdiv.c"

struct ar64v { u64 a, b, mul, uq, ur, sq, sr; int bz; };
struct ar64s { u64 a; int n; u64 shl, shr, sar; };
struct arq { u64 a; u32 b; u64 mul, q; u32 m, d64, md; };
struct arqs { u64 a; int n; u64 shl, shr; };
#include "ar32vec.h"

#define N(x) (sizeof(x) / sizeof((x)[0]))

/* the helpers by their own names, as wcc386 calls them */
extern void __U8M(void);
extern void __I8M(void);
extern void __U8D(void);
extern void __I8D(void);
extern void __U8RS(void);
extern void __I8RS(void);
extern void __U8LS(void);
extern void __I8LS(void);
#pragma aux __U8M "*"
#pragma aux __I8M "*"
#pragma aux __U8D "*"
#pragma aux __I8D "*"
#pragma aux __U8RS "*"
#pragma aux __I8RS "*"
#pragma aux __U8LS "*"
#pragma aux __I8LS "*"

extern int __cdecl ar32_call(void (*fn)(void), u32 *r);

static unsigned long checks, fails;

static u32 lo(u64 v) { return (u32)v; }
static u32 hi(u64 v) { return (u32)(v >> 32); }

static void fail(const char *what, u64 a, u64 b, u64 got, u64 want)
{
    fails++;
    if (fails <= 40) {
        printf("FAIL %s(%08lX%08lX, %08lX%08lX): %08lX%08lX, expected %08lX%08lX\n", what,
            hi(a), lo(a), hi(b), lo(b), hi(got), lo(got), hi(want), lo(want));
    }
}

static void eq(const char *what, u64 a, u64 b, u64 got, u64 want)
{
    checks++;
    if (got != want) fail(what, a, b, got, want);
}

/* the register-level call: a in EDX:EAX, b in ECX:EBX, ESI, EDI and EBP set to marks;
   the results compared, every other register to what it was set to */
static void reg(const char *what, void (*fn)(void), u64 a, u64 b, u64 want, u64 want2, int div)
{
    u32 r[8];
    r[0] = lo(a); r[3] = hi(a);
    r[1] = lo(b); r[2] = hi(b);
    r[4] = 0x51515151UL; r[5] = 0xD1D1D1D1UL; r[6] = 0xB9B9B9B9UL; r[7] = 0;
    ar32_call(fn, r);
    eq(what, a, b, ((u64)r[3] << 32) | r[0], want);
    if (div) {
        eq(what, a, b, ((u64)r[2] << 32) | r[1], want2);
    } else {
        checks++;
        if (r[1] != lo(b) || r[2] != hi(b)) fail(what, a, b, ((u64)r[2] << 32) | r[1], b);
    }
    checks++;
    if (r[4] != 0x51515151UL || r[5] != 0xD1D1D1D1UL || r[6] != 0xB9B9B9B9UL || r[7] != 0) {
        fails++;
        printf("FAIL %s(%08lX%08lX, %08lX%08lX): ESI %08lX EDI %08lX EBP %08lX, ESP moved %ld\n",
            what, hi(a), lo(a), hi(b), lo(b), r[4], r[5], r[6], (long)r[7]);
    }
}

int main(void)
{
    unsigned i;
    for (i = 0; i < N(ar64); i++) {
        const struct ar64v *v = &ar64[i];
        s64 sa = (s64)v->a, sb = (s64)v->b;
        eq("u*", v->a, v->b, v->a * v->b, v->mul);
        eq("s*", v->a, v->b, (u64)(sa * sb), v->mul);
        reg("__U8M", __U8M, v->a, v->b, v->mul, 0, 0);
        reg("__I8M", __I8M, v->a, v->b, v->mul, 0, 0);
        if (v->bz) continue;
        eq("u/", v->a, v->b, v->a / v->b, v->uq);
        eq("u%", v->a, v->b, v->a % v->b, v->ur);
        reg("__U8D", __U8D, v->a, v->b, v->uq, v->ur, 1);
        eq("s/", v->a, v->b, (u64)(sa / sb), v->sq);
        eq("s%", v->a, v->b, (u64)(sa % sb), v->sr);
        reg("__I8D", __I8D, v->a, v->b, v->sq, v->sr, 1);
    }
    for (i = 0; i < N(ar64s); i++) {
        const struct ar64s *v = &ar64s[i];
        if (v->n < 64) {
            /* C defines a shift by less than the width only */
            eq("<<", v->a, v->n, v->a << v->n, v->shl);
            eq("u>>", v->a, v->n, v->a >> v->n, v->shr);
            eq("s>>", v->a, v->n, (u64)((s64)v->a >> v->n), v->sar);
        }
        reg("__U8LS", __U8LS, v->a, v->n, v->shl, 0, 0);
        reg("__I8LS", __I8LS, v->a, v->n, v->shl, 0, 0);
        reg("__U8RS", __U8RS, v->a, v->n, v->shr, 0, 0);
        reg("__I8RS", __I8RS, v->a, v->n, v->sar, 0, 0);
    }
    for (i = 0; i < N(arq); i++) {
        const struct arq *v = &arq[i];
        eq("rdcu_mul64", v->a, v->b, rdcu_mul64(v->a, v->b), v->mul);
        eq("rdcu_divq64", v->a, v->b, rdcu_divq64(v->a, v->b), v->q);
        eq("rdcu_mod64", v->a, v->b, rdcu_mod64(v->a, v->b), v->m);
        eq("rdcu_div64", v->a, v->b, rdcu_div64(v->a, v->b), v->d64);
        eq("rdcu_muldiv", v->a, v->b, rdcu_muldiv(lo(v->a), hi(v->a), v->b), v->md);
    }
    for (i = 0; i < N(arqs); i++) {
        const struct arqs *v = &arqs[i];
        eq("rdcu_shl64", v->a, (u64)(s64)v->n, rdcu_shl64(v->a, v->n), v->shl);
        eq("rdcu_shr64", v->a, (u64)(s64)v->n, rdcu_shr64(v->a, v->n), v->shr);
    }
    /* lo32 and hi32, the rest of rdcuq64.c */
    eq("lo32", 0x0123456789ABCDEFULL, 0, lo32(0x0123456789ABCDEFULL), 0x89ABCDEFUL);
    eq("hi32", 0x0123456789ABCDEFULL, 0, hi32(0x0123456789ABCDEFULL), 0x01234567UL);
    printf("ar32: %lu checks, %lu failures\n", checks, fails);
    return fails ? 1 : 0;
}
