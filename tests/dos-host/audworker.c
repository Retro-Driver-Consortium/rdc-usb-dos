/* Run the DOS worker with the platform boundary and engine instrumented. */
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "rdcuapi.h"
#include "rdcuauen.h"
#include "rdcuapic.h"

#include "audslot.inc"

static struct rdcu_apish mailbox;
static u8 low[0x10000];
static struct adev device;
static const struct aehost *host;
static struct winring *ring;
static struct rdcu_apireq *request;
static jmp_buf worker_end;
static int on_worker, depth, audio_stop, failures, phase;
static char order[128];
static unsigned count;
static u32 calls, cdreqs, direct, rdcu_work_wake;
static u32 audio_pass_ticks, audio_pass_max, audio_step_overruns, rdcu_audio_stream_ticks;
static u32 ring_addr, stream;
static int usb_none, usb_inited, booted, devices_said, ntbloc, tbloc[1], rdcu_irq, k4;
static int rdcu_mode;
static u32 rdcu_own;                    /* the switches: none here, sound is in */
static struct {
    u32 sweeps, sweep_due, sweep_active, passes, budget_ticks, state, sp, core_sp, last_pass;
} w;
static struct { int unhold, stop_req, start_req, stopped, back_req; } apm;
static struct { int req, back_req, quiet, offered; } wb;     /* record 0051, section 6: the boot link's asks, no offer */
static const struct { void (*service)(void); } *rdcu_hcc_bind;

#define TB_LOCS 1
#define BOOT_WAIT_MS 1UL
#define TB_BOOT_MS 1UL
#define RDCU_MODE_BOOT 1
static u32 rdcu_hcc_fenced;
static void rdcu_hcc_cut_owed(u32 ms) { (void)ms; }     /* record 0064: ctmodel.c's to test */
static u32 RdcuClAcIsoPassLate, RdcuClAcIsoLateMax;

static void rdcu_logf(u32 level, const char *fmt, ...)
{
    (void)level;
    (void)fmt;
}

#define WORK_SWEEPS 8
#define WORK_BUDGET_MS 2
#define W_DEAD 1
#define W_IRQ_PLAN 2

static void check(const char *label, int ok)
{
    if (!ok) {
        printf("audworker: FAIL %s\n", label);
        failures++;
    }
}

static void event(char c)
{
    if (count + 1 < sizeof(order)) order[count++] = c;
}

static void enter(char c)
{
    check("engine entered on worker", on_worker);
    check("engine calls do not overlap", !depth);
    depth++;
    event(c);
}

static void leave(void) { depth--; }

static void *plat_rm(u32 addr)
{
    u32 linear = ((addr >> 16) << 4) + (addr & 0xFFFF);
    return linear < sizeof(low) ? low + linear : NULL;
}

static void *plat_mmio(u32 phys, u32 len)
{
    (void)phys;
    (void)len;
    return NULL;
}

struct adev *adev_get(int dev)
{
    check("device lookup on worker", on_worker && !depth);
    return dev ? NULL : &device;
}

int aeng_busy(struct adev *a, int dir)
{
    check("direction check on worker", on_worker && !depth && a == &device && dir == 0);
    return 0;
}

void aeng_init(const struct aehost *table)
{
    enter('I');
    host = table;
    leave();
}

void aeng_poll(void)
{
    enter('P');
    if (stream) check("worker poll resolves the validated ring", host && host->ring(ring_addr) == ring);
    leave();
}

int aeng_ctl(u32 id, u32 op, u32 arg)
{
    (void)arg;
    enter(op == RDCU_AC_CLOSE ? 'C' : 'T');
    if (op == RDCU_AC_CLOSE) stream = 0;
    leave();
    return id == 1 ? RDCU_E_OK : RDCU_E_BADFN;
}

void aeng_shutdown(void) { enter('S'); leave(); }
void rdcu_audio_unbind(void) { event('U'); }
void rdcu_audio_release(void) { event('R'); }

unsigned short rdcu_api_call(struct rdcu_apireq *r, void *buf)
{
    if (r->fn == RDCU_FN_AUD_OPEN) {
        enter('O');
        ring_addr = r->buf;
        check("engine open resolves the validated ring", buf == ring && host && host->ring(ring_addr) == ring);
        r->retlen = stream = 1;
        leave();
        return RDCU_E_OK;
    }
    if (r->fn == RDCU_FN_AUD_CTL)
        return (unsigned short)aeng_ctl(r->arg0, r->arg1, r->arg2);
    enter('D');
    leave();
    return RDCU_E_OK;
}

unsigned short rdcu_api_call_at(struct rdcu_apireq *r, void *buf, const struct rdcu_api_memory *mem)
{
    (void)mem;
    return rdcu_api_call(r, buf);
}

static enum rdcu_api_address_class usb_address(void *ctx, unsigned long lo, unsigned long hi)
{
    (void)ctx; (void)lo; (void)hi;
    return RDCU_API_ADDRESS_CONVENTIONAL;
}
static u32 RdcuSvcClockMs(void) { return 0; }
static int rdcu_budget_spent(void) { return 0; }
static u32 rdcu_ticks(void) { static u32 tick; return ++tick; }
static u32 rdcu_ms(void) { static u32 ms; return ++ms; }
static u32 rdcu_hcc_pass(void) { event('H'); return 0; }
static u32 rdcu_hcc_start_all(void) { event('B'); return 1; }

#define rdcu_log(s) ((void)(s))
#define rdcu_logu(n) ((void)(n))
#define rdcu_cls_bind()
#define rdcu_stor_register()
#define rdcu_hid_register()
#define rdcu_ser_discovery(ms) ((void)(ms))
#define rdcu_ser_register()
#define irq_table_log()
#define irq_plan()
#define rdcu_tb_scan(p, n, m) ((void)(p), (void)(n), (void)(m))
#define hand_hide()
#define boot_hide() 0
#define run_end()
#define rdcu_hcc_found()
#define say_above_4g()
#define rdcu_irq_built(p) ((void)(p), 0)
#define rdcu_hcc_irq_plan(a, n)
#define rdcu_irq_before_start(p, q) ((void)(p), (void)(q))
#define regs_all(s)
#define rdcu_hp_wanted() 0
#define say(s) ((void)(s))
#define say_started()
#define rdcu_tb_boot()
#define hp_serve()
#define rdcu_hcc_parked() 0
#define retry_unrouted_masks()
#define contain_new_masks()
#define rdcu_stor_watch()
#define rdcu_stopped_unseen()
#define sleep_ms(n)
#define rdcu_tb_starting() 0
#define rdcu_hp_settling() 0
#define hp_busy() 0
#define rdcu_nv_serve()
#define rdcu_nv_starting() 0
#define rdcu_nv_figures()
#define rdcu_stor_boot()
#define rdcu_stor_summary(s)
#define rdcu_api_keep()
#define log_figures(s)
#define rdcu_stor_hold_end(s)
#define apm_stop()
#define apm_start()
#define apm_back_late()
#define wb_quiesce()
#define wb_back()
#define irq_pass()
#define rdcu_stor_serve()
#define rdcu_api_xfer_tick()

static void rdcu_switch(u32 *sp, u32 core_sp)
{
    (void)sp; (void)core_sp;
    longjmp(worker_end, 1);
}

static int legacy_status_overlap(const struct rdcu_apish *slot, const struct rdcu_apireq *r)
{
    (void)slot;
    (void)r;
    return 0;
}

#include "audapi.inc"

static void yield(void)
{
    on_worker = 0;
    if (phase == 0) {
        check("worker init before controller start", order[0] == 'I' && order[1] == 'B');
        count = 0;
        mailbox.req.state = RDCU_RQ_NEW;
        rdcu_api_take(0);
        check("timer takes and wakes without dispatch", mailbox.req.state == RDCU_RQ_TAKEN &&
              rdcu_work_wake && !count);
    } else {
        check("worker completes the request",
              mailbox.req.state == RDCU_RQ_DONE && request->status == RDCU_E_OK &&
              request->retlen == 1);
        check("worker serves the request, then the controllers, then audio",
              count == 3 && !memcmp(order, "OHP", 3));
        check("worker polls the engine in its pass", memchr(order, 'P', count) != NULL);
        check("worker measures and charges the audio pass",
              audio_pass_ticks == 1 && audio_pass_max == 1 && audio_step_overruns == 3);
        count = 0;
        audio_stop = 1;
    }
    phase++;
    on_worker = 1;
}

#include "audwork.inc"

int main(void)
{
    int i;
    sh = &mailbox;
    mailbox.lol = 0x01000002UL;
    mailbox.caller = 0x02010000UL;
    mailbox.shell_lo = 0x1800;
    mailbox.shell_hi = 0x2000;
    low[0x413] = 0x80;
    low[0x414] = 2;
    low[0x1001] = 2;
    low[0x2000] = 'Z';
    low[0x2001] = 1;
    low[0x2002] = 2;
    low[0x2003] = 64;
    ring = plat_rm(0x02100000UL);
    ring->magic = RDCU_RING_MAGIC;
    ring->size = 256;
    request = (struct rdcu_apireq *)mailbox.slot;
    mailbox.req.lin = (u32)request;
    request->fn = RDCU_FN_AUD_DEVS;
    mailbox.req.state = RDCU_RQ_NEW;
    rdcu_api_take(1);
    check("direct request refused without dispatch",
          mailbox.req.state == RDCU_RQ_DONE && request->status == RDCU_E_NODEV && !count);
    /* /NOSND (record 0055): the worker answers no device and enters no engine */
    rdcu_own = RDCU_SW_NOSND;
    on_worker = 1;
    for (i = 0; i < 2; i++) {
        request->fn = (u16)(i ? RDCU_FN_AUD_VOLS : RDCU_FN_AUD_DEVS);
        request->status = RDCU_E_OK;
        request->retlen = 7;
        mailbox.req.state = RDCU_RQ_TAKEN;
        count = 0;
        rdcu_api_serve();
        check("sound left out is refused without dispatch",
              mailbox.req.state == RDCU_RQ_DONE && request->status == RDCU_E_NODEV &&
              !request->retlen && !count);
    }
    rdcu_own = 0;
    on_worker = 0;
    request->fn = RDCU_FN_AUD_OPEN;
    request->buf = 0x02100000UL;
    request->arg2 = 16 | (2 << 8);
    count = 0;
    on_worker = 1;
    if (!setjmp(worker_end)) rdcu_work_body();
    check("worker closes stream before engine shutdown and release",
          count == 4 && !memcmp(order, "CUSR", 4) && !depth);
    return failures != 0;
}
