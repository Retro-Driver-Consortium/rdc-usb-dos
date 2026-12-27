/* Exercise /IRQ on exclusive lines (src/vxd/rdcuvirq.c) against a fake
 * VPICD, PIC and controller core. Record 0010, sections 20.3, 22.4 and
 * 22.11. Written new in rdc-usb-dos; test code. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuvirq.c"
/* The Windows 3.0 unit calls no service of VPICD's lines: it has these names as empty macros. */
#undef rdcu_vpicd_virtualize
#undef rdcu_vpicd_mask
#undef rdcu_vpicd_unmask
#undef rdcu_vpicd_eoi

#define CHECK(label, cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s, %s\n", label, #cond); \
        exit(1); \
    } \
} while (0)

#define IF_ON 0x200UL
#define HANDLE 0x4BUL
#define LINE 11

enum { EV_VIRT = 1, EV_MASK, EV_UNMASK, EV_EOI, EV_READ, EV_INT, EV_LINE, EV_NONE, EV_DEFER, EV_WRITE };

struct RdcuCtl { unsigned id; };

static struct RdcuCtl ctls[2] = { { 0 }, { 1 } };
static RDCU_HOST hosts[2];
static RDHO_BLOCK offer;
RDHO_TABLES rdcu_offered;
static u32 flags = IF_ON, lock_depth;
static int stop_pending, terminal, refuse_virtualize, mask_holds = 1;
static int pending[2], none_result[2], line_result[2];
static int switch_early, poll_unlocked;
static int dispatch_on_unmask, dispatch_in_line, pic_stuck;
static unsigned stop_requests;
static int start_result[2], contract_bad, start_early;
static RDCU_U32 started_mode[2];
static unsigned trace[256], trace_n, eois, interrupts[2], deferrals;
static int line_masked[16];
static char logged[256];

u32 cpu_flags(void) { return flags; }
u32 cpu_save_cli(void) { u32 old = flags; flags = 0; return old; }
void cpu_restore(u32 value) { flags = value; }

static void record(unsigned event)
{
    if (trace_n < sizeof(trace) / sizeof(trace[0]))
        trace[trace_n] = event;
    ++trace_n;
}

static unsigned count(unsigned event)
{
    unsigned i, n = 0;

    for (i = 0; i < trace_n && i < sizeof(trace) / sizeof(trace[0]); ++i)
        n += trace[i] == event;
    return n;
}

static unsigned first(unsigned event)
{
    unsigned i;

    for (i = 0; i < trace_n && i < sizeof(trace) / sizeof(trace[0]); ++i)
        if (trace[i] == event)
            return i + 1;
    return 0;
}

static void clear_trace(void)
{
    trace_n = eois = deferrals = 0;
    interrupts[0] = interrupts[1] = 0;
}

int rdcu_stop_pending(void) { return stop_pending; }
int rdcu_stop_terminal(void) { return terminal; }
void rdcu_stop_request(RDCU_STATUS why) { CHECK("a stop asked for has a reason", why != RDCU_OK); ++stop_requests; }
void rdcv_log(const char *line) { strcat(logged, line); }

u32 rdcv_lock(void)
{
    ++lock_depth;
    return cpu_save_cli();
}

void rdcv_unlock(u32 saved)
{
    CHECK("the lock pairs", lock_depth);
    --lock_depth;
    cpu_restore(saved);
}

/* A dispatch that takes the line over its limit. */
static void over_the_limit(void)
{
    lines[LINE].burst = RDCU_IRQ_BURST - 1;
    flags = 0;
    (void)rdcu_irq_dispatch(HANDLE);
    flags = IF_ON;
}

RDCU_BOOL RdcuCtlInterrupt(RDCU_CTL *ctl)
{
    CHECK("the interrupt entry of a controller with a handler runs with IF clear", !flags || !slot_line[ctl->id]);
    if (slot_line[ctl->id] && !depth && lock_depth != 1)
        poll_unlocked = 1;
    record(EV_INT);
    ++interrupts[ctl->id];
    if (pending[ctl->id]) {
        pending[ctl->id] = 0;
        return RDCU_TRUE;
    }
    return RDCU_FALSE;
}

void RdcuCtlDeferred(RDCU_CTL *ctl)
{
    (void)ctl;
    record(EV_DEFER);
    ++deferrals;
}

RDCU_STATUS RdcuCtlDelivery(RDCU_CTL *ctl, RDCU_U32 mode)
{
    CHECK("delivery moves in clean control", flags == IF_ON && !lock_depth && !depth);
    if (mode == RDCU_IRQ_LINE) {
        record(EV_LINE);
        /* The pinned cores switch on only the mode their start was given. */
        if (started_mode[ctl->id] != RDCU_IRQ_LINE) {
            contract_bad = 1;
            return RDCU_E_PARAM;
        }
        if (lines[LINE].state != LINE_CONNECTED || !(lines[LINE].handler & (1UL << ctl->id)) ||
            line_masked[LINE] || !first(EV_UNMASK))
            switch_early = 1;
        /* Between connect's state check and the core's enable. */
        if (dispatch_in_line)
            over_the_limit();
        return line_result[ctl->id] ? RDCU_E_FAILED : RDCU_OK;
    }
    CHECK("only LINE and NONE are requested", mode == RDCU_IRQ_NONE);
    record(EV_NONE);
    return none_result[ctl->id] ? RDCU_E_FAILED : RDCU_OK;
}

u32 __cdecl rdcu_vpicd_virtualize(u32 irq)
{
    CHECK("the planned line is virtualized", irq == LINE && flags == IF_ON);
    record(EV_VIRT);
    if (refuse_virtualize)
        return 0;
    line_masked[LINE] = 0;   /* VPICD may leave the line open */
    return HANDLE;
}

static int wrong_handle;

void __cdecl rdcu_vpicd_mask(u32 handle)
{
    wrong_handle |= handle != HANDLE;
    record(EV_MASK);
    if (mask_holds)
        line_masked[LINE] = 1;
}

void __cdecl rdcu_vpicd_unmask(u32 handle)
{
    wrong_handle |= handle != HANDLE;
    record(EV_UNMASK);
    line_masked[LINE] = 0;
    if (dispatch_on_unmask)
        over_the_limit();
}

void __cdecl rdcu_vpicd_eoi(u32 handle)
{
    wrong_handle |= handle != HANDLE;
    CHECK("the end of interrupt comes with the handler still counted", depth == 1);
    record(EV_EOI);
    ++eois;
}

u8 inb(u16 port)
{
    CHECK("the PIC is read with IF clear", !flags && port == 0xA1);
    record(EV_READ);
    return (u8)(line_masked[LINE] << (LINE - 8));
}

void outb(u16 port, u8 value)
{
    CHECK("the PIC is written with IF clear, one line more", !flags && port == 0xA1 && value == 1U << (LINE - 8));
    record(EV_WRITE);
    if (!pic_stuck)
        line_masked[LINE] = 1;
}

static void row(unsigned i, unsigned type, unsigned disposition, unsigned owner, unsigned line)
{
    rdcu_offered.pci[i].bdf = (RDCU_U16)(0x20 + 8 * i);
    rdcu_offered.pci[i].type = (RDCU_U8)type;
    rdcu_offered.pci[i].disposition = (RDCU_U8)disposition;
    rdcu_offered.pci[i].irq_owner = (RDCU_U8)owner;
    rdcu_offered.pci[i].irq_line = (RDCU_U8)line;
}

static void fresh_offer(void)
{
    memset(&offer, 0, sizeof(offer));
    memset(&rdcu_offered, 0, sizeof(rdcu_offered));
    offer.header.target = RDHO_WIN31;
    offer.header.pci_count = 3;
    rdcu_offered.settings.ownership = RDHO_SW_IRQ;
    row(0, 1, RDHO_RELEASED, RDHO_IRQ_EXCLUSIVE, LINE);
    row(1, 2, RDHO_RELEASED, RDHO_IRQ_EXCLUSIVE, LINE);
    row(2, 0, RDHO_RELEASED, RDHO_IRQ_UNOWNED, 0);
}

static void reset(void)
{
    unsigned i;

    flags = IF_ON;
    lock_depth = depth = 0;
    stop_pending = terminal = refuse_virtualize = 0;
    logged[0] = 0;
    mask_holds = 1;
    switch_early = poll_unlocked = wrong_handle = 0;
    contract_bad = start_early = dispatch_on_unmask = dispatch_in_line = pic_stuck = 0;
    stop_requests = 0;
    for (i = 0; i < 2; ++i) {
        pending[i] = none_result[i] = line_result[i] = start_result[i] = 0;
        started_mode[i] = RDCU_IRQ_NONE;
        memset(&hosts[i], 0, sizeof(hosts[i]));
        hosts[i].slot = i;
        hosts[i].row = i;
    }
    for (i = 0; i < 16; ++i)
        line_masked[i] = 1;
    clear_trace();
    fresh_offer();
    (void)rdcu_irq_plan(NULL);
}

/* The host's start of controller i: the mode, the start's answer and STARTED. */
static void start(unsigned i)
{
    RDCU_U32 mode = rdcu_irq_start_mode(&hosts[i], &ctls[i]);

    started_mode[i] = mode;
    if (mode == RDCU_IRQ_LINE && (!line_masked[LINE] || !(lines[LINE].handler & (1UL << i)) ||
                                  lines[LINE].state != LINE_VIRTUAL))
        start_early = 1;
    rdcu_irq_started(&hosts[i], start_result[i] ? RDCU_E_FAILED : RDCU_OK);
    if (!start_result[i])
        rdcu_irq_attach(&hosts[i], &ctls[i]);
}

/* A connected line 11 with both controllers told LINE. */
static void connected(void)
{
    reset();
    CHECK("an exclusive line of the admitted set is planned", rdcu_irq_plan(&offer) == 1UL << LINE);
    start(0);
    start(1);
    rdcu_irq_reconcile();
    CHECK("the line connects", lines[LINE].state == LINE_CONNECTED && lines[LINE].live == 3);
    CHECK("calls name the line's handle", !wrong_handle && !contract_bad && !start_early);
    clear_trace();
}

static int dispatch(u32 handle)
{
    int answer;

    flags = 0;
    answer = rdcu_irq_dispatch(handle);
    CHECK("the dispatch returns with IF clear", !flags);
    flags = IF_ON;
    return answer;
}

static void plans(void)
{
#if RDCU_VMM_TARGET == 0x0300
    reset();
    CHECK("Windows 3.0 has no live /IRQ link", rdcu_irq_plan(&offer) == 0);
#else
    reset();
    offer.header.target = RDHO_WIN30;
    CHECK("a Windows 3.0 offer uses no line", rdcu_irq_plan(&offer) == 0);
    reset();
    rdcu_offered.settings.ownership = 0;
    CHECK("no line is used without /IRQ", rdcu_irq_plan(&offer) == 0);
    reset();
    offer.header.pci_count = 2;
    rdcu_offered.pci[0].irq_owner = rdcu_offered.pci[1].irq_owner = RDHO_IRQ_UNOWNED;
    CHECK("a line of unknown or foreign real-mode ownership stays polled", rdcu_irq_plan(&offer) == 0);
    reset();
    rdcu_offered.pci[1].type = TYPE_XHCI;
    CHECK("a line with an xHCI stays polled", rdcu_irq_plan(&offer) == 0);
    reset();
    rdcu_offered.pci[1].disposition = RDHO_LEFT_OFF;
    CHECK("a line shared with a function Windows does not own stays polled", rdcu_irq_plan(&offer) == 0);
    reset();
    rdcu_offered.pci[1].irq_line = 8;
    CHECK("an invalid line refuses every line", rdcu_irq_plan(&offer) == 0);
    reset();
    CHECK("an exclusive line of the admitted set is planned", rdcu_irq_plan(&offer) == 1UL << LINE);
    CHECK("an unowned row names no line", !lines[0].rows && lines[LINE].rows == 3);
#endif
}

static void connects(void)
{
    reset();
    CHECK("an exclusive line of the admitted set is planned", rdcu_irq_plan(&offer) == 1UL << LINE);
    start(0);
    CHECK("a controller on the line starts with LINE behind a masked line and a published handler",
          started_mode[0] == RDCU_IRQ_LINE && !start_early && first(EV_VIRT) == 1 &&
          first(EV_MASK) == 2 && first(EV_READ) == 3);
    CHECK("each controller stays polled until the line connects",
          count(EV_NONE) == 1 && !(lines[LINE].live & 1) && (lines[LINE].handler & 1));
    rdcu_irq_reconcile();
    CHECK("a line connects only after all its controllers start", !count(EV_UNMASK) && !count(EV_LINE));
    start(1);
    CHECK("each line is virtualized once", count(EV_VIRT) == 1 && started_mode[1] == RDCU_IRQ_LINE);
    stop_pending = 1;
    rdcu_irq_reconcile();
    CHECK("no line connects once a stop is pending", !count(EV_UNMASK));
    stop_pending = 0;
    flags = 0;
    rdcu_irq_reconcile();
    flags = IF_ON;
    CHECK("connect waits for clean control", !count(EV_UNMASK));
    clear_trace();
    rdcu_irq_reconcile();
    CHECK("the line is virtualized, its handlers published and unmasked before LINE",
          !switch_early && first(EV_UNMASK) == 1 && first(EV_LINE) == 2 &&
          count(EV_LINE) == 2 && !count(EV_MASK) && !contract_bad);
    rdcu_irq_reconcile();
    CHECK("each line is switched on once", count(EV_LINE) == 2);
    CHECK("a live line carries no proof yet", !rdcu_irq_proved(&hosts[0]));
    CHECK("a line in use is logged once", !strcmp(logged, "USB interrupts on IRQ 11\n"));

    reset();
    (void)rdcu_irq_plan(&offer);
    start_result[0] = 1;
    start(0);
    CHECK("a failed start leaves the handler before Close",
          !(lines[LINE].handler & 1) && !slot_line[0] && !count(EV_NONE));
    line_masked[LINE] = 0;
    CHECK("a line VPICD gave owes its mask where its controllers are polled too", !rdcu_irq_proved(&hosts[0]));

    reset();
    (void)rdcu_irq_plan(&offer);
    mask_holds = 0;
    start(0);
    CHECK("a start behind an unverified mask is polled",
          started_mode[0] == RDCU_IRQ_NONE && !(lines[LINE].handler & 1));
    CHECK("a line VPICD does not mask is logged", !strcmp(logged, "USB interrupts not masked by VPICD, polling, IRQ 11\n"));
    start(1);
    rdcu_irq_reconcile();
    CHECK("a line behind an unverified mask never opens", !count(EV_UNMASK) && !contract_bad);
    CHECK("a line VPICD gave owes its mask where its controllers are polled too",
          !rdcu_irq_proved(&hosts[0]) && !rdcu_irq_proved(&hosts[1]) && rdcu_irq_disconnect(&hosts[0]) == RDCU_E_FAILED);
    mask_holds = 1;
    logged[0] = 0;
    CHECK("the stop masks and proves a line its polled controllers never used",
          rdcu_irq_disconnect(&hosts[0]) == RDCU_OK && rdcu_irq_proved(&hosts[0]) && rdcu_irq_proved(&hosts[1]) &&
          line_masked[LINE] && !logged[0]);
    hosts[1].row = 2;
    CHECK("a controller without a line owes no proof", rdcu_irq_proved(&hosts[1]));

    reset();
    rdcu_offered.pci[1].irq_owner = RDHO_IRQ_UNOWNED;
    rdcu_offered.pci[1].irq_line = 0;
    (void)rdcu_irq_plan(&offer);
    start(0);
    start(1);
    rdcu_irq_reconcile();
    CHECK("a controller started polled is never switched on",
          started_mode[1] == RDCU_IRQ_NONE && count(EV_LINE) == 1 && !contract_bad);

    reset();
    (void)rdcu_irq_plan(&offer);
    start(0);
    start(1);
    line_result[1] = 1;
    none_result[1] = 1;
    clear_trace();
    rdcu_irq_reconcile();
    CHECK("a refused LINE asks NONE and keeps the handler until NONE proves the masks",
          lines[LINE].handler == 3 && lines[LINE].live == 1 && count(EV_NONE) == 1);
    none_result[1] = 0;
    rdcu_irq_reconcile();
    CHECK("a refused LINE's NONE is asked again", lines[LINE].handler == 1 && count(EV_NONE) == 2);

    reset();
    (void)rdcu_irq_plan(&offer);
    start(0);
    start(1);
    none_result[0] = 1;
    dispatch_on_unmask = 1;
    clear_trace();
    rdcu_irq_reconcile();
    rdcu_irq_reconcile();
    rdcu_irq_poll(&ctls[0]);
    CHECK("a line masked by a dispatch at its unmask switches no controller on",
          !count(EV_LINE) && !lines[LINE].live && line_masked[LINE] && interrupts[0] == 1);

    reset();
    (void)rdcu_irq_plan(&offer);
    start(0);
    start(1);
    dispatch_in_line = 1;
    clear_trace();
    rdcu_irq_reconcile();
    CHECK("a source switched on behind a line just masked is switched off at once",
          count(EV_LINE) == 1 && count(EV_NONE) == 1 && lines[LINE].handler == 2 &&
          !lines[LINE].live && line_masked[LINE]);

    reset();
    (void)rdcu_irq_plan(&offer);
    none_result[0] = 1;
    start(0);
    start(1);
    clear_trace();
    rdcu_irq_poll(&ctls[0]);
    CHECK("a start whose NONE fails is polled at once", interrupts[0] == 1);
    rdcu_irq_reconcile();
    CHECK("a start whose NONE failed is never switched on and stays polled",
          count(EV_LINE) == 1 && lines[LINE].live == 2 && lines[LINE].handler == 3);
    rdcu_irq_poll(&ctls[0]);
    CHECK("a start whose NONE failed is never switched on and stays polled", interrupts[0] == 2);
    none_result[0] = 0;
    rdcu_irq_reconcile();
    CHECK("a later proved NONE takes that start off the handler", lines[LINE].handler == 2);
}

static void polls(void)
{
    connected();
    rdcu_irq_poll(&ctls[0]);
    CHECK("a live controller's interrupt entry is not polled", !interrupts[0]);
    CHECK("deferred service continues under LINE", deferrals == 1);

    rdcu_irq_polled(&hosts[0]);
    clear_trace();
    rdcu_irq_poll(&ctls[0]);
    CHECK("a polled controller's entry is polled under the handler's exclusion",
          interrupts[0] == 1 && !poll_unlocked && deferrals == 1);
    CHECK("the handler stays eligible until NONE", dispatch(HANDLE) && interrupts[0] == 2);
    none_result[0] = 1;
    rdcu_irq_reconcile();
    clear_trace();
    CHECK("a failed NONE keeps the handler connected",
          lines[LINE].handler == 3 && dispatch(HANDLE) && interrupts[0] == 1);
    none_result[0] = 0;
    rdcu_irq_reconcile();
    clear_trace();
    CHECK("a proved NONE takes the controller off the handler",
          lines[LINE].handler == 2 && dispatch(HANDLE) && !interrupts[0] && interrupts[1] == 1);
}

static void dispatches(void)
{
    u32 i;

    connected();
    pending[1] = 1;
    CHECK("an owned dispatch is handled", dispatch(HANDLE) == 1);
    CHECK("an owned dispatch asks each controller and sends one EOI",
          trace_n == 3 && trace[0] == EV_INT && trace[1] == EV_INT && trace[2] == EV_EOI &&
          interrupts[0] == 1 && interrupts[1] == 1);
    CHECK("the depth is lowered on every exit", depth == 0);
    CHECK("claims count claimed dispatches", lines[LINE].claims == 1 && !lines[LINE].unclaimed);

    clear_trace();
    CHECK("a foreign dispatch is not handled", dispatch(HANDLE + 1) == 0 && dispatch(0) == 0);
    CHECK("a foreign dispatch gets no EOI and touches no controller",
          !trace_n && !wrong_handle && depth == 0);

    clear_trace();
    pending[0] = 1;
    lines[LINE].burst = RDCU_IRQ_BURST - 1;
    CHECK("a refused dispatch is still handled", dispatch(HANDLE) == 1);
    CHECK("a refused dispatch touches no controller and masks before the EOI",
          !count(EV_INT) && pending[0] && first(EV_MASK) == 1 && first(EV_EOI) == trace_n &&
          !count(EV_WRITE) && line_masked[LINE] && lines[LINE].state == LINE_MASKED);
    CHECK("the depth is lowered on every exit", depth == 0);
    clear_trace();
    CHECK("an asserted level line stays masked and served by no controller",
          dispatch(HANDLE) && !count(EV_INT) && count(EV_MASK) == 1 && line_masked[LINE]);
    logged[0] = 0;
    rdcu_irq_reconcile();
    CHECK("a masked line's controllers move to polling",
          count(EV_NONE) == 2 && !lines[LINE].handler && !lines[LINE].live);
    rdcu_irq_reconcile();
    CHECK("a line given up is logged once",
          !strcmp(logged, "USB interrupts given up, polling, IRQ 11\n"));
    CHECK("a masked line with every NONE proved carries its proof", rdcu_irq_proved(&hosts[1]));

    /* VPICD's mask does not reach the PIC. */
    connected();
    mask_holds = 0;
    lines[LINE].burst = RDCU_IRQ_BURST - 1;
    CHECK("a line VPICD left open is closed at the PIC before the EOI",
          dispatch(HANDLE) == 1 && line_masked[LINE] && count(EV_WRITE) == 1 && first(EV_EOI) == trace_n &&
          !stop_requests && !depth);
    connected();
    mask_holds = 0;
    pic_stuck = 1;
    lines[LINE].burst = RDCU_IRQ_BURST - 1;
    CHECK("a line that no mask closes gets no EOI, and USB is ended",
          dispatch(HANDLE) == 1 && !line_masked[LINE] && !eois && stop_requests == 1 && !depth);

    /* A literal: each dispatch may nest on Windows 3.1's ring 0 stack. */
    connected();
    for (i = 0; i < 8; ++i)
        (void)dispatch(HANDLE);
    CHECK("a storm nobody claims masks the line within 8 dispatches",
          lines[LINE].state == LINE_MASKED && line_masked[LINE]);

    connected();
    for (i = 1; i < RDCU_IRQ_UNCLAIMED; ++i)
        (void)dispatch(HANDLE);
    CHECK("unclaimed dispatches below the limit keep the line", lines[LINE].state == LINE_CONNECTED);
    pending[0] = 1;
    (void)dispatch(HANDLE);
    CHECK("a claim starts the unclaimed count again", lines[LINE].state == LINE_CONNECTED);
    for (i = 1; i < RDCU_IRQ_UNCLAIMED; ++i)
        (void)dispatch(HANDLE);
    CHECK("unclaimed dispatches below the limit keep the line", lines[LINE].state == LINE_CONNECTED);
    (void)dispatch(HANDLE);
    CHECK("an unclaimed storm masks the line", lines[LINE].state == LINE_MASKED && line_masked[LINE]);

    connected();
    for (i = 1; i < 3 * RDCU_IRQ_BURST; ++i) {
        pending[0] = 1;
        (void)dispatch(HANDLE);
        if (i % (RDCU_IRQ_BURST - 1) == 0)
            rdcu_irq_poll(&ctls[1]);
    }
    CHECK("a busy line that lets the pump run stays", lines[LINE].state == LINE_CONNECTED);
    connected();
    for (i = 0; i < RDCU_IRQ_BURST; ++i) {
        pending[0] = 1;
        (void)dispatch(HANDLE);
    }
    CHECK("a claimed storm that starves the pump masks the line",
          lines[LINE].state == LINE_MASKED && line_masked[LINE]);
}

static void faults(void)
{
    connected();
    terminal = stop_pending = 1;
    pending[0] = 1;
    CHECK("a dispatch once USB has ended touches no controller",
          dispatch(HANDLE) && !count(EV_INT) && first(EV_MASK) == 1 && line_masked[LINE]);

    connected();
    stop_pending = 1;
    over_the_limit();
    clear_trace();
    rdcu_irq_poll(&ctls[1]);
    CHECK("a stop polls the entries of a line a dispatch masked",
          interrupts[1] == 1 && lines[LINE].handler == 3);
    rdcu_irq_reconcile();
    CHECK("the stop's own phase owns NONE", !count(EV_NONE));

    connected();
    flags = 0;
    rdcu_irq_settle();
    CHECK("settle masks the line in any context", count(EV_MASK) == 1 && line_masked[LINE] && !flags);
    flags = IF_ON;
    CHECK("settle masks without claiming the NONE proof", !rdcu_irq_proved(&hosts[0]));

    reset();
    (void)rdcu_irq_plan(&offer);
    rdcu_irq_settle();
    CHECK("settle leaves a line that was never virtualized alone", !trace_n);
}

static void stops(void)
{
    connected();
    stop_pending = 1;
    pending[0] = 1;
    (void)dispatch(HANDLE);
    logged[0] = 0;
    clear_trace();
    CHECK("the first controller's disconnect succeeds", rdcu_irq_disconnect(&hosts[0]) == RDCU_OK);
    CHECK("the line stays served while another controller is on it",
          !count(EV_MASK) && lines[LINE].handler == 2 && !rdcu_irq_proved(&hosts[0]));
    CHECK("the last controller's disconnect proves the mask", rdcu_irq_disconnect(&hosts[1]) == RDCU_OK);
    CHECK("the last disconnect masks and verifies",
          first(EV_MASK) == 1 && first(EV_READ) == 2 && line_masked[LINE]);
    CHECK("the claimed interrupts are logged at the end", !strcmp(logged, "USB interrupts served, ended: 1\n"));
    CHECK("a masked line with every NONE proved carries its proof",
          rdcu_irq_proved(&hosts[0]) && rdcu_irq_proved(&hosts[1]));
    clear_trace();
    CHECK("a late dispatch leaves the proof",
          dispatch(HANDLE) && !count(EV_INT) && line_masked[LINE] && rdcu_irq_proved(&hosts[0]));
    /* A VMM write opens the quiet line after the proof; no dispatch follows. */
    line_masked[LINE] = 0;
    CHECK("a quiet line opened after its proof loses the proof", !rdcu_irq_proved(&hosts[0]));

    connected();
    stop_pending = 1;
    mask_holds = 0;
    CHECK("the first controller's disconnect succeeds", rdcu_irq_disconnect(&hosts[0]) == RDCU_OK);
    CHECK("a disconnect without a verified mask fails", rdcu_irq_disconnect(&hosts[1]) == RDCU_E_FAILED);
    CHECK("a mask the PIC does not hold is reported unproved", !rdcu_irq_proved(&hosts[1]));

    connected();
    flags = 0;
    CHECK("disconnect needs clean control", rdcu_irq_disconnect(&hosts[0]) == RDCU_E_REFUSED);
    flags = IF_ON;

    reset();
    (void)rdcu_irq_plan(&offer);
    start(0);
    stop_pending = 1;
    CHECK("a line left before it connected is masked and proved",
          rdcu_irq_disconnect(&hosts[0]) == RDCU_OK && rdcu_irq_proved(&hosts[0]) && line_masked[LINE]);
}

static void foreign(void)
{
    reset();
    refuse_virtualize = 1;
    (void)rdcu_irq_plan(&offer);
    start(0);
    start(1);
    rdcu_irq_reconcile();
    CHECK("a foreign VxD's line stays polled and untouched",
          count(EV_VIRT) == 1 && trace_n == 1 && lines[LINE].state == LINE_OFF &&
          started_mode[0] == RDCU_IRQ_NONE && started_mode[1] == RDCU_IRQ_NONE);
    CHECK("a line VPICD refuses is logged once", !strcmp(logged, "USB interrupts refused by VPICD, polling, IRQ 11\n"));
    clear_trace();
    rdcu_irq_poll(&ctls[0]);
    CHECK("a foreign VxD's line keeps the poll path",
          interrupts[0] == 1 && deferrals == 1 && rdcu_irq_proved(&hosts[0]));
    rdcu_irq_reconcile();
    CHECK("a refused line is not tried again", count(EV_VIRT) == 0);
    clear_trace();
    CHECK("a polled row needs no disconnect", rdcu_irq_disconnect(&hosts[0]) == RDCU_OK && !trace_n);
}

static void kept_in_service(void)
{
    connected();
    mask_holds = 0;
    pic_stuck = 1;
    lines[LINE].burst = RDCU_IRQ_BURST - 1;
    (void)dispatch(HANDLE);
    stop_pending = 1;
    (void)rdcu_irq_disconnect(&hosts[0]);
    CHECK("no EOI while a controller on the open line may still interrupt", !eois);
    CHECK("an open line is not proved closed", rdcu_irq_disconnect(&hosts[1]) != RDCU_OK);
    CHECK("the stop ends the interrupt of a line that no mask closed", eois == 1 && !wrong_handle);
    rdcu_irq_settle();
    CHECK("the interrupt kept in service is ended once", eois == 1);
    connected();
    mask_holds = 0;
    pic_stuck = 1;
    lines[LINE].burst = RDCU_IRQ_BURST - 1;
    (void)dispatch(HANDLE);
    flags = 0;
    rdcu_irq_settle();
    CHECK("the fence ends the interrupt of a line that no mask closed", eois == 1 && !wrong_handle && !flags);
    flags = IF_ON;
}

int main(void)
{
    plans();
#if RDCU_VMM_TARGET == 0x030A
    connects();
    polls();
    dispatches();
    faults();
    stops();
    kept_in_service();
    foreign();
    puts("irq model: plan, connect order, poll exclusion, dispatch, limits, end, proof and foreign VxD");
#else
    (void)connects;
    (void)polls;
    (void)dispatches;
    (void)kept_in_service;
    (void)faults;
    (void)stops;
    (void)foreign;
    puts("irq model: Windows 3.0 plans no line");
#endif
    return 0;
}
