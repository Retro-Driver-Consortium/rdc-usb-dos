/* rdcuusbc.c - RDCUCORE.BIN on rdc-usb-core's host contract: the work body,
   the timer entry and the shell's calls, included by rdcuusb.c (design record
   0002, section 4.47; rdc-usb-core record 0056, step 10).

   Written new in rdc-usb-dos. The work stack and its park, the timer entry's
   schedule and the shell's calls as rdcuusb.c has them on the seam; the
   controllers made, polled, worked, stopped and given back through
   rdcuhcc.c. Its second part (section 4.47, "The seam form's parts on the
   contract"; questions 893 to 900): the interrupt's stage 4 (record 0004,
   section 14) on RdcuCtlDelivery, the fence after the stop's bound (record
   0002, section 4.15), the flush before a stop (section 4.28), the disks
   held across a suspend (section 4.42), the loader's hand-over block (record
   0017, section 10.5), the registers as found, after the start and after a
   stop, and the figures. Its third part (section 4.47.3): the class side
   bound (rdcuclb.c) and its rows registered before the first start, its
   calls where the seam form makes them (the storage side's rdcu_stor_*, the
   HID side's rdcu_hid_*, the interface's rdcu_api_*), the summary for the
   shell, written as the seam form writes it, and one pass of the worker for
   the storage side's waits (rdcu_usb_pass). Its fourth part (section
   4.47.4): the Thunderbolt and USB4 connection managers, PCI Express hot
   plug and the ASM4242's handover (design record 0034), called where the
   seam form called them, the hot plug's controllers in rdcuhcc.c's table.

   The port and configuration helpers of stage 1 (irq_ops) are those the
   seam form had. Since section 4.47.5 the image is built on the contract
   alone: no form of this host on rdc-usb-core's interim seam is left. */

#include <stdarg.h>
#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuirq.h"
#include "rdcuhcc.h"
#include "rdcuxfer.h"
#include "rdcuplt.h"
#include "rdcutbo.h"
#include "rdcutbl.h"
void rdcu_srp_load(unsigned own);     /* rdcusrbb.c */
void rdcu_sndp_load(unsigned own);    /* rdcusndbb.c */
void rdcu_camp_load(unsigned own);    /* rdcucambb.c */
void rdcu_nvp_load(unsigned long own); /* rdcunvbb.c */
#include "rdcuspd.h"
#include "rdcusrg.h"
#ifdef RDCU_DOS_AUDIO
#include "rdcuclac.h"
#endif

#if OPT2_NOTB != RDCU_TBO_NOTB || OPT2_NOTBPCIE != RDCU_TBO_NOTBPCIE || \
    OPT2_NOTBUSB != RDCU_TBO_NOTBUSB || OPT2_PCIHP != RDCU_TBO_PCIHP
#error The Thunderbolt options do not match the shell options word.
#endif

#define USB_ERR_DMAKEPT     (-10)       /* usbnt.h's value, which the shell reads (rdcutest.h) */
#define USB_ERR_UNBACKED    1           /* design record 0051: halted and freed, a hand-back not made */

/* rdc-usb-function-drivers' formatter (its src/common/rdcuclut.c), which the class
   side links: the summary's lines (say) */
int RdcuClUtFormatV(char *buf, int size, const char *fmt, va_list ap);
int RdcuClUtFormat(char *buf, int size, const char *fmt, ...);

/* ---- the work stack (record 0002, sections 4.2 and 4.3), as rdcuusb.c ---- */

#define WORK_STACK_DWORDS   4096
#define WORK_FILL           0x5A5A5A5AUL
#define CORE_FILL           0xC0C0C0C0UL    /* rdcutest.c's fill of the core stack */
#define WORK_CANARY         16
#define WORK_BUDGET_MS      2
#define WORK_SWEEPS         2
#define BOOT_WAIT_MS        1500
#define TB_BOOT_MS          5000        /* the most the boot wait goes on for a connection manager's start
                                           (design record 0034, section 4.1; question 923) */
#define PASS_MS             100
#define LOG_DRAIN           256
#define APM_STOP_MS         3000        /* the stop's bound, after which every controller is fenced */
#define FLUSH_STOP_MS       30000       /* the same while a disk flushes its cache for Windows' start (section 4.28) */
#define TEXT_MAX            2048        /* the summary for the shell, as the seam form's */

/* why USB is not started, as the seam form's (the init entry's answer) */
#define REFUSE_CLOCK    1u      /* no time stamp counter, and no PIT clock (record 0002, section 4.4) */
#define REFUSE_PCI      2u      /* no PCI BIOS reporting configuration mechanism #1 */
#define REFUSE_4G       4u      /* the pool's physical end above 4 GB */
#define REFUSE_HIDE     8u      /* more controllers than the table of those left holds, a list given (record 0008, section 10.1) */

enum { W_NEW, W_RUNNING, W_PARKED, W_IDLE, W_DEAD, W_IRQ_PLAN };

void __cdecl rdcu_switch(u32 *save, u32 sp);
void __cdecl rdcu_work_start(void);

static u32 work_stack[WORK_STACK_DWORDS];
void rdcu_stopped_unseen(void);         /* rdcustop.c: a controllers' stop is no leaving of its devices */
void rdcu_stopped_hand_over(void);      /* and for the boot hand-over, whose controllers start again
                                           before the disks are watched: every row applied again */
#ifdef RDCU_DOS_AUDIO
static int audio_stop;
void rdcu_audio_start(void);
void rdcu_audio_poll(void);
void rdcu_audio_report(u32 ticks, u32 max_ticks, u32 late, u32 max_late,
                       u32 budget_ticks, u32 budget_ms);
extern u32 rdcu_audio_stream_ticks;
u32 audio_pass_ticks, audio_pass_max, audio_step_overruns;
void rdcu_audio_stop(void);
void rdcu_audio_quiesce(void);
void rdcu_audio_unbind(void);
#endif
static struct {
    u32 state, sp, core_sp, not_before;
    void *ev;
    u32 call_t0, budget_ticks;
    u32 sweeps, sweep_active, sweep_due;
    u32 run_t0, run_max;
    u32 starts, resumes, parks, yields, early, passes;
    u32 canary_bad;
    u32 last_pass;
} w;

volatile u32 rdcu_work_wake;
static u32 refused, usb_inited, usb_none, booted, in_poll, last_poll_ms, log_buffered, api_kept_once;
static u32 budget_t0;                   /* the call's budget runs from here (rdcu_budget_begin) */
static char text[TEXT_MAX];             /* the summary for the shell (section 4.47.3) */
static u32 text_len, text_sent, devices_said;
static u32 polls, poll_max, calls, call_max, call_1ms, call_5ms;
static struct rdcu_params uprm;
#define TB_LOCS 512                     /* the functions the scan gives rdcutb.c (design record 0034, section 2) */
static unsigned long tbloc[TB_LOCS];
static u32 ntbloc;

/* the stop and the start the shell asks (record 0002, sections 4.15 and 4.42) */
static struct {
    u32 stop_req;               /* the stop asked, not yet made */
    u32 start_req;              /* the start asked, made once the stop is */
    u32 stopped;                /* the controllers stopped, not yet started */
    u32 starting;               /* the start being made: the worker may be parked inside it */
    u32 start_owed;             /* a start asked during a start with a stop pending: made after that stop */
    u32 hold;                   /* the stop asked with RDCU_TA_STOPAPM: the disks held across the suspend */
    u32 unhold;                 /* another stop asked while a disk is held: every hold ended before it is answered */
    u32 no_back;                /* the stop asked with RDCU_TA_STOPNH: no BIOS hand-back (section 4.35) */
    u32 back_owed;              /* the stop asked with RDCU_TA_STOPRS: the hand-back made whatever was asked before */
    u32 unreturned;             /* stopped with no hand-back for a start to follow, not yet started */
    u32 mask_back;              /* complete hand-back after a deferred source proof */
    u32 back_req;               /* RDCU_TA_STOPRS after such a stop: the hand-back alone, not yet made */
    u32 back_t0;                /* its first call, ms */
    u32 t0;                     /* the stop's first call, ms; at Windows' start, the flush's end */
    u32 slow_ok;                /* the stop asked with RDCU_TA_SLOWOK, and no suspend, resume or restart joined it */
    u32 flushing;               /* the disks' caches being flushed for that stop */
    u32 ms_mark;                /* the time base when the stop was last answered */
    u32 ho_keep;                /* the stop asked is the hand-over's */
    u32 tb_how;                 /* the connection managers' part of the stop: RDCU_TB_SUSPEND, _STOP; 0 none */
    u32 stops, starts, fences;
    u32 win;                    /* the stop asked with RDCU_TA_STOPWIN: the BIOS disks noted, their return armed at the start */
} apm;

static void canary(void)
{
    if (work_stack[0] != WORK_FILL || work_stack[WORK_CANARY - 1] != WORK_FILL) {
        if (!w.canary_bad) rdcu_log("dos: work: the work stack's bottom was written: overflow\n");
        w.canary_bad++;
    }
}

int rdcu_on_work_stack(void)
{
    u32 here = (u32)&here;
    return w.state == W_RUNNING && here >= (u32)work_stack && here < (u32)(work_stack + WORK_STACK_DWORDS);
}

/* the budget runs from the call's entry, and for a run of the Thunderbolt
   handles' work contexts from that run's start (rdcutpl.c; design record
   0034, section 11.3), as the seam form's */
int rdcu_budget_spent(void)
{
    return rdcu_ticks() - budget_t0 >= w.budget_ticks;
}

u32 rdcu_budget_left(void)
{
    u32 used = rdcu_ticks() - budget_t0;
    return used >= w.budget_ticks ? 0 : w.budget_ticks - used;
}

void rdcu_budget_begin(void)
{
    budget_t0 = rdcu_ticks();
}

static void run_end(void)
{
    u32 t = rdcu_ticks() - w.run_t0;
    if (t > w.run_max) w.run_max = t;
}

void rdcu_park(u32 not_before, void *ev)
{
    w.not_before = not_before;
    w.ev = ev;
    w.state = W_PARKED;
    w.parks++;
    run_end();
    canary();
    rdcu_switch(&w.sp, w.core_sp);
    canary();
}

static void yield(void)
{
    w.state = W_IDLE;
    w.yields++;
    run_end();
    rdcu_switch(&w.sp, w.core_sp);
}

/* ---- the log's pieces: a line of name and value pairs ---- */
static u32 pairs;

static void line_open(const char *a, const char *b)
{
    rdcu_log(a);
    rdcu_log(b);
    rdcu_log(":");
    pairs = 0;
}

static void pu(const char *name, u32 v)
{
    rdcu_log(pairs++ ? ", " : " ");
    rdcu_log(name);
    rdcu_log(" ");
    rdcu_logu(v);
}

static void px(const char *name, u32 v)
{
    rdcu_log(pairs++ ? ", " : " ");
    rdcu_log(name);
    rdcu_log(" ");
    rdcu_logx(v);
}

static const char *const type_names[4] = { "UHCI", "OHCI", "EHCI", "xHCI" };

/* ---- the summary for the shell (section 4.47.3): the seam form's say, each
   line into the text the boot loop's call sends (send_text) and into the
   log; the lines are the seam form's drafts (record 0002, sections 4.3, 4.7,
   4.27; record 0017, section 10.5), but where the contract gives less: a
   controller's line has no port count and no companion, a device's no
   strings, which the core reads at enumeration and does not give ---- */
static void say(const char *fmt, ...)
{
    char line[160];
    va_list ap;
    int n, i;
    va_start(ap, fmt);
    n = RdcuClUtFormatV(line, sizeof(line), fmt, ap);
    va_end(ap);
    for (i = 0; i < n && line[i]; i++) {
        if (line[i] == '\n') {
            if (text_len + 2 < TEXT_MAX) {
                text[text_len++] = '\r';
                text[text_len++] = '\n';
            }
        } else if (text_len + 1 < TEXT_MAX) {
            text[text_len++] = line[i];
        }
    }
    text[text_len] = 0;
    rdcu_log("dos: screen: ");
    rdcu_log(line);
}

/* the summary to the shell's buffer, only in a call of the boot loop: the buffer is
   in the part of the shell given back to DOS at the end of INIT */
static void send_text(u32 arg)
{
    if (arg == RDCU_TA_BOOT && !text_sent && uprm.text_lin && uprm.text_size) {
        char *dst = (char *)uprm.text_lin;
        u32 i, n = text_len < uprm.text_size - 1 ? text_len : uprm.text_size - 1;
        for (i = 0; i < n; i++) dst[i] = text[i];
        dst[n] = 0;
        text_sent = 1;
    }
}

static const char *const speed_names[5] = { "low", "full", "high", "super", "super+" };

/* a device the core presented, its summary line (rdcusvc.c, RdcuSvcDevPresent):
   its ids, its controller, its root port and the hub ports below it, its speed,
   the class of the device or, where it leaves it to its interfaces, of the
   first interface, and its interfaces */
void rdcu_usb_dev_said(const struct RdcuHost *h, RDCU_DEV *dev)
{
    RDCU_DEV_INFO di, pi;
    RDCU_DEV *up;
    u32 ports[8];
    char path[24];
    const RDCU_U8 *c, *end, *cls;
    u32 n = 0, k = 0, nif = 0;
    if (RdcuDevInfo(dev, &di) != RDCU_OK) return;
    ports[n++] = di.Port;
    for (up = di.Parent; up != RDCU_NULL && n < 8 && RdcuDevInfo(up, &pi) == RDCU_OK; up = pi.Parent)
        ports[n++] = pi.Port;
    while (n > 0 && k < sizeof(path) - 5) {
        n--;
        k += (u32)RdcuClUtFormat(path + k, (int)(sizeof(path) - k), k == 0 ? "%u" : ".%u", ports[n]);
    }
    path[k] = 0;
    cls = di.Device + 4;
    if (di.Config != RDCU_NULL && di.ConfigLength >= 9) {
        end = di.Config + di.ConfigLength;
        for (c = di.Config; c + 2 <= end && c[0] >= 2 && c + c[0] <= end; c += c[0]) {
            if (c[1] != 0x04 || c[0] < 9) continue;     /* USB 2.0, table 9-5: an interface */
            if (nif++ == 0 && di.Device[4] == 0) cls = c + 5;
        }
    }
    say("RDCUDOS: USB device %04x:%04x on %s port %s, %s speed, %s class %02x/%02x/%02x, %u interface(s)\n",
        (u32)di.Device[8] | (u32)di.Device[9] << 8, (u32)di.Device[10] | (u32)di.Device[11] << 8,
        type_names[h->type & 3], path, speed_names[di.Speed < 5 ? di.Speed : 1],
        cls == di.Device + 4 ? "device" : "interface", cls[0], cls[1], cls[2], nif);
    devices_said++;
}

static void hc_open(const struct RdcuHost *h, const char *what)
{
    rdcu_log("dos: ");
    rdcu_log(type_names[h->type & 3]);
    rdcu_log(" at ");
    rdcu_logx(h->bdf);
    line_open(" ", what);
}

/* ---- design record 0004, stage 4 (section 14), on RdcuCtlDelivery: rdcuirq.c's
   rules on the host's table, a controller by its index in rdcu_hcc (questions
   893 to 895) ---- */
static u32 k4_count(void) { return rdcu_hcc_n; }
static u32 k4_bdf(u32 i) { return rdcu_hcc[i].bdf; }
static u32 k4_line(u32 i) { return rdcu_hcc[i].line; }
static u32 k4_live(u32 i) { return rdcu_hcc[i].live; }
static u32 k4_mask_owed(u32 i) { return rdcu_hcc[i].mask_owed; }
static int k4_off(u32 i)
{
    /* A contained source is retried by the next controller stop. */
    return rdcu_hcc[i].contained ? (int)RDCU_E_FAILED : rdcu_hcc_irq_off(i);
}

static void k4_mask_expired(u32 i)
{
    if (rdcu_hcc[i].live) rdcu_hcc_contain_mask(i);
}

static u32 k4_in8(u32 port) { return inb((u16)port); }
static void k4_out8(u32 port, u32 v) { outb((u16)port, (u8)v); }
/* rdcuirq.c's watch takes the claims of the interrupt calls; the core counts
   them itself on the contract (rdcu_hcc_irq_watch; question 895) */
static int k4_watch(u32 i, u32 claims)
{
    (void)claims;
    return rdcu_hcc_irq_watch(i);
}
static u32 k4_irq0(void)
{
    return uprm.shell_lin ? ((const struct rdcu_shell *)uprm.shell_lin)->irq0 : 0;
}
static u32 k4_drain(u32 i)
{
    u32 claims = rdcu_hcc[i].claims;    /* counted by the poll where its entry claims */
    in_poll = 1;
    rdcu_hcc_poll(i, rdcu_ms());
    in_poll = 0;
    return rdcu_hcc[i].claims != claims;
}
static void k4_poll(void);
static void k4_say(u32 ev, u32 a, u32 b, u32 c);
static const struct rdcu_irq_ops irq_ops;
static const struct rdcu_irq_core k4 = { k4_count, k4_bdf, k4_line, rdcu_hcc_irq_running, k4_live, rdcu_hcc_irq_isr,
                                         rdcu_hcc_irq_on, k4_off, k4_watch, k4_poll, k4_in8, k4_out8,
                                         bios_ticks, k4_say, &irq_ops, k4_irq0, k4_mask_owed, k4_drain, k4_mask_expired };

/* 1 for a short time after a line was held: a program may be halting the processor inside DOS,
   and the clock's interrupt then brings the next safe moment (record 0004, section 18.5) */
#define HELD_LATELY_MS 1500UL
static u32 held_lately(void)
{
    static u32 holds, since, on;
    u32 line, n = 0;
    if (!rdcu_irq.on) return 0;
    for (line = 0; line < RDCU_IRQ_NLINE; line++) n += rdcu_irq.b->line[line].holds;
    if (n != holds) {
        holds = n;
        since = rdcu_ms();
        on = 1;
    } else if (on && rdcu_ms() - since >= HELD_LATELY_MS) {
        on = 0;
    }
    return on;
}

/* A controller whose exclusive line is held (a request, DOS, the allowance):
   its causes are taken here for the handler, whose call cannot come. Left
   pending they would read to rdc-usb-core's watchdog as a line that never
   arrives, which moves the controller to polling for good (record 0004,
   section 18.5) */
static void held_claim(u32 i)
{
    u32 line = k4_line(i);
    struct rdcu_irq_line *L;
    if (!rdcu_irq.on || line >= RDCU_IRQ_NLINE) return;
    L = &rdcu_irq.b->line[line];
    if (L->state != RDCU_IS_LIVE || !L->held || !k4_live(i) || !rdcu_hcc_irq_isr(i)) return;
    rdcu_irq.claims[i]++;
    rdcu_irq.claimed[line]++;
    rdcu_irq.unclaimed[line] = 0;
    rdcu_irq.last_claim_hold[line] = L->holds;
}

/* Each started controller gets its deferred poll. The controller host
   checks delivery before using the interrupt entry (record 0004, section 17). */
static void poll_path(void)
{
    u32 i, now, t = rdcu_ticks();
    now = rdcu_ms();
    for (i = 0; i < rdcu_hcc_n; i++)
        if (!rdcu_irq_held_slot(&rdcu_irq, k4_line(i), k4_bdf(i))) {
            held_claim(i);
            rdcu_hcc_poll(i, now);
        }
    t = rdcu_ticks() - t;
    polls++;
    if (t > poll_max) poll_max = t;
}

/* the worker's part of stage 4: its switches are work entries of their
   controllers (RdcuCtlDelivery), made only where no controller's work
   sequence is parked; a hooked line and an owed move wait in rdcuirq.c's
   state until a pass where none is */
static u32 irq_permit;

static void report_owed_masks(void);

static void apm_finish_mask_back(void)
{
    if (!apm.mask_back || rdcu_hcc_mask_pending()) return;
    rdcu_irq_stopped(&rdcu_irq, &k4, !rdcu_hcc_kept() && !rdcu_hcc_fenced);
    report_owed_masks();
    if (!rdcu_hcc_fenced) rdcu_hcc_bios_all();
    apm.mask_back = 0;
}

static void contain_new_masks(void)
{
    u32 i, found = 0;
    for (i = 0; i < rdcu_hcc_n; i++) {
        const struct RdcuHost *h = &rdcu_hcc[i];
        if (!h->contained || h->contained_logged) continue;
        rdcu_irq_contain(&rdcu_irq, &k4, h->line, h->bdf);
        found = 1;
    }
    if (found) report_owed_masks();
}

static void retry_unrouted_masks(void)
{
    u32 i, now = rdcu_ms();
    for (i = 0; i < rdcu_hcc_n; i++) {
        const struct RdcuHost *h = &rdcu_hcc[i];
        if (!h->live || !h->mask_owed || h->contained || now - h->mask_retry_at < MASK_RETRY_LIMIT)
            continue;
        /* Routed sources get their last retry on the IRQ0 deadline. */
        if (uprm.shell_lin && rdcu_irq.on && h->irq_want && h->line < RDCU_IRQ_NLINE &&
            !rdcu_irq.handing[h->line] && rdcu_irq.b->line[h->line].state == RDCU_IS_OWED) continue;
        rdcu_hcc_retry_mask(i, 1);
    }
}

static void irq_pass(void)
{
    if (rdcu_hcc_parked()) return;
    rdcu_hcc_retry_masks();
    rdcu_irq_pass(&rdcu_irq, &k4, apm.stop_req || apm.stopped ? 0 : irq_permit);
    retry_unrouted_masks();
    contain_new_masks();
    apm_finish_mask_back();
    if (!apm.stop_req && !apm.stopped && rdcu_hcc_start_pending())
        rdcu_irq_retake(&rdcu_irq, &k4);
}

/* an interrupt call's deferred run */
static void k4_poll(void)
{
    in_poll = 1;
    poll_path();
    in_poll = 0;
}

static void k4_say(u32 ev, u32 a, u32 b, u32 c)
{
    const struct RdcuHost *h = (ev == RDCU_IE_ON || ev == RDCU_IE_OFF || ev == RDCU_IE_MOVED) && a < rdcu_hcc_n
                                   ? &rdcu_hcc[a] : NULL;
    switch (ev) {
    case RDCU_IE_PLAN:
        line_open("dos: irq: line wanted", "");
        pu("line", a);
        pu("controllers admitted", b);
        break;
    case RDCU_IE_ON:
    case RDCU_IE_OFF:
    case RDCU_IE_MOVED:
        if (h == NULL) return;
        hc_open(h, ev == RDCU_IE_ON ? "irq: switched on" :
                   ev == RDCU_IE_OFF ? (c ? "irq: move to polling not proven" : "irq: moved to polling")
                                                       : "irq: moved to polling by the core's watchdog");
        pu("line", b);
        px("answer", c);
        break;
    case RDCU_IE_LIVE:
        line_open("dos: irq: line unmasked, delivered", "");
        pu("line", a);
        pu("controllers switched on", b);
        break;
    case RDCU_IE_GIVENUP:
        if (rdcu_irq.b->shared & (1u << a))
            line_open("dos: irq: line given up, PIC open, its controllers polled", "");
        else
            line_open("dos: irq: line given up, masked, its controllers polled", "");
        pu("line", a);
        pu("why", b);
        pu("count", c);
        break;
    case RDCU_IE_OWED:
        line_open("dos: irq: interrupt mask owed, handler kept", "");
        pu("line", a);
        if (b) rdcu_log(", PCI Interrupt Disable write did not read back set");
        break;
    case RDCU_IE_LETGO:
        if (a & rdcu_irq.b->shared)
            line_open("dos: irq: lines let go, shared lines left open, handed over", "");
        else
            line_open("dos: irq: lines let go, masked as found, handed over", "");
        px("lines", a);
        break;
    case RDCU_IE_RETAKE:
        line_open("dos: irq: lines taken again, unmasked at the next pass", "");
        px("lines", a);
        break;
    default:
        return;
    }
    rdcu_log("\n");
}

/* the poll path inside a wait, never nested in a poll, at most once a
   millisecond as the timer's (question 814) */
void rdcu_inline_poll(void)
{
    u32 now = rdcu_ms();
    if (in_poll || !usb_inited || usb_none || now == last_poll_ms) return;
    last_poll_ms = now;
    in_poll = 1;
    poll_path();
    in_poll = 0;
}

static void sleep_ms(u32 ms)
{
    rdcu_wait_until(rdcu_ms() + ms, NULL, NULL);
}

/* ---- stage 1 (record 0004): the lines read and logged before the start; its
   configuration accesses answer a function record 0008's table left as
   rdcu_hide_dword does, its interrupt line read as found, its writes not made
   (question 566), as the seam form's irq_ops ---- */
static u32 irq_cf8;
static u32 irq_hidden(void)
{
    return (irq_cf8 & 0x80000000UL) && rdcu_hide.hidden && rdcu_hide_why((irq_cf8 >> 8) & 0xFFFF);
}
static u32 irq_raw(u32 bdf, u32 off)
{
    (void)bdf;
    (void)off;
    return inl(0xCFC);
}
static u32 irq_in8(u32 port)
{
    if ((port & ~3u) == 0xCFC && irq_hidden())
        return (rdcu_hide_dword((irq_cf8 >> 8) & 0xFFFF, irq_cf8 & 0xFC, irq_raw, 1) >> ((port & 3) * 8)) & 0xFF;
    return inb((u16)port);
}
static u32 irq_in32(u32 port)
{
    if (port == 0xCFC && irq_hidden()) return rdcu_hide_dword((irq_cf8 >> 8) & 0xFFFF, irq_cf8 & 0xFC, irq_raw, 1);
    return inl((u16)port);
}
static void irq_out8(u32 port, u32 v)
{
    if ((port & ~3u) == 0xCFC && irq_hidden()) return;
    outb((u16)port, (u8)v);
}
static void irq_out16(u32 port, u32 v)
{
    if ((port & ~3u) == 0xCFC && irq_hidden()) return;
    outw((u16)port, (u16)v);
}
static void irq_out32(u32 port, u32 v)
{
    if (port == 0xCF8) irq_cf8 = v;
    else if (port == 0xCFC && irq_hidden()) return;
    outl((u16)port, v);
}
/* the real-mode vector table, which a host test models */
#ifndef RDCU_IVT
#define RDCU_IVT(n) (*(volatile u32 *)((n) * 4))
#endif
static u32 irq_vector(u32 n) { return RDCU_IVT(n); }
static u32 irq_vector_of(u32 line) { return irq_vector(line < 8 ? 0x08 + line : 0x70 + line - 8); }
static const struct rdcu_irq_ops irq_ops = { irq_in8, irq_in32, irq_out8, irq_out16, irq_out32, irq_vector };
static struct rdcu_irq_table irq_table;

static void irq_table_log(void)
{
    u32 i;
    rdcu_irq_scan(&irq_ops, &irq_table, uprm.pci_last, 0, rdcu_hc_leave(rdcu_opts));
    line_open("dos: irq", "");
    px("edge/level registers", irq_table.elcr);
    pu("plausible", irq_table.elcr_ok);
    px("PIC masks", irq_table.imr);
    pu("controllers", irq_table.nhc);
    pu("more not listed", irq_table.more);
    pu("every line usable", irq_table.all);
    rdcu_log("\n");
    for (i = 0; i < irq_table.nhc; i++) {
        const struct rdcu_irq_hc *h = &irq_table.hc[i];
        rdcu_log("dos: irq: ");
        rdcu_log(type_names[(h->type >> 4) & 3]);
        rdcu_log(" at ");
        rdcu_logx((u32)h->bus << 8 | (u32)h->dev << 3 | h->fn);
        line_open("", "");
        pu("pin", h->pin);
        pu("line", h->line);
        pu("level", h->level);
        pu("masked", h->masked);
        px("vector", h->vector);
        pu("INTx disable kept", h->keeps_intx);
        px("command", h->command);
        pu("MSI", h->msi);
        pu("others of this driver on the line", h->ours);
        px("sharer", h->sharer);
        rdcu_log(h->why == RDCU_IRQ_USED ? "; its line " : "; polled: ");
        rdcu_log(rdcu_irq_why(h->why));
        rdcu_log("\n");
    }
}

/* Stage 4's plan (record 0004, section 14), before the cores start: with /IRQ
   and the shell's block, the line of each controller the table admits is
   wanted and the shell hooks it before the worker starts their cores.
   Their first LINE start and switch to polling run with delivery gated
   (rdcu_hcc_irq_plan; question 893). The seam form's test build of
   RDCU_TEST_IRQ is not made on the contract */
static u32 irq_offer_line(u32 bdf, u32 segment)
{
    u32 i, line = 0;

    for (i = 0; i < irq_table.nhc; i++) {
        const struct rdcu_irq_hc *h = &irq_table.hc[i];
        u32 n = h->line, now;

        if (((u32)h->bus << 8 | (u32)h->dev << 3 | h->fn) != bdf || h->why != RDCU_IRQ_USED || !rdcu_irq.b) continue;
        now = rdcu_irq_below_stacks((const volatile u8 *)0, irq_vector_of(n));
        line = rdcu_irq_offer_line(&rdcu_irq, &irq_table, &k4, bdf, segment, now);
        line_open(line ? "dos: irq: line for Windows" : "dos: irq: line kept from Windows", "");
        pu("line", n);
        pu("state", rdcu_irq.b->line[n].state);
        pu("on the vector", rdcu_irq.b->line[n].vec);
        px("vector", irq_vector_of(n));
        px("below DOS's stacks", now);
        px("PIC masks", irq_in8(0x21) | irq_in8(0xA1) << 8);
        rdcu_log("\n");
    }
    return line;
}

static void irq_plan(void)
{
    struct rdcu_irq_block *b = NULL;
    u32 on = (uprm.own & RDCU_SW_IRQ) != 0;
    if (on && uprm.irq_lin) {
        b = (struct rdcu_irq_block *)uprm.irq_lin;
        if (b->magic != RDCU_IRQ_MAGIC) {
            rdcu_log("dos: irq: the shell's block reads ");
            rdcu_logx(b->magic);
            rdcu_log(", not its mark: no line is used\n");
            b = NULL;
        }
    }
    rdcu_irq_plan(&rdcu_irq, b, &irq_table, on, &k4);
    rdcu_ho_irq_line = irq_offer_line;
    if (!on) rdcu_log("dos: irq: interrupts off: no line is hooked, every controller is polled\n");
    else if (!rdcu_irq_built(&rdcu_irq)) rdcu_log("dos: irq: /IRQ: no line could be used, every controller is polled\n");
}

/* ---- the controllers' registers as found, after the start and after a stop
   (record 0002, sections 4.3 and 4.16; question 899): the host's own reads,
   configuration space by rdcu_pci_found, a memory window by plat_mmio, UHCI's
   ports by the port instructions; nothing written ---- */
static u32 regs_one(const struct RdcuHost *h, const char *when)
{
    u32 leg = 0, pc = rdcu_pci_found(h->bdf, 4) & 0xFFFF, i;
    if (h->type == HCC_UHCI) {
        u32 io = h->bar;
        hc_open(h, when);
        px("legacy support", rdcu_pci_found(h->bdf, 0xC0) & 0xFFFF);
        px("command", inw((u16)io));
        px("status", inw((u16)(io + 2)));
        px("frame list", inl((u16)(io + 8)));
        px("port 1", inw((u16)(io + 0x10)));
        px("port 2", inw((u16)(io + 0x12)));
    } else if (h->type == HCC_OHCI) {
        volatile u32 *r = (volatile u32 *)plat_mmio(h->bar, 0x1000);
        if (r == NULL) return 0;
        hc_open(h, when);
        px("revision", r[0] & 0xFF);
        px("control", r[1]);
        px("command status", r[2]);
        px("interrupts enabled", r[4]);
        px("HCCA", r[6]);
        px("frame interval", r[0x34 / 4]);
        px("root hub A", r[0x48 / 4]);
        for (i = 0; i < (r[0x48 / 4] & 0xFF) && i < 4; i++) px("port", r[0x54 / 4 + i]);
    } else if (h->type == HCC_EHCI) {
        volatile u32 *r = (volatile u32 *)plat_mmio(h->bar, 0x1000), *op;
        u32 at, k, ctl = 0;
        if (r == NULL) return 0;
        op = (volatile u32 *)((u32)r + (r[0] & 0xFF));
        /* the extended capabilities' chain to USBLEGSUP, ID 1 (EHCI 1.0, section
           2.1.7), each pointer in configuration space at 40h or above, at most 48 */
        for (k = 0, at = (r[2] >> 8) & 0xFF; at >= 0x40 && k < 48; k++) {
            u32 c = rdcu_pci_found(h->bdf, at & 0xFC);
            if ((c & 0xFF) == 1) {
                leg = c;
                ctl = rdcu_pci_found(h->bdf, (at & 0xFC) + 4);
                break;
            }
            at = (c >> 8) & 0xFF;
        }
        hc_open(h, when);
        px("HCSPARAMS", r[1]);
        px("HCCPARAMS", r[2]);
        px("legacy support", leg);
        px("control", ctl);
        px("command", op[0]);
        px("status", op[1]);
        px("interrupts", op[2]);
        px("periodic", op[5]);
        px("async", op[6]);
        px("configured", op[0x10]);
        for (i = 0; i < (r[1] & 0xF) && i < 6; i++) px("port", op[0x11 + i]);
    } else {
        volatile u8 *r = (volatile u8 *)plat_mmio(h->bar, 0x10000);
        volatile u32 *op;
        u32 off, ctl = 0, guard = 0;
        if (r == NULL) return 0;
        op = (volatile u32 *)(r + r[0]);
        /* the extended capabilities (xHCI 1.2, section 7.1) to USB Legacy Support, ID 1 */
        for (off = (*(volatile u32 *)(r + 0x10) >> 16) << 2; off != 0 && off < 0x10000 && guard++ < 64;) {
            u32 c = *(volatile u32 *)(r + off);
            if ((c & 0xFF) == 1) {
                leg = c;
                ctl = *(volatile u32 *)(r + off + 4);
                break;
            }
            if (((c >> 8) & 0xFF) == 0) break;
            off += ((c >> 8) & 0xFF) << 2;
        }
        hc_open(h, when);
        px("version", *(volatile u32 *)r >> 16);
        px("HCSPARAMS1", *(volatile u32 *)(r + 4));
        px("HCSPARAMS2", *(volatile u32 *)(r + 8));
        px("HCCPARAMS1", *(volatile u32 *)(r + 0x10));
        px("legacy support", leg);
        px("control", ctl);
        px("command", op[0]);
        px("status", op[1]);
        px("configured", op[0x38 / 4]);
    }
    px("PCI command", pc);
    rdcu_log("\n");
    return leg;
}

/* every controller of the table whose window could be served; at the first,
   the types the switches leave said once, and an EHCI or xHCI whose OS-owned
   semaphore (bit 24 of USBLEGSUP) reads set before this driver's core wrote
   it (record 0008, section 4.2 (c), question 123) */
static void say_type_exclusions(void)
{
    u32 i, leave = rdcu_hc_leave(rdcu_opts);
    for (i = 0; i < rdcu_hide.n; i++) {
        const struct rdcu_hide_hc *t = &rdcu_hide.hc[i];
        if (t->why != RDCU_HW_TAKEN || !rdcu_hc_left(leave, t->type)) continue;
        rdcu_log("dos: ");
        rdcu_log(type_names[(t->type >> 4) & 3]);
        rdcu_log(" at ");
        rdcu_logx(t->bdf);
        rdcu_log(": left alone: ");
        rdcu_log(rdcu_hc_switch(t->type));
        rdcu_log(" (left to the BIOS, not taken)\n");
        say("RDCUDOS: %s at %02x:%02x.%u: left to the BIOS (%s)\n", type_names[(t->type >> 4) & 3], t->bdf >> 8,
            (t->bdf >> 3) & 31, t->bdf & 7, rdcu_hc_switch(t->type));
    }
}

static void regs_all(const char *when)
{
    static u32 noted;
    u32 i, first = !noted;
    noted = 1;
    if (first) say_type_exclusions();
    for (i = 0; i < rdcu_hcc_n; i++) {
        const struct RdcuHost *h = &rdcu_hcc[i];
        u32 leg;
        if (h->state == HCC_REFUSED || h->vacant || h->cancel == RDCU_CANCEL_GONE) continue;
        leg = regs_one(h, when);
        if (first && (leg >> 24) & 1) {
            hc_open(h, "its OS-owned semaphore was set before this driver: another driver may have it");
            rdcu_log("\n");
        }
    }
}

/* ---- the figures (record 0002, sections 4.3, 4.4 and 4.22; record 0004,
   section 5.12; question 900): the seam form's, but each controller's from
   the host's record in place of the core's ---- */
static void log_figures(const char *when)
{
    u32 khz = rdcu_khz(), i;
    line_open("dos: figures ", when);
    pu("work stack used", rdcu_stack_used((u32)work_stack, (u32)(work_stack + WORK_STACK_DWORDS), WORK_FILL));
    pu("of", (u32)sizeof(work_stack));
    pu("core stack used", rdcu_stack_used(RDCU_HDR[10], RDCU_HDR[8], CORE_FILL));
    pu("longest work stretch us", rdcu_muldiv(w.run_max, 1000, khz));
    pu("longest poll us", rdcu_muldiv(poll_max, 1000, khz));
    pu("starts", w.starts);
    pu("resumes", w.resumes);
    pu("parks", w.parks);
    pu("waits parked", rdcu_os.parks);
    pu("yields", w.yields);
    pu("passes", w.passes);
    pu("calls before a park's end", w.early);
    pu("polls", polls);
    rdcu_log("\n");
    line_open("dos: figures ", when);
    pu("inline stall steps", rdcu_os.stalls);
    pu("latest end ms", rdcu_os.late_max);
    pu("breaches", rdcu_os.breaches);
    pu("lock depth", rdcu_os.lock_max);
    pu("stack bottom written", w.canary_bad);
    pu("heap", rdcu_os.heap_used);
    pu("of", rdcu_os.heap_size);
    pu("peak", rdcu_os.heap_peak);
    pu("allocations", rdcu_os.allocs);
    pu("frees", rdcu_os.frees);
    pu("DMA pages", rdcu_os.dma_used);
    pu("of", rdcu_os.dma_pages);
    pu("peak", rdcu_os.dma_peak);
    pu("reused", rdcu_os.dma_reused);
    rdcu_log("\n");
    line_open("dos: figures ", when);
    pu("log ring at most", rdcu_logst.peak);
    pu("of", rdcu_logst.size);
    pu("lines cut", rdcu_logst.cut);
    pu("most drained in a call", rdcu_logst.drained_max);
    pu("timer calls", calls);
    pu("longest us", rdcu_muldiv(call_max, 1000, khz));
    pu("of 1 ms or longer", call_1ms);
    pu("of 5 ms or longer", call_5ms);
    pu("stops", apm.stops);
    pu("starts afresh", apm.starts);
    pu("fences", apm.fences);
    rdcu_log("\n");
    for (i = 0; i < rdcu_hcc_n; i++) {
        const struct RdcuHost *h = &rdcu_hcc[i];
        if (h->state == HCC_REFUSED || h->state == HCC_FOUND || h->vacant) continue;
        hc_open(h, "figures ");
        rdcu_log(when);
        pu("state", h->state);
        pu("works", h->works);
        pu("polls", h->interrupts);
        pu("claimed", h->claims);
        pu("deferred runs", h->defers);
        pu("handler calls", h->isr_calls);
        pu("claimed", h->isr_claims);
        pu("live", h->live);
        pu("moved by the core", h->polled_told);
        pu("kept transfers", h->kept_xfers);
        pu("kept", h->dma_kept);
        pu("left off", h->off);
        rdcu_log("\n");
    }
    rdcu_stor_figures(when);
    rdcu_hid_figures(when);
    rdcu_api_figures(when);
    if (!rdcu_have_tsc && rdcu_pit_ok()) {
        line_open("dos: figures ", when);
        pu("PIT readings", rdcu_pit.readings);
        pu("joins", rdcu_pit.joins);
        pu("edges by the phase", rdcu_pit.phase_edges);
        pu("at a reading's boundary", rdcu_pit.boundary);
        pu("counted before shown", rdcu_pit.early_edges);
        pu("owed at most", rdcu_pit.owed_max);
        pu("edges counted", rdcu_pit_edges());
        pu("IRQ0s counted by the shell", uprm.shell_lin ? ((const struct rdcu_shell *)uprm.shell_lin)->irq0 : 0);
        pu("lost", rdcu_pit.lost);
        pu("at most in a call", rdcu_pit.l_max);
        pu("unseen by the phase", rdcu_pit.unphased);
        pu("shown count back", rdcu_pit.shown_back);
        pu("held", rdcu_pit.held);
        pu("mode changed", rdcu_pit.mode_seen);
        pu("above the divisor", rdcu_pit.above_d);
        rdcu_log("\n");
        /* the real-time clock's cross-check (record 0002, section 4.22) */
        line_open("dos: figures ", when);
        pu("RTC readings", rdcu_rtc.reads);
        pu("from idle points", rdcu_rtc.idle_reads);
        pu("deferred in an update", rdcu_rtc.uip);
        pu("by SET", rdcu_rtc.set);
        pu("unreadable", rdcu_rtc.bad);
        pu("by the look", rdcu_rtc.peeked);
        pu("forced", rdcu_rtc.forced);
        pu("dropped", rdcu_rtc.dropped);
        pu("not advancing", rdcu_rtc.still);
        pu("restarts", rdcu_rtc.restarts);
        pu("windows", rdcu_rtc.windows);
        pu("ahead", rdcu_rtc.ahead);
        pu("behind", rdcu_rtc.behind);
        pu("a faster rate", rdcu_rtc.fast);
        pu("off", rdcu_rtc.off);
        pu("the check's longest call us", rdcu_muldiv(rdcu_rtc.clk_max, 1000, RDCU_PIT_KHZ));
        rdcu_log("\n");
    }
    if (uprm.shell_lin) {
        const struct rdcu_shell *s = (const struct rdcu_shell *)uprm.shell_lin;
        line_open("dos: figures ", when);
        if (rdcu_have_tsc) {            /* without a counter the shell counts its calls and does not time them */
            pu("the shell's timer calls", s->calls[2]);
            pu("longest us", rdcu_muldiv(s->max[2], 1000, khz));
            pu("of 1 ms or longer", s->long1[2]);
            pu("of 5 ms or longer", s->long5[2]);
        }
        pu("refused", s->refused);
        pu("ticks unsafe", s->unsafe);
        pu("idle calls in a disk call", s->in13);
        pu("polls busy", s->busy);
        pu("faster poll on", s->fp_on);
        pu("made", s->fp_calls);
        pu("held by the allowance", s->fp_held);
        pu("RTC interrupts answered by the shell", s->rtc_own);
        pu("with the BIOS's handler chained", s->rtc_chain);
        if (s->stacks_lin) {            /* record 0004, section 5.12: an interrupt call switches to the IRQ stack */
            pu("request stack used",
               rdcu_stack_used(s->stacks_lin, s->stacks_lin + RDCU_SHELL_STK, RDCU_STK_FILL));
            pu("IRQ stack used",
               rdcu_stack_used(s->stacks_lin + RDCU_SHELL_STK, s->stacks_lin + 2 * RDCU_SHELL_STK, RDCU_STK_FILL));
            pu("of", RDCU_SHELL_STK);
        }
        rdcu_log("\n");
    }
    if (rdcu_irq.on) {                  /* stage 4 (record 0004, section 5.12) */
        u32 l;
        line_open("dos: figures ", when);
        pu("irq: switched on", rdcu_irq.ons);
        pu("refused", rdcu_irq.on_refused);
        pu("moved to polling", rdcu_irq.offs);
        pu("by the watchdog", rdcu_irq.moves);
        pu("held lines unmasked", rdcu_irq.unholds);
        rdcu_log("\n");
        for (l = 0; l < RDCU_IRQ_NLINE; l++) {
            const struct rdcu_irq_line *L = &rdcu_irq.b->line[l];
            if (L->state == RDCU_IS_OFF) continue;
            line_open("dos: figures ", when);
            pu("irq: line", l);
            pu("state", L->state);
            pu("taken", L->taken);
            pu("spurious", L->spurious);
            pu("chained", L->chained);
            pu("held", L->holds);
            pu("refused", L->refused);
            pu("calls", rdcu_irq.calls[l]);
            pu("claimed", rdcu_irq.claimed[l]);
            rdcu_log("\n");
        }
    }
}

/* ---- the loader's hand-over block (record 0017, section 10.5; question 898):
   the shell's block, where it carries its mark ---- */
static struct rdcu_hand *hand_block(void)
{
    struct rdcu_hand *h = (struct rdcu_hand *)uprm.hand_lin;
    return h != NULL && h->magic == RDCU_HAND_MAGIC ? h : NULL;
}

/* its out list, at a stop and at INIT's failure: every controller its in list
   named, and every one this image left off, whose halt was not proven, or that
   a stop past its bound fenced (all of them), so that each list a side hands
   on holds the other side's as well (rdcuos.c, rdcu_hand_out) */
static void hand_write(void)
{
    static struct rdcu_hand_hc hcs[RDCU_HCC_MAX];
    struct rdcu_hand *h = hand_block();
    u32 i, n, want;
    if (h == NULL) return;
    n = usb_inited ? rdcu_hcc_hand_list(hcs, RDCU_HCC_MAX) : 0;
    want = h->n_in < RDCU_HAND_MAX ? h->n_in : RDCU_HAND_MAX;
    for (i = 0; i < n; i++)
        if (rdcu_hcc_fenced || hcs[i].off || hcs[i].kept) want++;
    h->n_out = rdcu_hand_out(h->out, h->in, h->n_in, hcs, n, rdcu_hcc_fenced);
    if (want > h->n_out) {
        rdcu_log("dos: hand-over: more controllers left off than the list's ");
        rdcu_logu(RDCU_HAND_MAX);
        rdcu_log("\n");
    }
    rdcu_log("dos: hand-over: ");
    rdcu_logu(h->n_out);
    rdcu_log(rdcu_hcc_fenced ? " controller(s) left off handed on, the stop fenced them all\n"
                             : " controller(s) left off handed on\n");
}

/* mode 2, at RDCU_TA_START: each controller of the in list left off for good, as
   one whose halt was not proven (RDCUDOS.SYS's stop of it, or this image's own) */
static void hand_take(void)
{
    struct rdcu_hand *h = hand_block();
    if (h != NULL) rdcu_hcc_hand_take(h->in, h->n_in);
}

/* mode 1, before the table is made: each controller of the in list left as
   record 0008's table leaves one, read and never written, so that no core is
   given it */
static void hand_hide(void)
{
    struct rdcu_hand *h = hand_block();
    u32 k, b;
    if (h == NULL) return;
    for (k = 0; k < h->n_in && k < RDCU_HAND_MAX; k++) {
        b = h->in[k];
        if (!rdcu_hide_inherit(&rdcu_hide, b)) continue;
        rdcu_log("dos: ");
        rdcu_logx(b);
        rdcu_log(": left off: RDCUBOOT's stop did not prove its halt\n");
        say("RDCUDOS: the USB controller at %02x:%02x.%u: left off (RDCUBOOT's stop did not prove its halt)\n",
            b >> 8, (b >> 3) & 31, b & 7);
    }
}

/* Record 0002, section 4.12's option (b), built with record 0008, section
   10.10: the disk DOS started from, not read through the BIOS, its controller
   and its group left by EDD 3.0 before the table is made, so that no core is
   given it, the disk DOS runs from stays with the BIOS and the rest are taken.
   1 where the device path names no USB controller found or the table did not
   hold all the controllers: none may be taken. */
static int boot_hide(void)
{
    u32 i;
    if (rdcu_hide_boot(&rdcu_hide, (const struct rdcu_hcsw *)uprm.hcsw_lin) != 0) {
        if (rdcu_hide.more != 0) {
            rdcu_log("dos: more USB controllers than the table holds: the USB controllers are left to the BIOS\n");
            say("RDCUDOS: more USB controllers than the table holds: the USB controllers are left to the BIOS\n");
        } else {
            rdcu_log("dos: worker: the BIOS names no USB controller for the disk DOS started from (80h): "
                     "the USB controllers are left to the BIOS\n");
            say("RDCUDOS: the BIOS named no USB controller for the disk DOS started from (80h): the USB "
                "controllers are left to the BIOS\n");
        }
        return 1;
    }
    for (i = 0; i < rdcu_hide.n; i++) {
        const struct rdcu_hide_hc *h = &rdcu_hide.hc[i];
        if (h->why != RDCU_HW_BOOTDISK) continue;
        rdcu_log("dos: ");
        rdcu_log(type_names[(h->type >> 4) & 3]);
        rdcu_log(" at ");
        rdcu_logx(h->bdf);
        rdcu_log(": left alone: the disk DOS started from (EDD 3.0)\n");
        say("RDCUDOS: %s at %02x:%02x.%u: left alone (the disk DOS started from)\n",
            type_names[(h->type >> 4) & 3], h->bdf >> 8, (h->bdf >> 3) & 31, h->bdf & 7);
    }
    return 0;
}

/* the summary's lines of the controllers before the start (record 0002, section
   4.7): one whose memory window is 64 bits wide with a nonzero upper half, which
   rdcuhcc.c refused, named with where its registers are; and after the start,
   each started one (section 4.3), its window as read */
static void say_above_4g(void)
{
    u32 i, bar, hi;
    for (i = 0; i < rdcu_hcc_n; i++) {
        const struct RdcuHost *h = &rdcu_hcc[i];
        if (h->state != HCC_REFUSED || h->type == HCC_UHCI) continue;
        bar = rdcu_pci_found(h->bdf, 0x10);
        if ((bar & 1) || ((bar >> 1) & 3) != 2 || (hi = rdcu_pci_found(h->bdf, 0x14)) == 0) continue;
        say("RDCUDOS: %s at %02x:%02x.%u: registers above 4 GB (%08x%08x), not served\n", type_names[h->type & 3],
            h->bdf >> 8, (h->bdf >> 3) & 31, h->bdf & 7, hi, bar & ~0xFUL);
    }
}

static void say_started(void)
{
    u32 i;
    for (i = 0; i < rdcu_hcc_n; i++) {
        const struct RdcuHost *h = &rdcu_hcc[i];
        if (h->state != HCC_STARTED) continue;
        say(h->type == HCC_UHCI ? "RDCUDOS: %s at %02x:%02x.%u (%04x:%04x), I/O %04x\n"
                                : "RDCUDOS: %s at %02x:%02x.%u (%04x:%04x), memory %08x\n",
            type_names[h->type & 3], h->bdf >> 8, (h->bdf >> 3) & 31, h->bdf & 7, (u32)h->id.Vendor,
            (u32)h->id.Device, h->bar);
    }
}

/* Keep the class service and ordinary yield reachable even if the clock
   stands or a controller keeps returning immediately due work. */
void rdcu_usb_pass(void)
{
    u32 again;
#ifdef RDCU_DOS_AUDIO
    u32 audio_start;
#endif
    do {
        if (w.sweeps >= WORK_SWEEPS || (w.sweeps && rdcu_budget_spent())) {
            w.sweep_due = 1;
            break;
        }
        w.sweep_due = 0;
        w.sweeps++;
        w.sweep_active = 1;
        again = rdcu_hcc_pass();
        w.sweep_active = 0;
        if (again) w.passes++;
    } while (again);
#ifdef RDCU_DOS_AUDIO
    rdcu_audio_stream_ticks = 0;
#endif
    if (rdcu_hcc_bind != NULL && rdcu_hcc_bind->service != NULL) rdcu_hcc_bind->service();
#if RDCU_API_V09
    if (!apm.stop_req && !apm.stopped && !rdcu_hcc_fenced && !rdcu_hcc_parked())
        rdcu_ser_discovery(TB_BOOT_MS);
#endif
#ifdef RDCU_DOS_AUDIO
    audio_start = rdcu_ticks();
    rdcu_audio_poll();
    audio_pass_ticks = rdcu_audio_stream_ticks + rdcu_ticks() - audio_start;
    if (audio_pass_ticks > audio_pass_max) audio_pass_max = audio_pass_ticks;
    if (audio_pass_ticks > w.budget_ticks) audio_step_overruns++;
    rdcu_audio_report(audio_pass_ticks, audio_pass_max, RdcuClAcIsoPassLate,
                      RdcuClAcIsoLateMax, w.budget_ticks, WORK_BUDGET_MS);
    RdcuClAcIsoPassLate = 0;
#endif
}

/* ---- PCI Express hot plug, the host's side (design record 0034, sections 5
   and 11.4; record 0002, section 4.47.4; question 1012), as the seam form's:
   rdcuhp.c gives this side, from the timer entry, each function the hot plug
   placed that is the host's to start (an OHCI, EHCI or xHCI), each stop it
   asks (the attention button) and each removal it tells. Each is queued here
   and made by the worker between its passes (hp_serve), in work context,
   with the start, the stop and the worker's passes: a function is taken into
   the host's table (rdcu_hcc_add) and started polled, its register window
   mapped then; a stop flushes its disks first as RDCU_FN_USBEJECT does,
   stops the controller and takes it out of the table and answers the hot
   plug; a removal takes it out as gone (rdcu_hcc_take_out). An addition
   waits while the controllers are stopped or a stop is asked. */
#define HPQ_MAX     32                  /* rdc-usb-core's TBT_PCIHP_MAX_TOLD */
#define HPQ_ADD     1u
#define HPQ_STOP    2u
#define HPQ_GONE    3u
#define HP_STOP_MS  30000u          /* a stop's routing restore tried this long, then refused */
static struct { u32 kind, loc, gen, id, cls, since, again; } hpq[HPQ_MAX];
static u32 hpq_head, hpq_n;
static struct { u32 loc, gen, why; } hpa[HPQ_MAX];
static u32 hpa_head, hpa_n;
static u32 hp_drop_req, hp_drop_done;
static u32 hp_last_start;               /* the last start made, ms, for the boot wait */
static u32 hp_adds, hp_starts, hp_takeouts, hp_full;

static int hpq_put(u32 kind, unsigned long loc, unsigned long gen, unsigned long id, unsigned long cls)
{
    u32 k;
    if (hpq_n >= HPQ_MAX) {
        hp_full++;
        return 0;
    }
    k = (hpq_head + hpq_n) % HPQ_MAX;
    hpq[k].kind = kind;
    hpq[k].loc = (u32)loc & 0xFFFFUL;
    hpq[k].gen = (u32)gen;
    hpq[k].id = (u32)id;
    hpq[k].cls = (u32)cls;
    hpq[k].since = rdcu_ms();
    hpq[k].again = 0;
    hpq_n++;
    rdcu_work_wake = 1;
    return 1;
}

int rdcu_hp_add(unsigned long loc, unsigned long gen, unsigned long id, unsigned long cls)
{
    return hpq_put(HPQ_ADD, loc, gen, id, cls);
}

int rdcu_hp_stop(unsigned long loc, unsigned long gen)
{
    return hpq_put(HPQ_STOP, loc, gen, 0, 0);
}

/* A loss cancels older work of this generation, including a stop that
   parked before its routing cleanup. */
int rdcu_hp_gone(unsigned long loc, unsigned long gen)
{
    u32 n, k;
    struct RdcuHost *h = rdcu_hcc_hp_find((u32)loc & 0xFFFFUL, (u32)gen);
    if (h != RDCU_NULL) {
        h->pulled = 1;
        RdcuSvcWaitCancel(h, RDCU_CANCEL_GONE);
    }
    for (n = 0; n < hpq_n; n++) {
        k = (hpq_head + n) % HPQ_MAX;
        if ((hpq[k].kind == HPQ_ADD || hpq[k].kind == HPQ_STOP) &&
            hpq[k].loc == ((u32)loc & 0xFFFFUL) && hpq[k].gen == (u32)gen)
            hpq[k].kind = 0;
    }
    return hpq_put(HPQ_GONE, loc, gen, 0, 0);
}

/* the stop being made: the function's place and its generation now, which a
   request ended while the stop waits renews */
static u32 hp_busy_loc = 0xFFFFFFFFUL, hp_busy_gen;

/* a suspend, a hand-over or the start after one lately: the disks may not all
   be there to ask. The core asks five seconds after the press, so that a
   press within five seconds of it is taken up within these ten */
#define HP_SETTLE_STOP_MS   10000u
static u32 hp_shaky, hp_shaky_ms;

void rdcu_hp_regen(unsigned long loc, unsigned long gen, unsigned long now)
{
    u32 n, k;
    struct RdcuHost *h = rdcu_hcc_hp_find((u32)loc & 0xFFFFUL, (u32)gen);
    if (h != RDCU_NULL) h->hp_gen = (u32)now;
    if (hp_busy_loc == ((u32)loc & 0xFFFFUL) && hp_busy_gen == (u32)gen) hp_busy_gen = (u32)now;
    for (n = 0; n < hpq_n; n++) {
        k = (hpq_head + n) % HPQ_MAX;
        if (hpq[k].loc == ((u32)loc & 0xFFFFUL) && hpq[k].gen == (u32)gen) hpq[k].gen = (u32)now;
    }
}

/* A suspend or Windows' start takes the controllers: a stop queued before
   it is refused when taken up, also after the resume, where the disks its
   flush failed on may not be there to ask. */
static void hp_veto_stops(void)
{
    u32 n, k;
    hp_shaky = 1;
    hp_shaky_ms = rdcu_ms();
    for (n = 0; n < hpq_n; n++) {
        k = (hpq_head + n) % HPQ_MAX;
        if (hpq[k].kind == HPQ_STOP && hpq[k].again == 0) hpq[k].again = 2;
    }
}

int rdcu_hp_unstop(unsigned long loc, unsigned long gen)
{
    u32 n, k;
    int taken = 0;
    for (n = 0; n < hpq_n; n++) {
        k = (hpq_head + n) % HPQ_MAX;
        if (hpq[k].kind == HPQ_STOP && hpq[k].loc == ((u32)loc & 0xFFFFUL) && hpq[k].gen == (u32)gen) {
            hpq[k].kind = 0;
            taken = 1;
        }
    }
    return taken;
}

static void hp_answer(u32 loc, u32 gen, u32 why)
{
    u32 k;
    if (hpa_n >= HPQ_MAX) return;       /* the hot plug refuses what is never answered */
    k = (hpa_head + hpa_n) % HPQ_MAX;
    hpa[k].loc = loc;
    hpa[k].gen = gen;
    hpa[k].why = why;
    hpa_n++;
}

int rdcu_hp_answer(unsigned long *loc, unsigned long *gen, unsigned long *why)
{
    if (hpa_n == 0) return 0;
    *loc = hpa[hpa_head].loc;
    *gen = hpa[hpa_head].gen;
    *why = hpa[hpa_head].why;
    hpa_head = (hpa_head + 1) % HPQ_MAX;
    hpa_n--;
    return 1;
}

void rdcu_hp_drop(void)
{
    hp_drop_req = 1;
    hp_drop_done = 0;
    rdcu_work_wake = 1;
}

int rdcu_hp_dropped(void)
{
    return hp_drop_done != 0;
}

static void hp_take_out(struct RdcuHost *h, u32 gone, const char *why)
{
    u32 bdf = h->bdf, kept;
    kept = rdcu_hcc_take_out(h, gone);
    hp_takeouts++;
    /* taken out in order, and not pulled while it was: what is on it was not unplugged */
    if (!gone && h->cancel != RDCU_CANCEL_GONE && (rdcu_pci_found(bdf, 0) & 0xFFFF) != 0xFFFF)
        rdcu_stopped_unseen();
    rdcu_log("dos: pcihp: ");
    rdcu_log(type_names[h->type & 3]);
    rdcu_log(" at ");
    rdcu_logx(bdf);
    rdcu_log(", ");
    rdcu_log(why);
    rdcu_log(kept ? ": stopped, kept in its slot, its memory kept\n" : ": taken out\n");
    rdcu_stor_watch();
}

static void hp_add_one(u32 loc, u32 gen, u32 id)
{
    struct RdcuHost *h;
    if (rdcu_pci_found(loc, 0) != id) {
        /* another function there since it was told: its own event follows */
        rdcu_log("dos: pcihp: ");
        rdcu_logx(loc);
        rdcu_log(" reads another identity than it was told with: not added\n");
        return;
    }
    h = rdcu_hcc_add(loc, gen);
    if (h == RDCU_NULL) {
        rdcu_log("dos: pcihp: ");
        rdcu_logx(loc);
        rdcu_log(" not added: no USB controller, one left by a switch or the table of those left, or the table full\n");
        return;
    }
    hp_adds++;
    if (h->state != HCC_STARTED) {
        /* its window refused, no core, or its start failed: taken out again */
        hp_take_out(h, 0, "not started");
        return;
    }
    hp_starts++;
    hp_last_start = rdcu_ms();
    /* a stop asked while the start was parked kept the others' registers
       before this one ran: kept now, so that the start after that stop
       writes them back as the others' (question 899) */
    if (apm.stop_req && !apm.stopped) rdcu_hcc_cfg_save_one(h);
}

/* the storage device at d on h, or not one */
static int hp_disk(const struct RdcuHost *h, u32 d)
{
    u32 uas;
    return rdcu_hcc_devs[d].dev != RDCU_NULL && rdcu_hcc_devs[d].host == h && rdcu_stor_slots(d, &uas) != 0;
}

/* The stop the attention button asked: each storage device on it stopped for
   its removal, its cache flushed first (rdcuej.c, as RDCU_FN_USBEJECT), the
   controller stopped and taken out. Where a disk cannot be stopped the stop
   is refused and the slot stays on (design record 0059): every disk is asked
   before any is stopped, so that the refusal leaves them as they were; one
   that fails at its stop after that has the controller started again, which
   gives the others back. Do not allow the slot to power off while the
   original function still owes routing restoration. Every call ends in an
   answer or in the stop queued again, the latter for HP_STOP_MS. */
static void hp_stop_one(u32 loc, u32 gen, u32 since, u32 again)
{
    struct RdcuHost *h = rdcu_hcc_hp_find(loc, gen);
    u32 d, w, why = 0, done = 0;
    if (h == RDCU_NULL) {
        /* none running there: stopped; one of another generation is not
           known to be, and not asked */
        hp_answer(loc, gen, rdcu_hcc_hp_find(loc, 0) == RDCU_NULL ? 0UL : RDCU_HPW_OTHER);
        return;
    }
    hp_busy_loc = loc;
    hp_busy_gen = gen;
    /* A suspend or Windows' start has the controllers: its stop goes on past a
       flush that failed and takes their disks out of service, so that none
       would be asked here and the slot powered off. Only a stop made already
       and queued again (again) is past that. */
    /* Nor while a disk is held over a suspend and not found again: what DOS
       still has for it is nowhere yet. */
    if (hp_shaky && rdcu_ms() - hp_shaky_ms >= HP_SETTLE_STOP_MS) hp_shaky = 0;
    if (again == 2 || (!again && h->cancel != RDCU_CANCEL_GONE &&
                       (apm.stop_req || apm.stopped || apm.starting || hp_shaky || rdcu_stor_held() != 0)))
        why = RDCU_HPW_OTHER;
    for (d = 0; why != RDCU_HPW_OTHER && d < RDCU_HCC_DEVS; d++) {
        if (!hp_disk(h, d)) continue;
        w = (u32)rdcu_stor_may_stop(d);
        if (w != 0 && (why == 0 || w < why)) why = w;
    }
    for (d = 0; why == 0 && d < RDCU_HCC_DEVS; d++) {
        if (!hp_disk(h, d)) continue;
        why = (u32)rdcu_stor_eject_unlisted(d);
        if (why == 0) done++;
        /* started again where a unit may have been stopped, by the
           generation the controller has by now */
        else if ((done != 0 || why == RDCU_HPW_OTHER) && h->hp && h->cancel != RDCU_CANCEL_GONE) {
            hp_take_out(h, 0, "its stop refused, to be started again");
            if (!h->hp) hp_add_one(loc, hp_busy_gen, rdcu_pci_found(loc, 0));
        }
    }
    if (why == 0) {
        if (h->hp) hp_take_out(h, 0, "its stop asked");
        if (h->hp && h->cancel != RDCU_CANCEL_GONE) {
            if (h->state == HCC_STOPPED && !h->dma_kept && rdcu_ms() - since < HP_STOP_MS && rdcu_hp_stop(loc, gen)) {
                hpq[(hpq_head + hpq_n - 1) % HPQ_MAX].since = since;
                hpq[(hpq_head + hpq_n - 1) % HPQ_MAX].again = 1;
                return;
            }
            why = RDCU_HPW_OTHER;
        }
    }
    hp_answer(loc, gen, why);
}

static void hp_serve(void)
{
    u32 kind, loc, gen, id, left, cls, i, since, again;
    struct RdcuHost *h;
    if (hp_drop_req) {
        /* the handle stopped (Windows' start, a restart, the loader's hand-over):
           what it gave taken out, nothing queued made */
        hp_drop_req = 0;
        /* Consume known losses before retrying an orderly stop. */
        for (i = 0; i < hpq_n; i++) {
            u32 k = (hpq_head + i) % HPQ_MAX;
            if (hpq[k].kind == HPQ_GONE &&
                (h = rdcu_hcc_hp_find(hpq[k].loc, hpq[k].gen)) != RDCU_NULL)
                hp_take_out(h, 1, "gone");
        }
        hpq_n = 0;
        hpa_n = 0;
        for (i = 0; i < rdcu_hcc_n; i++)
            if (rdcu_hcc[i].hp) hp_take_out(&rdcu_hcc[i], 0, "the hot plug stopped");
        hp_drop_done = 1;
        return;
    }
    left = hpq_n;                       /* each entry looked at once a pass: one put back waits */
    while (hpq_n != 0 && left-- != 0) {
        kind = hpq[hpq_head].kind;
        if (kind == HPQ_ADD && (apm.stop_req || apm.stopped || apm.starting)) return;   /* after the start */
        if (kind == HPQ_ADD && (hpq[hpq_head].cls == 0x0C0300UL || hpq[hpq_head].cls == 0x0C0310UL)) {
            /* an EHCI of the same PCI device queued: added and started first, as
               the start's order of types has it (rdcuhcc.c) */
            u32 n, k, t;
            for (n = 1; n < hpq_n; n++) {
                k = (hpq_head + n) % HPQ_MAX;
                if (hpq[k].kind == HPQ_ADD && hpq[k].cls == 0x0C0320UL &&
                    (hpq[k].loc >> 3) == (hpq[hpq_head].loc >> 3)) {
                    t = hpq[k].loc; hpq[k].loc = hpq[hpq_head].loc; hpq[hpq_head].loc = t;
                    t = hpq[k].gen; hpq[k].gen = hpq[hpq_head].gen; hpq[hpq_head].gen = t;
                    t = hpq[k].id; hpq[k].id = hpq[hpq_head].id; hpq[hpq_head].id = t;
                    t = hpq[k].cls; hpq[k].cls = hpq[hpq_head].cls; hpq[hpq_head].cls = t;
                    break;
                }
            }
        }
        loc = hpq[hpq_head].loc;
        gen = hpq[hpq_head].gen;
        id = hpq[hpq_head].id;
        cls = hpq[hpq_head].cls;
        since = hpq[hpq_head].since;
        again = hpq[hpq_head].again;
        hpq_head = (hpq_head + 1) % HPQ_MAX;
        hpq_n--;
        if (kind == HPQ_ADD) {
            h = rdcu_hcc_hp_find(loc, 0);
            if (h == RDCU_NULL) {
                hp_add_one(loc, gen, id);
            } else if (h->hp_gen != gen) {
                /* the controller of an earlier generation still there: its removal
                   is queued after this or owed, so this waits for it */
                (void)hpq_put(HPQ_ADD, loc, gen, id, cls);
            }
        } else if (kind == HPQ_STOP) {
            hp_stop_one(loc, gen, since, again);
        } else if (kind == HPQ_GONE && (h = rdcu_hcc_hp_find(loc, gen)) != RDCU_NULL) {
            hp_take_out(h, 1, "gone");
        }
        if (hp_drop_req) return;        /* asked while a step above was parked */
    }
}

/* the boot wait goes on for the hot plug's arrivals (question 941): one
   queued, or a controller it gave started within the boot wait's 1,500 ms,
   so that its devices are found as INIT's controllers' are */
static int hp_busy(void)
{
    return hpq_n != 0 || (hp_starts != 0 && rdcu_ms() - hp_last_start < BOOT_WAIT_MS);
}

/* ---- the worker (question 813) ---- */

static void report_owed_masks(void)
{
    struct rdcu_shell *shell = (struct rdcu_shell *)uprm.shell_lin;
    /* Fits either diagnostic, including up to ten digits for a u32 IRQ. */
    char line[160];
    u32 i, used = 0;
    if (shell && rdcu_mode == RDCU_MODE_DOS) shell->mask_text[0] = 0;
    for (i = 0; i < rdcu_hcc_n; i++) {
        struct RdcuHost *h = &rdcu_hcc[i];
        u32 residual, routed, bus, slot, function;
        int n;
        if (!h->mask_owed && !h->contained && !h->start_residual) continue;
        residual = !h->mask_owed && !h->contained;
        routed = h->irq_mode == RDCU_IRQ_LINE && h->irq_want && h->line < RDCU_IRQ_NLINE;
        bus = (h->bdf >> 8) & 255;
        slot = (h->bdf >> 3) & 31;
        function = h->bdf & 7;
        if (residual ? !h->residual_logged : !h->contained_logged) {
            if (routed)
                RdcuClUtFormat(line, sizeof(line), residual ?
                               "dos: irq: controller %02x:%02x.%u on IRQ %u: interrupt mask may be owed after a failed start, no BIOS hand-back\n" :
                               "dos: irq: controller %02x:%02x.%u on IRQ %u: interrupt mask unproven, contained at the host, no BIOS hand-back\n",
                               bus, slot, function, h->line);
            else
                RdcuClUtFormat(line, sizeof(line), residual ?
                               "dos: irq: controller %02x:%02x.%u: interrupt mask may be owed after a failed start, no BIOS hand-back\n" :
                               "dos: irq: controller %02x:%02x.%u: interrupt mask unproven, contained at the host, no BIOS hand-back\n",
                               bus, slot, function);
            rdcu_log(line);
            if (h->pci_mask_refused)
                rdcu_log("dos: irq: PCI configuration refused the UHCI LEGSUP mask write\n");
            if (residual) h->residual_logged = 1;
            if (h->contained) h->contained_logged = 1;
        }
        if (!shell || rdcu_mode != RDCU_MODE_DOS) continue;
        if (routed)
            n = RdcuClUtFormat(line, sizeof(line), residual ?
                               "RDCUDOS: interrupt mask may be owed on %02x:%02x.%u (IRQ %u)\r\nafter a failed start; the BIOS hand-back is refused.\r\n" :
                               "RDCUDOS: interrupt mask unproven on %02x:%02x.%u (IRQ %u):\r\nthe line is kept closed and the BIOS hand-back is refused.\r\n",
                               bus, slot, function, h->line);
        else
            n = RdcuClUtFormat(line, sizeof(line), residual ?
                               "RDCUDOS: interrupt mask may be owed on %02x:%02x.%u\r\nafter a failed start; the BIOS hand-back is refused.\r\n" :
                               "RDCUDOS: interrupt mask unproven on %02x:%02x.%u:\r\nthe BIOS hand-back is refused.\r\n",
                               bus, slot, function);
        if (n > 0 && (u32)n < sizeof(line) && used + (u32)n < RDCU_MASK_TEXT) {
            u32 j;
            for (j = 0; j <= (u32)n; j++) shell->mask_text[used + j] = line[j];
            used += (u32)n;
        }
    }
}

static u32 stop_bound(void)
{
    return apm.flushing && apm.slow_ok ? FLUSH_STOP_MS : APM_STOP_MS;
}

/* work timed by the flush's bound has ended within it: the stop's time starts again */
static void flush_ended(void)
{
    if (apm.flushing && apm.slow_ok && rdcu_ms() - apm.t0 < FLUSH_STOP_MS) apm.t0 = rdcu_ms();
}

/* the stop, in work context (record 0002, sections 4.15, 4.28 and 4.42): the
   disks' caches are flushed and the disks are
   held before a suspend while the controllers still run. The stop sets
   each cancel word (question 896) and settles the source masks before any
   BIOS hand-back (record 0019). A fence bars the hand-back */
static void apm_stop(void)
{
    u32 kept, t = rdcu_ms();
    hp_veto_stops();
#ifdef RDCU_DOS_AUDIO
    rdcu_audio_quiesce();
    if (!rdcu_hcc_fenced) rdcu_audio_unbind();
#endif
    if (!rdcu_hcc_fenced) {
        /* a bound already passed stays passed: the next call of the timer entry fences */
        apm.flushing = rdcu_ms() - apm.t0 < APM_STOP_MS;
        rdcu_stor_flush("before the stop");
        flush_ended();
        if (apm.win) {
            /* reads of disks: timed as a flush is, with a bound of their own from the flush's end */
            rdcu_wb_win_note();
            flush_ended();
        }
        apm.flushing = 0;
        if (apm.hold) rdcu_stor_hold();
#ifdef RDCU_CAM_GLUE
        rdcu_api_cam_service(1);
#endif
    }
    /* any other stop (Windows' start, a resume event's) ends every hold */
    if (!apm.hold) rdcu_stor_hold_end("a stop not made for a suspend");
    rdcu_irq_quiet(&rdcu_irq, &k4);
    rdcu_hcc_stop_all(0, apm.back_owed);
    rdcu_irq_letgo(&rdcu_irq, &k4);
    rdcu_irq_stopped(&rdcu_irq, &k4, !rdcu_hcc_kept() && !rdcu_hcc_fenced);
    contain_new_masks();
    report_owed_masks();
    kept = rdcu_hcc_kept();
    apm.mask_back = 0;
    /* section 4.35: the controllers handed back to the firmware at Windows'
       start and before a suspend alike; not once the stop's bound has passed
       (question 352), nor where this host's own fresh start follows at once
       (a resume event's stop, RDCU_TA_STOPNH, or a start already asked),
       which a restart's stop (RDCU_TA_STOPRS) overrides (design record 0019,
       question 544) */
    if (rdcu_hcc_fenced) {
        rdcu_log("dos: apm: no BIOS hand-back: the stop was answered at its bound\n");
    } else if (!apm.back_owed && (apm.no_back || apm.start_req || apm.start_owed)) {
        rdcu_log("dos: apm: no BIOS hand-back: the start follows at once\n");
        apm.unreturned = 1;
    } else if (rdcu_hcc_mask_pending()) {
        apm.mask_back = 1;
        rdcu_log("dos: apm: the stop awaits interrupt mask proof\n");
    } else {
        rdcu_hcc_bios_all();
    }
    apm.no_back = 0;
    /* a stop asked while the one above parked took the hold off and asked for
       the holds to end */
    if (!apm.hold || apm.unhold) rdcu_stor_hold_end("a stop not made for a suspend");
    apm.hold = 0;
    apm.unhold = 0;
    apm.back_owed = 0;
    apm.stop_req = 0;
    apm.stopped = 1;
    apm.stops++;
    /* the units leave with their controllers, not with a pull: a device stopped for
       its removal is stopped again by whoever takes them (record 0010, section 24.4) */
    rdcu_stopped_unseen();
    rdcu_stor_watch();                  /* the units' disks gone at once */
    regs_all("after the stop");        /* the registers left for Windows or the BIOS (section 4.16) */
    rdcu_log("dos: apm: the controllers stopped in ");
    rdcu_logu(rdcu_ms() - t);
    rdcu_log(" ms; kept ");
    rdcu_logu(kept);
    rdcu_log(rdcu_hcc_fenced ? ", after the bound\n" : "\n");
}

/* Design record 0019 (question 544): a restart after a stop made with no
   hand-back, its start not yet made: the hand-back alone, in work context, on
   the controllers that stop stopped and released */
static void apm_back_late(void)
{
    rdcu_hcc_bios_all();
    rdcu_log("dos: apm: the BIOS hand-back made after the stop, for the restart\n");
    apm.unreturned = 0;
    apm.back_req = 0;
    regs_all("after the hand-back");
}

/* the start, in work context: afresh through the core's start, each controller
   stopped and not kept or left off, its registers written back first where the
   resume changed them; given up where a stop asked meanwhile passes its bound */
static void apm_start(void)
{
    u32 n, t = rdcu_ms(), gaveup;
    apm.starting = 1;
    apm.back_owed = 0;
    apm.mask_back = 0;
    apm.unreturned = 0;                 /* the controllers taken again: a stop after this makes its own hand-back */
    rdcu_hcc_fenced = 0;                /* the fence of the stop made before; from now on, of a stop asked during this start */
    rdcu_irq_before_start(&rdcu_irq, &k4);
    n = rdcu_hcc_start_all();
    gaveup = rdcu_hcc_fenced;
    if (gaveup) rdcu_log("dos: apm: the start given up: a stop asked meanwhile was answered after its bound\n");
    rdcu_irq_retake(&rdcu_irq, &k4);  /* stage 4: unmasked and switched on at the next pass */
    regs_all(gaveup ? "after the start given up" : "after the restart");
    apm.start_req = apm.stop_req ? apm.start_owed : 0;
    apm.start_owed = 0;
    apm.starting = 0;
    apm.stopped = 0;
    hp_veto_stops();                    /* one queued during the start: its disks not yet found again */
    if (!apm.stop_req) rdcu_hcc_fenced = 0;     /* a stop asked meanwhile keeps its bound and its fence */
    apm.starts++;
    rdcu_stor_hold_started();           /* section 4.42: the holds' bound runs from here */
    rdcu_log("dos: apm: the controllers started afresh: ");
    rdcu_logu(n);
    rdcu_log(" in ");
    rdcu_logu(rdcu_ms() - t);
    rdcu_log(" ms\n");
}

/* ---- the link to the Windows 9x boot VxD (record 0051, section 6): in a file of its own,
   whose rules tests/dos-host/wbmodel.c builds alone ---- */
#include "rdcuwbc.c"

void __cdecl rdcu_work_body(void)
{
    u32 t0, n;
    rdcu_log("dos: worker: started, on the host contract\n");
    /* the class side bound, then its rows registered, before the first start
       (section 4.47.3; rdc-usb-function-drivers' rdcuclcb.h) */
    rdcu_cls_bind();
    rdcu_stor_register();               /* the storage glue's row, through this host's (section 4.5) */
    rdcu_hid_register();                /* the HID glue's (record 0003) */
#ifdef RDCU_CAM_GLUE
    rdcu_api_cam_register();
#endif
    rdcu_ser_register();                /* CDC ACM (record 0016, section 13) */
    irq_table_log();
    irq_plan();
    /* the Thunderbolt and USB4 host interfaces among the functions the init
       entry's scan found (design record 0034, section 2; task 10.1) */
    if (ntbloc > TB_LOCS) {
        rdcu_log("dos: tbt: ");
        rdcu_logu(ntbloc);
        rdcu_log(" functions, the first ");
        rdcu_logu(TB_LOCS);
        rdcu_log(" looked at\n");
    }
    rdcu_tb_scan(tbloc, ntbloc < TB_LOCS ? (unsigned)ntbloc : TB_LOCS, ntbloc < TB_LOCS ? 0 : ntbloc - TB_LOCS);
    if (rdcu_mode != RDCU_MODE_BOOT) hand_hide();       /* record 0017, section 10.5 */
    if (rdcu_mode != RDCU_MODE_BOOT && boot_hide()) {   /* record 0002, section 4.12's option (b) */
        usb_none = 1;
        w.state = W_DEAD;
        run_end();
        for (;;) rdcu_switch(&w.sp, w.core_sp);
    }
#ifdef RDCU_DOS_AUDIO
    rdcu_audio_start();
#endif
    rdcu_hcc_found();
    say_above_4g();
    if (rdcu_irq_built(&rdcu_irq)) {
        rdcu_hcc_irq_plan(rdcu_irq.adm, rdcu_irq.nadm);
        w.state = W_IRQ_PLAN;
        rdcu_switch(&w.sp, w.core_sp);
        rdcu_irq_before_start(&rdcu_irq, &k4);
    }
    regs_all("as found");
    n = rdcu_hcc_start_all();
    usb_inited = 1;
    regs_all("after the start");
    if (n == 0 && rdcu_hp_wanted()) {
        /* a port granted to the hot plug: the worker goes on with none, so that
           a controller plugged in later is served (design record 0034,
           section 11.4) */
        say("RDCUDOS: no USB controller started; PCI Express hot plug watched\n");
        rdcu_log("dos: worker: no controller started; the hot plug's ports watched\n");
    } else if (n == 0) {
        rdcu_hcc_cut_owed(20);          /* the driver goes: no poll will try again */
        usb_none = 1;
        say("RDCUDOS: no USB controller started\n");
        rdcu_log("dos: worker: no controller started\n");
#ifdef RDCU_DOS_AUDIO
        rdcu_audio_stop();
#endif
        w.state = W_DEAD;
        run_end();
        for (;;) rdcu_switch(&w.sp, w.core_sp);
    }
    say_started();
    /* the connection managers' starts asked, made by the timer entry after this
       worker's part (design record 0034, section 4.1; question 922) */
    rdcu_tb_boot();
    /* the devices present at loading, each said as it is presented; and the
       connection managers' starts and the hot plug's arrivals, the boot wait
       going on for them up to TB_BOOT_MS (questions 923 and 941) */
    t0 = rdcu_ms();
    do {
        hp_serve();
        rdcu_nv_serve();                /* design record 0052: the NVMe disks in, between requests */
        if (!rdcu_hcc_parked()) {
            retry_unrouted_masks();
            contain_new_masks();
        }
        rdcu_usb_pass();
        rdcu_stor_watch();
        w.passes++;
        sleep_ms(100);
    } while (rdcu_ms() - t0 < BOOT_WAIT_MS ||
             ((rdcu_tb_starting() || rdcu_hp_settling() || hp_busy() || rdcu_nv_starting()) &&
              rdcu_ms() - t0 < TB_BOOT_MS));
    if (rdcu_nv_starting())
        rdcu_log("dos: nvme: a controller still starting at the boot wait's end: it goes on from the timer\n");
    if (rdcu_tb_starting()) rdcu_log("dos: tbt: a start not ended at the boot wait's end: it goes on from the timer\n");
    if (rdcu_hp_settling() || hp_busy())
        rdcu_log("dos: pcihp: arrivals not settled at the boot wait's end: they go on from the timer\n");
    rdcu_usb_pass();
    w.passes++;
    if (!devices_said) say("RDCUDOS: no USB device found\n");
    /* the disks found matched with the BIOS disks, then the units made: DOS takes
       their number when INIT returns (section 4.5) */
    rdcu_stor_boot();
    rdcu_stor_summary(say);
    rdcu_api_keep();                    /* the interface's answer while the gate is closed (record 0007) */
    booted = 1;
    log_figures("after the boot wait");
    rdcu_nv_figures();                  /* design record 0052, section 8: the stacks measured */
    for (;;) {
        w.last_pass = rdcu_ms();
        rdcu_work_wake = 0;
        yield();
#ifdef RDCU_DOS_AUDIO
        if (audio_stop) {
            rdcu_audio_stop();
            w.state = W_DEAD;
            run_end();
            for (;;) rdcu_switch(&w.sp, w.core_sp);
        }
#endif
        if (apm.unhold) {               /* section 4.42: another stop asked */
            rdcu_stor_hold_end("a stop not made for a suspend");
            rdcu_stor_watch();
            apm.unhold = 0;
        }
        if (apm.stop_req) apm_stop();
        if (apm.start_req && apm.stopped) apm_start();
        if (apm.back_req) apm_back_late();     /* design record 0019, question 544 */
        if (wb.req) wb_quiesce();       /* record 0051, sections 5.1 and 6 */
        if (wb.back_req) wb_back();
        if (wb.quiet) {
            /* offered to Windows: INT 13h alone. The controllers' and the class side's work
               can sleep inside a controller (a device plugged in now, its port in reset); the
               VxD could take the group then, and the take-back's first call would wake that
               sleep, on a controller no longer DOS's, before wb_back is come to. An INT 13h
               call is ended before its caller goes on. Until the block is filled, the disks of
               the NVMe controllers the quiesce stopped are taken out too (design record 0052,
               section 13, point 4): no controller is come to that the VxD could take. */
            if (!wb.offered) rdcu_nv_serve();
            rdcu_stor_serve();
            w.passes++;
            continue;
        }
        hp_serve();                     /* design record 0034, section 11.4 */
        rdcu_nv_serve();                /* design record 0052, section 9 */
        irq_pass();                     /* stages 4 and 7 (record 0004, sections 14 and 16) */

        rdcu_stor_serve();
        rdcu_api_serve();               /* the interface's call (record 0007, section 3.3) */
        /* the controllers' work, then the class side's, on the one work
           sequence (question 817) */
        rdcu_usb_pass();
        rdcu_stor_watch();
        rdcu_stor_serve();
        rdcu_api_serve();
#ifdef RDCU_CAM_GLUE
        rdcu_api_cam_service(0);
#endif
#if RDCU_API_V09
        rdcu_api_xfer_tick();
#endif
        rdcu_api_keep();
        w.passes++;
        if ((w.passes & 127) == 0) log_figures("every 128 passes");
    }
}

static void work_fresh(void)
{
    u32 *p = work_stack + WORK_STACK_DWORDS;
    u32 i;
    for (i = 0; i < WORK_STACK_DWORDS; i++) work_stack[i] = WORK_FILL;
    *--p = 0;
    *--p = (u32)rdcu_work_start;
    *--p = 0;
    *--p = 0;
    *--p = 0;
    *--p = 0;
    *--p = 2;
    w.sp = (u32)p;
}

static void work_run(void)
{
    if (w.state == W_NEW) {
        work_fresh();
        w.starts++;
    } else {
        w.resumes++;
    }
    /* The rest of a sweep parked in a core wait also occupies this call. */
    w.sweeps = w.sweep_active;
    w.state = W_RUNNING;
    canary();
    w.run_t0 = rdcu_ticks();
    rdcu_switch(&w.core_sp, w.sp);
    canary();
}

/* ---- the shell's calls ---- */

/* record 0008's notes: the one the summary says, a list that cannot be read */
static void hide_note(u32 ev, u32 a, u32 b)
{
    (void)a;
    if (ev == RDCU_HN_BADSW) {
        rdcu_log("dos: a list of /HC or /NOHC cannot be read (bb:dd.f,...): no USB controller is taken\n");
        say("RDCUDOS: %s: its list cannot be read; no USB controller taken\n", b == RDCU_HCSW_NOHC ? "/NOHC" : "/HC");
    }
}

/* record 0008's scan and table, as rdcuusb.c's hide_plan, its lines to the log
   and the summary */
static u32 hide_plan(void)
{
    static const char *const whys[6] = { "", "/NOHC", "not named by /HC", "", /* 3 reserved */
                                         "/HC or /NOHC cannot be read", "/NOMSC, the BIOS's USB disk" };
    static u32 found[RDCU_HIDE_MAX];
    u32 n = 0, total = 0, bus, dev, fn, i;
    rdcu_hide.hidden = 0;
    ntbloc = 0;
    for (bus = 0; bus <= uprm.pci_last && bus < 256; bus++)
        for (dev = 0; dev < 32; dev++)
            for (fn = 0; fn < 8; fn++) {
                u32 bdf = bus << 8 | dev << 3 | fn, id = rdcu_pci_found(bdf, 0), cls;
                if (id == 0xFFFFFFFFUL || id == 0) {
                    if (fn == 0) break;
                    continue;
                }
                /* every function, for the Thunderbolt and USB4 host interfaces and
                   the hot plug's ports (design record 0034, section 2) */
                if (ntbloc < TB_LOCS) tbloc[ntbloc] = bdf;
                ntbloc++;
                cls = rdcu_pci_found(bdf, 8) >> 8;
                if ((cls >> 8) == 0x0C03 && (cls & 0x0F) == 0 && (cls & 0xFF) <= 0x30) {
                    if (n < RDCU_HIDE_MAX) found[n++] = bdf | ((cls & 0xFF) << 16);
                    total++;
                }
                if (fn == 0 && !(rdcu_pci_found(bdf, 0x0C) & 0x00800000UL)) break;
            }
    rdcu_hide_plan(&rdcu_hide, (const struct rdcu_hcsw *)uprm.hcsw_lin, found, n, hide_note);
    rdcu_hide.more = total - n;         /* the scan counted the controllers it could not pass to the plan */
    for (i = 0; i < rdcu_hide.n; i++) {
        const struct rdcu_hide_hc *h = &rdcu_hide.hc[i];
        if (!h->why) continue;
        say("RDCUDOS: %s at %02x:%02x.%u: left alone (%s)\n", type_names[(h->type >> 4) & 3], h->bdf >> 8,
            (h->bdf >> 3) & 31, h->bdf & 7, whys[h->why < 6 ? h->why : 0]);
    }
    if (total > n && rdcu_hide_refuse(&rdcu_hide, (const struct rdcu_hcsw *)uprm.hcsw_lin, total)) {
        rdcu_log("dos: more USB controllers than a list can be kept to: USB not started\n");
        say("RDCUDOS: USB not started: %u USB controllers, more than the %u the selection table holds\n", total, (u32)RDCU_HIDE_MAX);
        return 1;
    }
    return 0;
}

u32 rdcu_usb_init(const struct rdcu_params *p)
{
    u32 end;
    uprm = *p;
    rdcu_tbp_load(uprm.own);        /* the parts' entries, before their first call (record 0055, 6) */
    rdcu_srp_load(uprm.own);
    rdcu_sndp_load(uprm.own);
    rdcu_camp_load(uprm.own);
    rdcu_nvp_load(uprm.own);
    rdcu_ser_area(uprm.ser_area_lin);
    rdcu_ser_request(uprm.req_ser_lin);
    if (uprm.own & RDCU_SW_NOSER) rdcu_ser_disable();
    refused = 0;
    rdcu_init_log_level(uprm.opts);
    rdcu_api_init(&uprm);               /* answered even where USB is refused (record 0007) */
#if RDCU_API_V09
    if (uprm.mode == RDCU_MODE_DOS && !(uprm.own & RDCU_SW_WIN)) {
        char line[64];                  /* the log only: not a line of an ordinary start */
        RdcuClUtFormat(line, sizeof(line), "dos: generic USB transfer pool: %u KB received\n",
                       (uprm.flags >> 16) * 4u);
        rdcu_log(line);
    }
#endif
    if (!rdcu_have_tsc && !rdcu_pit_ok()) refused |= REFUSE_CLOCK;
    if (uprm.pci_last == 0xFFFFFFFFUL || !(uprm.pci_mech & 1)) refused |= REFUSE_PCI;
    end = uprm.pool_phys + uprm.pool_size;
    if (end < uprm.pool_phys) refused |= REFUSE_4G;     /* the end, in 33 bits, passes 4 GB */
    if (refused) {
        rdcu_log("dos: USB not started\n");
        say("RDCUDOS: USB not started:%s%s%s\n",
            refused & REFUSE_CLOCK ? " no time stamp counter, and no PIT clock;" : "",
            refused & REFUSE_PCI ? " no PCI BIOS reporting configuration mechanism #1;" : "",
            refused & REFUSE_4G ? " the pool ends above 4 GB;" : "");
        return refused;
    }
    if (hide_plan()) return refused = REFUSE_HIDE;
    rdcu_tbo_apply(rdcu_opts2);
    /* design record 0052, sections 4 and 11: NVMe drives are served only with
       /NVME; /NOTB and /NOTBPCIE, under which no tunnel port is served, leave
       every NVMe function alone; so does mode 2, which has no DOS units */
    {
        int off = !(rdcu_opts2 & OPT2_NVME) || (rdcu_opts2 & (OPT2_NOTB | OPT2_NOTBPCIE)) || uprm.mode == RDCU_MODE_BOOT ||
                  (uprm.own & RDCU_SW_WIN);
        rdcu_nv_init(off);
        if (off) rdcu_log("dos: nvme: NVMe functions left alone (no /NVME, or /NOTB, /NOTBPCIE, /WIN or mode 2)\n");
    }
    w.budget_ticks = WORK_BUDGET_MS * rdcu_khz();
    rdcu_os_init(uprm.pool_lin, uprm.pool_phys, uprm.pool_size, uprm.pci_last);
    rdcu_stor_init(&uprm);
    if (uprm.own & RDCU_SW_WIN)
        rdcu_mspeed = (u8)uprm.mspeed;  /* /WIN starts no HID class, but the offer carries the pointer speed */
    else
        rdcu_hid_init(&uprm);
    return 0;
}

/* the timer entry's part (record 0002, sections 4.15 and 4.42): RDCU_TA_STOP and
   its kinds, answered RDCU_TR_STOPPED once the controllers are stopped or
   fenced and no hold is left to end; RDCU_TA_START, the start asked. The ask
   sets no cancel word (question 896): the flush and the holds need the
   controllers running; the fence at the bound sets them (question 897) */
static void apm_fence(void)
{
    rdcu_irq_quiet(&rdcu_irq, &k4);
    rdcu_hcc_fence();
    contain_new_masks();
    apm.mask_back = 0;
#ifdef RDCU_CAM_GLUE
    rdcu_api_cam_gone();
#endif
}

#include "rdcuback.c"

u32 rdcu_usb_back(void)
{
    return back_owed(rdcu_stor_present(), rdcu_ms());
}

/* INIT has no stop worker yet. Settle only sources already owing proof. */
static void apm_boot_masks(u32 restart)
{
    u32 i, now = rdcu_ms(), final, parked = rdcu_hcc_parked();
    if (!apm.stop_req) {
        apm.stop_req = 1;
        apm.t0 = now;
    }
    final = restart || now - apm.t0 >= APM_STOP_MS;
    for (i = 0; i < rdcu_hcc_n; i++) {
        const struct RdcuHost *h = &rdcu_hcc[i];
        if (!h->mask_owed || h->contained) continue;
        if (!parked && (final || now - h->mask_retry_last >= MASK_RETRY_MS))
            rdcu_hcc_retry_mask(i, final);
        else if (final)
            rdcu_hcc_contain_mask(i);
        if (h->contained) (void)RdcuSvcBusMasterOff(&rdcu_hcc[i]);
    }
    contain_new_masks();
}

int rdcu_usb_restarting(void)
{
    return apm.stop_req || apm.stopped || apm.starting || apm.start_req;
}

static u32 apm_call(u32 arg)
{
    u32 new_stop = arg & RDCU_TA_NEWSTOP, slow_ok = arg & RDCU_TA_SLOWOK;
    u32 hold, no_back, rs, bound;
    arg &= ~(RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK);
    if (arg == RDCU_TA_STOPWIN) {       /* rdcuback.c: noted in the call that begins the stop */
        if (new_stop) {
            back_note(rdcu_stor_present());
            rdcu_ho_forget();
            rdcu_wb_win_forget();
            apm.win = 1;
        }
        arg = RDCU_TA_STOP;
    } else if (new_stop) {
        apm.win = 0;            /* a suspend's or a restart's: the BIOS disks stay away (record 0015) */
        rdcu_wb_win_forget();
    }
    hold = arg == RDCU_TA_STOPAPM;
    no_back = arg == RDCU_TA_STOPNH;
    rs = arg == RDCU_TA_STOPRS;
    /* the connection managers (design record 0034, section 4.4; question 924): an
       APM suspend's or a resume event's stop suspends them, Windows' start, a
       restart and the loader's hand-over stop them; a stop after a suspend wins */
    if (new_stop) rdcu_hcc_handover = 0;        /* a later suspend's start restores as ever */
    if (hold || no_back) {
        if (apm.tb_how != RDCU_TB_STOP) apm.tb_how = RDCU_TB_SUSPEND;
    } else if (rs) {
        apm.tb_how = RDCU_TB_STOP;
    } else if (arg == RDCU_TA_STOP) {
        /* the hand-over's stop keeps the hot plug and the controllers it
           added (record 0034, section 4.5); its later calls keep that */
        if (new_stop) apm.ho_keep = rdcu_ho_keep_take() != 0;
        apm.tb_how = apm.ho_keep ? RDCU_TB_HANDOVER : RDCU_TB_STOP;
        rdcu_hcc_handover = apm.ho_keep;
    }
    if (no_back || hold || rs) {
        arg = RDCU_TA_STOP;
        slow_ok = apm.slow_ok = 0;
    }
    if (!booted || usb_none) {
        if (arg == RDCU_TA_STOP && rdcu_hcc_mask_pending()) {
            apm_boot_masks(rs);
            if (rdcu_hcc_mask_pending()) return 0;
        }
        if (arg == RDCU_TA_STOP) apm.stop_req = 0;
        /* a connection manager's start made in the boot loop: stopped first,
           after the NVMe controllers, one of which may be starting (design
           record 0052, section 11) */
        if (arg == RDCU_TA_STOP && usb_inited && !usb_none) {
            rdcu_nv_down(RDCU_TB_STOP);
            if (!rdcu_nv_down_done()) return 0;
            rdcu_tb_down(RDCU_TB_STOP);
            if (!rdcu_tb_down_done()) return 0;
        }
        if (arg == RDCU_TA_STOP && rdcu_mode == RDCU_MODE_BOOT) hand_write();
        return arg == RDCU_TA_STOP ? RDCU_TR_STOPPED : 0;
    }
    if (rs) {
        /* no start follows a restart (design record 0019, question 544): the
           start a resume event's stop, a refused suspend or Windows' exit
           asked is not made, and a stop asked or made with no hand-back makes it */
        apm.no_back = 0;
        apm.start_req = 0;
        apm.start_owed = 0;
    }
    /* section 4.42: a stop that is not a suspend's ends every hold, a suspend's
       stop pending included, and is not answered stopped before the worker has
       ended them and taken the disks out, also where the controllers are
       stopped already and no stop is made */
    if (arg == RDCU_TA_STOP && !hold) {
        apm.hold = 0;
        if (!apm.unhold && rdcu_stor_held()) {
            apm.unhold = 1;
            rdcu_work_wake = 1;
        }
    }
    if (arg == RDCU_TA_STOP && apm.starting) {
        /* the controllers may already run again: the stop made after the start */
        apm.start_owed = 0;
        if (!apm.stop_req) {
            apm.stop_req = 1;
            apm.hold = hold;
            apm.t0 = rdcu_ms();
            apm.slow_ok = slow_ok;
            rdcu_work_wake = 1;
            rdcu_log("dos: apm: the stop asked during the start: made once the start has ended\n");
        }
    } else if (arg == RDCU_TA_STOP) {
        if (apm.stopped && apm.start_req) {
            apm.start_req = 0;          /* a second suspend before the start was made: stay stopped */
            rdcu_log("dos: apm: a stop asked before the start was made: stopped still\n");
        }
        if ((new_stop || rs) && apm.stopped && !apm.stop_req) {
            u32 i;
            for (i = 0; i < rdcu_hcc_n; i++) {
                if (rdcu_hcc[i].state != HCC_MASK_OWED || rdcu_hcc[i].contained) continue;
                apm.stop_req = 1;
                apm.hold = hold;
                apm.t0 = rdcu_ms();
                apm.slow_ok = slow_ok;
                rdcu_work_wake = 1;
                break;
            }
        }
        if (!apm.stop_req && !apm.stopped) {
#if RDCU_API_V09
            rdcu_hcc_xfer_stop();
#endif
            rdcu_hcc_cfg_save();        /* the registers a resume may change (question 899) */
            apm.stop_req = 1;
            apm.hold = hold;
            apm.start_req = 0;
            apm.t0 = rdcu_ms();
            apm.slow_ok = slow_ok;
            rdcu_work_wake = 1;
            rdcu_log("dos: apm: the stop asked\n");
        }
    }
    if (arg == RDCU_TA_STOP) {
        /* the NVMe controllers' ordered stops, asked once, each within its
           bound (design record 0052, section 11) */
        rdcu_nv_down(apm.tb_how != 0 ? (int)apm.tb_how : RDCU_TB_STOP);
        if (rs && apm.stop_req) apm.back_owed = 1;
        if (no_back && apm.stop_req && !apm.back_owed) apm.no_back = 1;
        if (rs && apm.stopped && !apm.starting && !apm.stop_req && apm.unreturned && !rdcu_hcc_fenced &&
            !apm.back_req && !rdcu_hcc_mask_pending()) {
            apm.back_req = 1;
            apm.back_t0 = rdcu_ms();
            rdcu_work_wake = 1;
            rdcu_log("dos: apm: a restart after a stop made with no BIOS hand-back: the hand-back to be made\n");
        }
        if (apm.back_req && rdcu_ms() - apm.back_t0 >= APM_STOP_MS) {
            /* as the stop's bound: the caller goes on, and the hand-back is not
               made after it (question 352) */
            apm.back_req = 0;
            rdcu_log("dos: apm: the hand-back after the stop not made within the bound: given up\n");
        }
        if (apm.back_req) return 0;
        bound = stop_bound();
        if (apm.stop_req && !rdcu_hcc_fenced && rdcu_ms() - apm.t0 >= bound) {
            apm.fences++;
            rdcu_log("dos: apm: the stop not made in ");
            rdcu_logu(bound);
            rdcu_log(" ms: every controller fenced\n");
            /* Contain delivery at the host while core work can still be parked. */
            apm_fence();
        }
        if (((apm.stopped && !apm.starting && !apm.stop_req) || rdcu_hcc_fenced) && !apm.unhold) {
            if (rdcu_hcc_mask_pending() || apm.mask_back ||
                rdcu_hcc_irq_live() || (rdcu_hcc_fenced && apm.starting))
                return 0;
            /* the connection managers after the controllers, those behind their
               tunnels among them: each one's suspend or stop asked once its pass
               has ended and driven to its end by the timer's calls, with no bound
               of its own (design record 0034, section 4.4; question 924) */
            /* every NVMe stop's outcome first, its stack run in this call
               (design record 0052, section 11): no tunnel torn down under a
               controller still in its stop */
            if (!rdcu_nv_down_done()) return 0;
            rdcu_tb_down(apm.tb_how != 0 ? (int)apm.tb_how : RDCU_TB_STOP);
            if (!rdcu_tb_down_done()) return 0;
            apm.ms_mark = rdcu_ms();
            if (rdcu_mode == RDCU_MODE_BOOT) hand_write();    /* record 0017, section 10.5 */
            return RDCU_TR_STOPPED;
        }
        return apm.flushing && apm.slow_ok && !rdcu_hcc_fenced ? RDCU_TR_FLUSHING : 0;
    }
    /* what was pressed while Windows ran, or while suspended, is not carried
       out now (design record 0059); no pass of the worker has run since */
    if (arg == RDCU_TA_START) rdcu_tb_down(RDCU_TB_STARTING);
    if (arg != RDCU_TA_START || (!apm.stop_req && !apm.stopped)) return 0;
    /* the connection managers: resumed, or made anew with what they handed on,
       beside the controllers' start, which does not wait for them (question 925) */
    if (apm.tb_how) {
        rdcu_tb_up();
        rdcu_nv_up();                   /* design record 0052, section 11: after a suspend's stop */
        apm.tb_how = 0;
    }
    if (apm.starting && !apm.stop_req) return 0;    /* asked again while it is made: nothing more */
    /* a suspend may reset the time stamp counter: the clock goes on from the stop */
    if (rdcu_have_tsc) {
        tsc_base = rdtsc64();
        ms_base = apm.ms_mark;
    }
    if (apm.win) {              /* before the devices are found again; after the clock is set */
        rdcu_wb_win_back(rdcu_ho_kept());
        apm.win = 0;
    }
    if (w.state == W_PARKED) w.not_before = rdcu_ms();
    if (apm.starting) {                 /* after the stop asked during this start */
        apm.start_owed = 1;
        rdcu_log("dos: apm: the start asked during the start: made after the stop pending\n");
        return 0;
    }
    if (rdcu_mode == RDCU_MODE_BOOT) hand_take();       /* record 0017, section 10.5 */
    apm.start_req = 1;
    rdcu_work_wake = 1;
    return 0;
}

/* The shell finishes the BIOS boot guard before asking for the reserved
   units. No timer action may enter the DOS worker under /WIN. */
static u32 win_timer(u32 arg)
{
    if (arg == RDCU_TA_BOOT) {
        if (!refused && !booted) {
            if (boot_hide()) refused = REFUSE_HIDE;
            else {
                rdcu_hcc_found();
                say_type_exclusions();
                say_above_4g();
                rdcu_stor_reserve();
                booted = 1;
                rdcu_api_keep();
            }
        }
        send_text(arg);
        return refused ? RDCU_TR_NOUSB : RDCU_TR_BOOTED;
    }
    if (arg == RDCU_TA_API) rdcu_api_take(1);
    if (arg == RDCU_TA_SER) rdcu_ser_take(1);
    return RDCU_TR_IDLE;
}

u32 rdcu_usb_timer(u32 arg)
{
    u32 now, t, ret = 0, stop_arg = arg, nv_ran = 0;
    struct rdcu_shell *shell = (struct rdcu_shell *)uprm.shell_lin;
    if (arg == RDCU_TA_SCRATCH)
        return !refused && uprm.mode == RDCU_MODE_DOS ? rdcu_stor_scratch() : 0;
    if ((uprm.own & RDCU_SW_WIN) && arg == RDCU_TA_NVSTOP) return RDCU_TR_STOPPED;       /* /WIN starts none */
    if (uprm.own & RDCU_SW_WIN) return win_timer(arg);
#if RDCU_API_V09
    if (arg == RDCU_TA_API_STOP) {
        rdcu_xfer_stop();                 /* the native portion of the controller stop */
        return RDCU_TR_STOPPED;
    }
    if (arg == RDCU_TA_API_BOUNDED) {
        rdcu_api_take(1);
        return w.state == W_IDLE ? RDCU_TR_IDLE : RDCU_TR_API_HELD;
    }
    if (arg == RDCU_TA_API_LARGE) {
        if (w.state != W_IDLE && rdcu_api_large_refuse()) return RDCU_TR_API_HELD;
        arg = RDCU_TA_API;
    }
#endif
    /* record 0051, section 6: the link's plan and fill, answered here; nothing is run */
    if (arg == RDCU_TA_WB_PLAN) return refused ? RDCU_TR_WB_NONE : wb_plan();
    if ((arg & 0xFF) == RDCU_TA_WB_FILL) return refused ? RDCU_TR_WB_FAILED : wb_fill(arg >> 8);
    /* An owed source can reach the handler after a failed INIT or stop.
       Its IRQ entry bypasses timer and worker maintenance. */
    if ((arg & 0xFF) == RDCU_TA_IRQ)
        return !refused && rdcu_irq_call(&rdcu_irq, &k4, RDCU_IRQ_ARG_LINE(arg)) ? RDCU_TR_CLAIMED : 0;
    if (arg == RDCU_TA_NVSTOP) {
        /* INIT's rollback (design record 0052, section 13, point 3): each NVMe
           controller started stopped in order (flush, shutdown, disable,
           fence) within the stop's bound, one still starting abandoned and
           fenced directly at it, before the shut down entry tears the
           tunnels down; answered stopped once every outcome is read */
        if (refused || !usb_inited || usb_none) return RDCU_TR_STOPPED;
        rdcu_nv_rollback();
        rdcu_budget_begin();
        rdcu_nv_run();
        rdcu_log_drain(LOG_DRAIN);
        return rdcu_nv_down_done() ? RDCU_TR_STOPPED : 0;
    }
    if (arg == RDCU_TA_RSTFENCE) {
        if (!refused) apm_fence();
        rdcu_nv_fence_now();            /* design record 0052, section 9: CC.EN 0, Bus Master and Memory Space off */
        return RDCU_TR_STOPPED;
    }
    t = arg & ~(RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK);
    if (t == RDCU_TA_STOP || t == RDCU_TA_STOPNH || t == RDCU_TA_STOPAPM || t == RDCU_TA_STOPRS || t == RDCU_TA_STOPWIN)
        arg = t;
    irq_permit = 0;
    if (arg == RDCU_TA_HOOK && shell && (shell->poll_from & 0x100)) {
        irq_permit = RDCU_IRQ_REARM_SHARED;
        if ((shell->poll_from & 0xFF) != 1) irq_permit |= RDCU_IRQ_REARM_EXCLUSIVE;
    }
    /* the interface's call (record 0007, section 3.3): answered here where no
       worker runs, so that the shell's back-to-back calls end */
    if (refused || usb_none || w.state == W_DEAD) {
        if (!api_kept_once) {
            rdcu_api_keep();
            api_kept_once = 1;
        }
        if (arg == RDCU_TA_API) rdcu_api_take(1);
    } else if (arg == RDCU_TA_API) {
        rdcu_api_take(0);
    }
    if (refused) {
        if (arg == RDCU_TA_SER) rdcu_ser_take(1);
        send_text(arg);
        return RDCU_TR_NOUSB;
    }
    if (arg == RDCU_TA_BIOS) {          /* INIT: a BIOS disk's sector; the worker is not run */
        rdcu_stor_bios();
        return 0;
    }
    if (!log_buffered) {
        rdcu_log_buffered(1);
        log_buffered = 1;
    }
    rdcu_irq_expire(&rdcu_irq, &k4);
    if (arg == RDCU_TA_DOS || arg == RDCU_TA_I13) rdcu_stor_take(arg);
    if (arg == RDCU_TA_SER &&
        rdcu_ser_take(usb_none || w.state == W_DEAD || w.state == W_IRQ_PLAN))
        rdcu_work_wake = 1;
    if (arg == RDCU_TA_STOP || arg == RDCU_TA_STOPNH || arg == RDCU_TA_STOPAPM || arg == RDCU_TA_STOPRS || arg == RDCU_TA_STOPWIN ||
        arg == RDCU_TA_START) {
        /* design record 0052, section 11: the NVMe stacks run before the
           stop's result is computed, once this call, a budget of their own */
        if (usb_inited && !usb_none) {
            if (arg != RDCU_TA_START) rdcu_nv_close();
            rdcu_budget_begin();
            rdcu_nv_run();
            nv_ran = 1;
        }
        ret |= apm_call(stop_arg);
    }
    /* the stop's loop makes these calls too: its first carries both bits (rdcures.inc) */
    switch (arg & ~(RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK)) {
    case RDCU_TA_WB_QUIESCE:
        ret |= wb_qcall(arg & RDCU_TA_NEWSTOP);
        break;
    case RDCU_TA_WB_BACK:
        ret |= wb_bcall(arg & RDCU_TA_NEWSTOP);
        break;
    }
    w.call_t0 = rdcu_ticks();
    budget_t0 = w.call_t0;
#ifdef RDCU_TEST_BUILD
    if (arg == RDCU_TA_HOOK && shell && (shell->poll_from & 0xFF) == 0 &&
        usb_inited && !usb_none && w.state != W_DEAD && (rdcu_have_tsc || rdcu_pit_ok()))
        rdcu_frame_poll();
#endif
#if RDCU_API_V09
    /* before the class tick: a critical error's poll holds the serial work */
    if (!wb_undecided()) rdcu_ser_poll(arg == RDCU_TA_HOOK && shell ? &shell->poll_from : NULL);
#endif
    /* a held line unmasked by a poll from a hook or the boot loop, never
       inside a request loop, which holds it to its end (record 0004, section 5.7);
       idle hooks included, InDOS set or not: the line is served first, so it is
       not asserted when it is opened (section 18.5). The shell's bit keeps a
       request's, a critical error's and a spent allowance's polls from it.
       Whatever the millisecond: a second poll within it still serves a held line */
    if (usb_inited && !usb_none && !rdcu_hcc_fenced && (arg == RDCU_TA_BOOT || (arg == RDCU_TA_HOOK && shell &&
        (shell->poll_from & 0x100)))) rdcu_irq_unhold(&rdcu_irq, &k4);
    now = rdcu_ms();
    if (usb_inited && !usb_none && now != last_poll_ms) {
        last_poll_ms = now;
        in_poll = 1;
        poll_path();
        in_poll = 0;
        /* the class side's tick, deferred context: the worker is not running
           here, parked or idle (that repository's question 816) */
        if (!wb_undecided() && rdcu_hcc_bind != NULL && rdcu_hcc_bind->tick != NULL) rdcu_hcc_bind->tick();
    }
    /* the keyboards' lights, the typematic setting and the key events' pace
       (record 0003), each timer call */
    if (usb_inited && !usb_none && !wb_undecided()) rdcu_hid_timer();
    /* the shell takes or releases the faster poll after this call (design record 0004, section 18.4) */
    /* RDCUBOOT's block is shorter: only the DOS shell's has the field */
    if (shell && rdcu_mode == RDCU_MODE_DOS)
        shell->rtc_need = usb_inited && !usb_none ? (rdcu_hcc_any_polled() | held_lately()) : 0;
    switch (w.state) {
    case W_NEW:
        work_run();
        ret |= RDCU_TR_RAN;
        break;
    case W_IRQ_PLAN:
        if (arg != RDCU_TA_BOOT) break;
        for (t = 0; t < RDCU_IRQ_NLINE; t++)
            if ((rdcu_irq.b->wanted & (1u << t)) && !rdcu_irq.b->line[t].vec) break;
        if (t == RDCU_IRQ_NLINE) {
            work_run();
            ret |= RDCU_TR_RAN;
        }
        break;
    case W_PARKED:
#if RDCU_API_V09
        /* a serial pass parked in the worker stays parked at a critical error */
        if (arg == RDCU_TA_HOOK && shell && (shell->poll_from & RDCU_SER_POLL_HELD) &&
            rdcu_ser_serving()) break;
#endif
        /* a wake of the work (RdcuSvcWakeWork) resumes it too, and is consumed here: one raised
           during the resumed call stays for the next */
        if ((s32)(now - w.not_before) >= 0 || rdcu_os_signalled(w.ev) || rdcu_work_wake) {
            rdcu_work_wake = 0;
            work_run();
            ret |= RDCU_TR_RAN;
        } else {
            w.early++;
        }
        break;
    case W_IDLE:
        if (w.sweep_due || rdcu_work_wake || rdcu_hcc_signalled() || (s32)(rdcu_ms() - w.last_pass - PASS_MS) >= 0 ||
            (!rdcu_hcc_parked() && rdcu_irq_due(&rdcu_irq, &k4, apm.stop_req || apm.stopped ? 0 : irq_permit))) {
            work_run();
            ret |= RDCU_TR_RAN;
        }
        break;
    }
#if RDCU_API_V09
    if (!wb_undecided()) rdcu_ser_poll(NULL);
#endif
    /* the connection managers' handles (design record 0034, section 3.2): each
       called once, after the worker's part, with the worker parked or idle and
       no deferred run in progress, a budget of their own (question 921) */
    if (usb_inited && !usb_none) rdcu_tb_run();
    /* the NVMe controllers' work stacks after them, a budget of their own
       (design record 0052, section 9) */
    if (usb_inited && !usb_none && !nv_ran) rdcu_nv_run();
    if (usb_none) ret |= RDCU_TR_NOUSB;
    t = rdcu_ticks() - w.call_t0;
    calls++;
    if (t > call_max) call_max = t;
    if (t >= rdcu_khz()) call_1ms++;
    if (t >= 5 * rdcu_khz()) call_5ms++;
    if (w.state == W_IRQ_PLAN) ret |= RDCU_TR_IRQ_PLAN;
    if (booted) ret |= RDCU_TR_BOOTED;
    if (booted || usb_none) send_text(arg);
    rdcu_log_drain(LOG_DRAIN);
    return ret;
}

void rdcu_usb_info(struct rdcu_usb_info *u)
{
    u32 i;
    u->opts = uprm.opts;
    u->own = uprm.own;
    u->found = 0;
    for (i = 0; !refused && (usb_inited || ((uprm.own & RDCU_SW_WIN) && booted)) && i < rdcu_hcc_n; i++)
        if (!rdcu_hcc[i].vacant) u->found++;    /* a slot the hot plug's removal freed holds none */
    u->served = refused || !usb_inited ? 0 : rdcu_hcc_started();
    u->devices = 0;
    for (i = 0; !refused && usb_inited && i < RDCU_HCC_DEVS; i++)
        if (rdcu_hcc_devs[i].dev != RDCU_NULL) u->devices++;
}

/* rdcufl.c: the stop's bound has passed and every controller is fenced */
u32 rdcu_stop_fenced(void)
{
    return rdcu_hcc_fenced;
}

/* design record 0051, section 4.2: the controller a device is on, for the match's
   rejection of a disk on another controller than the BIOS's device path names */
u32 rdcu_dev_bdf(u32 id)
{
    if (id == 0 || id > RDCU_HCC_DEVS || rdcu_hcc_devs[id - 1].dev == RDCU_NULL ||
        rdcu_hcc_devs[id - 1].host == RDCU_NULL)
        return 0;
    return rdcu_hcc_devs[id - 1].host->bdf + 1;
}

int rdcu_hc_runs(u32 bdf)
{
    u32 i;
    /* any record at the location that runs: one the hot plug took out and
       kept, or a slot it freed, may stand before its replacement */
    for (i = 0; i < rdcu_hcc_n; i++)
        if (rdcu_hcc[i].bdf == bdf && rdcu_hcc[i].state == HCC_STARTED) return 1;
    return 0;
}

/* the unload (record 0002, sections 4.13 and 4.35): where no sequence of the
   worker is parked (it is idle between passes, or dead), the stop order of
   every controller still started, the hand-back, the states freed; where one
   is parked, its controller's entries may not be called again, so nothing is
   stopped or freed and the XMS block is kept. The block is kept too where a
   controller's memory is, where one is left off or the stop's bound fenced
   them (record 0017, section 10.5); the hand-over's block written at INIT's
   failure */
int rdcu_usb_shutdown(void)
{
    int r = 0;
    u32 i, unbacked = 0;
    rdcu_log_buffered(0);
    if (refused || (uprm.own & RDCU_SW_WIN)) return 0;
    /* the first start may be parked too, before usb_inited is set */
    if (w.state == W_PARKED || w.state == W_RUNNING) {
        rdcu_log("dos: shut down: the worker is inside a pass: nothing stopped, the block kept\n");
        r = USB_ERR_DMAKEPT;
    } else if (usb_inited) {
#ifdef RDCU_DOS_AUDIO
        if (w.state == W_IDLE) {
            audio_stop = 1;
            work_run();
        }
#endif
        rdcu_irq_quiet(&rdcu_irq, &k4);
        rdcu_hcc_unload();
        rdcu_irq_letgo(&rdcu_irq, &k4);
        rdcu_irq_stopped(&rdcu_irq, &k4, !rdcu_hcc_kept() && !rdcu_hcc_fenced);
        contain_new_masks();
        report_owed_masks();
        if (!rdcu_hcc_fenced) unbacked = rdcu_hcc_bios_all();  /* not after a fence (question 352) */
        rdcu_hcc_destroy_all();
        if (rdcu_hcc_kept()) r = USB_ERR_DMAKEPT;
    }
#if RDCU_API_V09
    if (rdcu_xfer_emb_pinned) r = USB_ERR_DMAKEPT;
#endif
    /* a handle of rdc-usb-core's rdcutbt.h kept its block (rdcutpl.c; design record
       0034, section 3.1): the XMS block is kept, as for a controller's */
    if (rdcu_tpl_kept) r = USB_ERR_DMAKEPT;
    /* a connection manager not torn down: its bus mastering cleared and the XMS
       block kept, as for a controller whose halt was not proven (design record
       0034, section 11.3; question 927) */
    /* an NVMe controller's pages kept: the XMS block kept with them, locked,
       through INIT's rollback and the unload (design record 0052, section 11);
       before the connection managers' teardown, so that no tunnel is torn
       down under a controller not yet fenced */
    if (rdcu_nv_shutdown()) {
        /* by the log itself: rdcunvd.c's lines need its ring, off by now */
        rdcu_log("dos: nvme: at the unload: a controller's pages kept, the XMS block kept\n");
        r = USB_ERR_DMAKEPT;
    }
    if (rdcu_tb_shutdown()) r = USB_ERR_DMAKEPT;
    if (usb_inited) {
        if (rdcu_hcc_fenced) r = USB_ERR_DMAKEPT;
        for (i = 0; i < rdcu_hcc_n; i++)
            if (rdcu_hcc[i].off) r = USB_ERR_DMAKEPT;
    }
    /* design record 0051, section 4.1 (5): the hold on the boot disk is removed only on
       the proof that every controller was halted, released and handed back; a hand-back
       not made is no proof, though the block is freed as before */
    if (r == 0 && unbacked != 0) r = USB_ERR_UNBACKED;
    if (rdcu_mode != RDCU_MODE_BOOT) hand_write();      /* record 0017, section 10.5: INIT's failure */
    if (usb_inited) log_figures("at shut down");
    return r;
}
