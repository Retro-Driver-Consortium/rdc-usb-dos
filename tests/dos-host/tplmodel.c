/* tplmodel.c - src/dos/rdcutpl.c: rdcuplt.h on the DOS host, the wrappers the
   units on rdc-usb-core's host contract reach (design record 0034, sections
   3.1 and 3.2).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host and run by scripts\build.ps1 and scripts/build.sh; a
   failure stops the build, and altered copies of rdcutpl.c must each fail it.

   Every call the unit makes of its host is faked here, as the existing models
   of this folder fake them: the pool and the DMA pages, the clock, the log
   line, configuration space, the register window and the seam's deferred run
   and budget. The model records what the unit passed and answers with values
   the checks below hold. */
#include <stdio.h>
#include <string.h>
#include "usbnt.h"
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuplt.h"

static unsigned checks, failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("tplmodel: FAIL %s\n", what);
    }
}

/* ---- the host's calls, faked ---- */

static unsigned alloc_calls, free_calls, dma_free_calls;
static unsigned long alloc_size;
static void *alloc_ret, *free_ptr, *dma_buf = (void *)0x1000;
static unsigned long dma_size, dma_align;
static u32 dma_phys;
static void *mmio_ret;
static unsigned mmio_calls;
static u32 mmio_phys, mmio_len;
static u32 pci_last = 0x5AUL;
static u32 now_ms = 111, now_ticks = 222, now_khz = 333, stall_us;
static unsigned deferred_calls, begin_calls;
static int budget_value;
static unsigned log_calls;
static char log_line[400];

static unsigned cfg_calls;
static unsigned cfg_bus, cfg_dev, cfg_fn, cfg_off, cfg_size, cfg_val;
static u32 cfg_answer = 0xCAFEBABEUL;

void *rdcu_heap_alloc(u32 Size) { alloc_calls++; alloc_size = Size; return alloc_ret; }
void rdcu_heap_free(void *Ptr) { free_calls++; free_ptr = Ptr; }
void rdcu_dma_give(void *Ptr, u32 Size) { dma_free_calls++; free_ptr = Ptr; (void)Size; }
static void cfg_note(u32 bdf, u32 off, u32 size)
{
    cfg_calls++;
    cfg_bus = (bdf >> 8) & 0xFFU; cfg_dev = (bdf >> 3) & 0x1FU; cfg_fn = bdf & 7U;
    cfg_off = off; cfg_size = size;
}
u32 rdcu_pci_read(u32 bdf, u32 off, u32 size)
{
    cfg_note(bdf, off, size);
    return cfg_answer;
}
void rdcu_pci_write(u32 bdf, u32 off, u32 val, u32 size)
{
    cfg_note(bdf, off, size);
    cfg_val = val;
}
void *rdcu_dma_take(u32 size, u32 align, u32 *phys)
{
    dma_size = size; dma_align = align;
    *phys = dma_phys;
    return dma_buf;
}
u32 rdcu_os_pci_last(void) { return pci_last; }
void rdcu_os_pci_raise(u32 bus) { if (bus > pci_last) pci_last = bus; }
u32 rdcu_os_pci_bios_last(void) { return 0x21UL; }
void *plat_mmio(u32 phys, u32 len)
{
    mmio_calls++; mmio_phys = phys; mmio_len = len;
    return mmio_ret;
}
u32 rdcu_ms(void) { return now_ms; }
u32 rdcu_ticks(void) { return now_ticks; }
u32 rdcu_khz(void) { return now_khz; }
void rdcu_udelay(u32 us) { stall_us = us; }
u32 rdcu_log_line(const char *s)
{
    log_calls++;
    strncpy(log_line, s, sizeof(log_line) - 1);
    log_line[sizeof(log_line) - 1] = 0;
    return 1;
}
void rdcu_inline_poll(void) { deferred_calls++; }
int rdcu_budget_spent(void) { return budget_value; }
void rdcu_budget_begin(void) { begin_calls++; }

/* rdcucpu.h gives this by a pragma on the build's compiler; the model supplies
   it where the compiler cannot */
#if defined(__GNUC__)
void reload_cr3(void) { }
#endif

int main(void)
{
    void *p;
    u32 phys;
    unsigned long loc;
    char line[200];
    unsigned char buf[16];
    int i;

    /* the pool: the size given to the allocator, the pointer given back */
    alloc_ret = (void *)0x2000;
    p = rdcu_plt_alloc(1234UL);
    check(p == alloc_ret && alloc_calls == 1 && alloc_size == 1234UL, "alloc");
    rdcu_plt_free(p);
    check(free_calls == 1 && free_ptr == p, "free");
    /* a DMA block: its size and alignment, the physical address written */
    dma_phys = 0x12345000UL;
    p = rdcu_plt_dma_alloc(8192UL, 4096UL, &phys);
    check(p == dma_buf && phys == 0x12345000UL && dma_size == 8192UL && dma_align == 4096UL, "dma alloc");
    rdcu_plt_dma_free(p, 8192UL);
    check(dma_free_calls == 1 && free_ptr == p, "dma free");
    /* a kept block's line once, and only once, until the keep is cleared */
    rdcu_tpl_kept = 0;
    log_calls = 0;
    rdcu_plt_dma_keep();
    check(rdcu_tpl_kept == 1 && log_calls == 1, "the keep's first line");
    check(strcmp(log_line, "dos: tbt: a handle's block kept: the XMS block is kept at the unload\n") == 0,
          "the keep's line");
    rdcu_plt_dma_keep();
    check(log_calls == 1, "the keep's second call is silent");
    rdcu_tpl_kept = 0;
    rdcu_plt_dma_keep();
    check(log_calls == 2, "the keep after it was cleared says so again");
    /* the time base */
    check(rdcu_plt_ms() == now_ms, "ms");
    check(rdcu_plt_ticks() == now_ticks, "ticks");
    check(rdcu_plt_khz() == now_khz, "khz");
    rdcu_plt_stall(77UL);
    check(stall_us == 77UL, "stall");
    /* the log: a line under the limit and its end added, the empty line, and
       the limit itself (158 characters; the end makes 159 of the 160 bytes) */
    log_calls = 0;
    check(rdcu_plt_log("abc") == 1 && strcmp(log_line, "abc\n") == 0, "a short line");
    check(rdcu_plt_log("") == 1 && strcmp(log_line, "\n") == 0, "the empty line");
    for (i = 0; i < 158; i++) line[i] = 'a';
    line[158] = 0;
    check(rdcu_plt_log(line) == 1 && strlen(log_line) == 159 && log_line[158] == '\n',
          "158 characters taken");
    for (i = 0; i < 159; i++) line[i] = 'a';
    line[159] = 0;
    log_calls = 0;
    log_line[0] = 0;
    check(rdcu_plt_log(line) == 0 && log_calls == 0 && log_line[0] == 0, "159 characters refused");
    /* configuration space: the location's bus, device and function */
    cfg_answer = 0x12345678UL;
    loc = RDCU_PLT_LOC(0x3C, 0x1F, 7);
    check(rdcu_plt_cfg_read(loc, 0x10UL, 4UL) == 0x12345678UL, "a read's answer");
    check(cfg_bus == 0x3C && cfg_dev == 0x1F && cfg_fn == 7 && cfg_off == 0x10UL && cfg_size == 4, "a read's location");
    check(RDCU_PLT_LOC(0, 0, 0) == 0 && RDCU_PLT_LOC(0xFF, 0x1F, 7) == 0xFFFFUL, "the location's form");
    rdcu_plt_cfg_write(RDCU_PLT_LOC(0x12, 6, 4), 0x40UL, 2UL, 0xBEEFUL);
    check(cfg_bus == 0x12 && cfg_dev == 6 && cfg_fn == 4 && cfg_off == 0x40UL && cfg_size == 2 && cfg_val == 0xBEEFUL,
          "a write's location and value");
    check(rdcu_plt_pci_last() == 0x5AUL, "the last bus");
    rdcu_plt_pci_raise(0x5CUL);
    check(rdcu_plt_pci_last() == 0x5CUL, "the last bus raised");
    check(rdcu_plt_pci_bios_last() == 0x21UL, "the PCI BIOS's last bus");
    /* the register window: what was asked, and the answer passed on */
    mmio_ret = (void *)0x3000;
    mmio_calls = 0;
    check(rdcu_plt_map(0x12340000UL, 0x2000UL) == (volatile void *)mmio_ret, "map's answer");
    check(mmio_calls == 1 && mmio_phys == 0x12340000UL && mmio_len == 0x2000UL, "map's arguments");
    /* peek: no length, a range past 4 GB, no page, and the range that just fits */
    mmio_ret = 0;
    mmio_calls = 0;
    check(rdcu_plt_peek(0x1000UL, buf, 0) == 0 && mmio_calls == 0, "peek of no length");
    check(rdcu_plt_peek(0xFFFFFFFEUL, buf, 4) == 0 && mmio_calls == 0, "peek past 4 GB");
    check(rdcu_plt_peek(0xFFFFFFFBUL, buf, 4) == 0 && mmio_calls == 1, "peek that just fits, no page");
    check(mmio_phys == 0 && mmio_len == 4096UL, "peek's page");
    check(rdcu_plt_peek(0x1000UL, buf, 16) == 0 && mmio_calls == 2, "peek, no page");
    check(rdcu_plt_peek(0x1000UL, buf, 16) == 0 && mmio_calls == 3, "peek again, no page kept");
    mmio_ret = (void *)0x1000;          /* a page outside the window */
    check(rdcu_plt_peek(0x1000UL, buf, 16) == 0 && mmio_calls == 4, "peek, a page outside the window");
    /* 32-bit reads and writes at an offset */
    memset(buf, 0, sizeof(buf));
    rdcu_plt_wr32(buf, 4, 0x11223344UL);
    check(rdcu_plt_rd32(buf, 4) == 0x11223344UL, "a register written and read");
    rdcu_plt_wr32(buf, 12, 0x55667788UL);
    check(rdcu_plt_rd32(buf, 12) == 0x55667788UL && rdcu_plt_rd32(buf, 4) == 0x11223344UL, "a second register");
    /* the deferred run and the budget */
    deferred_calls = begin_calls = 0;
    budget_value = 0;
    rdcu_plt_deferred();
    check(deferred_calls == 1, "the deferred run");
    check(rdcu_plt_budget_spent() == 0, "the budget not spent");
    budget_value = 1;
    check(rdcu_plt_budget_spent() == 1, "the budget spent");
    rdcu_plt_budget_start();
    check(begin_calls == 1, "a budget of its own");
    printf("tplmodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
