/*
 * rdcuhdsg.c - the HID core's glue for a host of rdc-usb-core's host
 * contract (rdcuhdsg.h; design record 0016, section 6, step 7b; record
 * 0008, section 19): the row of the class binding (rdcuclcb.h), whose
 * attach, absence, service and tick run the core's class table
 * RdcuHidClass through the seam host's twin (rdcuclch.c) and the adapter's
 * contract form (rdcuclad.c); the host's calls of the core (rdcuhdin.h)
 * over the host's OsKbdInput and OsMouseInput; and what was the core's for
 * every instance before it moved: the table of the instances and its
 * limits, the lock state and the typematic setting given to every
 * keyboard, the counts.
 *
 * It knows no device kind's logic: the limits are the interim seam's
 * tables as they were (sixteen HID instances, four an interface's device,
 * six of them touchpads), so that nothing is bound that was not; which
 * keyboard repeats is decided as the keyboards are merged, the last that
 * began a repeat; what an instance is, the core answers (RdcuHidInfo).
 *
 * The contract has no lock over every instance: an instance's lock is its
 * controller's (rdcuclch.c). The table, which spans controllers, is held
 * by a flag taken with RdcuSvcAtomicXchg, the contract's service for state
 * that is not one controller's, as the twin holds its list, for a few
 * instructions and across no wait: the calls of the core made under it
 * (RdcuHidSetLeds, RdcuHidSetTypematic, RdcuHidInfo) take any context and
 * never wait. On the twin's hosts no deferred entry runs while work holds
 * it (rdcuclch.h), so it is never waited for long.
 *
 * The glue's form for a host of the interim seam, through the seam host
 * (rdcuclsh.c) and the adapter over the seam (rdcuclac.c), was removed
 * with the seam (rdc-usb-core's record 0056, step 11): this form is the
 * only one, whether or not RDCU_ON_CONTRACT is defined.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuhdsg.h"

#if defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT)
#include "rdcukey.h"
#ifdef RDCU_WIN386_BT
#define SG_MAX          16      /* the key sources above are the bridge's */
#else
#define SG_MAX          RDCU_KEY_SOURCES
#endif
#else
#define SG_MAX          16      /* the HID instances bound at once */
#endif
#define SG_PADS         6       /* of which touchpads: a further one is read as a pointer */
#define SG_PER_DEV      4       /* of one device: the seam's USB_DEV.Hid table */

static RDCU_DEV *SgDevs[SG_MAX];        /* each one's device; set alone: the place kept for an attach */
static RDCUCL_INST *HidDevs[SG_MAX];    /* the instances */
static RDCUCL_HOST *SgHosts[SG_MAX];    /* each one's handle */
static ULONG SgFn[SG_MAX];              /* each one's HIDSG_F_* */
static ULONG LedWanted;                 /* what the global calls last set */
static ULONG TypeDelay = 500;
static ULONG TypeRate = 30;
static RDCUCL_HOST *SgRepeats;          /* the keyboard whose key repeats */
static volatile RDCU_U32 SgBusy;        /* the flag over the table */

static void SgTake(void)
{
    while (RdcuSvcAtomicXchg(&SgBusy, 1) != 0) {
    }
}

static void SgGive(void)
{
    (void)RdcuSvcAtomicXchg(&SgBusy, 0);
}

/* ------------------------------------------------------------------ */
/* The host's calls (rdcuhdin.h)                                       */
/* ------------------------------------------------------------------ */

void RdcuHidKeys(RDCUCL_HOST *Host, const USB_KEY_EVENT *Events, ULONG Count)
{
#if defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT)
    unsigned slot;
    ULONG i;

    SgTake();
    for (slot = 0; slot < SG_MAX && SgHosts[slot] != Host; ++slot) {
    }
    SgGive();
    if (slot == SG_MAX)
        return;
    for (i = 0; i < Count; ++i)
        rdcu_key_event(slot, Events[i].Usage, (Events[i].Flags & UKEY_BREAK) != 0);
#else
    (void)Host;
    OsKbdInput(Events, Count);
#endif
}

void RdcuHidPointer(RDCUCL_HOST *Host, const USB_MOUSE_EVENT *Event)
{
    (void)Host;
    OsMouseInput(Event);
}

BOOLEAN RdcuHidPadAllowed(RDCUCL_HOST *Host)
{
    RDCUHID_INFO in;
    int i, n = 0;

    (void)Host;
    SgTake();
    for (i = 0; i < SG_MAX; i++) {
        if (HidDevs[i] != NULL) {
            RdcuHidInfo(HidDevs[i], &in);
            if (in.Kind == RDCUHID_TOUCHPAD) {
                n++;
            }
        }
    }
    SgGive();
    return (BOOLEAN)(n < SG_PADS);
}

/* After the hold that began the repeat: of two keys that begin one after
   the other the later is told last and repeats (record 0016, section 17,
   question 480), as the seam form had it */
void RdcuHidRepeatBegins(RDCUCL_HOST *Host)
{
    SgTake();
    SgRepeats = Host;
    SgGive();
}

BOOLEAN RdcuHidRepeatAllowed(RDCUCL_HOST *Host)
{
    return (BOOLEAN)(SgRepeats == Host);
}

/* ------------------------------------------------------------------ */
/* The binding's entries                                               */
/* ------------------------------------------------------------------ */

RDCUCL_STATUS HidAttach(RDCU_HOST *Host, RDCU_DEV *Dev, const UCHAR *If, const UCHAR *End)
{
    RDCUCL_HOST *host = NULL;
    RDCUCL_INST *inst;
    RDCUCL_STATUS s;
    RDCUHID_INFO in;
    int slot = SG_MAX, i, ondev = 0;

    if (Dev == NULL) {
        return RDCUCL_E_PARAM;
    }
    /* Every instance bound must be reachable by the global calls and the
       detach: an interface past the table of instances, or past a
       device's four, is refused before anything is read or opened. Its
       place is kept, the device set alone, while the core attaches */
    SgTake();
    for (i = 0; i < SG_MAX; i++) {
        if (SgDevs[i] == NULL) {
            if (slot == SG_MAX
#if defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT)
                && SgHosts[i] == NULL
#endif
                ) {
                slot = i;
            }
        } else if (SgDevs[i] == Dev) {
            ondev++;
        }
    }
    if (slot == SG_MAX || ondev >= SG_PER_DEV) {
        SgGive();
        return RDCUCL_E_NOMEM;
    }
    SgDevs[slot] = Dev;
    SgGive();
    s = RdcuClChAttach(&RdcuHidClass, 0, Host, Dev, If, End, &host);
    SgTake();
    if (s != RDCUCL_OK || SgDevs[slot] != Dev) {
        /* refused, or the device left inside the attach (HidLeaving let
           its place go) */
        if (SgDevs[slot] == Dev && HidDevs[slot] == NULL) {
            SgDevs[slot] = NULL;
        }
        SgGive();
        return s != RDCUCL_OK ? s : RDCUCL_E_GONE;
    }
    inst = RdcuClChInst(host);
    RdcuHidInfo(inst, &in);
    /* given what the global calls last set in the hold that lists it, so
       that a call made meanwhile reaches it */
    RdcuHidSetLeds(inst, LedWanted);
    RdcuHidSetTypematic(inst, TypeDelay, TypeRate);
    HidDevs[slot] = inst;
    SgHosts[slot] = host;
    SgFn[slot] = (in.Kind == RDCUHID_KEYBOARD) ? HIDSG_F_KEYBOARD :
                 (in.Flags & RDCUHID_F_ABSOLUTE) ? HIDSG_F_TABLET : HIDSG_F_MOUSE;
    SgGive();
    return RDCUCL_OK;
}

/* Out of the table first, so that no global call reaches an instance being
   detached; a keyboard that repeated leaves none repeating */
void HidLeaving(RDCU_DEV *Dev)
{
    int i;

    SgTake();
    for (i = 0; i < SG_MAX; i++) {
        if (SgDevs[i] == Dev) {
            if (SgHosts[i] != NULL && SgRepeats == SgHosts[i]) {
                SgRepeats = NULL;
            }
            SgDevs[i] = NULL;
            HidDevs[i] = NULL;
#if !(defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT))
            SgHosts[i] = NULL;
#endif
            SgFn[i] = 0;
        }
    }
    SgGive();
}

#if defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT)
/* Detach emits releases after HidLeaving removes the instance from service. */
void HidSourceDone(RDCUCL_HOST *host)
{
    unsigned slot;

    SgTake();
    for (slot = 0; slot < SG_MAX; ++slot) {
        if (SgHosts[slot] == host) {
            SgHosts[slot] = NULL;
            break;
        }
    }
    SgGive();
}
#endif

void HidDetach(RDCU_DEV *Dev)
{
    HidLeaving(Dev);
    RdcuClChDetach(&RdcuHidClass, Dev);
}

void HidService(void)
{
    RdcuClChService(&RdcuHidClass);
}

void HidTick(void)
{
    RdcuClChTick(&RdcuHidClass);
}

RDCUCL_STATUS HidResetDevice(RDCU_DEV *Dev)
{
    RDCUCL_HOST *h;

    for (h = RdcuClChNext(&RdcuHidClass, NULL); h != NULL; h = RdcuClChNext(&RdcuHidClass, h)) {
        if (Dev != NULL && RdcuClChDev(h) == Dev) {
            return RdcuClChReset(h, RDCUCL_RESET_PORT);
        }
    }
    return RDCUCL_E_PARAM;
}

ULONG HidFunction(RDCU_DEV *Dev)
{
    ULONG f = 0;
    int i;

    SgTake();
    for (i = 0; i < SG_MAX; i++) {
        if (Dev != NULL && SgDevs[i] == Dev && HidDevs[i] != NULL) {
            f |= SgFn[i];
        }
    }
    SgGive();
    return f;
}

/* ------------------------------------------------------------------ */
/* For every instance                                                  */
/* ------------------------------------------------------------------ */

void HidSetLeds(ULONG NtIndicators)
{
    int i;

    SgTake();
    LedWanted = NtIndicators;
    for (i = 0; i < SG_MAX; i++) {
        if (HidDevs[i] != NULL) {
            RdcuHidSetLeds(HidDevs[i], NtIndicators);
        }
    }
    SgGive();
}

void HidSetTypematic(ULONG DelayMs, ULONG RateCps)
{
    int i;

    SgTake();
    if (DelayMs >= 100 && DelayMs <= 2000) {
        TypeDelay = DelayMs;
    }
    if (RateCps >= 2 && RateCps <= 50) {
        TypeRate = RateCps;
    }
    for (i = 0; i < SG_MAX; i++) {
        if (HidDevs[i] != NULL) {
            RdcuHidSetTypematic(HidDevs[i], DelayMs, RateCps);
        }
    }
    SgGive();
}

static ULONG SgCount(ULONG Kind, ULONG Kind2)
{
    RDCUHID_INFO in;
    ULONG n = 0;
    int i;

    SgTake();
    for (i = 0; i < SG_MAX; i++) {
        if (HidDevs[i] != NULL) {
            RdcuHidInfo(HidDevs[i], &in);
            if (in.Kind == Kind || in.Kind == Kind2) {
                n++;
            }
        }
    }
    SgGive();
    return n;
}

ULONG HidKeyboardCount(void)
{
    return SgCount(RDCUHID_KEYBOARD, RDCUHID_KEYBOARD);
}

ULONG HidMouseCount(void)
{
    return SgCount(RDCUHID_POINTER, RDCUHID_TOUCHPAD);
}

ULONG HidMouseButtons(void)
{
    RDCUHID_INFO in;
    ULONG n = 3;
    int i;

    SgTake();
    for (i = 0; i < SG_MAX; i++) {
        if (HidDevs[i] != NULL) {
            RdcuHidInfo(HidDevs[i], &in);
            if (in.Kind != RDCUHID_KEYBOARD && in.Buttons > n) {
                n = in.Buttons;
            }
        }
    }
    SgGive();
    return n;
}

BOOLEAN HidMouseHasWheel(void)
{
    RDCUHID_INFO in;
    BOOLEAN wheel = FALSE;
    int i;

    SgTake();
    for (i = 0; i < SG_MAX && !wheel; i++) {
        if (HidDevs[i] != NULL) {
            RdcuHidInfo(HidDevs[i], &in);
            if (in.Kind != RDCUHID_KEYBOARD && (in.Flags & RDCUHID_F_WHEEL)) {
                wheel = TRUE;
            }
        }
    }
    SgGive();
    if (wheel) {
        return TRUE;
    }
    return RdcuClChSetting("RdcUsbHidReportWheel", 1) ? TRUE : FALSE;
}

/* The binding's row (rdcuclcb.h): every HID interface (class 03h, every
   subclass, as the seam's row USB_CLASS_HID with USB_CLASS_ANY); a host
   registers it with RdcuClCbRegister before its first controller starts */
const RDCUCL_CB_ROW HidRow = {
    "hid", 0x03, RDCUCL_CB_ANY, HidAttach, HidLeaving, NULL, HidService, HidTick
};
