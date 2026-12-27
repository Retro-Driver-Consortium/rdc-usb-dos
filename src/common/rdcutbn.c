/* rdcutbn.c - the converter of rdc-usb-core's Thunderbolt and USB4 view
   (RdcuTbtView, its rdcutbt.h from contract 0.17) into the nodes of the
   interface's RDCU_FN_TBTREE, WINUSB's struct wintbnode as src/include/rdcuapi.h
   names it (design record 0034, section 7.1; roadmap task 10.7; questions 951
   to 955).

   Written new in rdc-usb-dos; not from WINUSB. What WINUSB 1.2 writes in each
   field (its src/core/tbt.c, tbt_api_tree, and src/core/icm.c, icm_api_tree, at
   commit 931b07f) is kept as the field's meaning; a field the view does not give
   in that meaning is not known. A field a node's kind uses whose value is not
   known is all ones (RDCU_TN_NONE8, _NONE16, _NONE32), never 0, which is a value,
   and a known value that does not fit its byte (above FEh) is written as not
   known too; a field the kind does not use is 0, as WINUSB leaves it. The flags
   have no mark of their own: a flag is set only where the view says it.

   Each field, by the node's kind (the view's field, and its bit of Known):

   host     type RDCU_TN_HOST; depth, port 0; flags: the connection manager the
            view's host node names (Type) in bits 5:4, RDCU_TM_SOFTWARE or
            RDCU_TM_FIRMWARE, and RDCU_TNF_ACTIVE with either; vendor, device
            and route_lo from the scan of PCI (its location), route_hi 0;
            tunnel: how much of the view follows (RDCU_TV_); src, dst, nhops 0;
            bw_up (WINUSB: the host interface's version) not known; bw_down
            (WINUSB: the firmware's security level, or its mode) Security under
            the firmware's connection manager, else not known; name: the name
            rdc-usb-core's table gives it. The firmware's version the view gives
            has no field here.
   router   type RDCU_TN_ROUTER; depth Depth; port (WINUSB: the adapter of
            its parent it hangs on) its route's last level, the adapter number
            the route string gives for it (USB4 specification, section 6.4.2.2;
            rdc-usb-core's TbtRouteLevel), 0 for the host router (route 0), not
            known with its route; flags RDCU_TNF_USB4 (a USB4 router), RDCU_TNF_TBT (a
            Thunderbolt router; not WINUSB's), RDCU_TNF_ACTIVE (approved);
            vendor and device from Ids; route Route; nhops Adapters (its
            highest adapter number, as WINUSB's nports); tunnel, src, dst, bw
            0; name: Vendor and Model.
   adapter  type RDCU_TN_ADAPTER; one for each adapter of the view but the host
            interface's own, which WINUSB leaves out; depth Depth; port Port
            (its number); route Route (its router's); tunnel: its kind by Type
            (RDCU_TT_LANE, _PCIE, _USB3, _DP; another not known); a lane's src
            its state, LANE_ADP_CS_1 bits 29:26 (USB4 specification, section
            8.2.2.3; rdc-usb-core's tbt_regs.h, TBT_LANE1_STATE), from State,
            and its dst (WINUSB: the router at its other end) not known; another
            kind's src and dst 0; flags RDCU_TNF_USB4 (WINUSB: the adapter's own
            USB4 capability) never, since the view does not give it,
            RDCU_TNF_ACTIVE where a tunnel of the view names it as its
            near end (NearRoute and Src) or its far end (Route and Dst): the
            view marks every adapter it lists active, which means present;
            bw_up (WINUSB: its credits) not known; name: its kind in words.
   tunnel   type RDCU_TN_TUNNEL; depth Depth (its far router's); port: the near
            router's depth (WINUSB's), the levels of NearRoute, 0 for the host
            router's; route
            Route (the far router's); tunnel: its kind by Type; src Src, dst
            Dst; nhops (WINUSB: its hops) not known; flags RDCU_TNF_ACTIVE (up),
            RDCU_TNF_FIRMWARE (found built at the start); bw_up BwUp, bw_down
            BwDown (not known at the view's version 1); name: its kind.
   device   type RDCU_TN_ICMDEV; depth Depth; port Port (its link); vendor and
            device from Ids; route Route; flags RDCU_TNF_ACTIVE (WINUSB sets it
            for each device the firmware reports), RDCU_TNF_APPROVED,
            RDCU_TNF_FIRMWARE (approved before the system started); bw_up and
            bw_down (WINUSB: its UUID's first two words) not known; name: Vendor
            and Model, else its short id (a UUID's last 16 bits).

   A node of a kind the view does not name is left out. Shared by every host: it
   calls nothing. Built also for the build host against tests/dos-host/tbnmodel.c.
   Compiled on rdc-usb-core's contract (its src/include on the include path), as
   src/dos/rdcutb.c is. */
#include <rdcuhost.h>
#include <rdcutbt.h>
/* rdcuhost.h's statuses of the contract; rdcuapi.h names its own errors alike,
   and nothing here uses either */
#undef RDCU_E_BUSY
#undef RDCU_E_IO
#include "rdcuapi.h"
#include "rdcutbn.h"

/* the node's size and the view's states, held at compile time; its offsets are
   held by rdcuapi.c, as the interface's other structures' are (no C library header
   here: the image's units are compiled with none) */
typedef char rdcu_tn_size_[sizeof(struct rdcu_tbnode) == RDCU_TNO_BYTES && RDCU_TNO_BYTES == RDCU_TBN_BYTES ? 1 : -1];
typedef char rdcu_tn_states_[RDCU_TV_WHOLE == RDCU_TBN_WHOLE && RDCU_TV_BUSY == RDCU_TBN_BUSY &&
                             RDCU_TV_NOTBUILT == RDCU_TBN_NOTBUILT && RDCU_TV_NOHANDLE == RDCU_TBN_NOHANDLE &&
                             RDCU_TV_SHORT == RDCU_TBN_SHORT && RDCU_TV_NOROOM == RDCU_TBN_NOROOM &&
                             RDCU_TV_BADVIEW == RDCU_TBN_BADVIEW ? 1 : -1];

struct out {
    unsigned char *p;
    unsigned max, n;
};

static void zero(void *p, unsigned long n)
{
    unsigned char *s = (unsigned char *)p;
    while (n--) *s++ = 0;
}

static void copy(void *d, const void *s, unsigned long n)
{
    unsigned char *a = (unsigned char *)d;
    const unsigned char *b = (const unsigned char *)s;
    while (n--) *a++ = *b++;
}

/* a node counted, and written where it fits */
static void put(struct out *o, const struct rdcu_tbnode *t)
{
    if (o->n < o->max && o->p != 0) copy(o->p + (unsigned long)o->n * RDCU_TBN_BYTES, t, RDCU_TBN_BYTES);
    o->n++;
}

/* text appended to a node's name, printable ASCII only, cut to its 35 */
static unsigned name_add(struct rdcu_tbnode *t, unsigned at, const char *s, unsigned long most)
{
    unsigned long i;
    for (i = 0; i < most && s[i] != 0 && at < sizeof(t->name) - 1; i++)
        t->name[at++] = s[i] >= 0x20 && s[i] < 0x7F ? s[i] : '?';
    t->name[at] = 0;
    return at;
}

static void host_node(struct rdcu_tbnode *t, const struct rdcu_tbn_host *h, unsigned state)
{
    zero(t, sizeof(*t));
    t->type = RDCU_TN_HOST;
    t->vendor = (unsigned short)(h->id & 0xFFFFUL);
    t->device = (unsigned short)(h->id >> 16);
    t->route_lo = h->loc;
    t->tunnel = (unsigned char)state;
    t->bw_up = RDCU_TN_NONE32;
    t->bw_down = RDCU_TN_NONE32;
    (void)name_add(t, 0, h->name != 0 ? h->name : "USB4 host interface", sizeof(t->name));
}

#ifdef RDCU_TBT_VIEW_VERSION

static int known(const RDCU_TBT_VIEW_NODE *v, unsigned long bit)
{
    return (v->Known & bit) != 0;
}

/* a byte of a known value; not known, or past FEh, all ones */
static unsigned char b8(const RDCU_TBT_VIEW_NODE *v, unsigned long bit, unsigned long x)
{
    return known(v, bit) && x < 0xFFUL ? (unsigned char)x : (unsigned char)RDCU_TN_NONE8;
}

static unsigned long d32(const RDCU_TBT_VIEW_NODE *v, unsigned long bit, unsigned long x)
{
    return known(v, bit) ? x : RDCU_TN_NONE32;
}

static void ids(struct rdcu_tbnode *t, const RDCU_TBT_VIEW_NODE *v)
{
    if (known(v, RDCU_TBT_VK_IDS)) {
        t->vendor = (unsigned short)(v->Ids & 0xFFFFUL);
        t->device = (unsigned short)(v->Ids >> 16);
    } else {
        t->vendor = (unsigned short)RDCU_TN_NONE16;
        t->device = (unsigned short)RDCU_TN_NONE16;
    }
}

static void route(struct rdcu_tbnode *t, const RDCU_TBT_VIEW_NODE *v)
{
    t->route_lo = d32(v, RDCU_TBT_VK_ROUTE, v->RouteLo);
    t->route_hi = d32(v, RDCU_TBT_VK_ROUTE, v->RouteHi);
}

/* Vendor and Model, each where known; 1 where either was */
static int names(struct rdcu_tbnode *t, const RDCU_TBT_VIEW_NODE *v)
{
    unsigned at = 0;
    if (known(v, RDCU_TBT_VK_VENDOR)) at = name_add(t, at, v->Vendor, sizeof(v->Vendor));
    if (known(v, RDCU_TBT_VK_MODEL)) {
        if (at != 0) at = name_add(t, at, " ", 1);
        at = name_add(t, at, v->Model, sizeof(v->Model));
    }
    return at != 0;
}

static unsigned char kind_of(unsigned long type, int adapter)
{
    if (adapter) {
        switch (type) {
        case RDCU_TBT_ADP_LANE: return RDCU_TT_LANE;
        case RDCU_TBT_ADP_PCIE_DOWN: case RDCU_TBT_ADP_PCIE_UP: return RDCU_TT_PCIE;
        case RDCU_TBT_ADP_USB3_DOWN: case RDCU_TBT_ADP_USB3_UP: return RDCU_TT_USB3;
        case RDCU_TBT_ADP_DP_IN: case RDCU_TBT_ADP_DP_OUT: return RDCU_TT_DP;
        }
        return (unsigned char)RDCU_TN_NONE8;
    }
    switch (type) {
    case RDCU_TBT_VT_PCIE: return RDCU_TT_PCIE;
    case RDCU_TBT_VT_USB3: return RDCU_TT_USB3;
    case RDCU_TBT_VT_DP: return RDCU_TT_DP;
    }
    return (unsigned char)RDCU_TN_NONE8;
}

static const char *kind_name(unsigned long type, int adapter)
{
    if (adapter) {
        switch (type) {
        case RDCU_TBT_ADP_LANE: return "lane";
        case RDCU_TBT_ADP_PCIE_DOWN: return "PCIe down";
        case RDCU_TBT_ADP_PCIE_UP: return "PCIe up";
        case RDCU_TBT_ADP_USB3_DOWN: return "USB3 down";
        case RDCU_TBT_ADP_USB3_UP: return "USB3 up";
        case RDCU_TBT_ADP_DP_IN: return "DP in";
        case RDCU_TBT_ADP_DP_OUT: return "DP out";
        }
        return "other";
    }
    switch (type) {
    case RDCU_TBT_VT_PCIE: return "PCIe tunnel";
    case RDCU_TBT_VT_USB3: return "USB3 tunnel";
    case RDCU_TBT_VT_DP: return "DisplayPort tunnel";
    }
    return "tunnel";
}

/* the view's node i, copied out of its buffer, which has no alignment */
static void node_at(const unsigned char *b, unsigned long i, RDCU_TBT_VIEW_NODE *v)
{
    copy(v, b + sizeof(RDCU_TBT_VIEW_HEAD) + i * sizeof(RDCU_TBT_VIEW_NODE), sizeof(*v));
}

static int same_route(const RDCU_TBT_VIEW_NODE *a, unsigned long lo, unsigned long hi)
{
    return known(a, RDCU_TBT_VK_ROUTE) && a->RouteLo == lo && a->RouteHi == hi;
}

/* an adapter used by a tunnel of the view: its near end (NearRoute, Src) or its
   far end (Route, Dst) (question 955) */
static int in_use(const unsigned char *b, unsigned long nodes, const RDCU_TBT_VIEW_NODE *a)
{
    RDCU_TBT_VIEW_NODE v;
    unsigned long i;
    if (!known(a, RDCU_TBT_VK_ROUTE) || !known(a, RDCU_TBT_VK_PORT)) return 0;
    for (i = 0; i < nodes; i++) {
        node_at(b, i, &v);
        if (v.Kind != RDCU_TBT_VN_TUNNEL) continue;
        if (known(&v, RDCU_TBT_VK_NEAR_ROUTE) && known(&v, RDCU_TBT_VK_SRC) && v.NearRouteLo == a->RouteLo &&
            v.NearRouteHi == a->RouteHi && v.Src == a->Port)
            return 1;
        if (same_route(&v, a->RouteLo, a->RouteHi) && known(&v, RDCU_TBT_VK_DST) && v.Dst == a->Port) return 1;
    }
    return 0;
}

/* A route string's level k (from 0): its adapter number, 6 bits of a byte, the
   first four levels in its low word and the next three in its high word (USB4
   specification, section 6.4.2.2; rdc-usb-core's tbt_ring.c, TbtRouteLevel) */
#define ROUTE_LEVELS    7u

static unsigned long route_level(unsigned long lo, unsigned long hi, unsigned k)
{
    return (k < 4 ? lo >> (8 * k) : hi >> (8 * (k - 4))) & 0x3FUL;
}

/* its levels before the first 0 */
static unsigned route_depth(unsigned long lo, unsigned long hi)
{
    unsigned k;
    for (k = 0; k < ROUTE_LEVELS && route_level(lo, hi, k) != 0; k++)
        ;
    return k;
}

static void one(struct out *o, const unsigned char *b, unsigned long nodes, const RDCU_TBT_VIEW_NODE *v)
{
    struct rdcu_tbnode t;
    zero(&t, sizeof(t));
    switch (v->Kind) {
    case RDCU_TBT_VN_ROUTER:
        t.type = RDCU_TN_ROUTER;
        t.depth = b8(v, RDCU_TBT_VK_DEPTH, v->Depth);
        if (!known(v, RDCU_TBT_VK_ROUTE)) {
            t.port = (unsigned char)RDCU_TN_NONE8;
        } else {
            unsigned d = route_depth(v->RouteLo, v->RouteHi);
            t.port = (unsigned char)(d == 0 ? 0 : route_level(v->RouteLo, v->RouteHi, d - 1));
        }
        if (v->Flags & RDCU_TBT_VF_USB4) t.flags |= RDCU_TNF_USB4;
        if (v->Flags & RDCU_TBT_VF_TBT3) t.flags |= RDCU_TNF_TBT;
        if (v->Flags & RDCU_TBT_VF_ACTIVE) t.flags |= RDCU_TNF_ACTIVE;
        ids(&t, v);
        route(&t, v);
        t.nhops = b8(v, RDCU_TBT_VK_ADAPTERS, v->Adapters);
        (void)names(&t, v);
        break;
    case RDCU_TBT_VN_ADAPTER:
        if (known(v, RDCU_TBT_VK_TYPE) && v->Type == RDCU_TBT_ADP_HI) return;
        t.type = RDCU_TN_ADAPTER;
        t.depth = b8(v, RDCU_TBT_VK_DEPTH, v->Depth);
        t.port = b8(v, RDCU_TBT_VK_PORT, v->Port);
        route(&t, v);
        t.tunnel = known(v, RDCU_TBT_VK_TYPE) ? kind_of(v->Type, 1) : (unsigned char)RDCU_TN_NONE8;
        if (t.tunnel == RDCU_TT_LANE) {
            /* LANE_ADP_CS_1's Adapter State, bits 29:26 */
            t.src = b8(v, RDCU_TBT_VK_STATE, (v->State >> 26) & 0xFUL);
            t.dst = (unsigned char)RDCU_TN_NONE8;
        } else if (t.tunnel == (unsigned char)RDCU_TN_NONE8) {
            t.src = (unsigned char)RDCU_TN_NONE8;
            t.dst = (unsigned char)RDCU_TN_NONE8;
        }
        if (in_use(b, nodes, v)) t.flags |= RDCU_TNF_ACTIVE;
        t.bw_up = RDCU_TN_NONE32;
        (void)name_add(&t, 0, known(v, RDCU_TBT_VK_TYPE) ? kind_name(v->Type, 1) : "?", sizeof(t.name));
        break;
    case RDCU_TBT_VN_TUNNEL:
        t.type = RDCU_TN_TUNNEL;
        t.depth = b8(v, RDCU_TBT_VK_DEPTH, v->Depth);
        if (!known(v, RDCU_TBT_VK_NEAR_ROUTE))
            t.port = (unsigned char)RDCU_TN_NONE8;
        else
            t.port = (unsigned char)route_depth(v->NearRouteLo, v->NearRouteHi);
        route(&t, v);
        t.tunnel = known(v, RDCU_TBT_VK_TYPE) ? kind_of(v->Type, 0) : (unsigned char)RDCU_TN_NONE8;
        t.src = b8(v, RDCU_TBT_VK_SRC, v->Src);
        t.dst = b8(v, RDCU_TBT_VK_DST, v->Dst);
        t.nhops = (unsigned char)RDCU_TN_NONE8;
        if (v->Flags & RDCU_TBT_VF_ACTIVE) t.flags |= RDCU_TNF_ACTIVE;
        if (v->Flags & RDCU_TBT_VF_FOUND) t.flags |= RDCU_TNF_FIRMWARE;
        t.bw_up = d32(v, RDCU_TBT_VK_BW, v->BwUp);
        t.bw_down = d32(v, RDCU_TBT_VK_BW, v->BwDown);
        (void)name_add(&t, 0, known(v, RDCU_TBT_VK_TYPE) ? kind_name(v->Type, 0) : "tunnel", sizeof(t.name));
        break;
    case RDCU_TBT_VN_DEVICE:
        t.type = RDCU_TN_ICMDEV;
        t.depth = b8(v, RDCU_TBT_VK_DEPTH, v->Depth);
        t.port = b8(v, RDCU_TBT_VK_PORT, v->Port);
        t.flags = RDCU_TNF_ACTIVE;
        if (v->Flags & RDCU_TBT_VF_APPROVED) t.flags |= RDCU_TNF_APPROVED;
        if (v->Flags & RDCU_TBT_VF_FOUND) t.flags |= RDCU_TNF_FIRMWARE;
        ids(&t, v);
        route(&t, v);
        t.bw_up = RDCU_TN_NONE32;
        t.bw_down = RDCU_TN_NONE32;
        if (!names(&t, v)) {
            static const char hex[] = "0123456789abcdef";
            char id[14];
            unsigned k;
            if (known(v, RDCU_TBT_VK_SHORT_ID)) {
                copy(id, "short id ", 9);
                for (k = 0; k < 4; k++) id[9 + k] = hex[(v->ShortId >> (12 - 4 * k)) & 15];
                id[13] = 0;
                (void)name_add(&t, 0, id, sizeof(id));
            } else {
                (void)name_add(&t, 0, "?", 1);
            }
        }
        break;
    default:
        return;
    }
    put(o, &t);
}

#endif

unsigned rdcu_tbn_convert(const void *view, unsigned long bytes, const struct rdcu_tbn_host *h,
                          void *out, unsigned max)
{
    struct out o;
    struct rdcu_tbnode t;
    unsigned state = h->state;
#ifdef RDCU_TBT_VIEW_VERSION
    const unsigned char *b = (const unsigned char *)view;
    RDCU_TBT_VIEW_HEAD hd;
    RDCU_TBT_VIEW_NODE v;
    unsigned long nodes = 0, i;
#endif
    o.p = (unsigned char *)out;
    o.max = out != 0 ? max : 0;
    o.n = 0;
#ifdef RDCU_TBT_VIEW_VERSION
    if (state == RDCU_TBN_WHOLE) {
        zero(&hd, sizeof(hd));
        if (b == 0 || bytes < sizeof(hd)) {
            state = RDCU_TBN_BADVIEW;
        } else {
            copy(&hd, b, sizeof(hd));
            if (hd.Version != RDCU_TBT_VIEW_VERSION || hd.HeadBytes != sizeof(hd) ||
                hd.NodeBytes != sizeof(RDCU_TBT_VIEW_NODE) ||
                hd.Nodes > (bytes - sizeof(hd)) / sizeof(RDCU_TBT_VIEW_NODE))
                state = RDCU_TBN_BADVIEW;
            else if (hd.Nodes < hd.Needed)
                state = RDCU_TBN_SHORT;
            nodes = state == RDCU_TBN_BADVIEW ? 0 : hd.Nodes;
        }
    }
    host_node(&t, h, state);
    if (nodes != 0) {
        node_at(b, 0, &v);
        if (v.Kind == RDCU_TBT_VN_HOST && known(&v, RDCU_TBT_VK_TYPE)) {
            if (v.Type == RDCU_TBT_KIND_SOFTWARE)
                t.flags |= (unsigned char)(RDCU_TM_SOFTWARE << RDCU_TNF_MODESHIFT) | RDCU_TNF_ACTIVE;
            else if (v.Type == RDCU_TBT_KIND_FIRMWARE)
                t.flags |= (unsigned char)(RDCU_TM_FIRMWARE << RDCU_TNF_MODESHIFT) | RDCU_TNF_ACTIVE;
            if (v.Type == RDCU_TBT_KIND_FIRMWARE) t.bw_down = d32(&v, RDCU_TBT_VK_SECURITY, v.Security);
        }
    }
    put(&o, &t);
    for (i = 0; i < nodes; i++) {
        node_at(b, i, &v);
        if (v.Kind == RDCU_TBT_VN_HOST) continue;
        one(&o, b, nodes, &v);
    }
#else
    (void)view;
    (void)bytes;
    if (state == RDCU_TBN_WHOLE) state = RDCU_TBN_NOTBUILT;
    host_node(&t, h, state);
    put(&o, &t);
#endif
    return o.n;
}
