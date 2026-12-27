/* tbdmodel.c - src/dos/rdcutbd.c against a model of PCI configuration space
   (design record 0034, sections 2 and 5; roadmap tasks 10.1 and 10.8).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with rdc-usb-core's src/usb4/tbt_hw.c, whose
   TbtHwMatch decides what a host interface is; the connection manager's
   other files are not linked, so the symbols tbt_hw.c names and
   TbtHwMatch never reaches are given here as stubs that fail the run if
   called. Each case sets up functions, scans them and checks what was found
   and what is granted; a failed check prints FAILED and the run exits 1.

   The model: up to 24 functions, each 256 bytes of configuration space; a
   location with no function reads all ones; a read of an offset that is
   not a multiple of 4, or past FCh, is counted as a fault. */
#include <stdio.h>
#include <string.h>
#include "tbt_hw.h"
#include "rdcutbd.h"

/* ---- the stubs: never called by TbtHwMatch ---------------------------- */

const TBT_ICM_PROFILE TbtIcmProfileFalconRidge = { 0 };
const TBT_ICM_PROFILE TbtIcmProfileAlpineRidge = { 0 };
const TBT_ICM_PROFILE TbtIcmProfileTitanRidge = { 0 };
const TBT_ICM_PROFILE TbtIcmProfileIceLake = { 0 };
static unsigned stub_calls;

VOID TbtDeadlineStart(PTBT_DEADLINE d, const TBT_HOST *host, ULONG limitMs)
{
    (void)d; (void)host; (void)limitMs; stub_calls++;
}
BOOLEAN TbtDeadlinePassed(const TBT_DEADLINE *d, const TBT_HOST *host)
{
    (void)d; (void)host; stub_calls++; return TRUE;
}
VOID TbtDeadlineWait(PTBT_DEADLINE d, const TBT_HOST *host)
{
    (void)d; (void)host; stub_calls++;
}
VOID TbtWaitStart(PTBT_WAIT w, const TBT_HOST *host, ULONG limitUs, BOOLEAN minimum)
{
    (void)w; (void)host; (void)limitUs; (void)minimum; stub_calls++;
}
BOOLEAN TbtWaitDone(const TBT_WAIT *w, const TBT_HOST *host)
{
    (void)w; (void)host; stub_calls++; return TRUE;
}
VOID TbtWaitStep(PTBT_WAIT w, const TBT_HOST *host, ULONG stepUs)
{
    (void)w; (void)host; (void)stepUs; stub_calls++;
}

/* ---- the model -------------------------------------------------------- */

#define NFN 24
struct fn {
    unsigned long loc;
    unsigned char cfg[256];
};
static struct fn fns[NFN];
static unsigned nfn, faults, checks, failures;
static unsigned long locs[NFN];

static void put32(unsigned char *c, unsigned off, unsigned long v)
{
    c[off] = (unsigned char)v;
    c[off + 1] = (unsigned char)(v >> 8);
    c[off + 2] = (unsigned char)(v >> 16);
    c[off + 3] = (unsigned char)(v >> 24);
}

static unsigned long get32(const unsigned char *c, unsigned off)
{
    return (unsigned long)c[off] | ((unsigned long)c[off + 1] << 8) |
           ((unsigned long)c[off + 2] << 16) | ((unsigned long)c[off + 3] << 24);
}

static unsigned long rd(void *ctx, unsigned long loc, unsigned off)
{
    unsigned i;

    if (ctx != (void *)fns) {
        faults++;
    }
    if ((off & 3) != 0 || off > 0xFC) {
        faults++;
        return 0xFFFFFFFFUL;
    }
    for (i = 0; i < nfn; i++) {
        if (fns[i].loc == loc) {
            return get32(fns[i].cfg, off);
        }
    }
    return 0xFFFFFFFFUL;
}

static void reset(void)
{
    memset(fns, 0, sizeof(fns));
    nfn = 0;
}

/* A type 0 function: vendor, device, class code (24 bits), BAR0, its
   upper half (written at 14h where BAR0 says 64 bits), subsystem. */
static struct fn *endpoint(unsigned long loc, unsigned long ven, unsigned long dev,
                           unsigned long cls, unsigned long bar0, unsigned long bar0hi)
{
    struct fn *f = &fns[nfn];

    f->loc = loc;
    locs[nfn++] = loc;
    put32(f->cfg, 0x00, (dev << 16) | ven);
    put32(f->cfg, 0x08, (cls << 8) | 0x01);
    put32(f->cfg, 0x0C, 0x00000000UL);
    put32(f->cfg, 0x10, bar0);
    put32(f->cfg, 0x14, bar0hi);
    put32(f->cfg, 0x2C, 0x12345678UL);
    return f;
}

/* A type 1 function with a PCI Express capability at 50h behind a first
   capability at 40h: its port type, Slot Implemented, Hot-Plug Capable. */
static struct fn *bridge(unsigned long loc, unsigned long type, int slot, int hpc)
{
    struct fn *f = &fns[nfn];

    f->loc = loc;
    locs[nfn++] = loc;
    put32(f->cfg, 0x00, 0x15EF8086UL);
    put32(f->cfg, 0x04, 0x00100000UL);              /* Status: capabilities list */
    put32(f->cfg, 0x08, 0x06040000UL);
    put32(f->cfg, 0x0C, 0x00010000UL);              /* header type 1 */
    put32(f->cfg, 0x34, 0x40);
    put32(f->cfg, 0x40, 0x00005001UL);              /* power management, next 50h */
    put32(f->cfg, 0x50, ((type << 4 | (slot ? 0x100UL : 0) | 2UL) << 16) | 0x0010UL);
    put32(f->cfg, 0x64, hpc ? 0x00000060UL : 0x00000020UL);  /* Slot Capabilities: HPC 6, HPS 5 */
    return f;
}

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAILED: %s\n", what);
    }
}

static struct rdcu_tbd t;
static unsigned long g[RDCU_TBD_PORTS_MAX];

static void scan(void)
{
    memset(&t, 0xA5, sizeof(t));
    rdcu_tbd_scan(&t, locs, nfn, rd, fns);
}

int main(void)
{
    unsigned i;
    struct fn *f;
    const TBT_HW_PROFILE *hw;

    /* nothing on the bus */
    reset();
    scan();
    check(t.nhosts == 0 && t.seen_hosts == 0 && t.served == 0, "empty: no host");
    check(t.nports == 0 && t.seen_ports == 0, "empty: no port");
    check(rdcu_tbd_grant(&t, 1, 0, g) == 0, "empty: /PCIHP grants nothing");

    /* a Maple Ridge 4C host interface and a hot plug capable root port */
    reset();
    endpoint(RDCU_TBD_LOC(5, 0, 0), 0x8086, 0x1137, 0x088000UL, 0xFE000000UL, 0);
    bridge(RDCU_TBD_LOC(0, 7, 0), 4, 1, 1);
    scan();
    check(t.nhosts == 1 && t.served == 1 && t.seen_hosts == 1, "Maple Ridge: one host served");
    check(t.host[0].loc == RDCU_TBD_LOC(5, 0, 0) && t.host[0].id == 0x11378086UL, "Maple Ridge: location and id");
    check(t.host[0].cls == 0x088000UL && t.host[0].subsys == 0x12345678UL, "Maple Ridge: class and subsystem");
    check(t.host[0].bar0 == 0xFE000000UL && t.host[0].why == RDCU_TBD_OK, "Maple Ridge: BAR0");
    hw = TbtHwMatch(0x8086, 0x1137, 0x088000UL, FALSE);
    check(hw != NULL && t.host[0].name == hw->Name, "Maple Ridge: the core's name");
    check(t.nports == 1 && t.port[0] == RDCU_TBD_LOC(0, 7, 0), "Maple Ridge: the root port found");
    check(rdcu_tbd_grant(&t, 0, 0, g) == 1 && g[0] == RDCU_TBD_LOC(0, 7, 0), "a host served: the port granted");
    check(rdcu_tbd_grant(&t, 0, 1, g) == 0, "/NOTB without /PCIHP: nothing granted");
    check(rdcu_tbd_grant(&t, 1, 1, g) == 1, "/NOTB with /PCIHP: the port granted");

    /* a USB4 host of a vendor the table does not list, by class 0C0340 alone */
    reset();
    endpoint(RDCU_TBD_LOC(3, 0, 2), 0x1B21, 0x2425, 0x0C0340UL, 0xF7000004UL, 0);
    scan();
    check(t.served == 1 && t.host[0].bar0 == 0xF7000000UL, "class 0C0340: served, a 64-bit BAR below 4 GB");
    check(t.host[0].name != NULL && strstr(t.host[0].name, "0C0340") != NULL, "class 0C0340: the class entry's name");
    check(rdcu_tbd_grant(&t, 0, 0, g) == 0, "no port: nothing granted");

    /* Intel functions of class 0880 that are not host interfaces, and the
       same id as a bridge */
    reset();
    endpoint(RDCU_TBD_LOC(0, 8, 0), 0x8086, 0x1234, 0x088000UL, 0xFE100000UL, 0);
    endpoint(RDCU_TBD_LOC(0, 9, 0), 0x1022, 0x1234, 0x0C0330UL, 0xFE200000UL, 0);
    endpoint(RDCU_TBD_LOC(0, 10, 0), 0x8086, 0x1513, 0x060400UL, 0xFE300000UL, 0);
    scan();
    check(t.seen_hosts == 0, "an unlisted 0880, an xHCI and Light Ridge's id outside 0880 not taken");
    reset();
    endpoint(RDCU_TBD_LOC(0, 10, 0), 0x8086, 0x1513, 0x088000UL, 0xFE300000UL, 0);
    scan();
    check(t.served == 1, "Light Ridge 4C in class 0880 taken");

    /* BAR0 above 4 GB, an I/O BAR0, a BAR0 with no address */
    reset();
    endpoint(RDCU_TBD_LOC(1, 0, 0), 0x8086, 0x5781, 0x0C0340UL, 0x00000004UL, 0x00000040UL);
    endpoint(RDCU_TBD_LOC(2, 0, 0), 0x1022, 0x1668, 0x0C0340UL, 0x0000E001UL, 0);
    endpoint(RDCU_TBD_LOC(4, 0, 0), 0x1022, 0x1669, 0x0C0340UL, 0x00000000UL, 0);
    bridge(RDCU_TBD_LOC(0, 1, 0), 6, 1, 1);
    scan();
    check(t.nhosts == 3 && t.seen_hosts == 3 && t.served == 0, "three found, none served");
    check(t.host[0].why == RDCU_TBD_BAR_ABOVE, "Barlow Ridge with BAR0 above 4 GB not served");
    check(strstr(t.host[0].name, "Barlow Ridge") != NULL, "Barlow Ridge named");
    check(t.host[1].why == RDCU_TBD_BAR_NONE && t.host[2].why == RDCU_TBD_BAR_NONE, "an I/O BAR0 and none not served");
    check(rdcu_tbd_grant(&t, 0, 0, g) == 0, "no host served: nothing granted");
    check(rdcu_tbd_grant(&t, 1, 0, g) == 1 && g[0] == RDCU_TBD_LOC(0, 1, 0), "/PCIHP: the downstream port granted");

    /* BAR0 of the reserved memory types 01b and 11b */
    reset();
    endpoint(RDCU_TBD_LOC(1, 0, 0), 0x1022, 0x1668, 0x0C0340UL, 0xFE000002UL, 0);
    endpoint(RDCU_TBD_LOC(2, 0, 0), 0x1022, 0x1669, 0x0C0340UL, 0xFE000006UL, 0);
    scan();
    check(t.nhosts == 2 && t.served == 0, "reserved BAR types not served");
    check(t.host[0].why == RDCU_TBD_BAR_NONE && t.host[1].why == RDCU_TBD_BAR_NONE, "reserved BAR types: no memory address");

    /* five host interfaces: four kept, five seen */
    reset();
    for (i = 0; i < 5; i++) {
        endpoint(RDCU_TBD_LOC(10 + i, 0, 0), 0x1022, 0x162E, 0x0C0340UL, 0xE0000000UL + i * 0x100000UL, 0);
    }
    scan();
    check(t.nhosts == RDCU_TBD_HOSTS_MAX && t.seen_hosts == 5 && t.served == 4, "five hosts: four kept");
    check(t.host[3].loc == RDCU_TBD_LOC(13, 0, 0), "five hosts: the first four in order");

    /* the ports' tests */
    reset();
    bridge(RDCU_TBD_LOC(0, 1, 0), 4, 1, 1);     /* yes */
    bridge(RDCU_TBD_LOC(0, 2, 0), 6, 1, 1);     /* yes */
    bridge(RDCU_TBD_LOC(0, 3, 0), 4, 1, 0);     /* no: not Hot-Plug Capable */
    bridge(RDCU_TBD_LOC(0, 4, 0), 4, 0, 1);     /* no: no slot */
    bridge(RDCU_TBD_LOC(0, 5, 0), 5, 1, 1);     /* no: an Upstream Port */
    bridge(RDCU_TBD_LOC(0, 6, 0), 7, 1, 1);     /* no: a PCI Express to PCI bridge */
    f = bridge(RDCU_TBD_LOC(0, 7, 0), 4, 1, 1); /* no: no capabilities list */
    put32(f->cfg, 0x04, 0);
    f = bridge(RDCU_TBD_LOC(0, 8, 0), 4, 1, 1); /* no: its list loops before the capability */
    put32(f->cfg, 0x40, 0x00004001UL);
    f = bridge(RDCU_TBD_LOC(0, 9, 0), 4, 1, 1); /* no: a type 0 header */
    put32(f->cfg, 0x0C, 0);
    f = bridge(RDCU_TBD_LOC(0, 11, 0), 6, 1, 1); /* yes: multi-function bit set */
    put32(f->cfg, 0x0C, 0x00810000UL);
    f = bridge(RDCU_TBD_LOC(0, 12, 0), 4, 1, 1); /* no: the capability at F0h, Slot Capabilities past FCh */
    put32(f->cfg, 0x40, 0x0000F001UL);
    memcpy(f->cfg + 0xF0, f->cfg + 0x50, 4);
    f = bridge(RDCU_TBD_LOC(0, 13, 0), 4, 1, 1); /* no: Slot Capabilities reads all ones */
    put32(f->cfg, 0x64, 0xFFFFFFFFUL);
    scan();
    check(t.seen_ports == 3 && t.nports == 3, "three of twelve ports taken");
    check(t.port[0] == RDCU_TBD_LOC(0, 1, 0) && t.port[1] == RDCU_TBD_LOC(0, 2, 0) &&
          t.port[2] == RDCU_TBD_LOC(0, 11, 0), "the ports in order");
    check(t.seen_hosts == 0, "no bridge taken as a host interface");

    /* seventeen ports: sixteen kept */
    reset();
    for (i = 0; i < 17; i++) {
        bridge(RDCU_TBD_LOC(0, i, 1), 6, 1, 1);
    }
    endpoint(RDCU_TBD_LOC(20, 0, 0), 0x8086, 0xA73E, 0x0C0340UL, 0xD0000000UL, 0);
    scan();
    check(t.seen_ports == 17 && t.nports == RDCU_TBD_PORTS_MAX, "seventeen ports: sixteen kept");
    check(t.port[15] == RDCU_TBD_LOC(0, 15, 1), "seventeen ports: the first sixteen");
    check(rdcu_tbd_grant(&t, 0, 0, g) == RDCU_TBD_PORTS_MAX && g[15] == RDCU_TBD_LOC(0, 15, 1), "sixteen granted");

    /* an absent location */
    reset();
    locs[0] = RDCU_TBD_LOC(9, 9, 1);
    nfn = 0;
    rdcu_tbd_scan(&t, locs, 1, rd, fns);
    check(t.seen_hosts == 0 && t.seen_ports == 0, "an absent function skipped");

    check(faults == 0, "every read aligned, in range, with the caller's context");
    check(stub_calls == 0, "no stub of tier A called");
    printf("tbdmodel: %u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
