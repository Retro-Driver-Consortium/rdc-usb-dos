/* Register model shared by the UART and communications dispatch tests. */
#ifndef TESTS_COMUART_H
#define TESTS_COMUART_H

struct uart {
    unsigned base, shift_busy;
    unsigned type, accesses, bad_port, busy_dlab, busy_fcr;
    unsigned lcr_writes, rbr_reads, iir_reads, fifo_writes, fifo_clears;
    unsigned pic_masked, irq_edges, masked_irq_edges;
    unsigned out2_falls, busy_out2_falls;
    unsigned ier_at_out2_rise, lcr_at_out2_rise;
    unsigned fifo, ier, lcr, mcr, scratch, divisor, fcr;
    unsigned rx_head, rx_count, timeout, overrun, lone_error, streaming;
    unsigned char rx[16], errors[16];
    unsigned tx_count, tx_holding, thre_irq, lose_tx, tx_overfill;
    unsigned char sent[64];
    unsigned msr, modem_irq, stuck, bad_lcr, bad_ier;
    unsigned order[16], order_count, rx_this_pass, max_rx_pass;
};

static unsigned capacity(const struct uart *u)
{
    return u->type == RDCU_UR_16550A && u->fifo ? 16 : 1;
}

static unsigned irq_id(const struct uart *u)
{
    static const unsigned trigger[] = {1, 4, 8, 14};
    unsigned flags = u->overrun | u->lone_error;

    if (u->rx_count)
        flags |= u->errors[u->rx_head];
    if (u->stuck || ((u->ier & 4) && flags))
        return 6;
    if (u->ier & 1) {
        if (u->streaming || u->rx_count >= trigger[u->fcr >> 6])
            return 4;
        if (u->fifo && u->timeout && u->rx_count)
            return 12;
    }
    if ((u->ier & 2) && u->thre_irq)
        return 2;
    if ((u->ier & 8) && u->modem_irq)
        return 0;
    return 1;
}

static unsigned char inb_model(void *ctx, unsigned port)
{
    struct uart *u = ctx;
    unsigned value, i;

    u->accesses++;
    if (port < u->base || port > u->base + 7) {
        u->bad_port++;
        return 0xFF;
    }
    if (u->type == RDCU_UR_NONE)
        return 0xFF;
    switch (port - u->base) {
    case 0:
        if (u->lcr & 0x80)
            return (unsigned char)u->divisor;
        u->rbr_reads++;
        u->rx_this_pass++;
        if (u->max_rx_pass < u->rx_this_pass)
            u->max_rx_pass = u->rx_this_pass;
        if (u->streaming)
            return 's';
        if (!u->rx_count)
            return 0;
        value = u->rx[u->rx_head];
        u->rx_head = (u->rx_head + 1) & 15;
        u->rx_count--;
        u->timeout = 0;
        return (unsigned char)value;
    case 1:
        return (unsigned char)((u->lcr & 0x80) ? u->divisor >> 8 : u->ier);
    case 2:
        u->iir_reads++;
        u->rx_this_pass = 0;
        value = irq_id(u);
        if (value == UR_IIR_TX)
            u->thre_irq = 0;
        if (value != 1 && u->order_count < 16)
            u->order[u->order_count++] = value;
        if (u->fifo)
            value |= u->type == RDCU_UR_16550A ? 0xC0 : 0x80;
        return (unsigned char)value;
    case 3:
        return (unsigned char)u->lcr;
    case 4:
        return (unsigned char)u->mcr;
    case 5:
        value = u->tx_holding ? 0 : (u->shift_busy ? 0x20 : 0x60);
        value |= u->overrun | u->lone_error;
        u->overrun = 0;
        u->lone_error = 0;
        if (u->rx_count || u->streaming)
            value |= 1;
        if (u->fifo) {
            for (i = 0; i < u->rx_count; i++) {
                if (u->errors[(u->rx_head + i) & 15]) {
                    value |= 0x80;
                    break;
                }
            }
        }
        if (u->rx_count) {
            value |= u->errors[u->rx_head];
            u->errors[u->rx_head] = 0;
        }
        return (unsigned char)value;
    case 6:
        value = u->msr | u->modem_irq;
        u->modem_irq = 0;
        return (unsigned char)value;
    default:
        return (unsigned char)(u->type == RDCU_UR_8250 ? 0xFF : u->scratch);
    }
}

static void outb_model(void *ctx, unsigned port, unsigned char value)
{
    struct uart *u = ctx;
    unsigned reset, old_out2, irq_active, out2_fell;

    u->accesses++;
    if (port < u->base || port > u->base + 7) {
        u->bad_port++;
        return;
    }
    if (port == u->base + 3)
        u->lcr_writes++;
    if (u->type == RDCU_UR_NONE)
        return;
    old_out2 = u->mcr & UR_MCR_OUT2;
    irq_active = old_out2 && irq_id(u) != UR_IIR_IDLE;
    switch (port - u->base) {
    case 0:
        if (u->lcr & 0x80) {
            u->busy_dlab += u->ier != 0;
            u->divisor = (u->divisor & 0xFF00) | value;
            break;
        }
        if (u->tx_holding >= capacity(u) || u->tx_count >= sizeof u->sent) {
            u->tx_overfill++;
            break;
        }
        u->sent[u->tx_count++] = value;
        u->tx_holding++;
        u->thre_irq = 0;
        break;
    case 1:
        if (u->lcr & 0x80) {
            u->busy_dlab += u->ier != 0;
            u->divisor = (u->divisor & 0xFF) | ((unsigned)value << 8);
        } else if (!u->bad_ier) {
            if (!(value & 2))
                u->thre_irq = 0;
            else if (!(u->ier & 2) && !u->tx_holding && !u->lose_tx)
                u->thre_irq = 1;
            u->ier = value & 15;
        }
        break;
    case 2:
        u->fifo_writes++;
        u->busy_fcr += u->ier != 0;
        if (u->type < RDCU_UR_16550)
            break;
        reset = (value & 1) ? value & 6 : 0;
        if (u->fifo != (value & 1))
            reset = 6;
        u->fifo = value & 1;
        u->fcr = u->fifo ? value & 0xC9 : 0;
        if ((value & 7) == 7)
            u->fifo_clears++;
        if (reset & 2) {
            u->rx_head = 0;
            u->rx_count = 0;
            u->timeout = 0;
        }
        if (reset & 4)
            u->tx_holding = 0;
        break;
    case 3:
        if (!u->bad_lcr)
            u->lcr = value;
        break;
    case 4:
        if (!old_out2 && (value & UR_MCR_OUT2)) {
            u->ier_at_out2_rise = u->ier;
            u->lcr_at_out2_rise = u->lcr;
        }
        u->mcr = value;
        break;
    case 7:
        if (u->type != RDCU_UR_8250)
            u->scratch = value;
        break;
    default:
        u->bad_port++;
        break;
    }
    /* Conservatively count a falling OUT2 edge as an IRQ even when
       IIR has no pending source. */
    out2_fell = old_out2 && !(u->mcr & UR_MCR_OUT2);
    u->out2_falls += out2_fell;
    u->busy_out2_falls += out2_fell && u->ier != 0;
    if (out2_fell ||
        (!irq_active && (u->mcr & UR_MCR_OUT2) && irq_id(u) != UR_IIR_IDLE)) {
        u->irq_edges++;
        u->masked_irq_edges += u->pic_masked;
    }
}

#endif
