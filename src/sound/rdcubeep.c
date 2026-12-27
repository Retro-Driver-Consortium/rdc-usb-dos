/* rdcubeep.c - RDCUBEEP.DRV, module SOUND: Windows 3.0's SOUND driver for real and
   standard mode (design record 0035, section 6, step S6): MessageBeep and the
   voice calls on the General MIDI synthesizer of the DOS driver's audio core,
   through RDCUDOS.SYS's sound calls (record 0035, section 2); the system sounds
   of WIN.INI [sounds] in real mode, where the Multimedia Extensions do not run;
   MMSYSTEM's sndPlaySound where it is there; a PC speaker beep as the last
   resort.

   From WINUSB 1.4-pre's src/win/winbeep.c (SHA-256
   b95c03f0e1dd801932887768e1669f14b2f08ff710db33a974057bdce27f28c2), its lines
   placed by scripts/arrival/sound-ranges.json with record 0035's edits: the DOS
   driver found by the installation answer of design record 0007 (INT 2Fh in real
   mode, DPMI 0300h in standard mode, as record 0006's mouse driver finds it), the
   sound calls under this repository's names, the ring's counters read until two
   reads agree and written whole, and no C runtime. Left out: WINAUDIO's package
   and the 386 enhanced mode VxD entry (release 2, Phase 7), and Windows 95's
   devnode paths. WINUSB's notice is kept in docs/legal-provenance.md.

   The music is timed by a SYSTEM.DRV timer; the driver is called only from it. */
#include <windows.h>
#include <mmsystem.h>
#include <string.h>
#include "rdcuapi.h"
#include "rdcubep.h"

#define MIN(a, b) ((a) < (b) ? (a) : (b))

DWORD WINAPI GlobalDosAlloc(DWORD cb);
UINT WINAPI GlobalDosFree(UINT sel);
WORD WINAPI CreateSystemTimer(WORD ms, FARPROC proc);
WORD WINAPI KillSystemTimer(WORD id);
DWORD WINAPI GetSystemMSecCount(void);

#define MK_FP(s, o)  ((void __far *)(((DWORD)(s) << 16) | (WORD)(o)))
#define NVOICE       4
#define QMAX         64
#define TICK         10          /* timer period, ms */
#define CH_BEEP      14          /* MIDI channel of MessageBeep */
#define CH_NOISE     9           /* percussion */
#define PROG_SQUARE  80          /* GM "Lead 1 (square)": the PC speaker sound */
#define RQSIZE       1024        /* request block: request, device list at 64 */
#define WRING       16384U      /* a system sound's ring, data bytes (defined again below) */

/* ---------------------------------------------------------------- core */

/* the DPMI 0300h call's real-mode register structure, WINUSB's order */
struct rmc {
    unsigned long edi, esi, ebp, rsv, ebx, edx, ecx, eax;
    unsigned short flags, es, ds, fs, gs, ip, cs, sp, ss;
};
static int found;                   /* RDCUDOS.SYS answered its installation check */
static BYTE mx;                     /* the DOS driver's multiplex id */
static WORD reqsel, reqseg;         /* the request block: its selector, its segment */
static struct rdcu_apireq FAR *rq;
static struct rmc rmc;              /* the DPMI 0300h call's registers */
static int realmode;                /* Windows 3.0 real mode: INT 2Fh itself */

static void cli(void);
#pragma aux cli = "cli";
static void sti(void);
#pragma aux sti = "sti";
/* Interrupts on again where irqsave found them on. Not by POPF: in protected mode
   this code runs where CLI is obeyed and POPF does not set IF, which left Windows
   without interrupts. Off before stays off, so a nested section stays closed. */
static void irqrestore(WORD f)
{
    if (f & 0x200) sti();
}
static WORD irqsave(void);
#pragma aux irqsave = "pushf" "pop ax" "cli" value [ax];

static void fmemset(void FAR *d, BYTE v, WORD n)
{
    BYTE FAR *p = d;
    while (n--) *p++ = v;
}

static int fmemcmp(const void FAR *a, const void FAR *b, WORD n)
{
    const BYTE FAR *p = a;
    const BYTE FAR *q = b;
    while (n--) if (*p++ != *q++) return 1;
    return 0;
}

/* this repository's own, in place of the C library's (roadmap question 15) */
static void fmemcpy(void FAR *d, const void FAR *s, WORD n)
{
    BYTE FAR *p = d;
    const BYTE FAR *q = s;
    while (n--) *p++ = *q++;
}

static int api(WORD fn, DWORD a0, DWORD a1, DWORD a2, DWORD buf)
{
    WORD rseg = reqseg, m = ((WORD)mx << 8) | RDCU_AL_CALL, fail = 0;
    fmemset(rq, 0, sizeof(*rq));
    rq->fn = fn;
    rq->status = 0xFFFF;
    rq->arg0 = a0;
    rq->arg1 = a1;
    rq->arg2 = a2;
    rq->buf = buf;
    /* an open's buf is the ring, and buflen its whole length (record 0035, section 15) */
    rq->buflen = fn == RDCU_FN_AUD_OPEN ? WRING + 32 : buf ? RQSIZE - 64 : 0;
    if (realmode) {
        _asm {
            push es
            mov ax, m
            mov es, rseg
            xor bx, bx
            int 2Fh
            pop es
        }
    } else {
        fmemset(&rmc, 0, sizeof(rmc));
        rmc.eax = m;
        rmc.es = rseg;
        _asm {
            push es
            push di
            push ds
            pop es
            lea di, rmc
            mov ax, 0300h
            mov bx, 002Fh
            xor cx, cx
            int 31h
            sbb ax, ax                  ; carry: DPMI could not make the call
            mov fail, ax
            pop di
            pop es
        }
        /* the call not delivered: answered as the busy refusal is (the status left
           0xFFFF), so that every caller asks again or keeps what it owns, as for a busy
           engine, and nothing is taken for done */
        if (fail)
            return 0xFFFF;
    }
    /* the enhanced mode driver answers a call it cannot take now RDCU_E_BUSY:
       the same as a busy engine to every caller here */
    return rq->status == RDCU_E_BUSY ? 0xFFFF : rq->status;
}

static int api_midi(DWORD msg)
{
    return api(RDCU_FN_AUD_MIDI, 0xFF, msg, 0, 0);   /* 0xFF: the synthesizer */
}

/* finds RDCUDOS.SYS by its installation answer (design record 0007, section 3.1):
   INT 2Fh in real mode, DPMI 0300h in standard mode as record 0006's mouse driver
   does; the public block's signature and major version are checked. Then the
   request block, in conventional memory as WINUSB's is. */
static int pub_block(WORD sg, WORD off)
{
    WORD sel = sg, fail = 0;
    unsigned char FAR *p;
    if (!realmode) {
        /* DPMI says a failure by the carry, AX then an error code, never a selector */
        _asm {
            mov ax, 0002h               ; segment to descriptor
            mov bx, sg                  ; not seg: an assembler operator
            int 31h
            mov sel, ax
            sbb ax, ax
            mov fail, ax
        }
        if (fail || !sel) return 0;
    }
    p = MK_FP(sel, off);
    return p[0] == 'R' && p[1] == 'D' && p[2] == 'C' && p[3] == 'B' &&
           p[RDCU_PB_VERSION + 1] == RDCU_API_MAJOR;
}

static void find_core(void)
{
    WORD bx_, cx_, es_, di_, fail = 0;
    BYTE al_, dh_;
    if (rq) return;
    realmode = !(GetWinFlags() & WF_PMODE);
    for (mx = RDCU_MX_FIRST; mx; mx++) {
        if (realmode) {
            _asm {
                push es
                push di
                mov ah, mx
                xor al, al
                xor bx, bx
                xor cx, cx
                xor dx, dx
                int 2Fh
                mov al_, al
                mov dh_, dh
                mov bx_, bx
                mov cx_, cx
                mov es_, es
                mov di_, di
                pop di
                pop es
            }
        } else {
            fmemset(&rmc, 0, sizeof(rmc));
            rmc.eax = (unsigned long)mx << 8;
            _asm {
                push es
                push di
                push ds
                pop es
                lea di, rmc
                mov ax, 0300h               ; simulate a real mode INT 2Fh
                mov bx, 002Fh
                xor cx, cx
                int 31h
                sbb ax, ax                  ; carry: the call not made
                mov fail, ax
                pop di
                pop es
            }
            if (fail) {
                fail = 0;
                continue;               /* the call not made: no answer from this id */
            }
            al_ = (BYTE)(rmc.eax & 0xFF);
            dh_ = (BYTE)((rmc.edx >> 8) & 0xFF);
            bx_ = (WORD)rmc.ebx;
            cx_ = (WORD)rmc.ecx;
            es_ = rmc.es;
            di_ = (WORD)rmc.edi;
        }
        if (al_ == 0xFF && bx_ == RDCU_MX_BX && cx_ == RDCU_MX_CX && dh_ == RDCU_API_MAJOR &&
            pub_block(es_, di_)) {
            DWORD r = GlobalDosAlloc(RQSIZE);
            if (!r) return;
            reqsel = LOWORD(r);
            reqseg = HIWORD(r);
            rq = MK_FP(reqsel, 0);
            found = 1;
            return;
        }
    }
}

/* ---------------------------------------------------------------- MIDI out queue */

/* rdcubep.c's bep_q: a full queue drops what it holds and owes every channel its
   silence, sent before anything queued after it, so that no note-off is lost while a
   note it would end still sounds */
static struct bep_q mq;

static void midi(DWORD msg)
{
    WORD f = irqsave();
    bep_q_put(&mq, msg);
    irqrestore(f);
}

static unsigned short q_send(void *c, unsigned long msg)
{
    (void)c;
    return (unsigned short)api_midi(msg);
}

/* each message sent until a busy refusal, the rest kept for the next tick */
static void flush_midi(void)
{
    bep_q_flush(&mq, q_send, 0);
}

#define NOTEON(ch, n, v)  midi(0x90UL | (ch) | ((DWORD)(n) << 8) | ((DWORD)(v) << 16))
#define NOTEOFF(ch, n)    midi(0x80UL | (ch) | ((DWORD)(n) << 8) | (64UL << 16))
#define PROGRAM(ch, p)    midi(0xC0UL | (ch) | ((DWORD)(p) << 8))
#define BEND(ch, b)       midi(0xE0UL | (ch) | ((DWORD)((b) & 0x7F) << 8) | ((DWORD)(((b) >> 7) & 0x7F) << 16))
#define CTL(ch, c, v)     midi(0xB0UL | (ch) | ((DWORD)(c) << 8) | ((DWORD)(v) << 16))

/* ---------------------------------------------------------------- voices */

#define QE_NOTE     1
#define QE_SOUND    2
#define QE_SYNC     3

struct qe {
    BYTE type, note, vel, rsv;
    WORD bend;
    WORD ms;                        /* length */
    WORD gate;                      /* sounding part */
};

struct voice {
    struct qe q[QMAX];
    BYTE qh, qn, cap;
    BYTE sounding;                  /* MIDI note playing, 0 none */
    BYTE insync;                    /* waiting at a sync mark */
    BYTE thresh;
    WORD tempo, vol, mode, pitch;
    long left, gleft;               /* ms left of the entry and of its sounding part */
};

static struct voice voices[NVOICE];
static int opened, running, threshold_event;
static WORD timer;
static int beep_note = -1;
static long beep_left;
static int noise_note = -1;
static long noise_left;
static int busy;
static volatile DWORD now;          /* ms, counted by the timer */

/* the voices' channels and the noise's, which the voice calls own, silenced through the
   queue, after anything already queued for them; the noise's note and its timer cleared
   with interrupts off, so that the timer does not end it again */
static void all_off(void)
{
    int v;
    WORD f;
    for (v = 0; v < NVOICE; v++) {
        if (voices[v].sounding) NOTEOFF(v, voices[v].sounding);
        voices[v].sounding = 0;
        CTL(v, 123, 0);
        BEND(v, 8192);
    }
    f = irqsave();
    if (noise_note >= 0) NOTEOFF(CH_NOISE, noise_note);
    noise_note = -1;
    noise_left = 0;
    CTL(CH_NOISE, 123, 0);
    irqrestore(f);
}

static void voice_defaults(struct voice *v)
{
    v->qh = v->qn = 0;
    v->cap = 32;                    /* 192 bytes, 6 per note */
    v->sounding = 0;
    v->insync = 0;
    v->thresh = 0;
    v->tempo = 120;
    v->vol = 128;
    v->mode = S_NORMAL;
    v->pitch = 0;
    v->left = v->gleft = 0;
}

static void start_entry(int i, struct voice *v)
{
    struct qe *e = &v->q[v->qh];
    v->left = e->ms;
    v->gleft = e->gate;
    if (e->type == QE_SYNC) {
        v->insync = 1;
        v->left = 0;
        return;
    }
    /* rdcubep.c's bep_entry_on: the bend set for every entry, then the note */
    {
        unsigned long m[2];
        int k, n = bep_entry_on(m, i, e->type == QE_SOUND, e->note, e->vel, e->bend);
        for (k = 0; k < n; k++) midi(m[k]);
    }
    v->sounding = e->note;
}

static void next_entry(int i, struct voice *v)
{
    /* bep_entry_off: the note-off where it still sounds, and the bend back to the
       centre every time, so that a frequency's bend does not outlive it */
    {
        unsigned long m[2];
        int k, n = bep_entry_off(m, i, v->sounding);
        for (k = 0; k < n; k++) midi(m[k]);
    }
    v->sounding = 0;
    v->qh = (BYTE)((v->qh + 1) % QMAX);
    v->qn--;
    if (v->thresh && v->qn < v->thresh) threshold_event |= 1 << i;
    if (v->qn) start_entry(i, v);
}

static void music_tick(long dt)
{
    int i, waiting = 0, all = 1;
    for (i = 0; i < NVOICE; i++) {
        struct voice *v = &voices[i];
        if (!v->qn || v->insync) continue;
        v->gleft -= dt;
        if (v->gleft <= 0 && v->sounding) {
            NOTEOFF(i, v->sounding);
            v->sounding = 0;
        }
        v->left -= dt;
        if (v->left <= 0) next_entry(i, v);
    }
    /* sync marks: a voice waits until every voice with notes has reached its mark */
    for (i = 0; i < NVOICE; i++) {
        if (voices[i].insync) waiting = 1;
        else if (voices[i].qn) all = 0;
    }
    if (waiting && all)
        for (i = 0; i < NVOICE; i++)
            if (voices[i].insync) {
                voices[i].insync = 0;
                next_entry(i, &voices[i]);
            }
}

/* SYSTEM.DRV timer, interrupt time. The timer of Windows 3.0 may come only every 55 ms
   whatever rate is asked for: the time that really passed is used. */
static DWORD last;
static volatile BYTE wplaying, wdone;
static volatile BYTE wabort;       /* a stream that did not start: its close asked on each tick */
static int wav_fill(void);
static int wav_stop(void);
static void wav_reap(void);

void __far __loadds __saveregs TimerTick(void)
{
    DWORD t = GetSystemMSecCount();
    long dt = (long)(t - last);
    last = t;
    if (dt < 0 || dt > 500) dt = TICK;
    now += dt;
    if (busy) return;
    busy = 1;
    if (running) music_tick(dt);
    if (beep_note >= 0 && (beep_left -= dt) <= 0) {
        NOTEOFF(CH_BEEP, beep_note);
        beep_note = -1;
    }
    if (noise_note >= 0 && (noise_left -= dt) <= 0) {
        NOTEOFF(CH_NOISE, noise_note);
        noise_note = -1;
    }
    if (found) flush_midi();
    if (wplaying && (wabort || wav_fill())) wav_stop();
    busy = 0;
}

static int need_timer(void)
{
    find_core();
    if (!found) return 0;
    if (!timer) {
        last = GetSystemMSecCount();
        timer = CreateSystemTimer(TICK, (FARPROC)TimerTick);
    }
    return timer != 0;
}

/* the MIDI path, taken only where it plays (design record 0035, section 6): the DOS driver
   found, its device list asked now (not at interrupt time; the timer's flush held off while
   the request block is in use) and read by bep_synth for a synthesizer that is there, and
   the timer running. A DOS driver with no sound calls (RDCU_E_BADFN), no device
   (RDCU_E_NODEV), an empty list, no synthesizer, or a busy refusal each answer 0, and the
   caller keeps its own way to sound: the speaker for a beep, S_SERDVNA for the voices */
static int synth_ready(void)
{
    WORD st;
    int ok;
    find_core();
    if (!found) return 0;
    busy++;
    st = (WORD)api(RDCU_FN_AUD_DEVS, 0, 0, 0, ((DWORD)reqseg << 16) | 64);
    ok = bep_synth(st, (const unsigned char FAR *)MK_FP(reqsel, 64),
                   st == RDCU_E_OK ? MIN(rq->retlen, (DWORD)(RQSIZE - 64)) : 0);
    busy--;
    return ok && need_timer();
}

/* ---------------------------------------------------------------- voice API */

int WINAPI __loadds OpenSound(void)
{
    int v;
    wav_reap();                     /* a finished sound's memory given back */
    if (opened) return S_SERDVNA;
    if (!synth_ready()) return S_SERDVNA;   /* the voices play on the synthesizer alone */
    running = 0;
    for (v = 0; v < NVOICE; v++) {
        voice_defaults(&voices[v]);
        PROGRAM(v, PROG_SQUARE);
        BEND(v, 8192);
    }
    threshold_event = 0;
    opened = 1;
    return NVOICE;
}

int WINAPI __loadds MyOpenSound(void)
{
    return OpenSound();
}

void WINAPI __loadds CloseSound(void)
{
    wav_reap();                     /* a finished sound's memory given back */
    if (!opened) return;
    running = 0;
    all_off();
    opened = 0;
}

static struct voice *vp(int n)
{
    return (opened && n >= 1 && n <= NVOICE) ? &voices[n - 1] : NULL;
}

int WINAPI __loadds SetVoiceQueueSize(int n, int bytes)
{
    struct voice *v = vp(n);
    wav_reap();                     /* a finished sound's memory given back */
    if (!v) return S_SERDVNA;
    if (running && v->qn) return S_SERMACT;
    if (bytes < 6) return S_SEROFM;
    v->cap = (BYTE)(bytes / 6 > QMAX ? QMAX : bytes / 6);
    return 0;
}

static int queue(struct voice *v, struct qe *e)
{
    int i = (int)(v - voices);
    cli();
    if (v->qn >= v->cap) {
        sti();
        return S_SERQFUL;
    }
    v->q[(v->qh + v->qn) % QMAX] = *e;
    v->qn++;
    if (v->qn == 1 && running) start_entry(i, v);
    sti();
    return 0;
}

int WINAPI __loadds SetVoiceNote(int n, int value, int length, int cdots)
{
    struct voice *v = vp(n);
    struct qe e;
    long d;
    wav_reap();                     /* a finished sound's memory given back */
    if (!v) return S_SERDVNA;
    if (value < 0 || value > 84) return S_SERBDNT;
    if (length < 1 || length > 256) return S_SERDLN;
    if (cdots < 0 || cdots > 8) return S_SERDCC;
    d = bep_note_len(v->tempo, length, cdots);
    e.type = QE_NOTE;
    e.note = bep_note_of(value, v->pitch);   /* note 37 = middle C */
    if (e.note > 127) e.note = 127;
    e.vel = bep_velocity(v->vol);
    e.bend = 8192;
    e.ms = (unsigned short)d;
    e.gate = bep_gate(d, v->mode);
    return queue(v, &e);
}

int WINAPI __loadds SetVoiceAccent(int n, int tempo, int volume, int mode, int pitch)
{
    struct voice *v = vp(n);
    wav_reap();                     /* a finished sound's memory given back */
    if (!v) return S_SERDVNA;
    if (tempo < 32 || tempo > 255) return S_SERDTP;
    if (volume < 0 || volume > 255) return S_SERDVL;
    if (mode < S_NORMAL || mode > S_STACCATO) return S_SERDMD;
    if (pitch < 0 || pitch > 83) return S_SERDPT;
    v->tempo = tempo;
    v->vol = volume;
    v->mode = mode;
    v->pitch = pitch;
    return 0;
}

int WINAPI __loadds SetVoiceEnvelope(int n, int shape, int repeat)
{
    wav_reap();                     /* a finished sound's memory given back */
    (void)shape;
    (void)repeat;
    return vp(n) ? 0 : S_SERDVNA;
}

int WINAPI __loadds SetSoundNoise(int source, int duration)
{
    wav_reap();                     /* a finished sound's memory given back */
    if (!opened) return S_SERDVNA;
    if (source < S_PERIOD512 || source > S_WHITEVOICE) return S_SERDSR;
    if (duration < 0) return S_SERDDR;
    cli();
    if (noise_note >= 0) NOTEOFF(CH_NOISE, noise_note);
    noise_note = bep_noise_note(source);
    NOTEON(CH_NOISE, noise_note, 100);
    noise_left = duration * 55L;
    sti();
    return 0;
}

int WINAPI __loadds SetVoiceSound(int n, DWORD freq, int duration)
{
    struct voice *v = vp(n);
    struct qe e;
    WORD hz = HIWORD(freq);
    wav_reap();                     /* a finished sound's memory given back */
    if (!v) return S_SERDVNA;
    if (duration < 0) return S_SERDDR;
    if (hz && (hz < 16 || hz > 12000)) return S_SERDFQ;
    e.type = QE_SOUND;
    e.note = hz ? (BYTE)bep_freq_note(hz, &e.bend) : 0;
    e.vel = (BYTE)(v->vol / 2 ? v->vol / 2 : 1);
    if (!hz) e.bend = 8192;
    e.ms = bep_sound_ms(duration);
    e.gate = e.ms;
    return queue(v, &e);
}

int WINAPI __loadds StartSound(void)
{
    int i;
    wav_reap();                     /* a finished sound's memory given back */
    if (!opened) return S_SERDVNA;
    cli();
    if (!running) {
        running = 1;
        for (i = 0; i < NVOICE; i++)
            if (voices[i].qn) start_entry(i, &voices[i]);
    }
    sti();
    return 0;
}

int WINAPI __loadds StopSound(void)
{
    int i;
    wav_reap();                     /* a finished sound's memory given back */
    if (!opened) return S_SERDVNA;
    cli();
    running = 0;
    all_off();
    for (i = 0; i < NVOICE; i++) {
        voices[i].qh = voices[i].qn = 0;
        voices[i].insync = 0;
    }
    sti();
    return 0;
}

static int queues_empty(void)
{
    int i;
    for (i = 0; i < NVOICE; i++)
        if (voices[i].qn) return 0;
    return 1;
}

int WINAPI __loadds WaitSoundState(int state)
{
    DWORD t0;
    int i, ok;
    wav_reap();                     /* a finished sound's memory given back */
    if (!opened) return S_SERDVNA;
    if (state < S_QUEUEEMPTY || state > S_ALLTHRESHOLD) return S_SERDST;
    /* stopped: nothing more to play, but S_QUEUEEMPTY still waits for every message already
       queued (StopSound's note-offs included) to be answered */
    if (!running && (state != S_QUEUEEMPTY || bep_queue_done(1, &mq))) return 0;
    t0 = now;
    for (;;) {
        /* stopped, the voices' entries do not move: only the queued messages are waited for */
        if (state == S_QUEUEEMPTY) ok = bep_queue_done(!running || queues_empty(), &mq);
        else {
            ok = state == S_ALLTHRESHOLD;
            for (i = 0; i < NVOICE; i++) {
                int below = voices[i].qn < voices[i].thresh || !voices[i].qn;
                if (state == S_THRESHOLD && below) ok = 1;
                if (state == S_ALLTHRESHOLD && !below) ok = 0;
            }
        }
        if (ok) break;
        if (now - t0 > 600000UL) return S_SERDVNA;     /* never reached: not reported done */
    }
    if (state == S_QUEUEEMPTY) {
        /* the last notes have sounded completely */
        t0 = now;
        while (now - t0 < 30)
            ;
    }
    return 0;
}

int WINAPI __loadds SyncAllVoices(void)
{
    int i;
    struct qe e;
    wav_reap();                     /* a finished sound's memory given back */
    if (!opened) return S_SERDVNA;
    for (i = 0; i < NVOICE; i++)
        if (voices[i].qn >= voices[i].cap) return S_SERQFUL;
    fmemset(&e, 0, sizeof(e));
    e.type = QE_SYNC;
    for (i = 0; i < NVOICE; i++) queue(&voices[i], &e);
    return 0;
}

int WINAPI __loadds CountVoiceNotes(int n)
{
    struct voice *v = vp(n);
    int i, c = 0;
    wav_reap();                     /* a finished sound's memory given back */
    if (!v) return 0;
    for (i = 0; i < v->qn; i++)
        if (v->q[(v->qh + i) % QMAX].type != QE_SYNC) c++;
    return c;
}

int FAR * WINAPI __loadds GetThresholdEvent(void)
{
    return &threshold_event;
}

int WINAPI __loadds GetThresholdStatus(void)
{
    int r;
    cli();
    r = threshold_event;
    threshold_event = 0;
    sti();
    return r;
}

int WINAPI __loadds SetVoiceThreshold(int n, int notes)
{
    struct voice *v = vp(n);
    wav_reap();                     /* a finished sound's memory given back */
    if (!v) return 1;
    v->thresh = (BYTE)(notes < 0 ? 0 : notes > QMAX ? QMAX : notes);
    return 0;
}

/* ---------------------------------------------------------------- system sounds (WAV)
   Where MMSYSTEM cannot run (real mode: the Multimedia Extensions are protected mode only)
   the sounds of WIN.INI [sounds] are played here: the file is read into memory blocks, a
   ring in conventional memory goes to the core like WINSOUND.DRV's rings, the timer keeps
   it filled. The same for the start and exit sounds of the Multimedia Extensions. */
#define WCHUNK      32768U
#define WNCHUNK     16              /* at most 512 KB of sound */
#define WRING       16384U

static HGLOBAL wch[WNCHUNK];
static WORD wnch;
static DWORD wlen, wsent;           /* data bytes, bytes put into the ring */
static WORD wringsel, wringseg, wsid, walign;

static struct rdcu_ring FAR *wring(void)
{
    return MK_FP(wringsel, 0);
}

/* a 32-bit counter of the ring: the DOS driver's service may write one between
   any two instructions, so it is read until two reads agree (volatile: the
   compiler must not reuse one load and drop the loop), and written whole with
   interrupts off (design record 0035, section 3) */
static DWORD rd32(volatile DWORD FAR *p)
{
    DWORD a, b;
    do {
        a = *p;
        b = *p;
    } while (a != b);
    return a;
}

static void wr32(volatile DWORD FAR *p, DWORD v)
{
    WORD f = irqsave();
    *p = v;
    irqrestore(f);
}
/* more data into the ring (timer or caller); 1 when the sound is over: everything heard,
   or its device gone (rdcubep.c's bep_wav_over), nothing more put into the ring then */
static int wav_fill(void)
{
    struct rdcu_ring FAR *r = wring();
    BYTE FAR *d = (BYTE FAR *)r + 32;
    int gone = (rd32(&r->flags) & RDCU_RF_GONE) != 0;
    while (!gone && wsent < wlen) {
        DWORD wr = rd32(&r->wr);
        DWORD space = WRING - (wr - rd32(&r->rd));
        WORD off = (WORD)(wr % WRING), n, co = (WORD)(wsent % WCHUNK), ci = (WORD)(wsent / WCHUNK);
        BYTE FAR *src;
        if (space < walign) break;
        n = (WORD)MIN(space, wlen - wsent);
        if (n > WRING - off) n = WRING - off;
        if (n > WCHUNK - co) n = WCHUNK - co;
        n -= n % walign;
        if (!n) break;
        src = (BYTE FAR *)GlobalLock(wch[ci]) + co;
        fmemcpy(d + off, src, n);
        GlobalUnlock(wch[ci]);
        wr32(&r->wr, wr + n);
        wsent += n;
    }
    return bep_wav_over(wsent, wlen, rd32(&r->pos), rd32(&r->wr), gone);
}

/* the playing sound ends: AC_CLOSE is asked; the memory is given back by wav_free
   (not at interrupt time) once the engine has taken the close. A busy refusal
   (the block untouched, status 0xFFFF) leaves the stream open and the ring the
   engine's, and wplaying set, so the timer asks again on the next tick. */
static int wav_stop(void)
{
    if (!wplaying) return 1;
    if (api(RDCU_FN_AUD_CTL, wsid, RDCU_AC_CLOSE, 0, 0) == 0xFFFF) return 0;
    wplaying = 0;
    wabort = 0;
    wdone = 1;
    return 1;
}

static void wav_free(void)
{
    WORD i;
    if (wplaying) {
        busy++;
        if (!wav_stop()) {               /* the engine refused the close: it still owns the ring */
            busy--;
            return;
        }
        busy--;
    }
    for (i = 0; i < wnch; i++) GlobalFree(wch[i]);
    wnch = 0;
    if (wringsel) GlobalDosFree(wringsel);
    wringsel = 0;
    wdone = 0;
}

/* a finished sound's memory (its blocks and its ring) given back: GlobalFree and
   GlobalDosFree cannot be called at interrupt time, where the timer ends the sound, so
   each of the driver's entries from a program calls this first, as do the next sound and
   Disable. The memory of one sound (at most WNCHUNK blocks and the ring) is held from its
   end until then, a stated limit (design record 0035, section 6) */
static void wav_reap(void)
{
    if (wdone && !wplaying) wav_free();
}

/* bep_shutdown's parts at Disable: the close asked once (1 where the engine took it), the
   ring detached by its header written whole with interrupts off (the magic and the size,
   which the host checks at each service: design record 0035, section 3), the clock */
static int life_close(void *c)
{
    (void)c;
    return wav_stop();
}

static void life_detach(void *c)
{
    WORD f;
    (void)c;
    f = irqsave();
    wring()->magic = 0;
    wring()->size = 0;
    irqrestore(f);
}

static unsigned long life_ms(void *c)
{
    (void)c;
    return GetSystemMSecCount();
}

static unsigned short ask_start(void *c)
{
    (void)c;
    return (unsigned short)api(RDCU_FN_AUD_CTL, wsid, RDCU_AC_START, 0, 0);
}

static unsigned short send_midi(void *c, unsigned long msg)
{
    (void)c;
    return (unsigned short)api_midi(msg);
}

static int rd(HFILE f, void FAR *p, WORD n)
{
    return _lread(f, p, n) == n;
}

/* plays a WAV file (PCM) through the first sound device of the core; 1 when it plays */
static int wav_play(LPCSTR name)
{
    OFSTRUCT of;
    HFILE f;
    BYTE hdr[12];
    PCMWAVEFORMAT fmt;
    DWORD len = 0, ck[2], left;
    long total;
    int got_fmt = 0, dev = -1, i, nd;
    struct rdcu_auddev FAR *dl;
    DWORD r;
    if (!name || !*name || !found) return 0;
    wav_free();
    if (wplaying) return 0;              /* the previous stream's close was refused: keep its ring */
    f = OpenFile(name, &of, OF_READ | OF_SHARE_DENY_NONE);
    if (f == HFILE_ERROR) return 0;
    if (!rd(f, hdr, 12) || fmemcmp(hdr, "RIFF", 4) || fmemcmp(hdr + 8, "WAVE", 4)) goto bad;
    total = _llseek(f, 0L, 2);           /* the file's length; every chunk is held to it */
    if (total < 12 || _llseek(f, 12L, 0) < 0) goto bad;
    left = (DWORD)(total - 12);          /* the bytes left of the file after the RIFF header */
    for (;;) {
        unsigned long skip;
        if (left < 8 || !rd(f, ck, 8)) goto bad;
        left -= 8;
        skip = bep_wav_skip(ck[1], left);    /* 0 where the chunk cannot be walked */
        if (!skip) goto bad;
        if (ck[0] == 0x20746D66UL) {                    /* "fmt " */
            if (ck[1] < 16 || !rd(f, &fmt, 16)) goto bad;
            if (ck[1] > 16 && _llseek(f, (long)((ck[1] - 16 + 1) & ~1UL), 1) < 0) goto bad;
            got_fmt = 1;
        } else if (ck[0] == 0x61746164UL) {             /* "data" */
            len = ck[1];
            break;
        } else if (_llseek(f, (long)skip, 1) < 0) {
            goto bad;
        }
        left -= skip;
    }
    if (!got_fmt || !bep_wav_ok(fmt.wf.wFormatTag, fmt.wf.nBlockAlign, fmt.wBitsPerSample, fmt.wf.nChannels))
        goto bad;
    len = bep_wav_len(len, fmt.wf.nBlockAlign, (unsigned long)WNCHUNK * WCHUNK);
    for (left = len; left && wnch < WNCHUNK; ) {
        WORD n = (WORD)MIN(left, WCHUNK);
        HGLOBAL h = GlobalAlloc(GMEM_FIXED, n);
        void FAR *p;
        if (!h) break;
        wch[wnch++] = h;
        p = GlobalLock(h);
        {
            WORD want = n;
            n = _lread(f, p, n);
            GlobalUnlock(h);
            if (n == (WORD)-1) n = 0;
            left -= n;
            /* a short read (the file shrank since it was looked at, or an error) ends the
               sound there: every block before it is whole, which wav_fill takes for given */
            if (n != want) break;
        }
    }
    _lclose(f);
    /* what was read, cut to whole frames, so that wav_fill can always send the last of it */
    len = bep_wav_len(len - left, fmt.wf.nBlockAlign, (unsigned long)WNCHUNK * WCHUNK);
    if (!len) goto none;
    r = GlobalDosAlloc(WRING + 32);
    if (!r) goto none;
    wringsel = LOWORD(r);
    wringseg = HIWORD(r);
    fmemset(wring(), 0, 32);
    wring()->magic = RDCU_RING_MAGIC;
    wring()->size = WRING;
    walign = fmt.wf.nBlockAlign;
    wlen = len;
    wsent = 0;
    busy++;
    /* the first device that plays */
    if (api(RDCU_FN_AUD_DEVS, 0, 0, 0, ((DWORD)reqseg << 16) | 64) == RDCU_E_OK) {
        nd = (int)(rq->retlen / sizeof(struct rdcu_auddev));
        dl = MK_FP(reqsel, 64);
        for (i = 0; i < nd && (64 + (i + 1) * (int)sizeof(*dl)) <= RQSIZE; i++)
            if ((dl[i].caps & RDCU_AC_OUT) && !dl[i].gone) {
                dev = dl[i].id;
                break;
            }
    }
    if (dev >= 0 && api(RDCU_FN_AUD_OPEN, (DWORD)dev, fmt.wf.nSamplesPerSec,
                        (DWORD)fmt.wBitsPerSample | ((DWORD)fmt.wf.nChannels << 8), (DWORD)wringseg << 16) == RDCU_E_OK) {
        struct bep_call k;
        wsid = (WORD)rq->retlen;
        wplaying = 1;                   /* the stream is open: the engine has the ring */
        wav_fill();
        /* the start asked until the engine answers (a busy refusal again, at most a
           second); where it does not start the stream, the stream is closed as any other
           (the ring kept while the close is refused, the timer asking again) and the
           sound reported not played, so that the beep sounds instead */
        k.call = ask_start;
        k.ms = life_ms;
        k.c = 0;
        if (bep_ask(&k, 1000) != RDCU_E_OK) {
            if (!wav_stop()) wabort = 1;
            busy--;
            goto none;
        }
    }
    busy--;
    if (!wplaying) goto none;
    return 1;
bad:
    _lclose(f);
none:
    wav_free();
    return 0;
}

/* the file of a [sounds] entry ("file" or "file,description") */
static int sys_sound(LPCSTR key)
{
    char v[144];
    GetProfileString("sounds", key, "", v, sizeof(v));
    /* (no USER functions here: USER loads this driver while it starts itself) */
    if (!bep_sys_name(v)) return 0;
    find_core();
    if (!need_timer()) return 0;
    return wav_play(v);
}

/* ---------------------------------------------------------------- MessageBeep */

typedef BOOL (FAR PASCAL *SNDPLAY)(LPCSTR, UINT);
typedef LRESULT (FAR PASCAL *DRVPROC)(DWORD, HANDLE, UINT, LPARAM, LPARAM);

static HINSTANCE hmmsys;            /* MMSYSTEM loaded by this driver (Windows 3.0 MME) */
static SNDPLAY sndplay;
static const char *const sysnames[5] = { "SystemDefault", "SystemHand", "SystemQuestion", "SystemExclamation",
                                         "SystemAsterisk" };

static volatile WORD spin;

static void speaker_beep(void)
{
    WORD old = 0, i;
    _asm {
        mov al, 0B6h
        out 43h, al
        in al, 42h
        mov ah, al
        in al, 42h
        xchg al, ah
        mov old, ax
        mov al, 0B6h
        out 43h, al
        mov ax, 1591                ; 1193180 / 750 Hz
        out 42h, al
        mov al, ah
        out 42h, al
        in al, 61h
        or al, 3
        out 61h, al
    }
    for (i = 0; i < 0xF000; i++)
        spin++;
    _asm {
        in al, 61h
        and al, 0FCh
        out 61h, al
        mov al, 0B6h
        out 43h, al
        mov ax, old
        out 42h, al
        mov al, ah
        out 42h, al
    }
}

/* MessageBeep(type): type is the MB_ICON* value or -1 */
void WINAPI __loadds DoBeep(int type)
{
    wav_reap();                     /* a finished sound's memory given back */
    /* the multimedia system sounds when MMSYSTEM is there (protected mode) */
    if (type != -1 && !realmode) {
        if (!sndplay) {
            HINSTANCE h = hmmsys ? hmmsys : GetModuleHandle("MMSYSTEM");
            if (h) sndplay = (SNDPLAY)GetProcAddress(h, "sndPlaySound");
        }
        if (sndplay) {
            int k = (type & 0xF0) >> 4;
            if (k > 4) k = 0;
            if (sndplay(sysnames[k], 1 /* SND_ASYNC */)) return;
        }
    }
    /* real mode (and no MMSYSTEM): the [sounds] files are played here */
    if (type != -1 && (realmode || !sndplay)) {
        int k = (type & 0xF0) >> 4;
        if (k > 4) k = 0;
        if (sys_sound(sysnames[k])) return;
    }
    /* the synthesizer only where it plays (synth_ready); else the speaker */
    if (synth_ready()) {
        static const BYTE notes[5] = { 78, 66, 81, 83, 85 };   /* 740 Hz like the speaker; others by icon */
        int k = type == -1 ? 0 : (type & 0xF0) >> 4;
        if (k > 4) k = 0;
        cli();
        if (beep_note >= 0) NOTEOFF(CH_BEEP, beep_note);
        PROGRAM(CH_BEEP, PROG_SQUARE);
        beep_note = notes[k];
        NOTEON(CH_BEEP, beep_note, 100);
        beep_left = 150;
        sti();
        return;
    }
    speaker_beep();
}

/* ---------------------------------------------------------------- driver */

/* USER calls Enable when it loads the driver. Windows 3.0 has no installable drivers:
   like MMSOUND.DRV, this driver loads MMSYSTEM there (protected mode only). */
void WINAPI __loadds Enable(void)
{
    HINSTANCE u = GetModuleHandle("USER");
    realmode = !(GetWinFlags() & WF_PMODE);
    if (realmode) {
        /* the start sound of the Multimedia Extensions, which do not run in real mode */
        sys_sound("SystemStart");
        return;
    }
    if ((u && GetProcAddress(u, "OpenDriver")) || hmmsys) return;
    {
        OFSTRUCT of;
        HINSTANCE h;
        if (OpenFile("MMSYSTEM.DLL", &of, OF_EXIST) == -1) return;
        h = LoadLibrary("MMSYSTEM.DLL");
        if ((UINT)h < 32) return;
        hmmsys = h;
        {
            DRVPROC dp = (DRVPROC)GetProcAddress(h, "DriverProc");
            if (dp && dp(0, 0, DRV_LOAD, 0, 0)) dp(0, 0, DRV_ENABLE, 0, 0);
        }
    }
}

void WINAPI __loadds Disable(void)
{
    if (realmode && sys_sound("SystemExit")) {
        /* the exit sound is heard before Windows ends (at most 5 seconds) */
        DWORD t0 = GetSystemMSecCount();
        while (wplaying && GetSystemMSecCount() - t0 < 5000) ;
    }
    /* the stream must be the engine's no longer before the timer, the only
       deferred retry, is killed and Windows frees its memory (bep_shutdown): the
       close is asked until it takes, at most 5 seconds; where it never does, the
       ring's header is changed, which stops the stream at the host's next service
       (design record 0035, section 3), the close is asked 5 seconds more, and the
       ring is then kept, never freed, while its sound's blocks are */
    /* the music stopped and what is queued dropped, then every channel this driver
       sounds on silenced, each message asked until the engine answers (at most a
       second in all; bep_silence), so that no note outlives the timer that would
       end it */
    if (found) {
        struct bep_midi mm;
        WORD f = irqsave();
        running = 0;
        mq.h = mq.t;
        mq.quiet = 0;
        beep_note = noise_note = -1;
        irqrestore(f);
        mm.send = send_midi;
        mm.ms = life_ms;
        mm.c = 0;
        busy++;
        if (bep_silence(&mm, 5000) < BEP_SILENCE) {
            /* a stated limit (design record 0035, section 6): the engine refused every one
               of the remaining messages for five seconds, so a note it took earlier may
               sound on; the driver ends with Windows and keeps no way to ask again */
        }
        busy--;
    }
    if (wplaying) {
        struct bep_life life;
        int r;
        life.close = life_close;
        life.detach = life_detach;
        life.ms = life_ms;
        life.c = 0;
        busy++;
        r = bep_shutdown(&life, 5000);
        busy--;
        if (r == BEP_DETACHED) {
            wplaying = 0;
            wringsel = 0;                   /* kept: wav_free does not free it */
        }
    }
    wav_free();
    if (timer) {
        KillSystemTimer(timer);
        timer = 0;
    }
    if (hmmsys) {
        DRVPROC dp = (DRVPROC)GetProcAddress(hmmsys, "DriverProc");
        if (dp) dp(0, 0, DRV_DISABLE, 0, 0);
    }
}
