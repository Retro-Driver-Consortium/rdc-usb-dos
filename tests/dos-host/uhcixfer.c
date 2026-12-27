/*
 * The pinned UHCI interrupt queue through the DOS and class interfaces.
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "usbnt.h"
#include "fakehost.h"
#include "qfake_uhci.h"
#include "rdcuclch.h"
#include "rdcucpu.h"
/* The fake host and the DOS host use the same tag for different types. */
#define RdcuHost DosHostState
#include "rdcuhcc.h"
#undef RdcuHost
#include "rdcuxfer.h"

/* See the queue heads and the raw submit status, as in the core host test. */
#include "hcuhci.c"

enum { CORE_PARAM = RDCU_E_PARAM };
#undef RDCU_E_BUSY
#undef RDCU_E_IO
#include "rdcuapic.h"

#define IO_BASE 0x2000
#define POOL_PHYS 0x200000UL

const RDCU_CORE *const RdcuCoreList[] = { &RdcuCoreUhci, RDCU_NULL };
struct rdcu_hcc_dev rdcu_hcc_devs[RDCU_HCC_DEVS];
static struct DosHostState DosHost;
static RDCU_HOST Host;
static RDCU_CTL *Ctl;
static USB_DEV Device;
static UCHAR Config[] = {
    9, 2, 25, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 1, 3, 0, 0, 0,
    7, 5, 0x81, 3, 8, 0, 1
};
static UCHAR Pool[128UL * 1024];
static UCHAR Report[72];
static unsigned AdvertisedExtra;
static unsigned long Handle;
static unsigned Command, Frame, ClassCalls;

static void Check(int ok, const char *what)
{
    if (!ok) {
        printf("uhcixfer: FAIL %s\n", what);
        exit(1);
    }
}

/* UHCI 1.1 sections 2.1.1-2.1.4: reset clears itself, Run/Stop
   determines HCHalted, and the fixture advances the frame per visit. */
static RDCU_U32 PortIn(RDCU_U32 port, int width)
{
    (void)width;
    switch (port - IO_BASE) {
    case UR_USBCMD: return Command;
    case UR_USBSTS: return Command & CMD_RS ? 0 : STS_HALTED;
    case UR_FRNUM: return Frame;
    default: return 0;
    }
}

static void PortOut(RDCU_U32 port, int width, RDCU_U32 value)
{
    (void)width;
    if (port == IO_BASE + UR_USBCMD)
        Command = (unsigned)value & ~CMD_HCRESET;
}

static unsigned long Now(void)
{
    return Frame;
}

static void DeviceInfo(unsigned long id, struct rdcu_xfer_dev *info)
{
    RDCU_DEV_INFO core;

    if (id != 1)
        return;
    Check(RdcuDevInfo((RDCU_DEV *)(void *)&Device, &core) == RDCU_OK, "read device info");
    info->generation = Device.Gen;
    info->present = info->eligible = 1;
    info->queue_ok = (unsigned char)core.QueueOk;
    info->max_transfer = core.MaxTransfer + AdvertisedExtra;
    info->max_control = core.MaxControl;
}

static void Start(void)
{
    static const struct rdcu_xfer_ops ops = { Now, DeviceInfo, NULL };
    RDCU_SETTING settings[RDCU_SET_COUNT];
    RDCU_START start;
    RDCU_STARTED started;
    struct rdcu_apireq req;
    unsigned i;

    FhReset();
    FhHostInit(&Host);
    FhIoIn = PortIn;
    FhIoOut = PortOut;
    FhSetContext(FH_CTX_WORK);
    memset(&start, 0, sizeof(start));
    memset(settings, 0, sizeof(settings));
    for (i = 0; i < RDCU_SET_COUNT; ++i) {
        settings[i].Id = i;
        settings[i].State = RDCU_SET_FOUND;
    }
    Host.Pci[4] = 5;
    start.Id.Vendor = 0x8086;
    start.Id.Device = 0x7112;
    start.Id.Class = RDCU_PCI_CLASS_UHCI;
    start.Size = sizeof(start);
    start.Version = RDCU_CONTRACT_VERSION;
    start.Windows[0].Kind = RDCU_WINDOW_IO;
    start.Windows[0].Port = IO_BASE;
    start.Windows[0].Length = 32;
    start.Settings = settings;
    start.SettingCount = RDCU_SET_COUNT;
    start.SettingsVersion = RDCU_SET_TABLE_VERSION;
    start.PciCommand = 5;
    start.PciCommandValid = RDCU_TRUE;
    start.Caps = RDCU_CAP_SEGMENT_BOUNDED;
    Check(RdcuCtlCreate(&Host, &start.Id, &Ctl) == RDCU_OK, "create UHCI controller");
    Check(RdcuCtlStart(Ctl, &start, &started) == RDCU_OK, "start UHCI controller");

    /* Publish an already configured device. Enumeration and EP0 are
       outside this fixture. The core still opens and owns the data pipe. */
    Device.Hc = (USB_HC *)(void *)Ctl;
    Device.Ready = 1;
    Device.Gen = 1;
    Device.Address = 1;
    Device.Head.Ctl = Ctl;
    Device.Speed = USB_SPEED_FULL;
    Device.Config = Config;
    Device.ConfigLen = sizeof(Config);
    Device.DevDesc[17] = 1;
    DosHost.type = HCC_UHCI;
    rdcu_hcc_devs[0].dev = (RDCU_DEV *)(void *)&Device;
    rdcu_hcc_devs[0].host = &DosHost;
    rdcu_hcc_devs[0].xfer_gen = Device.Gen;
    rdcu_api_xfer_ops(&ops);
    rdcu_xfd_init((unsigned long)Pool, POOL_PHYS, sizeof(Pool));
    memset(&req, 0, sizeof(req));
    req.arg0 = 1;
    req.arg1 = Device.Gen;
    Check(rdcu_xfer_open(&req) == RDCU_E_OK && req.retlen != 0, "take DOS device ownership");
    Handle = req.retlen;
}

static volatile RDCU_U32 *MapTd(void *context, RDCU_U32 address)
{
    UQH *q = context;
    ULONG i;

    for (i = 0; i < q->NTd; ++i)
        if (q->TdPhys[i] == address) return q->Td[i];
    return NULL;
}

static void Visit(unsigned short_bytes)
{
    QFAKE_UHCI model;
    UQH *q;

    Check(Device.Pipes != NULL, "interrupt pipe opened");
    q = Device.Pipes->HcPriv;
    Check(q != NULL, "interrupt queue exists");
    memset(&model, 0, sizeof(model));
    model.Qh = q->Qh;
    model.Map = MapTd;
    model.Context = q;
    model.Linked = q->Linked;
    if (short_bytes) {
        Check(QfakeUhciFetch(&model), "fetch short packet TD");
        QfakeUhciStatus(&model, short_bytes, 0);
        QfakeUhciElement(&model);
    } else {
        Check(QfakeUhciVisit(&model, 8) == 1, "one interrupt TD per visit");
    }
    ++Frame;
    FhSetContext(FH_CTX_DEFERRED);
    RdcuCtlDeferred(Ctl);
    FhSetContext(FH_CTX_WORK);
}

static unsigned long ReadQ(unsigned long length)
{
    struct rdcu_apireq req;

    memset(&req, 0, sizeof(req));
    req.fn = RDCU_FN_USB_READQ;
    req.arg0 = Handle;
    req.arg1 = 0x81;
    req.buflen = length;
    Check(rdcu_xfer_start(&req, NULL) == RDCU_E_OK && req.retlen != 0, "admit READQ");
    rdcu_xfer_tick();
    return req.retlen;
}

static void Poll(unsigned long ticket, unsigned short status, unsigned long length,
                 const char *what)
{
    struct rdcu_apireq req;

    memset(&req, 0, sizeof(req));
    req.arg0 = Handle;
    req.arg1 = ticket;
    req.buflen = sizeof(Report);
    Check(rdcu_xfer_poll(&req, Report, 1) == status && (status == RDCU_E_PENDING || req.retlen == length),
          what);
}

static void RefusedDone(RDCU_XFER *x)
{
    (void)x;
    Check(0, "a refused contract transfer has no callback");
}

static void DosReads(void)
{
    unsigned long ticket;
    unsigned i;
    int raw_status;
    OS_IRQL token;
    USB_XFER raw;
    RDCU_XFER contract;

    ticket = ReadQ(64);
    for (i = 0; i < 7; ++i) {
        Visit(0);
        Poll(ticket, RDCU_E_PENDING, 0, "READQ waits for the eighth visit");
    }
    Visit(0);
    Poll(ticket, RDCU_E_OK, 64, "READQ returns 64 bytes on visit eight");

    ticket = ReadQ(sizeof(Report));
    for (i = 0; i < 8; ++i) {
        Visit(0);
        Poll(ticket, RDCU_E_PENDING, 0, "READQ waits across the TD pool boundary");
    }
    Visit(0);
    Poll(ticket, RDCU_E_OK, sizeof(Report), "READQ returns 72 bytes on visit nine");

    memset(&raw, 0, sizeof(raw));
    raw.Pipe = Device.Pipes;
    raw.Length = UHCI_MAX_XFER + 1;
    token = HsLock(Device.Hc);
    raw_status = UhciSubmit(&raw);
    HsUnlock(Device.Hc, token);
    Check(raw_status == USB_ERR_PARAM, "UHCI rejects a length above its transfer ceiling");
    memset(&contract, 0, sizeof(contract));
    contract.Pipe = (RDCU_PIPE *)(void *)Device.Pipes;
    contract.Buffer = Pool;
    contract.DevAddr = POOL_PHYS;
    contract.Length = UHCI_MAX_XFER + 1;
    contract.Direction = RDCU_DIR_IN;
    contract.Complete = RefusedDone;
    Check(RdcuXferSubmit(contract.Pipe, &contract) == CORE_PARAM, "contract reports PARAM");

    /* Let the request pass DOS admission to exercise the core's refusal
       translation. Repeated refusals also check ticket reclamation. */
    AdvertisedExtra = 1;
    for (i = 0; i < RDCU_XFER_SLOTS + 1; ++i) {
        ticket = ReadQ(UHCI_MAX_XFER + 1);
        Poll(ticket, RDCU_E_BADARG, 0, "READQ maps PARAM to BADARG");
    }
    AdvertisedExtra = 0;

    ticket = ReadQ(64);
    Visit(0);
    Visit(0);
    Poll(ticket, RDCU_E_PENDING, 0, "READQ awaits the middle packet");
    Visit(3);
    Poll(ticket, RDCU_E_OK, 19, "READQ returns two full packets and a short packet");
    Check(rdcu_xfer_close(Handle) == RDCU_E_OK, "close DOS owner");
    rdcu_xfer_tick();
    Check(Device.Pipes == NULL, "DOS pipe retired");
}

static void ClassDone(RDCUCL_XFER *x)
{
    (void)x;
    ++ClassCalls;
}

static void ClassReads(void)
{
    RDCUCL_DEV *dev = NULL;
    RDCUCL_PIPE *pipe = NULL;
    RDCUCL_PIPE_CAPS caps;
    RDCUCL_XFER x;
    unsigned i;

    Check(RdcuClAcBind(&Host, (RDCU_DEV *)(void *)&Device, Config + 9, NULL, 0, &dev)
          == RDCUCL_OK && dev != NULL, "bind class interface");
    memset(&caps, 0, sizeof(caps));
    caps.Transfers = 1;
    caps.MaxLength = sizeof(Report);
    Check(RdcuClPipeOpen(dev, Config + 18, &caps, &pipe) == RDCUCL_OK && pipe != NULL,
          "open class interrupt pipe");
    memset(&x, 0, sizeof(x));
    x.Pipe = pipe;
    x.Buffer = Report;
    x.Length = 64;
    x.Flags = RDCUCL_XF_SHORT_OK;
    x.Complete = ClassDone;

    Check(RdcuClXferSubmit(&x) == RDCUCL_OK, "submit class report");
    for (i = 0; i < 7; ++i) {
        Visit(0);
        Check(ClassCalls == 0, "class report waits for the eighth visit");
    }
    Visit(0);
    Check(ClassCalls == 1 && x.Status == RDCUCL_OK && x.Actual == 64,
          "class report returns 64 bytes on visit eight");

    x.Length = sizeof(Report);
    Check(RdcuClXferSubmit(&x) == RDCUCL_OK, "submit a class report above the TD pool size");
    for (i = 0; i < 8; ++i) {
        Visit(0);
        Check(ClassCalls == 1, "class report waits across the TD pool boundary");
    }
    Visit(0);
    Check(ClassCalls == 2 && x.Status == RDCUCL_OK && x.Actual == sizeof(Report),
          "class report returns 72 bytes on visit nine");
    x.Length = 64;
    Check(RdcuClXferSubmit(&x) == RDCUCL_OK, "submit class report after the split transfer");
    Visit(0);
    Visit(0);
    Check(ClassCalls == 2, "class report awaits the middle packet");
    Visit(3);
    Check(ClassCalls == 3 && x.Status == RDCUCL_OK && x.Actual == 19,
          "class report returns two full packets and a short packet");
    RdcuClPipeClose(pipe);
    RdcuClAcUnbind(dev);
    Check(Device.Pipes == NULL, "class pipe retired");
}

int main(void)
{
    int service, why;

    Start();
    DosReads();
    ClassReads();
    Host.Cancel = RDCU_CANCEL_STOPPING;
    Check(RdcuCtlStop(Ctl, RDCU_FALSE), "stop UHCI controller");
    RdcuCtlClose(Ctl);
    RdcuCtlRelease(Ctl);
    RdcuCtlDestroy(Ctl);
    Check(FhMemLive == 0 && FhDmaLive == 0, "all allocations returned");
    if (FhViolationAt(0, &service, &why))
        printf("%s: %s\n", FhServiceName(service), FhWhyName(why));
    Check(!FhViolations(), "host contract followed");
    puts("uhcixfer: UHCI cadence, PARAM refusal and middle short packet passed");
    return 0;
}
