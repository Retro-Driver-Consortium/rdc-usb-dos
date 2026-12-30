/*
 * rdcuclgd.c - the host test of the glues' contract forms (design record
 * 0008, section 19): the class binding (src/adapt/rdcuclcb.c), the HID
 * glue (src/basic/hid/rdcuhdsg.c) and the storage glue
 * (src/basic/storage/rdcumssg.c) with the slot layer (rdcumssl.c) and its
 * services (rdcumssv.c), built with RDCU_ON_CONTRACT over the seam host's
 * twin and the adapter's contract form, on rdc-usb-core's real contract
 * build and its fake host (tests/host/rdcuclgm.c's model controllers). The
 * HID core and the storage unit core are this test's probes, with their
 * class tables' names (RdcuHidClass, RdcuMsClass) and the calls the glues
 * and the slot layer make of them; the slot layer is the real one. This
 * unit includes no header of the interim seam. A host test's code: it uses
 * the C library.
 *
 * The cases: the presentation (the alternate not offered, the limit of a
 * device's HID instances, one storage instance a device, a vendor's
 * interface no row takes), what every instance is given at its attach and
 * after, the counts and the function bits, Work and the tick through the
 * binding; the absence (the glue's table let go before any detach, the
 * slot's leaving told); the limits of the table and of the touchpads
 * across five controllers, a place freed and taken again, an attach a
 * core refuses; the repeat; a cycle asked from Work and from Attach (the
 * walk ended); the device reset through each glue; the detach a host asks;
 * a device no row takes; the slot layer's queue through the host's hooks
 * and the setting through the twin; the slot layer's services; the rows'
 * registration. The fake host's context and lock checks stay on in every
 * case (NoViolation).
 *
 * Built with RDCU_ON_CONTRACT (scripts/test-ctglue.ps1).
 *
 * Copyright (c) 2026 Retro Driver Consortium.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuclgm.h"
#include "rdcuhdsg.h"
#include "rdcumssc.h"
#include "rdcumssg.h"
#include "rdcuuasx.h"
#include "rdcuclut.h"

static int Fails;
static int Checks;
static const char *Case = "";

#define CHECK(cond, what) \
    do { Checks++; if (!(cond)) { printf("FAIL %s: %s (line %d)\n", Case, what, __LINE__); Fails++; } } while (0)

/* ---- The probe cores ------------------------------------------------- */

#define PR_MAX      40
#define PR_HID      1
#define PR_MSC      2

struct _RDCUMS_UNIT {
    struct RdcuClInst  *Inst;
    ULONG               Identity;
    UCHAR               Type;           /* its peripheral type, 0 for a disk */
};

struct RdcuClInst {
    int                 Kind;           /* PR_* */
    RDCUCL_HOST        *H;
    RDCUCL_DEV         *D;
    ULONG               Iface;
    int                 Ctl;            /* the controller of its device */
    RDCUHID_INFO        Info;
    ULONG               Leds;
    int                 LedSets;
    int                 LedSetsInDetach;
    int                 InDetach;
    ULONG               Delay, Rate;
    int                 Works, Detaches, Deferreds;
    int                 Begins, Restores, Ends;
    RDCUCL_STATUS       EndResult;
    int                 CycleInWork;
    RDCUCL_STATUS       WorkReset;
    struct _RDCUMS_UNIT Unit;
};

static struct RdcuClInst Pr[PR_MAX];
static int PrCount;
static int HidAttaches, MscAttaches;
static int HidDetaches, MscDetaches;
static int AttachSeen[16];              /* HID Attach calls by interface */
static ULONG KindOf[16];                /* the HID probe's kind for each interface */
static ULONG ButtonsOf[16];
static ULONG FlagsOf[16];
static RDCUCL_STATUS HidAnswerOf[16];   /* not RDCUCL_OK: the HID probe refuses it */
static int HidCycleOnAttach;            /* the next HID Attach asks a cycle */
static RDCUCL_STATUS AttachCycleAnswer;
static ULONG TestLeds;                  /* what the test last gave HidSetLeds */
static ULONG MscType;                   /* the type the next storage unit is made with */
static ULONG MscId;                     /* its identity when set, else the controller's */

static struct RdcuClInst *NewProbe(int kind, RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifnum)
{
    struct RdcuClInst *p = &Pr[PrCount++];

    memset(p, 0, sizeof(*p));
    p->Kind = kind;
    p->H = host;
    p->D = dev;
    p->Iface = ifnum;
    p->Ctl = GmIndex(RdcuClChDev(host));
    return p;
}

static RDCUCL_STATUS HAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifnum, RDCUCL_INST **inst)
{
    struct RdcuClInst *p;
    ULONG k = ifnum < 16 ? ifnum : 15;

    AttachSeen[k]++;
    if (HidAnswerOf[k] != RDCUCL_OK) {
        return HidAnswerOf[k];
    }
    p = NewProbe(PR_HID, host, dev, ifnum);
    HidAttaches++;
    p->Info.Kind = KindOf[k];
    p->Info.Buttons = ButtonsOf[k];
    p->Info.Flags = FlagsOf[k];
    if (p->Info.Kind == RDCUHID_TOUCHPAD && !RdcuHidPadAllowed(host)) {
        p->Info.Kind = RDCUHID_POINTER;     /* as the core reads a touchpad past the host's limit */
    }
    if (HidCycleOnAttach) {
        HidCycleOnAttach = 0;
        AttachCycleAnswer = RdcuClDevReset(dev, RDCUCL_RESET_CYCLE);
    }
    *inst = p;
    return RDCUCL_OK;
}

/* A global call made inside the detach reaches every instance listed: it
   must not reach the one being detached */
static void HDetach(RDCUCL_INST *inst)
{
    inst->InDetach = 1;
    HidSetLeds(TestLeds);
    inst->InDetach = 0;
    inst->Detaches++;
    HidDetaches++;
}

static ULONG PWork(RDCUCL_INST *inst, ULONG *not_before)
{
    (void)not_before;
    inst->Works++;
    if (inst->CycleInWork) {
        inst->CycleInWork = 0;
        inst->WorkReset = RdcuClDevReset(inst->D, RDCUCL_RESET_CYCLE);
    }
    return RDCUCL_WORK_IDLE;
}

static void PDeferred(RDCUCL_INST *inst)
{
    inst->Deferreds++;
}

static void PBegin(RDCUCL_INST *inst)
{
    inst->Begins++;
}

static RDCUCL_STATUS PRestore(RDCUCL_INST *inst)
{
    inst->Restores++;
    return RDCUCL_OK;
}

static void PEnd(RDCUCL_INST *inst, RDCUCL_STATUS result)
{
    inst->Ends++;
    inst->EndResult = result;
}

const RDCUCL_CLASS RdcuHidClass = {
    RDCUCL_CONTRACT_VERSION, "hid probe", NULL, 0, NULL, 0,
    HAttach, HDetach, PWork, PDeferred, PBegin, PRestore, PEnd, NULL, NULL
};

void RdcuHidInfo(RDCUCL_INST *Inst, RDCUHID_INFO *Out)
{
    *Out = Inst->Info;
}

void RdcuHidSetLeds(RDCUCL_INST *Inst, ULONG Indicators)
{
    Inst->Leds = Indicators;
    Inst->LedSets++;
    if (Inst->InDetach) {
        Inst->LedSetsInDetach++;
    }
}

void RdcuHidSetTypematic(RDCUCL_INST *Inst, ULONG DelayMs, ULONG RateCps)
{
    Inst->Delay = DelayMs;
    Inst->Rate = RateCps;
}

static RDCUCL_STATUS MAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifnum, RDCUCL_INST **inst)
{
    struct RdcuClInst *p = NewProbe(PR_MSC, host, dev, ifnum);

    MscAttaches++;
    p->Unit.Inst = p;
    p->Unit.Type = (UCHAR)MscType;
    p->Unit.Identity = MscId != 0 ? MscId : (0x1000UL + (ULONG)p->Ctl);
    RdcuMsUnitArrived(host, &p->Unit);
    *inst = p;
    return RDCUCL_OK;
}

static void MDetach(RDCUCL_INST *inst)
{
    RdcuMsUnitLeft(inst->H, &inst->Unit);
    inst->Detaches++;
    MscDetaches++;
}

const RDCUCL_CLASS RdcuMsClass = {
    RDCUCL_CONTRACT_VERSION, "storage probe", NULL, 0, NULL, 0,
    MAttach, MDetach, PWork, PDeferred, PBegin, PRestore, PEnd, NULL, NULL
};

/* This fixture substitutes the unit class. The DOS contract link model
   exercises the real RdcuMsAttachUsbOver and slot layer together. */
int rdcu_uas_pool_room(int streams) { (void)streams; return 1; }
int rdcu_uas_hold_bot(RDCU_DEV *dev, int bot) { (void)dev; (void)bot; return 0; }
int rdcu_uas_bios_may_be(ULONG lo, ULONG hi) { (void)lo; (void)hi; return 1; }

/* Presentations in this glue model run inline. The contract-link model
   exercises DOS work-stack parks and departure while parked. */
RDCU_U32 rdcu_lock_depth;
int rdcu_on_work_stack(void) { return 0; }
int rdcu_budget_spent(void) { return 0; }
void rdcu_park(RDCU_U32 not_before, void *ev) { (void)not_before; (void)ev; }
void rdcu_uas_copy(void *Dst, const void *Src, ULONG Bytes) { memcpy(Dst, Src, Bytes); }

BOOLEAN RdcuMsHasStandingUnit(const RDCUMS_INST *inst)
{
    return inst->Unit.Inst == inst;
}

RDCUCL_STATUS RdcuMsAttachUsbOver(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifn,
                                const UCHAR *descriptor, const RDCUMS_XPORT *transport,
                                RDCUMS_INST **inst)
{
    (void)host;
    (void)dev;
    (void)ifn;
    (void)descriptor;
    (void)transport;
    *inst = NULL;
    return RDCUCL_E_NOT_SUPPLIED;
}

void RdcuMsTargetChanged(RDCUMS_UNIT *Unit)
{
    (void)Unit;
}

void RdcuMsUnitInfo(RDCUMS_UNIT *Unit, RDCUMS_UNIT_INFO *Out)
{
    memset(Out, 0, sizeof(*Out));
    Out->Inst = Unit->Inst;
    Out->Host = Unit->Inst->H;
    Out->Type = Unit->Type;
    Out->Removable = 0x80;
    Out->Protocol = 0x50;
    Out->BlockSize = 512;
    Out->MediumGen = 1;
    Out->MaxXfer = 65536;
    Out->Identity = Unit->Identity;
    memcpy(Out->Inquiry, "\0\x80\x02\x02\x1f\0\0\0PROBE   STORAGE UNIT    0001", 36);
    Out->Inquiry[0] = Unit->Type;
}

static int Executes;

void RdcuMsExecute(RDCUMS_INST *Inst, RDCUMS_REQ *Req)
{
    (void)Inst;
    Executes++;
    Req->Status = RDCUMS_S_NO_DEVICE;
    Req->Transferred = 0;
}

RDCUCL_STATUS RdcuMsFlush(RDCUMS_UNIT *Unit)
{
    (void)Unit;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuMsRemovalFlush(RDCUMS_UNIT *Unit)
{
    (void)Unit;
    return RDCUCL_OK;
}

void RdcuMsIdleFlush(RDCUMS_UNIT *Unit, ULONG Ms)
{
    (void)Unit;
    (void)Ms;
}

/* a loss the unit core knows of: none in this model */
UCHAR RdcuMsTakeLost(RDCUMS_UNIT *Unit, BOOLEAN Leaving)
{
    (void)Unit;
    (void)Leaving;
    return 0;
}

RDCUCL_STATUS RdcuMsPrepare(RDCUMS_UNIT *Unit)
{
    (void)Unit;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuMsRemove(RDCUMS_UNIT *Unit)
{
    (void)Unit;
    return RDCUCL_OK;
}

void RdcuMsSetPoll(RDCUMS_UNIT *Unit, ULONG Ms, ULONG Flags)
{
    (void)Unit;
    (void)Ms;
    (void)Flags;
}

void RdcuMsSetAttention(RDCUMS_UNIT *Unit)
{
    (void)Unit;
}

void RdcuMsKeepSense(RDCUMS_UNIT *Unit, const UCHAR *Sense)
{
    (void)Unit;
    (void)Sense;
}

void RdcuMsUnitWork(RDCUMS_UNIT *Unit)
{
    (void)Unit;
}

/* ---- The host's ------------------------------------------------------ */

static int KbdEvents, MouseEvents;
static int MediaChanges[8];
static int SlLocks, SlUnlocks, SlWakes, SlHeld;

void OsKbdInput(const USB_KEY_EVENT *Events, ULONG Count)
{
    (void)Events;
    KbdEvents += (int)Count;
}

void OsMouseInput(const USB_MOUSE_EVENT *Event)
{
    (void)Event;
    MouseEvents++;
}

void OsScsiMediaChange(int Slot)
{
    if (Slot >= 0 && Slot < 8) {
        MediaChanges[Slot]++;
    }
}

/* The slot layer's hooks, the host's on the contract */
void *RdcuMsSlLock(void)
{
    SlLocks++;
    SlHeld++;
    return (void *)&SlHeld;
}

void RdcuMsSlUnlock(void *Token)
{
    if (Token == (void *)&SlHeld) {
        SlHeld--;
    }
    SlUnlocks++;
}

void RdcuMsSlWake(void)
{
    SlWakes++;
}

/* The host's number of a unit's device: its controller's index here */
UCHAR RdcuMsSlDevice(RDCUCL_HOST *Host)
{
    int i = Host != NULL ? GmIndex(RdcuClChDev(Host)) : -1;

    return (UCHAR)(i >= 0 ? i : 0xFF);
}

/* The test's own row: every interface of class FEh, counted, never taken */
static int FeOffers;

static RDCUCL_STATUS FeAttach(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface, const UCHAR *end)
{
    (void)host;
    (void)dev;
    (void)iface;
    (void)end;
    FeOffers++;
    return RDCUCL_E_NOT_SUPPLIED;
}

static const RDCUCL_CB_ROW FeRow = { "fe", 0xFE, RDCUCL_CB_ANY, FeAttach, NULL, NULL, NULL, NULL };

/* A second row of class 03h after the HID glue's, counting what the HID
   glue left it, never taking it: once the device leaves inside an Attach
   no row is offered the interface (question 903) */
static int HidLeftOffers;

static RDCUCL_STATUS HidLeftAttach(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface, const UCHAR *end)
{
    (void)host;
    (void)dev;
    (void)iface;
    (void)end;
    HidLeftOffers++;
    return RDCUCL_E_NOT_SUPPLIED;
}

static const RDCUCL_CB_ROW HidLeftRow = { "hid left", 0x03, RDCUCL_CB_ANY, HidLeftAttach, NULL, NULL, NULL, NULL };

/* The host's upcalls given to the binding and the adapter, as rdcuclcb.h
   and rdcuclch.h ask of a host */
static int Absents;
static RDCU_STATUS EndStatus;

static void DevHook(RDCU_HOST *h, RDCU_DEV *dev, int step)
{
    switch (step) {
    case FH_DEV_BEGIN:
        RdcuClAcResetBegin(dev);
        break;
    case FH_DEV_RESTORE:
        h->RestoreAnswer = RdcuClAcResetRestore(dev);
        EndStatus = h->RestoreAnswer;
        break;
    case FH_DEV_END:
        RdcuClAcResetEnd(dev, EndStatus);
        break;
    case FH_DEV_ABSENT:
        Absents++;
        h->AbsentTicket = RdcuClCbAbsent(h, dev);
        h->AbsentDoneAnswer = RdcuClCbAbsentDone(h, h->AbsentTicket);
        break;
    default:
        break;
    }
}

static void NoViolation(void)
{
    int svc = 0, why = 0;

    if (FhViolationAt(0, &svc, &why)) {
        printf("     %s: %s\n", FhServiceName(svc), FhWhyName(why));
    }
    CHECK(FhViolations() == 0, "no call the contract forbids");
}

static ULONG ConfigAnswer;
static int ConfigOn;

static ULONG ConfigGetter(const char *name, ULONG dflt)
{
    if (ConfigOn && (strcmp(name, "RdcUsbStorageMaxDisks") == 0 || strcmp(name, "RdcUsbHidReportWheel") == 0)) {
        return ConfigAnswer;
    }
    return dflt;
}

/* A fresh fake and n controllers with the configurations given, each
   device presented to the binding as the host's RdcuSvcDevPresent would */
static int Fresh(const char *name, int n, const int *cfg)
{
    int i, got;

    Case = name;
    memset(Pr, 0, sizeof(Pr));
    PrCount = 0;
    HidAttaches = MscAttaches = HidDetaches = MscDetaches = 0;
    memset(AttachSeen, 0, sizeof(AttachSeen));
    memset(HidAnswerOf, 0, sizeof(HidAnswerOf));
    memset(MediaChanges, 0, sizeof(MediaChanges));
    memset(ButtonsOf, 0, sizeof(ButtonsOf));
    memset(FlagsOf, 0, sizeof(FlagsOf));
    KindOf[0] = RDCUHID_KEYBOARD;
    KindOf[1] = RDCUHID_POINTER;
    KindOf[2] = RDCUHID_POINTER;
    FlagsOf[2] = RDCUHID_F_ABSOLUTE;
    KindOf[3] = RDCUHID_TOUCHPAD;
    KindOf[4] = RDCUHID_POINTER;
    KindOf[7] = RDCUHID_KEYBOARD;
    ButtonsOf[1] = 5;
    FlagsOf[1] = RDCUHID_F_WHEEL;
    HidCycleOnAttach = 0;
    FeOffers = 0;
    HidLeftOffers = 0;
    Absents = 0;
    KbdEvents = MouseEvents = 0;
    SlLocks = SlUnlocks = SlWakes = SlHeld = 0;
    Executes = 0;
    EndStatus = RDCU_OK;
    ConfigOn = 0;
    RdcuClChConfig(ConfigGetter);
    got = GmStart(n, cfg, DevHook);
    CHECK(got == n, "the controllers started, each device enumerated");
    if (got != n) {
        GmFinish();
        return 0;
    }
    for (i = 0; i < n; i++) {
        CHECK(RdcuClCbPresent(&GmHost[i], GmDev(i)) == RDCU_OK, "the device presented");
    }
    return 1;
}

static void Service(void)
{
    int ctx = FhContext();

    FhSetContext(FH_CTX_WORK);
    RdcuClCbService();
    FhSetContext(ctx);
}

static void Tick(void)
{
    int ctx = FhContext();

    FhSetContext(FH_CTX_DEFERRED);
    RdcuClCbTick();
    FhSetContext(ctx);
}

static int Live(int kind)
{
    int i, n = 0;

    for (i = 0; i < PrCount; i++) {
        if (Pr[i].Kind == kind && Pr[i].Detaches == 0) {
            n++;
        }
    }
    return n;
}

static const int One[1] = { GM_CFG_FULL };

/* ---- Cases ------------------------------------------------------------- */

static void TestPresent(void)
{
    RDCU_DEV *dev;
    int i;

    if (!Fresh("the presentation and the absence", 1, One)) {
        return;
    }
    dev = GmDev(0);
    CHECK(AttachSeen[7] == 0, "an alternate setting other than 0 not offered");
    CHECK(AttachSeen[0] == 1 && AttachSeen[1] == 1 && AttachSeen[2] == 1 && AttachSeen[3] == 1,
          "HID interfaces 0 to 3 offered and bound");
    CHECK(AttachSeen[4] == 0 && HidAttaches == 4, "the fifth refused before the core: four a device");
    CHECK(MscAttaches == 1 && Pr[4].Iface == 5, "one storage instance, interface 5; interface 6 refused");
    CHECK(FeOffers == 1, "interface 9 offered to the row of its class");
    CHECK(HidFunction(dev) == (HIDSG_F_KEYBOARD | HIDSG_F_MOUSE | HIDSG_F_TABLET),
          "the device's HID function bits, the seam's values");
    CHECK(MscBound(dev) && HidFunction(RDCU_NULL) == 0 && !MscBound(RDCU_NULL), "the storage bit; none for no device");
    CHECK(HidKeyboardCount() == 1 && HidMouseCount() == 3, "one keyboard, three pointers (one a touchpad)");
    CHECK(HidMouseButtons() == 5 && HidMouseHasWheel(), "the most buttons, a wheel");
    for (i = 0; i < 4; i++) {
        CHECK(Pr[i].LedSets == 1 && Pr[i].Leds == TestLeds && Pr[i].Delay == 500 && Pr[i].Rate == 30,
              "each instance given the lock state and the typematic setting at its attach");
    }
    CHECK(Pr[4].Unit.Identity == 0x1000UL, "the storage unit");
    CHECK(strcmp(FhLogLast, "msc 0 lun 0: slot 0, type 0, 'PROBE    STORAGE UNIT    '") == 0,
          "its arrival finished after the core's attach (RdcuMsSlAttachEnd), the host's number in the line");
    TestLeds = ULED_CAPS | ULED_NUM;
    HidSetLeds(TestLeds);
    HidSetTypematic(250, 20);
    for (i = 0; i < 4; i++) {
        CHECK(Pr[i].Leds == TestLeds && Pr[i].Delay == 250 && Pr[i].Rate == 20, "the global calls reach each");
    }
    HidSetTypematic(50, 60);
    CHECK(Pr[0].Delay == 50 && Pr[0].Rate == 60, "out of bounds: given as asked, as in the seam form");
    Service();
    CHECK(Pr[0].Works == 1 && Pr[3].Works == 1 && Pr[4].Works == 1, "Work of each through the binding's service");
    Service();
    CHECK(Pr[0].Works == 1, "and not again unasked");
    Tick();
    CHECK(Pr[0].Deferreds == 0 && Pr[4].Deferreds == 0, "no Deferred unasked");
    RdcuClTimerAt(Pr[0].H, 0);
    RdcuClTimerAt(Pr[4].H, 0);
    Tick();
    CHECK(Pr[0].Deferreds == 1 && Pr[4].Deferreds == 1 && Pr[1].Deferreds == 0,
          "a timer asked of a HID and of the storage instance run by the binding's tick");
    Tick();
    CHECK(Pr[0].Deferreds == 1 && Pr[4].Deferreds == 1, "and once");
    /* the absence */
    GmPlug(0, 0);
    GmWork(0);
    CHECK(Absents == 1 && GmHost[0].AbsentTicket == 0 && GmHost[0].AbsentDoneAnswer, "the absence, nothing owed");
    CHECK(HidDetaches == 4 && MscDetaches == 1, "every instance detached inside it");
    for (i = 0; i < 4; i++) {
        CHECK(Pr[i].LedSetsInDetach == 0, "no global call reached an instance being detached");
    }
    CHECK(MediaChanges[0] == 1, "the slot's leaving told once (MscLeft)");
    CHECK(HidKeyboardCount() == 0 && HidMouseCount() == 0 && HidFunction(dev) == 0 && !MscBound(dev),
          "the table empty");
    GmFinish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestLimits(void)
{
    static const int five[5] = { GM_CFG_FULL, GM_CFG_FULL, GM_CFG_FULL, GM_CFG_FULL, GM_CFG_FULL };
    int i, pads = 0, rest;

    if (!Fresh("the limits: sixteen instances, six touchpads", 5, five)) {
        return;
    }
    CHECK(HidAttaches == 16 && Live(PR_HID) == 16, "sixteen HID instances, four on each of four devices");
    CHECK(Pr[0].Delay == 250 && Pr[0].Rate == 20,
          "an instance given the typematic setting stored, the one out of bounds not stored");
    CHECK(AttachSeen[0] == 4, "the fifth device's refused before the core");
    CHECK(MscAttaches == 5, "a storage instance on each device");
    for (i = 0; i < PrCount; i++) {
        if (Pr[i].Kind == PR_HID && Pr[i].Info.Kind == RDCUHID_TOUCHPAD) {
            pads++;
        }
    }
    CHECK(pads == 4, "four touchpads, one a device");
    HidSetLeds(TestLeds);
    for (i = 0; i < PrCount; i++) {
        if (Pr[i].Kind == PR_HID) {
            CHECK(Pr[i].LedSets == 2, "the global call reaches all sixteen");
        }
    }
    /* a place freed by a host's detach, taken by the fifth device */
    HidDetach(GmDev(1));
    CHECK(Live(PR_HID) == 12 && HidFunction(GmDev(1)) == 0, "the second device's four detached");
    CHECK(MscBound(GmDev(1)), "its storage instance kept");
    KindOf[0] = KindOf[1] = KindOf[2] = KindOf[3] = RDCUHID_TOUCHPAD;
    rest = HidAttaches;
    CHECK(RdcuClCbPresent(&GmHost[4], GmDev(4)) == RDCU_OK, "the fifth device presented again");
    CHECK(HidAttaches == rest + 4 && Live(PR_HID) == 16, "its four taken in the places freed");
    CHECK(MscAttaches == 5, "its storage instance not bound twice");
    pads = 0;
    for (i = 0; i < PrCount; i++) {
        if (Pr[i].Kind == PR_HID && Pr[i].Detaches == 0 && Pr[i].Info.Kind == RDCUHID_TOUCHPAD) {
            pads++;
        }
    }
    CHECK(pads == 6, "six touchpads: past them a touchpad is read as a pointer");
    CHECK(HidMouseCount() == 13 && HidKeyboardCount() == 3, "the counts");
    GmFinish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestRefused(void)
{
    if (!Fresh("an attach the core refuses", 1, One)) {
        return;
    }
    /* the device as Fresh bound it detached, then presented again with
       interface 1 refused by the core */
    HidDetach(GmDev(0));
    memset(AttachSeen, 0, sizeof(AttachSeen));
    HidAttaches = 0;
    HidAnswerOf[1] = RDCUCL_E_NOMEM;
    CHECK(RdcuClCbPresent(&GmHost[0], GmDev(0)) == RDCU_OK, "presented again");
    CHECK(AttachSeen[1] == 1 && HidAttaches == 4, "interface 1 refused by the core, 0, 2, 3 and 4 bound");
    CHECK(AttachSeen[4] == 1 && Live(PR_HID) == 4, "the refused one's place not kept");
    CHECK(MscAttaches == 1, "the storage instance not bound twice");
    HidAnswerOf[1] = RDCUCL_OK;
    GmFinish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestRepeat(void)
{
    static const int two[2] = { GM_CFG_FULL, GM_CFG_FULL };
    RDCUCL_HOST *k0, *k1;

    if (!Fresh("the repeat", 2, two)) {
        return;
    }
    k0 = Pr[0].H;
    k1 = Pr[5].H;
    CHECK(Pr[5].Kind == PR_HID && Pr[5].Ctl == 1 && Pr[5].Iface == 0, "a keyboard on each device");
    CHECK(RdcuHidRepeatAllowed(k0) == 0 && RdcuHidRepeatAllowed(k1) == 0, "none repeats");
    RdcuHidRepeatBegins(k0);
    RdcuHidRepeatBegins(k1);
    CHECK(!RdcuHidRepeatAllowed(k0) && RdcuHidRepeatAllowed(k1), "the later repeats");
    GmPlug(1, 0);
    GmWork(1);
    CHECK(!RdcuHidRepeatAllowed(k0) && !RdcuHidRepeatAllowed(k1), "a keyboard that repeated leaves none repeating");
    RdcuHidKeys(k0, NULL, 2);
    RdcuHidPointer(Pr[1].H, NULL);
    CHECK(KbdEvents == 2 && MouseEvents == 1, "the events given to the host");
    GmFinish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestCycleWork(void)
{
    int before;

    if (!Fresh("a cycle asked from Work", 1, One)) {
        return;
    }
    Pr[0].CycleInWork = 1;
    before = GmPortResets();
    Service();
    CHECK(Pr[0].Works == 1 && Pr[0].WorkReset == RDCUCL_OK, "the cycle from Work");
    CHECK(Absents == 1 && GmHost[0].AbsentTicket != 0 && !GmHost[0].AbsentDoneAnswer,
          "its absence inside it, the asker's detach owed, its ticket not done then");
    CHECK(HidDetaches == 4 && MscDetaches == 1 && Pr[0].Detaches == 1, "every instance detached, the asker once Work returned");
    CHECK(Pr[0].LedSetsInDetach == 0 && Pr[1].LedSetsInDetach == 0, "none reached by a global call in its detach");
    CHECK(RdcuClCbAbsentDone(&GmHost[0], GmHost[0].AbsentTicket), "the ticket done");
    CHECK(MediaChanges[0] == 1, "the slot's leaving told");
    CHECK(HidFunction(GmDev(0)) == 0, "the table empty");
    GmWork(0);
    CHECK(GmDev(0) != RDCU_NULL && GmPortResets() > before, "the device reset by the work entry and found again");
    CHECK(RdcuClCbPresent(&GmHost[0], GmDev(0)) == RDCU_OK && Live(PR_HID) == 4 && Live(PR_MSC) == 1,
          "presented again, bound again");
    GmFinish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestCycleStorage(void)
{
    if (!Fresh("a cycle asked from the storage instance's Work", 1, One)) {
        return;
    }
    Service();
    CHECK(Pr[4].Works == 1 && Live(PR_MSC) == 1, "every Work run once");
    Pr[4].CycleInWork = 1;
    Pr[4].Works = 0;
    RdcuClWakeWork(Pr[4].H);
    Service();
    CHECK(Pr[4].Works == 1 && Pr[4].WorkReset == RDCUCL_OK && Absents == 1, "the cycle from its Work, the absence inside it");
    CHECK(Pr[4].Detaches == 1 && HidDetaches == 4, "every instance detached, the storage one once its Work returned");
    CHECK(MediaChanges[0] == 1, "the slot's leaving told by the service, after the detach owed");
    CHECK(RdcuClCbAbsentDone(&GmHost[0], GmHost[0].AbsentTicket), "the ticket done");
    GmWork(0);
    CHECK(GmDev(0) != RDCU_NULL && RdcuClCbPresent(&GmHost[0], GmDev(0)) == RDCU_OK && Live(PR_MSC) == 1,
          "found again and bound");
    GmFinish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestCycleAttach(void)
{
    if (!Fresh("a cycle asked from Attach", 1, One)) {
        return;
    }
    /* undone: the device as Fresh bound it detached, then presented with the
       first HID Attach asking a cycle */
    HidDetach(GmDev(0));
    MscDetach(GmDev(0));
    CHECK(Live(PR_HID) == 0 && Live(PR_MSC) == 0 && !MscBound(GmDev(0)), "the host's detach of both kinds");
    CHECK(MediaChanges[0] == 1, "the storage detach told the slot's leaving");
    memset(AttachSeen, 0, sizeof(AttachSeen));
    FeOffers = 0;
    HidLeftOffers = 0;
    HidCycleOnAttach = 1;
    CHECK(RdcuClCbPresent(&GmHost[0], GmDev(0)) == RDCU_OK, "presented");
    CHECK(AttachCycleAnswer == RDCUCL_OK && Absents == 1, "the cycle and its absence inside the first Attach");
    CHECK(AttachSeen[0] == 1 && AttachSeen[1] == 0 && FeOffers == 0 && HidLeftOffers == 0,
          "the walk ended: nothing more offered, not even the interface to the next row");
    CHECK(HidFunction(GmDev(0)) == 0, "the table holds nothing of it");
    GmWork(0);
    CHECK(GmDev(0) != RDCU_NULL && RdcuClCbPresent(&GmHost[0], GmDev(0)) == RDCU_OK && Live(PR_HID) == 4,
          "found again and bound");
    GmFinish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestReset(void)
{
    static const int two[2] = { GM_CFG_FULL, GM_CFG_VENDOR };
    int before;

    if (!Fresh("the device reset through each glue", 2, two)) {
        return;
    }
    before = GmPortResets();
    CHECK(HidResetDevice(GmDev(0)) == RDCUCL_OK, "HidResetDevice");
    CHECK(GmPortResets() == before + 1, "one port reset");
    CHECK(Pr[0].Begins == 1 && Pr[3].Restores == 1 && Pr[4].Ends == 1 && Pr[4].EndResult == RDCUCL_OK,
          "every function's entries ran");
    CHECK(MscResetDevice(GmDev(0)) == RDCUCL_OK && Pr[4].Begins == 2 && Pr[0].Begins == 2, "MscResetDevice");
    CHECK(HidResetDevice(GmDev(1)) == RDCUCL_E_PARAM && MscResetDevice(GmDev(1)) == RDCUCL_E_PARAM,
          "a device with no instance of the kind");
    CHECK(HidResetDevice(RDCU_NULL) == RDCUCL_E_PARAM, "no device");
    GmFinish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestNoClass(void)
{
    static const int v[1] = { GM_CFG_VENDOR };

    if (!Fresh("a device no row takes", 1, v)) {
        return;
    }
    CHECK(HidAttaches == 0 && MscAttaches == 0 && FeOffers == 0, "nothing bound");
    CHECK(strcmp(FhLogLast, "rdcucl: a device presented that no class registered takes") == 0, "logged");
    GmFinish();
    NoViolation();
}

static void SnapDone(SCSI_REQ *r)
{
    r->Context = (void *)r;
}

static void TestSlots(void)
{
    static const int two[2] = { GM_CFG_FULL, GM_CFG_FULL };
    SCSI_SLOT_INFO si[2];
    SCSI_REQ r;
    int wakes;

    Case = "the slot layer's setting";
    ConfigAnswer = 2;
    ConfigOn = 1;
    UsbScsiInit();
    CHECK(UsbScsiSlotCount == 2, "the slots' setting read through the twin");
    ConfigOn = 0;
    UsbScsiInit();
    CHECK(UsbScsiSlotCount == 4, "else its default");
    if (!Fresh("the slot layer through the host's hooks", 2, two)) {
        return;
    }
    memset(&r, 0, sizeof(r));
    memset(si, 0, sizeof(si));
    r.Internal = 4;
    r.Data = si;
    r.DataLength = sizeof(si);
    r.Complete = SnapDone;
    wakes = SlWakes;
    UsbScsiQueue(&r);
    CHECK(SlWakes == wakes + 1 && SlLocks == SlUnlocks && SlHeld == 0, "queued under the host's lock, its executor woken");
    Service();
    CHECK(r.Context == (void *)&r && r.SrbStatus == SRBST_SUCCESS && r.Transferred == sizeof(si),
          "run by the binding's service and completed");
    CHECK(si[0].Present && si[0].DevIndex == 0 && si[1].Present && si[1].DevIndex == 1,
          "each slot with its device's number from the host's hook");
    CHECK(memcmp(si[0].Inquiry + 8, "PROBE   ", 8) == 0 && si[0].Protocol == 0x50, "the unit's inquiry copied");
    GmPlug(0, 0);
    GmWork(0);
    CHECK(MediaChanges[0] == 1 && MediaChanges[1] == 0, "the first slot's leaving told");
    CHECK(UsbScsiSlotPresent(0) == 0 && UsbScsiSlotPresent(1) != 0, "the slots");
    GmFinish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

static void TestServices(void)
{
    UCHAR b[8];
    ULONG lines;
    long vals[4];

    Case = "the slot layer's services";
    FhReset();
    FhSetContext(FH_CTX_WORK);
    memset(b, 0, sizeof(b));
    UsbMemSet(b, 0x5A, 4);
    CHECK(b[0] == 0x5A && b[3] == 0x5A && b[4] == 0, "UsbMemSet");
    UsbMemCpy(b + 4, b, 2);
    CHECK(b[4] == 0x5A && b[5] == 0x5A && b[6] == 0, "UsbMemCpy");
    CHECK(UsbMemCmp(b, b + 4, 2) == 0 && UsbMemCmp(b, b + 5, 3) != 0, "UsbMemCmp");
    PUTBE16(b, 0x1234);
    PUTBE32(b + 2, 0x89ABCDEFUL);
    CHECK(b[0] == 0x12 && b[1] == 0x34 && b[2] == 0x89 && b[5] == 0xEF, "PUTBE16, PUTBE32");
    CHECK(GETBE16(b) == 0x1234 && GETBE32(b + 2) == 0x89ABCDEFUL && GET16(b) == 0x3412, "the reads");
    lines = (ULONG)FhLogLines;
    UsbLog(LOG_INFO, "slot %d: %s\n", 3, "told");
    CHECK((ULONG)FhLogLines == lines + 1 && strcmp(FhLogLast, "slot 3: told") == 0, "UsbLog's line in the log");
    UsbLog(LOG_TRACE, "not kept\n");
    CHECK((ULONG)FhLogLines == lines + 1, "a line above the level dropped");
    CHECK(OsTimeMs() == RdcuSvcClockMs(), "OsTimeMs is the clock");
    UsbNotifyChange();
    vals[0] = USB_OK;
    vals[1] = USB_ERR_NODEV;
    vals[2] = LOG_ERR;
    vals[3] = LOG_TRACE;
    CHECK(vals[0] == 0 && vals[1] == -5 && vals[2] == 1 && vals[3] == 4, "the seam's values");
    NoViolation();
}

static int RowsWheel(void)
{
    ConfigAnswer = 0;
    ConfigOn = 1;
    return HidMouseHasWheel();
}

static void TestWheelSetting(void)
{
    int w;

    Case = "the wheel's setting";
    FhReset();
    FhSetContext(FH_CTX_WORK);
    w = RowsWheel();
    CHECK(!w, "no pointer: the host's setting, through the twin");
    ConfigOn = 0;
    CHECK(HidMouseHasWheel(), "else its default");
    NoViolation();
}

static RDCUCL_STATUS NoAttach(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface, const UCHAR *end)
{
    (void)host;
    (void)dev;
    (void)iface;
    (void)end;
    return RDCUCL_E_NOT_SUPPLIED;
}

static void TestRegister(void)
{
    static RDCUCL_CB_ROW extra[8];
    static const RDCUCL_CB_ROW noattach = { "none", 0xFD, RDCUCL_CB_ANY, NULL, NULL, NULL, NULL, NULL };
    int i, ok = 0;

    Case = "the rows";
    CHECK(RdcuClCbRegister(&HidRow) == RDCUCL_OK, "a row registered again answered OK");
    CHECK(RdcuClCbRegister(NULL) == RDCUCL_E_PARAM && RdcuClCbRegister(&noattach) == RDCUCL_E_PARAM,
          "no row, no Attach");
    for (i = 0; i < 8; i++) {
        extra[i].Name = "extra";
        extra[i].Class = 0xFD;
        extra[i].SubClass = RDCUCL_CB_ANY;
        extra[i].Attach = NoAttach;
        if (RdcuClCbRegister(&extra[i]) == RDCUCL_OK) {
            ok++;
        }
    }
    CHECK(ok == (int)RDCUCL_CB_ROWS_MAX - 4, "rows up to the most, the four registered counted");
    CHECK(strcmp(FhLogLast, "rdcucl: the class was not registered") == 0, "a row past the most is said in the log");
}

static void TestFreezeReclaim(void)
{
    static const int one[1] = { GM_CFG_FULL };
    SCSI_SLOT_INFO si;

    Case = "the freeze fixes a held slot's type (issue 0015)";
    ConfigAnswer = 1;
    ConfigOn = 1;
    UsbScsiInit();
    ConfigOn = 0;
    CHECK(UsbScsiSlotCount == 1, "one slot, so the freed slot is the only one a replug can take");
    MscType = 0x05;
    MscId = 0x5000UL;
    if (!Fresh("a CD's slot freed and taken again after the freeze", 1, one)) {
        return;
    }
    CHECK(MscAttaches == 1 && UsbScsiSlotPresent(0), "the CD in its slot");
    UsbScsiFreeze();
    MscDetach(GmDev(0));
    CHECK(MscDetaches == 1 && UsbScsiSlotPresent(0) == 0, "the CD's detach frees the slot");
    MscId = 0x6000UL;
    CHECK(RdcuClCbPresent(&GmHost[0], GmDev(0)) == RDCU_OK, "a CD of a new serial presented");
    CHECK(MscAttaches == 2 && UsbScsiSlotPresent(0), "it reclaims the slot whose type was fixed");
    UsbScsiGetSlot(0, &si);
    CHECK(si.Present && si.Identity == 0x6000UL && si.DeviceType == 0x05, "the slot holds the new CD");
    GmFinish();
    CHECK(FhMemLive == 0 && FhDmaLive == 0, "every block given back");
    NoViolation();
}

int main(void)
{
    CHECK(RdcuClCbRegister(&HidRow) == RDCUCL_OK && RdcuClCbRegister(&MscRow) == RDCUCL_OK &&
          RdcuClCbRegister(&FeRow) == RDCUCL_OK &&
          RdcuClCbRegister(&HidLeftRow) == RDCUCL_OK, "the rows registered");
    UsbScsiInit();
    TestPresent();
    TestLimits();
    TestRefused();
    TestRepeat();
    TestCycleWork();
    TestCycleStorage();
    TestCycleAttach();
    TestReset();
    TestNoClass();
    TestSlots();
    TestServices();
    TestWheelSetting();
    TestRegister();
    TestFreezeReclaim();
    if (Fails != 0) {
        printf("rdcuclgd: %d of %d checks failed\n", Fails, Checks);
        return 1;
    }
    printf("rdcuclgd: all %d checks passed\n", Checks);
    return 0;
}
