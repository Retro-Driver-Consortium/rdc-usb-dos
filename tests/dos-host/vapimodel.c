/* vapimodel.c - host test of safe removal in 386 enhanced mode for a device of
   two storage interfaces and one of two logical units (design record 0010,
   section 24.4): the VxD's side of the calls (src/vxd/rdcuvapi.c), the removal
   (src/dos/rdcuej.c), the stopped list (src/common/rdcustop.c) and the walk of
   DOS's file tables (src/vxd/rdcuvsft.c), with the core, the storage class's
   slots and the block layer faked. The VxD's storage bindings are one for each
   interface, so a slot's DevIndex is an interface's, not a device's.

   Written new in rdc-usb-dos; test code. */
#include <stdio.h>
#include <stdarg.h>
#include "rdcuvapi.c"
#include "rdcuvsft.c"
#include "rdcuosn.h"            /* UsbWorkerIteration */
#define RDCU_STOP_KEEP 1
#include "rdcustop.c"
#include "rdcuej.c"


/* ---- the devices: two-interface D (bindings 0 and 1), one-interface E (2),
   two-unit F (3) ---- */
static char dev_mem[3][8];
#define DEV_D   ((RDCU_DEV *)dev_mem[0])
#define DEV_E   ((RDCU_DEV *)dev_mem[1])
#define DEV_F   ((RDCU_DEV *)dev_mem[2])
static RDCU_DEV *const binding[4] = { (RDCU_DEV *)dev_mem[0], (RDCU_DEV *)dev_mem[0], (RDCU_DEV *)dev_mem[1],
                                      (RDCU_DEV *)dev_mem[2] };

RDCU_DEV *rdcu_storage_dev(unsigned index)
{
    return index < 4 ? binding[index] : RDCU_NULL;
}

/* ---- five slots, a disk each, D: to H: ---- */
#define SLOTS 5
static const unsigned char slot_binding[SLOTS] = { 0, 1, 3, 3, 2 };
static struct { int ejected, sync_fails, bios, cd; } sl[SLOTS];
static char calls[128];
static struct blkdev disks[SLOTS];
static struct wincb block_;
struct wincb *cb = &block_;
ULONG UsbScsiSlotCount = SLOTS;
RDHO_TABLES rdcu_offered;

void UsbScsiGetSlot(int slot, SCSI_SLOT_INFO *si)
{
    rdcu_memset(si, 0, sizeof(*si));
    si->DevIndex = slot < SLOTS ? slot_binding[slot] : 0xFF;
    if (slot < SLOTS && sl[slot].cd) {
        si->DeviceType = 5;
        si->MediaReady = sl[slot].cd == 1;
    }
}

static void note(char what, int slot)
{
    char x[8];
    sprintf(x, "%c%d ", what, slot);
    strcat(calls, x);
}

int UsbScsiSync(int slot)
{
    note('S', slot);
    return sl[slot].sync_fails ? USB_ERR_IO : USB_OK;
}

int UsbScsiRemovalSync(int slot) { return UsbScsiSync(slot); }

int UsbScsiRemove(int slot)
{
    note('R', slot);
    sl[slot].ejected = 1;
    return USB_OK;
}

void rdcu_stor_watch(void)
{
    int i;
    for (i = 0; i < SLOTS; i++)
        if (sl[i].ejected) block_.units[i].state = 0;
}

int rdcu_slot_bios(int slot) { return sl[slot].bios; }
int rdcu_slot_lost(int slot) { (void)slot; return 0; }
int rdcu_slot_spent(int slot) { (void)slot; return 0; }
void blk_lost_heard(void) {}
void blk_lost_unheard(void) {}
static unsigned told;           /* the slots whose loss the answer told */
static int failed_slot;
void rdcu_slot_failed(int slot) { failed_slot = slot; }
void rdcu_slot_told(void) { told |= 1u << failed_slot; }
int rdcu_slot_place(int slot, u32 *port, u32 *route)
{
    *port = (u32)slot_binding[slot] + 1 - (slot_binding[slot] == 1);     /* both interfaces of D at one place */
    *route = 0;
    return 1;
}
struct blkdev *blk_get(int i) { return &disks[i]; }
int rdcu_disk_slot(const struct blkdev *d) { return (int)(d - disks); }
int blk_count(void) { return SLOTS; }
void kprintf(const char *fmt, ...) { (void)fmt; }
u32 rdcu_stop_fenced(void) { return 0; }

/* ---- the core and the classes, as far as the calls reach them ---- */
RDCU_STATUS RdcuDevInfo(RDCU_DEV *dev, RDCU_DEV_INFO *di)
{
    rdcu_memset(di, 0, sizeof(*di));
    di->Port = (RDCU_U8)(dev == DEV_D ? 1 : dev == DEV_E ? 2 : 3);
    {
        /* a configuration descriptor: two interfaces, the configuration's value 3, 100 mA */
        static const RDCU_U8 config[9] = { 9, 2, 9, 0, 2, 3, 0, 0x80, 50 };
        di->Config = config;
        di->ConfigLength = sizeof(config);
    }
    return RDCU_OK;
}
ULONG HidFunction(RDCU_DEV *dev) { (void)dev; return 0; }
ULONG HidKeyboardCount(void) { return 0; }
ULONG HidMouseCount(void) { return 0; }
void RdcuClCbService(void) {}
u32 rdcv_pci_read(u8 b, u8 d, u8 f, u32 r, int n)
{
    (void)b; (void)d; (void)f; (void)r; (void)n;
    return 5;
}
u64 rdcu_shr64(u64 a, int n) { return a >> n; }
u64 rdcu_mul64(u64 a, u32 b) { return a * b; }
void *rdcu_memcpy(void *d, const void *s, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++) ((char *)d)[i] = ((const char *)s)[i];
    return d;
}
void *rdcu_memset(void *d, int c, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++) ((char *)d)[i] = (char)c;
    return d;
}
u8 *bounce;
unsigned short rdcu_api_call(struct rdcu_apireq *r, void *buf)
{
    (void)buf;
    return r->fn == RDCU_FN_USBEJECT ? rdcu_api_eject(r->arg0) : RDCU_E_BADFN;
}

/* ---- DOS's file tables: one file open on a drive, or none ---- */
static unsigned char mem[0x800];
static int rd(void *context, unsigned long linear, void *to, unsigned n)
{
    (void)context;
    if (linear + n > sizeof(mem)) return 0;
    rdcu_memcpy(to, mem + linear, n);
    return 1;
}

static void open_on(int drive)
{
    rdcu_memset(mem, 0, sizeof(mem));
    mem[0x104] = 0; mem[0x106] = 0x20;                      /* the file table at 0200h */
    mem[0x11A] = 0; mem[0x11C] = 0x40;                      /* the FCB table at 0400h */
    mem[0x200] = mem[0x201] = mem[0x400] = mem[0x401] = 0xFF;
    mem[0x202] = mem[0x203] = mem[0x402] = mem[0x403] = 0xFF;
    mem[0x204] = 1;
    if (drive >= 0) {
        mem[0x206] = 1;
        mem[0x20B] = (unsigned char)drive;
    }
}

/* ---- the checks ---- */
static int failures;
static RDHO_STOP rows[RDHO_STOP_MAX];
static RDCU_HOST host;

static void check(int ok, const char *what)
{
    if (ok) return;
    printf("FAIL %s (calls \"%s\")\n", what, calls);
    failures++;
}

static void fresh(void)
{
    int i;
    rdcu_memset(sl, 0, sizeof(sl));
    rdcu_memset(rows, 0, sizeof(rows));
    calls[0] = 0;
    block_.nunits = SLOTS;
    block_.firstdrive = 3;
    for (i = 0; i < SLOTS; i++) {
        block_.units[i].state = US_PRESENT;
        block_.units[i].disk = (u8)i;
    }
    rdcu_stop_rows_use(rows);
}

/* the drive letter bits */
#define D_      (1UL << 3)
#define E_      (1UL << 4)
#define F_      (1UL << 5)
#define G_      (1UL << 6)

int main(void)
{
    u32 drives, gen, d, f, i;
    struct rdcu_usbnode nodes[8];
    unsigned n;

    rdcu_memset(&host, 0, sizeof(host));
    fresh();
    rdcu_vapi_hc(&host);
    rdcu_vapi_present(&host, DEV_D);
    rdcu_vapi_present(&host, DEV_E);
    rdcu_vapi_present(&host, DEV_F);
    d = id_of(DEV_D);
    f = id_of(DEV_F);

    /* the drives looked at for open files are those of every interface and unit */
    check(rdcu_vapi_look(d, &drives, &gen) == RDCU_E_OK && drives == (D_ | E_), "two interfaces: both drives looked at");
    open_on(4);
    check(rdcu_sft_open(rd, 0, 0x100, drives) == RDCU_SFT_OPEN, "a file open on the second interface is seen");
    check(rdcu_vapi_look(f, &drives, &gen) == RDCU_E_OK && drives == (F_ | G_), "two units: both drives looked at");
    open_on(6);
    check(rdcu_sft_open(rd, 0, 0x100, drives) == RDCU_SFT_OPEN, "a file open on the second unit is seen");

    /* a disc on the second interface: files opened on it through the CD
       extensions cannot be seen */
    {
        struct rdcu_apireq r;
        rdcu_memset(&r, 0, sizeof(r));
        r.fn = RDCU_FN_USBEJECT;
        r.arg0 = d;
        check(rdcu_vapi_look(d, &drives, &gen) == RDCU_E_OK && !(drives & RDCU_VAPI_UNTOLD), "no disc: nothing untold");
        r.arg2 = gen;
        sl[1].cd = 1;               /* found between the first look and the removal */
        check(rdcu_vapi_look(d, &drives, &gen) == RDCU_E_OK && (drives & RDCU_VAPI_UNTOLD),
              "a disc on the second interface cannot be told");
        check(rdcu_vapi_call(NULL, &r, NULL) == RDCU_E_DENIED && r.retlen == RDCU_EJECT_UNKNOWN && !calls[0],
              "and the removal itself refuses one that came since");
        check(rdcu_vapi_look(f, &drives, &gen) == RDCU_E_OK && !(drives & RDCU_VAPI_UNTOLD), "another device's disc is not this one's");
        sl[1].cd = 2;               /* an empty drive, or a disc not yet noticed */
        check(rdcu_vapi_look(d, &drives, &gen) == RDCU_E_OK && (drives & RDCU_VAPI_UNTOLD),
              "a CD unit refuses with no disc known too");
        sl[1].cd = 0;
    }

    sl[1].bios = 1;
    check(rdcu_vapi_look(d, &drives, &gen) == RDCU_E_DENIED, "a BIOS disk on the second interface refuses");
    check(rdcu_api_eject(d) == RDCU_E_DENIED && !calls[0], "and nothing is flushed or stopped");

    /* one unit cannot be flushed: none is stopped, none said to be safe */
    fresh();
    sl[1].sync_fails = 1;
    check(rdcu_api_eject(d) == RDCU_E_IO && !sl[0].ejected && !sl[1].ejected, "a failed flush on the second interface stops none");
    check(told == 1u << 1, "and that unit's loss is told with it");
    told = 0;
    fresh();
    sl[3].sync_fails = 1;
    check(rdcu_api_eject(f) == RDCU_E_IO && !sl[2].ejected && !sl[3].ejected, "a failed flush on the second unit stops none");

    fresh();
    check(rdcu_api_eject(d) == RDCU_E_OK, "two interfaces: removed");
    check(!strcmp(calls, "S0 S1 R0 R1 "), "every disk of both interfaces flushed, then every one stopped");
    check(!sl[4].ejected && !sl[2].ejected, "and no other device's");

    /* the tree: the units counted over the interfaces, safe only where all stopped */
    fresh();
    rdcu_memset(nodes, 0, sizeof(nodes));
    n = rdcu_api_tree(nodes, 8);
    for (i = 0; i < n && !(nodes[i].type == RDCU_UN_DEV && nodes[i].id == d); i++) ;
    check(i < n && nodes[i].luns == 2 && !(nodes[i].portstatus & RDCU_PS_SAFE), "two interfaces: two units, not safe");
    check(i < n && nodes[i].config == 3 && nodes[i].iface_count == 2 && nodes[i].maxpower == 100,
          "the tree: the configuration's value, its interfaces and its power");
    sl[0].ejected = 1;
    rdcu_stopped_add(0);
    rdcu_stor_watch();
    block_.units[1].state = 0;              /* the second has no drive letter */
    rdcu_memset(nodes, 0, sizeof(nodes));
    n = rdcu_api_tree(nodes, 8);
    for (i = 0; i < n && !(nodes[i].type == RDCU_UN_DEV && nodes[i].id == d); i++) ;
    check(i < n && !(nodes[i].portstatus & RDCU_PS_SAFE), "one interface stopped: not said to be safe");
    sl[1].ejected = 1;
    rdcu_stopped_add(1);
    rdcu_memset(nodes, 0, sizeof(nodes));
    n = rdcu_api_tree(nodes, 8);
    for (i = 0; i < n && !(nodes[i].type == RDCU_UN_DEV && nodes[i].id == d); i++) ;
    check(i < n && (nodes[i].portstatus & RDCU_PS_SAFE), "both stopped: safe to remove");

    if (!failures) printf("vapimodel: passed\n");
    return failures != 0;
}
