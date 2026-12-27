/* idmodel.c - host test of the enhanced mode VxD's device table, its ids and
   generations (src/vxd/rdcuvids.c, design record 0010, section 24).

   Written new in rdc-usb-dos; test code. */
#include <stdio.h>
#include <string.h>

#define RDCU_IDS_MODEL 1
typedef unsigned long u32;
typedef struct { int x; } RDCU_DEV;
typedef struct { int x; } RDCU_HOST;
#define RDCU_NULL ((void *)0)

/* rdcuvcls.c's bindings: interfaces 0 and 1 of one device */
static RDCU_DEV two[2];

static RDCU_DEV *rdcu_storage_dev(unsigned index)
{
    return index < 2 ? &two[0] : index == 2 ? &two[1] : (RDCU_DEV *)RDCU_NULL;
}

#include "rdcuvids.c"

static RDCU_HOST host;
static RDCU_DEV dv[200];
static int failures;

static void check(int ok, const char *what)
{
    if (ok) return;
    printf("FAIL %s\n", what);
    failures++;
}

int main(void)
{
    u32 a, b, c, g, i;

    check(vapi_same_dev(0, 1) && !vapi_same_dev(1, 2) && !vapi_same_dev(3, 3) && !vapi_same_dev(0, 0xFF),
          "the interfaces of one device, and no others, are one");

    check(dev_of(0) == RDCU_NULL && dev_of(1) == RDCU_NULL && dev_of(65) == RDCU_NULL && dev_of(0xFFFF) == RDCU_NULL,
          "ids with no device name none");
    check(gen_of(1) == 0 && gen_of(0) == 0 && id_of(RDCU_NULL) == 0, "and have no generation");

    rdcu_vapi_present(&host, &dv[0]);
    rdcu_vapi_present(&host, &dv[1]);
    a = id_of(&dv[0]);
    b = id_of(&dv[1]);
    check(a != 0 && b != 0 && a != b, "two devices have two ids");
    check(dev_of(a) == &dv[0] && dev_of(b) == &dv[1], "an id names its device");
    check(gen_of(a) != 0 && gen_of(b) != 0 && gen_of(a) != gen_of(b), "each with its own generation");

    check(dev_of(0) == RDCU_NULL && gen_of(0) == 0, "id 0 names no device when some are there");
    g = gen_of(a);
    rdcu_vapi_present(&host, &dv[0]);
    check(id_of(&dv[0]) == a && gen_of(a) == g, "a device presented again keeps id and generation");
    for (c = 0, i = 1; i <= 64; i++)
        if (dev_of(i) == &dv[0]) c++;
    check(c == 1, "and takes no second place");

    rdcu_vapi_absent(&dv[0]);
    check(dev_of(a) == RDCU_NULL && gen_of(a) == 0 && id_of(&dv[0]) == 0, "a device that left is gone");
    check(dev_of(b) == &dv[1], "the other stays");
    rdcu_vapi_present(&host, &dv[2]);
    c = id_of(&dv[2]);
    check(c != a, "a place just freed is not taken at once");

    /* one stick pulled and put back again and again: its old id names no other
       device for a whole round, and never with the old generation */
    rdcu_vapi_present(&host, &dv[0]);
    a = id_of(&dv[0]);
    g = gen_of(a);
    rdcu_vapi_absent(&dv[0]);
    for (i = 0; i < 61; i++) {
        rdcu_vapi_present(&host, &dv[3]);
        check(id_of(&dv[3]) != a, "a freed id is taken last");
        rdcu_vapi_absent(&dv[3]);
    }
    for (i = 0; i < 200; i++) {
        rdcu_vapi_present(&host, &dv[4]);
        if (id_of(&dv[4]) == a) check(gen_of(a) != g, "an id used again has a new generation");
        rdcu_vapi_absent(&dv[4]);
    }

    /* a full table drops what does not fit, and frees serve again */
    memset(devs, 0, sizeof(devs));
    for (i = 0; i < 70; i++) rdcu_vapi_present(&host, &dv[i]);
    for (i = 0; i < 64; i++) check(id_of(&dv[i]) >= 1 && id_of(&dv[i]) <= 64, "sixty four devices fit");
    check(id_of(&dv[64]) == 0 && id_of(&dv[69]) == 0, "no more");
    a = id_of(&dv[10]);
    rdcu_vapi_absent(&dv[10]);
    rdcu_vapi_present(&host, &dv[70]);
    check(id_of(&dv[70]) == a, "the only free place is taken");

    if (!failures) printf("idmodel: passed\n");
    return failures ? 1 : 0;
}
