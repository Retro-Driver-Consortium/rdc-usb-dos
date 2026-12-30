/* The optional parts of the enhanced mode driver (design record 0010, section
   23; the interface: src/include/rdcuvpart.h): which are taken, what they hold,
   and their entries. Nothing here touches keyboard, mouse or disks. */
#include "rdcuvsvc.h"
/* the core's codes of these two names; the interface's stand here */
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapi.h"
#include "rdcuvprt.h"

#define PAGE_FIXED_ZERO 0x09UL
#define HELD_MAX 96u            /* a camera's stream takes 33 */
#define USERS_MAX 64u           /* machines alive at once that have called a part */
#define MAPS_MAX 32u            /* the sound engine's streams */

extern void __cdecl vmm_page_free(u32 handle);
extern void __cdecl rdcu_vmm_lin_unlock(u32 page, u32 pages);

extern RDCU_UPTR __cdecl rdcu_vmm_dos_base(void);

static const struct rdcu_vpart *parts[RDCU_VPART_COUNT];
/* The hand-over's switch of each part, in the parts' order. */
static const unsigned long left_out[RDCU_VPART_COUNT] = { RDHO_SW_NOSER, RDHO_SW_NOSND, RDHO_SW_NOCAM };
static struct { void *at; u32 handle; unsigned owner; } held[HELD_MAX];
static unsigned current;                /* the part whose entry runs, plus 1 */
/* Each machine that has called a part, until the parts were told of its end: the
   notice marks its place, so that no number of ends between two passes loses one. */
static struct { volatile unsigned long vm; volatile int ended; } users[USERS_MAX];
static struct rdcu_vpart_core core;
static struct { u32 linear, bytes; unsigned long vm; unsigned owner; } maps[MAPS_MAX];
static struct { unsigned long vm, farptr, linear, bytes; int taken; } ring;

static const unsigned short range[RDCU_VPART_COUNT][2] = {
    { RDCU_FN_SER_PORTS, RDCU_FN_SER_RATE },    /* the transfers stay with DOS (record 0016, section 15) */
    { RDCU_FN_AUD_DEVS, RDCU_FN_AUD_MIDIIN },
    { RDCU_FN_CAM_DEVS, RDCU_FN_CAM_FRAME },
    { 0, 0 }
};

static void *part_alloc(unsigned long bytes)
{
    u32 pages = (bytes + 4095UL) >> 12, phys = 0, at = 0, handle;
    unsigned i;

    if (!current || !bytes || !pages)
        return 0;
    for (i = 0; i < HELD_MAX && held[i].at; ++i)
        ;
    if (i == HELD_MAX)
        return 0;
    handle = vmm_page_alloc(pages, 0, 0, PAGE_FIXED_ZERO, &phys, &at);
    if (!handle)
        return 0;
    held[i].at = (void *)at;
    held[i].handle = handle;
    held[i].owner = current;
    return held[i].at;
}

static void part_free(void *p)
{
    unsigned i;

    /* current 0: a class binding's callback, which runs outside the part's entries */
    for (i = 0; i < HELD_MAX; ++i)
        if (p && held[i].at == p && (!current || held[i].owner == current)) {
            vmm_page_free(held[i].handle);
            held[i].at = 0;
        }
}

static void unlock(unsigned i)
{
    u32 first = maps[i].linear >> 12;

    rdcu_vmm_lin_unlock(first, ((maps[i].linear + maps[i].bytes - 1) >> 12) - first + 1);
    maps[i].linear = 0;
}

static void *part_map(const struct rdcu_vcaller *c, unsigned long farptr, unsigned long bytes)
{
    unsigned i;

    if (!current || !ring.linear || ring.taken || !c || c->vm != ring.vm || farptr != ring.farptr ||
        !bytes || bytes > ring.bytes)
        return 0;
    for (i = 0; i < MAPS_MAX && maps[i].linear; ++i)
        ;
    if (i == MAPS_MAX)
        return 0;
    ring.taken = 1;
    maps[i].linear = (u32)ring.linear;
    maps[i].bytes = (u32)ring.bytes;            /* the whole locked span */
    maps[i].vm = ring.vm;
    maps[i].owner = current;
    return (void *)ring.linear;
}

static void part_unmap(void *p, unsigned long bytes)
{
    unsigned i;

    (void)bytes;
    for (i = 0; i < MAPS_MAX; ++i)
        if (p && maps[i].linear == (u32)p && (!current || maps[i].owner == current)) {
            unlock(i);
            return;
        }
}

static int part_mapped(const void *p)
{
    unsigned i;

    for (i = 0; i < MAPS_MAX; ++i)
        if (p && maps[i].linear == (u32)p)
            return 1;
    return 0;
}

void rdcu_vpart_ring(unsigned long vm, unsigned long farptr, unsigned long linear, unsigned long bytes)
{
    ring.vm = vm;
    ring.farptr = farptr;
    ring.linear = linear;
    ring.bytes = bytes;
    ring.taken = 0;
}

void rdcu_vpart_ring_drop(unsigned long vm)
{
    u32 first;

    if (!ring.linear || ring.taken || ring.vm != vm)
        return;
    first = (u32)ring.linear >> 12;
    rdcu_vmm_lin_unlock(first, (((u32)ring.linear + (u32)ring.bytes - 1) >> 12) - first + 1);
    ring.linear = 0;
    ring.taken = 1;                     /* nothing left for the call to unlock */
}

int rdcu_vpart_ring_taken(unsigned long vm)
{
    int taken = ring.taken;

    if (ring.vm != vm)                  /* another machine's by now: this one's was dropped */
        return 1;

    ring.linear = 0;
    ring.taken = 0;
    return taken;
}

static unsigned long part_now(void)
{
    return rdcv_ms();
}

static void part_log(const char *line)
{
    rdcv_log(line);
}

/* The sound part's pages are not taken back, neither after a stop nor after a failed
   start: its class rows stay registered, and their service and a detach that waits still
   reach the records in those pages. They go with Windows. */
static unsigned long part_bridge_at(void)
{
    return rdcu_offered.settings.bridge;
}

static volatile unsigned char *part_dos(unsigned long linear)
{
    RDCU_UPTR base = rdcu_vmm_dos_base();

    return base == (RDCU_UPTR)-1 ? 0 : (volatile unsigned char *)(base + linear);
}

static void take_back(unsigned owner)
{
    unsigned i;

    for (i = 0; i < HELD_MAX; ++i)
        if (held[i].at && held[i].owner == owner && owner != RDCU_VPART_SOUND + 1) {
            vmm_page_free(held[i].handle);
            held[i].at = 0;
        }
    for (i = 0; i < MAPS_MAX; ++i)
        if (maps[i].linear && maps[i].owner == owner)
            unlock(i);
}

int rdcu_vpart_add(rdcu_vpart_entry_fn entry)
{
    const struct rdcu_vpart *p;
    unsigned id, before = current;
    int refused = 0;

    core.size = sizeof(core);
    core.abi = RDCU_VPART_ABI;
    core.alloc = part_alloc;
    core.free = part_free;
    core.map = part_map;
    core.unmap = part_unmap;
    core.now_ms = part_now;
    core.log = part_log;
    core.bridge_at = part_bridge_at;
    core.dos = part_dos;
    core.mapped = part_mapped;
    p = entry ? entry(&core) : 0;
    /* size and abi before anything else of the table */
    if (!p || p->size < sizeof(*p) || p->abi != RDCU_VPART_ABI || p->id >= RDCU_VPART_COUNT)
        return 0;
    id = p->id;
    /* A part the user left out is not started: it registers nothing and takes no
       memory (record 0055, section 6). */
    if (rdcu_offered.settings.ownership & left_out[id])
        return 0;
    if (parts[id] || p->fn_first != range[id][0] || p->fn_last != range[id][1] || (p->fn_last && !p->call))
        return 0;
    current = id + 1;
    if (p->start)
        refused = p->start();
    current = before;
    if (refused) {
        take_back(id + 1);
        return 0;
    }
    parts[id] = p;
    return 1;
}

/* The parts built in, each by its own units (scripts/build-win386.py, --part). One that
   is taken already is not started again. */
void rdcu_vpart_load(void)
{
#ifdef RDCU_PART_SERIAL
    (void)rdcu_vpart_add(rdcu_vser_part);
#endif
#ifdef RDCU_PART_SOUND
    (void)rdcu_vpart_add(rdcu_vsnd_part);
#endif
#ifdef RDCU_PART_CAMERA
    (void)rdcu_vpart_add(rdcu_vcam_part);
#endif
}

const struct rdcu_vpart *rdcu_vpart_of(const struct rdcu_apireq *r)
{
    unsigned i, fn = r->fn;

    for (i = 0; i < RDCU_VPART_COUNT; ++i)
        if (parts[i] && parts[i]->fn_last && fn >= parts[i]->fn_first && fn <= parts[i]->fn_last)
            return parts[i];
    return 0;
}

int rdcu_vpart_ringed(const struct rdcu_apireq *r)
{
    return r->fn == RDCU_FN_AUD_OPEN;
}

int rdcu_vpart_user(unsigned long vm)
{
    unsigned i, at = USERS_MAX;

    for (i = 0; i < USERS_MAX && users[i].vm != vm; ++i)
        if (!users[i].vm && at == USERS_MAX)
            at = i;
    if (i < USERS_MAX)                  /* ended and not told yet: the handle is a new machine's */
        return !users[i].ended;
    if (at == USERS_MAX)                /* nothing is opened that could not be closed */
        return 0;
    users[at].ended = 0;
    users[at].vm = vm;
    return 1;
}

unsigned short rdcu_vpart_call(const struct rdcu_vpart *part, struct rdcu_apireq *r, void *buf,
                               const struct rdcu_vcaller *c)
{
    unsigned short status;

    current = part->id + 1u;
    status = part->call(r, buf, c);
    current = 0;
    return status;
}

unsigned rdcu_vpart_held(void)
{
    unsigned i, n = 0;

    for (i = 0; i < RDCU_VPART_COUNT; ++i)
        n += parts[i] != 0;
    return n;
}

int rdcu_vpart_vm_gone(unsigned long vm)
{
    unsigned i;
    int called = 0;

    for (i = 0; i < USERS_MAX; ++i)
        if (users[i].vm == vm)
            users[i].ended = called = 1;
    /* The machine's memory goes, and the parts may be told late: nothing of it stays locked
       or in use from here (core.mapped). */
    for (i = 0; i < MAPS_MAX; ++i)
        if (maps[i].linear && maps[i].vm == vm)
            unlock(i);
    return called;
}

void rdcu_vpart_service(unsigned long now_ms)
{
    unsigned i, j;
    unsigned long vm;

    for (j = 0; j < USERS_MAX; ++j) {
        vm = users[j].vm;
        if (!vm || !users[j].ended)
            continue;
        for (i = 0; i < RDCU_VPART_COUNT; ++i)
            if (parts[i] && parts[i]->vm_gone) {
                current = i + 1;
                parts[i]->vm_gone(vm);
            }
        users[j].vm = 0;                /* marked ended until here: no call takes the place */
    }
    for (i = 0; i < RDCU_VPART_COUNT; ++i)
        if (parts[i] && parts[i]->service) {
            current = i + 1;
            parts[i]->service(now_ms);
        }
    current = 0;
}

void rdcu_vpart_lost(void)
{
    unsigned i;

    for (i = 0; i < RDCU_VPART_COUNT; ++i)
        if (parts[i]) {
            if (parts[i]->lost)
                parts[i]->lost();
            parts[i] = 0;
        }
}

void rdcu_vpart_stop(int fatal)
{
    unsigned i;

    for (i = 0; i < RDCU_VPART_COUNT; ++i)
        if (parts[i]) {
            if (parts[i]->stop) {
                current = i + 1;
                parts[i]->stop(fatal);
                current = 0;
            }
            parts[i] = 0;
            if (!fatal)                 /* after a fault a part may not have let go */
                take_back(i + 1);
        }
}
