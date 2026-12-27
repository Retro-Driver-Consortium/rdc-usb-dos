/* Intel 7, 8 and 9 series port routing in Windows 3.1x, by the rule the DOS
   driver has (record 0002, section 4.47.6; record 0010, section 6.8): DOS's
   stop at Windows' start puts the routing back as the firmware left it, so this
   host binds the core's switchover to each xHCI controller it starts, unless
   /NOROUTE. The core applies it at the start and restores it at a proven stop,
   so that DOS takes its own baseline again after Windows. */
#include "rdcuvsvc.h"
#include "rdcuxhc.h"
#include "rdcupsw.h"

typedef struct {
    RDCU_PSW_IO io;
    RDCU_PSW_STATE state;
    int retired;            /* the function has gone: its routes are not touched */
} VXD_PSW;

static VXD_PSW routes[RDCU_VXD_CONTROLLERS];

static RDCU_STATUS psw_read(void *context, RDCU_U32 offset,
                            RDCU_U32 *value, RDCU_U32 *moved)
{
    return RdcuSvcPciRead(context, offset, value, 4, moved);
}

static RDCU_STATUS psw_write(void *context, RDCU_U32 offset,
                             RDCU_U32 value, RDCU_U32 *moved)
{
    return RdcuSvcPciWrite(context, offset, &value, 4, moved);
}

/* The core supplies serialized work context and the halt or fence proof. */
static RDCU_STATUS psw_hook(void *context, RDCU_U32 phase)
{
    VXD_PSW *psw = context;
    RDCU_STATUS status;

    if (phase == RDCU_XHCI_PSW_GONE) {
        psw->retired = 1;
        return RDCU_OK;
    }
    if (psw->retired)
        return RDCU_E_GONE;
    if (phase == RDCU_XHCI_PSW_APPLY) {
        status = RdcuPswApply(&psw->io, &psw->state, 0);
    } else if (phase == RDCU_XHCI_PSW_REAPPLY) {
        status = RdcuPswReapply(&psw->io, &psw->state, 0);
    } else if (phase == RDCU_XHCI_PSW_RESTORE) {
        psw->io.HaltedOrFenced = RDCU_TRUE;
        status = RdcuPswRestore(&psw->io, &psw->state, 0);
        psw->io.HaltedOrFenced = RDCU_FALSE;
    } else {
        return RDCU_E_PARAM;
    }
    if (status == RDCU_E_GONE)
        psw->retired = 1;
    else if (status != RDCU_OK)
        rdcv_log("USB port routing failed\n");
    return status;
}

/* A route written and not put back: the core's stop answers the halt alone,
   so the stop asks here before it destroys the controller. */
int rdcu_vpsw_owed(const RDCU_HOST *host)
{
    const VXD_PSW *psw = &routes[host->slot];

    return !psw->retired && psw->state.Pending != 0;
}

/* Work stack, after the controller is created and before its start, while
   the offer's row is this host's. A refusal leaves the routing alone, as in
   DOS. */
void rdcu_vpsw_bind(RDCU_HOST *host, RDCU_CTL *ctl)
{
    VXD_PSW *psw = &routes[host->slot];
    RDCU_PSW_ID id;
    u8 bus = (u8)(host->bdf >> 8), dev = (u8)((host->bdf >> 3) & 31), fn = (u8)(host->bdf & 7);

    if (rdcu_offered.settings.opts & RDHO_OPT_NOROUTE)
        return;
    id.VendorDevice = rdcv_pci_read(bus, dev, fn, 0x00, 4);
    id.Class = rdcv_pci_read(bus, dev, fn, 0x08, 4) >> 8;
    id.Subsystem = rdcv_pci_read(bus, dev, fn, 0x2C, 4);
    if (!RdcuPswEligible(&id))
        return;
    psw->io.Context = host;
    psw->io.Read = psw_read;
    psw->io.Write = psw_write;
    if (RdcuXhciPswBind(ctl, psw_hook, psw) != RDCU_OK)
        rdcv_log("USB port routing not bound\n");
}
