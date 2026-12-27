/* rdcutr12.c - RDCUTR12.EXE: the USB Tree of RDCUDOS.SYS for Windows 1.0x and 2.x in real
   mode (design record 0043, section 3). The window of RDCUTR16.EXE (record 0024, section
   4) made with what Windows 1.04 and 2.03 both have: a list of text lines with the tree's
   lines drawn as characters (rdcutrui.c), the details in an edit control with the TABs
   made spaces, the six buttons, the two dialogs of rdcutree.rc; the views over the driver
   are the shared ones (rdcutrvw.c), the list and its texts rdcutrls.c's. Built as a
   program for Windows 3.x and given the fields of Windows 1.0x and 2.x by
   scripts/neoldwin.py (expected version 0201h, record 0043, section 3.2).

   Written new in rdc-usb-dos. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dos.h>
#include <i86.h>
#include "rdcutrvw.h"
#include "rdcutrui.h"
#include "rdcucall.h"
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
/* the details: Windows 1 and 2 keep an edit control's text in the program's own data
   segment, so the pane holds less than RDCUTR16's 30,000 bytes (record 0043, section 3.3) */
#define TEXTSZ      12000U
#define TABCOL      24

/* Open Watcom's start-up code for Windows asks KERNEL and KEYBOARD for these two, which
   Windows 1.04 and 2.03 do not have (KERNEL ordinal 207, KEYBOARD ordinal 132); the
   program's own answers for a single-byte code page are linked in their place, so that
   the program imports only what both have (record 0043, section 3.2) */
int WINAPI GetKBCodePage(void)
{
    return 437;
}

BOOL WINAPI IsDBCSLeadByte(BYTE c)
{
    (void)c;
    return FALSE;
}

static HANDLE hInst;
static HWND hMain, hList, hText, hBtn[NBTN];
static unsigned char __far *dosmem;     /* the request at 0, the answers at 64 */
static unsigned dosbuf;
static char *text, *shown;              /* the details' text, and as the pane shows it */
static int have_usb, away, win1, other_major = -1;
static unsigned char __far *pb;
static unsigned char mplex;
static int auto_active;
static int btnh, confirming;
static FARPROC edit_proc, edit_instance;
LRESULT CALLBACK _export RoEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

/* the change check's copy and the details' text from fixed global memory, which does not
   move in real mode (record 0024, E12) */
void TL_FAR *tl_alloc(unsigned long n)
{
    HANDLE h = GlobalAlloc(GMEM_FIXED, n);
    return h ? GlobalLock(h) : NULL;
}

/* ---- the driver: Windows 1 and 2 run in real mode only, so INT 2Fh is made directly ---- */

static unsigned call_api(struct rdcu_apireq *q, void *ctx)
{
    union REGS r;
    struct SREGS sr;
    (void)ctx;
    memset(&r, 0, sizeof(r));
    segread(&sr);
    r.h.ah = mplex;
    r.h.al = RDCU_AL_CALL;
    sr.es = FP_SEG((void __far *)q);
    r.x.bx = FP_OFF((void __far *)q);
    int86x(0x2F, &r, &r, &sr);
    return r.x.ax;
}

/* about 55 ms, as RDCUTR16 waits between two tries */
static void tick_wait(void *ctx)
{
    DWORD t = GetTickCount();
    (void)ctx;
    while (GetTickCount() - t < 55)
        ;
}

static int call(unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2, unsigned long *retlen)
{
    struct rdcu_apireq __far *q = (struct rdcu_apireq __far *)dosmem;
    int r;
    if (!dosmem || !pb) return RDCU_E_NOCORE;
    r = rc_call(q, fn, a0, a1, a2, ((unsigned long)FP_SEG(dosmem) << 16) | (FP_OFF(dosmem) + 64), dosbuf - 64,
                call_api, tick_wait, NULL);
    if (retlen) *retlen = q->retlen;
    return r;
}

static int real_int(int n, unsigned ax, unsigned bx, unsigned dx, unsigned *dxout)
{
    union REGS r;
    memset(&r, 0, sizeof(r));
    r.x.ax = ax;
    r.x.bx = bx;
    r.x.dx = dx;
    int86(n, &r, &r);
    if (dxout) *dxout = r.x.dx;
    return 1;
}

static unsigned char __far *detect(unsigned char id)
{
    union REGS r;
    struct SREGS sr;
    memset(&r, 0, sizeof(r));
    segread(&sr);
    r.h.ah = id;
    r.h.al = 0;
    r.x.bx = 0;
    r.x.cx = 0;
    int86x(0x2F, &r, &r, &sr);
    if (r.h.al != 0xFF || r.x.bx != RDCU_MX_BX || r.x.cx != RDCU_MX_CX) return NULL;
    return MK_FP(sr.es, r.x.di);
}

/* the driver among the ids C0h to FFh (record 0007, sections 3.1 and 3.2) */
static unsigned char __far *find(void)
{
    unsigned id;
    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        unsigned char __far *b = detect((unsigned char)id);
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

/* ---- the list and the details ---- */

static unsigned long sel_key;
static int have_key;

static void remember_selection(void)
{
    int sel = (int)SendMessage(hList, LB_GETCURSEL, 0, 0);
    have_key = sel >= 0 && sel < nvis;
    if (have_key) sel_key = vis_key(sel);
}

static void fill_list(void)
{
    int i, sel = 0;
    char line[200];
    if (have_usb) tl_fill(1, away);
    else nvis = 0;
    SendMessage(hList, WM_SETREDRAW, FALSE, 0);
    SendMessage(hList, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < nvis; i++) {
        if (vis[i] == V_DRIVER) strcpy(line, "The driver and its controllers");
        else if (vis[i] == V_DISKS) strcpy(line, "Disks and partitions");
        else {
            unsigned n = tu_prefix(line, sizeof(line), vis_depth(i), vlines[i]);
            node_label(line + n, sizeof(line) - n, &nodes[vis[i]]);
        }
        SendMessage(hList, LB_ADDSTRING, 0, (LPARAM)(LPSTR)line);
        if (have_key && vis_key(i) == sel_key) sel = i;
    }
    if (nvis) SendMessage(hList, LB_SETCURSEL, sel, 0);
    SendMessage(hList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hList, NULL, TRUE);
}

/* the text into the pane: each TAB made spaces up to column TABCOL, as the report's
   columns are (Windows 1 and 2 have no tab stops in an edit control) */
static void set_text(void)
{
    unsigned i, o = 0, col = 0;
    const unsigned limit = TEXTSZ - sizeof("\r\n[Text cut]");
    for (i = 0; text[i] && o < limit; i++) {
        char c = text[i];
        if (c == '\t') {
            do shown[o++] = ' ';
            while (++col < TABCOL && o < limit);
            continue;
        }
        shown[o++] = c;
        col = c == '\n' || c == '\r' ? 0 : col + 1;
    }
    shown[o] = 0;
    if (text[i]) strcpy(shown + o, "\r\n[Text cut]");
    SetWindowText(hText, shown);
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
    const struct rdcu_usbnode TL_FAR *n;
    HCURSOR oc = SetCursor(LoadCursor(NULL, IDC_WAIT));
    sb_init(&s, text, TEXTSZ);
    EnableWindow(hBtn[1], FALSE);
    EnableWindow(hBtn[4], FALSE);
    if (sel < 0 || sel >= nvis) {
        if (!dosmem) sb_printf(&s, "Not enough memory for the requests to the driver.");
        else if (other_major >= 0)
            sb_printf(&s, "This RDCUTR12 reads interface version %u; the driver has %d.", RDCU_API_MAJOR, other_major);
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

static void redraw_tree(void)
{
    fill_list();
    show_details();
}

static void refresh(void)
{
    remember_selection();
    tv_fetch();
    redraw_tree();
}

static int start_refresh(unsigned ms)
{
    return SetTimer(hMain, 1, ms, NULL) != 0;
}

static void stop_refresh(void)
{
    KillTimer(hMain, 1);
}

static void set_auto_refresh(int checked)
{
    auto_active = tv_auto_set(auto_active, checked, start_refresh, stop_refresh);
    SendMessage(hBtn[NBTN - 1], BM_SETCHECK, auto_active, 0);
}

static void show_log(void)
{
    unsigned o;
    tv_log(text, TEXTSZ, &o);
    set_text();
    o = (unsigned)strlen(shown);
    SendMessage(hText, EM_SETSEL, 0, MAKELPARAM(o, o));
}

static void eject(void)
{
    int sel = (int)SendMessage(hList, LB_GETCURSEL, 0, 0);
    char msg[300];
    unsigned dev;
    int answer;
    const struct rdcu_usbnode TL_FAR *n;
    if (sel < 0 || sel >= nvis || vis[sel] < 0) return;
    n = &nodes[vis[sel]];
    if (n->type != RDCU_UN_DEV || !tl_ejectable(n)) return;
    dev = n->id;
    sprintf(msg, "Prepare \"%.40s %.40s\" for removal?\n\nAll files on its drives must be closed.", n->manuf, n->product);
    confirming = 1;
    answer = MessageBox(hMain, msg, "Safe removal", MB_OKCANCEL | MB_ICONQUESTION);
    confirming = 0;
    if (answer != IDOK) return;
    answer = tv_eject(dev, msg, sizeof(msg));
    MessageBox(hMain, msg, "Safe removal", MB_OK | (answer > 0 ? MB_ICONASTERISK : MB_ICONHAND));
    if (answer >= 0) refresh();
}

/* ---- the report ---- */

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

static void save_report(void)
{
    FILE *f;
    const char *msg;
    FARPROC p = MakeProcInstance((FARPROC)NameDlgProc, hInst);
    int ok;
    HCURSOR oc;
    if (!p) return;
    ok = DialogBox(hInst, MAKEINTRESOURCE(2), hMain, p) == 1;
    FreeProcInstance(p);
    if (!ok) return;
    f = fopen(fname, "wb");
    if (!f) {
        MessageBox(hMain, "Cannot create the file.", RDCU_TITLE_TREE, MB_OK | MB_ICONHAND);
        return;
    }
    oc = SetCursor(LoadCursor(NULL, IDC_WAIT));
    msg = tv_report(f, text, TEXTSZ);
    SetCursor(oc);
    show_message(msg);
}

/* ---- the mouse speed: RDCU_FN_SETOPT's pointer speed at once, as RDCUTR16 sets it
   (record 0024, question 652); not saved, since no helper sends it again when Windows 1
   or 2 starts (record 0043, section 3.4) ---- */

static struct tv_speed speed;

static void sp_show(HWND dlg)
{
    char t[16];
    SetScrollPos(GetDlgItem(dlg, ID_SPBAR), SB_CTL, speed.current, TRUE);
    sprintf(t, "%d %%", speed.current);
    SetDlgItemText(dlg, ID_SPVAL, t);
}

static void sp_refused(HWND dlg)
{
    MessageBox(dlg, "The driver refused the speed.", "Mouse speed", MB_OK | MB_ICONHAND);
}

BOOL CALLBACK _export SpeedProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    int v;
    switch (msg) {
    case WM_INITDIALOG:
        if (win1) SetDlgItemText(dlg, 103, "Default");
        SetScrollRange(GetDlgItem(dlg, ID_SPBAR), SB_CTL, RDCU_OPT_SPEEDMIN, RDCU_OPT_SPEEDMAX, FALSE);
        sp_show(dlg);
        return TRUE;
    case WM_HSCROLL:
        v = speed.current;
        switch (wp) {
        case SB_LINEUP: v -= 5; break;
        case SB_LINEDOWN: v += 5; break;
        case SB_PAGEUP: v -= 25; break;
        case SB_PAGEDOWN: v += 25; break;
        case SB_TOP: v = RDCU_OPT_SPEEDMIN; break;
        case SB_BOTTOM: v = RDCU_OPT_SPEEDMAX; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: v = LOWORD(lp) / 5 * 5; break;
        default: return TRUE;
        }
        v = tv_speed_scroll(&speed, v);
        if (v < 0) sp_refused(dlg);
        if (v) sp_show(dlg);
        return TRUE;
    case WM_CLOSE:
        SendMessage(dlg, WM_COMMAND, IDCANCEL, 0);
        return TRUE;
    case WM_COMMAND:
        if (wp == IDOK || wp == IDCANCEL) {
            if (!tv_speed_close(&speed, wp == IDOK)) sp_refused(dlg);
            EndDialog(dlg, wp == IDOK);
            return TRUE;
        }
        if (wp == 103) {
            if (!tv_speed_default(&speed)) sp_refused(dlg);
            sp_show(dlg);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

static void mouse_speed(void)
{
    FARPROC fp;
    if (!tv_speed_open(&speed)) {
        MessageBox(hMain, "RDCUDOS.SYS does not answer.", "Mouse speed", MB_OK | MB_ICONHAND);
        return;
    }
    fp = MakeProcInstance((FARPROC)SpeedProc, hInst);
    if (!fp) return;
    DialogBox(hInst, MAKEINTRESOURCE(SPEED_DLG), hMain, fp);
    FreeProcInstance(fp);
}

/* ---- the window ---- */

static void layout(HWND hwnd, int w, int h)
{
    int i, x = 4, lw;
    HDC dc = GetDC(hwnd);
    char t[40];
    for (i = 0; i < NBTN; i++) {
        int bw;
        GetWindowText(hBtn[i], t, sizeof(t));
        bw = LOWORD(GetTextExtent(dc, t, strlen(t))) + (i == NBTN - 1 ? 24 : 12);
        MoveWindow(hBtn[i], x, 4, bw, btnh, TRUE);
        x += bw + 4;
    }
    ReleaseDC(hwnd, dc);
    lw = w * 2 / 5;
    if (lw < 150) lw = 150;
    MoveWindow(hList, 4, btnh + 8, lw, h - btnh - 12, TRUE);
    MoveWindow(hText, lw + 8, btnh + 8, w - lw - 12, h - btnh - 12, TRUE);
}

LRESULT CALLBACK _export MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    /* Windows 1.0x draws a button's & as it is (read on 1.04): the labels without it there */
    static const char *labels[NBTN] = { "&Refresh", "Safe r&emoval", "&Log", "&Save report...", "&Mouse speed...",
                                        "&Auto refresh" };
    static const char *labels1[NBTN] = { "Refresh", "Safe removal", "Log", "Save report...", "Mouse speed...",
                                         "Auto refresh" };
    int i;
    switch (msg) {
    case WM_CREATE:
    {
        TEXTMETRIC tm;
        HDC dc = GetDC(hwnd);
        GetTextMetrics(dc, &tm);
        ReleaseDC(hwnd, dc);
        btnh = tm.tmHeight + 10;
        for (i = 0; i < NBTN; i++)
            hBtn[i] = CreateWindow("BUTTON", win1 ? labels1[i] : labels[i],
                                   WS_CHILD | WS_VISIBLE | (i == NBTN - 1 ? BS_AUTOCHECKBOX : BS_PUSHBUTTON),
                                   0, 0, 10, 10, hwnd, (HMENU)(ID_REFRESH + i), hInst, NULL);
        hList = CreateWindow("LISTBOX", NULL, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY,
                             0, 0, 10, 10, hwnd, (HMENU)ID_LIST, hInst, NULL);
        hText = CreateWindow("EDIT", NULL, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | ES_MULTILINE |
                             ES_AUTOVSCROLL, 0, 0, 10, 10, hwnd, (HMENU)ID_TEXT, hInst, NULL);
        /* the details read only: Windows 1 and 2 have no ES_READONLY (Windows 3.0's way, record 0024, E8) */
        if (!hList || !hText) return -1;
        for (i = 0; i < NBTN; i++)
            if (!hBtn[i]) return -1;
        edit_instance = MakeProcInstance((FARPROC)RoEditProc, hInst);
        if (!edit_instance) return -1;
        edit_proc = (FARPROC)GetWindowLong(hText, GWL_WNDPROC);
        SetWindowLong(hText, GWL_WNDPROC, (LONG)edit_instance);
        EnableWindow(hBtn[1], FALSE);
        EnableWindow(hBtn[4], FALSE);
        return 0;
    }
    case WM_SETFOCUS:
        SetFocus(hList);
        return 0;
    case WM_SIZE:
        if (wp != SIZEICONIC) layout(hwnd, LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_TIMER:
        if (tv_auto_tick(auto_active, confirming, remember_selection)) redraw_tree();
        return 0;
    case WM_COMMAND:
        switch (wp) {
        case ID_REFRESH: refresh(); SetFocus(hList); return 0;
        case ID_EJECT: eject(); SetFocus(hList); return 0;
        case ID_LOG: show_log(); SetFocus(hList); return 0;
        case ID_SAVE: save_report(); SetFocus(hList); return 0;
        case ID_SPEED: mouse_speed(); SetFocus(hList); return 0;
        case ID_AUTO:
            set_auto_refresh(SendMessage(hBtn[NBTN - 1], BM_GETCHECK, 0, 0) != 0);
            SetFocus(hList);
            return 0;
        case ID_LIST:
            if (HIWORD(lp) == LBN_SELCHANGE) show_details();
            return 0;
        }
        break;
    case WM_DESTROY:
        auto_active = tv_auto_set(auto_active, 0, start_refresh, stop_refresh);
        if (edit_instance) {
            SetWindowLong(hText, GWL_WNDPROC, (LONG)edit_proc);
            FreeProcInstance(edit_instance);
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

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

/* Alt with a button's letter, and Tab between the list and the details (record 0024, E7) */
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
    int i;
    (void)cmd;
    hInst = hi;
    win1 = LOBYTE(LOWORD(GetVersion())) < 2;
    text = (char *)tl_alloc(TEXTSZ);
    shown = (char *)tl_alloc(TEXTSZ);
    if (!text || !shown) return 0;
    if (!hprev) {
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc = MainProc;
        wc.hInstance = hi;
        wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = GetStockObject(WHITE_BRUSH);
        wc.lpszClassName = "RdcUsbTree";
        if (!RegisterClass(&wc)) return 0;
    }
    /* the requests' memory: fixed global memory is below 1 MB in real mode, so its address
       is the one the driver is given; 32 KB down to 8 KB */
    for (dosbuf = 32768U; dosbuf >= 8192U; dosbuf -= 8192U)
        if ((dosmem = (unsigned char __far *)tl_alloc(dosbuf)) != NULL) break;
    pb = dosmem ? find() : NULL;
    have_usb = pb != NULL;
    away = have_usb && (pb[RDCU_PB_STATE] == RDCU_ST_WINDOWS || pb[RDCU_PB_STATE] == RDCU_ST_ASIDE);
    tv.call = call;
    tv.data = dosmem ? dosmem + 64 : NULL;
    tv.datalen = dosmem ? dosbuf - 64 : 0;
    tv.intr = real_int;
    tv.pb = pb;
    tv.have_usb = have_usb;
    tv.away = away;
    hMain = CreateWindow("RdcUsbTree", RDCU_TITLE_TREE, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, 0, CW_USEDEFAULT, 0,
                         NULL, NULL, hi, NULL);
    if (!hMain) return 0;
    ShowWindow(hMain, show);
    UpdateWindow(hMain);
    tv_fetch();
    fill_list();
    if (have_usb) {
        for (i = 0; i < nvis; i++)
            if (vis[i] >= 0 && nodes[vis[i]].type == RDCU_UN_DEV && nodes[vis[i]].driver != RDCU_UD_HUB) break;
        SendMessage(hList, LB_SETCURSEL, i < nvis ? i : 0, 0);
    }
    show_details();
    set_auto_refresh(1);
    if (!tv_auto_available()) EnableWindow(hBtn[NBTN - 1], FALSE);
    if (!have_usb) {
        EnableWindow(hBtn[2], FALSE);
        EnableWindow(hBtn[3], FALSE);
    }
    SetFocus(hList);
    while (GetMessage(&m, NULL, 0, 0)) {
        if (key_command(&m)) continue;
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
    return 0;
}
