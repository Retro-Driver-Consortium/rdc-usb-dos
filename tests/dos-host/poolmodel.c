/* poolmodel.c - src/dos/rdcuos.c's pool, at every size the switch /POOL:n can
   give it (design record 0002, section 2; roadmap task 1.15).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2 and rdc-usb-core's src/include, with
   rdcuos.c itself, and run by scripts\build.ps1 -Target src; a failure stops
   the build. The services of rdcuos.c that are not the pool's are linked
   against the stubs below and never called.

   The sizes: every multiple of 4 KB from /POOL:n's least to its most
   (RDCU_POOL_MIN and the build's RDCU_POOL_MAX; design record 0042, section 3.3), and the default, 3,840 KB
   (rdcudos.asm's CORE_POOL). For each,
   the pool is a buffer of its own, page-aligned, given a physical address of
   its own, and filled with a pattern; then:

   - the split: the heap is two fifths of the pool, in whole pages (design
     record 0037, step 3),
     and the DMA pages are the rest, the two touching and within the pool;
   - the DMA pages: taken one at a time until rdcu_dma_take says none is left,
     each page-aligned, zeroed, within the pool after the heap, its physical
     address the pool's plus its offset, never handed out twice, as many as
     rdcu_os.dma_pages says; twelve pages given back one at a time, as a
     controller's release frees its pool and its devices' scratch pages, and
     taken again in order; then a run of 16 pages (the storage core's 64 KB
     buffer) given back and taken in parts of another size and again whole,
     and a second free of it changing nothing (record 0002, section 4.47);
   - the heap: blocks of mixed sizes taken until rdcu_heap_alloc fails, each within
     the heap, zeroed, 16-byte aligned, none overlapping another; every block
     given back, after which one block of nearly the whole heap is taken, so
     that the free list joined every block again; the counts of rdcu_os;
   - the memory service's heap-first order, page fallback and address-only
     frees (design record 0036, section 11.6).

   A run of a size writes nothing outside its pool (the bytes after it are
   checked). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcutest.h"

#define POOL_MIN_KB     1536UL          /* rdcuinit.inc, RDCU_POOL_MIN (record 0055, section 5) */
#ifndef RDCU_POOL_MAX_KB
#error the build gives the pool's most in KB (rdcuinit.inc, RDCU_POOL_MAX)
#endif
#define POOL_MAX_KB     ((u32)RDCU_POOL_MAX_KB) /* rdcuinit.inc, RDCU_POOL_MAX */
#define POOL_TABLE_KB   7104UL          /* model only, above the shipped most */
#define POOL_DEFAULT    (3840UL * 1024) /* rdcudos.asm, CORE_POOL */
#define GUARD           4096UL
#define PHYS0           0x01004000UL

static u32 checks, failures, table_sizes;

struct runs { unsigned count; u32 first_len, pad; };

static void put_run(void *ctx, unsigned i, u32 addr, u32 len)
{
    struct runs *r = (struct runs *)ctx;
    (void)addr;
    if (i == 0) r->first_len = len;
    r->count = i + 1;
}

static void check(int ok, const char *what, u32 size, u32 v)
{
    checks++;
    if (!ok) {
        failures++;
        if (failures <= 40) printf("  FAIL pool %lu bytes: %s (%lu)\n", size, what, v);
    }
}

/* ---- the services rdcuos.c calls that the pool does not: never called here ---- */
u32 rdcu_opts;
u32 rdcu_own;
volatile u32 rdcu_work_wake;
/* rdc-usb-function-drivers' formatter, which rdcuos.c's rdcu_logf calls: never called here */
int RdcuClUtFormatV(char *buf, int size, const char *fmt, va_list ap)
{
    (void)fmt;
    (void)ap;
    if (size > 0) buf[0] = 0;
    return 0;
}
static char log_text[256];
static u32 logged;

static void clear_log(void)
{
    logged = 0;
    log_text[0] = '\0';
}

/* The DOS log puts text and numbers into the same stream. */
void rdcu_log(const char *s)
{
    while (*s != '\0') {
        if (logged < sizeof(log_text) - 1) {
            log_text[logged] = *s;
            log_text[logged + 1] = '\0';
        }
        logged++;
        s++;
    }
}

void rdcu_logu(u32 v)
{
    char buf[12];
    sprintf(buf, "%lu", v);
    rdcu_log(buf);
}

void rdcu_logx(u32 v)
{
    char buf[9];
    sprintf(buf, "%08lX", v);
    rdcu_log(buf);
}
u32 rdcu_ms(void) { return 0; }
void rdcu_udelay(u32 us) { (void)us; }
int rdcu_on_work_stack(void) { return 1; }
int rdcu_budget_spent(void) { return 0; }
void rdcu_park(u32 not_before, void *ev) { (void)not_before; (void)ev; }
void rdcu_inline_poll(void) {}
void *plat_mmio(u32 phys, u32 len) { (void)len; return (void *)phys; }

static int zeroed(const u8 *p, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++)
        if (p[i]) return 0;
    return 1;
}

#define MAXBLK 8192
static struct { u32 lin, size; } blk[MAXBLK];

#define BIG_MIN     65536UL
#define BIG_SLOTS   64
#define KEEP        32816UL             /* the heap a large block leaves where pages can hold it */

static void *big_take(u32 size, u32 want, u32 lo, u32 hi, int pages)
{
    u32 used = rdcu_os.dma_used, blocks = rdcu_os.big_pages;
    u32 span = pages ? (want + 4095) & ~4095UL : want;
    u32 addr = (u32)rdcu_big_alloc(want);
    int inside = addr >= lo && addr < hi && span <= hi - addr;

    check(inside, pages ? "a large block in the pages" : "a block in the heap first", size, addr);
    if (inside)
        check(zeroed((const u8 *)addr, span), "a memory service block zeroed", size, addr);
    if (pages)
        check((addr & 4095) == 0, "a large page block page-aligned", size, addr);
    check(rdcu_os.dma_used == used + (pages ? span / 4096 : 0),
          "only page blocks use DMA pages, rounded up", size, rdcu_os.dma_used);
    check(rdcu_os.big_pages == blocks + pages, "page blocks counted", size, rdcu_os.big_pages);
    return (void *)addr;
}

static void bad_big_free(u32 size, void *p, const char *prefix)
{
    char expected[96];
    u32 dma0 = rdcu_os.dma_used, heap0 = rdcu_os.heap_used;
    u32 blocks0 = rdcu_os.big_pages, frees0 = rdcu_os.dma_frees;
    u32 heap_frees0 = rdcu_os.frees;

    clear_log();
    rdcu_big_free(p);
    sprintf(expected, "%s%08lX\n", prefix, (u32)p);
    check(strcmp(log_text, expected) == 0, "an invalid memory service free logged", size, (u32)p);
    check(rdcu_os.dma_used == dma0 && rdcu_os.heap_used == heap0 &&
          rdcu_os.big_pages == blocks0 && rdcu_os.dma_frees == frees0 &&
          rdcu_os.frees == heap_frees0,
          "an invalid memory service free leaves the allocators alone", size, (u32)p);
}

static void check_big_refusal(u32 size, u32 want)
{
    char expected[96];
    sprintf(expected, "dos: class memory: neither the heap nor the pages had room for %lu bytes\n", want);
    check(strcmp(log_text, expected) == 0,
          "one class memory line with the requested size", size, logged);
}

static void big_one(u8 *pool, u32 size)
{
    static const u32 mixed[] = { 70000, 65536, 200000, 24, 3000 };
    static const char bad_page[] = "dos: a free of what is not a block of the heap or the pages: ";
    static const char bad_heap[] = "dos: a free of what is not a block of the heap: ";
    const u32 page_refusal = 70000, run_size = 18 * 4096UL;
    const u32 first_hole = sizeof(mixed) / sizeof(mixed[0]);
    const u32 fragmented_want = 92 * 1024UL;
    void *blocks[BIG_SLOTS], *tail = NULL, *heap_block, *held, *p;
    u32 lin = (u32)pool, dma_lo, dma_hi, left, nb = 0, i, phys, used;
    u32 slots, pages, heap, hold_size, want, frees0, freed0, first_page;
    u32 free_bytes = 0;
    u8 *free_run = NULL;

    memset(pool, 0xA5, size);
    rdcu_os_init(lin, PHYS0, size, 0);
    heap = rdcu_os.heap_size;
    pages = rdcu_os.dma_pages;
    dma_lo = lin + heap;
    dma_hi = dma_lo + pages * 4096;
    check(rdcu_os.big_pages == 0 && rdcu_os.big_pages_peak == 0,
          "page block counts start at zero", size, rdcu_os.big_pages_peak);

    left = heap;
    for (i = 0; i < sizeof(mixed) / sizeof(mixed[0]); i++) {
        blocks[nb++] = big_take(size, mixed[i], lin, dma_lo, 0);
        left -= (mixed[i] + 16 + 15) & ~15UL;
    }
    while (left >= BIG_MIN + KEEP) {
        blocks[nb++] = big_take(size, BIG_MIN, lin, dma_lo, 0);
        left -= BIG_MIN + 16;
    }

    first_page = nb;
    blocks[nb++] = big_take(size, 70000, dma_lo, dma_hi, 1);
    blocks[nb++] = big_take(size, 200000, dma_lo, dma_hi, 1);
    blocks[nb++] = big_take(size, BIG_MIN, dma_lo, dma_hi, 1);
    check(rdcu_os.heap_size - rdcu_os.heap_used == left && left >= KEEP - 16,
          "large blocks leave the heap's share for small ones", size, left);
    check(left >= 32768UL, "32 KB of heap left", size, left);
    tail = rdcu_heap_alloc(left - 16);
    check(tail != NULL, "the share left is there for small blocks", size, left);
    used = rdcu_os.dma_used;
    p = rdcu_big_alloc(BIG_MIN - 1);
    check(p == NULL && rdcu_os.dma_used == used, "a small block never falls back to pages", size, (u32)p);
    if (p != NULL) rdcu_big_free(p);
    p = rdcu_big_alloc(24);
    check(p == NULL && rdcu_os.dma_used == used, "a full heap refuses even a small block", size, (u32)p);
    if (p != NULL) rdcu_big_free(p);

    /* A 64 KB free would strand the last two pages of this run. Keep
       the next block live so the run cannot borrow pages from it. */
    p = blocks[first_page];
    if (p != NULL && blocks[first_page + 1] != NULL) {
        u8 *next = blocks[first_page + 1];
        next[0] = 0x5A;
        rdcu_big_free(p);
        blocks[first_page] = rdcu_big_alloc(run_size);
        check(blocks[first_page] == p,
              "the whole 18-page run is reusable", size, (u32)blocks[first_page]);
        check((u32)next == (u32)p + run_size && next[0] == 0x5A &&
              rdcu_os.dma_used == used && rdcu_os.big_pages == 3,
              "the adjacent page block stays live", size, rdcu_os.dma_used);
    }

    clear_log();
    rdcu_big_free(NULL);
    check(logged == 0, "freeing null is quiet", size, logged);
    if (blocks[nb - 1] != NULL)
        bad_big_free(size, (u8 *)blocks[nb - 1] + 4096, bad_page);
    bad_big_free(size, (void *)dma_hi, bad_page);

    /* Keep the intervening block and the tail live. Two 64 KB holes have
       enough space in total, but neither can hold a 92 KB request. */
    rdcu_big_free(blocks[first_hole]);
    if (blocks[first_hole] != NULL)
        bad_big_free(size, blocks[first_hole], bad_heap);
    rdcu_big_free(blocks[first_hole + 2]);
    blocks[first_hole] = blocks[first_hole + 2] = NULL;
    left = heap - rdcu_os.heap_used;
    check(left > fragmented_want + 16, "fragmented heap has enough total space", size, left);
    clear_log();
    p = big_take(size, fragmented_want, dma_lo, dma_hi, 1);
    check(logged == 0, "a successful fragmented-heap fallback is quiet", size, logged);
    check(rdcu_os.heap_used == heap - left, "the fragmented heap stays intact", size, rdcu_os.heap_used);
    rdcu_big_free(p);

    for (i = 0; i < nb; i += 2) rdcu_big_free(blocks[i]);
    rdcu_big_free(tail);
    for (i = 1; i < nb; i += 2) rdcu_big_free(blocks[i]);
    check(rdcu_os.heap_used == 0 && rdcu_os.dma_used == 0 && rdcu_os.big_pages == 0,
          "mixed blocks given back by address", size, rdcu_os.dma_used);
    check(rdcu_os.big_pages_peak == 4, "the peak survives the mixed frees", size, rdcu_os.big_pages_peak);
    if (blocks[nb - 1] != NULL) bad_big_free(size, blocks[nb - 1], bad_page);

    heap_block = rdcu_heap_alloc(heap - 16);
    check((u32)heap_block == lin + 16, "mixed frees join the whole heap", size, (u32)heap_block);
    slots = pages / 16;
    if (slots > BIG_SLOTS) slots = BIG_SLOTS;
    for (i = 0; i < slots; i++)
        blocks[i] = rdcu_big_alloc(BIG_MIN);
    used = rdcu_os.dma_used;
    check(used == slots * 16 && rdcu_os.big_pages == slots,
          "all available page block entries in use", size, rdcu_os.big_pages);
    check(rdcu_os.big_pages_peak == slots, "page block peak counted", size, rdcu_os.big_pages_peak);

    if (rdcu_os.big_pages == BIG_SLOTS && used == BIG_SLOTS * (BIG_MIN / 4096) &&
        pages >= used + BIG_MIN / 4096) {
        /* Only a run large enough for the refused request can expose a
           take followed by a give: dma_used recovers but the run is zeroed. */
        free_run = (u8 *)dma_lo + used * 4096;
        free_bytes = dma_hi - (u32)free_run;
        memset(free_run, 0xA5, free_bytes);
        table_sizes++;
    }
    frees0 = rdcu_os.dma_frees;
    freed0 = rdcu_os.dma_freed;
    /* Distinct requests catch a refusal that always logs the threshold. */
    want = slots == BIG_SLOTS ? BIG_MIN : page_refusal;
    clear_log();
    p = rdcu_big_alloc(want);
    check(p == NULL && rdcu_os.dma_used == used && rdcu_os.big_pages == slots,
          "one more page block refused with no pages taken", size, rdcu_os.dma_used);
    if (free_run != NULL) {
        for (i = 0; i < free_bytes && free_run[i] == 0xA5; i++) {}
        check(i == free_bytes, "a full table leaves the free DMA run untouched", size, i);
        check(rdcu_os.dma_frees == frees0 && rdcu_os.dma_freed == freed0,
              "a full table needs no DMA rollback", size, rdcu_os.dma_frees);
    }
    check_big_refusal(size, want);
    if (p != NULL) rdcu_big_free(p);

    rdcu_big_free(heap_block);
    if (slots == BIG_SLOTS) {
        /* Table exhaustion limits the page fallback only. */
        p = big_take(size, BIG_MIN, lin, dma_lo, 0);
        rdcu_big_free(p);
    }
    /* Leave the live page entries for initialization to clear. */
    rdcu_os_init(lin, PHYS0, size, 0);
    check(rdcu_os.dma_used == 0 && rdcu_os.big_pages == 0 && rdcu_os.big_pages_peak == 0,
          "initializing with live page blocks clears their counts", size, rdcu_os.big_pages);
    heap_block = rdcu_heap_alloc(heap - 16);
    check((u32)heap_block == lin + 16, "initializing restores the whole heap", size, (u32)heap_block);
    for (i = 0; i < slots; i++)
        blocks[i] = rdcu_big_alloc(BIG_MIN);
    check(rdcu_os.dma_used == slots * 16 && rdcu_os.big_pages == slots &&
          rdcu_os.big_pages_peak == slots,
          "every page block entry can be reused after initialization", size, rdcu_os.big_pages);

    for (i = 0; i < slots; i += 2) rdcu_big_free(blocks[i]);
    for (i = 1; i < slots; i += 2) rdcu_big_free(blocks[i]);
    check(rdcu_os.dma_used == 0 && rdcu_os.big_pages == 0,
          "page block entries and their pages given back", size, rdcu_os.big_pages);

    /* Leave enough pages for four threshold-sized blocks, but not a fifth. */
    hold_size = (pages - 4 * 16 - 15) * 4096;
    held = rdcu_dma_take(hold_size, 4096, &phys);
    check((u32)held == dma_lo, "DMA pages reserved to limit a series of class allocations", size, (u32)held);
    used = rdcu_os.dma_used;
    clear_log();
    for (i = 0; i < 5; i++) {
        want = i < 4 ? BIG_MIN : page_refusal;
        blocks[i] = rdcu_big_alloc(want);
        check((blocks[i] != NULL) == (i < 4), "a class allocation fails after four successes", size, i);
    }
    check_big_refusal(size, page_refusal);
    check(rdcu_os.dma_used == used + 4 * 16 && rdcu_os.big_pages == 4,
          "only the successful blocks counted", size, rdcu_os.big_pages);
    for (i = 0; i < 5; i++) rdcu_big_free(blocks[i]);
    check(rdcu_os.dma_used == used && rdcu_os.big_pages == 0 && rdcu_os.heap_used == heap,
          "the successful blocks are reclaimable after a refusal", size, rdcu_os.dma_used);

    rdcu_big_free(heap_block);
    rdcu_dma_give(held, hold_size);
    check(rdcu_os.heap_used == 0 && rdcu_os.dma_used == 0 && rdcu_os.big_pages == 0,
          "the pool empty again", size, rdcu_os.dma_used);
    p = rdcu_dma_take(pages * 4096, 4096, &phys);
    check((u32)p == dma_lo, "the pages whole again", size, (u32)p);

    /* A large block that would leave a byte block less than the share goes to
       the pages, and to the heap all the same where they have no run. */
    rdcu_dma_give(p, pages * 4096);
    heap_block = rdcu_heap_alloc(heap - 16 - (BIG_MIN + KEEP));
    blocks[0] = big_take(size, BIG_MIN, lin, dma_lo, 0);
    rdcu_big_free(blocks[0]);
    rdcu_heap_free(heap_block);
    p = rdcu_dma_take(pages * 4096, 4096, &phys);
    heap_block = rdcu_heap_alloc(heap - (BIG_MIN + KEEP));
    clear_log();
    blocks[0] = big_take(size, BIG_MIN, lin, dma_lo, 0);
    check(logged == 0, "the heap's share used where the pages are full is quiet", size, logged);
    rdcu_big_free(blocks[0]);
    rdcu_dma_give(p, pages * 4096);
    blocks[0] = big_take(size, BIG_MIN, dma_lo, dma_hi, 1);
    rdcu_big_free(blocks[0]);
    /* In turn it leaves a run of 16 pages while the heap has a run. */
    p = rdcu_dma_take((pages - 32) * 4096, 4096, &phys);
    blocks[0] = big_take(size, BIG_MIN, dma_lo, dma_hi, 1);
    rdcu_big_free(blocks[0]);
    held = rdcu_dma_take(4096, 4096, &phys);
    blocks[0] = big_take(size, BIG_MIN, lin, dma_lo, 0);
    blocks[1] = big_take(size, BIG_MIN, dma_lo, dma_hi, 1);
    rdcu_big_free(blocks[0]);
    rdcu_big_free(blocks[1]);
    rdcu_dma_give(held, 4096);
    rdcu_dma_give(p, (pages - 32) * 4096);
    /* Pages apart from each other are no run: 16 together and 17 alone. */
    if (pages >= 52) {
        u32 i;
        p = rdcu_dma_take(pages * 4096, 4096, &phys);
        rdcu_dma_give(p, 16 * 4096);
        for (i = 0; i < 17; i++) rdcu_dma_give((void *)((u32)p + (17 + 2 * i) * 4096), 4096);
        blocks[0] = big_take(size, BIG_MIN, lin, dma_lo, 0);
        rdcu_big_free(blocks[0]);
        /* a block no run holds, with a run of 16 there */
        blocks[0] = big_take(size, BIG_MIN + 1, lin, dma_lo, 0);
        rdcu_big_free(blocks[0]);
        for (i = 0; i < 17; i++) rdcu_dma_give((void *)((u32)p + (16 + 2 * i) * 4096), 4096);
        rdcu_dma_give((void *)((u32)p + 50 * 4096), (pages - 50) * 4096);
        /* Two runs that hold the block, 16 and 20 pages: the first gives it and
           the other is left. */
        p = rdcu_dma_take(pages * 4096, 4096, &phys);
        rdcu_dma_give(p, 16 * 4096);
        rdcu_dma_give((void *)((u32)p + 17 * 4096), 20 * 4096);
        blocks[0] = big_take(size, BIG_MIN, dma_lo, dma_hi, 1);
        rdcu_big_free(blocks[0]);
        rdcu_dma_give((void *)((u32)p + 16 * 4096), 4096);
        rdcu_dma_give((void *)((u32)p + 37 * 4096), (pages - 37) * 4096);
    }
    rdcu_heap_free(heap_block);
    p = rdcu_dma_take(pages * 4096, 4096, &phys);
    rdcu_dma_give(p, pages * 4096);
}

static void one(u32 size)
{
    u8 *raw = malloc(size + 2 * 4096 + GUARD);
    u8 *pool;
    u32 lin, heap, i, n, p, p2, pages, dma_lo, dma_hi, expect, nb, sizes[5] = { 24, 200, 1000, 3000, 70000 };
    u32 phys, run_lin, reuse0, addrs[12];
    if (raw == NULL) {
        check(0, "no memory on the build host", size, 0);
        return;
    }
    pool = (u8 *)(((u32)raw + 4095) & ~4095UL);
    lin = (u32)pool;
    memset(pool, 0xA5, size + GUARD);
    memset(&rdcu_os, 0, sizeof(rdcu_os));
    clear_log();
    rdcu_os_init(lin, PHYS0, size, 0);

    /* the core's self-test writes a pattern over the whole pool after the init entry:
       the heap's one free block, its header kept and put back, is still one block of
       the heap's size and a walk of the free list ends there */
    {
        u32 *w = (u32 *)pool, k;
        struct runs r = { 0, 0, 0 };
        rdcu_heap_head_keep();
        for (k = 0; k < size / 4; k++) w[k] = (k * 4) ^ 0xA55AC33CUL;
        rdcu_heap_head_back();
        rdcu_pool_runs(0, &r, 8, put_run);
        check(r.count == 1 && r.first_len == rdcu_os.heap_size, "the free list after the self-test's pattern", size, r.count);
        if (r.count != 1 || r.first_len != rdcu_os.heap_size) {
            free(raw);   /* the pool is not one the rest of the checks can use */
            return;
        }
    }

    /* the split */
    expect = (size / 5 * 2) & ~4095UL;
    heap = rdcu_os.heap_size;
    check(heap == expect, "the heap's size", size, heap);
    check((heap & 4095) == 0, "the heap in whole pages", size, heap);
    check(rdcu_os.dma_pages == (size - heap) / 4096, "the DMA pages the rest of the pool", size, rdcu_os.dma_pages);
    check(heap + rdcu_os.dma_pages * 4096 <= size, "heap and DMA pages within the pool", size, 0);
    dma_lo = lin + heap;
    dma_hi = lin + heap + rdcu_os.dma_pages * 4096;

    /* the DMA pages, one at a time, until none is left */
    pages = 0;
    for (;;) {
        u32 a = (u32)rdcu_dma_take(1, 4096, &phys);
        if (a == 0) break;
        check((a & 4095) == 0, "a DMA page aligned", size, a);
        check(a >= dma_lo && a + 4096 <= dma_hi, "a DMA page after the heap, within the pool", size, a);
        check(phys == PHYS0 + (a - lin), "a DMA page's physical address", size, phys);
        check(zeroed((u8 *)a, 4096), "a DMA page zeroed", size, a);
        check(a == dma_lo + pages * 4096, "the DMA pages handed out in order, none twice", size, a);
        memset((void *)a, 0x5A, 4096);
        pages++;
        if (pages > 2048) break;
    }
    check(pages == rdcu_os.dma_pages, "every DMA page handed out, then none", size, pages);
    check(rdcu_os.dma_used == pages, "the DMA pages counted in use", size, rdcu_os.dma_used);
    check(logged >= 1, "the shortage logged", size, logged);
    /* twelve pages given back one at a time, as a controller's release frees
       its pool and its devices' scratch pages, then taken again: every page
       kept, and the same pages (record 0002, section 4.47) */
    if (pages >= 44) {
        reuse0 = rdcu_os.dma_reused;
        for (i = 0; i < 12; i++) {
            addrs[i] = dma_lo + (32 + i) * 4096;
            rdcu_dma_give((void *)addrs[i], 4096);
        }
        check(rdcu_os.dma_used == pages - 12, "twelve pages given back counted", size, rdcu_os.dma_used);
        for (i = 0; i < 12; i++) {
            p = (u32)rdcu_dma_take(4096, 4096, &phys);
            check(p == addrs[i], "a page given back handed out again, in order", size, p);
        }
        check(rdcu_os.dma_used == pages, "the twelve in use again", size, rdcu_os.dma_used);
        check(rdcu_os.dma_reused == reuse0 + 12, "the reuses counted", size, rdcu_os.dma_reused - reuse0);
    }
    /* a 64 KB run given back in one call, taken in parts of another size and
       again whole; a second free of it changes nothing */
    if (pages >= 32) {
        reuse0 = rdcu_os.dma_reused;
        run_lin = dma_lo + 4 * 4096;
        rdcu_dma_give((void *)run_lin, 65536);
        check(rdcu_os.dma_used == pages - 16, "a run given back counted", size, rdcu_os.dma_used);
        p = (u32)rdcu_dma_take(32768, 4096, &phys);
        check(p == run_lin && phys == PHYS0 + (run_lin - lin), "a run taken in parts of another size", size, p);
        p2 = (u32)rdcu_dma_take(32768, 4096, &phys);
        check(p2 == run_lin + 8 * 4096, "the second part after the first", size, p2);
        check(rdcu_os.dma_used == pages, "the parts counted in use", size, rdcu_os.dma_used);
        rdcu_dma_give((void *)p, 32768);
        rdcu_dma_give((void *)p2, 32768);
        check(rdcu_os.dma_used == pages - 16, "the parts given back", size, rdcu_os.dma_used);
        p = (u32)rdcu_dma_take(65536, 4096, &phys);
        check(p == run_lin && zeroed((u8 *)p, 65536), "the run whole again, zeroed", size, p);
        check(phys == PHYS0 + (run_lin - lin), "the run's physical address", size, phys);
        check(rdcu_os.dma_reused == reuse0 + 3, "the reuses counted", size, rdcu_os.dma_reused - reuse0);
        rdcu_dma_give((void *)p, 65536);
        rdcu_dma_give((void *)p, 65536);
        check(rdcu_os.dma_used == pages - 16, "a second free changes nothing", size, rdcu_os.dma_used);
        check((u32)rdcu_dma_take(65536, 4096, &phys) == run_lin, "the run handed out again once", size, run_lin);
    }

    /* the heap: mixed blocks until it is full */
    nb = 0;
    for (i = 0; nb < MAXBLK; i++) {
        u32 want = sizes[i % 5];
        u32 a = (u32)rdcu_heap_alloc(want);
        if (a == 0) {
            if (want == 24) break;      /* not even the smallest block: full */
            continue;
        }
        check((a & 15) == 0, "a heap block 16-byte aligned", size, a);
        check(a >= lin && a + want <= lin + heap, "a heap block within the heap", size, a);
        check(zeroed((u8 *)a, want), "a heap block zeroed", size, a);
        memset((void *)a, 0x3C, want);
        blk[nb].lin = a;
        blk[nb].size = want;
        nb++;
    }
    for (i = 1; i < nb; i++) {
        /* in address order by construction of a first-fit carve from one free run */
        check(blk[i].lin >= blk[i - 1].lin + blk[i - 1].size || blk[i].lin + blk[i].size <= blk[i - 1].lin,
              "heap blocks do not overlap", size, i);
    }
    check(nb > 0, "the heap gave blocks", size, nb);
    check(rdcu_os.allocs == nb, "the allocations counted", size, rdcu_os.allocs);
    check(rdcu_os.heap_used <= heap, "the heap in use within it", size, rdcu_os.heap_used);
    check(heap - rdcu_os.heap_used < 24 + 16 + 32 + 16, "the heap full to its last small block", size,
          heap - rdcu_os.heap_used);
    /* given back in an order that is neither the taking's nor its reverse */
    for (i = 0; i < nb; i += 2) rdcu_heap_free((void *)blk[i].lin);
    for (i = 1; i < nb; i += 2) rdcu_heap_free((void *)blk[i].lin);
    check(rdcu_os.heap_used == 0, "the heap empty again", size, rdcu_os.heap_used);
    check(rdcu_os.frees == nb, "the frees counted", size, rdcu_os.frees);
    n = heap - 16;      /* the whole heap, less the block's header */
    p = (u32)rdcu_heap_alloc(n);
    check(p == lin + 16, "the free list joined again: one block of the whole heap", size, p);
    check(rdcu_os.heap_peak <= heap, "the heap's peak within it", size, rdcu_os.heap_peak);
    if (p) rdcu_heap_free((void *)p);

    big_one(pool, size);

    /* nothing written past the pool */
    for (i = 0; i < GUARD; i++)
        if (pool[size + i] != 0xA5) break;
    check(i == GUARD, "nothing written past the pool", size, i);
    free(raw);
}

int main(void)
{
    u32 kb, sizes = 0;
    printf("poolmodel: rdcuos.c's pool at /POOL:%lu to /POOL:%lu, every 4 KB, and the default\n",
           POOL_MIN_KB, POOL_MAX_KB);
    for (kb = POOL_MIN_KB; kb <= POOL_MAX_KB; kb += 4) {
        one(kb * 1024);
        sizes++;
    }
    one(POOL_DEFAULT);
    sizes++;
    /* Model a full allocation table with room for another DMA block. */
    one(POOL_TABLE_KB * 1024);
    sizes++;
    check(table_sizes != 0, "a full table with room for another DMA block was exercised", 0, table_sizes);
    printf("poolmodel: %lu sizes, %lu checks, %lu failures\n", sizes, checks, failures);
    return failures ? 1 : 0;
}
