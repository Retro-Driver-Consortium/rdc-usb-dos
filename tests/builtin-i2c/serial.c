/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The serial touch screen of RDCULAP.BIN (src/builtin/dos/rdculapu.c and rdculapt.c, design record
   0062, section 8) on a model of a 16550A, the interrupt controllers, the vectors and the BIOS's
   data. The handler is a model of rdculapu.inc's here; the real one has serisr.py. The UART's part
   is adapted from rdc-winhid's src/core/touch/test/host/ttwport.c (docs/legal-provenance.md). */
#define LAP_NAMES
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
int strcmp(const char *, const char *);
#include "core.h"
#include "winring.h"
#include "rdculapg.h"
#include "rdculapu.h"
#include "calib.h"
#include "rdchcrc.h"
#include "rdculaps.h"

u8 low[0x500];
static struct rdculap_ser block;
static struct { u8 payload[510], places[256]; } peer;
static u16 seq = 2;

static struct {
    unsigned base, wired, ier, lcr, mcr, scr, fcr, dll, dlm, writes, no_fifo, no_scratch, busy, taken_over;
    int thre;
} u;
static u8 mask[2], far_ier;
static u32 ms;
static int stacks;                      /* a program over our vector that passes on */

#define VEC(irq) (*(u32 *)(low + 4 * ((irq) < 8 ? 8 + (irq) : 0x68 + (irq))))
#define OURS 0x12340456UL
#define OLD  0xF000EF57UL

static void interrupt(void)
{
    unsigned irq = u.wired;
    if (!(u.mcr & 8) || mask[irq >> 3] & 1 << (irq & 7)) return;
    if (VEC(irq) != OURS && !stacks) return;
    if (block.state != SER_ON) return;
    block.fired = 1;
    u.thre = 0;
}

u8 inb(u16 port)
{
    unsigned r = port - u.base;
    if (port == 0x21) return mask[0];
    if (port == 0xA1) return mask[1];
    if (port == 0x2E9) return far_ier;
    if (r > 7) return 0xFF;
    switch (r) {
    case 0: return (u8)(u.lcr & 0x80 ? u.dll : 0);
    case 1: return (u8)(u.lcr & 0x80 ? u.dlm : u.ier);
    case 2: return (u8)((u.fcr & 1 && !u.no_fifo ? 0xC0 : 0) | (u.thre ? 2 : 1));
    case 3: return (u8)u.lcr;
    case 4: return (u8)u.mcr;
    case 5: return (u8)(u.busy ? 0 : 0x60);
    case 7: return (u8)(u.no_scratch ? 0xFF : u.scr);
    }
    return 0;
}
void outb(u16 port, u8 v)
{
    unsigned r = port - u.base;
    if (port == 0x21) { mask[0] = v; return; }
    if (port == 0xA1) { mask[1] = v; return; }
    assert(r < 8);                      /* nothing else is written, no keyboard controller */
    ++u.writes;
    switch (r) {
    case 0: assert(u.lcr & 0x80); u.dll = v; break;     /* never a byte to the screen */
    case 1:
        if (u.lcr & 0x80) { u.dlm = v; break; }
        if ((v & 2) && !(u.ier & 2)) u.thre = 1;
        u.ier = v;
        break;
    case 2: u.fcr = v; break;
    case 3: u.lcr = v; break;
    case 4: u.mcr = v; break;
    case 7: if (!u.no_scratch) u.scr = v; break;
    }
}
void plat_udelay(u32 us) { ms += 1; (void)us; if (u.ier & 2 && u.thre) interrupt(); }
u32 plat_ms(void) { return ms; }

/* the pointer */
static int room = 1, released;
static struct win_event_entry last;
static unsigned given, presses, lifts, moved_ms;
static int reader = 1;
int pointer_route(void) { return reader; }
int rdchring_give(const struct win_event_entry *e)
{
    if (!room) return 0;
    assert(e->kind == WIN_RING_ABS && e->source == 0x30 && !(e->buttons & ~1));
    if (e->buttons && !last.buttons) {
        ++presses;                      /* where the pointer has been for two ticks */
        assert(e->x == last.x && e->y == last.y && ms - moved_ms >= 100);
    }
    if (e->x != last.x || e->y != last.y) moved_ms = ms;
    if (!e->buttons && last.buttons) ++lifts;
    last = *e;
    ++given;
    return 1;
}
void pointer_release_ring(void) { ++released; last.buttons = 0; }

static void machine(void)
{
    unsigned i;
    u.base = 0x2F8; u.wired = 3; u.lcr = 0x02; u.mcr = 0; u.scr = 0x5C; u.dll = 12;
    mask[0] = 0xB8; mask[1] = 0xFF;
    *(u16 *)(low + 0x400) = 0x3F8;
    *(u16 *)(low + 0x402) = 0x2F8;
    for (i = 0; i < 16; ++i) VEC(i) = OLD;
    block.vector = OURS;
}
static int as_found(void)
{
    return u.lcr == 0x02 && u.mcr == 0 && u.ier == 0 && u.scr == 0x5C && u.dll == 12 && !u.dlm &&
           !(u.fcr & 1) && mask[0] == 0xB8 && mask[1] == 0xFF && VEC(3) == OLD && VEC(4) == OLD;
}
static void start(const char *options)
{
    lap_serial_init(&block, options, peer.payload, &seq, 0);
}
static void bytes(const u8 *p, unsigned n)
{
    while (n--) {
        unsigned next = (block.head + 1) & (SER_RING - 1);
        if (next == block.tail) { block.err = 1; continue; }
        block.ring[block.head] = *p++;
        block.head = (u16)next;
    }
}
static void elo(unsigned status, unsigned x, unsigned y)
{
    u8 p[10] = { 'U', 'T' };
    unsigned sum = 0xAA, i;
    p[2] = (u8)status; p[3] = (u8)x; p[4] = (u8)(x >> 8); p[5] = (u8)y; p[6] = (u8)(y >> 8);
    for (i = 0; i < 9; ++i) sum += p[i];
    p[9] = (u8)sum;
    bytes(p, 10);
}
static void poll(void) { ms += 55; ++*(u32 *)(low + 0x46C); lap_serial_poll(); }
static void touch(unsigned x, unsigned y) { elo(2, x, y); poll(); poll(); poll(); }
static void lift(unsigned x, unsigned y) { elo(4, x, y); poll(); }
static int near(unsigned a, unsigned b) { return a - b + 40 <= 80; }
static void quiet(unsigned seconds) { unsigned i; for (i = 0; i < seconds * 18; ++i) poll(); }

static struct rdch_cal_record record;
static long skew;

static void put_fit(long q0, long q2, int right)
{
    u8 *n = peer.payload + LAP_FIT_NAMES + 12, *r = peer.places + 64;
    unsigned check;
    memcpy(n, peer.payload + LAP_SERIAL + LAP_SER_NAME, 12);
    memset(&record, 0, sizeof(record));
    record.mode = 2; record.points = 4; record.revision = 1; record.rotation = RDCH_CAL_UNBOUND;
    record.q[0] = q0; record.q[1] = skew; record.q[2] = q2; record.q[4] = 8192;
    assert(rdch_cal_encode(r, 64, &record));    /* as RDCULAPC.EXE writes it */
    check = lap_fit_check(n, r) + !right;
    n[6] = (u8)check; n[7] = (u8)(check >> 8);
    seq += 2;
}

int main(int argc, char **argv)
{
    const char *what = argc > 1 ? argv[1] : "";
    unsigned i;

    machine();
    if (!strcmp(what, "switch")) {
        static const char *const good[] = { "/SERIAL:COM2,ELO", "/V /serial:com2,elo", "/SERIAL:COM2,ELO,9600 /NOKBC",
            "/SERIAL:COM2,38400,PENMOUNT3000", "-SERIAL:COM2,ELO,IRQ3", "/SERIAL:COM2,EGALAX,1200,IRQ3/V" };
        static const char *const bad[] = { "/SERIAL:", "/SERIAL:COM2", "/SERIAL:COM5,ELO", "/SERIAL:COM2,AUTO",
            "/SERIAL:COM2,ELO,9601", "/SERIAL:COM2,ELO,57600", "/SERIAL:COM2,ELO,MTOUCH", "/SERIAL:COM2,ELO,IRQ7",
            "/SERIAL:COM2,ELO,IRQ", "/SERIAL:COM2,ELO,IRQ12", "/SERIAL:COM22,ELO", "/SERIAL:ELO,COM2",
            "/SERIAL:COM2,ELO,IRQ15", "/SERIAL:COM2,AVERYLONGNAMEINDEED", "/SERIAL:COM2,ELO,99999999999999" };
        i = (unsigned)atoi(argv[2]);
        if (i < 6) {
            start(good[i]);
            assert(block.result == SER_R_TAKEN && u.ier == 5 && !(mask[0] & 8) && VEC(3) == OURS);
            assert(u.dll == (i == 3 ? 3 : i == 5 ? 96 : 12) && u.lcr == 3 && block.com == 2);
        } else if (i < 6 + 15) {
            start(bad[i - 6]);
            assert(block.result == SER_R_WRONG && as_found() && !u.writes);
        } else if (i == 21) {
            start("/V /NOKBC /SERIALX /COM1");
            assert(!block.result && !u.writes);
        } else return 2;
        if (i >= 6) assert(!peer.payload[LAP_SERIAL] && !peer.payload[LAP_SERIAL + LAP_SER_NAME]);
        lap_serial_poll();
        lap_serial_release();
        lap_serial_again();
    } else if (!strcmp(what, "refused")) {      /* the port is as it was, whatever is wrong */
        static const int result[] = { 1, 4, 4, 4, 3, 5, 6, 1, 2, 4, 1, 1 };
        i = (unsigned)atoi(argv[2]);
        if (i == 0) *(u16 *)(low + 0x402) = 0;
        else if (i == 1) u.ier = 1;
        else if (i == 2) mask[0] = 0xB0;
        else if (i == 3) u.busy = 1;
        else if (i == 4) u.lcr = 0x82;
        else if (i == 5) u.no_fifo = 1;
        else if (i == 6) u.wired = 4;
        else if (i == 7) u.no_scratch = 1;
        else if (i == 10) *(u16 *)(low + 0x402) = 0x58;     /* it would reach the keyboard controller */
        else if (i == 11) *(u16 *)(low + 0x402) = 0xFFFF;   /* and round the top of the ports */
        else if (i == 8) *(u16 *)(low + 0x400) = 0x2F8;
        else if (i == 9) { *(u16 *)(low + 0x406) = 0x2E8; far_ier = 1; }
        else return 2;
        start("/SERIAL:COM2,ELO");
        assert(block.result == SER_R_CLAIM + result[i] && block.com == 2);
        u.ier &= ~1U; u.lcr &= 0x7F; mask[0] = 0xB8;
        assert(as_found() && *(u16 *)(low + 0x402) == (i == 10 ? 0x58 : i == 11 ? 0xFFFF : i ? 0x2F8 : 0));
        lap_serial_poll();
        lap_serial_again();
        assert(as_found() && !peer.payload[LAP_SERIAL]);
    } else if (!strcmp(what, "pointer")) {
        start("/SERIAL:COM2,ELO");
        assert(!*(u16 *)(low + 0x402) && *(u16 *)(low + 0x400) == 0x3F8);
        assert(peer.payload[LAP_SERIAL] == 1 && peer.payload[LAP_SERIAL + LAP_SER_NAME] == LAP_KIND_SERIAL);
        poll();
        assert(!given);
        touch(1024, 2048);
        assert(last.buttons == 1 && near(last.x, 16388) && near(last.y, 32776));
        touch(2048, 2048);
        assert(near(last.x, 32776) && presses == 1);
        room = 0;
        lift(2048, 2048);
        assert(last.buttons);
        room = 1;
        poll();
        assert(!last.buttons && lifts == 1);
        for (i = 0; i < 3; ++i) { elo(1, 500, 500); elo(4, 500, 500); }     /* three taps in one poll */
        quiet(1);
        assert(presses == 4 && lifts == 4);
        room = 0;                               /* the pointer has no room: nothing is lost */
        elo(1, 100, 100); elo(4, 100, 100); elo(1, 3000, 100); elo(4, 3000, 100);
        poll(); poll();
        assert(presses == 4);
        room = 1;
        quiet(1);
        assert(presses == 6 && lifts == 6 && near(last.x, 48011));
        quiet(300);                             /* silence is no fault */
        touch(1024, 2048);
        assert(last.buttons);
        quiet(9);                               /* a finger that does not move, or a cable pulled out */
        assert(last.buttons);
        quiet(2);
        assert(!last.buttons);
    } else if (!strcmp(what, "route")) {       /* another reader between the move and the press */
        start("/SERIAL:COM2,ELO");
        elo(1, 1024, 2048);
        poll();
        assert(given && !presses);
        reader = 2;
        last.x = last.y = 0;                    /* it has not seen the move */
        quiet(4);
        assert(presses == 1 && last.buttons && near(last.x, 16388));
    } else if (!strcmp(what, "faults")) {
        static const u8 half[] = { 'U', 'T', 2 };
        start("/SERIAL:COM2,ELO");
        touch(1024, 2048);
        block.err = 1;                          /* a line error */
        poll();
        assert(!last.buttons && lifts == 1);
        touch(1024, 2048); lift(1024, 2048); touch(1024, 2048);
        assert(!last.buttons);                  /* three reports are owed */
        touch(1024, 2048);
        assert(last.buttons);
        bytes(half, 3);                         /* a report that stops */
        quiet(1);
        assert(!last.buttons);
        for (i = 0; i < 4; ++i) touch(1024, 2048);
        assert(last.buttons);
        for (i = 0; i < 40; ++i) { static const u8 junk[5] = { 1, 2, 3, 4, 5 }; bytes(junk, 5); poll(); }
        assert(!last.buttons && u.ier == 5);
        for (i = 0; i < 200; ++i) { static const u8 junk[5] = { 1, 2, 3, 4, 5 }; bytes(junk, 5); poll(); }
        assert(as_found() && !*(u16 *)(low + 0x402) && !peer.payload[LAP_SERIAL]);
        given = 0;
        touch(1024, 2048);
        lap_serial_again();
        assert(!given && as_found());
    } else if (!strcmp(what, "storm")) {        /* the handler has silenced the port */
        start("/SERIAL:COM2,ELO");
        touch(1024, 2048);
        block.state = SER_DROPPED; u.ier = 0; mask[0] |= 8;
        i = u.writes;
        poll();
        assert(!last.buttons && lifts == 1 && u.writes == i && !peer.payload[LAP_SERIAL]);
        lap_serial_release(); lap_serial_again(); poll();
        assert(u.writes == i && u.ier == 0);
    } else if (!strcmp(what, "taken")) {        /* another program sets the port */
        start("/SERIAL:COM2,ELO");
        touch(1024, 2048);
        u.lcr = 0x1A; u.ier = 1;
        poll(); poll();
        assert(!last.buttons && u.lcr == 0x1A && u.ier == 1 && !(mask[0] & 8) && VEC(3) == OURS);
        i = u.writes;
        lap_serial_release(); lap_serial_again(); quiet(20);
        assert(u.writes == i);
    } else if (!strcmp(what, "set")) {          /* the same, seen only when Windows starts */
        start("/SERIAL:COM2,ELO");
        touch(1024, 2048);
        u.lcr = 0x1A;
        lap_serial_release();
        assert(block.state == SER_DROPPED && released == 1 && !peer.payload[LAP_SERIAL]);
        lap_serial_again();
        assert(block.state == SER_DROPPED && u.lcr == 0x1A);
        assert(u.ier == 5);                     /* the handler's to end */
        machine(); u.ier = 0; block.result = block.state = 0; block.old = 0;
        *(u16 *)(low + 0x402) = 0x2F8;
        start("/SERIAL:COM2,ELO");              /* seen before Windows, the lift still waiting */
        touch(1024, 2048);
        room = 0; released = 0;
        u.lcr = 0x1A;
        poll();
        assert(block.state == SER_DROPPED && last.buttons);
        lap_serial_release();
        assert(released == 1 && !last.buttons);
    } else if (!strcmp(what, "windows")) {      /* given back and taken again, with DOS's stacks over it */
        start("/SERIAL:COM2,ELO");
        stacks = argc > 2;
        if (stacks) VEC(3) = 0x00700100UL;
        touch(1024, 2048);
        lap_serial_release();
        assert(released == 1 && !u.ier && u.dll == 12 && mask[0] == 0xB8 && u.mcr == 0);
        assert(VEC(3) == (stacks ? 0x00700100UL : OLD) && !*(u16 *)(low + 0x402));
        lap_serial_poll();
        lap_serial_again();
        assert(u.ier == 5 && !(mask[0] & 8) && VEC(3) == (stacks ? 0x00700100UL : OURS));
        given = 0;
        touch(100, 100);
        assert(given == 2 && last.buttons);
        lap_serial_release();
        *(u16 *)(low + 0x402) = 0x2E8;          /* the table names another port by now */
        lap_serial_again();
        assert(u.ier == 5 && *(u16 *)(low + 0x402) == 0x2E8 && peer.payload[LAP_SERIAL] == 1);
        *(u16 *)(low + 0x402) = 0;
        lap_serial_release();
        u.ier = 1;                              /* Windows has left its driver there */
        lap_serial_again();
        assert(u.ier == 1 && !peer.payload[LAP_SERIAL]);
    } else if (!strcmp(what, "fit")) {
        start("/SERIAL:COM2,ELO");
        put_fit(-8192, 8192, 1);
        assert(!block.fitted);
        touch(1024, 2048);
        assert(near(last.x, 49147) && near(last.y, 32776) && block.fitted);
        lift(1024, 2048);
        skew = 700;                             /* everywhere what rdc-winhid's own code makes of it */
        put_fit(-7000, 7900, 1);
        for (i = 0; i < 64; ++i) {
            struct rdch_cal_point in = { (rdch_u16)((i & 7) * 9362), (rdch_u16)((i >> 3) * 9362) }, out;
            touch((i & 7) * 585, (i >> 3) * 585);
            rdch_cal_apply_affine(record.q, in, &out);
            assert(near(last.x, out.x) && near(last.y, out.y));
            lift((i & 7) * 585, (i >> 3) * 585);
        }
        skew = 0;
        put_fit(-8192, 8192, 1);
        touch(1024, 2048);
        assert(near(last.x, 49147));
        i = given;
        seq += 2;                               /* the keyboard's settings have moved, not the fit */
        touch(1100, 2048);
        assert(given == i + 1 && last.buttons);
        put_fit(4096, 0, 1);                    /* a new one while the finger is down */
        i = given;
        touch(1100, 2048);
        assert(given == i && last.buttons);
        lift(1100, 2048);
        assert(!last.buttons);
        touch(2048, 2048);
        assert(near(last.x, 16388) && last.buttons);
        lift(2048, 2048);
        put_fit(-8192, 8192, 0);              /* its check is wrong */
        touch(1024, 2048);
        assert(near(last.x, 16388));
        lift(1024, 2048);
        seq += 1;
        put_fit(4096, 0, 1);                    /* the count is odd: not read */
        touch(1024, 2048);
        assert(near(last.x, 16388) && !block.fitted);
    } else if (!strcmp(what, "fit at start")) {
        start("/SERIAL:COM2,ELO");
        put_fit(-8192, 8192, 1);
        lap_serial_release();
        machine();
        memset(&u, 0, sizeof(u));
        machine();
        block.result = 0;
        start("/SERIAL:COM2,ELO");
        assert(block.fitted == 1);
    } else if (!strcmp(what, "read")) {         /* by RDCULAPC.EXE */
        u8 *p = peer.payload;
        volatile u8 *s = peer.payload + LAP_SERIAL + LAP_SER_SAMPLE;
        start("/SERIAL:COM2,ELO");
        put_fit(-8192, 8192, 1);
        touch(1024, 2048);
        assert(last.buttons);
        ++p[LAP_BEAT]; p[LAP_ASK] = argc > 2 ? LAP_ASK_ANY : LAP_ASK_SERIAL;
        poll();
        assert(!last.buttons && lifts == 1);
        i = s[LAP_S_COUNT];
        given = 0;
        touch(1100, 2048);
        assert(s[LAP_S_COUNT] == i);            /* the finger from before */
        lift(1100, 2048);
        touch(1024, 2048);
        assert(!given && s[LAP_S_COUNT] != i && near(s[0] | s[1] << 8, 16388) &&
               s[LAP_S_FLAGS] == (LAP_S_DOWN | LAP_ASK_SERIAL << LAP_S_SCREEN));
        quiet(2);
        touch(1024, 2048);
        assert(!given);
        quiet(2);                               /* the program is gone */
        touch(1024, 2048);
        assert(!given);
        lift(1024, 2048);
        touch(1024, 2048);
        assert(given == 2 && near(last.x, 49147));
        p[LAP_ASK] = 1; ++p[LAP_BEAT];          /* another screen is read */
        touch(1024, 2048);
        assert(given == 3 && last.buttons);
    } else if (!strcmp(what, "press lost")) {   /* a press that waits when the program begins */
        start("/SERIAL:COM2,ELO");
        room = 0;
        touch(1024, 2048);
        ++peer.payload[LAP_BEAT]; peer.payload[LAP_ASK] = LAP_ASK_SERIAL;
        poll();
        room = 1;
        quiet(1);
        assert(!presses);
    } else return 2;
    return 0;
}
