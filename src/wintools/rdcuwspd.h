/* rdcuwspd.h - the wheel helper's call that sends the saved pointer speed to the driver
   (design record 0024, section 3, question 803; roadmap task 6.4).

   Written new in rdc-usb-dos, for RDCUWHL.EXE, which WINUSB's WINWHEEL.EXE does the same
   for with its own, fixed ids and entry (record 0006, section 4). It holds no Windows call:
   the program gives the way to make INT 2Fh, to read the driver's public block and to wait,
   so that tests/wintools/whltest.c runs the same code against a model of the driver.

   The saved speed is WIN.INI [RdcUsbWheel] RdcUsbMouseSpeed, which the USB Tree writes
   (RDCUTR16.EXE). It is sent as RDCU_FN_SETOPT's RDCU_OPT_SPEED (interface 0.4 or later,
   record 0007, section 13) to the driver, which is found at run time as the USB Tree finds
   it (record 0024, E9): the ids C0h to FFh asked in turn, the answer 'RD' and 'CU', the
   public block's signature RDCB and the interface's major version. A speed outside 25 to
   400, and a driver that does not answer, or whose interface is older than 0.4, or that
   refuses, leave the speed as the driver has it (its /SPEED:n switch, or 100); nothing is
   said, as WINUSB says nothing. */
#ifndef RDCUWSPD_H
#define RDCUWSPD_H

#include "rdcuapi.h"

#if defined(M_I86) || defined(_M_I86)
#define WS_FAR __far
#else
#define WS_FAR
#endif

/* what ws_set_speed answers */
#define WS_SENT     0       /* the driver took the speed */
#define WS_NOSPEED  1       /* no speed saved, or one outside 25 to 400: nothing asked of the driver */
#define WS_NODRIVER 2       /* no driver of this major version answered */
#define WS_OLD      3       /* its interface is older than 0.4: no RDCU_FN_SETOPT */
#define WS_NOCALL   4       /* the call could not be made (DPMI refused the real-mode interrupt) */
#define WS_REFUSED  5       /* the driver's status was not RDCU_E_OK (standing aside, busy for good) */

#define WS_BUSY_TRIES   18  /* RDCU_E_BUSY tried again this many times, as the USB Tree does (record 0024, E3) */
#define WS_SETOPT_MINOR 4   /* the first interface that has RDCU_FN_SETOPT */

/* the registers INT 2Fh takes and gives */
struct ws_rm {
    unsigned ax, bx, cx, dx, di, es;
};

/* the program's side: int2f makes INT 2Fh with the registers and answers 1, or 0 where it
   could not be made (DPMI may fail to make it); block gives the bytes of the block at the
   real-mode seg:off of an answer, or NULL where they cannot be read; pause waits about 55 ms */
struct ws_io {
    int (*int2f)(struct ws_rm *r);
    const unsigned char WS_FAR *(*block)(unsigned seg, unsigned off);
    void (*pause)(void);
};

static void ws_clear(struct ws_rm *r)
{
    r->ax = r->bx = r->cx = r->dx = r->di = r->es = 0;
}

/* the driver's public block among the ids C0h to FFh, its id in *id; NULL where none answers
   with the signature RDCB and this program's major version */
static const unsigned char WS_FAR *ws_find(const struct ws_io *io, unsigned char *id)
{
    unsigned i;
    for (i = RDCU_MX_FIRST; i <= 0xFF; i++) {
        struct ws_rm r;
        const unsigned char WS_FAR *b;
        ws_clear(&r);
        r.ax = i << 8;
        if (!io->int2f(&r)) continue;
        if ((r.ax & 0xFF) != 0xFF || r.bx != RDCU_MX_BX || r.cx != RDCU_MX_CX) continue;
        b = io->block(r.es, r.di);
        if (!b) continue;
        if (b[RDCU_PB_SIG] != 'R' || b[RDCU_PB_SIG + 1] != 'D' || b[RDCU_PB_SIG + 2] != 'C' ||
            b[RDCU_PB_SIG + 3] != 'B')
            continue;
        if (b[RDCU_PB_VERSION + 1] != RDCU_API_MAJOR) continue;
        *id = (unsigned char)i;
        return b;
    }
    return 0;
}

/* pct sent to the driver as RDCU_OPT_SPEED. req is the request in DOS memory the driver can
   reach, at offset 0 of the real-mode segment reqseg (the call's ES:BX with BX 0); WS_ above */
static int ws_set_speed(const struct ws_io *io, struct rdcu_apireq WS_FAR *req, unsigned reqseg, int pct)
{
    const unsigned char WS_FAR *b;
    unsigned char id = 0;
    unsigned tries;
    int status;
    if (pct < RDCU_OPT_SPEEDMIN || pct > RDCU_OPT_SPEEDMAX) return WS_NOSPEED;
    b = ws_find(io, &id);
    if (!b) return WS_NODRIVER;
    if ((b[RDCU_PB_VERSION] | (unsigned)b[RDCU_PB_VERSION + 1] << 8) < WS_SETOPT_MINOR) return WS_OLD;
    for (tries = 0;; tries++) {
        struct ws_rm r;
        req->fn = RDCU_FN_SETOPT;
        req->status = 0;
        req->arg0 = RDCU_OPT_SPEED;
        req->arg1 = (unsigned long)pct;
        req->arg2 = 0;
        req->buflen = 0;                /* the option reads and writes no buffer (record 0007, section 13) */
        req->retlen = 0;
        req->buf = 0;
        req->rsv = 0;
        ws_clear(&r);
        r.ax = ((unsigned)id << 8) | RDCU_AL_CALL;
        r.es = reqseg;
        if (!io->int2f(&r)) return WS_NOCALL;
        /* the status in AX, where a busy driver answers and leaves the request as it was (record 0007, section 3.3) */
        status = (int)(short)r.ax;
        if (status != RDCU_E_BUSY || tries >= WS_BUSY_TRIES) break;
        io->pause();
    }
    return status == RDCU_E_OK ? WS_SENT : WS_REFUSED;
}

#endif
