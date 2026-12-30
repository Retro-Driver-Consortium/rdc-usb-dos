/* Enhanced-mode policy over the pinned VxD pump (record 0010, 19.6.2). */
#include "rdcuvexe.h"
#include "rdcvcpu.h"
#ifdef RDCU_POLL_CLASSES
#include "rdcuclcb.h"
#include "rdcuvsvc.h"
#include "rdcuvdsk.h"
#ifdef RDCU_TEST_HOLD
#include "rdcvtime.h"
#include "rdcuvprb.h"
#endif
#endif

/* Record 0010, section 22: only logged, once. */
#define RDCU_LATE_MS 1000
#define WAIT_PIECE_MS 10
#define TIMER_PERIOD_MS 56      /* 54.93, and one for a count begun late */
#define PUMP_DEADLINE 0
#define WORK_STACK_DWORDS 4096
#define MAX_INTERVAL 0x7FFFFFFFUL
#define INTERRUPTS_ENABLED 0x200UL

typedef struct {
    RDCU_CTL *ctl;
    RDCU_U32 (*work)(RDCU_CTL *, RDCU_U32 *);
    void (*deferred)(RDCU_CTL *);
    u32 work_period, defer_period;
    u32 work_due, poll_due, deadline;
    u32 cancel, cancel_at_entry;
    RDCU_U32 result, not_before;
    int has_deadline, kicked, wake, power_gate, settled;
} RDCU_VXD_WORK;

#ifdef RDCU_TEST_TRANSFER
/* What rdcuvfig.h puts in place of the helpers' calls, so ahead of it. */
typedef struct {
    u32 count, unit, ms;        /* unit: counts a millisecond, 0 with nothing begun */
} SPAN;

static SPAN if_off, slice;
static u32 longest_if_off, longest_slice, longest_timer;

static u32 fine_count(u32 *unit)
{
    u32 t[2];

    if ((*unit = rdcv_tsc_per_ms()) == 0) {
        *unit = rdcv_fine_per_ms();
        return rdcv_fine();
    }
    cpu_tsc(t);
    return t[0];
}

static void span_begin(SPAN *span)
{
    span->count = fine_count(&span->unit);
}

/* Keeps the longest, in microseconds. None where the clock went back, or where the
 * counter's rate was first taken inside. */
static void span_end(SPAN *span, u32 *longest)
{
    u32 unit, began = span->unit, us;

    if (!began)
        return;
    us = fine_count(&unit) - span->count;
    span->unit = 0;
    if (unit != began || (!rdcv_tsc_per_ms() && us > MAX_INTERVAL))
        return;
    if (us <= 4000000UL)
        us = us * 1000 / unit;
    else
        us = unit >= 10000 ? us / (unit / 1000) : us / unit * 1000;
    if (us > *longest)
        *longest = us;
}

u32 rdcu_if_save(void)
{
    u32 flags = cpu_save_cli();

    if (flags & INTERRUPTS_ENABLED)
        span_begin(&if_off);
    return flags;
}

void rdcu_if_restore(u32 flags)
{
    if (flags & INTERRUPTS_ENABLED)
        span_end(&if_off, &longest_if_off);
    cpu_restore(flags);
}

u32 rdcu_if_lock(void)
{
    u32 flags = rdcv_lock();

    if (flags & INTERRUPTS_ENABLED)
        span_begin(&if_off);
    return flags;
}

void rdcu_if_unlock(u32 flags)
{
    if (flags & INTERRUPTS_ENABLED)
        span_end(&if_off, &longest_if_off);
    rdcv_unlock(flags);
}

void rdcu_if_enter(void) { span_begin(&if_off); }
void rdcu_if_leave(void) { span_end(&if_off, &longest_if_off); }

/* The PC's timer counts down from its period, so that is at least the largest count seen.
 * It can be much more: a pass may always come late in it. 0 stands for 65,536. */
static void timer_look(void)
{
    u32 flags = cpu_save_cli(), count;

    outb(0x43, 0);              /* latch counter 0 */
    count = inb(0x40);
    count |= (u32)inb(0x40) << 8;
    cpu_restore(flags);
    if (!count)
        count = 0x10000UL;
    if (count > longest_timer)
        longest_timer = count;
}

/* Where a pump pass comes to this unit; the first time in the pass counts. */
static void slice_begin(void)
{
    if (slice.unit)
        return;
    timer_look();
    slice.ms = rdcv_ms();
    span_begin(&slice);
}

static void slice_end(void)
{
    u32 ms = rdcv_ms() - slice.ms;

    if (!slice.unit)
        return;
    if (ms < 1000) {
        span_end(&slice, &longest_slice);
        return;
    }
    slice.unit = 0;             /* the counter's low half may have come round */
    ms = ms > MAX_INTERVAL / 1000 ? MAX_INTERVAL : ms * 1000;
    if (ms > longest_slice)
        longest_slice = ms;
}

static int resumed(int signalled)
{
    slice_begin();
    return signalled;
}
#include "rdcuvfig.h"
#else
#define slice_begin()
#define slice_end()
#define resumed(signalled) (signalled)
#endif

static RDCU_VXD_WORK work_slots[RDCU_VXD_CONTROLLERS];
static RDCV_EVENT worker_wake;
static u32 worker_stack[WORK_STACK_DWORDS];
static unsigned next_slot;
static RDCU_VXD_WORK *current;
static int deferred_running;
static int worker_parked;
static u32 worker_due;
static u32 last_pass;
static int passed, late_logged;

static RDCU_VXD_WORK *slot_at(unsigned slot)
{
    return slot < RDCU_VXD_CONTROLLERS ? &work_slots[slot] : NULL;
}

static int due(u32 now, u32 deadline)
{
    return (s32)(now - deadline) >= 0;
}

static u32 interval(u32 ms)
{
    return ms > MAX_INTERVAL ? MAX_INTERVAL : ms;
}

static int earlier(u32 a, u32 b)
{
    return (s32)(a - b) < 0;
}

/* A core's deadline is a RdcuSvcClockMs value, which on Windows 3.0 is not the pump's
   clock. Never early where the two are one. */
static u32 on_pump_clock(u32 deadline)
{
    u32 left = deadline - RdcuSvcClockMs();

    return rdcv_ms() + left;
}

/* The pump's clock may catch up a missed timer period on Windows 3.0 while the core's goes
   on as it was: a deadline the core gave is not passed until its own clock says so. */
static int runnable(RDCU_VXD_WORK *job, u32 now)
{
    if (!job->ctl || job->settled || (!job->wake && !due(now, job->work_due)))
        return 0;
    if (job->wake || job->result == RDCU_WORK_IDLE || due(RdcuSvcClockMs(), job->not_before))
        return 1;
    job->work_due = on_pump_clock(job->not_before);
    return 0;
}

static void wake_worker(void)
{
    rdcv_event_set(&worker_wake);
    rdcv_kick();
}

int rdcu_exec_attach(unsigned slot, RDCU_CTL *ctl, const RDCU_STARTED *started,
                     RDCU_U32 (*work)(RDCU_CTL *, RDCU_U32 *),
                     void (*deferred)(RDCU_CTL *))
{
    RDCU_VXD_WORK *job;
    if (slot >= RDCU_VXD_CONTROLLERS || !ctl || !started || !work || !deferred ||
        started->WorkStackBytes > (WORK_STACK_DWORDS - 16) * sizeof(u32))
        return 0;
    job = &work_slots[slot];
    if (job->ctl)
        return 0;
    job->work = work;
    job->deferred = deferred;
    job->work_period = interval(started->WorkPeriodMs);
    job->defer_period = interval(started->DeferredPeriodMs);
    job->work_due = job->poll_due = rdcv_ms();
    job->ctl = ctl;
    return 1;
}

void rdcu_exec_wake(unsigned slot)
{
    RDCU_VXD_WORK *job = slot_at(slot);
    u32 flags;
    if (!job)
        return;
    flags = rdcv_lock();
    job->wake = 1;
    wake_worker();
    rdcv_unlock(flags);
}

static int hurry;

void rdcu_exec_hurry(int on)
{
    unsigned i;
    u32 flags = rdcv_lock();

    hurry = on;
    if (on)
        for (i = 0; i < RDCU_VXD_CONTROLLERS; ++i)
            work_slots[i].poll_due = rdcv_ms();
    rdcv_unlock(flags);
}

void rdcu_exec_kick(unsigned slot)
{
    RDCU_VXD_WORK *job = slot_at(slot);
    u32 flags;
    if (!job)
        return;
    flags = rdcv_lock();
    job->kicked = 1;
    rdcv_kick();
    rdcv_unlock(flags);
}

void rdcu_exec_defer(unsigned slot, u32 ms)
{
    RDCU_VXD_WORK *job = slot_at(slot);
    u32 flags, at;
    if (!job)
        return;
    flags = rdcv_lock();
    at = rdcv_ms() + interval(ms);
    if (!job->has_deadline || earlier(at, job->deadline)) {
        job->deadline = at;
        job->has_deadline = 1;
        rdcv_kick();
    }
    rdcv_unlock(flags);
}

void rdcu_exec_cancel(unsigned slot, u32 reason)
{
    RDCU_VXD_WORK *job = slot_at(slot);
    u32 flags;
    if (!job)
        return;
    flags = rdcv_lock();
    if (reason > job->cancel)
        job->cancel = reason;
    rdcu_exec_wake(slot);
    rdcv_unlock(flags);
}

int rdcu_exec_can_power(unsigned slot)
{
    const RDCU_VXD_WORK *job = slot_at(slot);
    return job && !job->power_gate;
}

#ifdef RDCU_POLL_CLASSES
/* Called by the sole work stack under STOP. Keep deferred timers until
 * Close returns, then forget the executor's reference to the controller. */
void rdcu_exec_end_poll(unsigned slot)
{
    work_slots[slot].deferred = RdcuCtlDeferred;
}

int rdcu_exec_detach(unsigned slot)
{
    u32 flags = rdcv_lock();
    int detached = !deferred_running;

    if (detached)
        work_slots[slot].ctl = NULL;
    rdcv_unlock(flags);
    return detached;
}
#endif

static void run_deferred(RDCU_VXD_WORK *job)
{
    u32 flags = rdcv_lock(), now = rdcv_ms();
    RDCU_CTL *ctl = job->ctl;
    void (*deliver)(RDCU_CTL *) = job->deferred;

    if (!ctl || deferred_running ||
#ifdef RDCU_POLL_CLASSES
        rdcu_stop_terminal() ||
#endif
        (!job->kicked && !due(now, job->poll_due) &&
         (!job->has_deadline || !due(now, job->deadline)))) {
        rdcv_unlock(flags);
        return;
    }
    deferred_running = 1;
    job->kicked = 0;
    if (job->has_deadline && due(now, job->deadline))
        job->has_deadline = 0;
    job->poll_due = now + (hurry ? 1 : job->defer_period ? job->defer_period : RDCU_VXD_HEARTBEAT);
    rdcv_unlock(flags);
    deliver(ctl);
    flags = rdcv_lock();
    deferred_running = 0;
    rdcv_unlock(flags);
}

static void deferred(void)
{
    unsigned i;

    slice_begin();
    for (i = 0; i < RDCU_VXD_CONTROLLERS; ++i)
        run_deferred(&work_slots[i]);
#ifdef RDCU_POLL_CLASSES
    /* A class driver may still be leaving its device during the stop. */
    if (!rdcu_stop_terminal())
        RdcuClCbTick();
    if (!rdcu_stop_pending())
        rdcu_vinput_class_tick();
#endif
}

static void deadline_run(u32 slot)
{
    (void)slot;
    deferred();
}

#ifdef RDCU_TEST_TRANSFER
static u32 first_pass, pump_passes, longest_gap;
/* The gaps between passes by size, told every GAP_PERIOD_MS and started again. */
#define GAP_PERIOD_MS 5000UL
#define GAP_BUCKETS 9
static const u16 gap_edge[GAP_BUCKETS - 1] = { 6, 11, 16, 21, 31, 41, 61, 101 };
static u32 gap_count[GAP_BUCKETS], gap_most, gap_since;

static void figure(const char *name, u32 value)
{
    char text[12];
    unsigned i;

    for (i = 0; i < 8; ++i)
        text[1 + i] = "0123456789ABCDEF"[value >> (28 - 4 * i) & 15];
    text[0] = ' ';
    text[9] = 0;
    rdcv_log(name);
    rdcv_log(text);
}

/* GAP_BUCKETS counts, of gaps under 6, 11, 16, 21, 31, 41, 61, 101 ms and longer. */
static void gap_note(u32 now, u32 gap)
{
    unsigned i;

    for (i = 0; i < GAP_BUCKETS - 1 && gap >= gap_edge[i]; ++i)
        ;
    ++gap_count[i];
    if (gap > gap_most)
        gap_most = gap;
    if (now - gap_since < GAP_PERIOD_MS)
        return;
    figure("USB gaps at", now);
    figure(" most", gap_most);
    for (i = 0; i < GAP_BUCKETS; ++i) {
        figure(" n", gap_count[i]);
        gap_count[i] = 0;
    }
    rdcv_log("\n");
    gap_most = 0;
    gap_since = now;
}

#ifdef RDCU_TEST_HOLD
void rdcu_hold_figure(const char *name, u32 value)
{
    figure(name, value);
    rdcv_log("\n");
}
#endif

/* For a guest reading (record 0010, section 22.7): the clock taken, the counter's ticks a
   millisecond (0: none), and how often the pump came. Then the timer's longest period
   seen, in its counts of 1/1,193,182 s, the longest pump pass, and the longest section
   with interrupts off (rdcuvfig.h), both in microseconds. */
void rdcu_exec_figures(void)
{
    figure("USB clock", rdcv_clock_kind());
    figure(" counter", rdcv_tsc_per_ms());
    figure(" passes", pump_passes);
    figure(" in ms", last_pass - first_pass);
    figure(" longest gap", longest_gap);
    rdcv_log("\n");
    figure("USB times: timer counts", longest_timer);
    figure(" pass us", longest_slice);
    figure(" interrupts off us", longest_if_off);
    rdcv_log("\n");
}
#endif

static void after_event(void)
{
    u32 now, at, flags;
    unsigned i;

    slice_end();
#ifdef RDCU_POLL_CLASSES
    rdcu_stop_poll();
    if (rdcu_stop_terminal())
        return;
#endif
    now = rdcv_ms();
    if (passed && now - last_pass > RDCU_LATE_MS && !late_logged) {
        late_logged = 1;
        rdcv_log("USB was served late, going on\n");
    }
#ifdef RDCU_TEST_TRANSFER
    if (!passed)
        first_pass = gap_since = now;
    else {
        if (now - last_pass > longest_gap)
            longest_gap = now - last_pass;
        gap_note(now, now - last_pass);
    }
    ++pump_passes;
#endif
    passed = 1;
    last_pass = now;
#ifdef RDCU_TEST_HOLD
    rdcu_probe_pump();
    /* About 5 s of passes after the start, once. */
    if (pump_passes == 500) {
        unsigned n;

        if (rdcu_test_hold == 2 || rdcu_test_hold == 8) {
            rdcv_log(rdcu_test_hold == 2 ? "RDCU TEST HOLD 2\n" : "RDCU TEST HOLD 8\n");
            rdcu_stop_request(RDCU_E_FAILED);
        }
        if (rdcu_test_hold == 3) {
            rdcv_log("RDCU TEST HOLD 3\n");
            for (n = 0; n < 1500; ++n)
                rdcv_udelay(1000);
        }
    }
#endif
    at = now + RDCU_VXD_HEARTBEAT;
    flags = rdcv_lock();
    if (worker_parked && earlier(worker_due, at))
        at = worker_due;
    for (i = 0; i < RDCU_VXD_CONTROLLERS; ++i) {
        RDCU_VXD_WORK *job = &work_slots[i];
        if (!job->ctl)
            continue;
        if (job->kicked)
            at = now;
        else if (earlier(job->poll_due, at))
            at = job->poll_due;
        if (job->has_deadline && earlier(job->deadline, at))
            at = job->deadline;
    }
    if (earlier(at, now + RDCU_VXD_HEARTBEAT))
        rdcv_defer_at(PUMP_DEADLINE, due(now, at) ? now : at);
    rdcv_unlock(flags);
}

static int work_once(u32 now)
{
    u32 flags = rdcv_lock(), began;
    unsigned i;
    RDCU_VXD_WORK *job;
    for (i = 0; i < RDCU_VXD_CONTROLLERS; ++i) {
        job = &work_slots[next_slot];
        next_slot = (next_slot + 1) % RDCU_VXD_CONTROLLERS;
        if (runnable(job, now))
            break;
    }
    if (i == RDCU_VXD_CONTROLLERS
#ifdef RDCU_POLL_CLASSES
        || rdcu_stop_pending()
#endif
    ) {
        rdcv_unlock(flags);
        return 0;
    }
    /* Consume the old wake before calling out. A wake within the call is
     * then still pending when this pass hands back its result.
     */
    job->wake = 0;
    job->power_gate = 1;
    job->cancel_at_entry = job->cancel;
    began = job->not_before = RdcuSvcClockMs();
    current = job;
    rdcv_unlock(flags);
    job->result = job->work(job->ctl, &job->not_before);
    flags = rdcv_lock();
    current = NULL;
    job->power_gate = job->result == RDCU_WORK_PARKED;
    if (job->result == RDCU_WORK_IDLE) {
        job->settled = job->cancel_at_entry && job->cancel_at_entry == job->cancel;
        if (job->cancel && !job->settled)
            job->wake = 1;
        job->work_due = rdcv_ms() + (job->work_period ? job->work_period : RDCU_VXD_HEARTBEAT);
    } else {
        /* Without the time stamp counter the core's clock is the pump's, and a period
         * caught up since the core read it would bring the deadline early. */
        if ((s32)(job->not_before - began) > 0)
            job->not_before += rdcu_clock_span(1) - 1;
        job->work_due = on_pump_clock(job->not_before);
    }
    rdcv_unlock(flags);
    return 1;
}

static void park_worker(u32 deadline)
{
    worker_due = deadline;
    worker_parked = 1;
    rdcv_park(deadline, &worker_wake);
    slice_begin();
    worker_parked = 0;
}

static void work_body(void)
{
    slice_begin();
    for (;;) {
        u32 flags, now, at;
        unsigned i;
#ifdef RDCU_POLL_CLASSES
        if (rdcu_stop_pending()) {
            rdcv_pass_begin();
            rdcu_stop_work();
            rdcv_yield();
            slice_begin();
            continue;
        }
#endif
        rdcv_pass_begin();
#ifdef RDCU_POLL_CLASSES
        rdcu_run_starts();
        rdcu_stop_watch();
#endif
        /* One pass over the controller slots per turn even if the clock
         * stands. The shared pump also limits the elapsed work budget.
         */
        for (i = 0; i < RDCU_VXD_CONTROLLERS && !rdcv_budget_spent(); ++i)
            if (!work_once(rdcv_ms()))
                break;
#ifdef RDCU_POLL_CLASSES
        if (!rdcu_stop_pending() && !rdcv_budget_spent())
            RdcuClCbService();
        if (!rdcu_stop_pending())
            rdcu_vdisk_service();
#endif
        rdcv_pass_end();

        flags = rdcv_lock();
        now = rdcv_ms();
        at = now + RDCU_VXD_HEARTBEAT;
        rdcv_event_reset(&worker_wake);
        for (i = 0; i < RDCU_VXD_CONTROLLERS; ++i) {
            RDCU_VXD_WORK *job = &work_slots[i];
            if (!job->ctl || job->settled)
                continue;
            if (runnable(job, now))
                at = now;
            else if (earlier(job->work_due, at))
                at = job->work_due;
        }
#ifdef RDCU_POLL_CLASSES
        if (rdcu_vdisk_pending())
            at = now;
#endif
        rdcv_unlock(flags);
        /* The publication and wake snapshot precede dropping exclusion. A
         * wake arriving before the switch leaves the park event signalled.
         */
        park_worker(at);
    }
}

#if RDCU_VMM_TARGET == 0x0300
/* The helpers take two of Get_System_Time's counts off each wait. A pump may come a
   whole timer period late, and with the time stamp counter that time counts too. */
#define PIECE_SLACK 3

static u32 piece_worth(u32 piece, u32 began)
{
    u32 took = RdcuSvcClockMs() - began;

    return rdcv_tsc_per_ms() && took > piece + 1 ? took - 1 : piece;
}
#else
#define PIECE_SLACK 1
#define piece_worth(piece, began) (piece)
#endif

u32 rdcu_clock_span(u32 ms)
{
    return !ms || rdcv_tsc_per_ms() ? ms : ms > ~0UL - TIMER_PERIOD_MS ? ~0UL : ms + TIMER_PERIOD_MS;
}

/* Work stack, interrupts on, no lock. The cancel word is looked at between
 * pieces, and the pieces add up to no less than the time asked. Without the time
 * stamp counter a period caught up ends one piece early, so there is one more. */
u32 rdcu_exec_wait(RDCV_EVENT *event, int consume, u32 ms, const volatile u32 *cancel)
{
    u32 piece, flags, began;

    if (!rdcv_on_work_stack() || !(cpu_flags() & INTERRUPTS_ENABLED))
        return RDCU_WAIT_CANCELLED;
    if (ms && !rdcv_tsc_per_ms())
        ms = ms > ~0UL - WAIT_PIECE_MS ? ~0UL : ms + WAIT_PIECE_MS;
    for (;;) {
        piece = ms < WAIT_PIECE_MS ? ms : WAIT_PIECE_MS;
        if (cancel && *cancel)
            return RDCU_WAIT_CANCELLED;
        /* A pump must come for the park to end. */
        began = RdcuSvcClockMs();
        rdcv_defer_at(PUMP_DEADLINE, rdcv_ms() + piece + PIECE_SLACK);
        if (resumed(rdcv_wait(event, piece))) {
            /* Cancelled wins, and the signal stays for the next wait. */
            if (cancel && *cancel)
                return RDCU_WAIT_CANCELLED;
            flags = rdcv_lock();
            if (consume)
                rdcv_event_reset(event);
            rdcv_unlock(flags);
            return RDCU_WAIT_SIGNALLED;
        }
        piece = piece_worth(piece, began);
        ms -= piece < ms ? piece : ms;
        if (!ms)
            return cancel && *cancel ? RDCU_WAIT_CANCELLED : RDCU_WAIT_TIMED_OUT;
    }
}

#ifdef RDCU_TEST_TRANSFER
void rdcv_log(const char *line)
{
    while (*line)
        outb(0xE9, (u8)*line++);
}
#else
void rdcv_log(const char *line)
{
    (void)line;
}
#endif

/* The helpers' messages, without their figures. */
static void host_log(u32 level, const char *format, ...)
{
    if (level == RDCV_LOG_ERR)
        rdcv_log(format);
}

static RDCV_HOST host = {
    work_body, deferred, deferred, after_event, deadline_run,
    NULL, host_log, worker_stack, WORK_STACK_DWORDS,
    RDCU_VXD_HEARTBEAT, RDCU_VXD_HEARTBEAT, RDCU_VXD_SLICE,
    0, { 1 }, 0xFFFFFUL, RDCV_CLOCK_AUTO, 0, 1
};

void rdcu_exec_init(void)
{
#ifdef RDCU_POLL_CLASSES
    rdcv_init(&host);
#else
    rdcv_exec_init(&host);
#endif
}

#ifdef RDCU_POLL_CLASSES
/* Read by the heap's setup only; the pages are handed out by rdcuvpol.c. */
void rdcu_exec_dma_range(u32 linear, u32 phys, u32 bytes)
{
    host.dma_lin = linear;
    host.dma_phys = phys;
    host.dma_bytes = bytes;
}
#endif
