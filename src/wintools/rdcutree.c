/* rdcutree.c - RDCUTR16.EXE: the USB Tree of RDCUDOS.SYS for Windows 3.0 in real and
   standard mode and Windows 3.1 in standard mode, Win16 (design record 0024). Left: the
   device tree, right: details of the selected entry. In 386 enhanced mode before Phase 7
   the driver's status alone (record 0024, section 5).

   Adapted from WINUSB 1.2's src/win/usbtree.c (USBTREE.EXE), at
   https://github.com/ages2001/WINUSB, commit 931b07fed072d1234be0c9c70c0760d43a746722,
   which carries no notice of its own; its lines placed by scripts/arrival/dos-ranges.json
   with record 0024's edits E1 to E11, the list and its texts in rdcutrls.c. */
#include <windows.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dos.h>
#include <i86.h>
#include "rdcutrvw.h"
#include "rdcutitl.h"

#define ID_REFRESH  101
#define ID_EJECT    102
#define ID_LOG      103
#define ID_SAVE     104
#define ID_SPEED    105
#define ID_AUTO     106
#define NBTN        6
#define ID_SPBAR    101         /* mouse speed dialog: scroll bar, value */
#define ID_SPVAL    102
#define SPEED_DLG   3
#define ID_LIST     200
#define ID_TEXT     201
#define ID_FNAME    100
/* conventional memory for the requests: as much as Windows can give, up to 48 KB (the DOS
   memory below 1 MB may be short when many drivers are loaded) */
static unsigned dosbuf = 49152U;
#define DOSBUF      dosbuf
#define TEXTSZ      30000U

struct rmcs {
    unsigned long edi, esi, ebp, rsv, ebx, edx, ecx, eax;
    unsigned short flags, es, ds, fs, gs, ip, cs, sp, ss;
};

static HINSTANCE hInst;
static HWND hMain, hList, hText, hBtn[NBTN];
static WORD dos_sel, dos_seg;
static char *text;
/* the details' text and the change check's copy (rdcutrls.c) from fixed global memory, not
   from the C library's heap: in real mode a heap segment the library grows by
   GlobalReAlloc may move, while the library goes on with the segment it had, so a pointer
   into it then points into memory Windows gives to others (record 0024, E12) */
void TL_FAR *tl_alloc(unsigned long n)
{
    HGLOBAL h = GlobalAlloc(GMEM_FIXED, n);
    return h ? GlobalLock(h) : NULL;
}
static int have_usb;
static UINT timer_id;
static int itemh, btnh;
static int realmode;
static HBRUSH face;
static int win30;                   /* Windows 3.0: no ES_READONLY */
static FARPROC edit_proc;
LRESULT CALLBACK _export RoEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
/* the driver's public block (record 0007, section 3.2) and its multiplex id, found at run
   time (record 0024, E9); away: Windows has the controllers, or the driver stands aside */
static unsigned char far *pb;
static unsigned char mplex;
static int other_major = -1;
static int away;

/* ---- driver calls ---- */

/* a real-mode interrupt: directly in real mode, else through DPMI function 0300h; 0, or
   -1 where DPMI could not make it (its carry set) */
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

/* INT 2Fh AH=mplex AL=01h: request at offset 0 of the DOS buffer, data at offset 64 */
static int wincall(unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2, unsigned long *retlen)
{
    struct rmcs rm;
    struct rdcu_apireq far *r = (struct rdcu_apireq far *)MK_FP(dos_sel, 0);
    if (!dos_sel || !pb) return RDCU_E_NOCORE;
    _fmemset(r, 0, sizeof(*r));
    r->fn = fn;
    r->arg0 = a0;
    r->arg1 = a1;
    r->arg2 = a2;
    r->buflen = DOSBUF - 64;
    r->buf = ((unsigned long)dos_seg << 16) | 64;
    _fmemset(&rm, 0, sizeof(rm));
    rm.eax = ((unsigned long)mplex << 8) | RDCU_AL_CALL;
    rm.es = dos_seg;
    if (rm_int(0x2F, &rm)) return RDCU_E_NOCORE;
    if (retlen) *retlen = r->retlen;
    /* the status in AX (record 0007, section 3.3): a busy driver answers there alone and
       leaves the request as it was */
    return (int)(short)(rm.eax & 0xFFFF);
}

/* the call, RDCU_E_BUSY tried again up to 18 times about 55 ms apart (record 0024, E3) */
static int call(unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2, unsigned long *retlen)
{
    int r, tries;
    DWORD t;
    for (tries = 0;; tries++) {
        r = wincall(fn, a0, a1, a2, retlen);
        if (r != RDCU_E_BUSY || tries >= 18) return r;
        for (t = GetTickCount(); GetTickCount() - t < 55;)
            ;
    }
}

/* the answer of the installation check at multiplex id id: the public block, through a
   selector of DPMI function 0002h in protected mode, as RDCUMOUS.DRV reads its mouse
   block (record 0024, E9), or NULL */
static unsigned char far *detect(unsigned char id)
{
    struct rmcs rm;
    union REGS regs;
    _fmemset(&rm, 0, sizeof(rm));
    rm.eax = (unsigned long)id << 8;
    rm_int(0x2F, &rm);
    if ((rm.eax & 0xFF) != 0xFF || (rm.ebx & 0xFFFF) != RDCU_MX_BX || (rm.ecx & 0xFFFF) != RDCU_MX_CX) return NULL;
    if (realmode) return MK_FP(rm.es, (unsigned)rm.edi);
    regs.x.ax = 0x0002;
    regs.x.bx = rm.es;
    int86(0x31, &regs, &regs);
    if (regs.x.cflag) return NULL;
    return MK_FP(regs.x.ax, (unsigned)rm.edi);
}

/* the driver among the ids C0h to FFh: its public block with the signature RDCB and this
   program's major version (record 0007, sections 3.1 and 3.2) */
static unsigned char far *find(void)
{
    unsigned id;
    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        unsigned char far *b = detect((unsigned char)id);
        if (!b || _fmemcmp(b + RDCU_PB_SIG, "RDCB", 4)) continue;
        if (b[RDCU_PB_VERSION + 1] != RDCU_API_MAJOR) {
            other_major = b[RDCU_PB_VERSION + 1];
            continue;
        }
        mplex = (unsigned char)id;
        return b;
    }
    return NULL;
}

/* a real-mode interrupt with AX, BX and DX; 1 where it was made (DPMI may fail to make
   it), DX after it in *dxout */
static int real_int(int n, unsigned ax, unsigned bx, unsigned dx, unsigned *dxout)
{
    struct rmcs rm;
    _fmemset(&rm, 0, sizeof(rm));
    rm.eax = ax;
    rm.ebx = bx;
    rm.edx = dx;
    if (rm_int(n, &rm)) return 0;
    if (dxout) *dxout = (unsigned)rm.edx;
    return 1;
}

static unsigned char far *dosdata(void)
{
    return (unsigned char far *)MK_FP(dos_sel, 64);
}

/* ---- tree list ---- */

/* the entry chosen before a fetch, by its key, chosen again after it */
static unsigned long sel_key;
static int have_key;

/* fetches the tree; returns 1 when anything changed (record 0024, E5) */
static int fetch_tree(void)
{
    int sel = (int)SendMessage(hList, LB_GETCURSEL, 0, 0);
    have_key = sel >= 0 && sel < nvis;
    if (have_key) sel_key = vis_key(sel);
    return tv_fetch();
}

static void fill_list(void)
{
    int i, sel = 0, w, maxw = 0;
    char line[160];
    HDC dc;
    HFONT of;
    if (have_usb) tl_fill(1, away);
    else nvis = 0;
    SendMessage(hList, WM_SETREDRAW, FALSE, 0);
    SendMessage(hList, LB_RESETCONTENT, 0, 0);
    dc = GetDC(hList);
    of = SelectObject(dc, GetStockObject(SYSTEM_FONT));
    for (i = 0; i < nvis; i++) {
        if (vis[i] == V_DRIVER) strcpy(line, "The driver and its controllers");
        else if (vis[i] == V_DISKS) strcpy(line, "Disks and partitions");
        else node_label(line, sizeof(line), &nodes[vis[i]]);
        SendMessage(hList, LB_ADDSTRING, 0, (LPARAM)(LPSTR)line);
        w = LOWORD(GetTextExtent(dc, line, strlen(line))) + 4 + (vis_depth(i) + 1) * IND + 8;
        if (w > maxw) maxw = w;
        if (have_key && vis_key(i) == sel_key) sel = i;
    }
    SelectObject(dc, of);
    ReleaseDC(hList, dc);
    SendMessage(hList, LB_SETHORIZONTALEXTENT, maxw, 0);
    if (nvis) SendMessage(hList, LB_SETCURSEL, sel, 0);
    SendMessage(hList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hList, NULL, TRUE);
}

static void draw_item(const DRAWITEMSTRUCT FAR *di)
{
    HDC dc = di->hDC;
    RECT r = di->rcItem;
    int i = (int)di->itemID, d, l, x, my;
    char line[160];
    HBRUSH br;
    HPEN pen, op;
    COLORREF fg, bg;
    if (i < 0 || i >= nvis) return;
    if (di->itemAction == ODA_FOCUS) {
        DrawFocusRect(dc, &r);
        return;
    }
    bg = GetSysColor((di->itemState & ODS_SELECTED) ? COLOR_HIGHLIGHT : COLOR_WINDOW);
    fg = GetSysColor((di->itemState & ODS_SELECTED) ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT);
    br = CreateSolidBrush(GetSysColor(COLOR_WINDOW));
    FillRect(dc, &r, br);
    DeleteObject(br);
    d = vis_depth(i);
    my = (r.top + r.bottom) / 2;
    pen = CreatePen(PS_SOLID, 1, RGB(128, 128, 128));
    op = SelectObject(dc, pen);
    for (l = 0; l < d; l++) {
        x = r.left + 4 + l * IND + IND / 2;
        if (l == d - 1) {
            MoveTo(dc, x, r.top);
            LineTo(dc, x, (vlines[i] & (1U << l)) ? r.bottom : my + 1);
            MoveTo(dc, x, my);
            LineTo(dc, x + IND / 2 + 1, my);
        } else if (vlines[i] & (1U << l)) {
            MoveTo(dc, x, r.top);
            LineTo(dc, x, r.bottom);
        }
    }
    SelectObject(dc, op);
    DeleteObject(pen);
    x = r.left + 4 + d * IND;
    if (vis[i] >= 0) {
        RECT m;
        HBRUSH mb = CreateSolidBrush(node_color(&nodes[vis[i]]));
        SetRect(&m, x + 1, my - 4, x + 9, my + 4);
        FillRect(dc, &m, mb);
        DeleteObject(mb);
        FrameRect(dc, &m, GetStockObject(BLACK_BRUSH));
        x += 12;
    }
    SendMessage(hList, LB_GETTEXT, i, (LPARAM)(LPSTR)line);
    SetBkColor(dc, bg);
    SetTextColor(dc, fg);
    {
        RECT t;
        DWORD ext = GetTextExtent(dc, line, strlen(line));
        SetRect(&t, x, r.top, x + LOWORD(ext) + 4, r.bottom);
        ExtTextOut(dc, x + 2, r.top + 1, ETO_OPAQUE, &t, line, strlen(line), NULL);
        if (di->itemState & ODS_FOCUS) DrawFocusRect(dc, &t);
    }
}

/* ---- details ---- */

static void set_text(void)
{
    SetWindowText(hText, text);
}

static void show_message(const char *m)
{
    struct sbuf s;
    sb_init(&s, text, TEXTSZ);
    sb_printf(&s, "%s", m);
    set_text();
}

static void show_details(void)
{
    int sel = (int)SendMessage(hList, LB_GETCURSEL, 0, 0);
    struct sbuf s;
    const struct rdcu_usbnode far *n;
    HCURSOR oc = SetCursor(LoadCursor(NULL, IDC_WAIT));
    sb_init(&s, text, TEXTSZ);
    EnableWindow(hBtn[1], FALSE);
    EnableWindow(hBtn[4], FALSE);
    if (sel < 0 || sel >= nvis) {
        if (!dos_sel) sb_printf(&s, "Not enough conventional memory for the requests to the driver.");
        else if (!have_usb) sb_printf(&s, "RDCUDOS.SYS does not answer. Load it from CONFIG.SYS.");
    } else {
        tv_details(&s, sel);
        if (vis[sel] >= 0 && (n = &nodes[vis[sel]])->type == RDCU_UN_DEV) {
            EnableWindow(hBtn[1], tl_ejectable(n));
            EnableWindow(hBtn[4], n->driver == RDCU_UD_MOUSE && tv_has_setopt());
        }
    }
    set_text();
    SetCursor(oc);
}

static void show_log(void)
{
    unsigned o;
    int r = tv_log(text, TEXTSZ, &o);
    set_text();
    if (r == RDCU_E_OK) SendMessage(hText, EM_SETSEL, 0, MAKELPARAM(o, o));
}

static void refresh(int force)
{
    if (fetch_tree() || force) {
        fill_list();
        show_details();
    }
}

/* safe removal as RDCUTRDO /E makes it (record 0024, E6; record 0012, section 6) */
static void eject(void)
{
    int sel = (int)SendMessage(hList, LB_GETCURSEL, 0, 0), r;
    unsigned dev;
    char msg[200];
    const struct rdcu_usbnode far *n;
    if (sel < 0 || sel >= nvis || vis[sel] < 0) return;
    n = &nodes[vis[sel]];
    if (n->type != RDCU_UN_DEV) return;
    dev = n->id;
    wsprintf(msg, "Prepare \"%s %s\" for removal?\n\nAll files on its drives must be closed.", (LPSTR)n->manuf, (LPSTR)n->product);
    if (MessageBox(hMain, msg, "Safe removal", MB_OKCANCEL | MB_ICONQUESTION) != IDOK) return;
    r = tv_eject(dev, msg, sizeof(msg));
    if (r > 0)
        MessageBox(hMain, msg, "Safe removal", MB_OK | MB_ICONINFORMATION);
    else
        MessageBox(hMain, msg, "Safe removal", MB_OK | MB_ICONSTOP);
    if (r >= 0) refresh(1);
}

/* ---- report ---- */

static char fname[128] = "RDCUTREE.TXT";

BOOL CALLBACK _export NameDlgProc(HWND hd, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        SetDlgItemText(hd, ID_FNAME, fname);
        SendDlgItemMessage(hd, ID_FNAME, EM_LIMITTEXT, sizeof(fname) - 1, 0);
        return TRUE;
    case WM_COMMAND:
        if (wp == IDOK) {
            GetDlgItemText(hd, ID_FNAME, fname, sizeof(fname));
            EndDialog(hd, 1);
            return TRUE;
        }
        if (wp == IDCANCEL) {
            EndDialog(hd, 0);
            return TRUE;
        }
    }
    return FALSE;
}

/* COMMDLG.DLL is not part of Windows 3.0: use it when it is there, else a simple dialog */
static int ask_name(void)
{
    typedef BOOL (FAR PASCAL *GSFN)(OPENFILENAME FAR *);
    OFSTRUCT ofs;
    HINSTANCE h;
    int ok = -1;
    if (!realmode && OpenFile("COMMDLG.DLL", &ofs, OF_EXIST) != -1) {
        h = LoadLibrary("COMMDLG.DLL");
        if ((UINT)h >= 32) {
            GSFN fn = (GSFN)GetProcAddress(h, "GetSaveFileName");
            if (fn) {
                OPENFILENAME of;
                memset(&of, 0, sizeof(of));
                of.lStructSize = sizeof(of);
                of.hwndOwner = hMain;
                of.lpstrFilter = "Text files (*.txt)\0*.txt\0All files (*.*)\0*.*\0";
                of.lpstrFile = fname;
                of.nMaxFile = sizeof(fname);
                of.lpstrDefExt = "txt";
                of.Flags = OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY;
                ok = fn(&of) ? 1 : 0;
            }
            FreeLibrary(h);
        }
    }
    if (ok < 0) {
        FARPROC p = MakeProcInstance((FARPROC)NameDlgProc, hInst);
        ok = DialogBox(hInst, MAKEINTRESOURCE(2), hMain, p) == 1;
        FreeProcInstance(p);
    }
    return ok;
}

static void save_report(void)
{
    FILE *f;
    const char *msg;
    HCURSOR oc;
    if (!ask_name()) return;
    f = fopen(fname, "wb");
    if (!f) {
        MessageBox(hMain, "Cannot create the file.", RDCU_TITLE_TREE, MB_OK | MB_ICONSTOP);
        return;
    }
    oc = SetCursor(LoadCursor(NULL, IDC_WAIT));
    msg = tv_report(f, text, TEXTSZ);
    SetCursor(oc);
    show_message(msg);
}

/* ---- window ---- */

static void layout(int w, int h)
{
    int i, x = 4, lw;
    HDC dc = GetDC(hMain);
    char t[40];
    for (i = 0; i < NBTN; i++) {
        int bw;
        GetWindowText(hBtn[i], t, sizeof(t));
        bw = LOWORD(GetTextExtent(dc, t, strlen(t))) + (i == NBTN - 1 ? 24 : 12);
        MoveWindow(hBtn[i], x, 4, bw, btnh, TRUE);
        x += bw + 4;
    }
    ReleaseDC(hMain, dc);
    lw = w * 2 / 5;
    if (lw < 150) lw = 150;
    MoveWindow(hList, 4, btnh + 8, lw, h - btnh - 12, TRUE);
    MoveWindow(hText, lw + 8, btnh + 8, w - lw - 12, h - btnh - 12, TRUE);
}

/* ---- mouse speed: the pointer speed of all USB mice and touchpads (RDCU_FN_SETOPT's
   RDCU_OPT_SPEED), kept in WIN.INI [RdcUsbWheel] RdcUsbMouseSpeed=, which RDCUWHL.EXE
   sends again when Windows starts (design record 0024, questions 652 and 803) ---- */

static int sp_old, sp_cur;

static void sp_show(HWND dlg)
{
    char t[16];
    SetScrollPos(GetDlgItem(dlg, ID_SPBAR), SB_CTL, sp_cur, TRUE);
    wsprintf(t, "%d %%", sp_cur);
    SetDlgItemText(dlg, ID_SPVAL, t);
}

/* the speed set; the speed the driver took (retlen), or -1 where it refused */
static int sp_set(int pct)
{
    unsigned long r = 0;
    if (call(RDCU_FN_SETOPT, RDCU_OPT_SPEED, (unsigned long)pct, 0, &r) != RDCU_E_OK) return -1;
    return r >= RDCU_OPT_SPEEDMIN && r <= RDCU_OPT_SPEEDMAX ? (int)r : pct;
}

static void sp_refused(HWND dlg)
{
    MessageBox(dlg, "The driver refused the speed.", "Mouse speed", MB_OK | MB_ICONSTOP);
}

BOOL CALLBACK _export SpeedProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    int v;
    switch (msg) {
    case WM_INITDIALOG:
        SetScrollRange(GetDlgItem(dlg, ID_SPBAR), SB_CTL, RDCU_OPT_SPEEDMIN, RDCU_OPT_SPEEDMAX, FALSE);
        sp_show(dlg);
        return TRUE;
    case WM_HSCROLL:
        v = sp_cur;
        switch (wp) {
        case SB_LINELEFT: v -= 5; break;
        case SB_LINERIGHT: v += 5; break;
        case SB_PAGELEFT: v -= 25; break;
        case SB_PAGERIGHT: v += 25; break;
        case SB_LEFT: v = RDCU_OPT_SPEEDMIN; break;
        case SB_RIGHT: v = RDCU_OPT_SPEEDMAX; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: v = LOWORD(lp) / 5 * 5; break;
        default: return TRUE;
        }
        if (v < RDCU_OPT_SPEEDMIN) v = RDCU_OPT_SPEEDMIN;
        if (v > RDCU_OPT_SPEEDMAX) v = RDCU_OPT_SPEEDMAX;
        if (v != sp_cur) {
            /* at once: the pointer can be tried while the box is open; shown as the driver took it */
            if ((v = sp_set(v)) < 0) sp_refused(dlg);
            else sp_cur = v;
            sp_show(dlg);
        }
        return TRUE;
    case WM_CLOSE:                  /* the box closed by its system menu or Alt+F4: as Cancel */
        SendMessage(dlg, WM_COMMAND, IDCANCEL, 0);
        return TRUE;
    case WM_COMMAND:
        if (wp == IDOK || wp == IDCANCEL) {
            if ((v = sp_set(wp == IDCANCEL ? sp_old : sp_cur)) < 0) {
                sp_refused(dlg);
                EndDialog(dlg, 0);          /* nothing saved */
                return TRUE;
            }
            sp_cur = v;
            EndDialog(dlg, wp == IDOK);
            return TRUE;
        }
        if (wp == 103) {            /* default */
            if ((v = sp_set(100)) < 0) sp_refused(dlg);
            else sp_cur = v;
            sp_show(dlg);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

static void mouse_speed(void)
{
    unsigned long r = 100;
    FARPROC fp;
    char t[16];
    if (call(RDCU_FN_SETOPT, RDCU_OPT_SPEED, RDCU_OPT_ASK, 0, &r) != RDCU_E_OK) {
        MessageBox(hMain, "RDCUDOS.SYS does not answer.", "Mouse speed", MB_OK | MB_ICONSTOP);
        return;
    }
    sp_old = sp_cur = r >= RDCU_OPT_SPEEDMIN && r <= RDCU_OPT_SPEEDMAX ? (int)r : 100;
    fp = MakeProcInstance((FARPROC)SpeedProc, hInst);
    if (DialogBox(hInst, MAKEINTRESOURCE(SPEED_DLG), hMain, (DLGPROC)fp) == 1) {
        wsprintf(t, "%d", sp_cur);
        WriteProfileString("RdcUsbWheel", "RdcUsbMouseSpeed", t);
    }
    FreeProcInstance(fp);
}

LRESULT CALLBACK _export MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    static const char *labels[NBTN] = { "&Refresh", "Safe r&emoval", "&Log", "&Save report...", "&Mouse speed...",
                                        "&Auto refresh" };
    static int tabs[1] = { 80 };
    int i;
    switch (msg) {
    case WM_CREATE:
    {
        TEXTMETRIC tm;
        HDC dc = GetDC(hwnd);
        GetTextMetrics(dc, &tm);
        ReleaseDC(hwnd, dc);
        itemh = tm.tmHeight + 2;
        if (itemh < 12) itemh = 12;
        btnh = tm.tmHeight + 10;
        for (i = 0; i < NBTN; i++)
            hBtn[i] = CreateWindow("BUTTON", labels[i], WS_CHILD | WS_VISIBLE | (i == NBTN - 1 ? BS_AUTOCHECKBOX : BS_PUSHBUTTON),
                                   0, 0, 10, 10, hwnd, (HMENU)(ID_REFRESH + i), hInst, NULL);
        hList = CreateWindow("LISTBOX", NULL, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY |
                             LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS, 0, 0, 10, 10, hwnd,
                             (HMENU)ID_LIST, hInst, NULL);
        hText = CreateWindow("EDIT", NULL, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                             ES_AUTOVSCROLL, 0, 0, 10, 10, hwnd, (HMENU)ID_TEXT, hInst, NULL);
        SendMessage(hText, EM_SETTABSTOPS, 1, (LPARAM)(int FAR *)tabs);
        if (win30) {
            FARPROC p = MakeProcInstance((FARPROC)RoEditProc, hInst);
            edit_proc = (FARPROC)GetWindowLong(hText, GWL_WNDPROC);
            SetWindowLong(hText, GWL_WNDPROC, (LONG)p);
        }
        EnableWindow(hBtn[1], FALSE);
        EnableWindow(hBtn[4], FALSE);
        SendMessage(hBtn[NBTN - 1], BM_SETCHECK, 1, 0);
        return 0;
    }
    case WM_SETFOCUS:
        /* the keyboard to the list, at the start and after every dialog (record 0024, E7) */
        SetFocus(hList);
        return 0;
    case WM_MEASUREITEM:
        ((MEASUREITEMSTRUCT FAR *)lp)->itemHeight = itemh;
        return TRUE;
    case WM_DRAWITEM:
        /* Windows 3.0 passes 0 in wParam: the control is identified by CtlID */
        if (((const DRAWITEMSTRUCT FAR *)lp)->CtlID == ID_LIST) draw_item((const DRAWITEMSTRUCT FAR *)lp);
        return TRUE;
    case WM_CTLCOLOR:
        /* the check box on the button face colored window */
        if (HIWORD(lp) == CTLCOLOR_BTN) {
            if (!face) face = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
            SetBkColor((HDC)wp, GetSysColor(COLOR_BTNFACE));
            return (LRESULT)(UINT)face;
        }
        break;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO FAR *)lp)->ptMinTrackSize.x = 540;
        ((MINMAXINFO FAR *)lp)->ptMinTrackSize.y = 240;
        return 0;
    case WM_SIZE:
        if (wp != SIZEICONIC) layout(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_TIMER:
        refresh(0);
        return 0;
    case WM_COMMAND:
        /* each command gives the keyboard back to the list (record 0024, E7) */
        switch (wp) {
        case ID_REFRESH: refresh(1); SetFocus(hList); return 0;
        case ID_EJECT: eject(); SetFocus(hList); return 0;
        case ID_LOG: show_log(); SetFocus(hList); return 0;
        case ID_SAVE: save_report(); SetFocus(hList); return 0;
        case ID_SPEED: mouse_speed(); SetFocus(hList); return 0;
        case ID_AUTO:
            if (SendMessage(hBtn[NBTN - 1], BM_GETCHECK, 0, 0)) {
                if (!timer_id) timer_id = SetTimer(hwnd, 1, 2000, NULL);
            } else if (timer_id) {
                KillTimer(hwnd, 1);
                timer_id = 0;
            }
            SetFocus(hList);
            return 0;
        case ID_LIST:
            if (HIWORD(lp) == LBN_SELCHANGE) show_details();
            return 0;
        }
        break;
    case WM_DESTROY:
        if (timer_id) KillTimer(hwnd, 1);
        if (face) DeleteObject(face);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

/* the details text on Windows 3.0, which ignores ES_READONLY (a Windows 3.1 style): the
   keys and clipboard commands that would change it are dropped, selecting and copying work */
LRESULT CALLBACK _export RoEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CHAR:
        if (wp == 3) break;                         /* Ctrl+C */
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_DELETE || (wp == VK_INSERT && GetKeyState(VK_SHIFT) < 0)) return 0;
        break;
    case WM_CUT: case WM_PASTE: case WM_CLEAR: case WM_UNDO:
        return 0;
    }
    return CallWindowProc(edit_proc, hwnd, msg, wp, lp);
}

/* Alt with a button's underlined letter, and Tab between the list and the details,
   answered here: the window is not a dialog, so nothing else answers them (record 0024,
   E7); 1 where the message was taken */
static int key_command(const MSG *m)
{
    static const char keys[NBTN] = { 'R', 'E', 'L', 'S', 'M', 'A' };
    int i;
    if (m->message == WM_KEYDOWN && m->wParam == VK_TAB && (m->hwnd == hList || m->hwnd == hText)) {
        SetFocus(m->hwnd == hList ? hText : hList);
        return 1;
    }
    if (m->message != WM_SYSKEYDOWN) return 0;
    for (i = 0; i < NBTN; i++) {
        if (m->wParam != (WPARAM)keys[i]) continue;
        if (!IsWindowEnabled(hBtn[i])) return 1;
        if (i == NBTN - 1) SendMessage(hBtn[i], BM_SETCHECK, !SendMessage(hBtn[i], BM_GETCHECK, 0, 0), 0);
        PostMessage(hMain, WM_COMMAND, ID_REFRESH + i, MAKELPARAM(hBtn[i], BN_CLICKED));
        return 1;
    }
    return 0;
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hprev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    MSG m;
    DWORD d;
    int cx = GetSystemMetrics(SM_CXSCREEN), cy = GetSystemMetrics(SM_CYSCREEN), w, h, i;
    (void)cmd;
    hInst = hi;
    realmode = !(GetWinFlags() & WF_PMODE);
    {
        WORD v = LOWORD(GetVersion());
        win30 = LOBYTE(v) < 3 || (LOBYTE(v) == 3 && HIBYTE(v) < 10);
    }
    text = (char *)tl_alloc(TEXTSZ);
    if (!text) return 0;
    if (!hprev) {
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc = MainProc;
        wc.hInstance = hi;
        wc.hIcon = LoadIcon(hi, MAKEINTRESOURCE(1));
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = "RdcUsbTree";
        if (!RegisterClass(&wc)) return 0;
    }
    for (d = 0; !d && dosbuf >= 8192U; dosbuf -= 8192U) {
        d = GlobalDosAlloc(dosbuf);
        if (d) break;
    }
    dos_sel = LOWORD(d);
    dos_seg = HIWORD(d);
    pb = dos_sel ? find() : NULL;
    have_usb = pb != NULL;
    away = have_usb && (pb[RDCU_PB_STATE] == RDCU_ST_WINDOWS || pb[RDCU_PB_STATE] == RDCU_ST_ASIDE);
    /* the shared views' port (record 0043, section 4) */
    tv.call = call;
    tv.data = dosdata();
    tv.datalen = DOSBUF - 64;
    tv.intr = real_int;
    tv.pb = pb;
    tv.have_usb = have_usb;
    tv.away = away;
    tv_see();                           /* 386 enhanced mode: Windows' driver may serve the tree */
    away = tv.away;
    w = cx - 40 > 760 ? 760 : cx - 8;
    h = cy - 60 > 520 ? 520 : cy - 60;
    hMain = CreateWindow("RdcUsbTree", RDCU_TITLE_TREE, WS_OVERLAPPEDWINDOW, (cx - w) / 2, (cy - h) / 3, w, h,
                         NULL, NULL, hi, NULL);
    ShowWindow(hMain, show);
    UpdateWindow(hMain);
    fetch_tree();
    fill_list();
    if (have_usb) {
        /* start on the first device, or on the driver's entry */
        for (i = 0; i < nvis; i++)
            if (vis[i] >= 0 && nodes[vis[i]].type == RDCU_UN_DEV && nodes[vis[i]].driver != RDCU_UD_HUB) break;
        SendMessage(hList, LB_SETCURSEL, i < nvis ? i : 0, 0);
        show_details();
    } else if (other_major >= 0) {
        char t[120];
        wsprintf(t, "This RDCUTR16 reads interface version %u; the driver has %d.", RDCU_API_MAJOR, other_major);
        show_message(t);
    } else {
        show_message(dos_sel ? "RDCUDOS.SYS does not answer. Load it from CONFIG.SYS."
                             : "Not enough conventional memory for the requests to the driver.");
    }
    if (have_usb && !away) timer_id = SetTimer(hMain, 1, 2000, NULL);
    else SendMessage(hBtn[NBTN - 1], BM_SETCHECK, 0, 0);
    if (away) EnableWindow(hBtn[NBTN - 1], FALSE);
    SetFocus(hList);
    while (GetMessage(&m, NULL, 0, 0)) {
        if (key_command(&m)) continue;
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
    if (dos_sel) GlobalDosFree(dos_sel);
    return 0;
}
