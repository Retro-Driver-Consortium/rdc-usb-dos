/* INT 17h dispatch model (design record 0016, step 7c). */
#include <stdio.h>
#include <string.h>
#include "rdcucomd.h"
#include "rdcucomq.c"
#include "rdcucomu.c"
#define RDCU_COMD_TEST_QUEUE_SPAN
#include "rdcucomd.c"

#define LPT 0x80
#define READY 0x90
#define BUSY 0x10
#define PTO 0x0200
#define IOE 0x0400
#define DNS 0x0800
#define OOP 0x1000
#define TXFULL 0x0100

static struct rdcu_comd driver;
static struct rdcu_comd_host host;
static struct rdcu_cq_dcb dcb;
static struct rdcu_comd_queues queues;
static char rx[3][8], tx[3][8];
static unsigned failures, checks;
static unsigned locked, seam_calls, calls, scripted, used, io, in_timer, reenter;
static unsigned irq_enabled, lifecycle, writes[3], notices, notice_cause;
static unsigned post_ok, handoff_at, irq_off_clock_reads;
static unsigned wake, wake_posts, wake_stops, wake_entries, replace_queue;
static unsigned tick_midnight, queue_during_turn, stay_busy;
static struct rdcu_comd_clock bios_clock;
static unsigned retire_on_unlock, retire_at, discard_retired_write;
static unsigned long wall, phase, irq_ms, call_ms, admitted_at, last_admission;
static struct reply {
    unsigned fn, byte, dx;
    int status;
    unsigned long duration;
} replies[300];

#define CHECK(x) do { checks++; if (!(x)) { failures++; \
    printf("complmodel: FAIL %s (%u)\n", #x, (unsigned)__LINE__); } } while (0)

static unsigned enter(void *ctx)
{
    (void)ctx;
    CHECK(!locked);
    locked = 1;
    return irq_enabled;
}

static void leave(void *ctx, unsigned flags)
{
    (void)ctx;
    CHECK(locked && flags == irq_enabled);
    locked = 0;
    if (flags)
        wall += irq_ms;
    if (flags && retire_on_unlock && used == retire_at &&
        driver.lpt[0].printer_busy) {
        retire_on_unlock = 0;
        CHECK(rdcu_comd_suspend(&driver));
        CHECK(rdcu_comd_reactivate(&driver));
    }
    if (flags && handoff_at && used == handoff_at &&
        (driver.lpt[0].closing || driver.task_running) && driver.lpt[0].printer_busy) {
        handoff_at = 0;
        wall += 130;
    }
}

static unsigned long clock_ms(void *ctx)
{
    static unsigned long held;
    static unsigned reads;

    (void)ctx;
    CHECK(locked);
    /* A case may hold the clock. A faulty wait must still end. */
    if (wall != held)
        reads = 0;
    held = wall;
    if (++reads > 5000)
        wall++;
    if (!irq_enabled) {
        irq_off_clock_reads++;
        wall += 20; /* Bound a faulty IF-clear close even if it polls the clock. */
    }
    if (tick_midnight)
        return rdcu_comd_clock_update(&bios_clock,
            (COMD_BIOS_DAY_TICKS - 1 + wall / 55) % COMD_BIOS_DAY_TICKS);
    return ((wall + phase) / 55) * 55;
}

static unsigned char inb(void *ctx, unsigned port)
{
    (void)ctx;
    (void)port;
    io++;
    return 0;
}

static int usb_id(void *ctx, unsigned id)
{
    (void)ctx;
    return id == 1;
}

static void expect(unsigned fn, unsigned byte, unsigned dx, int status)
{
    replies[scripted].fn = fn;
    replies[scripted].byte = byte;
    replies[scripted].dx = dx;
    replies[scripted].duration = 0;
    replies[scripted++].status = status;
}

static void write_deferred(unsigned id, const char *bytes, unsigned count);

static int printer(void *ctx, unsigned fn, unsigned byte, unsigned dx,
                   const unsigned long *deadline)
{
    const struct reply *r;
    int admitted;

    CHECK(!locked && !in_timer);
    CHECK(irq_enabled);
    seam_calls++;
    admitted = rdcu_comd_printer_admit(&driver, enter(ctx), dx, deadline);
    /* Model STI/INT as a single handoff, without another IRQ window. */
    locked = 0;
    if (!admitted)
        return RDCU_COMD_BIOS_SKIPPED;
    calls++;
    last_admission = wall;
    wall += call_ms;
    if (fn == 0 && dx < 3)
        writes[dx]++;
    if (lifecycle && fn == (lifecycle >= 4 ? 0u : 2u)) {
        unsigned action = lifecycle;

        lifecycle = 0;
        if (action == 2 || action == 5)
            rdcu_comd_shutdown(&driver, 0);
        else
            CHECK(rdcu_comd_suspend(&driver));
        CHECK(rdcu_comd_reactivate(&driver));
    }
    if (queue_during_turn && fn == 2 && dx == 0) {
        queue_during_turn = 0;
        write_deferred(LPT + 1, "Y", 1);
    }
    if (replace_queue && fn == 0 && dx == 0) {
        replace_queue = 0;
        queues.rx = rx[1];
        queues.tx = tx[1];
        queues.rxsize = queues.txsize = sizeof(rx[1]);
        CHECK(rdcu_comd_setque(&driver, LPT + 1, &queues) == 0);
        CHECK(rdcu_comd_sndcom(&driver, LPT + 1, 'N') == 0);
    }
    if (reenter) {
        reenter = 0;
        CHECK(rdcu_comd_cflush(&driver, LPT, 0) == (int)RDCU_COMD_INVALID);
        CHECK(rdcu_comd_trmcom(&driver, LPT) == (int)RDCU_COMD_INVALID);
    }
    /* A close retry after a skipped write can poll again. The script
       offers a valid write to the old backend and busy on a retry. */
    if (discard_retired_write && used < scripted && fn == 2 && replies[used].fn == 0)
        scripted = used;
    if (stay_busy && (stay_busy == 1 || !dx)) {
        CHECK(fn == 2);
        return BUSY;
    }
    if (used == scripted) {
        CHECK(fn == 2 && dx == 0);
        return BUSY;
    }
    r = &replies[used++];
    wall += r->duration;
    CHECK(fn == r->fn && byte == r->byte && dx == r->dx);
    return r->status;
}

static void detach(void *ctx)
{
    (void)ctx;
}

static int notify(void *ctx, unsigned id, unsigned window, unsigned cause)
{
    (void)ctx;
    CHECK(!locked && irq_enabled && id == LPT && window == 7);
    notices++;
    notice_cause = cause;
    return post_ok != 0;
}

static void setup(unsigned mode)
{
    memset(&host, 0, sizeof(host));
    memset(&dcb, 0, sizeof(dcb));
    host.enter = enter;
    host.leave = leave;
    host.now = clock_ms;
    host.notify = notify;
    host.detach_uarts = detach;
    host.io.inb = inb;
    host.usb_id = usb_id;
    host.mode = mode;
    host.win31 = 1;
    host.printer_bios = printer;
    dcb.CtsTimeout = 0xffff;
    locked = seam_calls = calls = scripted = used = io = in_timer = reenter = 0;
    memset(writes, 0, sizeof(writes));
    handoff_at = irq_off_clock_reads = 0;
    retire_on_unlock = retire_at = discard_retired_write = 0;
    replace_queue = 0;
    lifecycle = notices = notice_cause = post_ok = 0;
    wall = phase = call_ms = admitted_at = last_admission = 0;
    irq_ms = 1;
    irq_enabled = 0x200;
    rdcu_comd_init(&driver, &host);
}

static void turn(void)
{
    unsigned before = calls;

    in_timer = 1;
    rdcu_comd_tick(&driver);
    in_timer = 0;
    CHECK(calls == before);
    (void)rdcu_comd_printer_turn(&driver, 7, 0);
}

static int open_port(unsigned index, int status)
{
    unsigned id = LPT + index;
    int result;

    queues.rx = rx[index];
    queues.tx = tx[index];
    queues.rxsize = queues.txsize = sizeof(rx[0]);
    CHECK(rdcu_comd_setque(&driver, id, &queues) == 0);
    expect(2, 0, index, status);
    result = rdcu_comd_inicom(&driver, id, &dcb);
    CHECK(result == 0);
    return result == 0;
}

/* WriteComm to a printer that stays busy: it polls, waits a tick, polls once
   more and leaves the bytes to the task. The clock and the counts are put
   back, so that a case starts at its write. */
static void write_deferred(unsigned id, const char *bytes, unsigned count)
{
    unsigned long at = wall;
    unsigned ms = irq_ms, seams = seam_calls, admitted = calls;

    irq_ms = 1;
    stay_busy = 1;
    CHECK(rdcu_comd_write(&driver, id, bytes, count) == count);
    CHECK(wall - at < 200 && calls - admitted <= 2);
    stay_busy = 0;
    irq_ms = ms;
    wall = at;
    seam_calls = seams;
    calls = admitted;
}

/* The same for a byte through SNDCOM; the next one starts a run. */
static void send_deferred(unsigned id, unsigned char byte)
{
    unsigned long at = wall;
    unsigned ms = irq_ms, seams = seam_calls, admitted = calls;

    irq_ms = 1;
    stay_busy = 1;
    CHECK(rdcu_comd_sndcom(&driver, id, byte) == 0);
    CHECK(calls - admitted <= 2);
    stay_busy = 0;
    irq_ms = ms;
    wall = at;
    seam_calls = seams;
    calls = admitted;
    driver.lpt[id - LPT].printer_end = wall - 110;
}

static unsigned status(unsigned id, unsigned queued)
{
    struct rdcu_cq_comstat stats = {0xff, 0xffff, 0xffff};
    unsigned errors = rdcu_comd_stacom(&driver, id, &stats);

    /* $STACOM (IBMCOM.ASM, StaCom20) shows an LPT port no input and no
       status bit. The bytes the printer has not taken are said. */
    CHECK(!stats.status && stats.cbOutQue == queued && !stats.cbInQue);
    CHECK(driver.lpt[id - LPT].cq.txcount == queued);
    return errors;
}

static unsigned printer_task_open(void *ctx, unsigned long *serial)
{
    (void)ctx;
    CHECK(!locked && !in_timer);
    *serial = 5;
    return 9;
}

static int printer_task_post(void *ctx, unsigned window, unsigned long serial,
                             unsigned action, int stop)
{
    (void)ctx;
    CHECK(!locked && window == 9 && serial == 5);
    if (stop)
        wake_stops++;
    else {
        CHECK(!wake);
        wake = action;
        wake_posts++;
    }
    return 1;
}

static void task_setup(unsigned mode, unsigned timeout)
{
    setup(mode);
    dcb.CtsTimeout = (unsigned short)timeout;
    driver.host.task_open = printer_task_open;
    driver.host.task_post = printer_task_post;
    driver.host.task_printer = rdcu_comd_printer_turn;
    driver.host.task_notify = 1;
    wake = wake_posts = wake_stops = wake_entries = 0;
}

static void task_tick(void)
{
    unsigned before = seam_calls;

    in_timer = 1;
    rdcu_comd_tick(&driver);
    in_timer = 0;
    CHECK(seam_calls == before);
}

static void task_deliver(void)
{
    unsigned action = wake;

    wake = 0;
    CHECK(action && rdcu_comd_task_turn(&driver, 9, 5, action));
    wake_entries++;
}

static void task_batch(unsigned count, unsigned takes, int last, unsigned long delay)
{
    static char out[300];
    unsigned i;

    task_setup(RDCU_COMD_STANDARD, 0xffff);
    if (!open_port(0, READY))
        return;
    irq_ms = 0;
    queues.tx = out;
    queues.txsize = sizeof(out);
    CHECK(!rdcu_comd_setque(&driver, LPT, &queues));
    for (i = 0; i < count; i++)
        (void)rdcu_cq_tx(&driver.lpt[0].cq, (unsigned char)i);
    expect(2, 0, 0, READY);
    for (i = 0; i < takes; i++)
        expect(0, i, 0, i + 1 == takes ? last : READY);
    replies[scripted - 1].duration = delay;
    task_tick();
    task_deliver();
    if (count == takes)
        CHECK(writes[0] == count && !driver.lpt[0].cq.txcount && used == scripted);
    else if (last == BUSY)
        CHECK(writes[0] == takes && driver.lpt[0].cq.txcount == count - takes && !wake);
    else if (last == (READY | 1))
        CHECK(writes[0] == takes && status(LPT, count - takes) == PTO && !wake);
    else if (last == (READY | 8))
        CHECK(writes[0] == takes && status(LPT, count - takes + 1) == IOE && !wake);
    else if (delay)
        CHECK(writes[0] == takes && driver.lpt[0].cq.txcount == count - takes && wake);
    else
        CHECK(writes[0] == 256 && driver.lpt[0].cq.txcount == count - 256 && wake);
    if (last == READY && count > takes) {
        /* The second wake must already be queued without a SYSTEM tick. */
        expect(2, 0, 0, READY);
        for (i = takes; i < count; i++)
            expect(0, (unsigned char)i, 0, READY);
        if (wake)
            task_deliver();
        CHECK(wake_posts == 2 && !wake && writes[0] == count && used == scripted);
    }
}

static void task_two_ticks(unsigned mode)
{
    task_setup(mode, 0xffff);
    irq_ms = 0;
    if (!open_port(0, READY))
        return;
    wall = 0;
    memset(&bios_clock, 0, sizeof(bios_clock));
    tick_midnight = 1;
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY);
    replies[scripted - 1].duration = 55;
    expect(0, 'B', 0, READY);
    replies[scripted - 1].duration = 55;
    write_deferred(LPT, "ABC", 3);
    task_deliver();
    CHECK(writes[0] == 2 && driver.lpt[0].cq.txcount == 1 && wake);
    expect(2, 0, 0, READY);
    expect(0, 'C', 0, READY);
    if (wake)
        task_deliver();
    CHECK(writes[0] == 3 && !wake && used == scripted);
    tick_midnight = 0;
}

static void task_short_timeout(unsigned mode, unsigned poll_status, unsigned delay)
{
    task_setup(mode, 50);
    irq_ms = 0;
    if (!open_port(0, READY))
        return;
    expect(2, 0, 0, poll_status);
    replies[scripted - 1].duration = delay;
    if (!delay && poll_status == READY)
        expect(0, 'A', 0, READY);
    write_deferred(LPT, "A", 1);
    task_deliver();
    CHECK(used == scripted && !wake);
    if (delay || poll_status != READY) {
        CHECK(!writes[0]);
        CHECK(status(LPT, 1) == PTO);
    } else
        CHECK(writes[0] == 1 && !driver.lpt[0].cq.txcount);
}

static void task_progress_timeout(unsigned timeout, unsigned duration)
{
    task_setup(RDCU_COMD_STANDARD, timeout);
    irq_ms = 0;
    if (!open_port(0, READY))
        return;
    wall = 54;
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY);
    replies[scripted - 1].duration = duration;
    if (duration == 1) {
        expect(0, 'B', 0, READY);
        replies[scripted - 1].duration = 55;
    }
    write_deferred(LPT, "ABC", 3);
    task_deliver();
    CHECK(wall == 110);
    CHECK(wake && !(driver.lpt[0].cq.err & PTO));
    CHECK(writes[0] == (duration == 1 ? 2 : 1));
    expect(2, 0, 0, READY);
    if (duration != 1)
        expect(0, 'B', 0, READY);
    expect(0, 'C', 0, READY);
    if (wake)
        task_deliver();
    CHECK(writes[0] == 3 && !wake && used == scripted);
}

static void task_write_during_wake(unsigned mode, int running)
{
    task_setup(mode, 100);
    irq_ms = 0;
    if (!open_port(0, READY) || !open_port(1, READY))
        return;
    write_deferred(LPT, "X", 1);
    if (running) {
        expect(2, 0, 0, BUSY);
        queue_during_turn = 1;
    } else {
        /* Put a USB-only snapshot in the already-posted message. */
        driver.task_mask = 1;
        expect(2, 0, 1, READY);
        expect(0, 'Y', 1, READY);
        write_deferred(LPT + 1, "Y", 1);
        CHECK(wake_posts == 1);
    }
    task_deliver();
    if (running) {
        CHECK(!queue_during_turn && wake && wake_posts == 2);
        expect(2, 0, 0, BUSY);
        expect(2, 0, 1, READY);
        expect(0, 'Y', 1, READY);
        if (wake)
            task_deliver();
    }
    CHECK(writes[1] == 1 && !wake && used == scripted);
}

static void task_deadline_on_unlock(void)
{
    task_setup(RDCU_COMD_STANDARD, 100);
    if (!open_port(0, READY))
        return;
    irq_ms = 0;
    (void)rdcu_cq_tx(&driver.lpt[0].cq, 'A');
    (void)rdcu_cq_tx(&driver.lpt[0].cq, 'B');
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY);
    handoff_at = scripted;
    expect(0, 'B', 0, READY); /* Reachable only if BIOS admission ignores the deadline. */
    task_tick();
    task_deliver();
    CHECK(!handoff_at && writes[0] == 1 && driver.lpt[0].cq.txcount == 1 && wake);
    CHECK(!(driver.lpt[0].cq.err & PTO));
    scripted = used;
    expect(2, 0, 0, READY);
    expect(0, 'B', 0, READY);
    task_deliver();
    CHECK(writes[0] == 2 && !driver.lpt[0].cq.txcount && used == scripted);
}

static void task_output(unsigned mode)
{
    unsigned chain_errors, was, action, common_writes;

    task_setup(mode, 100);
    irq_ms = 0;
    if (!open_port(0, READY) || !open_port(1, READY))
        return;
    CHECK(rdcu_comd_enable(&driver, LPT, 7, 0xffff, 0));
    CHECK(!rdcu_comd_cevt(&driver, LPT, RDCU_CQ_EV_PERR) && !driver.lpt[0].cq.evtmask);
    was = seam_calls;
    write_deferred(LPT, "AB", 2);
    CHECK(wake_posts == 1 && !writes[0] && seam_calls == was);
    task_tick();
    task_tick();
    CHECK(wake_posts == 1 && writes[0] == 0);

    /* LPT2 gets data after the pending wake took its snapshot. */
    (void)rdcu_cq_tx(&driver.lpt[1].cq, 'C');
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY | 1);
    expect(2, 0, 0, READY);
    expect(0, 'B', 0, READY);
    was = seam_calls;
    task_deliver();
    common_writes = writes[0];
    CHECK(common_writes == 1);
    CHECK(seam_calls - was - common_writes == 1);
    CHECK(driver.lpt[0].cq.txcount == 1);
    scripted = used;
    CHECK(writes[1] == 0 && used == scripted);
    CHECK(notices == 0);
    /* Stock raises no CN_EVENT for a printer error on an LPT port. */
    task_tick();
    CHECK(notices == 0);
    post_ok = 1;
    task_tick();
    CHECK(notices == 0);
    chain_errors = status(LPT, 1);
    CHECK(chain_errors == PTO);

    expect(1, 0, 0, READY);
    CHECK(rdcu_comd_cextfcn(&driver, LPT, RDCU_COMD_RESETDEV) == 0);
    expect(2, 0, 0, READY);
    expect(0, 'B', 0, READY);
    expect(2, 0, 1, READY);
    expect(0, 'C', 1, READY);
    task_deliver();
    CHECK(writes[0] == 2 && writes[1] == 1 && used == scripted);
    /* Nor a CN_TRANSMIT when the printer queue drains below the trigger. */
    post_ok = 0;
    task_tick();
    CHECK(!wake && notices == 0);
    post_ok = 1;
    task_tick();
    CHECK(!wake && notices == 0);
    irq_ms = 1;
    CHECK(rdcu_comd_trmcom(&driver, LPT) == RDCU_COMD_CLOSE_TIMEOUT);
    CHECK(wake_stops == 0);
    send_deferred(LPT + 1, 'D');
    task_tick();
    action = wake;
    expect(2, 0, 1, READY);
    expect(0, 'D', 1, READY);
    CHECK(rdcu_comd_trmcom(&driver, LPT + 1) == 0);
    was = writes[1];
    CHECK(action && !rdcu_comd_task_turn(&driver, 9, 5, action));
    CHECK(wake_stops == 1 && writes[1] == was && used == scripted);
    CHECK(wake_entries == 2);
}

/* Stock COMM.DRV posts nothing for an LPT port: a registered window gets
   no CN_TRANSMIT as the printer drains and no CN_EVENT on a printer error,
   while the printer still prints and latches the error. */
static void task_no_notification(unsigned mode)
{
    task_setup(mode, 0xffff);
    irq_ms = 0;
    if (!open_port(0, READY))
        return;
    CHECK(rdcu_comd_enable(&driver, LPT, 7, 0xffff, 0));

    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'A') == 0);
    task_tick();
    CHECK(notices == 0 && writes[0] == 1);

    send_deferred(LPT, 'B');
    post_ok = 1;
    task_tick();
    CHECK(notices == 0 && wake);
    expect(2, 0, 0, READY);
    expect(0, 'B', 0, READY);
    task_deliver();
    task_tick();
    CHECK(notices == 0 && writes[0] == 2);

    /* $EVT keeps no LPT mask and $EVTGET reads no LPT event word. */
    CHECK(!rdcu_comd_cevt(&driver, LPT, RDCU_CQ_EV_PERR) && !driver.lpt[0].cq.evtmask);
    expect(2, 0, 0, READY | 1);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'C') == 0);
    post_ok = 0;
    task_tick();
    CHECK(notices == 0);
    CHECK(rdcu_comd_cevtget(&driver, LPT, RDCU_CQ_EV_PERR) == 0 && !driver.lpt[0].cq.evt);
    post_ok = 1;
    task_tick();
    CHECK(notices == 0 && wake);

    expect(2, 0, 0, READY | 1);
    task_deliver();
    task_tick();
    CHECK(notices == 0 && (driver.lpt[0].cq.err & PTO) && !driver.lpt[0].cq.evt);
    task_tick();
    CHECK(notices == 0 && used == scripted);
}

static void task_close_deadline(unsigned mode, int late)
{
    unsigned task_close_writes, before, action;

    task_setup(mode, 100);
    if (!open_port(0, READY))
        return;
    write_deferred(LPT, "XY", 2);
    expect(2, 0, 0, BUSY);
    task_tick();
    task_deliver();
    task_tick();
    action = wake;
    expect(2, 0, 0, READY);
    expect(0, 'X', 0, READY);
    if (late)
        replies[scripted - 1].duration = 130;
    else
        handoff_at = used + 1;
    wall = 0;
    before = calls;
    CHECK(rdcu_comd_trmcom(&driver, LPT) == RDCU_COMD_CLOSE_TIMEOUT);
    task_close_writes = writes[0];
    if (late)
        CHECK(task_close_writes == 1 && wall > 100 && calls == before + 2);
    else
        CHECK(task_close_writes == 0 && handoff_at == 0);
    CHECK(status(LPT, 0) == PTO);
    before = seam_calls;
    CHECK(action && !rdcu_comd_task_turn(&driver, 9, 5, action));
    CHECK(seam_calls == before && wake_stops == 1);
}

static void task_retired_write(unsigned mode)
{
    unsigned retired_errors;

    task_setup(mode, 100);
    if (!open_port(0, READY))
        return;
    write_deferred(LPT, "RS", 2);
    expect(2, 0, 0, READY);
    expect(0, 'R', 0, READY);
    lifecycle = 4;
    task_tick();
    task_deliver();
    retired_errors = status(LPT, 1);
    CHECK(retired_errors == PTO && writes[0] == 1);
    expect(1, 0, 0, READY);
    CHECK(rdcu_comd_cextfcn(&driver, LPT, RDCU_COMD_RESETDEV) == 0);
    expect(2, 0, 0, READY);
    expect(0, 'S', 0, READY);
    task_tick();
    task_deliver();
    CHECK(writes[0] == 2 && used == scripted);
    CHECK(rdcu_comd_trmcom(&driver, LPT) == RDCU_COMD_CLOSE_TIMEOUT);
}

static void task_replaced_queue(void)
{
    unsigned before;

    task_setup(RDCU_COMD_STANDARD, 100);
    if (!open_port(0, READY) || !open_port(1, READY))
        return;
    send_deferred(LPT, 'A');
    send_deferred(LPT + 1, 'O');
    task_tick();
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY);
    before = seam_calls;
    replace_queue = 1;
    task_deliver();
    CHECK(!replace_queue && seam_calls == before + 2);
    CHECK(driver.lpt[1].cq.txcount == 1 && tx[1][0] == 'N');
    expect(2, 0, 1, READY);
    expect(0, 'N', 1, READY);
    task_tick();
    task_deliver();
    CHECK(writes[1] == 1 && used == scripted);
}

static void ports(unsigned mode)
{
    unsigned i;

    setup(mode);
    CHECK(rdcu_comd_inicom(&driver, LPT + 3, &dcb) == RDCU_CQ_IE_BADID);
    /* $EXTCOM serves only RESETDEV on an LPT port: the error word. */
    for (i = RDCU_COMD_GETMAXLPT; i <= 11; i++)
        CHECK(rdcu_comd_cextfcn(&driver, LPT, (int)i) == 0);
    CHECK(rdcu_comd_inicom(&driver, 1, &dcb) == RDCU_CQ_IE_HARDWARE);
    CHECK(calls == 0 && io == 0);
    for (i = 0; i < 3; i++)
        if (!open_port(i, READY | 0x46))
            return;
    CHECK(rdcu_comd_inicom(&driver, LPT, &dcb) == RDCU_CQ_IE_OPEN);
    for (i = 0; i < 3; i++) {
        CHECK(status(LPT + i, 0) == 0);
        expect(1, 0, i, i == 2 ? 0x29 : READY);
        CHECK(rdcu_comd_cextfcn(&driver, LPT + i, RDCU_COMD_RESETDEV)
              == (i == 2 ? PTO | IOE | DNS | OOP : 0));
        CHECK(status(LPT + i, 0) == (i == 2 ? PTO | IOE | DNS | OOP : 0));
    }
    for (i = 0; i < 3; i++) {
        write_deferred(LPT + i, "AB", 2);
    }
    CHECK(calls == 6);
    for (i = 0; i < 3; i++) {
        expect(2, 0, i, READY);
        expect(0, 'A', i, READY);
    }
    turn();
    CHECK(calls == 12);
    for (i = 0; i < 3; i++)
        CHECK(status(LPT + i, 1) == 0);
    CHECK(rdcu_comd_cflush(&driver, LPT, 1) == 0);
    CHECK(status(LPT, 1) == 0);
    CHECK(rdcu_comd_cflush(&driver, LPT, 0) == 0);
    for (i = 1; i < 3; i++) {
        expect(2, 0, i, READY);
        expect(0, 'B', i, READY);
    }
    turn();
    for (i = 0; i < 3; i++)
        CHECK(rdcu_comd_trmcom(&driver, LPT + i) == 0);
    CHECK(calls == 16 && used == scripted && io == 0);
}

static void faults(void)
{
    static const unsigned values[] = {0x91, 0x98, 0xb0, 0x80, 0x29, BUSY};
    static const unsigned errors[] = {PTO, IOE, OOP, DNS, PTO | IOE | OOP | DNS, 0};
    unsigned i;

    setup(RDCU_COMD_REAL);
    if (!open_port(0, BUSY))
        return;
    write_deferred(LPT, "AB", 2);
    for (i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
        expect(2, 0, 0, values[i]);
        turn();
        CHECK(status(LPT, 2) == errors[i]);
    }
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY | 1);
    reenter = 1;
    turn();
    CHECK(status(LPT, 1) == PTO);
    expect(2, 0, 0, READY);
    expect(0, 'B', 0, READY);
    CHECK(rdcu_comd_trmcom(&driver, LPT) == RDCU_COMD_CLOSE_TIMEOUT);
    CHECK(used == scripted && !reenter);
    CHECK(status(LPT, 0) == PTO);
    CHECK(status(LPT, 0) == 0);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'X') == (int)RDCU_COMD_INVALID);
    if (open_port(0, READY))
        CHECK(status(LPT, 0) == 0);
}

static void deadline(unsigned limit, unsigned long budget, unsigned long start_phase)
{
    unsigned before;

    setup(RDCU_COMD_STANDARD);
    dcb.CtsTimeout = (unsigned short)limit;
    if (!open_port(0, READY))
        return;
    send_deferred(LPT, 'P');
    before = calls;
    wall = 0;
    phase = start_phase;
    admitted_at = wall;
    irq_ms = 1;
    call_ms = 55;
    CHECK(rdcu_comd_trmcom(&driver, LPT) == RDCU_COMD_CLOSE_TIMEOUT);
    CHECK(status(LPT, 0) == PTO);
    CHECK(calls > before && calls - before <= (budget + 54) / 55);
    CHECK(last_admission - admitted_at < budget);
    CHECK(wall - admitted_at >= budget - 110 && wall - admitted_at <= budget + 55);
}

/* A close whose printer reports paper out at every poll waits between
   polls: a turn that only latched the error made no progress. */
static void close_error_waits(void)
{
    unsigned before, i, close_polls;

    setup(RDCU_COMD_STANDARD);
    dcb.CtsTimeout = 220;
    if (!open_port(0, READY))
        return;
    send_deferred(LPT, 'P');
    for (i = 0; i < 100; i++)
        expect(2, 0, 0, READY | 0x20);
    before = calls;
    wall = 0;
    irq_ms = 1;
    call_ms = 1;
    CHECK(rdcu_comd_trmcom(&driver, LPT) == RDCU_COMD_CLOSE_TIMEOUT);
    close_polls = calls - before;
    CHECK(close_polls >= 2 && close_polls <= 220 / 55 + 1);
}

static void poll_crosses_deadline(unsigned limit, unsigned long duration)
{
    unsigned writes_after_poll;
    setup(RDCU_COMD_REAL);
    dcb.CtsTimeout = (unsigned short)limit;
    if (!open_port(0, READY))
        return;
    send_deferred(LPT, 'D');
    expect(2, 0, 0, READY);
    replies[scripted - 1].duration = duration;
    expect(0, 'D', 0, READY); /* A faulty admission reaches a valid write. */
    wall = 0;
    CHECK(rdcu_comd_trmcom(&driver, LPT) == RDCU_COMD_CLOSE_TIMEOUT);
    writes_after_poll = writes[0];
    CHECK(writes_after_poll == 0);
    if (limit < 55)
        CHECK(used == 1);
}

static void expiry_on_unlock(unsigned mode, int before_write)
{
    unsigned before, polls_after_unlock, writes_after_unlock;

    setup(mode);
    dcb.CtsTimeout = 100;
    if (!open_port(0, READY))
        return;
    send_deferred(LPT, 'D');
    before = calls;
    expect(2, 0, 0, READY);
    expect(0, 'D', 0, READY);
    wall = 0;
    handoff_at = used + before_write;
    CHECK(rdcu_comd_trmcom(&driver, LPT) == RDCU_COMD_CLOSE_TIMEOUT);
    CHECK(handoff_at == 0 && wall >= 130);
    if (before_write) {
        writes_after_unlock = writes[0];
        CHECK(writes_after_unlock == 0);
    } else {
        polls_after_unlock = calls - before - writes[0];
        CHECK(polls_after_unlock == 0);
    }
    CHECK(status(LPT, 0) == PTO);
}

static void retirement_on_unlock(unsigned mode, int before_write, int closing)
{
    struct rdcu_cq *q = &driver.lpt[0].cq;
    unsigned before;

    setup(mode);
    dcb.CtsTimeout = 220;
    if (!open_port(0, READY))
        return;
    send_deferred(LPT, 'D');
    before = calls;
    expect(2, 0, 0, READY);
    expect(0, 'D', 0, READY);
    wall = 0;
    retire_at = used + before_write;
    retire_on_unlock = 1;
    if (closing) {
        discard_retired_write = 1;
        CHECK(rdcu_comd_trmcom(&driver, LPT) == RDCU_COMD_CLOSE_TIMEOUT);
        CHECK(status(LPT, 0) == PTO);
    } else {
        turn();
        CHECK(calls == before + before_write);
        CHECK(q->txcount == 1 && q->txget == 0 && tx[0][0] == 'D');
        CHECK(status(LPT, 1) == 0);
    }
    CHECK(retire_on_unlock == 0 && !driver.suspended && !driver.printer_active);
    CHECK(writes[0] == 0);
    if (!closing) {
        scripted = used;
        expect(2, 0, 0, READY);
        expect(0, 'D', 0, READY);
        turn();
        CHECK(used == scripted && writes[0] == 1 && q->txcount == 0);
    }
}

static void late_write(void)
{
    setup(RDCU_COMD_REAL);
    dcb.CtsTimeout = 100;
    if (!open_port(0, READY))
        return;
    write_deferred(LPT, "XY", 2);
    expect(2, 0, 0, READY);
    expect(0, 'X', 0, READY);
    replies[scripted - 1].duration = 130;
    irq_ms = 1;
    CHECK(rdcu_comd_trmcom(&driver, LPT) == RDCU_COMD_CLOSE_TIMEOUT);
    CHECK(writes[0] == 1 && used == scripted && wall > 100);
    CHECK(status(LPT, 0) == PTO);
}

static void queue_first(void)
{
    queues.rx = rx[0];
    queues.tx = tx[0];
    queues.rxsize = queues.txsize = sizeof(rx[0]);
    CHECK(rdcu_comd_setque(&driver, LPT, &queues) == 0);
}

static void interrupts_clear(void)
{
    unsigned before, open_calls, reset_calls, output_calls, close_calls;

    setup(RDCU_COMD_REAL);
    queue_first();
    irq_enabled = 0;
    expect(2, 0, 0, READY);
    CHECK(rdcu_comd_inicom(&driver, LPT, &dcb) == RDCU_CQ_IE_HARDWARE);
    open_calls = seam_calls;
    CHECK(open_calls == 0 && irq_enabled == 0);
    if (driver.lpt[0].open)
        (void)rdcu_comd_trmcom(&driver, LPT);

    irq_enabled = 0x200;
    scripted = used = 0;
    if (!open_port(0, READY))
        return;
    before = seam_calls;
    irq_enabled = 0;
    expect(1, 0, 0, READY);
    CHECK(rdcu_comd_cextfcn(&driver, LPT, RDCU_COMD_RESETDEV) == RDCU_COMD_INVALID);
    reset_calls = seam_calls - before;
    CHECK(reset_calls == 0 && irq_enabled == 0);
    scripted = used;
    expect(2, 0, 0, BUSY);
    before = seam_calls;
    CHECK(rdcu_comd_write(&driver, LPT, "AB", 2) == 2);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'C') == 0);
    CHECK(rdcu_comd_ctx(&driver, LPT, 'D') == 0);
    output_calls = seam_calls - before;
    CHECK(output_calls == 0 && irq_enabled == 0);
    before = seam_calls;
    irq_off_clock_reads = 0;
    CHECK(rdcu_comd_trmcom(&driver, LPT) == RDCU_COMD_CLOSE_TIMEOUT);
    close_calls = seam_calls - before;
    CHECK(close_calls == 0 && irq_off_clock_reads == 1 && irq_enabled == 0);
    CHECK(!driver.lpt[0].cq.tx && !driver.lpt[0].cq.rx);
    CHECK(status(LPT, 0) == PTO);
}

static void retired_open(unsigned action)
{
    setup(RDCU_COMD_STANDARD);
    queue_first();
    expect(2, 0, 0, READY);
    lifecycle = action;
    CHECK(rdcu_comd_inicom(&driver, LPT, &dcb) == RDCU_CQ_IE_HARDWARE);
    CHECK(!driver.lpt[0].open && !driver.lpt[0].printer_busy && !driver.printer_active);
    if (action == 1)
        (void)open_port(0, READY);
}

static void retired_turn(unsigned action)
{
    setup(RDCU_COMD_STANDARD);
    if (!open_port(0, READY))
        return;
    expect(2, 0, 0, READY);
    if (action >= 4)
        expect(0, 'A', 0, READY);
    lifecycle = action;
    CHECK(rdcu_comd_write(&driver, LPT, "AB", 2) == 2);
    CHECK(!driver.lpt[0].printer_busy && !driver.printer_active);
    if (action == 1 || action == 2)
        CHECK(writes[0] == 0);
    if (action == 1)
        CHECK(status(LPT, 2) == 0);
    if (action == 4)
        CHECK(writes[0] == 1 && status(LPT, 1) == PTO);
    if (action == 2 || action == 5)
        CHECK(!driver.lpt[0].open && !driver.lpt[0].cq.tx);
}

static void busy_poll(void)
{
    unsigned before, busy_writes, busy_queued;
    struct rdcu_cq_comstat stats = {0xff, 0xffff, 0xffff};

    setup(RDCU_COMD_REAL);
    if (!open_port(0, READY))
        return;
    before = calls;
    expect(2, 0, 0, BUSY);
    expect(2, 0, 0, BUSY);
    expect(0, 'A', 0, READY);
    CHECK(rdcu_comd_write(&driver, LPT, "AB", 2) == 2);
    busy_writes = writes[0];
    CHECK(busy_writes == 0 && wall < 200);
    CHECK(calls - before - busy_writes == 2);
    CHECK(rdcu_comd_stacom(&driver, LPT, &stats) == 0 && stats.cbOutQue == 2 && !stats.status);
    busy_queued = driver.lpt[0].cq.txcount;
    CHECK(busy_queued == 2 && driver.lpt[0].cq.txget == 0 && tx[0][0] == 'A');
}

static void write_bound(int foreground)
{
    setup(RDCU_COMD_REAL);
    if (!open_port(0, READY))
        return;
    if (foreground) {
        expect(2, 0, 0, READY);
        expect(0, 'A', 0, READY);
        expect(2, 0, 0, READY);
        expect(0, 'B', 0, READY);
    }
    if (foreground) {
        /* All of it before WriteComm returns, as DoLPT prints it. */
        CHECK(rdcu_comd_write(&driver, LPT, "AB", 2) == 2);
        CHECK(writes[0] == 2 && used == scripted && status(LPT, 0) == 0);
    } else {
        unsigned task_writes;

        write_deferred(LPT, "AB", 2);
        expect(2, 0, 0, READY);
        expect(0, 'A', 0, READY);
        expect(2, 0, 0, READY);
        expect(0, 'B', 0, READY);
        turn();
        task_writes = writes[0];
        CHECK(task_writes == 1);
    }
}

/* A printer slower than the call's two seconds: WriteComm returns with the
   rest queued and said, and the helper prints it. */
static void slow_printer(unsigned mode)
{
    static const char text[] = "ABCDEFGH";
    unsigned i, printed;

    task_setup(mode, 0xffff);
    if (!open_port(0, READY))
        return;
    for (i = 0; i < 8; i++) {
        expect(2, 0, 0, READY);
        expect(0, text[i], 0, READY);
        replies[scripted - 1].duration = 450;
    }
    CHECK(rdcu_comd_write(&driver, LPT, text, 8) == 8);
    printed = writes[0];
    CHECK(printed >= 3 && printed < 8 && wall < 2000 + 450 + 110);
    CHECK(status(LPT, 8 - printed) == PTO && wake);
    for (i = 0; i < 8 && wake; i++)
        task_deliver();
    CHECK(writes[0] == 8 && status(LPT, 0) == 0 && used == scripted);
}

/* A printer that is off or out of paper: WriteComm asks once, keeps the
   bytes and latches the reason. */
static void printer_off(unsigned mode, unsigned answer, unsigned error)
{
    unsigned before;

    task_setup(mode, 0xffff);
    if (!open_port(0, READY))
        return;
    before = calls;
    expect(2, 0, 0, answer);
    CHECK(rdcu_comd_write(&driver, LPT, "ABC", 3) == 3);
    CHECK(calls == before + 1 && wall < 55 && !writes[0]);
    CHECK(status(LPT, 3) == error && wake);
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY);
    expect(0, 'B', 0, READY);
    expect(0, 'C', 0, READY);
    task_deliver();
    CHECK(writes[0] == 3 && used == scripted && status(LPT, 0) == 0);
}

/* Windows ends with bytes queued: one flush, two seconds for each printer,
   which take their bytes in turn. off: 1 no printer ready, 2 LPT1 not. lost:
   the helper ended first. */
static void exit_flush(unsigned mode, int exiting, int off, int lost)
{
    unsigned long at;

    task_setup(mode, 0xffff);
    if (!open_port(0, READY) || !open_port(1, READY))
        return;
    write_deferred(LPT, "ABC", 3);
    write_deferred(LPT + 1, "XY", 2);
    if (lost)
        CHECK(rdcu_comd_task_lost(&driver, 9, 5));
    at = wall;
    if (!off)
        expect(2, 0, 0, BUSY);
    if (off != 1) {
        expect(2, 0, 1, READY);
        expect(0, 'X', 1, READY);
    }
    if (!off) {
        expect(2, 0, 0, READY);
        expect(0, 'A', 0, READY);
    }
    if (off != 1) {
        expect(2, 0, 1, READY);
        expect(0, 'Y', 1, READY);
    }
    if (!off) {
        expect(2, 0, 0, READY);
        expect(0, 'B', 0, READY);
        expect(2, 0, 0, READY);
        expect(0, 'C', 0, READY);
    }
    stay_busy = off;
    rdcu_comd_shutdown(&driver, exiting);
    stay_busy = 0;
    CHECK(writes[0] == (off ? 0 : 3) && writes[1] == (off == 1 ? 0 : 2) && used == scripted);
    CHECK(wall - at < 2000 + 110 && (!off || wall - at > 1500));
    CHECK(!driver.lpt[0].open && !driver.lpt[1].open && !driver.printer_active);
}

/* LPT1 stops inside the BIOS's call for longer than the whole flush, in its
   status or its write, and with an error or none: LPT2 has its time all the
   same, and LPT1 has had its own. */
static void exit_stalled(unsigned mode, int write, int status)
{
    task_setup(mode, 0xffff);
    if (!open_port(0, READY) || !open_port(1, READY))
        return;
    write_deferred(LPT, "ABC", 3);
    write_deferred(LPT + 1, "XY", 2);
    expect(2, 0, 0, READY);
    if (write)
        expect(0, 'A', 0, status);
    else
        replies[scripted - 1].status = status;
    replies[scripted - 1].duration = 20000;
    expect(2, 0, 1, READY);
    expect(0, 'X', 1, READY);
    expect(2, 0, 1, READY);
    expect(0, 'Y', 1, READY);
    rdcu_comd_shutdown(&driver, 1);
    CHECK(writes[0] == (unsigned)write && writes[1] == 2 && used == scripted);
}

/* A printer that takes part of a large write and then stays busy is waited
   for once, whatever room it left in the queue. */
static void part_taken(unsigned mode)
{
    static char text[200];
    unsigned i, size = sizeof(tx[0]), before;
    unsigned long at;

    task_setup(mode, 0xffff);
    if (!open_port(0, READY))
        return;
    memset(text, 'A', sizeof(text));
    size = driver.lpt[0].cq.txsize;
    CHECK(size >= 8 && size + 40 <= sizeof(text));
    for (i = 0; i < size / 2; i++) {
        expect(2, 0, 0, READY);
        expect(0, 'A', 0, READY);
    }
    at = wall;
    before = calls;
    CHECK(rdcu_comd_write(&driver, LPT, text, size + 40) == (size / 2 > 40 ? size + 40 : size + size / 2));
    CHECK(writes[0] == size / 2 && used == scripted);
    CHECK(wall - at < 110 && calls - before == size + 2);
}

/* A write whose handshake timed out may have printed its byte. WriteComm
   stops there all the same. */
static void timed_out(unsigned mode, unsigned size)
{
    unsigned before;

    task_setup(mode, 0xffff);
    if (!open_port(0, READY))
        return;
    queues.txsize = size;
    CHECK(rdcu_comd_setque(&driver, LPT, &queues) == 0);
    before = calls;
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY | 1);
    CHECK(rdcu_comd_write(&driver, LPT, "ABC", 3) == (size < 2 ? 1 + size : 3));
    CHECK(calls == before + 2 && wall < 55 && writes[0] == 1);
    CHECK(status(LPT, size < 2 ? size : 2) == (size < 2 ? PTO | TXFULL : PTO) && wake);
}

/* The printer stops inside the BIOS's call, which outlasts WriteComm's two
   seconds and then succeeds, with a queue of one byte: no other byte is
   started, and the time-out is said. */
static void call_outlasts(unsigned mode)
{
    task_setup(mode, 0xffff);
    if (!open_port(0, READY))
        return;
    queues.txsize = 1;
    CHECK(rdcu_comd_setque(&driver, LPT, &queues) == 0);
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY);
    replies[scripted - 1].duration = 20000;
    CHECK(rdcu_comd_write(&driver, LPT, "ABC", 3) == 2);
    CHECK(writes[0] == 1 && used == scripted && calls == scripted);
    CHECK(status(LPT, 1) == (PTO | TXFULL) && wake);
    /* The same with nothing left to print. */
    (void)rdcu_comd_cflush(&driver, LPT, 0);
    expect(2, 0, 0, READY);
    expect(0, 'D', 0, READY);
    replies[scripted - 1].duration = 20000;
    CHECK(rdcu_comd_write(&driver, LPT, "D", 1) == 1 && used == scripted);
    CHECK(status(LPT, 0) == PTO);
}

/* The Windows 3.0 WriteComm sends a byte at a time through SNDCOM and ends at
   an error. The run of calls has two seconds: a call that outlasts them, or
   several that add up to them, is the last, a slow status starts no print,
   and the rest is queued until the queue is full, which ends the run. */
static void byte_run(unsigned mode, unsigned polled, unsigned long each, unsigned prints)
{
    struct rdcu_cq *q = &driver.lpt[0].cq;
    unsigned i, before;

    task_setup(mode, 0xffff);
    if (!open_port(0, READY))
        return;
    wall = 5000;
    for (i = 0; i < prints || (polled && !i); i++) {
        expect(2, 0, 0, READY);
        if (polled)
            replies[scripted - 1].duration = each;
        else {
            expect(0, 'A' + i, 0, READY);
            replies[scripted - 1].duration = each;
        }
    }
    before = calls;
    for (i = 0; i < prints + 8; i++) {
        CHECK(rdcu_comd_sndcom(&driver, LPT, 'A' + i) == 0);
        wall = (wall / 55 + 1) * 55;            /* a tick passes between two calls */
    }
    CHECK(writes[0] == prints && q->txcount == 8 && used == scripted && calls - before == scripted - before);
    CHECK((q->err & PTO) && (rdcu_comd_sndcom(&driver, LPT, 'Z') & TXFULL));
    /* The next WriteComm has its own time. */
    /* Its printer is busy for a tick more. */
    expect(2, 0, 0, BUSY);
    for (i = 0; i < 9; i++) {
        expect(2, 0, 0, READY);
        expect(0, i < 8 ? 'A' + prints + i : 'Z', 0, READY);
    }
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'Z') == 0 && writes[0] == prints + 9);
    CHECK(!q->txcount && used == scripted);
    /* So has the first of a new open, however soon. */
    (void)rdcu_comd_cflush(&driver, LPT, 0);
    CHECK(rdcu_comd_trmcom(&driver, LPT) == 0);
    irq_enabled = 0x200;
    irq_ms = 0;
    wall = wall / 55 * 55;
    driver.lpt[0].printer_start = wall - 3000;
    driver.lpt[0].printer_end = wall;
    CHECK(open_port(0, READY));
    expect(2, 0, 0, READY);
    expect(0, 'N', 0, READY);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'N') == 0 && !q->txcount && used == scripted);
}

/* A printer error ends a run's prints: the rest is queued. In a full queue a
   timed-out write that freed a slot is one too. */
static void byte_run_error(unsigned full, int error)
{
    struct rdcu_cq *q = &driver.lpt[0].cq;
    unsigned i;

    task_setup(RDCU_COMD_REAL, 0xffff);
    if (!open_port(0, READY))
        return;
    if (full)
        write_deferred(LPT, "abcdefgh", 8);
    expect(2, 0, 0, READY);
    expect(0, full ? 'a' : 'A', 0, READY | error);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'A') == 0);
    for (i = 0; i < 8 && q->txcount < 8; i++)
        CHECK(rdcu_comd_sndcom(&driver, LPT, 'B' + i) == 0);
    CHECK(q->txcount == 8 && writes[0] == 1 && used == scripted && calls == scripted);
    CHECK((q->err & (PTO | IOE)) == (error == 1 ? PTO : IOE));
}

/* A lone byte to a printer that is busy for one tick is printed by the call;
   one to a printer busy for longer is queued, and ends the run unsaid. */
static void byte_busy_tick(int ready)
{
    task_setup(RDCU_COMD_REAL, 0xffff);
    if (!open_port(0, READY))
        return;
    expect(2, 0, 0, BUSY);
    expect(2, 0, 0, ready ? READY : BUSY);
    if (ready)
        expect(0, 'A', 0, READY);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'A') == 0 && used == scripted);
    if (!ready)
        CHECK(rdcu_comd_sndcom(&driver, LPT, 'B') == 0);
    CHECK(calls == scripted && status(LPT, ready ? 0 : 2) == 0);
}

/* A run a printer error ended is over at once where the program flushes the
   queue (1), resets the printer (2) or asks the status (3), where the helper
   has printed the rest (4), and where other writes follow (5, 6). What the run left wakes the helper. */
static void byte_run_renewed(unsigned how)
{
    task_setup(RDCU_COMD_REAL, 0xffff);
    if (!open_port(0, READY))
        return;
    irq_ms = 0;
    expect(2, 0, 0, 0xb0);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'A') == 0 && wake && used == scripted);
    if (how == 1)
        (void)rdcu_comd_cflush(&driver, LPT, 0);
    if (how == 2) {
        expect(1, 0, 0, READY);
        (void)rdcu_comd_cextfcn(&driver, LPT, RDCU_COMD_RESETDEV);
    }
    if (how == 3)
        CHECK(status(LPT, 1) == OOP);
    if (how == 4) {
        expect(2, 0, 0, READY);
        expect(0, 'A', 0, READY);
        task_deliver();
        CHECK(writes[0] == 1 && used == scripted);
        /* A byte queued since is no part of the old run. */
        (void)rdcu_cq_tx(&driver.lpt[0].cq, 'C');
    }
    if (how == 5) {
        expect(2, 0, 0, BUSY);
        CHECK(rdcu_comd_ctx(&driver, LPT, 'C') == 0);
    }
    if (how == 6)
        write_deferred(LPT, "C", 1);
    if (!how) {
        CHECK(rdcu_comd_sndcom(&driver, LPT, 'B') == 0 && calls == scripted);
        return;
    }
    if (how == 2 || how == 3 || how >= 5) {
        expect(2, 0, 0, READY);
        expect(0, 'A', 0, READY);
    }
    if (how >= 4) {
        expect(2, 0, 0, READY);
        expect(0, 'C', 0, READY);
    }
    expect(2, 0, 0, READY);
    expect(0, 'B', 0, READY);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'B') == 0 && used == scripted);
    CHECK(!driver.lpt[0].cq.txcount);
}

/* A run whose last byte used up its time leaves nothing queued. It is over
   at the helper's turn already asked for (0), and at SETQUE (1). */
static void byte_run_emptied(unsigned setque)
{
    static char out[64];
    struct rdcu_comd_queues queues;

    task_setup(RDCU_COMD_REAL, 0xffff);
    if (!open_port(0, READY))
        return;
    irq_ms = 0;
    write_deferred(LPT, "A", 1);
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY);
    expect(2, 0, 0, READY);
    expect(0, 'B', 0, READY);
    replies[scripted - 1].duration = 2100;
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'B') == 0 && wake && used == scripted);
    CHECK(!driver.lpt[0].cq.txcount && driver.lpt[0].printer_ended);
    if (setque) {
        memset(&queues, 0, sizeof(queues));
        queues.tx = (rdcu_cq_ptr)out;
        queues.txsize = sizeof(out);
        CHECK(rdcu_comd_setque(&driver, LPT, &queues) == 0);
    } else {
        task_deliver();
    }
    expect(2, 0, 0, READY);
    expect(0, 'C', 0, READY);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'C') == 0 && used == scripted);
    CHECK(writes[0] == 3 && !driver.lpt[0].cq.txcount);
}

/* The time runs out between two calls of a run: said with the byte queued,
   whatever error an earlier call left unread. */
static void byte_run_between(unsigned unread)
{
    task_setup(RDCU_COMD_REAL, 0xffff);
    if (!open_port(0, READY))
        return;
    irq_ms = 0;
    wall = 5500;
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY);
    replies[scripted - 1].duration = 1925;
    driver.lpt[0].cq.err = unread;
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'A') == 0 && !(driver.lpt[0].cq.err & PTO));
    wall += 55;
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'B') == 0 && writes[0] == 1 && used == scripted);
    CHECK(status(LPT, 1) == (PTO | unread));
}

/* A TransmitCommChar whose status outlasts the time printed nothing: 4000h,
   and the byte is not printed later. */
static void immediate_slow_status(unsigned long slow)
{
    task_setup(RDCU_COMD_REAL, 0xffff);
    if (!open_port(0, READY))
        return;
    expect(2, 0, 0, READY);
    replies[scripted - 1].duration = slow;
    CHECK(rdcu_comd_ctx(&driver, LPT, 'I') == 0x4000 && status(LPT, 0) == PTO);
    CHECK(!writes[0] && used == scripted);
}

/* An earlier byte uses up a TransmitCommChar's time: its own is refused, and
   not printed later. */
static void immediate_behind_slow(void)
{
    struct rdcu_cq *q = &driver.lpt[0].cq;

    task_setup(RDCU_COMD_REAL, 0xffff);
    if (!open_port(0, READY))
        return;
    write_deferred(LPT, "A", 1);
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY);
    replies[scripted - 1].duration = 2100;
    CHECK(rdcu_comd_ctx(&driver, LPT, 'I') == 0x4000 && !q->txcount);
    CHECK(status(LPT, 0) == PTO && writes[0] == 1 && used == scripted);
}

/* The last tick of WriteComm's time admits no print: a time-out. */
static void last_tick(unsigned polled)
{
    unsigned size = driver.lpt[0].cq.txsize;

    task_setup(RDCU_COMD_REAL, 0xffff);
    if (!open_port(0, READY))
        return;
    size = driver.lpt[0].cq.txsize;
    expect(2, 0, 0, READY);
    if (!polled)
        expect(0, 'A', 0, READY);
    replies[scripted - 1].duration = 1980;
    CHECK(rdcu_comd_write(&driver, LPT, "ABC", 3) == 3);
    CHECK(writes[0] == !polled && used == scripted && size);
    CHECK(status(LPT, polled ? 3 : 2) == PTO);
}

/* A slow TransmitCommChar is no part of a later WriteComm. */
static void immediate_outlasts(void)
{
    task_setup(RDCU_COMD_REAL, 0xffff);
    if (!open_port(0, READY))
        return;
    expect(2, 0, 0, READY);
    expect(0, 'I', 0, READY);
    replies[scripted - 1].duration = 20000;
    CHECK(rdcu_comd_ctx(&driver, LPT, 'I') == 0 && status(LPT, 0) == PTO);
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'A') == 0 && writes[0] == 2 && used == scripted);
}

/* Printers that never become ready, whose status call takes slow ms: none has
   more than its own two seconds and the call then running, so the exit is
   bounded by the number of ports. With a quick status they wait together. */
static void exit_never_ready(unsigned mode, unsigned ports, unsigned slow)
{
    unsigned long at;
    unsigned k;

    task_setup(mode, 0xffff);
    for (k = 0; k < ports; k++) {
        if (!open_port(k, READY))
            return;
        write_deferred(LPT + k, "AB", 2);
    }
    irq_ms = 1;
    call_ms = slow;
    stay_busy = 1;
    at = wall;
    rdcu_comd_shutdown(&driver, 1);
    stay_busy = call_ms = 0;
    CHECK(!writes[0] && !writes[1] && !writes[2]);
    CHECK(wall - at > 1500 && wall - at <= (slow ? ports : 1) * (2000UL + slow) + 110);
}

/* Three ready printers that each need most of their own two seconds. */
static void exit_three(unsigned mode)
{
    unsigned i, k;

    task_setup(mode, 0xffff);
    if (!open_port(0, READY) || !open_port(1, READY) || !open_port(2, READY))
        return;
    for (k = 0; k < 3; k++)
        write_deferred(LPT + k, "ABCDEFGH", 8);
    for (i = 0; i < 8; i++)
        for (k = 0; k < 3; k++) {
            expect(2, 0, k, READY);
            expect(0, 'A' + i, k, READY);
            replies[scripted - 1].duration = 220;
        }
    rdcu_comd_shutdown(&driver, 1);
    CHECK(writes[0] == 8 && writes[1] == 8 && writes[2] == 8 && used == scripted);
}

/* The helper ended before CloseComm: the close prints what is queued. */
static void close_without_helper(unsigned mode)
{
    task_setup(mode, 0xffff);
    if (!open_port(0, READY))
        return;
    write_deferred(LPT, "AB", 2);
    CHECK(rdcu_comd_task_lost(&driver, 9, 5));
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY);
    expect(2, 0, 0, READY);
    expect(0, 'B', 0, READY);
    (void)rdcu_comd_trmcom(&driver, LPT);
    CHECK(writes[0] == 2 && used == scripted);
}

/* A WriteComm longer than the queue: the queue is filled again while the
   printer takes bytes, and a full queue answers the count and CE_TXFULL
   once the printer stops. */
static void short_queue(unsigned mode, unsigned printed)
{
    static const char text[] = "ABCDEFGHIJ";
    unsigned i, taken = printed < 10 ? printed + 4 : 10;

    task_setup(mode, 0xffff);
    if (!open_port(0, READY))
        return;
    queues.txsize = 4;
    CHECK(rdcu_comd_setque(&driver, LPT, &queues) == 0);
    for (i = 0; i < printed; i++) {
        expect(2, 0, 0, READY);
        expect(0, text[i], 0, READY);
    }
    if (printed < 10)
        expect(2, 0, 0, 0xb0);
    CHECK(rdcu_comd_write(&driver, LPT, text, 10) == taken);
    CHECK(writes[0] == printed && used == scripted && wall < 55);
    CHECK(status(LPT, taken - printed) == (printed < 10 ? OOP | TXFULL : 0));
}

/* Without the task service the printer turn posts nothing either. */
static void no_notification(void)
{
    setup(RDCU_COMD_REAL);
    if (!open_port(0, READY))
        return;
    CHECK(rdcu_comd_enable(&driver, LPT, 7, 0xffff, 0));
    CHECK(!rdcu_comd_cevt(&driver, LPT, RDCU_CQ_EV_PERR) && !driver.lpt[0].cq.evtmask);
    expect(2, 0, 0, READY);
    expect(0, 'A', 0, READY | 1);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'A') == 0);
    turn();
    CHECK(notices == 0 && writes[0] == 1 && (driver.lpt[0].cq.err & PTO));
    post_ok = 1;
    turn();
    CHECK(notices == 0);
    CHECK(rdcu_comd_cevtget(&driver, LPT, RDCU_CQ_EV_PERR) == 0 && !driver.lpt[0].cq.evt);
}

static void transport_and_immediate(void)
{
    setup(RDCU_COMD_STANDARD);
    queues.rx = rx[0];
    queues.tx = tx[0];
    queues.rxsize = queues.txsize = sizeof(rx[0]);
    CHECK(rdcu_comd_setque(&driver, LPT, &queues) == 0);
    expect(2, 0, 0, -1);
    CHECK(rdcu_comd_inicom(&driver, LPT, &dcb) == RDCU_CQ_IE_HARDWARE);
    if (!open_port(0, 0x29))
        return;
    CHECK(status(LPT, 0) == (PTO | IOE | DNS | OOP));
    expect(2, 0, 0, BUSY);
    CHECK(rdcu_comd_ctx(&driver, LPT, 'I') == 0);
    CHECK(rdcu_comd_cflush(&driver, LPT, 0) == 0);
    turn();
    CHECK(used == scripted && calls == scripted);
    expect(2, 0, 0, READY);
    expect(0, 'R', 0, READY | 0x08);
    CHECK(rdcu_comd_sndcom(&driver, LPT, 'R') == 0);
    CHECK(status(LPT, 1) == IOE);
    expect(2, 0, 0, READY);
    expect(0, 'R', 0, READY);
    CHECK(rdcu_comd_trmcom(&driver, LPT) == 0);
    CHECK(used == scripted);
}

/* IBMCOM.ASM's answers for an LPT port: break and the escapes above
   RESETDEV give the error word, $EVT gives no event word, $EVTGET AX
   zero. A closed port answers the same way with no BIOS call. */
static void lpt_stock_answers(void)
{
    unsigned before;
    int fcn;

    setup(RDCU_COMD_STANDARD);
    if (!open_port(0, READY))
        return;
    before = calls;
    CHECK(rdcu_comd_csetbrk(&driver, LPT) == 0 && rdcu_comd_cclrbrk(&driver, LPT) == 0);
    driver.lpt[0].cq.err = PTO;
    CHECK(rdcu_comd_csetbrk(&driver, LPT) == PTO && rdcu_comd_cclrbrk(&driver, LPT) == PTO);
    for (fcn = 0; fcn <= 11; fcn++)
        if (fcn != RDCU_COMD_RESETDEV)
            CHECK(rdcu_comd_cextfcn(&driver, LPT, fcn) == PTO);
    driver.lpt[0].cq.err = 0;
    CHECK(!rdcu_comd_cevt(&driver, LPT, 0xFFFF) && !rdcu_comd_cevtget(&driver, LPT, 0xFFFF));
    CHECK(calls == before && rdcu_comd_trmcom(&driver, LPT) == 0);
    before = calls;
    CHECK(rdcu_comd_ctx(&driver, LPT, 'X') == 0x4000 && !driver.lpt[0].cq.txcount);
    CHECK(rdcu_comd_cflush(&driver, LPT, 0) == 0 && rdcu_comd_csetbrk(&driver, LPT) == 0 &&
          rdcu_comd_cextfcn(&driver, LPT, RDCU_COMD_RESETDEV) == 0 &&
          rdcu_comd_cextfcn(&driver, LPT, RDCU_CQ_SETXOFF) == 0);
    CHECK(!rdcu_comd_cevt(&driver, LPT, 0) && rdcu_comd_enable(&driver, LPT, 0, 0, 0) == 1);
    CHECK(rdcu_comd_stacom(&driver, LPT, 0) == 0 && calls == before && used == scripted);
}

/* $SNDIMM sends an LPT byte through $SNDCOM: it prints after the bytes
   already queued, and a refused one answers 4000h. */
static void immediate_behind_queue(void)
{
    struct rdcu_cq *q = &driver.lpt[0].cq;
    unsigned i;

    setup(RDCU_COMD_REAL);
    if (!open_port(0, READY))
        return;
    send_deferred(LPT, 'Q');
    CHECK(q->txcount == 1 && q->txget == 0 && !q->txim && writes[0] == 0);
    expect(2, 0, 0, READY);
    expect(0, 'Q', 0, READY);
    CHECK(rdcu_comd_ctx(&driver, LPT, 'I') == 0);
    CHECK(q->txcount == 1 && q->txget == 1 && tx[0][1] == 'I' && !q->txim &&
          writes[0] == 1);
    expect(2, 0, 0, READY);
    expect(0, 'I', 0, READY);
    turn();
    CHECK(q->txcount == 0 && q->txget == 2 && !q->txim && writes[0] == 2);
    CHECK(used == scripted && calls == scripted);
    for (i = 0; i < sizeof(tx[0]); i++) {
        send_deferred(LPT, 'F');
    }
    expect(2, 0, 0, BUSY);
    CHECK(rdcu_comd_ctx(&driver, LPT, 'X') == 0x4000 && !q->txim &&
          q->txcount == sizeof(tx[0]));
}

/* $SNDIMM maps the error DoLPT reports to 4000h. A byte that answers it is
   not printed later, whether it was the one written or stood behind it, and
   an error latched by an earlier call does not refuse a write that succeeds. */
static void immediate_printer_error(void)
{
    struct rdcu_cq *q = &driver.lpt[0].cq;

    setup(RDCU_COMD_REAL);
    if (!open_port(0, READY))
        return;
    expect(2, 0, 0, READY);
    expect(0, 'E', 0, READY | 0x08);
    CHECK(rdcu_comd_ctx(&driver, LPT, 'E') == 0x4000);
    CHECK(!q->txcount && !q->txput && (q->err & IOE) && writes[0] == 1);
    send_deferred(LPT, 'Q');
    CHECK(q->txcount == 1);
    expect(2, 0, 0, READY | 0x20);
    CHECK(rdcu_comd_ctx(&driver, LPT, 'P') == 0x4000);
    CHECK(q->txcount == 1 && tx[0][q->txget] == 'Q' && (q->err & OOP) && writes[0] == 1);
    expect(2, 0, 0, READY);
    expect(0, 'Q', 0, READY);
    CHECK(rdcu_comd_ctx(&driver, LPT, 'F') == 0);
    CHECK(q->txcount == 1 && (q->err & (IOE | OOP)) == (IOE | OOP) && writes[0] == 2);
    CHECK(status(LPT, 1) == (IOE | OOP));
    /* The queue's one byte times out inside the BIOS: it is not there to
       take back. */
    expect(2, 0, 0, READY);
    expect(0, 'F', 0, READY | 1);
    turn();
    CHECK(!q->txcount && status(LPT, 0) == PTO);
    expect(2, 0, 0, READY);
    expect(0, 'T', 0, READY | 1);
    CHECK(rdcu_comd_ctx(&driver, LPT, 'T') == 0x4000 && !q->txcount);
    expect(2, 0, 0, READY);
    expect(0, 'G', 0, READY);
    CHECK(rdcu_comd_ctx(&driver, LPT, 'G') == 0 && !q->txcount);
    CHECK(rdcu_comd_trmcom(&driver, LPT) == RDCU_COMD_CLOSE_TIMEOUT);
    CHECK(used == scripted && calls == scripted);
}

static unsigned refuse_printer_task(void *ctx, unsigned long *serial)
{
    (void)ctx;
    (void)serial;
    return 0;
}

static unsigned replace_printer_queue(void *ctx, unsigned long *serial)
{
    struct rdcu_comd_queues replacement = queues;

    replacement.tx = tx[1];
    CHECK(!rdcu_comd_setque(&driver, LPT, &replacement));
    return refuse_printer_task(ctx, serial);
}

static void refused_open_queues(void)
{
    struct rdcu_comd_port *p = &driver.lpt[0];
    unsigned failure;

    for (failure = 0; failure < 3; failure++) {
        task_setup(RDCU_COMD_REAL, 0xffff);
        memset(&queues, 0, sizeof(queues));
        queues.tx = tx[0];
        queues.txsize = sizeof(tx[0]);
        CHECK(!rdcu_comd_setque(&driver, LPT, &queues));
        if (failure == 0)
            expect(2, 0, 0, -1);
        else
            driver.host.task_open = failure == 1 ? refuse_printer_task : replace_printer_queue;
        CHECK(rdcu_comd_inicom(&driver, LPT, &dcb) == RDCU_CQ_IE_HARDWARE);
        CHECK(!p->open && p->cq.tx == (failure == 2 ? tx[1] : NULL));
        driver.host.task_open = printer_task_open;
        expect(2, 0, 0, READY);
        CHECK(!rdcu_comd_inicom(&driver, LPT, &dcb));
        CHECK(p->cq.tx == (failure == 2 ? tx[1] : driver.lpt_tx[0]));
        CHECK(rdcu_comd_inicom(&driver, LPT, &dcb) == RDCU_CQ_IE_OPEN);
        CHECK(p->open && p->cq.tx == (failure == 2 ? tx[1] : driver.lpt_tx[0]));
        CHECK(!rdcu_comd_trmcom(&driver, LPT));
    }
}

static void transmit_segment_boundary(void)
{
    setup(RDCU_COMD_REAL);
    memset(&queues, 0, sizeof(queues));
    queues.tx = (rdcu_cq_ptr)0x1234fff8UL;
    queues.txsize = 8;
    CHECK(!rdcu_comd_setque(&driver, LPT, &queues));
    CHECK(driver.lpt[0].cq.tx == queues.tx && driver.lpt[0].cq.txsize == 8);
    queues.txsize++;
    CHECK(rdcu_comd_setque(&driver, LPT, &queues) == RDCU_CQ_IE_MEMORY);
    CHECK(driver.lpt[0].cq.tx == queues.tx && driver.lpt[0].cq.txsize == 8);
}

static void resident_transmit_queues(unsigned mode)
{
    unsigned i;

    task_setup(mode, 0xffff);
    for (i = 0; i < 3; i++) {
        if (i == 1) {
            queues.rx = 0;
            queues.rxsize = 0;
            queues.tx = tx[i];
            queues.txsize = sizeof(tx[i]);
            CHECK(!rdcu_comd_setque(&driver, LPT + i, &queues));
        } else if (i == 2) {
            memset(&queues, 0, sizeof(queues));
            CHECK(!rdcu_comd_setque(&driver, LPT + i, &queues));
        }
        expect(2, 0, i, READY);
        CHECK(!rdcu_comd_inicom(&driver, LPT + i, &dcb));
        CHECK(!driver.lpt[i].cq.rx && !driver.lpt[i].cq.rxsize);
    }
    CHECK(driver.lpt[0].cq.tx && driver.lpt[1].cq.tx == tx[1] &&
          driver.lpt[2].cq.tx && driver.lpt[0].cq.tx != driver.lpt[2].cq.tx);
    for (i = 0; i < 3; i++) {
        write_deferred(LPT + i, "Q", 1);
        expect(2, 0, i, READY);
        expect(0, 'Q', i, READY);
    }
    if (!driver.lpt[0].open || !driver.lpt[1].open || !driver.lpt[2].open)
        return;
    CHECK(!writes[0] && !writes[1] && !writes[2] && wake);
    task_deliver();
    CHECK(writes[0] == 1 && writes[1] == 1 && writes[2] == 1 && used == scripted);
    CHECK(!rdcu_comd_trmcom(&driver, LPT) && !driver.lpt[0].cq.tx);
    expect(2, 0, 0, READY);
    CHECK(!rdcu_comd_inicom(&driver, LPT, &dcb));
    write_deferred(LPT, "R", 1);
    expect(2, 0, 0, READY);
    expect(0, 'R', 0, READY);
    task_deliver();
    CHECK(writes[0] == 2 && used == scripted);
}

int main(void)
{
    int enhanced_setque, enhanced_open;

    resident_transmit_queues(RDCU_COMD_REAL);
    resident_transmit_queues(RDCU_COMD_STANDARD);
    busy_poll();
    write_bound(1);
    write_bound(0);
    slow_printer(RDCU_COMD_REAL);
    slow_printer(RDCU_COMD_STANDARD);
    printer_off(RDCU_COMD_REAL, 0x29, PTO | IOE | DNS | OOP);
    printer_off(RDCU_COMD_STANDARD, 0xb0, OOP);
    short_queue(RDCU_COMD_REAL, 10);
    short_queue(RDCU_COMD_STANDARD, 10);
    short_queue(RDCU_COMD_STANDARD, 5);
    part_taken(RDCU_COMD_REAL);
    part_taken(RDCU_COMD_STANDARD);
    timed_out(RDCU_COMD_REAL, 64);
    timed_out(RDCU_COMD_STANDARD, 64);
    timed_out(RDCU_COMD_STANDARD, 1);
    call_outlasts(RDCU_COMD_REAL);
    call_outlasts(RDCU_COMD_STANDARD);
    byte_run(RDCU_COMD_REAL, 0, 20000, 1);
    byte_run(RDCU_COMD_REAL, 0, 1100, 2);
    byte_run(RDCU_COMD_REAL, 1, 2100, 0);
    byte_run(RDCU_COMD_STANDARD, 0, 1100, 2);
    byte_run_renewed(0);
    byte_run_renewed(1);
    byte_run_renewed(2);
    byte_run_renewed(3);
    byte_run_renewed(4);
    byte_run_renewed(5);
    byte_run_renewed(6);
    byte_run_emptied(0);
    byte_run_emptied(1);
    byte_busy_tick(1);
    byte_busy_tick(0);
    byte_run_between(0);
    byte_run_between(OOP);
    byte_run_error(0, 1);
    byte_run_error(0, 8);
    byte_run_error(1, 1);
    immediate_behind_slow();
    last_tick(0);
    last_tick(1);
    immediate_slow_status(20000);
    immediate_slow_status(1980);
    immediate_outlasts();
    exit_never_ready(RDCU_COMD_REAL, 1, 0);
    exit_never_ready(RDCU_COMD_REAL, 3, 0);
    exit_never_ready(RDCU_COMD_STANDARD, 1, 300);
    exit_never_ready(RDCU_COMD_STANDARD, 2, 300);
    exit_never_ready(RDCU_COMD_REAL, 3, 300);
    exit_three(RDCU_COMD_REAL);
    exit_three(RDCU_COMD_STANDARD);
    close_without_helper(RDCU_COMD_REAL);
    close_without_helper(RDCU_COMD_STANDARD);
    exit_stalled(RDCU_COMD_REAL, 1, READY | 1);
    exit_stalled(RDCU_COMD_STANDARD, 1, READY | 1);
    exit_stalled(RDCU_COMD_STANDARD, 1, READY);
    exit_stalled(RDCU_COMD_STANDARD, 0, BUSY);
    exit_stalled(RDCU_COMD_STANDARD, 0, READY | 8);
    exit_flush(RDCU_COMD_REAL, 1, 0, 0);
    exit_flush(RDCU_COMD_STANDARD, 1, 0, 0);
    exit_flush(RDCU_COMD_STANDARD, 0, 0, 0);
    exit_flush(RDCU_COMD_STANDARD, 1, 1, 0);
    exit_flush(RDCU_COMD_STANDARD, 1, 2, 0);
    exit_flush(RDCU_COMD_STANDARD, 1, 0, 1);
    ports(RDCU_COMD_REAL);
    ports(RDCU_COMD_STANDARD);
    faults();
    transport_and_immediate();
    immediate_behind_queue();
    immediate_printer_error();
    lpt_stock_answers();
    deadline(110, 110, 0);
    deadline(110, 110, 54);
    deadline(0xffff, 2000, 0);
    deadline(0xffff, 2000, 54);
    close_error_waits();
    poll_crosses_deadline(20, 21);
    poll_crosses_deadline(100, 101);
    poll_crosses_deadline(0xffff, 2001);
    expiry_on_unlock(RDCU_COMD_REAL, 0);
    expiry_on_unlock(RDCU_COMD_REAL, 1);
    expiry_on_unlock(RDCU_COMD_STANDARD, 0);
    expiry_on_unlock(RDCU_COMD_STANDARD, 1);
    retirement_on_unlock(RDCU_COMD_REAL, 1, 0);
    retirement_on_unlock(RDCU_COMD_STANDARD, 0, 0);
    retirement_on_unlock(RDCU_COMD_STANDARD, 1, 0);
    retirement_on_unlock(RDCU_COMD_STANDARD, 1, 1);
    late_write();
    interrupts_clear();
    refused_open_queues();
    transmit_segment_boundary();
    retired_open(1);
    retired_open(2);
    retired_turn(1);
    retired_turn(2);
    retired_turn(4);
    retired_turn(5);
    no_notification();
    task_batch(4, 4, READY, 0);
    task_batch(4, 2, BUSY, 0);
    task_batch(4, 2, READY | 1, 0);
    task_batch(4, 2, READY | 8, 0);
    task_batch(260, 256, READY, 0);
    task_two_ticks(RDCU_COMD_REAL);
    task_two_ticks(RDCU_COMD_STANDARD);
    task_short_timeout(RDCU_COMD_REAL, READY, 0);
    task_short_timeout(RDCU_COMD_STANDARD, READY | 1, 0);
    task_short_timeout(RDCU_COMD_STANDARD, READY, 55);
    task_progress_timeout(50, 56);
    task_progress_timeout(100, 56);
    task_progress_timeout(109, 56);
    task_progress_timeout(50, 1);
    task_write_during_wake(RDCU_COMD_REAL, 0);
    task_write_during_wake(RDCU_COMD_STANDARD, 1);
    task_deadline_on_unlock();
    task_output(RDCU_COMD_REAL);
    task_output(RDCU_COMD_STANDARD);
    task_no_notification(RDCU_COMD_REAL);
    task_no_notification(RDCU_COMD_STANDARD);
    task_close_deadline(RDCU_COMD_REAL, 0);
    task_close_deadline(RDCU_COMD_STANDARD, 0);
    task_close_deadline(RDCU_COMD_REAL, 1);
    task_close_deadline(RDCU_COMD_STANDARD, 1);
    task_retired_write(RDCU_COMD_REAL);
    task_retired_write(RDCU_COMD_STANDARD);
    task_replaced_queue();
    setup(RDCU_COMD_ENHANCED);
    enhanced_setque = rdcu_comd_setque(&driver, LPT, &queues);
    CHECK(enhanced_setque == RDCU_CQ_IE_HARDWARE);
    CHECK(rdcu_cq_setque(&driver.lpt[0].cq, queues.rx, queues.rxsize,
                         queues.tx, queues.txsize) == 0);
    enhanced_open = rdcu_comd_inicom(&driver, LPT, &dcb);
    CHECK(enhanced_open == RDCU_CQ_IE_HARDWARE);
    CHECK(calls == 0);
    printf("complmodel: %u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
