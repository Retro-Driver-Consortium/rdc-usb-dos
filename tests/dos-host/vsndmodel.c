/* vsndmodel.c - the sound part of the Windows 3.x enhanced mode driver
   (src/win386/rdcuvsnd.c) on the build host, with the real engine, a model
   core (two machines' memory and the mappings) and a model device.
   vsndmodel.py runs it and its altered copies. */
#include <stdio.h>
#include <string.h>
#include "rdcuapi.h"
#include "rdcuvsnd.h"
#include "rdcuauen.h"
#include "rdcuaubw.h"

#define MEM     0x30000UL
#define SYS     1UL
#define BOX     2UL

/* page aligned: the block's head is read where it shares the ring's page */
static unsigned char store[3][MEM + 4096];
static unsigned char *mem[3];
/* the ring of the call being served, as the core locks it: one map of it */
static unsigned long ring_far, ring_len, ring_vm;
static int ring_taken, no_maps;
static int maps, unmaps, binds, unbinds, releases, idles, mutes, saves, bind_answer;
static unsigned long clock_ms = 1000;

/* The part's block of pages, which the engine's and the synthesizer's buffers are bound into
   (rdcuvaen.c, rdcuvasy.c): the whole model runs on buffers placed there. */
unsigned long rdcu_vaen_bytes(void);
char *rdcu_vaen_bind(char *at);
unsigned long rdcu_vasy_bytes(void);
char *rdcu_vasy_bind(char *at);
static double pages[65536 / sizeof(double)];
static int no_pages, placed;
unsigned long rdcu_vsnd_mem_bytes(void) { return rdcu_vaen_bytes() + rdcu_vasy_bytes(); }
void rdcu_vsnd_mem_bind(void *m) { (void)rdcu_vasy_bind(rdcu_vaen_bind(m)); placed++; }
static void *m_alloc(unsigned long n)
{
    if (no_pages || n > sizeof(pages)) return 0;
    /* VSND_PAGES_MOST is vsndmodel.py's, from rdcuvsnc.h: what DOS counts for this block */
    if (n > VSND_PAGES_MOST) {
        printf("the block of pages is more than DOS counts for it: %lu bytes\n", n);
        return 0;
    }
    memset(pages, 0, sizeof(pages));
    return pages;
}
static void m_free(void *p) { (void)p; }
/* the mappings still there; a machine's end takes one with its part not yet told */
static void *live[40];
static int m_mapped(const void *p)
{
    unsigned k;
    for (k = 0; k < 40; k++)
        if (p && live[k] == p) return 1;
    return 0;
}
static void m_note(void *was, void *now)
{
    unsigned k;
    for (k = 0; k < 40; k++)
        if (live[k] == was) {
            live[k] = now;
            return;
        }
}
static void *m_map(const struct rdcu_vcaller *c, unsigned long farptr, unsigned long bytes)
{
    unsigned long at = ((farptr >> 16) << 4) + (farptr & 0xFFFF);
    if (c->vm > 2 || at + bytes > MEM || no_maps) return 0;
    if (ring_taken || c->vm != ring_vm || farptr != ring_far || bytes > ring_len) return 0;
    ring_taken = 1;
    maps++;
    m_note(0, mem[c->vm] + at);
    return mem[c->vm] + at;
}
static void m_unmap(void *p, unsigned long bytes) { (void)bytes; m_note(p, 0); unmaps++; }
static unsigned long m_now(void) { return clock_ms; }
static void m_log(const char *line) { (void)line; }

/* DOS memory for the sound bridge: our block at OWN_AT, the other driver's at
   PEER_AT; its ring in "shared" memory */
#define OWN_AT  0x5000UL
#define PEER_AT 0x8000UL
static unsigned char dosmem[0x10000];
static unsigned long bridge_addr;
static unsigned long m_bridge_at(void) { return bridge_addr; }
static volatile unsigned char *m_dos(unsigned long lin)
{
    return lin < sizeof(dosmem) ? dosmem + lin : 0;
}

static struct rdcu_vpart_core core = {
    sizeof(struct rdcu_vpart_core), RDCU_VPART_ABI, m_alloc, m_free, m_map, m_unmap, m_now, m_log,
    m_bridge_at, m_dos, m_mapped
};

/* the model device: 48 kHz 16-bit stereo, a ring of 16 periods of 10 ms */
static unsigned char hwbuf[16 * 1920];
static unsigned char capbuf[16 * 1920];
static u32 hwpos;
static int starts, stops;
static int d_start(struct adev *a, int dir) { (void)a; (void)dir; starts++; return 0; }
static void d_stop(struct adev *a, int dir) { (void)a; (void)dir; stops++; }
static u32 d_pos(struct adev *a, int dir) { (void)a; (void)dir; return hwpos; }
static int midi_open;
static int d_midiin(struct adev *a, u8 *buf, int max, int cmd)
{
    (void)a;
    if (cmd) {
        midi_open = cmd == 1;
        return 0;
    }
    if (max < 1) return 0;
    buf[0] = 0xF8;
    return 1;
}
static struct adevops ops = { d_start, d_stop, d_pos, 0, 0, 0, 0, 0, 0, d_midiin };
static struct adev dev;

int rdcu_vsnd_bind(void)
{
    binds++;
    if (bind_answer) return bind_answer;
    memset(&dev, 0, sizeof(dev));
    dev.ops = &ops;
    dev.type = AT_USB;
    dev.caps = WINAC_OUT | WINAC_IN | WINAC_SYNTH | WINAC_MIDIIN;
    dev.insrcs = dev.insrc = AS_MIC;
    dev.in.buf = capbuf;
    dev.in.size = sizeof(capbuf);
    dev.in.period = 1920;
    dev.in.rate = 48000;
    dev.in.present = 1;
    dev.in.noflush = 1;
    strcpy(dev.name, "model");
    dev.out.buf = hwbuf;
    dev.out.size = sizeof(hwbuf);
    dev.out.period = 1920;
    dev.out.rate = 48000;
    dev.out.present = 1;
    dev.out.noflush = 1;
    dev.vol[MX_MASTER] = dev.vol[MX_WAVE] = dev.vol[MX_SYNTH] = dev.vol[MX_INGAIN] = 0xFFFFFFFFUL;
    return adev_register(&dev) < 0;
}
void rdcu_vsnd_unbind(void) { unbinds++; }
void rdcu_vsnd_release(void) { releases++; }
void rdcu_vsnd_open_idle(int d, int dir) { (void)d; (void)dir; idles++; }
void rdcu_audio_mute(int d, int mute) { (void)d; (void)mute; mutes++; }
void rdcu_api_audsave(unsigned long d) { (void)d; saves++; }

static int fails;
#define CHECK(what, cond) do { if (!(cond)) { printf("%s\n", what); fails++; } } while (0)

static const struct rdcu_vpart *p;

static unsigned short call(unsigned long vm, unsigned fn, unsigned long a0, unsigned long a1,
                           unsigned long a2, unsigned long farptr, void *buf, unsigned long len,
                           unsigned long *ret)
{
    struct rdcu_apireq r;
    struct rdcu_vcaller c;
    unsigned short st;
    memset(&r, 0, sizeof(r));
    r.fn = (unsigned short)fn;
    r.arg0 = a0;
    r.arg1 = a1;
    r.arg2 = a2;
    r.buf = farptr;
    r.buflen = len;
    c.vm = vm;
    ring_vm = vm;
    ring_far = fn == RDCU_FN_AUD_OPEN ? farptr : 0;
    ring_len = fn == RDCU_FN_AUD_OPEN ? len : 0;
    ring_taken = 0;
    st = p->call(&r, buf, &c);
    if (ret) *ret = r.retlen;
    return st;
}

#define FMT     (16UL | (2UL << 8))
#define AT      0x10000000UL            /* 1000:0000 */
#define AT2     0x20000000UL            /* 2000:0000 */
#define AT3     0x20100000UL            /* 2010:0000, its block's head in the same page */

static struct rdcu_ring *ring(unsigned long vm, unsigned long farptr, unsigned long size)
{
    struct rdcu_ring *r = (struct rdcu_ring *)(mem[vm] + ((farptr >> 16) << 4) + (farptr & 0xFFFF));
    memset(r, 0, RDCU_RING_BYTES);
    r->magic = RDCU_RING_MAGIC;
    r->size = size;
    return r;
}

static unsigned short open_dir(unsigned long vm, unsigned long farptr, unsigned long dir,
                               unsigned long fmt, unsigned long *h)
{
    unsigned long at = ((farptr >> 16) << 4) + (farptr & 0xFFFF);
    unsigned long len = RDCU_RING_BYTES + *(unsigned long *)(mem[vm <= 2 ? vm : 0] + (at < MEM - 8 ? at : 0) + 4);

    if (len > 0x10000UL - (farptr & 0xFFFF) || len < RDCU_RING_BYTES) len = 0x10000UL - (farptr & 0xFFFF);
    return call(vm, RDCU_FN_AUD_OPEN, dir, 48000, fmt, farptr, 0, len, h);
}

static unsigned short open_at(unsigned long vm, unsigned long farptr, unsigned long *h)
{
    return open_dir(vm, farptr, 0, FMT, h);
}

static void pass(int n)
{
    while (n--) {
        clock_ms += 10;
        hwpos = (hwpos + 1920) % sizeof(hwbuf);
        p->service(clock_ms);
    }
}

static union {
    unsigned long align;
    unsigned char b[32 + 4096 + sizeof(struct winbrmidi) + sizeof(struct winbrmidiin)];
} brmem;

/* The sound bridge: what the part publishes in the DOS block, and the other
   driver's ring played on the device. */
static void bridge(void)
{
    struct winbridge *own = (struct winbridge *)(dosmem + OWN_AT + 2272);
    struct winbridge *peer = (struct winbridge *)(dosmem + PEER_AT + 2272);
    struct winring *wr = (struct winring *)brmem.b;
    unsigned long beat;
    int was;

    CHECK("start for the bridge", p->start() == 0);
    pass(2);
    CHECK("no block, nothing written", !own->outs && !own->beat);
    bridge_addr = OWN_AT;
    pass(2);
    CHECK("a block without its mark is not written", !own->outs);
    own->magic = WINBR_MAGIC;
    pass(1);
    CHECK("the output is counted", own->outs == 1 && !own->state);
    own->peer = (PEER_AT >> 4) << 16;
    peer->magic = WINBR_MAGIC;
    wr->magic = WINRING_MAGIC;
    wr->size = 4096;
    peer->size = 4096;
    peer->rate = 48000;
    peer->state = 1;
    peer->lin = 0x200;          /* what a DOS driver leaves there is not taken */
    pass(2);
    CHECK("an address below the shared memory is no ring", !own->state);
    peer->lin = (unsigned long)brmem.b;
    was = starts;
    beat = own->beat;
    wr->wr = 4096;
    pass(3);
    CHECK("the ring is played", own->state == 1 && own->beat != beat && starts > was && wr->rd);
    peer->state = 0;
    pass(1);
    CHECK("a stopped ring is left", !own->state);
    peer->state = 1;
    pass(1);
    adev_unregister(&dev);
    pass(1);
    CHECK("a removed device is counted down", !own->outs && !own->state);
    CHECK("the device back", !rdcu_vsnd_bind());
    pass(1);
    CHECK("and up again", own->outs == 1 && own->state == 1);
    p->stop(0);
    CHECK("the stop publishes nothing left", !own->outs && !own->state);
    CHECK("the stop forgets the ring", !peer->lin);
    CHECK("start again", p->start() == 0);
    peer->lin = (unsigned long)brmem.b;
    peer->state = 1;
    pass(3);
    CHECK("played again", own->outs == 1 && own->state == 1);
    p->lost();
    CHECK("a fatal exit publishes nothing left", !own->outs && !own->state);
    CHECK("a fatal exit forgets the ring", !peer->lin);
}

int main(void)
{
    struct rdcu_vpart_core old = core;
    struct rdcu_ring *r, *box;
    struct rdcu_auddev list[2];
    unsigned long h = 0, h2 = 0, hb = 0, n = 0, i;
    short *data;
    long loud = 0;

    for (i = 0; i < 3; i++)
        mem[i] = (unsigned char *)(((unsigned long)store[i] + 4095) & ~4095UL);
    old.abi = RDCU_VPART_ABI + 1;
    CHECK("another version's core is refused", !rdcu_vsnd_part(&old));
    old = core;
    old.size = sizeof(old) - 4;
    CHECK("a shorter core table is refused", !rdcu_vsnd_part(&old));

    p = rdcu_vsnd_part(&core);
    CHECK("the table", p && p->size == sizeof(*p) && p->abi == RDCU_VPART_ABI &&
          p->id == RDCU_VPART_SOUND && p->fn_first == 0x50 && p->fn_last == 0x58 && p->call);
    bind_answer = 7;
    CHECK("a refused binding fails the start", p->start() == 7);
    p->service(clock_ms);
    CHECK("a failed start leaves no engine pass", !starts);
    bind_answer = 0;
    CHECK("the start", p->start() == 0);

    CHECK("list size", call(SYS, RDCU_FN_AUD_DEVS, 0, 0, 0, 0, 0, 0, &n) == RDCU_E_OK && n == 64);
    CHECK("list", call(SYS, RDCU_FN_AUD_DEVS, 0, 0, 0, 1, list, sizeof(list), &n) == RDCU_E_OK &&
          !strcmp(list[0].name, "model"));

    r = ring(SYS, AT, 16384);
    r->magic = 1;
    CHECK("a ring without the magic", open_at(SYS, AT, &h) == RDCU_E_BADFN);
    ring(SYS, AT, 0);
    CHECK("a ring of no size", open_at(SYS, AT, &h) == RDCU_E_BADFN);
    ring(SYS, AT, 0x10000UL - 16);
    CHECK("a ring past its segment", open_at(SYS, AT, &h) == RDCU_E_BADFN);
    ring(SYS, AT + 0xF000, 8192);
    CHECK("a ring past its segment from its offset", open_at(SYS, AT + 0xF000, &h) == RDCU_E_BADFN);
    CHECK("a length past the segment",
          call(SYS, RDCU_FN_AUD_OPEN, 0, 48000, FMT, AT + 0xF000, 0, 8224, &h) == RDCU_E_BADFN);
    r = ring(SYS, AT, 16384);
    r->wr = 2;
    CHECK("a cursor off a frame", open_at(SYS, AT, &h) == RDCU_E_BADFN);
    ring(SYS, AT, 16384);
    no_maps = 1;
    CHECK("a ring the core cannot map", open_at(SYS, AT, &h) == RDCU_E_BUSY);
    no_maps = 0;
    CHECK("a ring longer than what was locked",
          call(SYS, RDCU_FN_AUD_OPEN, 0, 48000, FMT, AT, 0, 1024, &h) == RDCU_E_BADFN);
    CHECK("no length", call(SYS, RDCU_FN_AUD_OPEN, 0, 48000, FMT, AT, 0, 0, &h) == RDCU_E_BADFN);
    r = ring(SYS, AT, 16384);
    CHECK("no such device", call(SYS, RDCU_FN_AUD_OPEN, 3, 48000, FMT, AT, 0, 16416, &h) == RDCU_E_NODEV);
    CHECK("a refused format", call(SYS, RDCU_FN_AUD_OPEN, 0, 48000, 12, AT, 0, 16416, &h) != RDCU_E_OK);
    CHECK("refused opens leave nothing mapped", maps == unmaps);

    CHECK("open", open_at(SYS, AT, &h) == RDCU_E_OK && h);
    CHECK("an unused direction is told to the binding", idles == 1);
    CHECK("an overlapping ring of one machine", open_at(SYS, AT + 16, &h2) == RDCU_E_BADFN);
    ring(SYS, AT, 16384);
    CHECK("the same ring twice", open_at(SYS, AT, &h2) == RDCU_E_BADFN);
    /* a second mapping of one address could not be told from the first at the
       unmap: the refusal comes before it */
    n = (unsigned long)maps;
    CHECK("the same ring again, shorter",
          call(SYS, RDCU_FN_AUD_OPEN, 0, 48000, FMT, AT, 0, 1024, &h2) == RDCU_E_BADFN &&
          (unsigned long)maps == n);
    CHECK("a ring starting inside an open one",
          call(SYS, RDCU_FN_AUD_OPEN, 0, 48000, FMT, AT + 64, 0, 1024, &h2) == RDCU_E_BADFN &&
          (unsigned long)maps == n);
    ring(SYS, AT - 0x00100000UL, 8192);
    CHECK("a ring reaching over an open one",
          open_at(SYS, AT - 0x00100000UL, &h2) == RDCU_E_BADFN && maps == unmaps + 1);
    ring(SYS, AT, 16384);
    box = ring(BOX, AT, 8192);
    CHECK("the same address of another machine", open_at(BOX, AT, &hb) == RDCU_E_OK && hb != h);

    data = (short *)(r + 1);
    for (i = 0; i < 8192; i++) data[i] = 12000;
    r->wr = 16384;
    memset(hwbuf, 0, sizeof(hwbuf));
    CHECK("another machine cannot start it",
          call(BOX, RDCU_FN_AUD_CTL, h, AC_START, 0, 0, 0, 0, 0) == RDCU_E_BADFN);
    CHECK("start", call(SYS, RDCU_FN_AUD_CTL, h, AC_START, 0, 0, 0, 0, 0) == RDCU_E_OK);
    pass(3);
    for (i = 0; i < sizeof(hwbuf) / 2; i++)
        if (((short *)hwbuf)[i] > 1000) loud++;
    CHECK("the program's samples reach the device", loud > 1000);
    CHECK("the program's ring is read", r->rd > 0);

    CHECK("mute reaches the device", call(SYS, RDCU_FN_AUD_MIX, 0, MX_MUTE | RDCU_AUD_SET, 1, 0, 0, 0, 0)
          == RDCU_E_OK && mutes == 1 && saves == 1);
    CHECK("a note to the synthesizer",
          call(SYS, RDCU_FN_AUD_MIDI, 0xFF, 0x403C90UL, 0, 0, 0, 0, 0) == RDCU_E_OK);

    /* MIDI input has one owner: another machine neither reads nor closes it */
    {
        unsigned char in[4];
        CHECK("MIDI input open", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, 0) == RDCU_E_OK && midi_open);
        CHECK("another machine cannot close it",
              call(BOX, RDCU_FN_AUD_MIDIIN, 0, 2, 0, 0, 0, 0, 0) == RDCU_E_BUSY && midi_open);
        CHECK("nor open it", call(BOX, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, 0) == RDCU_E_BUSY);
        CHECK("nor read it", call(BOX, RDCU_FN_AUD_MIDIIN, 0, 0, 0, 1, in, sizeof(in), &n) == RDCU_E_BUSY);
        CHECK("its owner reads", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 0, 0, 1, in, sizeof(in), &n) == RDCU_E_OK && n == 1);
        CHECK("its owner closes", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 2, 0, 0, 0, 0, 0) == RDCU_E_OK && !midi_open);
        CHECK("then another machine opens it",
              call(BOX, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, 0) == RDCU_E_OK && midi_open);
    }
    p->vm_gone(BOX);
    CHECK("a machine that ends closes its MIDI input", !midi_open);
    /* a close the caller still owes never takes a later open with it */
    {
        unsigned long t1 = 0, t2 = 0, t3 = 0;
        CHECK("an open is answered its token",
              call(SYS, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, &t1) == RDCU_E_OK && t1);
        /* its close found the driver busy and never arrived; opened again */
        CHECK("open again", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, &t2) == RDCU_E_OK && t2 && t2 != t1);
        CHECK("the owed close is taken", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 2, t1, 0, 0, 0, 0) == RDCU_E_OK);
        CHECK("and the later open stays", midi_open);
        CHECK("its own close closes",
              call(SYS, RDCU_FN_AUD_MIDIIN, 0, 2, t2, 0, 0, 0, 0) == RDCU_E_OK && !midi_open);
        CHECK("another machine opens", call(BOX, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, &t3) == RDCU_E_OK);
        CHECK("an owed close of Windows' is taken",
              call(SYS, RDCU_FN_AUD_MIDIIN, 0, 2, t2, 0, 0, 0, 0) == RDCU_E_OK);
        CHECK("and the box's input stays open", midi_open);
        p->vm_gone(BOX);
    }
    /* two streams of one machine share the input: it goes with the last close,
       in either order */
    {
        unsigned long t1 = 0, t2 = 0, n8[8];
        unsigned k;
        for (k = 0; k < 2; k++) {
            CHECK("first of two opens", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, &t1) == RDCU_E_OK);
            CHECK("second of two opens", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, &t2) == RDCU_E_OK);
            CHECK("one of the two closes",
                  call(SYS, RDCU_FN_AUD_MIDIIN, 0, 2, k ? t2 : t1, 0, 0, 0, 0) == RDCU_E_OK);
            CHECK("the other's input stays open", midi_open);
            CHECK("the same close again is taken",
                  call(SYS, RDCU_FN_AUD_MIDIIN, 0, 2, k ? t2 : t1, 0, 0, 0, 0) == RDCU_E_OK);
            CHECK("and closes nothing", midi_open);
            CHECK("another machine is still refused",
                  call(BOX, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, 0) == RDCU_E_BUSY);
            CHECK("the other closes",
                  call(SYS, RDCU_FN_AUD_MIDIIN, 0, 2, k ? t1 : t2, 0, 0, 0, 0) == RDCU_E_OK);
            CHECK("and the input is given up", !midi_open);
        }
        for (k = 0; k < 8; k++)
            CHECK("eight opens", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, &n8[k]) == RDCU_E_OK);
        CHECK("a ninth is refused", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, 0) == RDCU_E_BUSY);
        for (k = 0; k < 8; k++) {
            CHECK("held until the last", midi_open);
            CHECK("each of the eight closes",
                  call(SYS, RDCU_FN_AUD_MIDIIN, 0, 2, n8[k], 0, 0, 0, 0) == RDCU_E_OK);
        }
        CHECK("the last gives it up", !midi_open);
        /* a number from an earlier holding closes nothing */
        CHECK("opened afresh", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, &t2) == RDCU_E_OK);
        CHECK("an old close is taken", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 2, t1, 0, 0, 0, 0) == RDCU_E_OK);
        CHECK("and closes nothing then", midi_open);
        CHECK("open beside it", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, 0) == RDCU_E_OK);
        CHECK("a close with no number takes it whole",
              call(SYS, RDCU_FN_AUD_MIDIIN, 0, 2, 0, 0, 0, 0, 0) == RDCU_E_OK && !midi_open);
        /* unplugged before its close: the input is given up with it */
        CHECK("open before the unplug", call(SYS, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, &t1) == RDCU_E_OK);
        dev.gone = 1;
        CHECK("the close of a gone device",
              call(SYS, RDCU_FN_AUD_MIDIIN, 0, 2, t1, 0, 0, 0, 0) == RDCU_E_NODEV);
        dev.gone = 0;
        CHECK("another machine opens its successor",
              call(BOX, RDCU_FN_AUD_MIDIIN, 0, 1, 0, 0, 0, 0, 0) == RDCU_E_OK);
        p->vm_gone(BOX);
    }
    CHECK("the box's stream is closed with it",
          call(BOX, RDCU_FN_AUD_CTL, hb, AC_START, 0, 0, 0, 0, 0) == RDCU_E_BADFN);
    CHECK("Windows' stream goes on", call(SYS, RDCU_FN_AUD_CTL, h, AC_START, 0, 0, 0, 0, 0) == RDCU_E_OK);
    (void)box;

    CHECK("close", call(SYS, RDCU_FN_AUD_CTL, h, AC_CLOSE, 0, 0, 0, 0, 0) == RDCU_E_OK);
    CHECK("closed mappings are gone", maps == unmaps);
    ring(SYS, AT, 16384);
    CHECK("open again", open_at(SYS, AT, &h2) == RDCU_E_OK && h2 != h);
    CHECK("an old handle is refused",
          call(SYS, RDCU_FN_AUD_CTL, h, AC_CLOSE, 0, 0, 0, 0, 0) == RDCU_E_BADFN);
    r = ring(SYS, AT, 16384);
    r->size = 8192;
    pass(1);
    CHECK("a ring whose size changed closes",
          call(SYS, RDCU_FN_AUD_CTL, h2, AC_START, 0, 0, 0, 0, 0) == RDCU_E_BADFN &&
          (r->flags & RDCU_RF_GONE) && maps == unmaps);

    /* recording: the device's samples reach the program's ring */
    CHECK("close before recording",
          call(SYS, RDCU_FN_AUD_CTL, h, AC_CLOSE, 0, 0, 0, 0, 0) == RDCU_E_BADFN);
    r = ring(SYS, AT2, 16384);
    memset(r + 1, 0, 16384);
    CHECK("open for recording",
          open_dir(SYS, AT2, 1UL << 8, FMT, &h) == RDCU_E_OK);
    CHECK("start recording", call(SYS, RDCU_FN_AUD_CTL, h, AC_START, 0, 0, 0, 0, 0) == RDCU_E_OK);
    /* the start zeroes the device's ring; the samples come after it */
    for (i = 0; i < sizeof(capbuf) / 2; i++) ((short *)capbuf)[i] = 9000;
    pass(4);
    CHECK("the device's samples reach the program", r->wr > 0 && ((short *)(r + 1))[0] > 1000);
    CHECK("close recording", call(SYS, RDCU_FN_AUD_CTL, h, AC_CLOSE, 0, 0, 0, 0, 0) == RDCU_E_OK);

    /* a ring at the start of a DOS memory block: the block freed or given
       to another closes the stream, the ring's own bytes untouched */
    {
        unsigned char *mcb = mem[BOX] + 0x20100UL - 16;
        static const struct { const char *what; unsigned at, value; } ends[] = {
            { "a freed block closes the stream", 1, 0 },
            { "a block given to another closes it", 1, 0x77 },
            { "a block made smaller closes it", 3, 0x10 },
        };
        for (i = 0; i < 3; i++) {
            box = ring(BOX, AT3, 16384);
            memset(mcb, 0, 16);
            mcb[0] = 'M';
            mcb[1] = 0x34;
            mcb[3] = 0x00;
            mcb[4] = 0x05;              /* 500h paragraphs */
            CHECK("open in a block", open_at(BOX, AT3, &hb) == RDCU_E_OK);
            pass(1);
            CHECK("an unchanged block keeps the stream",
                  call(BOX, RDCU_FN_AUD_CTL, hb, AC_PAUSE, 0, 0, 0, 0, 0) == RDCU_E_OK);
            if (ends[i].at == 1) mcb[1] = (unsigned char)ends[i].value, mcb[2] = 0;
            else mcb[3] = (unsigned char)ends[i].value, mcb[4] = 0;
            pass(1);
            CHECK(ends[i].what,
                  call(BOX, RDCU_FN_AUD_CTL, hb, AC_PAUSE, 0, 0, 0, 0, 0) == RDCU_E_BADFN &&
                  maps == unmaps);
            CHECK("and its memory is not written", !box->flags);
        }
    }

    /* what an open takes is given back: many in a row, played and closed */
    {
        int m = maps - unmaps, began = starts, on = starts - stops, ok = 0, k;
        for (k = 0; k < 100; k++) {
            ring(SYS, AT, 16384)->wr = 8192;
            if (open_at(SYS, AT, &h) != RDCU_E_OK) break;
            (void)call(SYS, RDCU_FN_AUD_CTL, h, AC_START, 0, 0, 0, 0, 0);
            pass(3);
            if (call(SYS, RDCU_FN_AUD_CTL, h, AC_CLOSE, 0, 0, 0, 0, 0) != RDCU_E_OK) break;
            pass(2);
            ok++;
        }
        pass(300);
        CHECK("a hundred opens and closes", ok == 100 && maps - unmaps == m);
        CHECK("and the device runs no more than before", starts >= began && starts - stops <= on);
    }

    /* a machine's end takes its mapping before the part is told (core.mapped): the ring's
       memory may be another's by then, so not a byte of it is read or written */
    {
        static const struct { const char *written, *ended; unsigned long dir; } taken[] = {
            { "a taken ring is not written while the part is untold", "nor when it is told", 1UL << 8 },
            { "a taken ring is not played on", "nor written at the stop", 0 },
        };
        unsigned k;
        for (k = 0; k < 2; k++) {
            unsigned char *at = mem[BOX] + 0x20000UL;
            unsigned long byte;
            box = ring(BOX, AT2, 16384);
            CHECK("open for the machine's end", open_dir(BOX, AT2, taken[k].dir, FMT, &hb) == RDCU_E_OK);
            CHECK("start it", call(BOX, RDCU_FN_AUD_CTL, hb, AC_START, 0, 0, 0, 0, 0) == RDCU_E_OK);
            pass(2);
            m_note(at, 0);
            memset(at, 0xEE, RDCU_RING_BYTES + 16384);
            ((struct rdcu_ring *)at)->magic = RDCU_RING_MAGIC;     /* what is there now looks like a ring */
            ((struct rdcu_ring *)at)->size = 16384;
            ((struct rdcu_ring *)at)->wr = 8192;
            ((struct rdcu_ring *)at)->rd = 0;
            ((struct rdcu_ring *)at)->pos = 0;
            ((struct rdcu_ring *)at)->flags = 0;
            for (i = 0; i < sizeof(capbuf) / 2; i++) ((short *)capbuf)[i] = 9000;
            /* the engine's own pass, as a completion makes it: the part's service has not run */
            if (k == 0)
                for (byte = 0; byte < 4; byte++) {
                    clock_ms += 10;
                    hwpos = (hwpos + 1920) % sizeof(hwbuf);
                    aeng_poll();
                }
            for (byte = RDCU_RING_BYTES; byte < RDCU_RING_BYTES + 16384 && at[byte] == 0xEE; byte++)
                ;
            CHECK(taken[k].written, byte == RDCU_RING_BYTES + 16384 && !((struct rdcu_ring *)at)->rd &&
                  !((struct rdcu_ring *)at)->pos && !((struct rdcu_ring *)at)->flags);
            if (k == 0) {
                p->vm_gone(BOX);
            } else {
                p->stop(0);
                CHECK("the start after it", p->start() == 0);
                unbinds = releases = 0;
            }
            CHECK(taken[k].ended, !((struct rdcu_ring *)at)->flags && maps == unmaps);
        }
    }

    r = ring(SYS, AT, 16384);
    CHECK("open for the removal", open_at(SYS, AT, &h) == RDCU_E_OK);
    adev_unregister(&dev);
    pass(1);
    CHECK("a removed device is marked", r->flags & RDCU_RF_GONE);
    CHECK("and does not start",
          call(SYS, RDCU_FN_AUD_CTL, h, AC_START, 0, 0, 0, 0, 0) == RDCU_E_NODEV);
    ring(SYS, AT2, 4096);

    p->stop(0);
    CHECK("the stop unmaps every ring", maps == unmaps);
    CHECK("the stop unbinds and releases", unbinds == 1 && releases == 1);
    p->stop(0);
    CHECK("a second stop does nothing", unbinds == 1);
    CHECK("the start again", p->start() == 0);
    p->stop(1);
    CHECK("a fatal stop detaches nothing", unbinds == 1 && releases == 2);
    bridge();

    /* last, since a refusal of the pages stands for the rest of the session */
    binds = placed = 0;
    no_pages = 1;
    CHECK("no pages for the buffers: the start fails, and nothing of the engine is called",
          p->start() == 1 && !binds && !placed);
    no_pages = 0;
    CHECK("and is not asked again", p->start() == 1 && !binds && !placed);

    if (!fails) printf("vsndmodel: all passed\n");
    return fails != 0;
}
