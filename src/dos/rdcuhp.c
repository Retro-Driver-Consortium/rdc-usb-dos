/* rdcuhp.c - RDCUCORE.BIN: PCI Express hot plug done by the driver on DOS,
   the hot plug's handle of rdc-usb-core's rdcutbt.h (RDCU_PCIHP, over its
   src/usb4/tbt_pcihp.c) on this host (design record 0034, sections 3.2, 4.4,
   5 and 11.4; roadmap task 10.4; questions 937 to 944): the ports granted
   from the scan, the handle made and called from the timer entry after the
   connection managers, the connection managers' actions given to it as
   kicks, its events given to the host's side (rdcu_hp_add, rdcu_hp_stop,
   rdcu_hp_gone in rdcuusbc.c, since design record 0002, section 4.47.4, on
   rdcuhcc.c's table; "the seam" below names that side, which the interim
   seam's form of rdcuusb.c was until then), the host's answers to its stops,
   its suspend and resume, and its destruction at Windows' start, a restart
   and the loader's hand-over with the controllers it gave removed first.

   Written new in rdc-usb-dos; not from WINUSB. Compiled with rdc-usb-core's
   src/include and src/usb4 and not with src/dos, as rdcutsv.c and rdcutb.c
   are (question 873); the seam's side reaches it through rdcuplt.h. Built
   also for the build host against tests/dos-host/hpmodel.c, whose models
   stand for rdcuplt.h and the seam's side.

   Every function runs inside a call into the image: 32-bit, flat,
   interrupts off, one call at a time. */
#include "rdcutsv.h"

void rdcu_stopped_gone(RDCU_U32 bdf);   /* src/common/rdcustop.c, in rdcustor.c */

#define HP_TOLD_MAX     64u             /* twice tbt_pcihp.h's TBT_PCIHP_MAX_TOLD: a removal
                                           kept for the seam beside each placement */
#define CLS_EHCI        0x0C0320UL
#define CLS_OHCI        0x0C0310UL
#define CLS_UHCI        0x0C0300UL
#define CLS_NVME        0x010802UL      /* NVM Express: the NVMe side's (design record 0052, section 4) */
#define HP_SETTLE_MS    1200UL          /* after a kick, before its look counts as made */
#define HP_TRY_MS       500             /* rdc-usb-core's time between two tries of an arrival */
#define HP_LOOK_MS      5000UL          /* the longest a look is waited for */
#define HP_QUIET_MS     1500UL          /* the boot wait goes on this long after the last kick or event (question 941) */
#define HP_ANSWER_MS    60000UL         /* a stop the seam has not answered by then is refused */

typedef char hp_why_numbers[RDCU_HPW_UNWRITTEN == RDCU_PCIHP_STOP_UNWRITTEN && RDCU_HPW_IN_USE == RDCU_PCIHP_STOP_IN_USE &&
                            RDCU_HPW_OTHER == RDCU_PCIHP_STOP_OTHER ? 1 : -1];

/* the handle's state */
#define S_NONE          0u              /* no port granted: no handle */
#define S_LIVE          1u              /* made and called */
#define S_SUSPENDED     2u              /* not called: the controllers are stopped for a suspend */
#define S_DROPPING      3u              /* stopped: the seam removes what it started, then the destruction */
#define S_GONE          4u              /* destroyed, or not made */

struct told {
    RDCU_U32 used, loc, gen, port, id, cls;
    RDCU_U32 start;                     /* given to the seam to start */
    /* refused by a full queue of the seam's, given again at each turn
       (question 939): its start, its stop (not answered until the seam has
       made it), its removal (the entry kept until the seam has it) */
    RDCU_U32 add_owed, stop_owed, stop_gen, gone_owed;
    RDCU_U32 nvme;                      /* given to the NVMe side, not the seam (design record 0052) */
    RDCU_U32 nv_gen;                    /* nvme: the generation it was given with, which the NVMe side knows */
    /* the button's request: a stop asked and not answered, since when; its
       controller stopped for a request and not started again; refused here
       for want of the seam's answer, which names late_gen and may come after
       a later press */
    RDCU_U32 asked, asked_ms, out, late, late_gen;
};

/* the NVMe side (rdcuplt.h): set by rdcunvd.c's rdcu_nv_init; unset, an NVMe
   function placed is left as any function this host does not start */
const struct rdcu_nv_side *rdcu_nv_side;

/* the NVMe side, in the base, gives its entries to this part */
void rdcu_hp_nv(const struct rdcu_nv_side *side)
{
    rdcu_nv_side = side;
}

/* where the events are read: the core's RdcuPciHpEvent; a host test sets
   its own, which may give events the core's model cannot make (a departure
   of an older generation, a stop of an NVMe function) before the core's */
RDCU_BOOL (*rdcu_hp_event_src)(RDCU_PCIHP *hp, RDCU_PCIHP_EVENT *event) = RdcuPciHpEvent;

static struct {
    RDCU_TSV_HOST host;
    RDCU_PCIHP *hp;
    struct rdcu_ctx *ctx;
    RDCU_PCIHP_NEEDS needs;
    RDCU_SETTING set[RDCU_PCIHP_SET_COUNT];
    RDCU_U32 ports[RDCU_PCIHP_PORTS_MAX];
    unsigned nports;
    unsigned state;
    unsigned down;                      /* a suspend or stop asked, not ended */
    unsigned again;                     /* stopped: made anew at the start after it */
    unsigned up_owed;                   /* that start has come */
    unsigned kick_all;                  /* every port looked at, at the next call: after a resume */
    unsigned rescan;                    /* a kick's look not made yet, those after a resume among them */
    RDCU_U32 kick_ms;                   /* the last kick's time */
    RDCU_U32 last_in;                   /* the last one within the time they are waited for */
    RDCU_U32 look_ms;                   /* the first's of those whose looks are not all made yet */
    unsigned taken;                     /* the call under way began after the last kick: it takes every one */
    RDCU_U32 nb;
    RDCU_U32 last_ms;                   /* the last kick or event */
    struct told told[HP_TOLD_MAX];
    RDCU_PCIHP_EVENT pend;              /* an event not yet taken: no entry free (question 939) */
    unsigned pend_valid;
    unsigned long calls, parks, events, placed, started, stops, answers, gones, refused, kicks, lost, makes;
    unsigned long keeps;                /* stops refused */
    unsigned long full;                 /* requests a full queue of the seam's refused, given again */
} h;

/* ---- the log ---- */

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

static void lstart(struct ln *l, const char *what)
{
    l->n = 0;
    l->b[0] = 0;
    ls(l, "dos: pcihp: ");
    ls(l, what);
}

static void say(struct ln *l)
{
    (void)rdcu_plt_log(l->b);
}

static void say1(const char *what, unsigned long v)
{
    struct ln l;
    lstart(&l, what);
    if (v != 0xFFFFFFFFUL) {
        ls(&l, " ");
        lx(&l, v, 8);
    }
    say(&l);
}

/* ---- the grant (record 0034, section 5; question 823) ---- */

void rdcu_hp_ports(const unsigned long *ports, unsigned n)
{
    unsigned i;
    struct ln l;
    unsigned char *z = (unsigned char *)&h;
    unsigned long k;
    /* once a run, from the worker's first pass: nothing before it kept */
    for (k = 0; k < (unsigned long)sizeof(h); k++) z[k] = 0;
    if (n > RDCU_PCIHP_PORTS_MAX) n = RDCU_PCIHP_PORTS_MAX;
    for (i = 0; i < n; i++) h.ports[i] = (RDCU_U32)(ports[i] & 0xFFFFUL);
    h.nports = n;
    h.state = n != 0 ? S_GONE : S_NONE;
    lstart(&l, "");
    lu(&l, n);
    ls(&l, " port(s) granted to the hot plug");
    for (i = 0; i < n && l.n < sizeof(l.b) - 12; i++) {
        ls(&l, i == 0 ? ": " : ", ");
        lloc(&l, h.ports[i]);
    }
    say(&l);
}

/* ---- the handle made (question 937) ---- */

static void make(void)
{
    RDCU_PCIHP_GRANT g;
    RDCU_U32 refused = 0;
    RDCU_STATUS s;
    struct ln l;
    unsigned i;
    if (h.state != S_GONE || h.nports == 0) return;
    h.hp = RDCU_NULL;
    h.down = h.kick_all = h.rescan = h.taken = 0;
    h.nb = 0;
    for (i = 0; i < HP_TOLD_MAX; i++) h.told[i].used = 0;
    h.makes++;
    /* the stack the creation states: RDCU_PCIHP_WORK_STACK_BYTES, known before
       it, so that the context is there for its first call */
    h.ctx = rdcu_ctx_new(RDCU_PCIHP_WORK_STACK_BYTES);
    if (h.ctx == 0) {
        say1("no work stack of the bytes asked: no hot plug", RDCU_PCIHP_WORK_STACK_BYTES);
        return;
    }
    rdcu_tsv_init(RDCU_TSV_H(&h.host), RDCU_TSV_HP, 0, h.ctx);
    if (rdcu_tsv_grant(RDCU_TSV_H(&h.host), h.ports, (RDCU_U32)h.nports) != RDCU_OK) {
        (void)rdcu_ctx_free(h.ctx);
        h.ctx = 0;
        say1("the grant not taken: no hot plug", 0xFFFFFFFFUL);
        return;
    }
    h.set[RDCU_PCIHP_SET_ENABLE].Id = RDCU_PCIHP_SET_ENABLE;
    h.set[RDCU_PCIHP_SET_ENABLE].Value = 1;             /* question 823: the grant says which ports */
    h.set[RDCU_PCIHP_SET_ENABLE].State = RDCU_SET_FOUND;
    g.Version = RDCU_CONTRACT_VERSION;
    g.Size = sizeof(g);
    g.Ports = h.ports;
    g.Count = (RDCU_U32)h.nports;
    g.Settings = h.set;
    g.SettingCount = RDCU_PCIHP_SET_COUNT;
    g.SettingsVersion = RDCU_PCIHP_SET_TABLE_VERSION;
    /* this host's configuration services never wait (mechanism #1), so the
       creation's reads are made here, off the context, as rdcutb.c makes
       RdcuTbtCreate */
    s = RdcuPciHpCreate(RDCU_TSV_H(&h.host), &g, &h.hp, &h.needs, &refused);
    if (s != RDCU_OK || h.hp == RDCU_NULL) {
        h.hp = RDCU_NULL;
        (void)rdcu_ctx_free(h.ctx);
        h.ctx = 0;
        lstart(&l, "its state not made: no hot plug (");
        lx(&l, (unsigned long)s, 8);
        ls(&l, ", port ");
        lu(&l, refused);
        ls(&l, ")");
        say(&l);
        return;
    }
    if (h.needs.WorkStackBytes > RDCU_PCIHP_WORK_STACK_BYTES) {
        (void)RdcuPciHpDestroy(h.hp);   /* nothing started from it yet */
        h.hp = RDCU_NULL;
        (void)rdcu_ctx_free(h.ctx);
        h.ctx = 0;
        say1("a larger work stack stated than given: no hot plug", h.needs.WorkStackBytes);
        return;
    }
    h.state = S_LIVE;
    h.last_ms = (RDCU_U32)rdcu_plt_ms();
    lstart(&l, "handle made over ");
    lu(&l, h.nports);
    ls(&l, " port(s); work stack ");
    lu(&l, h.needs.WorkStackBytes);
    ls(&l, " bytes");
    say(&l);
}

/* ---- the connection managers' actions (record 0034, section 4.2; question 938) ---- */

/* the wait for the looks asked ended by its time: over */
static void looks_over(RDCU_U32 now)
{
    if (h.rescan && now - h.look_ms >= HP_LOOK_MS && now - h.last_in >= HP_SETTLE_MS) h.rescan = 0;
}

static void kick(RDCU_U32 loc)
{
    if (RdcuPciHpKick(h.hp, loc) == RDCU_OK) {
        h.kicks++;
        h.last_ms = h.kick_ms = (RDCU_U32)rdcu_plt_ms();
        looks_over(h.kick_ms);          /* asked or not since: this one's wait is its own */
        if (!h.rescan) h.look_ms = h.kick_ms;
        if (h.kick_ms - h.look_ms < HP_LOOK_MS) h.last_in = h.kick_ms;
        h.rescan = 1;
        h.taken = 0;
    }
}

/* rdcutb.c's rdcu_tb_act: a tunnel's action given as a kick of the port the
   action names (its bridge, MapRid), or, where it names none or one not
   granted, of every granted port on the host interface's own bus, or, where
   none is, of every granted port */
void rdcu_hp_act(unsigned host, unsigned long kind, unsigned long flags, unsigned long port, int map_valid,
                 unsigned long map_rid)
{
    unsigned long hl = rdcu_tb_host_loc(host);
    unsigned i, n = 0;
    struct ln l;
    (void)flags;
    (void)port;
    /* the port the action names is a tunnel's path: the NVMe side's
       evidence that a function behind it is behind a tunnel (design record
       0052, section 4; question 1318) */
    if (rdcu_nv_side != 0) {
        /* a tunnel gone down: its path no longer a tunnel's; every one where
           the action does not say which, or where actions were lost (RESYNC) */
        if (kind == RDCU_TBT_ACT_DOWN || kind == RDCU_TBT_ACT_RESYNC) {
            if (rdcu_nv_side->unnamed != 0)
                rdcu_nv_side->unnamed(host, kind == RDCU_TBT_ACT_DOWN && map_valid ? map_rid & 0xFFFFUL : 0xFFFFFFFFUL);
        } else if (kind == RDCU_TBT_ACT_UP && map_valid && rdcu_nv_side->named != 0) {
            rdcu_nv_side->named(host, map_rid & 0xFFFFUL);
            /* an NVMe function behind it placed before this, and left as one of
               no tunnel: the core tells a placement once, so it is given again */
            for (i = 0; i < HP_TOLD_MAX; i++)
                if (h.told[i].used && h.told[i].nvme && !h.told[i].start &&
                    h.told[i].port == (RDCU_U32)(map_rid & 0xFFFFUL))
                    h.told[i].add_owed = 1;
        }
    }
    if (h.state != S_LIVE || h.hp == RDCU_NULL) {
        lstart(&l, "an action not given (no hot plug running): kind ");
        lu(&l, kind);
        say(&l);
        return;
    }
    if (map_valid) {
        for (i = 0; i < h.nports; i++)
            if (h.ports[i] == (RDCU_U32)(map_rid & 0xFFFFUL)) {
                kick(h.ports[i]);
                return;
            }
    }
    for (i = 0; i < h.nports; i++)
        if (hl != 0xFFFFFFFFUL && ((h.ports[i] >> 8) & 0xFFUL) == ((hl >> 8) & 0xFFUL)) {
            kick(h.ports[i]);
            n++;
        }
    if (n != 0) return;
    for (i = 0; i < h.nports; i++) kick(h.ports[i]);
}

/* ---- the events (record 0034, section 5; questions 939 and 940) ---- */

static struct told *told_find(RDCU_U32 loc)
{
    unsigned i;
    for (i = 0; i < HP_TOLD_MAX; i++)
        if (h.told[i].used && !h.told[i].gone_owed && h.told[i].loc == loc) return &h.told[i];
    return 0;
}

/* the entries a new placement may take: HP_TOLD_MAX; fewer only where a
   host test sets it, to reach the table's end */
unsigned rdcu_hp_told_cap = HP_TOLD_MAX;

static struct told *told_new(void)
{
    unsigned i;
    for (i = 0; i < HP_TOLD_MAX && i < rdcu_hp_told_cap; i++)
        if (!h.told[i].used) return &h.told[i];
    return 0;
}

static void ev_line(const char *what, const RDCU_PCIHP_EVENT *e)
{
    struct ln l;
    lstart(&l, what);
    ls(&l, " ");
    lloc(&l, e->Location);
    ls(&l, " (");
    lx(&l, e->Id & 0xFFFFUL, 4);
    ls(&l, ":");
    lx(&l, e->Id >> 16, 4);
    ls(&l, ", class ");
    lx(&l, e->Class, 6);
    ls(&l, ", port ");
    lloc(&l, e->Port);
    ls(&l, ", generation ");
    lu(&l, e->Generation);
    ls(&l, ")");
    say(&l);
}

/* ---- the button's answers (design record 0059) ---- */

static void refuse(RDCU_U32 loc, RDCU_U32 gen, unsigned long why, const char *what)
{
    struct ln l;
    RDCU_STATUS s = RdcuPciHpStopRefused(h.hp, loc, gen, (RDCU_U32)why);
    if (s == RDCU_OK) h.keeps++;
    lstart(&l, what);
    ls(&l, " ");
    lloc(&l, loc);
    ls(&l, why == RDCU_HPW_UNWRITTEN ? ": data not written to a disk" :
           why == RDCU_HPW_IN_USE ? ": a disk in use" : ": not stopped");
    if (s != RDCU_OK) ls(&l, " (not taken)");
    say(&l);
}

/* a function whose controller was stopped for a request that was refused: to
   be given to the seam to start again (owed()) */
static void restart(struct told *t)
{
    t->out = 0;
    t->start = 0;
    t->add_owed = 1;
}

static int event(const RDCU_PCIHP_EVENT *e)
{
    struct told *t;
    struct ln l;
    h.events++;
    h.last_ms = (RDCU_U32)rdcu_plt_ms();
    switch (e->Kind) {
    case RDCU_PCIHP_EV_PLACED:
        h.placed++;
        if (h.state != S_LIVE) {
            /* the handle stops: nothing more is started, and no entry is needed */
            ev_line("placed while the controllers stop: not started", e);
            return 1;
        }
        t = told_find(e->Location);
        if (t == 0) t = told_new();
        if (t == 0) {
            /* kept, the events after it not read and no call made, until an
               entry is free (question 939) */
            h.lost++;
            h.events--;
            h.placed--;
            return 0;
        }
        t->used = 1;
        t->loc = e->Location;
        t->gen = e->Generation;
        t->port = e->Port;
        t->id = e->Id;
        t->cls = e->Class;
        t->start = t->add_owed = t->stop_owed = t->gone_owed = t->nvme = 0;
        t->asked = t->out = t->late = 0;
        if (!e->Start && e->Class == CLS_NVME && rdcu_nv_side != 0) {
            /* design record 0052, section 4 (questions 1116 (b) and 1318 (a)):
               an NVMe function behind a granted port, for the NVMe side with
               its generation, by owed() as a start */
            t->nvme = 1;
            t->nv_gen = e->Generation;
            t->add_owed = 1;
            ev_line("placed, an NVMe controller: to be given to the NVMe side", e);
            return 1;
        }
        if (!e->Start) {
            /* a UHCI (no I/O window is opened) or no USB host controller: logged, left */
            ev_line("placed, not a controller this host starts: left", e);
            return 1;
        }
        /* given to the seam by owed(), after every event of the call is read,
           in its order */
        t->add_owed = 1;
        ev_line("placed, to be given to the seam to start", e);
        return 1;
    case RDCU_PCIHP_EV_STOP:
        h.stops++;
        t = told_find(e->Location);
        ev_line("its stop asked (the attention button)", e);
        if (t != 0 && t->nvme && t->gen != e->Generation) {
            /* another generation's: the newer placement at the same place is
               not stopped by it (design record 0052, section 10) */
            say1("its stop of another generation than told: the newer one kept", e->Generation);
            if (RdcuPciHpStopped(h.hp, e->Location, e->Generation) == RDCU_OK) h.answers++;
            return 1;
        }
        if (t != 0) {
            t->asked = 1;
            t->asked_ms = (RDCU_U32)rdcu_plt_ms();
        }
        if (t != 0 && t->start) {
            if (h.state == S_LIVE) {
                /* given to the seam by owed(); answered when the seam has */
                t->stop_owed = 1;
                t->stop_gen = e->Generation;
            } else {
                /* the handle stops: nothing more is flushed for it */
                t->asked = 0;
                refuse(e->Location, e->Generation, RDCU_HPW_OTHER, "stop refused while the controllers stop:");
            }
            return 1;
        }
        /* nothing of it started here: stopped already */
        if (t != 0) {
            t->add_owed = 0;            /* a start not given yet: never made */
            t->asked = 0;
            t->out = 1;
        }
        if (RdcuPciHpStopped(h.hp, e->Location, e->Generation) == RDCU_OK) h.answers++;
        return 1;
    case RDCU_PCIHP_EV_KEPT:
        t = told_find(e->Location);
        ev_line("the slot stays on", e);
        if (t != 0) {
            rdcu_hp_regen(t->loc, t->gen, e->Generation);
            t->gen = e->Generation;
            t->asked = t->stop_owed = 0;
            if (t->out && e->Start && h.state == S_LIVE) restart(t);
        }
        return 1;
    case RDCU_PCIHP_EV_GONE:
        h.gones++;
        t = told_find(e->Location);
        ev_line("gone", e);
        if (t != 0 && t->gen != e->Generation) {
            /* another generation's: a newer placement at the same place is
               not taken out by it (design record 0052, section 10) */
            say1("its departure of another generation than told: the newer one kept", e->Generation);
            return 1;
        }
        /* in any state of the handle, and whether or not the seam still holds
           the controller (the button's stop took it out already): what was on
           the function left with it (record 0010, section 24.4). Asked after
           the generation: a late departure drops nothing of a newer one. */
        rdcu_stopped_gone((RDCU_U32)e->Location & 0xFFFFUL);
        if (t != 0) {
            t->add_owed = t->stop_owed = t->asked = 0;
            if (t->start && h.state == S_LIVE) {
                t->gone_owed = 1;       /* the entry kept until the seam has it (owed()) */
                return 1;
            }
            /* given to the NVMe side (t->start is this host's own: given, not
               the core's Start): its departure told it in any state, its disks
               taken away (design record 0052, section 11) */
            if (t->start && t->nvme) (void)rdcu_nv_side->gone(t->loc, t->nv_gen);
            t->used = 0;
        }
        return 1;
    case RDCU_PCIHP_EV_REFUSED:
        h.refused++;
        lstart(&l, "port ");
        lloc(&l, e->Port);
        ls(&l, " refused: why ");
        lu(&l, e->Why);
        ls(&l, ", numbering ");
        lu(&l, e->Outcome);
        ls(&l, ", windows ");
        lu(&l, e->WinOutcome);
        say(&l);
        return 1;
    default:
        say1("an event of an unknown kind", e->Kind);
        return 1;
    }
}

/* every event read, the one kept first: 1; 0 where one is kept for want of an
   entry, the handle then not called again until it is taken (rdcutbt.h:
   RdcuPciHpEvent called until it answers none after every call) */
static int events(void)
{
    if (h.pend_valid) {
        if (!event(&h.pend)) return 0;
        h.pend_valid = 0;
    }
    while (rdcu_hp_event_src(h.hp, &h.pend)) {
        if (!event(&h.pend)) {
            h.pend_valid = 1;
            return 0;
        }
    }
    return 1;
}

/* what a full queue of the seam's refused, given again, in the order of the
   entries (question 939) */
static int gone_owed_at(RDCU_U32 loc)
{
    unsigned i;
    for (i = 0; i < HP_TOLD_MAX; i++)
        if (h.told[i].used && h.told[i].gone_owed && h.told[i].loc == loc) return 1;
    return 0;
}

static int ehci_owed_at(RDCU_U32 dev)
{
    unsigned i;
    for (i = 0; i < HP_TOLD_MAX; i++)
        if (h.told[i].used && h.told[i].add_owed && h.told[i].cls == CLS_EHCI && (h.told[i].loc >> 3) == dev)
            return 1;
    return 0;
}

/* Everything for the seam, in this order (questions 939 and 940): the
   removals, the stops, the EHCIs' starts, the other starts; a start held
   while a removal of the same location is owed, and an OHCI's or UHCI's
   while an EHCI of its PCI device is owed (rdc-usb-core's usbnt.h: the EHCI
   first). What a full queue refuses is given again at the next turn. The
   starts only once every event of the last call is read (adds), so that an
   EHCI's placement still unread holds its companion. */
/* a function behind port the seam starts, or is to start */
static int started_at(RDCU_U32 port)
{
    unsigned i;
    for (i = 0; i < HP_TOLD_MAX; i++)
        if (h.told[i].used && !h.told[i].nvme && h.told[i].port == port && !h.told[i].gone_owed &&
            (h.told[i].start || h.told[i].add_owed))
            return 1;
    return 0;
}

static void owed(int adds)
{
    unsigned i, pass;
    struct told *t;
    struct ln l;
    if (h.state != S_LIVE) return;
    for (pass = 0; pass < (adds ? 4u : 2u); pass++)
        for (i = 0; i < HP_TOLD_MAX; i++) {
            t = &h.told[i];
            if (!t->used) continue;
            if (pass == 0 && t->gone_owed && t->nvme) {
                if (rdcu_nv_side->gone(t->loc, t->nv_gen)) t->used = 0;
                else h.full++;
            } else if (pass == 1 && t->stop_owed && t->nvme) {
                /* answered only with its outcome, by answers() */
                if (rdcu_nv_side->stop(t->loc, t->nv_gen)) t->stop_owed = 0;
                else h.full++;
            } else if (pass == 3 && t->add_owed && t->nvme && !gone_owed_at(t->loc) && started_at(t->port)) {
                /* an NVMe function beside a USB controller of its slot is
                   not served (design record 0052, section 4): left as a
                   directly attached one is */
                t->add_owed = 0;
                lstart(&l, "NVMe ");
                lloc(&l, t->loc);
                ls(&l, ": left, its slot holds a USB controller too");
                say(&l);
            } else if (pass == 3 && t->add_owed && t->nvme && !gone_owed_at(t->loc)) {
                int k = rdcu_nv_side->placed(t->loc, t->nv_gen, t->port, t->id);
                if (k != 0) {
                    t->add_owed = 0;
                    if (k == 1) {       /* 2: left by the NVMe side, nothing of it to stop */
                        /* served: the button asks its stop too, and the slot keeps
                           its power until that is answered (design record 0059) */
                        (void)RdcuPciHpClaim(h.hp, t->loc, t->gen);
                        t->start = 1;
                        h.started++;
                    }
                } else {
                    h.full++;
                }
            } else if (t->nvme) {
                continue;
            } else if (pass == 0 && t->gone_owed) {
                if (rdcu_hp_gone(t->loc, t->gen)) t->used = 0;
                else h.full++;
            } else if (pass == 1 && t->stop_owed) {
                if (rdcu_hp_stop(t->loc, t->stop_gen)) t->stop_owed = 0;
                else h.full++;
            } else if (pass >= 2 && t->add_owed && (pass == 2) == (t->cls == CLS_EHCI) && !gone_owed_at(t->loc) &&
                       !((t->cls == CLS_OHCI || t->cls == CLS_UHCI) && ehci_owed_at(t->loc >> 3))) {
                if (rdcu_hp_add(t->loc, t->gen, t->id, t->cls)) {
                    t->add_owed = 0;
                    t->start = 1;
                    h.started++;
                } else {
                    h.full++;
                }
            }
        }
}

/* the seam's answers to the stops it was given (rdcutbt.h, RdcuPciHpStopped
   and RdcuPciHpStopRefused) */
static void answers(void)
{
    unsigned long loc, gen, why;
    while (rdcu_hp_answer(&loc, &gen, &why)) {
        struct told *t = told_find((RDCU_U32)loc);
        RDCU_STATUS s;
        struct ln l;
        if (t != 0 && t->late && t->late_gen == (RDCU_U32)gen) {
            /* refused here already: a controller stopped after that is
               started again, its slot staying on; with a later press's stop
               open, at its KEPT if that one is refused too */
            t->late = 0;
            if (why == 0) {
                t->out = 1;
                if (!t->asked) restart(t);
            }
            continue;
        }
        if (t != 0 && t->gen != (RDCU_U32)gen) {
            /* a request the core has ended meanwhile: a controller stopped
               for it is started again */
            if (why == 0 && !t->asked) {
                restart(t);
                continue;
            }
            t = 0;
        }
        if (why != 0) {
            if (t != 0) t->asked = 0;
            refuse((RDCU_U32)loc, (RDCU_U32)gen, why, "stop refused:");
            continue;
        }
        if (t != 0) {
            t->asked = 0;
            t->out = 1;
        }
        s = RdcuPciHpStopped(h.hp, (RDCU_U32)loc, (RDCU_U32)gen);
        h.answers++;
        lstart(&l, "stopped: ");
        lloc(&l, loc);
        ls(&l, ", generation ");
        lu(&l, gen);
        if (s != RDCU_OK) {
            ls(&l, ": the answer not taken ");
            lx(&l, (unsigned long)s, 8);
        }
        say(&l);
    }
    /* the NVMe side's: a clean stop is answered; any other is refused, so that
       the slot is never powered off under a controller that may still write
       (design record 0052, section 11) */
    while (rdcu_nv_side != 0) {
        struct told *t;
        RDCU_STATUS s;
        struct ln l;
        int clean = 0;
        if (!rdcu_nv_side->answer(&loc, &gen, &clean)) break;
        lstart(&l, "NVMe ");
        lloc(&l, loc);
        ls(&l, ", generation ");
        lu(&l, gen);
        t = told_find((RDCU_U32)loc);
        if (t == 0 || !t->nvme || t->nv_gen != (RDCU_U32)gen) {
            /* told gone since: nothing of the core's to answer */
            ls(&l, ": stopped, no answer owed");
            say(&l);
            continue;
        }
        if (t->late) {
            t->late = 0;                /* refused here already */
            continue;
        }
        if (!t->asked) continue;
        t->asked = 0;
        if (clean != 1) {
            say(&l);
            refuse(t->loc, t->stop_gen, clean < 0 ? RDCU_HPW_UNWRITTEN : RDCU_HPW_OTHER, "stop refused:");
            continue;
        }
        t->out = 1;
        s = RdcuPciHpStopped(h.hp, t->loc, t->stop_gen);
        h.answers++;
        ls(&l, ": stopped");
        if (s != RDCU_OK) {
            ls(&l, ": the answer not taken ");
            lx(&l, (unsigned long)s, 8);
        }
        say(&l);
    }
}

/* a stop the seam has not answered in HP_ANSWER_MS (its queue full all that
   time, its worker held, a removal that does not end): refused, so that the
   slot stays on and the button works */
static void overdue(void)
{
    unsigned i;
    RDCU_U32 now = (RDCU_U32)rdcu_plt_ms();
    for (i = 0; i < HP_TOLD_MAX; i++) {
        struct told *t = &h.told[i];
        if (!t->used || t->gone_owed || !t->asked || now - t->asked_ms < HP_ANSWER_MS) continue;
        t->asked = 0;
        if (!t->stop_owed && (t->nvme || !rdcu_hp_unstop(t->loc, t->stop_gen))) {
            /* the worker has begun it: an answer to come */
            if (!t->late) {             /* one already owed an answer: the earlier */
                t->late = 1;
                t->late_gen = t->stop_gen;
            }
        }
        t->stop_owed = 0;
        refuse(t->loc, t->stop_gen, RDCU_HPW_OTHER, "stop refused, not made in time:");
    }
}

/* ---- the turn (record 0034, section 3.2; question 937) ---- */

static unsigned long work_fn(void *a)
{
    (void)a;
    return RdcuPciHpWork(h.hp, &h.nb);
}

/* one call of the work entry on the context; 1 where it returned (not parked) */
static int call(void)
{
    unsigned long r = 0;
    int k;
    h.host.Wake = 0;
    h.calls++;
    k = rdcu_ctx_run(h.ctx, work_fn, 0, &r);
    if (k == RDCU_CTX_PARKED) {
        h.parks++;
        return 0;
    }
    if (k != RDCU_CTX_DONE) {
        say1("its call refused", (unsigned long)k);
        return 0;
    }
    return 1;
}

/* a stop of the handle: every event read, the one kept among them, none
   given to the seam (event() at S_DROPPING) */
static void drain_all(void)
{
    if (h.pend_valid) (void)event(&h.pend);
    h.pend_valid = 0;
    while (rdcu_hp_event_src(h.hp, &h.pend)) (void)event(&h.pend);
}

static void teardown(void)
{
    if (RdcuPciHpDestroy(h.hp) != RDCU_OK) {
        say1("not destroyed", 0xFFFFFFFFUL);
        return;
    }
    h.hp = RDCU_NULL;
    if (!rdcu_ctx_free(h.ctx)) say1("its work stack not given back", 0xFFFFFFFFUL);
    h.ctx = 0;
    h.state = S_GONE;
    h.down = 0;
    say1("handle destroyed, the slots left powered", 0xFFFFFFFFUL);
}

/* A press latched while the handle was stopped (Windows ran; design record
   0059) is forgotten: carried out now, it would switch off a slot long after.
   Attention Button Pressed alone is cleared, in each port's Slot Status (its
   PCI Express capability, at 1Ah): a card taken out meanwhile is seen by
   Presence Detect all the same. */
static void forget_press(void)
{
    unsigned i, n;
    for (i = 0; i < h.nports; i++) {
        unsigned long p = h.ports[i], cap;
        if (!(rdcu_plt_cfg_read(p, 0x06UL, 2UL) & 0x10UL)) continue;
        cap = rdcu_plt_cfg_read(p, 0x34UL, 1UL) & 0xFCUL;
        for (n = 0; cap >= 0x40UL && n < 48; n++) {
            if (rdcu_plt_cfg_read(p, cap, 1UL) == 0x10UL) {
                if (cap + 0x1AUL < 0x100UL && (rdcu_plt_cfg_read(p, cap + 0x1AUL, 2UL) & 1UL)) {
                    rdcu_plt_cfg_write(p, cap + 0x1AUL, 2UL, 1UL);
                    say1("a press made while the hot plug was stopped: forgotten", (unsigned long)p);
                }
                break;
            }
            cap = rdcu_plt_cfg_read(p, cap + 1UL, 1UL) & 0xFCUL;
        }
    }
}

/* At a start asked, before any pass of the worker: at Windows' end the handle
   is there already, made at its start, so that the press is still unread. */
void rdcu_hp_forget(void)
{
    forget_press();
}

void rdcu_hp_turn(void)
{
    int parked;
    RDCU_U32 now;
    unsigned i;
    unsigned long loc, gen, why, ev;
    if (h.state == S_GONE && h.again && h.up_owed && !h.down) {
        h.again = h.up_owed = 0;
        forget_press();
        make();
        h.kick_all = h.state == S_LIVE;
    }
    if (h.state != S_LIVE && h.state != S_DROPPING) return;
    parked = rdcu_ctx_parked(h.ctx);
    if (h.state == S_DROPPING) {
        /* rdcutbt.h, RdcuPciHpDestroy: every function started from its events
           stopped and removed by the seam, a last call that returned and every
           event read; nothing new is started (event() at S_DROPPING). A call
           parked before the stop is finished first. */
        if (parked) {
            if (call()) drain_all();
            return;
        }
        if (!rdcu_hp_dropped() || (rdcu_nv_side != 0 && !rdcu_nv_side->dropped())) return;
        drain_all();                    /* the last call's events first: read until none */
        /* a request still open: refused, the slot stays on for what takes
           the controllers next */
        for (i = 0; i < HP_TOLD_MAX; i++)
            if (h.told[i].used && h.told[i].asked) {
                h.told[i].asked = 0;
                refuse(h.told[i].loc, h.told[i].stop_gen, RDCU_HPW_OTHER, "stop refused while the controllers stop:");
                kick(h.told[i].port);   /* the port looked at in the call below: its indicator on again */
            }
        if (!call()) return;
        drain_all();
        while (rdcu_hp_answer(&loc, &gen, &why)) {
        }
        teardown();
        return;
    }
    if (h.down && !parked) {
        /* a suspend asked while a call was parked: that call has ended */
        h.down = 0;
        h.state = S_SUSPENDED;
        say1("suspended", 0xFFFFFFFFUL);
        return;
    }
    owed(!h.pend_valid);
    answers();
    overdue();
    /* an event kept for want of an entry: taken first, no call before */
    if (h.pend_valid && !events()) return;
    owed(1);
    if (h.kick_all) {
        h.kick_all = 0;
        h.rescan = 0;                   /* their time counted afresh, even where a wait before is not over */
        for (i = 0; i < h.nports; i++) kick(h.ports[i]);
    }
    now = (RDCU_U32)rdcu_plt_ms();
    if (parked) {
        if (!h.host.Wake && (RDCU_I32)(now - (RDCU_U32)rdcu_ctx_not_before(h.ctx)) < 0) return;
    } else if (!h.host.Wake && (RDCU_I32)(now - h.nb) < 0) {
        return;
    }
    if (!parked) h.taken = 1;
    if (!call()) return;
    ev = h.events;
    if (events()) owed(1);
    /* the core looks at no further port while an event of a look before is
       unread: every kick's look is made only by a call begun after it that
       returned with none. The core gives no sign of a link it still lets
       settle but the time it asks to be called next: a second and a fifth
       since the kick (its longest settling, 1,100 ms), with no call due within
       half a second, that included (its tries), or five seconds in all, whatever goes
       on at another port (rdcu_hp_rescanning) */
    now = (RDCU_U32)rdcu_plt_ms();
    if (h.taken && h.events == ev && !h.pend_valid && now - h.kick_ms >= HP_SETTLE_MS &&
        (RDCU_I32)(h.nb - now) > HP_TRY_MS)
        h.rescan = 0;
}

/* ---- the stops and the start after (record 0034, section 4.4; question 942) ---- */

void rdcu_hp_down(int how)
{
    unsigned i;
    if (h.state == S_NONE) return;
    if (how == RDCU_TB_STOP) {
        h.again = 1;
        h.up_owed = 0;
        if (h.state == S_LIVE || h.state == S_SUSPENDED) {
            h.state = S_DROPPING;
            h.down = 1;
            for (i = 0; i < HP_TOLD_MAX; i++) h.told[i].add_owed = h.told[i].stop_owed = h.told[i].gone_owed = 0;
            rdcu_hp_drop();
            if (rdcu_nv_side != 0) rdcu_nv_side->drop();
            /* the grant given up: no tunnel's path named before now kept for
               the next. At the stop's asking, before the managers' own stops:
               those made anew after them may name theirs before this handle is
               destroyed. */
            if (rdcu_nv_side != 0 && rdcu_nv_side->unnamed != 0) rdcu_nv_side->unnamed(0xFFFFFFFFU, 0xFFFFFFFFUL);
            say1("stopped: the controllers it started to be removed, then the handle destroyed", 0xFFFFFFFFUL);
        }
        return;
    }
    if (h.state != S_LIVE) return;
    /* a suspend: not called while the controllers are stopped; a call parked
       is finished first, the suspend then counted as ended */
    if (rdcu_ctx_parked(h.ctx)) {
        h.down = 1;
        return;
    }
    h.state = S_SUSPENDED;
    say1("suspended", 0xFFFFFFFFUL);
}

int rdcu_hp_down_done(void)
{
    if (h.state == S_LIVE && h.down && !rdcu_ctx_parked(h.ctx)) {
        h.down = 0;
        h.state = S_SUSPENDED;
        say1("suspended", 0xFFFFFFFFUL);
    }
    return !h.down;
}

void rdcu_hp_up(void)
{
    if (h.again) {
        /* a stop: made anew by the turn once its destruction has ended */
        h.up_owed = 1;
        return;
    }
    if (h.state == S_SUSPENDED) {
        h.state = S_LIVE;
        h.kick_all = 1;                 /* every port looked at again: what came or went meanwhile */
        say1("resumed", 0xFFFFFFFFUL);
        return;
    }
    if (h.state == S_LIVE && h.down) h.down = 0;    /* not suspended yet: nothing to undo */
}

void rdcu_hp_boot(void)
{
    if (h.state == S_GONE && h.makes == 0) make();
}

/* the boot wait (question 941): a kick or an event in the last HP_QUIET_MS,
   or a parked call, keeps it going within its own bound */
int rdcu_hp_wanted(void)
{
    return h.nports != 0;
}

int rdcu_hp_settling(void)
{
    if (h.state != S_LIVE) return 0;
    if (rdcu_ctx_parked(h.ctx)) return 1;
    return (RDCU_U32)rdcu_plt_ms() - h.last_ms < HP_QUIET_MS;
}

/* the looks at the ports after a resume, and those the managers' actions
   since then ask, not all made yet */
int rdcu_hp_rescanning(void)
{
    if (h.state != S_LIVE) return 0;
    if (h.kick_all) return 1;
    looks_over((RDCU_U32)rdcu_plt_ms());
    return h.rescan != 0;
}

int rdcu_hp_shutdown(void)
{
    if (h.state == S_LIVE || h.state == S_SUSPENDED || h.state == S_DROPPING) {
        /* no DMA of its own and no register of a function it placed written
           after it was told: nothing to cut off; the slots left as they are */
        say1("not destroyed at the shut down: the slots left as they are", 0xFFFFFFFFUL);
        return 1;
    }
    return 0;
}

int rdcu_hp_figures(struct rdcu_hp_fig *f)
{
    unsigned i;
    f->state = h.state;
    f->down = h.down;
    f->parked = h.ctx != 0 && rdcu_ctx_parked(h.ctx);
    f->ports = h.nports;
    f->told = 0;
    for (i = 0; i < HP_TOLD_MAX; i++) f->told += h.told[i].used;
    f->calls = h.calls;
    f->parks = h.parks;
    f->events = h.events;
    f->placed = h.placed;
    f->started = h.started;
    f->stops = h.stops;
    f->answers = h.answers;
    f->gones = h.gones;
    f->refused = h.refused;
    f->kicks = h.kicks;
    f->lost = h.lost;
    f->makes = h.makes;
    f->full = h.full;
    return h.state != S_NONE;
}
