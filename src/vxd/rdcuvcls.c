/* Class binding for the Windows 3.1x image. */
#include "rdcuvsvc.h"
#include "rdcuclcb.h"
#include "rdcuvprt.h"
#include "rdcuhdsg.h"
#include "rdcukey.h"
#include "rdcumssc.h"
#include "rdcumsun.h"
#include "rdcvtime.h"
#include "rdcucore.h"
#include "rdcuplac.h"
#include "rdcuvdsk.h"
#include "rdcuspd.h"
#include "rdcuvapi.h"
#ifdef RDCU_WIN386_BT
int rdbt_bind_classes(void);        /* rdcuvbtg.c, design record 0054 */
#endif

static RDCUCL_STATUS storage_attach(RDCU_HOST *host, RDCU_DEV *dev,
                                    const UCHAR *iface, const UCHAR *end)
{
    RDCUCL_HOST *binding;
    RDCUCL_STATUS status;

    RdcuMsSlAttachBegin();
    status = RdcuClChAttach(&RdcuMsClass, 0, host, dev, iface, end, &binding);
    RdcuMsSlAttachEnd();
    return status;
}

static void storage_service(void)
{
    RdcuClChService(&RdcuMsClass);
    RdcuMsSlDetachEnd();
    RdcuMsSlService();
}

static void storage_tick(void)
{
    RdcuClChTick(&RdcuMsClass);
}

static void storage_left(RDCU_DEV *dev)
{
    (void)dev;
    RdcuMsSlDetachEnd();
}

static const RDCUCL_CB_ROW storage_row = {
    "storage", 8, 6, storage_attach, NULL, storage_left,
    storage_service, storage_tick, FALSE
};

/* each controller's bus, device and function, for a disk's place */
static struct {
    const RDCU_CTL *ctl;
    RDCU_U32 bdf;
} places[RDCU_VXD_CONTROLLERS];

/* The classes read their settings by name: DOS's, as handed over (RDHO_NAMED_LIST). */
static ULONG handed_setting(const char *name, ULONG fallback)
{
    static const struct { u8 id; const char *name; } named[] = {
#define RDHO_NAMED_NAME(n, key, text) { n, text },
        RDHO_NAMED_LIST(RDHO_NAMED_NAME)
#undef RDHO_NAMED_NAME
    };
    unsigned i, j, k;

    for (i = 0; i < sizeof(named) / sizeof(named[0]); ++i) {
        for (k = 0; name[k] && name[k] == named[i].name[k]; ++k)
            ;
        if (name[k] || named[i].name[k])
            continue;
        for (j = 0; j < RDHO_NAMED_MAX; ++j)
            if (rdcu_offered.named[j].id == named[i].id)
                return rdcu_offered.named[j].value;
        break;
    }
    return fallback;
}

/* Before the first class is asked anything: the storage core's set-up and the
   first controller's binding both come here. */
void rdcu_cls_settings(void)
{
    RdcuClChConfig(handed_setting);
}

/* The storage binding at a place of the class's list, which is what a slot's
   DevIndex names (RdcuMsSlDevice). */
RDCU_DEV *rdcu_storage_dev(unsigned index)
{
    RDCUCL_HOST *at = RdcuClChNext(&RdcuMsClass, NULL);

    for (; at != NULL && index; --index)
        at = RdcuClChNext(&RdcuMsClass, at);
    return at != NULL ? RdcuClChDev(at) : RDCU_NULL;
}

int rdcu_poll_bind_classes(RDCU_HOST *host, RDCU_CTL *ctl)
{
    rdcu_cls_settings();
    places[host->slot].ctl = ctl;
    places[host->slot].bdf = host->bdf;
    rdcu_vapi_hc(host);
    /* /SPEED:n, as DOS handed it over: half the percentage (rdcuspd.c). */
    rdcu_mspeed = (u8)(rdcu_offered.settings.pointer_speed / 2);
    /* A row not registered binds no device, as in DOS (record 0003, section
       6.3, and record 0002, section 4.8). */
    if ((!(rdcu_offered.settings.opts & RDHO_OPT_NOHID) &&
         RdcuClCbRegister(&HidRow) != RDCUCL_OK) ||
        (!(rdcu_offered.settings.opts & RDHO_OPT_NOMSC) &&
         RdcuClCbRegister(&storage_row) != RDCUCL_OK) ||
#ifdef RDCU_WIN386_BT
        !rdbt_bind_classes() ||
#endif
        RdcuClAcSetCtl(host, ctl) != RDCUCL_OK)
        return 0;
    rdcu_vpart_load();                  /* a part refused changes nothing of the core's */
    return 1;
}

void *RdcuMsSlLock(void) { return (void *)rdcv_lock_reserved(); }
void RdcuMsSlUnlock(void *token) { rdcv_unlock_reserved((u32)token); }
void RdcuMsSlWake(void) { rdcv_wake(); }

/* a binding's place in the class's list, 0xFF where it is not there */
UCHAR RdcuMsSlDevice(RDCUCL_HOST *host)
{
    RDCUCL_HOST *at = RdcuClChNext(&RdcuMsClass, NULL);
    UCHAR i;

    for (i = 0; at != NULL && i < 0xFF; ++i, at = RdcuClChNext(&RdcuMsClass, at))
        if (at == host)
            return i;
    return 0xFF;
}

int rdcu_cls_dev_bdf(RDCU_DEV *dev, RDCU_U32 *bdf)
{
    unsigned i;

    for (i = 0; i < RDCU_VXD_CONTROLLERS; ++i)
        if (places[i].ctl != RDCU_NULL && places[i].ctl == RDCU_DEV_CTL(dev)) {
            *bdf = places[i].bdf;
            return 1;
        }
    return 0;
}

RDCU_DEV *rdcu_storage_dev(unsigned index);

/* The place of a slot's device, whether or not the slot has a medium (record
   0010, section 24.4). Work stack. */
int rdcu_slot_place(int slot, RDCU_U32 *port, RDCU_U32 *route)
{
    SCSI_SLOT_INFO info;
    RDCU_DEV *dev;
    unsigned i;

    UsbScsiGetSlot(slot, &info);
    dev = info.DevIndex == 0xFF ? RDCU_NULL : rdcu_storage_dev(info.DevIndex);
    for (i = 0; dev != RDCU_NULL && i < RDCU_VXD_CONTROLLERS; ++i)
        if (places[i].ctl != RDCU_NULL && places[i].ctl == RDCU_DEV_CTL(dev))
            return rdcu_place(dev, places[i].bdf, port, route);
    return 0;
}

/* Work stack, and no wait: the list is the one the slot's answer names. */
int rdcu_stor_place(int slot, RDCU_U32 generation, RDCU_U32 *port, RDCU_U32 *route)
{
    SCSI_SLOT_INFO info;

    UsbScsiGetSlot(slot, &info);
    if (!info.Present || info.MediaGen != generation)
        return 0;
    return rdcu_slot_place(slot, port, route);
}

ULONG RdcuMsSlConfig(const char *name, ULONG fallback)
{
    return RdcuClChSetting(name, fallback);
}

/* OsScsiMediaChange is the disks' (src/dos/rdcustor.c). */

/* OsMouseInput and plat_key are the live input host's (src/win386/rdcuvinp.c),
   behind its admission gate (record 0010, section 22.10). */
