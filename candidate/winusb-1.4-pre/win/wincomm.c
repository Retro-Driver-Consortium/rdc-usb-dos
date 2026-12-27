/* wincomm.c - WINCOMM.DRV: the communications driver of Windows 3.0 and 3.1 (comm.drv= in
   SYSTEM.INI, module name COMM) with the USB serial ports of WINUSB.

   USER calls the communications driver for OpenComm, ReadComm, WriteComm, SetCommState and
   the rest. WINCOMM.DRV serves the COM numbers WINUSB.SYS gave its USB serial ports (CDC ACM,
   FTDI, PL2303, CP210x, CH340 / CH341) and hands every other port (the UARTs, LPT) to the
   driver it replaced. That driver - COMM.DRV, or what [WINUSB] OldComm= in SYSTEM.INI names -
   is loaded from a copy in the SYSTEM directory, WUCOMORG.DRV, whose module name is changed
   from COMM to WUCM (two modules of one name cannot be loaded; USER imports COMM). The copy is
   made here when it is missing or its size differs from the original's.

   The USB serial ports live in WINUSB.SYS's control block (struct winser at WIN_SEROFF): the
   driver core (WINUSB.SYS in real and standard mode, WINUSB.386 in 386 enhanced mode) moves
   the data between the devices and the rings there. A SYSTEM.DRV timer moves it on between
   those rings and the queues USER gives the port (setque), raises the events, does XON / XOFF
   and posts WM_COMMNOTIFY (EnableCommNotification, Windows 3.1). Only KERNEL and SYSTEM are
   imported: USER imports this module, PostMessage is looked up when it is first needed. */
#include <windows.h>
#include "winapi.h"

WORD WINAPI CreateSystemTimer(WORD ms, FARPROC proc);
WORD WINAPI KillSystemTimer(WORD id);
DWORD WINAPI GetSystemMSecCount(void);

#define MK_FP(s, o)  ((void __far *)(((DWORD)(s) << 16) | (WORD)(o)))
#define NPORT        4
#define TICK         20                  /* timer period, ms */
#define CLOSE_WAIT   3000                /* trmcom: ms the queued bytes may take */
#define ORIGFILE     "WUCOMORG.DRV"
#define ORIGNAME     "WUC"               /* the first letters of the copy's module name */

/* the 16550-style values of winserport.msr / lsr / flow (serchip.h) */
#define SM_CTS       0x10
#define SM_DSR       0x20
#define SM_RI        0x40
#define SM_DCD       0x80
#define SL_OE        0x02
#define SL_PE        0x04
#define SL_FE        0x08
#define SL_BI        0x10
#define SF_RTSCTS    0x01
#define SF_DTRDSR    0x02

static void cli(void);
#pragma aux cli = "cli";
static WORD irqsave(void);
#pragma aux irqsave = "pushf" "pop ax" "cli" value [ax];
static void sti(void);
#pragma aux sti = "sti";

/* POPF does not give the interrupts back in protected mode at IOPL 0 (386 Enhanced Mode):
   the virtual interrupt flag of the system VM would stay off. STI does. */
static void irqrestore(WORD f)
{
    if (f & 0x200) sti();
}

/* ---------------------------------------------------------------- the original driver */

typedef int (FAR PASCAL *FN_DCB)(DCB FAR *);
typedef int (FAR PASCAL *FN_CID)(int);
typedef int (FAR PASCAL *FN_CID2)(int, int);
typedef int (FAR PASCAL *FN_QUE)(int, void FAR *);
typedef int (FAR PASCAL *FN_STAT)(int, COMSTAT FAR *);
typedef LONG (FAR PASCAL *FN_EXT)(int, int);
typedef WORD FAR *(FAR PASCAL *FN_EVT)(int, int);
typedef DCB FAR *(FAR PASCAL *FN_GETDCB)(int);
typedef int (FAR PASCAL *FN_STR)(int, LPSTR, int);
typedef int (FAR PASCAL *FN_NOTIFY)(int, HWND, WORD, WORD);
typedef void (FAR PASCAL *FN_VOID)(void);
typedef BOOL (FAR PASCAL *FN_POST)(HWND, UINT, WPARAM, LPARAM);

static void fset(void FAR *d, int n)
{
    BYTE FAR *p = d;
    while (n--) *p++ = 0;
}

static void fcopy(void FAR *d, const void FAR *s, int n)
{
    BYTE FAR *p = d;
    const BYTE FAR *q = s;
    while (n--) *p++ = *q++;
}

static HINSTANCE horig;
static FARPROC orig[21];                /* by ordinal; [0] EnableNotification (100) */
static int inited;
static FN_POST postmsg;

/* ---------------------------------------------------------------- the USB ports */

struct uport {
    BYTE open;
    BYTE txhold;                        /* XOFF received, or SETXOFF */
    BYTE xoffsent;                      /* we sent XOFF (fInX) */
    BYTE txempty;                       /* EV_TXEMPTY given for the empty queue */
    BYTE rxnote, txnote;                /* CN_RECEIVE / CN_TRANSMIT posted, not yet re-armed */
    BYTE evnote;                        /* CN_EVENT due */
    BYTE pendch;                        /* ctx: a character waits */
    BYTE pendval;
    WORD evmask;
    WORD err;
    DCB dcb;
    char FAR *rxq;
    char FAR *txq;
    WORD rxsize, txsize;
    WORD rxin, rxout, rxcnt;            /* USER's receive queue */
    WORD txin, txout, txcnt;            /* USER's transmit queue */
    HWND hwnd;
    WORD intrig, outtrig;
    DWORD lastrx;                       /* ms of the last byte (CN_RECEIVE below the trigger) */
};

/* the event word cevt hands out, and 35 bytes after it the modem status as the UART's MSR
   (programs written for COMM.DRV read it there, as KB Q101417 describes) */
struct evblk {
    WORD evword;
    BYTE rsv[33];
    BYTE msr;
};

static struct winser FAR *area;
static struct uport ups[NPORT];
static struct evblk evb[NPORT];
static WORD timer;
static volatile BYTE busy;
static BYTE copybuf[2048];

static int find_area(void)
{
    WORD rseg = 0, roff = 0, flags = (WORD)GetWinFlags();
    BYTE al = 0, r_al = 0;
    WORD bx = 0, r_bx = 0;
    if (!(flags & WF_PMODE)) {
        /* real mode (Windows 3.0 WIN /R): INT 2Fh D400h directly, ES:DI -> control block */
        _asm {
            push es
            push di
            mov ax, 0D400h
            xor bx, bx
            int 2Fh
            mov r_al, al
            mov r_bx, bx
            mov rseg, es
            mov roff, di
            pop di
            pop es
        }
        al = r_al;
        bx = r_bx;
    } else {
        static struct {
            DWORD edi, esi, ebp, rsv, ebx, edx, ecx, eax;
            WORD flags, es, ds, fs, gs, ip, cs, sp, ss;
        } rmc;
        WORD sel = 0;
        fset(&rmc, sizeof(rmc));
        rmc.eax = WIN_MPLEX_USB * 256;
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
            pop di
            pop es
        }
        al = (BYTE)rmc.eax;
        bx = (WORD)rmc.ebx;
        if (al != 0xFF || bx != 0x3357) return 0;
        rseg = rmc.es;
        roff = (WORD)rmc.edi;
        _asm {
            mov ax, 0002h
            mov bx, rseg
            int 31h
            sbb bx, bx
            not bx
            and ax, bx
            mov sel, ax
        }
        if (!sel) return 0;
        rseg = sel;
    }
    if (al != 0xFF || bx != 0x3357) return 0;
    area = MK_FP(rseg, roff + WIN_SEROFF);
    if (area->magic != WINSER_MAGIC || !area->nports) {
        area = NULL;
        return 0;
    }
    return 1;
}

/* the port of WINUSB with this COM number (cid 0 = COM1), or -1 */
static int usb_port(int cid)
{
    int i;
    if (!area || (cid & 0x80)) return -1;
    for (i = 0; i < area->nports && i < NPORT; i++)
        if (area->port[i].com == cid + 1) return i;
    return -1;
}

static struct winserport FAR *wport(int i)
{
    return &area->port[i];
}

static BYTE FAR *ring(WORD off)
{
    return (BYTE FAR *)area + off;
}

/* ---------------------------------------------------------------- the copy of the original */

static int same_size(const char *a, const char *b)
{
    HFILE fa = _lopen(a, OF_READ), fb;
    LONG la = -1, lb = -2;
    if (fa != HFILE_ERROR) {
        la = _llseek(fa, 0, 2);
        _lclose(fa);
    }
    fb = _lopen(b, OF_READ);
    if (fb != HFILE_ERROR) {
        lb = _llseek(fb, 0, 2);
        _lclose(fb);
    }
    return la == lb && la > 0;
}

/* copy src to dst and give the copy a module name of its own (same length) */
static int make_copy(const char *src, const char *dst)
{
    HFILE fs, fd;
    int n, ok = 1;
    WORD ne = 0, rn = 0;
    fs = _lopen(src, OF_READ);
    if (fs == HFILE_ERROR) return 0;
    fd = _lcreat(dst, 0);
    if (fd == HFILE_ERROR) {
        _lclose(fs);
        return 0;
    }
    while ((n = _lread(fs, copybuf, sizeof(copybuf))) > 0)
        if (_lwrite(fd, copybuf, n) != (UINT)n) ok = 0;
    _lclose(fs);
    /* NE header at [3Ch], its resident name table at [ne + 26h]: length byte, then the name */
    if (_llseek(fd, 0x3C, 0) == 0x3C && _lread(fd, &ne, 2) == 2 && _llseek(fd, ne + 0x26L, 0) == ne + 0x26L &&
        _lread(fd, &rn, 2) == 2 && _llseek(fd, (LONG)ne + rn, 0) == (LONG)ne + rn && _lread(fd, copybuf, 1) == 1) {
        n = copybuf[0];
        if (n > 3) n = 3;
        _llseek(fd, (LONG)ne + rn + 1, 0);
        _lwrite(fd, ORIGNAME, n);
    } else
        ok = 0;
    _lclose(fd);
    return ok;
}

static int same_name(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if ((*a | 0x20) != (*b | 0x20)) return 0;
    return *a == *b;
}

static void init(void)
{
    char sys[144], src[160], dst[160], name[64];
    int i, n;
    if (inited) return;
    inited = 1;
    find_area();
    GetPrivateProfileString("WINUSB", "OldComm", "COMM.DRV", name, sizeof(name), "SYSTEM.INI");
    if (same_name(name, "WINCOMM.DRV")) lstrcpy(name, "COMM.DRV");
    n = GetSystemDirectory(sys, sizeof(sys) - 16);
    if (n && sys[n - 1] != '\\') lstrcat(sys, "\\");
    lstrcpy(dst, sys);
    lstrcat(dst, ORIGFILE);
    for (i = 0; name[i] && name[i] != '\\' && name[i] != ':'; i++)
        ;
    if (name[i]) lstrcpy(src, name);    /* a path of its own */
    else {
        lstrcpy(src, sys);
        lstrcat(src, name);
    }
    if (!same_size(src, dst)) make_copy(src, dst);
    horig = LoadLibrary(dst);
    if ((UINT)horig < 32) {
        horig = 0;
        return;
    }
    for (i = 1; i <= 20; i++) orig[i] = GetProcAddress(horig, MAKEINTRESOURCE(i));
    orig[16] = NULL;                    /* its WEP is its own business */
    orig[0] = GetProcAddress(horig, MAKEINTRESOURCE(100));
}

/* ---------------------------------------------------------------- the rings and queues */

static WORD rx_avail(struct winserport FAR *w)
{
    return (WORD)(w->rx_wr - w->rx_rd);
}

static WORD tx_room(struct winserport FAR *w)
{
    return (WORD)(w->txsize - (WORD)(w->tx_wr - w->tx_rd));
}

static void tx_put(struct winserport FAR *w, BYTE c)
{
    ring(w->txoff)[w->tx_wr & (w->txsize - 1)] = c;
    w->tx_wr++;
}

static void settings(int i);

/* move the data on: the device's bytes to USER's receive queue, USER's transmit queue to
   the device; XON / XOFF; the events. Called by the timer and by every call for the port
   (with the timer kept out by 'busy'). */
static void service(int i)
{
    struct uport *u = &ups[i];
    struct winserport FAR *w = wport(i);
    WORD ev = 0, f;
    BYTE m, l;
    if (!u->open) return;
    /* receive */
    while (rx_avail(w) && u->rxcnt < u->rxsize) {
        BYTE c = ring(w->rxoff)[w->rx_rd & (w->rxsize - 1)];
        w->rx_rd++;
        if (u->dcb.fOutX && (c == (BYTE)u->dcb.XoffChar || c == (BYTE)u->dcb.XonChar)) {
            u->txhold = (BYTE)(c == (BYTE)u->dcb.XoffChar);
            if (u->dcb.XoffChar != u->dcb.XonChar) continue;
        }
        if (u->dcb.fNull && !c) continue;
        if (c == (BYTE)u->dcb.EvtChar) ev |= EV_RXFLAG;
        u->rxq[u->rxin] = c;
        if (++u->rxin == u->rxsize) u->rxin = 0;
        f = irqsave();
        u->rxcnt++;
        irqrestore(f);
        ev |= EV_RXCHAR;
        u->lastrx = GetSystemMSecCount();
    }
    /* fInX: XOFF when the queue is nearly full, XON when it has room again */
    if (u->dcb.fInX) {
        if (!u->xoffsent && u->rxsize - u->rxcnt <= u->dcb.XoffLim && tx_room(w)) {
            tx_put(w, (BYTE)u->dcb.XoffChar);
            u->xoffsent = 1;
        } else if (u->xoffsent && u->rxcnt <= u->dcb.XonLim && tx_room(w)) {
            tx_put(w, (BYTE)u->dcb.XonChar);
            u->xoffsent = 0;
        }
    }
    /* transmit */
    if (u->pendch && tx_room(w)) {
        tx_put(w, u->pendval);
        u->pendch = 0;
    }
    while (!u->txhold && u->txcnt && tx_room(w)) {
        tx_put(w, (BYTE)u->txq[u->txout]);
        if (++u->txout == u->txsize) u->txout = 0;
        f = irqsave();
        u->txcnt--;
        irqrestore(f);
    }
    if (!u->txcnt && !u->pendch && w->tx_wr == w->tx_rd && !w->txbusy) {
        if (!u->txempty) ev |= EV_TXEMPTY;
        u->txempty = 1;
    } else
        u->txempty = 0;
    /* modem lines and line errors */
    m = w->msr;
    if (m & 0x0F) {
        w->msr &= 0xF0;
        if (m & 0x01) ev |= EV_CTS;
        if (m & 0x02) ev |= EV_DSR;
        if (m & 0x04) ev |= EV_RINGTE;
        if (m & 0x08) ev |= EV_RLSD;
    }
    if (m & SM_RI) ev |= EV_RING;
    evb[i].msr = (BYTE)(m & 0xF0);
    /* the state events follow the lines (Windows 3.1) */
    f = irqsave();
    evb[i].evword &= (WORD)~(EV_CTSS | EV_DSRS | EV_RLSDS);
    evb[i].evword |= u->evmask & (((m & SM_CTS) ? EV_CTSS : 0) | ((m & SM_DSR) ? EV_DSRS : 0) |
                                  ((m & SM_DCD) ? EV_RLSDS : 0));
    irqrestore(f);
    l = w->lsr;
    if (l) {
        w->lsr = 0;
        if (l & SL_OE) u->err |= CE_OVERRUN;
        if (l & SL_PE) u->err |= CE_RXPARITY;
        if (l & SL_FE) u->err |= CE_FRAME;
        if (l & SL_BI) {
            u->err |= CE_BREAK;
            ev |= EV_BREAK;
        }
        if (l & (SL_OE | SL_PE | SL_FE)) ev |= EV_ERR;
    }
    ev &= u->evmask;
    if (ev & ~evb[i].evword) u->evnote = 1;
    evb[i].evword |= ev;
}

/* WM_COMMNOTIFY (Windows 3.1): receive trigger (or bytes resting there), transmit trigger,
   new events */
static void notify(int i)
{
    struct uport *u = &ups[i];
    WORD cn = 0;
    if (!u->open || !u->hwnd || !postmsg) return;
    if (u->intrig != 0xFFFF && u->rxcnt) {
        if (u->rxcnt >= u->intrig || GetSystemMSecCount() - u->lastrx >= 100) {
            if (!u->rxnote) cn |= CN_RECEIVE;
            u->rxnote = 1;
        }
    }
    if (!u->rxcnt || (u->rxcnt < u->intrig && GetSystemMSecCount() - u->lastrx < 100)) u->rxnote = 0;
    if (u->outtrig != 0xFFFF) {
        if (u->txcnt < u->outtrig) {
            if (!u->txnote) cn |= CN_TRANSMIT;
            u->txnote = 1;
        } else
            u->txnote = 0;
    }
    if (u->evnote) {
        cn |= CN_EVENT;
        u->evnote = 0;
    }
    if (cn) postmsg(u->hwnd, WM_COMMNOTIFY, u->dcb.Id, MAKELONG(cn, 0));
}

void __far __loadds __saveregs TimerTick(void)
{
    int i;
    if (busy || !area) return;
    busy = 1;
    for (i = 0; i < NPORT; i++)
        if (ups[i].open) {
            service(i);
            notify(i);
        }
    busy = 0;
}

static void enter(int i)
{
    while (busy)
        ;
    busy = 1;
    service(i);
}

static void leave(int i)
{
    service(i);
    busy = 0;
    (void)i;
}

/* ---------------------------------------------------------------- settings to the core */

static DWORD rate_of(UINT b)
{
    static const DWORD cbr[] = { 110, 300, 600, 1200, 2400, 4800, 9600, 14400, 19200, 0, 0, 38400, 0, 0, 0,
                                 56000, 0, 0, 0, 128000, 0, 0, 0, 256000 };
    if ((b & 0xFF00) == 0xFF00) {
        b &= 0xFF;
        if (b >= 0x10 && b < 0x10 + sizeof(cbr) / sizeof(cbr[0])) return cbr[b - 0x10];
        return 0;
    }
    return b;
}

static void settings(int i)
{
    struct uport *u = &ups[i];
    struct winserport FAR *w = wport(i);
    BYTE mcr = w->mcr & 3, flow = 0;
    w->baud = rate_of(u->dcb.BaudRate);
    w->data = u->dcb.ByteSize;
    w->parity = u->dcb.Parity;
    w->stop = u->dcb.StopBits;
    if (u->dcb.fOutxCtsFlow || u->dcb.fRtsflow) flow |= SF_RTSCTS;
    if (u->dcb.fOutxDsrFlow || u->dcb.fDtrflow) flow |= SF_DTRDSR;
    w->flow = flow;
    w->mcr = mcr;
    w->setseq++;
}

static void set_mcr(int i, BYTE set, BYTE clr)
{
    struct winserport FAR *w = wport(i);
    w->mcr = (BYTE)((w->mcr | set) & ~clr);
    w->setseq++;
}

static int check_dcb(DCB FAR *d)
{
    if (d->ByteSize < 5 || d->ByteSize > 8) return IE_BYTESIZE;
    if (!rate_of(d->BaudRate)) return IE_BAUDRATE;
    if (d->Parity > 4 || d->StopBits > 2) return IE_DEFAULT;
    return 0;
}

/* ---------------------------------------------------------------- the driver functions */

int WINAPI __loadds inicom(DCB FAR *d)
{
    int i, e;
    struct uport *u;
    struct winserport FAR *w;
    init();
    i = usb_port(d->Id);
    if (i < 0) return orig[1] ? ((FN_DCB)orig[1])(d) : IE_BADID;
    u = &ups[i];
    w = wport(i);
    if (u->open) return IE_OPEN;
    if (!(w->state & WSS_PRESENT)) return IE_HARDWARE;
    if (!u->rxq || !u->txq) return IE_MEMORY;
    e = check_dcb(d);
    if (e) return e;
    fcopy(&u->dcb, d, sizeof(DCB));
    u->txhold = u->xoffsent = u->pendch = 0;
    u->rxin = u->rxout = u->rxcnt = 0;
    u->txin = u->txout = u->txcnt = 0;
    evb[i].evword = u->evmask = u->err = 0;
    u->hwnd = 0;
    u->rxnote = u->txnote = u->evnote = 0;
    u->txempty = 1;
    w->rx_rd = w->rx_wr;                /* what came before the port was opened is old */
    w->msr &= 0xF0;
    w->lsr = 0;
    w->brk = 0;
    w->mcr = (BYTE)((d->fDtrDisable ? 0 : 1) | (d->fRtsDisable ? 0 : 2));
    w->state |= WSS_OPEN | WSS_WIN;
    settings(i);
    u->open = 1;
    if (!timer) timer = CreateSystemTimer(TICK, (FARPROC)TimerTick);
    return 0;
}

int WINAPI __loadds setcom(DCB FAR *d)
{
    int i, e;
    init();
    i = usb_port(d->Id);
    if (i < 0) return orig[2] ? ((FN_DCB)orig[2])(d) : IE_BADID;
    if (!ups[i].open) return IE_NOPEN;
    e = check_dcb(d);
    if (e) return e;
    enter(i);
    fcopy(&ups[i].dcb, d, sizeof(DCB));
    if (!d->fOutX) ups[i].txhold = 0;
    settings(i);
    leave(i);
    return 0;
}

/* the queue definition block USER gives (before inicom) */
struct qdb {
    char FAR *pqRx;
    int cbqRx;
    char FAR *pqTx;
    int cbqTx;
};

int WINAPI __loadds setque(int cid, struct qdb FAR *q)
{
    int i;
    init();
    i = usb_port(cid);
    if (i < 0) return orig[3] ? ((FN_QUE)orig[3])(cid, q) : IE_BADID;
    if (ups[i].open) enter(i);
    ups[i].rxq = q->pqRx;
    ups[i].rxsize = (WORD)q->cbqRx;
    ups[i].txq = q->pqTx;
    ups[i].txsize = (WORD)q->cbqTx;
    ups[i].rxin = ups[i].rxout = ups[i].rxcnt = 0;
    ups[i].txin = ups[i].txout = ups[i].txcnt = 0;
    if (ups[i].open) leave(i);
    return 0;
}

static int read_bytes(int i, LPSTR buf, int n)
{
    struct uport *u = &ups[i];
    int k = 0;
    WORD f;
    enter(i);
    while (k < n && u->rxcnt) {
        buf[k++] = u->rxq[u->rxout];
        if (++u->rxout == u->rxsize) u->rxout = 0;
        f = irqsave();
        u->rxcnt--;
        irqrestore(f);
        if (k < n && !u->rxcnt) service(i);
    }
    leave(i);
    return k;
}

static int write_bytes(int i, LPSTR buf, int n)
{
    struct uport *u = &ups[i];
    int k = 0;
    WORD f;
    enter(i);
    while (k < n) {
        if (u->txcnt == u->txsize) {
            service(i);
            if (u->txcnt == u->txsize) break;
        }
        u->txq[u->txin] = buf[k++];
        if (++u->txin == u->txsize) u->txin = 0;
        f = irqsave();
        u->txcnt++;
        irqrestore(f);
    }
    if (k < n) u->err |= CE_TXFULL;
    leave(i);
    return k;
}

int WINAPI __loadds reccom(int cid)
{
    int i;
    char c;
    i = usb_port(cid);
    if (i < 0) return orig[4] ? ((FN_CID)orig[4])(cid) : -1;
    if (!ups[i].open) return -1;
    if (read_bytes(i, &c, 1) != 1) return -2;
    return (BYTE)c;
}

int WINAPI __loadds sndcom(int cid, int ch)
{
    int i;
    char c = (char)ch;
    i = usb_port(cid);
    if (i < 0) return orig[5] ? ((FN_CID2)orig[5])(cid, ch) : -1;
    if (!ups[i].open) return 0x8000;
    return write_bytes(i, &c, 1) == 1 ? 0 : CE_TXFULL;
}

int WINAPI __loadds ctx(int cid, int ch)
{
    int i;
    i = usb_port(cid);
    if (i < 0) return orig[6] ? ((FN_CID2)orig[6])(cid, ch) : 0x8000;
    if (!ups[i].open) return 0x8000;
    if (ups[i].pendch) return 0x4000;
    enter(i);
    ups[i].pendval = (BYTE)ch;
    ups[i].pendch = 1;
    leave(i);
    return 0;
}

int WINAPI __loadds trmcom(int cid)
{
    int i, r = 0;
    struct uport *u;
    struct winserport FAR *w;
    DWORD t0;
    i = usb_port(cid);
    if (i < 0) return orig[7] ? ((FN_CID)orig[7])(cid) : 0x8000;
    u = &ups[i];
    w = wport(i);
    if (!u->open) return 0x8000;
    /* the queued bytes go out first, while the device is there */
    t0 = GetSystemMSecCount();
    for (;;) {
        enter(i);
        leave(i);
        if (!(w->state & WSS_PRESENT) || (!u->txcnt && !u->pendch && w->tx_wr == w->tx_rd && !w->txbusy)) break;
        if (GetSystemMSecCount() - t0 > CLOSE_WAIT) {
            r = -2;
            break;
        }
    }
    enter(i);
    u->open = 0;
    u->hwnd = 0;
    w->mcr = 0;
    w->brk = 0;
    w->state &= (BYTE)~(WSS_OPEN | WSS_WIN);
    w->setseq++;
    busy = 0;
    for (i = 0; i < NPORT && !ups[i].open; i++)
        ;
    if (i == NPORT && timer) {
        KillSystemTimer(timer);
        timer = 0;
    }
    return r;
}

int WINAPI __loadds stacom(int cid, COMSTAT FAR *cs)
{
    int i, e;
    struct uport *u;
    i = usb_port(cid);
    if (i < 0) return orig[8] ? ((FN_STAT)orig[8])(cid, cs) : 0x8000;
    u = &ups[i];
    if (!u->open) return 0x8000;
    enter(i);
    if (cs) {
        BYTE st = 0;
        if (u->txhold) st |= CSTF_XOFFHOLD;
        if (u->xoffsent) st |= CSTF_XOFFSENT;
        if (u->pendch) st |= CSTF_TXIM;
        if ((u->dcb.fOutxCtsFlow) && !(wport(i)->msr & SM_CTS)) st |= CSTF_CTSHOLD;
        if ((u->dcb.fOutxDsrFlow) && !(wport(i)->msr & SM_DSR)) st |= CSTF_DSRHOLD;
        cs->status = st;
        cs->cbInQue = u->rxcnt;
        cs->cbOutQue = u->txcnt + (WORD)(wport(i)->tx_wr - wport(i)->tx_rd);
    }
    e = u->err;
    if (!(wport(i)->state & WSS_PRESENT)) e |= CE_MODE;  /* the device was pulled */
    u->err = 0;
    leave(i);
    return e;
}

LONG WINAPI __loadds cextfcn(int cid, int fcn)
{
    int i, k, hi;
    LONG r;
    init();
    i = usb_port(cid);
    if (fcn == GETMAXCOM) {
        r = orig[9] ? ((FN_EXT)orig[9])(cid & 0x80 ? 0 : cid, fcn) : 3;
        if (r < 0 || r > 0x7F) r = 3;
        if (area)
            for (k = 0; k < area->nports && k < NPORT; k++) {
                hi = area->port[k].com - 1;
                if (hi > r && hi < 9) r = hi;
            }
        return r;
    }
    if (i < 0) return orig[9] ? ((FN_EXT)orig[9])(cid, fcn) : -1;
    if (!ups[i].open) return -1;
    switch (fcn) {
    case SETXOFF: ups[i].txhold = 1; return 0;
    case SETXON: ups[i].txhold = 0; return 0;
    case SETRTS: set_mcr(i, 2, 0); return 0;
    case CLRRTS: set_mcr(i, 0, 2); return 0;
    case SETDTR: set_mcr(i, 1, 0); return 0;
    case CLRDTR: set_mcr(i, 0, 1); return 0;
    case RESETDEV: return 0;
    case GETMAXLPT: return orig[9] ? ((FN_EXT)orig[9])(0x80, fcn) : 0x82;
    case GETBASEIRQ: return 0;          /* no UART: base and IRQ 0 */
    }
    return -1;
}

int WINAPI __loadds cflush(int cid, int q)
{
    int i;
    struct uport *u;
    i = usb_port(cid);
    if (i < 0) return orig[10] ? ((FN_CID2)orig[10])(cid, q) : 0x8000;
    u = &ups[i];
    if (!u->open) return 0x8000;
    enter(i);
    if (q == 0) {
        u->txin = u->txout = u->txcnt = 0;
        u->pendch = 0;
        wport(i)->purge |= 2;           /* the core drops its ring too */
    } else {
        u->rxin = u->rxout = u->rxcnt = 0;
        wport(i)->rx_rd = wport(i)->rx_wr;
    }
    busy = 0;
    return u->err;
}

WORD FAR *WINAPI __loadds cevt(int cid, int mask)
{
    int i;
    i = usb_port(cid);
    if (i < 0) return orig[11] ? ((FN_EVT)orig[11])(cid, mask) : NULL;
    if (!ups[i].open) return NULL;
    ups[i].evmask = (WORD)mask;
    return &evb[i].evword;
}

WORD WINAPI __loadds cevtGet(int cid, int mask)
{
    int i;
    WORD e, f;
    i = usb_port(cid);
    if (i < 0) return orig[12] ? (WORD)((FN_CID2)orig[12])(cid, mask) : 0;
    if (!ups[i].open) return 0;
    enter(i);
    f = irqsave();
    e = evb[i].evword;
    evb[i].evword &= (WORD)~mask;
    irqrestore(f);
    busy = 0;
    return e;
}

int WINAPI __loadds csetbrk(int cid)
{
    int i;
    i = usb_port(cid);
    if (i < 0) return orig[13] ? ((FN_CID)orig[13])(cid) : -1;
    if (!ups[i].open) return -1;
    wport(i)->brk = 1;
    wport(i)->setseq++;
    return 0;
}

int WINAPI __loadds cclrbrk(int cid)
{
    int i;
    i = usb_port(cid);
    if (i < 0) return orig[14] ? ((FN_CID)orig[14])(cid) : -1;
    if (!ups[i].open) return -1;
    wport(i)->brk = 0;
    wport(i)->setseq++;
    return 0;
}

DCB FAR *WINAPI __loadds getdcb(int cid)
{
    int i;
    i = usb_port(cid);
    if (i < 0) return orig[15] ? ((FN_GETDCB)orig[15])(cid) : NULL;
    ups[i].dcb.Id = (BYTE)cid;
    return &ups[i].dcb;
}

void WINAPI __loadds SuspendOpenCommPorts(void)
{
    init();
    if (orig[17]) ((FN_VOID)orig[17])();
}

void WINAPI __loadds ReactivateOpenCommPorts(void)
{
    init();
    if (orig[18]) ((FN_VOID)orig[18])();
}

int WINAPI __loadds CommWriteString(int cid, LPSTR buf, int n)
{
    int i, k;
    i = usb_port(cid);
    if (i < 0) {
        if (orig[19]) return ((FN_STR)orig[19])(cid, buf, n);
        /* a Windows 3.0 driver: byte by byte */
        for (k = 0; k < n && orig[5] && !((FN_CID2)orig[5])(cid, (BYTE)buf[k]); k++)
            ;
        return k;
    }
    if (!ups[i].open) return -1;
    return write_bytes(i, buf, n);
}

int WINAPI __loadds ReadCommString(int cid, LPSTR buf, int n)
{
    int i, k, c;
    i = usb_port(cid);
    if (i < 0) {
        if (orig[20]) return ((FN_STR)orig[20])(cid, buf, n);
        for (k = 0; k < n && orig[4] && (c = ((FN_CID)orig[4])(cid)) >= 0; k++) buf[k] = (char)c;
        return k;
    }
    if (!ups[i].open) return -1;
    return read_bytes(i, buf, n);
}

BOOL WINAPI __loadds EnableNotification(int cid, HWND hwnd, WORD intrig, WORD outtrig)
{
    int i;
    i = usb_port(cid);
    if (i < 0) return orig[0] ? ((FN_NOTIFY)orig[0])(cid, hwnd, intrig, outtrig) : FALSE;
    if (!ups[i].open) return FALSE;
    if (!postmsg) {
        HMODULE hu = GetModuleHandle("USER");
        if (hu) postmsg = (FN_POST)GetProcAddress(hu, MAKEINTRESOURCE(110));
        if (!postmsg) return FALSE;
    }
    enter(i);
    ups[i].intrig = intrig;
    ups[i].outtrig = outtrig;
    ups[i].rxnote = ups[i].txnote = ups[i].evnote = 0;
    ups[i].hwnd = hwnd;
    busy = 0;
    return TRUE;
}
