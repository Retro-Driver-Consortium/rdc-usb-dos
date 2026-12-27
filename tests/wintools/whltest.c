/* whltest.c - the host test of the wheel helper's saved pointer speed (design record 0024,
   section 3, question 803; roadmap task 6.4): src/wintools/rdcuwspd.h run against a model of
   the driver's INT 2Fh, and src/wintools/rdcuwhl.c read for the one line that makes the
   program call it.

   The model answers the installation check at the ids it is given (each one as a driver,
   or as a near miss: a wrong signature, a wrong major version, an answer with AL 0 whose
   other registers are stale, a wrong 'RD'), and the call as the driver does (RDCU_FN_SETOPT's
   speed held to 25 to 400, retlen the value in force; RDCU_E_BUSY answered first where told
   to, the request left as it was). The test says what must reach it, and what must not.

   Build: wcl386 -q -bt=nt -l=nt -wx -we -I=src/include -I=src/wintools tests/wintools/whltest.c
   (or gcc -Isrc/include -Isrc/wintools). Run: whltest <path of src/wintools/rdcuwhl.c>.
   Test code; tests/wintools/whlalter.py makes the altered copies it must fail. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuwspd.h"

#define REQSEG  0x2000U
#define BLKSEG  0x3000U
#define BLKOFF  0x20U

static int bad, checks;

static void expect(int ok, const char *what)
{
    checks++;
    if (!ok) {
        printf("FAIL %s\n", what);
        bad++;
    }
}

/* ---- the model ---- */

struct fid {
    unsigned id;
    int al_ok;                  /* AL FFh; else 0 with the other registers as they were left */
    unsigned bx;                /* what BX holds */
    unsigned cx;                /* what CX holds */
    int real;                   /* the one that answers the call */
    unsigned char blk[RDCU_PB_BYTES];
};

static struct fid F[8];
static int nF;
static struct rdcu_apireq *g_req;
static int n_check, n_call, n_busy, n_pause, n_badcall;
static int called_ah[256];
static struct rdcu_apireq seen;         /* the request as the last call that took it read it */
static int busy_left;                   /* answers RDCU_E_BUSY this many times before the real answer */
static int final_status;                /* the real answer: RDCU_E_OK or a refusal */
static int fail_calls;                  /* the call's interrupt cannot be made */
static int fail_checks;                 /* no interrupt can be made */
static int block_null;                  /* the block cannot be read */

static void reset(void)
{
    memset(F, 0, sizeof(F));
    memset(called_ah, 0, sizeof(called_ah));
    memset(&seen, 0, sizeof(seen));
    nF = 0;
    n_check = n_call = n_busy = n_pause = n_badcall = 0;
    busy_left = 0;
    final_status = RDCU_E_OK;
    fail_calls = fail_checks = block_null = 0;
}

/* a driver at id: sig and the interface's version (major, minor); real where it takes the call */
static void add(unsigned id, int al_ok, unsigned bx, const char *sig, unsigned major, unsigned minor, int real)
{
    struct fid *f = &F[nF++];
    f->id = id;
    f->al_ok = al_ok;
    f->bx = bx;
    f->cx = RDCU_MX_CX;
    f->real = real;
    memcpy(f->blk + RDCU_PB_SIG, sig, 4);
    f->blk[RDCU_PB_VERSION] = (unsigned char)minor;
    f->blk[RDCU_PB_VERSION + 1] = (unsigned char)major;
    f->blk[RDCU_PB_ID] = (unsigned char)id;
}

static int int2f(struct ws_rm *r)
{
    unsigned ah = (r->ax >> 8) & 0xFF, al = r->ax & 0xFF;
    int i;
    if (fail_checks && al != RDCU_AL_CALL) {
        /* an interrupt DPMI could not make leaves the registers as an earlier answer left them */
        r->ax = (ah << 8) | 0xFF;
        r->bx = RDCU_MX_BX;
        r->cx = RDCU_MX_CX;
        r->es = BLKSEG;
        r->di = BLKOFF;
        return 0;
    }
    if (fail_checks || (al == RDCU_AL_CALL && fail_calls)) return 0;
    if (al == RDCU_AL_CALL) {
        n_call++;
        called_ah[ah]++;
        if (r->es != REQSEG || r->bx != 0) n_badcall++;
        for (i = 0; i < nF; i++)
            if (F[i].id == ah && F[i].real) break;
        if (i == nF) return 1;                  /* nobody there: AX as it was */
        if (busy_left > 0) {
            busy_left--;
            n_busy++;
            r->ax = RDCU_E_BUSY;                /* the request left as it was */
            return 1;
        }
        seen = *g_req;
        if (g_req->fn == RDCU_FN_SETOPT && g_req->arg0 == RDCU_OPT_SPEED) {
            unsigned long v = g_req->arg1;
            if (v != RDCU_OPT_ASK) g_req->retlen = v < RDCU_OPT_SPEEDMIN ? RDCU_OPT_SPEEDMIN : v > RDCU_OPT_SPEEDMAX ? RDCU_OPT_SPEEDMAX : v;
        }
        g_req->status = (unsigned short)final_status;
        r->ax = (unsigned)final_status;
        return 1;
    }
    n_check++;
    for (i = 0; i < nF; i++) {
        if (F[i].id != ah) continue;
        r->ax = (ah << 8) | (F[i].al_ok ? 0xFF : 0);
        r->bx = F[i].bx;
        r->cx = F[i].cx;
        r->es = BLKSEG + (unsigned)i;
        r->di = BLKOFF;
        return 1;
    }
    return 1;                                   /* not hooked: AL 0 */
}

static const unsigned char *block(unsigned seg, unsigned off)
{
    unsigned i = seg - BLKSEG;
    if (block_null || seg < BLKSEG || i >= (unsigned)nF || off != BLKOFF) return NULL;
    return F[i].blk;
}

static void pause_(void)
{
    n_pause++;
}

static int run(int pct)
{
    struct ws_io io;
    struct rdcu_apireq req;
    memset(&req, 0xA5, sizeof(req));            /* stale bytes in the request's memory */
    g_req = &req;
    io.int2f = int2f;
    io.block = block;
    io.pause = pause_;
    return ws_set_speed(&io, &req, REQSEG, pct);
}

#define DRV 0xC5U

/* a driver of the interface 0.minor at id C5 among near misses at C0 to C4 */
static void world(unsigned minor)
{
    reset();
    add(0xC0, 1, RDCU_MX_BX, "RDCX", RDCU_API_MAJOR, 5, 1);     /* a program of another make: wrong signature */
    add(0xC1, 0, RDCU_MX_BX, "RDCB", RDCU_API_MAJOR, 5, 1);     /* AL 0: not installed, the rest stale */
    add(0xC2, 1, 0x1234, "RDCB", RDCU_API_MAJOR, 5, 1);         /* AL FFh, but not 'RD' */
    add(0xC3, 1, RDCU_MX_BX, "RDCB", RDCU_API_MAJOR + 1, 0, 1); /* another major version */
    add(0xC4, 1, RDCU_MX_BX, "RDCB", RDCU_API_MAJOR, 5, 1);     /* AL FFh, but not 'CU' */
    F[nF - 1].cx = 0x4321;
    add(DRV, 1, RDCU_MX_BX, "RDCB", RDCU_API_MAJOR, minor, 1);
}

static void sent_ok(const char *what)
{
    char t[120];
    sprintf(t, "%s: the driver took one call", what);
    expect(n_call == 1, t);
    sprintf(t, "%s: the call went to the driver's id alone", what);
    expect(called_ah[DRV] == 1 && n_call == called_ah[DRV], t);
    sprintf(t, "%s: the request is RDCU_FN_SETOPT", what);
    expect(seen.fn == RDCU_FN_SETOPT, t);
    sprintf(t, "%s: the option is the pointer speed", what);
    expect(seen.arg0 == RDCU_OPT_SPEED, t);
    sprintf(t, "%s: ES:BX is the request's segment with BX 0", what);
    expect(n_badcall == 0, t);
    sprintf(t, "%s: no buffer is offered", what);
    expect(seen.buflen == 0 && seen.buf == 0, t);
}

static void readsrc(const char *path)
{
    FILE *f = fopen(path, "rb");
    static char text[65536];
    size_t n;
    char *p, *q, *w;
    int cnt = 0;
    const char *key = "GetProfileInt(\"RdcUsbWheel\", \"RdcUsbMouseSpeed\", 0)";
    if (!f) {
        printf("FAIL cannot read %s\n", path);
        bad++;
        return;
    }
    n = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[n] = 0;
    for (p = text; (p = strstr(p, key)) != NULL; p += strlen(key)) cnt++;
    expect(cnt == 1, "rdcuwhl.c reads [RdcUsbWheel] RdcUsbMouseSpeed once, default 0 (none saved: nothing sent)");
    q = strstr(text, "set_speed(GetProfileInt(\"RdcUsbWheel\", \"RdcUsbMouseSpeed\", 0));");
    expect(q != NULL, "rdcuwhl.c sends what it read");
    w = strstr(text, "GetModuleHandle(\"MOUSE\")");
    expect(w != NULL && q != NULL && q < w, "the speed is sent before the mouse driver is looked for, as WINUSB's helper does");
    expect(strstr(text, "ws_set_speed(&io,") != NULL, "rdcuwhl.c's set_speed makes rdcuwspd.h's call");
    expect(strstr(text, "GlobalDosAlloc(sizeof(struct rdcu_apireq))") != NULL,
           "the request is in DOS memory the driver can reach");
    expect(strstr(text, "GlobalDosFree(") != NULL, "that memory is freed");
    expect(strstr(text, "#include \"rdcuwspd.h\"") != NULL, "rdcuwhl.c includes rdcuwspd.h");
    expect(strstr(text, "\"MouseSpeed\"") == NULL, "no key not named RdcUsb... is read");
}

int main(int argc, char **argv)
{
    int i, r;
    static const int ok[] = { 25, 26, 100, 399, 400 };
    static const int out[] = { 0, 1, 24, 401, 1000, -5, -100 };
    char t[100];

    /* the speeds that are sent: each arrives as it is */
    for (i = 0; i < (int)(sizeof(ok) / sizeof(ok[0])); i++) {
        world(5);
        r = run(ok[i]);
        sprintf(t, "%d percent is sent", ok[i]);
        expect(r == WS_SENT, t);
        sent_ok(t);
        sprintf(t, "%d percent arrives as given", ok[i]);
        expect(seen.arg1 == (unsigned long)ok[i], t);
    }
    /* the speeds that are not: nothing is asked of anything */
    for (i = 0; i < (int)(sizeof(out) / sizeof(out[0])); i++) {
        world(5);
        r = run(out[i]);
        sprintf(t, "%d percent is not sent", out[i]);
        expect(r == WS_NOSPEED, t);
        sprintf(t, "%d percent: no interrupt made", out[i]);
        expect(n_check == 0 && n_call == 0, t);
    }
    /* the driver among near misses: found at C5, not at C0 to C4 */
    world(5);
    r = run(150);
    expect(r == WS_SENT, "the driver is found among near misses");
    expect(n_check == 6, "the ids were asked in turn from C0 to the driver's, then no more");
    /* the first and the last id are asked */
    reset();
    add(0xC0, 1, RDCU_MX_BX, "RDCB", RDCU_API_MAJOR, 5, 1);
    expect(run(80) == WS_SENT && called_ah[0xC0] == 1, "a driver at the first id C0 is found");
    reset();
    add(0xFF, 1, RDCU_MX_BX, "RDCB", RDCU_API_MAJOR, 5, 1);
    expect(run(80) == WS_SENT && called_ah[0xFF] == 1, "a driver at the last id FF is found");
    reset();
    add(0xBF, 1, RDCU_MX_BX, "RDCB", RDCU_API_MAJOR, 5, 1);
    expect(run(80) == WS_NODRIVER && n_call == 0, "an id below C0 is not asked");
    /* no driver, or none that can be read */
    reset();
    expect(run(80) == WS_NODRIVER, "no driver: nothing sent");
    expect(n_check == 64 && n_call == 0, "no driver: the 64 ids were asked, no call made");
    world(5);
    block_null = 1;
    expect(run(80) == WS_NODRIVER && n_call == 0, "a block that cannot be read is no driver");
    reset();
    add(0xC0, 1, RDCU_MX_BX, "RDCB", RDCU_API_MAJOR, 5, 1);
    fail_checks = 1;
    expect(run(80) == WS_NODRIVER && n_call == 0, "no interrupt can be made: no driver, nothing sent");
    /* only another major version's driver */
    reset();
    add(0xC3, 1, RDCU_MX_BX, "RDCB", RDCU_API_MAJOR + 1, 5, 1);
    expect(run(80) == WS_NODRIVER && n_call == 0, "a driver of another major version is left alone");
    /* the interface's minor version: 0.4 has the option, 0.3 has not */
    for (i = 0; i <= 5; i++) {
        world((unsigned)i);
        r = run(80);
        sprintf(t, "interface 0.%d", i);
        if (i >= 4) {
            expect(r == WS_SENT, t);
            sent_ok(t);
        } else {
            expect(r == WS_OLD && n_call == 0, t);
        }
    }
    /* the busy driver is asked again, up to 18 times, with a wait between */
    world(5);
    busy_left = 3;
    r = run(120);
    expect(r == WS_SENT && n_call == 4 && n_busy == 3 && n_pause == 3, "busy three times, then taken: four calls, three waits");
    expect(seen.arg1 == 120 && seen.fn == RDCU_FN_SETOPT, "the call that took it is whole");
    world(5);
    busy_left = 18;
    r = run(120);
    expect(r == WS_SENT && n_call == 19, "busy eighteen times, taken on the nineteenth call");
    world(5);
    busy_left = 19;
    r = run(120);
    expect(r == WS_REFUSED && n_call == 19 && n_pause == 18, "busy past the tries: refused after nineteen calls and eighteen waits");
    world(5);
    busy_left = 1000;
    r = run(120);
    expect(r == WS_REFUSED && n_call == 19, "busy for good: not asked without end");
    /* a refusal */
    world(5);
    final_status = RDCU_E_AWAY;
    r = run(120);
    expect(r == WS_REFUSED && n_call == 1 && n_pause == 0, "the driver standing aside refuses: said once, not tried again");
    world(5);
    final_status = RDCU_E_BADFN;
    expect(run(120) == WS_REFUSED, "an interface that does not know the function refuses");
    /* the call's interrupt cannot be made */
    world(5);
    fail_calls = 1;
    expect(run(120) == WS_NOCALL && n_call == 0, "a call DPMI could not make is said");
    /* the result of the asking is the one the speed took */
    world(5);
    r = run(400);
    expect(r == WS_SENT && seen.arg1 == 400, "the greatest speed");
    /* the program's source */
    if (argc > 1) readsrc(argv[1]);
    else {
        printf("FAIL no path of rdcuwhl.c given\n");
        bad++;
    }
    printf("whltest: %d checks, %d failures\n", checks, bad);
    return bad != 0;
}
