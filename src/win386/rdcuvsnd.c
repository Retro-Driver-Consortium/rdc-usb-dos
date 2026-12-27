/* rdcuvsnd.c - the sound and MIDI part of the Windows 3.x enhanced mode driver:
   the part's table, the programs' rings and the calls (design record 0035,
   section 15; record 0010, section 23). The class side is rdcuvsnc.c, the
   engine rdc-usb-function-drivers'.

   A ring stays in the program's own memory. The open gives its whole length in
   buflen; the core locks it and it is mapped from the open to the close, and the engine knows it by that linear address. Only the
   machine that opened a stream may control it, and a machine that ends takes
   its streams with it, so a DOS box cannot disturb Windows' sound: its own
   streams are mixed with Windows'.

   No system header, no C library. */
#include "rdcuapi.h"
#include "rdcuvsnd.h"
#include "rdcuauen.h"
#include "rdcuaubw.h"

/* How far ahead the engine mixes, and a stream's first cushion, in ms. The
   worker's pass is asked every 10 ms and on Windows 3.0 may come a timer
   period (55 ms) late; the engine adds to the first after a dry run.
   Estimates: nothing has measured the lateness with sound playing. */
#define VSND_LAT        120
#define VSND_LATLOW     70
#define VSND_CUSH       60
#define VSND_CUSHLOW    25

/* The engine's stream numbers run from 1 through 32 (its MAXSTREAM). */
#define VSND_STREAMS    32

static struct vsnd_ring {
    unsigned char *p;           /* mapped; 0: the slot is free */
    unsigned long bytes;        /* mapped bytes, the header's included */
    unsigned long size;         /* the ring's data bytes at the open */
    unsigned long at;           /* the caller's segment:offset */
    const unsigned char *mcb;   /* the head of the DOS block it starts; 0: none */
    unsigned char block[5];     /* that head at the open: signature, owner, size */
    unsigned long vm;
    unsigned short frame, handle;
} rings[VSND_STREAMS], pending;

/* Setup looks for these bytes in the .386 it installs, to know that the image
   holds this part (record 0035, section 15). One image, one mark: it stays in
   the file only where this unit is linked. */
const char rdcu_vsnd_mark[] = "RDCUPART:SOUND:1";

static const struct rdcu_vpart_core *host;
/* the machine that opened a device's MIDI input; 0: none */
static unsigned long midi_owner[MAXADEV];
/* The opens of it not yet closed, by their numbers; 0: a free place. An open
   answers its number in retlen and a close names it in arg2: the input is given
   up with the last one, and a number that is not held closes nothing. */
#define MIDI_OPENS  8
static unsigned long midi_held[MAXADEV][MIDI_OPENS], midi_opens;
static unsigned char running, no_pages;

static int cursors(const struct rdcu_ring *r, unsigned long size, unsigned frame)
{
    unsigned long rd = r->rd, wr = r->wr;

    /* The program's cursors stay on frame boundaries (record 0035, section 3):
       the backlog is an unsigned difference, and a frame that does not divide
       2^32 closes before the counter wraps. */
    if (!frame || size % frame != 0 || (rd % size) % frame != 0 ||
        (wr % size) % frame != 0 || wr - rd > size) return 0;
    return !(frame & (frame - 1)) || wr <= 0xFFFFFFFFUL - size;
}

/* A ring at the start of a DOS memory block is kept only as long as the
   block's head is as it was (record 0035, section 15): a program that ends
   frees its blocks, and the next one gets the memory. */
static int block_kept(const struct vsnd_ring *s)
{
    unsigned i;

    for (i = 0; s->mcb && i < sizeof(s->block); i++)
        if (s->mcb[i] != s->block[i]) return 0;
    return 1;
}

static struct rdcu_ring *ring_check(const struct vsnd_ring *s, int mark)
{
    struct rdcu_ring *r = (struct rdcu_ring *)s->p;

    /* the machine's end took the mapping: not a byte of it is read or written */
    if (!host->mapped(s->p) || !block_kept(s) || r->magic != RDCU_RING_MAGIC) return 0;
    if (r->size == s->size && cursors(r, s->size, s->frame)) return r;
    if (mark) r->flags |= RDCU_RF_GONE;
    return 0;
}

/* The engine's ring callback: at is the mapping's linear address. */
static struct winring *ring_at(u32 at)
{
    unsigned i;

    if (!at) return 0;
    if ((u32)pending.p == at) return (struct winring *)ring_check(&pending, 0);
    for (i = 0; i < VSND_STREAMS; i++)
        if ((u32)rings[i].p == at)
            return (struct winring *)ring_check(&rings[i], 1);
    return 0;
}

static void ring_drop(struct vsnd_ring *s)
{
    host->unmap(s->p, s->bytes);
    s->p = 0;
    s->mcb = 0;
}

static void ring_end(unsigned i, int gone)
{
    struct rdcu_ring *r = (struct rdcu_ring *)rings[i].p;

    if (gone && host->mapped(rings[i].p) && r->magic == RDCU_RING_MAGIC) r->flags |= RDCU_RF_GONE;
    (void)aeng_ctl(i + 1, AC_CLOSE, 0);
    ring_drop(&rings[i]);
}

/* A ring the program no longer keeps is closed. A stream whose device has
   left is the engine's to mark and to refuse; it stays until it is closed. */
static void reap(void)
{
    unsigned i;

    for (i = 0; i < VSND_STREAMS; i++) {
        if (!rings[i].p) continue;
        /* a block that is not the program's any more is not written */
        if (!host->mapped(rings[i].p) || !block_kept(&rings[i])) ring_end(i, 0);
        else if (!ring_check(&rings[i], 1)) ring_end(i, 1);
    }
}

/* The head of the DOS block the ring begins, watched where there is one: the
   paragraph before a ring at offset 0 that reads as a memory control block in
   use and long enough. It is read through the ring's own mapping, so only where
   it lies in the ring's first page, which is locked with it. */
static void watch_block(struct vsnd_ring *s)
{
    const unsigned char *m;
    unsigned i;

    s->mcb = 0;
    if ((s->at & 0xFFFF) || ((u32)s->p & 0xFFF) < 16) return;
    m = s->p - 16;
    if ((m[0] != 'M' && m[0] != 'Z') || !(m[1] | m[2]) ||
        ((unsigned long)(m[3] | m[4] << 8) << 4) < RDCU_RING_BYTES + s->size) return;
    for (i = 0; i < sizeof(s->block); i++) s->block[i] = m[i];
    s->mcb = m;
}

static unsigned short open(struct rdcu_apireq *r, const struct rdcu_vcaller *c)
{
    int dev = (int)(r->arg0 & 0xFF), dir = (int)((r->arg0 >> 8) & 1), idle;
    struct adev *a;
    struct rdcu_ring *h;
    unsigned long size, id = 0, start, first;
    unsigned short status;
    unsigned i;

    reap();
    a = adev_get(dev);
    if (!a || a->gone) return RDCU_E_NODEV;
    /* buflen is the ring's, header and data: what the core has locked */
    if (!r->buf || r->buflen < RDCU_RING_BYTES || r->buflen > 0x10000UL - (r->buf & 0xFFFF))
        return RDCU_E_BADFN;
    /* A start inside an open ring of this machine is refused before anything is
       mapped: two mappings of one address are one to unmap. */
    start = ((r->buf >> 16) << 4) + (r->buf & 0xFFFF);
    for (i = 0; i < VSND_STREAMS; i++) {
        first = ((rings[i].at >> 16) << 4) + (rings[i].at & 0xFFFF);
        if (rings[i].p && rings[i].vm == c->vm && start >= first &&
            start - first < RDCU_RING_BYTES + rings[i].size) return RDCU_E_BADFN;
    }
    pending.bytes = r->buflen;
    pending.p = host->map(c, r->buf, pending.bytes);
    if (!pending.p) return RDCU_E_BUSY;       /* no mapping left for one more stream */
    h = (struct rdcu_ring *)pending.p;
    size = h->magic == RDCU_RING_MAGIC ? h->size : 0;
    if (!size || size > pending.bytes - RDCU_RING_BYTES) {
        ring_drop(&pending);
        return RDCU_E_BADFN;
    }
    /* nor may the ring reach over an open one */
    for (i = 0; i < VSND_STREAMS; i++) {
        first = ((rings[i].at >> 16) << 4) + (rings[i].at & 0xFFFF);
        if (rings[i].p && rings[i].vm == c->vm && first >= start &&
            first - start < RDCU_RING_BYTES + size) {
            ring_drop(&pending);
            return RDCU_E_BADFN;
        }
    }
    pending.size = size;
    pending.at = r->buf;
    pending.vm = c->vm;
    pending.frame = (unsigned short)((r->arg2 & 0xFF) / 8 * ((r->arg2 >> 8) & 0xFF));
    watch_block(&pending);
    if (!ring_check(&pending, 0)) {
        ring_drop(&pending);
        return RDCU_E_BADFN;
    }
    /* a second client keeps what was refused to the first */
    idle = !aeng_busy(a, dir);
    status = (unsigned short)aeng_open(dev, dir, (u32)pending.p, r->arg1, r->arg2 & 0xFF,
                                       (r->arg2 >> 8) & 0xFF, (r->arg2 >> 16) & 1, &id);
    if (status != RDCU_E_OK) {
        ring_drop(&pending);
        return status;
    }
    /* A 16-bit caller holds a word: the low five bits are the slot, the rest
       changes each time the slot is used again, so an old handle is refused. */
    pending.handle = rings[id - 1].handle ?
        (unsigned short)(((rings[id - 1].handle - 1 + 32) & 0x7FFF) + 1) : (unsigned short)id;
    rings[id - 1] = pending;
    pending.p = 0;
    r->retlen = rings[id - 1].handle;
    if (idle) rdcu_vsnd_open_idle(dev, dir);
    return RDCU_E_OK;
}

static unsigned short control(struct rdcu_apireq *r, const struct rdcu_vcaller *c)
{
    unsigned i = (unsigned)((r->arg0 - 1) & 31);

    reap();
    if (!r->arg0 || !rings[i].p || r->arg0 != rings[i].handle || rings[i].vm != c->vm)
        return RDCU_E_BADFN;
    if (r->arg1 == AC_CLOSE) {
        ring_end(i, 0);
        return RDCU_E_OK;
    }
    return (unsigned short)aeng_ctl(i + 1, r->arg1, r->arg2);
}

/* One machine has a device's MIDI input at a time: its bytes are read once,
   and a close would take it from Windows too. */
/* the place of a device's open by its number, or with 0 a free place */
static unsigned long *midi_place(unsigned dev, unsigned long number)
{
    unsigned i;

    for (i = 0; i < MIDI_OPENS; i++)
        if (midi_held[dev][i] == number) return &midi_held[dev][i];
    return 0;
}

static unsigned short midi_in(struct rdcu_apireq *r, void *buf, const struct rdcu_vcaller *c)
{
    unsigned dev = (unsigned)(r->arg0 & 0xFF), i, held = 0;
    unsigned long *named = 0;
    unsigned short status;

    if (dev >= MAXADEV) return rdcu_api_sound(r, buf);
    /* before the owner: a late close of an earlier open is answered taken, so
       that its caller stops asking, whoever has the input now */
    if (r->arg1 == 2 && r->arg2) {
        named = midi_owner[dev] ? midi_place(dev, r->arg2) : 0;
        if (!named) return RDCU_E_OK;
    }
    if (midi_owner[dev] && midi_owner[dev] != c->vm) return RDCU_E_BUSY;
    if (named) {
        for (i = 0; i < MIDI_OPENS; i++)
            if (midi_held[dev][i]) held++;
        if (held > 1) {
            *named = 0;
            return RDCU_E_OK;
        }
    }
    if (r->arg1 == 1 && midi_owner[dev] && !midi_place(dev, 0)) return RDCU_E_BUSY;
    status = rdcu_api_sound(r, buf);
    if (status != RDCU_E_OK) {
        /* the device is gone: a close gives the input up all the same, or the
           next device in its place would still be this machine's */
        if (r->arg1 == 2 && status == RDCU_E_NODEV) midi_owner[dev] = 0;
        return status;
    }
    if (r->arg1 == 1) {
        if (!midi_owner[dev]) {
            midi_owner[dev] = c->vm;
            for (i = 0; i < MIDI_OPENS; i++) midi_held[dev][i] = 0;
        }
        /* never 0, never a number still held */
        do {
            if (!++midi_opens) midi_opens = 1;
        } while (midi_place(dev, midi_opens));
        r->retlen = *midi_place(dev, 0) = midi_opens;
    }
    else if (r->arg1 == 2) midi_owner[dev] = 0;
    return status;
}

static unsigned short vsnd_call(struct rdcu_apireq *r, void *buf, const struct rdcu_vcaller *c)
{
    r->retlen = 0;
    if (r->fn == RDCU_FN_AUD_OPEN) return open(r, c);
    if (r->fn == RDCU_FN_AUD_CTL) return control(r, c);
    if (r->fn == RDCU_FN_AUD_MIDIIN) return midi_in(r, buf, c);
    return rdcu_api_sound(r, buf);
}

/* The sound bridge (record 0035, section 14.7). The other sound driver finds the
   DOS driver's control block, linked in DOS, and reads what is published there;
   the block names its own control block, whose bridge gives the ring at an
   address in the VxDs' memory. */
#define WCB_BYTES       2304UL
#define WCB_BRIDGE      2272
#define BRIDGE_PEER     4
#define BRIDGE_LIN      12
#define BRIDGE_STATE    26
#define BRIDGE_OUTS     27
#define BRIDGE_BEAT     28
#ifndef VMM_SHARED                      /* the host model's memory is lower */
#define VMM_SHARED      0x80000000UL
#endif

static unsigned long get32(const volatile unsigned char *p)
{
    return (unsigned long)p[0] | (unsigned long)p[1] << 8 |
           (unsigned long)p[2] << 16 | (unsigned long)p[3] << 24;
}

/* The bridge in our DOS block; 0: none. */
static volatile unsigned char *bridge_own(void)
{
    unsigned long at = host->bridge_at();
    volatile unsigned char *b = at ? host->dos(at) : 0;

    return b && get32(b + WCB_BRIDGE) == WINBR_MAGIC ? b + WCB_BRIDGE : 0;
}

static struct winbridge *bridge_peer(void)
{
    volatile unsigned char *own = bridge_own(), *b;
    unsigned long peer, first, at;

    if (!own) return 0;
    peer = get32(own + BRIDGE_PEER);
    if (!peer) return 0;
    first = ((peer >> 16) << 4) + (peer & 0xFFFF);
    at = host->bridge_at();
    if (first < 0x500UL || first > 0x10FFF0UL - WCB_BYTES ||
        (first < at + WCB_BYTES && at < first + WCB_BYTES)) return 0;
    b = host->dos(first);
    return b ? (struct winbridge *)(b + WCB_BRIDGE) : 0;
}

/* Only an address in the memory every machine shares: what a DOS driver left in
   the field is below it. */
static struct winring *bridge_ring(struct winbridge *p, unsigned long *mapped)
{
    unsigned long lin = p->lin, size = p->size, want;

    *mapped = 0;
    if (lin < VMM_SHARED || size > WINBR_PCM_MAX) return 0;
    want = sizeof(struct winring) + size + sizeof(struct winbrmidi) + sizeof(struct winbrmidiin);
    if (want > 0xFFFFFFFFUL - lin) return 0;
    *mapped = want;
    return (struct winring *)lin;
}

/* Bytewise, outs last: the other driver waits on outs and then reads the others. */
static void bridge_publish(struct winbridge *own)
{
    volatile unsigned char *b = bridge_own();
    unsigned i;

    if (!b) return;
    for (i = 0; i < 4; i++) b[BRIDGE_BEAT + i] = (unsigned char)(own->beat >> (i * 8));
    b[BRIDGE_STATE] = own->state;
    b[BRIDGE_OUTS] = own->outs;
}

/* The other driver's ring goes with Windows and the field stays in DOS memory: a
   later start must not take it for a ring. */
static void bridge_forget(void)
{
    struct winbridge *p = bridge_peer();
    unsigned i;

    if (!p || p->magic != WINBR_MAGIC || p->lin < VMM_SHARED) return;
    for (i = 0; i < 4; i++) ((volatile unsigned char *)p)[BRIDGE_LIN + i] = 0;
}

static int vsnd_start(void)
{
    static const struct aehost engine = {
        0, ring_at, 0, VSND_LAT, VSND_LATLOW, VSND_CUSH, VSND_CUSHLOW, 0, RDCU_RING_MAGIC,
        bridge_peer, bridge_ring, bridge_publish
    };
    struct aehost h = engine;
    void *mem;
    int rc;

    /* The engine's and the binding's buffers, fixed zeroed pages (rdcuvaen.c). Pages are never
       freed while a class row can still scan them: the rows stay registered after a stop and
       after a failed start, so the core keeps these until Windows goes (rdcuvpart.c). */
    /* A refusal stands: the core would ask again for the next controller, when other parts
       may have taken the class rows that sound and MIDI need. */
    if (no_pages) return 1;
    mem = host->alloc(rdcu_vsnd_mem_bytes());
    if (!mem) {
        no_pages = 1;
        host->log("sound: no memory for its buffers; USB sound and MIDI are off\n");
        return 1;
    }
    rdcu_vsnd_mem_bind(mem);
    h.ms = (u32 (*)(void))host->now_ms;
    aeng_init(&h);
    rc = rdcu_vsnd_bind();
    if (rc) {
        aeng_shutdown();
        return rc;
    }
    running = 1;
    return 0;
}

void rdcu_vsnd_log(const char *line)
{
    host->log(line);
}

static void vsnd_service(unsigned long now_ms)
{
    (void)now_ms;
    if (!running) return;
    reap();
    aeng_poll();
}

static void vsnd_vm_gone(unsigned long vm)
{
    unsigned i;

    for (i = 0; i < VSND_STREAMS; i++)
        if (rings[i].p && rings[i].vm == vm) ring_end(i, 0);
    for (i = 0; i < MAXADEV; i++)
        if (midi_owner[i] == vm) {
            (void)rdcu_audio_midiin_shared((int)i, 0, 0, 2);
            midi_owner[i] = 0;
        }
}

/* fatal: the controllers may not be touched; no class is detached. */
static void vsnd_stop(int fatal)
{
    unsigned i;

    if (!running) return;
    running = 0;
    for (i = 0; i < VSND_STREAMS; i++)
        if (rings[i].p) ring_end(i, 1);
    for (i = 0; i < MAXADEV; i++) midi_owner[i] = 0;
    if (!fatal) rdcu_vsnd_unbind();
    aeng_shutdown();
    bridge_forget();
    rdcu_vsnd_release();
}

/* A fatal exit with no stop (record 0035, section 14.7): memory alone is written.
   Our block says no output any more, and the other driver's ring is forgotten. */
static void vsnd_lost(void)
{
    volatile unsigned char *b = bridge_own();

    if (b) {
        b[BRIDGE_STATE] = 0;
        b[BRIDGE_OUTS] = 0;
    }
    bridge_forget();
    running = 0;
}

static const struct rdcu_vpart part = {
    sizeof(struct rdcu_vpart), RDCU_VPART_ABI, RDCU_VPART_SOUND,
    RDCU_FN_AUD_DEVS, RDCU_FN_AUD_MIDIIN, 0,
    vsnd_start, vsnd_call, vsnd_service, vsnd_vm_gone, vsnd_stop, vsnd_lost
};

const struct rdcu_vpart *rdcu_vsnd_part(const struct rdcu_vpart_core *core)
{
    if (!core || core->size < sizeof(*core) || core->abi != RDCU_VPART_ABI) return 0;
    host = core;
    return &part;
}
