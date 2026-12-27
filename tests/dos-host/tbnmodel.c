/* tbnmodel.c - src/common/rdcutbn.c, the converter of rdc-usb-core's Thunderbolt and
   USB4 view into RDCU_FN_TBTREE's nodes, against views built in memory (design record
   0034, sections 7.1 and 11.6; roadmap task 10.7).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built for the
   build host with rdc-usb-core's src/include on the include path and this repository's
   src/include and src/common. Where the core's rdcutbt.h has its view (contract 0.17
   and later) the cases are: a software connection manager's host, routers, adapters and
   tunnel, field by field; a field not known written as all ones and a known 0 as 0; a
   value past FEh; a truncated view; a firmware host and its devices; views that cannot
   be read; a host with no view (busy, no handle); a buffer shorter than the answer;
   names cut and made printable. Where it has none (the pin before rdc-usb-core's
   contract 0.17) the host node alone, marked as built without the view. A failed check
   prints FAILED and the run exits 1. */
#include <stdio.h>
#include <string.h>
#include <rdcuhost.h>
#include <rdcutbt.h>
#undef RDCU_E_BUSY
#undef RDCU_E_IO
#include "rdcuapi.h"
#include "rdcutbn.h"

static int checks, fails;

#define CHECK(c, what) check((c) != 0, what, __LINE__)

static void check(int ok, const char *what, int line)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAILED line %d: %s\n", line, what);
    }
}

#define MAXOUT 64
static struct rdcu_tbnode out[MAXOUT];

static struct rdcu_tbn_host host(unsigned state)
{
    struct rdcu_tbn_host h;
    h.loc = 0x0AD2UL;                  /* 0A:1A.2 */
    h.id = 0x9A1B8086UL;                /* 8086:9A1B */
    h.name = "Tiger Lake";
    h.state = state;
    return h;
}

static void host_alone(unsigned state, const char *what)
{
    struct rdcu_tbn_host h = host(state);
    unsigned n;
    memset(out, 0x5A, sizeof(out));
    n = rdcu_tbn_convert(0, 0, &h, out, MAXOUT);
    CHECK(n == 1, what);
    CHECK(out[0].type == RDCU_TN_HOST && out[0].depth == 0 && out[0].port == 0, what);
    CHECK(out[0].vendor == 0x8086 && out[0].device == 0x9A1B, what);
    CHECK(out[0].route_lo == 0x0AD2UL && out[0].route_hi == 0, what);
    CHECK(out[0].bw_up == RDCU_TN_NONE32 && out[0].bw_down == RDCU_TN_NONE32, what);
    CHECK(out[0].src == 0 && out[0].dst == 0 && out[0].nhops == 0, what);
    CHECK(!strcmp(out[0].name, "Tiger Lake"), what);
    CHECK(((unsigned char *)&out[1])[0] == 0x5A, "nothing written past the answer");
#ifdef RDCU_TBT_VIEW_VERSION
    CHECK(out[0].tunnel == state, what);
#else
    CHECK(out[0].tunnel == (state == RDCU_TBN_WHOLE ? RDCU_TV_NOTBUILT : state), what);
#endif
    CHECK(out[0].flags == 0, "no flag where nothing of the view is known");
}

#ifdef RDCU_TBT_VIEW_VERSION

/* ---- views built in memory ---------------------------------------------- */

#define MAXV 40
static struct {
    RDCU_TBT_VIEW_HEAD h;
    RDCU_TBT_VIEW_NODE n[MAXV];
} vw;
static unsigned nv;

static RDCU_TBT_VIEW_NODE *vnode(unsigned long kind)
{
    RDCU_TBT_VIEW_NODE *n = &vw.n[nv++];
    memset(n, 0xFF, sizeof(*n));
    memset(n->Vendor, 0, sizeof(n->Vendor));
    memset(n->Model, 0, sizeof(n->Model));
    n->Kind = kind;
    n->Known = 0;
    n->Flags = 0;
    return n;
}

static void vbegin(unsigned long kind)
{
    RDCU_TBT_VIEW_NODE *n;
    memset(&vw, 0, sizeof(vw));
    nv = 0;
    n = vnode(RDCU_TBT_VN_HOST);
    n->Type = kind;
    n->Ids = 0x9A1B8086UL;
    n->Known = RDCU_TBT_VK_TYPE | RDCU_TBT_VK_IDS;
    if (kind == RDCU_TBT_KIND_SOFTWARE) n->Flags = RDCU_TBT_VF_USB4;
}

static unsigned long vend(unsigned long kind)
{
    vw.h.Version = RDCU_TBT_VIEW_VERSION;
    vw.h.HeadBytes = sizeof(RDCU_TBT_VIEW_HEAD);
    vw.h.NodeBytes = sizeof(RDCU_TBT_VIEW_NODE);
    vw.h.Nodes = nv;
    vw.h.Needed = nv;
    vw.h.Kind = kind;
    return sizeof(RDCU_TBT_VIEW_HEAD) + nv * sizeof(RDCU_TBT_VIEW_NODE);
}

static unsigned conv(unsigned long bytes)
{
    struct rdcu_tbn_host h = host(RDCU_TBN_WHOLE);
    memset(out, 0x5A, sizeof(out));
    return rdcu_tbn_convert(&vw, bytes, &h, out, MAXOUT);
}

static RDCU_TBT_VIEW_NODE *router(unsigned long depth, unsigned long port, unsigned long lo, unsigned long flags)
{
    RDCU_TBT_VIEW_NODE *n = vnode(RDCU_TBT_VN_ROUTER);
    n->Depth = depth;
    n->Port = port;
    n->RouteLo = lo;
    n->RouteHi = 0;
    n->Flags = flags;
    n->Known = RDCU_TBT_VK_DEPTH | RDCU_TBT_VK_PORT | RDCU_TBT_VK_ROUTE;
    return n;
}

static RDCU_TBT_VIEW_NODE *adapter(unsigned long depth, unsigned long lo, unsigned long num, unsigned long type)
{
    RDCU_TBT_VIEW_NODE *n = vnode(RDCU_TBT_VN_ADAPTER);
    n->Depth = depth;
    n->Port = num;
    n->Type = type;
    n->RouteLo = lo;
    n->RouteHi = 0;
    n->Flags = RDCU_TBT_VF_ACTIVE;
    n->Known = RDCU_TBT_VK_DEPTH | RDCU_TBT_VK_PORT | RDCU_TBT_VK_TYPE | RDCU_TBT_VK_ROUTE;
    return n;
}

static RDCU_TBT_VIEW_NODE *tunnel(unsigned long type, unsigned long depth, unsigned long lo, unsigned long nearlo,
                                  unsigned long src, unsigned long dst, unsigned long flags)
{
    RDCU_TBT_VIEW_NODE *n = vnode(RDCU_TBT_VN_TUNNEL);
    n->Type = type;
    n->Depth = depth;
    n->Port = 1;
    n->RouteLo = lo;
    n->RouteHi = 0;
    n->NearRouteLo = nearlo;
    n->NearRouteHi = 0;
    n->Src = src;
    n->Dst = dst;
    n->State = RDCU_TBT_TUN_UP;
    n->Flags = flags;
    n->Known = RDCU_TBT_VK_TYPE | RDCU_TBT_VK_DEPTH | RDCU_TBT_VK_PORT | RDCU_TBT_VK_ROUTE | RDCU_TBT_VK_STATE |
               RDCU_TBT_VK_NEAR_ROUTE | RDCU_TBT_VK_SRC | RDCU_TBT_VK_DST;
    return n;
}

/* a software connection manager: the host router with two lanes, its host
   interface adapter, a PCIe and a USB3 downstream adapter; a dock behind host
   port 1 with a lane and a PCIe upstream adapter; the PCIe tunnel to it, found
   built at the start */
static void group_software(void)
{
    RDCU_TBT_VIEW_NODE *n;
    unsigned k;
    vbegin(RDCU_TBT_KIND_SOFTWARE);
    n = router(0, 0, 0, RDCU_TBT_VF_USB4);
    n->Ids = 0x9A1B8086UL;
    n->Adapters = 12;
    n->Gen = RDCU_TBT_GEN_USB4;
    n->Known |= RDCU_TBT_VK_IDS | RDCU_TBT_VK_ADAPTERS | RDCU_TBT_VK_GEN;
    n = adapter(0, 0, 1, RDCU_TBT_ADP_LANE);
    n->State = 2UL << 26 | 0x00110000UL;    /* CL0, with other bits set */
    n->Known |= RDCU_TBT_VK_STATE;
    adapter(0, 0, 2, RDCU_TBT_ADP_LANE);    /* its state not known */
    adapter(0, 0, 5, RDCU_TBT_ADP_HI);      /* left out */
    adapter(0, 0, 9, RDCU_TBT_ADP_PCIE_DOWN);
    adapter(0, 0, 12, RDCU_TBT_ADP_USB3_DOWN);
    n = router(1, 1, 1, RDCU_TBT_VF_USB4 | RDCU_TBT_VF_ACTIVE);
    n->Ids = 0x1234ABCDUL;
    n->Adapters = 10;
    n->Known |= RDCU_TBT_VK_IDS | RDCU_TBT_VK_ADAPTERS | RDCU_TBT_VK_VENDOR | RDCU_TBT_VK_MODEL;
    strcpy(n->Vendor, "Acme");
    strcpy(n->Model, "Dock 4");
    n = adapter(1, 1, 1, RDCU_TBT_ADP_LANE);
    n->State = 7UL << 26;
    n->Known |= RDCU_TBT_VK_STATE;
    adapter(1, 1, 9, RDCU_TBT_ADP_PCIE_UP);
    tunnel(RDCU_TBT_VT_PCIE, 1, 1, 0, 9, 9, RDCU_TBT_VF_ACTIVE | RDCU_TBT_VF_FOUND);
    k = conv(vend(RDCU_TBT_KIND_SOFTWARE));
    CHECK(k == 10, "the host, two routers, six adapters (the host interface's left out), a tunnel");
    /* the host */
    CHECK(out[0].type == RDCU_TN_HOST && out[0].tunnel == RDCU_TV_WHOLE, "host: the view whole");
    CHECK(out[0].flags == ((RDCU_TM_SOFTWARE << RDCU_TNF_MODESHIFT) | RDCU_TNF_ACTIVE), "host: software, active");
    CHECK(out[0].route_lo == 0x0AD2UL && out[0].vendor == 0x8086 && out[0].device == 0x9A1B, "host: from the scan");
    CHECK(out[0].bw_up == RDCU_TN_NONE32 && out[0].bw_down == RDCU_TN_NONE32, "host: version and mode not known");
    /* the host router */
    CHECK(out[1].type == RDCU_TN_ROUTER && out[1].depth == 0 && out[1].port == 0, "host router: depth 0, port 0 known");
    CHECK(out[1].route_lo == 0 && out[1].route_hi == 0, "host router: route 0, a known 0");
    CHECK(out[1].flags == RDCU_TNF_USB4, "host router: USB4, not active");
    CHECK(out[1].nhops == 12 && out[1].vendor == 0x8086 && out[1].device == 0x9A1B, "host router: adapters, ids");
    CHECK(out[1].name[0] == 0 && out[1].tunnel == 0 && out[1].bw_up == 0, "host router: no name; unused fields 0");
    /* its adapters */
    CHECK(out[2].type == RDCU_TN_ADAPTER && out[2].port == 1 && out[2].tunnel == RDCU_TT_LANE, "lane 1");
    CHECK(out[2].src == RDCU_LS_CL0 && out[2].dst == RDCU_TN_NONE8, "lane 1: CL0 from bits 29:26; its far router not known");
    CHECK(out[2].flags == 0 && out[2].bw_up == RDCU_TN_NONE32, "lane 1: not in use; no USB4 mark the view does not give");
    CHECK(!strcmp(out[2].name, "lane"), "lane 1: named");
    CHECK(out[3].port == 2 && out[3].src == RDCU_TN_NONE8, "lane 2: its state not known");
    CHECK(out[4].port == 9 && out[4].tunnel == RDCU_TT_PCIE && out[4].src == 0 && out[4].dst == 0, "PCIe down");
    CHECK(out[4].flags == RDCU_TNF_ACTIVE, "PCIe down: in use by the tunnel's near end");
    CHECK(!strcmp(out[4].name, "PCIe down"), "PCIe down: named");
    CHECK(out[5].port == 12 && out[5].tunnel == RDCU_TT_USB3 && out[5].flags == 0, "USB3 down, not in use");
    /* the dock */
    CHECK(out[6].type == RDCU_TN_ROUTER && out[6].depth == 1 && out[6].port == 1 && out[6].route_lo == 1, "dock");
    CHECK(out[6].flags == (RDCU_TNF_USB4 | RDCU_TNF_ACTIVE), "dock: USB4, approved");
    CHECK(!strcmp(out[6].name, "Acme Dock 4") && out[6].vendor == 0xABCD && out[6].device == 0x1234, "dock: names, ids");
    CHECK(out[7].src == RDCU_LS_CLD && out[7].route_lo == 1, "dock's lane: unplugged");
    CHECK(out[8].port == 9 && (out[8].flags & RDCU_TNF_ACTIVE), "dock's PCIe up: in use by the tunnel's far end");
    /* the tunnel */
    CHECK(out[9].type == RDCU_TN_TUNNEL && out[9].tunnel == RDCU_TT_PCIE, "tunnel: PCIe");
    CHECK(out[9].depth == 1 && out[9].port == 0 && out[9].route_lo == 1, "tunnel: to depth 1 from the host router");
    CHECK(out[9].src == 9 && out[9].dst == 9 && out[9].nhops == RDCU_TN_NONE8, "tunnel: its ends; hops not known");
    CHECK(out[9].flags == (RDCU_TNF_ACTIVE | RDCU_TNF_FIRMWARE), "tunnel: up, found built");
    CHECK(out[9].bw_up == RDCU_TN_NONE32 && out[9].bw_down == RDCU_TN_NONE32, "tunnel: bandwidth not known");
    CHECK(!strcmp(out[9].name, "PCIe tunnel"), "tunnel: named");
    CHECK(((unsigned char *)&out[10])[0] == 0x5A, "nothing written past the answer");
    /* the same answer counted with no buffer, and cut by a short one */
    {
        struct rdcu_tbn_host h = host(RDCU_TBN_WHOLE);
        unsigned long b = vend(RDCU_TBT_KIND_SOFTWARE);
        CHECK(rdcu_tbn_convert(&vw, b, &h, 0, 0) == 10, "counted with no buffer");
        memset(out, 0x5A, sizeof(out));
        CHECK(rdcu_tbn_convert(&vw, b, &h, out, 3) == 10, "counted past a short buffer");
        CHECK(out[2].type == RDCU_TN_ADAPTER && ((unsigned char *)&out[3])[0] == 0x5A, "three written, no more");
    }
}

/* fields not known, a known 0, a value past FEh, a tunnel deeper down */
static void group_unknown(void)
{
    RDCU_TBT_VIEW_NODE *n;
    unsigned k;
    vbegin(RDCU_TBT_KIND_SOFTWARE);
    n = vnode(RDCU_TBT_VN_ROUTER);          /* nothing known */
    n = router(300, 0, 0x0201UL, 0);        /* depth past FEh */
    n->Adapters = 0;
    n->Known |= RDCU_TBT_VK_ADAPTERS;
    n = vnode(RDCU_TBT_VN_ADAPTER);         /* nothing known */
    n = adapter(2, 0x0201UL, 3, 0x123456UL); /* a kind not named */
    n = tunnel(RDCU_TBT_VT_DP, 2, 0x0201UL, 0x01UL, 11, 12, RDCU_TBT_VF_ACTIVE);
    n->Known &= ~(RDCU_TBT_VK_DST);
    n = tunnel(RDCU_TBT_VT_USB3, 3, 0x030201UL, 0x0201UL, 4, 5, 0);
    n->BwUp = 0;
    n->BwDown = 5000;
    n->Known |= RDCU_TBT_VK_BW;
    n->Known &= ~(RDCU_TBT_VK_NEAR_ROUTE);
    n = tunnel(77, 1, 1, 0, 1, 1, 0);       /* a kind not named */
    n->Known &= ~(RDCU_TBT_VK_DEPTH);
    n->NearRouteLo = 5;
    n = vnode(99);                          /* a node kind not named: left out */
    k = conv(vend(RDCU_TBT_KIND_SOFTWARE));
    CHECK(k == 8, "seven nodes and the host; the unnamed kind left out");
    CHECK(out[1].depth == RDCU_TN_NONE8 && out[1].port == RDCU_TN_NONE8 && out[1].nhops == RDCU_TN_NONE8,
          "router: depth, port, adapters not known");
    CHECK(out[1].vendor == RDCU_TN_NONE16 && out[1].device == RDCU_TN_NONE16, "router: ids not known");
    CHECK(out[1].route_lo == RDCU_TN_NONE32 && out[1].route_hi == RDCU_TN_NONE32, "router: route not known");
    CHECK(out[1].flags == 0 && out[1].name[0] == 0, "router: no flag, no name");
    CHECK(out[2].depth == RDCU_TN_NONE8 && out[2].nhops == 0, "a depth past FEh not known; a known 0");
    CHECK(out[2].port == 2, "a router two deep: the parent's adapter its route's last level gives, not the host's port");
    CHECK(out[3].tunnel == RDCU_TN_NONE8 && out[3].src == RDCU_TN_NONE8 && out[3].dst == RDCU_TN_NONE8,
          "adapter: kind not known");
    CHECK(!strcmp(out[3].name, "?") && out[3].port == RDCU_TN_NONE8 && out[3].route_lo == RDCU_TN_NONE32,
          "adapter: nothing known");
    CHECK(out[4].tunnel == RDCU_TN_NONE8 && !strcmp(out[4].name, "other"), "adapter: a kind not named");
    CHECK(out[5].tunnel == RDCU_TT_DP && out[5].port == 1 && out[5].dst == RDCU_TN_NONE8 && out[5].src == 11,
          "DisplayPort tunnel: near depth 1, its far end not known");
    CHECK(!strcmp(out[5].name, "DisplayPort tunnel"), "DisplayPort tunnel: named");
    CHECK(out[6].port == RDCU_TN_NONE8 && out[6].bw_up == 0 && out[6].bw_down == 5000 && out[6].flags == 0,
          "USB3 tunnel: near router not known; a known bandwidth of 0 kept");
    CHECK(out[7].tunnel == RDCU_TN_NONE8 && out[7].port == 1 && !strcmp(out[7].name, "tunnel"),
          "a tunnel of no named kind; its near router's depth from its route");
    CHECK(out[7].depth == RDCU_TN_NONE8, "its depth not known");
}

/* a firmware connection manager and its devices */
static void group_firmware(void)
{
    RDCU_TBT_VIEW_NODE *n;
    unsigned k;
    vbegin(RDCU_TBT_KIND_FIRMWARE);
    vw.n[0].Security = 1;
    vw.n[0].Firmware = 0x2A;
    vw.n[0].Known |= RDCU_TBT_VK_SECURITY | RDCU_TBT_VK_FIRMWARE;
    n = vnode(RDCU_TBT_VN_DEVICE);
    n->Depth = 1;
    n->Port = 1;
    n->RouteLo = 1;
    n->RouteHi = 0;
    n->Ids = 0x00011234UL;
    n->ShortId = 0x1A2B;
    n->Flags = RDCU_TBT_VF_APPROVED | RDCU_TBT_VF_FOUND;
    n->Known = RDCU_TBT_VK_DEPTH | RDCU_TBT_VK_PORT | RDCU_TBT_VK_ROUTE | RDCU_TBT_VK_IDS | RDCU_TBT_VK_SHORT_ID;
    n = vnode(RDCU_TBT_VN_DEVICE);
    n->Depth = 2;
    n->Port = 3;
    n->Known = RDCU_TBT_VK_DEPTH | RDCU_TBT_VK_PORT | RDCU_TBT_VK_VENDOR | RDCU_TBT_VK_MODEL;
    strcpy(n->Vendor, "Vendor\x01Name 0123456789abcdefghi");
    strcpy(n->Model, "Model 0123456789");
    n = vnode(RDCU_TBT_VN_DEVICE);
    k = conv(vend(RDCU_TBT_KIND_FIRMWARE));
    CHECK(k == 4, "the host and three devices");
    CHECK(out[0].flags == ((RDCU_TM_FIRMWARE << RDCU_TNF_MODESHIFT) | RDCU_TNF_ACTIVE), "host: firmware, active");
    CHECK(out[0].bw_down == 1 && out[0].bw_up == RDCU_TN_NONE32, "host: its security level");
    CHECK(out[1].type == RDCU_TN_ICMDEV && out[1].depth == 1 && out[1].port == 1 && out[1].route_lo == 1, "device 1");
    CHECK(out[1].flags == (RDCU_TNF_ACTIVE | RDCU_TNF_APPROVED | RDCU_TNF_FIRMWARE), "device 1: approved at boot");
    CHECK(out[1].vendor == 0x1234 && out[1].device == 0x0001, "device 1: ids");
    CHECK(out[1].bw_up == RDCU_TN_NONE32 && out[1].bw_down == RDCU_TN_NONE32, "device 1: its UUID's words not known");
    CHECK(!strcmp(out[1].name, "short id 1a2b"), "device 1: named by its short id");
    CHECK(out[2].flags == RDCU_TNF_ACTIVE && out[2].route_lo == RDCU_TN_NONE32, "device 2: not approved, route not known");
    CHECK(strlen(out[2].name) == 35 && !strncmp(out[2].name, "Vendor?Name", 11), "device 2: its name cut, made printable");
    CHECK(!strcmp(out[3].name, "?") && out[3].depth == RDCU_TN_NONE8 && out[3].vendor == RDCU_TN_NONE16,
          "device 3: nothing known");
    /* a host with no connection manager running: no mode, not active */
    vbegin(RDCU_TBT_KIND_NONE);
    k = conv(vend(RDCU_TBT_KIND_NONE));
    CHECK(k == 1 && out[0].flags == 0 && out[0].tunnel == RDCU_TV_WHOLE, "a host with no connection manager");
    /* a host node whose kind is not known */
    vbegin(RDCU_TBT_KIND_SOFTWARE);
    vw.n[0].Known = 0;
    k = conv(vend(RDCU_TBT_VIEW_NONE));
    CHECK(k == 1 && out[0].flags == 0, "a host whose connection manager is not known");
}

/* a truncated view, and views that cannot be read */
static void group_short(void)
{
    unsigned long b;
    unsigned k;
    vbegin(RDCU_TBT_KIND_SOFTWARE);
    router(0, 0, 0, RDCU_TBT_VF_TBT3);
    adapter(0, 0, 1, RDCU_TBT_ADP_LANE);
    b = vend(RDCU_TBT_KIND_SOFTWARE);
    vw.h.Needed = 7;
    k = conv(b);
    CHECK(k == 3 && out[0].tunnel == RDCU_TV_SHORT, "a truncated view: its nodes, marked short");
    CHECK(out[1].flags == RDCU_TNF_TBT && out[2].flags == 0, "a Thunderbolt router; its adapter not a USB4 router's");
    vend(RDCU_TBT_KIND_SOFTWARE);
    k = conv(b - 1);
    CHECK(k == 1 && out[0].tunnel == RDCU_TV_BADVIEW, "fewer bytes than its nodes");
    vend(RDCU_TBT_KIND_SOFTWARE);
    vw.h.Version = 2;
    k = conv(b);
    CHECK(k == 1 && out[0].tunnel == RDCU_TV_BADVIEW && out[0].flags == 0, "another version");
    vend(RDCU_TBT_KIND_SOFTWARE);
    vw.h.NodeBytes = sizeof(RDCU_TBT_VIEW_NODE) + 4;
    k = conv(b);
    CHECK(k == 1 && out[0].tunnel == RDCU_TV_BADVIEW, "another node size");
    vend(RDCU_TBT_KIND_SOFTWARE);
    vw.h.HeadBytes = 4;
    k = conv(b);
    CHECK(k == 1 && out[0].tunnel == RDCU_TV_BADVIEW, "another head size");
    k = conv(sizeof(RDCU_TBT_VIEW_HEAD) - 1);
    CHECK(k == 1 && out[0].tunnel == RDCU_TV_BADVIEW, "less than a head");
    {
        struct rdcu_tbn_host h = host(RDCU_TBN_WHOLE);
        CHECK(rdcu_tbn_convert(0, 100, &h, out, MAXOUT) == 1 && out[0].tunnel == RDCU_TV_BADVIEW, "no view given");
    }
    vend(RDCU_TBT_KIND_SOFTWARE);
    vw.h.Nodes = 0;
    vw.h.Needed = 0;
    k = conv(b);
    CHECK(k == 1 && out[0].tunnel == RDCU_TV_WHOLE && out[0].flags == 0, "a view of no nodes: the host alone, whole");
}

#endif

int main(void)
{
    struct rdcu_tbn_host h = host(RDCU_TBN_WHOLE);
    CHECK(sizeof(struct rdcu_tbnode) == 64, "the node's 64 bytes");
    host_alone(RDCU_TBN_BUSY, "busy: the host alone");
    host_alone(RDCU_TBN_NOHANDLE, "no handle: the host alone");
    host_alone(RDCU_TBN_NOROOM, "no room: the host alone");
    h.name = 0;
    memset(out, 0x5A, sizeof(out));
    CHECK(rdcu_tbn_convert(0, 0, &h, out, 0) == 1 && ((unsigned char *)out)[0] == 0x5A, "counted with no room, nothing written");
    CHECK(rdcu_tbn_convert(0, 0, &h, out, 1) == 1 && !strcmp(out[0].name, "USB4 host interface"),
          "a host with no name from the table");
#ifdef RDCU_TBT_VIEW_VERSION
    printf("tbnmodel: the core's view, RDCU_TBT_VIEW_VERSION %lu\n", (unsigned long)RDCU_TBT_VIEW_VERSION);
    group_software();
    group_unknown();
    group_firmware();
    group_short();
#else
    printf("tbnmodel: the core's rdcutbt.h has no view: the host node alone\n");
    host_alone(RDCU_TBN_WHOLE, "built without the view: the host alone");
#endif
    printf("tbnmodel: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
