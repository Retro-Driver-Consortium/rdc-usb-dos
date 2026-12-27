/* rdcutpl.c - RDCUCORE.BIN: rdcuplt.h on the DOS host, for the units on
   rdc-usb-core's host contract (design record 0034, section 3.1; question
   819, and questions 873 to 880 as built): the pool, the time base, the log,
   configuration space and the register window, as rdcuos.c and rdcutest.c
   give them to the interim seam, and the seam's deferred run and the call's
   budget from rdcuusb.c.

   Written new in rdc-usb-dos; not from WINUSB. Compiled with src/dos first,
   as rdcuos.c is; it includes neither rdc-usb-core's rdcuhost.h nor
   rdcutbt.h. */
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuplt.h"

u32 rdcu_tpl_kept;                      /* a handle's block kept: the XMS block is kept at the unload */

void *rdcu_plt_alloc(unsigned long size)
{
    return rdcu_heap_alloc((u32)size);
}

void rdcu_plt_free(void *p)
{
    rdcu_heap_free(p);
}

void *rdcu_plt_dma_alloc(unsigned long size, unsigned long align, unsigned long *phys)
{
    u32 ph = 0;
    void *p = rdcu_dma_take(size, align, &ph);
    *phys = ph;
    return p;
}

void rdcu_plt_dma_free(void *p, unsigned long size)
{
    rdcu_dma_give(p, (u32)size);
}

/* any context, never waits: the flag first, the note only into the buffered
   log, never to a sink inside the call (rdcuhost.h, RdcuSvcDmaKeep) */
void rdcu_plt_dma_keep(void)
{
    u32 first = !rdcu_tpl_kept;
    rdcu_tpl_kept = 1;
    if (first) (void)rdcu_log_line("dos: tbt: a handle's block kept: the XMS block is kept at the unload\n");
}

unsigned long rdcu_plt_ms(void)
{
    return rdcu_ms();
}

unsigned long rdcu_plt_ticks(void)
{
    return rdcu_ticks();
}

unsigned long rdcu_plt_khz(void)
{
    return rdcu_khz();
}

void rdcu_plt_stall(unsigned long us)
{
    rdcu_udelay(us);
}

/* the core's lines come without their end: one is added; a line too long for the
   buffer is dropped whole (RdcuSvcLogLine takes a whole line or nothing) */
int rdcu_plt_log(const char *line)
{
    char b[160];
    u32 n = 0;
    while (line[n] != 0 && n < sizeof(b) - 2) {
        b[n] = line[n];
        n++;
    }
    if (line[n] != 0) return 0;
    b[n++] = '\n';
    b[n] = 0;
    return rdcu_log_line(b) != 0;
}

unsigned long rdcu_plt_cfg_read(unsigned long loc, unsigned long off, unsigned long len)
{
    return rdcu_pci_read((u32)loc & 0xFFFFUL, (u32)off, (u32)len);
}

void rdcu_plt_cfg_write(unsigned long loc, unsigned long off, unsigned long len, unsigned long val)
{
    rdcu_pci_write((u32)loc & 0xFFFFUL, (u32)off, (u32)val, (u32)len);
}

void rdcu_plt_pci_raise(unsigned long bus)
{
    rdcu_os_pci_raise(bus);
}

unsigned long rdcu_plt_pci_bios_last(void)
{
    return rdcu_os_pci_bios_last();
}

unsigned long rdcu_plt_pci_last(void)
{
    return rdcu_os_pci_last();
}

volatile void *rdcu_plt_map(unsigned long phys, unsigned long len)
{
    return plat_mmio(phys, len);
}

/* The register window's page table and base, as rdcuplat.c lays them out
   (CORE_WIN + 3000h, MMIO_BASE): its one page table, which plat_mmio does
   not grow. */
#define TPL_PT_MMIO     ((volatile u32 *)(0x80000000UL + 0x3000))
#define TPL_MMIO_BASE   0xC0000000UL

static volatile u8 *peek_lin;           /* the page of the window the reads use */
static u32 peek_k;                      /* its entry in that page table */

/* rdcuplt.h: one page of the register window, taken once from plat_mmio
   mapped to physical page 0 (which no controller asks for, and which the
   image reads through its own linear 0 to 4 MB), pointed at each page read
   in turn and put back to page 0 before the return, so that plat_mmio's
   list of what it mapped stays true outside this call (question 960). */
unsigned long rdcu_plt_peek(unsigned long phys, unsigned char *out, unsigned long len)
{
    unsigned long done = 0, n, off, i;
    if (len == 0 || phys > 0xFFFFFFFFUL - len) return 0;
    if (peek_lin == 0) {
        volatile u8 *lin = (volatile u8 *)plat_mmio(0, 4096);
        if (lin == 0 || (((u32)lin - TPL_MMIO_BASE) >> 12) >= 1024UL) return 0;
        peek_k = ((u32)lin - TPL_MMIO_BASE) >> 12;
        peek_lin = lin;
    }
    while (done < len) {
        off = (phys + done) & 4095UL;
        n = 4096UL - off;
        if (n > len - done) n = len - done;
        TPL_PT_MMIO[peek_k] = ((phys + done) & ~4095UL) | 0x1B;     /* present, rw, PWT, PCD */
        reload_cr3();
        for (i = 0; i < n; i++) out[done + i] = peek_lin[off + i];
        done += n;
    }
    TPL_PT_MMIO[peek_k] = 0x1B;
    reload_cr3();
    return len;
}

unsigned long rdcu_plt_rd32(volatile void *base, unsigned long off)
{
    return *(volatile u32 *)((volatile u8 *)base + off);
}

void rdcu_plt_wr32(volatile void *base, unsigned long off, unsigned long val)
{
    *(volatile u32 *)((volatile u8 *)base + off) = val;
}

void rdcu_plt_deferred(void)
{
    rdcu_inline_poll();
}

int rdcu_plt_budget_spent(void)
{
    return rdcu_budget_spent();
}

void rdcu_plt_budget_start(void)
{
    rdcu_budget_begin();
}
