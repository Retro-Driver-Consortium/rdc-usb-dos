/*
 * rdcutrfs.c - RDCUTRFS.EXE, the full-screen USB Tree of RDCUDOS.SYS for DOS (design
 * record 0043, section 5): the tree on the left with its branches folded and unfolded by
 * the keys, the details of the entry chosen on the right (a controller, a port, a device
 * with its driver, speed, power, disks, drive letters and descriptors, the driver's own
 * entry, the disks), safe removal after a question, refresh by hand and every 2 seconds,
 * the log and the report. A 16-bit real-mode DOS program, large model; text mode of 25 or
 * 50 rows, colour or monochrome; the keyboard by INT 16h and a mouse by INT 33h where one
 * answers. It calls the driver through INT 2Fh as design record 0007 gives the interface,
 * and its views and layout are the shared ones: rdcutrls.c, rdcutrvw.c and rdcutrui.c.
 *
 * Written new in rdc-usb-dos.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dos.h>
#include <i86.h>
#include <bios.h>
#include "rdcutrvw.h"
#include "rdcutrui.h"
#include "rdcucall.h"
#include "../wintools/rdcutitl.h"

#define BIGSZ       32768U          /* the driver's answers */
#define TEXTSZ      30000U          /* the details' text, as RDCUTR16's pane */
#define MAXLINES    1600            /* the details' lines kept */
#define TICKS_AUTO  36              /* about 2 seconds of the BIOS's clock */
#define NO_KEY      0xFFFFFFFFUL    /* vis_key uses at most 25 bits */

static struct rdcu_apireq req;
static unsigned char __far *big;
static unsigned char __far *pb;
static unsigned char mplex;
static int other_major = -1;
static char *text;
static unsigned *lstart;
static unsigned char *lcont;
static int nlines;

/* the screen */
static unsigned short __far *vram;
static int mono, set50, mouse;
static unsigned video_mode, video_page, video_stride;
static struct tu_lay L;
static unsigned short cursor_shape;

/* the list as shown */
static int depth[MAXVIS], shown[MAXVIS], nshown;
static unsigned long keys[MAXVIS];
static struct tu_fold fold;
static int sel, top, focus, dtop, autor = 1, logview;
static char status[132];

/* the change check's copy and the details' text from the C library's heap: a DOS
   program's heap does not move (record 0024, E12, is Windows' real mode) */
void TL_FAR *tl_alloc(unsigned long n)
{
    return n > 0xFFF0UL ? NULL : malloc((size_t)n);
}

/* ---- the driver ---- */

/* INT 2Fh AL 01h with ES:BX at the request block q, for rc_call: the AX it gave */
static unsigned call_api(struct rdcu_apireq *q, void *ctx)
{
    union REGS r;
    struct SREGS sr;
    (void)ctx;
    memset(&r, 0, sizeof(r));
    segread(&sr);
    r.h.ah = mplex;
    r.h.al = 0x01;
    sr.es = FP_SEG((void __far *)q);
    r.x.bx = FP_OFF((void __far *)q);
    int86x(0x2F, &r, &r, &sr);
    return r.x.ax;
}

/* one tick of the BIOS's clock, about 55 ms */
static void tick_wait(void *ctx)
{
    volatile unsigned long __far *ticks = (volatile unsigned long __far *)MK_FP(0x40, 0x6C);
    unsigned long t = *ticks;
    (void)ctx;
    while (*ticks == t)
        ;
}

/* the views' call: the answer at big, its status from AX, RDCU_E_BUSY tried again
   (rdcucall.c; record 0007, section 3.3) */
static int call(unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2, unsigned long *retlen)
{
    int r = rc_call(&req, fn, a0, a1, a2, ((unsigned long)FP_SEG(big) << 16) | FP_OFF(big), BIGSZ,
                    call_api, tick_wait, NULL);
    if (retlen) *retlen = req.retlen;
    return r;
}

/* a real-mode interrupt with AX, BX and DX, for safe removal's steps; always made in DOS */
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

/* the answer of the installation check at multiplex id id: the public block, or NULL
   (record 0007, section 3.1) */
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

/* the driver among the ids C0h to FFh: its public block with the signature RDCB and this
   program's major version (record 0007, sections 3.1 and 3.2) */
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

static unsigned long ticks(void)
{
    volatile unsigned short __far *clock = (volatile unsigned short __far *)MK_FP(0x40, 0x6C);
    unsigned hi, lo;
    /* A 16-bit read can straddle a carry, including the BIOS's midnight reset. */
    do {
        hi = clock[1];
        lo = clock[0];
    } while (hi != clock[1]);
    return ((unsigned long)hi << 16) | lo;
}

/* ---- the screen ---- */

static void video_close(unsigned cursor_pos);

static int video_open(int want50)
{
    union REGS r;
    unsigned cursor_pos;
    int ega;
    r.h.ah = 0x0F;
    int86(0x10, &r, &r);
    video_mode = r.h.al & 0x7F;
    video_page = r.h.bh;
    /* Leave OEM modes available for wider text screens. */
    if (video_mode >= 4 && video_mode <= 0x13 && video_mode != 7) return -1;
    if (video_mode == 7) mono = 1;
    r.h.ah = 0x03;
    r.h.bh = (unsigned char)video_page;
    int86(0x10, &r, &r);
    cursor_shape = r.x.cx;
    cursor_pos = r.x.dx;
    r.h.ah = 0x12;                  /* EGA or later: BL is no longer 10h */
    r.h.bl = 0x10;
    int86(0x10, &r, &r);
    ega = r.h.bl != 0x10;
    if (want50 && ega && (video_mode <= 3 || video_mode == 7)) {
        r.x.ax = 0x1112;            /* the 8x8 font: 50 rows on a VGA, 43 on an EGA */
        r.h.bl = 0;
        int86(0x10, &r, &r);
        set50 = 1;
        r.x.ax = 0x0500;
        int86(0x10, &r, &r);
    }
    video_stride = *(unsigned short __far *)MK_FP(0x40, 0x4A);
    if (tu_layout(&L, ega ? *(unsigned char __far *)MK_FP(0x40, 0x84) + 1 : 25, video_stride)) {
        if (set50) video_close(cursor_pos);
        return -1;
    }
    vram = (unsigned short __far *)MK_FP(video_mode == 7 ? 0xB000 : 0xB800,
                                        *(unsigned short __far *)MK_FP(0x40, 0x4E));
    r.h.ah = 0x01;
    r.x.cx = 0x2000;                /* the cursor hidden */
    int86(0x10, &r, &r);
    return 0;
}

static void video_close(unsigned cursor_pos)
{
    union REGS r;
    unsigned x, y;
    if (set50) {
        r.x.ax = video_mode;        /* the original width, back to 25 rows */
        int86(0x10, &r, &r);
        r.x.ax = 0x0500 | video_page;
        int86(0x10, &r, &r);
        set50 = 0;
    } else {
        for (y = 0; y < (unsigned)L.rows; y++)
            for (x = 0; x < (unsigned)L.cols; x++) vram[y * video_stride + x] = 0x0720;
    }
    r.h.ah = 0x01;
    r.x.cx = cursor_shape;
    int86(0x10, &r, &r);
    r.h.ah = 0x02;
    r.h.bh = (unsigned char)video_page;
    r.x.dx = cursor_pos;
    int86(0x10, &r, &r);
}

/* s at row y, column x, at most w characters, padded with spaces to w */
static void put(int y, int x, const char *s, unsigned char a, int w)
{
    unsigned short __far *p;
    if (y < 0 || y >= L.rows || x >= L.cols) return;
    if (x + w > L.cols) w = L.cols - x;
    p = vram + y * video_stride + x;
    while (w-- > 0) *p++ = (unsigned short)((a << 8) | (unsigned char)(*s ? *s++ : ' '));
}

static void putc_at(int y, int x, unsigned char c, unsigned char a)
{
    if (y >= 0 && y < L.rows && x >= 0 && x < L.cols) vram[y * video_stride + x] = (unsigned short)((a << 8) | c);
}

static void mouse_show(int on)
{
    union REGS r;
    if (!mouse) return;
    r.x.ax = on ? 1 : 2;
    int86(0x33, &r, &r);
}

/* ---- the list ---- */

static void reindex(void)
{
    nlines = tu_index(text, L.det_w - 1, 24, lstart, lcont, MAXLINES);
    dtop = 0;
}

static int sel_vis(void)
{
    return sel >= 0 && sel < nshown ? shown[sel] : -1;
}

static void details(void)
{
    struct sbuf s;
    int i = sel_vis();
    sb_init(&s, text, TEXTSZ);
    logview = 0;
    if (!big) sb_printf(&s, "Not enough memory for the requests to the driver.");
    else if (!tv.have_usb && other_major >= 0)
        sb_printf(&s, "This RDCUTRFS reads interface version %u; the driver has %d.", RDCU_API_MAJOR, other_major);
    else if (!tv.have_usb) sb_printf(&s, "RDCUDOS.SYS does not answer. Load it from CONFIG.SYS.");
    else tv_details(&s, i);
    reindex();
}

/* the list made again from the nodes, the entry chosen kept by its key */
static unsigned long selected_key(void)
{
    int i = sel_vis();
    return i >= 0 ? keys[i] : NO_KEY;
}

static int relist(unsigned long k)
{
    int i;
    if (tv.have_usb) tl_fill(1, tv.away);
    else nvis = 0;
    for (i = 0; i < nvis; i++) {
        depth[i] = vis_depth(i);
        keys[i] = vis_key(i);
    }
    nshown = tu_shown(shown, depth, keys, nvis, &fold);
    i = tu_find_shown(shown, keys, nshown, k);
    sel = i < 0 ? 0 : i;
    return i >= 0;
}

static int refresh(int force)
{
    unsigned long key = selected_key();
    int old_top = dtop, was_log = logview, kept;
    if (!tv_fetch() && !force) return 0;
    kept = relist(key);
    details();
    if (kept && !was_log) dtop = tu_scroll(old_top, old_top, L.height, nlines);
    return 1;
}

static void label(char *out, unsigned size, int i)
{
    if (vis[i] == V_DRIVER) strcpy(out, "The driver and its controllers");
    else if (vis[i] == V_DISKS) strcpy(out, "Disks and partitions");
    else node_label(out, size, &nodes[vis[i]]);
}

static void draw(void)
{
    char line[200], lb[160];
    int r, i, n, collapsed, mark;
    unsigned char a;
    mouse_show(0);
    put(0, 0, " " RDCU_TITLE_TREE, tu_attr(TU_A_TITLE, mono), L.cols);
    sprintf(line, "Auto refresh %s  F1 keys ", autor ? "on " : "off");
    put(0, L.cols - (int)strlen(line), line, tu_attr(TU_A_TITLE, mono), (int)strlen(line));
    top = tu_scroll(top, sel, L.height, nshown);
    for (r = 0; r < L.height; r++) {
        int y = L.top + r, k = top + r;
        a = tu_attr(TU_A_TEXT, mono);
        if (k >= nshown) {
            put(y, L.list_x, "", a, L.list_w);
        } else {
            i = shown[k];
            collapsed = tu_has_kids(depth, nvis, i) && tu_folded(&fold, keys[i]);
            mark = vis[i] >= 0;
            n = (int)tu_prefix(line, L.list_w / 2, depth[i], vlines[i]);
            label(lb, sizeof(lb), i);
            if (k == sel) a = tu_attr(focus ? TU_A_SELDIM : TU_A_SEL, mono);
            put(y, L.list_x, "", a, L.list_w);
            put(y, L.list_x + 1, line, a, n);
            if (mark) {
                putc_at(y, L.list_x + 1 + n, 0xFE, tu_mark_attr(node_color(&nodes[vis[i]]), mono));
                n += 2;
            }
            put(y, L.list_x + 1 + n, lb, a, L.list_w - 1 - n - (collapsed ? 4 : 0));
            if (collapsed) put(y, L.list_x + L.list_w - 4, " [+]", a, 4);
        }
        putc_at(y, L.sep_x, 0xB3, tu_attr(TU_A_SEP, mono));
        a = tu_attr(TU_A_TEXT, mono);
        if (dtop + r < nlines) {
            tu_line(text, lstart[dtop + r], lcont[dtop + r], L.det_w - 1, 24, line);
            put(y, L.det_x + 1, line, a, L.det_w - 1);
            putc_at(y, L.det_x, ' ', a);
        } else {
            put(y, L.det_x, "", a, L.det_w);
        }
    }
    put(L.status_y, 0, status[0] ? status :
        " Arrows move  Enter fold  Tab pane  R refresh  E remove  L log  S save  A auto  Q quit",
        tu_attr(TU_A_STATUS, mono), L.cols);
    mouse_show(1);
}

/* a box of the lines of msg (CR LF apart) with the question or "a key" below; the key's
   command (TU_YES or TU_NO where ask). Keep the height across successive boxes so a
   shorter message covers the old title. */
static int box(const char *title, const char *msg, int ask, int *height)
{
    static unsigned lsb[40];
    static unsigned char lcb[40];
    char ln[132];
    int w = L.cols - 10 > 64 ? 64 : L.cols - 10, n, h, y, x, i, c;
    n = tu_index(msg, w - 4, 0, lsb, lcb, L.rows - 5 < 30 ? L.rows - 5 : 30);
    h = tu_box(&L, w, n + 5, height ? *height : 0, &y, &x);
    if (height) *height = h;
    mouse_show(0);
    for (i = 0; i < h; i++) put(y + i, x, "", tu_attr(TU_A_BOX, mono), w);
    put(y, x + 2, title, tu_attr(TU_A_BOX, mono), w - 4);
    for (i = 0; i < n; i++) {
        tu_line(msg, lsb[i], lcb[i], w - 4, 0, ln);
        put(y + 2 + i, x + 2, ln, tu_attr(TU_A_BOX, mono), w - 4);
    }
    put(y + h - 2, x + 2, ask ? "Y yes, N no" : "Press a key", tu_attr(TU_A_BOX, mono), w - 4);
    mouse_show(1);
    for (;;) {
        union REGS r;
        r.h.ah = 0x00;
        int86(0x16, &r, &r);
        if (!ask) return TU_NONE;
        c = tu_key(r.x.ax, 1);
        if (c == TU_YES || c == TU_NO) return c;
    }
}

static void eject(void)
{
    char msg[300];
    int i = sel_vis(), height = 0;
    const struct rdcu_usbnode TL_FAR *n;
    if (i < 0 || vis[i] < 0) return;
    n = &nodes[vis[i]];
    if (n->type != RDCU_UN_DEV || !tl_ejectable(n)) {
        strcpy(status, " Safe removal is for a USB storage device: choose one in the tree.");
        return;
    }
    sprintf(msg, "Prepare \"%.40s %.40s\" for removal?\r\n\r\nAll files on its drives must be closed.", n->manuf, n->product);
    if (box(" Safe removal ", msg, 1, &height) != TU_YES) return;
    tv_eject(n->id, msg, sizeof(msg));
    box(" Safe removal ", msg, 0, &height);
    refresh(1);
}

static void show_log(void)
{
    struct sbuf s;
    unsigned len, o;
    sb_init(&s, text, TEXTSZ);
    sb_printf(&s, "Event log\r\n\r\n");
    o = (unsigned)strlen(text);
    tv_log(text + o, TEXTSZ - o, &len);
    nlines = tu_index_tail(text, L.det_w - 1, 24, lstart, lcont, MAXLINES);
    logview = 1;
    focus = 1;
    dtop = nlines > L.height ? nlines - L.height : 0;    /* the newest lines */
}

/* the report's name asked on the status row: 1 where Enter was given */
static int ask_name(char *name, unsigned size)
{
    unsigned n = (unsigned)strlen(name);
    union REGS r;
    unsigned visible = tu_line_room(L.cols, sizeof(status), sizeof(" Save the report as: _") - 1);
    for (;;) {
        const char *tail = n > visible ? name + n - visible : name;
        sprintf(status, " Save the report as: %s_", tail);
        draw();
        r.h.ah = 0x00;
        int86(0x16, &r, &r);
        if (r.h.al == '\r') return n > 0;
        if (r.h.al == 27) return 0;
        if (r.h.al == 8) {
            if (n) name[--n] = 0;
        } else if (r.h.al > ' ' && r.h.al < 127 && n + 1 < size) {
            name[n++] = r.h.al;
            name[n] = 0;
        }
    }
}

static void save(void)
{
    static char name[80] = "RDCUTREE.TXT";
    FILE *f;
    const char *m;
    if (!ask_name(name, sizeof(name))) {
        status[0] = 0;
        return;
    }
    f = fopen(name, "wb");
    if (!f) {
        sprintf(status, " Cannot create %s.", name);
        return;
    }
    strcpy(status, " Writing the report...");
    draw();
    m = tv_report(f, text, TEXTSZ);
    sprintf(status, " %s", m);
    details();                          /* the report used the details' text */
}

static void help(void)
{
    box(" Keys ",
        "Up, Down, Page Up, Page Down, Home, End: move in the tree, or scroll the details\r\n"
        "Enter or Space: fold or unfold a branch; Left or -: fold; Right or +: unfold\r\n"
        "Tab: the tree or the details\r\n"
        "R or F5: refresh; A: automatic refresh on or off\r\n"
        "E or Delete: safe removal of the USB storage device chosen\r\n"
        "L: the driver's log; S: save the report\r\n"
        "Q or Escape: quit\r\n"
        "The mouse: a click chooses an entry; a click on the entry chosen folds or unfolds it", 0, NULL);
}

static void toggle(int how)
{
    int i = sel_vis();
    if (i < 0 || !tu_has_kids(depth, nvis, i)) return;
    if (how == TU_FOLD && tu_folded(&fold, keys[i])) return;
    if (how == TU_UNFOLD && !tu_folded(&fold, keys[i])) return;
    if (tu_fold_toggle(&fold, keys[i]) < 0) strcpy(status, " Too many folded branches.");
    nshown = tu_shown(shown, depth, keys, nvis, &fold);
}

static void move(int cmd)
{
    int *p = focus ? &dtop : &sel, n = focus ? nlines : nshown, was = sel;
    int page = L.height - 1 > 0 ? L.height - 1 : 1;
    switch (cmd) {
    case TU_UP: (*p)--; break;
    case TU_DOWN: (*p)++; break;
    case TU_PGUP: *p -= page; break;
    case TU_PGDN: *p += page; break;
    case TU_HOME: *p = 0; break;
    case TU_END: *p = n - 1; break;
    }
    if (focus) n = n > L.height ? n - L.height + 1 : 1;
    if (*p >= n) *p = n - 1;
    if (*p < 0) *p = 0;
    if (!focus && sel != was) details();
}

/* a left click since the last call: 1, with its row and column */
static int clicked(int *row, int *col)
{
    union REGS r;
    if (!mouse) return 0;
    r.x.ax = 0x0005;
    r.x.bx = 0;
    int86(0x33, &r, &r);
    if (!r.x.bx) return 0;
    *col = r.x.cx / 8;
    *row = r.x.dx / 8;
    return 1;
}

int main(int argc, char **argv)
{
    int i, want50 = 0, cmd, row, col, ri;
    struct rc_ticks timer;
    union REGS r;
    for (i = 1; i < argc; i++) {
        if (!stricmp(argv[i], "/50")) want50 = 1;
        else if (!stricmp(argv[i], "/M")) mono = 1;
        else {
            printf("RDCUTRFS - the USB Tree of RDCUDOS.SYS, full screen\n\n"
                   "RDCUTRFS [/50] [/M]\n\n"
                   "  /50  50 rows (43 on an EGA)\n"
                   "  /M   monochrome attributes on a colour screen\n");
            return argv[i][0] == '/' && argv[i][1] == '?' ? 0 : 1;
        }
    }
    big = (unsigned char __far *)malloc(BIGSZ);
    text = (char *)malloc(TEXTSZ);
    lstart = (unsigned *)malloc(MAXLINES * sizeof(unsigned));
    lcont = (unsigned char *)malloc(MAXLINES);
    if (!text || !lstart || !lcont) {
        printf("RDCUTRFS: not enough memory.\n");
        return 1;
    }
    pb = big ? find() : NULL;
    tv.call = call;
    tv.data = big;
    tv.datalen = BIGSZ;
    tv.intr = real_int;
    tv.pb = pb;
    tv.have_usb = pb != NULL;
    tv.away = tv.have_usb && (pb[RDCU_PB_STATE] == RDCU_ST_WINDOWS || pb[RDCU_PB_STATE] == RDCU_ST_ASIDE);
    tv_see();
    if (!tv.have_usb || tv.away) autor = 0;
    if (video_open(want50)) {
        printf("RDCUTRFS needs a text screen of 40 columns or more.\n");
        return 1;
    }
    if (_dos_getvect(0x33) != NULL) {
        r.x.ax = 0;
        int86(0x33, &r, &r);
        mouse = r.x.ax == 0xFFFF;
    }
    if (mouse) {
        r.x.ax = 7;
        r.x.cx = 0;
        r.x.dx = L.cols * 8 - 1;
        int86(0x33, &r, &r);
        r.x.ax = 8;
        r.x.cx = 0;
        r.x.dx = L.rows * 8 - 1;
        int86(0x33, &r, &r);
        mouse_show(1);
    }
    tv_fetch();
    relist(NO_KEY);
    /* start on the first device, or on the driver's entry, as RDCUTR16 does */
    for (i = 0; i < nshown; i++)
        if (vis[shown[i]] >= 0 && nodes[vis[shown[i]]].type == RDCU_UN_DEV && nodes[vis[shown[i]]].driver != RDCU_UD_HUB) break;
    sel = i < nshown ? i : 0;
    details();
    rc_tick_start(&timer, ticks());
    for (;;) {
        draw();
        cmd = TU_NONE;
        for (;;) {
            if (_bios_keybrd(_KEYBRD_READY)) {
                cmd = tu_key(_bios_keybrd(_KEYBRD_READ), 0);
                break;
            }
            if (clicked(&row, &col)) {
                int h = tu_hit(&L, row, col, &ri);
                if (h == TU_HIT_LIST && top + ri < nshown) {
                    focus = 0;
                    if (top + ri == sel && !logview) cmd = TU_TOGGLE;
                    else {
                        sel = top + ri;
                        details();
                    }
                    break;
                }
                if (h == TU_HIT_DET) {
                    focus = 1;
                    break;
                }
            }
            if (autor && rc_tick_past(&timer, ticks()) >= TICKS_AUTO) {
                rc_tick_start(&timer, ticks());
                if (!logview && refresh(0)) break;
            }
        }
        if (cmd != TU_NONE) status[0] = 0;
        switch (cmd) {
        case TU_QUIT:
            mouse_show(0);
            if (mouse) { r.x.ax = 0; int86(0x33, &r, &r); }
            video_close(0);
            return 0;
        case TU_UP: case TU_DOWN: case TU_PGUP: case TU_PGDN: case TU_HOME: case TU_END:
            move(cmd);
            break;
        case TU_FOLD: case TU_UNFOLD: case TU_TOGGLE:
            if (!focus) toggle(cmd);
            break;
        case TU_PANE: focus = !focus; break;
        case TU_REFRESH: refresh(1); break;
        case TU_EJECT: if (tv.have_usb && !tv.away) eject(); break;
        case TU_LOG: if (tv.have_usb) show_log(); break;
        case TU_SAVE: if (tv.have_usb) save(); break;
        case TU_AUTO:
            if (tv.have_usb && !tv.away) autor = !autor;
            rc_tick_start(&timer, ticks());
            break;
        case TU_HELP: help(); break;
        }
    }
}
