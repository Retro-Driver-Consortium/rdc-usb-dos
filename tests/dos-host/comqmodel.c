/* comqmodel.c - src/comm/rdcucomq.c's queues, flow control, events and
   WM_COMMNOTIFY causes (design record 0016, section 5.4).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2 and run by scripts\build.ps1 -Target
   src and scripts\build.sh -Target src; a failure stops the build, and
   altered copies (comqalter.py) must each fail it. C89 only, as the driver's
   own sources are, and no C runtime function is linked into rdcucomq.c.

   The model is the driver: USER's two queues, the DCB applied, the modem
   lines, the clock and the watermarks. Every rule of section 5.4 is exercised
   at its bounds and with its edges; rdcucomq.h names the Windows 3.1 DDK file
   each rule was read from. */
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "rdcucomq.h"
#include "rdcucomq.c"

static struct rdcu_cq cq;
static struct rdcu_cq_dcb dcb;
static unsigned char rxb[32], txb[32];
static unsigned long now;
static unsigned checks, failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("comqmodel: FAIL %s\n", what);
    }
}

/* a fresh port: 8-byte queues unless the test asks otherwise; 8N1, 9,600,
   no flow control, no time-outs; XON 11h, XOFF 13h, XonLim 1, XoffLim 2 */
static void fresh(unsigned rxs, unsigned txs)
{
    memset(&cq, 0, sizeof cq);
    memset(&dcb, 0, sizeof dcb);
    memset(rxb, 0, sizeof rxb);
    memset(txb, 0, sizeof txb);
    now = 1000;
    rdcu_cq_init(&cq);
    rdcu_cq_setque(&cq, (rdcu_cq_ptr)rxb, rxs, (rdcu_cq_ptr)txb, txs);
    dcb.BaudRate = 9600;
    dcb.ByteSize = 8;
    dcb.Parity = 0;
    dcb.StopBits = 0;
    dcb.XonChar = 0x11;
    dcb.XoffChar = 0x13;
    dcb.XonLim = 1;
    dcb.XoffLim = 2;
    dcb.PeChar = '?';
    dcb.EofChar = 0x1A;
    rdcu_cq_setdcb(&cq, &dcb, now, 0);
}

static int apply(void)
{
    return rdcu_cq_setdcb(&cq, &dcb, now, 0);
}

/* the application's read: the byte, -2 for none, -3 for a waiting error */
static int rec1(void)
{
    unsigned char b = 0;
    int r = rdcu_cq_rec(&cq, &b);

    if (r == 1)
        return (int)b;
    return r == 0 ? -2 : -3;
}

/* the device's transmit: the byte or -2 for none */
static int take1(void)
{
    unsigned char b = 0;

    return rdcu_cq_take(&cq, &b) ? (int)b : -2;
}

static unsigned st(struct rdcu_cq_comstat *cs)
{
    return rdcu_cq_status(&cq, cs);
}

/* COMSTAT's status byte: whether the named CSTF_* bit is set */
#define CSTAT(cs, bit) (((cs).status & (bit)) != 0)

/* GetCommEventMask */
static unsigned ev(unsigned mask)
{
    return rdcu_cq_cevtget(&cq, mask);
}

/* every line high */
#define LINES (RDCU_CQ_LINE_CTS | RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD)

/* the byte-packed COMSTAT Windows fills: status, then the two WORD counts */
static void comstat_layout(void)
{
    check(sizeof(struct rdcu_cq_comstat) == 5, "COMSTAT: five bytes");
    check(offsetof(struct rdcu_cq_comstat, cbInQue) == 1, "COMSTAT: cbInQue at 1");
    check(offsetof(struct rdcu_cq_comstat, cbOutQue) == 3, "COMSTAT: cbOutQue at 3");
}

/* the DCB's flag word's 16 bits, at the offset WINDOWS.H's DCB gives them:
   right after DsrTimeout (Id through DsrTimeout are 12 bytes in every build) */
static unsigned short flagword(struct rdcu_cq_dcb *d)
{
    unsigned short w;

    memcpy(&w, (unsigned char *)d + offsetof(struct rdcu_cq_dcb, DsrTimeout)
           + sizeof(d->DsrTimeout), sizeof w);
    return w;
}

/* the byte-packed DCB Windows passes (WINDOWS.H declares it under pack(1)):
   every member's offset before and after the flag word, the flag word's bit
   for each flag, and the structure's size with nothing after TxDelay */
static void dcb_layout(void)
{
    struct rdcu_cq_dcb d;

    check(offsetof(struct rdcu_cq_dcb, Id) == 0, "DCB: Id at 0");
    check(offsetof(struct rdcu_cq_dcb, BaudRate) == 1, "DCB: BaudRate at 1");
    check(offsetof(struct rdcu_cq_dcb, ByteSize) == 3, "DCB: ByteSize at 3");
    check(offsetof(struct rdcu_cq_dcb, Parity) == 4, "DCB: Parity at 4");
    check(offsetof(struct rdcu_cq_dcb, StopBits) == 5, "DCB: StopBits at 5");
    check(offsetof(struct rdcu_cq_dcb, RlsTimeout) == 6, "DCB: RlsTimeout at 6");
    check(offsetof(struct rdcu_cq_dcb, CtsTimeout) == 8, "DCB: CtsTimeout at 8");
    check(offsetof(struct rdcu_cq_dcb, DsrTimeout) == 10, "DCB: DsrTimeout at 10");
    /* after the flag word the members are byte-precise, however wide the flag
       word's storage unit is in this build */
    check(offsetof(struct rdcu_cq_dcb, XoffChar) - offsetof(struct rdcu_cq_dcb, XonChar) == 1,
          "DCB: XoffChar after XonChar");
    check(offsetof(struct rdcu_cq_dcb, XonLim) - offsetof(struct rdcu_cq_dcb, XonChar) == 2,
          "DCB: XonLim after XonChar");
    check(offsetof(struct rdcu_cq_dcb, XoffLim) - offsetof(struct rdcu_cq_dcb, XonLim) == 2,
          "DCB: XoffLim after XonLim");
    check(offsetof(struct rdcu_cq_dcb, PeChar) - offsetof(struct rdcu_cq_dcb, XoffLim) == 2,
          "DCB: PeChar after XoffLim");
    check(offsetof(struct rdcu_cq_dcb, EofChar) - offsetof(struct rdcu_cq_dcb, PeChar) == 1,
          "DCB: EofChar after PeChar");
    check(offsetof(struct rdcu_cq_dcb, EvtChar) - offsetof(struct rdcu_cq_dcb, EofChar) == 1,
          "DCB: EvtChar after EofChar");
    check(offsetof(struct rdcu_cq_dcb, TxDelay) - offsetof(struct rdcu_cq_dcb, EvtChar) == 1,
          "DCB: TxDelay after EvtChar");
    /* each flag's bit, in WINDOWS.H's order: fBinary is bit 0, fDummy2 bit 15 */
    memset(&d, 0, sizeof d);
    d.fBinary = 1;
    check(flagword(&d) == 0x0001, "DCB: fBinary is bit 0");
    memset(&d, 0, sizeof d);
    d.fOutxCtsFlow = 1;
    check(flagword(&d) == 0x0008, "DCB: fOutxCtsFlow is bit 3");
    memset(&d, 0, sizeof d);
    d.fDummy = 3;
    check(flagword(&d) == 0x0060, "DCB: fDummy is bits 5 and 6");
    memset(&d, 0, sizeof d);
    d.fDtrDisable = 1;
    check(flagword(&d) == 0x0080, "DCB: fDtrDisable is bit 7");
    memset(&d, 0, sizeof d);
    d.fInX = 1;
    check(flagword(&d) == 0x0200, "DCB: fInX is bit 9");
    memset(&d, 0, sizeof d);
    d.fRtsflow = 1;
    check(flagword(&d) == 0x4000, "DCB: fRtsflow is bit 14");
    memset(&d, 0, sizeof d);
    d.fDummy2 = 1;
    check(flagword(&d) == 0x8000, "DCB: fDummy2 is bit 15");
    /* the whole structure is the 12 bytes before the flag word, the flag
       word's unit, and the 11 bytes after it; nothing follows TxDelay */
    check(sizeof(struct rdcu_cq_dcb) ==
          offsetof(struct rdcu_cq_dcb, XonChar) + 11,
          "DCB: nothing after TxDelay");
}

static void queues(void)
{
    struct rdcu_cq_comstat cs;

    fresh(8, 8);
    check(rdcu_cq_rx(&cq, 'A', 0) == 1, "rx one byte");
    check(rdcu_cq_rx(&cq, 'B', 0) == 1, "rx two bytes");
    check(st(&cs) == 0 && cs.cbInQue == 2, "rx count");
    check(rec1() == 'A' && rec1() == 'B', "rx first in first out");
    check(rec1() == -2 && rec1() == -2, "rx empty gives none");
    /* the ring wraps */
    fresh(4, 4);
    rdcu_cq_rx(&cq, 'A', 0);
    rdcu_cq_rx(&cq, 'B', 0);
    check(rec1() == 'A' && rec1() == 'B', "wrap: the first two");
    rdcu_cq_rx(&cq, 'C', 0);
    rdcu_cq_rx(&cq, 'D', 0);
    rdcu_cq_rx(&cq, 'E', 0);
    rdcu_cq_rx(&cq, 'F', 0);
    check(rec1() == 'C' && rec1() == 'D' && rec1() == 'E' && rec1() == 'F',
          "wrap: the order kept");
    /* a full queue: the byte is dropped and CE_RXOVER is read once */
    fresh(4, 4);
    check(rdcu_cq_rx(&cq, 'A', 0) == 1, "full: A");
    check(rdcu_cq_rx(&cq, 'B', 0) == 1, "full: B");
    check(rdcu_cq_rx(&cq, 'C', 0) == 1, "full: C");
    check(rdcu_cq_rx(&cq, 'D', 0) == 1, "full: D");
    check(rdcu_cq_rx(&cq, 'E', 0) == 0, "full: E refused");
    check(st(&cs) == RDCU_CQ_CE_RXOVER && cs.cbInQue == 4, "full: CE_RXOVER");
    check(st(&cs) == 0, "full: the error read once");
    check(rec1() == 'A' && rec1() == 'B' && rec1() == 'C' && rec1() == 'D',
          "full: the bytes kept");
    /* the transmit queue */
    fresh(8, 8);
    check(rdcu_cq_tx(&cq, 'A') == 0, "tx A");
    check(rdcu_cq_tx(&cq, 'B') == 0, "tx B");
    check(take1() == 'A' && take1() == 'B', "tx order");
    check(take1() == -2, "tx empty gives none");
    fresh(2, 2);
    check(rdcu_cq_tx(&cq, 'A') == 0 && rdcu_cq_tx(&cq, 'B') == 0, "tx fills");
    check(rdcu_cq_tx(&cq, 'C') == RDCU_CQ_CE_TXFULL, "tx full: CE_TXFULL");
    check(st(&cs) == RDCU_CQ_CE_TXFULL && cs.cbOutQue == 2, "tx full: the count");
    check(take1() == 'A' && take1() == 'B', "tx full: the bytes kept");
    /* stacom and the other answers give the error word, stacom clearing it */
    fresh(2, 2);
    rdcu_cq_rx(&cq, 'A', 0);
    rdcu_cq_rx(&cq, 'B', 0);
    rdcu_cq_rx(&cq, 'C', 0);
    check(rdcu_cq_status(&cq, 0) == RDCU_CQ_CE_RXOVER,
          "stacom without a COMSTAT");
    check(rdcu_cq_status(&cq, 0) == 0, "stacom without a COMSTAT, once");
    rdcu_cq_rx(&cq, 'C', 0);
    check(rdcu_cq_tx(&cq, 'D') == 0, "sndcom accepts byte with pending error");
    check(rdcu_cq_tx(&cq, 'E') == 0, "sndcom fills queue with pending error");
    check(rdcu_cq_tx(&cq, 'F') == RDCU_CQ_CE_TXFULL, "sndcom returns only enqueue error");
    check(rdcu_cq_status(&cq, 0) == (RDCU_CQ_CE_RXOVER | RDCU_CQ_CE_TXFULL),
          "sndcom leaves the errors for stacom");
    check(take1() == 'D' && take1() == 'E', "sndcom keeps both accepted bytes");
}

static void close_rx(void)
{
    fresh(2, 2);
    dcb.fInX = dcb.fOutX = 1;
    dcb.XoffLim = 2;
    dcb.fBinary = 0;
    dcb.EofChar = 'E';
    apply();
    cq.discard_rx = 1;
    check(!rdcu_cq_rx(&cq, 'E', 0) && !cq.eof, "discard does not latch EOF");
    check(!rdcu_cq_rx(&cq, 'A', 0) && !cq.rxcount && rdcu_cq_flow(&cq) == -1,
          "discard does not queue data or generate XOFF");
    check(!rdcu_cq_rx(&cq, (unsigned char)dcb.XoffChar, 0) && cq.xoff_held,
          "discard still honors XOFF");
    check(!rdcu_cq_rx(&cq, (unsigned char)dcb.XonChar, 0) && !cq.xoff_held,
          "discard still honors XON");
}

static void filters(void)
{
    struct rdcu_cq_comstat cs;

    /* the byte is masked to ByteSize */
    fresh(8, 8);
    dcb.ByteSize = 5;
    check(apply() == 0, "5-bit DCB");
    check(rdcu_cq_rx(&cq, 0xFF, 0) == 1, "5-bit byte queued");
    check(rec1() == 0x1F, "5-bit byte masked");
    /* fNull drops a masked null, and only a masked one */
    fresh(8, 8);
    dcb.fNull = 1;
    apply();
    check(rdcu_cq_rx(&cq, 0x00, 0) == 0, "fNull: 00 dropped");
    check(rec1() == -2, "fNull: nothing queued");
    check(rdcu_cq_rx(&cq, 0x41, 0) == 1 && rec1() == 0x41, "fNull: A kept");
    fresh(8, 8);
    dcb.fNull = 1;
    dcb.ByteSize = 5;
    apply();
    check(rdcu_cq_rx(&cq, 0x20, 0) == 0, "fNull: 20 masked to 0 dropped");
    check(rdcu_cq_rx(&cq, 0x01, 0) == 1, "fNull: 01 kept");
    fresh(8, 8);
    check(rdcu_cq_rx(&cq, 0x00, 0) == 1 && rec1() == 0, "fNull off: 00 kept");
    /* EofChar with fBinary clear is dropped and remembered; later bytes are
       CE_RXOVER and the read gives EofChar while the queue is empty */
    fresh(8, 8);
    check(rdcu_cq_rx(&cq, 0x1A, 0) == 0, "EOF: the character dropped");
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_EOF) && cs.cbInQue == 0, "EOF: fEof set");
    check(rec1() == 0x1A, "EOF: the read gives EofChar");
    check(rec1() == 0x1A, "EOF: and again");
    check(rdcu_cq_rx(&cq, 0x41, 0) == 0, "EOF: a later byte dropped");
    check(st(&cs) == RDCU_CQ_CE_RXOVER, "EOF: CE_RXOVER");
    /* fBinary keeps EofChar as data */
    fresh(8, 8);
    dcb.fBinary = 1;
    apply();
    check(rdcu_cq_rx(&cq, 0x1A, 0) == 1 && rec1() == 0x1A,
          "fBinary: EofChar is data");
    /* the end of the input seen in text mode, then a DCB with fBinary: the
       end is forgotten and bytes are taken again */
    fresh(8, 8);
    rdcu_cq_rx(&cq, 0x1A, 0);
    dcb.fBinary = 1;
    apply();
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_EOF), "EOF then fBinary: fEof cleared");
    check(rdcu_cq_rx(&cq, 0x41, 0) == 1 && rec1() == 0x41, "EOF then fBinary: a byte taken");
    check(st(&cs) == 0, "EOF then fBinary: no CE_RXOVER");
    /* a text-mode DCB again keeps the end until it is seen again */
    dcb.fBinary = 0;
    apply();
    check(rdcu_cq_rx(&cq, 0x42, 0) == 1 && rec1() == 0x42, "EOF then text again: a byte taken");
    /* a flush of the receive queue, and new queues, forget the end too */
    fresh(8, 8);
    rdcu_cq_rx(&cq, 0x1A, 0);
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_rx(&cq, 0x41, 0) == 1 && rec1() == 0x41, "EOF then flush: a byte taken");
    fresh(8, 8);
    rdcu_cq_rx(&cq, 0x1A, 0);
    rdcu_cq_setque(&cq, (rdcu_cq_ptr)rxb, 8, (rdcu_cq_ptr)txb, 8);
    check(rdcu_cq_rx(&cq, 0x41, 0) == 1 && rec1() == 0x41, "EOF then new queues: a byte taken");
}

static void line_errors(void)
{
    struct rdcu_cq_comstat cs;

    /* a parity error is recorded and replaced by PeChar */
    fresh(8, 8);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_ERR | RDCU_CQ_EV_BREAK);
    dcb.Parity = 2;
    dcb.fParity = 1;
    dcb.fPeChar = 1;
    apply();
    check(rdcu_cq_rx(&cq, 'A', RDCU_CQ_CE_RXPARITY) == 1, "parity: queued");
    check(rec1() == -3, "parity: the error waits");
    check(st(&cs) == RDCU_CQ_CE_RXPARITY, "parity: CE_RXPARITY");
    check(rec1() == '?', "parity: PeChar");
    check(ev(RDCU_CQ_EV_ERR) == RDCU_CQ_EV_ERR, "parity: EV_ERR");
    check(ev(RDCU_CQ_EV_ERR) == 0, "parity: EV_ERR cleared once");
    /* without fPeChar the byte comes as it was */
    fresh(8, 8);
    dcb.Parity = 2;
    dcb.fParity = 1;
    apply();
    check(rdcu_cq_rx(&cq, 'A', RDCU_CQ_CE_RXPARITY) == 1, "no PeChar: queued");
    check(rec1() == -3, "no PeChar: the error waits");
    check(st(&cs) == RDCU_CQ_CE_RXPARITY, "no PeChar: recorded");
    check(rec1() == 'A', "no PeChar: the byte");
    /* the replacement is independent of fParity; the record is not */
    fresh(8, 8);
    dcb.Parity = 2;
    dcb.fParity = 0;
    dcb.fPeChar = 1;
    apply();
    check(rdcu_cq_rx(&cq, 'A', RDCU_CQ_CE_RXPARITY) == 1, "fParity off: queued");
    check(rec1() == '?', "fParity off: PeChar");
    check(st(&cs) == 0, "fParity off: not recorded");
    /* a hardware overrun is recorded and the byte kept */
    fresh(8, 8);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_ERR);
    check(rdcu_cq_rx(&cq, 'B', RDCU_CQ_CE_OVERRUN) == 1, "overrun: queued");
    check(rec1() == -3, "overrun: the error waits");
    check(st(&cs) == RDCU_CQ_CE_OVERRUN, "overrun: CE_OVERRUN");
    check(rec1() == 'B', "overrun: the byte");
    check(ev(RDCU_CQ_EV_ERR) == RDCU_CQ_EV_ERR, "overrun: EV_ERR");
    /* a framing error */
    fresh(8, 8);
    check(rdcu_cq_rx(&cq, 'C', RDCU_CQ_CE_FRAME) == 1, "frame: queued");
    check(rec1() == -3, "frame: the error waits");
    check(st(&cs) == RDCU_CQ_CE_FRAME, "frame: CE_FRAME");
    check(rec1() == 'C', "frame: the byte");
    /* a break */
    fresh(8, 8);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_ERR | RDCU_CQ_EV_BREAK);
    check(rdcu_cq_rx(&cq, 0x00, RDCU_CQ_CE_BREAK) == 1, "break: queued");
    check(rec1() == -3, "break: the error waits");
    check(st(&cs) == RDCU_CQ_CE_BREAK, "break: CE_BREAK");
    check(rec1() == 0, "break: the byte");
    check(ev(RDCU_CQ_EV_BREAK) == RDCU_CQ_EV_BREAK, "break: EV_BREAK");
    check(ev(RDCU_CQ_EV_ERR) == RDCU_CQ_EV_ERR, "break: EV_ERR");
    /* an error waits for stacom before any byte is read */
    fresh(8, 8);
    rdcu_cq_rx(&cq, 'A', 0);
    rdcu_cq_rx(&cq, 'B', RDCU_CQ_CE_FRAME);
    check(rec1() == -3, "error first: the read gives the error");
    check(st(&cs) == RDCU_CQ_CE_FRAME, "error first: stacom clears it");
    check(rec1() == 'A' && rec1() == 'B', "error first: the bytes after");
}

static void rx_flow(void)
{
    struct rdcu_cq_comstat cs;
    unsigned i;

    /* fInX: XOFF at the watermark, once; XON at XonLim, once */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    for (i = 0; i < 5; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == -1, "XOFF: not before the point");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == 0x13, "XOFF: at the point");
    check(rdcu_cq_flow(&cq) == -1, "XOFF: only once");
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT), "XOFF: fXoffSent");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == -1, "XOFF: not again");
    for (i = 0; i < 5; i++)
        rec1();
    check(rdcu_cq_flow(&cq) == -1, "XON: not above XonLim");
    rec1();
    check(rdcu_cq_flow(&cq) == 0x11, "XON: at XonLim");
    check(rdcu_cq_flow(&cq) == -1, "XON: only once");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT), "XON: fXoffSent cleared");
    rec1();
    check(rdcu_cq_flow(&cq) == -1, "XON: nothing more");
    /* with neither XON/XOFF nor a line enabled nothing is sent */
    fresh(8, 8);
    for (i = 0; i < 8; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == -1, "no flow: no character");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT), "no flow: nothing sent");
    /* DTR as receive flow, raised again at XonLim */
    fresh(8, 8);
    dcb.fDtrflow = 1;
    apply();
    check(cq.dtr == 1, "DTR: high at the open");
    for (i = 0; i < 6; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(cq.dtr == 0, "DTR: dropped at the point");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT), "DTR: no XOFF character");
    for (i = 0; i < 5; i++)
        rec1();
    check(cq.dtr == 1, "DTR: raised at XonLim");
    check(rdcu_cq_flow(&cq) == -1, "DTR: no XON character");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT), "DTR: fXoffSent cleared");
    /* RTS likewise */
    fresh(8, 8);
    dcb.fRtsflow = 1;
    apply();
    check(cq.rts == 1, "RTS: high at the open");
    for (i = 0; i < 6; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(cq.rts == 0, "RTS: dropped at the point");
    for (i = 0; i < 5; i++)
        rec1();
    check(cq.rts == 1, "RTS: raised at XonLim");
    /* a disabled line is left low and is not a flow */
    fresh(8, 8);
    dcb.fDtrflow = 1;
    dcb.fDtrDisable = 1;
    apply();
    check(cq.dtr == 0, "DTR disabled: low at the open");
    for (i = 0; i < 6; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(cq.dtr == 0, "DTR disabled: still low");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT), "DTR disabled: nothing sent");
    /* XON only after an XOFF */
    fresh(8, 8);
    dcb.fInX = 1;
    dcb.XonLim = 3;
    apply();
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_rx(&cq, 'a', 0);
    rec1();
    check(rdcu_cq_flow(&cq) == -1, "XON: not without an XOFF");
    /* the XON point is at XonLim, not below it */
    fresh(8, 8);
    dcb.fInX = 1;
    dcb.XonLim = 2;
    dcb.XoffLim = 1;
    apply();
    for (i = 0; i < 7; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == 0x13, "XonLim: XOFF first");
    for (i = 0; i < 4; i++)
        rec1();
    check(rdcu_cq_flow(&cq) == -1, "XonLim: above it no XON");
    rec1();
    check(rdcu_cq_flow(&cq) == 0x11, "XonLim: at it the XON");
    /* cflush of the receive queue raises the line and sends XON */
    fresh(8, 8);
    dcb.fInX = 1;
    dcb.fDtrflow = 1;
    apply();
    for (i = 0; i < 6; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == 0x13 && cq.dtr == 0, "flush: XOFF and DTR low");
    check(rdcu_cq_flush(&cq, 1) == 0, "flush: returns the error word");
    check(cq.rxcount == 0, "flush: the receive queue empty");
    check(rdcu_cq_flow(&cq) == 0x11, "flush: XON");
    check(cq.dtr == 1, "flush: DTR raised");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT) && cs.cbInQue == 0,
          "flush: fXoffSent cleared");
    /* a DCB change enabling DTR flow after an XOFF records the drop, and
       DTR is raised again when the queue drains to XonLim */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    for (i = 0; i < 6; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == 0x13, "DTR late: XOFF first");
    dcb.fDtrflow = 1;
    check(apply() == 0, "DTR late: the DCB applied");
    check(cq.dtr == 0, "DTR late: dropped by the DCB");
    for (i = 0; i < 5; i++)
        rec1();
    check(cq.dtr == 1, "DTR late: raised at XonLim");
    check(rdcu_cq_flow(&cq) == 0x11, "DTR late: XON");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT),
          "DTR late: fXoffSent cleared");
    /* RTS likewise */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    for (i = 0; i < 6; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == 0x13, "RTS late: XOFF first");
    dcb.fRtsflow = 1;
    check(apply() == 0, "RTS late: the DCB applied");
    check(cq.rts == 0, "RTS late: dropped by the DCB");
    for (i = 0; i < 5; i++)
        rec1();
    check(cq.rts == 1, "RTS late: raised at XonLim");
    check(rdcu_cq_flow(&cq) == 0x11, "RTS late: XON");
    /* a flush after a DCB change raises both lines and sends XON */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    for (i = 0; i < 6; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == 0x13, "late flush: XOFF first");
    dcb.fDtrflow = 1;
    dcb.fRtsflow = 1;
    check(apply() == 0, "late flush: the DCB applied");
    check(cq.dtr == 0 && cq.rts == 0, "late flush: both dropped");
    check(rdcu_cq_flush(&cq, 1) == 0, "late flush: flushed");
    check(rdcu_cq_flow(&cq) == 0x11, "late flush: XON");
    check(cq.dtr == 1 && cq.rts == 1, "late flush: both raised");
    /* cflush of the transmit queue */
    fresh(8, 8);
    rdcu_cq_tx(&cq, 'A');
    check(rdcu_cq_flush(&cq, 0) == 0, "flush tx: returns");
    check(take1() == -2, "flush tx: the queue empty");
}

/* fill an 8-byte receive queue to the XOFF point (XoffLim 2) */
static void fill6(void)
{
    unsigned i;

    for (i = 0; i < 6; i++)
        rdcu_cq_rx(&cq, 'a', 0);
}

/* DCB changes while the far end has been asked to stop: whatever the new DCB
   says, an XOFF sent is answered by its XON, a line dropped is raised or
   released, and a flow newly enabled asks the far end to stop */
static void dcb_flow(void)
{
    struct rdcu_cq_comstat cs;
    unsigned i;

    /* fInX cleared after the XOFF went: the XON still follows at XonLim */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    fill6();
    check(rdcu_cq_flow(&cq) == 0x13, "fInX off: XOFF first");
    dcb.fInX = 0;
    check(apply() == 0, "fInX off: the DCB applied");
    check(rdcu_cq_flow(&cq) == -1, "fInX off: nothing at once");
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT),
          "fInX off: fXoffSent kept");
    for (i = 0; i < 4; i++)
        rec1();
    check(rdcu_cq_flow(&cq) == -1, "fInX off: above XonLim no XON");
    rec1();
    check(rdcu_cq_flow(&cq) == 0x11, "fInX off: the XON at XonLim");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT),
          "fInX off: fXoffSent cleared");
    check(rdcu_cq_flow(&cq) == -1, "fInX off: the XON once");
    /* the same, released by a flush */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    fill6();
    check(rdcu_cq_flow(&cq) == 0x13, "fInX off flush: XOFF first");
    dcb.fInX = 0;
    apply();
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_flow(&cq) == 0x11, "fInX off flush: the XON");
    /* the XON is the character of the DCB that sent the XOFF */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    fill6();
    check(rdcu_cq_flow(&cq) == 0x13, "new chars: XOFF first");
    dcb.fInX = 0;
    dcb.XonChar = 0x21;
    dcb.XoffChar = 0x23;
    apply();
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_flow(&cq) == 0x11, "new chars: the XON the far end awaits");
    /* an XOFF not yet taken keeps its character too */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    fill6();
    dcb.XonChar = 0x21;
    dcb.XoffChar = 0x23;
    apply();
    check(rdcu_cq_flow(&cq) == 0x13, "pending XOFF: its own character");
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_flow(&cq) == 0x11, "pending XOFF: its own XON");
    /* the XON char is kept while fInX stays on and the DCB changes it; a new
       XOFF after that uses the new characters */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    fill6();
    check(rdcu_cq_flow(&cq) == 0x13, "kept on: XOFF first");
    dcb.XonChar = 0x21;
    dcb.XoffChar = 0x23;
    apply();
    check(rdcu_cq_flow(&cq) == -1, "kept on: no second XOFF");
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_flow(&cq) == 0x11, "kept on: the old XON");
    fill6();
    check(rdcu_cq_flow(&cq) == 0x23, "kept on: the new XOFF");
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_flow(&cq) == 0x21, "kept on: the new XON");
    /* fInX enabled while a DTR drop is owed: the XOFF goes now, and both
       are answered at XonLim */
    fresh(8, 8);
    dcb.fDtrflow = 1;
    apply();
    fill6();
    check(cq.dtr == 0 && rdcu_cq_flow(&cq) == -1, "fInX late: DTR only");
    dcb.fInX = 1;
    apply();
    check(rdcu_cq_flow(&cq) == 0x13, "fInX late: the XOFF now");
    check(cq.dtr == 0, "fInX late: DTR still low");
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_flow(&cq) == 0x11 && cq.dtr == 1, "fInX late: XON and DTR");
    /* fInX enabled while the queue is full and nothing was asked */
    fresh(8, 8);
    for (i = 0; i < 8; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == -1, "full: nothing without flow");
    dcb.fInX = 1;
    apply();
    check(rdcu_cq_flow(&cq) == 0x13, "full: the XOFF when fInX comes");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == -1, "full: the XOFF once");
    /* an empty queue asks nothing, whatever the watermark */
    fresh(8, 8);
    dcb.fInX = 1;
    dcb.XoffLim = 8;
    apply();
    check(rdcu_cq_flow(&cq) == -1, "empty: no XOFF");
    /* DTR flow cleared while its drop is owed: DTR takes the DCB's state
       now and is not raised later over the application's CLRDTR */
    fresh(8, 8);
    dcb.fDtrflow = 1;
    apply();
    fill6();
    check(cq.dtr == 0, "DTR off: dropped");
    dcb.fDtrflow = 0;
    apply();
    check(cq.dtr == 1, "DTR off: raised by the DCB");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT), "DTR off: nothing owed");
    rdcu_cq_ext(&cq, RDCU_CQ_CLRDTR);
    rdcu_cq_flush(&cq, 1);
    check(cq.dtr == 0, "DTR off: the application's CLRDTR stands");
    /* with nothing owed any more, fInX enabled below the XOFF point asks
       nothing until the queue reaches it */
    fresh(8, 8);
    dcb.fDtrflow = 1;
    apply();
    fill6();
    dcb.fDtrflow = 0;
    apply();
    rec1();
    rec1();
    dcb.fInX = 1;
    apply();
    check(rdcu_cq_flow(&cq) == -1, "nothing owed: no XOFF below the point");
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == 0x13, "nothing owed: the XOFF at the point");
    /* RTS likewise */
    fresh(8, 8);
    dcb.fRtsflow = 1;
    apply();
    fill6();
    check(cq.rts == 0, "RTS off: dropped");
    dcb.fRtsflow = 0;
    apply();
    check(cq.rts == 1, "RTS off: raised by the DCB");
    rdcu_cq_ext(&cq, RDCU_CQ_CLRRTS);
    rdcu_cq_flush(&cq, 1);
    check(cq.rts == 0, "RTS off: the application's CLRRTS stands");
    /* a DCB raising XonLim to the count releases at once */
    fresh(8, 8);
    dcb.fInX = 1;
    dcb.fDtrflow = 1;
    apply();
    fill6();
    check(rdcu_cq_flow(&cq) == 0x13, "XonLim up: XOFF first");
    dcb.XonLim = 6;
    apply();
    check(rdcu_cq_flow(&cq) == 0x11 && cq.dtr == 1, "XonLim up: XON and DTR now");
    /* an XOFF received under fOutX, then a DCB without fOutX: the hold goes,
       since no XON could now release it; SETXOFF's hold stays */
    fresh(8, 8);
    dcb.fOutX = 1;
    apply();
    rdcu_cq_tx(&cq, 'T');
    rdcu_cq_rx(&cq, 0x13, 0);
    check(take1() == -2, "fOutX off: held by the XOFF");
    dcb.fOutX = 0;
    apply();
    check(take1() == 'T', "fOutX off: released by the DCB");
    fresh(8, 8);
    rdcu_cq_tx(&cq, 'T');
    rdcu_cq_ext(&cq, RDCU_CQ_SETXOFF);
    apply();
    check(take1() == -2, "fOutX off: SETXOFF's hold stays");
    rdcu_cq_ext(&cq, RDCU_CQ_SETXON);
    check(take1() == 'T', "fOutX off: SETXON releases it");
    fresh(8, 8);
    dcb.fOutX = 1;
    apply();
    rdcu_cq_tx(&cq, 'T');
    rdcu_cq_rx(&cq, 0x13, 0);
    dcb.XonChar = 0x21;
    apply();
    check(take1() == -2, "fOutX kept: the hold stays over a DCB change");
    rdcu_cq_rx(&cq, 0x21, 0);
    check(take1() == 'T', "fOutX kept: the new XON releases it");
    /* an XON not yet sent when a DCB asks again: the far end is still
       stopped by the first XOFF, so no second XOFF goes and the first XON
       stays owed */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    fill6();
    check(rdcu_cq_flow(&cq) == 0x13, "XON unsent: XOFF first");
    dcb.XonLim = 6;
    apply();
    dcb.XonLim = 1;
    dcb.XonChar = 0x21;
    dcb.XoffChar = 0x23;
    apply();
    check(rdcu_cq_flow(&cq) == -1, "XON unsent: nothing more is sent");
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT), "XON unsent: fXoffSent again");
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_flow(&cq) == 0x11, "XON unsent: the first XON at last");
    check(rdcu_cq_flow(&cq) == -1, "XON unsent: once");
    /* an XOFF not yet sent when the queue drains: it is withdrawn, and no
       XON follows */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    fill6();
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_flow(&cq) == -1, "XOFF unsent: withdrawn, no XON");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_XOFFSENT), "XOFF unsent: nothing owed");
    fill6();
    check(rdcu_cq_flow(&cq) == 0x13, "XOFF unsent: the next XOFF");
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_flow(&cq) == 0x11, "XOFF unsent: and its XON");
    /* new queues release an XOFF still owed */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    fill6();
    check(rdcu_cq_flow(&cq) == 0x13, "setque: XOFF first");
    rdcu_cq_setque(&cq, (rdcu_cq_ptr)rxb, 8, (rdcu_cq_ptr)txb, 8);
    check(rdcu_cq_flow(&cq) == 0x11, "setque: the XON");
    /* smaller queues on an open port: the XOFF point follows the new size,
       for XON/XOFF and for the lines */
    fresh(8, 8);
    dcb.fInX = 1;
    dcb.fDtrflow = 1;
    dcb.fRtsflow = 1;
    apply();
    rdcu_cq_setque(&cq, (rdcu_cq_ptr)rxb, 4, (rdcu_cq_ptr)txb, 4);
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == -1 && cq.dtr == 1, "shrink: not before the new point");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == 0x13, "shrink: XOFF at the new point");
    check(cq.dtr == 0 && cq.rts == 0, "shrink: both lines dropped at it");
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_flow(&cq) == 0x11 && cq.dtr == 1 && cq.rts == 1, "shrink: released");
    /* larger queues: the point moves out with them */
    fresh(8, 8);
    dcb.fInX = 1;
    apply();
    rdcu_cq_setque(&cq, (rdcu_cq_ptr)rxb, 16, (rdcu_cq_ptr)txb, 16);
    for (i = 0; i < 13; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == -1, "grow: not at the old point");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_flow(&cq) == 0x13, "grow: XOFF at the new point");
}

static void tx_flow(void)
{
    struct rdcu_cq_comstat cs;

    /* fOutX: an XOFF received holds the output and is not data */
    fresh(8, 8);
    dcb.fOutX = 1;
    apply();
    check(rdcu_cq_rx(&cq, 0x13, 0) == 0, "XOFF received: consumed");
    check(rdcu_cq_tx(&cq, 'A') == 0, "XOFF received: A queued");
    check(take1() == -2, "XOFF received: the output holds");
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_XOFFHOLD) && cs.cbOutQue == 1,
          "XOFF received: fXoffHold");
    check(rdcu_cq_rx(&cq, 0x11, 0) == 0, "XON received: consumed");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_XOFFHOLD), "XON received: the hold gone");
    check(take1() == 'A', "XON received: the output goes");
    /* without fOutX they are data */
    fresh(8, 8);
    check(rdcu_cq_rx(&cq, 0x13, 0) == 1, "fOutX off: XOFF is data");
    check(rec1() == 0x13, "fOutX off: the byte");
    /* SETXOFF holds and SETXON releases, fOutX or not */
    fresh(8, 8);
    rdcu_cq_tx(&cq, 'A');
    check(rdcu_cq_ext(&cq, RDCU_CQ_SETXOFF) == 0, "SETXOFF: answered");
    check(take1() == -2, "SETXOFF: held");
    check(rdcu_cq_ext(&cq, RDCU_CQ_SETXON) == 0, "SETXON: answered");
    check(take1() == 'A', "SETXON: released");
    check(rdcu_cq_ext(&cq, 99) == -1, "ext: an unknown code refused");
    /* cextfcn's four line functions */
    fresh(8, 8);
    check(rdcu_cq_ext(&cq, RDCU_CQ_CLRRTS) == 0 && cq.rts == 0, "CLRRTS");
    check(rdcu_cq_ext(&cq, RDCU_CQ_SETRTS) == 0 && cq.rts == 1, "SETRTS");
    check(rdcu_cq_ext(&cq, RDCU_CQ_CLRDTR) == 0 && cq.dtr == 0, "CLRDTR");
    check(rdcu_cq_ext(&cq, RDCU_CQ_SETDTR) == 0 && cq.dtr == 1, "SETDTR");
    /* a disabled line is low at the open */
    fresh(8, 8);
    dcb.fRtsDisable = 1;
    apply();
    check(cq.rts == 0, "RTS disabled: low at the open");
    /* csetbrk holds the output */
    fresh(8, 8);
    rdcu_cq_tx(&cq, 'A');
    check(rdcu_cq_break(&cq, 1) == 0, "break: set");
    check(take1() == -2, "break: held");
    check(rdcu_cq_break(&cq, 0) == 0, "break: cleared");
    check(take1() == 'A', "break: released");
    /* ctx: one immediate byte, before the queue */
    fresh(8, 8);
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_tx(&cq, 'B');
    check(rdcu_cq_ctx(&cq, 'Z') == 0, "ctx: taken");
    check(rdcu_cq_ctx(&cq, 'Y') == 0x4000, "ctx: a second refused");
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_TXIM), "ctx: fTxim");
    check(take1() == 'Z', "ctx: the immediate byte first");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_TXIM), "ctx: fTxim cleared");
    check(take1() == 'A' && take1() == 'B', "ctx: the queue after");
    /* the immediate byte with an empty queue */
    fresh(8, 8);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_TXEMPTY);
    check(rdcu_cq_ctx(&cq, 'Q') == 0, "ctx empty: taken");
    check(take1() == 'Q', "ctx empty: the byte");
    check(ev(RDCU_CQ_EV_TXEMPTY) == RDCU_CQ_EV_TXEMPTY,
          "ctx empty: EV_TXEMPTY");
    /* an XON received with a full receive queue still clears the hold: the
       XOFF held the output, ordinary bytes fill the queue, and the XON is
       acted on before the fullness guard drops it */
    fresh(4, 4);
    dcb.fOutX = 1;
    apply();
    check(rdcu_cq_rx(&cq, 0x13, 0) == 0, "full queue: the XOFF consumed");
    rdcu_cq_tx(&cq, 'T');
    check(take1() == -2, "full queue: the output held");
    check(rdcu_cq_rx(&cq, 'a', 0) == 1, "full queue: a");
    check(rdcu_cq_rx(&cq, 'b', 0) == 1, "full queue: b");
    check(rdcu_cq_rx(&cq, 'c', 0) == 1, "full queue: c");
    check(rdcu_cq_rx(&cq, 'd', 0) == 1, "full queue: d");
    check(rdcu_cq_rx(&cq, 0x11, 0) == 0, "full queue: the XON consumed");
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_XOFFHOLD),
          "full queue: the XON cleared the hold");
    check(take1() == 'T', "full queue: the output goes");
    /* the same, and a flush of the receive queue leaves the output released */
    fresh(4, 4);
    dcb.fOutX = 1;
    apply();
    rdcu_cq_rx(&cq, 0x13, 0);
    rdcu_cq_tx(&cq, 'T');
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_rx(&cq, 'b', 0);
    rdcu_cq_rx(&cq, 'c', 0);
    rdcu_cq_rx(&cq, 'd', 0);
    check(rdcu_cq_rx(&cq, 0x11, 0) == 0, "full queue flush: the XON consumed");
    check(rdcu_cq_flush(&cq, 1) == 0, "full queue flush: the queue flushed");
    check(take1() == 'T', "full queue flush: the output goes");
}

static void holds(void)
{
    struct rdcu_cq_comstat cs;

    /* fOutxCtsFlow holds while CTS is low */
    fresh(8, 8);
    dcb.fOutxCtsFlow = 1;
    apply();
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, now);
    check(rdcu_cq_held(&cq) == 1, "CTS flow: held");
    check(take1() == -2, "CTS flow: the output holds");
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_CTSHOLD) && cs.cbOutQue == 1,
          "CTS flow: fCtsHold");
    rdcu_cq_modem(&cq, LINES, now);
    check(rdcu_cq_held(&cq) == 0, "CTS flow: released");
    check(take1() == 'A', "CTS flow: the byte");
    /* a time-out alone holds, as MSRWait does */
    fresh(8, 8);
    dcb.CtsTimeout = 50;
    apply();
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, now);
    check(take1() == -2, "CTS time-out: held");
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_CTSHOLD), "CTS time-out: fCtsHold");
    rdcu_cq_modem(&cq, LINES, now);
    check(take1() == 'A', "CTS time-out: released");
    /* a time-out of 0 with no flow flag ignores the line */
    fresh(8, 8);
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, now);
    check(take1() == 'A', "CTS ignored: not held");
    /* DSR */
    fresh(8, 8);
    dcb.fOutxDsrFlow = 1;
    apply();
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_CTS | RDCU_CQ_LINE_RLSD, now);
    check(take1() == -2, "DSR flow: held");
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_DSRHOLD), "DSR flow: fDsrHold");
    rdcu_cq_modem(&cq, LINES, now);
    check(take1() == 'A', "DSR flow: released");
    fresh(8, 8);
    dcb.DsrTimeout = 10;
    apply();
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_CTS | RDCU_CQ_LINE_RLSD, now);
    check(take1() == -2, "DSR time-out: held");
    rdcu_cq_modem(&cq, LINES, now);
    check(take1() == 'A', "DSR time-out: released");
    /* RLSD: only its time-out holds it */
    fresh(8, 8);
    dcb.RlsTimeout = 10;
    apply();
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_CTS | RDCU_CQ_LINE_DSR, now);
    check(take1() == -2, "RLSD: held");
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_RLSDHOLD), "RLSD: fRlsdHold");
    rdcu_cq_modem(&cq, LINES, now);
    check(take1() == 'A', "RLSD: released");
    fresh(8, 8);
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_CTS | RDCU_CQ_LINE_DSR, now);
    check(take1() == 'A', "RLSD ignored: not held");
    /* the receive direction is not held by an output hold */
    fresh(8, 8);
    dcb.fOutxCtsFlow = 1;
    apply();
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, now);
    check(rdcu_cq_held(&cq) == 1, "apart: the output held");
    check(rdcu_cq_rx(&cq, 'R', 0) == 1, "apart: a byte still received");
    check(rec1() == 'R', "apart: the byte still read");
}

static void timeouts(void)
{
    struct rdcu_cq_comstat cs;

    /* CTS: reported once, at the time-out, and the bytes stay queued */
    fresh(8, 8);
    dcb.CtsTimeout = 10;
    apply();
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_tx(&cq, 'B');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, 1000);
    rdcu_cq_tick(&cq, 1009);
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_CTSHOLD) && cs.cbOutQue == 2,
          "CTS time-out: not yet at 9 ms");
    rdcu_cq_tick(&cq, 1010);
    check(st(&cs) == RDCU_CQ_CE_CTSTO && cs.cbOutQue == 2,
          "CTS time-out: at 10 ms, the bytes kept");
    rdcu_cq_tick(&cq, 1100);
    check(st(&cs) == 0, "CTS time-out: once for the hold");
    check(take1() == -2, "CTS time-out: still held");
    rdcu_cq_modem(&cq, LINES, 1100);
    check(take1() == 'A' && take1() == 'B', "CTS time-out: the bytes after");
    /* a new hold gives a new time-out */
    rdcu_cq_tx(&cq, 'C');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, 1200);
    rdcu_cq_tick(&cq, 1209);
    check(st(&cs) == 0, "CTS again: not yet");
    rdcu_cq_tick(&cq, 1210);
    check(st(&cs) == RDCU_CQ_CE_CTSTO, "CTS again: reported");
    /* a line back before its time-out reports nothing */
    fresh(8, 8);
    dcb.CtsTimeout = 10;
    apply();
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, 1000);
    rdcu_cq_tick(&cq, 1005);
    rdcu_cq_modem(&cq, LINES, 1006);
    rdcu_cq_tick(&cq, 2000);
    check(st(&cs) == 0, "CTS early: nothing reported");
    check(take1() == 'A', "CTS early: the byte");
    /* 0xFFFF is no time-out */
    fresh(8, 8);
    dcb.CtsTimeout = RDCU_CQ_INFINITE;
    dcb.fOutxCtsFlow = 1;
    apply();
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, 1000);
    rdcu_cq_tick(&cq, now + 1000000UL);
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_CTSHOLD) && cs.cbOutQue == 1,
          "CTS infinite: held, nothing reported");
    /* a flow flag with a 0 time-out holds and never reports */
    fresh(8, 8);
    dcb.fOutxCtsFlow = 1;
    apply();
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, 1000);
    rdcu_cq_tick(&cq, now + 1000000UL);
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_CTSHOLD), "CTS flag: held, nothing reported");
    /* DSR and RLSD */
    fresh(8, 8);
    dcb.DsrTimeout = 7;
    apply();
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_CTS | RDCU_CQ_LINE_RLSD, 1000);
    rdcu_cq_tick(&cq, 1006);
    check(st(&cs) == 0, "DSR time-out: not yet");
    rdcu_cq_tick(&cq, 1007);
    check(st(&cs) == RDCU_CQ_CE_DSRTO, "DSR time-out: reported");
    fresh(8, 8);
    dcb.RlsTimeout = 7;
    apply();
    rdcu_cq_tx(&cq, 'A');
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_CTS | RDCU_CQ_LINE_DSR, 1000);
    rdcu_cq_tick(&cq, 1006);
    check(st(&cs) == 0, "RLSD time-out: not yet");
    rdcu_cq_tick(&cq, 1007);
    check(st(&cs) == RDCU_CQ_CE_RLSDTO, "RLSD time-out: reported");
}

static void events(void)
{
    struct rdcu_cq_comstat cs;

    /* the three lines: an edge on each change, nothing while steady */
    fresh(8, 8);
    rdcu_cq_modem(&cq, LINES, now);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_CTS | RDCU_CQ_EV_DSR | RDCU_CQ_EV_RLSD |
                      RDCU_CQ_EV_RXCHAR | RDCU_CQ_EV_RXFLAG |
                      RDCU_CQ_EV_TXEMPTY | RDCU_CQ_EV_ERR |
                      RDCU_CQ_EV_BREAK);
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, now);
    check(ev(RDCU_CQ_EV_CTS) == RDCU_CQ_EV_CTS, "EV_CTS on the fall");
    check(ev(RDCU_CQ_EV_DSR) == 0 && ev(RDCU_CQ_EV_RLSD) == 0,
          "EV_CTS alone");
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, now);
    check(ev(RDCU_CQ_EV_CTS) == 0, "EV_CTS not again while steady");
    rdcu_cq_modem(&cq, LINES, now);
    check(ev(RDCU_CQ_EV_CTS) == RDCU_CQ_EV_CTS, "EV_CTS on the rise");
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_CTS | RDCU_CQ_LINE_RLSD, now);
    check(ev(RDCU_CQ_EV_DSR) == RDCU_CQ_EV_DSR, "EV_DSR on the fall");
    rdcu_cq_modem(&cq, LINES, now);
    check(ev(RDCU_CQ_EV_DSR) == RDCU_CQ_EV_DSR, "EV_DSR on the rise");
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_CTS | RDCU_CQ_LINE_DSR, now);
    check(ev(RDCU_CQ_EV_RLSD) == RDCU_CQ_EV_RLSD, "EV_RLSD on the fall");
    rdcu_cq_modem(&cq, LINES, now);
    check(ev(RDCU_CQ_EV_RLSD) == RDCU_CQ_EV_RLSD, "EV_RLSD on the rise");
    /* the mask keeps only the events asked for */
    fresh(8, 8);
    rdcu_cq_modem(&cq, LINES, now);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_DSR);
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, now);
    check(ev(RDCU_CQ_EV_CTS) == 0, "mask: EV_CTS not kept");
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_CTS);
    rdcu_cq_modem(&cq, LINES, now);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_DSR);
    check(ev(RDCU_CQ_EV_CTS) == RDCU_CQ_EV_CTS, "mask change preserves pending CTS");
    check(ev(RDCU_CQ_EV_CTS) == 0, "reading clears old CTS");
    /* cevtGet clears only the bits it is asked for */
    fresh(8, 8);
    rdcu_cq_modem(&cq, LINES, now);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_CTS | RDCU_CQ_EV_DSR);
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_RLSD, now);
    check(ev(RDCU_CQ_EV_CTS) == RDCU_CQ_EV_CTS, "cevtGet: CTS");
    check(ev(RDCU_CQ_EV_DSR) == RDCU_CQ_EV_DSR, "cevtGet: DSR still set");
    check(ev(RDCU_CQ_EV_DSR) == 0, "cevtGet: DSR cleared");
    /* EV_RXCHAR for a byte that is dropped */
    fresh(8, 8);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_RXCHAR);
    dcb.fNull = 1;
    apply();
    check(rdcu_cq_rx(&cq, 0x00, 0) == 0, "EV_RXCHAR: the null dropped");
    check(ev(RDCU_CQ_EV_RXCHAR) == RDCU_CQ_EV_RXCHAR, "EV_RXCHAR: still set");
    /* EV_RXFLAG for EvtChar, and not for a dropped byte */
    fresh(8, 8);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_RXFLAG);
    dcb.EvtChar = 'E';
    apply();
    check(rdcu_cq_rx(&cq, 'E', 0) == 1, "EV_RXFLAG: E queued");
    check(ev(RDCU_CQ_EV_RXFLAG) == RDCU_CQ_EV_RXFLAG, "EV_RXFLAG: set");
    rdcu_cq_rx(&cq, 'F', 0);
    check(ev(RDCU_CQ_EV_RXFLAG) == 0, "EV_RXFLAG: not for F");
    fresh(8, 8);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_RXFLAG);
    dcb.fNull = 1;
    apply();
    rdcu_cq_rx(&cq, 0x00, 0);
    check(ev(RDCU_CQ_EV_RXFLAG) == 0, "EV_RXFLAG: not for a dropped 00");
    /* EV_TXEMPTY when the last queued byte goes */
    fresh(8, 8);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_TXEMPTY);
    rdcu_cq_tx(&cq, 'A');
    check(ev(RDCU_CQ_EV_TXEMPTY) == 0, "EV_TXEMPTY: not with a byte queued");
    take1();
    check(ev(RDCU_CQ_EV_TXEMPTY) == RDCU_CQ_EV_TXEMPTY, "EV_TXEMPTY: at empty");
    /* EV_ERR */
    fresh(8, 8);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_ERR);
    rdcu_cq_rx(&cq, 'A', RDCU_CQ_CE_FRAME);
    check(ev(RDCU_CQ_EV_ERR) == RDCU_CQ_EV_ERR, "EV_ERR: a framing error");
    /* the line's state is not its edge */
    fresh(8, 8);
    dcb.fOutxCtsFlow = 1;
    apply();
    rdcu_cq_modem(&cq, LINES, now);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_CTS);
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, now);
    check(ev(RDCU_CQ_EV_CTS) == RDCU_CQ_EV_CTS, "apart: the edge");
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_CTSHOLD), "apart: the state");
    check(ev(RDCU_CQ_EV_CTS) == 0, "apart: the edge cleared, the state kept");
    rdcu_cq_modem(&cq, LINES, now);
    check(st(&cs) == 0 && !CSTAT(cs, RDCU_CQ_CSTF_CTSHOLD), "apart: the state gone");
}

static void notify(void)
{
    unsigned i;

    /* the receive trigger, once until the count falls below it */
    fresh(8, 8);
    check(rdcu_cq_enable(&cq, 1, 3, 2) == 1, "enable: answered");
    check(rdcu_cq_notify(&cq) == 0, "enable: nothing due");
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "receive: at the trigger");
    check(rdcu_cq_notify(&cq) == 0, "receive: once");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == 0, "receive: not again above the trigger");
    rec1();
    check(rdcu_cq_notify(&cq) == 0, "receive: at the trigger not re-armed");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == 0, "receive: still not re-armed");
    rec1();
    rec1();
    check(rdcu_cq_notify(&cq) == 0, "receive: below the trigger re-arms only");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "receive: again");
    /* a flush of the receive queue re-arms the receive trigger */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 1, 2);
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "flush re-arm: the first");
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_notify(&cq) == 0, "flush re-arm: nothing due by the flush");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "flush re-arm: again");
    /* a CN_RECEIVE due but not yet taken when the queue is flushed is no
       longer due, and the next byte still gives one */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 1, 2);
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_notify(&cq) == 0, "flush pending: the flushed byte's cause gone");
    check(rec1() == -2, "flush pending: the queue empty");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "flush pending: the next byte's");
    /* the same where the byte is read before the cause is taken */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 1, 2);
    rdcu_cq_rx(&cq, 'a', 0);
    check(rec1() == 'a', "read pending: the byte read");
    check(rdcu_cq_notify(&cq) == 0, "read pending: the read byte's cause gone");
    check(rec1() == -2, "read pending: the queue empty");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "read pending: the next byte's");
    /* new queues take the triggers to their size, and drop a receive cause
       due for the old queue */
    fresh(32, 32);
    rdcu_cq_enable(&cq, 1, 20, 20);
    for (i = 0; i < 20; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_setque(&cq, (rdcu_cq_ptr)rxb, 12, (rdcu_cq_ptr)txb, 12);
    check(rdcu_cq_notify(&cq) == 0, "new queues: the old cause gone");
    check(cq.recv_trig == 2 && cq.send_trig == 2, "new queues: the triggers taken to size less ten");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == 0, "new queues: below the trigger nothing");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "new queues: at the trigger");
    /* other causes due are kept over the flush */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 1, 2);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_RXCHAR);
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_flush(&cq, 1);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_EVENT, "flush pending: CN_EVENT kept");
    /* bytes that have rested */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 4, 2);
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_tick(&cq, now);
    check(rdcu_cq_notify(&cq) == 0, "rested: the first tick only marks rest");
    rdcu_cq_tick(&cq, now);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "rested: the second");
    rdcu_cq_tick(&cq, now);
    check(rdcu_cq_notify(&cq) == 0, "rested: once");
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_tick(&cq, now);
    check(rdcu_cq_notify(&cq) == 0, "rested: a new byte rests again");
    rdcu_cq_tick(&cq, now);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "rested: again");
    /* nothing to rest */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 4, 2);
    rdcu_cq_tick(&cq, now);
    rdcu_cq_tick(&cq, now);
    check(rdcu_cq_notify(&cq) == 0, "rested: an empty queue gives none");
    /* the transmit trigger, once until filled above it again */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 4, 2);
    rdcu_cq_tx(&cq, 'a');
    rdcu_cq_tx(&cq, 'b');
    rdcu_cq_tx(&cq, 'c');
    check(rdcu_cq_notify(&cq) == 0, "transmit: nothing at the enable");
    take1();
    check(rdcu_cq_notify(&cq) == 0, "transmit: not while at the trigger");
    take1();
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_TRANSMIT, "transmit: below it");
    check(rdcu_cq_notify(&cq) == 0, "transmit: once");
    take1();
    check(rdcu_cq_notify(&cq) == 0, "transmit: not again at empty");
    /* a fill to exactly the trigger is not above it */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 4, 2);
    rdcu_cq_tx(&cq, 'a');
    rdcu_cq_tx(&cq, 'b');
    take1();
    check(rdcu_cq_notify(&cq) == 0, "transmit: a fill to the trigger");
    /* a fill above it, then below, gives the notice */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 4, 2);
    rdcu_cq_tx(&cq, 'a');
    rdcu_cq_tx(&cq, 'b');
    rdcu_cq_tx(&cq, 'c');
    take1();
    take1();
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_TRANSMIT, "transmit: again");
    /* a new event, once until the event word changes again */
    fresh(8, 8);
    rdcu_cq_modem(&cq, LINES, now);
    rdcu_cq_enable(&cq, 1, 4, 2);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_CTS);
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, now);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_EVENT, "event: a new edge");
    check(rdcu_cq_notify(&cq) == 0, "event: once");
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, now);
    check(rdcu_cq_notify(&cq) == 0, "event: no new edge");
    ev(RDCU_CQ_EV_CTS);
    rdcu_cq_modem(&cq, LINES, now);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_EVENT, "event: after a clear");
    /* disabled, then enabled again */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 3, 2);
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "disable: the first");
    check(rdcu_cq_enable(&cq, 0, 0, 0) == 1, "disable: answered");
    check(rdcu_cq_notify(&cq) == 0, "disable: nothing");
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_tx(&cq, 'a');
    check(rdcu_cq_notify(&cq) == 0, "disable: still nothing");
    rdcu_cq_enable(&cq, 1, 3, 2);
    check(rdcu_cq_notify(&cq) == 0, "enable again: nothing yet");
    rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "enable again: receive");
    /* a trigger past the queue is taken to the queue less ten */
    fresh(16, 16);
    rdcu_cq_enable(&cq, 1, 20, 20);
    for (i = 0; i < 5; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == 0, "clamp: five of six");
    rdcu_cq_rx(&cq, 'a', 0);
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "clamp: six");
    fresh(16, 16);
    rdcu_cq_enable(&cq, 1, 20, 20);
    for (i = 0; i < 7; i++)
        rdcu_cq_tx(&cq, 'a');
    take1();
    check(rdcu_cq_notify(&cq) == 0, "clamp: not yet below six");
    take1();
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_TRANSMIT, "clamp: below six");
    /* a transmit cause due when the trigger is armed again is no longer
       due: the next fall below the trigger gives the notice */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 4, 2);
    rdcu_cq_tx(&cq, 'a');
    rdcu_cq_tx(&cq, 'b');
    rdcu_cq_tx(&cq, 'c');
    take1();
    take1();
    rdcu_cq_tx(&cq, 'd');
    rdcu_cq_tx(&cq, 'e');
    take1();
    check(rdcu_cq_notify(&cq) == 0, "transmit stale: dropped when armed again");
    take1();
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_TRANSMIT, "transmit stale: below it again");
    take1();
    check(rdcu_cq_notify(&cq) == 0, "transmit stale: once");
    /* queues of ten bytes or less take a trigger past them to 0: the
       receive cause at every first byte after the queue was emptied, the
       transmit cause when the queue empties */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 12, 12);
    for (i = 0; i < 2; i++) {
        rdcu_cq_rx(&cq, 'a', 0);
        check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "trigger 0: the receive cause");
        rdcu_cq_rx(&cq, 'a', 0);
        check(rdcu_cq_notify(&cq) == 0, "trigger 0: once until emptied");
        rec1();
        rec1();
        check(rdcu_cq_notify(&cq) == 0, "trigger 0: nothing at the read");
        rdcu_cq_tx(&cq, 'a');
        rdcu_cq_tx(&cq, 'b');
        take1();
        check(rdcu_cq_notify(&cq) == 0, "trigger 0: no transmit cause before empty");
        take1();
        check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_TRANSMIT, "trigger 0: the transmit cause at empty");
    }
    /* a transmit trigger of 0 with one byte at a time: each emptying is
       due, on a queue of 8 bytes and on a queue of one */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 12, 12);
    for (i = 0; i < 3; i++) {
        rdcu_cq_tx(&cq, 'a');
        check(rdcu_cq_notify(&cq) == 0, "trigger 0, one byte: nothing queued is due");
        check(take1() == 'a', "trigger 0, one byte: sent");
        check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_TRANSMIT, "trigger 0, one byte: the emptying");
    }
    fresh(8, 1);
    rdcu_cq_enable(&cq, 1, 0xFFFF, 0);
    for (i = 0; i < 3; i++) {
        rdcu_cq_tx(&cq, 'a');
        check(take1() == 'a', "trigger 0, queue of one: sent");
        check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_TRANSMIT, "trigger 0, queue of one: the emptying");
    }
    fresh(8, 8);
    rdcu_cq_tx(&cq, 'a');
    rdcu_cq_enable(&cq, 1, 0xFFFF, 0);
    check(rdcu_cq_notify(&cq) == 0, "trigger 0, queued before: nothing at the enable");
    check(take1() == 'a', "trigger 0, queued before: sent");
    check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_TRANSMIT, "trigger 0, queued before: the emptying");
    /* the same after new queues shrink a receive trigger of 12 to 0 */
    fresh(16, 16);
    rdcu_cq_enable(&cq, 1, 12, 12);
    rdcu_cq_setque(&cq, (rdcu_cq_ptr)rxb, 8, (rdcu_cq_ptr)txb, 8);
    for (i = 0; i < 2; i++) {
        rdcu_cq_rx(&cq, 'a', 0);
        check(rdcu_cq_notify(&cq) == RDCU_CQ_CN_RECEIVE, "shrunk to 0: the receive cause");
        rec1();
    }
    /* 0xFFFF turns a cause off */
    fresh(8, 8);
    rdcu_cq_enable(&cq, 1, 0xFFFF, 0xFFFF);
    for (i = 0; i < 5; i++)
        rdcu_cq_rx(&cq, 'a', 0);
    rdcu_cq_tick(&cq, now);
    rdcu_cq_tick(&cq, now);
    check(rdcu_cq_notify(&cq) == 0, "0xFFFF: no receive notice");
    for (i = 0; i < 5; i++)
        rdcu_cq_tx(&cq, 'a');
    take1();
    check(rdcu_cq_notify(&cq) == 0, "0xFFFF: no transmit notice");
}

static void dcb_bounds(void)
{
    struct rdcu_cq_comstat cs;

    fresh(8, 8);
    dcb.ByteSize = 5;
    check(apply() == 0, "DCB: 5 bits");
    dcb.ByteSize = 8;
    check(apply() == 0, "DCB: 8 bits");
    dcb.ByteSize = 4;
    check(apply() == RDCU_CQ_IE_BYTESIZE, "DCB: 4 bits refused");
    dcb.ByteSize = 9;
    check(apply() == RDCU_CQ_IE_BYTESIZE, "DCB: 9 bits refused");
    dcb.ByteSize = 8;
    dcb.Parity = 0;
    check(apply() == 0, "DCB: parity none");
    dcb.Parity = 4;
    check(apply() == 0, "DCB: parity space");
    dcb.Parity = 5;
    check(apply() == RDCU_CQ_IE_DEFAULT, "DCB: parity 5 refused");
    dcb.Parity = 0;
    dcb.StopBits = 0;
    check(apply() == 0, "DCB: one stop bit");
    dcb.StopBits = 2;
    check(apply() == 0, "DCB: two stop bits");
    dcb.StopBits = 3;
    check(apply() == RDCU_CQ_IE_DEFAULT, "DCB: three stop bits refused");
    dcb.StopBits = 1;
    check(apply() == RDCU_CQ_IE_DEFAULT, "DCB: 1.5 stop bits with 8 bits");
    dcb.ByteSize = 5;
    check(apply() == 0, "DCB: 1.5 stop bits with 5 bits");
    dcb.ByteSize = 8;
    dcb.StopBits = 0;
    dcb.BaudRate = 3;
    check(apply() == 0, "DCB: 3 baud");
    dcb.BaudRate = 2;
    check(apply() == RDCU_CQ_IE_BAUDRATE, "DCB: 2 baud refused");
    dcb.BaudRate = 0xFF0F;
    check(apply() == 0, "DCB: 0xFEFF baud");
    dcb.BaudRate = 0xFF10;
    check(apply() == 0, "DCB: CBR_110");
    dcb.BaudRate = 0xFF18;
    check(apply() == 0, "DCB: CBR_19200");
    dcb.BaudRate = 0xFF1B;
    check(apply() == 0, "DCB: CBR_38400");
    dcb.BaudRate = 0xFF1F;
    check(apply() == 0, "DCB: CBR_56000");
    dcb.BaudRate = 0xFF19;
    check(apply() == RDCU_CQ_IE_BAUDRATE, "DCB: a reserved index refused");
    dcb.BaudRate = 0xFF1A;
    check(apply() == RDCU_CQ_IE_BAUDRATE, "DCB: another reserved index");
    dcb.BaudRate = 0xFF20;
    check(apply() == RDCU_CQ_IE_BAUDRATE, "DCB: past CBR_56000 refused");
    /* the baud rate is checked before the byte size, as SetCom is called */
    dcb.BaudRate = 2;
    dcb.ByteSize = 4;
    check(apply() == RDCU_CQ_IE_BAUDRATE, "DCB: the baud rate first");
    dcb.BaudRate = 9600;
    dcb.ByteSize = 8;
    /* a refused DCB changes nothing */
    fresh(8, 8);
    rdcu_cq_rx(&cq, 0xFF, 0);
    dcb.ByteSize = 4;
    check(apply() == RDCU_CQ_IE_BYTESIZE, "DCB refused: the answer");
    check(rec1() == 0xFF, "DCB refused: the 8-bit DCB still in force");
    dcb.ByteSize = 8;
    /* a new DCB keeps what is queued */
    fresh(8, 8);
    rdcu_cq_rx(&cq, 'A', 0);
    dcb.ByteSize = 5;
    check(apply() == 0, "DCB kept: applied");
    check(rec1() == 'A', "DCB kept: the queued byte");
    /* parity none clears fParity; with parity the flag stands */
    fresh(8, 8);
    dcb.Parity = 0;
    dcb.fParity = 1;
    apply();
    rdcu_cq_rx(&cq, 'A', RDCU_CQ_CE_RXPARITY);
    rec1();
    check(st(&cs) == 0, "DCB: parity none clears fParity");
    fresh(8, 8);
    dcb.Parity = 2;
    dcb.fParity = 1;
    apply();
    rdcu_cq_rx(&cq, 'A', RDCU_CQ_CE_RXPARITY);
    rec1();
    check(st(&cs) == RDCU_CQ_CE_RXPARITY, "DCB: parity keeps fParity");
}

static void win30_baud(void)
{
    fresh(8, 8);
    dcb.BaudRate = 2;
    check(rdcu_cq_setdcb(&cq, &dcb, now, 1) == 0 && cq.dcb.BaudRate == 2,
          "3.0 UART queue retains the minimum baud");
    dcb.BaudRate = 1;
    check(rdcu_cq_setdcb(&cq, &dcb, now, 1) == RDCU_CQ_IE_BAUDRATE &&
          cq.dcb.BaudRate == 2, "3.0 UART queue rejects baud below 2");
    dcb.BaudRate = 19200;
    check(rdcu_cq_setdcb(&cq, &dcb, now, 1) == 0 && cq.dcb.BaudRate == 19200,
          "3.0 UART queue retains the maximum baud");
    dcb.BaudRate = 19201;
    check(rdcu_cq_setdcb(&cq, &dcb, now, 1) == RDCU_CQ_IE_BAUDRATE &&
          cq.dcb.BaudRate == 19200, "3.0 UART queue rejects baud above 19200");
    dcb.BaudRate = 0xFF18;
    check(rdcu_cq_setdcb(&cq, &dcb, now, 1) == RDCU_CQ_IE_BAUDRATE &&
          cq.dcb.BaudRate == 19200, "3.0 UART queue rejects even the 19200 index");
}

static void no_wait(void)
{
    struct rdcu_cq_comstat cs;

    /* a hold that never ends and a byte queued: every call returns */
    fresh(8, 8);
    dcb.CtsTimeout = RDCU_CQ_INFINITE;
    dcb.fOutxCtsFlow = 1;
    apply();
    rdcu_cq_modem(&cq, RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD, now);
    check(rdcu_cq_tx(&cq, 'A') == 0, "no wait: tx returns");
    check(take1() == -2, "no wait: take returns no byte");
    rdcu_cq_tick(&cq, now + 0x7FFFFFFFUL);
    check(st(&cs) == 0 && CSTAT(cs, RDCU_CQ_CSTF_CTSHOLD) && cs.cbOutQue == 1,
          "no wait: held after a long tick");
    check(rdcu_cq_ctx(&cq, 'Z') == 0, "no wait: ctx returns");
    check(take1() == -2, "no wait: the immediate byte is held too");
    rdcu_cq_modem(&cq, LINES, now);
    check(take1() == 'Z', "no wait: the immediate byte after the line");
    check(take1() == 'A', "no wait: the queued byte after the line");
}

static void tx_word_index(void)
{
    static char buffer[65534u];
    unsigned short start = 65530u, count = 9;
    unsigned expected = ((unsigned long)start + count) % sizeof(buffer);

    fresh(8, 8);
    rdcu_cq_setque(&cq, cq.rx, cq.rxsize, buffer, sizeof(buffer));
    cq.txget = cq.txput = start;
    while (cq.txcount < count)
        rdcu_cq_tx(&cq, 'T');
    rdcu_cq_tx_commit(&cq, count);
    check(cq.txget == expected && cq.txput == expected && !cq.txcount,
          "TX index crosses the 16-bit word boundary");
}

int main(void)
{
    comstat_layout();
    dcb_layout();
    queues();
    tx_word_index();
    filters();
    close_rx();
    line_errors();
    rx_flow();
    dcb_flow();
    tx_flow();
    holds();
    timeouts();
    events();
    notify();
    dcb_bounds();
    win30_baud();
    no_wait();
    printf("comqmodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
