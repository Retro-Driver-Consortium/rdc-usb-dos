/*
 * rdcuclgm.c - the model controllers of the glues' host test (rdcuclgm.h;
 * design record 0008, section 19): rdc-usb-core's real contract build
 * (the front rdcufront.c, the device layer rdcudev.c and the shared layer)
 * on its fake host, each controller a model core of this file's whose
 * table names the shared layer's device-layer entries, as
 * tests/host/rdcuclcd.c has it, with a device on root port 1 that answers
 * its enumeration and its port resets and holds nothing else: the glues'
 * probe cores open no pipe. The one unit of the test that includes the
 * interim seam's header, for the shared layer's model. A host test's code:
 * it uses the C library.
 *
 * Built with RDCU_ON_CONTRACT (scripts/test-ctglue.ps1).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <string.h>
#include "usbnt.h"
#include "rdcucore.h"
#include "rdcuclgm.h"

struct RdcuHost GmHost[GM_CTLS];

static USB_HC *Hcs[GM_CTLS];
static int Count;
static const UCHAR *Cfgs[GM_CTLS];
static ULONG CfgLens[GM_CTLS];
static int Plugged[GM_CTLS];
static int Change[GM_CTLS];
static int PortResets;
static int ResetFail;

#define FLIGHT_MAX  16
static USB_XFER *Flight[FLIGHT_MAX];
static int FlightCount;

static const UCHAR DevDesc[18] = {
    18, 1, 0x00, 0x02, 0, 0, 0, 64, 0x34, 0x12, 0x78, 0x56, 0, 1, 0, 0, 0, 1
};

/* Interface 7 first: at alternate 0 a vendor's, at alternate 1 a HID, so
   that an alternate offered is seen; then HID interfaces 0 to 4 (0 and 1
   with an interrupt IN endpoint), mass storage 5 (bulk IN and OUT) and 6,
   and 9 of class FEh, which the test's own row counts */
static const UCHAR CfgFull[127] = {
    9, 2, 127, 0, 9, 1, 0, 0x80, 50,
    9, 4, 7, 0, 0, 0xFF, 0, 0, 0,
    9, 4, 7, 1, 0, 3, 0, 0, 0,
    9, 4, 0, 0, 1, 3, 1, 1, 0,
    7, 5, 0x81, 3, 8, 0, 10,
    9, 4, 1, 0, 1, 3, 0, 0, 0,
    7, 5, 0x82, 3, 8, 0, 10,
    9, 4, 2, 0, 0, 3, 0, 0, 0,
    9, 4, 3, 0, 0, 3, 0, 0, 0,
    9, 4, 4, 0, 0, 3, 0, 0, 0,
    9, 4, 5, 0, 2, 8, 6, 0x50, 0,
    7, 5, 0x83, 2, 64, 0, 0,
    7, 5, 0x04, 2, 64, 0, 0,
    9, 4, 6, 0, 0, 8, 6, 0x50, 0,
    9, 4, 9, 0, 0, 0xFE, 0, 0, 0
};

static const UCHAR CfgVendor[18] = {
    9, 2, 18, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 0, 0xFF, 0, 0, 0
};

static int Index(const USB_HC *hc)
{
    int i;

    for (i = 0; i < Count; i++) {
        if (Hcs[i] == hc) {
            return i;
        }
    }
    return 0;
}

static int MStart(USB_HC *hc)
{
    hc->Running = 1;
    hc->NumPorts = 2;
    hc->MaxXfer = 65536;
    hc->SgMax = 0;
    hc->IsoOk = 0;
    return USB_OK;
}

static void MStop(USB_HC *hc)
{
    OS_IRQL t = HsLock(hc);

    hc->Running = 0;
    HsUnlock(hc, t);
}

static ULONG MPortStatus(USB_HC *hc, int port)
{
    int i = Index(hc);

    if (port != 1 || !Plugged[i]) {
        return Change[i] && port == 1 ? PS_CHANGE : 0;
    }
    return PS_CONNECT | PS_ENABLE | (Change[i] ? PS_CHANGE : 0);
}

static void MPortClearChange(USB_HC *hc, int port)
{
    (void)port;
    Change[Index(hc)] = 0;
}

static int MPortReset(USB_HC *hc, int port, UCHAR *speed)
{
    (void)hc;
    (void)port;
    PortResets++;
    *speed = USB_SPEED_FULL;
    return ResetFail ? USB_ERR_IO : USB_OK;
}

static void MPortDisable(USB_HC *hc, int port)
{
    (void)hc;
    (void)port;
}

static int MDevInit(USB_DEV *d)
{
    (void)d;
    return USB_OK;
}

static void MDevFree(USB_DEV *d)
{
    (void)d;
}

static int MPipeOpen(USB_PIPE *p)
{
    ULONG phys = 0;

    p->HcPriv = HsDmaAlloc(p->Dev->Hc, 64, &phys);
    return p->HcPriv != NULL ? USB_OK : USB_ERR_NOMEM;
}

static void MPipeClose(USB_PIPE *p)
{
    HsDmaFree(p->Dev->Hc, p->HcPriv, 64);
    p->HcPriv = NULL;
}

/* lock held */
static int MSubmit(USB_XFER *x)
{
    if (FlightCount < FLIGHT_MAX) {
        Flight[FlightCount++] = x;
    }
    return USB_OK;
}

static void Drop(USB_PIPE *p)
{
    int i, j = 0;

    for (i = 0; i < FlightCount; i++) {
        if (p == NULL || Flight[i]->Pipe != p) {
            Flight[j++] = Flight[i];
        }
    }
    FlightCount = j;
}

/* work context, no lock held */
static void MCancel(USB_PIPE *p)
{
    Drop(p);
}

static int MPipeReset(USB_PIPE *p)
{
    p->Toggle = 0;
    return USB_OK;
}

/* A control transfer's answer from its setup */
static void Answer(USB_XFER *x)
{
    const UCHAR *s = x->Setup != NULL ? x->Setup : x->Pipe->Dev->Page;
    ULONG len = (ULONG)(s[6] | (s[7] << 8));
    int i = Index(x->Pipe->Dev->Hc);
    const UCHAR *data = NULL;
    ULONG n = 0;

    if (s[1] == USB_REQ_GET_DESCRIPTOR && s[3] == USB_DT_DEVICE) {
        data = DevDesc;
        n = sizeof(DevDesc);
    } else if (s[1] == USB_REQ_GET_DESCRIPTOR && s[3] == USB_DT_CONFIG) {
        data = Cfgs[i];
        n = CfgLens[i];
    } else if (s[1] != USB_REQ_SET_ADDRESS && s[1] != USB_REQ_SET_CONFIGURATION &&
               s[1] != USB_REQ_SET_INTERFACE && s[1] != USB_REQ_CLEAR_FEATURE) {
        UsbXferDone(x, USB_ERR_STALL, 0);
        return;
    }
    if (n > len) {
        n = len;
    }
    if (data != NULL && x->Buf != NULL) {
        memcpy(x->Buf, data, n);
    }
    UsbXferDone(x, USB_OK, n);
}

/* lock held, deferred context: control transfers answered, the rest held */
static void MPoll(USB_HC *hc)
{
    int i, j = 0;

    for (i = 0; i < FlightCount; i++) {
        USB_XFER *x = Flight[i];
        if (x->Pipe->Dev->Hc == hc && x->Pipe->Type == USB_EP_CONTROL) {
            Answer(x);
        } else {
            Flight[j++] = x;
        }
    }
    FlightCount = j;
}

static int MRelease(USB_HC *hc)
{
    (void)hc;
    return USB_OK;
}

static void MRetire(USB_HC *hc, BOOLEAN proven)
{
    (void)hc;
    (void)proven;
    Drop(NULL);
}

static const HCD_OPS ModelOps = {
    "model", MStart, MStop, MPortStatus, MPortClearChange, MPortReset, MPortDisable,
    MDevInit, NULL, NULL, MDevFree, MPipeOpen, MPipeClose, MSubmit, MCancel,
    MPipeReset, MPoll, NULL, NULL, MRelease, NULL, NULL, NULL, NULL, NULL, NULL,
    MRetire, NULL
};

/* no frame axis: the isochronous slice's two answer RDCU_E_NOT_SUPPLIED
   (rdc-usb-core record 0063, question 1319) */
static const RDCU_CORE ModelCore = {
    RDCU_CONTRACT_VERSION, RDCU_PCI_CLASS_OHCI,
    NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
    UsbDlXferSubmit, UsbDlXferCancelRequest, UsbDlXferCancel, UsbDlPipeClose, UsbDlPipeReset,
    UsbDlDevControl, UsbDlDevControlData, UsbDlDevInfo, UsbDlDevPipe0, UsbDlPipeOpen,
    UsbDlDevSelectAlt, UsbDlDevReset,
    0, NULL, NULL, NULL, NULL, UsbDlXferCancelOne
};

const RDCU_CORE *const RdcuCoreList[] = { &ModelCore, RDCU_NULL };

/* The deferred entry inside a wait, as a host with no thread runs it */
static void Hook(RDCU_HOST *h, void *c)
{
    (void)h;
    UsbCtlDeferred((USB_HC *)c);
}

static RDCU_SETTING Settings[RDCU_SET_COUNT];
static RDCU_START Start;

static void FillStart(void)
{
    RDCU_U32 i;

    memset(&Start, 0, sizeof(Start));
    memset(Settings, 0, sizeof(Settings));
    for (i = 0; i < RDCU_SET_COUNT; i++) {
        Settings[i].Id = i;
        Settings[i].State = RDCU_SET_FOUND;
    }
    Settings[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].Value = 5000;
    Settings[RDCU_SET_USB3_HUBS].Value = 1;
    Settings[RDCU_SET_AMD_SMBUS_REV].Value = 0xFFFFFFFFUL;
    Settings[RDCU_SET_MAX_PCI_BUS].Value = 255;
    Start.Version = RDCU_CONTRACT_VERSION;
    Start.Size = sizeof(RDCU_START);
    Start.Firmware = RDCU_NULL;
    Start.Settings = Settings;
    Start.SettingCount = RDCU_SET_COUNT;
    Start.SettingsVersion = RDCU_SET_TABLE_VERSION;
}

int GmStart(int n, const int *cfg, FH_DEV_HOOK hook)
{
    RDCU_PCI_ID id;
    RDCU_U32 nb;
    int i;

    FhReset();
    FillStart();
    FhSetContext(FH_CTX_WORK);
    memset(Hcs, 0, sizeof(Hcs));
    FlightCount = 0;
    PortResets = 0;
    ResetFail = 0;
    Count = 0;
    for (i = 0; i < n && i < GM_CTLS; i++) {
        FhHostInit(&GmHost[i]);
        GmHost[i].DevHook = hook;
        Cfgs[i] = cfg[i] == GM_CFG_VENDOR ? CfgVendor : CfgFull;
        CfgLens[i] = cfg[i] == GM_CFG_VENDOR ? sizeof(CfgVendor) : sizeof(CfgFull);
        Plugged[i] = 1;
        Change[i] = 1;
        memset(&id, 0, sizeof(id));
        id.Class = RDCU_PCI_CLASS_OHCI;
        if (UsbCtlNew(&GmHost[i], &id, &ModelCore, &ModelOps, HC_OHCI, &Hcs[i]) != USB_OK) {
            break;
        }
        Count = i + 1;
        GmHost[i].WaitHook = Hook;
        GmHost[i].WaitHookContext = Hcs[i];
        if (UsbCtlStart(Hcs[i], &Start) != USB_OK) {
            break;
        }
        nb = 0;
        UsbCtlWork(Hcs[i], &nb);
        if (Hcs[i]->RootDev[1] == NULL || !Hcs[i]->RootDev[1]->Ready) {
            break;
        }
    }
    return i;
}

RDCU_DEV *GmDev(int i)
{
    return (i < Count && Hcs[i] != NULL) ? (RDCU_DEV *)(void *)Hcs[i]->RootDev[1] : RDCU_NULL;
}

int GmIndex(const RDCU_DEV *dev)
{
    int i;

    for (i = 0; i < Count; i++) {
        if (dev != RDCU_NULL && Hcs[i] != NULL && (const void *)Hcs[i]->RootDev[1] == (const void *)dev) {
            return i;
        }
    }
    return -1;
}

void GmPlug(int i, int plugged)
{
    Plugged[i] = plugged;
    Change[i] = 1;
}

void GmWork(int i)
{
    RDCU_U32 nb = 0;
    int ctx = FhContext();

    FhSetContext(FH_CTX_WORK);
    UsbCtlWork(Hcs[i], &nb);
    FhSetContext(ctx);
}

void GmTick(int i)
{
    int ctx = FhContext();

    FhSetContext(FH_CTX_DEFERRED);
    UsbCtlDeferred(Hcs[i]);
    FhSetContext(ctx);
}

int GmPortResets(void)
{
    return PortResets;
}

void GmResetFail(int fail)
{
    ResetFail = fail;
}

void GmFinish(void)
{
    int i;

    FhSetContext(FH_CTX_WORK);
    for (i = 0; i < Count; i++) {
        if (Hcs[i] == NULL) {
            continue;
        }
        if (Hcs[i]->Running) {
            (void)UsbCtlStop(Hcs[i], FALSE);
        }
        UsbCtlClose(Hcs[i]);
        UsbCtlRelease(Hcs[i]);
        UsbCtlFree(Hcs[i]);
        Hcs[i] = NULL;
    }
    Count = 0;
}
