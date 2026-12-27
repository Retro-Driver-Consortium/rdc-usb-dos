/* rdcutsv.c - RDCUCORE.BIN: the twenty services of rdc-usb-core's host
   contract that the handles of its rdcutbt.h call, the connection
   manager's (src/usb4/rdcutbt.c) and the hot plug's (src/usb4/rdcupcihp.c),
   on DOS, beside the interim seam (design record 0034, sections 3.1 and 3.2;
   questions 819 and 821, and questions 873 to 880 as built).

   Written new in rdc-usb-dos; not from WINUSB. Only these services are
   defined: RdcuSvcMemAlloc, RdcuSvcMemFree, RdcuSvcDmaAlloc, RdcuSvcDmaFree,
   RdcuSvcDmaKeep, RdcuSvcRegRead32, RdcuSvcRegWrite32, RdcuSvcPciRead,
   RdcuSvcPciWrite, RdcuSvcPciReadAt, RdcuSvcPciWriteAt, RdcuSvcStall,
   RdcuSvcSleep, RdcuSvcClockMs, RdcuSvcClockFine, RdcuSvcWaitCancelled,
   RdcuSvcWaitCancel, RdcuSvcWakeWork, RdcuSvcAtomicXchg and RdcuSvcLogLine;
   the controllers stay on the interim seam and no RdcuCtl handle exists in
   this image. Compiled with rdc-usb-core's src/include and src/usb4 and not
   with src/dos (rdcutsv.h); the DOS host is reached through rdcuplt.h. Built
   also for the build host against tests/dos-host/svcmodel.c and svcfab.c,
   whose models stand for rdcuplt.h.

   Built on the contract (RDCU_ON_CONTRACT), where the host's rdcusvc.c
   defines every service of the image once and gives a call on a handle of
   this kind to this unit, the twenty are defined under the names of
   rdcutsv.h instead (question 919). */
#include "rdcutsv.h"

/* ---- the handle ---- */

static int is_host(const RDCU_TSV_HOST *h)
{
    return h != RDCU_NULL && h->Magic == RDCU_TSV_MAGIC;
}

/* the first four bytes alone, copied as bytes: no member of another
   host's structure is read through this one's type */
int rdcu_tsv_is(const RDCU_HOST *h)
{
    const RDCU_U8 *b = (const RDCU_U8 *)(const void *)h;
    RDCU_U32 m;
    if (h == RDCU_NULL) return 0;
    m = (RDCU_U32)b[0] | (RDCU_U32)b[1] << 8 | (RDCU_U32)b[2] << 16 | (RDCU_U32)b[3] << 24;
    return m == RDCU_TSV_MAGIC;
}

void rdcu_tsv_init(RDCU_HOST *hp, RDCU_U32 kind, RDCU_U32 loc, struct rdcu_ctx *ctx)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    RDCU_U8 *p = (RDCU_U8 *)host;
    RDCU_U32 i;
    for (i = 0; i < (RDCU_U32)sizeof(*host); i++) p[i] = 0;
    host->Kind = kind;
    host->Loc = loc;
    host->Ctx = ctx;
    host->Magic = RDCU_TSV_MAGIC;
}

RDCU_STATUS rdcu_tsv_grant(RDCU_HOST *hp, const RDCU_U32 *ports, RDCU_U32 count)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    RDCU_U32 i;
    if (!is_host(host) || host->Kind != RDCU_TSV_HP || count > RDCU_PCIHP_PORTS_MAX ||
        (count != 0 && ports == RDCU_NULL))
        return RDCU_E_PARAM;
    for (i = 0; i < count; i++) host->Ports[i] = ports[i] & 0xFFFFUL;
    host->PortCount = count;
    return RDCU_OK;
}

int rdcu_tsv_reach(const RDCU_HOST *hp, RDCU_U32 loc)
{
    const RDCU_TSV_HOST *host = (const RDCU_TSV_HOST *)(const void *)hp;
    RDCU_U32 i, bus, b, sec, sub;
    if (!is_host(host) || host->Kind != RDCU_TSV_HP) return 0;
    bus = (loc >> 8) & 0xFFUL;
    for (i = 0; i < host->PortCount; i++) {
        if (loc == host->Ports[i]) return 1;
        /* PCI-to-PCI Bridge Architecture, section 3.2.5.3 to 3.2.5.5: dword 18h,
           the secondary bus in 15:8 and the subordinate in 23:16 */
        b = rdcu_plt_cfg_read(host->Ports[i], 0x18UL, 4UL);
        if (b == 0xFFFFFFFFUL) continue;
        sec = (b >> 8) & 0xFFUL;
        sub = (b >> 16) & 0xFFUL;
        if (sec != 0 && bus >= sec && bus <= sub) return 1;
    }
    return 0;
}

/* ---- memory ---- */

#if !defined(RDCU_ON_CONTRACT)
void *RdcuSvcMemAlloc(RDCU_SIZE size)
{
    return rdcu_plt_alloc((unsigned long)size);
}

void RdcuSvcMemFree(void *p)
{
    if (p != RDCU_NULL) rdcu_plt_free(p);
}
#endif

static int tsv_pow2(RDCU_U32 v)
{
    return v != 0 && (v & (v - 1UL)) == 0;
}

RDCU_U32 rdcu_tsv_dma_align(RDCU_U32 size, RDCU_U32 align, RDCU_U32 boundary)
{
    RDCU_U32 a = 4096UL, n;
    if (size == 0 || (align != 0 && !tsv_pow2(align)) || (boundary != 0 && !tsv_pow2(boundary))) return 0;
    if (boundary != 0 && size > boundary) return 0;
    if (align > a) a = align;
    if (boundary != 0) {
        /* the block's size rounded up to a power of two: aligned to it, the
           block lies inside one such span, so inside one span of the boundary */
        for (n = 4096UL; n < size; n <<= 1)
            if (n >= 0x80000000UL) return 0;
        if (n > a) a = n;
    }
    return a;
}

void *RDCU_TSV_SVC(RdcuSvcDmaAlloc, rdcu_tsv_svc_dma_alloc)(RDCU_HOST *hp, RDCU_SIZE size, RDCU_SIZE align,
                                                            RDCU_SIZE boundary, RDCU_DEVADDR *devaddr)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    unsigned long phys = 0;
    RDCU_U32 a;
    void *p;
    if (devaddr != RDCU_NULL) *devaddr = 0;
    if (!is_host(host) || devaddr == RDCU_NULL || host->DmaKept) return RDCU_NULL;
    a = rdcu_tsv_dma_align((RDCU_U32)size, (RDCU_U32)align, (RDCU_U32)boundary);
    if (a == 0) return RDCU_NULL;
    p = rdcu_plt_dma_alloc((unsigned long)size, a, &phys);
    if (p == RDCU_NULL) return RDCU_NULL;
    *devaddr = (RDCU_DEVADDR)phys;
    return p;
}

void RDCU_TSV_SVC(RdcuSvcDmaFree, rdcu_tsv_svc_dma_free)(RDCU_HOST *hp, void *p, RDCU_SIZE size)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    /* a kept handle's blocks are never given back */
    if (!is_host(host) || p == RDCU_NULL || host->DmaKept) return;
    rdcu_plt_dma_free(p, (unsigned long)size);
}

void RDCU_TSV_SVC(RdcuSvcDmaKeep, rdcu_tsv_svc_dma_keep)(RDCU_HOST *hp)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    if (is_host(host)) host->DmaKept = 1;
    rdcu_plt_dma_keep();
}

/* ---- the register window: the handle's BAR0 as the host mapped it ---- */

#if !defined(RDCU_ON_CONTRACT)
RDCU_U32 RdcuSvcRegRead32(volatile void *base, RDCU_U32 offset)
{
    return (RDCU_U32)rdcu_plt_rd32(base, (unsigned long)offset);
}

void RdcuSvcRegWrite32(volatile void *base, RDCU_U32 offset, RDCU_U32 value)
{
    rdcu_plt_wr32(base, (unsigned long)offset, (unsigned long)value);
}
#endif

/* ---- configuration space: mechanism #1, 256 bytes a function ---- */

/* length bytes at offset of the function at loc, by the widest aligned
   accesses; RDCU_OK, or RDCU_E_PARAM with nothing moved for a run that
   leaves the 256 bytes mechanism #1 reaches */
static RDCU_STATUS cfg_move(RDCU_U32 loc, RDCU_U32 offset, RDCU_U8 *buf, RDCU_U32 length,
                            RDCU_U32 *moved, int write)
{
    RDCU_U32 n, w, v, i;
    if (offset > 0x100UL || length > 0x100UL - offset) return RDCU_E_PARAM;
    for (n = 0; n < length; n += w) {
        RDCU_U32 off = offset + n;
        w = (off & 3UL) == 0 && length - n >= 4 ? 4UL : (off & 1UL) == 0 && length - n >= 2 ? 2UL : 1UL;
        if (write) {
            for (v = 0, i = 0; i < w; i++) v |= (RDCU_U32)buf[n + i] << (8 * i);
            rdcu_plt_cfg_write((unsigned long)loc, (unsigned long)off, (unsigned long)w, (unsigned long)v);
        } else {
            v = (RDCU_U32)rdcu_plt_cfg_read((unsigned long)loc, (unsigned long)off, (unsigned long)w);
            for (i = 0; i < w; i++) buf[n + i] = (RDCU_U8)(v >> (8 * i));
        }
        *moved = n + w;
    }
    return RDCU_OK;
}

static void tsv_zero(void *buffer, RDCU_U32 length)
{
    RDCU_U8 *b = (RDCU_U8 *)buffer;
    while (length--) *b++ = 0;
}

RDCU_STATUS RDCU_TSV_SVC(RdcuSvcPciRead, rdcu_tsv_svc_pci_read)(RDCU_HOST *hp, RDCU_U32 offset, void *buffer,
                                                                RDCU_U32 length, RDCU_U32 *moved)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    RDCU_STATUS s;
    if (moved != RDCU_NULL) *moved = 0;
    if (!is_host(host) || buffer == RDCU_NULL || moved == RDCU_NULL) return RDCU_E_PARAM;
    if (host->Kind != RDCU_TSV_CM) {
        tsv_zero(buffer, length);
        return RDCU_E_NOT_SUPPLIED;     /* the hot plug's handle has no function of its own */
    }
    if (host->Cancel == RDCU_CANCEL_GONE) {
        tsv_zero(buffer, length);
        return RDCU_E_GONE;
    }
    s = cfg_move(host->Loc, offset, (RDCU_U8 *)buffer, length, moved, 0);
    if (s != RDCU_OK) {
        host->Refused++;
        tsv_zero(buffer, length);
    }
    return s;
}

RDCU_STATUS RDCU_TSV_SVC(RdcuSvcPciWrite, rdcu_tsv_svc_pci_write)(RDCU_HOST *hp, RDCU_U32 offset,
                                                                  const void *buffer, RDCU_U32 length,
                                                                  RDCU_U32 *moved)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    RDCU_STATUS s;
    if (moved != RDCU_NULL) *moved = 0;
    if (!is_host(host) || buffer == RDCU_NULL || moved == RDCU_NULL) return RDCU_E_PARAM;
    if (host->Kind != RDCU_TSV_CM) return RDCU_E_NOT_SUPPLIED;
    if (host->Cancel == RDCU_CANCEL_GONE) return RDCU_E_GONE;
    s = cfg_move(host->Loc, offset, (RDCU_U8 *)buffer, length, moved, 1);
    if (s != RDCU_OK) host->Refused++;
    return s;
}

/* A function answered on a bus past the PCI BIOS's last: below a granted
   port, whose bus numbers the BIOS kept free or the hot plug gave.  The last
   bus is raised to it, for the callers that walk up to it (the controllers'
   own reads of other functions, the tool's list).  A bus where nothing
   answers raises nothing. */
static void at_reached(RDCU_U32 bus, RDCU_U32 loc)
{
    RDCU_U32 id;
    if (bus <= rdcu_plt_pci_last()) return;
    id = (RDCU_U32)rdcu_plt_cfg_read((unsigned long)loc, 0UL, 4UL);
    if (id != 0xFFFFFFFFUL && id != 0UL) rdcu_plt_pci_raise((unsigned long)bus);
}

/* Another function: for the hot plug's handle alone, within its grant's
   reach (record 0059, section 6.2), which is its bound: the PCI BIOS's last
   bus is not, since the buses below an empty port can lie past it; a connection manager's handle has no
   route. A call of no length answers whether the route exists. */
static RDCU_STATUS at_check(RDCU_TSV_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function,
                            RDCU_U32 length, RDCU_U32 *loc)
{
    if (!is_host(host)) return RDCU_E_PARAM;
    if (host->Kind != RDCU_TSV_HP) return RDCU_E_NOT_SUPPLIED;
    if (length == 0) return RDCU_OK;
    if (bus > 0xFFUL || device > 0x1FUL || function > 7UL) return RDCU_E_PARAM;
    *loc = (RDCU_U32)RDCU_PLT_LOC(bus, device, function);
    if (!rdcu_tsv_reach(RDCU_TSV_H(host), *loc)) return RDCU_E_PARAM;
    return RDCU_OK;
}

RDCU_STATUS RDCU_TSV_SVC(RdcuSvcPciReadAt, rdcu_tsv_svc_pci_read_at)(RDCU_HOST *hp, RDCU_U32 bus, RDCU_U32 device,
                                                                     RDCU_U32 function, RDCU_U32 offset,
                                                                     void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    RDCU_U32 loc = 0;
    RDCU_STATUS s;
    if (moved != RDCU_NULL) *moved = 0;
    if (moved == RDCU_NULL || (length != 0 && buffer == RDCU_NULL)) return RDCU_E_PARAM;
    s = at_check(host, bus, device, function, length, &loc);
    if (s == RDCU_OK && length != 0) {
        s = cfg_move(loc, offset, (RDCU_U8 *)buffer, length, moved, 0);
        if (s == RDCU_OK) at_reached(bus, loc);
    }
    if (s != RDCU_OK) {
        if (is_host(host) && s != RDCU_E_NOT_SUPPLIED) host->Refused++;
        if (buffer != RDCU_NULL) tsv_zero(buffer, length);
        *moved = 0;
    }
    return s;
}

RDCU_STATUS RDCU_TSV_SVC(RdcuSvcPciWriteAt, rdcu_tsv_svc_pci_write_at)(RDCU_HOST *hp, RDCU_U32 bus, RDCU_U32 device,
                                                                       RDCU_U32 function, RDCU_U32 offset,
                                                                       const void *buffer, RDCU_U32 length,
                                                                       RDCU_U32 *moved)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    RDCU_U32 loc = 0;
    RDCU_STATUS s;
    if (moved != RDCU_NULL) *moved = 0;
    if (moved == RDCU_NULL || (length != 0 && buffer == RDCU_NULL)) return RDCU_E_PARAM;
    /* lengths 1, 2 and 4 at an offset aligned to the length (question 1208) */
    if (length != 0 && ((length != 1 && length != 2 && length != 4) || (offset & (length - 1UL)) != 0)) {
        if (is_host(host)) host->Refused++;
        return RDCU_E_PARAM;
    }
    s = at_check(host, bus, device, function, length, &loc);
    if (s == RDCU_OK && length != 0) {
        s = cfg_move(loc, offset, (RDCU_U8 *)buffer, length, moved, 1);
        if (s == RDCU_OK) at_reached(bus, loc);
    }
    if (s != RDCU_OK) {
        if (is_host(host) && s != RDCU_E_NOT_SUPPLIED) host->Refused++;
        *moved = 0;
    }
    return s;
}

/* ---- time ---- */

#if !defined(RDCU_ON_CONTRACT)
void RdcuSvcStall(RDCU_U32 us)
{
    rdcu_plt_stall((unsigned long)us);
}

RDCU_U32 RdcuSvcClockMs(void)
{
    return (RDCU_U32)rdcu_plt_ms();
}
#endif

#if !defined(RDCU_ON_CONTRACT)
static struct rdcu_tsv_fine fine;

void RdcuSvcClockFine(RDCU_U32 *lo, RDCU_U32 *hi, RDCU_U32 *cpu)
{
    RDCU_U32 l, h;
    rdcu_tsv_fine(&fine, (RDCU_U32)rdcu_plt_ticks(), &l, &h);
    if (lo != RDCU_NULL) *lo = l;
    if (hi != RDCU_NULL) *hi = h;
    if (cpu != RDCU_NULL) *cpu = 0;     /* one processor */
}
#endif

RDCU_U32 rdcu_tsv_fine_rate(void)
{
    /* rdcu_plt_khz is the calibration's whole ticks a millisecond, or the
       PIT's 1193 for 1193.18: one more, so that the count never runs fast */
    return (RDCU_U32)rdcu_plt_khz() + 1UL;
}

/* With no thread (record 0034, section 3.2): within the call's budget the
   wait stalls and runs the seam's deferred run between its stalls, never
   the seam worker and never a handle's entry; past the budget it parks the
   handle's call on its own context, the wait going on in a later timer call.
   On the handle's own context only; made elsewhere it stalls to its end and
   never parks, and is counted. The minimum is never reported elapsed early:
   its end is one step of the clock past ms (rdcuhost.h, RdcuSvcClockMs). */
RDCU_U32 RDCU_TSV_SVC(RdcuSvcSleep, rdcu_tsv_svc_sleep)(RDCU_HOST *hp, RDCU_U32 ms)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    RDCU_U32 end;
    int own;
    if (!is_host(host)) return RDCU_WAIT_CANCELLED;
    host->Sleeps++;
    if (host->Cancel != RDCU_CANCEL_NONE) return RDCU_WAIT_CANCELLED;
    if (ms == 0) return RDCU_WAIT_ELAPSED;
    own = host->Ctx != RDCU_NULL && rdcu_ctx_current() == host->Ctx;
    if (!own) host->OffContext++;
    end = (RDCU_U32)rdcu_plt_ms() + ms + RDCU_TSV_CLOCK_RES_MS;
    for (;;) {
        if (host->Cancel != RDCU_CANCEL_NONE) return RDCU_WAIT_CANCELLED;
        if ((RDCU_I32)((RDCU_U32)rdcu_plt_ms() - end) >= 0) return RDCU_WAIT_ELAPSED;
        if (own && rdcu_plt_budget_spent()) {
            host->Parks++;
            (void)rdcu_ctx_park((unsigned long)end);
            continue;
        }
        host->Polls++;
        rdcu_plt_deferred();
        if (host->Cancel != RDCU_CANCEL_NONE) return RDCU_WAIT_CANCELLED;
        host->Stalls++;
        rdcu_plt_stall(RDCU_TSV_STALL_US);
    }
}

/* ---- the cancel word and the wake ---- */

RDCU_U32 RDCU_TSV_SVC(RdcuSvcWaitCancelled, rdcu_tsv_svc_wait_cancelled)(RDCU_HOST *hp)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    return is_host(host) ? host->Cancel : RDCU_CANCEL_GONE;
}

void RDCU_TSV_SVC(RdcuSvcWaitCancel, rdcu_tsv_svc_wait_cancel)(RDCU_HOST *hp, RDCU_U32 reason)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    if (!is_host(host)) return;
    /* set once; gone replaces stopping, never the other way */
    if (reason == RDCU_CANCEL_GONE || (reason == RDCU_CANCEL_STOPPING && host->Cancel == RDCU_CANCEL_NONE))
        host->Cancel = reason;
    host->Wake = 1;                     /* a parked wait is resumed to read it */
}

void RDCU_TSV_SVC(RdcuSvcWakeWork, rdcu_tsv_svc_wake_work)(RDCU_HOST *hp)
{
    RDCU_TSV_HOST *host = RDCU_TSV_OF(hp);
    if (is_host(host)) host->Wake = 1;
}

/* ---- the exchange (rdcu_tsv_xchg: rdcuctx.c, which every image keeps) ---- */

#if !defined(RDCU_ON_CONTRACT)
RDCU_U32 RdcuSvcAtomicXchg(volatile RDCU_U32 *p, RDCU_U32 value)
{
    return rdcu_tsv_xchg(p, value);
}

/* ---- the log ---- */

RDCU_BOOL RdcuSvcLogLine(const char *text)
{
    if (text == RDCU_NULL) return RDCU_FALSE;
    return rdcu_plt_log(text) ? RDCU_TRUE : RDCU_FALSE;
}
#endif
