/* comumodel.c - the UART register model (design record 0016, step 7a).
   Written new in rdc-usb-dos; test code. The two builds run this model
   and require every altered copy of rdcucomu.c from comualter.py to fail. */
#include <stdio.h>
#include <string.h>
#include "rdcucomu.h"
#include "rdcucomq.c"
#include "rdcucomu.c"

#define BASE 0x3F8

#include "comuart.h"

static struct uart hw;
static struct rdcu_ur ur;
static struct rdcu_cq cq;
static struct rdcu_cq_dcb dcb;
static char rxq[64], txq[64];
static unsigned checks, failures;
static unsigned long now;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("comumodel: FAIL %s\n", what);
    }
}

static void fresh(unsigned type, unsigned rxsize)
{
    memset(&hw, 0, sizeof hw);
    memset(&ur, 0, sizeof ur);
    memset(&dcb, 0, sizeof dcb);
    hw.base = BASE;
    hw.type = type;
    hw.lcr = 0x9A;
    hw.mcr = 0x15;
    hw.divisor = 0x267;
    hw.scratch = 0x43;
    hw.msr = 0xB0;
    ur.base = BASE;
    ur.irq = 4;
    ur.cq = &cq;
    ur.io.inb = inb_model;
    ur.io.outb = outb_model;
    ur.io.ctx = &hw;
    rdcu_cq_init(&cq);
    rdcu_cq_setque(&cq, rxq, rxsize, txq, sizeof txq);
    dcb.BaudRate = 9600;
    dcb.ByteSize = 8;
    dcb.fBinary = 1;
    dcb.XonChar = 0x11;
    dcb.XoffChar = 0x13;
    dcb.XonLim = 1;
    dcb.XoffLim = 1;
    now = 1000;
}

static unsigned probe(void)
{
    unsigned saved_mask = hw.pic_masked;
    unsigned type;

    hw.pic_masked = 1;
    type = rdcu_ur_probe(&ur);
    hw.pic_masked = saved_mask;
    return type;
}

static void open_port(unsigned type, unsigned rxsize, int fifo)
{
    fresh(type, rxsize);
    check(probe() == type, "probed expected UART");
    check(rdcu_ur_open(&ur, &dcb, fifo, now) == 0, "opened UART");
}

static void inject(unsigned char byte, unsigned char err)
{
    unsigned put;

    hw.timeout = 0;
    if (hw.rx_count == capacity(&hw)) {
        hw.overrun = 2;
        return;
    }
    put = (hw.rx_head + hw.rx_count) & 15;
    hw.rx[put] = byte;
    hw.errors[put] = err;
    hw.rx_count++;
}

static void complete_tx(void)
{
    hw.tx_holding = 0;
    if ((hw.ier & 2) && !hw.lose_tx)
        hw.thre_irq = 1;
}

static void modem_lines(unsigned msr)
{
    unsigned changed = (hw.msr ^ msr) >> 4;

    hw.modem_irq |= (changed & 3) | (changed & 8) |
                   ((hw.msr & ~msr & 0x40) >> 4);
    hw.msr = msr;
}

static int read_byte(void)
{
    unsigned char ch;

    return rdcu_cq_rec(&cq, &ch) == 1 ? ch : -1;
}

static void idle_ports(void)
{
    fresh(RDCU_UR_16550A, sizeof rxq);
    hw.mcr |= UR_MCR_OUT2;
    check(rdcu_ur_idle(&ur), "OUT2 with IER disabled is idle");
    check(hw.lcr == 0x9A && hw.mcr == 0x1D && !hw.out2_falls &&
          hw.divisor == 0x267, "idle check restores LCR and leaves MCR and divisor alone");

    hw.ier = UR_IER_BASE;
    check(!rdcu_ur_idle(&ur), "OUT2 with IER enabled is busy");
    check(hw.ier == UR_IER_BASE && hw.lcr == 0x9A && hw.mcr == 0x1D &&
          !hw.out2_falls, "busy check restores LCR and leaves IER and MCR alone");

    hw.ier = 0x01;
    check(!rdcu_ur_idle(&ur), "receive data interrupt enable alone makes the UART busy");
    hw.ier = 0x02;
    check(!rdcu_ur_idle(&ur), "THRE interrupt enable alone makes the UART busy");

    hw.mcr &= ~UR_MCR_OUT2;
    hw.ier = UR_IER_BASE;
    check(!rdcu_ur_idle(&ur), "IER enabled with OUT2 clear is busy");
    hw.ier = 0x04;
    check(!rdcu_ur_idle(&ur), "line status interrupt enable alone makes the UART busy");
    hw.ier = 0x08;
    check(!rdcu_ur_idle(&ur), "modem status interrupt enable alone makes the UART busy");
    hw.ier = 0;
    check(rdcu_ur_idle(&ur), "IER disabled with OUT2 clear is idle");
    hw.ier = 0x80;
    check(rdcu_ur_idle(&ur), "an IER bit outside the enable mask does not make the UART busy");
}

static void probe_ports(void)
{
    unsigned type;

    for (type = RDCU_UR_8250; type <= RDCU_UR_16550A; type++) {
        fresh(type, sizeof rxq);
        if (type != RDCU_UR_8250)
            hw.ier = 7;
        check(probe() == type && ur.type == type,
              "scratch and FIFO identify the UART");
        check(hw.lcr == 0x9A && hw.divisor == 0x267 && hw.mcr == 0x15 &&
              hw.ier == (type == RDCU_UR_8250 ? 0u : 7u) &&
              hw.scratch == 0x43 && hw.fifo == 0,
              "probe restores the original registers");
        check(hw.bad_port == 0 && hw.busy_fcr == 0,
              "probe uses the configured base and masks the chip for FIFO testing");
    }

    fresh(RDCU_UR_16550A, sizeof rxq);
    hw.fifo = 1;
    hw.fcr = 0x41;
    check(probe() == RDCU_UR_16550A && hw.fifo_writes == 0 &&
          hw.fcr == 0x41, "probe preserves an enabled FIFO");

    fresh(RDCU_UR_16550A, sizeof rxq);
    ur.base = 0;
    check(probe() == RDCU_UR_NONE && hw.accesses == 0,
          "base zero makes no access");
    check(rdcu_ur_open(&ur, &dcb, 1, now) == RDCU_CQ_IE_HARDWARE &&
          hw.accesses == 0, "open refuses an absent UART");
    check(rdcu_ur_isr(&ur, now) == 0 && hw.accesses == 0,
          "a closed UART never claims an interrupt");

    fresh(RDCU_UR_16550A, sizeof rxq);
    ur.base = 0xFFF9u;
    check(probe() == RDCU_UR_NONE && hw.accesses == 0,
          "probe rejects a register window that would wrap a 16-bit port");

    fresh(RDCU_UR_NONE, sizeof rxq);
    check(probe() == RDCU_UR_NONE && hw.lcr_writes == 0,
          "floating port rejected before writes");

    fresh(RDCU_UR_16450, sizeof rxq);
    hw.bad_lcr = 1;
    check(probe() == RDCU_UR_NONE,
          "port with a stuck LCR is absent");

    fresh(RDCU_UR_8250, sizeof rxq);
    hw.bad_ier = 1;
    check(probe() == RDCU_UR_NONE,
          "port with neither scratch nor IER readback is absent");
    fresh(RDCU_UR_16450, sizeof rxq);
    hw.bad_ier = 1;
    check(probe() == RDCU_UR_NONE,
          "a scratch register alone cannot make a stuck IER usable");

    fresh(RDCU_UR_8250, sizeof rxq);
    hw.mcr = 0x0B;
    check(probe() == RDCU_UR_8250 && hw.mcr == 0x0B,
          "IER readback gates and restores OUT2");
    check(hw.out2_falls == 1 && hw.irq_edges == 1 &&
          hw.masked_irq_edges == 1 && !hw.pic_masked,
          "the modeled falling OUT2 edge signals one IRQ in the masked window");

    fresh(RDCU_UR_16450, sizeof rxq);
    hw.lcr = 0xFF;
    hw.mcr = 0x0B;
    hw.ier = 4;
    hw.lone_error = 2;
    hw.modem_irq = 1;
    check(probe() == RDCU_UR_16450 && hw.lone_error == 2 &&
          hw.modem_irq == 1, "probe leaves pending line and modem status alone");
    check(hw.busy_out2_falls == 0, "probe disables IER before dropping OUT2");
    check(hw.ier_at_out2_rise == 4 && hw.lcr_at_out2_rise == 0xFF,
          "probe restores IER and LCR before restoring MCR");
    check(hw.irq_edges == 2 && hw.masked_irq_edges == 2 &&
          irq_id(&hw) == UR_IIR_LINE && hw.mcr == 0x0B && hw.lcr == 0xFF,
          "OUT2 fall and restored pending interrupt both occur while masked");

    fresh(RDCU_UR_16450, sizeof rxq);
    hw.mcr = 0x0B;
    hw.ier = 4;
    hw.lone_error = 2;
    hw.bad_ier = 1;
    check(probe() == RDCU_UR_NONE && hw.mcr == 0x0B &&
          hw.irq_edges == 0 && hw.ier == 4 && hw.lcr == 0x9A,
          "probe leaves OUT2 alone when IER cannot be disabled");
}

static void open_close(void)
{
    unsigned before;

    fresh(RDCU_UR_16550A, sizeof rxq);
    hw.ier = 0x0B;
    hw.fifo = 1;
    hw.fcr = 0x41;
    check(probe() == RDCU_UR_16550A, "open sees a probed 16550A");
    before = hw.accesses;
    dcb.ByteSize = 4;
    check(rdcu_ur_open(&ur, &dcb, 1, now) == RDCU_CQ_IE_BYTESIZE &&
          hw.accesses == before, "invalid open leaves registers alone");
    dcb.ByteSize = 5;
    dcb.StopBits = 2;
    check(rdcu_ur_open(&ur, &dcb, 1, now) == RDCU_CQ_IE_DEFAULT &&
          hw.accesses == before, "open rejects two stop bits with five-bit words");
    dcb.ByteSize = 8;
    dcb.StopBits = 0;
    ur.irq = 16;
    check(rdcu_ur_open(&ur, &dcb, 1, now) == RDCU_CQ_IE_HARDWARE &&
          hw.accesses == before, "invalid IRQ leaves registers alone");
    ur.irq = 4;
    rdcu_cq_setque(&cq, rxq, sizeof rxq, txq, 0);
    check(rdcu_ur_open(&ur, &dcb, 1, now) == RDCU_CQ_IE_MEMORY &&
          hw.accesses == before, "open without a transmit queue leaves UART alone");
    rdcu_cq_setque(&cq, 0, sizeof rxq, txq, sizeof txq);
    check(rdcu_ur_open(&ur, &dcb, 1, now) == RDCU_CQ_IE_MEMORY &&
          hw.accesses == before, "open without receive storage leaves UART alone");
    rdcu_cq_setque(&cq, rxq, sizeof rxq, txq, sizeof txq);
    inject('r', 4);
    hw.timeout = 1;
    hw.tx_holding = 1;
    check(rdcu_ur_open(&ur, &dcb, 1, now) == 0, "valid open");
    check(hw.rx_count == 0 && !hw.timeout && hw.tx_holding == 0,
          "FIFO reset clears pending data and receive timeout");
    check(hw.ier == 0x0D && hw.lcr == 3 && hw.mcr == 0x0F &&
          hw.divisor == 12, "open applies line settings and raises OUT2");
    check(hw.fifo && hw.fcr == 0xC1 && hw.fifo_clears == 1,
          "open enables and clears FIFOs with the 14-byte trigger");
    before = hw.accesses;
    check(rdcu_ur_open(&ur, &dcb, 1, now) == RDCU_CQ_IE_OPEN &&
          hw.accesses == before, "second open cannot replace saved state");

    rdcu_ur_close(&ur);
    check(hw.ier == 0x0B && hw.lcr == 0x9A && hw.mcr == 0x15 &&
          hw.divisor == 0x267, "close restores IER, DLAB, LCR, MCR and divisor");
    check(hw.fifo && hw.fcr == 0xC1, "close restores an enabled FIFO");
    check(hw.busy_dlab == 0 && hw.busy_fcr == 0 && hw.bad_port == 0,
          "divisor and FIFO writes take place with chip interrupts off");
    before = hw.accesses;
    rdcu_ur_close(&ur);
    rdcu_ur_kick(&ur, now);
    rdcu_ur_tick(&ur, now);
    check(rdcu_ur_ext(&ur, RDCU_CQ_SETRTS, now) == RDCU_CQ_IE_NOPEN &&
          rdcu_ur_break(&ur, 1, now) == RDCU_CQ_IE_NOPEN &&
          rdcu_ur_setdcb(&ur, &dcb, now) == RDCU_CQ_IE_NOPEN &&
          hw.accesses == before, "closed port ignores hardware requests");

    open_port(RDCU_UR_16550A, sizeof rxq, 1);
    rdcu_ur_close(&ur);
    check(!hw.fifo, "close restores a disabled FIFO");
    open_port(RDCU_UR_16550A, sizeof rxq, 0);
    check(!hw.fifo && ur.depth == 1, "FIFO override selects byte mode");
    inject('d', 0);
    check(rdcu_ur_isr(&ur, now) == 1 && read_byte() == 'd',
          "one received byte interrupts immediately with FIFO disabled");
    fresh(RDCU_UR_16550, sizeof rxq);
    hw.fifo = 1;
    hw.fcr = 0x41;
    check(probe() == RDCU_UR_16550 && hw.fifo_writes == 0,
          "probe recognizes an enabled original 16550 without writing FCR");
    check(rdcu_ur_open(&ur, &dcb, 1, now) == 0 &&
          !hw.fifo && ur.depth == 1, "open disables the original 16550 FIFO");
    rdcu_ur_close(&ur);
    check(hw.fifo, "close restores the original 16550's prior FIFO enable");
}

static void line_settings(void)
{
    static const unsigned divisors[] = {
        1047, 384, 192, 96, 48, 24, 12, 9,
        6, 0, 0, 3, 0, 0, 0, 2
    };
    static const unsigned parity[] = {0, 8, 24, 40, 56};
    unsigned i, before;

    open_port(RDCU_UR_16450, sizeof rxq, 0);
    for (i = 0; i < sizeof divisors / sizeof divisors[0]; i++) {
        dcb.BaudRate = (unsigned short)(0xFF10 + i);
        before = hw.accesses;
        if (divisors[i])
            check(rdcu_ur_setdcb(&ur, &dcb, now) == 0 &&
                  hw.divisor == divisors[i],
                  "indexed baud uses Windows' divisor");
        else
            check(rdcu_ur_setdcb(&ur, &dcb, now) == RDCU_CQ_IE_BAUDRATE &&
                  hw.accesses == before, "reserved indexed baud is refused");
    }
    before = hw.accesses;
    dcb.BaudRate = 0xFF23;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == RDCU_CQ_IE_BAUDRATE &&
          hw.accesses == before && cq.dcb.BaudRate == 0xFF1F,
          "unavailable baud changes neither queue nor registers");
    dcb.BaudRate = 2;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == RDCU_CQ_IE_BAUDRATE,
          "numeric rate below the queue's minimum refused");
    dcb.BaudRate = 3;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == 0 && hw.divisor == 38400,
          "lowest numeric rate uses the full divisor");
    dcb.BaudRate = 110;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == 0 && hw.divisor == 1047,
          "numeric rate uses integer division");
    dcb.BaudRate = 57601;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == 0 && hw.divisor == 1,
          "integer division above the half-clock numerator");
    dcb.BaudRate = 11520;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == 0 && hw.divisor == 10,
          "numeric rate at an exact divisor");
    dcb.BaudRate = 38400;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == 0 && hw.divisor == 3,
          "numeric rate includes the remainder's quotient bit");

    for (i = 0; i < sizeof parity / sizeof parity[0]; i++) {
        dcb.ByteSize = (unsigned char)(5 + i % 4);
        dcb.Parity = (unsigned char)i;
        check(rdcu_ur_setdcb(&ur, &dcb, now) == 0 &&
              hw.lcr == (i % 4 | parity[i]),
              "all word sizes and parity encodings");
    }
    dcb.StopBits = 1;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == 0 && hw.lcr == 0x3C,
          "five-bit words accept and enable 1.5 stop bits");
    before = hw.accesses;
    dcb.StopBits = 2;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == RDCU_CQ_IE_DEFAULT &&
          hw.accesses == before && cq.dcb.StopBits == 1,
          "a UART cannot send two stop bits with five-bit words");
    dcb.StopBits = 1;
    dcb.ByteSize = 8;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == rdcu_cq_dcbcheck(&dcb, 0) &&
          hw.accesses == before && cq.dcb.ByteSize == 5,
          "1.5 stop bits with eight-bit words leave both states intact");
    dcb.StopBits = 2;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == 0 && hw.lcr == 0x3F &&
          hw.ier == 0x0D && hw.busy_dlab == 0, "two stop bits and restored IER");
}

static void win30_settings(void)
{
    static const unsigned short invalid[] = {
        0, 1, 19201, 57600, 0xFF0F, 0xFF10, 0xFF11, 0xFF12, 0xFF13, 0xFF14,
        0xFF15, 0xFF16, 0xFF17, 0xFF18, 0xFF1B, 0xFF1F
    };
    unsigned i, before;

    fresh(RDCU_UR_16450, sizeof rxq);
    ur.win30 = 1;
    check(probe() == RDCU_UR_16450, "probe 3.0 UART");
    dcb.BaudRate = 2;
    dcb.ByteSize = 5;
    dcb.StopBits = 2;
    check(rdcu_ur_open(&ur, &dcb, 0, now) == 0 &&
          cq.dcb.BaudRate == 2 && hw.divisor == 57600 &&
          cq.dcb.ByteSize == 5 && cq.dcb.StopBits == 2 && hw.lcr == UR_LCR_STOP,
          "3.0 open retains 2 baud and the five-bit two-stop-bit request");
    dcb.BaudRate = 19200;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == 0 &&
          cq.dcb.BaudRate == 19200 && hw.divisor == 6,
          "3.0 set accepts the upper numeric limit");
    before = hw.accesses;
    for (i = 0; i < sizeof invalid / sizeof invalid[0]; i++) {
        dcb.BaudRate = invalid[i];
        check(rdcu_ur_setdcb(&ur, &dcb, now) == RDCU_CQ_IE_BAUDRATE &&
              cq.dcb.BaudRate == 19200 && hw.accesses == before,
              "3.0 rejects an out-of-range or indexed rate without applying it");
    }
    dcb.BaudRate = 2;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == 0 &&
          cq.dcb.BaudRate == 2 && hw.divisor == 57600,
          "3.0 live set retains the minimum rate");
    rdcu_ur_pause(&ur, 0);
    hw.divisor = 123;
    hw.lcr = 0x83;
    rdcu_ur_resume(&ur, now);
    check(hw.divisor == 57600 && hw.lcr == UR_LCR_STOP,
          "3.0 resume restores the minimum rate and five-bit framing");
}

static void errors(void)
{
    static const unsigned ce[] = {RDCU_CQ_CE_RXPARITY, RDCU_CQ_CE_FRAME,
                                  RDCU_CQ_CE_BREAK};
    unsigned i;

    open_port(RDCU_UR_16550A, sizeof rxq, 1);
    dcb.Parity = 2;
    dcb.fParity = 1;
    dcb.fPeChar = 1;
    dcb.PeChar = '?';
    rdcu_ur_setdcb(&ur, &dcb, now);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_BREAK | RDCU_CQ_EV_ERR);
    for (i = 0; i < sizeof ce / sizeof ce[0]; i++) {
        inject('A', 0);
        inject(i == 2 ? 0 : 'B', (unsigned char)(4u << i));
        inject('C', 0);
        hw.timeout = 1;
        check(rdcu_ur_isr(&ur, now) == 1, "receiver interrupt serviced");
        check(rdcu_cq_status(&cq, 0) == ce[i], "line error mapped to CE bit");
        check(read_byte() == 'A' && read_byte() == (i == 0 ? '?' :
              i == 1 ? 'B' : 0) && read_byte() == 'C' && read_byte() == -1,
              "line error stays with the offending byte");
    }
    check(rdcu_cq_cevtget(&cq, 0xFFFF) ==
          (RDCU_CQ_EV_BREAK | RDCU_CQ_EV_ERR), "break and error events");
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_RXCHAR | RDCU_CQ_EV_RXFLAG |
                     RDCU_CQ_EV_BREAK | RDCU_CQ_EV_ERR);
    hw.lone_error = 0x10;
    i = hw.rbr_reads;
    check(rdcu_ur_isr(&ur, now) == 1 && hw.rbr_reads == i &&
          rdcu_cq_status(&cq, 0) == RDCU_CQ_CE_BREAK && read_byte() == -1 &&
          rdcu_cq_cevtget(&cq, 0xFFFF) == (RDCU_CQ_EV_BREAK | RDCU_CQ_EV_ERR),
          "line status without DR reports only error and break events");

    open_port(RDCU_UR_8250, 1, 0);
    inject('a', 0);
    inject('x', 0);
    check(rdcu_ur_isr(&ur, now) == 1 && hw.order[0] == 6 &&
          rdcu_cq_status(&cq, 0) == RDCU_CQ_CE_OVERRUN && read_byte() == 'a',
          "hardware overrun reports CE_OVERRUN with the retained byte");
    inject('b', 0);
    rdcu_ur_isr(&ur, now);
    inject('c', 0);
    rdcu_ur_isr(&ur, now);
    check(rdcu_cq_status(&cq, 0) == RDCU_CQ_CE_RXOVER && read_byte() == 'b',
          "queue overrun reports CE_RXOVER and retains the older byte");

    open_port(RDCU_UR_16450, sizeof rxq, 0);
    dcb.Parity = 2;
    dcb.fParity = 1;
    rdcu_ur_setdcb(&ur, &dcb, now);
    inject('e', 4);
    rdcu_cq_tx(&cq, 'T');
    rdcu_ur_kick(&ur, now);
    check(rdcu_cq_status(&cq, 0) == RDCU_CQ_CE_RXPARITY &&
          read_byte() == 'e' && hw.sent[0] == 'T',
          "THRE polling preserves an error and its byte");
}

static void interrupt_order(void)
{
    unsigned i;

    open_port(RDCU_UR_16550A, sizeof rxq, 1);
    check(rdcu_ur_isr(&ur, now) == 0, "idle FIFO IIR does not claim shared IRQ");
    rdcu_cq_tx(&cq, 'a');
    rdcu_cq_tx(&cq, 'b');
    /* A busy transmitter lets kick arm IER without taking either byte. */
    hw.tx_holding = 1;
    rdcu_ur_kick(&ur, now);
    complete_tx();
    for (i = 0; i < 16; i++)
        inject((unsigned char)('A' + i), i == 0 ? 8 : 0);
    modem_lines(0x20);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_CTS | RDCU_CQ_EV_DSR | RDCU_CQ_EV_RLSD);
    check(rdcu_ur_isr(&ur, now) == 1 && hw.order_count == 3 &&
          hw.order[0] == 6 && hw.order[1] == 2 && hw.order[2] == 0,
          "line status before THRE and modem when all are pending");
    check(hw.rx_count == 0 && hw.rbr_reads == 16 && hw.tx_count == 2 &&
          hw.sent[0] == 'a' && hw.sent[1] == 'b',
          "one ISR drains the RX FIFO then sends in queue order");
    check(rdcu_cq_status(&cq, 0) == RDCU_CQ_CE_FRAME &&
          rdcu_cq_cevtget(&cq, 0xFFFF) == (RDCU_CQ_EV_CTS | RDCU_CQ_EV_RLSD),
          "modem edges and line status reach the queue");

    modem_lines(0);
    check(rdcu_ur_isr(&ur, now) == 1 &&
          rdcu_cq_cevtget(&cq, 0xFFFF) == RDCU_CQ_EV_DSR,
          "DSR edge is distinct from CTS and RLSD");

    hw.order_count = 0;
    inject('q', 0);
    check(rdcu_ur_isr(&ur, now) == 0, "below trigger waits for RX timeout");
    hw.timeout = 1;
    modem_lines(0x10);
    check(rdcu_ur_isr(&ur, now) == 1 && hw.order_count == 2 &&
          hw.order[0] == 12 && hw.order[1] == 0,
          "character timeout drains receive data before modem status");
    check(hw.rx_count == 0 && hw.rbr_reads == 17, "timeout read its byte");
    inject('q', 0);
    hw.timeout = 1;
    inject('s', 0);
    check(rdcu_ur_isr(&ur, now) == 0,
          "a new receive byte restarts a pending character timeout");

    hw.order_count = 0;
    for (i = 0; i < 12; i++)
        inject('x', 0);
    rdcu_cq_tx(&cq, 'c');
    rdcu_ur_kick(&ur, now);
    complete_tx();
    check(rdcu_ur_isr(&ur, now) == 1 && hw.order_count == 2 &&
          hw.order[0] == 4 && hw.order[1] == 2 && hw.sent[2] == 'c',
          "RX trigger beats THRE for clean data");

    i = hw.iir_reads;
    hw.stuck = 1;
    check(rdcu_ur_isr(&ur, now) == 1 && hw.iir_reads - i == 64,
          "stuck IIR is bounded to 64 passes");
    hw.stuck = 0;
    hw.streaming = 1;
    i = hw.rbr_reads;
    check(rdcu_ur_isr(&ur, now) == 1 && hw.rbr_reads - i == 64 * 16 &&
          hw.max_rx_pass == 16, "continuous receive is bounded at both levels");

    /* A level still asserted at EOI need not produce another PIC edge. */
    hw.streaming = 0;
    for (i = 0; i < 14; i++)
        inject('r', 0);
    rdcu_ur_tick(&ur, ++now);
    check(hw.rx_count == 0, "tick services receive left pending at the ISR budget");
    i = hw.iir_reads;
    rdcu_ur_tick(&ur, ++now);
    check(hw.iir_reads == i, "tick stops retrying after the UART goes idle");
}

static void transmit(void)
{
    unsigned type, i;

    for (type = RDCU_UR_8250; type <= RDCU_UR_16550A; type++) {
        open_port(type, sizeof rxq, 1);
        hw.tx_holding = 1;
        for (i = 0; i < 17; i++)
            rdcu_cq_tx(&cq, (unsigned char)i);
        rdcu_ur_kick(&ur, now);
        check(hw.tx_count == 0 && (hw.ier & 2), "kick arms TX on busy THR");
        complete_tx();
        check(rdcu_ur_isr(&ur, now) == 1 &&
              hw.tx_count == (type == RDCU_UR_16550A ? 16u : 1u) &&
              hw.tx_overfill == 0 && (hw.ier & 2),
              "THRE fills only the usable holding register or FIFO");
        while (hw.tx_count < 17 && (hw.ier & 2)) {
            unsigned sent = hw.tx_count;

            complete_tx();
            rdcu_ur_isr(&ur, now);
            if (hw.tx_count == sent)
                break;
        }
        check(hw.tx_count == 17 && !(hw.ier & 2) && hw.tx_overfill == 0,
              "THRE disabled on empty queue");
        complete_tx();
        check(rdcu_ur_isr(&ur, now) == 0, "empty transmitter causes no IRQ");
        rdcu_cq_tx(&cq, 'z');
        rdcu_ur_kick(&ur, now);
        check(hw.tx_count == 18 && hw.sent[17] == 'z',
              "kick restarts drained transmitter");
    }

    open_port(RDCU_UR_8250, sizeof rxq, 0);
    hw.lose_tx = 1;
    hw.tx_holding = 1;
    rdcu_cq_tx(&cq, 'x');
    rdcu_cq_tx(&cq, 'y');
    rdcu_ur_kick(&ur, now);
    complete_tx();
    check((hw.ier & 2) && rdcu_ur_isr(&ur, now) == 0 && hw.tx_count == 0,
          "8250 lost THRE: no pending IIR despite ready THR");
    rdcu_ur_tick(&ur, ++now);
    check(hw.tx_count == 1 && hw.sent[0] == 'x' && (hw.ier & 2),
          "tick recovers a lost THRE without dropping the next byte");
    complete_tx();
    rdcu_ur_kick(&ur, now);
    check(hw.tx_count == 2 && hw.sent[1] == 'y' && !(hw.ier & 2),
          "kick also recovers an armed but lost THRE");

    open_port(RDCU_UR_16550A, sizeof rxq, 0);
    hw.tx_holding = 1;
    rdcu_cq_tx(&cq, 'd');
    rdcu_cq_tx(&cq, 'e');
    rdcu_ur_kick(&ur, now);
    complete_tx();
    check(rdcu_ur_isr(&ur, now) == 1 && hw.tx_count == 1 &&
          hw.tx_overfill == 0, "disabled 16550A FIFO transmits one byte");
}

static void controls(void)
{
    open_port(RDCU_UR_16450, sizeof rxq, 0);
    check(rdcu_ur_ext(&ur, RDCU_CQ_CLRRTS, now) == 0 && hw.mcr == 13,
          "CLRRTS lowers RTS and keeps OUT2");
    check(rdcu_ur_ext(&ur, RDCU_CQ_CLRDTR, now) == 0 && hw.mcr == 12,
          "CLRDTR lowers DTR and keeps OUT2");
    check(rdcu_ur_ext(&ur, RDCU_CQ_SETRTS, now) == 0 && hw.mcr == 14,
          "SETRTS raises RTS and keeps OUT2");
    check(rdcu_ur_ext(&ur, RDCU_CQ_SETDTR, now) == 0 && hw.mcr == 15,
          "SETDTR raises DTR and keeps OUT2");

    check(rdcu_ur_break(&ur, 1, now) == 0 && hw.lcr == 0x43,
          "set break preserves the frame");
    rdcu_cq_tx(&cq, 'b');
    rdcu_ur_kick(&ur, now);
    check(hw.tx_count == 0, "break holds the queued byte");
    dcb.ByteSize = 7;
    check(rdcu_ur_setdcb(&ur, &dcb, now) == 0 && hw.lcr == 0x42,
          "setting the DCB while in break preserves break");
    check(rdcu_ur_break(&ur, 0, now) == 0 && hw.lcr == 2 &&
          hw.tx_count == 1 && hw.sent[0] == 'b', "clear break restarts output");
    complete_tx();
    rdcu_ur_break(&ur, 1, now);
    rdcu_ur_close(&ur);
    check(rdcu_ur_open(&ur, &dcb, 0, now) == 0, "reopen after closing in break");
    rdcu_cq_tx(&cq, 'n');
    rdcu_ur_kick(&ur, now);
    check(!(hw.lcr & 0x40) && hw.tx_count == 2 && hw.sent[1] == 'n',
          "a closed session's break cannot hold output after reopening");

    open_port(RDCU_UR_16450, sizeof rxq, 0);
    modem_lines(0xA0);
    dcb.CtsTimeout = 10;
    dcb.fOutxCtsFlow = 1;
    rdcu_ur_setdcb(&ur, &dcb, now);
    rdcu_ur_isr(&ur, now);
    rdcu_cq_tx(&cq, 'h');
    rdcu_ur_kick(&ur, now);
    check(hw.tx_count == 0 && !(hw.ier & 2), "low CTS holds the byte");
    now += 10;
    rdcu_ur_tick(&ur, now);
    check(rdcu_cq_status(&cq, 0) == RDCU_CQ_CE_CTSTO && hw.tx_count == 0,
          "tick reports queue timeout and respects the CTS hold");
    modem_lines(0xB0);
    check(rdcu_ur_isr(&ur, now) == 1 && hw.tx_count == 1 &&
          hw.sent[0] == 'h', "modem interrupt releases held output");

    open_port(RDCU_UR_8250, sizeof rxq, 0);
    dcb.CtsTimeout = 10;
    modem_lines(0xA0);
    rdcu_ur_isr(&ur, now);
    rdcu_ur_setdcb(&ur, &dcb, now);
    rdcu_cq_tx(&cq, 't');
    modem_lines(0xB0);
    modem_lines(0xA0);
    now += 10;
    rdcu_ur_tick(&ur, now);
    check(rdcu_cq_status(&cq, 0) == 0 && hw.tx_count == 0,
          "a latched CTS pulse restarts the hold timer");
    modem_lines(0xB0);
    now += 10;
    rdcu_ur_tick(&ur, now);
    check(rdcu_cq_status(&cq, 0) == 0 && hw.tx_count == 1 && hw.sent[0] == 't',
          "timer observes pending CTS release before declaring a time-out");

    open_port(RDCU_UR_16550A, sizeof rxq, 1);
    dcb.fOutxCtsFlow = 1;
    rdcu_ur_setdcb(&ur, &dcb, now);
    rdcu_cq_cevt(&cq, RDCU_CQ_EV_CTS | RDCU_CQ_EV_DSR | RDCU_CQ_EV_RLSD);
    hw.tx_holding = 1;
    rdcu_cq_tx(&cq, 'm');
    rdcu_ur_kick(&ur, now);
    modem_lines(0x80);
    modem_lines(0xA0);
    complete_tx();
    check(rdcu_ur_isr(&ur, now) == 1 && hw.order[0] == 2 &&
          hw.tx_count == 0 && cq.txcount == 1 && !(hw.ier & 2),
          "THRE observes a simultaneous CTS drop before sending");
    check(rdcu_cq_cevtget(&cq, 0xFFFF) == (RDCU_CQ_EV_CTS | RDCU_CQ_EV_DSR),
          "MSR sampling retains latched edges even after a line returns");
    modem_lines(0x30);
    rdcu_ur_kick(&ur, now);
    check(rdcu_ur_isr(&ur, now) == 1 && hw.tx_count == 1 &&
          hw.sent[0] == 'm' && rdcu_cq_cevtget(&cq, 0xFFFF) ==
          (RDCU_CQ_EV_CTS | RDCU_CQ_EV_RLSD),
          "modem release transmits the retained byte and reports DCD");

    open_port(RDCU_UR_16450, sizeof rxq, 0);
    dcb.fOutxDsrFlow = 1;
    dcb.DsrTimeout = dcb.RlsTimeout = 10;
    rdcu_ur_setdcb(&ur, &dcb, now);
    rdcu_cq_tx(&cq, 'd');
    rdcu_ur_kick(&ur, now);
    check(hw.tx_count == 1 && hw.sent[0] == 'd',
          "high DSR and DCD permit output");
    complete_tx();
    modem_lines(0x10);
    rdcu_ur_isr(&ur, now);
    rdcu_cq_tx(&cq, 'r');
    now += 10;
    rdcu_ur_tick(&ur, now);
    check(rdcu_cq_status(&cq, 0) == (RDCU_CQ_CE_DSRTO | RDCU_CQ_CE_RLSDTO) &&
          hw.tx_count == 1, "low DSR and DCD independently hold and time out");
    modem_lines(0x30);
    rdcu_ur_isr(&ur, now);
    check(hw.tx_count == 1, "DCD still holds after DSR rises");
    modem_lines(0xB0);
    check(rdcu_ur_isr(&ur, now) == 1 && hw.tx_count == 2 && hw.sent[1] == 'r',
          "DCD release resumes output after both holds clear");

    open_port(RDCU_UR_16550A, 3, 1);
    dcb.fInX = dcb.fOutX = dcb.fRtsflow = dcb.fDtrflow = 1;
    rdcu_ur_setdcb(&ur, &dcb, now);
    inject(0x13, 0);
    inject('1', 0);
    inject('2', 0);
    hw.timeout = 1;
    rdcu_cq_tx(&cq, 'z');
    rdcu_ur_isr(&ur, now);
    check(hw.tx_count == 1 && hw.sent[0] == 0x13 && hw.mcr == 12,
          "receive flow drops lines and can send XOFF across an XOFF hold");
    check(read_byte() == '1', "queue drains to the XON threshold");
    complete_tx();
    rdcu_ur_kick(&ur, now);
    check(hw.tx_count == 2 && hw.sent[1] == 0x11 && hw.mcr == 15,
          "kick follows raised lines and sends owed XON");
    complete_tx();
    inject(0x11, 0);
    hw.timeout = 1;
    check(rdcu_ur_isr(&ur, now) == 1 && hw.tx_count == 3 &&
          hw.sent[2] == 'z', "RX XON releases the waiting transmit byte");
}

int main(void)
{
    idle_ports();
    probe_ports();
    open_close();
    line_settings();
    win30_settings();
    errors();
    interrupt_order();
    transmit();
    controls();
    printf("comumodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
