/* Intel port routing in the Windows 3.1x host (src/vxd/rdcuvpsw.c) with the
   core's own switchover (rdcupsw.c), on a fake configuration space: bound
   where DOS would bind, applied at a start and restored at a proven stop. */
#include <stdio.h>
#include <string.h>

#include "rdcuvpsw.c"

RDHO_TABLES rdcu_offered;

static u32 cfg[64];
static unsigned writes, binds;
static RDCU_STATUS (*hook)(void *, RDCU_U32);
static void *hook_context;
static int refuse_bind;

#define USB2_ROUTE (0xD0 / 4)
#define USB2_MASK  (0xD4 / 4)
#define USB3_ROUTE (0xD8 / 4)
#define USB3_MASK  (0xDC / 4)

u32 rdcv_pci_read(u8 bus, u8 dev, u8 fn, u32 off, int size)
{
    (void)bus; (void)dev; (void)fn; (void)size;
    return cfg[off / 4];
}

RDCU_STATUS RdcuSvcPciRead(RDCU_HOST *host, RDCU_U32 offset, void *buffer,
                           RDCU_U32 length, RDCU_U32 *moved)
{
    (void)host;
    memcpy(buffer, &cfg[offset / 4], length);
    *moved = length;
    return RDCU_OK;
}

RDCU_STATUS RdcuSvcPciWrite(RDCU_HOST *host, RDCU_U32 offset, const void *buffer,
                            RDCU_U32 length, RDCU_U32 *moved)
{
    (void)host;
    ++writes;
    memcpy(&cfg[offset / 4], buffer, length);
    *moved = length;
    return RDCU_OK;
}

RDCU_STATUS RdcuXhciPswBind(RDCU_CTL *ctl, RDCU_STATUS (*fn)(void *, RDCU_U32), void *context)
{
    (void)ctl;
    if (refuse_bind)
        return RDCU_E_REFUSED;
    ++binds;
    hook = fn;
    hook_context = context;
    return RDCU_OK;
}

#ifdef __GNUC__
void rdcv_log(const char *line) { (void)line; }
#endif

static int failures;

static void check(int ok, const char *what)
{
    if (!ok) {
        printf("FAIL %s\n", what);
        ++failures;
    }
}

static RDCU_HOST host_of[RDCU_VXD_CONTROLLERS];

static void bind(unsigned slot, u32 vendor_device, u32 opts)
{
    RDCU_HOST *hosts = host_of;

    memset(cfg, 0, sizeof(cfg));
    cfg[0] = vendor_device;
    cfg[2] = 0x0C033004UL;
    cfg[0x2C / 4] = 0x12345678UL;
    cfg[USB2_MASK] = 0x3FFF;
    cfg[USB3_MASK] = 0x3F;
    rdcu_offered.settings.opts = opts;
    hosts[slot].slot = slot;
    hook = 0;
    writes = binds = 0;
    rdcu_vpsw_bind(&hosts[slot], (RDCU_CTL *)&hosts[slot]);
}

int main(void)
{
    bind(0, 0x8C318086UL, RDHO_OPT_NOROUTE);
    check(!binds, "/NOROUTE binds nothing");
    bind(0, 0x8C311234UL, 0);
    check(!binds, "another vendor's controller is not bound");
    refuse_bind = 1;
    bind(0, 0x8C318086UL, 0);
    check(!writes, "a refused binding writes nothing");
    refuse_bind = 0;
    bind(0, 0x8C318086UL, 0);
    check(binds == 1 && !writes, "an Intel xHCI is bound and nothing is written yet");
    if (!hook) {
        printf("pswmod: %d failures\n", failures + 1);
        return 1;
    }
    cfg[USB2_ROUTE] = 3;            /* the firmware's baseline, partly on xHCI */
    check(hook(hook_context, RDCU_XHCI_PSW_APPLY) == RDCU_OK &&
          cfg[USB2_ROUTE] == 0x3FFF && cfg[USB3_ROUTE] == 0x3F, "the start routes the ports to xHCI");
    check(rdcu_vpsw_owed(&host_of[0]), "a route written is owed");
    check(hook(hook_context, RDCU_XHCI_PSW_RESTORE) == RDCU_OK && !rdcu_vpsw_owed(&host_of[0]) &&
          cfg[USB2_ROUTE] == 3 && cfg[USB3_ROUTE] == 0, "the stop puts the firmware's routing back");
    check(hook(hook_context, RDCU_XHCI_PSW_APPLY) == RDCU_OK && cfg[USB2_ROUTE] == 0x3FFF,
          "a second start applies again");
    cfg[USB2_ROUTE] = 0;            /* a resume's firmware */
    check(hook(hook_context, RDCU_XHCI_PSW_REAPPLY) == RDCU_OK && cfg[USB2_ROUTE] == 0x3FFF,
          "a resume routes again");
    writes = 0;
    check(hook(hook_context, RDCU_XHCI_PSW_GONE) == RDCU_OK &&
          hook(hook_context, RDCU_XHCI_PSW_RESTORE) == RDCU_E_GONE && !writes,
          "a function that has gone is not written to");
    printf("pswmod: %d failures\n", failures);
    return failures != 0;
}
