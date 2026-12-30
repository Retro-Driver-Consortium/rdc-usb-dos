/* rdcusnd.c - RDCUSND.DRV, module RDCUSND: the MMSYSTEM sound driver of Windows 3.1
   and Windows 3.0 with the Multimedia Extensions, in standard mode (design record
   0035, section 6, step S5). Wave output and input, the MIDI synthesizer and USB
   MIDI ports, auxiliary volumes and MIDI input, on the USB audio devices of
   RDCUDOS.SYS; the mode's two reserved places for a device plugged in after the
   driver loads.

   From WINUSB 1.4-pre's src/win/winsound.c (SHA-256
   bf5f05695c7503ea2ba17345d048ad7c1889856c3ec964d2f1fca47bfd7620af), its lines
   placed by scripts/arrival/sound-ranges.json with record 0035's edits: the DOS
   driver found by the installation answer of design record 0007 (INT 2Fh in real
   mode, DPMI 0300h in standard mode, as record 0006's mouse driver finds it), one
   core (the USB audio devices), the sound calls under this repository's names, the
   ring's counters read until two reads agree and written whole, this file's memory
   calls in place of the C library's, the volumes left to RDCUSND.VOL (section 5)
   rather than SYSTEM.INI, and the driver's streams closed at Windows' end. Left
   out: WINAUDIO's devices, the 386 enhanced mode VxD entry (release 2, Phase 7)
   and the Windows 95, 98 and ME devnode and mixer paths (Phase 11). WINUSB's
   notice is kept in docs/legal-provenance.md.

   Every stream has a ring in conventional memory (GlobalDosAlloc) that the DOS
   driver reads (playback) or writes (recording) on its own; a 10 ms multimedia
   timer moves data between the application's buffers and the rings and returns
   finished buffers. The device names and the version the caps show are drafts
   (`AGENTS.md`, user-visible strings). */
#include <windows.h>
#include <mmsystem.h>
#include "rdcuapi.h"
#include "rdcusndd.h"
#include "rdcusini.h"

/* ---- installable driver and MMDDK definitions ---- */
#define DRV_LOAD            0x0001
#define DRV_ENABLE          0x0002
#define DRV_OPEN            0x0003
#define DRV_CLOSE           0x0004
#define DRV_DISABLE         0x0005
#define DRV_FREE            0x0006
#define DRV_CONFIGURE       0x0007
#define DRV_QUERYCONFIGURE  0x0008
#define DRV_INSTALL         0x0009
#define DRV_REMOVE          0x000A
#define DRVCNF_RESTART      0x0002

#define DCB_TYPEMASK        0x0007

#define WODM_GETNUMDEVS     3
#define WODM_GETDEVCAPS     4
#define WODM_OPEN           5
#define WODM_CLOSE          6
#define WODM_PREPARE        7
#define WODM_UNPREPARE      8
#define WODM_WRITE          9
#define WODM_PAUSE          10
#define WODM_RESTART        11
#define WODM_RESET          12
#define WODM_GETPOS         13
#define WODM_GETPITCH       14
#define WODM_SETPITCH       15
#define WODM_GETVOLUME      16
#define WODM_SETVOLUME      17
#define WODM_GETPLAYBACKRATE 18
#define WODM_SETPLAYBACKRATE 19
#define WODM_BREAKLOOP      20

#define WIDM_GETNUMDEVS     50
#define WIDM_GETDEVCAPS     51
#define WIDM_OPEN           52
#define WIDM_CLOSE          53
#define WIDM_PREPARE        54
#define WIDM_UNPREPARE      55
#define WIDM_ADDBUFFER      56
#define WIDM_START          57
#define WIDM_STOP           58
#define WIDM_RESET          59
#define WIDM_GETPOS         60

#define MODM_GETNUMDEVS     1
#define MODM_GETDEVCAPS     2
#define MODM_OPEN           3
#define MODM_CLOSE          4
#define MODM_PREPARE        5
#define MODM_UNPREPARE      6
#define MODM_DATA           7
#define MODM_LONGDATA       8
#define MODM_RESET          9
#define MODM_GETVOLUME      10
#define MODM_SETVOLUME      11
#define MODM_CACHEPATCHES   12
#define MODM_CACHEDRUMPATCHES 13

#define MIDM_GETNUMDEVS     53
#define MIDM_GETDEVCAPS     54
#define MIDM_OPEN           55
#define MIDM_CLOSE          56
#define MIDM_PREPARE        57
#define MIDM_UNPREPARE      58
#define MIDM_ADDBUFFER      59
#define MIDM_START          60
#define MIDM_STOP           61
#define MIDM_RESET          62

#define AUXDM_GETNUMDEVS    3
#define AUXDM_GETDEVCAPS    4
#define AUXDM_GETVOLUME     5
#define AUXDM_SETVOLUME     6

typedef struct {
    HWAVE hWave;
    const WAVEFORMAT FAR *lpFormat;
    DWORD dwCallback;
    DWORD dwInstance;
} WAVEOPENDESC, FAR *LPWAVEOPENDESC;

typedef struct {
    HMIDI hMidi;
    DWORD dwCallback;
    DWORD dwInstance;
} MIDIOPENDESC, FAR *LPMIDIOPENDESC;

BOOL WINAPI DriverCallback(DWORD dwCallback, UINT uFlags, HANDLE hDevice, UINT uMessage, DWORD dwUser,
                           DWORD dwParam1, DWORD dwParam2);
DWORD WINAPI GlobalDosAlloc(DWORD cb);
UINT WINAPI GlobalDosFree(UINT sel);
DWORD WINAPI GetSystemMSecCount(void);

#define WAVE_FORMAT_IEEE_FLOAT  3
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MK_FP(s, o) ((void __far *)(((DWORD)(s) << 16) | (WORD)(o)))

/* ---- devices ---- */
#define MAXDEV      16
#define MAXOPEN     12
#define REQBLK      2048        /* DOS block: request, device list, MIDI buffer */
#define RQ_DEVS     64
#define RQ_MIDI     1024
#define MIDICHUNK   1024

struct sdev {
    BYTE id, type, caps, insrcs, gone, ctl;
    DWORD rate;
    char name[32];
};

/* the DPMI 0300h call's real-mode register structure, WINUSB's order */
struct rmc {
    unsigned long edi, esi, ebp, rsv, ebx, edx, ecx, eax;
    unsigned short flags, es, ds, fs, gs, ip, cs, sp, ss;
};

static WORD reqsel, reqseg;         /* the request block: its selector, its segment */
static struct rdcu_apireq FAR *rq;
static struct rmc rmc;              /* the DPMI 0300h call's registers */
static int scanned, found;          /* RDCUDOS.SYS answered its installation check */
static int realmode;                /* Windows 3.0 real mode: INT 2Fh itself */
static BYTE mx;                     /* the DOS driver's multiplex id */

static struct sdev wouts[MAXDEV], wins[MAXDEV], mouts[MAXDEV], auxs[MAXDEV], mins[MAXDEV];
static int nwout, nwin, nmout, naux, nmin;

/* ---- open streams ---- */
#define WQLEN       64          /* DirectSound (emulated) and players queue many small buffers */
#define QAT(w, i)   ((w)->q[((w)->qh + (i)) % WQLEN])
struct wstream {
    BYTE used, dir, dev, gone, loopon;
    struct snd_wctl c;          /* the control state: started, paused, the controls owed (section 6.1) */
    WORD sid;
    WORD ringsel, ringseg;
    DWORD size;                 /* ring data bytes */
    WORD align;                 /* bytes per frame */
    DWORD rate;
    HWAVE hwave;
    DWORD cb, inst;
    WORD cbflags;
    /* Queue of the application's headers. Kept here: the MMSYSTEM of Windows 3.0 with
       Multimedia Extensions uses lpNext and reserved of WAVEHDR itself. */
    LPWAVEHDR q[WQLEN];
    DWORD qend[WQLEN];          /* playback: ring position where the buffer ends */
    BYTE qh, qn;                /* first entry, number of entries */
    BYTE cdone;                 /* playback: entries completely copied into the ring */
    signed char lsi;            /* entry that begins the loop, -1 none */
    DWORD curoff;               /* playback: bytes of entry cdone copied */
    DWORD loops;
    DWORD base;                 /* ring position of byte 0 */
    DWORD seen;                 /* the ring position the last tick saw */
    unsigned idle;              /* ticks it has stood while buffers waited (snd_stalled) */
    BYTE stalled;               /* ended for standing still: further buffers are refused */
    DWORD loopwr;               /* wr where the loop's pass began */
};

struct mstream {
    BYTE used, dev, status;
    BYTE err;                   /* the engine refused for good: later calls answer an error */
    HMIDI hmidi;
    DWORD cb, inst;
    WORD cbflags;
    struct snd_mq mq;           /* short messages waiting for the engine, in their order */
    LPMIDIHDR lh;               /* a long message's bytes still to send, NULL none */
    DWORD ldone;                /* of that message, the bytes the engine took */
};

#define MIQ         16          /* SysEx buffers queued by the application */
struct istream {                /* MIDI input */
    BYTE used, dev, started;
    DWORD owner;                /* the open's token, given back at its close; 0: none */
    HMIDI hmidi;
    DWORD cb, inst;
    WORD cbflags;
    DWORD t0;                   /* GetSystemMSecCount() at MIDM_START */
    BYTE st, need, have, insx;  /* message being collected, running status in st */
    BYTE msg[3];
    LPMIDIHDR q[MIQ];
    int qn;
};

static struct wstream ws[MAXOPEN];
static struct mstream ms[MAXOPEN];
static struct istream is[MAXOPEN];
static int nopen;
static UINT timer_id;
static struct snd_xact xact;        /* a call and the timer's service exclude each other */

/* ---------------------------------------------------------------- helpers */

static void fmemcpy(void FAR *d, const void FAR *s, WORD n)
{
    BYTE FAR *dd = d;
    const BYTE FAR *ss = s;
    while (n--) *dd++ = *ss++;
}

static void fmemset(void FAR *d, BYTE v, WORD n)
{
    BYTE FAR *dd = d;
    while (n--) *dd++ = v;
}

static void fstrncpy(char FAR *d, const char FAR *s, int n)
{
    while (--n > 0 && *s) *d++ = *s++;
    *d = 0;
}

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

/* ---------------------------------------------------------------- core API */

/* One call of the DOS driver, from the request's making to its answer's reading.
   The transaction gate is held throughout: the timer only tries the gate, so it
   cannot replace the arguments, the payload or the answer during the call (design
   record 0035, section 6). The status is 0 taken, 0xFFFF refused as busy or not
   delivered, else the driver's failure. */
static unsigned short api(WORD fn, DWORD a0, DWORD a1, DWORD a2, DWORD buf, DWORD len)
{
    WORD rseg = reqseg, m = ((WORD)mx << 8) | RDCU_AL_CALL, fail = 0;
    unsigned short st = 0xFFFF;
    if (!rq || !found) return RDCU_E_NOCORE;
    snd_xact_begin(&xact);
    fmemset(rq, 0, sizeof(*rq));
    rq->fn = fn;
    rq->status = 0xFFFF;
    rq->arg0 = a0;
    rq->arg1 = a1;
    rq->arg2 = a2;
    rq->buf = buf;
    rq->buflen = len;
    if (realmode) {
        _asm {
            push es
            mov ax, m
            mov es, rseg
            xor bx, bx
            int 2Fh
            pop es
        }
        st = rq->status;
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
            mov ax, 0300h               ; simulate a real mode INT 2Fh
            mov bx, 002Fh
            xor cx, cx
            int 31h
            sbb ax, ax                  ; carry: the call not made
            mov fail, ax
            pop di
            pop es
        }
        /* the call not delivered: answered as the busy refusal is, so that every
           caller asks again or keeps what it owns, and nothing is taken for done */
        if (!fail) st = rq->status;
    }
    snd_xact_end(&xact);
    return st;
}

/* a call asked again while the engine refuses it as busy, up to about a second, as
   the DOS tool asks its own (record 0024, E3); its answer, 0xFFFF if it stayed busy */
#define API_WAIT_MS 1000
static unsigned short api_wait(WORD fn, DWORD a0, DWORD a1, DWORD a2, DWORD buf, DWORD len)
{
    DWORD t0 = (DWORD)GetSystemMSecCount();
    unsigned short st;
    for (;;) {
        st = api(fn, a0, a1, a2, buf, len);
        if (snd_result(st) != SND_AGAIN) return st;
        if ((DWORD)GetSystemMSecCount() - t0 >= API_WAIT_MS) return st;
    }
}

/* finds RDCUDOS.SYS by its installation answer (design record 0007, section 3.1):
   INT 2Fh in real mode, DPMI 0300h in standard mode as record 0006's mouse driver
   does; the public block's signature and major version are checked. The request
   block goes in conventional memory, as WINUSB's does. */
static int pub_block(WORD sg, WORD off)
{
    WORD sel = sg, fail = 0;
    unsigned char FAR *p;
    if (!realmode) {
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
                mov ax, 0300h
                mov bx, 002Fh
                xor cx, cx
                int 31h
                sbb ax, ax
                mov fail, ax
                pop di
                pop es
            }
            if (fail) {
                fail = 0;
                continue;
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
            DWORD r = GlobalDosAlloc(REQBLK);
            if (!r) return;
            reqsel = LOWORD(r);
            reqseg = HIWORD(r);
            rq = MK_FP(reqsel, 0);
            found = 1;
            return;
        }
    }
}

#define RQBUF(off) (((DWORD)reqseg << 16) | (off))

static void add_dev(struct sdev *tab, int *n, struct rdcu_auddev FAR *d, const char *suffix)
{
    struct sdev *s;
    char FAR *p;
    int i = 0;
    if (*n >= MAXDEV) return;
    s = &tab[(*n)++];
    s->id = d->id;
    s->type = d->type;
    s->caps = d->caps;
    s->insrcs = d->insrcs;
    s->rate = d->rate;
    s->gone = d->gone;
    s->ctl = 0;
    s->name[0] = 'R';
    s->name[1] = 'D';
    s->name[2] = 'C';
    s->name[3] = ' ';
    p = d->name;
    for (i = 4; i < 31 && *p; i++) s->name[i] = *p++;
    if (suffix) {
        const char *q = suffix;
        if (i > 31 - lstrlen(suffix)) i = 31 - lstrlen(suffix);
        while (*q && i < 31) s->name[i++] = *q++;
    }
    s->name[i] = 0;
}

static void set_name(struct sdev *s, const char *name)
{
    fstrncpy(s->name, name, 32);
}

static void scan(void);

/* finds the entry of device id in tab; ctl 1 = the synthesizer */
static struct sdev *find_dev(struct sdev *tab, int n, int id, int ctl)
{
    int i;
    for (i = 0; i < n; i++)
        if (tab[i].ctl == ctl && (ctl == 1 || tab[i].id == id)) return &tab[i];
    return NULL;
}

/* MMSYSTEM counts the devices of a driver only when it loads the driver. USB audio devices
   plugged in later take one of these reserved entries; an entry that is not connected
   fails to open, so WAVE_MAPPER and sndPlaySound move on to the next device. Task 8.5's
   reserved places are WINUSB's two (design record 0035, section 6). */
#define USBSLOTS    2
#define NOID        0xFF

static void placeholder(struct sdev *tab, int *n, const char *name, int num, int ctl)
{
    struct sdev *e;
    if (*n >= MAXDEV) return;
    e = &tab[(*n)++];
    fmemset(e, 0, sizeof(*e));
    e->id = NOID;
    e->gone = 1;
    e->ctl = (BYTE)ctl;
    e->type = 3;
    e->caps = RDCU_AC_OUT | RDCU_AC_IN;
    e->rate = 48000;
    wsprintf(e->name, num ? "%s %d" : "%s", (LPSTR)name, num);
}

static void reserve_usb(void)
{
    int i, have;
    if (!found) return;
    for (i = have = 0; i < nwout; i++) have += wouts[i].id != NOID;
    for (i = have; i < USBSLOTS; i++) placeholder(wouts, &nwout, "RDC USB Audio", i + 1, 0);
    for (i = have = 0; i < nwin; i++) have += wins[i].id != NOID;
    for (i = have; i < USBSLOTS; i++) placeholder(wins, &nwin, "RDC USB Audio In", i + 1, 0);
    for (i = have = 0; i < nmout; i++) have += mouts[i].ctl == 0 && mouts[i].id != NOID;
    for (i = have; i < USBSLOTS; i++) placeholder(mouts, &nmout, "RDC USB MIDI", i + 1, 0);
    for (i = have = 0; i < nmin; i++) have += mins[i].id != NOID;
    for (i = have; i < USBSLOTS; i++) placeholder(mins, &nmin, "RDC USB MIDI In", i + 1, 0);
    for (i = have = 0; i < nmout; i++) have += mouts[i].ctl == 1;
    if (!have) placeholder(mouts, &nmout, "RDC USB GM Synth", 0, 1);
}

/* entry for device d: the known one, else a new one while the driver loads, else a
   free reserved entry */
static struct sdev *bind_dev(struct sdev *tab, int *n, struct rdcu_auddev FAR *d, const char *suffix,
                             int loading)
{
    struct sdev *e = find_dev(tab, *n, d->id, 0);
    int i;
    if (e) return e;
    if (loading) {
        add_dev(tab, n, d, suffix);
        return NULL;
    }
    for (i = 0; i < *n; i++)
        if (tab[i].ctl == 0 && tab[i].id == NOID) break;
    if (i == *n)
        for (i = 0; i < *n; i++)
            if (tab[i].ctl == 0 && tab[i].gone) break;
    if (i == *n) return NULL;
    tab[i].id = d->id;
    tab[i].type = d->type;
    tab[i].caps = d->caps;
    tab[i].insrcs = d->insrcs;
    tab[i].rate = d->rate;
    return &tab[i];
}

/* The settings Windows keeps in 386 enhanced mode (design record 0035,
   section 15): the DOS driver, which keeps them otherwise, is not asked then.
   The devices a list showed present, and a bit for each already set: a device
   is set once when it comes, and again when it comes back. */
static struct { WORD vid, pid; BYTE id; } seen[MAXDEV];
static int nseen, listed;
static WORD done_ids;

static void seen_note(BYTE id, WORD vid, WORD pid)
{
    if (nseen < MAXDEV) {
        seen[nseen].id = id;
        seen[nseen].vid = vid;
        seen[nseen].pid = pid;
        nseen++;
    }
}

static void restore(void)
{
    char key[SINI_KEY_BYTES], text[SINI_VALUE_BYTES];
    unsigned long value;
    WORD present = 0;
    int i, c, busy;

    /* a list the driver did not answer says nothing of who left */
    if (!listed || !(GetWinFlags() & WF_ENHANCED)) return;
    for (i = 0; i < nseen; i++) {
        WORD bit = (WORD)(1 << (seen[i].id & 15));

        present |= bit;
        if (done_ids & bit) continue;
        busy = 0;
        for (c = 0; c < SINI_CTLS; c++) {
            sini_key(key, seen[i].vid, seen[i].pid, c);
            GetPrivateProfileString(SINI_SECTION, key, "", text, sizeof(text), SINI_FILE);
            /* not delivered counts as busy (snd_result) */
            if (sini_parse(text, c, &value) &&
                snd_result(api_wait(RDCU_FN_AUD_MIX, seen[i].id, sini_ctl(c) | RDCU_AUD_SET,
                                    value, 0, 0)) == SND_AGAIN)
                busy = 1;
        }
        /* a setting the driver was too busy for is set at the next list, so
           that a device is not left at its loudest */
        if (!busy) done_ids |= bit;
    }
    done_ids &= present;
}

/* Device list of the DOS driver: adds the devices found while the driver loads, later
   binds devices plugged in to reserved entries and updates the removed state. Entries are
   never taken away, so the device numbers MMSYSTEM gives out stay valid. */
static void merge(int loading)
{
    int nd, i, synth = 0;
    struct rdcu_auddev FAR *d;
    struct sdev *e;
    if (!found) return;
    /* the answer and the list it holds are read under the one gate: the timer
       cannot replace either while it is walked */
    snd_xact_begin(&xact);
    if (api(RDCU_FN_AUD_DEVS, 0, 0, 0, RQBUF(RQ_DEVS), REQBLK - RQ_DEVS - 64)) {
        snd_xact_end(&xact);
        return;
    }
    listed = 1;
    nd = (int)snd_devcount(rq->retlen, REQBLK - RQ_DEVS - 64);
    d = MK_FP(reqsel, RQ_DEVS);
    for (i = 0; i < nmout; i++)
        if (mouts[i].ctl == 1) mouts[i].gone = 1;
    for (i = 0; i < nd; i++, d++) {
        if (!d->gone) seen_note(d->id, d->vid, d->pid);
        if ((d->caps & RDCU_AC_OUT) && (e = bind_dev(wouts, &nwout, d, NULL, loading)) != NULL) e->gone = d->gone;
        if ((d->caps & RDCU_AC_IN) && (e = bind_dev(wins, &nwin, d, NULL, loading)) != NULL) e->gone = d->gone;
        if ((d->caps & RDCU_AC_MIDI) && (e = bind_dev(mouts, &nmout, d, " MIDI", loading)) != NULL) e->gone = d->gone;
        if ((d->caps & RDCU_AC_MIDIIN) && (e = bind_dev(mins, &nmin, d, " MIDI In", loading)) != NULL) e->gone = d->gone;
        if ((d->caps & RDCU_AC_SYNTH) && !d->gone && !synth) {
            /* the synthesizer plays on the first present device */
            synth = 1;
            if ((e = find_dev(mouts, nmout, d->id, 1)) == NULL && loading && nmout < MAXDEV) {
                add_dev(mouts, &nmout, d, NULL);
                e = &mouts[nmout - 1];
                set_name(e, "RDC USB GM Synth");
                e->ctl = 1;
            }
            if (e) {
                e->id = d->id;
                e->gone = 0;
            }
        }
        if (loading && (d->caps & RDCU_AC_OUT)) {
            /* the volumes Windows' own programs set (record 0035, section 6: auxiliary
               volumes): WINUSB's aux entries were its WINAUDIO devices' only, so a USB
               device had none here */
            if (naux < MAXDEV) {
                add_dev(auxs, &naux, d, NULL);
                set_name(&auxs[naux - 1], "RDC USB Volume");
                auxs[naux - 1].ctl = RDCU_MX_MASTER;
            }
            if ((d->insrcs & RDCU_AS_CD) && naux < MAXDEV) {
                add_dev(auxs, &naux, d, NULL);
                set_name(&auxs[naux - 1], "RDC USB CD");
                auxs[naux - 1].ctl = RDCU_MX_CD;
            }
            if ((d->insrcs & RDCU_AS_LINE) && naux < MAXDEV) {
                add_dev(auxs, &naux, d, NULL);
                set_name(&auxs[naux - 1], "RDC USB Line");
                auxs[naux - 1].ctl = RDCU_MX_LINE;
            }
        }
    }
    snd_xact_end(&xact);
}

/* device list again (GETNUMDEVS): picks up USB audio devices plugged in or removed */
static void rescan(void)
{
    scan();
    if (snd_xact_held(&xact)) return;
    nseen = listed = 0;
    snd_xact_begin(&xact);
    merge(0);
    snd_xact_end(&xact);
    restore();
}

static void scan(void)
{
    if (scanned) return;
    scanned = 1;
    find_core();
    if (!found) return;
    nseen = listed = 0;
    merge(1);
    reserve_usb();
    restore();
}

/* ---------------------------------------------------------------- timer */

static void wave_service(struct wstream *w);
static void midiin_service(struct istream *m);
static void midi_service(struct mstream *m);

void CALLBACK __loadds TimerProc(UINT id, UINT msg, DWORD user, DWORD d1, DWORD d2)
{
    int i;
    (void)id; (void)msg; (void)user; (void)d1; (void)d2;
    /* the timer only takes a gate nobody holds: a call of the DOS driver is never
       interrupted with its request half made (design record 0035, section 6) */
    if (!snd_xact_try(&xact)) return;
    for (i = 0; i < MAXOPEN; i++)
        if (ws[i].used) wave_service(&ws[i]);
    for (i = 0; i < MAXOPEN; i++)
        if (ms[i].used) midi_service(&ms[i]);
    for (i = 0; i < MAXOPEN; i++)
        if (is[i].used) midiin_service(&is[i]);
    snd_xact_end(&xact);
}

static void opened(void)
{
    if (nopen++ == 0 && !timer_id) {
        timeBeginPeriod(10);
        timer_id = timeSetEvent(10, 5, (LPTIMECALLBACK)TimerProc, 0, TIME_PERIODIC);
    }
}

static void closed(void)
{
    if (--nopen == 0 && timer_id) {
        timeKillEvent(timer_id);
        timeEndPeriod(10);
        timer_id = 0;
    }
}

/* ---------------------------------------------------------------- wave */

static void callback(struct wstream *w, UINT msg, DWORD p1)
{
    if (w->cbflags) DriverCallback(w->cb, w->cbflags, (HANDLE)w->hwave, msg, w->inst, p1, 0);
}

/* buffers above 64K (sndPlaySound passes a whole WAV file) are huge: their selectors are
   tiled, __AHINCR apart */
static WORD ahincr = 8;

static BYTE FAR *hptr(const void FAR *base, DWORD off)
{
    DWORD o = (DWORD)OFFSETOF(base) + off;
    return (BYTE FAR *)MK_FP(SELECTOROF(base) + (WORD)(o >> 16) * ahincr, (WORD)o);
}

/* bytes from base + off to the end of that 64K tile */
static DWORD tile_left(const void FAR *base, DWORD off)
{
    return 0x10000UL - (WORD)((DWORD)OFFSETOF(base) + off);
}

/* n bytes between the ring and an application's buffer, cut where the buffer
   passes a 64K tile. The cut is not on a frame: the ring's counter moves only by
   the whole n, which is in frames, or the engine ends the stream. */
static void huge_copy(BYTE FAR *ring, const void FAR *base, DWORD off, WORD n, int to_buffer)
{
    WORD m;
    for (; n; n -= m, off += m, ring += m) {
        m = (WORD)MIN((DWORD)n, tile_left(base, off));
        if (to_buffer) fmemcpy(hptr(base, off), ring, m);
        else fmemcpy(ring, hptr(base, off), m);
    }
}

static struct rdcu_ring FAR *ringp(struct wstream *w)
{
    return MK_FP(w->ringsel, 0);
}

/* removes the first queue entry */
static LPWAVEHDR qpop(struct wstream *w)
{
    LPWAVEHDR h = w->q[w->qh];
    w->qh = (BYTE)((w->qh + 1) % WQLEN);
    w->qn--;
    if (w->cdone) w->cdone--;
    if (w->lsi >= 0) w->lsi--;
    h->dwFlags &= ~WHDR_INQUEUE;
    h->dwFlags |= WHDR_DONE;
    return h;
}

/* the buffer just queued taken back when the engine refused to start for good
   (WODM_WRITE): it is the queue's last entry, and nothing of it has been returned
   to the application, which is told the write failed */
static void qdrop(struct wstream *w, LPWAVEHDR h)
{
    if (!w->qn || w->q[(w->qh + w->qn - 1) % WQLEN] != h) return;
    w->qn--;
    if (w->cdone > w->qn) w->cdone = w->qn;
    if (w->cdone == w->qn) w->curoff = 0;
    if (w->lsi >= (signed char)w->qn) {
        w->lsi = -1;
        w->loopon = 0;
    }
    h->dwFlags &= ~WHDR_INQUEUE;
}

/* playback: copy queued data into the ring, the counter written once after the data */
static void out_fill(struct wstream *w)
{
    struct rdcu_ring FAR *r = ringp(w);
    BYTE FAR *data = (BYTE FAR *)r + 32;
    DWORD wr;
    if (w->gone) return;
    wr = rd32(&r->wr);
    while (w->cdone < w->qn) {
        int i = w->cdone;
        LPWAVEHDR h = QAT(w, i);
        DWORD left = h->dwBufferLength - w->curoff, space = w->size - (wr - rd32(&r->rd));
        WORD n, off;
        if (h->dwFlags & WHDR_BEGINLOOP && w->curoff == 0 && w->lsi < 0) {
            w->lsi = (signed char)i;
            w->loops = h->dwLoops;
            w->loopwr = wr;
            w->loopon = w->loops > 1;
        }
        if (!left) {
            w->qend[(w->qh + i) % WQLEN] = wr;      /* fully queued: done when played up to here */
            w->curoff = 0;
            if ((h->dwFlags & WHDR_ENDLOOP) && w->lsi >= 0) {
                /* a pass that gave the ring nothing is not repeated: it would
                   go round here for the whole count */
                if (w->loops > 1 && wr != w->loopwr) {
                    w->loopwr = wr;
                    w->loops--;
                    w->cdone = (BYTE)w->lsi;
                    if (w->loops == 1) w->loopon = 0;
                    continue;
                }
                w->lsi = -1;
                w->loopon = 0;
            }
            w->cdone++;
            continue;
        }
        if (space < w->align) break;
        off = (WORD)(wr % w->size);
        n = (WORD)MIN(left, space);
        if (n > w->size - off) n = (WORD)(w->size - off);
        if (n > 0x8000) n = 0x8000;
        n -= n % w->align;
        if (!n) {
            if (left >= w->align) break;
            w->curoff += left;          /* a part of a frame at the end is not played */
            continue;
        }
        huge_copy(data + off, h->lpData, w->curoff, n, 0);
        w->curoff += n;
        wr += n;
    }
    wr32(&r->wr, wr);
}

static void out_done(struct wstream *w)
{
    struct rdcu_ring FAR *r = ringp(w);
    if (r->flags & RDCU_RF_GONE) w->gone = 1;
    if (w->gone && (w->cdone < w->qn || w->loopon)) {
        /* removed device: everything is "played" */
        w->cdone = w->qn;
        w->curoff = 0;
        w->loopon = 0;
    }
    while (w->cdone) {
        if (w->loopon && w->lsi == 0) break;
        /* rsv[0]: the engine's mark of what the device has taken (rdcuapi.h) */
        if (!w->gone && !snd_buf_done(rd32(&r->pos), rd32(&r->rsv[0]), w->qend[w->qh], w->qn > 1)) break;
        callback(w, WOM_DONE, (DWORD)qpop(w));
    }
}

/* recording: move captured data into the application's buffers, the counter
   written once after the data is out of the ring */
static void in_take(struct wstream *w)
{
    struct rdcu_ring FAR *r = ringp(w);
    BYTE FAR *data = (BYTE FAR *)r + 32;
    DWORD rd = rd32(&r->rd);
    if (r->flags & RDCU_RF_GONE) w->gone = 1;
    while (w->qn) {
        LPWAVEHDR h = QAT(w, 0);
        DWORD avail = rd32(&r->wr) - rd, room = h->dwBufferLength - h->dwBytesRecorded;
        WORD n, off;
        if (room && avail) {
            off = (WORD)(rd % w->size);
            n = (WORD)MIN(avail, room);
            if (n > w->size - off) n = (WORD)(w->size - off);
            if (n > 0x8000) n = 0x8000;
            n -= n % w->align;
            if (n) {
                huge_copy(data + off, h->lpData, h->dwBytesRecorded, n, 1);
                h->dwBytesRecorded += n;
                rd += n;
                continue;
            }
        }
        /* a buffer with no room for a whole frame is full */
        if (room >= w->align && !w->gone) break;
        callback(w, WIM_DATA, (DWORD)qpop(w));
    }
    wr32(&r->rd, rd);
}

/* the stream's service from the timer: a control or reset the engine refused as
   busy is asked again first, so that a start refused once is not lost (design
   record 0035, section 6); a refusal for good ends the stream as a removed device
   does, and its buffers are returned */
static unsigned short wave_send(void *c, int cmd)
{
    struct wstream *w = c;
    return api(RDCU_FN_AUD_CTL, w->sid, (DWORD)cmd, 0, 0, 0);
}

static void wave_service(struct wstream *w)
{
    int f = snd_w_tick(&w->c, &w->gone, wave_send, w);
    if (f & SND_TK_RESET) w->base = w->dir ? rd32(&ringp(w)->wr) : rd32(&ringp(w)->rd);
    if (w->dir) {
        /* a device gone ends the take: every buffer still queued is returned */
        if (snd_w_taking(&w->c, w->gone)) in_take(w);
    } else {
        if (snd_wave_fill(w->c.preset)) out_fill(w);
        out_done(w);
        /* playback starts of its own accord once there is data: a start the engine
           refused is asked again at the next tick */
        snd_w_autostart(&w->c, w->gone, w->qn);
    }
    if (snd_stalled(&w->idle, &w->seen, rd32(&ringp(w)->pos),
                    w->qn && !w->gone && !w->c.paused &&
                    /* playback that played all it was given waits for the program */
                    (w->dir ? w->c.started || w->c.pctl == SND_CTL_START
                            : rd32(&ringp(w)->wr) != rd32(&ringp(w)->pos)))) {
        w->gone = w->stalled = 1;
    }
    /* the engine must not go on behind the program: the reset is asked until taken */
    if (w->stalled == 1 && snd_result(wave_send(w, SND_CTL_RESET)) != SND_AGAIN) w->stalled = 2;
}

static DWORD wave_open(int dir, struct sdev *dev, LPWAVEOPENDESC od, DWORD flags, DWORD FAR *user)
{
    struct wstream *w = NULL;
    const WAVEFORMAT FAR *f = od->lpFormat;
    WORD bits;
    DWORD size, r;
    unsigned short st;
    int i;
    if (dev->gone) return MMSYSERR_NODRIVER;
    bits = ((const PCMWAVEFORMAT FAR *)f)->wBitsPerSample;
    if (!snd_format_ok(f->wFormatTag, bits, f->nChannels, f->nSamplesPerSec, f->nBlockAlign))
        return WAVERR_BADFORMAT;
    if (flags & WAVE_FORMAT_QUERY) return MMSYSERR_NOERROR;
    for (i = 0; i < MAXOPEN; i++)
        if (!ws[i].used) {
            w = &ws[i];
            break;
        }
    if (!w) return MMSYSERR_ALLOCATED;
    fmemset(w, 0, sizeof(*w));
    w->lsi = -1;
    w->align = f->nBlockAlign;
    w->rate = f->nSamplesPerSec;
    /* ring: about 250 ms, 8..60 KB */
    size = snd_ring_size(f->nSamplesPerSec, f->nBlockAlign);
    r = GlobalDosAlloc(size + 32);
    if (!r) return MMSYSERR_NOMEM;
    w->ringsel = LOWORD(r);
    w->ringseg = HIWORD(r);
    w->size = size;
    fmemset(MK_FP(w->ringsel, 0), 0, 32);
    ringp(w)->magic = RDCU_RING_MAGIC;
    ringp(w)->size = size;
    /* the open asked again while the engine is busy, and its answer's stream number
       read under the same gate: the timer cannot replace the answer's block */
    snd_xact_begin(&xact);
    st = api_wait(RDCU_FN_AUD_OPEN, (DWORD)dev->id | ((DWORD)dir << 8), f->nSamplesPerSec,
                  (DWORD)bits | ((DWORD)f->nChannels << 8) | (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ? 0x10000L : 0),
                  (DWORD)w->ringseg << 16, size + 32);
    if (st) {
        snd_xact_end(&xact);
        GlobalDosFree(w->ringsel);
        return snd_result(st) == SND_AGAIN ? MMSYSERR_ALLOCATED : MMSYSERR_ERROR;
    }
    w->sid = (WORD)rq->retlen;
    snd_xact_end(&xact);
    w->dir = (BYTE)dir;
    w->dev = dev->id;
    w->hwave = od->hWave;
    w->cb = od->dwCallback;
    w->inst = od->dwInstance;
    w->cbflags = HIWORD(flags) & DCB_TYPEMASK;
    w->used = 1;
    *user = (DWORD)(WORD)(w - ws) + 1;
    opened();
    callback(w, dir ? WIM_OPEN : WOM_OPEN, 0);
    return MMSYSERR_NOERROR;
}

static struct wstream *wfrom(DWORD user, int dir)
{
    if (!user || user > MAXOPEN || !ws[(WORD)user - 1].used || ws[(WORD)user - 1].dir != dir) return NULL;
    return &ws[(WORD)user - 1];
}

/* an operation of the application on the stream, decided by the control state
   machine (design record 0035, section 6.1) and asked of the engine under the
   gate; a refusal for good has made the stream gone. Returns the machine's answer:
   snd_result's value of the call made, or SND_NOCALL. */
static int wave_op(struct wstream *w, int op)
{
    int r;
    snd_xact_begin(&xact);
    r = snd_w_op(&w->c, &w->gone, op, wave_send, w);
    snd_xact_end(&xact);
    return r;
}

/* reset: return every buffer. A reset the engine refused as busy is asked again
   by the timer, and the ring's position is taken from the engine's counters only
   once it was taken, so that no data before it counts as played */
static void wave_reset(struct wstream *w)
{
    struct rdcu_ring FAR *r = ringp(w);
    int st;
    snd_xact_begin(&xact);
    w->idle = 0;
    st = wave_op(w, SND_OP_RESET);
    if (w->dir) in_take(w);
    while (w->qn) callback(w, w->dir ? WIM_DATA : WOM_DONE, (DWORD)qpop(w));
    w->cdone = 0;
    w->curoff = 0;
    w->lsi = -1;
    w->loopon = 0;
    if (st == SND_TAKEN) w->base = w->dir ? rd32(&r->wr) : rd32(&r->rd);
    snd_xact_end(&xact);
}

static DWORD wave_close(struct wstream *w)
{
    unsigned short st;
    if (w->qn) return WAVERR_STILLPLAYING;
    /* the engine is asked again while it is busy, and the ring freed only once it
       took the close (design record 0035, A4's rule); a ring it never let go is
       detached by its header and kept, never freed */
    snd_xact_begin(&xact);
    st = api_wait(RDCU_FN_AUD_CTL, w->sid, RDCU_AC_CLOSE, 0, 0, 0);
    if (snd_result(st) == SND_TAKEN) {
        GlobalDosFree(w->ringsel);
    } else {
        ringp(w)->magic = 0;
        ringp(w)->size = 0;
    }
    w->used = 0;
    snd_xact_end(&xact);
    callback(w, w->dir ? WIM_CLOSE : WOM_CLOSE, 0);
    closed();
    return MMSYSERR_NOERROR;
}

/* Buffers are used at interrupt time (timer callback): the header and the data are page
   locked here. The MMSYSTEM of Windows 3.0 with Multimedia Extensions does not do that for
   the driver, and a page fault at interrupt time stops Windows. */
static DWORD wave_prepare(LPWAVEHDR h, int lock)
{
    if (lock) {
        if (h->dwFlags & WHDR_PREPARED) return MMSYSERR_NOERROR;
        GlobalPageLock((HGLOBAL)(WORD)((DWORD)(void FAR *)(h) >> 16));
        GlobalPageLock((HGLOBAL)(WORD)((DWORD)(void FAR *)(h->lpData) >> 16));
        h->dwFlags |= WHDR_PREPARED;
    } else {
        if (h->dwFlags & WHDR_INQUEUE) return WAVERR_STILLPLAYING;
        if (!(h->dwFlags & WHDR_PREPARED)) return MMSYSERR_NOERROR;
        GlobalPageUnlock((HGLOBAL)(WORD)((DWORD)(void FAR *)(h->lpData) >> 16));
        GlobalPageUnlock((HGLOBAL)(WORD)((DWORD)(void FAR *)(h) >> 16));
        h->dwFlags &= ~WHDR_PREPARED;
    }
    return MMSYSERR_NOERROR;
}

static int queue(struct wstream *w, LPWAVEHDR h)
{
    int r = 0;
    snd_xact_begin(&xact);
    if (w->qn >= WQLEN) {
        r = -1;
    } else {
        h->dwFlags &= ~WHDR_DONE;
        h->dwFlags |= WHDR_INQUEUE;
        w->q[(w->qh + w->qn) % WQLEN] = h;
        w->qn++;
    }
    snd_xact_end(&xact);
    return r;
}

static DWORD getpos(struct wstream *w, MMTIME FAR *t, DWORD size)
{
    struct rdcu_ring FAR *r = ringp(w);
    DWORD b = rd32(&r->pos) - w->base;
    unsigned long v;
    int ty;
    if (size < 6) return MMSYSERR_INVALPARAM;
    ty = snd_position(t->wType, b, w->align, w->rate, &v);
    t->wType = (WORD)ty;
    if (ty == SND_T_BYTES) t->u.cb = v;
    else if (ty == SND_T_MS) t->u.ms = v;
    else t->u.sample = v;
    return MMSYSERR_NOERROR;
}

/* a volume asked or set: the DOS driver keeps the record of its own (design record
   0035, section 5), so nothing is saved here; the sound programs write the file */
static DWORD vol_get(struct sdev *d, int ctl, DWORD FAR *v)
{
    unsigned short st;
    /* the answer's value is read under the same gate as the call that gave it */
    snd_xact_begin(&xact);
    st = api_wait(RDCU_FN_AUD_MIX, d->id, (DWORD)ctl, 0, 0, 0);
    if (st) {
        snd_xact_end(&xact);
        return MMSYSERR_ERROR;
    }
    *v = rq->retlen;
    snd_xact_end(&xact);
    return MMSYSERR_NOERROR;
}

static DWORD vol_set(struct sdev *d, int ctl, DWORD v)
{
    if (api_wait(RDCU_FN_AUD_MIX, d->id, (DWORD)ctl | RDCU_AUD_SET, v, 0, 0)) return MMSYSERR_ERROR;
    return MMSYSERR_NOERROR;
}

/* ---------------------------------------------------------------- messages */

/* GETDEVCAPS answer into dwParam1, held to the caller's size in dwParam2 */
static void caps_out(DWORD p1, DWORD p2, const void *c, WORD n)
{
    fmemcpy((void FAR *)p1, c, (WORD)MIN(p2, n));
}

DWORD CALLBACK __loadds wodMessage(UINT id, UINT msg, DWORD user, DWORD p1, DWORD p2)
{
    struct wstream *w;
    scan();
    if (msg == WODM_GETNUMDEVS || msg == WODM_OPEN || msg == WODM_GETDEVCAPS) rescan();
    if (msg == WODM_GETNUMDEVS) return nwout;
    if ((msg == WODM_GETDEVCAPS || msg == WODM_OPEN || msg == WODM_GETVOLUME || msg == WODM_SETVOLUME) &&
        id >= (UINT)nwout) return MMSYSERR_BADDEVICEID;
    switch (msg) {
    case WODM_GETDEVCAPS:
    {
        WAVEOUTCAPS c;
        fmemset(&c, 0, sizeof(c));
        c.wMid = 0x6033;
        c.wPid = (WORD)(0x10 + wouts[id].type);
        c.vDriverVersion = 0x0120;
        fstrncpy(c.szPname, wouts[id].name, MAXPNAMELEN);
        c.dwFormats = 0x0FFF;
        c.wChannels = 2;
        c.dwSupport = WAVECAPS_VOLUME | WAVECAPS_LRVOLUME | 0x0020;    /* WAVECAPS_SAMPLEACCURATE */
        caps_out(p1, p2, &c, sizeof(c));
        return MMSYSERR_NOERROR;
    }
    case WODM_OPEN:
        return wave_open(0, &wouts[id], (LPWAVEOPENDESC)p1, p2, (DWORD FAR *)user);
    case WODM_GETVOLUME:
        return vol_get(&wouts[id], RDCU_MX_WAVE, (DWORD FAR *)p1);
    case WODM_SETVOLUME:
        return vol_set(&wouts[id], RDCU_MX_WAVE, p1);
    }
    if (!(w = wfrom(user, 0))) return MMSYSERR_INVALHANDLE;
    switch (msg) {
    case WODM_CLOSE:
        return wave_close(w);
    case WODM_PREPARE:
    case WODM_UNPREPARE:
        return wave_prepare((LPWAVEHDR)p1, msg == WODM_PREPARE);
    case WODM_WRITE:
    {
        LPWAVEHDR h = (LPWAVEHDR)p1;
        if (!(h->dwFlags & WHDR_PREPARED)) return WAVERR_UNPREPARED;
        if (w->stalled) return MMSYSERR_ERROR;
        if (h->dwFlags & WHDR_INQUEUE) return WAVERR_STILLPLAYING;
        if (h->dwBufferLength && h->dwBufferLength < w->align) return MMSYSERR_INVALPARAM;
        if (queue(w, h)) return MMSYSERR_NOMEM;
        snd_xact_begin(&xact);
        if (snd_wave_fill(w->c.preset)) out_fill(w);
        /* the stream starts on its first data; a start the engine refused as busy
           is asked again by the timer, and started stays 0 until it was taken */
        if (wave_op(w, SND_OP_DATA) == SND_FAILED) {
            /* refused for good: the buffer is taken back and the application
               told, and the stream ends as a removed device's */
            qdrop(w, h);
            snd_xact_end(&xact);
            return MMSYSERR_ERROR;
        }
        snd_xact_end(&xact);
        return MMSYSERR_NOERROR;
    }
    case WODM_PAUSE:
    {
        /* a pause supersedes a START still waiting: the timer must not begin
           play after the application was told the pause was accepted */
        if (wave_op(w, SND_OP_PAUSE) == SND_FAILED) return MMSYSERR_ERROR;
        return MMSYSERR_NOERROR;
    }
    case WODM_RESTART:
        if (wave_op(w, SND_OP_RESTART) == SND_FAILED) return MMSYSERR_ERROR;
        return MMSYSERR_NOERROR;
    case WODM_RESET:
        wave_reset(w);
        return MMSYSERR_NOERROR;
    case WODM_BREAKLOOP:
        snd_xact_begin(&xact);
        if (w->lsi >= 0) {
            w->loops = 1;
            w->loopon = 0;
        }
        snd_xact_end(&xact);
        return MMSYSERR_NOERROR;
    case WODM_GETPOS:
        return getpos(w, (MMTIME FAR *)p1, p2);
    }
    return MMSYSERR_NOTSUPPORTED;
}

DWORD CALLBACK __loadds widMessage(UINT id, UINT msg, DWORD user, DWORD p1, DWORD p2)
{
    struct wstream *w;
    scan();
    if (msg == WIDM_GETNUMDEVS || msg == WIDM_OPEN || msg == WIDM_GETDEVCAPS) rescan();
    if (msg == WIDM_GETNUMDEVS) return nwin;
    if ((msg == WIDM_GETDEVCAPS || msg == WIDM_OPEN) && id >= (UINT)nwin) return MMSYSERR_BADDEVICEID;
    switch (msg) {
    case WIDM_GETDEVCAPS:
    {
        WAVEINCAPS c;
        fmemset(&c, 0, sizeof(c));
        c.wMid = 0x6033;
        c.wPid = (WORD)(0x20 + wins[id].type);
        c.vDriverVersion = 0x0120;
        fstrncpy(c.szPname, wins[id].name, MAXPNAMELEN);
        c.dwFormats = 0x0FFF;
        c.wChannels = 2;
        caps_out(p1, p2, &c, sizeof(c));
        return MMSYSERR_NOERROR;
    }
    case WIDM_OPEN:
        return wave_open(1, &wins[id], (LPWAVEOPENDESC)p1, p2, (DWORD FAR *)user);
    }
    if (!(w = wfrom(user, 1))) return MMSYSERR_INVALHANDLE;
    switch (msg) {
    case WIDM_CLOSE:
        return wave_close(w);
    case WIDM_PREPARE:
    case WIDM_UNPREPARE:
        return wave_prepare((LPWAVEHDR)p1, msg == WIDM_PREPARE);
    case WIDM_ADDBUFFER:
    {
        LPWAVEHDR h = (LPWAVEHDR)p1;
        if (!(h->dwFlags & WHDR_PREPARED)) return WAVERR_UNPREPARED;
        if (w->stalled) return MMSYSERR_ERROR;
        if (h->dwBufferLength < w->align) return MMSYSERR_INVALPARAM;   /* no frame fits it */
        if (h->dwFlags & WHDR_INQUEUE) return WAVERR_STILLPLAYING;
        if (!h->dwBufferLength) return MMSYSERR_INVALPARAM;    /* no room for a byte of audio */
        h->dwBytesRecorded = 0;
        if (queue(w, h)) return MMSYSERR_NOMEM;
        return MMSYSERR_NOERROR;
    }
    case WIDM_START:
    {
        struct rdcu_ring FAR *r = ringp(w);
        int st;
        if (w->stalled) return MMSYSERR_ERROR;
        snd_xact_begin(&xact);
        st = wave_op(w, SND_OP_START);          /* the timer asks again while it was busy */
        if (st != SND_NOCALL && !rd32(&r->pos)) w->base = rd32(&r->wr);
        snd_xact_end(&xact);
        if (st == SND_FAILED) return MMSYSERR_ERROR;
        return MMSYSERR_NOERROR;
    }
    case WIDM_STOP:
    {
        int st;
        snd_xact_begin(&xact);
        /* a stop supersedes a START still waiting, as a pause does for playback */
        st = wave_op(w, SND_OP_STOP);
        if (st != SND_NOCALL) {
            in_take(w);
            if (w->qn && QAT(w, 0)->dwBytesRecorded)    /* the current buffer is returned */
                callback(w, WIM_DATA, (DWORD)qpop(w));
        }
        snd_xact_end(&xact);
        if (st == SND_FAILED) return MMSYSERR_ERROR;
        return MMSYSERR_NOERROR;
    }
    case WIDM_RESET:
        wave_reset(w);
        return MMSYSERR_NOERROR;
    case WIDM_GETPOS:
        return getpos(w, (MMTIME FAR *)p1, p2);
    }
    return MMSYSERR_NOTSUPPORTED;
}

/* ---------------------------------------------------------------- MIDI */

static void mcallback(struct mstream *m, UINT msg, DWORD p1)
{
    if (m->cbflags) DriverCallback(m->cb, m->cbflags, (HANDLE)m->hmidi, msg, m->inst, p1, 0);
}

/* the short messages waiting for the engine are sent in their order, each kept at
   the queue's head while the engine is busy (rdcusndd.c's snd_mq_flush) */
static unsigned short mq_send(void *c, unsigned long msg)
{
    struct mstream *m = c;
    return api(RDCU_FN_AUD_MIDI, m->dev, msg, 0, 0, 0);
}

/* the long message in hand goes back to the application as done once every byte was
   taken, or once the engine refused the rest for good (a removed device, Windows'
   start): the application is not left waiting for a message that will never play */
static void midi_done(struct mstream *m)
{
    LPMIDIHDR h = m->lh;
    if (!h) return;
    m->lh = NULL;
    m->ldone = 0;
    m->status = 0;                      /* a long message ends the running status */
    h->dwFlags = (h->dwFlags & ~MHDR_INQUEUE) | MHDR_DONE;
    mcallback(m, MOM_DONE, (DWORD)h);
}

/* everything still owed on the stream dropped, as a reset does: the long message
   returned as done and the short messages let go */
static void midi_abandon(struct mstream *m)
{
    if (m->lh) midi_done(m);
    m->mq.h = 0;
    m->mq.n = 0;
    m->mq.ahead = 0;
}

/* one chunk of the long message in hand into the request block and to the engine;
   its bytes are counted only when the engine took the call, so a refused chunk is
   sent again whole and the message is never advanced past a gap */
static unsigned short midi_chunk(struct mstream *m)
{
    LPMIDIHDR h;
    DWORD done;
    WORD n;
    unsigned short st;
    snd_xact_begin(&xact);
    h = m->lh;
    done = m->ldone;
    if (!snd_midi_more(h, done, h ? h->dwBufferLength : 0)) {
        snd_xact_end(&xact);
        return 0;
    }
    n = (WORD)MIN(h->dwBufferLength - done, MIDICHUNK);
    if (n > tile_left(h->lpData, done)) n = (WORD)tile_left(h->lpData, done);
    fmemcpy(MK_FP(reqsel, RQ_MIDI), hptr(h->lpData, done), n);
    st = api(RDCU_FN_AUD_MIDI, m->dev, 0, 0, RQBUF(RQ_MIDI), n);
    m->ldone = snd_taken(done, n, st);
    snd_xact_end(&xact);
    return st;
}

/* the stream's service: the short messages accepted before the long message in
   hand, then the long message's bytes, then the short messages accepted during
   it; a busy refusal leaves all for the next tick, a refusal for good ends the
   long message and lets the queue go */
static void midi_flush(struct mstream *m)
{
    unsigned short st;
    int r;
    if (m->err) return;
    /* the earlier short messages go first, so the long message does not
       overtake a message accepted before it */
    r = snd_mq_ahead(&m->mq, mq_send, m);
    if (r == SND_AGAIN) return;
    if (r == SND_FAILED) {
        m->err = 1;
        if (m->lh) midi_done(m);
        return;
    }
    while (m->lh) {
        st = midi_chunk(m);
        r = snd_result(st);
        if (r == SND_TAKEN) {
            if (!snd_midi_more(m->lh, m->ldone, m->lh->dwBufferLength)) midi_done(m);
            continue;
        }
        if (r == SND_AGAIN) return;
        m->err = 1;                     /* the engine will not take the rest */
        midi_done(m);
        return;
    }
    if (snd_mq_flush(&m->mq, mq_send, m) == SND_FAILED) m->err = 1;
}

static void midi_service(struct mstream *m)
{
    midi_flush(m);
}

/* a short message: its running status completed, then queued in its place and sent
   if the engine is free; a busy refusal keeps it at the queue's head for the next
   tick, and the application is told (MIDIERR_NOTREADY) only when the queue is full */
static DWORD midi_short(struct mstream *m, DWORD msg)
{
    WORD f;
    if (m->err) return MMSYSERR_ERROR;
    msg = snd_running(&m->status, msg);
    if (!msg) return MMSYSERR_NOERROR;
    f = irqsave();
    if (!snd_mq_put(&m->mq, msg)) {
        irqrestore(f);
        return MIDIERR_NOTREADY;
    }
    irqrestore(f);
    snd_xact_begin(&xact);
    midi_flush(m);
    snd_xact_end(&xact);
    return m->err ? MMSYSERR_ERROR : MMSYSERR_NOERROR;
}

/* the messages that silence a stream, each asked again while the engine is busy and
   all within about a second of t0 (design record 0035, section 6), so that a close
   or one Windows' end does not wait on a stream the engine never takes; a refusal
   for good ends the asking, since it will not change */
#define MIDI_QUIET_MS 1000
static void midi_alloff(struct mstream *m, DWORD t0)
{
    int c;
    for (c = 0; c < SND_SILENCE; c++) {
        for (;;) {
            unsigned short st = api(RDCU_FN_AUD_MIDI, m->dev, snd_alloff(c), 0, 0, 0);
            int r = snd_result(st);
            if (r == SND_TAKEN) break;
            if (r != SND_AGAIN) return;
            if ((DWORD)GetSystemMSecCount() - t0 >= MIDI_QUIET_MS) return;
        }
    }
}

DWORD CALLBACK __loadds modMessage(UINT id, UINT msg, DWORD user, DWORD p1, DWORD p2)
{
    struct mstream *m;
    scan();
    if (msg == MODM_GETNUMDEVS || msg == MODM_OPEN || msg == MODM_GETDEVCAPS) rescan();
    if (msg == MODM_GETNUMDEVS) return nmout;
    if ((msg == MODM_GETDEVCAPS || msg == MODM_OPEN || msg == MODM_GETVOLUME || msg == MODM_SETVOLUME) &&
        id >= (UINT)nmout) return MMSYSERR_BADDEVICEID;
    switch (msg) {
    case MODM_GETDEVCAPS:
    {
        MIDIOUTCAPS c;
        fmemset(&c, 0, sizeof(c));
        c.wMid = 0x6033;
        c.wPid = (WORD)(0x30 + mouts[id].ctl);
        c.vDriverVersion = 0x0120;
        fstrncpy(c.szPname, mouts[id].name, MAXPNAMELEN);
        c.wTechnology = mouts[id].ctl ? MOD_SYNTH : MOD_MIDIPORT;
        c.wVoices = mouts[id].ctl ? 32 : 0;
        c.wNotes = mouts[id].ctl ? 32 : 0;
        c.wChannelMask = 0xFFFF;
        c.dwSupport = mouts[id].ctl ? MIDICAPS_VOLUME | MIDICAPS_LRVOLUME : 0;
        caps_out(p1, p2, &c, sizeof(c));
        return MMSYSERR_NOERROR;
    }
    case MODM_OPEN:
    {
        LPMIDIOPENDESC od = (LPMIDIOPENDESC)p1;
        int i;
        m = NULL;
        for (i = 0; i < MAXOPEN; i++)
            if (!ms[i].used) {
                m = &ms[i];
                break;
            }
        if (!m) return MMSYSERR_ALLOCATED;
        if (mouts[id].gone) return MMSYSERR_NODRIVER;
        fmemset(m, 0, sizeof(*m));
        m->used = 1;
        /* the synthesizer sends to the reserved FFh (rdcuapi.h's RDCU_FN_AUD_MIDI);
           its entry keeps the audio device's own id, which the mixer calls use */
        m->dev = snd_midi_dev(mouts[id].id, mouts[id].ctl);
        m->hmidi = od->hMidi;
        m->cb = od->dwCallback;
        m->inst = od->dwInstance;
        m->cbflags = HIWORD(p2) & DCB_TYPEMASK;
        *(DWORD FAR *)user = (DWORD)(WORD)(m - ms) + 1;
        opened();               /* the timer sends what the engine refused as busy */
        mcallback(m, MOM_OPEN, 0);
        return MMSYSERR_NOERROR;
    }
    case MODM_GETVOLUME:
        return vol_get(&mouts[id], RDCU_MX_SYNTH, (DWORD FAR *)p1);
    case MODM_SETVOLUME:
        return vol_set(&mouts[id], RDCU_MX_SYNTH, p1);
    }
    if (!user || user > MAXOPEN || !ms[(WORD)user - 1].used) return MMSYSERR_INVALHANDLE;
    m = &ms[(WORD)user - 1];
    switch (msg) {
    case MODM_CLOSE:
        snd_xact_begin(&xact);
        m->used = 0;                /* nothing the abandon's callback makes is queued on it */
        midi_abandon(m);
        m->err = 0;
        snd_xact_end(&xact);
        midi_alloff(m, (DWORD)GetSystemMSecCount());
        mcallback(m, MOM_CLOSE, 0);
        closed();
        return MMSYSERR_NOERROR;
    case MODM_DATA:
        return midi_short(m, p1);
    case MODM_LONGDATA:
    {
        LPMIDIHDR h = (LPMIDIHDR)p1;
        unsigned short st;
        if (!(h->dwFlags & MHDR_PREPARED)) return MIDIERR_UNPREPARED;
        if (h->dwFlags & MHDR_INQUEUE) return MIDIERR_STILLPLAYING;
        if (m->err) return MMSYSERR_ERROR;
        snd_xact_begin(&xact);
        if (m->lh) {
            /* a long message already in hand: the timer holds it under the same
               gate, so nothing is published or sent until it is finished */
            snd_xact_end(&xact);
            return MIDIERR_STILLPLAYING;
        }
        h->dwFlags |= MHDR_INQUEUE;
        m->lh = h;
        m->ldone = 0;
        m->mq.ahead = m->mq.n;              /* earlier short messages are sent first */
        /* the first chunk goes only once they are gone, so it never overtakes
           them; its refusal for good before any byte was taken is the caller's */
        st = snd_mq_ahead(&m->mq, mq_send, m);
        if (snd_result(st) == SND_TAKEN) {
            st = midi_chunk(m);
            if (snd_result(st) == SND_FAILED && !m->ldone) {
                /* the engine will not take it at all: never queued, the caller told */
                m->lh = NULL;
                m->err = 1;
                h->dwFlags &= ~MHDR_INQUEUE;
                snd_xact_end(&xact);
                return MMSYSERR_ERROR;
            }
        }
        midi_flush(m);                      /* the rest, as far as the engine takes it */
        snd_xact_end(&xact);
        return MMSYSERR_NOERROR;
    }
    case MODM_RESET:
        snd_xact_begin(&xact);
        midi_abandon(m);
        m->err = 0;
        m->status = 0;
        snd_xact_end(&xact);
        midi_alloff(m, (DWORD)GetSystemMSecCount());
        return MMSYSERR_NOERROR;
    case MODM_CACHEPATCHES:
    case MODM_CACHEDRUMPATCHES:
        return MMSYSERR_NOERROR;
    }
    return MMSYSERR_NOTSUPPORTED;
}

static void icallback(struct istream *m, UINT msg, DWORD p1, DWORD p2)
{
    if (m->cbflags) DriverCallback(m->cb, m->cbflags, (HANDLE)m->hmidi, msg, m->inst, p1, p2);
}

/* the first SysEx buffer goes back to the application */
static void midiin_done(struct istream *m, DWORD t)
{
    LPMIDIHDR h;
    int i;
    if (!m->qn) return;
    h = m->q[0];
    for (i = 1; i < m->qn; i++) m->q[i - 1] = m->q[i];
    m->qn--;
    h->dwFlags = (h->dwFlags & ~MHDR_INQUEUE) | MHDR_DONE;
    icallback(m, MIM_LONGDATA, (DWORD)h, t);
}

/* MIDI bytes of the device into messages: short ones (running status completed), SysEx
   into the application's buffers, real-time bytes at once */
static void midiin_byte(struct istream *m, BYTE b, DWORD t)
{
    if (b >= 0xF8) {
        icallback(m, MIM_DATA, b, t);
        return;
    }
    if (m->insx || b == 0xF0) {
        if (b & 0x80 && b != 0xF0 && b != 0xF7) {
            m->insx = 0;                        /* SysEx cut short by a status byte */
            if (m->qn && m->q[0]->dwBytesRecorded) midiin_done(m, t);
        } else {
            if (b == 0xF0) {
                m->insx = 1;
                m->st = 0;
            }
            if (m->qn) {
                LPMIDIHDR h = m->q[0];
                hptr(h->lpData, h->dwBytesRecorded)[0] = b;
                h->dwBytesRecorded++;
                if (b == 0xF7 || h->dwBytesRecorded >= h->dwBufferLength) midiin_done(m, t);
            }
            if (b == 0xF7) m->insx = 0;
            return;
        }
    }
    if (b & 0x80) {
        m->msg[0] = b;
        m->have = 1;
        m->need = (BYTE)((b & 0xE0) == 0xC0 || b == 0xF1 || b == 0xF3 ? 2 : b == 0xF6 || b == 0xF7 ? 1 : b >= 0xF4 ? 0 : 3);
        m->st = (BYTE)(b < 0xF0 ? b : 0);
        if (m->need == 1) {
            icallback(m, MIM_DATA, b, t);
            m->have = 0;
        }
        return;
    }
    if (!m->have) {
        if (!m->st) return;                     /* data without a status */
        m->msg[0] = m->st;
        m->have = 1;
        m->need = (BYTE)((m->st & 0xE0) == 0xC0 ? 2 : 3);
    }
    m->msg[m->have++] = b;
    if (m->have >= m->need) {
        icallback(m, MIM_DATA, m->msg[0] | ((DWORD)m->msg[1] << 8) | (m->need > 2 ? (DWORD)m->msg[2] << 16 : 0), t);
        m->have = 0;
    }
}

static void midiin_service(struct istream *m)
{
    BYTE FAR *b = MK_FP(reqsel, RQ_MIDI);
    WORD i, n;
    DWORD t;
    if (api(RDCU_FN_AUD_MIDIIN, m->dev, 0, 0, RQBUF(RQ_MIDI), 256)) return;
    n = (WORD)rq->retlen;
    if (n > 256) n = 256;                       /* the answer's bound, not the buffer's */
    if (!n || !m->started) return;
    t = (DWORD)GetSystemMSecCount() - m->t0;
    for (i = 0; i < n; i++) midiin_byte(m, b[i], t);
}

/* The MIDI inputs, by the device's number, whose close the driver did not take.
   In Windows' 386 enhanced mode the input stays Windows' until a close is taken,
   and a DOS box could not open it. */
#define OWED    8                   /* as many as the driver holds of one input */
static BYTE close_owed[16];
static DWORD owed_token[16][OWED];  /* each owed open's number; 0: none given */

static void owe(WORD dev, DWORD token)
{
    WORD i;

    dev &= 15;
    /* with no number one close takes the input whole */
    if (!token) close_owed[dev] = 0;
    if (close_owed[dev] == OWED) {      /* the oldest is the likeliest stale one */
        for (i = 1; i < OWED; i++) owed_token[dev][i - 1] = owed_token[dev][i];
        close_owed[dev]--;
    }
    owed_token[dev][close_owed[dev]++] = token;
}

static void midiin_owed(void)
{
    WORD i, k;
    DWORD token;

    for (i = 0; i < 16; i++) {
        while (close_owed[i]) {
            token = owed_token[i][close_owed[i] - 1];
            for (k = 0; k < MAXOPEN && !(is[k].used && is[k].dev == i); k++) {
            }
            /* with no number: opened again since, that stream's close frees it */
            if (!token && k < MAXOPEN) {
                close_owed[i] = 0;
                break;
            }
            if (snd_result(api(RDCU_FN_AUD_MIDIIN, i, 2, token, 0, 0)) == SND_AGAIN) break;
            close_owed[i]--;
        }
    }
}

DWORD CALLBACK __loadds midMessage(UINT id, UINT msg, DWORD user, DWORD p1, DWORD p2)
{
    struct istream *m;
    scan();
    if (msg == MIDM_GETNUMDEVS || msg == MIDM_OPEN || msg == MIDM_GETDEVCAPS) {
        rescan();
        if (!snd_xact_held(&xact)) {
            snd_xact_begin(&xact);
            midiin_owed();
            snd_xact_end(&xact);
        }
    }
    if (msg == MIDM_GETNUMDEVS) return nmin;
    if ((msg == MIDM_GETDEVCAPS || msg == MIDM_OPEN) && id >= (UINT)nmin) return MMSYSERR_BADDEVICEID;
    switch (msg) {
    case MIDM_GETDEVCAPS:
    {
        MIDIINCAPS c;
        fmemset(&c, 0, sizeof(c));
        c.wMid = 0x6033;
        c.wPid = 0x38;
        c.vDriverVersion = 0x0120;
        fstrncpy(c.szPname, mins[id].name, MAXPNAMELEN);
        caps_out(p1, p2, &c, sizeof(c));
        return MMSYSERR_NOERROR;
    }
    case MIDM_OPEN:
    {
        LPMIDIOPENDESC od = (LPMIDIOPENDESC)p1;
        int i;
        m = NULL;
        for (i = 0; i < MAXOPEN; i++)
            if (!is[i].used) {
                m = &is[i];
                break;
            }
        if (!m) return MMSYSERR_ALLOCATED;
        if (mins[id].gone || mins[id].id == NOID) return MMSYSERR_NODRIVER;
        /* the answer's token is read under the gate the call was made in */
        snd_xact_begin(&xact);
        if (api_wait(RDCU_FN_AUD_MIDIIN, mins[id].id, 1, 0, 0, 0)) {
            snd_xact_end(&xact);
            return MMSYSERR_NODRIVER;
        }
        fmemset(m, 0, sizeof(*m));
        m->owner = rq->retlen;
        snd_xact_end(&xact);
        m->dev = mins[id].id;
        m->hmidi = od->hMidi;
        m->cb = od->dwCallback;
        m->inst = od->dwInstance;
        m->cbflags = HIWORD(p2) & DCB_TYPEMASK;
        m->used = 1;
        *(DWORD FAR *)user = (DWORD)(WORD)(m - is) + 1;
        opened();
        icallback(m, MIM_OPEN, 0, 0);
        return MMSYSERR_NOERROR;
    }
    }
    if (!user || user > MAXOPEN || !is[(WORD)user - 1].used) return MMSYSERR_INVALHANDLE;
    m = &is[(WORD)user - 1];
    switch (msg) {
    case MIDM_CLOSE:
        if (m->qn) return MIDIERR_STILLPLAYING;
        snd_xact_begin(&xact);
        m->used = 0;
        if (snd_result(api_wait(RDCU_FN_AUD_MIDIIN, m->dev, 2, m->owner, 0, 0)) == SND_AGAIN) {
            owe(m->dev, m->owner);
        } else {
            midiin_owed();          /* an earlier one the driver can take now */
        }
        snd_xact_end(&xact);
        icallback(m, MIM_CLOSE, 0, 0);
        closed();
        return MMSYSERR_NOERROR;
    case MIDM_ADDBUFFER:
    {
        LPMIDIHDR h = (LPMIDIHDR)p1;
        if (!(h->dwFlags & MHDR_PREPARED)) return MIDIERR_UNPREPARED;
        if (!h->dwBufferLength) return MMSYSERR_INVALPARAM;    /* no room for a SysEx byte */
        if (m->qn >= MIQ) return MMSYSERR_NOMEM;
        h->dwFlags = (h->dwFlags & ~MHDR_DONE) | MHDR_INQUEUE;
        h->dwBytesRecorded = 0;
        snd_xact_begin(&xact);
        m->q[m->qn++] = h;
        snd_xact_end(&xact);
        return MMSYSERR_NOERROR;
    }
    case MIDM_START:
        if (!m->started) {
            m->t0 = (DWORD)GetSystemMSecCount();
            m->started = 1;
        }
        return MMSYSERR_NOERROR;
    case MIDM_STOP:
        m->started = 0;
        return MMSYSERR_NOERROR;
    case MIDM_RESET:
        snd_xact_begin(&xact);
        m->started = 0;
        m->insx = 0;
        m->have = 0;
        while (m->qn) midiin_done(m, (DWORD)GetSystemMSecCount() - m->t0);
        snd_xact_end(&xact);
        return MMSYSERR_NOERROR;
    }
    return MMSYSERR_NOTSUPPORTED;
}

/* ---------------------------------------------------------------- aux */

DWORD CALLBACK __loadds auxMessage(UINT id, UINT msg, DWORD user, DWORD p1, DWORD p2)
{
    (void)user;
    scan();
    if (msg == AUXDM_GETNUMDEVS) return naux;
    if (id >= (UINT)naux) return MMSYSERR_BADDEVICEID;
    switch (msg) {
    case AUXDM_GETDEVCAPS:
    {
        AUXCAPS c;
        fmemset(&c, 0, sizeof(c));
        c.wMid = 0x6033;
        c.wPid = (WORD)(0x40 + auxs[id].ctl);
        c.vDriverVersion = 0x0120;
        fstrncpy(c.szPname, auxs[id].name, MAXPNAMELEN);
        c.wTechnology = auxs[id].ctl == RDCU_MX_CD ? AUXCAPS_CDAUDIO : AUXCAPS_AUXIN;
        c.dwSupport = AUXCAPS_VOLUME | AUXCAPS_LRVOLUME;
        caps_out(p1, p2, &c, sizeof(c));
        return MMSYSERR_NOERROR;
    }
    case AUXDM_GETVOLUME:
        return vol_get(&auxs[id], auxs[id].ctl, (DWORD FAR *)p1);
    case AUXDM_SETVOLUME:
        return vol_set(&auxs[id], auxs[id].ctl, p1);
    }
    return MMSYSERR_NOTSUPPORTED;
}

/* ---------------------------------------------------------------- DriverProc */

/* the driver's streams closed at Windows' end (design record 0035, section 3,
   "Windows' standard mode"): each wave stream's engine close is asked for up to
   5 s; a stream the engine never closed is detached by its ring's header, which
   stops it at the host's next service, and its memory is kept, never freed. A
   MIDI stream is silenced and closed. */
struct snd_ring_ctx {
    struct rdcu_ring FAR *r;
    WORD sid;
};

static int sh_close(void *c)
{
    struct snd_ring_ctx *k = c;
    return snd_result(api(RDCU_FN_AUD_CTL, k->sid, RDCU_AC_CLOSE, 0, 0, 0)) == SND_TAKEN;
}

static void sh_detach(void *c)
{
    struct snd_ring_ctx *k = c;
    k->r->magic = 0;
    k->r->size = 0;
}

static unsigned long sh_ms(void *c)
{
    (void)c;
    return (unsigned long)GetSystemMSecCount();
}

static void shut_all(void)
{
    int i;
    DWORD t0 = (DWORD)GetSystemMSecCount();
    snd_xact_begin(&xact);
    for (i = 0; i < MAXOPEN; i++) {
        struct wstream *w = &ws[i];
        struct snd_ring_ctx k;
        struct snd_life l;
        if (!w->used) continue;
        api(RDCU_FN_AUD_CTL, w->sid, RDCU_AC_RESET, 0, 0, 0);
        k.r = ringp(w);
        k.sid = w->sid;
        l.close = sh_close;
        l.detach = sh_detach;
        l.ms = sh_ms;
        l.c = &k;
        if (snd_shutdown(&l, 5000) == SND_CLOSED) GlobalDosFree(w->ringsel);
        w->used = 0;
    }
    for (i = 0; i < MAXOPEN; i++) {
        if (ms[i].used) {
            midi_abandon(&ms[i]);
            midi_alloff(&ms[i], t0);
            ms[i].used = 0;
        }
        if (is[i].used) {
            if (snd_result(api(RDCU_FN_AUD_MIDIIN, is[i].dev, 2, is[i].owner, 0, 0)) == SND_AGAIN) {
                owe(is[i].dev, is[i].owner);
            }
            is[i].used = 0;
        }
    }
    midiin_owed();
    nopen = 0;
    if (timer_id) {
        timeKillEvent(timer_id);
        timeEndPeriod(10);
        timer_id = 0;
    }
    snd_xact_end(&xact);
}

LRESULT CALLBACK __loadds DriverProc(DWORD id, HANDLE hdrv, UINT msg, LPARAM p1, LPARAM p2)
{
    (void)id; (void)hdrv; (void)p1; (void)p2;
    switch (msg) {
    case DRV_LOAD:
        ahincr = (WORD)(DWORD)GetProcAddress(GetModuleHandle("KERNEL"), "__AHINCR");
        if (!ahincr) ahincr = 8;
        scan();
        return 1;
    case DRV_DISABLE:
    case DRV_FREE:
        shut_all();
        if (msg == DRV_FREE && rq) {
            GlobalDosFree(reqsel);
            rq = NULL;
        }
        return 1;
    case DRV_OPEN:
    case DRV_CLOSE:
    case DRV_ENABLE:
        return 1;
    case DRV_QUERYCONFIGURE:
        return 0;
    case DRV_INSTALL:
        return DRVCNF_RESTART;
    case DRV_REMOVE:
        return 1;
    }
    return 0;
}
