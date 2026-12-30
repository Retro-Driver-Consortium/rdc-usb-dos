/* The controllers' memory and windows, no controller touched: record 0010, sections
   6.3 and 19.8. */
#include "rdcuho.h"
#include "rdcvheap.h"
#include "rdcvcpu.h"
#include "rdcuvsvc.h"
#include "rdcuvrow.h"
#include "rdcuvexe.h"
extern u32 __cdecl rdcu_vmm_free_pages(void);
#include "rdcuvnvm.h"

#define PAGE_BYTES 4096UL
#define PAGE_FIXED 0x08UL
#ifdef RDCU_TEST_TRANSFER
#define PAGE_CONTIG_ALIGN 0x06UL
#define PROBE_PAGES (16UL * 1024 * 1024 / PAGE_BYTES)
#endif

extern void rdcu_exec_dma_range(u32 linear, u32 phys, u32 bytes);
extern const volatile u32 *rdcu_vxd_resident_generation(void);
static u32 heap_handle;
static const volatile RDHO_BLOCK *mapped_offer;
static u32 mapped_generation;
static int pool_pinned;
const struct rdcu_vnvm_part *rdcu_vnvm;

#ifdef RDCU_TEST_TRANSFER
static u32 contiguous_grant(void)
{
    u32 lo = 0, hi = PROBE_PAGES;

    while (lo < hi) {
        u32 pages = lo + (hi - lo + 1) / 2;
        u32 lin = 0, phys = 0;
        u32 handle = vmm_page_alloc(pages, 0, 0xFFFFFUL,
                                    PAGE_FIXED | PAGE_CONTIG_ALIGN, &phys, &lin);

        if (handle)
            vmm_page_free(handle);
        if (handle && lin)
            lo = pages;
        else
            hi = pages - 1;
    }
    return lo;
}

static void trace_value(u32 value)
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned int shift;

    outb(0xE9, ' ');
    for (shift = 32; shift; shift -= 4)
        outb(0xE9, digits[(value >> (shift - 4)) & 15]);
}

static void trace_pool(u32 contiguous, u32 heap_pages, u32 phys, u32 bytes)
{
    /* E9 record: max contiguous pages within the probe bound, fixed heap
     * pages, physical XMS base and XMS bytes. No controller was started. */
    outb(0xE9, 'R');
    outb(0xE9, 'D');
    outb(0xE9, 'H');
    outb(0xE9, 'O');
    trace_value(contiguous);
    trace_value(heap_pages);
    trace_value(phys);
    trace_value(bytes);
    outb(0xE9, 13);
    outb(0xE9, 10);
}
#endif

/* The window's length, from the address register (PCI Local Bus Specification
   3.0, section 6.2.5.1). DOS has stopped the controller; the decode is off
   while the register holds the pattern, and both are put back and read back:
   where they do not hold, *lost is set, and DOS may not start the controller. */
static u32 window_bytes(u32 bus, u32 dev, u32 fn, u32 bar, int *lost)
{
    u32 flags = cpu_save_cli();
    u32 command = rdcv_pci_read(bus, dev, fn, 4, 2), mask;

    rdcv_pci_write(bus, dev, fn, 4, command & ~3UL, 2);
    rdcv_pci_write(bus, dev, fn, 0x10, 0xFFFFFFFFUL, 4);
    mask = rdcv_pci_raw(bus, dev, fn, 0x10) & ~15UL;
    rdcv_pci_write(bus, dev, fn, 0x10, bar, 4);
    rdcv_pci_write(bus, dev, fn, 4, command, 2);
    if (rdcv_pci_raw(bus, dev, fn, 0x10) != bar || rdcv_pci_read(bus, dev, fn, 4, 2) != command)
        *lost = 1;
    cpu_restore(flags);
    return mask ? ~mask + 1 : 0;
}

/* The least each core reads: OHCI 1.0a section 7 (registers to 90h; the BAR
   is one page on a real controller, 256 bytes on QEMU's), EHCI 1.0
   section 2.1 (its capability length and operational registers, 256 bytes),
   xHCI 1.2 section 5.1 (runtime and doorbell arrays; at least 4 KB). */
u32 rdcu_window_length(u32 type, u32 bytes)
{
    static const u32 least[4] = { 0, 256, 256, 4096 };

    if (!type || type > 3 || bytes < least[type] || (bytes & (bytes - 1)))
        return 0;
    return type == 1 && bytes > 4096 ? 4096 : bytes > 0x10000UL ? 0x10000UL : bytes;
}

static int map_windows(const volatile RDHO_BLOCK *block, u32 dma, u32 bytes, int *lost)
{
    unsigned int i, count = block->header.pci_count;

    if (count > RDHO_PCI_MAX || block->header.pci_mechanism != 1 || !rdcv_pci_probe())
        return 0;
    for (i = 0; i < count; ++i) {
        RDHO_PCI row = rdcu_offered.pci[i];
        u32 phys, length;

        if (row.disposition != RDHO_RELEASED && row.disposition != RDHO_CANDIDATE)
            continue;
        if (row.reserved[1] & RDCU_ROW_NOMEM)
            continue;           /* not started: nothing of it is written */
        /* A row of the hot plug's, or one no longer there, is left out alone. */
        if (!rdcu_row_matches(&row)) {
            if (row.reserved[1] || rdcu_row_absent(&row))
                continue;
            return 0;
        }
        if (row.type == 0) {
            if (!(row.bar[4] & 1) || (row.bar[4] & ~3UL) > 0xFFE0 || !(row.bar[4] & ~3UL))
                return 0;
            continue;
        }
        phys = row.bar[0] & ~15UL;
        /* A 64-bit register is served where it lies below 4 GB. */
        if ((row.bar[0] & 1) || (row.bar[0] & 6) == 2 || !phys ||
            ((row.bar[0] & 6) == 4 && row.bar[1]))
            return 0;
        length = rdcu_window_length(row.type, window_bytes(row.bdf >> 8, (row.bdf >> 3) & 31,
                                                           row.bdf & 7, row.bar[0], lost));
        if (*lost && rdcu_row_absent(&row)) {
            *lost = 0;          /* pulled while sized: nothing of it to put back */
            continue;
        }
        if (*lost && row.reserved[1] && !rdcu_row_present(&row)) {
            *lost = 0;          /* another function there now: not written to */
            continue;
        }
        if (*lost && row.reserved[1]) {
            /* a plugged one never costs the rest: its memory access ended, it is left out */
            u32 bus = row.bdf >> 8, dev = (row.bdf >> 3) & 31, fn = row.bdf & 7;
            u32 flags = cpu_save_cli(), command = rdcv_pci_read(bus, dev, fn, 4, 2);

            rdcv_pci_write(bus, dev, fn, 4, command & ~7UL, 2);
            command = rdcv_pci_read(bus, dev, fn, 4, 2);
            cpu_restore(flags);
            if (!(command & 6)) {
                rdcu_offered.pci[i].reserved[1] |= RDCU_ROW_NOMEM;
                *lost = 0;
                continue;
            }
        }
        if (*lost)
            return 0;
        if (!length || length > 0xFFFFFFFFUL - phys ||
            (phys < dma + bytes && dma < phys + length) || !rdcv_map_ahead(phys, length)) {
            if (row.reserved[1])
                continue;
            return 0;
        }
    }
    return 1;
}

/* Called with saved flags before the first Starting publication. A
   later revocation or rewrite of the DOS result cannot unpin storage. */
int rdcu_transfer_pin(const volatile RDHO_BLOCK *block, u32 generation)
{
    if (!heap_handle || block != mapped_offer || generation != mapped_generation)
        return 0;
    pool_pinned = 1;
    return 1;
}

void rdcu_transfer_drop(void)
{
    /* Only the ordered stop can prove that a pinned lifetime has drained. */
    if (pool_pinned)
        return;
    rdcu_vnvm = NULL;           /* its state is in the heap */
    mapped_offer = NULL;
    mapped_generation = 0;
    if (heap_handle) {
        rdcv_heap_drop();
        vmm_page_free(heap_handle);
        heap_handle = 0;
    }
    rdcu_exec_dma_range(0, 0, 0);
}

/* The VxD drops its heap after publishing the clean outcome. DOS still
   owns the physical XMS lock and consumes that outcome at 1606h. */
void rdcu_transfer_finish(const volatile RDHO_BLOCK *block, u32 generation)
{
    if (block == mapped_offer && generation == mapped_generation &&
        block->result.generation == generation && block->result.phase == RDHO_EXIT &&
        block->result.terminal == RDHO_EXIT_SAFE) {
        pool_pinned = 0;
        rdcu_transfer_drop();
    }
}

/* An xHCI core keeps its device and transfer state in this memory: with a
   keyboard and a mouse it takes about 415 KB, the others about 10 KB. */
static u32 heap_pages(const volatile RDHO_BLOCK *block, int plugged)
{
    unsigned i;
    u32 pages = RDHO_HEAP_PAGES;

    for (i = 0; i < RDHO_PCI_MAX; ++i)
        if ((block->eligible & (1U << i)) && rdcu_offered.pci[i].type == 3 &&
            (plugged || !(rdcu_offered.pci[i].reserved[1] & RDHO_ROW_PLUGGED)))
            pages += RDHO_HEAP_XHCI_PAGES;
    return pages;
}

/* The size wanted on this machine, without the xHCI's pages. */
static u32 heap_wanted(void)
{
    if (rdcu_vmm_free_pages() < RDHO_HEAP_ROOM_PAGES)
        return RDHO_HEAP_PAGES;
#ifdef RDCU_PART_CAMERA
    if (!(rdcu_offered.settings.ownership & RDHO_SW_NOCAM))
        return RDHO_HEAP_CAM_PAGES;
#endif
    return RDHO_HEAP_BIG_PAGES;
}

/* The working memory in one piece: the size wanted, else the next smaller one. At each size
   a dock's xHCI goes before the computer's own controllers get a smaller piece; its rows are
   then marked, and not started. */
static u32 heap_take(const volatile RDHO_BLOCK *block, u32 *pages, u32 *linear)
{
    u32 extra = heap_pages(block, 1) - RDHO_HEAP_PAGES, own = heap_pages(block, 0) - RDHO_HEAP_PAGES;
    u32 size = heap_wanted(), unused = 0, handle;
    unsigned i;

    for (;;) {
        *linear = 0;
        *pages = size + extra;
        handle = vmm_page_alloc(*pages, 0, 0, PAGE_FIXED, &unused, linear);
        if (handle && *linear)
            return handle;
        if (handle)
            vmm_page_free(handle);
        if (own != extra) {
            *linear = 0;
            *pages = size + own;
            handle = vmm_page_alloc(*pages, 0, 0, PAGE_FIXED, &unused, linear);
            if (handle && *linear) {
                for (i = 0; i < RDHO_PCI_MAX; ++i)
                    if (rdcu_offered.pci[i].type == 3 && (rdcu_offered.pci[i].reserved[1] & RDHO_ROW_PLUGGED))
                        rdcu_offered.pci[i].reserved[1] |= RDCU_ROW_NOMEM;
                return handle;
            }
            if (handle)
                vmm_page_free(handle);
        }
        if (size == RDHO_HEAP_PAGES)
            return 0;
        size = size > RDHO_HEAP_BIG_PAGES ? RDHO_HEAP_BIG_PAGES : RDHO_HEAP_PAGES;
    }
}

/* Windows 3.0: Get_System_Time's check (core record 0035) can fail all its tries at one start and
   pass at the next (emulator readings). A failed check has taken nothing, so the preparation is
   made again, from rdcv_init, before the offer is declined. rdcv_init forgets every register
   window not mapped yet, so each preparation asks for the windows first. */
#define CLOCK_PREPARES 3
static int prepare_delivery(const volatile RDHO_BLOCK *block, u32 dma, u32 bytes, int *lost)
{
    int result, n;

    for (n = 1; ; n++) {
        if (!map_windows(block, dma, bytes, lost))
            return 0;
        result = rdcv_prepare();
#ifdef RDCU_TEST_TRANSFER
        if (result == RDCV_ERR_CLOCK && n == CLOCK_PREPARES)
            rdcv_log("RDCU CLOCK CHECK FAILED\n");
#endif
        if (result != RDCV_ERR_CLOCK || n == CLOCK_PREPARES)
            return result == RDCV_OK;
        rdcu_exec_init();
    }
}

/* 1: ready. 0: declined, with every controller as DOS left it. -1: declined, and a
   controller's PCI registers are not as DOS left them. */
int rdcu_transfer_prepare(const volatile RDHO_BLOCK *block)
{
    int lost = 0;
    u32 phys = block->dma_phys, bytes = block->dma_bytes;
    u32 dma_lin, heap_lin = 0;
    u32 pages = 0, heap_bytes;
#ifdef RDCU_TEST_TRANSFER
    u32 contiguous;
#endif

    if (heap_handle || (bytes != RDHO_DMA_BYTES && bytes != RDHO_DMA_DOCK_BYTES) || !phys ||
        (phys & (PAGE_BYTES - 1)) ||
        bytes > 0xFFFFFFFFUL - phys)
        return 0;
#ifdef RDCU_TEST_TRANSFER
    contiguous = contiguous_grant();
#endif
    heap_handle = heap_take(block, &pages, &heap_lin);
    heap_bytes = pages * PAGE_BYTES;
#ifdef RDCU_TEST_TRANSFER
    trace_pool(contiguous, heap_handle && heap_lin ? pages : 0, phys, bytes);
#endif
    if (!heap_handle || !heap_lin || heap_bytes > 0xFFFFFFFFUL - heap_lin)
        goto decline;
    dma_lin = vmm_map_phys(phys, bytes);
    rdcu_exec_dma_range(dma_lin, phys, bytes);
    /* The heap goes in after rdcv_prepare, whose own small pool it replaces. */
    if (!prepare_delivery(block, phys, bytes, &lost) ||
        rdcv_dma_shape() != 1 || rdcv_dma_overlaps(heap_lin, heap_bytes) ||
        !rdcv_dma_init(heap_lin, heap_bytes) ||
        !rdcu_run_prepare((volatile RDHO_BLOCK *)block, rdcu_vxd_resident_generation(), dma_lin))
        goto decline;
#ifdef RDCU_TEST_HOLD
    if (rdcu_test_hold == 10) {
        rdcv_log("RDCU TEST HOLD 10\n");
        goto decline;
    }
#endif
#ifdef RDCU_TEST_TRANSFER
    rdcv_log("DMA OK\r\n");
#endif
#ifdef RDCU_TEST_HOLD
    /* Where the pool is mapped, so that the reading can ask the PC's page tables. */
    rdcu_hold_figure("RDMAP", dma_lin);
#endif
    rdcu_vnvm = rdcu_vnvm_get();
    rdcu_vnvm->prepare(block);
    rdcu_run_nvme(rdcu_vnvm->busy());
    mapped_offer = block;
    mapped_generation = block->header.generation;
    return 1;

decline:
    rdcu_transfer_drop();
    return lost ? -1 : 0;
}
