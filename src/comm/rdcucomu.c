/* rdcucomu.c - the UARTs of the Windows 3.x communications driver (design
   record 0016, step 7a). Written new in rdc-usb-dos; rdcucomu.h names the
   Windows 3.1 DDK sample's routines. No Windows header or C runtime. */
#include "rdcucomu.h"

/* INS8250.INC, ACE register offsets and bit definitions. The 16550A's
   character timeout adds bit 3 to the receive-data interrupt ID. */
#define UR_RBR          0
#define UR_THR          0
#define UR_DLL          0
#define UR_IER          1
#define UR_DLM          1
#define UR_IIR          2
#define UR_FCR          2
#define UR_LCR          3
#define UR_MCR          4
#define UR_LSR          5
#define UR_MSR          6
#define UR_SCR          7

#define UR_IER_TX       0x02
#define UR_IER_BASE     0x0D    /* receive data, line and modem status */
#define UR_IER_MASK     0x0F

#define UR_IIR_IDLE     0x01
#define UR_IIR_ID       0x0E
#define UR_IIR_MODEM    0x00
#define UR_IIR_TX       0x02
#define UR_IIR_RX       0x04
#define UR_IIR_LINE     0x06
#define UR_IIR_TIMEOUT  0x0C
#define UR_IIR_FIFO     0xC0
#define UR_IIR_FIFO_ON  0x80    /* also set on the original 16550 */

#define UR_FCR_ENABLE   0x01
#define UR_FCR_CLEAR    0x06
#define UR_FCR_TRIG14   0xC0

#define UR_LCR_STOP     0x04
#define UR_LCR_BREAK    0x40
#define UR_LCR_DLAB     0x80

#define UR_MCR_DTR      0x01
#define UR_MCR_RTS      0x02
#define UR_MCR_OUT2     0x08
#define UR_MCR_LOOP     0x10

#define UR_LSR_DR       0x01
#define UR_LSR_OVERRUN  0x02
#define UR_LSR_PARITY   0x04
#define UR_LSR_FRAME    0x08
#define UR_LSR_BREAK    0x10
#define UR_LSR_ERRORS   0x1E
#define UR_LSR_THRE     0x20
#define UR_LSR_TEMT     0x40

/* MSR delta bits are cleared on read (INS8250.INC, ACE_DCTS/DDSR/DRLSD). */
#define UR_MSR_DCTS     0x01
#define UR_MSR_DDSR     0x02
#define UR_MSR_DRLSD    0x08
#define UR_MSR_CTS      0x10
#define UR_MSR_DSR      0x20
#define UR_MSR_RLSD     0x80

#define UR_FIFO_DEPTH   16
#define UR_ISR_LIMIT    64

static unsigned char ur_in(struct rdcu_ur *ur, unsigned reg)
{
    return ur->io.inb(ur->io.ctx, ur->base + reg);
}

static void ur_out(struct rdcu_ur *ur, unsigned reg, unsigned char value)
{
    ur->io.outb(ur->io.ctx, ur->base + reg, value);
}

/* An enabled interrupt may belong to a mouse or another driver.
   OUT2 can remain set on an idle port with all IER enable bits clear. */
int rdcu_ur_idle(struct rdcu_ur *ur)
{
    unsigned char lcr, ier;

    lcr = ur_in(ur, UR_LCR);
    ur_out(ur, UR_LCR, (unsigned char)(lcr & ~UR_LCR_DLAB));
    ier = ur_in(ur, UR_IER);
    ur_out(ur, UR_LCR, lcr);
    return (ier & UR_IER_MASK) == 0;
}

unsigned rdcu_ur_probe(struct rdcu_ur *ur)
{
    unsigned char lcr, trial, echo, ier, mcr, scratch, fifo;
    int scratch_ok, ier_ok;

    if (ur->opened)
        return ur->type;
    ur->type = RDCU_UR_NONE;
    if (ur->base == 0 || ur->base > 0xFFF8u)
        return ur->type;
    lcr = ur_in(ur, UR_LCR);
    mcr = ur_in(ur, UR_MCR);
    /* MCR's high bits are reserved. Avoid reading the status registers:
       those reads can acknowledge pending interrupts. */
    if (lcr == 0xFF && mcr == 0xFF)
        return ur->type;

    /* The LCR must echo two values, even on an 8250 without scratch. */
    trial = (unsigned char)(lcr ^ 1);
    ur_out(ur, UR_LCR, trial);
    echo = ur_in(ur, UR_LCR);
    ur_out(ur, UR_LCR, lcr);
    if (echo != trial || ur_in(ur, UR_LCR) != lcr)
        return ur->type;

    ur_out(ur, UR_LCR, (unsigned char)(lcr & ~UR_LCR_DLAB));
    ier = ur_in(ur, UR_IER);
    ur_out(ur, UR_IER, 0);
    ier_ok = (ur_in(ur, UR_IER) & UR_IER_MASK) == 0;
    if (!ier_ok) {
        ur_out(ur, UR_IER, ier);
        ur_out(ur, UR_LCR, lcr);
        return ur->type;
    }
    /* Gate the IRQ output for the IER test. Clear OUT2 with IER off
       inside the caller's masked window (DDK IBMSETUP.ASM, Terminate). */
    if (mcr & UR_MCR_OUT2)
        ur_out(ur, UR_MCR, (unsigned char)(mcr & ~UR_MCR_OUT2));
    ur_out(ur, UR_IER, UR_IER_MASK);
    ier_ok = (ur_in(ur, UR_IER) & UR_IER_MASK) == UR_IER_MASK;
    ur_out(ur, UR_IER, 0);

    scratch = ur_in(ur, UR_SCR);
    ur_out(ur, UR_SCR, 0x55);
    scratch_ok = ur_in(ur, UR_SCR) == 0x55;
    ur_out(ur, UR_SCR, 0xAA);
    scratch_ok = (ur_in(ur, UR_SCR) == 0xAA) && scratch_ok;
    ur_out(ur, UR_SCR, scratch);

    if (ier_ok) {
        ur->type = RDCU_UR_8250;
        fifo = ur_in(ur, UR_IIR) & UR_IIR_FIFO;
        if (fifo == 0) {
            ur_out(ur, UR_FCR, UR_FCR_ENABLE);
            fifo = ur_in(ur, UR_IIR) & UR_IIR_FIFO;
            ur_out(ur, UR_FCR, 0);
        }
        if (fifo == UR_IIR_FIFO)
            ur->type = RDCU_UR_16550A;
        else if (fifo == UR_IIR_FIFO_ON)
            ur->type = RDCU_UR_16550;
        else if (scratch_ok)
            ur->type = RDCU_UR_16450;
    }

    ur_out(ur, UR_IER, ier);
    ur_out(ur, UR_LCR, lcr);
    if (mcr & UR_MCR_OUT2)
        ur_out(ur, UR_MCR, mcr);
    return ur->type;
}

int rdcu_ur_dcbcheck(const struct rdcu_ur *ur, const struct rdcu_cq_dcb *dcb)
{
    int err = rdcu_cq_dcbcheck(dcb, ur->win30);

    if (err != 0)
        return err;
    /* Windows 3.0 DDK IBMCOM.ASM, SetCom400 accepts StopBits=2
       with five data bits. STB then selects 1.5 physical stop bits. */
    if (!ur->win30 && dcb->ByteSize == 5 && dcb->StopBits == 2)
        return RDCU_CQ_IE_DEFAULT;
    return 0;
}

/* IBMSETUP.ASM, SetCom300: indexed rates use the DDK's divisors (including
   9 and 2 for CBR_14400 and CBR_56000). Numeric rates use the integer part
   of 115200/rate. Split the numerator to keep division 16-bit in COMM.DRV.
   The caller supplies a validated DCB. */
static unsigned ur_divisor(const struct rdcu_cq_dcb *dcb)
{
    static const unsigned short indexed[] = {
        1047, 384, 192, 96, 48, 24, 12, 9,
        6, 0, 0, 3, 0, 0, 0, 2
    };
    unsigned rate = dcb->BaudRate;

    if (rate >= 0xFF10)
        return indexed[rate - 0xFF10];
    return (57600u / rate) * 2u + (57600u % rate >= rate - rate / 2u);
}

static void ur_write_divisor(struct rdcu_ur *ur, unsigned char lcr,
                             unsigned divisor)
{
    ur_out(ur, UR_LCR, (unsigned char)(lcr | UR_LCR_DLAB));
    ur_out(ur, UR_DLL, (unsigned char)divisor);
    ur_out(ur, UR_DLM, (unsigned char)(divisor >> 8));
    ur_out(ur, UR_LCR, (unsigned char)(lcr & ~UR_LCR_DLAB));
}

static unsigned char ur_queue_mcr(const struct rdcu_ur *ur)
{
    return (unsigned char)((ur->mcr & ~(UR_MCR_DTR | UR_MCR_RTS | UR_MCR_LOOP)) |
                           (ur->cq->dtr ? UR_MCR_DTR : 0) |
                           (ur->cq->rts ? UR_MCR_RTS : 0) | UR_MCR_OUT2);
}

static void ur_lines(struct rdcu_ur *ur)
{
    unsigned char mcr = ur_queue_mcr(ur);

    if (mcr != ur->mcr) {
        ur->mcr = mcr;
        ur_out(ur, UR_MCR, ur->mcr);
    }
}

static void ur_modem(struct rdcu_ur *ur, unsigned long now)
{
    unsigned char msr = ur_in(ur, UR_MSR);
    unsigned lines = 0, changed = 0;

    ur->modem = msr;

    if (msr & UR_MSR_DCTS)
        changed |= RDCU_CQ_LINE_CTS;
    if (msr & UR_MSR_DDSR)
        changed |= RDCU_CQ_LINE_DSR;
    if (msr & UR_MSR_DRLSD)
        changed |= RDCU_CQ_LINE_RLSD;
    if (msr & UR_MSR_CTS)
        lines |= RDCU_CQ_LINE_CTS;
    if (msr & UR_MSR_DSR)
        lines |= RDCU_CQ_LINE_DSR;
    if (msr & UR_MSR_RLSD)
        lines |= RDCU_CQ_LINE_RLSD;
    rdcu_cq_modem_status(ur->cq, lines, changed, now);
}

/* The chip's interrupts are off and the caller holds off queue users. */
static void ur_apply(struct rdcu_ur *ur, const struct rdcu_cq_dcb *dcb,
                     unsigned divisor, unsigned long now)
{
    static const unsigned char parity[] = {0, 0x08, 0x18, 0x28, 0x38};

    ur->lcr = (unsigned char)((ur->lcr & UR_LCR_BREAK) |
                             (dcb->ByteSize - 5) | parity[dcb->Parity]);
    /* STB means 1.5 bits at a five-bit word length and two otherwise. */
    if (dcb->StopBits != 0)
        ur->lcr |= UR_LCR_STOP;
    ur_write_divisor(ur, ur->lcr, divisor);
    rdcu_cq_setdcb(ur->cq, dcb, now, ur->win30);
    ur_lines(ur);
}

int rdcu_ur_open(struct rdcu_ur *ur, const struct rdcu_cq_dcb *dcb,
                 int fifo, unsigned long now)
{
    unsigned divisor, high;
    int err;

    if (ur->opened)
        return RDCU_CQ_IE_OPEN;
    if (ur->type == RDCU_UR_NONE || ur->irq == 0 || ur->irq > 15)
        return RDCU_CQ_IE_HARDWARE;
    if (!ur->cq->rx || !ur->cq->tx || !ur->cq->rxsize || !ur->cq->txsize)
        return RDCU_CQ_IE_MEMORY;
    err = rdcu_ur_dcbcheck(ur, dcb);
    if (err != 0)
        return err;
    divisor = ur_divisor(dcb);

    ur->saved_lcr = ur_in(ur, UR_LCR);
    ur_out(ur, UR_LCR, (unsigned char)(ur->saved_lcr & ~UR_LCR_DLAB));
    ur->saved_ier = ur_in(ur, UR_IER);
    ur_out(ur, UR_IER, 0);
    ur->saved_mcr = ur_in(ur, UR_MCR);
    ur_out(ur, UR_LCR, (unsigned char)(ur->saved_lcr | UR_LCR_DLAB));
    high = ur_in(ur, UR_DLM);
    ur->saved_divisor = (high << 8) | ur_in(ur, UR_DLL);
    ur->saved_fifo = (ur_in(ur, UR_IIR) & UR_IIR_FIFO_ON) != 0;

    ur->depth = 1;
    if (ur->type == RDCU_UR_16550A && fifo) {
        ur_out(ur, UR_FCR, UR_FCR_ENABLE | UR_FCR_TRIG14 | UR_FCR_CLEAR);
        ur->depth = UR_FIFO_DEPTH;
    } else if (ur->type >= RDCU_UR_16550) {
        ur_out(ur, UR_FCR, 0);
    }

    ur->lcr = 0;
    ur->mcr = ur->saved_mcr;
    ur_apply(ur, dcb, divisor, now);
    ur_modem(ur, now);
    ur->retry_irq = 0;
    ur->tx_quiet = 0;
    ur->opened = 1;
    ur->ier = UR_IER_BASE;
    ur_out(ur, UR_IER, ur->ier);
    return 0;
}

static void ur_close(struct rdcu_ur *ur, int drop)
{
    if (!ur->opened)
        return;
    (void)rdcu_ur_swap_ier(ur, 0);
    /* FCR is write-only. Restore the prior enable state, using the DDK's
       trigger on an already-enabled FIFO (IBMSETUP.ASM's close path). */
    if (ur->type >= RDCU_UR_16550)
        ur_out(ur, UR_FCR, ur->saved_fifo ?
               UR_FCR_ENABLE | UR_FCR_TRIG14 | UR_FCR_CLEAR : 0);
    ur_write_divisor(ur, ur->saved_lcr, ur->saved_divisor);
    if (drop)
        ur->saved_mcr &= (unsigned char)~(UR_MCR_DTR | UR_MCR_RTS);
    ur_out(ur, UR_MCR, ur->saved_mcr);
    ur_out(ur, UR_IER, ur->saved_ier);
    ur_out(ur, UR_LCR, ur->saved_lcr);
    rdcu_cq_break(ur->cq, 0);
    ur->opened = 0;
}

void rdcu_ur_close(struct rdcu_ur *ur)
{
    ur_close(ur, 0);
}

void rdcu_ur_close_drop(struct rdcu_ur *ur)
{
    ur_close(ur, 1);
}

/* DOS may have used the port with a different frame or with DLAB
   still selected. Temporarily quiet its IER without changing its frame. */
unsigned char rdcu_ur_swap_ier(struct rdcu_ur *ur, unsigned char value)
{
    unsigned char lcr = ur_in(ur, UR_LCR);
    unsigned char previous;

    ur_out(ur, UR_LCR, (unsigned char)(lcr & ~UR_LCR_DLAB));
    previous = ur_in(ur, UR_IER);
    ur_out(ur, UR_IER, value);
    ur_out(ur, UR_LCR, lcr);
    return previous;
}

/* IBMSETUP.ASM's suspend/reactivate paths gate the UART before
   handing its IRQ back and restore its settings after taking it again. */
void rdcu_ur_pause(struct rdcu_ur *ur, int drop)
{
    unsigned char mcr = (unsigned char)(ur->mcr & ~UR_MCR_OUT2);

    ur_out(ur, UR_IER, 0);
    if (drop)
        mcr &= (unsigned char)~(UR_MCR_DTR | UR_MCR_RTS);
    ur_out(ur, UR_MCR, mcr);
}

void rdcu_ur_unpause(struct rdcu_ur *ur)
{
    /* Rollback may have restored throttled lines while OUT2 was gated. */
    ur->mcr = ur_queue_mcr(ur);
    ur_out(ur, UR_MCR, ur->mcr);
    ur_out(ur, UR_IER, ur->ier);
}

void rdcu_ur_resume(struct rdcu_ur *ur, unsigned long now)
{
    const struct rdcu_cq_dcb *dcb = &ur->cq->dcb;
    unsigned divisor = rdcu_ur_dcbcheck(ur, dcb) ? 0 : ur_divisor(dcb);

    /* DOS may have left DLAB set and may have changed the FIFO. */
    ur_out(ur, UR_LCR, ur->lcr);
    ur_out(ur, UR_IER, 0);
    if (ur->type >= RDCU_UR_16550)
        ur_out(ur, UR_FCR, ur->depth > 1 ?
               UR_FCR_ENABLE | UR_FCR_TRIG14 | UR_FCR_CLEAR : 0);
    ur_write_divisor(ur, ur->lcr, divisor);
    ur_out(ur, UR_MCR, ur->mcr);
    ur_modem(ur, now);
    ur->retry_irq = 0;
    ur_out(ur, UR_IER, ur->ier);
}

int rdcu_ur_setdcb(struct rdcu_ur *ur, const struct rdcu_cq_dcb *dcb,
                   unsigned long now)
{
    unsigned divisor;
    int err;

    if (!ur->opened)
        return RDCU_CQ_IE_NOPEN;
    err = rdcu_ur_dcbcheck(ur, dcb);
    if (err != 0)
        return err;
    divisor = ur_divisor(dcb);
    ur_out(ur, UR_IER, 0);
    ur_apply(ur, dcb, divisor, now);
    ur_out(ur, UR_IER, ur->ier);
    rdcu_ur_kick(ur, now);
    return 0;
}

static void ur_tx_irq(struct rdcu_ur *ur, int on)
{
    unsigned char ier = (unsigned char)((ur->ier & ~UR_IER_TX) |
                                       (on ? UR_IER_TX : 0));

    if (ier != ur->ier) {
        ur->ier = ier;
        ur_out(ur, UR_IER, ier);
    }
}

void rdcu_ur_tx_quiet(struct rdcu_ur *ur, int quiet)
{
    ur->tx_quiet = quiet != 0;
    if (quiet)
        ur_tx_irq(ur, 0);
}

static int ur_tx_ready(const struct rdcu_ur *ur)
{
    const struct rdcu_cq *cq = ur->cq;

    if (ur->tx_quiet)
        return 0;
    /* Peek at the queue state without taking a byte until THR is ready.
       Like XmitEmpty, flow characters can pass a received XOFF, but they
       still obey the modem holds and break. */
    if (cq->brk || cq->hold)
        return 0;
    return cq->flow || (!cq->xoff_held && (cq->txim || cq->txcount));
}

static void ur_rx_byte(struct rdcu_ur *ur, unsigned char lsr)
{
    unsigned err = 0;

    if (lsr & UR_LSR_OVERRUN)
        err |= RDCU_CQ_CE_OVERRUN;
    if (lsr & UR_LSR_PARITY)
        err |= RDCU_CQ_CE_RXPARITY;
    if (lsr & UR_LSR_FRAME)
        err |= RDCU_CQ_CE_FRAME;
    if (lsr & UR_LSR_BREAK)
        err |= RDCU_CQ_CE_BREAK;
    if (lsr & UR_LSR_DR)
        rdcu_cq_rx(ur->cq, ur_in(ur, UR_RBR), err);
    else
        rdcu_cq_rx_status(ur->cq, err);
}

int rdcu_ur_tx_empty(struct rdcu_ur *ur)
{
    unsigned char lsr = ur_in(ur, UR_LSR);

    /* As in ur_transmit, do not lose an error acknowledged by this read. */
    if (lsr & UR_LSR_ERRORS)
        ur_rx_byte(ur, lsr);
    return (lsr & UR_LSR_TEMT) != 0;
}

static void ur_receive(struct rdcu_ur *ur)
{
    unsigned i;
    unsigned char lsr;

    for (i = 0; i < ur->depth; i++) {
        lsr = ur_in(ur, UR_LSR);
        if (!(lsr & (UR_LSR_DR | UR_LSR_ERRORS)))
            break;
        ur_rx_byte(ur, lsr);
        if (!(lsr & UR_LSR_DR))
            break;
    }
}

static void ur_transmit(struct rdcu_ur *ur, unsigned long now)
{
    const struct rdcu_cq_dcb *dcb = &ur->cq->dcb;
    unsigned char lsr;
    unsigned i;
    int flow;

    if (ur_tx_ready(ur)) {
        lsr = ur_in(ur, UR_LSR);
        /* Reading LSR for THRE also acknowledges any line error. Take
           the associated byte now so its error cannot move to another. */
        if (lsr & UR_LSR_ERRORS)
            ur_rx_byte(ur, lsr);
        if (lsr & UR_LSR_THRE) {
            /* THRE has priority over modem status in IIR. Check the
               live inputs before committing bytes to the UART. */
            if (dcb->fOutxCtsFlow || dcb->CtsTimeout ||
                dcb->fOutxDsrFlow || dcb->DsrTimeout || dcb->RlsTimeout)
                ur_modem(ur, now);
            for (i = 0; i < ur->depth && ur_tx_ready(ur); i++) {
                flow = rdcu_cq_flow(ur->cq);
                if (flow >= 0)
                    ur->tx_byte = (unsigned char)flow;
                else if (!rdcu_cq_take(ur->cq, &ur->tx_byte))
                    break;
                ur_out(ur, UR_THR, ur->tx_byte);
            }
        }
    }
}

static void ur_update(struct rdcu_ur *ur)
{
    ur_lines(ur);
    ur_tx_irq(ur, ur_tx_ready(ur));
}

int rdcu_ur_isr(struct rdcu_ur *ur, unsigned long now)
{
    unsigned i;
    unsigned char iir;

    if (!ur->opened)
        return 0;
    ur->retry_irq = 0;
    for (i = 0; i < UR_ISR_LIMIT; i++) {
        iir = ur_in(ur, UR_IIR);
        if (iir & UR_IIR_IDLE)
            break;
        switch (iir & UR_IIR_ID) {
        case UR_IIR_LINE:
        case UR_IIR_RX:
        case UR_IIR_TIMEOUT:
            ur_receive(ur);
            break;
        case UR_IIR_MODEM:
            ur_modem(ur, now);
            break;
        case UR_IIR_TX:
            ur_transmit(ur, now);
            break;
        default:
            return i != 0;
        }
        ur_update(ur);
    }
    /* A still-asserted UART cannot give an edge-triggered PIC another
       edge. Keep the ISR bounded and finish draining from the timer. */
    ur->retry_irq = i == UR_ISR_LIMIT;
    return i != 0;
}

void rdcu_ur_kick(struct rdcu_ur *ur, unsigned long now)
{
    if (!ur->opened)
        return;
    /* An 8250 can miss its THRE interrupt while THR is already empty.
       Look at THRE even if the transmit interrupt was already armed. */
    ur_transmit(ur, now);
    ur_update(ur);
}

void rdcu_ur_tick(struct rdcu_ur *ur, unsigned long now)
{
    if (!ur->opened)
        return;
    if (ur->retry_irq)
        rdcu_ur_isr(ur, now);
    /* Check a held input before declaring its time-out. Its modem IRQ
       may still be pending when the timer runs. */
    if (ur->cq->hold)
        ur_modem(ur, now);
    rdcu_cq_tick(ur->cq, now);
    rdcu_ur_kick(ur, now);
}

int rdcu_ur_ext(struct rdcu_ur *ur, int fcn, unsigned long now)
{
    int result;

    if (!ur->opened)
        return RDCU_CQ_IE_NOPEN;
    result = rdcu_cq_ext(ur->cq, fcn);
    rdcu_ur_kick(ur, now);
    return result;
}

int rdcu_ur_break(struct rdcu_ur *ur, int on, unsigned long now)
{
    int result;

    if (!ur->opened)
        return RDCU_CQ_IE_NOPEN;
    result = rdcu_cq_break(ur->cq, on);
    if (on)
        ur->lcr |= UR_LCR_BREAK;
    else
        ur->lcr &= (unsigned char)~UR_LCR_BREAK;
    ur_out(ur, UR_LCR, ur->lcr);
    rdcu_ur_kick(ur, now);
    return result;
}
