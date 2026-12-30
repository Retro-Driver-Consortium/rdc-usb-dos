/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A serial touch screen on a 16550A (rdc-winhid's record 0038, sections 2 to 5). */
#include "rdculapt.h"

#define IER 1
#define IIR 2
#define FCR 2
#define LCR 3
#define MCR 4
#define LSR 5
#define SCR 7

#define LCR_8N1     0x03
#define LCR_DLAB    0x80
#define MCR_ON      0x0B        /* DTR, RTS and OUT2: the line to the PIC */
#define MCR_OUT2    0x08
#define IER_RX      0x05        /* received data and line status */
#define IER_TX      0x02
#define LSR_IDLE    0x60        /* holding register and shifter empty */
#define FIFO_ON     0x47        /* on, both cleared, trigger at 4 */

#define IRQ_WAIT_MS     50UL
#define IRQ_WAIT_SPINS  4000000UL   /* ends the wait when the clock stands */
#define JUNK_MS         1000UL
#define REPORT_MS       250UL
#define OWED_REPORTS    3
#define SILENT_MS       10000UL     /* a touch without one more byte: no lift will come */

static unsigned rd(const struct twport_io *io, unsigned port)
{
    return io->in(io->ctx, port) & 0xFF;
}

static void wr(const struct twport_io *io, unsigned port, unsigned value)
{
    io->out(io->ctx, port, value);
}

static unsigned read_divisor(const struct twport_io *io, unsigned base, unsigned lcr)
{
    unsigned value;
    wr(io, base + LCR, lcr | LCR_DLAB);
    value = rd(io, base);
    value |= rd(io, base + IER) << 8;
    wr(io, base + LCR, lcr);
    return value;
}

static void write_divisor(const struct twport_io *io, unsigned base, unsigned lcr, unsigned value)
{
    wr(io, base + LCR, lcr | LCR_DLAB);
    wr(io, base, value & 0xFF);
    wr(io, base + IER, value >> 8);
    wr(io, base + LCR, lcr);
}

static int overlap(unsigned a, unsigned b)
{
    return a < b + 8 && b < a + 8;
}

/* Steps 6 and 7 changed the port: put back what is saved. */
static void restore(const struct twport *p, const struct twport_io *io)
{
    write_divisor(io, p->base, p->lcr, p->divisor);
    wr(io, p->base + MCR, p->mcr);
    wr(io, p->base + IER, 0);
    wr(io, p->base + SCR, p->scratch);
    wr(io, p->base + FCR, p->fifo ? 0x01 : 0x00);
}

int twport_claim(struct twport *p, const struct twport_io *io, const struct twport_setting *s,
                 const unsigned short bios[4], unsigned debug_port)
{
    unsigned base = bios[s->com - 1], i;
    unsigned long start, spins = 0;

    p->open = 0;
    if (!base) return TWPORT_ABSENT;
    for (i = 0; i < 4; ++i)
        if (i != (unsigned)(s->com - 1) && bios[i] && overlap(base, bios[i])) return TWPORT_SHARED;
    if (debug_port && overlap(base, debug_port)) return TWPORT_SHARED;
    p->base = base;
    p->irq = s->irq;
    p->lcr = (unsigned char)rd(io, base + LCR);
    if (p->lcr & LCR_DLAB) return TWPORT_DLAB;
    if (rd(io, base + IER) || (rd(io, base + LSR) & LSR_IDLE) != LSR_IDLE ||
        !io->line_free(io->ctx, s->irq)) return TWPORT_IN_USE;
    p->divisor = (unsigned short)read_divisor(io, base, p->lcr);
    p->mcr = (unsigned char)rd(io, base + MCR);
    p->scratch = (unsigned char)rd(io, base + SCR);
    p->fifo = (unsigned char)((rd(io, base + IIR) & 0xC0) == 0xC0);
    for (i = 0; i < 2; ++i) {
        unsigned pattern = i ? 0xAA : 0x55;
        wr(io, base + SCR, pattern);
        if (rd(io, base + SCR) != pattern) {
            wr(io, base + SCR, p->scratch);
            return TWPORT_ABSENT;
        }
    }
    wr(io, base + SCR, p->scratch);
    wr(io, base + FCR, FIFO_ON);
    if ((rd(io, base + IIR) & 0xC0) != 0xC0) {
        wr(io, base + FCR, p->fifo ? 0x01 : 0x00);
        return TWPORT_NOT_16550;
    }
    if (io->line_open(io->ctx, s->irq, base)) {
        restore(p, io);
        return TWPORT_IN_USE;
    }
    wr(io, base + MCR, p->mcr | MCR_OUT2);
    /* An interrupt before the port can raise one proves nothing. */
    i = !io->line_fired(io->ctx);
    if (i) {
        wr(io, base + IER, IER_TX);
        start = io->ms(io->ctx);
        while (!io->line_fired(io->ctx) && io->ms(io->ctx) - start < IRQ_WAIT_MS &&
               ++spins < IRQ_WAIT_SPINS) ;
        wr(io, base + IER, 0);
    }
    if (!i || !io->line_fired(io->ctx)) {
        io->line_close(io->ctx, s->irq);
        restore(p, io);
        return TWPORT_NO_IRQ;
    }
    p->set_divisor = (unsigned short)(115200UL / s->baud);
    p->set_lcr = LCR_8N1;
    p->set_mcr = MCR_ON;
    p->set_ier = IER_RX;
    write_divisor(io, base, p->set_lcr, p->set_divisor);
    wr(io, base + FCR, FIFO_ON);
    wr(io, base + MCR, p->set_mcr);
    p->open = 1;
    wr(io, base + IER, p->set_ier);
    return TWPORT_OK;
}

void twport_release(struct twport *p, const struct twport_io *io)
{
    /* Another owner's port and line are left alone. */
    if (!p->open || twport_lost(p, io)) return;
    wr(io, p->base + IER, 0);
    io->line_close(io->ctx, p->irq);
    restore(p, io);
    p->open = 0;
}

int twport_lost(struct twport *p, const struct twport_io *io)
{
    if (!p->open) return 0;
    if (rd(io, p->base + LCR) == p->set_lcr && rd(io, p->base + IER) == p->set_ier &&
        rd(io, p->base + MCR) == p->set_mcr &&
        read_divisor(io, p->base, p->set_lcr) == p->set_divisor) return 0;
    p->open = 0;
    return 1;
}

void twfeed_init(struct twfeed *f, int proto)
{
    tw_ser_init(&f->ser, proto);
    f->last_byte = 0;
    f->since = 0;
    f->owed = 0;
    f->down = 0;
}

static void position(const struct tw_frame *frame, const struct twfeed *f, struct twfeed_out *out)
{
    if (frame->n) {
        out->x = frame->c[0].x;
        out->y = frame->c[0].y;
        out->down = (unsigned char)((frame->c[0].flags & TW_CF_TIP) != 0);
    } else {
        out->x = f->ser.x;
        out->y = f->ser.y;
        out->down = 0;
    }
}

int twfeed_fault(struct twfeed *f, struct twfeed_out *out)
{
    int release = f->down;

    out->x = f->ser.x;
    out->y = f->ser.y;
    out->down = 0;
    tw_ser_init(&f->ser, f->ser.proto);
    f->owed = OWED_REPORTS;
    f->down = 0;
    return release;
}

int twfeed_byte(struct twfeed *f, unsigned char byte, int line_error, unsigned long now,
                struct twfeed_out *out)
{
    struct tw_frame frame;

    /* since: the last report, or where the bytes now arriving began */
    if (now - f->last_byte >= REPORT_MS || (!f->ser.n && !f->down)) f->since = now;
    f->last_byte = now;
    if (line_error) return twfeed_fault(f, out);
    if (!tw_ser_byte(&f->ser, byte, &frame)) return 0;
    f->since = now;
    if (f->owed) {
        --f->owed;
        return 0;
    }
    position(&frame, f, out);
    f->down = out->down;
    return 1;
}

int twfeed_tick(struct twfeed *f, unsigned long now, struct twfeed_out *out)
{
    struct tw_frame frame;

    if (now - f->since < REPORT_MS) return 0;
    if (f->ser.n) return twfeed_fault(f, out);
    if (!f->down) return 0;
    if (!tw_ser_quiet_lift(f->ser.proto)) {
        /* Bytes that never make a report would hold the button for good. */
        if (now - f->since >= JUNK_MS && now - f->last_byte < REPORT_MS)
            return twfeed_fault(f, out);
        return now - f->last_byte >= SILENT_MS ? twfeed_fault(f, out) : 0;
    }
    if (!tw_ser_idle(&f->ser, &frame)) return 0;
    position(&frame, f, out);
    f->down = out->down;
    return 1;
}
