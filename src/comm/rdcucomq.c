/* rdcucomq.c - the queues, flow control, events and WM_COMMNOTIFY causes of
   the Windows 3.x communications driver (design record 0016, section 5.4).

   Written new in rdc-usb-dos. rdcucomq.h says what the driver gives this
   file and what it takes back, and names the Windows 3.1 DDK files each rule
   was read from. No Windows header is included and no C runtime function is
   called, so that the file builds into the 16-bit driver with no library and
   whole into the host test. */
#include "rdcucomq.h"

/* The flow character waiting for rdcu_cq_flow. */
#define RDCU_CQ_FLOW_XON        1
#define RDCU_CQ_FLOW_XOFF       2

/* The receive-flow lines rdcu_cq_flow has dropped and must raise again. */
#define RDCU_CQ_DROP_DTR        1
#define RDCU_CQ_DROP_RTS        2

/* A trigger of 0xFFFF: no notification of that cause ($ENANOTIFY's -1). */
#define RDCU_CQ_TRIG_NONE       0xFFFF

/* A new event, kept only where the application asked for it; CN_EVENT is due
   when the word changes (IBMINT.ASM IntLoop 571-581, IBMCOM.ASM $EVT). */
void rdcu_cq_event(struct rdcu_cq *cq, unsigned bits)
{
    unsigned was = cq->evt;

    cq->evt = (cq->evt | bits) & cq->evtmask;
    if (cq->notify_on && (cq->evt & ~was)) {
        cq->event_due |= cq->evt & ~was;
        cq->due |= RDCU_CQ_CN_EVENT;
    }
}

/* Whether a low line holds the output: the DCB's time-out to watch for it
   (MSRWait, SetCom200), or the flow flag the interrupt path watches
   (OutHHSLines in SetCom and ModemStatus). The time-out of 0 ignores the
   line for timing; the flag alone then holds it, as the interrupt path
   holds it. */
static int line_hold(struct rdcu_cq *cq, unsigned i)
{
    if (i == 0)
        return cq->dcb.CtsTimeout != 0 || cq->dcb.fOutxCtsFlow;
    if (i == 1)
        return cq->dcb.DsrTimeout != 0 || cq->dcb.fOutxDsrFlow;
    return cq->dcb.RlsTimeout != 0;
}

static unsigned hold_mask(struct rdcu_cq *cq)
{
    unsigned m = 0;
    unsigned i;

    for (i = 0; i < 3; i++)
        if (!(cq->low & (1u << i)) && line_hold(cq, i))
            m |= 1u << i;
    return m;
}

/* The output is held: a break, an XOFF received, or a line (XmitEmpty's
   CannotXmit and MSRWait). */
int rdcu_cq_held(struct rdcu_cq *cq)
{
    if (cq->brk || cq->xoff_held)
        return 1;
    return hold_mask(cq) != 0;
}

/* A hold that has lasted its time-out is reported once; the bytes stay
   queued and the hold stays until the line is high again. 0xFFFF is no
   time-out. */
static void hold_tick(struct rdcu_cq *cq, unsigned long now)
{
    if ((cq->hold & RDCU_CQ_LINE_CTS) &&
        cq->dcb.CtsTimeout != 0 &&
        cq->dcb.CtsTimeout != RDCU_CQ_INFINITE &&
        !(cq->timed & RDCU_CQ_LINE_CTS) &&
        now - cq->since[0] >= cq->dcb.CtsTimeout) {
        cq->err |= RDCU_CQ_CE_CTSTO;
        cq->timed |= RDCU_CQ_LINE_CTS;
    }
    if ((cq->hold & RDCU_CQ_LINE_DSR) &&
        cq->dcb.DsrTimeout != 0 &&
        cq->dcb.DsrTimeout != RDCU_CQ_INFINITE &&
        !(cq->timed & RDCU_CQ_LINE_DSR) &&
        now - cq->since[1] >= cq->dcb.DsrTimeout) {
        cq->err |= RDCU_CQ_CE_DSRTO;
        cq->timed |= RDCU_CQ_LINE_DSR;
    }
    if ((cq->hold & RDCU_CQ_LINE_RLSD) &&
        cq->dcb.RlsTimeout != 0 &&
        cq->dcb.RlsTimeout != RDCU_CQ_INFINITE &&
        !(cq->timed & RDCU_CQ_LINE_RLSD) &&
        now - cq->since[2] >= cq->dcb.RlsTimeout) {
        cq->err |= RDCU_CQ_CE_RLSDTO;
        cq->timed |= RDCU_CQ_LINE_RLSD;
    }
}

/* An XOFF to send: its character, and the XON that will answer it, are taken
   from the DCB now, so that a later DCB change cannot alter what the far end
   was told or what releases it. An XON still waiting to be sent means the far
   end is still stopped by the XOFF before it: that XON is withdrawn and owed
   again, and no second XOFF is sent. */
static void send_xoff(struct rdcu_cq *cq)
{
    if (cq->flow == RDCU_CQ_FLOW_XON) {
        cq->flow = 0;
        cq->xon_owed = cq->flowc;
        cq->xoff_char = 1;
        return;
    }
    cq->flow = RDCU_CQ_FLOW_XOFF;
    cq->xoff_byte = cq->flowc = (unsigned char)cq->dcb.XoffChar;
    cq->xon_owed = (unsigned char)cq->dcb.XonChar;
    cq->xoff_char = 1;
}

/* The receive queue reaches the XOFF point: drop the lines and send XOFF,
   once; each line dropped is raised again at XonLim (DataAvail110). */
static void rdcu_cq_rx_throttle(struct rdcu_cq *cq)
{
    int did = 0;

    if (cq->dcb.fDtrflow && !cq->dcb.fDtrDisable) {
        cq->dtr = 0;
        cq->drop |= RDCU_CQ_DROP_DTR;
        did = 1;
    }
    if (cq->dcb.fRtsflow && !cq->dcb.fRtsDisable) {
        cq->rts = 0;
        cq->drop |= RDCU_CQ_DROP_RTS;
        did = 1;
    }
    if (cq->dcb.fInX) {
        send_xoff(cq);
        did = 1;
    }
    if (did)
        cq->xoff_sent = 1;
}

/* The receive queue fell to XonLim: raise the lines and send XON, once
   (RecCom34). Nothing is done unless an XOFF, or a line, was sent. The XON
   is owed for the XOFF that was sent, whatever the DCB says now (RecCom47
   looks at XOffSent, not at fInX), and it is the XON character of the DCB
   that sent the XOFF. */
static void rdcu_cq_rx_release(struct rdcu_cq *cq)
{
    if (!cq->xoff_sent)
        return;
    if (cq->drop & RDCU_CQ_DROP_DTR) {
        cq->dtr = cq->dcb.fDtrDisable ? 0 : 1;
        cq->drop &= (unsigned char)~RDCU_CQ_DROP_DTR;
    }
    if (cq->drop & RDCU_CQ_DROP_RTS) {
        cq->rts = cq->dcb.fRtsDisable ? 0 : 1;
        cq->drop &= (unsigned char)~RDCU_CQ_DROP_RTS;
    }
    if (cq->flow == RDCU_CQ_FLOW_XOFF) {
        /* the XOFF was never sent: it is withdrawn, and no XON is owed */
        cq->flow = 0;
    } else if (cq->xoff_char) {
        cq->flow = RDCU_CQ_FLOW_XON;
        cq->flowc = cq->xon_owed;
    }
    cq->xoff_char = 0;
    cq->xoff_sent = 0;
}

void rdcu_cq_rx_drain(struct rdcu_cq *cq,
                      struct rdcu_cq_rx_flow *saved)
{
    saved->dtr = cq->dtr;
    saved->rts = cq->rts;
    saved->drop = cq->drop;
    saved->xoff_sent = cq->xoff_sent;
    saved->xoff_char = cq->xoff_char;
    rdcu_cq_rx_release(cq);
}

void rdcu_cq_rx_restore(struct rdcu_cq *cq,
                        const struct rdcu_cq_rx_flow *saved)
{
    cq->dtr = saved->dtr;
    cq->rts = saved->rts;
    cq->drop = saved->drop;
    cq->xoff_sent = saved->xoff_sent;
    cq->xoff_char = saved->xoff_char;
    if (saved->xoff_char) {
        /* The drain leaves the original pair intact. An unsent XON can
           be withdrawn. If it was sent, or the original XOFF was still
           waiting to be sent at close, put that XOFF back in the queue. */
        if (cq->flow == RDCU_CQ_FLOW_XON) {
            cq->flow = 0;
        } else {
            cq->flow = RDCU_CQ_FLOW_XOFF;
            cq->flowc = cq->xoff_byte;
        }
    }
}

static void rx_xon_check(struct rdcu_cq *cq)
{
    if (!cq->external_flow && cq->rxcount <= cq->dcb.XonLim)
        rdcu_cq_rx_release(cq);
}

/* The receive trigger: due at the trigger, and armed again only once the
   count has fallen below it (DataAvail120 and 130, RecCom70). */
static void rx_notify(struct rdcu_cq *cq)
{
    if (!cq->notify_on || cq->recv_trig == RDCU_CQ_TRIG_NONE)
        return;
    if (cq->rxcount < cq->recv_trig) {
        cq->sent &= (unsigned char)~RDCU_CQ_CN_RECEIVE;
        return;
    }
    if (!(cq->sent & RDCU_CQ_CN_RECEIVE))
        cq->due |= RDCU_CQ_CN_RECEIVE;
}

/* The application has taken bytes (a read, a flush, new queues): below the
   receive trigger the receive cause is armed again, and one still due for
   bytes now gone is no longer due (given later, it would spend the armed
   trigger on an empty queue). An empty queue always arms it: a trigger of 0,
   where the queue is ten bytes or less, has no count below it. */
static void rx_rearm(struct rdcu_cq *cq)
{
    if (cq->notify_on &&
        (cq->rxcount < cq->recv_trig || cq->rxcount == 0)) {
        cq->sent &= (unsigned char)~RDCU_CQ_CN_RECEIVE;
        cq->due &= (unsigned char)~RDCU_CQ_CN_RECEIVE;
        cq->posting &= (unsigned char)~RDCU_CQ_CN_RECEIVE;
    }
}

/* The transmit trigger: due once the count is below it, and armed again only
   after a byte sent while the count was still above it (XmitEmpty60 to 70);
   a cause still due when it is armed again is no longer due. A trigger of 0
   has no count below it: the queue's emptying is due. 0xFFFF is none. */
void rdcu_cq_tx_level(struct rdcu_cq *cq, unsigned long count)
{
    if (!cq->notify_on || cq->send_trig == RDCU_CQ_TRIG_NONE)
        return;
    if (count >= cq->send_trig && count != 0) {
        cq->sent &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;
        cq->due &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;
        cq->posting &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;
        return;
    }
    if (!(cq->sent & RDCU_CQ_CN_TRANSMIT))
        cq->due |= RDCU_CQ_CN_TRANSMIT;
}

void rdcu_cq_init(struct rdcu_cq *cq)
{
    unsigned char *p = (unsigned char *)cq;
    unsigned i;

    for (i = 0; i < (unsigned)sizeof(*cq); i++)
        p[i] = 0;
}

/* The XOFF point from the DCB's XoffLim and the receive queue's size. A
   watermark at or past the queue asks the far end to stop at the first byte;
   Windows' 16-bit subtraction would wrap and never ask. */
static void set_xoff_point(struct rdcu_cq *cq)
{
    cq->xoff_point = (cq->dcb.XoffLim >= cq->rxsize)
                   ? 0 : cq->rxsize - cq->dcb.XoffLim;
}

/* A notification trigger at or past its queue is taken to the queue less ten
   ($ENANOTIFY); 0xFFFF stays none. */
static unsigned trig_clamp(unsigned trig, unsigned size)
{
    if (trig != RDCU_CQ_TRIG_NONE && trig >= size)
        trig = size > 10 ? size - 10 : 0;
    return trig;
}

int rdcu_cq_setque(struct rdcu_cq *cq, rdcu_cq_ptr rx, unsigned rxsize,
                   rdcu_cq_ptr tx, unsigned txsize)
{
    cq->due &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;
    cq->posting &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;
    cq->sent |= RDCU_CQ_CN_TRANSMIT;
    cq->rx = rx;
    cq->rxsize = rxsize;
    cq->rxget = 0;
    cq->rxput = 0;
    cq->rxcount = 0;
    cq->tx = tx;
    cq->txsize = txsize;
    cq->txget = 0;
    cq->txput = 0;
    cq->txcount = 0;
    /* new queues on an open port: the XOFF point and the triggers follow
       the new sizes, and nothing due is left from the old queues */
    set_xoff_point(cq);
    if (cq->notify_on) {
        cq->recv_trig = trig_clamp(cq->recv_trig, rxsize);
        cq->send_trig = trig_clamp(cq->send_trig, txsize);
    }
    rx_rearm(cq);
    cq->idle = 0;
    cq->eof = 0;
    /* an emptied receive queue owes the far end its XON and its lines */
    rx_xon_check(cq);
    return 0;
}

int rdcu_cq_dcbcheck(const struct rdcu_cq_dcb *dcb, int win30_uart)
{
    unsigned br = dcb->BaudRate;

    /* Windows 3.0 DDK COMM/IBMCOM.ASM, SetCom300. */
    if (win30_uart) {
        if (br < 2 || br > 19200)
            return RDCU_CQ_IE_BAUDRATE;
    } else if (br < 0xFF10) {
        if (br <= 2)
            return RDCU_CQ_IE_BAUDRATE;
    } else if (br <= 0xFF1F) {
        switch (br) {
        case 0xFF10:
        case 0xFF11:
        case 0xFF12:
        case 0xFF13:
        case 0xFF14:
        case 0xFF15:
        case 0xFF16:
        case 0xFF17:
        case 0xFF18:
        case 0xFF1B:
        case 0xFF1F:
            break;
        default:
            return RDCU_CQ_IE_BAUDRATE;
        }
    } else {
        return RDCU_CQ_IE_BAUDRATE;
    }
    if (dcb->Parity > 4)
        return RDCU_CQ_IE_DEFAULT;
    if (dcb->ByteSize > 8 || dcb->ByteSize < 5)
        return RDCU_CQ_IE_BYTESIZE;
    if (dcb->StopBits > 2)
        return RDCU_CQ_IE_DEFAULT;
    if (dcb->StopBits == 1 && dcb->ByteSize != 5)
        return RDCU_CQ_IE_DEFAULT;
    return 0;
}

int rdcu_cq_setdcb(struct rdcu_cq *cq, const struct rdcu_cq_dcb *dcb,
                   unsigned long now, int win30_uart)
{
    unsigned i;
    int e;

    e = rdcu_cq_dcbcheck(dcb, win30_uart);
    if (e != 0)
        return e;
    cq->dcb = *dcb;
    /* an XOFF received holds the output only under fOutX: a DCB without it
       takes no XON either, so the hold it left is released now (the
       application's SETXOFF stays) */
    if (!cq->external_flow && !cq->dcb.fOutX)
        cq->xoff_held &= (unsigned char)~RDCU_CQ_HELD_RX;
    /* the EofChar seen ends the input only in text mode: a DCB with fBinary
       takes every byte, so the end it left is forgotten */
    if (cq->dcb.fBinary)
        cq->eof = 0;
    if (cq->dcb.Parity == 0)
        cq->dcb.fParity = 0;
    cq->rxm = (1u << cq->dcb.ByteSize) - 1;
    set_xoff_point(cq);
    for (i = 0; i < 3; i++) {
        if (!(cq->low & (1u << i)) && line_hold(cq, i)) {
            if (!(cq->hold & (1u << i)))
                cq->since[i] = now;
            cq->hold |= (unsigned char)(1u << i);
        } else {
            cq->hold &= (unsigned char)~(1u << i);
            cq->since[i] = 0;
            cq->timed &= (unsigned char)~(1u << i);
        }
    }
    /* The receive flow is brought into line with the new DCB while the far
       end has been asked to stop. A line under flow control is lowered and
       recorded in drop so the release can raise it again at XonLim.
       A line no longer under flow control takes its DCB state now and
       is no longer owed. A newly enabled fInX
       sends its XOFF now. An XOFF already sent stays owed its XON, which
       the release sends at XonLim even when fInX is now clear. */
    cq->dtr = cq->dcb.fDtrDisable ? 0 : 1;
    cq->rts = cq->dcb.fRtsDisable ? 0 : 1;
    if (cq->external_flow)
        return 0;
    if (cq->xoff_sent) {
        if (cq->dcb.fDtrflow && !cq->dcb.fDtrDisable) {
            cq->dtr = 0;
            cq->drop |= RDCU_CQ_DROP_DTR;
        } else {
            cq->drop &= (unsigned char)~RDCU_CQ_DROP_DTR;
        }
        if (cq->dcb.fRtsflow && !cq->dcb.fRtsDisable) {
            cq->rts = 0;
            cq->drop |= RDCU_CQ_DROP_RTS;
        } else {
            cq->drop &= (unsigned char)~RDCU_CQ_DROP_RTS;
        }
        if (cq->dcb.fInX && !cq->xoff_char)
            send_xoff(cq);
        if (cq->drop == 0 && !cq->xoff_char)
            cq->xoff_sent = 0;
        else
            rx_xon_check(cq);
    } else if (cq->rxcount != 0 && cq->rxcount >= cq->xoff_point) {
        /* the queue is already at the XOFF point (a flow newly enabled, or
           the watermark moved): ask now, as a full queue takes no byte that
           would ask later */
        rdcu_cq_rx_throttle(cq);
    }
    return 0;
}

void rdcu_cq_rx_status(struct rdcu_cq *cq, unsigned err)
{
    unsigned line = err & (RDCU_CQ_CE_OVERRUN | RDCU_CQ_CE_RXPARITY |
                           RDCU_CQ_CE_FRAME | RDCU_CQ_CE_BREAK);

    if (line != 0) {
        rdcu_cq_event(cq, RDCU_CQ_EV_ERR);
        if (line & RDCU_CQ_CE_BREAK)
            rdcu_cq_event(cq, RDCU_CQ_EV_BREAK);
    }
    if (!cq->external_flow && !cq->dcb.fParity)
        line &= ~RDCU_CQ_CE_RXPARITY;
    cq->err |= line;
}

static int rx_byte(struct rdcu_cq *cq, unsigned char b, unsigned err)
{
    rdcu_cq_event(cq, RDCU_CQ_EV_RXCHAR);
    if (!cq->external_flow)
        rdcu_cq_rx_status(cq, err);
    cq->idle = 0;
    if ((err & RDCU_CQ_CE_RXPARITY) && cq->dcb.fPeChar) {
        b = (unsigned char)cq->dcb.PeChar;
        if (cq->external_flow && b == 0 && cq->dcb.fNull)
            return 0;
    } else {
        b = (unsigned char)(b & cq->rxm);
        if (b == 0 && cq->dcb.fNull)
            return 0;
        if (!cq->discard_rx && !cq->dcb.fBinary &&
            b == (unsigned char)cq->dcb.EofChar) {
            cq->eof = 1;
            return 0;
        }
        /* an XON or XOFF is acted on even while the queue is full, so that an
           XON still clears the hold the received XOFF asked for; the fullness
           guard below must not drop it first */
        if (!cq->external_flow && cq->dcb.fOutX) {
            if (b == (unsigned char)cq->dcb.XoffChar) {
                cq->xoff_held |= RDCU_CQ_HELD_RX;
                return 0;
            }
            if (b == (unsigned char)cq->dcb.XonChar) {
                cq->xoff_held = 0;
                return 0;
            }
        }
    }
    if (cq->discard_rx) {
        if (b == (unsigned char)cq->dcb.EvtChar)
            rdcu_cq_event(cq, RDCU_CQ_EV_RXFLAG);
        return 0;
    }
    if (cq->external_flow && cq->eof)
        return 0;
    if (cq->rxsize == 0 || cq->rxcount >= cq->rxsize || cq->eof) {
        cq->err |= RDCU_CQ_CE_RXOVER;
        return cq->external_flow ? -1 : 0;
    }
    if (b == (unsigned char)cq->dcb.EvtChar)
        rdcu_cq_event(cq, RDCU_CQ_EV_RXFLAG);
    cq->rx[cq->rxput] = (char)b;
    if (++cq->rxput >= cq->rxsize)
        cq->rxput = 0;
    cq->rxcount++;
    if (!cq->external_flow && cq->rxcount >= cq->xoff_point && !cq->xoff_sent)
        rdcu_cq_rx_throttle(cq);
    rx_notify(cq);
    return 1;
}

int rdcu_cq_rx(struct rdcu_cq *cq, unsigned char b, unsigned err)
{
    return rx_byte(cq, b, err);
}

int rdcu_cq_rx_pair(struct rdcu_cq *cq, unsigned char b, unsigned status)
{
    unsigned err = status & 0x80 ? (status & 0x0f) << 1 : 0;

    if (!cq->dcb.fParity)
        err &= ~RDCU_CQ_CE_RXPARITY;
    return rx_byte(cq, b, err);
}

static unsigned char rx_pop(struct rdcu_cq *cq)
{
    unsigned char b = (unsigned char)cq->rx[cq->rxget];

    if (++cq->rxget >= cq->rxsize)
        cq->rxget = 0;
    cq->rxcount--;
    rx_rearm(cq);
    rx_xon_check(cq);
    return b;
}

unsigned rdcu_cq_read_queued(struct rdcu_cq *cq, rdcu_cq_ptr bytes, unsigned count)
{
    unsigned done = 0;

    while (done < count && cq->rxcount)
        bytes[done++] = (char)rx_pop(cq);
    return done;
}

int rdcu_cq_rec(struct rdcu_cq *cq, unsigned char *b)
{
    rx_xon_check(cq);
    if (cq->err != 0)
        return -1;
    if (cq->rxcount != 0) {
        *b = rx_pop(cq);
        return 1;
    }
    if (!cq->dcb.fBinary && cq->eof) {
        *b = (unsigned char)cq->dcb.EofChar;
        return 1;
    }
    return 0;
}

int rdcu_cq_tx(struct rdcu_cq *cq, unsigned char b)
{
    if (cq->txsize == 0 || cq->txcount >= cq->txsize) {
        cq->err |= RDCU_CQ_CE_TXFULL;
        return RDCU_CQ_CE_TXFULL;
    }
    cq->tx[cq->txput] = (char)b;
    if (++cq->txput >= cq->txsize)
        cq->txput = 0;
    cq->txcount++;
    /* a transmit trigger of 0 is armed by any byte queued: the queue's
       emptying is then due, however few bytes it held */
    if (cq->notify_on && cq->send_trig == 0) {
        cq->sent &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;
        cq->due &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;
        cq->posting &= (unsigned char)~RDCU_CQ_CN_TRANSMIT;
    }
    return 0;
}

void rdcu_cq_tx_commit(struct rdcu_cq *cq, unsigned count)
{
    unsigned tail = cq->txsize - cq->txget;

    cq->txget = count < tail ? cq->txget + count : count - tail;
    cq->txcount -= count;
    rdcu_cq_tx_level(cq, cq->txcount);
}

int rdcu_cq_take(struct rdcu_cq *cq, unsigned char *b)
{
    if (rdcu_cq_held(cq))
        return 0;
    if (cq->txim) {
        *b = cq->tximc;
        cq->txim = 0;
    } else {
        if (cq->txcount == 0)
            return 0;
        *b = (unsigned char)cq->tx[cq->txget];
        if (++cq->txget >= cq->txsize)
            cq->txget = 0;
        cq->txcount--;
        rdcu_cq_tx_level(cq, cq->txcount);
    }
    if (cq->txcount == 0)
        rdcu_cq_event(cq, RDCU_CQ_EV_TXEMPTY);
    return 1;
}

int rdcu_cq_ctx(struct rdcu_cq *cq, unsigned char b)
{
    if (cq->txim)
        return 0x4000;
    cq->txim = 1;
    cq->tximc = b;
    return 0;
}

void rdcu_cq_modem(struct rdcu_cq *cq, unsigned lines, unsigned long now)
{
    rdcu_cq_modem_status(cq, lines, 0, now);
}

void rdcu_cq_modem_status(struct rdcu_cq *cq, unsigned lines, unsigned changed,
                         unsigned long now)
{
    unsigned prev = cq->low;
    unsigned cur = lines & (RDCU_CQ_LINE_CTS | RDCU_CQ_LINE_DSR |
                            RDCU_CQ_LINE_RLSD);
    unsigned chg = (prev ^ cur) | changed;
    unsigned i;

    if (chg & RDCU_CQ_LINE_CTS)
        rdcu_cq_event(cq, RDCU_CQ_EV_CTS);
    if (chg & RDCU_CQ_LINE_DSR)
        rdcu_cq_event(cq, RDCU_CQ_EV_DSR);
    if (chg & RDCU_CQ_LINE_RLSD)
        rdcu_cq_event(cq, RDCU_CQ_EV_RLSD);
    for (i = 0; i < 3; i++) {
        if (cur & (1u << i)) {
            cq->hold &= (unsigned char)~(1u << i);
            cq->since[i] = 0;
            cq->timed &= (unsigned char)~(1u << i);
        } else if (line_hold(cq, i)) {
            /* An input that rose and fell since the last sample starts
               a new hold even when its sampled level is still low. */
            if (!(cq->hold & (1u << i)) || (changed & (1u << i))) {
                cq->since[i] = now;
                cq->timed &= (unsigned char)~(1u << i);
            }
            cq->hold |= (unsigned char)(1u << i);
        }
    }
    cq->low = (unsigned char)cur;
}

void rdcu_cq_tick(struct rdcu_cq *cq, unsigned long now)
{
    hold_tick(cq, now);
    if (!cq->notify_on)
        return;
    if (cq->recv_trig == RDCU_CQ_TRIG_NONE || cq->rxcount == 0)
        return;
    if (cq->sent & RDCU_CQ_CN_RECEIVE)
        return;
    if (!cq->idle) {
        cq->idle = 1;
        return;
    }
    cq->due |= RDCU_CQ_CN_RECEIVE;
}

int rdcu_cq_notify(struct rdcu_cq *cq)
{
    unsigned bits;

    if (!cq->notify_on || cq->due == 0)
        return 0;
    bits = cq->due;
    cq->due = 0;
    cq->event_due = 0;
    cq->sent |= (unsigned char)(bits &
                (RDCU_CQ_CN_RECEIVE | RDCU_CQ_CN_TRANSMIT));
    return (int)bits;
}

/* A rearm during PostMessage cancels the old cause even if the post fails.
   New causes raised by an interrupt stay in due for the next post. */
int rdcu_cq_notify_begin(struct rdcu_cq *cq)
{
    unsigned events = cq->event_due;
    int cause = rdcu_cq_notify(cq);

    cq->event_posting |= events;
    cq->posting |= (unsigned char)cause;
    return cause;
}

void rdcu_cq_notify_finish(struct rdcu_cq *cq, int posted)
{
    if (!posted) {
        cq->sent &= (unsigned char)~cq->posting;
        cq->due |= cq->posting;
        cq->event_due |= cq->event_posting;
    }
    cq->posting = 0;
    cq->event_posting = 0;
}

int rdcu_cq_enable(struct rdcu_cq *cq, int on, unsigned in_trigger,
                   unsigned out_trigger)
{
    cq->due = cq->posting = 0;
    cq->event_due = cq->event_posting = 0;
    cq->idle = 0;
    if (!on) {
        cq->notify_on = 0;
        cq->recv_trig = RDCU_CQ_TRIG_NONE;
        cq->send_trig = 0;
        cq->sent = 0;
        return 1;
    }
    cq->notify_on = 1;
    cq->recv_trig = trig_clamp(in_trigger, cq->rxsize);
    cq->send_trig = trig_clamp(out_trigger, cq->txsize);
    cq->sent = RDCU_CQ_CN_TRANSMIT;
    /* a trigger of 0 with bytes already queued is armed: their emptying
       is due, as it is for bytes queued later */
    if (cq->send_trig == 0 && cq->txcount != 0)
        cq->sent = 0;
    return 1;
}

void rdcu_cq_printer_error(struct rdcu_cq *cq, unsigned errors)
{
    if (errors) {
        cq->err |= errors;
        rdcu_cq_event(cq, RDCU_CQ_EV_PERR);
    }
}

void rdcu_cq_cevt(struct rdcu_cq *cq, unsigned mask)
{
    cq->evtmask = mask;
    cq->event_due &= mask;
    cq->event_posting &= mask;
    if (!cq->event_due)
        cq->due &= (unsigned char)~RDCU_CQ_CN_EVENT;
    if (!cq->event_posting)
        cq->posting &= (unsigned char)~RDCU_CQ_CN_EVENT;
}

unsigned rdcu_cq_cevtget(struct rdcu_cq *cq, unsigned mask)
{
    unsigned v = cq->evt & mask;

    cq->evt &= ~v;
    cq->event_due &= ~v;
    cq->event_posting &= ~v;
    if (!cq->event_due)
        cq->due &= (unsigned char)~RDCU_CQ_CN_EVENT;
    if (!cq->event_posting)
        cq->posting &= (unsigned char)~RDCU_CQ_CN_EVENT;
    return v;
}

unsigned rdcu_cq_status(struct rdcu_cq *cq, struct rdcu_cq_comstat *cs)
{
    unsigned e = cq->err;
    unsigned m = hold_mask(cq);
    unsigned char st = 0;

    cq->err = 0;
    if (cs != 0) {
        if (m & RDCU_CQ_LINE_CTS)
            st |= RDCU_CQ_CSTF_CTSHOLD;
        if (m & RDCU_CQ_LINE_DSR)
            st |= RDCU_CQ_CSTF_DSRHOLD;
        if (m & RDCU_CQ_LINE_RLSD)
            st |= RDCU_CQ_CSTF_RLSDHOLD;
        if (cq->xoff_held)
            st |= RDCU_CQ_CSTF_XOFFHOLD;
        if (cq->xoff_char)
            st |= RDCU_CQ_CSTF_XOFFSENT;
        if (cq->eof)
            st |= RDCU_CQ_CSTF_EOF;
        if (cq->txim)
            st |= RDCU_CQ_CSTF_TXIM;
        cs->status = st;
        cs->cbInQue = (unsigned short)cq->rxcount;
        cs->cbOutQue = (unsigned short)cq->txcount;
    }
    return e;
}

int rdcu_cq_ext(struct rdcu_cq *cq, int fcn)
{
    switch (fcn) {
    case RDCU_CQ_SETXOFF:
        cq->xoff_held |= RDCU_CQ_HELD_APP;
        return (int)cq->err;
    case RDCU_CQ_SETXON:
        cq->xoff_held = 0;
        return (int)cq->err;
    case RDCU_CQ_SETRTS:
        cq->rts = 1;
        return (int)cq->err;
    case RDCU_CQ_CLRRTS:
        cq->rts = 0;
        return (int)cq->err;
    case RDCU_CQ_SETDTR:
        cq->dtr = 1;
        return (int)cq->err;
    case RDCU_CQ_CLRDTR:
        cq->dtr = 0;
        return (int)cq->err;
    }
    return -1;
}

int rdcu_cq_flow(struct rdcu_cq *cq)
{
    if (cq->flow != RDCU_CQ_FLOW_XON && cq->flow != RDCU_CQ_FLOW_XOFF)
        return -1;
    cq->flow = 0;
    return (int)cq->flowc;
}

int rdcu_cq_flush(struct rdcu_cq *cq, int q)
{
    if (q) {
        cq->rxget = 0;
        cq->rxput = 0;
        cq->rxcount = 0;
        cq->idle = 0;
        cq->eof = 0;            /* the input flushed, its end with it */
        rx_xon_check(cq);
        rx_rearm(cq);
    } else {
        cq->txget = 0;
        cq->txput = 0;
        cq->txcount = 0;
    }
    return (int)cq->err;
}

int rdcu_cq_break(struct rdcu_cq *cq, int on)
{
    cq->brk = (unsigned char)(on != 0);
    return (int)cq->err;
}
