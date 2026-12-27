/* rdcuatst.c - RDCUATST.EXE, the DOS sound test (record 0035, step S4b).
   From WINUSB 1.4-pre's src/tools/audtest.c, SHA-256
   25ff43a2e43934aec5d423cfa0d53e2c18e87728b9bd060dd27ddcd3932667b7,
   which carries no notice of its own; placed by scripts/arrival/atst-ranges.json. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifndef RDCU_ATST_MODEL
#include <dos.h>
#include <i86.h>
#include <bios.h>
#endif
#include "rdcucall.h"
#include "rdcuatc.h"
#include "rdcuawav.h"
#include "rdcuacfg.h"
#include "../installer/rdcuver.h"

#define MIN_U(a, b) ((a) < (b) ? (a) : (b))
#define STALL_TICKS 55U

static struct rdcu_apireq req;
static unsigned ringseg;
static volatile struct rdcu_ring __far *ring;
static struct rdcu_auddev devs[256];
static int ndev;
static char logbuf[16384];

static unsigned long ticks(void);
static void tick_wait(void *ctx);

static unsigned char mplex;

static unsigned call_intr(struct rdcu_apireq *q, void *ctx)
{
    union REGS r;
    struct SREGS sr;
    (void)ctx;
    segread(&sr);
    r.h.ah = mplex;
    r.h.al = 0x01;
    sr.es = FP_SEG((void __far *)q);
    r.x.bx = FP_OFF((void __far *)q);
    int86x(0x2F, &r, &r, &sr);
    return r.x.ax;
}

static int call_api(unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2,
                    void __far *buf, unsigned len)
{
    return rc_call(&req, fn, a0, a1, a2, buf ? ((unsigned long)FP_SEG(buf) << 16) | FP_OFF(buf) : 0,
                   len, call_intr, tick_wait, NULL);
}

static int detect(unsigned minimum)
{
    unsigned id;
    int old = 0;
    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        union REGS r;
        struct SREGS sr;
        unsigned char __far *b;
        segread(&sr);
        r.h.ah = (unsigned char)id;
        r.h.al = 0;
        r.x.bx = 0;
        r.x.cx = 0;
        int86x(0x2F, &r, &r, &sr);
        if (r.h.al != 0xFF || r.x.bx != RDCU_MX_BX || r.x.cx != RDCU_MX_CX) continue;
        b = MK_FP(sr.es, r.x.di);
        if (_fmemcmp(b + RDCU_PB_SIG, "RDCB", 4)) continue;
        if (b[RDCU_PB_VERSION + 1] != RDCU_API_MAJOR ||
            (b[RDCU_PB_VERSION] | (unsigned)b[RDCU_PB_VERSION + 1] << 8) < minimum) {
            old = 1;
            continue;
        }
        mplex = (unsigned char)id;
        return 1;
    }
    return old ? -1 : 0;
}

#ifndef RDCU_ATST_MODEL
static void tick_wait(void *ctx)
{
    unsigned long t = ticks();
    (void)ctx;
    while (ticks() == t)
        ;
}

static int keyhit(void)
{
    if (!_bios_keybrd(_KEYBRD_READY)) return 0;
    _bios_keybrd(_KEYBRD_READ);
    return 1;
}

#endif

static int error(const char *what, int st)
{
    printf("RDCUATST: %s: %s (%d)\n", what, at_error(st), st);
    return 1;
}

static int load_devs(void)
{
    int st = call_api(RDCU_FN_AUD_DEVS, 0, 0, 0, devs, sizeof(devs));
    return at_devcount(st, req.retlen, sizeof(devs) / sizeof(devs[0]), &ndev);
}

static void list(void)
{
    int i;
    char s[40], cur[40];
    if (!ndev) {
        puts("No USB sound device is present.");
        return;
    }
    for (i = 0; i < ndev; i++) {
        struct rdcu_auddev *d = &devs[i];
        at_srcnames(d->insrcs, s);
        at_srcnames(d->insrc, cur);
        printf("%u: %.48s [USB Audio] %04X:%04X, %lu Hz%s%s%s%s%s\n", d->id, d->name, d->vid, d->pid,
               d->rate, (d->caps & RDCU_AC_OUT) ? ", play" : "", (d->caps & RDCU_AC_IN) ? ", record" : "",
               (d->caps & RDCU_AC_SYNTH) ? ", synth" : "", (d->caps & RDCU_AC_MIDI) ? ", MIDI out" : "",
               d->gone ? ", REMOVED" : "");
        if (d->caps & RDCU_AC_MIDIIN) printf("   MIDI in\n");
        if (d->caps & RDCU_AC_IN) printf("   inputs: %s (selected: %s)\n", s, cur);
    }
}

static int open_stream(int dev, int dir, unsigned long rate, int bits, int ch, unsigned *sid)
{
    int st;
    if (_dos_allocmem((AT_RINGDATA + RDCU_RING_BYTES + 15U) / 16U, &ringseg)) return RDCU_E_SMALL;
    ring = MK_FP(ringseg, 0);
    _fmemset((void __far *)ring, 0, RDCU_RING_BYTES);
    ring->magic = RDCU_RING_MAGIC;
    ring->size = AT_RINGDATA;
    st = call_api(RDCU_FN_AUD_OPEN, (unsigned long)dev | ((unsigned long)dir << 8), rate,
                  (unsigned long)bits | ((unsigned long)ch << 8), (void __far *)ring, AT_RINGDATA + RDCU_RING_BYTES);
    if (st) {
        _dos_freemem(ringseg);
        return st;
    }
    *sid = (unsigned)req.retlen;
    return 0;
}

static unsigned char __far *rdata(void)
{
    return (unsigned char __far *)ring + RDCU_RING_BYTES;
}

static int ctl(unsigned sid, int c, unsigned long v)
{
    return call_api(RDCU_FN_AUD_CTL, sid, (unsigned long)c, v, NULL, 0);
}

static unsigned long load_long(volatile unsigned long __far *p)
{
#ifdef RDCU_ATST_MODEL
    return model_load(p);
#else
    return *p;
#endif
}

/* A timer service may split a 16-bit load (record 0035, section 3). */
static unsigned long whole(volatile unsigned long __far *p)
{
    unsigned long a, b;
    do {
        a = load_long(p);
        b = load_long(p);
    } while (a != b);
    return b;
}

static unsigned long ticks(void)
{
    volatile unsigned long __far *p = MK_FP(0x40, 0x6C);
    /* A torn read at a low-word rollover can add nearly an hour. */
    return whole(p);
}

static unsigned irqsave(void);
static void irqrestore(unsigned flags);
#ifndef RDCU_ATST_MODEL
#pragma aux irqsave = "pushf" "pop ax" "cli" value [ax];
#pragma aux irqrestore = "push ax" "popf" parm [ax];
#endif

/* Keep the timer service from seeing a half-published cursor. */
static void publish(volatile unsigned long __far *p, unsigned long value)
{
    unsigned flags = irqsave();
#ifdef RDCU_ATST_MODEL
    model_store(p, value);
#else
    *p = value;
#endif
    irqrestore(flags);
}

static int close_stream(unsigned sid, int st, int reset, unsigned long *flags, unsigned long *pos)
{
    int close;
    *flags = 0;
    if (reset) {
        /* Reset can clear the underrun and advance past discarded samples. */
        int stopped;
        *flags = whole(&ring->flags);
        *pos = whole(&ring->pos);
        stopped = ctl(sid, RDCU_AC_RESET, 0);
        if (!st) st = stopped;
    }
    close = ctl(sid, RDCU_AC_CLOSE, 0);
    *flags |= whole(&ring->flags);
    if (!st && (*flags & RDCU_RF_GONE)) st = RDCU_E_NODEV;
    if (!reset) *pos = whole(&ring->pos);
    if (close) {
        /* The host must see an invalid ring before DOS reclaims the process's block. */
        publish(&ring->magic, 0);
        close = ctl(sid, RDCU_AC_CLOSE, 0);
    }
    if (!close) _dos_freemem(ringseg);
    return st ? st : close;
}

/* copy n bytes into the playback ring */
static void put(const unsigned char __far *p, unsigned n)
{
    unsigned long wr = ring->wr;
    unsigned off = at_offset(wr);
    unsigned k = MIN_U(n, AT_RINGDATA - off);
    _fmemcpy(rdata() + off, p, k);
    if (k < n) _fmemcpy(rdata(), p + k, n - k);
    publish(&ring->wr, wr + n);
}

static unsigned ring_free(void)
{
    return AT_RINGDATA - at_used(ring->wr, whole(&ring->rd));
}

static int wait_drain(int *reset)
{
    struct rc_ticks elapsed;
    unsigned long pos = whole(&ring->pos);
    rc_tick_start(&elapsed, ticks());
    while (pos != ring->wr) {
        unsigned long now, next;
        if (whole(&ring->flags) & RDCU_RF_GONE) return RDCU_E_NODEV;
        if (keyhit()) {
            /* The caller samples the position before the reset discards queued data. */
            *reset = 1;
            return 0;
        }
        now = ticks();
        next = whole(&ring->pos);
        /* Give progress observed at the deadline a fresh interval. */
        if (next != pos) rc_tick_start(&elapsed, now);
        else if (rc_tick_past(&elapsed, now) >= STALL_TICKS) return RDCU_E_XFERTIMEOUT;
        pos = next;
    }
    return 0;
}
static int playback(unsigned sid, FILE *f, struct auw_tone *tonegen, unsigned long len,
                    unsigned align, int *reset)
{
    static union { unsigned char bytes[4096]; short samples[2048]; } buf;
    struct rc_ticks stalled;
    int started = 0;
    *reset = 0;
    rc_tick_start(&stalled, ticks());
    while (len) {
        unsigned long now;
        unsigned n;
        if (whole(&ring->flags) & RDCU_RF_GONE) return RDCU_E_NODEV;
        if (keyhit()) {
            *reset = started;
            return 0;
        }
        /* A frame freed on the deadline tick still counts as progress. */
        now = ticks();
        n = at_chunk(len, ring_free(), sizeof(buf.bytes), align);
        if (!n) {
            if (!started) {
                int st = ctl(sid, RDCU_AC_START, 0);
                if (st) return st;
                started = 1;
                rc_tick_start(&stalled, ticks());
                continue;
            }
            if (rc_tick_past(&stalled, now) >= STALL_TICKS) return RDCU_E_XFERTIMEOUT;
            continue;
        }
        if (f) {
            if (fread(buf.bytes, 1, n, f) != n) return RDCU_E_IO;
        } else {
            auw_tone_fill(tonegen, buf.samples, n / align);
        }
        put(buf.bytes, n);
        len -= n;
        rc_tick_start(&stalled, ticks());
    }
    if (!started && ring->wr) {
        int st = ctl(sid, RDCU_AC_START, 0);
        if (st) return st;
    }
    return wait_drain(reset);
}

static int tone(int dev, unsigned long rate, unsigned hz, unsigned secs)
{
    struct auw_tone gen;
    unsigned long flags, pos;
    unsigned sid;
    int reset, st = open_stream(dev, 0, rate, 16, 2, &sid);
    if (st) return error("open", st);
    printf("Playing %u Hz on device %d (%lu Hz 16-bit stereo, %u s), any key stops.\n", hz, dev, rate, secs);
    auw_tone_init(&gen, rate, hz, 2);
    st = playback(sid, NULL, &gen, rate * secs * 4UL, 4, &reset);
    st = close_stream(sid, st, reset, &flags, &pos);
    if (flags & RDCU_RF_UNDERRUN) printf("(underrun reported)\n");
    return st ? error("tone", st) : 0;
}
static int play(int dev, const char *name)
{
    struct auw_fmt fm;
    unsigned long len, flags, pos;
    FILE *f = fopen(name, "rb");
    unsigned sid;
    int reset, st;
    if (!f) return error(name, RDCU_E_IO);
    st = auw_open(f, &fm, &len);
    if (st || len % fm.align) {
        fclose(f);
        printf("RDCUATST: %s: %s\n", name, at_wav_error(st));
        return 1;
    }
    st = open_stream(dev, 0, fm.rate, fm.bits, fm.ch, &sid);
    if (st) {
        fclose(f);
        return error("open", st);
    }
    printf("%s: %lu Hz, %u bit, %u channel(s), %lu bytes. Any key stops.\n",
           name, fm.rate, fm.bits, fm.ch, len);
    st = playback(sid, f, NULL, len, fm.align, &reset);
    st = close_stream(sid, st, reset, &flags, &pos);
    if (fclose(f) && !st) st = RDCU_E_IO;
    printf("played %lu bytes%s\n", pos, (flags & RDCU_RF_UNDERRUN) ? " (underruns)" : "");
    return st ? error("playback", st) : 0;
}

/* An inaccessible or non-file path cannot be treated as a vacant name. */
static int vol_exists(const char *path)
{
    struct stat info;
    if (!stat(path, &info)) return S_ISREG(info.st_mode) ? 1 : -1;
    return errno == ENOENT ? 0 : -1;
}

/* Reserve a sibling name before opening it for stdio. The paired backup
   name lets DOS hold the old recording while the final rename is attempted. */
static FILE *record_stage(const char *name, char *stage, char *backup)
{
    const char *base = name + strlen(name);
    unsigned dir, i;
    int handle;
    FILE *f;
    if (base - name >= _MAX_PATH) return NULL;
    while (base != name && !strchr("\\/:", base[-1])) base--;
    dir = (unsigned)(base - name);
    if (dir + sizeof("RDCU0000.TMP") > _MAX_PATH) return NULL;
    memcpy(stage, name, dir);
    memcpy(backup, name, dir);
    for (i = 0; i < 256; i++) {
        sprintf(stage + dir, "RDCU%04X.TMP", i);
        sprintf(backup + dir, "RDCU%04X.BAK", i);
        if (!strnicmp(base, stage + dir, sizeof("RDCU0000.TMP") - 1) ||
            !strnicmp(base, backup + dir, sizeof("RDCU0000.BAK") - 1) ||
            vol_exists(backup) != 0) continue;
        if (!_dos_creatnew(stage, _A_NORMAL, &handle)) {
            f = _dos_close(handle) ? NULL : fopen(stage, "wb");
            if (!f) remove(stage);
            return f;
        }
        if (vol_exists(stage) == 0) break;
    }
    return NULL;
}

static int publish_recording(const char *name, const char *stage, const char *backup)
{
    int old = vol_exists(name);
    if (old >= 0 && (!old || (vol_exists(backup) == 0 && !rename(name, backup)))) {
        if (!rename(stage, name)) {
            if (old && remove(backup)) error(backup, RDCU_E_IO);
            return 0;
        }
        if (old && rename(backup, name)) {
            printf("RDCUATST: previous recording kept in %s\n", backup);
            printf("RDCUATST: new recording kept in %s\n", stage);
            return RDCU_E_IO;
        }
    }
    remove(stage);
    return RDCU_E_IO;
}

static int wav_header(FILE *f, unsigned long rate, unsigned long len)
{
    unsigned char h[AUW_HEADER];
    return auw_header(h, rate, 16, 2, len) || fseek(f, 0, SEEK_SET) ||
           fwrite(h, 1, sizeof(h), f) != sizeof(h);
}

static int verify_recording(const char *path, unsigned long rate, unsigned long len)
{
    unsigned char expected[AUW_HEADER], actual[AUW_HEADER];
    FILE *f;
    int bad;
    if (auw_header(expected, rate, 16, 2, len)) return RDCU_E_IO;
    f = fopen(path, "rb");
    if (!f) return RDCU_E_IO;
    bad = fread(actual, 1, sizeof(actual), f) != sizeof(actual) ||
          memcmp(expected, actual, sizeof(actual)) ||
          fseek(f, 0, SEEK_END) || ftell(f) != (long)(AUW_HEADER + len);
    if (fclose(f)) bad = 1;
    return bad ? RDCU_E_IO : 0;
}

static void get(unsigned char *buf, unsigned long rd, unsigned n)
{
    unsigned off = at_offset(rd);
    unsigned k = MIN_U(n, AT_RINGDATA - off);
    _fmemcpy(buf, rdata() + off, k);
    if (k < n) _fmemcpy(buf + k, rdata(), n - k);
    publish(&ring->rd, rd + n);
}

static int record_frames(FILE *f, unsigned long want, unsigned long *got)
{
    static unsigned char buf[4096];
    struct rc_ticks stalled;
    rc_tick_start(&stalled, ticks());
    while (*got < want && !keyhit()) {
        unsigned long now, rd = ring->rd;
        unsigned n;
        if (whole(&ring->flags) & RDCU_RF_GONE) return RDCU_E_NODEV;
        /* A frame received on the deadline tick still counts as progress. */
        now = ticks();
        n = at_chunk(want - *got, at_used(whole(&ring->wr), rd), sizeof(buf), 4);
        if (!n) {
            if (rc_tick_past(&stalled, now) >= STALL_TICKS) return RDCU_E_XFERTIMEOUT;
            continue;
        }
        get(buf, rd, n);
        if (fwrite(buf, 1, n, f) != n || fflush(f) || ferror(f)) return RDCU_E_IO;
        *got += n;
        rc_tick_start(&stalled, ticks());
    }
    return 0;
}

static int record(int dev, const char *name, unsigned secs, unsigned long rate)
{
    char stage[_MAX_PATH], backup[_MAX_PATH];
    unsigned long want = rate * 4UL * secs, got = 0, flags, pos;
    FILE *f;
    unsigned sid;
    int st = open_stream(dev, 1, rate, 16, 2, &sid);
    if (st) return error("open", st);
    /* START may succeed before the engine can deliver any frames. */
    st = ctl(sid, RDCU_AC_START, 0);
    if (st) {
        st = close_stream(sid, st, 0, &flags, &pos);
        return error("recording", st);
    }
    f = record_stage(name, stage, backup);
    if (!f) {
        close_stream(sid, 0, 0, &flags, &pos);
        return error(name, RDCU_E_IO);
    }
    printf("Recording %u s at %lu Hz 16-bit stereo to %s, any key stops.\n", secs, rate, name);
    st = wav_header(f, rate, 0) ? RDCU_E_IO : 0;
    if (!st) st = record_frames(f, want, &got);
    st = close_stream(sid, st, 0, &flags, &pos);
    if (!st && got && (wav_header(f, rate, got) || fflush(f) || ferror(f))) st = RDCU_E_IO;
    if (fclose(f) && !st) st = RDCU_E_IO;
    if (!st && got) st = verify_recording(stage, rate, got);
    if (!st && got) st = publish_recording(name, stage, backup);
    else remove(stage);
    printf("%lu bytes recorded%s\n", st ? 0UL : got, (flags & RDCU_RF_OVERRUN) ? " (overruns)" : "");
    return st ? error("recording", st) : 0;
}

/* ---------------------------------------------------------------- MIDI */

static int mdev = 0xFF;
static int midi_status;
static unsigned midi_channels;

static void midi(unsigned char a, unsigned char b, unsigned char c)
{
    if (!midi_status) {
        midi_channels |= 1U << (a & 15);
        midi_status = call_api(RDCU_FN_AUD_MIDI, (unsigned long)mdev, at_midi(a, b, c), 0, NULL, 0);
    }
}

static void wait_ticks(unsigned n)
{
    struct rc_ticks elapsed;
    rc_tick_start(&elapsed, ticks());
    while (rc_tick_past(&elapsed, ticks()) < n)
        ;
}

static int miditest(int dev)
{
    static const unsigned char scale[] = { 60, 62, 64, 65, 67, 69, 71, 72 };
    static const unsigned char progs[] = { 0, 24, 40, 56, 73, 19, 81, 11 };
    int i, k;
    mdev = dev;
    midi_status = 0;
    midi_channels = 0;
    printf("MIDI test on %s: scales with 8 instruments, chords, drums. Any key stops.\n",
           dev == 0xFF ? "the synthesizer" : "the selected device");
    for (k = 0; k < 8; k++) {
        midi(0xC0, progs[k], 0);
        for (i = 0; i < 8; i++) {
            midi(0x90, scale[i], 100);
            if (midi_status) goto out;
            wait_ticks(3);
            midi(0x80, scale[i], 0);
            if (midi_status || keyhit()) goto out;
        }
    }
    midi(0xC0, 48, 0);
    midi(0xC1, 32, 0);
    for (k = 0; k < 4; k++) {
        static const unsigned char ch[4][3] = { { 60, 64, 67 }, { 57, 60, 64 }, { 53, 57, 60 }, { 55, 59, 62 } };
        for (i = 0; i < 3; i++) midi(0x90, ch[k][i], 90);
        midi(0x91, (unsigned char)(ch[k][0] - 24), 110);
        for (i = 0; i < 8; i++) {
            midi(0x99, (i & 3) == 0 ? 36 : (i & 3) == 2 ? 38 : 42, 110);
            if (midi_status || keyhit()) goto out;
            midi(0x99, 42, 70);
            if (midi_status) goto out;
            wait_ticks(4);
            if (keyhit()) goto out;
        }
        for (i = 0; i < 3; i++) midi(0x80, ch[k][i], 0);
        midi(0x81, (unsigned char)(ch[k][0] - 24), 0);
    }
    midi(0x99, 49, 120);
    midi(0x99, 36, 120);
    if (!midi_status) {
        struct rc_ticks elapsed;
        rc_tick_start(&elapsed, ticks());
        /* A key cuts the final drum hit short by falling through to All Sound Off. */
        while (rc_tick_past(&elapsed, ticks()) < 30 && !keyhit())
            ;
    }
out:
    for (i = 0; i < 16; i++) {
        int st;
        if (!(midi_channels & (1U << i))) continue;
        /* Soft release skips percussion in the synthesizer. */
        st = call_api(RDCU_FN_AUD_MIDI, dev, at_midi((unsigned char)(0xB0 + i), 120, 0), 0, NULL, 0);
        if (!midi_status) midi_status = st;
    }
    return midi_status ? error("MIDI", midi_status) : 0;
}

struct echo_notes {
    unsigned channels, sustain;
    unsigned char status, pending, first;
    unsigned char started[16][16];
};

static void echo_track(struct echo_notes *notes, const unsigned char *b, unsigned n, int sent)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        unsigned char byte = b[i];
        /* Other realtime bytes leave the message intact. The synth clears it on FFh. */
        if (byte >= 0xF8 && byte != 0xFF) continue;
        if (byte & 0x80) {
            notes->status = byte == 0xFF ? 0 : byte;
            notes->pending = 0;
            if (byte == 0xFF && sent) {
                /* A confirmed reset has already released the synth's notes and pedals. */
                notes->channels = notes->sustain = 0;
                memset(notes->started, 0, sizeof(notes->started));
            }
        } else {
            unsigned kind = notes->status & 0xF0;
            unsigned ch = notes->status & 15;
            unsigned channel = 1U << ch;
            if (kind != 0x90 && kind != 0xB0) continue;
            if (!notes->pending) notes->first = byte;
            else if (kind == 0x90 && byte) {
                notes->channels |= channel;
                notes->started[ch][notes->first / 8] |= 1U << (notes->first % 8);
            } else if (kind == 0xB0 && (notes->first == 64 || notes->first == 121)) {
                if (notes->first == 64 && byte >= 64) notes->sustain |= channel;
                else if (sent) notes->sustain &= ~channel;
            }
            notes->pending ^= 1;
        }
    }
}

#define ECHO_STOP_TICKS 18U
/* Leave time for the first input close and a retry on the next tick. */
#define ECHO_OUTPUT_TICKS (ECHO_STOP_TICKS - 2U)

/* The usual call waits on BUSY per message, which could spend the entire cleanup
   on the first channel. The caller owns the one deadline here. */
static int echo_once(unsigned fn, unsigned dev, unsigned long arg)
{
    memset(&req, 0, sizeof(req));
    req.fn = fn;
    req.arg0 = dev;
    req.arg1 = arg;
    return (int)(call_intr(&req, NULL) & 0xFFFFU);
}

static void echo_wait(const struct rc_ticks *limit)
{
    /* Wait from the tick already checked so a rollover cannot add another wait. */
    while (ticks() == limit->last)
        ;
}

static int echo_stop(const struct echo_notes *notes, struct rc_ticks *limit, int st)
{
    /* All Sound Off is needed because Note Off skips percussion voices. */
    static const unsigned char controls[] = { 64, 120 };
    unsigned owed[2];
    int group, i, note, stop;

    owed[0] = notes->sustain;
    owed[1] = notes->channels;
    while (owed[0] || owed[1]) {
        for (group = 0; group < 2; group++) {
            for (i = 0; i < 16; i++) {
                unsigned channel = 1U << i;
                if (!(owed[group] & channel)) continue;
                if (rc_tick_past(limit, ticks()) >= ECHO_OUTPUT_TICKS)
                    return st ? st : RDCU_E_BUSY;
                stop = echo_once(RDCU_FN_AUD_MIDI, 0xFF,
                                 at_midi((unsigned char)(0xB0 + i), controls[group], 0));
                if (stop == RDCU_E_BUSY) continue;
                owed[group] &= ~channel;
                if (stop && (!st || st == RDCU_E_BUSY)) st = stop;
            }
        }
        if (owed[0] || owed[1]) echo_wait(limit);
    }
    for (i = 0; i < 16; i++) {
        if (!(notes->channels & (1U << i))) continue;
        for (note = 0; note < 128; note++) {
            if (!(notes->started[i][note / 8] & (1U << (note % 8)))) continue;
            for (;;) {
                if (rc_tick_past(limit, ticks()) >= ECHO_OUTPUT_TICKS)
                    return st ? st : RDCU_E_BUSY;
                stop = echo_once(RDCU_FN_AUD_MIDI, 0xFF,
                                 at_midi((unsigned char)(0x80 + i), (unsigned char)note, 0));
                if (stop != RDCU_E_BUSY) {
                    if (stop && (!st || st == RDCU_E_BUSY)) st = stop;
                    break;
                }
                echo_wait(limit);
            }
        }
    }
    return st;
}

/* MIDI input of a USB MIDI device: the messages that arrive, for some seconds (or until a
   key is pressed); "MIDIIN dev s ECHO" plays them on the synthesizer as well */
static int midiin(int dev, unsigned secs, int echo)
{
    static unsigned char b[256];
    struct rc_ticks elapsed;
    struct echo_notes notes = { 0 };
    unsigned long n = 0;
    int st, close, i, col = 0;
    st = call_api(RDCU_FN_AUD_MIDIIN, (unsigned long)dev, 1, 0, NULL, 0);
    if (st) return error("MIDI in", st);
    printf("MIDI input of device %d for %u s:\n", dev, secs);
    rc_tick_start(&elapsed, ticks());
    while (rc_tick_past(&elapsed, ticks()) < (unsigned long)secs * 182UL / 10UL && !keyhit()) {
        unsigned len;
        st = call_api(RDCU_FN_AUD_MIDIIN, (unsigned long)dev, 0, 0, b, sizeof(b));
        if (st) break;
        if (req.retlen > sizeof(b)) {
            st = RDCU_E_IO;
            break;
        }
        len = (unsigned)req.retlen;
        for (i = 0; i < (int)len; i++) {
            if (((b[i] & 0x80) || col == 16) && col) {
                printf("\n");
                col = 0;
            }
            printf("%s%02X", col ? " " : "  ", b[i]);
            col++;
        }
        n += len;
        if (echo && len) {
            st = call_api(RDCU_FN_AUD_MIDI, 0xFF, 0, 0, b, len);
            /* A failed call may have sent a prefix, including a pedal down or Note On. */
            echo_track(&notes, b, len, !st);
            if (st) break;
        }
        if (!len) tick_wait(NULL);
    }
    if (echo) {
        rc_tick_start(&elapsed, ticks());
        st = echo_stop(&notes, &elapsed, st);
        /* A tick that passes during the close is enough to retry. */
        rc_tick_past(&elapsed, ticks());
        close = echo_once(RDCU_FN_AUD_MIDIIN, dev, 2);
        while (close == RDCU_E_BUSY && elapsed.n < ECHO_STOP_TICKS) {
            echo_wait(&elapsed);
            if (rc_tick_past(&elapsed, ticks()) >= ECHO_STOP_TICKS) break;
            close = echo_once(RDCU_FN_AUD_MIDIIN, dev, 2);
        }
    } else {
        close = call_api(RDCU_FN_AUD_MIDIIN, (unsigned long)dev, 2, 0, NULL, 0);
    }
    printf("%s%lu bytes received\n", col ? "\n" : "", n);
    /* A close error takes precedence over busy left by echo or its cleanup. */
    if (echo && st == RDCU_E_BUSY && close && close != RDCU_E_BUSY) st = 0;
    if (st) return error("MIDI in", st);
    return close ? error("MIDI in close", close) : 0;
}

static int mixer_show(int dev)
{
    int i, st, shown = 0, first = 0;
    char src[40];
    for (i = 0; i < RDCU_MX_COUNT; i++) {
        unsigned long v;
        st = call_api(RDCU_FN_AUD_MIX, (unsigned long)dev, (unsigned long)i, 0, NULL, 0);
        if (st) {
            if (!first) first = st;
            continue;
        }
        v = req.retlen;
        printf("  %-7s %3lu%% / %3lu%%\n", at_mxname[i], at_percent((unsigned)(v & 0xFFFF)),
               at_percent((unsigned)(v >> 16)));
        shown = 1;
    }
    st = call_api(RDCU_FN_AUD_MIX, dev, RDCU_MX_SRC, 0, NULL, 0);
    if (!st) {
        at_srcnames((unsigned)req.retlen, src);
        printf("  source  %s\n", src);
        shown = 1;
    }
    st = call_api(RDCU_FN_AUD_MIX, dev, RDCU_MX_MUTE, 0, NULL, 0);
    if (!st) {
        printf("  mute    %s\n", req.retlen ? "on" : "off");
        shown = 1;
    }
    return shown ? 0 : error("mixer", first ? first : st);
}

/* RDCUATST uses its own file beside the driver's settings (question 967). */
static int mixer_path(char *path, unsigned size)
{
    char dir[128];
    int st;
    memset(dir, 0, sizeof(dir));
    st = call_api(RDCU_FN_AUD_VOLS, RDCU_VOLS_PATH, 0, 0, dir, sizeof(dir));
    if (st) return st;
    if (!memchr(dir, 0, sizeof(dir))) return RDCU_E_IO;
    if (!*dir) {
        *path = 0;
        return 0;
    }
    at_directory(dir);
    return auc_path(path, size, dir) ? RDCU_E_SMALL : 0;
}

static int restore_vols(void)
{
    static struct auc_vol in[AUC_MAX];
    static struct rdcu_volrec recs[RDCU_VOLS_MAX];
    char path[128];
    int i, n, j, st = mixer_path(path, sizeof(path));
    if (st) return error("mixer settings path", st);
    if (!*path) return 0;
    st = auc_read(path, in, AUC_MAX, &n);
    if (st == AUC_ENOENT) return 0;
    if (st) return error("mixer settings", RDCU_E_IO);
    if (!n) return 0;
    for (i = 0; i < n; i++) {
        recs[i].key = in[i].key;
        for (j = 0; j < AUC_VOLS; j++) recs[i].vol[j] = in[i].vol[j];
        recs[i].insrc = in[i].src;
        recs[i].mute = in[i].mute;
    }
    st = call_api(RDCU_FN_AUD_VOLS, RDCU_VOLS_SET, 0, 0, recs, n * sizeof(recs[0]));
    return st ? error("mixer settings", st) : 0;
}

static int replace_vols(const char *path, const struct auc_vol *out, unsigned n)
{
    char stage[128], backup[128];
    const char *kept = NULL;
    int had_old, handle, backup_state;
    strcpy(stage, path);
    at_directory(stage);
    strcpy(backup, stage);
    strcat(stage, "RDCUAUD.TMP");
    strcat(backup, "RDCUAUD.BAK");

    /* The live file cannot tell us whether a backup still needs recovery. */
    backup_state = vol_exists(backup);
    if (backup_state < 0) return error(backup, RDCU_E_IO);
    if (backup_state) {
        kept = backup;
        goto previous;
    }
    /* Reserve the stage before touching either settings file. */
    if (_dos_creatnew(stage, _A_NORMAL, &handle)) return error(stage, RDCU_E_IO);
    if (_dos_close(handle)) goto failed;
    had_old = vol_exists(path);
    if (had_old < 0) goto failed;
    if (had_old) kept = path;
    if (auc_write(stage, out, n)) goto failed;
    if (had_old && rename(path, backup)) goto failed;
    if (rename(stage, path)) {
        if (had_old && rename(backup, path)) kept = backup;
        goto failed;
    }
    if (had_old && remove(backup)) return error(backup, RDCU_E_IO);
    printf("Saved to %s.\n", path);
    return 0;

failed:
    remove(stage);
    printf("RDCUATST: cannot write %s\n", path);
previous:
    if (kept) printf("RDCUATST: previous settings kept in %s\n", kept);
    return 1;
}

static int save_vols(void)
{
    static struct rdcu_volrec recs[RDCU_VOLS_MAX];
    static struct auc_vol out[AUC_MAX];
    char path[128];
    unsigned i, n, j;
    int st = mixer_path(path, sizeof(path));
    if (st || !*path) return error("mixer settings path", st ? st : RDCU_E_IO);
    st = call_api(RDCU_FN_AUD_VOLS, RDCU_VOLS_GET, 0, 0, recs, sizeof(recs));
    if (st) return error("mixer settings", st);
    if (req.retlen > sizeof(recs) || req.retlen % sizeof(recs[0])) return error("mixer settings", RDCU_E_IO);
    n = (unsigned)(req.retlen / sizeof(recs[0]));
    for (i = 0; i < n; i++) {
        out[i].key = recs[i].key;
        for (j = 0; j < AUC_VOLS; j++) out[i].vol[j] = recs[i].vol[j];
        out[i].src = recs[i].insrc;
        out[i].mute = recs[i].mute;
    }
    return replace_vols(path, out, n);
}

static int mixer_set(const struct at_args *a)
{
    int st = call_api(RDCU_FN_AUD_MIX, a->dev, a->control | RDCU_AUD_SET, a->value, NULL, 0);
    if (st) return error("mixer", st);
    if (a->control == RDCU_MX_SRC && req.retlen != a->value)
        return error("record source", RDCU_E_UNSUPPORTED);
    return save_vols();
}

static int showlog(void)
{
    unsigned i;
    int st = call_api(RDCU_FN_LOG, 0, 0, 0, logbuf, sizeof(logbuf));
    if (st) return error("log", st);
    if (req.retlen > sizeof(logbuf)) return error("log", RDCU_E_IO);
    for (i = 0; i < (unsigned)req.retlen; i++)
        if (logbuf[i] != '\r' && putchar(logbuf[i]) == EOF) return error("log", RDCU_E_IO);
    if (fflush(stdout) == EOF || ferror(stdout)) return error("log", RDCU_E_IO);
    return 0;
}
static void usage(void)
{
    puts("RDC USB Sound Test " RDCU_PKG_VERSION "\n"
         "  RDCUATST                         list USB sound devices\n"
         "  RDCUATST TONE [hz] [dev] [s]      play a test tone (default 440 Hz, 2 s)\n"
         "  RDCUATST PLAY file.wav [dev]      play mono or stereo PCM (8 or 16 bit)\n"
         "  RDCUATST REC file.wav [s] [dev] [rate]  record 16-bit stereo (default 5 s, 44100 Hz)\n"
         "  RDCUATST MIDI [dev]               test MIDI output (default synthesizer)\n"
         "  RDCUATST MIDIIN dev [s] [ECHO]    show MIDI input (default 10 s)\n"
         "  RDCUATST MIX [dev]                show the mixer\n"
         "  RDCUATST MIX dev control 0..100   MASTER WAVE SYNTH INPUT CD LINE\n"
         "  RDCUATST MIX dev SRC MIC|LINE|CD|AUX|MIX  set recording source\n"
         "  RDCUATST MIX dev MUTE 0|1         0 unmutes the device, 1 mutes it\n"
         "                                    save mixer changes to RDCUAUD.VOL\n"
         "  RDCUATST LOG                      show the driver log\n"
         "  RDCUATST /?                       show this help");
}
int main(int argc, char **argv)
{
    struct at_args a;
    int st;
    if (!at_parse(argc, argv, &a)) {
        usage();
        return 1;
    }
    if (a.cmd == AT_HELP) {
        usage();
        return 0;
    }
    st = detect(a.cmd == AT_LOG ? 3 : 6);
    if (!st) {
        puts("RDCUATST: RDCUDOS.SYS is not loaded.");
        return 1;
    }
    if (a.cmd == AT_LOG && st > 0) return showlog();
    if (st < 0) {
        puts(a.cmd == AT_LOG ? "RDCUATST: requires RDCUDOS.SYS with interface 0.3 or later." :
                              "RDCUATST: requires RDCUDOS.SYS with interface 0.6 or later.");
        return 1;
    }
    st = load_devs();
    if (st) return error("device list", st);
    if (a.cmd == AT_LIST || !ndev) {
        list();
        return a.cmd == AT_LIST ? 0 : 1;
    }
    if (a.dev == AT_DEFAULT_DEV) {
        unsigned cap = a.cmd == AT_REC ? RDCU_AC_IN :
                       (a.cmd == AT_PLAY || a.cmd == AT_TONE) ? RDCU_AC_OUT : 0;
        int i;
        for (i = 0; i < ndev; i++)
            if (!devs[i].gone && (!cap || (devs[i].caps & cap))) break;
        if (i == ndev) return error("device", RDCU_E_NODEV);
        a.dev = devs[i].id;
    }
    if ((a.cmd == AT_MIX || a.cmd == AT_SET) && restore_vols()) return 1;
    switch (a.cmd) {
    case AT_TONE: return tone(a.dev, a.rate, a.hz, a.secs);
    case AT_PLAY: return play(a.dev, a.file);
    case AT_REC: return record(a.dev, a.file, a.secs, a.rate);
    case AT_MIDI: return miditest(a.dev);
    case AT_MIDIIN: return midiin(a.dev, a.secs, a.echo);
    case AT_MIX:
        printf("Mixer of device %d:\n", a.dev);
        return mixer_show(a.dev);
    case AT_SET: return mixer_set(&a);
    }
    return 1;
}
