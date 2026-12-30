/* rdcuvapi.c - the enhanced mode VxD's side of the programming interface's
   functions for the USB tree and safe removal (design record 0010, section 24):
   the devices the core presented, and the host's functions of rdcuapic.h that
   src/common/rdcuapi.c asks for them.

   Written new in rdc-usb-dos; not from WINUSB. All of it runs on the work
   stack, where the upcalls that change the table run too, and waits for nothing
   but a sector read and a removal: one answer is of one moment. */
#include <stddef.h>
#include <string.h>
#include "rdcuho.h"
#include "rdcuvsvc.h"
#include "rdcuvexe.h"
#include "rdcuclcb.h"
#include "rdcuhdsg.h"
#include "rdcumssc.h"
#include "rdcumssg.h"
#include "rdcucore.h"
#include "rdcvtime.h"
#include "rdcvcpu.h"
#include "rdcublk.h"
#include "rdcuvdsk.h"
#include "rdcuvapi.h"
/* rdcuhost.h's two status names are rdcuapi.h's answer codes here */
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapic.h"

/* rdcuos.c's reasons a controller was left, carried in the offer's row */
#define VAPI_HW_TAKEN           0
#define VAPI_HW_LOADER          7
#define VAPI_HW_BOOTDISK        RDCU_HCW_BOOTDISK

#define HCC_UHCI                0
#define HCC_OHCI                1
#define HCC_EHCI                2
#define HCC_XHCI                3

#include "rdcuvids.c"           /* the device table, its ids and generations */

static const RDCU_HOST *hosts[RDCU_VXD_CONTROLLERS];
static const volatile RDHO_BLOCK *offered_block;

/* src/vxd/rdcuvcls.c and the storage files (src/dos/rdcustor.c) */
int rdcu_stor_same_dev(u32 a, u32 b);
int rdcu_stor_remove(u32 dev);
void rdcu_stor_unsaid(void);
u32 rdcu_stor_slots(u32 dev, u32 *uas);
int rdcu_stopped_dev(u32 dev);
int rdcu_disk_slot(const struct blkdev *d);
int rdcu_slot_bios(int slot);

void rdcu_vapi_hc(RDCU_HOST *host)
{
    rdcu_stor_same = vapi_same_dev;     /* before any removal: a controller's classes are bound */
    if (host->slot < RDCU_VXD_CONTROLLERS) hosts[host->slot] = host;
}

/* the storage class's place of a device; FFh: not a storage device */
static u32 storage_index(const RDCU_DEV *d)
{
    u32 k;
    for (k = 0; k < 0xFF; k++)          /* the numbers have gaps where a device left */
        if (d != RDCU_NULL && rdcu_storage_dev(k) == d) return k;
    return 0xFF;
}

static u16 disk_dev(const struct blkdev *d)
{
    SCSI_SLOT_INFO si;
    int slot = rdcu_disk_slot(d);
    if (slot < 0) return 0;
    UsbScsiGetSlot(slot, &si);
    return si.DevIndex == 0xFF ? 0 : (u16)id_of(rdcu_storage_dev(si.DevIndex));
}

#define TR_DEVS         VAPI_DEVS
#define tr_dev(i)       (devs[i].dev)
#define tr_on(i, h)     (devs[i].dev != RDCU_NULL && devs[i].host == (h))
#include "rdcuapiv.c"

static void dev_node(struct rdcu_usbnode *o, u32 id, const RDCU_DEV_INFO *di, const struct RdcuHost *host)
{
    RDCU_DEV *d = dev_of(id);
    const RDCU_U8 *dd = di->Device;
    u32 uas = 0, k = storage_index(d), f = d != RDCU_NULL ? HidFunction(d) : 0;
    dev_fill(o, id, di, rdcu_offered.pci[host->row].type);
    if (k != 0xFF) {
        o->luns = (u8)rdcu_stor_slots(k, &uas);
        o->driver = (u8)(uas ? RDCU_UD_UAS : RDCU_UD_BOT);
    } else {
        o->driver = (u8)(dd[4] == 0x09 ? RDCU_UD_HUB : f & HIDSG_F_KEYBOARD ? RDCU_UD_KBD :
                         f & HIDSG_F_TABLET ? RDCU_UD_TABLET : f & HIDSG_F_MOUSE ? RDCU_UD_MOUSE : RDCU_UD_NONE);
    }
    letters_of(id, o->letters, sizeof(o->letters));
    if (k != 0xFF && !o->letters[0] && rdcu_stopped_dev(k)) o->portstatus |= RDCU_PS_SAFE;
    serial_of(o->serial, sizeof(o->serial), di->Serial, di->SerialLength);
}

unsigned rdcu_api_tree(struct rdcu_usbnode *out, unsigned max)
{
    struct walk w;
    u32 i;
    w.out = out;
    w.max = max;
    w.n = 0;
    for (i = 0; i < RDCU_VXD_CONTROLLERS; i++) {
        const RDCU_HOST *h = hosts[i];
        const RDHO_PCI *row;
        struct rdcu_usbnode *o;
        if (h == NULL) continue;
        row = &rdcu_offered.pci[h->row];
        o = place(&w);
        if (o != NULL) {
            o->type = RDCU_UN_HC;
            o->id = (u16)(RDCU_ID_HC | i);
            o->hctype = hctype_of(row->type);
            o->pciloc = h->bdf;
            o->vid = row->vendor;
            o->pid = row->device;
            o->irq = (u8)rdcv_pci_read(h->bdf >> 8, (h->bdf >> 3) & 31, h->bdf & 7, 0x3C, 1);
            if (o->irq == 0 || o->irq > 15) o->irq = 0xFF;
            o->mmio = row->type == HCC_UHCI ? row->bar[4] & ~3UL : row->bar[0] & ~15UL;
        }
        dev_children(&w, h, RDCU_NULL, RDCU_ID_HC | i, 1);
    }
    return (unsigned)w.n;
}

unsigned rdcu_api_tbt(struct rdcu_tbnode *out, unsigned max)
{
    (void)out; (void)max;
    return 0;                       /* no Thunderbolt host interface is served here */
}

/* every USB controller the DOS driver found, from the offer's rows */
unsigned rdcu_api_hcs(struct rdcu_hc *out, unsigned max)
{
    u32 i, k, n = offered_block != NULL ? offered_block->header.pci_count : 0;
    if (n > RDHO_PCI_MAX) n = RDHO_PCI_MAX;
    for (i = 0; out != NULL && i < n && i < max; i++) {
        const RDHO_PCI *row = &rdcu_offered.pci[i];
        struct rdcu_hc *o = &out[i];
        u32 bar = row->type == HCC_UHCI ? row->bar[4] : row->bar[0];
        u32 why = row->reserved[0], hi = 0;
        if (!(bar & 1) && ((bar >> 1) & 3) == 2) hi = row->bar[1];
        o->type = (u8)(row->type + 1);
        o->pciloc = row->bdf;
        o->vid = row->vendor;
        o->did = row->device;
        o->irq = (u8)rdcv_pci_read(row->bdf >> 8, (row->bdf >> 3) & 31, row->bdf & 7, 0x3C, 1);
        if (o->irq == 0 || o->irq > 15) o->irq = 0xFF;
        o->base = bar & ((bar & 1) ? ~3UL : ~0xFUL);
        o->base_hi = hi;
        o->ehci = 0xFF;
        o->node = 0xFF;
        o->why = (u8)(why == VAPI_HW_LOADER ? VAPI_HW_TAKEN : why);
        for (k = 0; k < RDCU_VXD_CONTROLLERS; k++)
            if (hosts[k] != NULL && hosts[k]->row == i) o->node = (u8)k;
        o->state = (u8)(o->node != 0xFF ? RDCU_HC_SERVED :
                        why == VAPI_HW_LOADER || row->disposition == RDHO_LEFT_OFF ? RDCU_HC_KEPTOFF :
                        why == VAPI_HW_BOOTDISK ? RDCU_HC_BIOS :
                        why != VAPI_HW_TAKEN ? RDCU_HC_SWITCH :
                        hi != 0 ? RDCU_HC_ABOVE4G : RDCU_HC_NOTTAKEN);
    }
    return (unsigned)n;
}

void rdcu_api_input(struct rdcu_input *in)
{
    u32 i, n = 0, b;
    in->keyboards = (u8)HidKeyboardCount();
    in->pointers = (u8)HidMouseCount();
    for (i = 0; i < VAPI_DEVS && n < RDCU_IN_MAXDEV; i++) {
        u8 k = 0;
        if (devs[i].dev == RDCU_NULL) continue;
        b = HidFunction(devs[i].dev);
        if (b & HIDSG_F_KEYBOARD) k |= RDCU_IN_KBD;
        if (b & HIDSG_F_MOUSE) k |= RDCU_IN_MOUSE;
        if (b & HIDSG_F_TABLET) k |= RDCU_IN_TABLET;
        if (!k) continue;
        in->dev[n].id = (u16)(i + 1);
        in->dev[n].kinds = k;
        n++;
    }
    in->ndev = (u8)n;
    in->speed = rdcu_offered.settings.pointer_speed;
}

#define VAPI_CD                 5       /* a slot's device type */

unsigned short rdcu_vapi_look(u32 id, u32 *drives, u32 *gen)
{
    RDCU_DEV *d = dev_of(id);
    SCSI_SLOT_INFO si;
    u32 i, k;

    *drives = *gen = 0;
    if (d == RDCU_NULL) return RDCU_E_NODEV;
    k = storage_index(d);
    if (k == 0xFF) return RDCU_E_BADFN;
    for (i = 0; i < UsbScsiSlotCount && i < SCSI_MAX_SLOTS; i++) {
        UsbScsiGetSlot((int)i, &si);
        if (si.DevIndex == 0xFF || !rdcu_stor_same_dev(si.DevIndex, k)) continue;
        if (rdcu_slot_bios((int)i)) return RDCU_E_DENIED;
        /* a CD or DVD unit at all: the class does not watch it for a disc put in
           (MediaReady may be stale), and a drive of DOS's CD extensions may take
           it at any moment */
        if (si.DeviceType == VAPI_CD) *drives |= RDCU_VAPI_UNTOLD;
    }
    if (cb != NULL)
        for (i = 0; i < cb->nunits && i < WIN_MAXUNITS; i++) {
            const struct blkdev *disk;
            if (!(cb->units[i].state & US_PRESENT) || cb->units[i].disk == 0xFF) continue;
            disk = blk_get(cb->units[i].disk);
            if (disk != NULL && disk_dev(disk) == id && cb->firstdrive + i < 26)
                *drives |= 1UL << (cb->firstdrive + i);
        }
    *gen = gen_of(id);
    return RDCU_E_OK;
}

/* RDCU_FN_USBEJECT, after the caller's looks (rdcuvdsk.c): arg2 the generation
   the first look gave, so that nothing but that device is stopped */
unsigned short rdcu_api_eject(unsigned long id)
{
    RDCU_DEV *d = dev_of((u32)id);
    u32 k = d != RDCU_NULL ? storage_index(d) : 0xFF;
    int r;
    if (d == RDCU_NULL) return RDCU_E_NODEV;
    if (k == 0xFF) return RDCU_E_BADFN;
    r = rdcu_stor_remove(k);
    if (r == RDCU_STOR_FULL) return RDCU_E_EJECT_FULL;
    return (unsigned short)(r == USB_OK ? RDCU_E_OK : r == USB_ERR_PARAM ? RDCU_E_BADFN :
                            r == USB_ERR_BUSY ? RDCU_E_DENIED : r == USB_ERR_NODEV ? RDCU_E_NODEV : RDCU_E_IO);
}

/* the last removal's failure reached nobody (record 0002, section 4.55) */
void rdcu_vapi_unheard(void) { rdcu_stor_unsaid(); }

/* rdcuej.c's two questions of its host */
u32 rdcu_dev_gen(u32 dev)
{
    return gen_of(id_of(rdcu_storage_dev(dev)));
}

void rdcu_usb_pass(void)         /* rdcuosn.h's UsbWorkerIteration */
{
    RdcuClCbService();
}

/* The kept answer of the DOS driver, which the caller's buffer holds, with what
   has changed since: the devices, the controllers, the disks and the units. The
   state stays RDCU_ST_WINDOWS. */
static unsigned short info(struct rdcu_apireq *r, unsigned char *buf)
{
    struct rdcu_info in;
    u32 i, n = 0, m = r->buflen < sizeof(in) ? r->buflen : sizeof(in);

    if (buf == NULL || m == 0) return RDCU_E_SMALL;
    memset(&in, 0, sizeof(in));
    memcpy(&in, buf, m);
    for (i = 0; i < VAPI_DEVS; i++)
        if (devs[i].dev != RDCU_NULL) n++;
    in.devices = (u8)n;
    for (n = 0, i = 0; i < RDCU_VXD_CONTROLLERS; i++)
        if (hosts[i] != NULL) n++;
    in.hc_served = (u8)n;
    in.disks = (u8)blk_count();
    if (cb != NULL) {
        in.first_drive = cb->firstdrive;
        in.units = cb->nunits;
    }
    in.keyboards = (u8)HidKeyboardCount();
    in.pointers = (u8)HidMouseCount();
    memcpy(buf, &in, m);
    r->retlen = m;
    return RDCU_E_OK;
}

unsigned short rdcu_vapi_call(const volatile RDHO_BLOCK *block, struct rdcu_apireq *r, void *buf)
{
    u32 drives, gen;
    unsigned short st;

    offered_block = block;
    if (r->fn == RDCU_FN_INFO) {
        r->retlen = 0;
        return info(r, (unsigned char *)buf);
    }
    if (r->fn == RDCU_FN_USBEJECT) {
        st = rdcu_vapi_look(r->arg0, &drives, &gen);
        r->retlen = 0;
        if (st != RDCU_E_OK) return st;
        if (gen != r->arg2) return RDCU_E_NODEV;
        if (drives & RDCU_VAPI_UNTOLD) {        /* a disc found since the first look */
            r->retlen = RDCU_EJECT_UNKNOWN;
            return RDCU_E_DENIED;
        }
        r->arg2 = 0;                /* the driver's own word, not the caller's */
    }
    return rdcu_api_call(r, buf);
}
