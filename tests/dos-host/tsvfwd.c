/* tsvfwd.c - for svcmodel.c built on the contract (RDCU_ON_CONTRACT): a
   model of the host's one service set as rdcusvc.c gives it on the contract
   (design record 0034, section 11.2; record 0002, section 4.47; question
   919). Each of the eleven services that take a handle gives a handle of
   rdcutsv.h's kind to rdcutsv.c's own name and any other to a controller's
   path, here a count; the nine that take none are this set's own, over
   rdcuplt.h, with rdcutsv.c's fine count and exchange. Linked with rdcutsv.c
   built on the contract, the image's one definition of each service is this
   file's, so that the link is the check that rdcutsv.c then defines none of
   the twenty.

   Written new in rdc-usb-dos; test code, not a driver of this project. */
#include "../../src/dos/rdcutsv.h"

unsigned long tsvfwd_ctl;               /* calls given to the controllers' path */

/* a controller's record as rdcuhcc.h begins it: its own magic first */
struct RdcuHost {
    RDCU_U32 magic;
    RDCU_U32 bdf;
};
struct RdcuHost tsvfwd_ctl_host = { 0x48434344UL, 0 };

#define TSV_OR_CTL(call, ctl) do { if (rdcu_tsv_is(host)) return call; tsvfwd_ctl++; return ctl; } while (0)

void *RdcuSvcMemAlloc(RDCU_SIZE size) { return rdcu_plt_alloc((unsigned long)size); }
void RdcuSvcMemFree(void *p) { if (p != RDCU_NULL) rdcu_plt_free(p); }

void *RdcuSvcDmaAlloc(RDCU_HOST *host, RDCU_SIZE size, RDCU_SIZE align, RDCU_SIZE boundary, RDCU_DEVADDR *devaddr)
{
    TSV_OR_CTL(rdcu_tsv_svc_dma_alloc(host, size, align, boundary, devaddr), RDCU_NULL);
}

void RdcuSvcDmaFree(RDCU_HOST *host, void *p, RDCU_SIZE size)
{
    if (rdcu_tsv_is(host)) rdcu_tsv_svc_dma_free(host, p, size);
    else tsvfwd_ctl++;
}

void RdcuSvcDmaKeep(RDCU_HOST *host)
{
    if (rdcu_tsv_is(host)) rdcu_tsv_svc_dma_keep(host);
    else tsvfwd_ctl++;
}

RDCU_U32 RdcuSvcRegRead32(volatile void *base, RDCU_U32 offset)
{
    return (RDCU_U32)rdcu_plt_rd32(base, (unsigned long)offset);
}

void RdcuSvcRegWrite32(volatile void *base, RDCU_U32 offset, RDCU_U32 value)
{
    rdcu_plt_wr32(base, (unsigned long)offset, (unsigned long)value);
}

RDCU_STATUS RdcuSvcPciRead(RDCU_HOST *host, RDCU_U32 offset, void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    TSV_OR_CTL(rdcu_tsv_svc_pci_read(host, offset, buffer, length, moved), RDCU_E_FAILED);
}

RDCU_STATUS RdcuSvcPciWrite(RDCU_HOST *host, RDCU_U32 offset, const void *buffer, RDCU_U32 length,
                            RDCU_U32 *moved)
{
    TSV_OR_CTL(rdcu_tsv_svc_pci_write(host, offset, buffer, length, moved), RDCU_E_FAILED);
}

RDCU_STATUS RdcuSvcPciReadAt(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function,
                             RDCU_U32 offset, void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    TSV_OR_CTL(rdcu_tsv_svc_pci_read_at(host, bus, device, function, offset, buffer, length, moved),
               RDCU_E_FAILED);
}

RDCU_STATUS RdcuSvcPciWriteAt(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function,
                              RDCU_U32 offset, const void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    TSV_OR_CTL(rdcu_tsv_svc_pci_write_at(host, bus, device, function, offset, buffer, length, moved),
               RDCU_E_NOT_SUPPLIED);
}

void RdcuSvcStall(RDCU_U32 us) { rdcu_plt_stall((unsigned long)us); }
RDCU_U32 RdcuSvcClockMs(void) { return (RDCU_U32)rdcu_plt_ms(); }

static struct rdcu_tsv_fine fine;
void RdcuSvcClockFine(RDCU_U32 *lo, RDCU_U32 *hi, RDCU_U32 *cpu)
{
    RDCU_U32 l, h;
    rdcu_tsv_fine(&fine, (RDCU_U32)rdcu_plt_ticks(), &l, &h);
    if (lo != RDCU_NULL) *lo = l;
    if (hi != RDCU_NULL) *hi = h;
    if (cpu != RDCU_NULL) *cpu = 0;
}

RDCU_U32 RdcuSvcSleep(RDCU_HOST *host, RDCU_U32 ms)
{
    TSV_OR_CTL(rdcu_tsv_svc_sleep(host, ms), RDCU_WAIT_CANCELLED);
}

RDCU_U32 RdcuSvcWaitCancelled(RDCU_HOST *host)
{
    TSV_OR_CTL(rdcu_tsv_svc_wait_cancelled(host), RDCU_CANCEL_NONE);
}

void RdcuSvcWaitCancel(RDCU_HOST *host, RDCU_U32 reason)
{
    if (rdcu_tsv_is(host)) rdcu_tsv_svc_wait_cancel(host, reason);
    else tsvfwd_ctl++;
}

void RdcuSvcWakeWork(RDCU_HOST *host)
{
    if (rdcu_tsv_is(host)) rdcu_tsv_svc_wake_work(host);
    else tsvfwd_ctl++;
}

RDCU_U32 RdcuSvcAtomicXchg(volatile RDCU_U32 *p, RDCU_U32 value) { return rdcu_tsv_xchg(p, value); }

RDCU_BOOL RdcuSvcLogLine(const char *text)
{
    if (text == RDCU_NULL) return RDCU_FALSE;
    return rdcu_plt_log(text) ? RDCU_TRUE : RDCU_FALSE;
}
