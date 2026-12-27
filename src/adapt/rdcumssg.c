/*
 * rdcumssg.c - the storage core's glue for a host of rdc-usb-core's host
 * contract (design record 0016, section 6, step 6, and section 19; record
 * 0008, section 19; rdcumssn.h): the storage class's entries, MscAttach,
 * MscDetach, MscLeft, MscService and MscTick, which run the unit core's
 * class table RdcuMsClass (rdcumsun.h) through the seam host's twin
 * (rdcuclch.c) and the adapter's contract form (rdcuclad.c), bound by the
 * class binding's row (rdcuclcb.h), with the slot layer's calls around
 * them (rdcumssl.c); and the host's device reset, MscResetDevice.
 *
 * The slot layer's hooks of the queue's
 * lock, its wake and a device's number (RdcuMsSlLock, RdcuMsSlUnlock,
 * RdcuMsSlWake, RdcuMsSlDevice) are the host's on the contract, as on the
 * NT side (rdcumsnp.c): the contract has no lock and no wake that are not
 * one controller's, and no number of a device; the setting is read
 * through the twin.
 *
 * The glue's form for a host of the interim seam (usbnt.h, usbos.h),
 * through the seam host (rdcuclsh.c) and the adapter over the seam
 * (rdcuclac.c), was removed with the seam (rdc-usb-core's record 0056,
 * step 11): this form is the only one, whether or not RDCU_ON_CONTRACT is
 * defined.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcumssc.h"
#include "rdcumssg.h"

#include "rdcucore.h"
#include "rdcuclut.h"
#include "rdcuscmd.h"
#include "rdcuasmu.h"
#include "rdcuasiu.h"
#include "rdcuuasx.h"
#include "rdcuclac.h"

int rdcu_uas_pool_room(void);
void rdcu_uas_copy(void *Dst, const void *Src, ULONG Bytes);

#define MSC_DT_CONFIG       2       /* USB 2.0, table 9-5 */
#define MSC_DT_INTERFACE    4
#define MSC_DT_ENDPOINT     5
#define MSC_PROTO_CBI_INT   0x00
#define MSC_PROTO_CBI       0x01
#define MSC_PROTO_BOT       0x50    /* USB Mass Storage Class, table 2 */
#define MSC_PROTO_UAS       0x62

struct MscBinding {
    RDCUCL_HOST *Host;
    RDCUCL_DEV  *Dev;
    RDCUCL_INST *Engine;
    RDCUCL_AC_UAS_CONFIG UasConfig;
    RDCUMS_INST *Units;
    RDCUUAS_MU   Mu;
    void        *CommandData;
    void        *KeptData;
    ULONG        Ifn;
    ULONG        BotAlt;
    UCHAR        Alternate;
    UCHAR        Protocol;
    BOOLEAN      Stopping;
};

/* The engine's attach allocations may be left behind after a kept
   completion. The adapter owns separate memory for every core transfer. */
struct MscOwned {
    struct MscOwned   *Next;
    struct MscBinding *Owner;
    ULONG              Reserved[2];
};

static struct MscOwned *MscOwned;
static struct MscBinding *MscOwnScope;
static volatile RDCU_U32 MscOwnBusy;

static void MscOwnTake(void)
{
    while (RdcuSvcAtomicXchg(&MscOwnBusy, 1) != 0) {
    }
}

static void MscOwnGive(void)
{
    (void)RdcuSvcAtomicXchg(&MscOwnBusy, 0);
}

PVOID RdcuUasOwnAlloc(ULONG size)
{
    struct MscOwned *block;

    if (size > 0xFFFFFFFFUL - sizeof(*block)) {
        return NULL;
    }
    block = (struct MscOwned *)RdcuClMemAlloc(size + sizeof(*block));
    if (block == NULL) {
        return NULL;
    }
    MscOwnTake();
    block->Owner = MscOwnScope;
    block->Next = MscOwned;
    MscOwned = block;
    MscOwnGive();
    return block + 1;
}

void RdcuUasOwnFree(PVOID p)
{
    struct MscOwned **link, *block;

    if (p == NULL) {
        return;
    }
    block = (struct MscOwned *)p - 1;
    MscOwnTake();
    for (link = &MscOwned; *link != NULL && *link != block; link = &(*link)->Next) {
    }
    if (*link == NULL) {
        MscOwnGive();
        return;
    }
    *link = block->Next;
    MscOwnGive();
    RdcuClMemFree(block);
}

static void MscOwnSweep(struct MscBinding *b)
{
    struct MscOwned **link, *block, *freeList = NULL;
    BOOLEAN severed = RdcuClAcSevered(b->Dev), kept = FALSE;

    MscOwnTake();
    for (link = &MscOwned; (block = *link) != NULL;) {
        if (block->Owner != b) {
            link = &block->Next;
        } else if (severed) {
            *link = block->Next;
            block->Next = freeList;
            freeList = block;
        } else {
            /* The binding's address can be used again after detach. */
            block->Owner = NULL;
            link = &block->Next;
            kept = TRUE;
        }
    }
    MscOwnGive();
    while ((block = freeList) != NULL) {
        freeList = block->Next;
        RdcuClMemFree(block);
    }
    if (kept) {
        RdcuClLogLine("dos: storage: UAS memory kept\n");
    }
}

struct MscAlternates {
    const UCHAR *Default;
    const UCHAR *Bot;
    const UCHAR *BotEndpoint[2];
    const UCHAR *Uas;
    RDCUCL_AC_UAS_CONFIG UasConfig;
    BOOLEAN      HighBulk;
    UCHAR        NativeProtocol;
};

struct MscProbe {
    RDCU_DEV *Dev;
    const RDCU_DEV_INFO *Info;
    unsigned Batch;
    unsigned Descriptors;
    BOOLEAN Uas;
    BOOLEAN Complete;
};

static const struct MscAlternates *MscOffer;

int rdcu_on_work_stack(void);
int rdcu_budget_spent(void);
void rdcu_park(RDCU_U32 not_before, void *ev);
extern RDCU_U32 rdcu_lock_depth;

/* Count descriptors, not bytes skipped by their lengths. The compact UAS
   parser below sees only fixed-size endpoint and pipe usage fields. */
static BOOLEAN MscProbeStep(struct MscProbe *probe)
{
    RDCU_DEV_INFO now;

    if (++probe->Batch < 16) {
        return TRUE;
    }
    probe->Batch = 0;
    if (rdcu_lock_depth == 0 && rdcu_on_work_stack() && rdcu_budget_spent()) {
        rdcu_park(RdcuSvcClockMs(), NULL);
        return !RdcuClCbDeparted(probe->Dev) &&
               RdcuDevInfo(probe->Dev, &now) == RDCU_OK &&
               now.Generation == probe->Info->Generation &&
               now.Config == probe->Info->Config && now.ConfigLength == probe->Info->ConfigLength;
    }
    return TRUE;
}

/* Scan the descriptors of one alternate as part of the configuration
   walk. Keep exactly the fields the shared UAS parser consumes at high
   speed, including the first usage after each endpoint. */
struct MscPipes {
    ULONG Addresses;
    unsigned Count;
    BOOLEAN Invalid;
    BOOLEAN HaveEndpoint;
    RDCUCL_AC_UAS_CONFIG Config;
};

static void MscPipeDesc(struct MscPipes *pipes, const UCHAR *d, BOOLEAN uas)
{
    ULONG bit;

    if (d[1] == MSC_DT_ENDPOINT) {
        pipes->HaveEndpoint = FALSE;
        if (d[0] < 7 || (d[3] & 3U) != 2 || (d[2] & 0x70U) != 0 || (d[2] & 15U) == 0 ||
            (uas ? RdcuClUtGet16(d + 4) != 512 : (RdcuClUtGet16(d + 4) & 0x7FFU) == 0)) {
            pipes->Invalid = TRUE;
            return;
        }
        bit = 1UL << ((d[2] & 15U) + ((d[2] & 0x80U) ? 16 : 0));
        if (pipes->Addresses & bit) {
            pipes->Invalid = TRUE;
        }
        pipes->Addresses |= bit;
        pipes->Count++;
        if (pipes->Count <= RDCUCL_AC_UAS_ENDPOINTS) {
            pipes->Config.Endpoint[pipes->Count - 1] = d;
        }
        if (uas && pipes->Count <= RDCUCL_AC_UAS_ENDPOINTS) {
            pipes->Config.Offset[pipes->Count - 1] = pipes->Config.Length;
            RdcuClUtCopy(pipes->Config.Bytes + pipes->Config.Length, d, 7);
            pipes->Config.Bytes[pipes->Config.Length] = 7;
            pipes->Config.Length += 7;
            pipes->HaveEndpoint = TRUE;
        }
    } else if (uas && pipes->HaveEndpoint && d[1] == UAS_DESC_PIPE_USAGE && d[0] >= 4) {
        RdcuClUtCopy(pipes->Config.Bytes + pipes->Config.Length, d, 4);
        pipes->Config.Bytes[pipes->Config.Length] = 4;
        pipes->Config.Length += 4;
        pipes->HaveEndpoint = FALSE;
    }
}

static void MscRecordAlternate(struct MscAlternates *alts, const UCHAR *iface,
                               struct MscPipes *pipes)
{
    UAS_CONFIG_INFO parsed;

    if (iface == NULL) {
        return;
    }
    if (iface[7] == MSC_PROTO_BOT && !pipes->Invalid &&
        iface[4] == 2 && pipes->Count == 2 &&
        (pipes->Addresses & 0xFFFFUL) && (pipes->Addresses >> 16) &&
        (alts->Bot == NULL || iface[3] == 0)) {
        alts->Bot = iface;
        alts->BotEndpoint[0] = pipes->Config.Endpoint[0];
        alts->BotEndpoint[1] = pipes->Config.Endpoint[1];
    } else if (iface == alts->Uas && !pipes->Invalid && iface[4] == 4 && pipes->Count == 4) {
        pipes->Config.Bytes[2] = (UCHAR)pipes->Config.Length;
        alts->HighBulk = UasParseConfig(pipes->Config.Bytes, pipes->Config.Length, &parsed) == UAS_CFG_OK;
        if (alts->HighBulk) {
            alts->UasConfig = pipes->Config;
        }
    }
}

/* Map actual storage interface numbers to dense slots, even when the
   configuration header's interface count is inaccurate. Leave a malformed
   tail for the collector, which can still offer earlier native defaults.
   Slot numbers fit a byte: a 256th distinct storage interface is left
   unindexed, and the collector passes over unindexed interfaces. */
static BOOLEAN MscIndex(struct MscProbe *probe, UCHAR *index, unsigned *slots)
{
    const UCHAR *d = probe->Info->Config;
    const UCHAR *end = d + probe->Info->ConfigLength;

    if (end - d < 9 || d[0] < 9 || d[0] > end - d || d[1] != MSC_DT_CONFIG) {
        return TRUE;
    }
    for (d += d[0]; d < end; d += d[0]) {
        if (!MscProbeStep(probe)) {
            return FALSE;
        }
        if (end - d < 2 || d[0] < 2 || d[0] > end - d ||
            (d[1] == MSC_DT_INTERFACE && d[0] < 9)) {
            break;
        }
        if (d[1] == MSC_DT_INTERFACE && d[5] == 8 && index[d[2]] == 0 && *slots < 255) {
            index[d[2]] = (UCHAR)++*slots;
        }
    }
    return TRUE;
}

static BOOLEAN MscCollect(struct MscProbe *probe, struct MscAlternates *list,
                          const UCHAR *index,
                          UCHAR *order, unsigned *count, BOOLEAN *valid)
{
    const RDCU_DEV_INFO *info = probe->Info;
    const UCHAR *d = info->Config;
    const UCHAR *end = d + info->ConfigLength;
    const UCHAR *iface = NULL;
    struct MscPipes pipes;
    BOOLEAN uas = FALSE;
    BOOLEAN lengthMatches;

    *valid = FALSE;
    if (info->ConfigLength < 9 || d[0] < 9 || d[0] > info->ConfigLength || d[1] != MSC_DT_CONFIG) {
        return TRUE;
    }
    lengthMatches = RdcuClUtGet16(d + 2) == info->ConfigLength;
    for (d += d[0]; d < end; d += d[0]) {
        if (!MscProbeStep(probe)) {
            return FALSE;
        }
        if (end - d < 2 || d[0] < 2 || d[0] > end - d ||
            (d[1] == MSC_DT_INTERFACE && d[0] < 9)) {
            return TRUE;           /* Earlier, complete BOT alternates can still stand. */
        }
        if (d[1] == MSC_DT_INTERFACE) {
            struct MscAlternates *alts;
            if (iface != NULL) {
                MscRecordAlternate(&list[index[iface[2]] - 1], iface, &pipes);
            }
            iface = NULL;
            if (d[5] != 8 || index[d[2]] == 0) {
                continue;
            }
            alts = &list[index[d[2]] - 1];
            probe->Descriptors++;
            if (d[6] == 6 && d[7] == MSC_PROTO_UAS) probe->Uas = TRUE;
            if (d[3] == 0 && alts->Default == NULL) {
                alts->Default = d;
                alts->NativeProtocol = d[7];
                order[(*count)++] = d[2];
            }
            if (!lengthMatches) {
                continue;
            }
            uas = d[6] == 6 && d[7] == MSC_PROTO_UAS && alts->Uas == NULL;
            if (uas) {
                alts->Uas = d;
            }
            if (uas || d[7] == MSC_PROTO_BOT) {
                iface = d;
                RdcuClUtSet(&pipes, 0, sizeof(pipes));
                if (uas) {
                    pipes.Config.Bytes[0] = 9;
                    pipes.Config.Bytes[1] = MSC_DT_CONFIG;
                    RdcuClUtCopy(pipes.Config.Bytes + 9, d, 9);
                    pipes.Config.Bytes[9] = 9;
                    pipes.Config.Length = 18;
                }
            }
        } else if (iface != NULL) {
            MscPipeDesc(&pipes, d, uas);
        }
    }
    if (iface != NULL) {
        MscRecordAlternate(&list[index[iface[2]] - 1], iface, &pipes);
    }
    probe->Complete = TRUE;
    *valid = lengthMatches;
    return TRUE;
}

static BOOLEAN MscProbeStops(RDCUCL_STATUS s)
{
    return (BOOLEAN)(s == RDCUCL_E_GONE || s == RDCUCL_E_CANCELLED || s == RDCUCL_E_KEPT);
}

static RDCUCL_INST *MscUasEnter(PVOID context)
{
    struct MscBinding *b = (struct MscBinding *)context;

    return b->Stopping || !RdcuClChHold(b->Host) ? NULL : b->Engine;
}

static void MscUasLeave(PVOID context)
{
    struct MscBinding *b = (struct MscBinding *)context;

    RdcuClChRelease(b->Host);
}

static void MscLunChanged(struct MscBinding *b, UCHAR lun)
{
    RDCUMS_UNIT_INFO info;
    RDCUMS_UNIT *unit;
    RDCUCL_TOKEN tok;
    ULONG i;

    for (i = 0; i < UsbScsiSlotCount; i++) {
        unit = UsbScsiSlotUnit((int)i);
        if (unit == NULL) {
            continue;
        }
        RdcuMsUnitInfo(unit, &info);
        /* UasParseReportLuns caps LUNs at 255, so the UCHAR comparison is exact. */
        if (info.Host == b->Host && info.Number == b->Mu.Lun[lun] && info.Removable) {
            tok = RdcuClLock(b->Host);
            RdcuMsTargetChanged(unit);
            RdcuClUnlock(b->Host, tok);
            return;
        }
    }
}

/* The pinned unit core folds recovery statuses into a generic SCSI error.
   Carry uncertainty beside the synchronous DOS request, keyed by its buffer.
   Internal commands issued during recovery have their own buffers. */
static SCSI_REQ *MscBlockWrite;
static BOOLEAN MscWriteUncertain;

int MscExecuteWrite(SCSI_REQ *req, int *uncertain)
{
    int done;

    MscBlockWrite = req;
    MscWriteUncertain = FALSE;
    done = UsbScsiExecute(req);
    MscBlockWrite = NULL;
    *uncertain = MscWriteUncertain;
    return done;
}

/* Only GOOD with all bytes moved proves completion. A refusal with no
   data moved can permit retry if it explicitly precedes execution. */
static BOOLEAN MscWriteMayHaveRun(const RDCUMS_XCMD *cmd, BOOLEAN admitted)
{
    RDCU_SCMD_SENSE sense;
    UCHAR response = cmd->SenseLength ? cmd->Sense[0] & 0x7F : 0;

    if (cmd->Status == RDCUUAS_SRB_SUCCESS && cmd->Transferred == cmd->DataLength) {
        return FALSE;
    }
    /* Final status can cancel data-out and the engine can then report
       zero bytes even when the target has already accepted a prefix. */
    if (admitted || cmd->Transferred != 0) {
        return TRUE;
    }
    if (cmd->Status == RDCUUAS_SRB_BUSY) {
        return FALSE;
    }
    if (cmd->ScsiStatus == 2 && (response == 0x70 || response == 0x72) &&
        RdcuScmdSense(cmd->Sense, cmd->SenseLength, &sense) &&
        (sense.Key == 6 || (sense.Key == 7 && sense.Asc == 0x27) ||
         (sense.Key == 2 && sense.Asc == 0x3A))) {
        return FALSE;
    }
    return TRUE;
}

static void MscUasCommand(void *context, RDCUMS_XCMD *cmd)
{
    struct MscBinding *b = (struct MscBinding *)context;
    void *data = cmd->Data;
    void *bounce = NULL;
    BOOLEAN watchWrite, admitted = FALSE;
    RDCUUAS_STATS stats;
    ULONG lunResets = 0, portResets = 0;

    cmd->Transferred = 0;
    cmd->ScsiStatus = 0;
    cmd->SenseLength = 0;
    cmd->Status = RDCUMS_S_NO_DEVICE;
    if (b->Stopping || RdcuClAcKept(b->Dev) || !RdcuClChHold(b->Host)) {
        return;
    }
    if (data != NULL && cmd->DataLength != 0) {
        if (cmd->DataLength > RDCUCL_AC_MAX_TRANSFER) {
            cmd->Status = RDCUMS_S_ERROR;
            RdcuClChRelease(b->Host);
            return;
        }
        /* The unit core serializes commands for this binding. */
        bounce = b->CommandData;
        if (cmd->Direction == RDCUMS_DIR_OUT) {
            rdcu_uas_copy(bounce, data, cmd->DataLength);
        }
        cmd->Data = bounce;
    }
    if (b->Units != NULL) {
        RdcuUasStats(b->Engine, &stats);
        lunResets = stats.Counters[RDCUUAS_CTR_LUN_RESETS];
        portResets = stats.Counters[RDCUUAS_CTR_PORT_RESETS];
    }
    watchWrite = (BOOLEAN)(MscBlockWrite != NULL && MscBlockWrite->Data == data &&
                           cmd->Cdb[0] == 0x2A);
    if (watchWrite && bounce != NULL) {
        (void)RdcuClAcWatchOut(b->Dev, bounce);
    }
    RdcuUasMuCommand(&b->Mu, cmd);
    if (watchWrite && bounce != NULL) {
        admitted = RdcuClAcWatchOut(b->Dev, NULL);
    }
    cmd->Data = data;
    if (watchWrite && (MscWriteMayHaveRun(cmd, admitted) || RdcuClAcKept(b->Dev))) {
        MscWriteUncertain = TRUE;
    }
    if (cmd->Status == RDCUMS_S_KEPT || RdcuClAcKept(b->Dev)) {
        b->Stopping = TRUE;
        if (bounce != NULL) {
            b->KeptData = bounce;
            b->CommandData = NULL;
        }
        /* The engine owns the private buffer and all late completions.
           The unit core can retire its own request and backing storage. */
        cmd->Status = RDCUMS_S_NO_DEVICE;
        cmd->Transferred = 0;
        RdcuClWakeWork(b->Host);
    } else {
        /* The bridge serializes commands. BUS_RESET after a new LUN reset
           attempt, without a port reset attempt, is its successful reset.
           Port resets invalidate all removable units via ResetEnd instead. */
        if (b->Units != NULL && cmd->Status == RDCUUAS_SRB_BUS_RESET) {
            RdcuUasStats(b->Engine, &stats);
            if (stats.Counters[RDCUUAS_CTR_LUN_RESETS] != lunResets &&
                stats.Counters[RDCUUAS_CTR_PORT_RESETS] == portResets) {
                MscLunChanged(b, cmd->Unit);
            }
        }
        if (bounce != NULL && cmd->Direction != RDCUMS_DIR_OUT &&
            cmd->Transferred <= cmd->DataLength) {
            rdcu_uas_copy(data, bounce, cmd->Transferred);
        }
    }
    RdcuClChRelease(b->Host);
}

ULONG RdcuMsXportLun(const RDCUMS_XPORT *transport, UCHAR unit)
{
    const struct MscBinding *b;

    if (transport->Command != MscUasCommand) {
        return unit;
    }
    b = (const struct MscBinding *)transport->Context;
    return b->Mu.Lun[unit];
}

static void MscStopUas(struct MscBinding *b)
{
    b->Stopping = TRUE;
    RdcuClChPeer(b->Host, NULL, NULL);
    if (b->Engine != NULL) {
        RdcuUasClass.Detach(b->Engine);
        b->Engine = NULL;
    }
    /* The adapter severs class callbacks at close. Any DMA still owned
       below it uses the adapter's separately retained bounce pages. */
    RdcuClMemFree(b->CommandData);
    b->CommandData = NULL;
    RdcuClMemFree(b->KeptData);
    b->KeptData = NULL;
    MscOwnSweep(b);
    RdcuClAcUasView(b->Dev, NULL);
}

static RDCUCL_STATUS MscStartUas(struct MscBinding *b, const RDCUCL_DEV_INFO *info)
{
    RDCUUAS_LUN_INFO luns;
    RDCUMS_XPORT transport;
    RDCUCL_STATUS s;

    RdcuClChSettingsClass(b->Host, &RdcuUasClass);
    MscOwnScope = b;
    s = RdcuUasClass.Attach(b->Host, b->Dev, b->Ifn, &b->Engine);
    MscOwnScope = NULL;
    if (RdcuClAcKept(b->Dev)) {
        return RDCUCL_E_KEPT;
    }
    if (s != RDCUCL_OK) {
        return s;
    }

    RdcuUasLunInfo(b->Engine, &luns);
    RdcuUasMuInit(&b->Mu, b->Host, MscUasEnter, MscUasLeave, b, &luns, &transport);
    transport.Vendor = RdcuClUtGet16(info->Device + 8);
    transport.Product = RdcuClUtGet16(info->Device + 10);
    transport.Command = MscUasCommand;
    transport.Context = b;
    /* These optional callbacks require the original RDCUUAS_MU context. */
    transport.WakeGeneration = NULL;
    transport.Qualification = NULL;
    RdcuClChPeer(b->Host, &RdcuUasClass, b->Engine);
    if (luns.Count == 0) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    RdcuUasUnitProbeBegin(b->Engine);
    s = RdcuMsAttachUsbOver(b->Host, b->Dev, b->Ifn, info->Device, &transport, &b->Units);
    /* The engine ends its timed-out command as NO_DEVICE when attach
       recovery gives up. Only the adapter can decide if BOT may follow. */
    if (RdcuUasUnitProbeEnd(b->Engine) && (s == RDCUCL_OK || s == RDCUCL_E_GONE)) {
        if (s == RDCUCL_OK) {
            RdcuMsClass.Detach(b->Units);
            b->Units = NULL;
        }
        return RDCUCL_E_FAILED;
    }
    return s;
}

static void MscLogBinding(ULONG ifn, ULONG protocol)
{
    const char *transport = protocol == MSC_PROTO_UAS ? "UAS" : protocol == MSC_PROTO_BOT ? "BOT" : "CBI";
    char line[64];

    RdcuClUtFormat(line, sizeof(line), "dos: storage: interface %02Xh, %s (protocol %02Xh)\n",
                   ifn, transport, protocol);
    RdcuClLogLine(line);
}

static RDCUCL_STATUS MscBind(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifn,
                             RDCUCL_INST **inst)
{
    RDCUCL_DEV_INFO info;
    struct MscAlternates alts;
    struct MscBinding *b;
    RDCU_U32 controller;
    BOOLEAN triedUas = FALSE, probedUas = FALSE, cleanNativeRefusal;
    RDCUCL_STATUS s;

    *inst = NULL;
    alts = *MscOffer;
    s = RdcuClDevInfo(dev, &info);
    if (s != RDCUCL_OK) {
        return s;
    }
    b = (struct MscBinding *)RdcuClMemAlloc(sizeof(*b));
    if (b == NULL) {
        return RDCUCL_E_NOMEM;
    }
    b->Host = host;
    b->Dev = dev;
    b->Ifn = ifn;
    controller = RDCU_CTL_CORE(RDCU_DEV_CTL(RdcuClChDev(host)))->Class;

    RdcuClAcWatchSelect(dev, TRUE);
    if (alts.HighBulk) {
        triedUas = TRUE;
        if (!rdcu_uas_pool_room() ||
            (b->CommandData = RdcuClMemAlloc(RDCUCL_AC_MAX_TRANSFER)) == NULL) {
            RdcuClLogLine("dos: storage: UAS pool allowance unavailable\n");
            s = RDCUCL_E_NOMEM;
        } else {
            probedUas = TRUE;
            b->UasConfig = alts.UasConfig;
            RdcuClAcUasView(dev, &b->UasConfig);
            s = MscStartUas(b, &info);
            if (RdcuClAcKept(dev)) {
                if (s == RDCUCL_OK) {
                    RdcuMsClass.Detach(b->Units);
                }
                s = RDCUCL_E_KEPT;
            }
        }
        if (s == RDCUCL_OK) {
            RdcuClAcWatchSelect(dev, FALSE);
            b->Alternate = alts.Uas[3];
            b->Protocol = MSC_PROTO_UAS;
            MscLogBinding(ifn, b->Protocol);
            *inst = (RDCUCL_INST *)b;
            return s;
        }
        MscStopUas(b);
        if (MscProbeStops(s) || !RdcuClAcMaySelect(dev)) {
            RdcuClLogLine("dos: storage: UAS refused, interface not settled\n");
            RdcuClMemFree(b);
            return MscProbeStops(s) ? s : RDCUCL_E_KEPT;
        }
    } else if (alts.Uas != NULL && info.Speed >= RDCUCL_SPEED_SUPER) {
        RdcuClLogLine("dos: storage: SuperSpeed UAS streams unavailable\n");
    }

    RdcuClChSettingsClass(host, &RdcuMsClass);
    s = RDCUCL_OK;
    if (alts.Bot != NULL) {
        b->BotAlt = alts.Bot[3];
        if (b->BotAlt != 0 || !RdcuClAcKnownDefault(dev)) {
            s = RdcuClAcBotView(dev, alts.Bot, alts.BotEndpoint);
            if (s == RDCUCL_OK) {
                s = RdcuClIfSelect(dev, ifn, b->BotAlt);
            }
        }
    } else if (alts.NativeProtocol == MSC_PROTO_CBI || alts.NativeProtocol == MSC_PROTO_CBI_INT) {
        if (!RdcuClAcKnownDefault(dev)) {
            s = RdcuClIfSelect(dev, ifn, 0);
        }
    } else if (alts.Uas != NULL) {
        s = RDCUCL_E_NOT_SUPPLIED;
        if (RdcuClAcSelectOwed(dev)) {
            s = RdcuClIfSelect(dev, ifn, 0) == RDCUCL_OK ?
                RDCUCL_E_NOT_SUPPLIED : RDCUCL_E_KEPT;
        }
    }
    /* The USB 2 device layer reports these refusals before SET_INTERFACE
       takes effect. xHCI's status can leave the interface unsettled. */
    cleanNativeRefusal = !probedUas && controller != RDCU_PCI_CLASS_XHCI &&
                         (s == RDCUCL_E_STALL || s == RDCUCL_E_NOBW || s == RDCUCL_E_NOMEM);
    if (MscProbeStops(s) || !RdcuClAcMaySelect(dev) ||
        (RdcuClAcSelectOwed(dev) && !cleanNativeRefusal)) {
        if (triedUas) {
            RdcuClLogLine("dos: storage: UAS refused, interface not settled\n");
        }
        RdcuClMemFree(b);
        return MscProbeStops(s) ? s : RDCUCL_E_KEPT;
    }
    if (triedUas) {
        RdcuClLogLine("dos: storage: UAS refused, interface settled\n");
    }
    RdcuClAcWatchSelect(dev, FALSE);
    if (s == RDCUCL_OK) {
        s = RdcuMsClass.Attach(host, dev, ifn, &b->Units);
        /* The native core can report a retained probe as a generic failure. */
        if (RdcuClAcKept(dev)) {
            if (s == RDCUCL_OK) {
                RdcuMsClass.Detach(b->Units);
            }
            s = RDCUCL_E_KEPT;
        } else if (s == RDCUCL_OK && !RdcuMsHasStandingUnit(b->Units)) {
            RdcuMsClass.Detach(b->Units);
            s = RDCUCL_E_NOT_SUPPLIED;
        }
    }
    if (s != RDCUCL_OK) {
        RdcuClMemFree(b);
        return s;
    }
    b->Alternate = (UCHAR)b->BotAlt;
    b->Protocol = alts.Bot != NULL ? MSC_PROTO_BOT : alts.NativeProtocol;
    MscLogBinding(ifn, b->Protocol);
    *inst = (RDCUCL_INST *)b;
    return RDCUCL_OK;
}

static void MscUnbind(RDCUCL_INST *inst)
{
    struct MscBinding *b = (struct MscBinding *)inst;

    b->Stopping = TRUE;
    RdcuMsClass.Detach(b->Units);
    MscStopUas(b);
    RdcuClMemFree(b);
}

static const RDCUCL_CLASS MscClass;

static ULONG MscWork(RDCUCL_INST *inst, ULONG *notBefore)
{
    struct MscBinding *b = (struct MscBinding *)inst;
    ULONG result = RDCUCL_WORK_IDLE;

    if (!b->Stopping && (b->Engine == NULL || !RdcuClAcKept(b->Dev))) {
        RdcuClChPeerTurn(b->Host);
    }
    if (b->Engine != NULL && (b->Stopping || RdcuClAcKept(b->Dev))) {
        b->Stopping = TRUE;
        RdcuClChDetach(&MscClass, RdcuClChDev(b->Host));
        return result;
    }
    if (RdcuClChHold(b->Host)) {
        result = RdcuMsClass.Work(b->Units, notBefore);
        RdcuClChRelease(b->Host);
    }
    return result;
}

static void MscDeferred(RDCUCL_INST *inst)
{
    struct MscBinding *b = (struct MscBinding *)inst;

    if (b->Engine != NULL) {
        RdcuUasClass.Deferred(b->Engine);
    } else if (RdcuMsClass.Deferred != NULL) {
        RdcuMsClass.Deferred(b->Units);
    }
}

static void MscResetBegin(RDCUCL_INST *inst)
{
    struct MscBinding *b = (struct MscBinding *)inst;

    if (b->Engine != NULL) {
        RdcuUasClass.ResetBegin(b->Engine);
    } else {
        RdcuMsClass.ResetBegin(b->Units);
    }
}

static RDCUCL_STATUS MscResetRestore(RDCUCL_INST *inst)
{
    struct MscBinding *b = (struct MscBinding *)inst;
    RDCUCL_STATUS s;

    if (b->Engine != NULL) {
        return RdcuUasClass.ResetRestore(b->Engine);
    }
    if (b->BotAlt != 0) {
        s = RdcuClIfSelect(b->Dev, b->Ifn, b->BotAlt);
        if (s != RDCUCL_OK) {
            return s;
        }
    }
    return RdcuMsClass.ResetRestore(b->Units);
}

static void MscResetEnd(RDCUCL_INST *inst, RDCUCL_STATUS s)
{
    struct MscBinding *b = (struct MscBinding *)inst;

    if (b->Engine != NULL) {
        /* Invalidate removable media before the engine pumps its queue.
           The unit hook does not wait for a command below this reset. */
        RdcuMsClass.ResetEnd(b->Units, s);
        RdcuUasClass.ResetEnd(b->Engine, s);
    } else {
        RdcuMsClass.ResetEnd(b->Units, s);
    }
}

static const RDCUCL_CLASS MscClass = {
    RDCUCL_CONTRACT_VERSION, "storage", NULL, 0, NULL, 0,
    MscBind, MscUnbind, MscWork, MscDeferred,
    MscResetBegin, MscResetRestore, MscResetEnd, NULL, NULL
};
BOOLEAN MscBound(RDCU_DEV *Dev)
{
    RDCUCL_HOST *h;

    for (h = RdcuClChNext(&MscClass, NULL); h != NULL; h = RdcuClChNext(&MscClass, h)) {
        if (Dev != NULL && RdcuClChDev(h) == Dev) {
            return TRUE;
        }
    }
    return FALSE;
}

/* The storage matrix reads the enumerated descriptors and the result of
   this device's probe together, keyed by its controller class and route.
   A socket's requested speed and a DOS drive letter cannot prove either. */
static void MscLogProbe(struct MscProbe *probe, const UCHAR *end, RDCU_U32 controller,
                        const struct MscBinding *binding)
{
    const RDCU_DEV_INFO *info = probe->Info;
    const UCHAR *d;
    char location[32], outcome[40], line[128];
    if (!probe->Complete || !probe->Uas) {
        return;
    }
    if (binding == NULL) {
        RdcuClUtFormat(outcome, sizeof(outcome), "unbound");
    } else {
        RdcuClUtFormat(outcome, sizeof(outcome), "bound %u/%u/%02x", binding->Ifn,
                       (ULONG)binding->Alternate, (ULONG)binding->Protocol);
    }
    RdcuClUtFormat(location, sizeof(location), "%x/%u/%x", controller, info->Port, info->Route);
    for (d = RdcuClUtNextDesc(info->Config, end); d != NULL; d = RdcuClUtNextDesc(d, end)) {
        if (!MscProbeStep(probe)) return;
        if (d[1] == MSC_DT_INTERFACE && d[0] >= 9 && d[5] == 8) {
            RdcuClUtFormat(line, sizeof(line),
                           "dos: storage: descriptor %s if %u alt %u subclass %02x protocol %02x endpoints %u\n",
                           location, (ULONG)d[2], (ULONG)d[3], (ULONG)d[6], (ULONG)d[7], (ULONG)d[4]);
            RdcuClLogLine(line);
        }
    }
    RdcuClUtFormat(line, sizeof(line), "dos: storage: probe %s device %04x:%04x speed %u descriptors %u %s%s\n",
                   location, (ULONG)RdcuClUtGet16(info->Device + 8),
                   (ULONG)RdcuClUtGet16(info->Device + 10), info->Speed, (ULONG)probe->Descriptors, outcome,
                   info->Speed >= RDCU_SPEED_SUPER ? " (SuperSpeed UAS streams unavailable)" : "");
    RdcuClLogLine(line);
}

RDCUCL_STATUS MscAttach(RDCU_HOST *Host, RDCU_DEV *Dev, const UCHAR *If, const UCHAR *End)
{
    RDCU_DEV_INFO info;
    struct MscProbe probe;
    struct MscAlternates *list, *candidate;
    UCHAR order[256];
    UCHAR index[256];
    RDCU_U32 controller;
    unsigned rank, i, count = 0, slots = 0;
    BOOLEAN valid, high;
    RDCUCL_HOST *bound = NULL;
    RDCUCL_STATUS s;

    (void)If;
    if (MscBound(Dev)) {
        return RDCUCL_E_BUSY;
    }
    s = RdcuClAcMapStatus(RdcuDevInfo(Dev, &info));
    if (s != RDCUCL_OK) return s;
    RdcuClUtSet(&probe, 0, sizeof(probe));
    probe.Dev = Dev;
    probe.Info = &info;
    RdcuClUtSet(index, 0, sizeof(index));
    if (!MscIndex(&probe, index, &slots)) return RDCUCL_E_GONE;
    if (slots == 0) return RDCUCL_E_NOT_SUPPLIED;
    list = (struct MscAlternates *)RdcuClMemAlloc(slots * sizeof(*list));
    if (list == NULL) return RDCUCL_E_NOMEM;
    if (!MscCollect(&probe, list, index, order, &count, &valid)) {
        RdcuClMemFree(list);
        return RDCUCL_E_GONE;
    }
    controller = RDCU_CTL_CORE(RDCU_DEV_CTL(Dev))->Class;
    high = valid && info.Speed == RDCUCL_SPEED_HIGH &&
           (controller == RDCU_PCI_CLASS_EHCI || controller == RDCU_PCI_CLASS_XHCI);
    RdcuMsSlAttachBegin();
    s = RDCUCL_E_NOT_SUPPLIED;
    for (rank = 0; rank < 2; rank++) {
        for (i = 0; i < count; i++) {
            if (RdcuClCbDeparted(Dev) || !MscProbeStep(&probe)) {
                s = RDCUCL_E_GONE;
                break;
            }
            candidate = &list[index[order[i]] - 1];
            candidate->HighBulk = high && candidate->HighBulk;
            if (candidate->HighBulk != (rank == 0)) continue;
            MscOffer = candidate;
            s = RdcuClChAttachCollected(&MscClass, Host, Dev, candidate->Default, &info, &bound);
            MscOffer = NULL;
            if (s == RDCUCL_OK || MscProbeStops(s)) break;
        }
        if (s == RDCUCL_OK || MscProbeStops(s)) break;
    }
    RdcuClMemFree(list);
    if (!RdcuClCbDeparted(Dev) && (s == RDCUCL_OK || s == RDCUCL_E_NOT_SUPPLIED)) {
        MscLogProbe(&probe, End, controller,
                    bound == NULL ? NULL : (struct MscBinding *)RdcuClChInst(bound));
    }
    /* after the core's attach: what its units' arrivals need of commands,
       outside every entry of the instance (rdcumsun.h) */
    RdcuMsSlAttachEnd();
    return s;
}

void MscDetach(RDCU_DEV *Dev)
{
    RdcuClChDetach(&MscClass, Dev);
    RdcuMsSlDetachEnd();
}

void MscLeft(RDCU_DEV *Dev)
{
    (void)Dev;
    RdcuMsSlDetachEnd();
}

/* The twin's service of the class (the instances' Work, a detach owed),
   the slots a detach owed let go told, then the slot layer's service */
void MscService(void)
{
    RDCUCL_HOST *h;
    struct MscBinding *b;

    /* A kept shared or management transfer need not end any command KEPT.
       Only class work can retire it, after the last caller has unwound. */
    for (h = RdcuClChNext(&MscClass, NULL); h != NULL; h = RdcuClChNext(&MscClass, h)) {
        b = (struct MscBinding *)RdcuClChInst(h);
        if (b != NULL && b->Engine != NULL && !b->Stopping && RdcuClAcKept(b->Dev)) {
            b->Stopping = TRUE;
            RdcuClWakeWork(h);
        }
    }
    RdcuClChService(&MscClass);
    RdcuMsSlDetachEnd();
    RdcuMsSlService();
}

void MscTick(void)
{
    RdcuClChTick(&MscClass);
}

RDCUCL_STATUS MscResetDevice(RDCU_DEV *Dev)
{
    RDCUCL_HOST *h;

    for (h = RdcuClChNext(&MscClass, NULL); h != NULL; h = RdcuClChNext(&MscClass, h)) {
        if (Dev != NULL && RdcuClChDev(h) == Dev) {
            return RdcuClChReset(h, RDCUCL_RESET_PORT);
        }
    }
    return RDCUCL_E_PARAM;
}

/* The slot layer's setting (RdcUsbStorageMaxDisks) through the host's
   function the twin was given */
ULONG RdcuMsSlConfig(const char *Name, ULONG Default)
{
    return RdcuClChSetting(Name, Default);
}

/* The binding's row (rdcuclcb.h): every mass storage interface (class
   08h, every subclass, as the seam's row USB_CLASS_MSC with USB_CLASS_ANY);
   the unit core answers the subclasses and protocols it does not take */
const RDCUCL_CB_ROW MscRow = {
    "storage", 0x08, RDCUCL_CB_ANY, MscAttach, NULL, MscLeft, MscService, MscTick, TRUE
};
