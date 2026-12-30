/* rdcuos.c - RDCUCORE.BIN: the DOS host's parts under the services of
   rdc-usb-core's host contract (src/dos/rdcusvc.c): the pool's heap and DMA
   pages, the waits on the work stack, configuration space and the table of
   the controllers left (record 0002, sections 2, 4.3 to 4.6 and 4.47).

   Written new in rdc-usb-dos (design record 0002, sections 4.3 and 4.4); not from WINUSB,
   and not from the core's harness, whose os.c was read as the model of a host
   with no thread. Until section 4.47.5 it gave these parts to rdc-usb-core's
   interim seam too (its usbos.h, the Os* services); that form is gone.

   Every service runs inside a call into the image: 32-bit, ring 0, flat, paging
   on, interrupts off (record 0002, section 4). The waits park the worker on its
   own stack once the call's budget is spent (rdcuusb.c; rdc-usb-core record
   0007, sections 4.4 and 4.5). The fourth milestone (section 4.5) adds the
   storage core's settings, the test build's OHCI setting, a larger heap, and
   the pages given back kept for a later allocation (since section 4.47 every
   page, not the last eight). */
#include <stdarg.h>
#include "rdcuhost.h"
/* rdc-usb-function-drivers' formatter (its src/common/rdcuclut.c), which the class side
   links: the log's lines of this host's class side (rdcu_logf; rdcuosn.h) */
int RdcuClUtFormatV(char *buf, int size, const char *fmt, va_list ap);
#define HEAP_WHO            "dos: RdcuSvcMemAlloc: "
#define DMA_WHO             "dos: RdcuSvcDmaAlloc: "
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuirq.h"
#include "rdcuinif.h"

struct rdcu_os_stats rdcu_os;

/* ---- memory: the pool in the locked XMS block (record 0002, sections 2 and 4.3) ----

   The first part is a heap (rdcu_heap_alloc), the rest whole pages (rdcu_dma_take). A
   controller masters only the DMA pages and the common allocator's blocks
   carved from them; nothing in conventional or upper memory. */

#define HEAP_MAGIC      0x52444855UL    /* 'RDHU' */
#define HEAP_FREE       0x52444846UL    /* 'RDHF' */

struct hblk {
    u32 magic;                  /* HEAP_MAGIC in use, HEAP_FREE free */
    u32 size;                   /* the block's bytes, this header included; a multiple of 16 */
    struct hblk *next;          /* the next free block, by address */
    u32 pad;
};

static u32 pool_lin0, pool_phys0;
static u32 heap_lo, heap_hi;
static struct hblk *heap_free;
static u32 dma_lo;
/* The DMA part's pages (record 0002, section 4.47): a page map of those in
   use and one of those ever used, the region's page count, and the first
   page's physical address. The default pool leaves the DMA part 576 pages,
   /POOL:n's most 989 (docs/testing/dos-audio-size.md). */
#define DMA_PAGE_MAX    2048
static u32 dma_map[DMA_PAGE_MAX / 32];
static u32 dma_once[DMA_PAGE_MAX / 32];
static u32 dma_pages;
static u32 dma_phys0;
static u32 pci_last_bus, pci_bios_last;

#define RDCU_BIG_MAX    64
#define RDCU_BIG_MIN    65536UL
static struct {
    void *lin;
    u32 size;
} big_blocks[RDCU_BIG_MAX];

void rdcu_os_init(u32 pool_lin, u32 pool_phys, u32 pool_size, u32 pci_last)
{
    /* two fifths of the pool, in whole pages: with rdc-usb-core's src/xhci
       at contract 0.46 one controller's state alone is 441,712 bytes of heap
       and its start one block of 100 DMA pages beside one of 16 for its
       events, so that the default pool's configuration with two xHCIs among
       its eight controllers needs about 1,442 KB of heap beside up to 484 DMA
       pages wherever the pool lies, no sound stream open
       (tests/dos-host/poolsplit.py, an estimate), which two
       fifths of the default pool and the rest hold; the heap grows with the
       pool, as /POOL:n sets it (design record 0042, section 3.3, question
       1081; design record 0037, step 3, question 999; before it a quarter,
       record 0002, section 4.26) */
    u32 heap = (pool_size / 5 * 2) & ~4095UL, pages, i;
    pool_lin0 = pool_lin;
    pool_phys0 = pool_phys;
    heap_lo = pool_lin;
    heap_hi = pool_lin + heap;
    heap_free = (struct hblk *)heap_lo;
    heap_free->magic = HEAP_FREE;
    heap_free->size = heap;
    heap_free->next = NULL;
    dma_lo = heap_hi;
    pages = ((pool_lin + (pool_size & ~4095UL)) - dma_lo) / 4096;
    if (pages > DMA_PAGE_MAX) {
        /* /POOL:n's most leaves the DMA part 989 pages; a larger pool from
           a caller the switch cannot give keeps the first pages only */
        pages = DMA_PAGE_MAX;
        rdcu_log("dos: the pool's DMA pages past its table are not used\n");
    }
    dma_pages = pages;
    dma_phys0 = pool_phys0 + (dma_lo - pool_lin0);
    for (i = 0; i < DMA_PAGE_MAX / 32; i++) dma_map[i] = dma_once[i] = 0;
    for (i = 0; i < RDCU_BIG_MAX; i++) {
        big_blocks[i].lin = NULL;
        big_blocks[i].size = 0;
    }
    rdcu_os.big_pages = rdcu_os.big_pages_peak = 0;
    rdcu_os.dma_used = rdcu_os.dma_peak = 0;
    rdcu_os.heap_size = heap;
    rdcu_os.dma_pages = pages;
    pci_last_bus = pci_bios_last = pci_last;
}

/* of the image's own memory or the pool's: one block, one map (rdcudos.asm, load_core) */
/* A pool address by the pool's own offset. An image address, below the pool,
   by the window's page table where a part is left out of memory, the image
   then lying packed (design record 0055, section 6.7). */
u32 rdcu_os_phys(const void *p)
{
    if ((rdcu_own & (RDCU_SW_TBOUT | RDCU_SW_SNDOUT | RDCU_SW_CAMOUT | RDCU_SW_SEROUT | RDCU_SW_NVOUT)) && (u32)p < pool_lin0)
        return (((const u32 *)0x80002000UL)[((u32)p - 0x80000000UL) >> 12] & ~0xFFFUL) | ((u32)p & 0xFFFUL);
    return (u32)p - pool_lin0 + pool_phys0;
}

u32 rdcu_os_pci_bios_last(void)
{
    return pci_bios_last;
}

void rdcu_os_pci_raise(u32 bus)
{
    if (bus <= 255 && pci_last_bus != 0xFFFFFFFFUL && bus > pci_last_bus) pci_last_bus = bus;
}

u32 rdcu_os_pci_last(void)
{
    return pci_last_bus;
}

static void zero(void *p, u32 n)
{
    u32 *q = (u32 *)p;
    n /= 4;
    while (n--) *q++ = 0;
}

/* The core's self-test writes a pattern over the whole pool, after the init
   entry made the heap's one free block and before any block is taken from it:
   the block's header is kept before and put back after, or its size and its
   link would be the pattern's and a walk of the free list would leave the pool. */
static struct hblk heap_head;
static int heap_head_kept;

void rdcu_heap_head_keep(void)
{
    heap_head_kept = heap_lo != 0;
    if (heap_head_kept) heap_head = *(struct hblk *)heap_lo;
}

void rdcu_heap_head_back(void)
{
    if (heap_head_kept) *(struct hblk *)heap_lo = heap_head;
    heap_head_kept = 0;
}

static void *heap_take(u32 Size, int log_full)
{
    u32 need = (Size + sizeof(struct hblk) + 15) & ~15UL;
    struct hblk **pp, *b;
    if (Size == 0 || need < Size) return NULL;
    for (pp = &heap_free; (b = *pp) != NULL; pp = &b->next) {
        if (b->size < need) continue;
        if (b->size - need >= 2 * sizeof(struct hblk)) {
            struct hblk *rest = (struct hblk *)((u32)b + need);
            rest->magic = HEAP_FREE;
            rest->size = b->size - need;
            rest->next = b->next;
            *pp = rest;
            b->size = need;
        } else {
            *pp = b->next;
        }
        b->magic = HEAP_MAGIC;
        b->next = NULL;
        zero(b + 1, b->size - sizeof(struct hblk));
        rdcu_os.heap_used += b->size;
        if (rdcu_os.heap_used > rdcu_os.heap_peak) rdcu_os.heap_peak = rdcu_os.heap_used;
        rdcu_os.allocs++;
        return b + 1;
    }
    if (log_full) rdcu_log(HEAP_WHO "the heap is full\n");
    return NULL;
}

void *rdcu_heap_alloc(u32 Size)
{
    return heap_take(Size, 1);
}

void rdcu_heap_free(void *Ptr)
{
    struct hblk *b, *p, *n;
    if (Ptr == NULL) return;
    b = (struct hblk *)Ptr - 1;
    /* The first DMA page can sit just after a heap block's payload. */
    if ((u32)Ptr >= heap_hi || (u32)b < heap_lo || (u32)b >= heap_hi || b->magic != HEAP_MAGIC) {
        rdcu_log("dos: a free of what is not a block of the heap: ");
        rdcu_logx((u32)Ptr);
        rdcu_log("\n");
        return;
    }
    rdcu_os.heap_used -= b->size;
    rdcu_os.frees++;
    b->magic = HEAP_FREE;
    /* into the free list by address, joined with the neighbours it touches */
    p = NULL;
    for (n = heap_free; n != NULL && n < b; n = n->next) p = n;
    b->next = n;
    if (n != NULL && (u32)b + b->size == (u32)n) {
        b->size += n->size;
        b->next = n->next;
    }
    if (p != NULL) {
        p->next = b;
        if ((u32)p + p->size == (u32)b) {
            p->size += b->size;
            p->next = b->next;
        }
    } else {
        heap_free = b;
    }
}

/* Whole pages, page-aligned and zeroed. The physical address is the pool's plus
   the offset: the block is locked and contiguous (XMS function 0Ch), and the core
   window maps it page by page (rdcudos.asm, setup_pm).

   Every page given back is kept and handed out again to the next allocation
   that fits and lies at the alignment asked, whatever its size (record 0002,
   section 4.47): the cores' blocks, a controller's structures and each
   device's scratch page all come back here, so a stop and a start afresh
   cost the pool nothing, however many pages the controller held. A page map
   says which pages are in use and a second which have ever been used; a page that
   is free is the next allocation's, so no run is lost as the eight-run cache
   of section 4.5 lost one past its eighth. A caller gives back only what its
   controller can no longer reach (section 2), and a kept controller's pages
   never come here (RdcuSvcDmaKeep). */
static int dma_in_use(u32 i)
{
    return (int)((dma_map[i >> 5] >> (i & 31)) & 1);
}

/* Free runs in first-fit order. Device addresses carry the DMA boundary. */
unsigned rdcu_pool_runs(int pages, void *runs, unsigned capacity,
                        void (*put)(void *, unsigned, u32, u32))
{
    unsigned count = 0;
    if (pages) {
        u32 i = 0;
        while (i < dma_pages) {
            u32 first;
            if (dma_in_use(i)) {
                ++i;
                continue;
            }
            first = i++;
            while (i < dma_pages && !dma_in_use(i)) ++i;
            if (count == capacity) break;
            put(runs, count++, dma_phys0 + first * 4096UL, (i - first) * 4096UL);
        }
    } else {
        const struct hblk *b;
        for (b = heap_free; b != NULL && count < capacity; b = b->next) {
            put(runs, count++, (u32)b, b->size);
        }
    }
    return count;
}

unsigned rdcu_pool_entries(void)
{
    unsigned count = 0, i;
    for (i = 0; i < RDCU_BIG_MAX; ++i)
        if (big_blocks[i].lin == NULL) ++count;
    return count;
}

static int dma_ever_used(u32 i)
{
    return (int)((dma_once[i >> 5] >> (i & 31)) & 1);
}

/* align: a power of two of at least a page; the first free run of n pages
   with a start aligned to it and, where boundary is not 0 (a power of two at
   least Size), whose Size bytes do not cross a multiple of boundary (the
   contract's alignment and boundary, record 0002, section 4.47; design
   record 0037, step 3: the boundary kept as asked, not by an
   alignment to the block's size, which would pass over up to 127 pages
   before each of an xHCI's 100-page blocks). The pages passed over inside
   the run stay free: counted. */
static void *dma_take(u32 Size, u32 align, u32 boundary, u32 *Phys, int log_full)
{
    u32 n = (Size + 4095) & ~4095UL, b, e, s, step, first, i, reused = 0, p0, p1;
    if (Size == 0 || n < Size) {
        if (log_full) rdcu_log(DMA_WHO "no pages left\n");
        return NULL;
    }
    n >>= 12;
    if (align < 4096) align = 4096;
    if ((align & (align - 1)) != 0 || n > dma_pages) {
        if (log_full) rdcu_log(DMA_WHO "no pages left\n");
        return NULL;
    }
    step = align >> 12;
    /* the first page of the region at the alignment, as a page index modulo step */
    first = (step - ((dma_phys0 >> 12) & (step - 1))) & (step - 1);
    for (b = 0; b + n <= dma_pages; ) {
        if (dma_in_use(b)) {
            b++;
            continue;
        }
        e = b;
        while (e < dma_pages && !dma_in_use(e)) e++;
        if (e - b >= n) {
            s = b + ((first - b) & (step - 1));
            /* a start whose block crosses a multiple of boundary moves to
               the multiple, at the alignment */
            while (boundary != 0 && s + n <= e) {
                p0 = dma_phys0 + (s << 12);
                p1 = p0 + Size - 1;
                if (((p0 ^ p1) & ~(boundary - 1)) == 0) break;
                s = (((p1 & ~(boundary - 1)) - dma_phys0) >> 12);
                s += (first - s) & (step - 1);
            }
            if (s + n <= e) {
                rdcu_os.dma_skipped += s - b;
                for (i = 0; i < n; i++) {
                    if (dma_ever_used(s + i)) reused = 1;
                    dma_once[(s + i) >> 5] |= 1UL << ((s + i) & 31);
                    dma_map[(s + i) >> 5] |= 1UL << ((s + i) & 31);
                }
                zero((void *)(dma_lo + (s << 12)), n << 12);
                rdcu_os.dma_used += n;
                if (rdcu_os.dma_used > rdcu_os.dma_peak)
                    rdcu_os.dma_peak = rdcu_os.dma_used;
                if (reused) rdcu_os.dma_reused++;
                *Phys = dma_phys0 + (s << 12);
                return (void *)(dma_lo + (s << 12));
            }
        }
        b = e;
    }
    if (log_full) rdcu_log(DMA_WHO "no pages left\n");
    return NULL;
}

void *rdcu_dma_take(u32 Size, u32 align, u32 *Phys)
{
    return dma_take(Size, align, 0, Phys, 1);
}

void *rdcu_dma_take_within(u32 Size, u32 align, u32 boundary, u32 *Phys)
{
    return dma_take(Size, align, boundary, Phys, 1);
}

/* Memory a controller may still reach is never handed out again (record 0002,
   section 2). The adapter gives back a pipe's bounce buffer after the pipe
   is drained or never used (sections 4.5 and 4.44). RdcuSvcDmaFree gives
   back the controller's pool and device scratch pages. The class memory
   fallback gives back the run recorded for the block's address (record
   0036, section 11.6). A run with any page already free is left alone. */
void rdcu_dma_give(void *Ptr, u32 Size)
{
    u32 n = (Size + 4095) & ~4095UL, lin = (u32)Ptr, off, i;
    if (Ptr == NULL) return;
    rdcu_os.dma_frees++;
    rdcu_os.dma_freed += n / 4096;
    if (Size == 0 || n < Size || (lin & 4095) || lin < dma_lo || lin - dma_lo >= (dma_pages << 12)) return;
    off = (lin - dma_lo) >> 12;
    n >>= 12;
    if (n > dma_pages - off) return;
    for (i = 0; i < n; i++)
        if (!dma_in_use(off + i)) return;
    for (i = 0; i < n; i++) dma_map[(off + i) >> 5] &= ~(1UL << ((off + i) & 31));
    rdcu_os.dma_used -= n;
}


/* 1 where a run of RDCU_BIG_PAGES_KEEP pages is left once the first run that
   holds n, which dma_take gives at a page's alignment, has given them. */
static int dma_keeps_run(u32 n)
{
    u32 b = 0, e, run;
    while (b < dma_pages) {
        if (dma_in_use(b)) {
            b++;
            continue;
        }
        e = b;
        while (e < dma_pages && !dma_in_use(e)) e++;
        run = e - b;
        if (run >= n) {
            run -= n;
            n = dma_pages + 1;
        }
        if (run >= RDCU_BIG_PAGES_KEEP) return 1;
        b = e;
    }
    return 0;
}

/* The class cores take large blocks from the heap first to spare the DMA
   pages for controllers and bounce buffers (record 0036, section 11.6), but
   leave RDCU_BIG_KEEP of it where the pages have a run: a stream's requests
   and a device plugged in later have the heap alone.
   Check the table before taking pages: a class free has only the address. */
void *rdcu_big_alloc(u32 size)
{
    u32 i, phys, left = rdcu_os.heap_size - rdcu_os.heap_used;
    void *p = NULL;
    if (size < RDCU_BIG_MIN) return rdcu_heap_alloc(size);
    if (left >= size && left - size >= RDCU_BIG_KEEP) p = heap_take(size, 0);
    if (p != NULL) return p;

    for (i = 0; i < RDCU_BIG_MAX; i++)
        if (big_blocks[i].lin == NULL) break;
    if (!dma_keeps_run((size + 4095) >> 12)) {
        p = heap_take(size, 0);
        if (p != NULL) return p;
    }
    if (i < RDCU_BIG_MAX)
        p = dma_take(size, 4096, 0, &phys, 0);
    if (p == NULL) {
        p = heap_take(size, 0);
        if (p != NULL) return p;
        rdcu_log("dos: class memory: neither the heap nor the pages had room for ");
        rdcu_logu(size);
        rdcu_log(" bytes\n");
        return NULL;
    }
    big_blocks[i].lin = p;
    big_blocks[i].size = size;
    rdcu_os.big_pages++;
    if (rdcu_os.big_pages > rdcu_os.big_pages_peak)
        rdcu_os.big_pages_peak = rdcu_os.big_pages;
    return p;
}

void rdcu_big_free(void *p)
{
    u32 addr = (u32)p, i;
    if (p == NULL) return;
    if (addr >= heap_lo && addr < heap_hi) {
        rdcu_heap_free(p);
        return;
    }
    for (i = 0; i < RDCU_BIG_MAX; i++) {
        if (big_blocks[i].lin == p) {
            rdcu_dma_give(p, big_blocks[i].size);
            big_blocks[i].lin = NULL;
            big_blocks[i].size = 0;
            rdcu_os.big_pages--;
            return;
        }
    }
    rdcu_log("dos: a free of what is not a block of the heap or the pages: ");
    rdcu_logx(addr);
    rdcu_log("\n");
}


/* ---- time ---- */

/* ---- the lock: one global lock (record 0008, gap U2), a depth count here ----

   Every core call runs with interrupts off, the deferred run never runs while
   the worker runs except inside the worker's own inline wait, and the worker
   parks only at a wait, where the depth must be 0 (record 0002, section 4.3). */
u32 rdcu_lock_depth;            /* the seam's one lock, or every lock of the contract held (rdcusvc.c) */
#define lock_depth rdcu_lock_depth


/* ---- events: a flag in the seam's opaque storage (record 0008, gap U3), or
   in the contract's RDCU_EVENT (rdcusvc.c) ---- */
typedef struct {
    volatile u32 signaled;
} RDCU_DOS_EV;
RDCU_C_ASSERT(RdcuDosEventFits, sizeof(RDCU_DOS_EV) <= sizeof(RDCU_EVENT));
#define REV(e) ((RDCU_DOS_EV *)(e))


/* the wait parked now: its controller's cancel word, which ends it as its
   event does (the contract alone; NULL on the seam) */
static volatile u32 *wait_cancel;

int rdcu_os_signalled(void *ev)
{
    return (ev != NULL && REV(ev)->signaled != 0) || (wait_cancel != NULL && *wait_cancel != 0);
}

/* ---- the waits ----

   Before the call's budget is spent: 50 us stalls with the deferred run between
   them. After it: park, and return in a later call. A sleep never ends early.
   Off the work stack, or with the lock held, nothing may park: the wait is
   served inline, counted and logged once (the code read makes no such wait). */
static u32 breach_logged;

/* 1 the event signalled, 0 the time passed, 2 the cancel word set (cancel NULL on
   the seam: never) */
int rdcu_wait_until(u32 end, void *evp, volatile u32 *cancel)
{
    RDCU_DOS_EV *ev = REV(evp);
    int parkable = rdcu_on_work_stack() && lock_depth == 0;
    int parked = 0;
    u32 now;
    if (!parkable) {
        rdcu_os.breaches++;
        if (!breach_logged) {
            breach_logged = 1;
            rdcu_log(lock_depth ? "dos: a wait with the lock held: served inline\n"
                                : "dos: a wait off the work stack: served inline\n");
        }
    }
    for (;;) {
        /* the contract's order: cancelled over signalled over timed out */
        if (cancel != NULL && *cancel != 0) return 2;
        if (ev != NULL && ev->signaled) return 1;
        now = rdcu_ms();
        if ((s32)(now - end) >= 0) break;
        if (parkable && rdcu_budget_spent()) {
            if (!parked) rdcu_os.parks++;
            parked = 1;
            wait_cancel = cancel;
            rdcu_park(end, ev);
            wait_cancel = NULL;
            continue;
        }
        rdcu_inline_poll();
        if (cancel != NULL && *cancel != 0) return 2;
        if (ev != NULL && ev->signaled) return 1;
        rdcu_os.stalls++;
        rdcu_udelay(50);
    }
    if (ev != NULL) {
        /* the deadline passed: one more look, as the NT host has it */
        rdcu_inline_poll();
        if (cancel != NULL && *cancel != 0) return 2;
        return ev->signaled != 0;
    }
    if (parked && now - end > rdcu_os.late_max) rdcu_os.late_max = now - end;
    return 0;
}

/* the events and the waits of this host's own class side on the contract
   (rdcuosn.h; record 0002, section 4.47.3): the seam's, under this host's
   names, with no controller's cancel word */
void rdcu_ev_init(void *ev)
{
    REV(ev)->signaled = 0;
}

void rdcu_ev_set(void *ev)
{
    REV(ev)->signaled = 1;
}

int rdcu_ev_wait(void *ev, u32 ms)
{
    return rdcu_wait_until(rdcu_ms() + ms, ev, NULL);
}

void rdcu_sleep_ms(u32 ms)
{
    rdcu_wait_until(rdcu_ms() + ms, NULL, NULL);
}

/* ---- PCI configuration: mechanism #1, the address register saved and restored
   (record 0002, section 8), used only where the PCI BIOS reports it (rdcuusb.c):
   rdcu_pci_read and rdcu_pci_write, below the table of the controllers left */

/* ---- the controllers left (design record 0008, sections 2.1, 3.1 and 4.1;
   section 10 as built) ----

   A table of the USB controllers found, filled once before the core's
   discovery by rdcu_hide_plan, from /HC, /NOHC and BIOS EDD paths, a group of
   an EHCI and its companions decided whole. A function left answers this
   host's reads as rdc-usb-core's record 0014 asks (RDCU_HIDE_ID at offset 0,
   its header type as found, all ones elsewhere) and is never written, so the
   core never looks at it and nothing of this host writes it. */
struct rdcu_hide rdcu_hide;

static int hexd(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int rdcu_hc_parse(const char *s, u16 *out, u32 max)
{
    u32 n = 0;
    if (s == NULL || *s == 0) return -1;
    for (;;) {
        u32 v[3], k;
        for (k = 0; k < 3; k++) {
            u32 lim = k == 2 ? 1 : 2, digits = 0, x = 0;
            int d;
            while (digits < lim && (d = hexd(*s)) >= 0) {
                x = x * 16 + (u32)d;
                digits++;
                s++;
            }
            if (digits == 0) return -1;  /* a digit too many fails the separator's test below */
            v[k] = x;
            if (k < 2) {
                if (*s != (k == 0 ? ':' : '.')) return -1;
                s++;
            }
        }
        if (v[1] > 31 || v[2] > 7 || n >= max) return -1;
        out[n++] = (u16)((v[0] << 8) | (v[1] << 3) | v[2]);
        if (*s == 0) return (int)n;
        if (*s != ',') return -1;
        s++;
    }
}

static int in_list(const u16 *l, int n, u32 bdf)
{
    int i;
    for (i = 0; i < n; i++)
        if (l[i] == bdf) return 1;
    return 0;
}

static struct rdcu_hide_hc *hide_find(struct rdcu_hide *t, u32 bdf)
{
    u32 i;
    for (i = 0; i < t->n; i++)
        if (t->hc[i].bdf == bdf) return &t->hc[i];
    return NULL;
}

#define NOTE(e, a, b) do { if (note) note((e), (a), (b)); } while (0)

/* /NOMSC's check (record 0008, section 4.3, question 126 (c)): the controller
   the BIOS names for one of its disks by EDD 3.0's device path, in the result
   buffer of INT 13h 48h as rdcubm.c's edd3_usb reads it (record 0002, section
   4.34: the size at least 1Eh, the key BEDDh at 1Eh, the length 24h at 20h,
   the bytes 1Eh to 41h summing to 0, the interface type "USB" at 28h padded
   with spaces or zeros), with the host bus type "PCI" at 24h, padded with a
   space or a zero, and the interface path's PCI bus, slot and function at 30h,
   31h and 32h (the device parameter table's layout as Linux's
   include/uapi/linux/edd.h, struct edd_device_params, gives it). A slot past
   1Fh or a function past 7 is no location. */
int rdcu_edd_pci_usb(const u8 *e, u16 *bdf)
{
    u32 i;
    u8 sum = 0;
    if ((e[0] | (u32)e[1] << 8) < 0x1E) return 0;
    if ((e[0x1E] | (u32)e[0x1F] << 8) != 0xBEDD) return 0;
    if (e[0x20] != 0x24) return 0;
    for (i = 0x1E; i <= 0x41; i++) sum = (u8)(sum + e[i]);
    if (sum != 0) return 0;
    if (e[0x24] != 'P' || e[0x25] != 'C' || e[0x26] != 'I' || (e[0x27] != ' ' && e[0x27] != 0)) return 0;
    if (e[0x28] != 'U' || e[0x29] != 'S' || e[0x2A] != 'B') return 0;
    for (i = 0x2B; i < 0x30; i++)
        if (e[i] != ' ' && e[i] != 0) return 0;
    if (e[0x31] > 31 || e[0x32] > 7) return 0;
    *bdf = (u16)((u32)e[0x30] << 8 | (u32)e[0x31] << 3 | e[0x32]);
    return 1;
}


void rdcu_hide_plan(struct rdcu_hide *t, const struct rdcu_hcsw *in, const u32 *found, u32 nfound,
                    void (*note)(u32 ev, u32 a, u32 b))
{
    u16 hc[RDCU_HIDE_LIST], no[RDCU_HIDE_LIST], ms[RDCU_HCSW_EDD];
    int nhc = 0, nno = 0, nms = 0, bad = 0, hc_on = 0, k;
    u32 i, j;
    zero(t, sizeof(*t));
    for (i = 0; i < nfound; i++) {
        struct rdcu_hide_hc *h;
        if (t->n == RDCU_HIDE_MAX) {
            t->more++;
            continue;
        }
        h = &t->hc[t->n++];
        h->bdf = (u16)(found[i] & 0xFFFF);
        h->group = h->bdf;
        h->type = (u8)(found[i] >> 16);
    }
    /* a UHCI or OHCI to the EHCI of its bus and device, as rdc-usb-core links
       companions (its usbdisc.c, LinkCompanions; record 0008, section 3.1) */
    for (i = 0; i < t->n; i++) {
        if (t->hc[i].type != 0x00 && t->hc[i].type != 0x10) continue;
        for (j = 0; j < t->n; j++)
            if (t->hc[j].type == 0x20 && (t->hc[j].bdf & ~7u) == (t->hc[i].bdf & ~7u)) t->hc[i].group = t->hc[j].bdf;
    }
    if (in != NULL && in->magic == RDCU_HCSW_MAGIC) {
        if (in->given & RDCU_HCSW_HC) {
            nhc = rdcu_hc_parse(in->hc, hc, RDCU_HIDE_LIST);
            if (nhc < 0) {
                NOTE(RDCU_HN_BADSW, 0, RDCU_HCSW_HC);
                bad = 1;
                nhc = 0;
            } else {
                hc_on = 1;
            }
        }
        if (in->given & RDCU_HCSW_NOHC) {
            nno = rdcu_hc_parse(in->nohc, no, RDCU_HIDE_LIST);
            if (nno < 0) {
                NOTE(RDCU_HN_BADSW, 0, RDCU_HCSW_NOHC);
                bad = 1;
                nno = 0;
            }
        }
        /* /NOMSC: the controllers the BIOS names for its USB disks by EDD 3.0
           left to it with their groups, so that a stick the BIOS numbered
           stays its drive (record 0008, section 4.3, question 126 (c)) */
        if (in->given & RDCU_HCSW_NOMSC) {
            for (k = 0; k < RDCU_HCSW_EDD; k++) {
                u16 b;
                if (!rdcu_edd_pci_usb(in->edd[k], &b)) continue;
                if (!in_list(ms, nms, b)) ms[nms++] = b;
                NOTE(RDCU_HN_EDD, b, 0x80u + (u32)k);
            }
            if (nms == 0) NOTE(RDCU_HN_EDDNONE, 0, 0);
            t->edd = (u32)nms;
        }
    }
    if (bad) {
        /* the user meant to narrow what this driver takes, and how is not
           known: nothing is taken (question 563) */
        for (i = 0; i < t->n; i++) t->hc[i].why = RDCU_HW_BADSW;
        t->hidden = t->n;
        return;
    }
    for (k = 0; k < nhc; k++)
        if (!hide_find(t, hc[k])) NOTE(RDCU_HN_NOMATCH, hc[k], RDCU_HCSW_HC);
    for (k = 0; k < nno; k++)
        if (!hide_find(t, no[k])) NOTE(RDCU_HN_NOMATCH, no[k], RDCU_HCSW_NOHC);
    for (k = 0; k < nms; k++)
        if (!hide_find(t, ms[k])) NOTE(RDCU_HN_EDDNOMATCH, ms[k], 0);
    /* Each group is decided whole: /NOHC on the group's EHCI (or a
       controller alone), then /NOMSC or /HC on any controller in the group. */
    for (i = 0; i < t->n; i++) {
        u32 g = t->hc[i].group;
        int named = 0, bios = 0;
        for (j = 0; j < t->n; j++) {
            if (t->hc[j].group != g) continue;
            if (in_list(hc, nhc, t->hc[j].bdf)) named = 1;
            if (in_list(ms, nms, t->hc[j].bdf)) bios = 1;
        }
        if (in_list(no, nno, g)) t->hc[i].why = RDCU_HW_NOHC;
        else if (bios) t->hc[i].why = RDCU_HW_NOMSC;
        else if (hc_on && !named) t->hc[i].why = RDCU_HW_NOTHC;
        if (t->hc[i].why) t->hidden++;
    }
    for (k = 0; k < nno; k++) {
        struct rdcu_hide_hc *h = hide_find(t, no[k]);
        if (h && h->group != h->bdf && !in_list(no, nno, h->group)) NOTE(RDCU_HN_COMPANION, h->bdf, h->group);
    }
    for (k = 0; k < nhc; k++) {
        struct rdcu_hide_hc *h = hide_find(t, hc[k]);
        if (!h) continue;
        if (h->why == RDCU_HW_NOHC) NOTE(RDCU_HN_BOTH, h->bdf, 0);
        else if (h->why == RDCU_HW_NOMSC) NOTE(RDCU_HN_HCNOMSC, h->bdf, 0);
        else if (h->group != h->bdf && !in_list(hc, nhc, h->group)) NOTE(RDCU_HN_HCGROUP, h->bdf, h->group);
    }
}

/* more controllers than the table holds (total: all the scan found) while
   the block names any by a list or by /NOMSC's EDD check: a controller past
   the table could not be left, so USB is not started (record 0008, section 10.1) */
int rdcu_hide_refuse(const struct rdcu_hide *t, const struct rdcu_hcsw *in, u32 total)
{
    return total > t->n && in != NULL && in->magic == RDCU_HCSW_MAGIC &&
           ((in->given & (RDCU_HCSW_HC | RDCU_HCSW_NOHC)) != 0 || t->edd != 0);
}

u32 rdcu_hand_add(u16 *list, u32 n, u32 bdf)
{
    u32 i;
    if (n > RDCU_HAND_MAX) n = RDCU_HAND_MAX;
    for (i = 0; i < n; i++)
        if (list[i] == (u16)bdf) return n;
    if (n == RDCU_HAND_MAX) return n;
    list[n] = (u16)bdf;
    return n + 1;
}

u32 rdcu_hand_out(u16 *out, const u16 *in, u32 n_in, const struct rdcu_hand_hc *hc, u32 n, u32 fenced)
{
    u32 i, k = 0;
    for (i = 0; i < n_in && i < RDCU_HAND_MAX; i++) k = rdcu_hand_add(out, k, in[i]);
    for (i = 0; i < n; i++)
        if (fenced || hc[i].off || hc[i].kept) k = rdcu_hand_add(out, k, hc[i].bdf);
    return k;
}

/* Record 0017, section 10.5 (question 788): the controller is read and never written, as
   every controller left by the table is; one left already keeps its reason */
u32 rdcu_hide_inherit(struct rdcu_hide *t, u32 bdf)
{
    struct rdcu_hide_hc *h = hide_find(t, bdf);
    if (h == NULL || h->why != RDCU_HW_TAKEN) return 0;
    h->why = RDCU_HW_LOADER;
    t->hidden++;
    return 1;
}

/* Record 0002, section 4.12's option (b), built with record 0008, section 10.10:
   where the shell says the disk DOS started from was not read through the BIOS
   (RDCU_HCSW_BOOT), the controller its EDD 3.0 device path names is left, and
   its group with it, as /NOHC leaves a group (record 0008, section 3.1), so that
   the disk DOS runs from stays with the BIOS and the rest are taken. A controller
   left already keeps its reason; one /HC names is left all the same, the BIOS's
   disk keeping its drive (as question 577's /HC against /NOMSC). 1 where the BIOS
   names no USB controller the driver serves or the table overflowed (a
   companion may lie outside it): no controller is to be taken. */
int rdcu_hide_boot(struct rdcu_hide *t, const struct rdcu_hcsw *in)
{
    u16 b = 0;
    u32 i, g = 0, found = 0;
    if (in == NULL || in->magic != RDCU_HCSW_MAGIC || (in->given & RDCU_HCSW_BOOT) == 0) return 0;
    if (t->more != 0) return 1;         /* a companion may be outside the table */
    if (!rdcu_edd_pci_usb(in->boot, &b)) return 1;
    for (i = 0; i < t->n; i++)
        if (t->hc[i].bdf == b) {
            g = t->hc[i].group;
            found = 1;
            break;
        }
    if (!found) return 1;               /* the controller EDD names is not among those found */
    for (i = 0; i < t->n; i++) {
        struct rdcu_hide_hc *h = &t->hc[i];
        if (h->group != g) continue;
        if (h->why == RDCU_HW_TAKEN) {
            h->why = RDCU_HW_BOOTDISK;
            t->hidden++;
        } else if (h->why == RDCU_HW_NOTHC) {
            h->why = RDCU_HW_BOOTDISK;  /* /HC left it; the boot disk's reason is the truer one */
        }
    }
    return 0;
}

u32 rdcu_hide_why(u32 bdf)
{
    u32 i;
    for (i = 0; i < rdcu_hide.n; i++)
        if (rdcu_hide.hc[i].bdf == bdf) return rdcu_hide.hc[i].why;
    return RDCU_HW_TAKEN;
}

u32 rdcu_hide_dword(u32 bdf, u32 off, u32 (*rd)(u32 bdf, u32 off), int lines)
{
    off &= 0xFC;
    if (off == 0) return RDCU_HIDE_ID;
    if (off == 0x0C) return rd(bdf, 0x0C) | 0xFF00FFFFUL;     /* the header type, byte 0Eh, as found */
    if (lines && off == 0x3C) return rd(bdf, 0x3C);
    return 0xFFFFFFFFUL;
}

/* RDCU_FN_HCS names why a controller is not taken (record 0008, section
   10.9): the table's reason first, since the core never sees a controller
   the table leaves; then the type switches,
   which the core's discovery obeys (record 0002, section 4.27) */
u32 rdcu_hc_why(u32 bdf, u32 type)
{
    u32 w = rdcu_hide.hidden ? rdcu_hide_why(bdf) : RDCU_HW_TAKEN;
    if (w != RDCU_HW_TAKEN) return w;
    return rdcu_hc_left(rdcu_hc_leave(rdcu_opts), type) ? RDCU_HW_TYPESW : RDCU_HW_TAKEN;
}

u32 rdcu_hide_group(u32 bdf)
{
    u32 i;
    for (i = 0; i < rdcu_hide.n; i++)
        if (rdcu_hide.hc[i].bdf == bdf) return rdcu_hide.hc[i].group;
    return bdf;
}

static u32 pci_raw(u32 bdf, u32 off)
{
    u32 save = inl(0xCF8), v;
    outl(0xCF8, 0x80000000UL | (bdf << 8) | (off & 0xFC));
    v = inl(0xCFC);
    outl(0xCF8, save);
    return v;
}

u32 rdcu_pci_found(u32 bdf, u32 off)
{
    return pci_raw(bdf, off);
}

void rdcu_pci_put(u32 bdf, u32 off, u32 val, u32 size)
{
#ifdef RDCU_TEST_HO21
    const char *trace = "HO19 CFGWRITE\r\n";
#endif
    u32 save = inl(0xCF8);
#ifdef RDCU_TEST_HO21
    /* Log at the data-write boundary even before the core log is drained. */
    while (*trace) outb(0xE9, (u8)*trace++);
#endif
    outl(0xCF8, 0x80000000UL | (bdf << 8) | (off & 0xFC));
    if (size == 1) outb((u16)(0xCFC + (off & 3)), (u8)val);
    else if (size == 2) outw((u16)(0xCFC + (off & 2)), (u16)val);
    else outl(0xCFC, val);
    outl(0xCF8, save);
}

/* configuration space as this host's own parts read and write it, a function the
   table leaves answered as record 0014 asks and never written: rdcutpl.c's
   (record 0002, section 4.47.3), as the seam's OsPciRead and OsPciWrite were
   until section 4.47.5 */
u32 rdcu_pci_read(u32 bdf, u32 off, u32 size)
{
    u32 v = rdcu_hide.hidden && rdcu_hide_why(bdf) ? rdcu_hide_dword(bdf, off, pci_raw, 0) : pci_raw(bdf, off);
    v >>= (off & 3) * 8;
    if (size == 1) v &= 0xFF;
    else if (size == 2) v &= 0xFFFF;
    return v;
}

void rdcu_pci_write(u32 bdf, u32 off, u32 val, u32 size)
{
    if (rdcu_hide.hidden && rdcu_hide_why(bdf)) {
        rdcu_hide.refused++;            /* a function left is never written (record 0008, section 2.1) */
        return;
    }
    rdcu_pci_put(bdf, off, val, size);
}


/* ---- the settings: a fixed table, no switch read in this proof (record 0002,
   sections 4.3 and 4.4). Each name the core asks is logged once with the answer. ---- */
static int same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == 0 && *b == 0;
}

/* The file and its diagnostics arrive in INIT memory. The name map and the
   rows kept for later calls live entirely in the image. */
#define INI_NAME(name, key, contract) {name, key, contract},
static const struct {
    const char *name;
    u16 key, contract;
} ini_names[] = { RDCU_INI_NAME_MAP(INI_NAME) };
#undef INI_NAME

#define INI_DETAIL(lo, hi, fallback, switches, flags, kind) {lo, hi, fallback, switches, flags, kind},
static const struct {
    u32 low, high, fallback;
    const char *switches;
    unsigned flags, kind;
} ini_details[] = { RDCU_INI_DETAILS(INI_DETAIL) };
#undef INI_DETAIL

static struct rdcu_ini_row ini_rows[RDCU_INI_KEY_COUNT];
static u8 ini_asked[RDCU_INI_KEY_COUNT];

const struct rdcu_ini_row *rdcu_ini_key(unsigned key)
{
    const struct rdcu_ini_row *row = &ini_rows[key];

#ifndef RDCU_TEST_BUILD
    if (ini_details[key].flags & RDCU_INI_TEST) return NULL;
#endif
    return row->source == RDCU_INI_SWITCH ||
           (row->source == RDCU_INI_FILE && row->present == 1) ? row : NULL;
}

const struct rdcu_ini_row *rdcu_ini_contract(unsigned id)
{
    unsigned i;

    for (i = 0; i < ARRAY_SIZE(ini_names); ++i)
        if (ini_names[i].contract == id)
            return rdcu_ini_key(ini_names[i].key);
    return NULL;
}

void rdcu_ini_xhci_switch(u32 timeout)
{
    struct rdcu_ini_row *row = &ini_rows[RDCU_INI_XHCICOMMANDTIMEOUTMS_ID];

    if (row->source == RDCU_INI_SWITCH && timeout)
        row->value = timeout;
}

/* /XPALIGN:n and /XDBREAD:n (rdc-usb-core record 0121): the shell keeps each value in its
   switch block as well as in the key's row, so that the switch still reaches the core
   when the settings results are unavailable and no row is handed over. */
void rdcu_ini_xhci_rules(const struct rdcu_hcsw *in)
{
    static const u16 key[2] = { RDCU_INI_XHCIPACKETALIGN_ID, RDCU_INI_XHCIDOORBELLREADBACK_ID };
    unsigned i;

    if (in == NULL || in->magic != RDCU_HCSW_MAGIC) return;
    for (i = 0; i < 2; ++i)
        if (in->xhci[i].given) {
            ini_rows[key[i]].source = RDCU_INI_SWITCH;
            ini_rows[key[i]].value = in->xhci[i].value;
        }
}

static void ini_log_setting(const char *name, u32 value, unsigned key, unsigned source)
{
    rdcu_log("dos: setting ");
    rdcu_log(name);
    rdcu_log(" = ");
    rdcu_logu(value);
    switch (source) {
    case RDCU_INI_FILE:
        rdcu_log(" (the file, line ");
        rdcu_logu(ini_rows[key].line);
        rdcu_log(")");
        break;
    case RDCU_INI_SWITCH:
        rdcu_log(" (the switch ");
        rdcu_log(ini_details[key].switches);
        rdcu_log(")");
        if (ini_rows[key].present) {
            rdcu_log(" (the file's value ");
            rdcu_logu(ini_rows[key].offered);
            rdcu_log(" is overridden)");
        }
        break;
    case RDCU_INI_HOST:
        rdcu_log(" (this host's)");
        break;
    default:
        rdcu_log(" (the core's default)");
        break;
    }
    rdcu_log("\n");
}

void rdcu_ini_log_value(const struct rdcu_ini_row *row, u32 value, unsigned source)
{
    unsigned key = (unsigned)(row - ini_rows);

    if (ini_asked[key]) return;
    ini_asked[key] = 1;
    ini_log_setting(ini_names[key].name, value, key, source);
}

static void ini_log_message(const struct rdcu_ini_msg *msg)
{
    char text[RDCU_INI_DIAG_SIZE];
    unsigned key = msg->key_index;
    if (key < RDCU_INI_KEY_COUNT)
        rdcu_ini_format(msg, ini_names[key].name, ini_details[key].low, ini_details[key].high, text);
    else rdcu_ini_format(msg, NULL, 0, 0, text);
    rdcu_log(text);
}

void rdcu_ini_init(const struct rdcu_ini_result *in, u32 len, void *work, u32 work_len)
{
    const struct rdcu_ini_result *result;
    const struct rdcu_ini_msg *msg;
    unsigned i;

    for (i = 0; i < RDCU_INI_KEY_COUNT; ++i) {
        ini_rows[i].source = RDCU_INI_DEFAULT;
        ini_rows[i].present = ini_asked[i] = 0;
    }
    if (!in) return;
    if (!len && (u32)in == RDCU_INI_UNAVAILABLE) {
        rdcu_log("dos: settings file diagnostics unavailable\n");
        return;
    }
    if (!work || len > work_len || len > RDCU_INI_MAX_BLOCK || len < sizeof(*in) ||
        in->magic != RDCU_INI_MAGIC || in->version != RDCU_INI_VERSION ||
        in->key_count != RDCU_INI_KEY_COUNT || in->file_status > RDCU_INI_FAILED ||
        in->msg_off != sizeof(*in) || in->msg_count > RDCU_INI_MSG_MAX ||
        len != sizeof(*in) + in->msg_count * sizeof(*msg) ||
        (u32)in->msg_count + in->omitted != in->errors) {
        rdcu_log("dos: settings file: invalid INIT results, ignored\n");
        return;
    }

    /* The pool is mapped but still unused. Only the rows need to outlive
       logging, before USB initialization takes the pool. */
    for (i = 0; i < len; ++i) ((u8 *)work)[i] = ((const u8 *)in)[i];
    result = work;
    for (i = 0; i < RDCU_INI_KEY_COUNT; ++i)
        ini_rows[i] = result->rows[i];

    rdcu_log("dos: settings file");
    if (result->file_status != RDCU_INI_SKIPPED) {
        rdcu_log(" ");
        rdcu_log(result->path_lin ? (const char *)result->path_lin : "RDCUSBD.INI");
        rdcu_log(":");
    }
    switch (result->file_status) {
    case RDCU_INI_SKIPPED: rdcu_log(" not read (/NOINI)\n"); break;
    case RDCU_INI_MISSING: rdcu_log(" not found\n"); break;
    case RDCU_INI_FAILED: rdcu_log(" could not be read\n"); break;
    default:
        rdcu_log(" ");
        rdcu_logu(result->settings);
        rdcu_log(" settings, ");
        rdcu_logu(result->errors);
        rdcu_log(result->errors == 1 ? " error (" : " errors (");
        rdcu_logu(result->msg_count);
        rdcu_log(" shown, ");
        rdcu_logu(result->omitted);
        rdcu_log(" omitted)\n");
        break;
    }
    if (result->msg_count) {
        msg = (const struct rdcu_ini_msg *)((const u8 *)result + result->msg_off);
        for (i = 0; i < result->msg_count; ++i) ini_log_message(&msg[i]);
    }
    if (result->omitted) {
        rdcu_logu(result->omitted);
        rdcu_log(" more diagnostics not shown\n");
    }
    for (i = 0; i < ARRAY_SIZE(ini_names); ++i) {
        unsigned key = ini_names[i].key;
        const struct rdcu_ini_row *row = rdcu_ini_key(key);

        if (row && ini_details[key].switches[0] && ini_names[i].contract == RDCU_INI_NO_CONTRACT) {
            if (key == RDCU_INI_DISABLECONTROLLERS_ID || key == RDCU_INI_USEINTERRUPTS_ID)
                continue;
            rdcu_ini_log_value(row, row->value, row->source);
        }
    }
}

static const char *asked[16];
static u32 nasked;

/* 1 in the test build (out\dos\test), whose settings only it asks for (record 0002, section 4.25) */
#ifdef RDCU_TEST_BUILD
u32 rdcu_test_build = 1;
/* never defined by scripts\build.ps1: a reading's own build of this file's test
   object gives the failure paths of a removal their step (rdcuej.c; record 0012,
   section 11, reading 3) */
#ifndef RDCU_TEST_SYNCFAIL
#define RDCU_TEST_SYNCFAIL 0
#endif
#else
u32 rdcu_test_build = 0;
#endif

extern u32 rdcu_log_level, rdcu_log_set;

/* The answer to a setting asked by its name, the seam's OsGetConfig's name and
   answers kept for the class side's twin, which reads its settings through it (rdcuclb.c, RdcuClChConfig; record 0002, section
   4.47.3), the core's own settings being the contract's table (rdcusvc.c) */
#define LOG_DBG     3                   /* usbnt.h's value, the cores' debug level */
static u32 ini_config(const char *Name, u32 v, u32 Default)
{
    u32 i;
    unsigned key = RDCU_INI_NO_KEY, source = RDCU_INI_DEFAULT;
    const struct rdcu_ini_row *row = NULL;

    for (i = 0; i < ARRAY_SIZE(ini_names); ++i)
        if (same(Name, ini_names[i].name)) {
            key = ini_names[i].key;
            row = rdcu_ini_key(key);
            break;
        }
    if (v != Default || same(Name, "RdcUsbMaxPciBus")) source = RDCU_INI_HOST;
    if (row) {
        source = row->source;
        /* These switches can combine with hardware policy or set individual
           bits of a mask. The host already computed their effective values. */
        if (key != RDCU_INI_USEINTERRUPTS_ID &&
            (source != RDCU_INI_SWITCH || key != RDCU_INI_DISABLECONTROLLERS_ID))
            v = row->value;
    }
    if (key == RDCU_INI_DEBUGLEVEL_ID && rdcu_log_set) {
        v = rdcu_log_level;
        source = RDCU_INI_HOST;
    } else if (key == RDCU_INI_DEBUGLEVEL_ID && (rdcu_opts & OPT_DEBUG)) {
        v = LOG_DBG;
        source = RDCU_INI_SWITCH;
    } else if (key == RDCU_INI_HUBMULTITT_ID && (rdcu_own & RDCU_SW_MULTITT) &&
               (!row || row->source == RDCU_INI_SWITCH)) {
        v = 1;
        source = RDCU_INI_SWITCH;
    }
    if (key != RDCU_INI_NO_KEY) {
        if (source == RDCU_INI_DEFAULT && ini_names[key].contract != RDCU_INI_NO_CONTRACT &&
            !(ini_details[key].flags & RDCU_INI_TEST))
            v = ini_details[key].fallback;
        if (ini_asked[key]) return v;
        ini_asked[key] = 1;
    } else {
        for (i = 0; i < nasked; i++)
            if (asked[i] == Name || same(asked[i], Name)) return v;
        if (nasked < ARRAY_SIZE(asked)) asked[nasked++] = Name;
    }
    ini_log_setting(Name, v, key, source);
    return v;
}

u32 OsGetConfig(const char *Name, u32 Default)
{
    u32 v = Default;
    if (same(Name, "RdcUsbMaxPciBus")) v = pci_last_bus;
    else if (same(Name, "RdcUsbDisableControllers")) v = rdcu_hc_leave(rdcu_opts);   /* /NOUHCI to /NOXHCI (section 4.27) */
    else if (same(Name, "RdcUsbUseInterrupts")) v = rdcu_irq_built(&rdcu_irq);  /* 1 with a line wanted (record 0004, section 14) */
    else if ((rdcu_opts & OPT_DEBUG) && same(Name, "RdcUsbDebugLevel")) v = LOG_DBG;   /* /D (section 4.10) */
    else if ((rdcu_own & RDCU_SW_MULTITT) && same(Name, "RdcUsbHubMultiTt")) v = 1;   /* /MULTITT (section 4.33) */
#ifdef RDCU_TEST_BUILD
    else if (same(Name, "RdcUsbOhciOutPackets")) v = 32;   /* the test build only: QEMU's OHCI (rdc-usb-core record 0009) */
    else if (same(Name, "RdcUsbTestEject")) v = 1;         /* the test build only: DOS's eject call stops a device (record 0002, section 4.25) */
    else if (same(Name, "RdcUsbTestSyncFail")) v = RDCU_TEST_SYNCFAIL;   /* the test build only: a removal's step failed or held (rdcuej.c) */
#endif
#ifdef RDCU_ON_CONTRACT
    else if (same(Name, "RdcUsbSerialRxTransfers")) v = 2;  /* record 0016, question 1036 */
    else if (same(Name, "RdcUsbSerialRxSize")) v = 1024;
#endif
    return ini_config(Name, v, Default);
}

/* the log's level on the contract: LOG_INFO, LOG_DBG with /D (rdcutest.c sets
   it at the init entry), or as RDCU_FN_SETOPT sets it (rdcuapid.c); the class
   side's level follows it, and the settings table gives it to the core at
   each controller's start (rdcusvc.c) */

u32 rdcu_log_level = LOG_DBG - 1;
u32 rdcu_log_set;

/* a line of the log at a level (rdcuosn.h), as the seam's UsbLog had it by the
   level */
void rdcu_logf(u32 level, const char *fmt, ...)
{
    char line[256];
    va_list ap;
    if (level > rdcu_log_level) return;
    va_start(ap, fmt);
    RdcuClUtFormatV(line, sizeof(line), fmt, ap);
    va_end(ap);
    rdcu_log(line);
}
