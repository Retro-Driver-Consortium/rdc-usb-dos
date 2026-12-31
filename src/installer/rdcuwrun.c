/*
 * rdcuwrun.c - what the DOS Setup's engine needs to run inside SETUP.EXE (design record 0053,
 * section 11): its output kept for the window, and the two DOS calls that pass pointers,
 * which in Windows' standard and 386 enhanced mode are made through DPMI, since Windows
 * translates neither.
 */
#include <windows.h>
#include <dos.h>
#include <stdio.h>
#include <string.h>
#include "rdcuedit.h"
#include "rdcuwrun.h"
#include "../include/rdcuapi.h"

#define OUT_BYTES 6000

static char __far out[OUT_BYTES];
static unsigned out_n;
static char piece[1024];
#define DONE_BYTES 3000
static char __far done[DONE_BYTES];
static unsigned done_n;
static int began;

void w_done_begin(void)
{
    done_n = 0;
    began = 1;
}

unsigned w_done_mark(void)
{
    return done_n;
}

void w_done_drop(unsigned mark)
{
    done_n = mark;
}

const char __far *w_output(void)
{
    return out;
}

void w_rest(int secs)
{
    DWORD start = GetTickCount();

    while (GetTickCount() - start < 1000UL * secs)
        ;
}

void w_forget(void)
{
    out_n = 0;
    out[0] = 0;
}

/* s after what is kept, LF as CR LF; the oldest lines go where it does not fit */
static void keep(const char *s)
{
    for (; *s; s++) {
        while (out_n + 3 > OUT_BYTES) {
            unsigned cut = 0;
            while (cut < out_n && out[cut] != '\n')
                cut++;
            cut = cut < out_n ? cut + 1 : out_n;
            _fmemmove(out, out + cut, out_n - cut);
            out_n -= cut;
        }
        if (*s == '\n' && (!out_n || out[out_n - 1] != '\r'))
            out[out_n++] = '\r';
        out[out_n++] = *s;
    }
    out[out_n] = 0;
}

int w_vprintf(const char *fmt, va_list ap)
{
    /* a rejected line of a startup file is longer than piece */
    int n = _vsnprintf(piece, sizeof(piece) - 1, fmt, ap);

    piece[sizeof(piece) - 1] = 0;
    keep(piece);
    /* rdcuedit.c ends the program after it: said at once */
    if (!strncmp(piece, "Out of memory", 13))
        MessageBox(NULL, "Not enough memory. Close other programs and run Setup again.",
                   "RDC USB Setup", MB_OK | MB_ICONSTOP | MB_TASKMODAL);
    return n;
}

void w_done(const char *fmt, va_list ap)
{
    int n;

    _vsnprintf(piece, sizeof(piece) - 1, fmt, ap);
    piece[sizeof(piece) - 1] = 0;
    n = strlen(piece);
    if (done_n + n < DONE_BYTES) {
        _fmemcpy(done + done_n, piece, n + 1);
        done_n += n;
    }
}

void w_done_show(void)
{
    unsigned i, n;

    if (!began || !done_n)
        return;
    keep("\nDone before it stopped:\n");     /* DRAFT */
    for (i = 0; i < done_n; i += n) {
        n = done_n - i < sizeof(piece) - 1 ? done_n - i : sizeof(piece) - 1;
        _fmemcpy(piece, done + i, n);
        piece[n] = 0;
        keep(piece);
    }
}

void w_flush_disks(void)
{
    union REGS r;

    r.x.ax = 0x4A10;
    r.x.bx = 0x0001;
    int86(0x2F, &r, &r);
    r.h.ah = 0x0D;
    int86(0x21, &r, &r);
}

int w_printf(const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = w_vprintf(fmt, ap);
    va_end(ap);
    return n;
}

/* the screen's streams are kept; a file's is written as asked */
int w_fprintf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = f == stdout || f == stderr ? w_vprintf(fmt, ap) : vfprintf(f, fmt, ap);
    va_end(ap);
    return n;
}

/* DPMI's real-mode register structure (function 0300h) */
struct rmregs {
    unsigned long edi, esi, ebp, zero, ebx, edx, ecx, eax;
    unsigned short flags, es, ds, fs, gs, ip, cs, sp, ss;
};

static int dpmi_int(unsigned char number, struct rmregs __far *regs);
#pragma aux dpmi_int = \
    "mov ax,0300h" \
    "mov bh,0" \
    "xor cx,cx" \
    "int 31h" \
    "sbb ax,ax" \
    parm [bl] [es di] value [ax] modify [cx];

/* a selector for a real-mode segment (DPMI 0002h), 0 where there is none */
static unsigned dpmi_segment(unsigned segment);
#pragma aux dpmi_segment = \
    "mov ax,0002h" \
    "int 31h" \
    "jnc ok" \
    "xor ax,ax" \
    "ok:" \
    parm [bx] value [ax];

static int real_mode(void)
{
    return !(GetWinFlags() & WF_PMODE);
}

int w_truename(const char *in, char *out_name)
{
    union REGS r;
    struct SREGS s;
    struct rmregs m;
    DWORD dos = 0;
    char __far *room;
    unsigned seg, i;
    int bad;

    if (strlen(in) >= PMAX)
        return -1;
    /* the name, with a NUL before it for FreeDOS (rdcusetu.c, truename), then the answer */
    dos = GlobalDosAlloc(PMAX + 1 + 128);
    if (!dos)
        return -1;
    room = (char __far *)MAKELP(LOWORD(dos), 0);
    seg = HIWORD(dos);
    room[0] = 0;
    _fstrcpy(room + 1, in);
    if (real_mode()) {
        segread(&s);
        r.h.ah = 0x60;
        s.ds = s.es = seg;
        r.x.si = 1;
        r.x.di = PMAX + 1;
        intdosx(&r, &r, &s);
        bad = r.x.cflag;
    } else {
        _fmemset(&m, 0, sizeof(m));
        m.eax = 0x6000;
        m.ds = m.es = (unsigned short)seg;
        m.esi = 1;
        m.edi = PMAX + 1;
        bad = dpmi_int(0x21, &m) || (m.flags & 1);
    }
    if (!bad) {
        for (i = 0; i < PMAX - 1 && room[PMAX + 1 + i]; i++)
            out_name[i] = room[PMAX + 1 + i];
        out_name[i] = 0;
        bad = room[PMAX + 1 + i] != 0;
        /* as rdcusetu.c's strip_slash */
        if (!bad && i > 3 && out_name[i - 1] == '\\')
            out_name[i - 1] = 0;
    }
    GlobalDosFree(LOWORD(dos));
    return bad ? -1 : 0;
}

int w_block_units(void)
{
    union REGS r;
    struct SREGS s;
    struct rmregs m;
    unsigned char __far *lol;
    unsigned sel;

    if (real_mode()) {
        segread(&s);
        r.h.ah = 0x52;
        intdosx(&r, &r, &s);
        lol = (unsigned char __far *)MK_FP(s.es, r.x.bx);
    } else {
        _fmemset(&m, 0, sizeof(m));
        m.eax = 0x5200;
        if (dpmi_int(0x21, &m) || !(sel = dpmi_segment(m.es)))
            return -1;
        lol = (unsigned char __far *)MK_FP(sel, (unsigned)m.ebx);
    }
    return lol[0x20];
}

/* INT 2Fh from any mode of Windows: 0, or -1 where it could not be made */
static int rm_int2f(struct rmregs *m)
{
    union REGS r;
    struct SREGS s;

    if (!real_mode())
        return dpmi_int(0x2F, m);
    segread(&s);
    memset(&r, 0, sizeof(r));
    r.x.ax = (unsigned)m->eax;
    r.x.bx = (unsigned)m->ebx;
    s.es = m->es;
    int86x(0x2F, &r, &r, &s);
    m->eax = r.x.ax;
    m->ebx = r.x.bx;
    m->ecx = r.x.cx;
    m->edx = r.x.dx;
    m->edi = r.x.di;
    m->es = s.es;
    return 0;
}

/* one call of the driver, asked again while it is busy, as the USB Tree does: 1 with its answer in
   the room after the request, of len bytes */
static int drv_call(unsigned id, DWORD dos, unsigned fn, unsigned len)
{
    struct rmregs m;
    unsigned char __far *req = (unsigned char __far *)MAKELP(LOWORD(dos), 0);
    DWORD start;
    unsigned i;

    for (i = 0; i < 18; i++) {
        _fmemset(req, 0, RDCU_REQ_BYTES + len);
        *(unsigned short __far *)(req + RDCU_REQ_FN) = fn;
        *(unsigned long __far *)(req + RDCU_REQ_BUFLEN) = len;
        *(unsigned long __far *)(req + RDCU_REQ_BUF) = ((unsigned long)HIWORD(dos) << 16) | RDCU_REQ_BYTES;
        memset(&m, 0, sizeof(m));
        m.eax = ((unsigned long)id << 8) | RDCU_AL_CALL;
        m.es = HIWORD(dos);
        if (rm_int2f(&m))
            return 0;
        if ((unsigned)m.eax != RDCU_E_BUSY)
            return (unsigned)m.eax == RDCU_E_OK;
        for (start = GetTickCount(); GetTickCount() - start < 55; )
            ;
    }
    return 0;
}

int w_drv_info(unsigned char *first, unsigned char *units, int *fixed)
{
    struct rmregs m;
    struct rdcu_info info;
    unsigned char __far *req, __far *sig;
    unsigned id, sel, i;
    DWORD dos;
    int ok;                     /* 1 answered */
    struct rdcu_unit __far *u;

    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        memset(&m, 0, sizeof(m));
        m.eax = (unsigned long)id << 8;
        if (rm_int2f(&m) || (m.eax & 0xFF) != 0xFF || (unsigned)m.ebx != RDCU_MX_BX ||
            (unsigned)m.ecx != RDCU_MX_CX || ((unsigned)m.edx >> 8) != RDCU_API_MAJOR)
            continue;
        sel = real_mode() ? m.es : dpmi_segment(m.es);
        if (!sel)
            continue;
        sig = (unsigned char __far *)MK_FP(sel, (unsigned)m.edi);
        if (!_fmemcmp(sig, "RDCB", 4))
            break;
    }
    if (id > 0xFF)
        return 0;
    /* the request, then the answer */
    dos = GlobalDosAlloc(RDCU_REQ_BYTES + 26 * sizeof(struct rdcu_unit));     /* the larger answer */
    if (!dos)
        return -1;
    req = (unsigned char __far *)MAKELP(LOWORD(dos), 0);
    ok = drv_call(id, dos, RDCU_FN_INFO, sizeof(info)) && *(unsigned long __far *)(req + RDCU_REQ_RETLEN) > 92;
    if (ok) {
        _fmemcpy(&info, req + RDCU_REQ_BYTES, sizeof(info));
        *first = info.first_drive;
        *units = info.units;
        u = (struct rdcu_unit __far *)(req + RDCU_REQ_BYTES);
        if (info.units <= 26 && drv_call(id, dos, RDCU_FN_UNITS, 26 * sizeof(struct rdcu_unit)) &&
            *(unsigned short __far *)(req + RDCU_REQ_RETLEN) == info.units * sizeof(struct rdcu_unit))
            for (*fixed = 0, i = 0; i < info.units; i++)
                *fixed += u[i].type == RDCU_UT_FIXED;
    }
    GlobalDosFree(LOWORD(dos));
    return ok ? 1 : -1;
}

/* FreeDOS's kernel number, from the text its version call (AX=33FFh) points at, or 0 */
static unsigned freedos_kernel(void)
{
    union REGS r;
    struct rmregs m;
    const char __far *p;
    unsigned sel, i, n = 0;

    if (real_mode()) {
        memset(&r, 0, sizeof(r));
        r.x.ax = 0x33FF;
        intdos(&r, &r);
        sel = r.x.dx;
        p = (const char __far *)MK_FP(sel, r.x.ax);
    } else {
        _fmemset(&m, 0, sizeof(m));
        m.eax = 0x33FF;
        if (dpmi_int(0x21, &m) || !(sel = dpmi_segment((unsigned)m.edx)))
            return 0;
        p = (const char __far *)MK_FP(sel, (unsigned)m.eax);
    }
    if (!sel)
        return 0;
    for (i = 0; i < 60 && p[i] && (p[i] < '0' || p[i] > '9'); i++)
        ;
    for (; i < 60 && p[i] >= '0' && p[i] <= '9' && n < 6000; i++)
        n = n * 10 + (p[i] - '0');
    return n;
}

int w_dos_known(void)
{
    union REGS r;
    unsigned oem;

    memset(&r, 0, sizeof(r));
    r.x.ax = 0x3000;
    intdos(&r, &r);
    oem = r.h.bh;
    if (oem == 0xFD)
        return freedos_kernel() == 2043;
    memset(&r, 0, sizeof(r));
    r.x.ax = 0x3306;            /* the true version, whatever SETVER says */
    intdos(&r, &r);
    return oem == 0xFF && r.h.bl == 6 && (r.h.bh == 20 || r.h.bh == 22);
}

int w_packed(void)
{
    union REGS r;

    memset(&r, 0, sizeof(r));
    r.x.ax = 0x4A11;
    int86(0x2F, &r, &r);
    return r.x.ax == 0;
}

int w_cached(void)
{
    char path[PMAX + 16];
    TEXT *t;
    int n = GetWindowsDirectory(path, PMAX), r;

    if (n <= 0 || n >= PMAX)
        return 1;
    if (path[n - 1] != '\\')
        strcat(path, "\\");
    strcat(path, "SYSTEM.INI");
    t = t_new();
    r = t_load(t, path) || t_names(t, "VFAT.386");
    t_free(t);
    return r;
}

int w_bios_com(void)
{
    unsigned short __far *bios;
    unsigned sel = real_mode() ? 0x40 : dpmi_segment(0x40);
    int i, com = 0;

    if (!sel)
        return 0;
    bios = (unsigned short __far *)MK_FP(sel, 0);
    for (i = 0; i < 4; i++)
        com |= bios[i] != 0;
    return com;
}

/* DPMI 0800h, 0000h, 0007h and 0008h: one window of 64 KB over physical memory, moved as
   the reads go, on one selector */
static unsigned long dpmi_map(unsigned long at);
#pragma aux dpmi_map = \
    "mov bx,dx" \
    "mov cx,ax" \
    "mov si,1" \
    "xor di,di" \
    "mov ax,0800h" \
    "int 31h" \
    "jnc ok" \
    "xor bx,bx" \
    "xor cx,cx" \
    "ok:" \
    "mov dx,bx" \
    "mov ax,cx" \
    parm [dx ax] value [dx ax] modify [bx cx si di];

static unsigned dpmi_selector(void);
#pragma aux dpmi_selector = \
    "xor ax,ax" \
    "mov cx,1" \
    "int 31h" \
    "jnc ok" \
    "xor ax,ax" \
    "ok:" \
    value [ax] modify [cx];

static int dpmi_window(unsigned selector, unsigned long base);
#pragma aux dpmi_window = \
    "mov cx,dx" \
    "mov dx,ax" \
    "mov ax,0007h" \
    "int 31h" \
    "jc fail" \
    "mov ax,0008h" \
    "xor cx,cx" \
    "mov dx,0FFFFh" \
    "int 31h" \
    "fail:" \
    "sbb ax,ax" \
    "inc ax" \
    parm [bx] [dx ax] value [ax] modify [cx dx];

int w_phys_read(unsigned long at, void *to, unsigned len)
{
    /* one selector for the whole look: DPMI's selectors for real-mode segments (0002h) are
       never given back. The first MB is at its own linear address */
    static unsigned selector;
    static unsigned long from, linear;
    static int mapped;
    int low = at + len <= 0x100000UL;

    if (!selector && !(selector = dpmi_selector()))
        return 0;
    if (mapped != 1 + low || at < from || at + len > from + 0x10000UL) {
        from = at & ~0xFFFUL;
        mapped = 0;
        linear = low ? from : dpmi_map(from);
        if ((!low && !linear) || !dpmi_window(selector, linear))
            return 0;
        mapped = 1 + low;
    }
    _fmemcpy(to, MK_FP(selector, (unsigned)(at - from)), len);
    return 1;
}

unsigned w_ebda_segment(void)
{
    unsigned sel = real_mode() ? 0 : dpmi_segment(0x40);

    return sel ? *(unsigned short __far *)MK_FP(sel, 0x0E) : 0;
}

/* INT 15h with ax, in any mode: 1 where the BIOS answered, with the four registers */
static int int15(unsigned ax, unsigned *a, unsigned *b, unsigned *c, unsigned *d)
{
    union REGS r;
    struct rmregs m;

    if (real_mode()) {
        memset(&r, 0, sizeof(r));
        r.x.ax = ax;
        r.x.cflag = 1;
        int86(0x15, &r, &r);
        *a = r.x.ax;
        *b = r.x.bx;
        *c = r.x.cx;
        *d = r.x.dx;
        return !r.x.cflag;
    }
    _fmemset(&m, 0, sizeof(m));
    m.eax = ax;
    m.flags = 1;
    if (dpmi_int(0x15, &m) || (m.flags & 1))
        return 0;
    *a = (unsigned short)m.eax;
    *b = (unsigned short)m.ebx;
    *c = (unsigned short)m.ecx;
    *d = (unsigned short)m.edx;
    return 1;
}

/* DPMI's free memory information (0500h): 1 where the call succeeded */
static int dpmi_memory(unsigned long __far *info);
#pragma aux dpmi_memory = \
    "mov ax,0500h" \
    "int 31h" \
    "sbb ax,ax" \
    "inc ax" \
    parm [es di] value [ax];

/* the XMS driver's free memory in KB (function 08h), through the entry at *entry */
static unsigned xms_free(unsigned long __far *entry);
#pragma aux xms_free = \
    "mov ah,8" \
    "xor bl,bl" \
    "call dword ptr es:[di]" \
    parm [es di] value [dx] modify [ax bx cx];

/* the XMS driver asked, in real mode alone: in Windows' other modes it answers with what
   Windows left or lends, which says nothing of the PC. 0 where there is none */
static unsigned xms_kb(void)
{
    static unsigned long entry;
    union REGS r;
    struct SREGS s;

    if (!real_mode())
        return 0;
    memset(&r, 0, sizeof(r));
    r.x.ax = 0x4300;
    int86(0x2F, &r, &r);
    if (r.h.al != 0x80)
        return 0;
    segread(&s);
    r.x.ax = 0x4310;
    int86x(0x2F, &r, &r, &s);
    entry = (unsigned long)s.es << 16 | r.x.bx;
    return xms_free((unsigned long __far *)&entry);
}

unsigned w_ext_kb(void)
{
    static unsigned long info[12];
    unsigned a, b, c, d, kb88 = 0;
    unsigned long e801 = 0, pages = 0;

    /* AX=E801h: KB from 1 MB to 16 MB, and 64 KB blocks above; some BIOSes answer in CX
       and DX alone */
    if (int15(0xE801, &a, &b, &c, &d)) {
        if (!a && !b) {
            a = c;
            b = d;
        }
        if (a)
            e801 = a + 64UL * b;
    }
    /* AH=88h answers 0 where HIMEM.SYS has taken the memory */
    if (int15(0x8800, &a, &b, &c, &d))
        kb88 = a;
    /* the field at 18h: the physical pages DPMI manages, FFFFFFFFh where it does not say */
    if (!real_mode()) {
        _fmemset(info, 0xFF, sizeof(info));
        if (dpmi_memory(info) && info[6] != 0xFFFFFFFFUL)
            pages = info[6];
    }
    return parts_ext_kb(e801, kb88, pages, xms_kb());
}
