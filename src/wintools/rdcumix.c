/* rdcumix.c - RDCUMIX.EXE: the sound devices' volumes and recording source
   (master, wave, synthesizer, recording level, CD, line, and the source), on
   Windows 3.0 in real and standard mode and Windows 3.1 in standard mode (design
   record 0035, section 6). The mixer program, adapted from WINUSB 1.4-pre's
   src/win/winmix.c (WINMIX.EXE), SHA-256
   3e47954fbd58218709195fb451f43c15cdfd584ec9952d4fe02cb42e531fffbe, which
   carries no notice of its own; its lines placed by scripts/arrival/mix-ranges.json.
   Nothing of WINUSB 1.4-pre's speaker.ico is here (question 16): the program
   has an icon of its own, drawn at build time by scripts/mkico.py.

   The driver is reached as record 0006's mouse driver is (record 0007, section
   3.3): INT 2Fh in real mode, DPMI function 0300h in standard mode, the request
   and its buffer in conventional memory from GlobalDosAlloc; 386 enhanced mode's
   VxD entry is left to release 2 (record 0035, section 10). A change is sent as
   RDCU_FN_AUD_MIX, and the driver's saved records are then written whole to
   RDCUSND.VOL in the form of record 0035, section 5 (question 834), the path
   from RDCU_FN_AUD_VOLS 2 (rdcusvol.c); WINUSB writes SYSTEM.INI [winsound.drv]
   instead, which here is 386 enhanced mode's. The controls' mappings and the
   list's texts are rdcumixc.c, which the host test runs too. */
#include <windows.h>
#include <string.h>
#include <stdio.h>
#include <dos.h>
#include <i86.h>
#include "rdcuapi.h"
#include "rdcusini.h"
#include "rdcumixc.h"
#include "rdcusvol.h"
#include "rdcutitl.h"

#define MAXDEV  16
#define NCTL    6
#define ID_DEV  100
#define ID_SRC  101
#define ID_BAR  200
#define ID_LOCK 300
#define ID_TXT  400
#define RANGE   MIX_RANGE
#define DOSBUF  2048U           /* the request and its data, at offset 64 */

struct mdev {
    BYTE id, caps, insrcs, insrc, hwvol, type, gone;
    WORD vid, pid;
    char name[48];
};

struct rmcs {
    unsigned long edi, esi, ebp, rsv, ebx, edx, ecx, eax;
    unsigned short flags, es, ds, fs, gs, ip, cs, sp, ss;
};

static WORD reqsel, reqseg;
static struct rdcu_apireq FAR *rq;
static unsigned char FAR *pb;   /* the driver's public block (record 0007, section 3.2) */
static BYTE mplex;              /* its multiplex id */
static int present;             /* it answered the scan */
static struct mdev devs[MAXDEV], nd2[MAXDEV];
static int ndev, cur;
static HWND hmain, hdev, hsrc, hbar[NCTL], htxt[NCTL], hlock;
static DWORD vals[NCTL];
static char bar_on[NCTL];       /* the controls shown enabled, which the timer follows */
static int need_reload;         /* a value could not be read; ask again on the timer */
static struct mix_src src;      /* the chosen device's recording source, as the driver answered */
static const char *const ctlnames[NCTL] = { "Master", "Wave", "Synth", "Rec level", "CD", "Line" };
static const char *const srcnames[5] = { "Microphone", "Line in", "CD", "Aux", "Stereo mix" };
static char volpath[128];       /* RDCUSND.VOL's path, from RDCU_FN_AUD_VOLS 2 */
static int have_path;
static HINSTANCE hinst;
static HBRUSH hface;

static void fmemset(void FAR *d, BYTE v, WORD n)
{
    BYTE FAR *p = d;
    while (n--) *p++ = v;
}

static int realmode;          /* Windows 3.0 real mode: no DPMI */

/* a real-mode interrupt: directly in real mode, else through DPMI function 0300h;
   0, or -1 where DPMI could not make it (its carry set) */
static int rm_int(int n, struct rmcs *rm)
{
    union REGS regs;
    struct SREGS sr;
    segread(&sr);
    if (realmode) {
        regs.x.ax = (unsigned)rm->eax;
        regs.x.bx = (unsigned)rm->ebx;
        regs.x.cx = (unsigned)rm->ecx;
        regs.x.dx = (unsigned)rm->edx;
        regs.x.di = (unsigned)rm->edi;
        sr.es = rm->es;
        int86x(n, &regs, &regs, &sr);
        rm->eax = regs.x.ax;
        rm->ebx = regs.x.bx;
        rm->ecx = regs.x.cx;
        rm->edx = regs.x.dx;
        rm->edi = regs.x.di;
        rm->es = sr.es;
        return 0;
    }
    regs.x.ax = 0x0300;
    regs.x.bx = n;
    regs.x.cx = 0;
    sr.es = FP_SEG((void far *)rm);
    regs.x.di = FP_OFF((void far *)rm);
    int86x(0x31, &regs, &regs, &sr);
    return regs.x.cflag ? -1 : 0;
}

/* the installation check at multiplex id id: the public block, through a selector
   of DPMI function 0002h in protected mode, or NULL */
static unsigned char FAR *detect(unsigned char id)
{
    struct rmcs rm;
    union REGS regs;
    fmemset(&rm, 0, sizeof(rm));
    rm.eax = (unsigned long)id << 8;
    if (rm_int(0x2F, &rm)) return NULL;
    if ((rm.eax & 0xFF) != 0xFF || (rm.ebx & 0xFFFF) != RDCU_MX_BX ||
        (rm.ecx & 0xFFFF) != RDCU_MX_CX) return NULL;
    if (realmode) return MK_FP(rm.es, (unsigned)rm.edi);
    regs.x.ax = 0x0002;
    regs.x.bx = rm.es;
    int86(0x31, &regs, &regs);
    if (regs.x.cflag) return NULL;
    return MK_FP(regs.x.ax, (unsigned)rm.edi);
}

/* the driver among the ids C0h to FFh: the block with the signature RDCB and
   this program's major version (record 0007, sections 3.1 and 3.2) */
static unsigned char FAR *find(void)
{
    unsigned id;
    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        unsigned char FAR *b = detect((unsigned char)id);
        if (!b || _fmemcmp(b + RDCU_PB_SIG, "RDCB", 4)) continue;
        if (b[RDCU_PB_VERSION + 1] != RDCU_API_MAJOR) continue;
        mplex = (unsigned char)id;
        return b;
    }
    return NULL;
}

/* INT 2Fh AH=mplex AL=01h: the request at offset 0 of the DOS buffer, the data
   at offset 64; the status in AX, as record 0007, section 3.3, has it */
static int api(WORD fn, DWORD a0, DWORD a1, DWORD a2)
{
    struct rmcs rm;
    if (!reqsel || !pb) return RDCU_E_NOCORE;
    fmemset(rq, 0, sizeof(*rq));
    rq->fn = fn;
    rq->status = 0xFFFF;
    rq->arg0 = a0;
    rq->arg1 = a1;
    rq->arg2 = a2;
    rq->buflen = DOSBUF - 64;
    rq->buf = ((DWORD)reqseg << 16) | 64;
    fmemset(&rm, 0, sizeof(rm));
    rm.eax = ((unsigned long)mplex << 8) | RDCU_AL_CALL;
    rm.es = reqseg;
    if (rm_int(0x2F, &rm)) return RDCU_E_NOCORE;
    return (int)(short)(rm.eax & 0xFFFF);
}

/* the mixer call, RDCU_E_BUSY tried again up to 18 times about 55 ms apart, as
   the tree tool's call does (record 0024, E3): a busy answer means the driver is
   serving another request and the change was not made */
static int mix_call(WORD fn, DWORD a0, DWORD a1, DWORD a2)
{
    int r, tries;
    DWORD t;
    for (tries = 0;; tries++) {
        r = api(fn, a0, a1, a2);
        if (r != RDCU_E_BUSY || tries >= 18) return r;
        for (t = GetTickCount(); GetTickCount() - t < 55;)
            ;
    }
}

static int same(const struct mdev *a, const struct mdev *b)
{
    /* the recording source and the sources offered too, so that a source changed by
       another program is shown at the next look */
    return a->id == b->id && a->gone == b->gone && a->caps == b->caps &&
           a->insrcs == b->insrcs && a->insrc == b->insrc && !lstrcmp(a->name, b->name);
}

/* device list of the driver; returns 1 when it changed (USB audio plugged in or
   removed) */
static int list_devs(void)
{
    int i, n = 0, changed, nd;
    struct rdcu_auddev FAR *d;
    if (!present || api(RDCU_FN_AUD_DEVS, 0, 0, 0)) return 0;
    nd = (int)(rq->retlen / sizeof(struct rdcu_auddev));
    d = (struct rdcu_auddev FAR *)MK_FP(reqsel, 64);
    for (i = 0; i < nd && n < MAXDEV; i++, d++) {
        struct mdev *m = &nd2[n++];
        m->id = d->id;
        m->caps = d->caps;
        m->insrcs = d->insrcs;
        m->insrc = d->insrc;
        m->hwvol = d->hwvol;
        m->type = d->type;
        m->gone = d->gone;
        m->vid = d->vid;
        m->pid = d->pid;
        lstrcpy(m->name, d->name);
    }
    changed = n != ndev;
    for (i = 0; i < n && !changed; i++)
        if (!same(&nd2[i], &devs[i])) changed = 1;
    for (i = 0; i < n; i++) devs[i] = nd2[i];
    ndev = n;
    return changed;
}

static void scan(void)
{
    DWORD r = GlobalDosAlloc(DOSBUF);
    realmode = !(GetWinFlags() & WF_PMODE);
    if (!r) return;
    reqsel = LOWORD(r);
    reqseg = HIWORD(r);
    rq = (struct rdcu_apireq FAR *)MK_FP(reqsel, 0);
    pb = find();
    present = pb != NULL;
    list_devs();
}

/* the driver stands aside: every call answers RDCU_E_AWAY (record 0035, section 2).
   While Windows has the controllers in 386 enhanced mode its sound part answers,
   and without one the device list is empty. */
static int away(void)
{
    if (!pb) return 0;
    if (pb[RDCU_PB_STATE] == RDCU_ST_ASIDE) return 1;
    return pb[RDCU_PB_STATE] == RDCU_ST_WINDOWS && !(GetWinFlags() & WF_ENHANCED);
}

static void load_values(void)
{
    struct mdev *m = &devs[cur];
    int i, s, sel, idx, sen, ok = ndev > 0 && !m->gone && !away();
    int failed = 0;                     /* a control of the device could not be read */
    char t[32];
    if (!ok) {
        for (i = 0; i < NCTL; i++) {
            EnableWindow(hbar[i], FALSE);
            bar_on[i] = 0;
            SetWindowText(htxt[i], "-");
        }
        SendMessage(hsrc, CB_RESETCONTENT, 0, 0);
        EnableWindow(hsrc, FALSE);
        need_reload = 0;
        return;
    }
    for (i = 0; i < NCTL; i++) {
        int en = 1;
        DWORD v = vals[i];              /* the last known value, until a read takes */
        if ((i == 3 && !(m->caps & RDCU_AC_IN)) ||
            ((i == 4 || i == 5) && m->type != RDCU_AUDT_AC97)) en = 0;
        if (i == 0 && !(m->caps & RDCU_AC_OUT)) en = 0;
        if (mix_call(RDCU_FN_AUD_MIX, m->id, (DWORD)i, 0) == 0) {
            vals[i] = rq->retlen;
            v = vals[i];
        } else if (en) {
            en = 0;                     /* not read: kept as it was, the control disabled */
            failed = 1;
        }
        SetScrollPos(hbar[i], SB_CTL, mix_pos(v), TRUE);
        EnableWindow(hbar[i], en);
        bar_on[i] = (char)en;
        mix_percent_text(t, sizeof(t), mix_pos(v));
        SetWindowText(htxt[i], en ? t : "-");
    }
    /* the source as the driver answers it now (rdcumixc.c's mix_src): a read that did
       not take leaves the last source the driver answered or accepted, disables the
       selector and is asked again on the timer, whatever the volumes' reads did */
    SendMessage(hsrc, CB_RESETCONTENT, 0, 0);
    src.offered = m->insrcs;
    src.cur = m->insrc;
    s = mix_call(RDCU_FN_AUD_MIX, m->id, RDCU_MX_SRC, 0);
    if (mix_src_read(&src, s == 0, s == 0 ? (unsigned)(BYTE)rq->retlen : 0)) failed = 1;
    m->insrc = src.cur;
    for (s = 0; s < 5; s++)
        if (m->insrcs & (1 << s))
            SendMessage(hsrc, CB_ADDSTRING, 0, (LPARAM)(LPSTR)srcnames[s]);
    sel = mix_src_view(&src, &idx, &sen);
    SendMessage(hsrc, CB_SETCURSEL, sel, 0);
    EnableWindow(hsrc, sen);
    need_reload = failed;
}

/* whether the device's controls or its source differ from what is shown: another program
   may change them. A read that does not take counts as a change, which load_values then
   shows as such */
static int changed(void)
{
    struct mdev *m = &devs[cur];
    int i, s;
    if (ndev <= 0 || m->gone || away()) return 0;
    for (i = 0; i < NCTL; i++) {
        if (!bar_on[i]) continue;      /* a control not shown is not followed */
        if (mix_call(RDCU_FN_AUD_MIX, m->id, (DWORD)i, 0) != 0 || rq->retlen != vals[i]) return 1;
    }
    s = mix_call(RDCU_FN_AUD_MIX, m->id, RDCU_MX_SRC, 0);
    return s != 0 || (BYTE)rq->retlen != src.cur;
}

/* the settings file's operations, the C library's for this program */
static void *io_open(const char *path)
{
    return (void *)fopen(path, "wb");
}

static int io_write(const void *p, unsigned long size, unsigned long n, void *f)
{
    return fwrite(p, (size_t)size, (size_t)n, (FILE *)f) == (size_t)n ? 0 : -1;
}

static int io_close(void *f)
{
    return fclose((FILE *)f);
}

static int io_remove(const char *path)
{
    return remove(path);
}

static int io_rename(const char *oldp, const char *newp)
{
    return rename(oldp, newp);
}

/* 1 where path is there, 0 where DOS says it is not (error 2, file not found, or 3, path
   not found), -1 for any other answer (access, sharing, the disk), never taken for absence */
static int io_exists(const char *path)
{
    unsigned a, r = _dos_getfileattr(path, &a);
    if (!r) return 1;
    return r == 2 || r == 3 ? 0 : -1;
}

static const struct svl_io std_io = { io_open, io_write, io_close, io_remove, io_rename, io_exists };

/* the whole settings file, RDCUSND.VOL (design record 0035, section 5): the
   driver's records and the file's path asked for and the form written by
   rdcusvol.c, after every change as WINUSB saves each one; the names come from
   the device list, by each device's key. Returns 0 when the file is in place or
   there is nothing to write, -1 when it could not be written; a failure is said
   once, until one save succeeds. */
static int save_ini(void)
{
    char key[SINI_KEY_BYTES], text[SINI_VALUE_BYTES];
    int i, c, bad = 0;

    for (i = 0; i < ndev; i++) {
        if (devs[i].gone) continue;
        for (c = 0; c < SINI_CTLS; c++) {
            /* a control the device does not answer keeps what is written */
            if (mix_call(RDCU_FN_AUD_MIX, devs[i].id, sini_ctl(c), 0)) continue;
            sini_key(key, devs[i].vid, devs[i].pid, c);
            sini_format(text, c, rq->retlen);
            if (!WritePrivateProfileString(SINI_SECTION, key, text, SINI_FILE)) bad = -1;
        }
    }
    return bad;
}

static int save_once(void)
{
    static struct rdcu_volrec recs[MAXDEV];
    static struct svl_name names[MAXDEV];
    static char text[SVL_MAXTEXT];
    int n, i, nn = 0, len;
    if (!present) return 0;
    if (GetWinFlags() & WF_ENHANCED) return save_ini();
    /* both of the driver's answers asked with mix_call's bound on a busy driver */
    if (mix_call(RDCU_FN_AUD_VOLS, RDCU_VOLS_GET, 0, 0)) return -1;
    n = (int)(rq->retlen / sizeof(struct rdcu_volrec));
    if (n > MAXDEV) n = MAXDEV;
    _fmemcpy(recs, MK_FP(reqsel, 64), (WORD)(n * sizeof(struct rdcu_volrec)));
    if (!have_path) {
        if (mix_call(RDCU_FN_AUD_VOLS, RDCU_VOLS_PATH, 0, 0)) return -1;
        len = (int)rq->retlen;
        if (len >= (int)sizeof(volpath)) len = (int)sizeof(volpath) - 1;
        if (len < 0) len = 0;
        _fmemcpy(volpath, MK_FP(reqsel, 64), (WORD)len);
        volpath[len] = 0;
        have_path = 1;
    }
    for (i = 0; i < ndev; i++) {
        names[nn].key = svl_key(devs[i].vid, devs[i].pid, devs[i].name);
        lstrcpy(names[nn].name, devs[i].name);
        nn++;
    }
    len = svl_format(recs, n, names, nn, text, sizeof(text));
    return mix_write_settings(&std_io, volpath, text, len);
}

/* a save after an accepted change: every way it fails (the driver's records or the file's
   path not answered, the file not written) is said once until a save succeeds, and the
   save is asked again on the timer until it does (rdcumixc.c's mix_save) */
static struct mix_save sv;

static int save(void)
{
    int r = save_once();
    if (mix_save_done(&sv, r == 0))
        MessageBox(hmain, (GetWinFlags() & WF_ENHANCED) ?
                   "SYSTEM.INI could not be written; the settings are not kept yet." :
                   "RDCUSND.VOL could not be written; the settings are not kept yet.",
                   RDCU_TITLE_MIXER, MB_OK | MB_ICONINFORMATION);
    return r;
}

/* the driver refused the set: put its own values back and say so */
static void set_refused(void)
{
    load_values();
    MessageBox(hmain, "The driver refused the change.", RDCU_TITLE_MIXER,
               MB_OK | MB_ICONINFORMATION);
}

/* a move of control i's bar: from the driver's value read now, never the one shown, which
   another program (another RDCUMIX window, the sound test program) may have changed since;
   a read that does not take changes nothing (rdcumixc.c's mix_scroll) */
static void set_value(int i, int step, int pos)
{
    struct mdev *m = &devs[cur];
    char t[16];
    DWORD v;
    if (mix_call(RDCU_FN_AUD_MIX, m->id, (DWORD)i, 0) != RDCU_E_OK) {
        set_refused();
        return;
    }
    vals[i] = rq->retlen;
    v = mix_scroll(vals[i], step, pos, (int)SendMessage(hlock, BM_GETCHECK, 0, 0), &pos);
    SetScrollPos(hbar[i], SB_CTL, pos, TRUE);
    if (mix_call(RDCU_FN_AUD_MIX, m->id, (DWORD)i | RDCU_AUD_SET, v) == RDCU_E_OK) {
        vals[i] = v;
        mix_percent_text(t, sizeof(t), pos);
        SetWindowText(htxt[i], t);
        save();
    } else {
        /* unplugged, gone, or busy past its bound: the asked value is not shown */
        set_refused();
    }
}

static void set_source(void)
{
    struct mdev *m = &devs[cur];
    int sel = (int)SendMessage(hsrc, CB_GETCURSEL, 0, 0), s, idx = 0;
    for (s = 0; s < 5; s++)
        if (m->insrcs & (1 << s)) {
            if (idx++ == sel) {
                if (mix_call(RDCU_FN_AUD_MIX, m->id, RDCU_MX_SRC | RDCU_AUD_SET,
                             1UL << s) == RDCU_E_OK) {
                    /* the driver's accepted source is the one shown and kept */
                    mix_src_set(&src, 1, 1U << s);
                    m->insrc = src.cur;
                    save();
                } else {
                    set_refused();
                }
                break;
            }
        }
}

static void fill_devices(void)
{
    int i;
    SendMessage(hdev, CB_RESETCONTENT, 0, 0);
    for (i = 0; i < ndev; i++) {
        char t[80];
        mix_devline(t, sizeof(t), i, devs[i].name, devs[i].gone);
        SendMessage(hdev, CB_ADDSTRING, 0, (LPARAM)(LPSTR)t);
    }
    if (!ndev) SendMessage(hdev, CB_ADDSTRING, 0, (LPARAM)(LPSTR)"No sound device");
    if (cur >= ndev) cur = 0;
    SendMessage(hdev, CB_SETCURSEL, cur, 0);
}

LRESULT CALLBACK __export WndProc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    int i;
    switch (msg) {
    case WM_CREATE:
    {
        HFONT f = GetStockObject(ANSI_VAR_FONT);
        hdev = CreateWindow("combobox", NULL, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                            8, 8, 368, 150, hw, (HMENU)ID_DEV, hinst, NULL);
        fill_devices();
        for (i = 0; i < NCTL; i++) {
            HWND l = CreateWindow("static", ctlnames[i], WS_CHILD | WS_VISIBLE | SS_CENTER, 8 + i * 62, 40, 60, 16,
                                  hw, NULL, hinst, NULL);
            SendMessage(l, WM_SETFONT, (WPARAM)f, 0);
            hbar[i] = CreateWindow("scrollbar", NULL, WS_CHILD | WS_VISIBLE | SBS_VERT, 26 + i * 62, 60, 22, 150,
                                   hw, (HMENU)(ID_BAR + i), hinst, NULL);
            SetScrollRange(hbar[i], SB_CTL, 0, RANGE, FALSE);
            htxt[i] = CreateWindow("static", "", WS_CHILD | WS_VISIBLE | SS_CENTER, 8 + i * 62, 214, 60, 16, hw,
                                   (HMENU)(ID_TXT + i), hinst, NULL);
            SendMessage(htxt[i], WM_SETFONT, (WPARAM)f, 0);
        }
        hlock = CreateWindow("button", "Same level left and right", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                             8, 238, 220, 18, hw, (HMENU)ID_LOCK, hinst, NULL);
        SendMessage(hlock, WM_SETFONT, (WPARAM)f, 0);
        SendMessage(hlock, BM_SETCHECK, 1, 0);
        {
            HWND l = CreateWindow("static", "Recording source:", WS_CHILD | WS_VISIBLE, 8, 266, 120, 16, hw, NULL,
                                  hinst, NULL);
            SendMessage(l, WM_SETFONT, (WPARAM)f, 0);
        }
        hsrc = CreateWindow("combobox", NULL, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 130, 262,
                            160, 120, hw, (HMENU)ID_SRC, hinst, NULL);
        SendMessage(hdev, WM_SETFONT, (WPARAM)f, 0);
        SendMessage(hsrc, WM_SETFONT, (WPARAM)f, 0);
        load_values();
        SetTimer(hw, 1, 2000, NULL);
        return 0;
    }
    case WM_TIMER:
    {
        /* follow USB audio devices being plugged in and removed */
        BYTE oi = ndev ? devs[cur].id : 0xFF;
        if (list_devs()) {
            cur = 0;
            for (i = 0; i < ndev; i++)
                if (devs[i].id == oi) cur = i;
            fill_devices();
            load_values();
        } else if (need_reload || changed()) {
            load_values();
        }
        if (sv.pending)
            save();
        return 0;
    }
    case WM_VSCROLL:
    {
        HWND b = (HWND)HIWORD(lp);
        int pos = 0, step = 0;
        for (i = 0; i < NCTL && hbar[i] != b; i++) ;
        if (i == NCTL) break;
        switch (wp) {
        case SB_LINEUP: step = -2; break;
        case SB_LINEDOWN: step = 2; break;
        case SB_PAGEUP: step = -10; break;
        case SB_PAGEDOWN: step = 10; break;
        case SB_TOP: pos = 0; break;
        case SB_BOTTOM: pos = RANGE; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: pos = LOWORD(lp); break;
        default: return 0;
        }
        set_value(i, step, pos);
        return 0;
    }
    case WM_COMMAND:
        if (wp == ID_DEV && HIWORD(lp) == CBN_SELCHANGE) {
            cur = (int)SendMessage(hdev, CB_GETCURSEL, 0, 0);
            if (cur < 0) cur = 0;
            load_values();
        } else if (wp == ID_SRC && HIWORD(lp) == CBN_SELCHANGE) {
            set_source();
        }
        return 0;
    case WM_CTLCOLOR:
        if (HIWORD(lp) == CTLCOLOR_STATIC || HIWORD(lp) == CTLCOLOR_BTN) {
            SetBkColor((HDC)wp, GetSysColor(COLOR_BTNFACE));
            return (LRESULT)hface;
        }
        break;
    case WM_DESTROY:
        KillTimer(hw, 1);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hw, msg, wp, lp);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hprev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    MSG m;
    (void)cmd;
    hinst = hi;
    hface = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
    scan();
    if (!present) {
        MessageBox(NULL, "RDCUDOS.SYS is not loaded. Load it from CONFIG.SYS.", RDCU_TITLE_MIXER,
                   MB_OK | MB_ICONINFORMATION);
        if (rq) GlobalDosFree(reqsel);
        return 0;
    }
    if (!hprev) {
        fmemset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hi;
        wc.hIcon = LoadIcon(hi, MAKEINTRESOURCE(1));
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = "RDCUMIX";
        RegisterClass(&wc);
    }
    hmain = CreateWindow("RDCUMIX", RDCU_TITLE_MIXER,
                         WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                         CW_USEDEFAULT, 0, 392, 320, NULL, NULL, hi, NULL);
    ShowWindow(hmain, show);
    UpdateWindow(hmain);
    while (GetMessage(&m, NULL, 0, 0)) {
        if (!IsDialogMessage(hmain, &m)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
    }
    GlobalDosFree(reqsel);
    DeleteObject(hface);
    return m.wParam;
}
