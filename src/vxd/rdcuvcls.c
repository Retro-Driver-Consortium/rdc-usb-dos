/* Class binding for the Windows 3.1x image. */
#include "rdcuvsvc.h"
#include "rdcuclcb.h"
#include "rdcuvprt.h"
#include "rdcuhdsg.h"
#include "rdcukey.h"
#include "rdcucore.h"
#include "rdcuspd.h"
#include "rdcuvapi.h"
#ifdef RDCU_WIN386_BT
int rdbt_bind_classes(void);        /* rdcuvbtg.c, design record 0054 */
#endif

/* each controller's bus, device and function, for a disk's place */
static struct {
    const RDCU_CTL *ctl;
    RDCU_U32 bdf;
} places[RDCU_VXD_CONTROLLERS];

static int same_name(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

/* The classes read their settings by name: DOS's, as handed over (RDHO_NAMED_LIST,
   and record 0046, section 9.8, for the choice of a disk's transport: the BIOS
   disk rule of section 9.4 has nothing to compare with here, what DOS kept on
   Bulk-Only being held by its place, rdcu_uas_hold_bot). */
static ULONG handed_setting(const char *name, ULONG fallback)
{
    static const struct { u8 id; const char *name; } named[] = {
#define RDHO_NAMED_NAME(n, key, text) { n, text },
        RDHO_NAMED_LIST(RDHO_NAMED_NAME)
#undef RDHO_NAMED_NAME
    };
    unsigned i, j;

    if (same_name(name, "RdcUsbDosNoUas"))
        return (rdcu_offered.settings.uas_flags & RDHO_UAS_OFF) != 0;
    if (same_name(name, "RdcUsbDosBotDrive"))
        return rdcu_offered.settings.uas_bot_drive;
    if (same_name(name, "RdcUsbDosUasBiosDisks"))
        return 1;
    for (i = 0; i < sizeof(named) / sizeof(named[0]); ++i) {
        if (!same_name(name, named[i].name))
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
        (!(rdcu_offered.settings.opts & RDHO_OPT_NOMSC) && !rdcu_vmsc_bind(host, ctl)) ||
#ifdef RDCU_WIN386_BT
        !rdbt_bind_classes() ||
#endif
        RdcuClAcSetCtl(host, ctl) != RDCUCL_OK)
        return 0;
    rdcu_vpart_load();                  /* a part refused changes nothing of the core's */
    return 1;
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

/* OsScsiMediaChange is the disks' (src/dos/rdcustor.c). */

/* OsMouseInput and plat_key are the live input host's (src/win386/rdcuvinp.c),
   behind its admission gate (record 0010, section 22.10). */
