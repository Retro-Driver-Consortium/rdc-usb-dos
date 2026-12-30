/* rdcutb.c - RDCUCORE.BIN: the connection managers of the Thunderbolt and
   USB4 host interfaces, each a handle of rdc-usb-core's rdcutbt.h on this
   host (design record 0034, sections 2, 3.2, 4 and 11.2; roadmap tasks
   10.1 to 10.3; questions 920 to 928): the host interfaces found in the
   scan and logged, a handle made for each and its start asked from the
   boot loop, its calls from the timer entry on a work context of its own,
   the asks and their ends, the power gate, the actions given to the hot
   plug, the suspend and the resume, the stop and the teardown, and what a
   stopped instance hands the next; an ASM4242's platform handover
   (rdcuosc.c) run on its work context before its start is asked (section
   11.5; question 959).

   Written new in rdc-usb-dos; not from WINUSB. Compiled with rdc-usb-core's
   src/include and src/usb4 and not with src/dos, as rdcutsv.c is (question
   873); the seam's side reaches it through rdcuplt.h. Built also for the
   build host against tests/dos-host/tbmodel.c, whose models stand for
   rdcuplt.h.

   Every function runs inside a call into the image: 32-bit, flat,
   interrupts off, one call at a time. */
#include "rdcutsv.h"
#include "rdcutbd.h"
#include "rdcutbn.h"                    /* src/common: the view's converter (lane D6) */
#include <cm_vals.h>

#define TB_MAX          RDCU_TBD_HOSTS_MAX
#define TB_BAR_MAX      0x100000UL      /* the most of BAR0 mapped: 1 MB (question 922) */

/* A handle's state (question 920) */
#define H_NONE          0u              /* no handle */
#define H_LIVE          1u              /* made; its start asked, ended, or a resume ended */
#define H_SUSPENDED     2u              /* its suspend ended */
#define H_GONE          3u              /* torn down, or never made */

#define ASK_BIT(k)      (1UL << (k))

struct tb {
    RDCU_TSV_HOST host;                 /* rdcutsv.h's handle, given as RDCU_HOST * */
    RDCU_TBT *tbt;
    struct rdcu_ctx *ctx;
    RDCU_TBT_NEEDS needs;
    RDCU_TBT_START st;
    RDCU_SETTING set[RDCU_TBT_SET_COUNT];
    RDCU_TBT_CARRY carry;               /* what the last instance on the function handed on */
    unsigned long loc, id, cls, subsys, bar, len;
    const char *name;                   /* the name rdc-usb-core's table gives it */
    unsigned state;
    unsigned long owed;                 /* the asks whose end is not read: ASK_BIT(kind) */
    unsigned long want;                 /* the ask to make next, RDCU_TBT_ASK_*; 0 none */
    unsigned gate;                      /* the power gate: an ask's pass begun, not ended (section 3.2) */
    unsigned stop_asked, stop_ended;
    unsigned down;                      /* a suspend or stop asked of it, not ended */
    unsigned again;                     /* made anew at the next start: stopped for Windows' start */
    unsigned up_owed;                   /* a start came before its suspend or stop ended */
    unsigned up_failed;                 /* its last resume failed, its teardown not ended (rdcu_tb_up_done) */
    unsigned handover;                  /* its last stop asked was for Windows, which the tunnels outlive */
    unsigned osc;                       /* the ASM4242's handover owed before the start is asked (question 959) */
    struct rdcu_osc oscr;               /* its outcome */
    RDCU_U32 nb;                        /* RdcuTbtWork's *not_before */
    unsigned long calls, parks, passes, actions, starts;
};

static struct tb tb[TB_MAX];
static unsigned ntb;
static unsigned boot_want;              /* rdcu_tb_boot: the starts to be asked */
static struct rdcu_tbd tbd;

/* the actions to the hot plug (lane D4; record 0034, section 4.2) */
rdcu_tb_act_fn rdcu_tb_act = rdcu_hp_act;

/* ---- the log: a line of text and numbers, into the buffered log ---- */

struct ln {
    char b[150];
    unsigned n;
};

static void ls(struct ln *l, const char *s)
{
    while (*s && l->n < sizeof(l->b) - 1) l->b[l->n++] = *s++;
    l->b[l->n] = 0;
}

static void lx(struct ln *l, unsigned long v, unsigned digits)
{
    static const char hex[] = "0123456789abcdef";
    while (digits--) {
        if (l->n < sizeof(l->b) - 1) l->b[l->n++] = hex[(v >> (4 * digits)) & 15];
    }
    l->b[l->n] = 0;
}

static void lu(struct ln *l, unsigned long v)
{
    char d[12];
    unsigned k = 0;
    do {
        d[k++] = (char)('0' + v % 10);
        v /= 10;
    } while (v != 0 && k < sizeof(d));
    while (k && l->n < sizeof(l->b) - 1) l->b[l->n++] = d[--k];
    l->b[l->n] = 0;
}

static void lloc(struct ln *l, unsigned long loc)
{
    lx(l, loc >> 8, 2);
    ls(l, ":");
    lx(l, (loc >> 3) & 31, 2);
    ls(l, ".");
    lu(l, loc & 7);
}

static void lhead(struct ln *l, const struct tb *t)
{
    l->n = 0;
    l->b[0] = 0;
    ls(l, "dos: tbt: ");
    lloc(l, t->loc);
    ls(l, ": ");
}

static void say(struct ln *l)
{
    (void)rdcu_plt_log(l->b);
}

static void say1(const struct tb *t, const char *what, unsigned long v)
{
    struct ln l;
    lhead(&l, t);
    ls(&l, what);
    if (v != 0xFFFFFFFFUL) {
        ls(&l, " ");
        lx(&l, v, 8);
    }
    say(&l);
}

/* ---- the scan (task 10.1; record 0034, section 2) ---- */

static unsigned long cfg_dword(void *ctx, unsigned long loc, unsigned off)
{
    (void)ctx;
    return rdcu_plt_cfg_read(loc, off, 4);
}

void rdcu_tb_scan(const unsigned long *locs, unsigned n, unsigned long missed)
{
    static const char *const why[3] = { "served", "BAR0 above 4 GB: left alone", "BAR0 holds no memory address: left alone" };
    struct ln l;
    unsigned i, k, np;
    unsigned long ports[RDCU_TBD_PORTS_MAX];
    if (rdcu_tb_notb || rdcu_tb_notbpcie || rdcu_tb_notbusb || rdcu_tb_pcihp) {
        l.n = 0;
        ls(&l, "dos: tbt: switches:");
        if (rdcu_tb_notb) ls(&l, " /NOTB");
        if (rdcu_tb_notbpcie) ls(&l, " /NOTBPCIE");
        if (rdcu_tb_notbusb) ls(&l, " /NOTBUSB");
        if (rdcu_tb_pcihp) ls(&l, " /PCIHP");
        say(&l);
    }
    rdcu_tbd_scan(&tbd, locs, n, cfg_dword, 0);
    ntb = 0;
    for (i = 0; !rdcu_tb_notb && i < tbd.nhosts; i++) {
        const struct rdcu_tbd_host *h = &tbd.host[i];
        l.n = 0;
        ls(&l, "dos: tbt: host interface at ");
        lloc(&l, h->loc);
        ls(&l, " (");
        lx(&l, h->id & 0xFFFFUL, 4);
        ls(&l, ":");
        lx(&l, h->id >> 16, 4);
        ls(&l, ", class ");
        lx(&l, h->cls, 6);
        ls(&l, ", ");
        ls(&l, h->name != 0 ? h->name : "?");
        ls(&l, "): ");
        ls(&l, why[h->why < 3 ? h->why : 0]);
        say(&l);
        if (h->why != RDCU_TBD_OK) continue;
        {
            unsigned char *z = (unsigned char *)&tb[ntb];
            unsigned long k;
            for (k = 0; k < (unsigned long)sizeof(tb[ntb]); k++) z[k] = 0;
        }
        tb[ntb].loc = h->loc;
        tb[ntb].id = h->id;
        tb[ntb].cls = h->cls;
        tb[ntb].subsys = h->subsys;
        tb[ntb].name = h->name;
        tb[ntb].bar = h->bar0;
        tb[ntb].state = H_NONE;
        ntb++;
    }
    if (!rdcu_tb_notb && tbd.seen_hosts > tbd.nhosts) {
        l.n = 0;
        ls(&l, "dos: tbt: ");
        lu(&l, tbd.seen_hosts - tbd.nhosts);
        ls(&l, " host interface(s) past the first 4: left alone");
        say(&l);
    }
    l.n = 0;
    ls(&l, "dos: tbt: ");
    lu(&l, tbd.seen_ports);
    ls(&l, " hot plug capable port(s) found");
    say(&l);
    /* the hot plug's grant, WINUSB 1.2's rule (record 0034, section 5;
       rdcutbd.c): every such port when a host interface is served, or with
       /PCIHP; none with /NOTB and no /PCIHP */
    np = rdcu_tbd_grant(&tbd, rdcu_tb_pcihp, rdcu_tb_notb, ports);
    /* design record 0052, section 4: the NVMe side's survey, before the grant
       and before any handle is made; a host interface above a port it keeps
       out gets no handle for the run, as /NOTB leaves one */
    if (rdcu_nv_side != 0) {
        /* judged whole only with every function and every such port in it */
        np = rdcu_nv_side->survey(locs, n, ports, np, missed == 0 && tbd.seen_ports <= tbd.nports);
        for (i = k = 0; i < ntb; i++) {
            if (rdcu_nv_side->cm_off(tb[i].loc)) {
                say1(&tb[i], "no handle for the run: held back by the NVMe survey, for the reason logged above", 0xFFFFFFFFUL);
                continue;
            }
            if (k != i) tb[k] = tb[i];
            k++;
        }
        ntb = k;
    }
    rdcu_hp_ports(ports, np);
}

unsigned long rdcu_tb_host_loc(unsigned i)
{
    return i < ntb ? tb[i].loc : 0xFFFFFFFFUL;
}

/* ---- a handle made (questions 922 and 926) ---- */

/* BAR0's size by the probe of the PCI Local Bus Specification 3.0, section
   6.2.5.1: all ones written with the function's memory decoding off, read
   back, the address and the Command register written back. 0 where it
   decodes nothing. Memory decoding is left on: the connection manager
   reads its registers through it, and turns bus mastering on itself. */
static unsigned long bar_size(struct tb *t)
{
    unsigned long cmd = rdcu_plt_cfg_read(t->loc, 4, 2), b0 = rdcu_plt_cfg_read(t->loc, 0x10, 4), rb, size;
    rdcu_plt_cfg_write(t->loc, 4, 2, cmd & ~2UL);
    rdcu_plt_cfg_write(t->loc, 0x10, 4, 0xFFFFFFFFUL);
    rb = rdcu_plt_cfg_read(t->loc, 0x10, 4);
    rdcu_plt_cfg_write(t->loc, 0x10, 4, b0);
    rdcu_plt_cfg_write(t->loc, 4, 2, cmd | 2UL);
    if (!(cmd & 2UL)) say1(t, "its memory decoding turned on, Command was", cmd);
    rb &= ~0xFUL;
    if (rb == 0) return 0;
    size = (~rb + 1UL) & 0xFFFFFFFFUL;
    return size;
}

static void settings(struct tb *t)
{
    static const unsigned char cm[8] = { CM_VAL_MODE, CM_VAL_APPROVE, CM_VAL_POLL_IDLE_MS, CM_VAL_CMD_TIMEOUT_MS,
                                         CM_VAL_APPROVE_TIMEOUT_MS, CM_VAL_USB3_TUNNEL, CM_VAL_LANE_BONDING,
                                         CM_VAL_PREOS_CLEANUP };
    RDCU_U32 i;
    for (i = 0; i < RDCU_TBT_SET_COUNT; i++) {
        t->set[i].Id = i;
        t->set[i].State = RDCU_SET_ABSENT;
        t->set[i].Value = i < 8 ? (RDCU_U32)CmValueDefault(cm[i]) : 0;
    }
    if (rdcu_tb_notbusb) t->set[RDCU_TBT_SET_USB3_TUNNEL].Value = 0;
    t->set[RDCU_TBT_SET_ASM_PCIE7].Value = CM_ASM_PCIE7_DEFAULT;
    t->set[RDCU_TBT_SET_USB4_V2].Value = CM_USB4_V2_DEFAULT;
    t->set[RDCU_TBT_SET_GEN4_RECOVERY].Value = CM_GEN4_ELR_DEFAULT;
    t->set[RDCU_TBT_SET_SLEEP_ENTRY].Value = CM_SLEEP_ENTRY_DEFAULT;
    /* the table's version 2 (contract 0.17): the core takes a value of 0 as
       no PCI Express tunnel whatever the state, so its default is written
       here, and 0 only for /NOTBPCIE (record 0034, section 11.7; question
       968) */
    t->set[RDCU_TBT_SET_PCIE_TUNNEL].Value = rdcu_tb_notbpcie ? 0 : RDCU_TBT_SET_PCIE_TUNNEL_DEFAULT;
}

static void ask_start(struct tb *t);

/* The handle made and its start asked, with the block the instance before
   handed on (its word 0 zero for none) */
static void make(struct tb *t)
{
    volatile void *regs;
    struct ln l;
    t->tbt = RDCU_NULL;
    t->ctx = 0;
    t->owed = t->want = 0;
    t->gate = t->stop_asked = t->stop_ended = t->down = t->up_owed = t->osc = 0;
    t->state = H_GONE;
    t->nb = 0;
    t->len = bar_size(t);
    if (t->len == 0) {
        say1(t, "BAR0 decodes nothing: no connection manager", 0xFFFFFFFFUL);
        return;
    }
    regs = rdcu_plt_map(t->bar, t->len < TB_BAR_MAX ? t->len : TB_BAR_MAX);
    if (regs == 0) {
        say1(t, "BAR0 not mapped: no connection manager; at", t->bar);
        return;
    }
    rdcu_tsv_init(RDCU_TSV_H(&t->host), RDCU_TSV_CM, (RDCU_U32)t->loc, 0);
    if (RdcuTbtCreate(RDCU_TSV_H(&t->host), &t->tbt, &t->needs) != RDCU_OK || t->tbt == RDCU_NULL) {
        say1(t, "its state not made: no connection manager", 0xFFFFFFFFUL);
        t->tbt = RDCU_NULL;
        return;
    }
    t->ctx = rdcu_ctx_new(t->needs.WorkStackBytes);
    if (t->ctx == 0) {
        (void)RdcuTbtDestroy(t->tbt);   /* allowed before any ask */
        t->tbt = RDCU_NULL;
        say1(t, "no work stack of the bytes asked: no connection manager", t->needs.WorkStackBytes);
        return;
    }
    t->host.Ctx = t->ctx;
    lhead(&l, t);
    ls(&l, "handle made: BAR0 ");
    lx(&l, t->bar, 8);
    ls(&l, ", ");
    lu(&l, t->len / 1024);
    ls(&l, " KB; work stack ");
    lu(&l, t->needs.WorkStackBytes);
    ls(&l, " bytes, longest run ");
    lu(&l, t->needs.LongestRunUs);
    ls(&l, " us, stop's run ");
    lu(&l, t->needs.StoppingRunUs);
    ls(&l, " us");
    say(&l);
    settings(t);
    t->st.Version = RDCU_CONTRACT_VERSION;
    t->st.Size = sizeof(t->st);
    t->st.Id.Vendor = t->id & 0xFFFFUL;
    t->st.Id.Device = t->id >> 16;
    t->st.Id.Class = t->cls;
    t->st.Id.Revision = rdcu_plt_cfg_read(t->loc, 8, 1);
    t->st.Subsystem = t->subsys;
    t->st.Bar0.Base = regs;
    t->st.Bar0.Length = t->len < TB_BAR_MAX ? t->len : TB_BAR_MAX;
    t->st.Bar0.Kind = RDCU_WINDOW_MEMORY;
    t->st.Bar0.Port = 0;
    t->st.Settings = t->set;
    t->st.SettingCount = RDCU_TBT_SET_COUNT;
    t->st.SettingsVersion = RDCU_TBT_SET_TABLE_VERSION;
    t->st.ClockResolutionMs = RDCU_TSV_CLOCK_RES_MS;
    t->st.FineRate = rdcu_tsv_fine_rate();
    t->st.Carry = t->carry.Word[0] != 0 ? &t->carry : RDCU_NULL;
    if (t->st.Carry != RDCU_NULL) say1(t, "its start given what the instance before handed on", 0xFFFFFFFFUL);
    t->state = H_LIVE;
    t->starts++;
    /* an ASM4242 is sent the platform's handover first, on its work context,
       its start asked when that call has ended (rdcuosc.c; question 959) */
    t->osc = (unsigned)rdcu_osc_wanted(t->id);
    if (t->osc) {
        say1(t, "its start held for the ASM4242's handover", 0xFFFFFFFFUL);
        return;
    }
    ask_start(t);
}

static void ask_start(struct tb *t)
{
    if (RdcuTbtAsk(t->tbt, RDCU_TBT_ASK_START, &t->st) == RDCU_OK) {
        t->owed |= ASK_BIT(RDCU_TBT_ASK_START);
        /* the ask copied the block: this host's copy is spent (rdcutbt.h, the carry) */
        t->carry.Word[0] = 0;
    } else {
        say1(t, "its start refused: stopped", 0xFFFFFFFFUL);
        t->want = RDCU_TBT_ASK_STOP;
    }
}

/* ---- the ends, the actions and the teardown ---- */

static const char *ask_name(RDCU_U32 k)
{
    static const char *const n[5] = { "?", "start", "suspend", "resume", "stop" };
    return n[k < 5 ? k : 0];
}

static void ended(struct tb *t, RDCU_U32 k, RDCU_STATUS s, const RDCU_TBT_STARTED *st)
{
    struct ln l;
    lhead(&l, t);
    ls(&l, ask_name(k));
    ls(&l, " ended: ");
    lx(&l, (unsigned long)s, 8);
    if (k == RDCU_TBT_ASK_START && s == RDCU_OK) {
        static const char *const kn[3] = { "no connection manager", "the firmware's", "the software one" };
        ls(&l, ", ");
        ls(&l, kn[st->Kind < 3 ? st->Kind : 0]);
        ls(&l, " (inert ");
        lu(&l, st->Inert);
        ls(&l, ", reason ");
        lu(&l, st->Reason);
        ls(&l, ", USB4 ports ");
        lu(&l, st->Ports);
        ls(&l, ")");
    }
    say(&l);
    if (s == RDCU_E_CANCELLED) return;          /* replaced by the stop: nothing done */
    switch (k) {
    case RDCU_TBT_ASK_START:
        /* a failed start polls nothing and is stopped and destroyed (rdcutbt.h, RdcuTbtEnded) */
        if (s != RDCU_OK) t->want = RDCU_TBT_ASK_STOP;
        break;
    case RDCU_TBT_ASK_SUSPEND:
        t->state = H_SUSPENDED;
        /* a stop asked meanwhile keeps it down until its teardown */
        if (!t->stop_asked && t->want != RDCU_TBT_ASK_STOP) t->down = 0;
        break;
    case RDCU_TBT_ASK_RESUME:
        t->state = H_LIVE;
        if (s != RDCU_OK && s != RDCU_E_BUSY) {
            t->want = RDCU_TBT_ASK_STOP;    /* it does not run */
            t->up_failed = 1;
        }
        break;
    case RDCU_TBT_ASK_STOP:
        t->stop_ended = 1;
        break;
    }
}

static void ends(struct tb *t)
{
    RDCU_U32 k;
    RDCU_STATUS s;
    RDCU_TBT_STARTED st;
    for (k = RDCU_TBT_ASK_START; k <= RDCU_TBT_ASK_STOP; k++) {
        if (!(t->owed & ASK_BIT(k))) continue;
        s = RDCU_E_FAILED;
        st.Kind = st.Inert = st.Reason = st.Ports = 0;
        if (!RdcuTbtEnded(t->tbt, k, &s, &st)) continue;
        t->owed &= ~ASK_BIT(k);
        ended(t, k, s, &st);
    }
}

/* the actions, after a call that was not parked (rdcutbt.h, RdcuTbtNextAction) */
static void drain(struct tb *t)
{
    static const char *const an[5] = { "?", "a PCI Express tunnel up", "a PCI Express tunnel down",
                                       "every tunnel port changed", "a router below depth 1 left" };
    RDCU_TBT_ACTION a;
    struct ln l;
    while (RdcuTbtNextAction(t->tbt, &a)) {
        t->actions++;
        lhead(&l, t);
        ls(&l, an[a.Kind < 5 ? a.Kind : 0]);
        ls(&l, ", port ");
        lu(&l, a.Port);
        ls(&l, ", flags ");
        lx(&l, a.Flags, 2);
        if (a.MapValid) {
            ls(&l, ", bridge ");
            lloc(&l, a.MapRid);
        }
        say(&l);
        if (rdcu_tb_act != 0)
            /* a chained router's tunnel gone leaves the host's own tunnel, whose
               port the action carries (rdcutbt.h, Kid; a firmware's by Depth, with
               no port), standing: told as a router left */
            rdcu_tb_act((unsigned)(t - tb),
                        a.Kind == RDCU_TBT_ACT_DOWN && (a.Kid != 0 || a.Depth > 1) ? RDCU_TBT_ACT_DEEP : a.Kind, a.Flags,
                        a.Port, a.MapValid ? 1 : 0, a.MapRid);
    }
}

/* rdcutbt.h, RdcuTbtDestroy: the publisher of asks quiesced (this file
   alone asks, and asks nothing once the stop is asked), RdcuTbtWork called
   until it answered idle with the stop ended, every end read; then what it
   hands on, the state freed, its work stack after it */
static void teardown(struct tb *t)
{
    RDCU_TBT_CARRY c;
    RDCU_U32 i;
    if (RdcuTbtCarry(t->tbt, &c) == RDCU_OK)
        for (i = 0; i < RDCU_TBT_CARRY_WORDS; i++) t->carry.Word[i] = c.Word[i];
    if (RdcuTbtDestroy(t->tbt) != RDCU_OK) {
        say1(t, "not destroyed yet", 0xFFFFFFFFUL);
        return;
    }
    t->tbt = RDCU_NULL;
    if (!rdcu_ctx_free(t->ctx)) say1(t, "its work stack not given back", 0xFFFFFFFFUL);
    t->ctx = 0;
    t->state = H_GONE;
    t->down = 0;
    /* the tunnels it made are not known to stand: no path it named kept. But
       one stopped for Windows hands them on, and the next instance keeps a
       standing tunnel without naming it again: there the names stay, until it
       says one is down */
    if (!(t->handover && !t->up_failed && t->carry.Word[0] != 0) &&
        rdcu_nv_side != 0 && rdcu_nv_side->unnamed != 0)
        rdcu_nv_side->unnamed((unsigned)(t - tb), 0xFFFFFFFFUL);
    t->up_failed = 0;                   /* nothing of it left to wait for: an NVMe start judged anew by its port */
    say1(t, t->carry.Word[0] != 0 ? "torn down; what it handed on kept" : "torn down", 0xFFFFFFFFUL);
}

/* ---- one handle's turn in a timer call (questions 920 and 921) ---- */

static unsigned long work_fn(void *a)
{
    struct tb *t = (struct tb *)a;
    return RdcuTbtWork(t->tbt, &t->nb);
}

/* a start that came while its suspend or stop went on, taken up at the end */
static void settle(struct tb *t)
{
    if (!t->up_owed || t->down) return;
    t->up_owed = 0;
    if (t->state == H_SUSPENDED && t->want == 0) t->want = RDCU_TBT_ASK_RESUME;
    else if (t->state == H_GONE && t->again) {
        t->again = 0;
        make(t);
    }
}

static void asks(struct tb *t)
{
    RDCU_STATUS s;
    if (t->want == RDCU_TBT_ASK_STOP) {
        /* a stop may be asked at any time and wins (rdcutbt.h, RdcuTbtAsk) */
        if (!t->stop_asked) {
            (void)RdcuTbtAsk(t->tbt, RDCU_TBT_ASK_STOP, RDCU_NULL);
            t->stop_asked = 1;
            t->owed |= ASK_BIT(RDCU_TBT_ASK_STOP);
        }
        t->want = 0;
        return;
    }
    /* any other only between passes, the last ask's end read (the gate,
       record 0034, section 3.2; rdcutbt.h: one at a time) */
    if (t->want == 0 || t->stop_asked || t->gate || t->owed != 0 || rdcu_ctx_parked(t->ctx)) return;
    s = RdcuTbtAsk(t->tbt, t->want, RDCU_NULL);
    if (s == RDCU_OK) {
        t->owed |= ASK_BIT(t->want);
    } else {
        say1(t, ask_name(t->want), 0xFFFFFFFFUL);
        say1(t, "the ask refused", (unsigned long)s);
        if (t->want == RDCU_TBT_ASK_SUSPEND) t->down = 0;   /* nothing to wait for */
    }
    t->want = 0;
}

/* ---- the ASM4242's handover before the start (rdcuosc.c; question 959) ---- */

static void osc_sleep(void *a, unsigned long ms)
{
    (void)RdcuSvcSleep(RDCU_TSV_H(&((struct tb *)a)->host), (RDCU_U32)ms);
}

static unsigned long osc_fn(void *a)
{
    struct tb *t = (struct tb *)a;
    rdcu_osc_run(t->loc, osc_sleep, t, &t->oscr);
    return 0;
}

/* Its call on the handle's context, parked and resumed as a work call is;
   nothing is asked of the handle meanwhile. Once it has ended the start is
   asked, or, where a stop came meanwhile, the handle, never asked anything,
   is destroyed (allowed before any ask, rdcutbt.h) and what the instance
   before handed on is kept for the next. */
static void osc_turn(struct tb *t)
{
    unsigned long r = 0;
    int k;
    if (rdcu_ctx_parked(t->ctx) && !t->host.Wake &&
        (RDCU_I32)((RDCU_U32)rdcu_plt_ms() - (RDCU_U32)rdcu_ctx_not_before(t->ctx)) < 0)
        return;
    t->host.Wake = 0;
    t->calls++;
    k = rdcu_ctx_run(t->ctx, osc_fn, t, &r);
    if (k == RDCU_CTX_PARKED) {
        t->parks++;
        return;
    }
    if (k != RDCU_CTX_DONE) {
        say1(t, "its call refused", (unsigned long)k);
        return;
    }
    t->osc = 0;
    if (t->want != RDCU_TBT_ASK_STOP) {
        ask_start(t);
        return;
    }
    t->want = 0;
    (void)RdcuTbtDestroy(t->tbt);
    t->tbt = RDCU_NULL;
    if (!rdcu_ctx_free(t->ctx)) say1(t, "its work stack not given back", 0xFFFFFFFFUL);
    t->ctx = 0;
    t->state = H_GONE;
    t->down = 0;
    say1(t, "stopped before its start was asked: torn down", 0xFFFFFFFFUL);
    settle(t);
}

static void turn(struct tb *t)
{
    unsigned long r = 0;
    int parked, k;
    RDCU_U32 now;
    if (t->state == H_NONE) return;
    settle(t);
    if (t->state == H_GONE) return;
    if (t->osc) {
        osc_turn(t);
        return;
    }
    asks(t);
    parked = rdcu_ctx_parked(t->ctx);
    now = (RDCU_U32)rdcu_plt_ms();
    if (parked) {
        if (!t->host.Wake && (RDCU_I32)(now - (RDCU_U32)rdcu_ctx_not_before(t->ctx)) < 0) return;
    } else if (!t->host.Wake && t->owed == 0 && (RDCU_I32)(now - t->nb) < 0) {
        return;
    }
    t->host.Wake = 0;
    if (!parked && t->owed != 0) t->gate = 1;
    t->calls++;
    k = rdcu_ctx_run(t->ctx, work_fn, t, &r);
    if (k == RDCU_CTX_PARKED) {
        t->parks++;
        return;
    }
    if (k != RDCU_CTX_DONE) {
        say1(t, "its call refused", (unsigned long)k);
        return;
    }
    t->gate = 0;
    if (r == RDCU_WORK_PASS_DONE) t->passes++;
    ends(t);
    drain(t);
    if (t->stop_ended && r == RDCU_WORK_IDLE && t->owed == 0) {
        teardown(t);
        settle(t);
    }
}

void rdcu_tb_boot(void)
{
    boot_want = 1;
}

int rdcu_tb_starting(void)
{
    unsigned i;
    if (boot_want) return 1;
    for (i = 0; i < ntb; i++)
        if (tb[i].osc || (tb[i].owed & ASK_BIT(RDCU_TBT_ASK_START))) return 1;
    return 0;
}

void rdcu_tb_run(void)
{
    unsigned i;
    rdcu_plt_budget_start();
    if (boot_want) {
        boot_want = 0;
        for (i = 0; i < ntb; i++)
            if (tb[i].state == H_NONE) make(&tb[i]);
        /* the hot plug's handle after them, its turn after theirs (record
           0034, section 3.2) */
        rdcu_hp_boot();
    }
    for (i = 0; i < ntb; i++) turn(&tb[i]);
    rdcu_hp_turn();
}

/* ---- the stop and the start around a suspend, a restart and Windows
   (record 0034, section 4.4; questions 924 and 925) ---- */

void rdcu_tb_down(int how)
{
    unsigned i;
    if (how == RDCU_TB_STARTING) {
        rdcu_hp_forget();
        return;
    }
    /* the hot plug's handle: suspended, or stopped with the controllers it
       gave the seam removed and destroyed (question 942) */
    rdcu_hp_down(how);
    for (i = 0; i < ntb; i++) {
        struct tb *t = &tb[i];
        if (t->state == H_NONE) continue;
        if (t->state == H_GONE) {
            /* one torn down after a failure is made again at the start after this
               stop (question 926) */
            if (how != RDCU_TB_SUSPEND) t->again = 1;
            continue;
        }
        t->up_owed = 0;
        t->handover = how == RDCU_TB_HANDOVER;
        if (how != RDCU_TB_SUSPEND) {
            t->again = 1;
            if (t->stop_asked || t->want == RDCU_TBT_ASK_STOP) continue;
            t->want = RDCU_TBT_ASK_STOP;
            t->down = 1;
        } else {
            if (t->want == RDCU_TBT_ASK_RESUME) {
                t->want = 0;            /* not asked yet: it stays suspended */
                continue;
            }
            if (t->owed & ASK_BIT(RDCU_TBT_ASK_RESUME)) {
                /* a resume on its way: suspended again after it */
                if (t->want == 0) {
                    t->want = RDCU_TBT_ASK_SUSPEND;
                    t->down = 1;
                }
                continue;
            }
            if (t->state == H_SUSPENDED || t->stop_asked || t->want != 0 ||
                (t->owed & ASK_BIT(RDCU_TBT_ASK_SUSPEND)))
                continue;
            t->want = RDCU_TBT_ASK_SUSPEND;
            t->down = 1;
        }
    }
}

int rdcu_tb_down_done(void)
{
    unsigned i;
    for (i = 0; i < ntb; i++)
        if (tb[i].down) return 0;
    return rdcu_hp_down_done();
}

void rdcu_tb_up(void)
{
    unsigned i;
    for (i = 0; i < ntb; i++) {
        struct tb *t = &tb[i];
        if (t->state == H_NONE) continue;
        if (t->want == RDCU_TBT_ASK_SUSPEND) {
            /* not asked yet: nothing to undo */
            t->want = 0;
            t->down = 0;
            continue;
        }
        t->up_owed = 1;
        t->up_failed = 0;
        settle(t);
    }
    rdcu_hp_up();
}

int rdcu_tb_up_done(void)
{
    unsigned i;
    for (i = 0; i < ntb; i++) {
        struct tb *t = &tb[i];
        if (t->state == H_NONE) continue;
        if (t->up_owed || t->up_failed || t->osc || t->want == RDCU_TBT_ASK_RESUME ||
            (t->owed & (ASK_BIT(RDCU_TBT_ASK_RESUME) | ASK_BIT(RDCU_TBT_ASK_START))))
            return 0;
    }
    /* the hot plug's look at every port after the resume not yet made */
    return !rdcu_hp_rescanning();
}

int rdcu_tb_figures(unsigned i, struct rdcu_tb_fig *f)
{
    const struct tb *t;
    if (i >= ntb) return 0;
    t = &tb[i];
    f->state = t->state;
    f->owed = t->owed;
    f->want = t->want;
    f->gate = t->gate;
    f->parked = t->ctx != 0 && rdcu_ctx_parked(t->ctx);
    f->down = t->down;
    f->carry = t->carry.Word[0] != 0;
    f->osc = t->osc;
    f->calls = t->calls;
    f->parks = t->parks;
    f->passes = t->passes;
    f->actions = t->actions;
    f->starts = t->starts;
    f->bar = t->bar;
    f->len = t->st.Bar0.Length;
    return 1;
}

/* ---- the view, RDCU_FN_TBTREE (record 0034, section 7.1; questions 951 to
   955) ---- */

#ifdef RDCU_TBT_VIEW_VERSION
/* the most nodes of a view asked for: far more than tier A holds, so that a
   head that says more is not believed */
#define TB_VIEW_MAX     1024UL

/* host interface t's view, converted: asked first with its head alone for the
   nodes it needs, then into a block of the pool of that size */
static unsigned view_of(struct tb *t, struct rdcu_tbn_host *h, unsigned char *out, unsigned max)
{
    RDCU_TBT_VIEW_HEAD hd;
    RDCU_SIZE got = 0;
    RDCU_STATUS st;
    unsigned long size;
    void *b;
    unsigned n;
    st = RdcuTbtView(t->tbt, &hd, sizeof(hd), &got);
    if (st == RDCU_E_BUSY) {
        h->state = RDCU_TBN_BUSY;
        return rdcu_tbn_convert(0, 0, h, out, max);
    }
    if (st != RDCU_OK || got < sizeof(hd) || hd.HeadBytes != sizeof(hd) ||
        hd.NodeBytes != sizeof(RDCU_TBT_VIEW_NODE) || hd.Needed > TB_VIEW_MAX) {
        h->state = RDCU_TBN_BADVIEW;
        return rdcu_tbn_convert(0, 0, h, out, max);
    }
    size = sizeof(hd) + hd.Needed * (unsigned long)sizeof(RDCU_TBT_VIEW_NODE);
    b = rdcu_plt_alloc(size);
    if (b == 0) {
        h->state = RDCU_TBN_NOROOM;
        return rdcu_tbn_convert(0, 0, h, out, max);
    }
    got = 0;
    st = RdcuTbtView(t->tbt, b, size, &got);
    if (st == RDCU_E_BUSY) h->state = RDCU_TBN_BUSY;
    else if (st != RDCU_OK) h->state = RDCU_TBN_BADVIEW;
    n = rdcu_tbn_convert(st == RDCU_OK ? b : 0, st == RDCU_OK ? got : 0, h, out, max);
    rdcu_plt_free(b);
    return n;
}
#endif

unsigned rdcu_tb_view(void *out, unsigned max)
{
    unsigned i, n = 0;
    for (i = 0; i < ntb; i++) {
        struct tb *t = &tb[i];
        struct rdcu_tbn_host h;
        unsigned char *o = out != 0 && n < max ? (unsigned char *)out + (unsigned long)n * RDCU_TBN_BYTES : 0;
        unsigned m = o != 0 ? max - n : 0;
        h.loc = t->loc;
        h.id = t->id;
        h.name = t->name;
        h.state = RDCU_TBN_WHOLE;
        if (t->tbt == RDCU_NULL || t->state == H_NONE || t->state == H_GONE) {
            h.state = RDCU_TBN_NOHANDLE;
            n += rdcu_tbn_convert(0, 0, &h, o, m);
            continue;
        }
#ifdef RDCU_TBT_VIEW_VERSION
        n += view_of(t, &h, o, m);
#else
        n += rdcu_tbn_convert(0, 0, &h, o, m);     /* the core gives no view: the host alone */
#endif
    }
    return n;
}

int rdcu_tb_shutdown(void)
{
    unsigned i;
    int keep = 0;
    unsigned long cmd;
    for (i = 0; i < ntb; i++) {
        struct tb *t = &tb[i];
        if (t->state == H_NONE || t->state == H_GONE) continue;
        cmd = rdcu_plt_cfg_read(t->loc, 4, 2);
        if (cmd != 0xFFFFUL) rdcu_plt_cfg_write(t->loc, 4, 2, cmd & ~4UL);
        say1(t, "not torn down at the shut down: its bus mastering cleared, the XMS block kept; Command was", cmd);
        keep = 1;
    }
    (void)rdcu_hp_shutdown();           /* no DMA of its own: nothing kept for it */
    return keep;
}
