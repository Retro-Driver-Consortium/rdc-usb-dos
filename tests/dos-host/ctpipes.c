/* ctpipes.c - the class side's pipe operations on rdc-usb-core's adapted xHCI
   core (design record 0037, gap P, step 1's check for this host): the real
   rdc-usb-function-drivers adapter (rdcuclad.c) and this host's binding
   (rdcuclb.c) and services (rdcusvc.c), over the core's real device layer
   (src/xhci/xhci_adapt_dev.c), whose configuration's functions are this
   file's fakes, as rdc-usb-core's tests/host/test_xadapt_pipes.c fakes them.

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2, and run by scripts\build.ps1
   -Target src; a failure stops the build. A device is made as the core's
   enumeration makes it and bound through the adapter (RdcuClAcBind), its
   reset entries given (RdcuClAcSetReset); the cases drive the adapter's
   RdcuClPipeOpen, RdcuClPipeClose, RdcuClIfSelect and RdcuClDevReset, and
   the reset's restore sends its class request under the withdraw policy and
   opens the pipes again; a cancel in the middle, a failed port reset and a
   failed class request in the restore, each with End told the failure, the
   pipes left closed and the device absent after it.

   rdcucpu.h's ports are inline instructions, so this file stands in for it,
   as ctlink.c does. The core's front and port-switch helper
   (src/common/rdcufront.c and rdcupsw.c), its pipe walk (src/xhci/xhci_pipe.c)
   and the class adapter's units (rdcuclad.c, rdcuclcb.c, rdcuclch.c, rdcuclut.c)
   are given on the command line, each compiled with RDCU_ON_CONTRACT. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define RDCUCPU_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef unsigned long long u64;
typedef signed char s8;
typedef signed short s16;
typedef signed long s32;
typedef signed long long s64;
#ifndef NULL
#define NULL ((void *)0)
#endif
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
u8 inb(u16 port) { (void)port; return 0xFF; }
u16 inw(u16 port) { (void)port; return 0xFFFF; }
u32 inl(u16 port) { (void)port; return 0xFFFFFFFFUL; }
void outb(u16 port, u8 v) { (void)port; (void)v; }
void outw(u16 port, u16 v) { (void)port; (void)v; }
void outl(u16 port, u32 v) { (void)port; (void)v; }

#include "rdcuhost.h"
#include "rdcucore.h"
#include "rdcutest.h"
#include "rdcuirq.h"
#include "rdcuclac.h"
#include "rdcuclsv.h"
/* rdcuhcc.c's RdcuCoreList names one table of each class; this test links
   only the xHCI device layer and drives it through a table of its own, so
   the four names are stood in for here, never read (nothing is created). */
const RDCU_CORE RdcuCoreUhci, RdcuCoreOhci, RdcuCoreEhci, RdcuCoreXhci;
#include "xhci_adapt_dev.c"
/* no slot has a context here: a device's address is not known (contract 0.51) */
ULONG XhciSlotContextOffset(const XHCI_HC_LAYOUT *layout, ULONG slotId, ULONG *offset)
{
    (void)layout; (void)slotId; (void)offset;
    return XHCI_LAYOUT_OK + 1;
}
volatile ULONG *XhciCommonAt(PXHCI_EXTENSION ext, ULONG offset) { (void)ext; (void)offset; return NULL; }
#include "rdcuos.c"
#include "rdcusvc.c"
#include "rdcutsv.c"
#include "ctxchg.h"
#include "rdcuhcc.c"

#if RDCU_API_V09
void rdcu_ser_stopping(RDCU_HOST *host, int gone) { (void)host; (void)gone; }
void rdcu_ser_present(RDCU_HOST *host, RDCU_DEV *dev, int complete) { (void)host; (void)dev; (void)complete; }
void rdcu_ser_restarted(RDCU_HOST *host, int usable) { (void)host; (void)usable; }
#endif
void rdcu_ser_lost_host(RDCU_HOST *host) { (void)host; }
#include "rdcuclb.c"

#if RDCU_API_V09
int rdcu_hid_registered(void) { return 1; }

/* This fixture has no DOS storage inventory. */
int rdcu_api_xfer_storage(u32 id, RDCU_DEV *dev)
{
    (void)id;
    (void)dev;
    return 0;
}
#endif

/* what the image's storage and HID sides give the class side (rdcustor.c,
   rdcubm.c, rdcuhid.c), stood in for, as ctlink.c stands them in */
void rdcu_stor_departed(void) {}
void rdcu_usb_dev_said(const struct RdcuHost *h, RDCU_DEV *dev) { (void)h; (void)dev; }
RDCUCL_STATUS MscAttach(RDCU_HOST *Host, RDCU_DEV *Dev, const UCHAR *If, const UCHAR *End)
{ (void)Host; (void)Dev; (void)If; (void)End; return RDCUCL_OK; }
void MscLeft(RDCU_DEV *Dev) { (void)Dev; }
void MscService(void) {}
void MscTick(void) {}
/* rdcuirq.c, which rdcuos.c's answer to RdcUsbUseInterrupts reads: no line built */
struct rdcu_irq_state rdcu_irq;
u32 rdcu_irq_built(const struct rdcu_irq_state *st) { (void)st; return 0; }
/* The model starts the controllers in polling mode with no shared IRQ owners. */
u32 rdcu_irq_start_gate(const struct rdcu_irq_state *st, u32 line, u32 bdf)
{ (void)st; (void)line; (void)bdf; return 0; }
u32 rdcu_irq_start_line(const struct rdcu_irq_state *st, u32 line, u32 bdf)
{ (void)st; (void)line; (void)bdf; return 0; }
u32 rdcu_irq_shared_slot(const struct rdcu_irq_state *st, u32 line, u32 bdf)
{
    (void)st; (void)line; (void)bdf;
    return 0;
}

/* rdcutsv.c's rdcuplt.h, as ctlink.c stands it in */
static int plt_heap;
void *rdcu_plt_alloc(unsigned long size) { plt_heap++; return rdcu_heap_alloc((u32)size); }
void rdcu_plt_free(void *p) { plt_heap--; rdcu_heap_free(p); }
void *rdcu_plt_dma_alloc(unsigned long size, unsigned long align, unsigned long *phys)
{
    u32 ph = 0;
    void *p = rdcu_dma_take((u32)size, (u32)align, &ph);
    *phys = ph;
    return p;
}
void rdcu_plt_dma_free(void *p, unsigned long size) { rdcu_dma_give(p, (u32)size); }
void rdcu_plt_dma_keep(void) {}
unsigned long rdcu_plt_ms(void) { return rdcu_ms(); }
unsigned long rdcu_plt_ticks(void) { return rdcu_ticks(); }
unsigned long rdcu_plt_khz(void) { return 1000; }
void rdcu_plt_stall(unsigned long us) { (void)us; }
int rdcu_plt_log(const char *line) { (void)line; return 1; }
unsigned long rdcu_plt_cfg_read(unsigned long loc, unsigned long off, unsigned long len)
{
    (void)loc; (void)off; (void)len;
    return 0xFFFFFFFFUL;
}
void rdcu_plt_cfg_write(unsigned long loc, unsigned long off, unsigned long len, unsigned long val)
{
    (void)loc; (void)off; (void)len; (void)val;
}
unsigned long rdcu_plt_pci_last(void) { return 0; }
void rdcu_plt_pci_raise(unsigned long bus) { (void)bus; }
volatile void *rdcu_plt_map(unsigned long phys, unsigned long len) { (void)phys; (void)len; return 0; }
unsigned long rdcu_plt_rd32(volatile void *base, unsigned long off) { (void)base; (void)off; return 0xFFFFFFFFUL; }
void rdcu_plt_wr32(volatile void *base, unsigned long off, unsigned long val) { (void)base; (void)off; (void)val; }
void rdcu_plt_deferred(void) {}
int rdcu_plt_budget_spent(void) { return 0; }
void rdcu_plt_budget_start(void) {}
struct rdcu_ctx *rdcu_ctx_current(void) { return 0; }
int rdcu_ctx_park(unsigned long not_before) { (void)not_before; return 0; }

u32 rdcu_opts, rdcu_own, rdcu_have_tsc = 1, rdcu_mode;
volatile u32 rdcu_work_wake;
static u32 now_ms, lines;
static const char *first_log;
u32 rdcu_ms(void) { return now_ms++; }
u32 rdcu_ticks(void) { return now_ms; }
u32 rdcu_khz(void) { return 1000; }
void rdcu_udelay(u32 us) { (void)us; }
void rdcu_log(const char *s) { if (lines++ == 0) first_log = s; }
u32 rdcu_log_line(const char *s) { (void)s; lines++; return 1; }
void rdcu_logu(u32 v) { (void)v; }
void rdcu_logx(u32 v) { (void)v; }
int rdcu_on_work_stack(void) { return 1; }
int rdcu_budget_spent(void) { return 0; }
void rdcu_inline_poll(void) {}
void rdcu_park(u32 not_before, void *ev) { (void)not_before; (void)ev; }
void *plat_mmio(u32 phys, u32 len) { (void)phys; (void)len; return NULL; }
u32 rdcu_hc_leave(u32 opts) { return opts & 15; }
u32 rdcu_hc_left(u32 leave, u32 type) { return (leave >> (type >> 4)) & 1; }

/* a pool of 3,072 KB, below the default since design record 0042, as ctlink.c gives it */
#define CT_POOL (768UL * 4096)
static u8 pool[CT_POOL + 4096];
static int fails, checks;

static void check(int ok, const char *what, u32 v)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s (%lx)\n", what, (unsigned long)v);
    }
}

/* The pipe model links the device layer without the controller adapter.
   Its fabricated controller never starts, so any bind is a test failure. */
RDCU_STATUS RdcuXhciPswBind(RDCU_CTL *ctl,
                           RDCU_STATUS (*hook)(void *context, RDCU_U32 phase),
                           void *context)
{
    (void)ctl;
    (void)hook;
    (void)context;
    check(0, "unexpected port-switch binding in pipe model", 0);
    return RDCU_E_REFUSED;
}

/* ---- the core's table and the fabricated device ----------------------- */

static RDCU_CORE TestCore;
static struct RdcuHost Host;        /* the one controller's host, unstarted */
static XHCI_ADAPT_CTL Obj;
static PXHCI_CORE Core;
static UCHAR Scratch[HCD_SCRATCH_BYTES];
static HCD_PIPE_HOST Ep0Host;
static PHCD_USB_DEVICE Dev;

static RDCU_DEV *handle(void)
{
    return (RDCU_DEV *)(PVOID)Dev->Host;
}

static const RDCU_U8 *ep(ULONG offset)
{
    RDCU_DEV_INFO info;

    if (RdcuDevInfo(handle(), &info) != RDCU_OK || info.Config == RDCU_NULL)
        return (const RDCU_U8 *)RDCU_NULL;
    return info.Config + offset;
}

static RDCU_U32 usbd(void)
{
    return RdcuXhciDevUsbd(handle());
}

/* ---- the configuration descriptor ------------------------------------- */

/* Configuration 1: interface 0 at alternate 0 with a bulk IN 0x81 and a
   bulk OUT 0x02. */
static UCHAR Cfg[128];
static ULONG CfgLen;
static ULONG OffIf0, OffEp81, OffEp02;

static void cfgIface(UCHAR number, UCHAR alt, UCHAR endpoints)
{
    UCHAR *d = Cfg + CfgLen;

    d[0] = 9; d[1] = 4; d[2] = number; d[3] = alt; d[4] = endpoints;
    d[5] = 0xFF; d[6] = 0; d[7] = 0; d[8] = 0;
    CfgLen += 9;
}

static ULONG cfgEp(UCHAR address, UCHAR type, USHORT mps, UCHAR interval)
{
    UCHAR *d = Cfg + CfgLen;
    ULONG at = CfgLen;

    d[0] = 7; d[1] = 5; d[2] = address; d[3] = type;
    d[4] = (UCHAR)(mps & 0xFF); d[5] = (UCHAR)(mps >> 8); d[6] = interval;
    CfgLen += 7;
    return at;
}

static void cfgBuild(void)
{
    memset(Cfg, 0, sizeof(Cfg));
    Cfg[0] = 9; Cfg[1] = 2; Cfg[4] = 1; Cfg[5] = 1; Cfg[7] = 0x80;
    CfgLen = 9;
    OffIf0 = CfgLen;
    cfgIface(0, 0, 2);
    OffEp81 = cfgEp(0x81, 2, 512, 0);
    OffEp02 = cfgEp(0x02, 2, 512, 0);
    Cfg[2] = (UCHAR)(CfgLen & 0xFF);
    Cfg[3] = (UCHAR)(CfgLen >> 8);
}

/* ---- the core's configuration, faked ---------------------------------- */

static int OnceCalls;
static PHCD_PIPE add[32];

static int openCount(void)
{
    ULONG dci;
    int n = 0;

    for (dci = 2; dci < 32; dci++) {
        if (Dev->Pipes[dci] != NULL && Dev->Pipes[dci]->Host->Opened)
            n++;
    }
    return n;
}

static PHCD_PIPE recNew(ULONG dci, ULONG address, ULONG iface)
{
    PHCD_PIPE rec;
    PHCD_PIPE_HOST ph;

    rec = (PHCD_PIPE)calloc(1, sizeof(HCD_PIPE) + sizeof(HCD_PIPE_HOST));
    ph = (PHCD_PIPE_HOST)(rec + 1);
    rec->Host = ph;
    rec->Device = Dev;
    rec->Dci = dci;
    rec->EndpointAddress = address;
    rec->Interface = iface;
    ph->Head.Ctl = (RDCU_CTL *)(PVOID)&Obj;
    ph->Pipe = rec;
    return rec;
}

static void recFree(PHCD_PIPE rec)
{
    free(rec);
}

static void dismantle(ULONG iface)
{
    ULONG dci;

    for (dci = 2; dci < 32; dci++) {
        if (Dev->Pipes[dci] != NULL &&
            (iface >= 32 || Dev->Pipes[dci]->Interface == iface)) {
            recFree(Dev->Pipes[dci]);
            Dev->Pipes[dci] = NULL;
        }
    }
}

static ULONG makeRecords(const UCHAR *cd, ULONG total, ULONG number,
                         ULONG alt, PXHCI_CFG_ENTRY en, PXHCI_CFG_PIPE pipes,
                         PHCD_PIPE *into)
{
    XHCI_PIPE_IFACE iface;
    ULONG e;
    ULONG addr;
    ULONG dci;

    if (XhciPipeFindInterface(cd, total, number, alt, &iface) !=
        XHCI_PIPE_OK)
        return 0;
    for (e = 0; e < iface.EndpointCount; e++) {
        addr = cd[iface.EndpointOffset[e] + 2];
        dci = XhciPipeDci(addr);
        if (into[dci] != NULL)
            return 0;
        into[dci] = recNew(dci, addr, number);
        if (en != NULL) {
            pipes[en->PipeFirst + e].Handle = into[dci];
            pipes[en->PipeFirst + e].Address = addr;
            en->PipesAnswered = e + 1;
        }
    }
    return 1;
}

LONG hcdCfgSelectOnce(PXHCI_CORE hc, PHCD_USB_DEVICE dev,
                      PXHCI_CFG_SELECT sel)
{
    ULONG total;
    ULONG i;
    ULONG dci;

    OnceCalls++;
    (void)hc;
    sel->Outcome = XHCI_CFG_OUT_REFUSED;
    dismantle(32);
    dev->ConfigValue = 0;
    memset(dev->Alternate, 0, sizeof(dev->Alternate));
    free(dev->Selected);
    dev->Selected = NULL;
    dev->SelectedLength = 0;
    if (sel->Config == NULL) {
        sel->Outcome = XHCI_CFG_OUT_DONE;
        return XHCI_USBD_STATUS_SUCCESS;
    }
    total = (ULONG)sel->Config[2] | ((ULONG)sel->Config[3] << 8);
    for (dci = 0; dci < 32; dci++)
        add[dci] = NULL;
    for (i = 0; i < sel->Count; i++) {
        if (sel->Entries[i].Number >= 32 ||
            !makeRecords(sel->Config, total, sel->Entries[i].Number,
                         sel->Entries[i].Alternate, &sel->Entries[i],
                         sel->Pipes, add)) {
            for (dci = 2; dci < 32; dci++) {
                if (add[dci] != NULL)
                    recFree(add[dci]);
            }
            sel->Outcome = XHCI_CFG_OUT_CLEARED;
            return HCD_USBD_INVALID_PARAMETER;
        }
        dev->Alternate[sel->Entries[i].Number] =
            (UCHAR)sel->Entries[i].Alternate;
    }
    for (dci = 2; dci < 32; dci++)
        dev->Pipes[dci] = add[dci];
    dev->Selected = (PUCHAR)malloc(total);
    memcpy(dev->Selected, sel->Config, total);
    dev->SelectedLength = total;
    dev->ConfigValue = sel->Config[5];
    sel->Outcome = XHCI_CFG_OUT_DONE;
    return XHCI_USBD_STATUS_SUCCESS;
}

LONG hcdCfgSelectInterface(PXHCI_CORE hc, PHCD_USB_DEVICE dev,
                           PXHCI_CFG_SELECT sel)
{
    XHCI_PIPE_IFACE iface;
    ULONG dci;

    (void)hc;
    sel->Outcome = XHCI_CFG_OUT_REFUSED;
    if (XhciPipeFindInterface(dev->Selected, dev->SelectedLength,
                              sel->Entries[0].Number, sel->Entries[0].Alternate,
                              &iface) != XHCI_PIPE_OK)
        return HCD_USBD_INVALID_PARAMETER;
    dismantle(sel->Entries[0].Number);
    dev->Alternate[sel->Entries[0].Number] = 0;
    for (dci = 0; dci < 32; dci++)
        add[dci] = NULL;
    (void)makeRecords(dev->Selected, dev->SelectedLength,
                      sel->Entries[0].Number, sel->Entries[0].Alternate,
                      &sel->Entries[0], sel->Pipes, add);
    for (dci = 2; dci < 32; dci++) {
        if (add[dci] != NULL)
            dev->Pipes[dci] = add[dci];
    }
    dev->Alternate[sel->Entries[0].Number] =
        (UCHAR)sel->Entries[0].Alternate;
    sel->Outcome = XHCI_CFG_OUT_DONE;
    return XHCI_USBD_STATUS_SUCCESS;
}

LONG hcdCfgSelectAnswer(PXHCI_CORE hc, PHCD_USB_DEVICE dev, LONG usbd)
{
    (void)hc; (void)dev;
    return usbd;
}

LONG hcdCfgReset(PXHCI_CORE hc, PHCD_USB_DEVICE dev, PHCD_PIPE pipe,
                 ULONG parts)
{
    (void)hc; (void)dev; (void)pipe; (void)parts;
    return XHCI_USBD_STATUS_SUCCESS;
}

static int PortCalls;
static ULONG PortGate;
static LONG PortUsbd = XHCI_USBD_STATUS_SUCCESS;

LONG hcdCfgResetPort(PXHCI_CORE hc, PHCD_USB_DEVICE dev)
{
    (void)hc; (void)dev;
    PortCalls++;
    PortGate = dev->Host->Gate;
    return PortUsbd;
}

ULONG hcdCfgStreamsClose(PXHCI_CORE hc, PHCD_USB_DEVICE dev, PHCD_PIPE pipe)
{
    (void)hc; (void)dev;
    pipe->Streams = NULL;
    return RDCU_STREAMS_SUCCESS;
}

/* no stream is opened here: the pipe operations under test ask for none */
ULONG hcdCfgStreamsCount(PXHCI_CORE hc, PHCD_USB_DEVICE dev, PHCD_PIPE pipe, ULONG speedClass)
{
    (void)hc; (void)dev; (void)pipe; (void)speedClass;
    return 0;
}

ULONG hcdCfgStreamsOpen(PXHCI_CORE hc, PHCD_USB_DEVICE dev, PHCD_PIPE pipe, ULONG speedClass,
                        PRDCU_STREAMS_REQUEST rq, ULONG exact)
{
    (void)hc; (void)dev; (void)pipe; (void)speedClass; (void)rq; (void)exact;
    return RDCU_STREAMS_INVALID_REQUEST;
}

RDCU_PIPE *RdcuXhciPipeHandle(struct _HCD_PIPE *pipe)
{
    (void)pipe;
    return RDCU_NULL;
}

static int CycleCalls;

VOID HcdCfgCycle(PXHCI_CORE hc, PHCD_USB_DEVICE dev)
{
    (void)hc; (void)dev;
    CycleCalls++;
}

VOID HcdEnumCycle(PXHCI_CORE hc, ULONG port, ULONG serial)
{
    (void)hc; (void)port; (void)serial;
}

VOID HcdIoPipePause(PXHCI_CORE hc, PHCD_PIPE pipe)
{
    (void)hc;
    pipe->Paused++;
}

void HcdCfgSelectSource(struct _HCD_CONTROLLER *hc,
                        struct _HCD_USB_DEVICE *dev, RDCU_U32 *function,
                        RDCU_U32 *mask, const RDCU_U8 **record,
                        RDCU_U32 *recordLength)
{
    (void)hc; (void)dev;
    *function = 0;
    *mask = 0;
    *record = RDCU_NULL;
    *recordLength = 0;
}

static int DrainCalls;

RDCU_STATUS XhciAdaptPipeDrain(RDCU_PIPE *pipe)
{
    DrainCalls++;
    (void)pipe;
    return RDCU_OK;
}

static int OutcomeCalls, SoftCalls;
static UCHAR SoftType, SoftRequest;
static ULONG SoftResult = HCD_CTL_DONE;     /* the class request's outcome */

ULONG HcdThreadControlOutcome(PXHCI_CORE hc, PHCD_USB_DEVICE dev,
                              UCHAR requestType, UCHAR request,
                              USHORT value, USHORT index, ULONG length,
                              PULONG bytes)
{
    (void)hc; (void)dev; (void)requestType; (void)request; (void)value;
    (void)index; (void)length;
    OutcomeCalls++;
    *bytes = 0;
    return HCD_CTL_DONE;
}

ULONG HcdThreadControlSoft(PXHCI_CORE hc, PHCD_USB_DEVICE dev,
                           UCHAR requestType, UCHAR request, USHORT value,
                           USHORT index, ULONG length, PULONG bytes)
{
    (void)hc; (void)dev; (void)value; (void)index; (void)length;
    SoftCalls++;
    SoftType = requestType;
    SoftRequest = request;
    *bytes = 0;
    return SoftResult;
}

static int LockDepth, LockFaults;

VOID XhciControllerLockAcquire(PXHCI_EXTENSION ext, XHCI_LOCK_WORD *oldIrql)
{
    (void)ext;
    *oldIrql = 0;
    if (LockDepth++ != 0)
        LockFaults++;
}

VOID XhciControllerLockRelease(PXHCI_EXTENSION ext, XHCI_LOCK_WORD oldIrql)
{
    (void)ext;
    (void)oldIrql;
    if (LockDepth-- != 1)
        LockFaults++;
}

ULONG HcdDeviceSpeedClass(PXHCI_CORE hc, PHCD_USB_DEVICE dev)
{
    (void)hc; (void)dev;
    return XHCI_SPEED_HIGH;
}

/* ---- the device, made as the core's enumeration makes it -------------- */

static void caseStart(void)
{
    memset(&Host, 0, sizeof(Host));
    Host.magic = RDCU_HCC_MAGIC;
    memset(&Obj, 0, sizeof(Obj));
    memset(Core, 0, sizeof(*Core));
    memset(Scratch, 0, sizeof(Scratch));
    Obj.Head.Core = &TestCore;
    Obj.Host = &Host;
    Obj.Core = Core;
    Obj.Started = 1;
    Core->Host = (PVOID)&Host;
    Core->CtlAdmitted = 1;
    Core->ScratchVa = Scratch;
    Dev = (PHCD_USB_DEVICE)calloc(1, sizeof(HCD_USB_DEVICE) +
                                         sizeof(HCD_DEVICE_HOST));
    Dev->Host = (struct _HCD_DEVICE_HOST *)(Dev + 1);
    Dev->Controller = (struct _HCD_CONTROLLER *)(PVOID)&Host;
    Dev->Host->Head.Ctl = (RDCU_CTL *)(PVOID)&Obj;
    Dev->Host->Dev = Dev;
    Dev->Ep0Pipe.Host = &Ep0Host;
    Dev->Ep0Pipe.Device = Dev;
    Dev->Ep0Pipe.Dci = 1;
    Ep0Host.Pipe = &Dev->Ep0Pipe;
    Ep0Host.Head.Ctl = (RDCU_CTL *)(PVOID)&Obj;
    Dev->Location = 3;
    Dev->Port = 3;
    Core->Ports[2].Device = Dev;
    Dev->Presented = 1;
    Dev->PdoGroup = 0x77;
    cfgBuild();
    Dev->Config = (PUCHAR)malloc(CfgLen);
    memcpy(Dev->Config, Cfg, CfgLen);
    Dev->ConfigLength = CfgLen;
    XhciAdaptDevPresenting(Dev);
    OnceCalls = 0;
    PortCalls = 0; PortGate = 0; PortUsbd = XHCI_USBD_STATUS_SUCCESS;
    DrainCalls = 0; OutcomeCalls = 0; SoftCalls = 0; SoftType = 0; SoftRequest = 0;
    SoftResult = HCD_CTL_DONE; CycleCalls = 0;
    LockDepth = LockFaults = 0;
}

static void caseEnd(void)
{
    ULONG dci;

    check(LockDepth == 0 && LockFaults == 0, "the controller lock balanced", 0);
    for (dci = 2; dci < 32; dci++) {
        if (Dev->Pipes[dci] != NULL)
            recFree(Dev->Pipes[dci]);
    }
    free(Dev->Selected);
    free(Dev->Config);
    free(Dev);
    Dev = NULL;
}

/* ---- the class side bound, one function -------------------------------- */

static RDCUCL_DEV *CDev;
static RDCUCL_PIPE *CPipe81, *CPipe02;

static RDCUCL_STATUS selectAll(void)
{
    return RdcuDevSelectConfig(handle(), Cfg, CfgLen, RDCU_NULL, 0);
}

static RDCUCL_STATUS openAt(ULONG offset, RDCUCL_PIPE **pipe)
{
    RDCUCL_PIPE_CAPS caps;

    caps.Transfers = 1;
    caps.MaxLength = 512;
    caps.MaxPackets = 0;
    caps.Interval = 0;
    return RdcuClPipeOpen(CDev, ep(offset), &caps, pipe);
}

/* the reset entries a class core gives (record 0008, section 3.8): Begin
   closes the pipes, Restore selects the alternate, sends its class request
   under the withdraw policy and opens the pipes again, End nothing. */
static int MyBeginCalls, MyRestoreCalls, MyEndCalls;
static RDCUCL_STATUS MyEndStatus;
static RDCU_U8 MySetup[8];
static int MyCancel;            /* set the cancel word inside the restore */

static void MyBegin(void *ctx)
{
    (void)ctx;
    MyBeginCalls++;
    if (CPipe81 != NULL) {
        RdcuClPipeClose(CPipe81);
        CPipe81 = NULL;
    }
    if (CPipe02 != NULL) {
        RdcuClPipeClose(CPipe02);
        CPipe02 = NULL;
    }
}

static RDCUCL_STATUS MyRestore(void *ctx)
{
    RDCUCL_STATUS s;
    ULONG bytes;

    (void)ctx;
    MyRestoreCalls++;
    s = RdcuClIfSelect(CDev, 0, 0);
    if (s != RDCUCL_OK)
        return s;
    memset(MySetup, 0, sizeof(MySetup));
    MySetup[0] = 0x21;
    MySetup[1] = 0x0A;
    if (MyCancel)
        Host.cancel = RDCU_CANCEL_STOPPING;
    s = RdcuClDevControl(CDev, MySetup, RDCU_NULL, 0, 500, &bytes);
    if (s != RDCUCL_OK)
        return RDCUCL_E_IO;
    if (openAt(OffEp81, &CPipe81) != RDCUCL_OK)
        return RDCUCL_E_IO;
    if (openAt(OffEp02, &CPipe02) != RDCUCL_OK)
        return RDCUCL_E_IO;
    return RDCUCL_OK;
}

static void MyEnd(void *ctx, RDCUCL_STATUS result)
{
    (void)ctx;
    MyEndCalls++;
    MyEndStatus = result;
}

static const RDCUCL_AC_RESET_OPS MyOps = { MyBegin, MyRestore, MyEnd };

/* ---- the cases --------------------------------------------------------- */

static void testOpenClose(void)
{
    RDCUCL_PIPE *p, *q;

    caseStart();
    selectAll();
    check(RdcuClAcBind(&Host, handle(), ep(OffIf0), RDCU_NULL, 0, &CDev) ==
              RDCUCL_OK, "a function bound", 0);
    check(RdcuClAcSetReset(CDev, &MyOps, RDCU_NULL) == RDCUCL_OK,
          "its reset entries given", 0);
    check(openAt(OffEp81, &p) == RDCUCL_OK && p != RDCU_NULL,
          "0x81 opened", 0);
    check(openAt(OffEp02, &q) == RDCUCL_OK && q != RDCU_NULL,
          "0x02 opened", 0);
    check(openAt(OffEp81, &q) == RDCUCL_E_PARAM,
          "a pipe already open refused", 0);
    check(RdcuClPipeClose(p) == RDCUCL_OK, "0x81 closed", 0);
    check(openAt(OffEp81, &q) == RDCUCL_OK, "opened again", 0);
    RdcuClPipeClose(q);
    RdcuClPipeClose(CPipe02);
    CPipe81 = CPipe02 = NULL;
    RdcuClAcUnbind(CDev);
    CDev = NULL;
    caseEnd();
}

/* The configuration below is modeled. All the class adapter allocations
   are served by the DOS pool, including slots reserved for queue growth. */
static void testIsoPair(void)
{
    const RDCUCL_PIPE_CAPS data_caps = { 32, 8192, 32, 0 };
    const RDCUCL_PIPE_CAPS feedback_caps = { 2, 32, 8, 0 };
    static void *held[CT_POOL / 4096];
    RDCUCL_PIPE *data = NULL, *feedback = NULL;
    RDCU_DEVADDR physical;
    u32 heap0, pages0, count = 0, i;
    void *heap;

    caseStart();
    Cfg[OffEp81 + 3] = 0x11; /* Isochronous IN feedback */
    Cfg[OffEp81 + 4] = 4;
    Cfg[OffEp81 + 5] = 0;
    Cfg[OffEp81 + 6] = 4;
    Cfg[OffEp02 + 3] = 1; /* Isochronous OUT data */
    Cfg[OffEp02 + 6] = 1;
    memcpy(Dev->Config, Cfg, CfgLen);
    check(selectAll() == RDCU_OK &&
          RdcuClAcBind(&Host, handle(), ep(OffIf0), RDCU_NULL, 0, &CDev) == RDCUCL_OK,
          "the isochronous function bound", 0);
    if (CDev == NULL) {
        caseEnd();
        return;
    }
    heap0 = rdcu_os.heap_used;
    pages0 = rdcu_os.dma_used;
    check(RdcuClPipeOpen(CDev, ep(OffEp02), &data_caps, &data) == RDCUCL_OK &&
          RdcuClPipeOpen(CDev, ep(OffEp81), &feedback_caps, &feedback) == RDCUCL_OK &&
          rdcu_os.dma_used == pages0 + 66 && rdcu_os.heap_used > heap0,
          "data and feedback coexist with growth slots reserved", rdcu_os.dma_used);
    if (feedback != NULL) RdcuClPipeClose(feedback);
    if (data != NULL) RdcuClPipeClose(data);
    check(rdcu_os.heap_used == heap0 && rdcu_os.dma_used == pages0,
          "closing both pipes returns their allocations", rdcu_os.dma_used);

    heap = RdcuSvcMemAlloc(rdcu_os.heap_size - heap0 - 16);
    check(heap != NULL &&
          RdcuClPipeOpen(CDev, ep(OffEp02), &data_caps, &data) == RDCUCL_E_NOMEM &&
          data == NULL && rdcu_os.dma_used == pages0,
          "available pages do not replace adapter heap", rdcu_os.heap_used);
    RdcuSvcMemFree(heap);

    while (count < ARRAY_SIZE(held)) {
        held[count] = RdcuSvcDmaAlloc(&Host, 4096, 4096, 0, &physical);
        if (held[count] == NULL) break;
        count++;
    }
    if (count > 65) {
        /* Two pages permit one bounce allocation before the next fails. */
        for (i = 0; i < 2; ++i) {
            RdcuSvcDmaFree(&Host, held[i], 4096);
            held[i] = NULL;
        }
        check(RdcuClPipeOpen(CDev, ep(OffEp02), &data_caps, &data) == RDCUCL_E_NOMEM &&
              data == NULL && rdcu_os.heap_used == heap0 &&
              rdcu_os.dma_used == pages0 + count - 2,
              "a partially allocated pipe returns its slots and pages", rdcu_os.dma_used);
        for (i = 3; i < count; i += 2) {
            RdcuSvcDmaFree(&Host, held[i], 4096);
            held[i] = NULL;
        }
        /* Fill the only two-page hole, leaving separated single pages. */
        for (i = 0; i < 2; ++i)
            held[i] = RdcuSvcDmaAlloc(&Host, 4096, 4096, 0, &physical);
        i = rdcu_os.dma_used;
        check(RdcuClPipeOpen(CDev, ep(OffEp02), &data_caps, &data) == RDCUCL_E_NOMEM &&
              data == NULL && rdcu_os.heap_used == heap0 && rdcu_os.dma_used == i,
              "separated pages do not fit a two-page bounce buffer", i);
    } else {
        check(0, "enough model pages to exercise fragmentation", count);
    }
    for (i = 0; i < count; ++i)
        if (held[i] != NULL) RdcuSvcDmaFree(&Host, held[i], 4096);
    check(rdcu_os.heap_used == heap0 && rdcu_os.dma_used == pages0,
          "allocation refusals leave the pool reusable", rdcu_os.dma_used);
    RdcuClAcUnbind(CDev);
    CDev = NULL;
    caseEnd();
}

static void testSelectAlt(void)
{
    RDCUCL_PIPE *p;

    caseStart();
    selectAll();
    check(RdcuClAcBind(&Host, handle(), ep(OffIf0), RDCU_NULL, 0, &CDev) ==
              RDCUCL_OK, "a function bound", 0);
    check(openAt(OffEp81, &p) == RDCUCL_OK, "0x81 opened", 0);
    check(RdcuClIfSelect(CDev, 0, 0) == RDCUCL_OK, "the alternate selected", 0);
    check(openAt(OffEp81, &p) == RDCUCL_OK, "0x81 opened again", 0);
    RdcuClPipeClose(p);
    CPipe81 = CPipe02 = NULL;
    RdcuClAcUnbind(CDev);
    CDev = NULL;
    caseEnd();
}

static void testPortReset(void)
{
    RDCUCL_PIPE *p;

    caseStart();
    selectAll();
    check(RdcuClAcBind(&Host, handle(), ep(OffIf0), RDCU_NULL, 0, &CDev) ==
              RDCUCL_OK, "a function bound", 0);
    check(RdcuClAcSetReset(CDev, &MyOps, RDCU_NULL) == RDCUCL_OK,
          "its reset entries given", 0);
    check(openAt(OffEp81, &CPipe81) == RDCUCL_OK &&
              openAt(OffEp02, &CPipe02) == RDCUCL_OK, "set up", 0);
    MyBeginCalls = MyRestoreCalls = MyEndCalls = 0;
    SoftCalls = 0; SoftType = 0; SoftRequest = 0;
    check(RdcuClDevReset(CDev, RDCUCL_RESET_PORT) == RDCUCL_OK,
          "the port reset", 0);
    check(MyBeginCalls == 1 && MyRestoreCalls == 1 && MyEndCalls == 1,
          "Begin, Restore and End once", 0);
    check(SoftCalls == 1 && SoftType == 0x21 && SoftRequest == 0x0A,
          "the class request under the withdraw policy reached the device", 0);
    check(CPipe81 != RDCU_NULL && CPipe02 != RDCU_NULL,
          "the pipes opened again", 0);
    check(MyEndStatus == RDCUCL_OK, "End told RDCUCL_OK", 0);
    check(PortCalls == 1 && PortGate == XHCI_ADAPT_GATE_CORE,
          "the core's reset inside the gate", 0);
    check(RdcuClPipeClose(CPipe81) == RDCUCL_OK &&
              RdcuClPipeClose(CPipe02) == RDCUCL_OK, "closed", 0);
    CPipe81 = CPipe02 = NULL;
    RdcuClAcUnbind(CDev);
    CDev = NULL;
    caseEnd();

    caseStart();
    selectAll();
    check(RdcuClAcBind(&Host, handle(), ep(OffIf0), RDCU_NULL, 0, &CDev) ==
              RDCUCL_OK, "a function bound", 0);
    check(RdcuClAcSetReset(CDev, &MyOps, RDCU_NULL) == RDCUCL_OK,
          "its reset entries given", 0);
    check(openAt(OffEp81, &CPipe81) == RDCUCL_OK &&
              openAt(OffEp02, &CPipe02) == RDCUCL_OK, "set up", 0);
    MyBeginCalls = MyRestoreCalls = MyEndCalls = 0;
    SoftCalls = 0;
    MyCancel = 1;
    check(RdcuClDevReset(CDev, RDCUCL_RESET_PORT) == RDCUCL_E_IO,
          "a cancel in the middle fails the reset", 0);
    check(SoftCalls == 0, "the class request not sent once the cancel word is set", 0);
    MyCancel = 0;
    check(RdcuClPipeClose(CPipe81) == RDCUCL_OK ||
              RdcuClPipeClose(CPipe81) == RDCUCL_E_PARAM, "the pipes closed by the reset", 0);
    CPipe81 = CPipe02 = NULL;
    RdcuClAcUnbind(CDev);
    CDev = NULL;
    caseEnd();

    /* the core's port reset failing: Begin and End, End told the failure,
       no Restore and no class request, the pipes left closed, and the
       device absent after it, a further reset refused */
    caseStart();
    selectAll();
    check(RdcuClAcBind(&Host, handle(), ep(OffIf0), RDCU_NULL, 0, &CDev) ==
              RDCUCL_OK, "a function bound", 0);
    check(RdcuClAcSetReset(CDev, &MyOps, RDCU_NULL) == RDCUCL_OK,
          "its reset entries given", 0);
    check(openAt(OffEp81, &CPipe81) == RDCUCL_OK &&
              openAt(OffEp02, &CPipe02) == RDCUCL_OK, "set up", 0);
    MyBeginCalls = MyRestoreCalls = MyEndCalls = 0;
    MyEndStatus = RDCUCL_OK;
    SoftCalls = 0;
    PortUsbd = XHCI_USBD_STATUS_DEV_NOT_RESPONDING;
    check(RdcuClDevReset(CDev, RDCUCL_RESET_PORT) == RDCUCL_E_GONE,
          "a failed port reset fails the reset, the device gone", 0);
    check(PortCalls == 1, "the core's reset made once", PortCalls);
    check(MyBeginCalls == 1 && MyRestoreCalls == 0 && MyEndCalls == 1,
          "Begin and End once, no Restore, after a failed port reset", MyRestoreCalls);
    check(MyEndStatus != RDCUCL_OK, "End told the failure", 0);
    check(SoftCalls == 0, "no class request after a failed port reset", SoftCalls);
    check(CPipe81 == RDCU_NULL && CPipe02 == RDCU_NULL && openCount() == 0,
          "the pipes left closed", openCount());
    check(RdcuClDevReset(CDev, RDCUCL_RESET_PORT) == RDCUCL_E_GONE && PortCalls == 1,
          "a further reset refused, the device absent", PortCalls);
    PortUsbd = XHCI_USBD_STATUS_SUCCESS;
    RdcuClAcUnbind(CDev);
    CDev = NULL;
    caseEnd();

    /* the restore's class request failing at the device: Restore fails, End
       told the failure, the pipes not opened again, the cycle asked, the
       device absent after it */
    caseStart();
    selectAll();
    check(RdcuClAcBind(&Host, handle(), ep(OffIf0), RDCU_NULL, 0, &CDev) ==
              RDCUCL_OK, "a function bound", 0);
    check(RdcuClAcSetReset(CDev, &MyOps, RDCU_NULL) == RDCUCL_OK,
          "its reset entries given", 0);
    check(openAt(OffEp81, &CPipe81) == RDCUCL_OK &&
              openAt(OffEp02, &CPipe02) == RDCUCL_OK, "set up", 0);
    MyBeginCalls = MyRestoreCalls = MyEndCalls = 0;
    MyEndStatus = RDCUCL_OK;
    SoftCalls = 0;
    SoftResult = HCD_CTL_FAILED;
    check(RdcuClDevReset(CDev, RDCUCL_RESET_PORT) == RDCUCL_E_IO,
          "a failed class request in the restore fails the reset", 0);
    check(MyBeginCalls == 1 && MyRestoreCalls == 1 && MyEndCalls == 1,
          "Begin, Restore and End once, the restore failing", 0);
    check(SoftCalls == 1, "the class request sent once", SoftCalls);
    check(MyEndStatus != RDCUCL_OK, "End told the failure", 0);
    check(CPipe81 == RDCU_NULL && CPipe02 == RDCU_NULL && openCount() == 0,
          "the pipes not opened again", openCount());
    check(CycleCalls == 1, "the device's cycle asked", CycleCalls);
    check(RdcuClDevReset(CDev, RDCUCL_RESET_PORT) == RDCUCL_E_GONE && PortCalls == 1,
          "a further reset refused, the device absent", PortCalls);
    SoftResult = HCD_CTL_DONE;
    RdcuClAcUnbind(CDev);
    CDev = NULL;
    caseEnd();

    caseStart();
    selectAll();
    check(RdcuClAcBind(&Host, handle(), ep(OffIf0), RDCU_NULL, 0, &CDev) ==
              RDCUCL_OK, "a function bound", 0);
    check(openAt(OffEp81, &p) == RDCUCL_OK, "set up", 0);
    check(RdcuClDevReset(CDev, RDCUCL_RESET_CYCLE) == RDCUCL_OK,
          "a cycle", 0);
    RdcuClAcUnbind(CDev);
    CDev = NULL;
    caseEnd();
}

static RDCUCL_STATUS declineHid(RDCU_HOST *host, RDCU_DEV *dev,
                               const UCHAR *iface, const UCHAR *end)
{
    (void)host;
    (void)dev;
    (void)iface;
    (void)end;
    return RDCUCL_E_PARAM;
}

static void testDeclinedHid(void)
{
    static const RDCUCL_CB_ROW row = {
        "HID", 3, RDCUCL_CB_ANY, declineHid, NULL, NULL, NULL, NULL
    };
    unsigned taken = 1, uncertain = 0;

    caseStart();
    Dev->Config[OffIf0 + 5] = 3;
    check(RdcuClCbRegister(&row) == RDCUCL_OK, "register a declining HID row", 0);
    check(RdcuClCbPresentReport(&Host, handle(), &taken, &uncertain) == RDCU_OK &&
          !taken && uncertain, "declined HID reports unproved class ownership", uncertain);
#if RDCU_API_V09
    check(RdcuSvcDevPresent(&Host, handle()) == RDCU_OK &&
          (rdcu_hcc_devs[0].xfer_state & HCC_XFER_UNPROVED) &&
          !(rdcu_hcc_devs[0].xfer_state & HCC_XFER_CLAIMED),
          "declined HID remains unproved in the DOS host", rdcu_hcc_devs[0].xfer_state);
    RdcuSvcDevAbsent(&Host, handle());
#endif
    caseEnd();
}

static void testClassMemory(void)
{
    u32 base = ((u32)pool + 4095) & ~4095UL;
    const struct hblk fake = { HEAP_MAGIC, sizeof(struct hblk), NULL, 0 };
    u32 page0, heap_used, frees;
    void *heap, *block;
    u8 *heap_end;

    rdcu_os_init(base, 0x100000UL, CT_POOL, 0);
    page0 = base + rdcu_os.heap_size;
    heap_used = rdcu_os.heap_used;
    /* Cover the class twin's heap path separately from its page fallback. */
    block = RdcuClMemAlloc(32);
    check(block != NULL && (u32)block >= base && (u32)block < page0 &&
              rdcu_os.heap_used > heap_used && rdcu_os.dma_used == 0,
          "small class memory uses the heap", rdcu_os.heap_used);
    RdcuClMemFree(block);
    check(rdcu_os.heap_used == heap_used && rdcu_os.dma_used == 0,
          "freeing small class memory restores heap usage", rdcu_os.heap_used);

    heap = RdcuSvcMemAlloc(rdcu_os.heap_size - 16);
    check(heap != NULL && rdcu_os.heap_used == rdcu_os.heap_size,
          "the heap is full before the class request", rdcu_os.heap_used);

    block = RdcuClMemAlloc(70000);
    check((u32)block == page0 && rdcu_os.dma_used == 18 && rdcu_os.big_pages == 1,
          "large class memory falls back to pages", rdcu_os.dma_used);
    /* The last bytes of a live heap block can look like a header for
       the adjacent class page block. Only the class twin can free it. */
    heap_end = (u8 *)page0 - sizeof(fake);
    memcpy(heap_end, &fake, sizeof(fake));
    heap_used = rdcu_os.heap_used;
    frees = rdcu_os.frees;
    lines = 0;
    RdcuSvcMemFree(block);
    check(lines == 2 &&
          strcmp(first_log, "dos: a free of what is not a block of the heap: ") == 0,
          "contract free at the heap boundary is logged", lines);
    check(rdcu_os.heap_used == heap_used && rdcu_os.frees == frees &&
          memcmp(heap_end, &fake, sizeof(fake)) == 0,
          "contract free at the heap boundary leaves the heap intact", rdcu_os.heap_used);
    check(rdcu_os.dma_used == 18 && rdcu_os.big_pages == 1,
          "contract free leaves the class page block live", rdcu_os.dma_used);
    RdcuClMemFree(block);
    check(rdcu_os.dma_used == 0 && rdcu_os.big_pages == 0,
          "freeing class memory returns the pages", rdcu_os.dma_used);

    block = RdcuSvcMemAlloc(434920);
    check(block == NULL && rdcu_os.dma_used == 0 && rdcu_os.big_pages == 0,
          "contract memory cannot borrow pages for xHCI state", rdcu_os.dma_used);
    RdcuSvcMemFree(heap);
}

int main(void)
{
    testClassMemory();
    rdcu_os_init(((u32)pool + 4095) & ~4095UL, 0x100000UL, CT_POOL, 0);
    rdcu_cls_bind();
    TestCore.Version = RDCU_CONTRACT_VERSION;
    TestCore.Class = RDCU_PCI_CLASS_XHCI;
    TestCore.DevControl = XhciAdaptDevControl;
    TestCore.DevControlData = XhciAdaptDevControlData;
    TestCore.DevInfo = XhciAdaptDevInfo;
    TestCore.DevPipe0 = XhciAdaptDevPipe0;
    TestCore.PipeOpen = XhciAdaptPipeOpen;
    TestCore.PipeClose = XhciAdaptPipeClose;
    TestCore.DevSelectAlt = XhciAdaptDevSelectAlt;
    TestCore.PipeReset = XhciAdaptPipeReset;
    TestCore.DevReset = XhciAdaptDevReset;
    TestCore.DevSelectConfig = XhciAdaptDevSelectConfig;
    Core = (PXHCI_CORE)calloc(1, sizeof(XHCI_CORE));
    if (Core == NULL) {
        printf("FAIL: no memory\n");
        return 1;
    }
    testOpenClose();
    testIsoPair();
    testSelectAlt();
    testPortReset();
    testDeclinedHid();
    free(Core);
    printf("ctpipes: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
