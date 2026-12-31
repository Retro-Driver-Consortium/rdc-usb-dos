/* rdcuapiv.c - the views of the programming interface every host answers alike
   (design record 0007, section 12; design record 0010, section 24): the walk of
   the tree, a device's descriptors, the disks, their reads, the units and the
   BIOS disks. Compiled as part of rdcuapid.c and of src/vxd/rdcuvapi.c, which
   give it before including it:

     TR_DEVS                  the places of the host's device table
     tr_dev(i)                the device at place i, RDCU_NULL none
     tr_on(i, host)           whether place i holds a device of this controller
     dev_of(id)               the device whose id is id (its place plus 1)
     dev_node(o, id, di, h)   a device's node: dev_fill, then what the host knows
     disk_dev(d)              the id of the device a disk of the block layer is on
*/

/* a node's place: written where out has room, counted always */
struct walk {
    struct rdcu_usbnode *out;
    u32 max, n;
};

static struct rdcu_usbnode *place(struct walk *w)
{
    struct rdcu_usbnode *o = w->out != NULL && w->n < w->max ? &w->out[w->n] : NULL;
    w->n++;
    return o;
}

static void str_copy(char *d, const char *s, u32 n)
{
    u32 i;
    for (i = 0; i + 1 < n && s[i]; i++) d[i] = s[i];
    d[i] = 0;
}

/* the drive letters of the disks whose USB device is id, from the units DOS was
   given, as WINUSB's blk_find_unit_letter finds them */
static u32 letters_of(u32 id, char *out, u32 max)
{
    u32 k, n = 0;
    struct blkdev *d;
    if (cb == NULL) return 0;
    for (k = 0; k < cb->nunits && k < WIN_MAXUNITS && n < max; k++) {
        if (!(cb->units[k].state & US_PRESENT) || cb->units[k].disk == 0xFF) continue;
        d = blk_get(cb->units[k].disk);
        if (d != NULL && disk_dev(d) == id) out[n++] = (char)('A' + cb->firstdrive + k);
    }
    return n;
}


/* ---- the tree (RDCU_FN_USBTREE) ---- */

/* the deepest the tree is walked, USB_MAX_DEPTH + 2 as the seam's ports() had it */
#define RDCU_TREE_DEPTH 7

static u8 hctype_of(u32 type)
{
    return (u8)(type == HCC_UHCI ? RDCU_HCT_UHCI : type == HCC_OHCI ? RDCU_HCT_OHCI :
                type == HCC_EHCI ? RDCU_HCT_EHCI : RDCU_HCT_XHCI);
}

static u16 g16(const RDCU_U8 *p)
{
    return (u16)(p[0] | (u16)p[1] << 8);
}

/* the serial number's string descriptor (its length, its type, then UTF-16LE
   codes) to ASCII, as the seam's UsbCheckDeviceStrings left it */
static void serial_of(char *out, u32 n, const RDCU_U8 *s, RDCU_U32 len)
{
    u32 i, k = 0;
    if (s == RDCU_NULL || len < 2 || s[1] != 0x03) return;
    for (i = 2; i + 1 < len && k + 1 < n; i += 2) {
        u16 c = (u16)(s[i] | (u16)s[i + 1] << 8);
        if (c == 0) break;
        out[k++] = (char)(c & 0x7F);
    }
    out[k] = 0;
}

static void dev_node(struct rdcu_usbnode *o, u32 id, const RDCU_DEV_INFO *di, const struct RdcuHost *host);

/* the fields of a device's node every host fills alike: the descriptor's ids and
   class, the speed, the configuration's counts */
static void dev_fill(struct rdcu_usbnode *o, u32 id, const RDCU_DEV_INFO *di, u32 hctype)
{
    const RDCU_U8 *dd = di->Device;
    o->type = RDCU_UN_DEV;
    o->id = (u16)id;
    o->speed = (u8)di->Speed;
    o->vid = g16(dd + 8);
    o->pid = g16(dd + 10);
    o->bcd = g16(dd + 12);
    o->bcdusb = g16(dd + 2);
    o->cls = dd[4];
    o->sub = dd[5];
    o->proto = dd[6];
    if (di->Config != RDCU_NULL && di->ConfigLength >= 9) {
        o->iface_count = di->Config[4];
        /* the configuration's value */
        o->config = di->Config[5];
        o->maxpower = (u16)(di->Config[8] * (di->Speed >= RDCU_SPEED_SUPER ? 8 : 2));
    }
#if RDCU_CONTRACT_MINOR >= 51
    o->addr = (u8)di->Address;          /* 0: the core does not know it */
#endif
    o->hctype = hctype_of(hctype);
    o->portstatus = RDCU_PS_CONNECT | RDCU_PS_ENABLE | RDCU_PS_POWER |
                    ((u32)RDCU_PST_ACTIVE << RDCU_PS_STATE_SHIFT);
}

/* the nearest of a device's hubs, from the one it is on up, that the host's
   table holds; RDCU_NULL where none is. The core keeps a hub as its own and
   presents none (rdc-usb-core's rdcudev.c), so a device behind a hub hangs
   from the nearest presented one, or from the controller (section 4.47.3) */
static RDCU_DEV *listed_up(RDCU_DEV *hub)
{
    RDCU_DEV_INFO hi;
    u32 k, i;
    for (k = 0; hub != RDCU_NULL && k < RDCU_TREE_DEPTH; k++) {
        for (i = 0; i < TR_DEVS; i++)
            if (tr_dev(i) == hub) return hub;
        if (RdcuDevInfo(hub, &hi) != RDCU_OK) return RDCU_NULL;
        hub = hi.Parent;
    }
    return RDCU_NULL;
}

/* the devices of one controller under a parent (RDCU_NULL: its root ports, or
   hubs the table does not hold), each on its port, its children under it; no
   empty port, whose count the contract does not give */
static void dev_children(struct walk *w, const struct RdcuHost *host, RDCU_DEV *parent, u32 parent_id, u32 depth)
{
    u32 p, i;
    for (p = 1; p <= 32; p++) {
        for (i = 0; i < TR_DEVS; i++) {
            RDCU_DEV_INFO di;
            struct rdcu_usbnode *o;
            if (!tr_on(i, host)) continue;
            if (RdcuDevInfo(tr_dev(i), &di) != RDCU_OK || di.Port != p ||
                listed_up(di.Parent) != parent)
                continue;
            o = place(w);
            if (o != NULL) {
                o->depth = (u8)depth;
                o->port = (u8)p;
                o->parent = (u16)parent_id;
                dev_node(o, (u32)i + 1, &di, host);
            }
            if (depth < RDCU_TREE_DEPTH) dev_children(w, host, tr_dev(i), (u32)i + 1, depth + 1);
        }
    }
}

/* ---- the descriptors (RDCU_FN_USBDESC) ---- */

int rdcu_api_desc(unsigned long id, const unsigned char **dev, const unsigned char **cfg, unsigned *cfglen)
{
    static RDCU_U8 devdesc[18];
    RDCU_DEV *d = dev_of((u32)id);
    RDCU_DEV_INFO di;
    u32 i;
    if (d == RDCU_NULL || RdcuDevInfo(d, &di) != RDCU_OK) return 0;
    for (i = 0; i < 18; i++) devdesc[i] = di.Device[i];
    *dev = devdesc;
    *cfg = di.Config;
    *cfglen = di.Config != RDCU_NULL ? (unsigned)di.ConfigLength : 0;
    return 1;
}

/* ---- the disks, the units and the BIOS disks ---- */

int rdcu_api_disk(unsigned i, struct rdcu_diskinfo *di)
{
    struct blkdev *d;
    u32 k, n = 0;
    if ((int)i >= blk_count() || (d = blk_get((int)i)) == NULL) return 0;
    di->kind = d->kind;
    di->present = d->present;
    di->shared = d->shared;
    di->sectors_lo = (u32)d->sectors;
    di->sectors_hi = (u32)rdcu_shr64(d->sectors, 32);
    di->ssize = d->ssize;
    di->key = d->key;
    di->reads = d->reads;
    di->writes = d->writes;
    di->errors = d->errors;
    di->usbdev = disk_dev(d);
    str_copy(di->model, d->model, sizeof(di->model));
    str_copy(di->serial, d->serial, sizeof(di->serial));
    for (k = 0; cb != NULL && k < cb->nunits && k < WIN_MAXUNITS && n + 1 < sizeof(di->letters); k++)
        if (cb->units[k].disk == i && (cb->units[k].state & US_PRESENT))
            di->letters[n++] = (char)('A' + cb->firstdrive + k);
    return 1;
}

/* as many as one transfer of the block layer and the bounce buffer hold */
unsigned short rdcu_api_read(unsigned disk, unsigned long lba, unsigned long cnt, void *buf, unsigned long *bytes)
{
    struct blkdev *d = (int)disk < blk_count() ? blk_get((int)disk) : NULL;
    if (d == NULL || !d->present || d->ssize == 0) return RDCU_E_NODEV;
    if (cnt > d->maxxfer) cnt = d->maxxfer;
    if (cnt > BOUNCE_SIZE / d->ssize) cnt = BOUNCE_SIZE / d->ssize;
    if (cnt == 0) return RDCU_E_IO;
    if (d->ops->rw(d, (u64)lba, cnt, bounce, 0)) {
        d->errors++;
        return RDCU_E_IO;
    }
    d->reads += cnt;
    if (buf != NULL) memcpy(buf, bounce, cnt * d->ssize);
    *bytes = cnt * d->ssize;
    return RDCU_E_OK;
}

const struct rdcu_unit *rdcu_api_units(unsigned *n, unsigned *first)
{
    if (cb == NULL) return NULL;
    *n = cb->nunits < WIN_MAXUNITS ? cb->nunits : WIN_MAXUNITS;
    *first = cb->firstdrive;
    return (const struct rdcu_unit *)cb->units;
}

/* BIOS disk 80h + k: the block layer's disk that serves it (its shared, set at
   the take-over's match), and the DOS drives DOS mounted from it, from the
   drive data tables the shell read at INIT (record 0012, question 190) */
void rdcu_api_biosmap(struct rdcu_biosmap *m)
{
    int i, n = blk_count();
    u32 k, j;
    for (i = 0; i < n; i++) {
        struct blkdev *d = blk_get(i);
        u64 s;
        if (d == NULL || d->shared == 0 || d->shared > 8) continue;
        k = (u32)d->shared - 1;
        s = rdcu_mul64(d->sectors, d->ssize / 512);
        m->disk[k] = (u8)(i + 1);
        m->sectors[k] = (u32)s;
        m->sectorshi[k] = (u32)rdcu_shr64(s, 32);
    }
    if (cb == NULL || cb->nmounted == 0xFF || cb->nmounted > 16) return;
    for (j = 0; j < cb->nmounted; j++) {
        u32 b = cb->mounted[j].biosdrv, drv = cb->mounted[j].pad[0];
        if (b >= 0x80 && b < 0x88 && drv < 32) m->drives[b - 0x80] |= 1UL << drv;
    }
    if (cb->bds_whole) m->flags = RDCU_BM_KNOWN;
}
