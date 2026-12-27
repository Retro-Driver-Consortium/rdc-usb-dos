/*
 * rdcuclcd.c - the host test of the adapter's contract form and of the
 * seam host's twin (src/adapt/rdcuclad.c, rdcuclch.c; design record 0008,
 * section 18): the class-driver contract's lower edge over rdc-usb-core's
 * device layer, built with RDCU_ON_CONTRACT from rdc-usb-core's real
 * src/common (rdcudev.c, the shared layer and the front rdcufront.c) on
 * its fake host of the contract (tests/host/fakehost.c), through a model
 * core of this test's own whose table names the shared layer's entries.
 * A host test's code: it uses the C library.
 *
 * The cases: the bind and the function's set; the device's information
 * and values; a bulk transfer, a short one, one split into the core's
 * own and its trailing zero-length packet; the owner and the queue; the
 * refusals; the request form of the cancel, of the owner and of a
 * transfer queued behind it, made by the core's work entry and never
 * inside the call; the pipe's cancel, reset and close; a transfer the
 * core keeps; the control transfer, its OUT data, its time-out; the
 * interface select; a port reset with two functions, their entries in
 * their order, a nested reset refused, the restore's control transfer in
 * the synchronous form, a restore that fails, a device that does not come
 * back; the cycle asked from Work; a reset asked above a drain or a
 * submit of its device refused (record 0002, section 4.51); the absence;
 * isochronous transfers on a core with no frame axis, and the
 * isochronous slice (record 0008, section 21) on a model core that
 * keeps the axis and places by frame
 * through rdc-usb-core's RdcuIsoPlace: the bus frame from the pipe's
 * limits and from the controller given, ASAP and stated starts with
 * StartFrame given back, late packets, a start the core refuses completed
 * at the twin's tick or by a drain, the drains' isochronous transfers, the
 * frame refused by a reset's gate and once the device left; and the twin's
 * services: the sleep and the event wait, the timer and
 * the tick, the wake and the service, the settings and the log. The fake
 * host's context and lock checks stay on in every case (NoViolation).
 *
 * Built with RDCU_ON_CONTRACT (scripts/test-ctadapt.ps1).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "usbnt.h"
#include "rdcucore.h"
#include "fakehost.h"
#include "rdcuclch.h"

static int Fails;
static int Checks;
static const char *Case = "";

#define CHECK(cond, what) \
    do { Checks++; if (!(cond)) { printf("FAIL %s: %s (line %d)\n", Case, what, __LINE__); Fails++; } } while (0)

/* ---- The model core ------------------------------------------------- */

#define FLIGHT_MAX  16

typedef void (*HOOK)(USB_PIPE *p);

static struct Model {
    int         Submits, Cancels, PipeOpens, PipeCloses, PipeResets;
    int         Plugged, Change;
    int         Hold;               /* bulk and isochronous left in flight */
    long        Actual;             /* reported byte count; -1 means Length */
    LONG        BulkStatus;
    int         Stall;
    int         Iso, Sg;
    int         Axis;               /* the isochronous slice: FrameRead and placement by frame */
    ULONG       Raw;                /* the frame counter, 11 bits */
    ULONG       Late;               /* the last placement's late packets */
    ULONG       MaxXfer;
    int         IntPacketLimit;     /* 0 means no interrupt TD limit */
    int         ClientHold;         /* a client's control transfer left in flight */
    int         ClearHalts, SetIfaces, SetConfigs, PortResets;
    int         ResetFail;
    UCHAR       LastSetIf[2];
    ULONG       Parts[16];          /* the lengths of the bulk and interrupt parts given */
    int         PartCount;
    UCHAR       OutData[1024];      /* the OUT data the device took, in order */
    ULONG       OutLen;
    UCHAR       VendorOut[16];
    ULONG       VendorOutLen;
    ULONG       InSeq;              /* the next byte an IN answers */
    USB_XFER   *Flight[FLIGHT_MAX];
    int         FlightCount;
    HOOK        CancelHook;
    HOOK        SubmitHook;         /* run once inside the core's submit, as CancelHook in its cancel */
} M;

static struct RdcuHost Host;
static USB_DEV *Dev;
static RDCU_DEV *RDev;
static USB_HC *Hc;

static int MStart(USB_HC *hc)
{
    hc->Running = 1;
    hc->NumPorts = 2;
    hc->MaxXfer = M.MaxXfer != 0 ? M.MaxXfer : 65536;
    hc->SgMax = M.Sg ? 65536 : 0;
    hc->IsoOk = (UCHAR)(M.Iso ? 1 : 0);
    /* the core's MaxPackets (rdc-usb-core record 0063, section 5) */
    hc->IsoMaxPackets = M.Axis ? 8 : 0;
    return USB_OK;
}

/* lock held: the counter's 11 frame bits, no microframe (a full-speed
   controller's FRNUM) */
static BOOLEAN MFrameRead(USB_HC *hc, ULONG *raw, ULONG *mask, ULONG *uf)
{
    (void)hc;
    *raw = M.Raw & 0x7FF;
    *mask = 0x7FF;
    *uf = USB_NO_UFRAME;
    return TRUE;
}

/* A pipe's place in its stream, in the core's own memory of the pipe */
typedef struct ModelPipe {
    ULONG   Started, NextFrame, NextUf;
} MODEL_PIPE;

/* lock held: an isochronous transfer placed as the shared layer's cores
   place it (rdc-usb-core record 0063, section 4.4, step 3's rules through
   its RdcuIsoPlace), its late packets not sent */
static int MIsoPlace(USB_XFER *x)
{
    MODEL_PIPE *mp = (MODEL_PIPE *)x->Pipe->HcPriv;
    RDCU_ISO_ASK a;
    RDCU_ISO_PLAN pl;
    ULONG uf, i;
    int r;

    memset(&a, 0, sizeof(a));
    a.Policy = x->IsoPolicy == USB_ISO_AT_FRAME ? RDCU_ISOP_AT_FRAME : RDCU_ISOP_ASAP;
    a.StartFrame = x->IsoStart;
    a.Count = x->IsoCount;
    a.Interval = x->Pipe->IsoSlots != 0 ? x->Pipe->IsoSlots : 8;
    a.Now = UsbIsoFrameNow(x->Pipe->Dev->Hc, &uf);
    a.Lead = USB_ISO_LEAD_FRAMES;
    a.Restart = USB_ISO_RESTART_FRAMES;
    a.Ahead = USB_ISO_AHEAD_FRAMES;
    a.Behind = USB_ISO_BEHIND_FRAMES;
    a.Span = USB_ISO_SPAN_FRAMES;
    a.Started = mp->Started;
    a.NextFrame = mp->NextFrame;
    a.NextUf = mp->NextUf;
    r = RdcuIsoPlace(&a, &pl);
    if (r == RDCU_ISOP_E_FRAME) {
        return USB_ERR_FRAME;
    }
    if (r == RDCU_ISOP_E_BUSY) {
        return USB_ERR_BUSY;
    }
    if (r != RDCU_ISOP_OK) {
        return USB_ERR_PARAM;
    }
    for (i = 0; i < pl.Late && i < x->IsoCount; i++) {
        x->Iso[i].Status = USB_ERR_FRAME;
        x->Iso[i].Actual = 0;
    }
    M.Late = pl.Late;
    x->IsoFrame = pl.Frame;
    mp->Started = 1;
    mp->NextFrame = pl.NextFrame;
    mp->NextUf = pl.NextUf;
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
    (void)hc;
    if (port != 1 || !M.Plugged) {
        return M.Change && port == 1 ? PS_CHANGE : 0;
    }
    return PS_CONNECT | PS_ENABLE | (M.Change ? PS_CHANGE : 0);
}

static void MPortClearChange(USB_HC *hc, int port)
{
    (void)hc;
    (void)port;
    M.Change = 0;
}

static int MPortReset(USB_HC *hc, int port, UCHAR *speed)
{
    (void)hc;
    (void)port;
    M.PortResets++;
    *speed = USB_SPEED_FULL;
    return M.ResetFail ? USB_ERR_IO : USB_OK;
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

    M.PipeOpens++;
    p->HcPriv = HsDmaAlloc(p->Dev->Hc, 64, &phys);
    return p->HcPriv != NULL ? USB_OK : USB_ERR_NOMEM;
}

static void MPipeClose(USB_PIPE *p)
{
    M.PipeCloses++;
    HsDmaFree(p->Dev->Hc, p->HcPriv, 64);
    p->HcPriv = NULL;
}

/* lock held */
static int MSubmit(USB_XFER *x)
{
    M.Submits++;
    if (M.SubmitHook != NULL) {
        HOOK h = M.SubmitHook;
        M.SubmitHook = NULL;
        h(x->Pipe);
    }
    if (x->Pipe->Type == USB_EP_ISOCH && x->Pipe->Dev->Hc->Ops->FrameRead != NULL) {
        int r = MIsoPlace(x);
        if (r != USB_OK) {
            return r;
        }
    } else if (x->Pipe->Type == USB_EP_ISOCH) {
        /* a core before its step of record 0063 writes its own count's
           frame, not on the axis */
        x->IsoFrame = 0x777;
    }
    if (x->Pipe->Type == USB_EP_BULK || x->Pipe->Type == USB_EP_INTERRUPT) {
        if (M.PartCount < 16) {
            M.Parts[M.PartCount++] = x->Length;
        }
        if (x->Pipe->Type == USB_EP_INTERRUPT && M.IntPacketLimit != 0 &&
            x->Length > (ULONG)M.IntPacketLimit * x->Pipe->MaxPacket) {
            return USB_ERR_PARAM;
        }
        if (!x->DirIn && x->Length != 0 && M.OutLen + x->Length <= sizeof(M.OutData)) {
            memcpy(M.OutData + M.OutLen, x->Buf, x->Length);
            M.OutLen += x->Length;
        }
    }
    if (M.FlightCount < FLIGHT_MAX) {
        M.Flight[M.FlightCount++] = x;
    }
    return USB_OK;
}

static void Drop(USB_PIPE *p)
{
    int i, j = 0;

    for (i = 0; i < M.FlightCount; i++) {
        if (p == NULL || M.Flight[i]->Pipe != p) {
            M.Flight[j++] = M.Flight[i];
        }
    }
    M.FlightCount = j;
}

/* work context, no lock held */
static void MCancel(USB_PIPE *p)
{
    M.Cancels++;
    if (M.CancelHook != NULL) {
        HOOK h = M.CancelHook;
        M.CancelHook = NULL;
        h(p);
    }
    Drop(p);
}

static int MPipeReset(USB_PIPE *p)
{
    M.PipeResets++;
    p->Toggle = 0;
    return USB_OK;
}

static const UCHAR DevDesc[18] = {
    18, 1, 0x00, 0x02, 0, 0, 0, 64, 0x34, 0x12, 0x78, 0x56, 0, 1, 0, 0, 3, 1
};
/* interface 0: bulk IN 81h, bulk OUT 02h, interrupt IN 83h; interface 1,
   alternate 0: isochronous IN 84h; alternate 1: bulk IN 85h; interface 2:
   control 06h; interface 3, alternate 0: none; alternate 1: interrupt IN
   87h, isochronous OUT 08h, bulk OUT 09h; interface 40: none */
static const UCHAR CfgDesc[135] = {
    9, 2, 135, 0, 5, 1, 0, 0x80, 50,
    9, 4, 0, 0, 3, 0xFF, 0, 0, 0,
    7, 5, 0x81, 2, 64, 0, 0,
    7, 5, 0x02, 2, 64, 0, 0,
    7, 5, 0x83, 3, 8, 0, 10,
    9, 4, 1, 0, 1, 0xFE, 0, 0, 0,
    7, 5, 0x84, 1, 64, 0, 1,
    9, 4, 1, 1, 1, 0xFE, 0, 0, 0,
    7, 5, 0x85, 2, 64, 0, 0,
    9, 4, 2, 0, 1, 0xFF, 0, 0, 0,
    7, 5, 0x06, 0, 64, 0, 0,
    9, 4, 3, 0, 0, 0xFF, 0, 0, 0,
    9, 4, 3, 1, 3, 0xFF, 0, 0, 0,
    7, 5, 0x87, 3, 8, 0, 4,
    7, 5, 0x08, 1, 64, 0, 1,
    7, 5, 0x09, 2, 64, 0, 0,
    9, 4, 40, 0, 0, 0xFF, 0, 0, 0
};
static const UCHAR Langs[4] = { 4, 3, 0x09, 0x04 };
static const UCHAR SerialStr[10] = { 10, 3, 'A', 0, 'B', 0, '1', 0, '2', 0 };

#define IF0         (Dev->Config + 9)
#define IF1         (Dev->Config + 39)
#define IF2         (Dev->Config + 71)
#define IF3         (Dev->Config + 87)
#define EP_IN       (Dev->Config + 18)
#define EP_OUT      (Dev->Config + 25)
#define EP_INT      (Dev->Config + 32)
#define EP_ISO      (Dev->Config + 48)
#define EP_CTL      (Dev->Config + 80)
#define EP3_INT     (Dev->Config + 105)
#define EP3_BULK    (Dev->Config + 119)

/* A control transfer's answer from its setup */
static void Answer(USB_XFER *x)
{
    const UCHAR *s = x->Setup != NULL ? x->Setup : x->Pipe->Dev->Page;
    ULONG len = (ULONG)(s[6] | (s[7] << 8));
    const UCHAR *data = NULL;
    ULONG n = 0;
    static const UCHAR vin[4] = { 0xA1, 0xB2, 0xC3, 0xD4 };

    if (s[0] == 0x40 && s[1] == 0x01) {
        M.VendorOutLen = len < sizeof(M.VendorOut) ? len : sizeof(M.VendorOut);
        if (x->Buf != NULL) {
            memcpy(M.VendorOut, x->Buf, M.VendorOutLen);
        }
        UsbXferDone(x, USB_OK, len);
        return;
    }
    if (s[0] == 0xC0 && s[1] == 0x02) {
        data = vin;
        n = sizeof(vin);
    } else if (s[1] == USB_REQ_GET_DESCRIPTOR && s[3] == USB_DT_DEVICE) {
        data = DevDesc;
        n = sizeof(DevDesc);
    } else if (s[1] == USB_REQ_GET_DESCRIPTOR && s[3] == USB_DT_CONFIG) {
        data = CfgDesc;
        n = sizeof(CfgDesc);
    } else if (s[1] == USB_REQ_GET_DESCRIPTOR && s[3] == USB_DT_STRING && s[2] == 0) {
        data = Langs;
        n = sizeof(Langs);
    } else if (s[1] == USB_REQ_GET_DESCRIPTOR && s[3] == USB_DT_STRING && s[2] == 3) {
        data = SerialStr;
        n = sizeof(SerialStr);
    } else if (s[1] == USB_REQ_CLEAR_FEATURE && (s[0] & 0x1F) == USB_RT_ENDPOINT) {
        M.ClearHalts++;
    } else if (s[0] == 0x01 && s[1] == USB_REQ_SET_INTERFACE) {
        M.SetIfaces++;
        M.LastSetIf[0] = s[2];
        M.LastSetIf[1] = s[4];
    } else if (s[0] == 0x00 && s[1] == USB_REQ_SET_CONFIGURATION) {
        if (x->Pipe->Dev->Ready) {
            M.SetConfigs++;
        }
    } else if (s[1] != USB_REQ_SET_ADDRESS) {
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

/* lock held, deferred context */
static void MPoll(USB_HC *hc)
{
    int i, j = 0;
    ULONG k, n, actual;

    (void)hc;
    for (i = 0; i < M.FlightCount; i++) {
        USB_XFER *x = M.Flight[i];
        if (x->Pipe->Type == USB_EP_CONTROL) {
            if (M.ClientHold && x->Req != NULL) {
                M.Flight[j++] = x;
            } else {
                Answer(x);
            }
        } else if (M.Hold || (x->Pipe->Type == USB_EP_INTERRUPT && x->DirIn)) {
            M.Flight[j++] = x;
        } else if (x->Pipe->Type == USB_EP_ISOCH) {
            for (k = 0; k < x->IsoCount; k++) {
                if (x->Iso[k].Status == USB_ERR_FRAME) {
                    /* late at the submit: not sent */
                    continue;
                }
                x->Iso[k].Actual = (USHORT)(x->Iso[k].Length / 2);
                x->Iso[k].Status = USB_OK;
                if (x->DirIn && x->Buf != NULL) {
                    memset(x->Buf + x->Iso[k].Offset, 0x5A, x->Iso[k].Length / 2);
                }
            }
            UsbXferDone(x, USB_OK, x->Length);
        } else if (M.Stall) {
            UsbXferDone(x, USB_ERR_STALL, 0);
        } else {
            actual = M.Actual < 0 ? x->Length : (ULONG)M.Actual;
            /* A bad count must reach the adapter without overrunning DMA here. */
            n = actual > x->Length ? x->Length : actual;
            if (x->DirIn && x->Buf != NULL) {
                for (k = 0; k < n; k++) {
                    x->Buf[k] = (UCHAR)(M.InSeq++ & 0xFF);
                }
            }
            UsbXferDone(x, M.BulkStatus, actual);
        }
    }
    M.FlightCount = j;
}

/* An interrupt IN the model holds, answered now with n bytes. Lock not
   held, deferred context. */
static void MAnswerInt(ULONG n)
{
    OS_IRQL t = HsLock(Hc);
    int i, j = 0;

    for (i = 0; i < M.FlightCount; i++) {
        USB_XFER *x = M.Flight[i];
        if (x->Pipe->Type == USB_EP_INTERRUPT && x->DirIn) {
            if (x->Buf != NULL && n != 0) {
                memset(x->Buf, 0x77, n < x->Length ? n : x->Length);
            }
            UsbXferDone(x, USB_OK, n);
        } else {
            M.Flight[j++] = x;
        }
    }
    M.FlightCount = j;
    HsUnlock(Hc, t);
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

/* The model before its step of rdc-usb-core's record 0063 (no frame axis),
   and with it (ModelOpsAxis: FrameRead, and its submit placing by frame) */
static const HCD_OPS ModelOps = {
    "model", MStart, MStop, MPortStatus, MPortClearChange, MPortReset, MPortDisable,
    MDevInit, NULL, NULL, MDevFree, MPipeOpen, MPipeClose, MSubmit, MCancel,
    MPipeReset, MPoll, NULL, NULL, MRelease, NULL, NULL, NULL, NULL, NULL, NULL,
    MRetire, NULL
};
static const HCD_OPS ModelOpsAxis = {
    "model", MStart, MStop, MPortStatus, MPortClearChange, MPortReset, MPortDisable,
    MDevInit, NULL, NULL, MDevFree, MPipeOpen, MPipeClose, MSubmit, MCancel,
    MPipeReset, MPoll, NULL, NULL, MRelease, NULL, NULL, NULL, NULL, NULL, NULL,
    MRetire, MFrameRead
};

/* The model's table: the shared layer's entries of the device layer, which
   the front (rdcufront.c) calls for the adapter's RdcuXferSubmit and the
   others; the controller's entries are the test's own calls. The
   isochronous slice's two answer RDCU_E_NOT_SUPPLIED where the model's
   HCD_OPS has no FrameRead. */
static const RDCU_CORE ModelCore = {
    RDCU_CONTRACT_VERSION, RDCU_PCI_CLASS_OHCI,
    NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
    UsbDlXferSubmit, UsbDlXferCancelRequest, UsbDlXferCancel, UsbDlPipeClose, UsbDlPipeReset,
    UsbDlDevControl, UsbDlDevControlData, UsbDlDevInfo, UsbDlDevPipe0, UsbDlPipeOpen,
    UsbDlDevSelectAlt, UsbDlDevReset,
    0, NULL, NULL, UsbDlCtlFrame, UsbDlPipeIsoInfo, UsbDlXferCancelOne
};

const RDCU_CORE *const RdcuCoreList[] = { &ModelCore, RDCU_NULL };

/* ---- The class core the twin binds ---------------------------------- */

static int Seq;

typedef struct Probe {
    RDCUCL_HOST    *H;
    RDCUCL_DEV     *D;
    ULONG           Iface;
    RDCUCL_PIPE    *Pipe[4];
    int             Works, Deferreds, Detaches;
    int             Begins, Restores, Ends;
    int             BeginAt, RestoreAt, EndAt;
    RDCUCL_STATUS   EndResult;
    RDCUCL_STATUS   RestoreAnswer;
    const UCHAR    *ReopenEp;       /* opened inside Restore */
    RDCUCL_STATUS   ReopenStatus;
    int             CtlInRestore;
    RDCUCL_STATUS   CtlStatus;
    ULONG           CtlBytes;
    UCHAR           CtlBuf[32];
    int             InBegin;        /* Begin closes Pipe[0] and asks a nested reset */
    RDCUCL_STATUS   BeginClose, BeginNested, BeginOpen, BeginSubmit;
    int             CycleInWork;
    RDCUCL_STATUS   WorkReset;
    int             SleepInWork;
    ULONG           SleepAnswer;
    ULONG           WorkAnswer;     /* what Work returns */
    ULONG           WorkWhen;       /* its not_before, from its call's */
    RDCUCL_EVENT    Ev;
    RDCUCL_DEV     *PeerDev;        /* Restore asks a select of this function, not in its entry */
    RDCUCL_STATUS   PeerSelect;
    int             WaitInWork;
    ULONG           WaitAnswer;
    int             CheckDetach;    /* Detach tries the waits and a tick */
    ULONG           DetachWait, DetachSleep;
    int             DeferredsInDetach;
    int             FrameInRestore; /* Restore asks the bus frame */
    RDCUCL_STATUS   FrameAnswer;
    int             DetachInBegin;  /* Begin asks the class's detach of the device */
    int             DetachAt;
} PROBE;

static PROBE Probes[4];
static const RDCUCL_CLASS ProbeClass;
static int ProbeCount;
static RDCUCL_STATUS AttachAnswer;
static int AttachCycle;         /* the next Attach asks a cycle */
static RDCUCL_STATUS AttachCycleAnswer;
static int Detached[4];

static RDCUCL_STATUS PAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifnum, RDCUCL_INST **inst)
{
    PROBE *p;

    if (AttachAnswer != RDCUCL_OK) {
        return AttachAnswer;
    }
    p = &Probes[ProbeCount++];
    memset(p, 0, sizeof(*p));
    p->H = host;
    p->D = dev;
    p->Iface = ifnum;
    RdcuClEventInit(host, &p->Ev, RDCUCL_EVENT_SYNCHRONIZATION);
    if (AttachCycle) {
        AttachCycle = 0;
        AttachCycleAnswer = RdcuClDevReset(dev, RDCUCL_RESET_CYCLE);
    }
    *inst = (RDCUCL_INST *)(void *)p;
    return RDCUCL_OK;
}

static void PDetach(RDCUCL_INST *inst)
{
    PROBE *p = (PROBE *)(void *)inst;
    int i, ctx;

    if (p->CheckDetach) {
        /* from the detach's beginning: the waits cancelled, over a set
           event too, and no Deferred, a timer asked or not */
        RdcuClEventSet(p->H, &p->Ev);
        p->DetachWait = RdcuClEventWait(p->H, &p->Ev, 10);
        p->DetachSleep = RdcuClSleep(p->H, 10);
        RdcuClTimerAt(p->H, 0);
        ctx = FhContext();
        FhSetContext(FH_CTX_DEFERRED);
        RdcuClChTick(&ProbeClass);
        FhSetContext(ctx);
        p->DeferredsInDetach = p->Deferreds;
    }
    for (i = 0; i < 4; i++) {
        if (p->Pipe[i] != NULL) {
            (void)RdcuClPipeClose(p->Pipe[i]);
            p->Pipe[i] = NULL;
        }
    }
    p->Detaches++;
    p->DetachAt = ++Seq;
    Detached[p - Probes]++;
}

static ULONG PWork(RDCUCL_INST *inst, ULONG *not_before)
{
    PROBE *p = (PROBE *)(void *)inst;

    p->Works++;
    if (p->CycleInWork) {
        p->CycleInWork = 0;
        p->WorkReset = RdcuClDevReset(p->D, RDCUCL_RESET_CYCLE);
    }
    if (p->SleepInWork) {
        p->SleepInWork = 0;
        p->SleepAnswer = RdcuClSleep(p->H, 50);
    }
    if (p->WaitInWork) {
        p->WaitInWork = 0;
        p->WaitAnswer = RdcuClEventWait(p->H, &p->Ev, 40);
    }
    if (p->WorkAnswer != RDCUCL_WORK_IDLE) {
        *not_before += p->WorkWhen;
    }
    return p->WorkAnswer;
}

static void PDeferred(RDCUCL_INST *inst)
{
    ((PROBE *)(void *)inst)->Deferreds++;
}

static const UCHAR GetDev[8] = { 0x80, 6, 0, 1, 0, 0, 18, 0 };

static void PBegin(RDCUCL_INST *inst)
{
    PROBE *p = (PROBE *)(void *)inst;
    RDCUCL_PIPE *q = NULL;
    RDCUCL_PIPE_CAPS caps;

    p->Begins++;
    p->BeginAt = ++Seq;
    if (p->InBegin) {
        p->BeginClose = RdcuClPipeClose(p->Pipe[0]);
        p->Pipe[0] = NULL;
        p->BeginNested = RdcuClDevReset(p->D, RDCUCL_RESET_PORT);
        memset(&caps, 0, sizeof(caps));
        caps.Transfers = 1;
        caps.MaxLength = 64;
        p->BeginOpen = RdcuClPipeOpen(p->D, EP_OUT, &caps, &q);
    }
    if (p->DetachInBegin) {
        /* the host's detach of the class asked inside the reset */
        p->DetachInBegin = 0;
        RdcuClChDetach(&ProbeClass, RDev);
    }
    /* every pipe invalid after the reset (rdcuclle.h) */
    memset(p->Pipe, 0, sizeof(p->Pipe));
}

static RDCUCL_STATUS PRestore(RDCUCL_INST *inst)
{
    PROBE *p = (PROBE *)(void *)inst;
    RDCUCL_PIPE_CAPS caps;

    p->Restores++;
    p->RestoreAt = ++Seq;
    if (p->ReopenEp != NULL) {
        memset(&caps, 0, sizeof(caps));
        caps.Transfers = 1;
        caps.MaxLength = 64;
        p->ReopenStatus = RdcuClPipeOpen(p->D, p->ReopenEp, &caps, &p->Pipe[1]);
    }
    if (p->PeerDev != NULL) {
        p->PeerSelect = RdcuClIfSelect(p->PeerDev, 3, 1);
    }
    if (p->CtlInRestore) {
        p->CtlStatus = RdcuClDevControl(p->D, GetDev, p->CtlBuf, 18, 1000, &p->CtlBytes);
    }
    if (p->FrameInRestore) {
        ULONG f = 1;
        p->FrameAnswer = RdcuClBusFrame(p->D, &f);
    }
    return p->RestoreAnswer;
}

static void PEnd(RDCUCL_INST *inst, RDCUCL_STATUS result)
{
    PROBE *p = (PROBE *)(void *)inst;

    p->Ends++;
    p->EndAt = ++Seq;
    p->EndResult = result;
    if (result != RDCUCL_OK && p->Pipe[1] != NULL) {
        /* a failed reset: the function closes what its restore opened */
        (void)RdcuClPipeClose(p->Pipe[1]);
        p->Pipe[1] = NULL;
    }
}

static const RDCUCL_SETTING ProbeSettings[2] = {
    { "RdcUsbTestOne", 5, 1, 9 },
    { "RdcUsbTestTwo", 7, 0, 100 }
};

static const RDCUCL_CLASS ProbeClass = {
    RDCUCL_CONTRACT_VERSION, "probe", NULL, 0, ProbeSettings, 2,
    PAttach, PDetach, PWork, PDeferred, PBegin, PRestore, PEnd, NULL, NULL
};

/* ---- The runner and the set-up -------------------------------------- */

static RDCU_STATUS EndStatus;
static int Absents;
static int InBeneath;            /* a reset asked from inside a drain or a submit (TestResetBeneath) */
static int KeptSeen;

static void Hook(RDCU_HOST *h, void *c)
{
    (void)h;
    (void)c;
    UsbCtlDeferred(Hc);
}

/* the host's upcalls given to the twin and the adapter, as rdcuclch.h
   asks of a host */
static void DevHook(RDCU_HOST *h, RDCU_DEV *dev, int step)
{
    if (InBeneath) {
        /* the reset went on above the call it was asked inside: stop here,
           before the nested reset corrupts the call under it */
        CHECK(0, "no step of a reset asked above a drain or a submit of its device");
        printf("rdcuclcd: %d of %d checks FAILED\n", Fails, Checks);
        fflush(stdout);
        exit(1);
    }
    switch (step) {
    case FH_DEV_BEGIN:
        RdcuClAcResetBegin(dev);
        break;
    case FH_DEV_RESTORE:
        h->RestoreAnswer = RdcuClAcResetRestore(dev);
        EndStatus = h->RestoreAnswer;
        break;
    case FH_DEV_END:
        RdcuClAcResetEnd(dev, M.ResetFail ? RDCU_E_GONE : EndStatus);
        break;
    case FH_DEV_ABSENT:
        Absents++;
        h->AbsentTicket = RdcuClChAbsent(dev);
        h->AbsentDoneAnswer = RdcuClChAbsentDone(h->AbsentTicket);
        break;
    default:
        break;
    }
}

static void KeptHook(RDCU_HOST *h, RDCU_XFER *x, void *c)
{
    (void)h;
    (void)c;
    if (RdcuClAcXferKept(x)) {
        KeptSeen++;
    }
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

static void NoViolation(void)
{
    int svc = 0, why = 0;

    if (FhViolationAt(0, &svc, &why)) {
        printf("     %s: %s\n", FhServiceName(svc), FhWhyName(why));
    }
    CHECK(FhViolations() == 0, "no call the contract forbids");
}

static RDCUCL_HOST *H0;
static RDCUCL_HOST *H3;
static int DmaBase;

/* A fresh fake, model and controller, started, a device on root port 1
   enumerated, and the probe bound to its interface 0; work context. */
static int Fresh(const char *name)
{
    RDCU_PCI_ID id;
    RDCU_U32 nb = 0;
    int iso = M.Iso, sg = M.Sg, axis = M.Axis;
    ULONG maxx = M.MaxXfer;

    Case = name;
    FhReset();
    memset(&M, 0, sizeof(M));
    M.Iso = iso;
    M.Sg = sg;
    M.Axis = axis;
    M.MaxXfer = maxx;
    M.Actual = -1;
    memset(Probes, 0, sizeof(Probes));
    memset(Detached, 0, sizeof(Detached));
    ProbeCount = 0;
    AttachAnswer = RDCUCL_OK;
    Absents = 0;
    KeptSeen = 0;
    EndStatus = RDCU_OK;
    FhHostInit(&Host);
    Host.WaitHook = Hook;
    Host.DevHook = DevHook;
    Host.KeptHook = KeptHook;
    FillStart();
    FhSetContext(FH_CTX_WORK);
    memset(&id, 0, sizeof(id));
    id.Class = RDCU_PCI_CLASS_OHCI;
    Hc = NULL;
    Dev = NULL;
    RDev = NULL;
    H0 = NULL;
    H3 = NULL;
    if (UsbCtlNew(&Host, &id, &ModelCore, M.Axis ? &ModelOpsAxis : &ModelOps, HC_OHCI, &Hc) != USB_OK) {
        CHECK(0, "created");
        return 0;
    }
    CHECK(UsbCtlStart(Hc, &Start) == USB_OK, "started");
    M.Plugged = 1;
    M.Change = 1;
    UsbCtlWork(Hc, &nb);
    Dev = Hc->RootDev[1];
    CHECK(Dev != NULL && Dev->Ready, "the device enumerated");
    if (Dev == NULL) {
        return 0;
    }
    RDev = (RDCU_DEV *)(void *)Dev;
    DmaBase = FhDmaLive;
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF0, NULL, &H0) == RDCUCL_OK && H0 != NULL,
          "the probe bound to interface 0");
    return H0 != NULL;
}

/* The stop order's rest: the probes detached, stop, close, release,
   destroy. */
static void Finish(void)
{
    FhSetContext(FH_CTX_WORK);
    if (RDev != NULL) {
        RdcuClChDetach(&ProbeClass, RDev);
    }
    /* the controller taken back from the adapter before it goes */
    (void)RdcuClAcSetCtl(&Host, RDCU_NULL);
    if (Hc->Running) {
        (void)UsbCtlStop(Hc, FALSE);
    }
    UsbCtlClose(Hc);
    UsbCtlRelease(Hc);
    UsbCtlFree(Hc);
}

/* One deferred run, as the host's tick */
static void Tick(void)
{
    int ctx = FhContext();

    FhSetContext(FH_CTX_DEFERRED);
    UsbCtlDeferred(Hc);
    FhSetContext(ctx);
}

/* The work entry, as the host runs it after a wake */
static void Work(void)
{
    RDCU_U32 nb = 0;
    int ctx = FhContext();

    FhSetContext(FH_CTX_WORK);
    UsbCtlWork(Hc, &nb);
    FhSetContext(ctx);
}

/* ---- The class's transfers ------------------------------------------ */

static void ResetBeneathDone(void);

static struct Cx {
    RDCUCL_XFER         X;
    UCHAR               Buf[512];
    RDCUCL_ISO_PACKET   Pk[4];
    int                 Calls;
    RDCUCL_STATUS       Status;
    ULONG               Actual;
    int                 Ctx;
    int                 Order;
    int                 Resubmit;       /* 1 + the index of a transfer submitted from the callback */
    RDCUCL_STATUS       ResubmitAnswer;
    int                 ResetInDone;    /* the callback asks a reset (TestResetBeneathClaims) */
} Cx[8];

static void CxDone(RDCUCL_XFER *x)
{
    struct Cx *c = (struct Cx *)x->Context;

    c->Calls++;
    c->Status = x->Status;
    c->Actual = x->Actual;
    c->Ctx = FhContext();
    c->Order = ++Seq;
    if (c->ResetInDone) {
        c->ResetInDone = 0;
        ResetBeneathDone();
    }
    if (c->Resubmit != 0) {
        struct Cx *n = &Cx[c->Resubmit - 1];
        c->Resubmit = 0;
        n->ResubmitAnswer = RdcuClXferSubmit(&n->X);
    }
}

static RDCUCL_XFER *Make(int i, RDCUCL_PIPE *pipe, ULONG len, ULONG flags)
{
    struct Cx *c = &Cx[i];
    ULONG k;

    memset(c, 0, sizeof(*c));
    for (k = 0; k < sizeof(c->Buf); k++) {
        c->Buf[k] = (UCHAR)(k * 3 + i);
    }
    c->X.Pipe = pipe;
    c->X.Buffer = c->Buf;
    c->X.Length = len;
    c->X.Flags = flags;
    c->X.Complete = CxDone;
    c->X.Context = c;
    return &c->X;
}

static RDCUCL_PIPE *Open(RDCUCL_DEV *dev, const UCHAR *ep, ULONG transfers, ULONG maxlen)
{
    RDCUCL_PIPE *p = NULL;
    RDCUCL_PIPE_CAPS caps;

    memset(&caps, 0, sizeof(caps));
    caps.Transfers = transfers;
    caps.MaxLength = maxlen;
    CHECK(RdcuClPipeOpen(dev, ep, &caps, &p) == RDCUCL_OK && p != NULL, "the pipe opened");
    return p;
}

static RDCUCL_DEV *D0(void)
{
    return Probes[0].D;
}

/* ---- Cases ------------------------------------------------------------ */

static void TestBind(void)
{
    RDCUCL_DEV_INFO info;
    RDCUCL_DEV *d = NULL;
    RDCUCL_DEV *d1 = NULL;
    ULONG v = 0;

    if (!Fresh("the bind, the set, the information")) {
        return;
    }
    CHECK(ProbeCount == 1 && Probes[0].Iface == 0, "Attach given interface 0");
    CHECK(RdcuClDevInfo(D0(), &info) == RDCUCL_OK, "RdcuClDevInfo");
    CHECK(info.Speed == RDCUCL_SPEED_FULL && info.Config == Dev->Config && info.ConfigLength == 135 &&
          memcmp(info.Device, DevDesc, 18) == 0, "the speed and the descriptors the core's");
    CHECK(info.FirstInterface == 0 && info.InterfaceCount == 1 && info.InterfaceMask[0] == 1,
          "the set: interface 0 alone");
    CHECK(RdcuClDevQuery(D0(), RDCUCL_Q_MAX_TRANSFER, &v) == RDCUCL_OK && v == RDCUCL_AC_MAX_TRANSFER,
          "the largest transfer the adapter's");
    CHECK(RdcuClDevQuery(D0(), RDCUCL_Q_MAX_CONTROL, &v) == RDCUCL_OK && v == 65535,
          "the largest control transfer the core's");
    CHECK(RdcuClDevQuery(D0(), RDCUCL_Q_RESUME_STATE, &v) == RDCUCL_E_NOT_SUPPLIED, "no resume state");
    CHECK(RdcuClVersion() == RDCUCL_CONTRACT_VERSION, "the version");
    /* a second function: interfaces 1 and every class 0xFE with it */
    CHECK(RdcuClAcBind(&Host, RDev, IF1, NULL, RDCUCL_AC_CLAIMS_ALL, &d1) == RDCUCL_OK && d1 != NULL,
          "a second function bound");
    CHECK(RdcuClDevInfo(d1, &info) == RDCUCL_OK && info.InterfaceMask[0] == 2 && info.InterfaceCount == 1,
          "its set: interface 1 (its class's every interface)");
    CHECK(RdcuClAcBind(&Host, RDev, IF0, NULL, 0, &d) == RDCUCL_E_PARAM && d == NULL,
          "a set that shares an interface refused");
    CHECK(RdcuClAcBind(&Host, RDev, DevDesc, NULL, 0, &d) == RDCUCL_E_PARAM, "an interface outside the configuration refused");
    CHECK(RdcuClAcBind(&Host, RDev, EP_IN, NULL, 0, &d) == RDCUCL_E_PARAM, "an endpoint is no interface");
    CHECK(RdcuClAcBind(&Host, RDev, IF2, NULL, RDCUCL_AC_CLAIMS_COMPANION(1), &d) ==
          RDCUCL_E_PARAM && d == NULL, "a prebound companion cannot be claimed by a second function");
    if (d != NULL) RdcuClAcUnbind(d);
    CHECK(RdcuClDevInfo(d1, &info) == RDCUCL_OK && info.InterfaceMask[0] == 2 &&
          info.InterfaceCount == 1, "the original companion owner keeps its interface");
    RdcuClAcUnbind(d1);
    CHECK(RdcuClAcBind(&Host, RDev, IF2, NULL, RDCUCL_AC_CLAIMS_COMPANION(1), &d) ==
          RDCUCL_OK && d != NULL, "the pair can bind after the companion is released");
    CHECK(RdcuClDevInfo(d, &info) == RDCUCL_OK && info.InterfaceMask[0] == 6 &&
          info.InterfaceCount == 2, "both interfaces belong to the paired function");
    RdcuClAcUnbind(d);
    Finish();
    CHECK(Probes[0].Detaches == 1, "detached at the end");
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestBulk(void)
{
    RDCUCL_PIPE *in;
    RDCUCL_PIPE *out;
    ULONG k;
    int ok;

    if (!Fresh("bulk transfers, a short one")) {
        return;
    }
    in = Open(D0(), EP_IN, 2, 256);
    out = Open(D0(), EP_OUT, 1, 256);
    Probes[0].Pipe[0] = in;
    Probes[0].Pipe[1] = out;
    CHECK(FhDmaLive == DmaBase + 3, "a bounce buffer a slot (the core's pipes from its pool)");
    M.InSeq = 0x10;
    CHECK(RdcuClXferSubmit(Make(0, in, 100, 0)) == RDCUCL_OK, "an IN accepted");
    CHECK(Cx[0].Calls == 0, "not completed inside the submit");
    Tick();
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_OK && Cx[0].Actual == 100 &&
          Cx[0].Ctx == FH_CTX_DEFERRED, "completed once, in deferred context");
    ok = 1;
    for (k = 0; k < 100; k++) {
        if (Cx[0].Buf[k] != (UCHAR)(0x10 + k)) {
            ok = 0;
        }
    }
    CHECK(ok, "the data copied out of the bounce buffer");
    CHECK(RdcuClXferSubmit(Make(1, out, 50, 0)) == RDCUCL_OK, "an OUT accepted");
    Tick();
    CHECK(Cx[1].Calls == 1 && Cx[1].Status == RDCUCL_OK && Cx[1].Actual == 50, "the OUT completed");
    CHECK(M.OutLen == 50 && memcmp(M.OutData, Cx[1].Buf, 50) == 0, "the data copied into the bounce buffer");
    M.Actual = 30;
    CHECK(RdcuClXferSubmit(Make(2, in, 64, 0)) == RDCUCL_OK, "an IN that will be short");
    Tick();
    CHECK(Cx[2].Calls == 1 && Cx[2].Status == RDCUCL_E_SHORT && Cx[2].Actual == 30, "short: RDCUCL_E_SHORT");
    CHECK(RdcuClXferSubmit(Make(3, in, 64, RDCUCL_XF_SHORT_OK)) == RDCUCL_OK, "one with RDCUCL_XF_SHORT_OK");
    Tick();
    CHECK(Cx[3].Calls == 1 && Cx[3].Status == RDCUCL_OK && Cx[3].Actual == 30, "short and allowed: RDCUCL_OK");
    M.Actual = -1;
    M.Stall = 1;
    CHECK(RdcuClXferSubmit(Make(4, in, 64, 0)) == RDCUCL_OK, "one the device stalls");
    Tick();
    CHECK(Cx[4].Calls == 1 && Cx[4].Status == RDCUCL_E_STALL, "the stall mapped");
    M.Stall = 0;
    /* the refusals */
    CHECK(RdcuClXferSubmit(Make(5, in, 257, 0)) == RDCUCL_E_PARAM, "above MaxLength refused");
    Make(5, in, 8, 0)->StreamId = 1;
    CHECK(RdcuClXferSubmit(&Cx[5].X) == RDCUCL_E_PARAM, "a stream id refused");
    M.Hold = 1;
    CHECK(RdcuClXferSubmit(Make(5, out, 8, 0)) == RDCUCL_OK, "one held");
    CHECK(RdcuClXferSubmit(Make(6, out, 8, 0)) == RDCUCL_E_BUSY, "beyond Transfers: RDCUCL_E_BUSY");
    CHECK(Cx[6].Calls == 0, "no completion for a refused submit");
    M.Hold = 0;
    Tick();
    CHECK(Cx[5].Calls == 1 && Cx[5].Status == RDCUCL_OK, "the held one completed");
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestBulkInHold(void)
{
    RDCUCL_DEV *peer = NULL;
    RDCUCL_PIPE *in, *out, *intr, *peer_in;
    RDCUCL_XFER *retry;
    UCHAR descriptor[18];
    ULONG got = 0;

    if (!Fresh("bulk IN hold on one function")) return;
    CHECK(RdcuClAcBind(&Host, RDev, IF1, NULL, 0, &peer) == RDCUCL_OK &&
          peer != NULL, "a second function of the same device");
    if (peer == NULL) {
        Finish();
        return;
    }
    CHECK(RdcuClIfSelect(peer, 1, 1) == RDCUCL_OK, "peer bulk alternate selected");
    in = Open(D0(), EP_IN, 1, 64);
    out = Open(D0(), EP_OUT, 1, 64);
    intr = Open(D0(), EP_INT, 1, 8);
    peer_in = Open(peer, IF1 + 25, 1, 64);
    Probes[0].Pipe[0] = in;
    Probes[0].Pipe[1] = out;
    Probes[0].Pipe[2] = intr;

    CHECK(RdcuClXferSubmit(Make(0, in, 8, 0)) == RDCUCL_OK, "bulk IN hold defaults off");
    Tick();
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_OK, "default bulk IN completed");
    RdcuClAcHoldBulkIn(D0(), TRUE);
    retry = Make(1, in, 8, 0);
    CHECK(RdcuClXferSubmit(retry) == RDCUCL_E_REFUSED, "held bulk IN is refused");
    CHECK(RdcuClXferSubmit(Make(2, peer_in, 8, 0)) == RDCUCL_OK, "peer bulk IN is accepted");
    CHECK(RdcuClXferSubmit(Make(3, out, 8, 0)) == RDCUCL_OK, "held function accepts bulk OUT");
    CHECK(RdcuClXferSubmit(Make(4, intr, 8, 0)) == RDCUCL_OK, "held function accepts interrupt IN");
    CHECK(RdcuClDevControl(D0(), GetDev, descriptor, sizeof(descriptor), 1000, &got) == RDCUCL_OK &&
          got == sizeof(descriptor) && memcmp(descriptor, DevDesc, got) == 0,
          "held function completes control traffic");
    Tick();
    MAnswerInt(8);
    Tick();
    CHECK(Cx[1].Calls == 0, "held bulk IN has no completion");
    CHECK(Cx[2].Calls == 1 && Cx[2].Status == RDCUCL_OK, "peer bulk IN completed");
    CHECK(Cx[3].Calls == 1 && Cx[3].Status == RDCUCL_OK, "bulk OUT completed while held");
    CHECK(Cx[4].Calls == 1 && Cx[4].Status == RDCUCL_OK, "interrupt IN completed while held");
    RdcuClAcHoldBulkIn(D0(), FALSE);
    CHECK(RdcuClXferSubmit(retry) == RDCUCL_OK, "same bulk IN accepted after release");
    Tick();
    CHECK(Cx[1].Calls == 1 && Cx[1].Status == RDCUCL_OK, "retried bulk IN completed once");

    RdcuClPipeClose(peer_in);
    RdcuClAcUnbind(peer);
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestParts(void)
{
    RDCUCL_PIPE *in;
    RDCUCL_PIPE *out;
    RDCUCL_DEV *iso = NULL;
    RDCUCL_PIPE_CAPS caps;
    ULONG most = 0;
    ULONG k;
    int ok;

    M.MaxXfer = 128;
    M.Iso = 1;
    ok = Fresh("a transfer split into the core's, the zero-length packet");
    M.MaxXfer = 0;
    M.Iso = 0;
    if (!ok) {
        return;
    }
    CHECK(RdcuClDevQuery(D0(), RDCUCL_Q_MAX_TRANSFER, &most) == RDCUCL_OK && most == RDCUCL_AC_MAX_TRANSFER,
          "a function with no isochronous endpoint: the adapter's largest transfer");
    CHECK(RdcuClAcBind(&Host, RDev, IF1, NULL, 0, &iso) == RDCUCL_OK, "a function of interface 1");
    CHECK(RdcuClDevQuery(iso, RDCUCL_Q_MAX_TRANSFER, &most) == RDCUCL_OK && most == 128,
          "a function with an isochronous endpoint: the core's largest transfer");
    k = RdcuClAcPipeLimits();
    caps.Transfers = 1;
    caps.MaxLength = 129;
    caps.MaxPackets = 1;
    caps.Interval = 0;
    CHECK(RdcuClPipeOpen(iso, EP_ISO, &caps, &in) == RDCUCL_E_PARAM && RdcuClAcPipeLimits() == k + 1,
          "a refusal for the bytes counted");
    caps.MaxLength = 128;
    CHECK(RdcuClPipeOpen(iso, EP_ISO, &caps, &in) == RDCUCL_OK && RdcuClAcPipeLimits() == k + 1,
          "the same pipe at the core's largest transfer opened, not counted");
    CHECK(RdcuClPipeClose(in) == RDCUCL_OK, "and closed");
    RdcuClAcUnbind(iso);
    out = Open(D0(), EP_OUT, 1, 512);
    in = Open(D0(), EP_IN, 1, 512);
    Probes[0].Pipe[0] = in;
    Probes[0].Pipe[1] = out;
    CHECK(RdcuClXferSubmit(Make(0, out, 300, 0)) == RDCUCL_OK, "300 bytes out");
    Tick();
    Tick();
    Tick();
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_OK && Cx[0].Actual == 300, "completed once, whole");
    CHECK(M.PartCount == 3 && M.Parts[0] == 128 && M.Parts[1] == 128 && M.Parts[2] == 44,
          "three parts, each at most the core's largest, whole packets but the last");
    CHECK(M.OutLen == 300 && memcmp(M.OutData, Cx[0].Buf, 300) == 0, "the data in order");
    M.PartCount = 0;
    CHECK(RdcuClXferSubmit(Make(1, out, 128, RDCUCL_XF_ZERO_PACKET)) == RDCUCL_OK, "a whole number of packets, ZLP asked");
    Tick();
    Tick();
    CHECK(Cx[1].Calls == 1 && Cx[1].Status == RDCUCL_OK && Cx[1].Actual == 128, "completed after its zero-length packet");
    CHECK(M.PartCount == 2 && M.Parts[0] == 128 && M.Parts[1] == 0, "the data, then a zero-length packet");
    M.PartCount = 0;
    CHECK(RdcuClXferSubmit(Make(2, out, 100, RDCUCL_XF_ZERO_PACKET)) == RDCUCL_OK, "a short last packet, ZLP asked");
    Tick();
    CHECK(Cx[2].Calls == 1 && M.PartCount == 1 && M.Parts[0] == 100, "no zero-length packet after a short one");
    M.PartCount = 0;
    M.InSeq = 0;
    CHECK(RdcuClXferSubmit(Make(3, in, 300, 0)) == RDCUCL_OK, "300 bytes in");
    Tick();
    Tick();
    Tick();
    ok = 1;
    for (k = 0; k < 300; k++) {
        if (Cx[3].Buf[k] != (UCHAR)k) {
            ok = 0;
        }
    }
    CHECK(Cx[3].Calls == 1 && Cx[3].Actual == 300 && ok && M.PartCount == 3, "the IN in three parts, in order");
    /* a short part ends the transfer */
    M.PartCount = 0;
    M.Actual = 128;
    CHECK(RdcuClXferSubmit(Make(4, in, 300, RDCUCL_XF_SHORT_OK)) == RDCUCL_OK, "an IN");
    Tick();
    M.Actual = 10;
    Tick();
    Tick();
    CHECK(Cx[4].Calls == 1 && Cx[4].Status == RDCUCL_OK && Cx[4].Actual == 138 && M.PartCount == 2,
          "a short second part ends it");
    M.Actual = -1;
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void CheckFailedIn(int i, ULONG actual)
{
    struct Cx *c = &Cx[i];
    ULONG k;
    int ok = 1;

    CHECK(c->Calls == 1 && c->Status == RDCUCL_E_IO, "one completion with the I/O error");
    CHECK(c->Actual == actual, "the class byte count includes the failed part up to its length");
    for (k = 0; k < sizeof(c->Buf); k++) {
        UCHAR want = k < actual ? (UCHAR)k : 0xA5;
        if (c->Buf[k] != want) {
            ok = 0;
        }
    }
    CHECK(ok, "the reported IN bytes copied in order and the rest left untouched");
}

static void TestFailedIn(void)
{
    RDCUCL_PIPE *in;
    RDCUCL_XFER *x;

    M.MaxXfer = 128;
    if (!Fresh("IN parts ending with an I/O error")) {
        M.MaxXfer = 0;
        return;
    }
    M.MaxXfer = 0;
    in = Open(D0(), EP_IN, 1, 512);
    Probes[0].Pipe[0] = in;

    M.BulkStatus = USB_ERR_IO;
    M.Actual = 30;
    x = Make(0, in, 64, 0);
    memset(Cx[0].Buf, 0xA5, sizeof(Cx[0].Buf));
    CHECK(RdcuClXferSubmit(x) == RDCUCL_OK, "an IN accepted before a partial I/O error");
    Tick();
    CheckFailedIn(0, 30);

    M.Actual = 65;
    M.InSeq = 0;
    /* The extra byte is inside the bounce allocation but outside the part. */
    x = Make(1, in, 64, 0);
    memset(Cx[1].Buf, 0xA5, sizeof(Cx[1].Buf));
    CHECK(RdcuClXferSubmit(x) == RDCUCL_OK, "an IN accepted before an I/O error with an overcount");
    Tick();
    CheckFailedIn(1, 64);

    M.PartCount = 0;
    M.BulkStatus = USB_OK;
    M.Actual = -1;
    M.InSeq = 0;
    x = Make(2, in, 300, 0);
    memset(Cx[2].Buf, 0xA5, sizeof(Cx[2].Buf));
    CHECK(RdcuClXferSubmit(x) == RDCUCL_OK, "a split IN accepted");
    Tick();
    CHECK(Cx[2].Calls == 0 && M.PartCount == 2 && M.Parts[0] == 128 && M.Parts[1] == 128,
          "the first part succeeded and the second is in flight");
    M.BulkStatus = USB_ERR_IO;
    M.Actual = 10;
    Tick();
    Tick();
    CheckFailedIn(2, 138);
    CHECK(M.PartCount == 2, "the I/O error prevented submission of the third part");

    M.PartCount = 0;
    M.Actual = 128;
    M.InSeq = 0;
    x = Make(3, in, 192, 0);
    memset(Cx[3].Buf, 0xA5, sizeof(Cx[3].Buf));
    CHECK(RdcuClXferSubmit(x) == RDCUCL_OK, "a split IN accepted before a full part fails");
    Tick();
    CheckFailedIn(3, 128);
    CHECK(M.PartCount == 1 && M.Parts[0] == 128, "a full failed part prevented the next part");

    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestQueue(void)
{
    RDCUCL_PIPE *out;

    if (!Fresh("one owner, the queue, a callback that submits")) {
        return;
    }
    out = Open(D0(), EP_OUT, 3, 64);
    Probes[0].Pipe[0] = out;
    M.Hold = 1;
    CHECK(RdcuClXferSubmit(Make(0, out, 8, 0)) == RDCUCL_OK, "the owner");
    CHECK(RdcuClXferSubmit(Make(1, out, 8, 0)) == RDCUCL_OK, "a second queued");
    CHECK(M.FlightCount == 1, "one given to the core, the pipe being of one transfer");
    M.Hold = 0;
    Make(2, out, 8, 0);
    Cx[1].Resubmit = 3;
    Tick();
    CHECK(Cx[0].Calls == 1 && Cx[1].Calls == 0 && M.FlightCount == 1, "the first ended, the second given");
    Tick();
    CHECK(Cx[1].Calls == 1 && Cx[0].Order < Cx[1].Order, "in the order accepted");
    CHECK(Cx[2].ResubmitAnswer == RDCUCL_OK, "a submit from a completion accepted");
    Tick();
    CHECK(Cx[2].Calls == 1, "and completed");
    Finish();
    NoViolation();
}

/* A completion that submits again, with older transfers still queued: they
   run first, in the order accepted (the class gave its transfers in an
   order its drain keeps). */
static void TestQueueBehind(void)
{
    RDCUCL_PIPE *in;
    int i;

    if (!Fresh("a submit from a completion goes behind the queue")) {
        return;
    }
    in = Open(D0(), EP_IN, 4, 64);
    Probes[0].Pipe[0] = in;
    M.Hold = 1;
    CHECK(RdcuClXferSubmit(Make(0, in, 8, 0)) == RDCUCL_OK, "the owner");
    CHECK(RdcuClXferSubmit(Make(1, in, 8, 0)) == RDCUCL_OK, "a second queued");
    CHECK(RdcuClXferSubmit(Make(2, in, 8, 0)) == RDCUCL_OK, "a third queued");
    Make(3, in, 8, 0);
    Cx[0].Resubmit = 4;
    M.Hold = 0;
    for (i = 0; i < 6; i++) {
        Tick();
    }
    CHECK(Cx[3].ResubmitAnswer == RDCUCL_OK, "a submit from a completion accepted");
    CHECK(Cx[0].Calls == 1 && Cx[1].Calls == 1 && Cx[2].Calls == 1 && Cx[3].Calls == 1, "all four completed");
    CHECK(Cx[0].Order < Cx[1].Order && Cx[1].Order < Cx[2].Order && Cx[2].Order < Cx[3].Order,
          "run in the order accepted, the resubmitted one last");
    Finish();
    NoViolation();
}

static void TestCancelOne(void)
{
    RDCUCL_PIPE *out;
    int wakes;

    if (!Fresh("RdcuClXferCancel: the owner, a queued one, a later one")) {
        return;
    }
    out = Open(D0(), EP_OUT, 4, 64);
    Probes[0].Pipe[0] = out;
    M.Hold = 1;
    CHECK(RdcuClXferSubmit(Make(0, out, 8, 0)) == RDCUCL_OK, "the owner");
    wakes = Host.Wakes;
    RdcuClXferCancel(&Cx[0].X);
    CHECK(Cx[0].Calls == 0, "never completed inside the call");
    CHECK(Host.Wakes == wakes + 1, "the core's work asked for the hardware part");
    RdcuClXferCancel(&Cx[0].X);
    CHECK(Host.Wakes == wakes + 1, "a second cancel of it does nothing");
    CHECK(RdcuClXferSubmit(Make(1, out, 8, 0)) == RDCUCL_OK, "one submitted after the cancel");
    Work();
    CHECK(Cx[0].Calls == 0, "the work entry made the hardware part; the callback is the deferred run's");
    Tick();
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_E_CANCELLED, "the owner ended as cancelled by the work entry");
    CHECK(Cx[1].Calls == 0 && M.FlightCount == 1, "the later one given, not ended");
    /* a target queued behind the owner */
    CHECK(RdcuClXferSubmit(Make(2, out, 8, 0)) == RDCUCL_OK, "queued");
    CHECK(RdcuClXferSubmit(Make(3, out, 8, 0)) == RDCUCL_OK, "queued after it");
    RdcuClXferCancel(&Cx[2].X);
    CHECK(Cx[2].Calls == 0, "nothing completed inside the call");
    Work();
    Tick();
    CHECK(Cx[1].Calls == 1 && Cx[1].Status == RDCUCL_E_CANCELLED, "the owner before it ended with it");
    CHECK(Cx[2].Calls == 1 && Cx[2].Status == RDCUCL_E_CANCELLED, "the target ended as cancelled");
    CHECK(Cx[3].Calls == 0 && M.FlightCount == 1, "the one queued after it given, not ended");
    M.Hold = 0;
    Tick();
    CHECK(Cx[3].Calls == 1 && Cx[3].Status == RDCUCL_OK, "and completed");
    /* a cancel of a transfer that is not the layer below's */
    RdcuClXferCancel(&Cx[3].X);
    Make(4, out, 8, 0);
    RdcuClXferCancel(&Cx[4].X);
    CHECK(Cx[3].Calls == 1 && Cx[4].Calls == 0, "a completed or never submitted one: nothing");
    Finish();
    NoViolation();
}

static void Hold(USB_PIPE *p)
{
    OS_IRQL t = HsLock(p->Dev->Hc);
    USB_XFER *x = p->Cur;

    if (x != NULL) {
        p->Cur = x->QNext;
        if (p->Tail == x) {
            p->Tail = NULL;
        }
        x->QNext = NULL;
        CHECK(UsbXferHold(p->Dev->Hc, x), "a client's request held");
    }
    HsUnlock(p->Dev->Hc, t);
}

static void TestDrains(void)
{
    RDCUCL_PIPE *out;
    RDCUCL_PIPE *in;
    int base;

    if (!Fresh("the pipe's cancel, reset and close; a kept transfer")) {
        return;
    }
    out = Open(D0(), EP_OUT, 2, 64);
    in = Open(D0(), EP_IN, 1, 64);
    Probes[0].Pipe[0] = out;
    M.Hold = 1;
    CHECK(RdcuClXferSubmit(Make(0, out, 8, 0)) == RDCUCL_OK, "the owner");
    CHECK(RdcuClXferSubmit(Make(1, out, 8, 0)) == RDCUCL_OK, "one queued");
    Make(2, out, 8, 0);
    Cx[0].Resubmit = 3;
    CHECK(RdcuClPipeCancel(out) == RDCUCL_OK, "the cancel");
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_E_CANCELLED && Cx[1].Calls == 1 &&
          Cx[1].Status == RDCUCL_E_CANCELLED, "both ended as cancelled before it returned");
    CHECK(Cx[2].ResubmitAnswer == RDCUCL_E_REFUSED && Cx[2].Calls == 0, "a submit from a completion refused while it drains");
    CHECK(RdcuClXferSubmit(Make(3, out, 8, 0)) == RDCUCL_OK, "the pipe takes transfers again");
    M.Hold = 0;
    Tick();
    CHECK(Cx[3].Calls == 1 && Cx[3].Status == RDCUCL_OK, "and runs them");
    CHECK(RdcuClPipeReset(out) == RDCUCL_OK && M.ClearHalts == 1 && M.PipeResets == 1,
          "the reset: CLEAR_FEATURE and the core's endpoint");
    CHECK(RdcuClXferSubmit(Make(4, out, 8, 0)) == RDCUCL_OK, "open after the reset");
    Tick();
    CHECK(Cx[4].Calls == 1, "and runs");
    base = FhDmaLive;
    CHECK(RdcuClPipeClose(in) == RDCUCL_OK, "a close");
    CHECK(FhDmaLive == base - 1, "its bounce buffer given back");
    /* a transfer the core keeps */
    M.Hold = 1;
    CHECK(RdcuClXferSubmit(Make(5, out, 8, 0)) == RDCUCL_OK, "the owner");
    CHECK(RdcuClXferSubmit(Make(6, out, 8, 0)) == RDCUCL_OK, "one queued");
    M.CancelHook = Hold;
    CHECK(RdcuClPipeCancel(out) == RDCUCL_E_KEPT, "the cancel answers kept");
    CHECK(Cx[5].Calls == 1 && Cx[5].Status == RDCUCL_E_KEPT && Cx[5].Actual == 0, "the held one completed once, kept");
    CHECK(Cx[6].Calls == 1 && Cx[6].Status == RDCUCL_E_CANCELLED, "the queued one cancelled");
    Tick();
    CHECK(KeptSeen == 1 && Host.KeptCount == 1 && Cx[5].Calls == 1, "the core's notice taken, no second completion");
    CHECK(RdcuClXferSubmit(Make(7, out, 8, 0)) == RDCUCL_E_REFUSED, "the pipe takes nothing more");
    CHECK(RdcuClPipeReset(out) == RDCUCL_E_KEPT && M.ClearHalts == 1, "its reset answers kept, nothing sent");
    base = FhDmaLive;
    CHECK(RdcuClPipeClose(out) == RDCUCL_E_KEPT, "its close answers kept");
    CHECK(FhDmaLive == base, "its memory kept: the core holds its transfer");
    Probes[0].Pipe[0] = NULL;
    M.Hold = 0;
    Finish();
    NoViolation();
}

static void TestControl(void)
{
    UCHAR buf[64];
    ULONG got = 0;
    static const UCHAR vout[8] = { 0x40, 0x01, 0, 0, 0, 0, 5, 0 };
    static const UCHAR vin[8] = { 0xC0, 0x02, 0, 0, 0, 0, 4, 0 };
    static const UCHAR stall[8] = { 0x80, 0x00, 0, 0, 0, 0, 2, 0 };
    static const UCHAR data[5] = { 1, 2, 3, 4, 5 };
    int cancels;

    if (!Fresh("the control transfer")) {
        return;
    }
    memset(buf, 0, sizeof(buf));
    CHECK(RdcuClDevControl(D0(), GetDev, buf, sizeof(buf), 1000, &got) == RDCUCL_OK && got == 18 &&
          memcmp(buf, DevDesc, 18) == 0, "GET_DESCRIPTOR: the data copied out");
    memcpy(buf, data, 5);
    CHECK(RdcuClDevControl(D0(), vout, buf, 5, 1000, &got) == RDCUCL_OK && got == 5 &&
          M.VendorOutLen == 5 && memcmp(M.VendorOut, data, 5) == 0, "an OUT data stage sent");
    CHECK(RdcuClDevControl(D0(), vin, buf, 4, 1000, &got) == RDCUCL_OK && got == 4 && buf[0] == 0xA1 &&
          buf[3] == 0xD4, "an IN data stage");
    CHECK(RdcuClDevControl(D0(), stall, buf, 2, 1000, &got) == RDCUCL_E_STALL, "a stall mapped");
    CHECK(RdcuClDevControl(D0(), GetDev, buf, 17, 1000, &got) == RDCUCL_E_PARAM, "wLength above length refused");
    CHECK(RdcuClDevControl(D0(), GetDev, buf, 18, 0, &got) == RDCUCL_E_PARAM, "a timeout of 0 refused");
    M.ClientHold = 1;
    cancels = M.Cancels;
    CHECK(RdcuClDevControl(D0(), GetDev, buf, 18, 30, &got) == RDCUCL_E_TIMEOUT, "the time-out");
    CHECK(M.Cancels == cancels + 1, "the transfer ended by the core's cancel");
    M.ClientHold = 0;
    CHECK(RdcuClDevControl(D0(), GetDev, buf, 18, 1000, &got) == RDCUCL_OK && got == 18,
          "the default pipe free again");
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void CheckHidReport(RDCUCL_PIPE *in, int index, ULONG actual)
{
    int parts = M.PartCount;
    RDCUCL_XFER *x = Make(index, in, 64, RDCUCL_XF_SHORT_OK);
    UCHAR expected[64];

    memcpy(expected, x->Buffer, sizeof(expected));
    memset(expected, 0x77, actual);
    CHECK(RdcuClXferSubmit(x) == RDCUCL_OK, "the report read accepted");
    CHECK(M.PartCount == parts + 1 && M.Parts[parts] == 64 && M.FlightCount == 1,
          "one 64-byte interrupt request reaches the core");
    Tick();
    CHECK(Cx[index].Calls == 0, "the report read waits for the core");
    MAnswerInt(actual);
    Tick();
    CHECK(Cx[index].Calls == 1 && Cx[index].Status == RDCUCL_OK && Cx[index].Actual == actual,
          "one successful completion with the core's byte count");
    CHECK(memcmp(x->Buffer, expected, sizeof(expected)) == 0,
          "the report data copied up to the completed byte count");
    CHECK(M.PartCount == parts + 1 && M.FlightCount == 0, "the report read gave the core no further requests");
}

static void TestHidReport(void)
{
    RDCUCL_PIPE *in;

    if (!Fresh("a HID report longer than the interrupt packet")) {
        return;
    }
    in = Open(D0(), EP_INT, 1, 64);
    Probes[0].Pipe[0] = in;
    CheckHidReport(in, 0, 41);
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestHidReportRefused(void)
{
    RDCUCL_PIPE *in;
    RDCUCL_XFER *x;
    UCHAR expected[65];

    if (!Fresh("a HID report read beyond the core's interrupt TD limit")) {
        return;
    }
    /* UHCI_INT_TDS is eight. Allow 65 bytes at the class pipe so the
       nine-packet request reaches the core's submit. */
    M.IntPacketLimit = 8;
    in = Open(D0(), EP_INT, 1, sizeof(expected));
    Probes[0].Pipe[0] = in;
    x = Make(0, in, sizeof(expected), RDCUCL_XF_SHORT_OK);
    memcpy(expected, x->Buffer, sizeof(expected));
    CHECK(RdcuClXferSubmit(x) == RDCUCL_E_PARAM, "the core's parameter error returned by submit");
    CHECK(M.PartCount == 1 && M.Parts[0] == sizeof(expected) && M.FlightCount == 0,
          "the core refused the whole nine-packet request");
    Tick();
    CHECK(Cx[0].Calls == 0 && x->Actual == 0 && memcmp(x->Buffer, expected, sizeof(expected)) == 0,
          "the refused read gave the class no completion or data");
    CheckHidReport(in, 1, 64);
    CHECK(Cx[0].Calls == 0, "only the later read completed");
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestSelect(void)
{
    RDCUCL_DEV *d3 = NULL;
    RDCUCL_PIPE *ip;
    RDCUCL_PIPE *bp = NULL;
    RDCUCL_PIPE_CAPS caps;
    int closes, dma;

    if (!Fresh("the interface select")) {
        return;
    }
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF3, NULL, &H3) == RDCUCL_OK, "a probe on interface 3");
    d3 = Probes[1].D;
    memset(&caps, 0, sizeof(caps));
    caps.Transfers = 1;
    caps.MaxLength = 8;
    CHECK(RdcuClPipeOpen(d3, EP3_INT, &caps, &bp) == RDCUCL_E_PARAM, "an endpoint of alternate 1 before its select");
    CHECK(RdcuClIfSelect(d3, 0, 1) == RDCUCL_E_PARAM, "an interface not the function's");
    CHECK(RdcuClIfSelect(d3, 3, 1) == RDCUCL_OK && M.SetIfaces == 1 && M.LastSetIf[0] == 1 &&
          M.LastSetIf[1] == 3, "alternate 1 selected, SET_INTERFACE sent");
    ip = Open(d3, EP3_INT, 1, 8);
    bp = Open(d3, EP3_BULK, 1, 64);
    Probes[1].Pipe[0] = ip;
    CHECK(RdcuClXferSubmit(Make(0, ip, 8, 0)) == RDCUCL_OK, "an interrupt IN pending");
    Tick();
    CHECK(Cx[0].Calls == 0, "pending");
    MAnswerInt(4);
    Tick();
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_E_SHORT && Cx[0].Actual == 4, "answered short");
    CHECK(RdcuClXferSubmit(Make(1, ip, 8, 0)) == RDCUCL_OK, "another pending");
    closes = M.PipeCloses;
    dma = FhDmaLive;
    CHECK(RdcuClIfSelect(d3, 3, 0) == RDCUCL_OK && M.SetIfaces == 2, "back to alternate 0");
    CHECK(Cx[1].Calls == 1 && Cx[1].Status == RDCUCL_E_CANCELLED, "the pending one ended by the select's drain");
    CHECK(M.PipeCloses == closes + 2 && FhDmaLive == dma, "both pipes of the interface closed by the core");
    CHECK(RdcuClXferSubmit(Make(2, ip, 8, 0)) == RDCUCL_E_REFUSED && Cx[2].Calls == 0,
          "a closed pipe's handle takes no transfer");
    CHECK(RdcuClPipeCancel(ip) == RDCUCL_E_PARAM, "nor a cancel");
    CHECK(RdcuClPipeClose(ip) == RDCUCL_OK && RdcuClPipeClose(bp) == RDCUCL_OK && FhDmaLive == dma - 2 &&
          M.PipeCloses == closes + 2, "their close gives the adapter's memory back, nothing asked of the core");
    Probes[1].Pipe[0] = NULL;
    CHECK(RdcuClIfSelect(d3, 3, 9) == RDCUCL_E_PARAM, "an alternate the configuration lacks");
    Finish();
    CHECK(Probes[1].Detaches == 1, "both detached at the end");
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestReset(void)
{
    RDCUCL_PIPE *a;
    RDCUCL_PIPE *b;
    RDCUCL_PIPE *c;

    if (!Fresh("a port reset with two functions")) {
        return;
    }
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF3, NULL, &H3) == RDCUCL_OK, "a second function");
    a = Open(D0(), EP_IN, 1, 64);
    b = Open(D0(), EP_OUT, 1, 64);
    Probes[0].Pipe[0] = a;
    Probes[0].Pipe[2] = b;
    CHECK(RdcuClIfSelect(Probes[1].D, 3, 1) == RDCUCL_OK, "the second's alternate 1");
    c = Open(Probes[1].D, EP3_BULK, 1, 64);
    Probes[1].Pipe[0] = c;
    M.Hold = 1;
    CHECK(RdcuClXferSubmit(Make(0, b, 8, 0)) == RDCUCL_OK, "a transfer in flight");
    Probes[0].InBegin = 1;
    Probes[0].ReopenEp = EP_IN;
    Probes[0].CtlInRestore = 1;
    Probes[1].ReopenEp = EP3_INT;
    Probes[0].PeerDev = Probes[1].D;
    Seq = 0;
    CHECK(RdcuClChReset(H0, RDCUCL_RESET_PORT) == RDCUCL_OK, "the reset");
    CHECK(Probes[0].Begins == 1 && Probes[1].Begins == 1 && Probes[1].BeginAt < Probes[0].BeginAt,
          "Begin of each, the asker's last");
    CHECK(Probes[0].BeginClose == RDCUCL_OK, "its own close passes the gate in Begin");
    CHECK(Probes[0].BeginNested == RDCUCL_E_BUSY, "a reset asked from Begin refused");
    CHECK(Probes[0].BeginOpen == RDCUCL_E_BUSY, "an open in Begin refused");
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_E_CANCELLED, "the transfer in flight ended");
    CHECK(Probes[0].Restores == 1 && Probes[1].Restores == 1 && Probes[0].RestoreAt < Probes[1].RestoreAt,
          "Restore of each, in the order bound");
    CHECK(Probes[0].PeerSelect == RDCUCL_E_BUSY, "a select of another function, not in its entry, refused");
    CHECK(Probes[0].ReopenStatus == RDCUCL_OK && Probes[1].ReopenStatus == RDCUCL_E_PARAM,
          "a pipe opened in Restore; the second's alternate 1 is gone with the reset");
    CHECK(Probes[0].CtlStatus == RDCUCL_OK && Probes[0].CtlBytes == 18 && memcmp(Probes[0].CtlBuf, DevDesc, 18) == 0,
          "the control transfer in Restore, by the synchronous form");
    CHECK(Probes[0].Ends == 1 && Probes[1].Ends == 1 && Probes[0].EndResult == RDCUCL_OK &&
          Probes[0].EndAt < Probes[1].EndAt, "End of each, with the result");
    CHECK(M.SetConfigs == 1 && M.PortResets == 2, "the port reset and SET_CONFIGURATION");
    CHECK(Probes[1].D != NULL && a != NULL && c != NULL, "the pipes from before the reset retired");
    Probes[0].Pipe[0] = NULL;
    Probes[0].Pipe[2] = NULL;
    Probes[1].Pipe[0] = NULL;
    M.Hold = 0;
    CHECK(RdcuClXferSubmit(Make(2, Probes[0].Pipe[1], 8, 0)) == RDCUCL_OK, "the pipe Restore opened takes transfers");
    Tick();
    CHECK(Cx[2].Calls == 1 && Cx[2].Status == RDCUCL_OK, "and runs them");
    /* a restore that fails */
    Probes[0].InBegin = 0;
    Probes[0].ReopenEp = NULL;
    Probes[0].CtlInRestore = 0;
    Probes[0].PeerDev = NULL;
    Probes[1].ReopenEp = NULL;
    Probes[0].RestoreAnswer = RDCUCL_E_IO;
    CHECK(RdcuClChReset(H3, RDCUCL_RESET_PORT) == RDCUCL_E_IO, "a restore that fails fails the reset");
    CHECK(Probes[0].Restores == 2 && Probes[1].Restores == 1, "the restores after it not run");
    CHECK(Probes[0].Ends == 2 && Probes[1].Ends == 2 && Probes[1].EndResult == RDCUCL_E_IO, "End of each with the failure");
    Probes[0].Pipe[1] = NULL;
    Probes[0].RestoreAnswer = RDCUCL_OK;
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestResetGone(void)
{
    if (!Fresh("a port reset whose device does not come back")) {
        return;
    }
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF3, NULL, &H3) == RDCUCL_OK, "a second function");
    Probes[0].Pipe[0] = Open(D0(), EP_IN, 1, 64);
    M.ResetFail = 1;
    CHECK(RdcuClChReset(H0, RDCUCL_RESET_PORT) == RDCUCL_E_GONE, "RDCUCL_E_GONE");
    CHECK(Probes[0].Restores == 0 && Probes[0].Ends == 1 && Probes[0].EndResult == RDCUCL_E_GONE,
          "no restore, End told gone");
    CHECK(Absents == 1 && Host.AbsentTicket != 0, "the absence inside the call, a detach owed");
    CHECK(Detached[1] == 1 && Detached[0] == 0, "the peer detached at once, the asker's owed");
    CHECK(!RdcuClChAbsentDone(Host.AbsentTicket) && !Host.AbsentDoneAnswer, "the ticket not done, the core told so");
    CHECK(RdcuClChDev(H0) == RDCU_NULL, "the instance keeps no pointer to the device");
    M.ResetFail = 0;
    M.Change = 1;
    Work();
    CHECK(Hc->RootDev[1] != NULL && Hc->RootDev[1] != Dev, "the device found again in another slot: the old one's ticket pending");
    RdcuClChService(&ProbeClass);
    CHECK(Detached[0] == 1 && RdcuClChAbsentDone(Host.AbsentTicket), "the owed detach done by the service");
    RDev = NULL;
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

/* No Detach beside a reset of the device (record 0008, section 22;
   question 1030): a class's detach asked inside a reset owed until the
   reset has returned, every entry of the reset entered first; a function
   leaving refuses a reset, and one the host makes itself passes over it. */
static void TestDetachBesideReset(void)
{
    int resets;

    if (!Fresh("a class's detach asked inside a reset")) {
        return;
    }
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF3, NULL, &H3) == RDCUCL_OK, "a second function");
    Probes[0].DetachInBegin = 1;
    Seq = 0;
    CHECK(RdcuClChReset(H0, RDCUCL_RESET_PORT) == RDCUCL_OK, "the reset");
    CHECK(Detached[0] == 0 && Detached[1] == 0, "neither detached inside the reset");
    CHECK(Probes[1].Begins == 1 && Probes[1].Restores == 1 && Probes[1].Ends == 1,
          "the peer's every entry entered, its Begin before the ask");
    CHECK(Probes[0].Restores == 1 && Probes[0].Ends == 1, "and the asker's");
    RdcuClChService(&ProbeClass);
    CHECK(Detached[0] == 1 && Detached[1] == 1, "both detached by the next service");
    CHECK(Probes[1].EndAt != 0 && Probes[1].EndAt < Probes[1].DetachAt &&
          Probes[0].EndAt < Probes[0].DetachAt, "each Detach after its End");
    RdcuClChService(&ProbeClass);
    CHECK(Detached[0] == 1 && Detached[1] == 1, "once");
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();

    if (!Fresh("a lone function's detach asked inside its own reset")) {
        return;
    }
    Probes[0].DetachInBegin = 1;
    resets = M.PortResets;
    CHECK(RdcuClChReset(H0, RDCUCL_RESET_PORT) == RDCUCL_OK, "the reset");
    CHECK(Detached[0] == 0, "not detached inside the reset");
    CHECK(Probes[0].Begins == 1 && Probes[0].Restores == 1 && Probes[0].Ends == 1, "its every entry entered");
    CHECK(RdcuClChReset(H0, RDCUCL_RESET_PORT) == RDCUCL_E_BUSY, "a reset asked before the service refused, the mark kept");
    CHECK(M.PortResets == resets + 1, "no second port reset");
    CHECK(RdcuDevReset(RDev, RDCU_RESET_PORT) == RDCU_OK, "a reset the host makes itself");
    CHECK(Probes[0].Begins == 1 && Probes[0].Restores == 1 && Probes[0].Ends == 1, "passing over the marked function");
    CHECK(Detached[0] == 0, "still owed");
    RdcuClChService(&ProbeClass);
    CHECK(Detached[0] == 1, "detached by the next service");
    RdcuClChService(&ProbeClass);
    CHECK(Detached[0] == 1, "once");
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();

    if (!Fresh("a function leaving refuses a reset")) {
        return;
    }
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF3, NULL, &H3) == RDCUCL_OK, "a second function");
    CHECK(RdcuClAcDetachBegin(Probes[1].D) == RDCUCL_OK, "its detach about to be entered");
    resets = M.PortResets;
    CHECK(RdcuClChReset(H0, RDCUCL_RESET_PORT) == RDCUCL_E_BUSY, "a peer's reset refused");
    CHECK(Probes[0].Begins == 0 && Probes[1].Begins == 0 && M.PortResets == resets, "nothing of it run");
    CHECK(RdcuDevReset(RDev, RDCU_RESET_PORT) == RDCU_OK, "a reset the host makes itself");
    CHECK(Probes[0].Begins == 1 && Probes[0].Ends == 1, "the other function's entries entered");
    CHECK(Probes[1].Begins == 0 && Probes[1].Restores == 0 && Probes[1].Ends == 0, "the leaving one's passed over");
    CHECK(RdcuClAcDetachBegin(NULL) == RDCUCL_E_PARAM, "no function");
    Finish();
    CHECK(Detached[0] == 1 && Detached[1] == 1, "both detached at the stop");
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestCycle(void)
{
    int presents, closes;

    if (!Fresh("a cycle asked from Work")) {
        return;
    }
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF3, NULL, &H3) == RDCUCL_OK, "a second function");
    CHECK(RdcuClIfSelect(Probes[1].D, 3, 1) == RDCUCL_OK, "its alternate 1");
    Probes[1].Pipe[0] = Open(Probes[1].D, EP3_BULK, 1, 64);
    Probes[0].Pipe[0] = Open(D0(), EP_IN, 1, 64);
    M.Hold = 1;
    CHECK(RdcuClXferSubmit(Make(0, Probes[0].Pipe[0], 8, 0)) == RDCUCL_OK, "a transfer in flight");
    Probes[0].CycleInWork = 1;
    presents = Host.Presents;
    closes = M.PipeCloses;
    RdcuClChService(&ProbeClass);
    CHECK(Probes[0].Works == 1 && Probes[0].WorkReset == RDCUCL_OK, "the cycle from Work");
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_E_CANCELLED, "the transfer ended by its drain");
    CHECK(Absents == 1 && Detached[0] == 1 && Detached[1] == 1, "the absence inside it, the detach once Work returned");
    CHECK(M.PipeCloses == closes + 4,
          "each pipe closed once by the core: the two, the select's reservation and, at the drop, the default pipe");
    CHECK(Host.AbsentTicket != 0 && RdcuClChAbsentDone(Host.AbsentTicket), "a ticket, done once the service detached it");
    Host.AbsentDoneAnswer = RdcuClChAbsentDone(Host.AbsentTicket);
    M.Hold = 0;
    M.Change = 1;
    Work();
    CHECK(Host.Presents == presents + 1 && Hc->RootDev[1] == Dev, "the device found again and presented, in its slot");
    RDev = NULL;
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

/* No reset of a device begins above a drain or a submit of its functions
   (rdc-usb-function-drivers' record 0112, I1 (1); record 0002, section
   4.51): a reset asked from inside the core's cancel of RdcuClPipeReset,
   RdcuClPipeCancel, RdcuClPipeClose and RdcuClIfSelect, or inside the
   core's submit of RdcuClXferSubmit, is refused RDCUCL_E_BUSY with nothing
   done: no entry of either function, no port reset; the outer call ends
   as it would have, and a reset asked after it runs. */
static RDCUCL_STATUS BeneathAnswer;
static int BeneathAsks;

static void ResetBeneath(USB_PIPE *p)
{
    (void)p;
    BeneathAsks++;
    InBeneath = 1;
    BeneathAnswer = RdcuClDevReset(Probes[1].D, RDCUCL_RESET_PORT);
    InBeneath = 0;
}

static void ResetBeneathDone(void)
{
    ResetBeneath(NULL);
}

static int NoReset(int resets, const char *what)
{
    int ok = BeneathAsks == 1 && BeneathAnswer == RDCUCL_E_BUSY && M.PortResets == resets &&
             Probes[0].Begins == 0 && Probes[1].Begins == 0 && Probes[0].Ends == 0 && Probes[1].Ends == 0;

    CHECK(ok, what);
    BeneathAsks = 0;
    BeneathAnswer = RDCUCL_OK;
    return ok;
}

static void TestResetBeneath(void)
{
    RDCUCL_PIPE *in;
    RDCUCL_PIPE *out;
    RDCUCL_PIPE *ip;
    int resets, halts;

    if (!Fresh("no reset above a drain or a submit of the device")) {
        return;
    }
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF3, NULL, &H3) == RDCUCL_OK, "a second function");
    in = Open(D0(), EP_IN, 1, 64);
    out = Open(D0(), EP_OUT, 1, 64);
    resets = M.PortResets;
    halts = M.ClearHalts;
    M.Hold = 1;
    /* the pipe reset: its drain, with the HID core's Work parked there */
    CHECK(RdcuClXferSubmit(Make(0, in, 8, 0)) == RDCUCL_OK, "a transfer in flight");
    M.CancelHook = ResetBeneath;
    CHECK(RdcuClPipeReset(in) == RDCUCL_OK && M.ClearHalts == halts + 1, "the pipe reset ends, its clear-halt sent");
    NoReset(resets, "a reset asked inside the pipe reset's drain refused");
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_E_CANCELLED, "the drain's transfer ended once");
    /* the cancel and the close */
    CHECK(RdcuClXferSubmit(Make(1, in, 8, 0)) == RDCUCL_OK, "another in flight");
    M.CancelHook = ResetBeneath;
    CHECK(RdcuClPipeCancel(in) == RDCUCL_OK, "the cancel ends");
    NoReset(resets, "a reset asked inside the cancel's drain refused");
    CHECK(RdcuClXferSubmit(Make(2, out, 8, 0)) == RDCUCL_OK, "a transfer on the pipe to close");
    M.CancelHook = ResetBeneath;
    CHECK(RdcuClPipeClose(out) == RDCUCL_OK, "the close ends");
    NoReset(resets, "a reset asked inside the close's drain refused");
    CHECK(Cx[2].Calls == 1 && Cx[2].Status == RDCUCL_E_CANCELLED, "the close's transfer ended once");
    /* the select's drain of the peer's interface */
    CHECK(RdcuClIfSelect(Probes[1].D, 3, 1) == RDCUCL_OK, "the peer's alternate 1");
    ip = Open(Probes[1].D, EP3_INT, 1, 8);
    CHECK(RdcuClXferSubmit(Make(3, ip, 8, 0)) == RDCUCL_OK, "the peer's transfer in flight");
    M.CancelHook = ResetBeneath;
    CHECK(RdcuClIfSelect(Probes[1].D, 3, 0) == RDCUCL_OK, "the select ends");
    NoReset(resets, "a reset asked inside the select's drain refused");
    CHECK(Cx[3].Calls == 1 && Cx[3].Status == RDCUCL_E_CANCELLED, "the select's transfer ended once");
    CHECK(RdcuClPipeClose(ip) == RDCUCL_OK, "the select's closed pipe let go");
    /* the submit, a HID core's arm, from Work and from a completion */
    M.SubmitHook = ResetBeneath;
    CHECK(RdcuClXferSubmit(Make(4, in, 8, 0)) == RDCUCL_OK, "the submit accepted");
    NoReset(resets, "a reset asked inside the submit refused");
    M.Hold = 0;
    Tick();
    CHECK(Cx[4].Calls == 1 && Cx[4].Status == RDCUCL_OK, "and its transfer runs on the pipe it was given");
    Make(6, in, 8, 0);
    CHECK(RdcuClXferSubmit(Make(5, in, 8, 0)) == RDCUCL_OK, "a transfer whose completion arms again");
    Cx[5].Resubmit = 7;
    M.SubmitHook = ResetBeneath;
    Tick();
    CHECK(Cx[5].Calls == 1 && Cx[6].ResubmitAnswer == RDCUCL_OK, "the arm from the completion accepted");
    NoReset(resets, "a reset asked inside the completion's submit refused");
    Tick();
    CHECK(Cx[6].Calls == 1 && Cx[6].Status == RDCUCL_OK, "and runs");
    /* nothing left counted: the reset asked now runs */
    CHECK(RdcuClDevReset(Probes[1].D, RDCUCL_RESET_PORT) == RDCUCL_OK && M.PortResets == resets + 1 &&
          Probes[0].Begins == 1 && Probes[1].Begins == 1, "a reset asked after them runs");
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

/* The select's claims: the cancel word set inside the select's drain ends
   its wait before the transfer's callback, and the adapter ends the
   transfer itself once the core's select has returned (AdKill); a reset
   its callback asks is refused as one inside the drain. */
static void CancelWord(USB_PIPE *p)
{
    (void)p;
    Host.Cancel = RDCU_CANCEL_STOPPING;
}

static void TestResetBeneathClaims(void)
{
    RDCUCL_PIPE *ip;
    int resets;

    if (!Fresh("no reset from the select's claims")) {
        return;
    }
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF3, NULL, &H3) == RDCUCL_OK, "a second function");
    CHECK(RdcuClIfSelect(Probes[1].D, 3, 1) == RDCUCL_OK, "the peer's alternate 1");
    ip = Open(Probes[1].D, EP3_INT, 1, 8);
    resets = M.PortResets;
    M.Hold = 1;
    CHECK(RdcuClXferSubmit(Make(0, ip, 8, 0)) == RDCUCL_OK, "the peer's transfer in flight");
    Cx[0].ResetInDone = 1;
    M.CancelHook = CancelWord;
    (void)RdcuClIfSelect(Probes[1].D, 3, 0);
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_E_CANCELLED, "the transfer ended once by the select's claim");
    NoReset(resets, "a reset asked from the select's claim refused");
    Host.Cancel = RDCU_CANCEL_NONE;
    CHECK(RdcuClDevReset(Probes[1].D, RDCUCL_RESET_PORT) != RDCUCL_E_BUSY, "the count given back after the claims");
    M.Hold = 0;
    Finish();
    NoViolation();
}

static void TestAbsent(void)
{
    if (!Fresh("the absence")) {
        return;
    }
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF3, NULL, &H3) == RDCUCL_OK, "a second function");
    Probes[0].Pipe[0] = Open(D0(), EP_IN, 1, 64);
    M.Hold = 1;
    CHECK(RdcuClXferSubmit(Make(0, Probes[0].Pipe[0], 8, 0)) == RDCUCL_OK, "a transfer in flight");
    M.Plugged = 0;
    M.Change = 1;
    Work();
    CHECK(Absents == 1 && Host.AbsentTicket == 0, "the absence, nothing owed");
    CHECK(Detached[0] == 1 && Detached[1] == 1, "both detached inside it");
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_E_CANCELLED, "the transfer ended by the detach's close");
    M.Hold = 0;
    RDev = NULL;
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestIso(void)
{
    RDCUCL_DEV *d1 = NULL;
    RDCUCL_PIPE *ip = NULL;
    RDCUCL_PIPE_CAPS caps;
    RDCUCL_XFER *x;

    M.Iso = 1;
    if (!Fresh("isochronous transfers")) {
        M.Iso = 0;
        return;
    }
    M.Iso = 0;
    CHECK(RdcuClAcBind(&Host, RDev, IF1, NULL, 0, &d1) == RDCUCL_OK, "a function of interface 1");
    memset(&caps, 0, sizeof(caps));
    caps.Transfers = 2;
    caps.MaxLength = 256;
    CHECK(RdcuClPipeOpen(d1, EP_ISO, &caps, &ip) == RDCUCL_E_PARAM, "no MaxPackets refused");
    caps.MaxPackets = RDCUCL_AC_PACKETS_MAX + 1;
    CHECK(RdcuClPipeOpen(d1, EP_ISO, &caps, &ip) == RDCUCL_E_PARAM, "more packets than the adapter takes refused");
    caps.MaxPackets = 4;
    CHECK(RdcuClPipeOpen(d1, EP_ISO, &caps, &ip) == RDCUCL_OK, "opened");
    x = Make(0, ip, 256, RDCUCL_XF_ISO_ASAP);
    x->Packets = Cx[0].Pk;
    x->PacketCount = 4;
    Cx[0].Pk[0].Offset = 0;
    Cx[0].Pk[1].Offset = 64;
    Cx[0].Pk[2].Offset = 128;
    Cx[0].Pk[3].Offset = 192;
    Cx[0].Pk[0].Length = Cx[0].Pk[1].Length = Cx[0].Pk[2].Length = Cx[0].Pk[3].Length = 64;
    memset(Cx[0].Buf, 0, sizeof(Cx[0].Buf));
    x->StartFrame = 0x12345678UL;
    CHECK(RdcuClXferSubmit(x) == RDCUCL_OK, "four packets");
    Tick();
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_OK, "completed");
    CHECK(x->StartFrame == 0x12345678UL, "a core with no frame axis: StartFrame left as the class gave it");
    CHECK(Cx[0].Pk[2].Actual == 32 && Cx[0].Pk[2].Status == RDCUCL_OK && Cx[0].Buf[128] == 0x5A &&
          Cx[0].Buf[160] == 0, "each packet's result and data");
    x = Make(1, ip, 64, 0);
    x->Packets = Cx[1].Pk;
    x->PacketCount = 1;
    Cx[1].Pk[0].Length = 64;
    CHECK(RdcuClXferSubmit(x) == RDCUCL_E_NOT_SUPPLIED, "a stated start frame: not supplied by a core with no frame axis");
    x->Flags = RDCUCL_XF_ISO_ASAP;
    x->PacketCount = 5;
    CHECK(RdcuClXferSubmit(x) == RDCUCL_E_PARAM, "more packets than stated refused");
    {
        ULONG f = 1;
        CHECK(RdcuClAcSetCtl(&Host, (RDCU_CTL *)(void *)Hc) == RDCUCL_OK &&
              RdcuClBusFrame(d1, &f) == RDCUCL_E_NOT_SUPPLIED && f == 0,
              "the frame: not supplied, the controller given or the pipe open");
    }
    RdcuClAcUnbind(d1);
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

/* An isochronous transfer of n packets of 64 bytes (n at most 4); each
   packet's results set to what the layer below must overwrite */
static RDCUCL_XFER *MakeIso(int i, RDCUCL_PIPE *pipe, ULONG n, ULONG flags, ULONG start)
{
    RDCUCL_XFER *x = Make(i, pipe, 64 * n, flags);
    ULONG k;

    x->Packets = Cx[i].Pk;
    x->PacketCount = n;
    x->StartFrame = start;
    for (k = 0; k < n; k++) {
        Cx[i].Pk[k].Offset = 64 * k;
        Cx[i].Pk[k].Length = 64;
        Cx[i].Pk[k].Actual = 7;
        Cx[i].Pk[k].Status = RDCUCL_E_FAILED;
    }
    return x;
}

/* The twin's tick, as the host makes it: deferred context */
static void ChTick(void)
{
    int ctx = FhContext();

    FhSetContext(FH_CTX_DEFERRED);
    RdcuClChTick(&ProbeClass);
    FhSetContext(ctx);
}

/* Every packet of transfer i with this status and length */
static int IsoAll(int i, RDCUCL_STATUS st, ULONG actual)
{
    ULONG k;

    for (k = 0; k < Cx[i].X.PacketCount; k++) {
        if (Cx[i].Pk[k].Status != st || Cx[i].Pk[k].Actual != actual) {
            return 0;
        }
    }
    return 1;
}

static void TestIsoSlice(void)
{
    RDCUCL_DEV *d1 = NULL;
    RDCUCL_PIPE *ip = NULL;
    RDCUCL_PIPE_CAPS caps;
    RDCU_FRAME rf;
    ULONG f = 1, g = 1, now, opens, closes, limits;
    int ok, dma;

    M.Iso = 1;
    M.Axis = 1;
    ok = Fresh("the isochronous slice: the frame, a stated start, late packets, a refused start, the drains");
    M.Iso = 0;
    M.Axis = 0;
    if (!ok) {
        return;
    }
    M.Raw = 100;
    CHECK(RdcuClAcBind(&Host, RDev, IF1, NULL, 0, &d1) == RDCUCL_OK, "a function of interface 1");
    CHECK(RdcuClBusFrame(d1, &f) == RDCUCL_E_NOT_SUPPLIED && f == 0,
          "no controller given, no isochronous pipe open: no route for the frame");
    CHECK(RdcuClBusFrame(d1, NULL) == RDCUCL_E_PARAM, "no place for the frame");
    memset(&caps, 0, sizeof(caps));
    caps.Transfers = 3;
    caps.MaxLength = 256;
    caps.MaxPackets = 9;
    opens = (ULONG)M.PipeOpens;
    closes = (ULONG)M.PipeCloses;
    dma = FhDmaLive;
    limits = RdcuClAcPipeLimits();
    CHECK(RdcuClPipeOpen(d1, EP_ISO, &caps, &ip) == RDCUCL_E_PARAM && ip == NULL,
          "more packets than the core's MaxPackets (8) refused");
    CHECK(RdcuClAcPipeLimits() == limits + 1, "a refusal for the packets counted");
    CHECK((ULONG)M.PipeOpens == opens + 1 && (ULONG)M.PipeCloses == closes + 1 && FhDmaLive == dma,
          "the core's pipe closed again, every block given back");
    caps.MaxPackets = 4;
    CHECK(RdcuClPipeOpen(d1, EP_ISO, &caps, &ip) == RDCUCL_OK, "four packets: opened");
    /* the frame: from the open pipe's limits, then from the controller */
    CHECK(RdcuClBusFrame(d1, &f) == RDCUCL_OK, "the frame from the open pipe's limits");
    CHECK(RdcuCtlFrame((RDCU_CTL *)(void *)Hc, &rf) == RDCU_OK && rf.Frame == f && (f & 0x7FF) == 100,
          "the controller's frame axis, its low bits the counter's");
    CHECK(RdcuClBusFrame(D0(), &g) == RDCUCL_E_NOT_SUPPLIED && g == 0,
          "a function with no isochronous pipe: none until the host gives the controller");
    CHECK(RdcuClAcSetCtl(RDCU_NULL, (RDCU_CTL *)(void *)Hc) == RDCUCL_E_PARAM, "no host refused");
    CHECK(RdcuClAcSetCtl(&Host, (RDCU_CTL *)(void *)Hc) == RDCUCL_OK, "the host gives the controller");
    M.Raw += 5;
    CHECK(RdcuClBusFrame(D0(), &g) == RDCUCL_OK && g == f + 5, "RdcuCtlFrame's frame, five on");
    now = g;
    /* ASAP: the stream's start at the restart lead, then continued */
    CHECK(RdcuClXferSubmit(MakeIso(0, ip, 4, RDCUCL_XF_ISO_ASAP, RDCUCL_FRAME_UNKNOWN)) == RDCUCL_OK, "ASAP");
    Tick();
    CHECK(Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_OK && Cx[0].Actual == 128 && IsoAll(0, RDCUCL_OK, 32),
          "ran, each packet its own result, the sum the transfer's");
    CHECK(Cx[0].X.StartFrame == now + 8, "placed at the restart lead, 8 frames on, given back");
    CHECK(RdcuClXferSubmit(MakeIso(1, ip, 2, RDCUCL_XF_ISO_ASAP, RDCUCL_FRAME_UNKNOWN)) == RDCUCL_OK, "the next ASAP");
    Tick();
    CHECK(Cx[1].Calls == 1 && Cx[1].Status == RDCUCL_OK && Cx[1].X.StartFrame == now + 12,
          "continues the stream after the first's four frames");
    /* a stated start frame: RDCU_ISO_AT_FRAME, placed there */
    CHECK(RdcuClXferSubmit(MakeIso(2, ip, 4, 0, now + 40)) == RDCUCL_OK, "a stated start in the window");
    Tick();
    CHECK(Cx[2].Calls == 1 && Cx[2].Status == RDCUCL_OK && Cx[2].X.StartFrame == now + 40 && IsoAll(2, RDCUCL_OK, 32),
          "placed at its frame");
    /* the bus 100 frames on: a start a frame behind has its first three
       packets late (before now + Lead, 2) */
    M.Raw += 100;
    now += 100;
    CHECK(RdcuClXferSubmit(MakeIso(3, ip, 4, 0, now - 1)) == RDCUCL_OK && M.Late == 3, "begun a frame behind");
    Tick();
    CHECK(Cx[3].Calls == 1 && Cx[3].Status == RDCUCL_OK && Cx[3].Actual == 32 && Cx[3].X.StartFrame == now - 1,
          "the transfer ran");
    CHECK(Cx[3].Pk[0].Status == RDCUCL_E_IO && Cx[3].Pk[2].Status == RDCUCL_E_IO && Cx[3].Pk[2].Actual == 0 &&
          Cx[3].Pk[3].Status == RDCUCL_OK && Cx[3].Pk[3].Actual == 32,
          "the late packets lost intervals (RDCUCL_E_IO, nothing moved), the last sent");
    /* refused for the start frame: accepted, completed outside the submit */
    CHECK(RdcuClXferSubmit(MakeIso(4, ip, 4, 0, now + 901)) == RDCUCL_OK, "a start past the window accepted");
    CHECK(Cx[4].Calls == 0, "not completed inside the submit");
    CHECK(RdcuClXferSubmit(MakeIso(5, ip, 2, 0, now - 1025)) == RDCUCL_OK, "a start behind the window accepted");
    RdcuClXferCancel(&Cx[4].X);
    CHECK(RdcuClXferSubmit(MakeIso(6, ip, 1, RDCUCL_XF_ISO_ASAP, RDCUCL_FRAME_UNKNOWN)) == RDCUCL_OK,
          "an ASAP beside them, in the pipe's third slot");
    CHECK(RdcuClXferSubmit(MakeIso(7, ip, 1, RDCUCL_XF_ISO_ASAP, RDCUCL_FRAME_UNKNOWN)) == RDCUCL_E_BUSY,
          "a fourth refused: the refused ones hold their slots until completed");
    Tick();
    CHECK(Cx[6].Calls == 1 && Cx[6].Status == RDCUCL_OK, "the ASAP ran");
    CHECK(Cx[4].Calls == 0 && Cx[5].Calls == 0, "the refused ones not completed by the core's deferred run");
    ChTick();
    CHECK(Cx[4].Calls == 1 && Cx[4].Status == RDCUCL_E_BAD_FRAME && Cx[4].Actual == 0 && IsoAll(4, RDCUCL_E_BAD_FRAME, 0) &&
          Cx[4].Ctx == FH_CTX_DEFERRED, "completed by the twin's tick: RDCUCL_E_BAD_FRAME, every packet with it, deferred");
    CHECK(Cx[4].X.StartFrame == now + 901, "its StartFrame as given, the transfer never placed");
    CHECK(Cx[5].Calls == 1 && Cx[5].Status == RDCUCL_E_BAD_FRAME && Cx[4].Order < Cx[5].Order,
          "the second too, in the order refused; the cancel of the first changed nothing");
    ChTick();
    CHECK(Cx[4].Calls == 1 && Cx[5].Calls == 1, "once each");
    /* a completion that submits a start refused again: left for the next
       tick, so that the tick ends */
    (void)MakeIso(5, ip, 1, 0, now + 1500);
    CHECK(RdcuClXferSubmit(MakeIso(4, ip, 1, 0, now + 1400)) == RDCUCL_OK, "refused, its completion to submit another");
    Cx[4].Resubmit = 5 + 1;
    ChTick();
    CHECK(Cx[4].Calls == 1 && Cx[4].Status == RDCUCL_E_BAD_FRAME && Cx[5].ResubmitAnswer == RDCUCL_OK && Cx[5].Calls == 0,
          "the one submitted from its completion, refused too, not completed by the same tick");
    ChTick();
    CHECK(Cx[5].Calls == 1 && Cx[5].Status == RDCUCL_E_BAD_FRAME, "but by the next");
    /* the drains: a refused one completed by the pipe's cancel itself, and
       the transfers in the core ended as cancelled, every packet with them */
    CHECK(RdcuClXferSubmit(MakeIso(4, ip, 4, 0, now + 2000)) == RDCUCL_OK, "refused again");
    M.Hold = 1;
    CHECK(RdcuClXferSubmit(MakeIso(5, ip, 4, RDCUCL_XF_ISO_ASAP, RDCUCL_FRAME_UNKNOWN)) == RDCUCL_OK &&
          RdcuClXferSubmit(MakeIso(6, ip, 2, RDCUCL_XF_ISO_ASAP, RDCUCL_FRAME_UNKNOWN)) == RDCUCL_OK,
          "two in the core, held");
    CHECK(RdcuClPipeCancel(ip) == RDCUCL_OK, "the pipe's cancel");
    CHECK(Cx[4].Calls == 1 && Cx[4].Status == RDCUCL_E_BAD_FRAME && Cx[4].Ctx == FH_CTX_WORK,
          "the refused one completed inside the drain");
    CHECK(Cx[5].Calls == 1 && Cx[5].Status == RDCUCL_E_CANCELLED && Cx[5].Actual == 0 && IsoAll(5, RDCUCL_E_CANCELLED, 0) &&
          Cx[6].Calls == 1 && Cx[6].Status == RDCUCL_E_CANCELLED && IsoAll(6, RDCUCL_E_CANCELLED, 0),
          "the two in the core cancelled, every packet with them");
    M.Hold = 0;
    ChTick();
    CHECK(Cx[4].Calls == 1, "nothing left for the tick");
    CHECK(RdcuClXferSubmit(MakeIso(4, ip, 4, 0, now + 3000)) == RDCUCL_OK, "refused once more");
    dma = FhDmaLive;
    CHECK(RdcuClPipeClose(ip) == RDCUCL_OK && Cx[4].Calls == 1 && Cx[4].Status == RDCUCL_E_BAD_FRAME,
          "the close completes it before it returns");
    CHECK(FhDmaLive == dma - 3, "the pipe's slots given back");
    ChTick();
    CHECK(Cx[4].Calls == 1, "and the tick finds nothing");
    /* the frame refused by a reset's gate, and once the device left */
    Probes[0].FrameInRestore = 1;
    CHECK(RdcuClChReset(H0, RDCUCL_RESET_PORT) == RDCUCL_OK && Probes[0].Restores == 1 &&
          Probes[0].FrameAnswer == RDCUCL_E_BUSY, "asked inside Restore: RDCUCL_E_BUSY");
    Probes[0].FrameInRestore = 0;
    M.Plugged = 0;
    M.Change = 1;
    Work();
    CHECK(Absents == 1 && RdcuClBusFrame(d1, &f) == RDCUCL_E_GONE && f == 0, "the device gone: RDCUCL_E_GONE");
    RdcuClAcUnbind(d1);
    RDev = NULL;
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestStreams(void)
{
    RDCUCL_PIPE *in;
    ULONG n = 9, f = 9;
    RDCUCL_STREAMS st;

    if (!Fresh("streams: none")) {
        return;
    }
    in = Open(D0(), EP_IN, 1, 64);
    Probes[0].Pipe[0] = in;
    CHECK(RdcuClStreamsQuery(&in, 1, &n, &f) == RDCUCL_OK && n == 0 && f == 0, "the query answers 0");
    CHECK(RdcuClStreamsOpen(&in, 1, 4, 0, &st) == RDCUCL_E_NOT_SUPPLIED && st.Granted == 0, "the open not supplied");
    CHECK(RdcuClStreamsClose(&in, 1) == RDCUCL_E_PARAM, "a close of none");
    Finish();
    NoViolation();
}

static ULONG ConfigGetter(const char *name, ULONG dflt)
{
    if (strcmp(name, "RdcUsbTestOne") == 0) {
        return 8;
    }
    if (strcmp(name, "RdcUsbTestTwo") == 0) {
        return 1000;
    }
    return dflt;
}

static void TestTwin(void)
{
    ULONG v = 0;
    RDCUCL_TOKEN t;
    int wakes;

    if (!Fresh("the twin's services")) {
        return;
    }
    CHECK(RdcuClChInst(H0) == (RDCUCL_INST *)(void *)&Probes[0] && RdcuClChDev(H0) == RDev, "its accessors");
    CHECK(RdcuClChNext(&ProbeClass, NULL) == H0 && RdcuClChNext(&ProbeClass, H0) == NULL, "the class's instances");
    /* Attach's first Work */
    RdcuClChService(&ProbeClass);
    CHECK(Probes[0].Works == 1, "Work once after Attach");
    RdcuClChService(&ProbeClass);
    CHECK(Probes[0].Works == 1, "not again unasked");
    wakes = Host.Wakes;
    RdcuClWakeWork(H0);
    CHECK(Host.Wakes == wakes + 1, "the wake asks the controller's work sequence");
    RdcuClChService(&ProbeClass);
    CHECK(Probes[0].Works == 2, "Work on the wake");
    Probes[0].WorkAnswer = RDCUCL_WORK_PASS_DONE;
    Probes[0].WorkWhen = 30;
    RdcuClWakeWork(H0);
    RdcuClChService(&ProbeClass);
    CHECK(Probes[0].Works == 3, "Work on the wake, asking again in 30 ms");
    Probes[0].WorkAnswer = RDCUCL_WORK_IDLE;
    RdcuClChService(&ProbeClass);
    (void)RdcuSvcSleep(&Host, 29);
    RdcuClChService(&ProbeClass);
    CHECK(Probes[0].Works == 3, "not before its time");
    wakes = Host.Wakes;
    FhSetContext(FH_CTX_DEFERRED);
    RdcuClChTick(&ProbeClass);
    FhSetContext(FH_CTX_WORK);
    CHECK(Host.Wakes == wakes, "the tick wakes nothing before it");
    (void)RdcuSvcSleep(&Host, 1);
    FhSetContext(FH_CTX_DEFERRED);
    RdcuClChTick(&ProbeClass);
    FhSetContext(FH_CTX_WORK);
    CHECK(Host.Wakes == wakes + 1, "the tick wakes the work sequence at its time");
    RdcuClChService(&ProbeClass);
    CHECK(Probes[0].Works == 4, "Work at its time");
    RdcuClChService(&ProbeClass);
    CHECK(Probes[0].Works == 4, "once: an idle Work keeps no time");
    Probes[0].SleepInWork = 1;
    RdcuClWakeWork(H0);
    RdcuClChService(&ProbeClass);
    CHECK(Probes[0].Works == 5 && Probes[0].SleepAnswer == RDCUCL_WAIT_ELAPSED, "a sleep elapses");
    /* the event wait */
    Probes[0].WaitInWork = 1;
    RdcuClWakeWork(H0);
    RdcuClChService(&ProbeClass);
    CHECK(Probes[0].WaitAnswer == RDCUCL_WAIT_TIMED_OUT, "an event wait times out");
    RdcuClEventSet(H0, &Probes[0].Ev);
    Probes[0].WaitInWork = 1;
    RdcuClWakeWork(H0);
    RdcuClChService(&ProbeClass);
    CHECK(Probes[0].WaitAnswer == RDCUCL_WAIT_SIGNALLED, "set: signalled");
    Probes[0].WaitInWork = 1;
    RdcuClWakeWork(H0);
    RdcuClChService(&ProbeClass);
    CHECK(Probes[0].WaitAnswer == RDCUCL_WAIT_TIMED_OUT, "a synchronization event consumed");
    /* the timer and the tick */
    RdcuClTimerAt(H0, 10);
    FhSetContext(FH_CTX_DEFERRED);
    RdcuClChTick(&ProbeClass);
    CHECK(Probes[0].Deferreds == 0, "not before its time");
    FhSetContext(FH_CTX_WORK);
    (void)RdcuSvcSleep(&Host, 10);
    FhSetContext(FH_CTX_DEFERRED);
    RdcuClChTick(&ProbeClass);
    RdcuClChTick(&ProbeClass);
    CHECK(Probes[0].Deferreds == 1, "once, at its time");
    FhSetContext(FH_CTX_WORK);
    /* with the lock held, as a core asks them */
    t = RdcuClLock(H0);
    RdcuClTimerAt(H0, 0);
    RdcuClWakeWork(H0);
    RdcuClEventSet(H0, &Probes[0].Ev);
    RdcuClEventReset(H0, &Probes[0].Ev);
    CHECK(RdcuClLogLine("rdcuclcd: a line") == TRUE, "a log line with the lock held");
    (void)RdcuClClockMs();
    RdcuClStall(1);
    RdcuClUnlock(H0, t);
    CHECK(FhCtlHeld() == 0, "the lock given back");
    FhSetContext(FH_CTX_DEFERRED);
    RdcuClChTick(&ProbeClass);
    FhSetContext(FH_CTX_WORK);
    CHECK(Probes[0].Deferreds == 2, "the timer asked under the lock ran");
    /* the settings */
    CHECK(RdcuClConfigGet(H0, 0, &v) == RDCUCL_OK && v == 5, "a setting's default with no store");
    RdcuClChConfig(ConfigGetter);
    CHECK(RdcuClConfigGet(H0, 0, &v) == RDCUCL_OK && v == 8, "the value stored");
    CHECK(RdcuClConfigGet(H0, 1, &v) == RDCUCL_OK && v == 7, "outside its bounds: the default");
    CHECK(RdcuClConfigGet(H0, 2, &v) == RDCUCL_E_PARAM, "no such setting");
    RdcuClChConfig(NULL);
    /* the controller's cancel word ends the waits */
    Host.Cancel = RDCU_CANCEL_STOPPING;
    CHECK(RdcuClSleep(H0, 50) == RDCUCL_WAIT_CANCELLED, "the cancel word ends a sleep");
    CHECK(RdcuClEventWait(H0, &Probes[0].Ev, 50) == RDCUCL_WAIT_CANCELLED, "and an event wait");
    Host.Cancel = RDCU_CANCEL_NONE;
    /* memory */
    {
        ULONG da = 0;
        PVOID p = RdcuClDmaAlloc(H0, 100, 16, &da);
        CHECK(p != NULL && da != 0 && (da & 15) == 0, "memory a transfer may use");
        RdcuClDmaFree(H0, p, 100);
        CHECK(RdcuClDmaAlloc(H0, 100, 3, &da) == NULL && da == 0, "an alignment not a power of two refused");
        CHECK(RdcuClDmaAlloc(H0, 0x80000001UL, 16, &da) == NULL && da == 0, "a size past 2 GB refused");
        p = RdcuClMemAlloc(40);
        CHECK(p != NULL, "ordinary memory");
        RdcuClMemFree(p);
    }
    /* the detach cancels the waits, and no Deferred after it began */
    RdcuClTimerAt(H0, 0);
    Probes[0].CheckDetach = 1;
    Finish();
    CHECK(Probes[0].Detaches == 1 && Probes[0].Deferreds == 2 && Probes[0].DeferredsInDetach == 2,
          "detached; no Deferred inside it, a timer asked before and in it");
    CHECK(Probes[0].DetachWait == RDCUCL_WAIT_CANCELLED && Probes[0].DetachSleep == RDCUCL_WAIT_CANCELLED,
          "an event wait, its event set, and a sleep inside Detach cancelled");
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestAttachFails(void)
{
    RDCUCL_HOST *h = NULL;
    RDCUCL_CLASS bad = ProbeClass;

    if (!Fresh("an attach that fails leaves nothing")) {
        return;
    }
    AttachAnswer = RDCUCL_E_IO;
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF3, NULL, &h) == RDCUCL_E_IO && h == NULL, "the Attach's answer");
    AttachAnswer = RDCUCL_OK;
    bad.Version = 0;
    CHECK(RdcuClChAttach(&bad, 0, &Host, RDev, IF3, NULL, &h) == RDCUCL_E_PARAM, "another version refused");
    bad = ProbeClass;
    bad.ResetEnd = NULL;
    CHECK(RdcuClChAttach(&bad, 0, &Host, RDev, IF3, NULL, &h) == RDCUCL_E_PARAM, "a Restore without an End refused");
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF3, NULL, &h) == RDCUCL_OK, "the interface free again");
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

/* Issue 0007: an allocation that fails refuses that one step and nothing else. */
static void TestControlGrow(void)
{
    static UCHAR big[5000];
    static const UCHAR cfg[8] = { 0x80, 6, 0, 2, 0, 0, 0x88, 0x13 };    /* GET_DESCRIPTOR, 5000 bytes */
    ULONG got = 0;
    int live;

    if (!Fresh("a larger control buffer refused, the smaller one kept")) {
        return;
    }
    CHECK(RdcuClDevControl(D0(), GetDev, big, 18, 1000, &got) == RDCUCL_OK && got == 18, "a small request");
    live = FhDmaLive;
    FhDmaFailAt = 1;
    CHECK(RdcuClDevControl(D0(), cfg, big, sizeof(big), 1000, &got) == RDCUCL_E_NOMEM, "the larger one refused");
    FhDmaFailAt = 0;
    CHECK(FhDmaLive == live, "the buffer it had is kept");
    FhDmaFailAt = 1;
    CHECK(RdcuClDevControl(D0(), GetDev, big, 18, 1000, &got) == RDCUCL_OK && got == 18,
          "a small request after it takes no memory");
    FhDmaFailAt = 0;
    CHECK(RdcuClDevControl(D0(), cfg, big, sizeof(big), 1000, &got) == RDCUCL_OK && got == 135,
          "the larger one once memory is back");
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

/* A function's life, every step allowed to fail for want of memory; 1 where all passed */
static int Life(void)
{
    static UCHAR big[5000];
    static const UCHAR cfg[8] = { 0x80, 6, 0, 2, 0, 0, 0x88, 0x13 };
    RDCUCL_HOST *h = NULL;
    RDCUCL_PIPE *in = NULL, *out = NULL;
    RDCUCL_PIPE_CAPS caps;
    ULONG got = 0;
    int probe = ProbeCount;
    int ok = 0;

    if (RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF0, NULL, &h) != RDCUCL_OK) {
        return 0;
    }
    memset(&caps, 0, sizeof(caps));
    caps.Transfers = 2;
    caps.MaxLength = 256;
    if (RdcuClPipeOpen(Probes[probe].D, EP_IN, &caps, &in) == RDCUCL_OK &&
        RdcuClPipeOpen(Probes[probe].D, EP_OUT, &caps, &out) == RDCUCL_OK &&
        RdcuClDevControl(Probes[probe].D, GetDev, big, 18, 1000, &got) == RDCUCL_OK &&
        RdcuClDevControl(Probes[probe].D, cfg, big, sizeof(big), 1000, &got) == RDCUCL_OK &&
        RdcuClXferSubmit(Make(0, in, 100, 0)) == RDCUCL_OK) {
        Tick();
        ok = Cx[0].Calls == 1 && Cx[0].Status == RDCUCL_OK;
    }
    Probes[probe].Pipe[0] = in;         /* the probe's detach closes them */
    Probes[probe].Pipe[1] = out;
    RdcuClChDetach(&ProbeClass, RDev);
    return ok;
}

/* The life once for each allocation in it, that one failing: nothing is left
   behind, and the next life passes (the device plugged in again) */
static void TestAllocSweep(void)
{
    int kind, n;

    for (kind = 0; kind < 2; kind++) {
        for (n = 1; n <= 64; n++) {
            int mem, dma, left, ok;

            if (!Fresh(kind ? "a DMA allocation fails" : "a heap allocation fails")) {
                return;
            }
            RdcuClChDetach(&ProbeClass, RDev);
            mem = FhMemLive;
            dma = FhDmaLive;
            ProbeCount = 0;
            if (kind) {
                FhDmaFailAt = n;
            } else {
                FhMemFailAt = n;
            }
            ok = Life();
            left = kind ? FhDmaFailAt : FhMemFailAt;
            FhDmaFailAt = FhMemFailAt = 0;
            if (left != 0) {
                CHECK(ok, "a life with nothing failed passes");
                Finish();
                break;          /* the life has fewer allocations than n */
            }
            ok = Life();
            CHECK(ok, "the next life passes");
            /* the core keeps what its pipes and requests took for the next */
            mem = FhMemLive;
            dma = FhDmaLive;
            CHECK(Life(), "and the one after");
            CHECK(FhMemLive == mem && FhDmaLive == dma, "nothing more is held after a life");
            Finish();
            CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
            NoViolation();
        }
        CHECK(n > 1 && n <= 64, "the sweep reached the end of the life's allocations");
    }
}

#ifdef _WIN32
/* a broken copy that faults ends with its exit code, not a dialog */
__declspec(dllimport) unsigned int __stdcall SetErrorMode(unsigned int mode);
#endif

static void TestAttachGone(void)
{
    RDCUCL_HOST *h = NULL;

    if (!Fresh("an absence inside Attach")) {
        return;
    }
    AttachCycle = 1;
    CHECK(RdcuClChAttach(&ProbeClass, 0, &Host, RDev, IF3, NULL, &h) == RDCUCL_E_GONE && h == NULL,
          "the attach answers gone");
    CHECK(AttachCycleAnswer == RDCUCL_OK, "the cycle asked inside Attach");
    CHECK(Probes[1].Detaches == 1 && Probes[1].Works == 0 && Probes[1].Deferreds == 0,
          "its instance detached once Attach returned, no Work or Deferred entered");
    CHECK(Detached[0] == 1, "the other function detached inside the absence");
    CHECK(Host.AbsentTicket != 0 && RdcuClChAbsentDone(Host.AbsentTicket), "the ticket done");
    RdcuClChService(&ProbeClass);
    CHECK(Probes[1].Works == 0 && RdcuClChNext(&ProbeClass, NULL) == NULL, "nothing left bound");
    RDev = NULL;
    Finish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

int main(void)
{
#ifdef _WIN32
    (void)SetErrorMode(0x0001 | 0x0002);
#endif
    TestBind();
    TestBulk();
    TestBulkInHold();
    TestParts();
    TestFailedIn();
    TestQueue();
    TestQueueBehind();
    TestCancelOne();
    TestDrains();
    TestControl();
    TestHidReport();
    TestHidReportRefused();
    TestSelect();
    TestReset();
    TestResetGone();
    TestCycle();
    TestDetachBesideReset();
    TestResetBeneath();
    TestResetBeneathClaims();
    TestAbsent();
    TestIso();
    TestIsoSlice();
    TestStreams();
    TestTwin();
    TestAttachFails();
    TestAttachGone();
    TestControlGrow();
    TestAllocSweep();
    if (Fails != 0) {
        printf("rdcuclcd: %d of %d checks FAILED\n", Fails, Checks);
        return 1;
    }
    printf("rdcuclcd: all %d checks passed\n", Checks);
    return 0;
}
