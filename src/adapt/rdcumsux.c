/* Build the pinned storage core with the USB-backed bridge entry.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuuasx.h"

static void MscUnitInfo(RDCUMS_UNIT *unit, RDCUMS_UNIT_INFO *info);
static void MscUnitArrived(RDCUCL_HOST *host, RDCUMS_UNIT *unit);

#define RdcuMsUnitInfo MscUnitInfo
#define RdcuMsUnitArrived MscUnitArrived
#include "rdcumsco.c"
#undef RdcuMsUnitArrived
#undef RdcuMsUnitInfo

static ULONG MscUnitLun(const RDCUMS_UNIT *unit)
{
    const MSC_DEV *m = unit->Msc;

    if (m != NULL && m->Proto == MSC_PROTO_UAS) {
        return RdcuMsXportLun(&m->Xport, unit->Lun);
    }
    return unit->Lun;
}

void RdcuMsUnitInfo(RDCUMS_UNIT *unit, RDCUMS_UNIT_INFO *info)
{
    MscUnitInfo(unit, info);
    info->Number = (UCHAR)MscUnitLun(unit);
}

static void MscUnitArrived(RDCUCL_HOST *host, RDCUMS_UNIT *unit)
{
    MSC_DEV *m = unit->Msc;

    if (m->Proto == MSC_PROTO_UAS) {
        ULONG lun = MscUnitLun(unit);

        /* Keep the native layout up to LUN 15 and include the higher
           bits so two physical LUNs cannot share a key on one device. */
        unit->Identity = m->Identity ^ ((lun << 28) | (lun >> 4));
    }
    RdcuMsUnitArrived(host, unit);
}

/* An empty removable unit still stands for media polling. */
BOOLEAN RdcuMsHasStandingUnit(const RDCUMS_INST *inst)
{
    unsigned lun;

    for (lun = 0; lun <= inst->MaxLun; lun++) {
        if (inst->Units[lun].Standing) {
            return TRUE;
        }
    }
    return FALSE;
}

/* Follow RdcuMsAttachOver with the USB identity and interface filled in.
   DOS also needs at least one standing unit before choosing UAS. */
RDCUCL_STATUS RdcuMsAttachUsbOver(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifn,
                                const UCHAR *descriptor, const RDCUMS_XPORT *transport,
                                RDCUMS_INST **inst)
{
    MSC_DEV *m;
    UCHAR lun;
    RDCUCL_STATUS s;
    RDCUCL_TOKEN tok;

    if (inst == NULL) {
        return RDCUCL_E_PARAM;
    }
    *inst = NULL;
    if (host == NULL || dev == NULL || descriptor == NULL || transport == NULL ||
        transport->Command == NULL || transport->Units == 0 ||
        transport->Units > RDCUMS_XPORT_UNITS ||
        transport->MaxXfer == 0) {
        return RDCUCL_E_PARAM;
    }
    m = (MSC_DEV *)RdcuClMemAlloc(sizeof(*m));
    if (m == NULL) {
        return RDCUCL_E_NOMEM;
    }
    RdcuClUtSet(m, 0, sizeof(*m));
    m->Host = host;
    m->Dev = dev;
    m->Iface = (UCHAR)ifn;
    m->Proto = MSC_PROTO_UAS;
    m->SubClass = 0x06;
    m->Xport = *transport;
    m->Attaching = TRUE;
    m->Vendor = transport->Vendor;
    m->Product = transport->Product;
    m->StageMs = MSC_STAGE_MS;
    m->MaxXfer = transport->MaxXfer;
    m->MaxLun = (UCHAR)(transport->Units - 1);
    m->Identity = ReadIdentity(m, descriptor);
    if (MscOff(m)) {
        s = m->Kept ? RDCUCL_E_KEPT : RDCUCL_E_GONE;
        /* The adapter owns the default pipe's retained control buffer. */
        RdcuClMemFree(m);
        return s;
    }
    m->Buf = (UCHAR *)RdcuClMemAlloc(MSC_BUF_SIZE);
    if (m->Buf == NULL) {
        RdcuClMemFree(m);
        return RDCUCL_E_NOMEM;
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "msc %04x:%04x: mass storage over the host's engine, %u unit(s), %u KB per command\n",
                m->Vendor, m->Product, transport->Units, m->MaxXfer / 1024);
    for (lun = 0; lun < transport->Units && !MscOff(m); lun++) {
        MscAttachLun(m, lun);
    }
    tok = RdcuClLock(host);
    s = m->Kept ? RDCUCL_E_FAILED : m->Gone ? RDCUCL_E_GONE : RDCUCL_OK;
    if (s == RDCUCL_OK && RdcuMsHasStandingUnit(m)) {
        *inst = m;
        m->Attaching = FALSE;
        if (m->WorkerWaiting) {
            m->WorkerWaiting = FALSE;
            RdcuClWakeWork(host);
        }
    }
    RdcuClUnlock(host, tok);
    if (s != RDCUCL_OK) {
        MscFree(m);
        return s;
    }
    if (*inst != NULL) {
        return RDCUCL_OK;
    }
    MscFree(m);
    return RDCUCL_E_NOT_SUPPLIED;
}
