/* sndmodel.c - the host test of src/sound/rdcusndd.c (design record 0035,
   section 6, step S5): the check of a wave format, the ring's size, a stream's
   position, MIDI running status and the messages that silence a MIDI stream, the
   count of whole device entries in the driver's answer, the close of a stream at
   the driver's end, the engine's answer read as taken, busy or failed, the
   transaction gate against a timer firing between a request's making and its
   answer's reading, and the queue of short MIDI messages, fed fixed values, each
   answer compared with what it must be. Built for the build host and run; its
   altered copies by tests/sound/sndalter.py, each of which must fail. Exit code
   0 when every check passes. Test code. */
#include <stdio.h>
#include <string.h>
#include "rdcusndd.h"
#include "../../src/include/rdcuapi.h"

static int checks, fails;

static void ck(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

/* the driver at its end, modelled: the engine refuses `refuse` closes (busy), then
   takes one; every close and the detach counted, with the clock at the detach; the
   clock goes on by `step` ms at each look */
struct life_model {
    unsigned long refuse, closes, detaches, now, step, detach_at;
};

static int m_close(void *c)
{
    struct life_model *m = c;
    m->closes++;
    if (m->refuse) {
        m->refuse--;
        return 0;
    }
    return 1;
}

static void m_detach(void *c)
{
    struct life_model *m = c;
    m->detaches++;
    m->detach_at = m->now;
}

static unsigned long m_ms(void *c)
{
    struct life_model *m = c;
    unsigned long t = m->now;
    m->now += m->step;
    return t;
}

static int run_shutdown(struct life_model *m, unsigned long refuse)
{
    struct snd_life l;
    memset(m, 0, sizeof(*m));
    m->refuse = refuse;
    m->step = 10;
    l.close = m_close;
    l.detach = m_detach;
    l.ms = m_ms;
    l.c = m;
    return snd_shutdown(&l, 5000);
}

/* the engine, modelled: the next `busy` messages refused as busy (0xFFFF), the one
   after refused for good when `fail` is set, else the message taken and kept */
struct mq_model {
    unsigned long got[SND_MQN];
    int n, busy, fail;
};

static unsigned short mq_send(void *c, unsigned long msg)
{
    struct mq_model *m = c;
    if (m->busy) {
        m->busy--;
        return 0xFFFF;
    }
    if (m->fail) {
        m->fail = 0;
        return 2;
    }
    m->got[m->n++] = msg;
    return 0;
}

/* the request block and the answer the timer would replace, modelled */
static unsigned long g_req, g_ans;
static int g_timer;

static void fake_timer_run(void)
{
    g_timer = 1;
    g_req = 0xBAD;
    g_ans = 0xBAD;
}

/* ---- the wave stream's control state machine ---------------------------------
   The engine modelled: it runs or not, and answers each call busy as a mask says
   (bit n of `mask` for the n-th call; calls past bit 31 are taken), or refuses
   for good the control `fail`. A RESET it refused as busy is "pending" until one
   is taken; a START or PAUSE sent while one is pending is a violation (rule R1),
   counted whether the engine answered it busy or not. */
struct eng {
    int running, calls, pending, viol, nlog, fail;
    unsigned long mask;
    int log[64];
};

static unsigned short eng_send(void *c, int cmd)
{
    struct eng *e = c;
    int busy = e->calls < 32 && ((e->mask >> e->calls) & 1UL);
    e->calls++;
    if (e->nlog < 64) e->log[e->nlog++] = cmd;
    if ((cmd == SND_CTL_START || cmd == SND_CTL_PAUSE) && e->pending) e->viol++;
    if (e->fail == cmd) return 7;
    if (busy) {
        if (cmd == SND_CTL_RESET) e->pending = 1;
        return 0xFFFF;
    }
    if (cmd == SND_CTL_START) e->running = 1;
    else if (cmd == SND_CTL_PAUSE || cmd == SND_CTL_RESET) e->running = 0;
    if (cmd == SND_CTL_RESET) e->pending = 0;
    return 0;
}

/* the invariants I1 to I3, true when the state keeps them */
static int wctl_inv(const struct snd_wctl *s)
{
    if (s->preset && (s->started || s->pctl == SND_CTL_PAUSE)) return 0;
    if (s->pctl == SND_CTL_START && (s->started || s->paused)) return 0;
    if (s->pctl == SND_CTL_PAUSE && !s->started) return 0;
    return 1;
}

static int sent(const struct eng *e, int cmd)
{
    int i, n = 0;
    for (i = 0; i < e->nlog; i++)
        if (e->log[i] == cmd) n++;
    return n;
}

static void wctl_directed(void)
{
    struct snd_wctl s;
    struct eng e;
    unsigned char gone;
    int r;

#define NEW(m) (memset(&s, 0, sizeof(s)), memset(&e, 0, sizeof(e)), gone = 0, e.mask = (m))

    /* a START wanted: asked at once, taken sets started; refused as busy it is owed
       and the timer asks it; a stream already started asks nothing */
    NEW(0);
    r = snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);
    ck(r == SND_TAKEN && s.started && !s.pctl && e.running, "data on an idle stream: START taken, started");
    ck(snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e) == SND_NOCALL && e.nlog == 1,
       "data on a started stream asks nothing");
    NEW(1);
    r = snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);
    ck(r == SND_AGAIN && !s.started && s.pctl == SND_CTL_START, "a busy START is owed, started stays 0");
    ck(snd_w_tick(&s, &gone, eng_send, &e) == 0 && s.started && !s.pctl && e.running,
       "the timer asks the owed START");
    NEW(0);
    s.paused = 1;
    ck(snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e) == SND_NOCALL && e.nlog == 0,
       "data on a paused stream asks nothing");

    /* a PAUSE wanted: a running stream is asked; refused as busy it is owed and the
       timer asks it; a stream not running drops a START owed */
    NEW(0);
    snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);
    r = snd_w_op(&s, &gone, SND_OP_PAUSE, eng_send, &e);
    ck(r == SND_TAKEN && !s.started && s.paused && !e.running, "a pause of a running stream: PAUSE taken, started cleared");
    NEW(2);
    snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);
    r = snd_w_op(&s, &gone, SND_OP_PAUSE, eng_send, &e);
    ck(r == SND_AGAIN && s.started && s.pctl == SND_CTL_PAUSE && e.running, "a busy PAUSE is owed, started stays 1");
    snd_w_tick(&s, &gone, eng_send, &e);
    ck(!s.started && !s.pctl && !e.running, "the timer asks the owed PAUSE");
    NEW(1);
    snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);
    r = snd_w_op(&s, &gone, SND_OP_PAUSE, eng_send, &e);
    ck(r == SND_NOCALL && !s.pctl && s.paused, "a pause drops a START owed, asks nothing");
    ck(snd_w_tick(&s, &gone, eng_send, &e) == 0 && e.nlog == 1 && !e.running,
       "the timer then asks nothing");

    /* a restart: only after a pause; it drops a PAUSE still owed (the engine never
       paused), else asks START */
    NEW(0);
    ck(snd_w_op(&s, &gone, SND_OP_RESTART, eng_send, &e) == SND_NOCALL && e.nlog == 0,
       "a restart of a stream not paused asks nothing");
    s.paused = 1;
    r = snd_w_op(&s, &gone, SND_OP_RESTART, eng_send, &e);
    ck(r == SND_TAKEN && s.started && !s.paused && e.running, "a restart after a pause asks START");
    NEW(2);
    snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);
    snd_w_op(&s, &gone, SND_OP_PAUSE, eng_send, &e);          /* PAUSE owed, busy */
    r = snd_w_op(&s, &gone, SND_OP_RESTART, eng_send, &e);
    ck(r == SND_NOCALL && s.started && !s.pctl && !s.paused && e.running && sent(&e, SND_CTL_PAUSE) == 1,
       "a restart drops the PAUSE still owed, the engine running throughout");

    /* a recording start and stop: the same machine with the stop marking paused */
    NEW(0);
    r = snd_w_op(&s, &gone, SND_OP_START, eng_send, &e);
    ck(r == SND_TAKEN && s.started && !s.paused, "a recording START taken");
    ck(snd_w_op(&s, &gone, SND_OP_START, eng_send, &e) == SND_NOCALL, "a second START asks nothing");
    ck(snd_w_taking(&s, 0) == 1, "a started recording takes data");
    r = snd_w_op(&s, &gone, SND_OP_STOP, eng_send, &e);
    ck(r == SND_TAKEN && !s.started && s.paused && !snd_w_taking(&s, 0), "a stop pauses the engine, takes no more data");
    r = snd_w_op(&s, &gone, SND_OP_START, eng_send, &e);
    ck(r == SND_TAKEN && s.started && !s.paused && e.running, "a start after a stop");
    ck(snd_w_taking(&s, 1) == 1, "a gone recording is taken from to return its buffers");

    /* a RESET: always asked; it drops what was owed and the marks; refused as busy
       it is owed and the timer asks it; refused for good the stream is gone */
    NEW(0);
    snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);
    r = snd_w_op(&s, &gone, SND_OP_RESET, eng_send, &e);
    ck(r == SND_TAKEN && !s.started && !s.paused && !s.pctl && !s.preset && !e.running, "a RESET taken clears everything");
    NEW(4);
    snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);
    snd_w_op(&s, &gone, SND_OP_PAUSE, eng_send, &e);
    s.pctl = SND_CTL_START; s.paused = 0;                       /* a START owed, as a restart busy leaves it */
    s.started = 0;
    r = snd_w_op(&s, &gone, SND_OP_RESET, eng_send, &e);
    ck(r == SND_AGAIN && s.preset && !s.started && !s.paused && !s.pctl && wctl_inv(&s),
       "a busy RESET is owed, what was owed before it is void");
    r = snd_w_op(&s, &gone, SND_OP_RESET, eng_send, &e);
    ck(r == SND_TAKEN && !s.preset, "a RESET asked while one is owed is asked, and taken clears the debt");

    /* R1: a START wanted while a RESET is owed is noted, not asked; the timer asks
       the RESET first and the START only once it was taken */
    NEW(7);                                                    /* the first three calls are busy */
    snd_w_op(&s, &gone, SND_OP_RESET, eng_send, &e);          /* call 0: RESET busy */
    r = snd_w_op(&s, &gone, SND_OP_START, eng_send, &e);
    ck(r == SND_NOCALL && s.pctl == SND_CTL_START && s.preset && !s.started && e.nlog == 1,
       "a START while a RESET is owed is noted, not asked");
    ck(snd_w_tick(&s, &gone, eng_send, &e) == 0 && e.nlog == 2 && sent(&e, SND_CTL_START) == 0 && s.preset,
       "a tick whose RESET is refused again asks nothing else");
    ck(snd_w_tick(&s, &gone, eng_send, &e) == 0 && e.nlog == 3 && sent(&e, SND_CTL_START) == 0 && s.preset,
       "and again");
    ck(snd_w_tick(&s, &gone, eng_send, &e) == SND_TK_RESET && !s.preset && s.started && !s.pctl && e.running &&
       e.log[3] == SND_CTL_RESET && e.log[4] == SND_CTL_START && e.nlog == 5 && !e.viol,
       "a tick whose RESET is taken asks the START after it, once");
    ck(snd_w_tick(&s, &gone, eng_send, &e) == 0 && e.nlog == 5 && e.running, "nothing more is asked");

    /* a pause or data while a RESET is owed */
    NEW(1);
    snd_w_op(&s, &gone, SND_OP_RESET, eng_send, &e);
    snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);
    ck(s.pctl == SND_CTL_START && e.nlog == 1, "data while a RESET is owed notes the START");
    r = snd_w_op(&s, &gone, SND_OP_PAUSE, eng_send, &e);
    ck(r == SND_NOCALL && !s.pctl && s.paused && e.nlog == 1 && !e.viol, "a pause while a RESET is owed drops the START, asks nothing");
    snd_w_tick(&s, &gone, eng_send, &e);
    ck(!s.preset && !s.pctl && !s.started && !e.running && sent(&e, SND_CTL_START) == 0,
       "the RESET is then taken and nothing started");

    /* a refusal for good: the stream is gone, owed controls are void, a START owed
       behind a RESET refused for good is never asked */
    NEW(0);
    e.fail = SND_CTL_START;
    r = snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);
    ck(r == SND_FAILED && gone && !s.pctl && !s.preset, "a START refused for good: the stream is gone");
    ck(snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e) == SND_NOCALL && snd_w_tick(&s, &gone, eng_send, &e) == 0 &&
       e.nlog == 1, "a gone stream asks nothing");
    NEW(1);
    snd_w_op(&s, &gone, SND_OP_RESET, eng_send, &e);
    snd_w_op(&s, &gone, SND_OP_START, eng_send, &e);
    e.fail = SND_CTL_RESET;
    ck((snd_w_tick(&s, &gone, eng_send, &e) & SND_TK_FAIL) && gone && !s.preset && !s.pctl && sent(&e, SND_CTL_START) == 0,
       "a RESET refused for good drops the START behind it");
    NEW(2);
    snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);
    snd_w_op(&s, &gone, SND_OP_PAUSE, eng_send, &e);           /* PAUSE busy, owed */
    e.fail = SND_CTL_PAUSE;
    ck((snd_w_tick(&s, &gone, eng_send, &e) & SND_TK_FAIL) && gone && !s.pctl, "an owed PAUSE refused for good ends the stream");
    NEW(0);
    gone = 1;
    r = snd_w_op(&s, &gone, SND_OP_RESET, eng_send, &e);
    ck(r == SND_TAKEN && e.nlog == 1, "a gone stream is still reset");

    /* each control refused for good, at the call and from the timer: the stream is
       gone, what was owed is void, nothing more is asked */
    NEW(0);
    snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);
    e.fail = SND_CTL_PAUSE;
    r = snd_w_op(&s, &gone, SND_OP_PAUSE, eng_send, &e);
    ck(r == SND_FAILED && gone && !s.pctl && !s.preset && snd_w_tick(&s, &gone, eng_send, &e) == 0 && e.nlog == 2,
       "a PAUSE refused for good at the call: gone, nothing owed");
    NEW(0);
    e.fail = SND_CTL_RESET;
    r = snd_w_op(&s, &gone, SND_OP_RESET, eng_send, &e);
    ck(r == SND_FAILED && gone && !s.pctl && !s.preset && !s.started && !s.paused,
       "a RESET refused for good at the call: gone, nothing owed");
    NEW(1);
    snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e);            /* START busy, owed */
    e.fail = SND_CTL_START;
    ck((snd_w_tick(&s, &gone, eng_send, &e) & SND_TK_FAIL) && gone && !s.pctl && !s.started && e.nlog == 2,
       "an owed START refused for good from the timer: gone, nothing owed");
    ck(snd_w_tick(&s, &gone, eng_send, &e) == 0 && e.nlog == 2, "and the timer asks nothing more");

    /* a stream the driver found gone (the ring's flag): what was owed is void and
       the timer asks nothing */
    NEW(1);
    snd_w_op(&s, &gone, SND_OP_RESET, eng_send, &e);
    snd_w_op(&s, &gone, SND_OP_START, eng_send, &e);
    gone = 1;
    ck(snd_w_tick(&s, &gone, eng_send, &e) == 0 && !s.preset && !s.pctl && e.nlog == 1,
       "a stream found gone has what was owed voided, and the timer asks nothing");

    /* playback's own start once there is data */
    {
        int g, st, pa, pr, pc, qn, nb = 0;
        for (g = 0; g < 2; g++)
            for (st = 0; st < 2; st++)
                for (pa = 0; pa < 2; pa++)
                    for (pr = 0; pr < 2; pr++)
                        for (pc = 0; pc < 2; pc++)
                            for (qn = 0; qn < 2; qn++) {
                                struct snd_wctl t;
                                int want;
                                memset(&t, 0, sizeof(t));
                                t.started = (unsigned char)st;
                                t.paused = (unsigned char)pa;
                                t.preset = (unsigned char)pr;
                                t.pctl = (unsigned char)(pc ? SND_CTL_PAUSE : 0);
                                snd_w_autostart(&t, (unsigned char)g, qn);
                                want = !g && !st && !pa && !pr && !pc && qn;
                                if ((t.pctl == SND_CTL_START) != want || (!want && t.pctl != (pc ? SND_CTL_PAUSE : 0))) nb++;
                            }
        ck(nb == 0, "a START is owed for a stream with data only when not gone, started, paused or awaiting a RESET or control");
    }
}

/* a buffer's "done": the last one queued waits for the device, one with another behind
   it is returned when the device has taken it */
static void buf_done(void)
{
    ck(!snd_buf_done(399, 4000, 400, 0), "the last buffer taken but not played is not done");
    ck(snd_buf_done(400, 4000, 400, 0), "the last buffer played is done");
    ck(!snd_buf_done(0, 399, 400, 1), "a buffer not yet taken is not done");
    ck(snd_buf_done(0, 400, 400, 1), "a buffer taken with another behind it is done");
    ck(snd_buf_done(400, 0, 400, 1), "a buffer played is done whatever the mark says");
    ck(!snd_buf_done(0xFFFFFF00UL, 0xFFFFFF00UL, 16, 0), "a counter before the wrap is behind");
    ck(snd_buf_done(16, 16, 0xFFFFFF00UL, 0), "a counter after the wrap is past");
}

/* a stream that stands: ended after the ticks, never while it moves or while
   nothing waits for it */
static void stalled(void)
{
    unsigned idle = 0;
    unsigned long last = 0;
    int i, early = 0;

    for (i = 1; i < SND_STALL_TICKS; i++) early += snd_stalled(&idle, &last, 0, 1) != 0;
    ck(!early, "a standing stream is kept until the last tick");
    ck(snd_stalled(&idle, &last, 0, 1) != 0, "a standing stream is ended");
    ck(!snd_stalled(&idle, &last, 4, 1), "a move starts the count again");
    for (i = 0; i < 3 * SND_STALL_TICKS; i++) early += snd_stalled(&idle, &last, 4, 0) != 0;
    ck(!early && !idle, "a stream nobody waits for is not counted");
}

/* the interleavings: every sequence of the application's operations and timer
   ticks, each with every pattern of busy answers over the engine's first calls;
   after each step the invariants and R1 hold, and once the engine answers every
   call, the engine runs exactly when a model of what the application asked says
   it must, with nothing owed */
#define BUSYBITS 8

static int run_playback(const int *ops, int n, unsigned long mask)
{
    struct snd_wctl s;
    struct eng e;
    unsigned char gone = 0;
    int i, qn = 0, run = 0, paused = 0;
    memset(&s, 0, sizeof(s));
    memset(&e, 0, sizeof(e));
    e.mask = mask;
    for (i = 0; i < n; i++) {
        switch (ops[i]) {
        case 0: qn++; if (!paused) run = 1;
                snd_w_op(&s, &gone, SND_OP_DATA, eng_send, &e); break;
        case 1: paused = 1; run = 0;
                snd_w_op(&s, &gone, SND_OP_PAUSE, eng_send, &e); break;
        case 2: if (paused) { paused = 0; run = 1; }
                snd_w_op(&s, &gone, SND_OP_RESTART, eng_send, &e); break;
        case 3: qn = 0; paused = 0; run = 0;
                snd_w_op(&s, &gone, SND_OP_RESET, eng_send, &e); break;
        default: snd_w_tick(&s, &gone, eng_send, &e);
                snd_w_autostart(&s, gone, qn); break;
        }
        if (!wctl_inv(&s) || e.viol || gone) return 1;
    }
    e.mask = 0;
    for (i = 0; i < 4; i++) {
        snd_w_tick(&s, &gone, eng_send, &e);
        snd_w_autostart(&s, gone, qn);
        if (!wctl_inv(&s) || e.viol || gone) return 1;
    }
    if (s.preset || s.pctl || e.pending) return 1;
    return e.running != run;
}

static int run_recording(const int *ops, int n, unsigned long mask)
{
    struct snd_wctl s;
    struct eng e;
    unsigned char gone = 0;
    int i, run = 0;
    memset(&s, 0, sizeof(s));
    memset(&e, 0, sizeof(e));
    e.mask = mask;
    for (i = 0; i < n; i++) {
        switch (ops[i]) {
        case 0: run = 1; snd_w_op(&s, &gone, SND_OP_START, eng_send, &e); break;
        case 1: run = 0; snd_w_op(&s, &gone, SND_OP_STOP, eng_send, &e); break;
        case 2: run = 0; snd_w_op(&s, &gone, SND_OP_RESET, eng_send, &e); break;
        default: snd_w_tick(&s, &gone, eng_send, &e); break;
        }
        if (!wctl_inv(&s) || e.viol || gone) return 1;
        /* a recording the application stopped takes no more data at once, though
           the engine's PAUSE be owed */
        if (!run && snd_w_taking(&s, 0)) return 1;
    }
    e.mask = 0;
    for (i = 0; i < 4; i++) {
        snd_w_tick(&s, &gone, eng_send, &e);
        if (!wctl_inv(&s) || e.viol || gone) return 1;
    }
    if (s.preset || s.pctl || e.pending) return 1;
    return e.running != run;
}

static void wctl_interleavings(void)
{
    int ops[8], i, n, k, seqs;
    unsigned long mask, bad;

    /* playback: 5 operations, sequences of 6 */
    seqs = 5 * 5 * 5 * 5 * 5 * 5;
    bad = 0;
    for (k = 0; k < seqs; k++) {
        int x = k;
        for (i = 0; i < 6; i++) {
            ops[i] = x % 5;
            x /= 5;
        }
        for (mask = 0; mask < (1UL << BUSYBITS); mask++)
            if (run_playback(ops, 6, mask)) {
                if (bad < 3)
                    printf("FAIL playback sequence %d,%d,%d,%d,%d,%d busy mask %lx\n",
                           ops[0], ops[1], ops[2], ops[3], ops[4], ops[5], mask);
                bad++;
            }
    }
    checks++;
    if (bad) {
        fails++;
        printf("FAIL playback: %lu of %d sequences and busy patterns break a rule\n", bad,
               seqs * (1 << BUSYBITS));
    }

    /* recording: 4 operations, sequences of 6 */
    n = 6;
    seqs = 4 * 4 * 4 * 4 * 4 * 4;
    bad = 0;
    for (k = 0; k < seqs; k++) {
        int x = k;
        for (i = 0; i < n; i++) {
            ops[i] = x % 4;
            x /= 4;
        }
        for (mask = 0; mask < (1UL << BUSYBITS); mask++)
            if (run_recording(ops, n, mask)) {
                if (bad < 3)
                    printf("FAIL recording sequence %d,%d,%d,%d,%d,%d busy mask %lx\n",
                           ops[0], ops[1], ops[2], ops[3], ops[4], ops[5], mask);
                bad++;
            }
    }
    checks++;
    if (bad) {
        fails++;
        printf("FAIL recording: %lu of %d sequences and busy patterns break a rule\n", bad,
               seqs * (1 << BUSYBITS));
    }
}

static void wctl_tests(void)
{
    wctl_directed();
    wctl_interleavings();
}

int main(void)
{
    unsigned long v;
    unsigned char st;

    /* a wave format: PCM or IEEE float; 8, 16, 24 or 32 bits, float only at 32;
       one to eight channels; 2 kHz to 192 kHz; the alignment one frame */
    stalled();
    buf_done();
    ck(snd_format_ok(1, 16, 2, 44100, 4) == 1, "16-bit stereo PCM at 44.1 kHz");
    ck(snd_format_ok(1, 8, 1, 8000, 1) == 1, "8-bit mono PCM at 8 kHz");
    ck(snd_format_ok(1, 24, 6, 96000, 18) == 1, "24-bit six channels at 96 kHz");
    ck(snd_format_ok(1, 32, 8, 192000, 32) == 1, "32-bit eight channels at 192 kHz");
    ck(snd_format_ok(3, 32, 2, 48000, 8) == 1, "32-bit float stereo");
    ck(snd_format_ok(3, 16, 2, 48000, 4) == 0, "float at 16 bits");
    ck(snd_format_ok(2, 16, 2, 44100, 4) == 0, "not PCM or float");
    ck(snd_format_ok(1, 12, 2, 44100, 3) == 0, "12 bits");
    ck(snd_format_ok(1, 16, 0, 44100, 0) == 0, "no channel");
    ck(snd_format_ok(1, 16, 9, 44100, 18) == 0, "nine channels");
    ck(snd_format_ok(1, 16, 2, 1999, 4) == 0, "below 2 kHz");
    ck(snd_format_ok(1, 16, 2, 192001, 4) == 0, "above 192 kHz");
    ck(snd_format_ok(1, 16, 2, 44100, 3) == 0, "an alignment short of one frame");
    ck(snd_format_ok(1, 16, 2, 44100, 5) == 0, "an alignment past one frame");
    ck(snd_format_ok(1, 8, 1, 2000, 1) == 1, "the lowest rate");
    ck(snd_format_ok(1, 8, 1, 2001, 1) == 1, "a rate above the lowest");

    /* the ring: about 250 ms, 8 to 60 KB, a whole frame */
    ck(snd_ring_size(44100, 4) == 44100, "44.1 kHz stereo: 44,100 bytes");
    ck(snd_ring_size(8000, 1) == 8192, "8 kHz mono: the 8 KB floor");
    ck(snd_ring_size(2000, 1) == 8192, "2 kHz mono: the 8 KB floor");
    ck(snd_ring_size(48000, 4) == 48000, "48 kHz stereo: 48,000 bytes");
    ck(snd_ring_size(96000, 4) == 61440, "96 kHz stereo: the 60 KB ceiling");
    ck(snd_ring_size(192000, 32) == 61440, "192 kHz, eight channels: the ceiling");
    ck(snd_ring_size(44103, 4) == 44100, "a size cut to a whole frame");
    ck(snd_ring_size(44100, 3) == 33075, "an odd frame alignment, a whole number of frames");
    ck(snd_ring_size(44100, 0) == 0, "no frame: no ring");
    /* a ring at the floor is a whole frame too: 8,192 is a multiple of 1 and 2 */
    ck(snd_ring_size(2000, 2) % 2 == 0, "the floor is a whole frame");

    /* a stream's position: samples, milliseconds or bytes; an unknown type is bytes */
    ck(snd_position(SND_T_SAMPLES, 44100, 4, 44100, &v) == SND_T_SAMPLES && v == 11025,
       "44,100 bytes at 44.1 kHz stereo: 11,025 samples");
    ck(snd_position(SND_T_MS, 44100, 4, 44100, &v) == SND_T_MS && v == 250,
       "44,100 bytes at 44.1 kHz stereo: 250 ms");
    ck(snd_position(SND_T_MS, 1764, 4, 44100, &v) == SND_T_MS && v == 10, "1,764 bytes: 10 ms");
    ck(snd_position(SND_T_MS, 1, 4, 44100, &v) == SND_T_MS && v == 0, "one byte: no ms yet");
    ck(snd_position(SND_T_MS, 0xFFFFFFF0UL, 4, 44100, &v) == SND_T_MS && v > 0,
       "the counters wrapped: still a position");
    ck(snd_position(SND_T_BYTES, 1234, 4, 44100, &v) == SND_T_BYTES && v == 1234,
       "bytes asked: bytes answered");
    ck(snd_position(0x0008, 1234, 4, 44100, &v) == SND_T_BYTES && v == 1234,
       "SMPTE, which the driver does not answer: bytes");

    /* MIDI running status: a status byte sets it, F0h to F7h clear it, real-time
       bytes keep it; a data byte takes it, and with none is not a message */
    st = 0;
    ck(snd_running(&st, 0x3C90UL) == 0x3C90UL && st == 0x90, "a status byte: kept, set");
    ck(snd_running(&st, 0x7F3CUL) == 0x7F3C90UL && st == 0x90, "a data byte: the running status");
    ck(snd_running(&st, 0x40UL) == 0x4090UL && st == 0x90, "one data byte: the running status");
    ck(snd_running(&st, 0xFFFFFFF8UL) == 0xFFFFFFF8UL && st == 0x90, "a real-time byte: the status kept");
    ck(snd_running(&st, 0xF1UL) == 0xF1UL && st == 0, "a system common byte: the status cleared");
    ck(snd_running(&st, 0x40UL) == 0 && st == 0, "a data byte with no status: no message");
    ck(snd_running(&st, 0xF7UL) == 0xF7UL && st == 0, "F7h: cleared");
    st = 0;
    ck(snd_running(&st, 0x4090UL) == 0x4090UL && st == 0x90, "a note on: kept");
    ck(snd_running(&st, 0x3C80UL) == 0x3C80UL && st == 0x80, "a note off: the status changed");
    ck(snd_running(&st, 0x3CUL) == 0x3C80UL && st == 0x80, "a note off's data byte: the running status");

    /* the silence: All Sound Off then All Notes Off on each of sixteen channels */
    ck(SND_SILENCE == 32, "32 messages");
    ck(snd_alloff(0) == 0x78B0UL, "channel 1, All Sound Off (controller 120)");
    ck(snd_alloff(1) == 0x7BB0UL, "channel 1, All Notes Off (controller 123)");
    ck(snd_alloff(2) == 0x78B1UL, "channel 2, All Sound Off");
    ck(snd_alloff(31) == 0x7BBFUL, "channel 16, All Notes Off");
    ck((snd_alloff(30) & 0xF0UL) == 0xB0UL, "a control change");

    /* the device list's whole entries, held to what the answer's buffer holds */
    ck(snd_devcount(64, 1920) == 1, "one entry");
    ck(snd_devcount(65, 1920) == 1, "a part entry dropped");
    ck(snd_devcount(0, 1920) == 0, "no entry");
    ck(snd_devcount(1920, 1920) == 30, "the buffer's whole 30 entries");
    ck(snd_devcount(0xFFFFFFF0UL, 1920) == 30, "an answer past the buffer: held to it");
    ck(snd_devcount(64, 63) == 0, "a buffer short of one entry");
    ck(RDCU_AUDDEV_BYTES == 64 && (sizeof(unsigned long) != 4 || sizeof(struct rdcu_auddev) == 64),
       "the device entry is 64 bytes where a long is 32 bits, as snd_devcount counts");

    /* the close at the driver's end: the ring freed only after the engine took the
       close; refused past the deadline, the ring detached by its header once, the
       close asked again, and SND_DETACHED so that it is kept */
    {
        struct life_model m;
        ck(run_shutdown(&m, 0) == SND_CLOSED && m.closes == 1 && m.detaches == 0, "a close taken at once: closed");
        ck(run_shutdown(&m, 3) == SND_CLOSED && m.closes == 4 && m.detaches == 0,
           "a close refused three times, then taken: closed, never detached");
        ck(run_shutdown(&m, 499) == SND_CLOSED && m.detaches == 0, "a close taken just before the deadline: closed");
        ck(run_shutdown(&m, 600) == SND_CLOSED && m.detaches == 1 && m.detach_at >= 5000,
           "a close refused past the deadline, taken after the detach: detached once, then closed");
        ck(run_shutdown(&m, 0xFFFFFFFFUL) == SND_DETACHED && m.detaches == 1 && m.detach_at >= 5000 &&
           m.now >= 10000 && m.now < 10100, "a close refused for good: detached once after 5 s, kept after 5 s more");
    }

    /* the engine's answer: 0 taken, 0xFFFF and RDCU_E_BUSY asked again, anything
       else a failure; a long message's bytes advance only on a taken chunk */
    ck(snd_result(0) == SND_TAKEN, "a call taken");
    ck(snd_result(0xFFFF) == SND_AGAIN, "the busy or undelivered refusal: asked again");
    ck(snd_result(5) == SND_AGAIN, "RDCU_E_BUSY (5): asked again");
    ck(snd_result(1) == SND_FAILED && snd_result(2) == SND_FAILED && snd_result(7) == SND_FAILED,
       "a permanent refusal: not asked again");
    ck(snd_taken(0, 100, 0) == 100, "a chunk taken: its bytes counted");
    ck(snd_taken(0, 100, 0xFFFF) == 0, "a chunk refused as busy: nothing counted");
    ck(snd_taken(100, 50, 2) == 100, "a chunk refused for good: nothing counted");

    /* the engine's device: the synthesizer's reserved FFh, a port's own id */
    ck(snd_midi_dev(3, 0) == 3, "a USB MIDI port sends to its device");
    ck(snd_midi_dev(3, 1) == 0xFF, "the synthesizer sends to FFh");
    ck(snd_midi_dev(0xFF, 1) == 0xFF, "the synthesizer's reserved id");

    /* the transaction gate: the timer kept out from a request's making to its
       answer's reading, then served; a nested call keeps it out too */
    {
        struct snd_xact x;
        unsigned long read;
        memset(&x, 0, sizeof(x));
        g_req = g_ans = 0;
        g_timer = 0;
        ck(snd_xact_held(&x) == 0, "a free gate");
        snd_xact_begin(&x);
        g_req = 0x1234;
        if (snd_xact_try(&x)) fake_timer_run();
        g_ans = 0x5678;
        if (snd_xact_try(&x)) fake_timer_run();
        read = g_ans;
        snd_xact_end(&x);
        ck(!g_timer && g_req == 0x1234 && read == 0x5678,
           "the timer kept out while the request is made, sent and its answer read");
        if (snd_xact_try(&x)) fake_timer_run();
        snd_xact_end(&x);
        ck(g_timer && g_ans == 0xBAD, "the timer served once the call is over");
        snd_xact_begin(&x);
        snd_xact_begin(&x);
        snd_xact_end(&x);
        ck(snd_xact_try(&x) == 0, "a nested call keeps the timer out");
        snd_xact_end(&x);
        ck(snd_xact_held(&x) == 0 && snd_xact_try(&x) == 1, "the gate free after the last end");
        ck(snd_xact_held(&x) == 1, "the timer's try holds the gate it took");
        snd_xact_end(&x);
    }

    /* the short MIDI queue: kept in order while the engine is busy, dropped on a
       permanent refusal, held to its size */
    {
        struct snd_mq q;
        struct mq_model m;
        int i, ok;
        memset(&q, 0, sizeof(q));
        memset(&m, 0, sizeof(m));
        ck(snd_mq_put(&q, 0x90UL) && snd_mq_put(&q, 0x91UL), "two messages queued");
        m.busy = 1;
        ck(snd_mq_flush(&q, mq_send, &m) == SND_AGAIN && q.n == 2 && m.n == 0,
           "the engine busy: nothing sent, both kept");
        ck(snd_mq_flush(&q, mq_send, &m) == SND_TAKEN && q.n == 0 && m.n == 2 &&
           m.got[0] == 0x90UL && m.got[1] == 0x91UL, "then taken, in order");
        memset(&m, 0, sizeof(m));
        ok = snd_mq_put(&q, 0x80UL) && snd_mq_put(&q, 0x81UL);
        m.fail = 1;
        ck(ok && snd_mq_flush(&q, mq_send, &m) == SND_FAILED && q.n == 0 && m.n == 0,
           "a permanent refusal: the queue dropped");
        memset(&q, 0, sizeof(q));
        for (i = 0, ok = 1; i < SND_MQN; i++) ok = ok && snd_mq_put(&q, (unsigned long)i);
        ck(ok && q.n == SND_MQN, "the queue full");
        ck(!snd_mq_put(&q, 0x1234UL), "one more refused, not lost");
        memset(&m, 0, sizeof(m));
        ck(snd_mq_flush(&q, mq_send, &m) == SND_TAKEN && m.n == SND_MQN, "and all taken");
        ck(snd_mq_put(&q, 0x1234UL) && q.n == 1, "the queue usable again");
    }

    /* the messages accepted before a long message are sent first, so the long
       message does not overtake them */
    {
        struct snd_mq q;
        struct mq_model m;
        memset(&q, 0, sizeof(q));
        memset(&m, 0, sizeof(m));
        snd_mq_put(&q, 0x90UL);
        snd_mq_put(&q, 0x91UL);
        q.ahead = 1;                        /* the first was accepted before the long message */
        m.busy = 1;
        ck(snd_mq_ahead(&q, mq_send, &m) == SND_AGAIN && q.n == 2 && q.ahead == 1 && m.n == 0,
           "the ahead message kept while the engine is busy");
        ck(snd_mq_ahead(&q, mq_send, &m) == SND_TAKEN && q.n == 1 && q.ahead == 0 &&
           m.n == 1 && m.got[0] == 0x90UL, "then the ahead message sent, the rest kept");
        ck(snd_mq_flush(&q, mq_send, &m) == SND_TAKEN && q.n == 0 && m.n == 2 &&
           m.got[1] == 0x91UL, "then the rest sent");
        memset(&q, 0, sizeof(q));
        memset(&m, 0, sizeof(m));
        snd_mq_put(&q, 0x80UL);
        snd_mq_put(&q, 0x81UL);
        q.ahead = 2;
        m.fail = 1;
        ck(snd_mq_ahead(&q, mq_send, &m) == SND_FAILED && q.n == 0 && q.ahead == 0 && m.n == 0,
           "a permanent refusal drops the queue and its ahead count");
    }

    /* a long MIDI message's bytes still to send: a header in hand and bytes not
       yet taken; a header the timer already answered has none, so a caller that
       lost it to the timer sends nothing rather than reading past it */
    {
        char dummy;
        const void *p = &dummy;
        ck(snd_midi_more(p, 0, 100) == 1, "a long message with bytes left: a chunk to send");
        ck(snd_midi_more(p, 100, 100) == 0, "a long message all taken: none to send");
        ck(snd_midi_more(p, 101, 100) == 0, "a long message past its length: none to send");
        ck(snd_midi_more(NULL, 0, 100) == 0, "a header the timer answered: none to send");
    }

    /* a playback stream fills its ring only while no RESET the engine refused is
       waiting, since that RESET discards the ring when it is taken */
    ck(snd_wave_fill(0) == 1, "no RESET waiting: the ring is filled");
    ck(snd_wave_fill(1) == 0, "a RESET waiting: the ring is left alone");

    /* the wave stream's control state machine (design record 0035, section 6.1):
       every transition, then every interleaving that matters */
    wctl_tests();

    printf("sndmodel: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
