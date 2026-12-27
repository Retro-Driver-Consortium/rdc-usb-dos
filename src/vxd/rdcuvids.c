/* rdcuvids.c - the enhanced mode VxD's table of the devices presented (design
   record 0010, section 24.3). Compiled as part of src/vxd/rdcuvapi.c, and alone
   by tests/dos-host/idmodel.c.

   Written new in rdc-usb-dos; not from WINUSB.

   An id is a place plus 1. A place is given from where the last one was, so that
   a place just freed is taken last and an id a program still holds does not soon
   name another device; a generation tells the two apart where it does. */

#define VAPI_DEVS               64

static struct {
    RDCU_DEV *dev;
    const RDCU_HOST *host;
    u32 gen;
} devs[VAPI_DEVS];
static u32 next_place, presents;

void rdcu_vapi_present(RDCU_HOST *host, RDCU_DEV *dev)
{
    u32 i, at;
    for (i = 0; i < VAPI_DEVS; i++)
        if (devs[i].dev == dev) return;     /* presented again (RdcuSvcDevRefunction) */
    for (i = 0; i < VAPI_DEVS; i++) {
        at = (next_place + i) % VAPI_DEVS;
        if (devs[at].dev != RDCU_NULL) continue;
        devs[at].dev = dev;
        devs[at].host = host;
        devs[at].gen = ++presents;
        next_place = at + 1;
        return;
    }
}

void rdcu_vapi_absent(RDCU_DEV *dev)
{
    u32 i;
    for (i = 0; i < VAPI_DEVS; i++)
        if (devs[i].dev == dev) devs[i].dev = RDCU_NULL;
}

static RDCU_DEV *dev_of(u32 id)
{
    if (id == 0 || id > VAPI_DEVS) return RDCU_NULL;
    return devs[id - 1].dev;
}

static u32 id_of(const RDCU_DEV *d)
{
    u32 i;
    for (i = 0; d != RDCU_NULL && i < VAPI_DEVS; i++)
        if (devs[i].dev == d) return i + 1;
    return 0;
}

/* rdcuvcls.c: the storage bindings, one for each interface, by the index a
   slot's DevIndex names; rdcuej.c: the test it asks */
#ifndef RDCU_IDS_MODEL
RDCU_DEV *rdcu_storage_dev(unsigned index);
extern int (*rdcu_stor_same)(u32 a, u32 b);
#endif

/* 1: two of those indices are interfaces of one device */
static int vapi_same_dev(u32 a, u32 b)
{
    RDCU_DEV *d = rdcu_storage_dev(a);
    return d != RDCU_NULL && rdcu_storage_dev(b) == d;
}

/* a device's generation; 0: not in the table */
static u32 gen_of(u32 id)
{
    return dev_of(id) != RDCU_NULL ? devs[id - 1].gen : 0;
}
