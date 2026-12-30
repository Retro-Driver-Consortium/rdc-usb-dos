/* The forwarded calls of the optional parts (design record 0010, section 23),
   in diskmod.c. */
#include "rdcuvprt.h"
#include "rdcuvapi.h"

#define API_BLOCK 0x24000UL     /* the caller's request block, linear */
#define API_BUF 0x48000UL       /* its buffer */

static struct {
    int calls, starts, services, stops, fatal, refuse, keep, woke;
    unsigned long nap;
    int reuse;                          /* the machine ends and VMM gives its handle out again */
    int die;                            /* the caller's machine ends as the worker comes to the call */
    unsigned char *ring;
    unsigned long gone, said;
    void *kept;
} fp;
static const struct rdcu_vpart_core *fp_core;

static int fp_start(void)
{
    ++fp.starts;
    fp.kept = fp_core->alloc(100);
    return fp.refuse;
}

static unsigned short fp_call(struct rdcu_apireq *r, void *buf, const struct rdcu_vcaller *c)
{
    unsigned char *b = buf;
    unsigned long i;

    CHECK(rdcv_on_work_stack() && c->vm);
    ++fp.calls;
    if (r->fn == RDCU_FN_AUD_OPEN) {
        CHECK(!buf && !fp_core->map(c, r->buf + 4, 16) && !fp_core->map(c, r->buf, r->buflen + 1));
        if (fp.keep) {
            fp.ring = fp_core->map(c, r->buf, r->buflen);
            CHECK(fp.ring != 0);
            fp.ring[0] = 0x5A;              /* the ring itself, not a copy */
        }
        r->retlen = 3;                      /* a handle */
        return RDCU_E_OK;
    }
    for (i = 0; b && i < r->buflen; ++i)
        b[i] = (unsigned char)(b[i] + 1);
    r->retlen = fp.said;
    return RDCU_E_PENDING;
}

static void fp_service(unsigned long now)
{
    unsigned long nap = fp.nap;

    (void)now;
    CHECK(rdcv_on_work_stack());
    ++fp.services;
    if (nap) {                                  /* a timed wait of the work stack, as a device's start makes */
        fp.nap = 0;
        rdcv_sleep(nap);
        ++fp.woke;
    }
}
static void fp_vm_gone(unsigned long vm) { CHECK(rdcv_on_work_stack()); fp.gone = vm; }
static void fp_stop(int fatal) { ++fp.stops; fp.fatal = fatal; }

static struct rdcu_vpart fp_table = {
    sizeof(struct rdcu_vpart), RDCU_VPART_ABI, RDCU_VPART_CAMERA, RDCU_FN_CAM_DEVS, RDCU_FN_CAM_FRAME, 0,
    fp_start, fp_call, fp_service, fp_vm_gone, fp_stop
};

static const struct rdcu_vpart *fp_entry(const struct rdcu_vpart_core *core)
{
    fp_core = core;
    return &fp_table;
}

/* One call of the resident part's: the block at API_BLOCK, the status it sets. */
static unsigned long api_arg1;
static unsigned short api_rsv;

static unsigned api(unsigned fn, unsigned long buflen, u32 buf)
{
    struct rdcu_apireq r;

    memset(&r, 0, sizeof(r));
    r.fn = (unsigned short)fn;
    r.status = RDCU_E_AWAY;
    r.arg1 = api_arg1;
    r.rsv = api_rsv;
    r.buflen = buflen;
    r.retlen = 0x55;
    r.buf = buf ? (buf & 15) | (buf >> 4) << 16 : 0;
    memcpy(v86[0] + API_BLOCK, &r, sizeof(r));
    client[14] = API_BLOCK >> 4;
    client[4] = 0;
    far_call(0, RDCU_VSEL_API, 1);
    memcpy(&r, v86[0] + API_BLOCK, sizeof(r));
    return r.status;
}

static unsigned long api_retlen(void)
{
    unsigned long n;
    memcpy(&n, v86[0] + API_BLOCK + 20, 4);
    return n;
}

static void sp_service(unsigned long now)
{
    (void)now;
    if (fp.reuse) {
        fp.reuse = 0;
        rdcu_vdisk_vm_gone((u32)control[0]);
        CHECK(!locked_pages);           /* the ring no part has mapped, at once */
    }
    if (fp.die) {
        fp.die = 0;
        vm_gone = 1;
    }
}

static struct rdcu_vpart sp_table = {
    sizeof(struct rdcu_vpart), RDCU_VPART_ABI, RDCU_VPART_SOUND, RDCU_FN_AUD_DEVS, RDCU_FN_AUD_MIDIIN, 0,
    0, fp_call, sp_service, 0, 0
};
static const struct rdcu_vpart *sp_entry(const struct rdcu_vpart_core *core)
{
    fp_core = core;
    return &sp_table;
}

/* The machines that have called a part, each told of when it ends, however many end
   before the worker's next pass. */
static struct { unsigned told, stops; unsigned long sum; } mn;
static unsigned short mn_call(struct rdcu_apireq *r, void *buf, const struct rdcu_vcaller *c)
{
    (void)r; (void)buf; (void)c;
    return RDCU_E_OK;
}
static void mn_vm_gone(unsigned long vm) { CHECK(rdcv_on_work_stack()); ++mn.told; mn.sum += vm; }
static void mn_stop(int fatal) { (void)fatal; CHECK(!"a fatal exit calls lost, not stop"); }
static void mn_lost(void) { ++mn.stops; }
static struct rdcu_vpart mn_table = {
    sizeof(struct rdcu_vpart), RDCU_VPART_ABI, RDCU_VPART_CAMERA, RDCU_FN_CAM_DEVS, RDCU_FN_CAM_FRAME, 0,
    0, mn_call, 0, mn_vm_gone, mn_stop, mn_lost
};
static const struct rdcu_vpart *mn_entry(const struct rdcu_vpart_core *core)
{
    fp_core = core;
    return &mn_table;
}

static unsigned mn_open(unsigned long vm)
{
    struct rdcu_apireq r;
    struct rdcu_vcaller c;

    memset(&r, 0, sizeof(r));
    r.fn = RDCU_FN_CAM_DEVS;
    c.vm = vm;
    if (!rdcu_vpart_user(vm))
        return RDCU_E_BUSY;
    return rdcu_vpart_call(rdcu_vpart_of(&r), &r, 0, &c);
}

static void api_machines(void)
{
    unsigned long i, sum = 0;
    unsigned taken = 0;

    CHECK(rdcu_vpart_add(mn_entry));
    for (i = 1; i <= 65; ++i)
        if (mn_open(0x1000 + i) == RDCU_E_OK) {
            ++taken;
            sum += 0x1000 + i;
        }
    CHECK(taken >= 64 && mn_open(0x1001) == RDCU_E_OK);    /* a machine keeps its place */
    /* the core's own calls take no place among the parts' machines */
    CHECK(api(RDCU_FN_USBTREE, 32, API_BUF) != RDCU_E_BUSY);
    for (i = 1; i <= 65; ++i)
        rdcu_vpart_vm_gone(0x1000 + i);                     /* no pass between them */
    fake_run_ms(500);
    CHECK(mn.told == taken && mn.sum == sum);
    CHECK(mn_open(0x2000) == RDCU_E_OK);                    /* their places are free again */
    rdcu_vpart_vm_gone(0x2000);
    fake_run_ms(500);
    CHECK(mn.told == taken + 1);
    /* a handle given out again before the parts were told of its last owner */
    CHECK(mn_open(0x3000) == RDCU_E_OK);
    rdcu_vpart_vm_gone(0x3000);
    CHECK(mn_open(0x3000) == RDCU_E_BUSY);
    fake_run_ms(500);
    CHECK(mn.told == taken + 2 && mn_open(0x3000) == RDCU_E_OK);
    rdcu_vdisk_fatal();                         /* no ordered stop: told once, and gone */
    rdcu_vdisk_fatal();
    CHECK(mn.stops == 1 && !rdcu_vpart_held());
}

/* A serial part, for the switch that leaves it out. */
static struct rdcu_vpart se_table = {
    sizeof(struct rdcu_vpart), RDCU_VPART_ABI, RDCU_VPART_SERIAL, RDCU_FN_SER_PORTS, RDCU_FN_SER_RATE, 0,
    0, mn_call, 0, 0, 0
};
static const struct rdcu_vpart *se_entry(const struct rdcu_vpart_core *core)
{
    fp_core = core;
    return &se_table;
}

static void api_scenario(void)
{
    int added;

    memset(v86[0] + API_BUF, 0x10, 64);
    if (is("api-none")) {
        /* No part: nothing of the block or the buffer is written. */
        CHECK(api(RDCU_FN_CAM_DEVS, 32, API_BUF) == RDCU_E_AWAY && api_retlen() == 0x55);
        CHECK(all_bytes(0, API_BUF, 64, 0x10));
        return;
    }
    if (is("api-refused")) {
        fp.refuse = 1;
        CHECK(!rdcu_vpart_add(fp_entry) && fp.starts == 1);
        CHECK(api(RDCU_FN_CAM_DEVS, 32, API_BUF) == RDCU_E_AWAY && !fp.calls);
        CHECK(!rdcu_vpart_held());
        fp.refuse = 0;
        fp_table.abi = RDCU_VPART_ABI + 1;
        CHECK(!rdcu_vpart_add(fp_entry) && fp.starts == 1);
        fp_table.abi = RDCU_VPART_ABI - 1;              /* a part from before the mappings could be taken */
        CHECK(!rdcu_vpart_add(fp_entry) && fp.starts == 1);
        fp_table.abi = RDCU_VPART_ABI;
        fp_table.fn_last = RDCU_FN_CAM_FRAME + 1;
        CHECK(!rdcu_vpart_add(fp_entry) && fp.starts == 1);
        return;
    }
    if (is("api-left-out")) {
        /* A part the user left out (record 0055, section 6) is not started; another's
           switch leaves it in. */
        rdcu_offered.settings.ownership = RDHO_SW_NOCAM;
        CHECK(!rdcu_vpart_add(fp_entry) && !fp.starts);
        CHECK(api(RDCU_FN_CAM_DEVS, 32, API_BUF) == RDCU_E_AWAY && !fp.calls);
        rdcu_offered.settings.ownership = RDHO_SW_NOSND;
        CHECK(!rdcu_vpart_add(sp_entry));
        rdcu_offered.settings.ownership = RDHO_SW_NOSER;
        CHECK(!rdcu_vpart_add(se_entry));
        CHECK(rdcu_vpart_add(fp_entry) && fp.starts == 1);
        rdcu_offered.settings.ownership = 0;
        CHECK(rdcu_vpart_add(sp_entry) && rdcu_vpart_add(se_entry));
        return;
    }
    if (is("api-machines")) {
        api_machines();
        return;
    }
    if (is("api-ring")) {
        CHECK(rdcu_vpart_add(sp_entry));
        memset(v86[0] + API_BUF, 0x10, 64);
        /* not kept: unlocked again after the call */
        CHECK(api(RDCU_FN_AUD_OPEN, 8192, API_BUF) == RDCU_E_OK && api_retlen() == 3 && !locked_pages);
        CHECK(all_bytes(0, API_BUF, 64, 0x10));
        fp.keep = 1;
        /* two pages of the guest's, three where the model's memory is not page-aligned */
        CHECK(api(RDCU_FN_AUD_OPEN, 8192, API_BUF) == RDCU_E_OK && locked_pages >= 2 && locked_pages <= 3);
        CHECK(v86[0][API_BUF] == 0x5A && all_bytes(0, API_BUF + 1, 63, 0x10));
        /* no length given: locked to the segment's end */
        CHECK(api(RDCU_FN_AUD_OPEN, 0, API_BUF) == RDCU_E_OK && fp.calls == 3);
        lock_refused = 1;
        CHECK(api(RDCU_FN_AUD_OPEN, 8192, API_BUF) == RDCU_E_BADARG && fp.calls == 3);
        CHECK(fp_core->mapped(fp.ring));
        rdcu_vpart_vm_gone((u32)control[0]);    /* a machine's end alone, no pass after it */
        CHECK(!locked_pages && !fp_core->mapped(fp.ring));
        rdcu_vdisk_vm_gone((u32)control[0]);    /* the machine that keeps it ends */
        CHECK(!locked_pages);
        lock_refused = 0;
        fp.keep = 0;
        fp.die = 1;                             /* it ends between the post and the worker */
        api(RDCU_FN_AUD_OPEN, 8192, API_BUF);
        CHECK(!fp.die && fp.calls == 3 && !locked_pages);
        vm_gone = 0;
        fake_run_ms(500);                       /* the parts told of it */
        fp.reuse = 1;                           /* gone, and its handle another's, before dispatch */
        CHECK(api(RDCU_FN_AUD_OPEN, 8192, API_BUF) == RDCU_E_AWAY && !fp.reuse && fp.calls == 3 && !locked_pages);
        return;
    }
    added = rdcu_vpart_add(fp_entry);
    CHECK(added && fp.starts == 1 && rdcu_vpart_held() == 1);
    CHECK(!rdcu_vpart_add(fp_entry));                   /* its range is taken */
    fp.said = 8;
    CHECK(api(RDCU_FN_CAM_DEVS, 32, API_BUF) == RDCU_E_PENDING && fp.calls == 1 && api_retlen() == 8);
    CHECK(all_bytes(0, API_BUF, 8, 0x11) && all_bytes(0, API_BUF + 8, 56, 0x10));
    fp.said = 1000;                                     /* never more than the caller gave */
    CHECK(api(RDCU_FN_CAM_DEVS, 16, API_BUF) == RDCU_E_PENDING && api_retlen() == 1000);
    CHECK(all_bytes(0, API_BUF + 16, 48, 0x10));
    fp.said = 7;                                        /* a value, with no buffer */
    CHECK(api(RDCU_FN_CAM_STOP, 0, 0) == RDCU_E_PENDING && api_retlen() == 7);
    CHECK(api(RDCU_FN_CAM_DEVS, 0x10001UL, API_BUF) == RDCU_E_BADARG && api_retlen() == 0);
    CHECK(api(RDCU_FN_CAM_DEVS, 16, RESIDENT * 16 + 0x2000) == RDCU_E_BADARG && fp.calls == 3);
    CHECK(api(RDCU_FN_AUD_DEVS, 16, API_BUF) == RDCU_E_AWAY && fp.calls == 3);
    {
        unsigned long passes = fp.services;             /* a wait adds a pass of the worker */
        rdcu_vdisk_vm_gone(0x1234);                     /* never called a part: not waited for */
        CHECK(fp.services == passes);
        rdcu_vdisk_vm_gone((u32)control[0]);            /* a caller: told before the call returns */
        CHECK(fp.services > passes);
    }
    {
        u32 before;

        /* a machine's end with interrupts off and the timer's request standing, the work stack
           in a timed wait: VTD's count goes back each period, so that wait does not end */
        CHECK(api(RDCU_FN_CAM_STOP, 0, 0) == RDCU_E_PENDING);
        fake_run_ms(20);
        behind(0);
        fake_held_quiet = 0;                            /* the PIC shows the request */
        fake_wrap_us = 54925;
        fake_wrap_t0 = fake_us - fake_held_us;
        fake_eflags &= ~0x200UL;
        fp.nap = 200;
        fp.gone = 0;
        before = fake_us;
        rdcu_vdisk_vm_gone((u32)control[0]);
        /* the machine's end does not stand with it, and interrupts stay as they came */
        CHECK(fake_us - before < 6000000UL && !(fake_eflags & 0x200) && !fp.woke);
        fake_eflags |= 0x200UL;
        fake_wrap_us = 0;
        fake_run_ms(500);
        CHECK(fp.woke == 1 && fp.gone == (u32)control[0]);     /* told all the same */
    }
    fake_run_ms(20);
    CHECK(fp.gone == (u32)control[0] && fp.services);
    leave_windows(1);
    CHECK(fp.stops == 1 && !fp.fatal && !rdcu_vpart_held());
}

/* The core's own calls and safe removal (record 0010, section 24): the VxD's
   look at DOS's file tables is the real one (rdcuvsft.c); the tree's side
   (rdcuvapi.c) and DOS's buffers are faked. */
#define LOL     0x30000UL
#define SFT     0x31000UL
#define FCB     0x32000UL

static struct {
    int calls, looks, flushes, busy;
    unsigned status, look, told;
    u32 drives, arg2, slow;     /* slow: ms the stop takes */
    int unheard;                /* failed stops told as reaching nobody */
} ft;
RDCU_U32 rdcu_win_drives;
RDHO_STOP *rdcu_stop_tables;
RDHO_LOST *rdcu_lost_told;
extern RDCU_U32 rdcu_dos_lol;       /* rdcuvdsk.c */

unsigned short rdcu_vapi_call(const volatile RDHO_BLOCK *b, struct rdcu_apireq *r, void *buf)
{
    CHECK(b == &block && rdcv_on_work_stack());
    ++ft.calls;
    ft.arg2 = r->arg2;
    if (buf && r->buflen) memset(buf, 0x5A, r->buflen);
    r->retlen = ft.told;
    if (ft.slow) (void)wait_ms(ft.slow);
    return (unsigned short)ft.status;
}

void rdcu_vapi_unheard(void)
{
    CHECK(rdcv_on_work_stack());
    ++ft.unheard;
}

unsigned short rdcu_vapi_look(u32 id, u32 *drives, u32 *gen)
{
    (void)id;
    CHECK(rdcv_on_work_stack());
    ++ft.looks;
    *drives = ft.drives;
    *gen = 77;
    return (unsigned short)ft.look;
}

int __cdecl rdcu_vmm_dos_flush_here(void)
{
    /* DOS's writes come back through the forwarded disk requests, which find the buffer free */
    CHECK(critical);
    CHECK(dos(0, 1, 0, 0, 0, 0) == 0x0100);
    ++ft.flushes;
    rdcu_dos_lol = LOL;
    return ft.busy;
}

RDCU_U32 __cdecl rdcu_vmm_next_vm(RDCU_U32 vm)
{
    return vm == (u32)control[0] ? (u32)control[1] : (u32)control[0];
}

/* the parts of the tree and of the removal's stop that this model does not link */
void rdcu_vapi_present(RDCU_HOST *host, RDCU_DEV *dev) { (void)host; (void)dev; }
void rdcu_vapi_absent(RDCU_DEV *dev) { (void)dev; }
int rdcu_slot_place(int slot, u32 *port, u32 *route) { (void)slot; *port = *route = 0; return 0; }
int UsbScsiRemove(int slot) { (void)slot; CHECK(!"no removal here"); return 0; }
u32 rdcu_dev_gen(u32 dev) { (void)dev; return 0; }
void rdcu_usb_pass(void) { }

static void far_ptr(unsigned vm, u32 at, u32 to)
{
    put(v86[vm] + at, to ? (to & 15) | (to >> 4) << 16 : 0xFFFFFFFFUL, 4);
}

/* a machine's tables: nothing open */
static void tables(unsigned vm)
{
    unsigned i;
    memset(v86[vm] + LOL, 0, 0x3000);
    far_ptr(vm, LOL + 4, SFT);
    far_ptr(vm, LOL + 0x1A, FCB);
    for (i = 0; i < 2; ++i) {
        u32 at = i ? FCB : SFT;
        far_ptr(vm, at, 0);
        put(v86[vm] + at + 4, 3, 2);
    }
}

/* one entry of a table: handles, and the device information word */
static void open_entry(unsigned vm, u32 at, unsigned n, unsigned handles, unsigned info)
{
    put(v86[vm] + at + 6 + n * 59, handles, 2);
    put(v86[vm] + at + 6 + n * 59 + 5, info, 2);
}

static unsigned eject(void)
{
    ft.calls = ft.flushes = 0;
    return api(RDCU_FN_USBEJECT, 0, 0);
}

static void tree_scenario(void)
{
    tables(0);
    tables(1);
    ft.drives = 1UL << 3;               /* D: */
    ft.status = RDCU_E_OK;

    /* record 0002, section 4.55: a failed stop its caller gets, and one past the bound */
    ft.status = RDCU_E_IO;
    CHECK(eject() == RDCU_E_IO && ft.calls == 1 && !ft.unheard);
    ft.slow = 70000;
    CHECK(eject() == RDCU_E_BUSY && ft.calls == 1);
    ft.slow = 0;
    fake_run_ms(30000);
    CHECK(ft.unheard == 1);
    ft.status = RDCU_E_OK;
    ft.unheard = 0;

    /* nothing open: DOS's buffers, then the stop, told which device was looked at */
    CHECK(eject() == RDCU_E_OK && ft.calls == 1 && ft.flushes == 1 && ft.arg2 == 77 && !api_retlen());
    open_entry(0, SFT, 2, 1, 0x0002);   /* C:, a device and a remote file are not D:'s */
    open_entry(0, SFT, 1, 1, 0x0083);
    open_entry(0, SFT, 0, 1, 0x8003);
    open_entry(1, SFT, 0, 0, 0x0003);   /* a free entry */
    CHECK(eject() == RDCU_E_OK && ft.calls == 1);

    open_entry(0, SFT, 2, 1, 0x0003);
    CHECK(eject() == RDCU_E_DENIED && api_retlen() == RDCU_EJECT_FILES && !ft.calls);
    tables(0);
    open_entry(1, SFT, 1, 2, 0x0043);   /* open in another machine alone */
    CHECK(eject() == RDCU_E_DENIED && api_retlen() == RDCU_EJECT_FILES && !ft.calls);
    tables(1);
    open_entry(0, FCB, 0, 1, 0x0003);
    CHECK(eject() == RDCU_E_DENIED && api_retlen() == RDCU_EJECT_FILES && !ft.calls);
    tables(0);
    put(v86[1] + SFT, 0, 4);            /* a table of one machine that cannot be followed */
    CHECK(eject() == RDCU_E_DENIED && api_retlen() == RDCU_EJECT_UNKNOWN && !ft.calls);
    far_ptr(1, SFT, SFT);               /* a chain that does not end */
    CHECK(eject() == RDCU_E_DENIED && api_retlen() == RDCU_EJECT_UNKNOWN && !ft.calls);
    tables(1);

    ft.drives |= 0x80000000UL;          /* RDCU_VAPI_UNTOLD: a disc whose open files cannot be seen */
    CHECK(eject() == RDCU_E_DENIED && api_retlen() == RDCU_EJECT_UNKNOWN && !ft.calls && !ft.flushes);
    ft.drives &= ~0x80000000UL;

    rdcu_win_drives = 1UL << 3;
    CHECK(eject() == RDCU_E_DENIED && api_retlen() == RDCU_EJECT_WINDOWS && !ft.calls && !ft.flushes);
    rdcu_win_drives = 1UL << 2;
    ft.busy = 1;
    CHECK(eject() == RDCU_E_DENIED && api_retlen() == RDCU_EJECT_BUSY && !ft.calls);
    ft.busy = 0;
    ft.look = RDCU_E_DENIED;            /* a BIOS disk of it is served */
    CHECK(eject() == RDCU_E_DENIED && !api_retlen() && !ft.calls && !ft.flushes);
    ft.look = RDCU_E_NODEV;
    CHECK(eject() == RDCU_E_NODEV && !ft.calls);
    ft.look = RDCU_E_OK;

    api_arg1 = 1;                       /* a word that must be 0: refused before any flush */
    CHECK(eject() == RDCU_E_BADARG && !ft.calls && !ft.flushes);
    api_arg1 = 0;
    api_rsv = 1;
    CHECK(eject() == RDCU_E_BADARG && !ft.calls && !ft.flushes);
    api_rsv = 0;

    /* a buffer too small: the size needed is told and nothing written */
    memset(v86[0] + API_BUF, 0x10, 64);
    ft.status = RDCU_E_SMALL;
    ft.told = 200;
    CHECK(api(RDCU_FN_USBTREE, 32, API_BUF) == RDCU_E_SMALL && api_retlen() == 200);
    CHECK(all_bytes(0, API_BUF, 64, 0x10));
    ft.told = 0;

    /* the DOS driver's kept status stands where the VxD does not answer */
    memset(v86[0] + API_BUF, 0x10, 64);
    ft.status = RDCU_E_SMALL;
    CHECK(api(RDCU_FN_INFO, 32, API_BUF) == RDCU_E_AWAY && api_retlen() == 0x55);
    CHECK(all_bytes(0, API_BUF, 64, 0x10));
    ft.status = RDCU_E_OK;
    ft.told = 0x00030008UL;             /* RDCU_FN_UNITS: the bytes and the first drive */
    CHECK(api(RDCU_FN_UNITS, 32, API_BUF) == RDCU_E_OK && api_retlen() == 0x00030008UL);
    CHECK(all_bytes(0, API_BUF, 8, 0x5A) && all_bytes(0, API_BUF + 8, 56, 0x10));
}
