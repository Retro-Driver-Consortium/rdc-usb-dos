/* nvdsafe.h - part of nvdtest.c: the data rules of design record 0052 on the
   controller model with a volatile write cache.

   The property: whenever the user is told "written" (a flush that succeeds) or
   "safe" (a removal answered positive, a stop that reads clean, a drive
   offered to Windows), every write told done is on the medium; after a fault
   the drive is not safe until it is taken away and started again, and no
   further write reaches it; after a request is told failed its command never
   executes; the pool's pages go only once the controller cannot use them.

   Each scenario: a write, a flush, a second write, a flush, then one of the
   ends, with one fault at one step, the end asked after the request or while
   it is in flight.

   Written new in rdc-usb-dos; test code. */

enum { P_W, P_R, P_F, P_E, P_S, P_N };
enum { K_ERR, K_LATE_IN, K_LATE_OUT, K_NEVER, K_CFS, K_CUT, K_N };
enum { E_FLUSH, E_REMOVE, E_RESTART, E_SUSPEND, E_HANDOVER, E_N };
static const char *const pn[P_N] = { "write", "read", "flush", "end's flush", "shutdown" };
static const char *const kn[K_N] = { "error", "late", "past its time-out", "never", "CFS", "unplug" };
static const char *const en[E_N] = { "flush", "safe removal", "restart", "suspend", "hand-over" };

static struct {
    int on, faulted, told_bad, told_fail;
    u32 n, lba[4], late_at_told;
    u8 seed[4];
    char name[120];
} sf;

static int sf_medium(u32 lba, u8 seed)
{
    u32 i;
    for (i = 0; i < 512; i++)
        if (M[0].ns[0].dur[lba * 512 + i] != (u8)(seed + i * 7)) return 0;
    return 1;
}

/* the user told "written" or "safe" */
static void sf_told(const char *how)
{
    u32 i;
    char w[220];
    int lost = 0;
    for (i = 0; i < sf.n; i++)
        if (!sf_medium(sf.lba[i], sf.seed[i])) lost = 1;
    sprintf(w, "told \"%s\" and every write told done is on the medium", how);
    CHECK(!lost, w);
    sprintf(w, "not told \"%s\" after the drive became not safe", how);
    CHECK(!sf.told_bad, w);
}

static void sf_pages_freed(void *p)
{
    if (!sf.on || (u8 *)p < M[0].arena || (u8 *)p >= M[0].arena + NVM_ARENA) return;
    CHECK(!M[0].gone && (!((M[0].cc & 1) || (M[0].csts & 1)) || !master_on()),
          "the pool's pages freed only with the controller disabled or cut off");
}

/* the hot plug sees it pulled: configuration space all ones */
static void sf_tick(void)
{
    if (!sf.on) return;
    if (M[0].held) {
        M[0].now_ms = now_us / 1000UL;
        nvm_tick(&M[0]);
    }
    if (M[0].gone && fn_at(NV0) != NULL) put(fn_at(NV0), 0, 4, 0xFFFFFFFFUL);
}

/* a request just answered: told failed, its command must be dead */
static void sf_returned(void)
{
    if (!sf.on || rq_rc == 0) return;
    CHECK(!(M[0].held && (M[0].cc & 1) && (M[0].csts & 1) && master_on()),
          "told failed only once the command cannot execute any more");
}

static int sf_dma(struct nvm *m)
{
    (void)m;
    return master_on();
}

static void sf_ask(u32 lba, int write, int flush, u8 seed)
{
    u32 i;
    rq_d = nreg ? reg[0] : NULL;
    rq_lba = lba;
    rq_cnt = 1;
    rq_write = write;
    rq_flush = flush;
    if (write)
        for (i = 0; i < 512; i++) rq_buf[i] = (u8)(seed + i * 7);
    rq_owed = rq_d != NULL;
}

/* the request's answer taken: 0 done. No disk: not done. */
static int sf_answer(int asked)
{
    u32 t;
    if (!asked) return -1;
    for (t = 0; t < 70000 && (rq_owed || rdcu_ctx_parked(wk)); t++) tick();
    CHECK(!rq_owed, "the request ends");
    if (rq_rc != 0) {
        if (!sf.told_fail) sf.late_at_told = M[0].late_ran;
        sf.told_fail = 1;
        if (rq_write || rq_flush) sf.faulted = sf.told_bad = 1;     /* a read that fails loses nothing */
    }
    return rq_rc;
}

static int sf_request(u32 lba, int write, int flush, u8 seed)
{
    int asked;
    sf_ask(lba, write, flush, seed);
    asked = rq_owed;
    return sf_answer(asked);
}

static void sf_write(u32 lba, u8 seed)
{
    if (sf_request(lba, 1, 0, seed) == 0) {
        sf.lba[sf.n] = lba;
        sf.seed[sf.n++] = seed;
    }
}

/* every disk's cache written, as the interface's flush of all answers */
static void sf_flush_all(const char *how)
{
    int failed = 0, i, asked;
    for (i = 0; i < nreg; i++) {
        rq_d = reg[i];
        rq_write = 0;
        rq_flush = 1;
        rq_owed = 1;
        asked = 1;
        if (sf_answer(asked) != 0) failed = 1;
    }
    if (!failed && rdcu_nvb_unsafe_gone() == 0) sf_told(how);
}

static void sf_arm(int point, int kind)
{
    int op = point == P_W ? 2 : point == P_R ? 3 : 1;
    if (point == P_S) {
        M[0].shst_delay_ms = 0xFFFFFFFFUL;
        sf.faulted = sf.told_bad = 1;       /* a flush not confirmed: nothing after it is told safe */
        return;
    }
    switch (kind) {
    case K_ERR: M[0].fail_op = op; break;
    case K_LATE_IN: M[0].hold_op = op; M[0].hold_ms = 2000; break;
    case K_LATE_OUT: M[0].hold_op = op; M[0].hold_ms = 15000; break;
    case K_NEVER: M[0].hold_op = op; M[0].hold_ms = 0; break;
    case K_CFS: M[0].cfs_on_cmd = op; break;     /* (opcode + 1) of an I/O command */
    case K_CUT: M[0].cut_op = op; break;
    }
}

/* whether the armed fault, met, leaves the drive not safe */
static void sf_met(int point, int kind, u32 fired0, u32 resets0, const struct rdcu_nvc *c)
{
    int met = M[0].fired != fired0;
    if (met && kind != K_LATE_IN && !(point == P_R && kind == K_ERR)) sf.faulted = 1;
    if (c != NULL && c->resets != resets0) sf.faulted = 1;
    if (sf.faulted) sf.told_bad = 1;
}

/* the end, asked; returns when it is answered. during: a request still in
   flight, waited for after the end was asked */
static void sf_end(int end, int during, int asked)
{
    struct rdcu_nvc *c = slot_of(NV0);
    struct rdcu_nv_offered r;
    unsigned long loc, gen;
    int clean = 0, answered = 0, stops = c != NULL && c->state == RDCU_NV_LIVE;
    u32 t;
    switch (end) {
    case E_FLUSH:
        if (during) (void)sf_answer(asked);
        sf_flush_all("written");
        return;
    case E_REMOVE:
        rdcu_nv_side->stop(NV0, 1);
        for (t = 0; t < 45000 && !(answered = rdcu_nv_side->answer(&loc, &gen, &clean)); t++) tick();
        if (during) (void)sf_answer(asked);
        if (M[0].gone) rdcu_nv_side->gone(NV0, 1);
        if (answered && clean) sf_told("safe to remove");
        return;
    case E_RESTART:
        rdcu_nv_down(RDCU_TB_STOP);
        for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
        CHECK(rdcu_nv_down_done(), "the restart's stop ends");
        c = slot_of(NV0);
        if (stops && c != NULL && c->has_outcome && c->outcome == RDCUNV_OUT_CLEAN) sf_told("clean at the restart");
        if (during) (void)sf_answer(asked);
        return;
    default:
        rdcu_nv_down(end == E_SUSPEND ? RDCU_TB_SUSPEND : RDCU_TB_HANDOVER);
        for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
        CHECK(rdcu_nv_down_done(), "the stop ends");
        if (during) (void)sf_answer(asked);
        for (t = 0; t < 70000 && !rdcu_nv_out(); t++) tick();
        run_ms(5);
        if (end == E_HANDOVER && rdcu_nv_offered(0, &r)) sf_told("the drive offered to Windows");
        rdcu_nv_up();
        for (t = 0; t < 6000; t++) tick();
        sf_flush_all("written after the start again");
        return;
    }
}

/* the drive not safe: no further write reaches it, a flush answers an error,
   a removal is not answered safe, it is not offered */
static void sf_after(void)
{
    u32 writes = M[0].writes, i;
    unsigned long loc, gen;
    int clean = 0, answered = 0;
    if (M[0].gone) return;
    if (nreg) {
        CHECK(sf_request(30, 1, 0, 9) != 0, "a later write is refused");
        CHECK(M[0].writes == writes, "no later write reaches the drive");
        for (i = 0; i < 2; i++) CHECK(sf_request(0, 0, 1, 0) != 0, "a later flush answers an error, again too");
        rdcu_nv_side->stop(NV0, 1);
        for (i = 0; i < 45000 && !(answered = rdcu_nv_side->answer(&loc, &gen, &clean)); i++) tick();
        CHECK(!answered || !clean, "a later removal is not answered safe");
    }
}

static void sf_scenario(int point, int kind, int end, int during)
{
    struct rdcu_nvc *c;
    u32 fired0, resets0;
    int asked = 0;
    sprintf(sf.name, "data: %s %s, %s%s", pn[point], point == P_S ? "never done" : kn[kind],
            during ? "while in flight: " : "then ", en[end]);
    fresh(sf.name);
    if (rq_owed || rdcu_ctx_parked(wk)) {
        printf("FAILED %s: the worker left busy by the case before\n", sf.name);
        exit(1);
    }
    sf.on = 1;
    sf.faulted = sf.told_bad = sf.told_fail = 0;
    sf.n = 0;
    M[0].track = M[0].reset_loses = 1;
    M[0].dma_ok = sf_dma;
    nvm_add_ns(&M[0], 1, 9);
    c = up_one(NV0, 0, 1);
    CHECK(c != NULL && nreg == 1, "the drive served");
    if (c == NULL || nreg == 0) return;
    sf_write(10, 1);
    CHECK(sf_request(0, 0, 1, 0) == 0, "the first flush");
    fired0 = M[0].fired;
    resets0 = c->resets;
    if (point == P_W) sf_arm(point, kind);
    if (during && point == P_W) {
        sf_ask(20, 1, 0, 2);
        asked = rq_owed;
        run_ms(50);
    } else {
        sf_write(20, 2);
        if (point == P_R) {
            sf_arm(point, kind);
            if (during) {
                sf_ask(10, 0, 0, 0);
                asked = rq_owed;
                run_ms(50);
            } else {
                (void)sf_request(10, 0, 0, 0);
            }
        }
        if (point == P_F) sf_arm(point, kind);
        if (during && point == P_F) {
            sf_ask(0, 0, 1, 0);
            asked = rq_owed;
            run_ms(50);
        } else if (!(during && point == P_R)) {
            if (sf_request(0, 0, 1, 0) == 0) {
                sf_met(point, kind, fired0, resets0, c);
                sf_told("written");
            }
        }
    }
    if (point == P_E || point == P_S) sf_arm(point, kind);
    sf_met(point, kind, fired0, resets0, slot_of(NV0));
    sf_end(end, during, asked);
    sf_met(point, kind, fired0, resets0, slot_of(NV0));
    run_ms(16000);                      /* a command still held would run now */
    if (sf.faulted) {
        sf_after();
    }
    CHECK(!sf.told_fail || sf.late_at_told == M[0].late_ran, "a command told failed never executes later");
    sf.on = 0;
}

/* the drive pulled, the hot plug's report of it, and the drive back */
static void sf_pull(u32 gen)
{
    nvm_cut(&M[0]);
    put(fn_at(NV0), 0, 4, 0xFFFFFFFFUL);
    rdcu_nv_side->gone(NV0, gen);
    run_ms(20);
}

static void sf_back(u32 gen)
{
    u32 t;
    M[0].gone = 0;
    M[0].cc = M[0].csts = 0;
    put(fn_at(NV0), 0, 4, 0xA8041234UL);
    put(fn_at(NV0), 4, 2, 0);
    rdcu_nv_side->placed(NV0, gen, PORT, 0xA8041234UL);
    for (t = 0; t < 3000 && rdcu_nv_starting(); t++) tick();
    run_ms(5);
}

static struct blkdev *sf_disk(int i)
{
    int k;
    for (k = 0; k < nreg; k++)
        if (((struct rdcu_nvd *)reg[k]->priv)->c->loc == (i ? NV1 : NV0)) return reg[k];
    return NULL;
}

static int sf_op(struct blkdev *d, u32 lba, int write, int flush)
{
    if (d == NULL) return -1;
    return request(d, lba, 1, write, flush);
}

/* a safe removal asked and answered: the answer (1 stopped, 0 refused, -1 refused for
   data not written before), or -2 for none */
static int sf_remove(u32 gen)
{
    unsigned long loc, g;
    int clean = 0;
    u32 t;
    rdcu_nv_side->stop(NV0, gen);
    for (t = 0; t < 40000; t++) {
        if (rdcu_nv_side->answer(&loc, &g, &clean)) return clean;
        tick();
    }
    return -2;
}

/* a drive pulled with data in its cache is refused one safe removal once it is back, and
   not a second one; one that lost nothing, or was refused already, none */
static void c_safety_owed(void)
{
    int how;
    for (how = 0; how < 7; how++) {
        static const char *const name[] = {
            "owed: written, pulled, back", "owed: written and flushed", "owed: read only",
            "owed: a write fails, refused, then pulled", "owed: Windows' driver marked it, then pulled",
            "owed: pulled again before its answer", "owed: a restart's stop refuses it for another reason" };
        unsigned long loc, gen;
        int clean = 0;
        u32 t;
        fresh(name[how]);
        nvm_add_ns(&M[0], 1, 9);
        CHECK(up_one(NV0, 0, 1) != NULL && nreg == 1, "served");
        if (nreg != 1) return;
        if (how != 2 && how != 4) CHECK(sf_op(sf_disk(0), 1, 1, 0) == 0, "written");
        if (how == 1) CHECK(sf_op(sf_disk(0), 0, 0, 1) == 0, "flushed");
        if (how == 2) CHECK(sf_op(sf_disk(0), 1, 0, 0) == 0, "read");
        if (how == 3) {
            M[0].fail_op = 2;
            CHECK(sf_op(sf_disk(0), 2, 1, 0) != 0, "the write fails");
            CHECK(sf_remove(1) == 0, "its removal refused");
        }
        if (how == 4) {
            rdcu_nv_down(RDCU_TB_HANDOVER);
            for (t = 0; t < 8000 && !(rdcu_nv_down_done() && rdcu_nv_out()); t++) tick();
            run_ms(5);
            ho_marked = 1;
            rdcu_nv_up();
            for (t = 0; t < 6000; t++) tick();
            ho_marked = 0;
        }
        sf_pull(1);
        sf_back(3);
        CHECK(sf_disk(0) != NULL && sf_op(sf_disk(0), 3, 1, 0) == 0 && sf_op(sf_disk(0), 0, 0, 1) == 0, "back, it serves");
        if (how == 5) {
            rdcu_nv_side->stop(NV0, 3);
            sf_pull(3);
            (void)rdcu_nv_side->answer(&loc, &gen, &clean);
            sf_back(5);
            CHECK(sf_remove(5) == -1, "nobody heard the answer: told now");
            CHECK(sf_remove(5) == 1, "once");
            continue;
        }
        if (how == 6) {
            rdcu_nv_close();
            CHECK(sf_remove(3) == 0, "refused as the controllers stop");
            rdcu_nv_up();
            run_ms(5);
        }
        if (how == 1 || how == 2 || how == 3) {
            CHECK(sf_remove(3) == 1, "nothing left to say: stopped at once");
            continue;
        }
        CHECK(sf_remove(3) == -1, "refused for the data not written");
        CHECK(sf_disk(0) != NULL && sf_op(sf_disk(0), 4, 1, 0) == 0, "nothing stopped: it serves on");
        CHECK(sf_remove(3) == 1, "the next one is made");
        CHECK(sf_disk(0) == NULL, "and its disk is out");
    }
}

/* two drives: one's failure is neither hidden by the other nor taken for it;
   a replug starts a drive anew, the hot plug's handle made anew does not */
static void c_safety_two(void)
{
    unsigned long loc, gen;
    int clean = 0, answered = 0;
    u32 t;

    fresh("data: two drives, one's flush fails, then it is pulled");
    nvm_add_ns(&M[0], 1, 9);
    nvm_add_ns(&M[1], 1, 9);
    CHECK(up_one(NV0, 0, 1) != NULL && up_one(NV1, 1, 2) != NULL && nreg == 2, "both served");
    if (nreg != 2) return;
    CHECK(sf_op(sf_disk(0), 1, 1, 0) == 0 && sf_op(sf_disk(1), 1, 1, 0) == 0, "both written");
    M[0].fail_op = 1;
    CHECK(sf_op(sf_disk(0), 0, 0, 1) != 0, "the first's flush fails");
    CHECK(sf_op(sf_disk(1), 0, 0, 1) == 0 && sf_op(sf_disk(1), 2, 1, 0) == 0, "the other serves on");
    CHECK(sf_op(sf_disk(0), 0, 0, 1) != 0, "the first's later flush answers an error");
    sf_pull(1);
    CHECK(sf_disk(0) == NULL, "its disk gone");
    CHECK(rdcu_nvb_unsafe_gone() == 1, "a flush of all still reports the one that went");
    CHECK(sf_op(sf_disk(1), 0, 0, 1) == 0, "the other's own flush is its own");
    sf_back(3);
    CHECK(sf_disk(0) != NULL && rdcu_nvb_unsafe_gone() == 0, "plugged in again: started anew");
    CHECK(sf_op(sf_disk(0), 3, 1, 0) == 0 && sf_op(sf_disk(0), 0, 0, 1) == 0, "it serves again");
    rdcu_nv_side->stop(NV1, 2);
    for (t = 0; t < 5000 && !(answered = rdcu_nv_side->answer(&loc, &gen, &clean)); t++) tick();
    CHECK(answered && clean && loc == NV1, "the other is safe to remove");

    fresh("data: told failed only once disabled where Bus Master stays on");
    nvm_add_ns(&M[0], 1, 9);
    CHECK(up_one(NV0, 0, 1) != NULL && nreg == 1, "served");
    M[0].dis_delay_ms = 300;
    M[0].lose_next = 1;
    fn_at(NV0)->stuck_bm = 1;
    rq_d = sf_disk(0);
    rq_lba = 1;
    rq_cnt = 1;
    rq_write = 1;
    rq_flush = 0;
    rq_owed = 1;
    run_ms(100);
    rdcu_nv_side->stop(NV0, 1);
    for (t = 0; t < 70000 && rq_owed; t++) tick();
    CHECK(!rq_owed && rq_rc != 0 && !(M[0].csts & 1), "the controller read disabled when the write is answered");

    fresh("data: a flush of all while a stop is under way");
    nvm_add_ns(&M[0], 1, 9);
    CHECK(up_one(NV0, 0, 1) != NULL && nreg == 1, "served");
    M[0].shst_delay_ms = 0xFFFFFFFFUL;
    rdcu_nv_side->stop(NV0, 1);
    for (t = 0; t < 100 && nreg != 0; t++) tick();
    CHECK(nreg == 0, "its disks out, its shutdown still waited for");
    CHECK(rdcu_nvb_unsafe_gone() != 0, "a flush of all does not answer as if nothing were left");

    fresh("data: Windows left a controller that does not read disabled");
    nvm_add_ns(&M[0], 1, 9);
    CHECK(up_one(NV0, 0, 1) != NULL, "served");
    rdcu_nv_down(RDCU_TB_HANDOVER);
    for (t = 0; t < 8000 && !(rdcu_nv_down_done() && rdcu_nv_out()); t++) tick();
    run_ms(5);
    M[0].csts |= 1;
    M[0].last_wr_cc = 0x12345678UL;
    rdcu_nv_up();
    for (t = 0; t < 3000; t++) tick();
    CHECK(M[0].last_wr_cc == 0x12345678UL && nreg == 0, "CC.EN 0 with CSTS.RDY 1: left as found");

    fresh("data: a write fails, then the hot plug's handle is made anew");
    nvm_add_ns(&M[0], 1, 9);
    CHECK(up_one(NV0, 0, 1) != NULL && nreg == 1, "served");
    if (nreg != 1) return;
    M[0].fail_op = 2;
    CHECK(sf_op(sf_disk(0), 1, 1, 0) != 0, "the write fails");
    rdcu_nv_side->gone(NV0, 7);         /* a late report of another generation: nothing taken away */
    rdcu_nv_down(RDCU_TB_STOP);
    for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    rdcu_nv_side->drop();
    run_ms(5);
    rdcu_nv_up();
    put(fn_at(NV0), 4, 2, 0);
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    for (t = 0; t < 3000 && rdcu_nv_starting(); t++) tick();
    run_ms(5);
    CHECK(sf_disk(0) == NULL || (sf_op(sf_disk(0), 2, 1, 0) != 0 && sf_op(sf_disk(0), 0, 0, 1) != 0),
          "never pulled: still not safe");

    fresh("data: Windows' driver marked the drive");
    nvm_add_ns(&M[0], 1, 9);
    CHECK(up_one(NV0, 0, 1) != NULL && nreg == 1, "served");
    rdcu_nv_down(RDCU_TB_HANDOVER);
    for (t = 0; t < 8000 && !(rdcu_nv_down_done() && rdcu_nv_out()); t++) tick();
    run_ms(5);
    ho_marked = 1;
    rdcu_nv_up();
    for (t = 0; t < 6000; t++) tick();
    ho_marked = 0;
    CHECK(sf_disk(0) != NULL, "started again, its disk back");
    CHECK(sf_op(sf_disk(0), 1, 0, 0) == 0, "read");
    CHECK(sf_op(sf_disk(0), 2, 1, 0) != 0 && sf_op(sf_disk(0), 0, 0, 1) != 0, "no write, and a flush answers an error");

    fresh("data: a drive Windows left enabled, the handle made anew");
    nvm_add_ns(&M[0], 1, 9);
    CHECK(up_one(NV0, 0, 1) != NULL, "placed on a port empty at the start");
    rdcu_nv_down(RDCU_TB_HANDOVER);
    for (t = 0; t < 8000 && !rdcu_nv_down_done(); t++) tick();
    run_ms(5);
    rdcu_nv_side->drop();
    run_ms(5);
    M[0].cc |= 1;
    M[0].csts |= 1;
    M[0].last_wr_cc = 0x12345678UL;
    put(fn_at(NV0), 4, 2, 6);
    rdcu_nv_up();
    rdcu_nv_side->placed(NV0, 1, PORT, 0xA8041234UL);
    for (t = 0; t < 3000 && rdcu_nv_starting(); t++) tick();
    run_ms(50);
    CHECK(M[0].last_wr_cc == 0x12345678UL && get(fn_at(NV0), 4, 2) == 6 && nreg == 0,
          "found enabled: left as found");
}

static void c_safety(void)
{
    int p, k, e;
    for (e = 0; e < E_N; e++) {
        for (p = P_W; p <= P_E; p++)
            for (k = 0; k < K_N; k++) sf_scenario(p, k, e, 0);
        if (e != E_FLUSH) sf_scenario(P_S, K_NEVER, e, 0);     /* a flush of all asks no shutdown */
    }
    for (e = E_REMOVE; e < E_N; e++)
        for (p = P_W; p <= P_F; p++)
            for (k = K_LATE_IN; k <= K_NEVER; k++) sf_scenario(p, k, e, 1);
}
